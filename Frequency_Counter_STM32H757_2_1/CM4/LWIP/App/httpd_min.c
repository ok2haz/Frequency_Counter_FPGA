/**
  ******************************************************************************
  * @file    httpd_min.c
  * @brief   Minimalni HTTP server na CM4 (port 80) — raw lwIP API, NO_SYS=1.
  *
  * VLASTNI, ne vendorovany lwIP `httpd`/`fs.c` — stejny duvod jako hand-rolled
  * SCPI (WEB_UI_PLAN.md §1.3): `makefsdata` by pridal krok do buildu, ktery uz
  * dela potize, a CGI/SSI je pro REST nemotorne.
  *
  * `GET /`           — SPA (HTML+CSS+JS pohromade, `.rodata`, zadne externi zdroje).
  * `GET /api/state`  — JSON ze ZIVEHO snapshotu, pres `scpi_src_t` (stejna
  *                     abstrakce jako SCPI) -> stejna validita, ne druha logika.
  * `POST /api/scpi`  — telo = jeden radek SCPI, projde TIMZ `scpi_process_ctx`
  *                     jako TCP 5025 (scpi_tcp.c) — zadna druha ovladaci sada.
  *
  * ⚠️ ASYNCHRONNI ODESILANI (W5, na rozdil od W3/W4): SPA stranka muze byt vetsi
  * nez `TCP_SND_BUF` (~5,8 kB), takze uz nestaci jeden `tcp_write`. Kazde spojeni
  * ma vlastni frontu (hlavicka + telo, `pump_send` + `tcp_sent` callback) — telo
  * pro JSON/SCPI je VZDY v connection-owned bufferu (`c->bodybuf`), pro SPA
  * ukazuje primo do staticke `.rodata` konstanty (bezpecne sdilet mezi spojenimi,
  * nikdy se nemeni). Sdileny staticky scratch buffer (jako ve W4) by NEFUNGOVAL —
  * vice spojeni muze mit rozeslani rozestavane soucasne.
  *
  * AUTENTIZACE (W0+W5): `web_ctrl_en` (okno PRISTUP) je HLAVNI vypinac zapisu
  * pro OBA transporty (TCP 5025 i HTTP). Jmeno+heslo (HTTP Basic) je DALSI
  * podminka navic, kterou pridava jen HTTP — TCP 5025 nema koncept hlavicek,
  * takze si vystaci s vypinacem (viz `scpi_tcp.c`). `GET /api/state` zustava
  * VZDY otevrene (cteni je nezkodne) — auth se kontroluje jen pred pripojenim
  * `set_cfg` v `POST /api/scpi`, a pri nespravnem/chybejicim heslu se `set_cfg`
  * proste nepripoji (parser vrati -203, `ctrl_locked`), zadna nova
  * chybova cesta ani unik informace "spatne heslo" vs. "ovladani vypnute".
  * Podminky zapisu (stav 2026-11-22): hlavicka `X-GPSDO` (F-0316, proti cizi webove
  * strance) A `web_ctrl_en` != 0 A (`web_ctrl_en` == 2 = BEZ HESLA, F-0315, NEBO
  * spravne heslo pres `check_auth_guarded`: 5 chyb v rade = zamek zapisu na 60 s, F-0310).
  ******************************************************************************
  */
#include "httpd_min.h"
#include "spa_data.h"
#include "../../../CM7/Core/Inc/hist_pyr.h"   /* v0.42.0 (#251): historie v RAM CM4 */

#include "lwip/tcp.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>

/* Relativni cesty - regen CM4/.cproject bere -I../../CM7/Core/Inc pri
 * KAZDE regeneraci (viz CUBEMX_CHECKLIST.md); nezavisi na te -I ceste. */
#include "../../../CM7/Core/Inc/scpi.h"
#include "../../../CM7/Core/Inc/meas_present.h"   /* MP_TDC_PS / MP_REF_PPB — servírují se v /api/state */
#include "ipc_cm4.h"
#include "netsvc.h"       /* v34: cerna skrinka CM4 (/api/bb) */
#include "lwip_app.h"     /* lwip_app_ip -- LXI identifikace */
#include "scpi_tcp.h"    /* scpi_tcp_stats - vytizeni poolu spojeni v /api/state (STATUS #307) */
#include "../../../CM7/Core/Inc/gpsdo.h"          /* GPSDO_* stavy smycky (v24 blok g_ipc.gpsdo) -- jen konstanty */
#include "main.h"          /* HAL_GetTick */

#define HTTPD_PORT          80u
#define HTTPD_MAX_CONN      5u      /* v12: +2 kvuli drzenym SSE spojenim (/api/stream) */
/* 🔴 2048, ne 700 (2026-09-06). Puvodnich 700 B na CELY blok hlavicek je pod
 * tim, co posila bezny DESKTOPOVY prohlizec: samotny Chrome/Edge da dohromady
 * ~800-1000 B (User-Agent ~130, Accept ~130, sec-ch-ua* ~180, Sec-Fetch-* ~120,
 * Accept-Language/Encoding ~110, Upgrade-Insecure-Requests, Connection...).
 * Pri preteceni se poctive vrati 431, jenze pro uzivatele to znamena, ze se
 * stranka NENACTE VUBEC — a protoze web nikdy nebezel v prohlizeci (STATUS
 * #160), nikdo by na to nepresel driv nez u desky. Firefox/curl by prosly,
 * Chrome ne. Cena: 5 spojeni x 1348 B = ~6,6 kB `.bss` na CM4 (rezerva je). */
#define HTTPD_RXBUF_MAX     2048u   /* cely blok hlavicek prohlizece + kratke telo */
#define HTTPD_HDRBUF_MAX    192u    /* nase VYSTUPNI HTTP hlavicka (mala, pevna); 192: hlavicka SPA s gzip = 185 B (fáze 1 webu) */
/* 🔴 Rozpocet `/api/log` (audit F-0056). Strop 48 bodu vznikl ve v12 a pocital
 * s bodem o sedmi polozkach; v13 pak pridalo min/max OBALKU, tedy dve dalsi cisla
 * na bod — a strop se NEPREPOCITAL. Pri 10 MHz to jeste vyslo (3997 B ze 4096,
 * rezerva 2,4 %), od 100 MHz uz ne: kazde `fmt_scpi_hz_d` je o znak delsi a tri
 * jsou na bod, takze odpoved pretekla a `jputf` ji TISE oriznul — klient dostal
 * neplatny JSON a SPA hlasila „bezi datalog?", tedy obvinila nevinneho.
 * Nove je rozpocet VYPOCET, ne odhad, a hlida ho `_Static_assert` nize. */
#define HTTPD_LOG_MAX_PTS    48u    /* strop bodu v jedne odpovedi /api/log */
#define HTTPD_LOG_PT_MAX    100u    /* nejdelsi bod: 3x fmt_scpi_hz_d(17 B) + t_unix(10)
                                     * + 2x teplota(7) + vc(5) + vbat(5) + flags(3)
                                     * + 10 oddelovacu a zavorek = 98 B, zaokrouhleno */
#define HTTPD_LOG_HDR_MAX    80u    /* `{"total":...,"n":..,"scanned":...,"full_env":...,"p":[` + `]}` */
#define HTTPD_BODYBUF_MAX   6144u   /* JSON ze snapshotu / SCPI / v12 dlouha historie /api/log */
_Static_assert(HTTPD_LOG_MAX_PTS * HTTPD_LOG_PT_MAX + HTTPD_LOG_HDR_MAX < HTTPD_BODYBUF_MAX,
               "/api/log se nevejde do bodybuf - sniz HTTPD_LOG_MAX_PTS nebo zvetsi HTTPD_BODYBUF_MAX");
/* v17: rozpocet `/api/errlog` — POCITANO, ne odhadnuto (F-0056 uz jednou ukazala,
 * ze odhad tise orizne odpoved). Nejdelsi zaznam:
 *   {"u":4294967295,"t":4294967295,"k":11,"g":"XXXXXX","x":"<71 znaku>","r":65535},
 * = 16+15+7+13+78+11 = 140 B, zaokrouhleno na 144. Hlavicka
 * `{"total":...,"dropped":...,"n":...,"e":[` + `]}` <= 80 B. */
#define HTTPD_ERRLOG_REC_MAX  144u
#define HTTPD_ERRLOG_HDR_MAX   80u
#define HTTPD_ERRLOG_MAX_PTS   32u   /* strop zaznamu v jedne odpovedi /api/errlog */
_Static_assert(HTTPD_ERRLOG_MAX_PTS * HTTPD_ERRLOG_REC_MAX + HTTPD_ERRLOG_HDR_MAX < HTTPD_BODYBUF_MAX,
               "/api/errlog se nevejde do bodybuf - sniz HTTPD_ERRLOG_MAX_PTS nebo zvetsi HTTPD_BODYBUF_MAX");
/* v26: rozpocet `/api/raw` (surova mereni ze sdram_log) — POCITANO. Nejdelsi zaznam:
 *   [4294967295,4294967295,18446744073709551615,4294967295],  = 1+10+1+10+1+20+1+10+1+1 = 56 B.
 * Hlavicka `{"ready":1,"epoch":..,"head":..,"oldest":..,"first":..,"n":100,"gate_ns":<20>,
 * "sim":1,"trunc":1,"newep":1,"r":[` + `]}` <= 208 B. */
#define HTTPD_RAW_REC_MAX     56u
#define HTTPD_RAW_HDR_MAX    208u
_Static_assert(IPC_RAW_CHUNK * HTTPD_RAW_REC_MAX + HTTPD_RAW_HDR_MAX < HTTPD_BODYBUF_MAX,
               "/api/raw se nevejde do bodybuf - sniz IPC_RAW_CHUNK nebo zvetsi HTTPD_BODYBUF_MAX");
#define HTTPD_BODY_MAX       96u    /* max. PRIJATE telo POST /api/scpi (jeden radek SCPI) */
#define HTTPD_AUTH_MAX       64u    /* base64("user:pass"), 16+1+20 B -> base64 ~50 znaku */

/* v12: rezim odlozene/drzene odpovedi (viz httpd_min_poll). */
#define HCONN_NORMAL   0u   /* jednorazova odpoved (SPA/state/scpi/sats) */
#define HCONN_LOG      1u   /* ceka na data z CM7 (IPC datalog kanal) -> pak odpovi a zavre */
#define HCONN_SSE      2u   /* drzene SSE spojeni (/api/stream) — posila udalosti dokud zije */
#define HCONN_ERRLOG   3u   /* v17: ceka na data z CM7 (IPC errlog kanal) -> pak odpovi a zavre */
#define HCONN_RAW      4u   /* v26: ceka na data z CM7 (IPC raw kanal, sdram_log) -> pak odpovi a zavre */

typedef struct {
    struct tcp_pcb *pcb;    /* NULL = slot volny */
    uint32_t last_ms;      /* posledni aktivita -> timeout necinneho spojeni */
    char     rxbuf[HTTPD_RXBUF_MAX];
    uint16_t rxlen;
    uint8_t  dispatched;    /* 1 = odpoved uz je zafronteovana/odeslana */

    /* Odchozi fronta — hlavicka a telo se posilaji po kouscich (viz komentar
     * u souboru). `body_ptr` je BUD `bodybuf` (JSON/SCPI, connection-owned),
     * NEBO staticka `.rodata` konstanta (SPA stranka, sdilena bezpecne). */
    char     hdr[HTTPD_HDRBUF_MAX];
    size_t   hdr_len, hdr_sent;
    const char *body_ptr;
    size_t   body_len, body_sent;
    char     bodybuf[HTTPD_BODYBUF_MAX];

    /* v12: odlozene (/api/log) a drzene (/api/stream) rezimy. */
    uint8_t  mode;          /* HCONN_* */
    uint32_t defer_gen;     /* LOG: req_gen, na jehoz odpoved cekame */
    uint32_t defer_ms;      /* LOG: deadline; SSE: cas posledniho pushe */
    uint32_t sse_seq;       /* SSE: posledni odeslany seq_meas */
} http_conn_t;

static http_conn_t s_hconn[HTTPD_MAX_CONN];
/* Vytizeni slotu (STATUS #307): kolik klientu se vejde a kolikrat se nekdo nevesel. Plni on_accept, cte /api/state `conn`.
 * Drzene SSE spojeni (/api/stream) slot nevraci, proto se pocitaji zvlast. */
static uint32_t s_http_rej;     /* odmitnuta spojeni (vsechny sloty obsazene), saturuje */
static uint8_t  s_http_peak;    /* nejvic soucasne obsazenych slotu od startu */
static unsigned http_slots_used(unsigned *sse)
{
    unsigned u = 0u, s = 0u;
    for (unsigned i = 0; i < HTTPD_MAX_CONN; i++)
        if (s_hconn[i].pcb != NULL) { u++; if (s_hconn[i].mode == HCONN_SSE) s++; }
    if (sse) *sse = s;
    return u;
}

/* ── Pure-logic parser (viz httpd_min.h) ─────────────────────────────────────── */

static int ci_eq_n(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        char ca = a[i], cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return 0;
    }
    return 1;
}

int httpd_parse_request(const char *buf, size_t len, http_req_t *out)
{
    if (buf == NULL || out == NULL) return -1;
    memset(out, 0, sizeof *out);
    out->content_length = -1;

    /* Hlavicky kompletni, az kdyz je videt prazdny radek. Bez nej = malo dat. */
    const char *hdr_end = NULL;
    for (size_t i = 0; i + 3 < len; i++) {
        if (buf[i] == '\r' && buf[i+1] == '\n' && buf[i+2] == '\r' && buf[i+3] == '\n') {
            hdr_end = &buf[i]; break;
        }
    }
    if (hdr_end == NULL) return 0;                 /* potreba vic dat */
    out->header_len = (size_t)(hdr_end - buf) + 4u;

    /* Request-line: "METODA CESTA HTTP/1.x". Rucni tokenizace — zadny sscanf(%s)
     * bez omezeni delky. */
    const char *p = buf, *end = hdr_end;
    const char *sp1 = memchr(p, ' ', (size_t)(end - p));
    if (sp1 == NULL) return -1;                     /* chybi mezera -> spatny radek */
    size_t mlen = (size_t)(sp1 - p);
    if (mlen == 0 || mlen >= sizeof out->method) return -1;
    memcpy(out->method, p, mlen); out->method[mlen] = '\0';

    p = sp1 + 1;
    const char *sp2 = memchr(p, ' ', (size_t)(end - p));
    if (sp2 == NULL) return -1;                     /* chybi HTTP verze -> spatny radek */
    size_t plen = (size_t)(sp2 - p);
    if (plen == 0) return -1;
    if (plen >= sizeof out->path) plen = sizeof(out->path) - 1u;  /* orizni, neodmitej */
    memcpy(out->path, p, plen); out->path[plen] = '\0';

    /* Hlavicky: "Content-Length:" a "Authorization:" (case-insensitive), po radcich. */
    const char *line = memchr(buf, '\n', (size_t)(end - buf));
    while (line != NULL && line < end) {
        line++;                                     /* za '\n' predchoziho radku */
        const char *nl = memchr(line, '\n', (size_t)(end - line));
        size_t llen = nl ? (size_t)(nl - line) : (size_t)(end - line);
        if (llen > 15 && ci_eq_n(line, "Content-Length:", 15)) {
            long v = atol(line + 15);
            if (v >= 0) out->content_length = v;
        } else if (llen > 14 && ci_eq_n(line, "If-None-Match:", 14)) {
            const char *v = line + 14;
            size_t vlen = llen - 14u;
            while (vlen > 0 && *v == ' ') { v++; vlen--; }
            while (vlen > 0 && (v[vlen-1] == '\r' || v[vlen-1] == ' ')) vlen--;
            if (vlen >= sizeof out->inm) vlen = sizeof(out->inm) - 1u;
            memcpy(out->inm, v, vlen); out->inm[vlen] = '\0';
        } else if (llen > 14 && ci_eq_n(line, "Authorization:", 14)) {
            const char *v = line + 14;
            size_t vlen = llen - 14u;
            while (vlen > 0 && *v == ' ') { v++; vlen--; }        /* preskoc mezery po ':' */
            if (vlen > 6 && ci_eq_n(v, "Basic ", 6)) {
                v += 6; vlen -= 6;
                /* ⚠️ Mezi schematem a tokenem smi byt VIC mezer (RFC 7235: `1*SP`),
                 * takze se musi preskocit znovu — `ci_eq_n(v,"Basic ",6)` sezere
                 * jen jednu. Bez toho zustala v `auth_b64` vedouci mezera, delka
                 * prestala byt nasobkem 4 a `b64_decode` vratil -1 => 401 pro
                 * kazdeho klienta s extra mezerou. Nalezeno HW pruchodem
                 * 2026-08-30 (httpd_min_selftest FAIL, radek assertu 270). */
                while (vlen > 0 && *v == ' ') { v++; vlen--; }
                while (vlen > 0 && (v[vlen-1] == '\r' || v[vlen-1] == ' ')) vlen--;
                if (vlen >= sizeof out->auth_b64) vlen = sizeof(out->auth_b64) - 1u;
                memcpy(out->auth_b64, v, vlen); out->auth_b64[vlen] = '\0';
            }
        } else if (llen >= 8 && ci_eq_n(line, "X-GPSDO:", 8)) {
            /* F-0316: vlastni hlavicka neni v seznamu "CORS-safelisted", takze ji cizi stranka v prohlizeci nepripoji bez
             * preflightu (OPTIONS), na ktery server neodpovi povolenim. Hodnota se neposuzuje, staci pritomnost. */
            out->xg = 1u;
        }
        line = nl;
    }
    return 1;
}

/* ── Base64 dekoder (jen pro "Authorization: Basic ..."; zadna zavislost). ──── */
static int b64_val(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}
/* @return delka dekodovanych bajtu (0-terminovano navic), nebo -1 pri chybe/preteceni. */
static int b64_decode(const char *in, char *out, size_t out_cap)
{
    size_t n = strlen(in);
    if (n == 0 || (n % 4) != 0) return -1;
    size_t o = 0;
    for (size_t i = 0; i < n; i += 4) {
        int pad = (in[i+2] == '=') + (in[i+3] == '=');
        int v0 = b64_val(in[i]), v1 = b64_val(in[i+1]);
        int v2 = (in[i+2] == '=') ? 0 : b64_val(in[i+2]);
        int v3 = (in[i+3] == '=') ? 0 : b64_val(in[i+3]);
        if (v0 < 0 || v1 < 0 || (pad == 0 && (v2 < 0 || v3 < 0))) return -1;
        uint32_t triple = ((uint32_t)v0 << 18) | ((uint32_t)v1 << 12) | ((uint32_t)v2 << 6) | (uint32_t)v3;
        if (o >= out_cap - 1u) return -1;
        out[o++] = (char)((triple >> 16) & 0xFFu);
        if (pad < 2) { if (o >= out_cap - 1u) return -1; out[o++] = (char)((triple >> 8) & 0xFFu); }
        if (pad < 1) { if (o >= out_cap - 1u) return -1; out[o++] = (char)(triple & 0xFFu); }
    }
    out[o] = '\0';
    return (int)o;
}

/* ── Diagnostika POSLEDNIHO pokusu o prihlaseni (W5 HW bring-up, 2026-08-23) ──
 * CM4 nema konzoli — bez tohohle nejde zvenci videt, KDE presne auth padla
 * (chybejici hlavicka / spatny base64 / nesedici delka / nesedici obsah).
 * 🔴 `/api/state` je ZAMERNE otevrene (cteni nevyzaduje autorizaci), takze
 * VSECHNO v tehle strukture je verejne. Ven proto smi jit jen to, co uz utocnik
 * sam poslal — nic odvozeneho z ulozenych udaju.
 * ⚠️ Do 2026-09-11 tu bylo i `expected_len` = `strlen(user) + 1 + strlen(pass)`
 * a komentar tvrdil, ze „jen delky a bool" nic neprozradi. Prozradily: delka je
 * odvozena z HESLA, zuzuje hrubou silu a `expected_len == 1` znamena „obe pole
 * prazdna". A slo to vytahnout jednim parem pozadavku bez znalosti hesla —
 * `POST /api/scpi` s libovolnou hlavickou pole naplnil JESTE PRED porovnanim
 * (audit F-0060). Odstraneno.
 * 🔑 Pravidlo, ktere z toho plyne: u diagnostiky, o ktere se napise „nic tajneho
 * neexportuje", vyjmenuj KAZDOU polozku a u kazde napis, proc je neskodna. */
static struct {
    uint8_t header_present;   /* 1 = prislo "Authorization: Basic ..." vubec */
    uint8_t decode_ok;        /* 1 = base64 se rozlouskl (spravny tvar) */
    uint8_t match;            /* 1 = dekodovane == ocekavane */
    uint8_t decoded_len;      /* delka toho, co poslal KLIENT (0 pri chybe) */
} s_auth_dbg;

/* Overi "Authorization: Basic base64(user:pass)" proti snapshotu.
 * @return 1 = shoda, 0 = chybi/spatne (bez rozlisovani duvodu KLIENTOVI — zamerne,
 * viz komentar u souboru; podrobnosti PRO NAS jdou do `s_auth_dbg` vyse).
 * Prazdne `web_pass` NIKDY neprojde: od F-0312 to hlida vyslovna podminka nize (driv to
 * tvrdil jen tento komentar). Porovnava se celych 40 B obou vynulovanych poli v konstantnim
 * case. Volat pres `check_auth_guarded` (zamek po 5 chybach, F-0310); primo jen selftest. */
static int check_auth(const http_req_t *r, const ipc_snapshot_t *snap)
{
    memset(&s_auth_dbg, 0, sizeof s_auth_dbg);

    char want[40];
    memset(want, 0, sizeof want);       /* F-0312: celé pole se porovnává, nuly za koncem musí být definované */
    int wn = snprintf(want, sizeof want, "%s:%s", snap->web_user, snap->web_pass);
    /* ⚠️ `wn` se ZAMERNE nikam nepublikuje — je to delka odvozena z hesla (F-0060). */

    if (r->auth_b64[0] == '\0') return 0;
    s_auth_dbg.header_present = 1;
    if (snap->web_pass[0] == '\0') return 0;   /* komentář výše slibuje „prázdné heslo nikdy neprojde"; kód to dosud nehlídal */

    char dec[40];   /* max "user:pass" = 15+1+19 = 35 B */
    memset(dec, 0, sizeof dec);
    int dn = b64_decode(r->auth_b64, dec, sizeof dec);
    if (dn < 0) return 0;
    s_auth_dbg.decode_ok = 1;
    s_auth_dbg.decoded_len = (uint8_t)dn;

    if (wn <= 0 || (size_t)wn >= sizeof want) return 0;
    /* F-0312: porovnání v konstantním čase — projde VŽDY všech 40 B, bez předčasného
     * konce na prvním rozdílu (strcmp prozrazoval délku shodné předpony časem). */
    uint8_t diff = 0;
    for (size_t i = 0; i < sizeof want; i++) diff |= (uint8_t)(dec[i] ^ want[i]);
    int m = (diff == 0);
    s_auth_dbg.match = (uint8_t)m;
    return m;
}

/* F-0310: zámek proti hádání hesla. Po AUTH_MAX_FAILS špatných heslech v řadě se
 * zápis na AUTH_LOCK_MS zamkne (i správné heslo se v té době nezkoumá). Počítá se jen
 * požadavek, který hlavičku Authorization POSLAL a nesedí; dotaz bez hlavičky (čtení)
 * je normální a nepočítá se. Zamčení nic jiného nevypíná: čtení i SSE jedou dál,
 * zápis dál vrací -203 jako dosud. Cena: kdo zná jen IP, může oprávněnému uživateli
 * zápis na minutu zablokovat (DoS na ovládání, ne na měření). */
#define AUTH_MAX_FAILS   5u
#define AUTH_LOCK_MS     60000u
static uint8_t  s_auth_fails;
static uint8_t  s_auth_lock_on;
static uint32_t s_auth_lock_until;

static int check_auth_guarded(const http_req_t *r, const ipc_snapshot_t *snap)
{
    uint32_t now = HAL_GetTick();
    if (s_auth_lock_on) {
        if ((int32_t)(now - s_auth_lock_until) < 0) return 0;
        s_auth_lock_on = 0u; s_auth_fails = 0u;
    }
    int ok = check_auth(r, snap);
    if (ok) { s_auth_fails = 0u; return 1; }
    if (r->auth_b64[0] != '\0') {
        if (++s_auth_fails >= AUTH_MAX_FAILS) {
            s_auth_lock_on = 1u; s_auth_lock_until = now + AUTH_LOCK_MS; s_auth_fails = 0u;
        }
    }
    return 0;
}

/* ── Selftest (bez site) — kriterium W4/W5 z WEB_UI_PLAN.md ──────────────────── */
/* ⚠️ Radek PRVNIHO neuspesneho assertu (0 = zadny). Stejny idiom jako
 * `scpi_selftest_fail_line()` — bez nej je vysledek jen "FAIL" a na cili
 * (kde se test spousti) neni jak zjistit KTERY vektor spadl. Cte se
 * ladici sondou z CM4 SRAM2, nebo pres IPC. */
static int s_ht_fail_line;
int httpd_min_selftest_fail_line(void) { return s_ht_fail_line; }
#define HT_OK(cond) do { int c_ = (cond) ? 1 : 0; if (!c_ && !s_ht_fail_line) s_ht_fail_line = __LINE__; ok &= c_; } while (0)

int httpd_min_selftest(void)
{
    http_req_t r;
    int ok = 1;
    s_ht_fail_line = 0;

    /* 1) Kompletni GET bez tela. */
    {
        static const char req[] = "GET /api/state HTTP/1.1\r\nHost: x\r\n\r\n";
        HT_OK(httpd_parse_request(req, sizeof(req) - 1, &r) == 1);
        HT_OK(strcmp(r.method, "GET") == 0);
        HT_OK(strcmp(r.path, "/api/state") == 0);
        HT_OK(r.content_length == -1);
        HT_OK(r.auth_b64[0] == '\0');
    }
    /* 2) Kompletni POST s Content-Length (case-insensitive nazev hlavicky) +
     *    Authorization Basic (case-insensitive "basic", extra mezery). */
    {
        static const char req[] =
            "POST /api/scpi HTTP/1.1\r\ncontent-length: 11\r\n"
            "Authorization:  basic  dXNlcjpwYXNz  \r\n\r\nMEAS:FREQ?\n";
        HT_OK(httpd_parse_request(req, sizeof(req) - 1, &r) == 1);
        HT_OK(strcmp(r.method, "POST") == 0);
        HT_OK(strcmp(r.path, "/api/scpi") == 0);
        HT_OK(r.content_length == 11);
        HT_OK(strcmp(r.auth_b64, "dXNlcjpwYXNz") == 0);
        HT_OK(r.xg == 0u);                              /* F-0316: bez X-GPSDO = bez zapisu */
    }
    /* 2a) F-0316: hlavicka X-GPSDO (bez ohledu na velikost pismen) se rozpozna. */
    {
        static const char req[] =
            "POST /api/scpi HTTP/1.1\r\nx-gpsdo: 1\r\nContent-Length: 4\r\n\r\nABOR";
        HT_OK(httpd_parse_request(req, sizeof(req) - 1, &r) == 1);
        HT_OK(r.xg == 1u);
        HT_OK(r.content_length == 4);
    }
    /* 2b) If-None-Match (cache SPA): hodnota se precte i s uvozovkami ETagu. */
    {
        static const char req[] =
            "GET / HTTP/1.1\r\nIf-None-Match: \"abc123\"\r\n\r\n";
        HT_OK(httpd_parse_request(req, sizeof(req) - 1, &r) == 1);
        HT_OK(strcmp(r.inm, "\"abc123\"") == 0);
    }
    /* 3) Neuplna hlavicka (zadny prazdny radek jeste) -> "potreba vic dat". */
    {
        static const char req[] = "GET /api/state HTTP/1.1\r\nHost: x";
        HT_OK(httpd_parse_request(req, sizeof(req) - 1, &r) == 0);
    }
    /* 4) Spatny request-line (chybi mezera) -> malformed. */
    {
        static const char req[] = "GARBAGE\r\n\r\n";
        HT_OK(httpd_parse_request(req, sizeof(req) - 1, &r) == -1);
    }
    /* 5) Prilis dlouha cesta se orizne, neshodi parser. */
    {
        char req[200];
        int n = snprintf(req, sizeof req, "GET /%.150s HTTP/1.1\r\n\r\n",
                          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
        HT_OK(httpd_parse_request(req, (size_t)n, &r) == 1);
        HT_OK(strlen(r.path) == sizeof(r.path) - 1u);
    }
    /* 6) Base64 + porovnani credentials — "dXNlcjpwYXNz" = "user:pass". */
    {
        ipc_snapshot_t snap; memset(&snap, 0, sizeof snap);
        strcpy(snap.web_user, "user"); strcpy(snap.web_pass, "pass");
        http_req_t rr; memset(&rr, 0, sizeof rr);
        strcpy(rr.auth_b64, "dXNlcjpwYXNz");
        HT_OK(check_auth(&rr, &snap) == 1);
        strcpy(snap.web_pass, "jinak");
        HT_OK(check_auth(&rr, &snap) == 0);           /* spatne heslo -> odmitnout */
        rr.auth_b64[0] = '\0';
        HT_OK(check_auth(&rr, &snap) == 0);            /* zadna hlavicka -> odmitnout */
    }
    return ok;
}
#undef HT_OK

/* ── JSON writer: bezpecne orezavane pripojovani do pevneho bufferu ──────────── */
/* ⚠️ `ovf` = neco se NEVESLO. Bez nej byl orez TICHY: `build_*_json` vratilo
 * zkracenou delku, ta se poslala jako `Content-Length` a klient dostal JSON
 * useknuty uprostred tokenu — tedy chybu, ktera vypada jako porucha nekde jinde
 * (audit F-0056). Buffer sam pretect nemuze; `used` zustava <= `cap - 1`. */
typedef struct { char *p; size_t cap, used; uint8_t ovf; } jbuf_t;

static void jinit(jbuf_t *j, char *buf, size_t cap) { j->p = buf; j->cap = cap; j->used = 0; j->ovf = 0; buf[0] = '\0'; }

static void jputf(jbuf_t *j, const char *fmt, ...)
{
    if (j->used >= j->cap) { j->ovf = 1u; return; }
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf(j->p + j->used, j->cap - j->used, fmt, ap);
    va_end(ap);
    if (n < 0) { j->ovf = 1u; return; }
    if ((size_t)n < j->cap - j->used) {
        j->used += (size_t)n;
    } else {                                  /* vsnprintf oriznul -> nevejde se */
        j->used = j->cap - 1u;
        j->ovf  = 1u;
    }
}

/* Cislo nebo `null` podle bitu platnosti — jadro „zlateho pravidla" (viz
 * WEB_UI_PLAN.md 1.7): neplatna hodnota se NIKDY neservíruje jako mereni. */
/* F-0180: `hires` > 0 = presny kmitocet (15 platnych cislic) — z nej pocita web
 * ADEV/MDEV/drift a ℒ(f), takze 5 desetin (10 µHz) by pri nizsich kmitoctech
 * pretlucilo podlahu citace. 0 = jen x1e5, pak poctivych 5 desetin. */
static void jnum_hz(jbuf_t *j, const char *key, uint32_t valid_bit, uint64_t x100000, double hires)
{
    if (!valid_bit) { jputf(j, "\"%s\":null,", key); return; }
    char b[24];
    if (hires > 0.0) fmt_scpi_hz_sig(hires, b, sizeof b);
    else             fmt_scpi_hz_d((double)x100000 / 100000.0, b, sizeof b);
    jputf(j, "\"%s\":%s,", key, b);
}
static void jnum_c100(jbuf_t *j, const char *key, uint32_t valid_bit, int16_t c100)
{
    if (!valid_bit) { jputf(j, "\"%s\":null,", key); return; }
    int neg = (c100 < 0); int v = neg ? -c100 : c100;
    jputf(j, "\"%s\":%s%d.%02d,", key, neg ? "-" : "", v / 100, v % 100);
}
static void jnum_u(jbuf_t *j, const char *key, uint32_t valid_bit, uint32_t v)
{
    if (!valid_bit) { jputf(j, "\"%s\":null,", key); return; }
    jputf(j, "\"%s\":%lu,", key, (unsigned long)v);
}
static void jbool(jbuf_t *j, const char *key, int v) { jputf(j, "\"%s\":%s,", key, v ? "true" : "false"); }

/* Stupne × 1e7 (int) -> desetinne stupne. Cele cislo, zadny %f (newlib-nano). */
static void jnum_e7(jbuf_t *j, const char *key, uint32_t valid_bit, int32_t e7)
{
    if (!valid_bit) { jputf(j, "\"%s\":null,", key); return; }
    int neg = (e7 < 0);
    uint32_t a = (uint32_t)(neg ? -(int64_t)e7 : (int64_t)e7);
    jputf(j, "\"%s\":%s%lu.%07lu,", key, neg ? "-" : "",
          (unsigned long)(a / 10000000u), (unsigned long)(a % 10000000u));
}

/* Sestavi `GET /api/state` JSON ze ZIVEHO snapshotu do `c->bodybuf`.
 * @return delka (0 = snapshot neni k dispozici -> volajici posle 503). */
static size_t build_state_json(char *out, size_t out_sz, const ipc_snapshot_t *snap)
{
    scpi_src_t s;
    if (!ipc_scpi_src_from_snap(&s, snap)) return 0;

    jbuf_t j; jinit(&j, out, out_sz);
    jputf(&j, "{");
    jnum_hz(&j, "freq_hz",   s.valid & SCPI_V_FREQ,  s.freq4_x100000, s.freq4_hz);
    jnum_hz(&j, "freq16_hz", s.valid & SCPI_V_DIV16, s.freq16_x100000, 0.0);
    jnum_u (&j, "gate_ns",   s.valid & SCPI_V_FRAME, s.gate_ns);
    /* ⚠️ `channel`/`gate_ns` = co hlasi FPGA RAMEC (pri mrtvem linku nic), kdezto
     * `set_*` = co je na pristroji NAVOLENE (v11 `ui_cfg`). Web ukazuje nastaveni
     * (to plati vzdy) a mereni si hlida zvlast — kdyby se to slilo do jednoho pole,
     * vratili bychom se presne k chybe, kterou v11 opravuje. */
    /* ⚠️ SEQUENCE posledniho platneho DATA ramce. Web z ni pozna, kdy je hodnota
     * SKUTECNE NOVE MERENI a kdy jen tyz vzorek prectenty podruhe (poll bezi 1 Hz,
     * ale mereni chodi jinym tempem podle brany). Bez toho by klientsky pocitany
     * Allan bral opakovane hodnoty jako nezavisle vzorky a vysel by nesmyslne nizky.
     * Bere se PRIMO ze snapshotu — `scpi_src_t` tohle pole nema. */
    jputf(&j, "\"seq_meas\":%lu,", (unsigned long)snap->seq_meas);
    jputf(&j, "\"channel\":%u,", (unsigned)s.channel_id);
    jputf(&j, "\"set_chan\":%u,", (unsigned)s.set_chan);
    jputf(&j, "\"est\":\"%s\",", s.est_pi ? "pi" : "omega");   /* #471 */
    if (s.freq_pi_hz > 0.0) { char fp[32]; fmt_scpi_hz_sig(s.freq_pi_hz, fp, sizeof fp); jputf(&j, "\"freq_pi_hz\":%s,", fp); }
    jputf(&j, "\"dual\":%u,", (unsigned)s.set_dual);          /* v0.45.23: 1 = web / SCPI zada mereni obou kanalu */
    jputf(&j, "\"set_gate_idx\":%u,", (unsigned)s.set_gate_idx);
    { char gb[24]; fmt_scpi_hz_d(scpi_gate_s(s.set_gate_idx), gb, sizeof gb);
      jputf(&j, "\"set_gate_s\":%s,", gb); }
    /* Konstanty rozpoctu nejistoty. 🔴 Servíruji se z firmwaru, aby si je web
     * NEMUSEL zadratovat — jinak by vznikla dalsi kopie kroku TDC, ktery uz
     * jednou byl na trech mistech (viz `MP_TDC_PS` v meas_present.h, SKILL.md §5).
     * Celociselne, zadny `%f` (nano.specs). */
    /* v0.44.5 (STATUS #350): σ znacky ZMERENA za behu na CM7 (blok gpsdo, 0,1 ps); bez ni nahrada MP_TDC_PS. */
    { const unsigned long t10 = (unsigned long)g_ipc.gpsdo.tdc_ps_x10;
      if (g_ipc.gpsdo.tdc_meas && t10)
          jputf(&j, "\"tdc_ps\":%lu.%lu,\"tdc_meas\":1,", t10 / 10ul, t10 % 10ul);
      else
          jputf(&j, "\"tdc_ps\":%lu,\"tdc_meas\":0,", (unsigned long)(MP_TDC_PS)); }
    /* Nejistota reference PODLE STAVU smycky (mp_ref_ppb, sdilene s hlavnim cislem a oknem ANALYZA); x100 = 0,01 ppb rozliseni.
     * Cte se primo z bloku gpsdo (par bajtu, roztrzene cteni by dalo nanejvys jednu spatnou hodnotu na tik). */
    jputf(&j, "\"ref_ppb_x100\":%lu,\"ref_meas\":%u,", (unsigned long)g_ipc.gpsdo.ref_ppb_x100, (unsigned)g_ipc.gpsdo.ref_meas);
    /* v32 (STATUS #392): prumer Vc za 10 s po 1 uV (vc_mv je po 1 mV); null = zadne okno / ADS neodpovida.
     * Diagnostika pro logger (tools/gpsdo_log.ps1 sloupec vc10_uv), SPA ji necte. */
    if (g_ipc.gpsdo.vc10_n)
        jputf(&j, "\"vc10_uv\":%ld,\"vc10_n\":%u,", (long)g_ipc.gpsdo.vc10_uv, (unsigned)g_ipc.gpsdo.vc10_n);
    else
        jputf(&j, "\"vc10_uv\":null,\"vc10_n\":0,");
    /* NAMERENA σy@1s z firmwaru (sigma_tau[0]) jako integer ×1e15 (zadny %f):
     * headline pocita hranici podtrzeni z TEZE σy co displej -> shoda. 0 = jeste
     * neni (web spadne na teoreticke √2·tdc/gate). Clamp na uint32. */
    {
        unsigned long sy1e15 = 0ul;
        if (snap->sigma_tau[0] > 0.0f) {
            double sv = (double)snap->sigma_tau[0] * 1e15;
            sy1e15 = (sv > 4.0e9) ? 4000000000ul : (unsigned long)sv;
        }
        jputf(&j, "\"sy1e15\":%lu,", sy1e15);
    }
    jbool(&j, "running", s.set_running);
    jnum_c100(&j, "temp_ocxo_c",  s.valid & SCPI_V_T_OCXO,  s.t_ocxo_c100);
    jnum_c100(&j, "temp_board_c", s.valid & SCPI_V_T_BOARD, s.t_board_c100);
    jnum_c100(&j, "temp_mcu_c",   s.valid & SCPI_V_T_MCU,   s.t_mcu_c100);
    jnum_c100(&j, "temp_fpga_c",  s.valid & SCPI_V_T_FPGA,  s.t_fpga_c100);
    jnum_u(&j, "vc_mv",   s.valid & SCPI_V_VC,   s.ocxo_vc_mv);
    jnum_u(&j, "rf_mv",   s.valid & SCPI_V_RF,   s.rf_mv);
    /* RF v dBm — tataz funkce `mp_ad8307_dbm` (meas_present.h) jako `MEAS:POWer?`
     * a vsechna okna UI, takze web nemuze ukazat jinou hodnotu nez SCPI. Driv se
     * to drzelo komentarem nad dvema kopiemi z osmi (F-0165). Neplatna strmost
     * -> `null`, nikdy dosazena vychozi. */
    float dbm;
    if ((s.valid & SCPI_V_RF) &&
        mp_ad8307_dbm(s.rf_mv, s.ad8307_slope_mv_db, s.ad8307_intercept_dbm, &dbm)) {
        char db[24];
        fmt_scpi_hz_d((double)dbm, db, sizeof db);
        jputf(&j, "\"rf_dbm\":%s,", db);
    } else {
        jputf(&j, "\"rf_dbm\":null,");
    }
    jnum_u(&j, "v12_mv",  s.valid & SCPI_V_V12,  s.v_12v_mv);
    jnum_u(&j, "v5_mv",   s.valid & SCPI_V_V5,   s.v_5v_mv);
    jnum_u(&j, "vref_mv", s.valid & SCPI_V_VREF, s.vref_mv);
    jnum_u(&j, "vbat_mv", s.valid & SCPI_V_VBAT, s.vbat_mv);
    jputf(&j, "\"gps\":{");
    jputf(&j, "\"fix_mode\":%u,\"num_sat\":%u,", (unsigned)s.gps_fix_mode, (unsigned)s.gps_num_sat);
    /* Poloha primo ze snapshotu (celociselne e7/cm — `scpi_src_t` ma jen float). */
    jnum_e7(&j, "lat", s.valid & SCPI_V_GPS, snap->gps_lat_e7);
    jnum_e7(&j, "lon", s.valid & SCPI_V_GPS, snap->gps_lon_e7);
    { int32_t cm = snap->gps_alt_cm; int neg = (cm < 0);
      uint32_t a = (uint32_t)(neg ? -(int64_t)cm : (int64_t)cm);
      if (s.valid & SCPI_V_GPS)
          jputf(&j, "\"alt_m\":%s%lu.%02lu,", neg ? "-" : "",
                (unsigned long)(a / 100u), (unsigned long)(a % 100u));
      else jputf(&j, "\"alt_m\":null,"); }
    { unsigned h10 = (unsigned)(snap->gps_hdop * 10.0f + 0.5f);
      if (h10 > 0u && h10 < 2550u) jputf(&j, "\"hdop\":%u.%u,", h10 / 10u, h10 % 10u);
      else jputf(&j, "\"hdop\":null,"); }
    jputf(&j, "\"time\":\"%02u:%02u:%02u\"", (unsigned)s.gps_hour, (unsigned)s.gps_min, (unsigned)s.gps_sec);
    jputf(&j, "},");
    jbool(&j, "spi_ok", s.spi_ok);
    /* ⚠️ Emulovana data (`fpgasim`) MUSI byt oznacena — jinak by web servíroval
     * emulaci jako mereni, kdezto displej/UART/datalog ji oznacuji. */
    jbool(&j, "sim", s.sim_active);
    jbool(&j, "signal_lost", s.freq_err);
    jbool(&j, "si5356_ok", s.si5356_ok);
    jputf(&j, "\"si5356_status\":%u,", (unsigned)s.si5356_status);
    jputf(&j, "\"uptime_s\":%lu,", (unsigned long)s.uptime_s);
    /* Syrove `RCC->RSR` zachycene pri bootu (main.c) — klient si ho rozlozi
     * STEJNYM poradim priorit jako `main.c`, aby web a UART nerekly kazdy neco
     * jineho. ⚠️ Crash black-box (`stall:UiTask`, `stack:UartTask`) v snapshotu
     * NENI — je jen na displeji a na UART `status`. */
    jputf(&j, "\"reset_rsr\":%lu,", (unsigned long)snap->reset_cause);
    /* Kalibrace AD8307: web z ni uz `rf_dbm` pocital, ale koeficienty nikde
     * neukazoval — pritom prave ony rikaji, jestli je odecet duveryhodny
     * (datasheetove typicke hodnoty vs. skutecna kalibrace v CALIB store). */
    {
        char cs[32], ci[32];
        fmt_scpi_hz_d((double)s.ad8307_slope_mv_db,     cs, sizeof cs);
        fmt_scpi_hz_d((double)s.ad8307_intercept_dbm,   ci, sizeof ci);
        jputf(&j, "\"ad8307\":{\"slope_mv_db\":%s,\"intercept_dbm\":%s},", cs, ci);
    }
    /* 🔴 KOEFICIENTY, ne jen prepinace. Do 2026-09-06 se posilaly jen tri booly
     * a v STATUS #154 z toho vzniknul zaver, ze si web verdikt limitu nespocita.
     * To byla CHYBA: `ipc_scpi_src_from_snap` uz `m/b/null_ref/lo/hi` plni ze
     * snapshotu (`ipc_scpi.c:84-88`), takze staci je vypsat — zadna zmena
     * `IPC_VERSION`, zadne preflashovani obou bank.
     * ⚠️ Klient pak MUSI pocitat presne jako `meas_math_apply`:
     *      y = math_en ? (m*x + b) : x;   if (null_en) y -= null_ref;
     *   a `meas_limit_eval` ma meze INKLUZIVNI do PASS. */
    {
        char mm[32], mb[32], mn[32], ml[32], mh[32];
        fmt_scpi_hz_d(s.meas.m,        mm, sizeof mm);
        fmt_scpi_hz_d(s.meas.b,        mb, sizeof mb);
        fmt_scpi_hz_d(s.meas.null_ref, mn, sizeof mn);
        fmt_scpi_hz_d(s.meas.lo,       ml, sizeof ml);
        fmt_scpi_hz_d(s.meas.hi,       mh, sizeof mh);
        jputf(&j, "\"math\":{\"en\":%s,\"null_en\":%s,\"limit_en\":%s,"
                  "\"m\":%s,\"b\":%s,\"null_ref\":%s,\"lo\":%s,\"hi\":%s},",
              s.meas.math_en ? "true" : "false", s.meas.null_en ? "true" : "false",
              s.meas.limit_en ? "true" : "false", mm, mb, mn, ml, mh);
    }
    jbool(&j, "web_ctrl_en", snap->web_ctrl_en);
    /* v12 (#4): alarmy/prahy/selftest — dashboard karta STAV. Cteno PRIMO ze
     * snapshotu (`scpi_src_t` tahle pole nema). */
    jputf(&j, "\"alarms\":{\"fpga\":%u,\"gps\":%u,\"lim\":%u,\"vbat\":%u,\"ocxo\":%u,\"adev\":%u},",
          (unsigned)snap->alarm_fpga_lost, (unsigned)snap->alarm_gps_lost, (unsigned)snap->alarm_limit_fail,
          (unsigned)snap->alarm_vbat, (unsigned)snap->alarm_ocxo, (unsigned)snap->alarm_adev);
    jputf(&j, "\"mon\":{\"vbat\":%u,\"ocxo\":%u,\"adev\":%u},",
          (unsigned)snap->mon_vbat_bad, (unsigned)snap->mon_ocxo_bad, (unsigned)snap->mon_adev_bad);
    jputf(&j, "\"selftest\":%u,", (unsigned)snap->selftest_res);
    jputf(&j, "\"sys_level\":%u,", (unsigned)snap->sys_level);
    /* ⚠️ Warm-up MUSI prijit z pristroje, ne se odhadovat na webu (audit F-0088):
     * kriterium je `warmup_ready()` (app_gpsdo.c): uptime (900 s po zapnuti napajeni, 300 s po resetu)
     * A platna a ustalena teplota OCXO (sklon < 0,3 C/min, pec topi).
     * Klient ho drive nahrazoval pouhym `uptime_s < 300` a hlasil LOCK ve chvili,
     * kdy displej jeste spravne hlasil WARMUP. */
    jbool(&j, "warmup", snap->warmup);
    /* v23: rezerva TDC retezu z posledni kalibrace (zbyvajici tapy A/B, uroven 0 OK / 1 POZOR / 2 KRITICKE,
     * udalosti za koncem 0/1) a pocet automatickych re-initu Si5356 (STATUS #295/#297). Pred prvnim vyhodnocenim
     * null, ne 0: nula tapu by se cetla jako "retez prave dosel" (L-0060). `si_reinit` saturuje na 255. */
    {
        const uint8_t st = snap->tdc_rez_st;
        if (st & IPC_TDCREZ_VALID)
            jputf(&j, "\"tdc_rez_n\":%u,\"tdc_rez_a\":%u,\"tdc_rez_b\":%u,\"tdc_lvl_a\":%u,\"tdc_lvl_b\":%u,"
                      "\"tdc_ovf_a\":%u,\"tdc_ovf_b\":%u,",
                  (unsigned)snap->tdc_rez_n, (unsigned)snap->tdc_rez_a, (unsigned)snap->tdc_rez_b,
                  (unsigned)IPC_TDCREZ_LVL_A(st), (unsigned)IPC_TDCREZ_LVL_B(st),
                  (st & IPC_TDCREZ_OVF_A) ? 1u : 0u, (st & IPC_TDCREZ_OVF_B) ? 1u : 0u);
        else
            jputf(&j, "\"tdc_rez_n\":null,\"tdc_rez_a\":null,\"tdc_rez_b\":null,\"tdc_lvl_a\":null,\"tdc_lvl_b\":null,"
                      "\"tdc_ovf_a\":null,\"tdc_ovf_b\":null,");
        jputf(&j, "\"si_reinit\":%u,", (unsigned)snap->si_reinit_n);
    }
    /* v24: DAC ladeni OCXO (AD5693R, #304). `code`/`mv` = null, dokud kod neni znamy (cip chybi /
     * jeste nesondovan) — nula by se cetla jako „Vc = 0 V". `mv` = kod x 5000 / 65536 (GAIN x2).
     * `restore` = AD5693_RESTORE_* (0 zadny kod, 1 obnoven, 2 ponechan, 3 selhal, 4 mimo rozsah). */
    {
        const uint8_t f = snap->dac_flags;
        jputf(&j, "\"dac\":{\"present\":%u,\"ctrl\":%u,", (f & IPC_DAC_F_PRESENT) ? 1u : 0u,
              (f & IPC_DAC_F_CTRL) ? 1u : 0u);
        if ((f & IPC_DAC_F_PRESENT) && (f & IPC_DAC_F_VALID))
            jputf(&j, "\"code\":%u,\"mv\":%lu,", (unsigned)snap->dac_code,
                  (unsigned long)(((uint32_t)snap->dac_code * 5000u + 32768u) >> 16));
        else
            jputf(&j, "\"code\":null,\"mv\":null,");
        jputf(&j, "\"restore\":%u,\"restore_done\":%u},", (unsigned)snap->dac_restore,
              (f & IPC_DAC_F_RSTDONE) ? 1u : 0u);
    }
    /* v24: smycka GPSDO (#305) z bloku g_ipc.gpsdo (seqlock, nejvys 8 pokusu; pri neuspechu poslední kopie).
     * `y_ppt` = relativni odchylka OCXO x 1e12, `x_ns` = filtrovana fazova chyba proti 1PPS, `code` = povel DAC. */
    {
        static const char *const gst[] = { "OFF", "WAIT", "FLL", "LOCK", "HOLD" };
        static const char *const gsw[] = { "off", "+q", "-q", "nodata" };
        ipc_gpsdo_t gd;
        for (int t = 0; t < 8; t++) {
            uint32_t g1 = g_ipc.gpsdo.gen;
            __DMB();
            gd = *(const ipc_gpsdo_t *)&g_ipc.gpsdo;
            __DMB();
            if (!(g1 & 1u) && g1 == g_ipc.gpsdo.gen) break;
        }
        uint32_t cq = gd.code_q16, cf = (uint32_t)(((cq & 0xFFFFu) * 100u + 32768u) >> 16);
        uint32_t ci = cq >> 16;
        if (cf >= 100u) { cf -= 100u; ci++; }
        jputf(&j, "\"gpsdo\":{\"state\":\"%s\",\"why\":%u,\"locked\":%u,\"y_ppt\":%ld,\"x_ns\":%ld,\"xr_ns\":%ld,"
                  "\"code\":%lu.%02lu,\"t_s\":%lu,\"pps_ok\":%lu,\"pps_rej\":%lu,\"tau_s\":%u,\"kdac_e13\":%u,\"saw\":\"%s\"},",
              (gd.state < 5u) ? gst[gd.state] : "?", (unsigned)gd.why, (unsigned)gd.locked,
              (long)gd.y_e12, (long)gd.x_ns, (long)gd.x_raw_ns, (unsigned long)ci, (unsigned long)cf, (unsigned long)gd.state_s,
              (unsigned long)gd.pps_ok, (unsigned long)gd.pps_rej, (unsigned)gd.tau_s, (unsigned)gd.kdac_e13,
              (gd.saw < 4u) ? gsw[gd.saw] : "?");
    }
    {   /* STATUS #307: vytizeni spojeni CM4 - odpoved na 'kolik PC se vejde' a dukaz, ze se nekdo nevesel (rej > 0).
         * ⚠️ F-0240: `http.used` VCETNE spojeni, ktere prave tenhle dotaz obsluhuje (pres /api/state je vzdy >= 1);
         * cizich klientu je used - 1. Pres SSE (`/api/stream`) to plati obdobne (vlastni SSE slot). */
        unsigned sse = 0u, used = http_slots_used(&sse);
        uint8_t su = 0u, sm = 0u, sp = 0u; uint32_t sr = 0u;
        scpi_tcp_stats(&su, &sm, &sp, &sr);
        jputf(&j, "\"conn\":{\"http\":{\"used\":%u,\"max\":%u,\"sse\":%u,\"peak\":%u,\"rej\":%lu},"
                  "\"scpi\":{\"used\":%u,\"max\":%u,\"peak\":%u,\"rej\":%lu,\"http_abort\":%lu}},",
              used, (unsigned)HTTPD_MAX_CONN, sse, (unsigned)s_http_peak, (unsigned long)s_http_rej,
              (unsigned)su, (unsigned)sm, (unsigned)sp, (unsigned long)sr, (unsigned long)scpi_tcp_http_aborts());
    }
    jputf(&j, "\"nsat\":%u,", (unsigned)snap->gps_sat_count);
    jputf(&j, "\"cm4\":{\"ipc_version\":%u},", (unsigned)IPC_VERSION);
    /* ⚠️ Diagnostika prihlaseni (W5) — vysledek POSLEDNIHO pokusu pres /api/scpi.
     * 🔴 Endpoint je BEZ autorizace, takze tohle cte kdokoli na siti. Ven jde uz
     * jen to, co utocnik sam poslal: jestli hlavicka prisla, jestli byla platny
     * base64, kolik bajtu dekodovala a jestli sedla. `expected_len` (delka
     * ulozeneho `user:pass`) bylo odstraneno — viz F-0060 u `s_auth_dbg`. */
    jputf(&j, "\"auth_debug\":{\"header_present\":%s,\"decode_ok\":%s,\"match\":%s,"
              "\"decoded_len\":%u}",
          s_auth_dbg.header_present ? "true" : "false",
          s_auth_dbg.decode_ok ? "true" : "false",
          s_auth_dbg.match ? "true" : "false",
          (unsigned)s_auth_dbg.decoded_len);
    jputf(&j, "}");
    /* Orez by dal neplatny JSON -> radeji nic; volajici posle 503 (F-0056). */
    return j.ovf ? 0u : j.used;
}

/* ── v12 (#5): GPS druzice pro sky plot. `{"n":N,"s":[[prn,elev,azim,snr,constel],..]}` */
/* v20: cislo ve vedeckem tvaru BEZ %f/%e (nano.specs je neumi): 6 platnych
 * cislic jako "mantisa e exponent", napr. 1,23456e-11 -> "123456e-16". JS ho
 * nacte primo (Number/JSON.parse). 0 a neplatne -> "0". */
static void jput_sci(jbuf_t *j, double v)
{
    if (!(v > 0.0) || v > 1e30) { jputf(j, "0"); return; }
    int e = 0;
    while (v >= 999999.5) { v /= 10.0; e++; }
    while (v < 99999.5)   { v *= 10.0; e--; }
    jputf(j, "%lue%d", (unsigned long)(v + 0.5), e);
}

/* v20: statistika stability Z FIRMWARU (tytez body jako graf na displeji). */
static size_t build_stab_json(char *out, size_t out_sz, const ipc_stab_t *b)
{
    jbuf_t j; jinit(&j, out, out_sz);
    double drift = (double)b->drift, off = (double)b->offset;
    jputf(&j, "{\"g\":%lu,\"real\":%u,\"n\":%lu,\"tau0\":",
          (unsigned long)b->gen, (unsigned)b->real, (unsigned long)b->nsamp);
    jput_sci(&j, (double)b->tau0);
    jputf(&j, ",\"sy1\":"); jput_sci(&j, (double)b->sy1);
    jputf(&j, ",\"drift\":%s", drift < 0.0 ? "-" : ""); jput_sci(&j, drift < 0.0 ? -drift : drift);
    jputf(&j, ",\"off\":%s", off < 0.0 ? "-" : "");     jput_sci(&j, off < 0.0 ? -off : off);
    jputf(&j, ",\"ro\":%lu,\"rn\":%lu,\"rm\":%u", (unsigned long)b->outl, (unsigned long)b->outn, (unsigned)b->mode);
    jputf(&j, ",\"p\":[");
    for (unsigned i = 0; i < b->np; i++) {
        const ipc_stab_pt_t *p = &b->pt[i];
        jputf(&j, "%s[", i ? "," : "");
        jput_sci(&j, (double)p->tau);  jputf(&j, ",");
        jput_sci(&j, (double)p->adev); jputf(&j, ",");
        jput_sci(&j, (double)p->mdev); jputf(&j, ",");
        jput_sci(&j, (double)p->hdev);
        jputf(&j, ",%lu,%u]", (unsigned long)p->nterm, (unsigned)p->m);
    }
    jputf(&j, "]}");
    return j.ovf ? 0u : j.used;
}

/* v39: krizova kovariance A x B. Bod = [tau, adevA, adevB, x, err, clenu, priznaky IPC_XCOV_F_*]. */
static size_t build_xcov_json(char *out, size_t out_sz, const ipc_xcov_t *x)
{
    jbuf_t j; jinit(&j, out, out_sz);
    jputf(&j, "{\"on\":%u,\"w\":%lu,\"differ\":%lu,\"p\":[",
          (unsigned)(x->on ? 1u : 0u), (unsigned long)x->windows, (unsigned long)x->differ);
    for (unsigned i = 0; i < x->np; i++) {
        const ipc_xcov_pt_t *p = &x->pt[i];
        jputf(&j, "%s[", i ? "," : "");
        jput_sci(&j, (double)p->tau);    jputf(&j, ",");
        jput_sci(&j, (double)p->adev_a); jputf(&j, ",");
        jput_sci(&j, (double)p->adev_b); jputf(&j, ",");
        jput_sci(&j, (double)p->xdev);   jputf(&j, ",");
        jput_sci(&j, (double)p->err);
        jputf(&j, ",%lu,%lu]", (unsigned long)p->n, (unsigned long)p->flags);
    }
    jputf(&j, "]}");
    return j.ovf ? 0u : j.used;
}

/* v39: strazce GPS. Desetinna cisla jako cele setiny (nano.specs bez %f). */
static size_t build_guard_json(char *out, size_t out_sz, const ipc_guard_t *g)
{
    jbuf_t j; jinit(&j, out, out_sz);
    const long drift = (long)(g->drift_ns_s * 100.0f);
    jputf(&j, "{\"en\":%u,\"level\":%u,\"mask\":%u,\"ref\":%u,\"jam\":%u,\"jam_ind\":%u,\"jam_state\":%u",
          g->en, g->level, g->mask, g->ref_src, g->jam_valid, g->jam_ind, g->jam_state);
    jputf(&j, ",\"dist_m\":%lu,\"cn0_top\":%lu,\"cn0_std10\":%lu,\"cn0_base\":%lu,\"drift_cns\":%ld,\"n_sus\":%lu,\"n_unt\":%lu}",
          (unsigned long)(g->dist_m + 0.5f), (unsigned long)(g->cn0_top + 0.5f), (unsigned long)(g->cn0_std * 10.0f + 0.5f),
          (unsigned long)(g->cn0_base + 0.5f), drift, (unsigned long)g->n_suspect, (unsigned long)g->n_untrusted);
    return j.ovf ? 0u : j.used;
}

/* v39: samouci holdover. */
static size_t build_hold_json(char *out, size_t out_sz, const ipc_hold_t *h)
{
    jbuf_t j; jinit(&j, out, out_sz);
    jputf(&j, "{\"use\":%u,\"fit\":%u,\"active\":%u,\"points\":%lu,\"part_s\":%lu,\"a_mlsb_h\":%ld,\"b_mlsb_c\":%ld,\"h\":[",
          h->use_model, h->fit_ok, h->active, (unsigned long)h->points, (unsigned long)h->part_s,
          (long)(h->a_lsb_h * 1000.0f), (long)(h->b_lsb_c * 1000.0f));
    for (int i = 0; i < 3; i++)
        jputf(&j, "%s[%lu,%lu,%lu]", i ? "," : "", (unsigned long)h->trials[i],
              (unsigned long)(h->hold_ns[i] + 0.5f), (unsigned long)(h->model_ns[i] + 0.5f));
    jputf(&j, "]}");
    return j.ovf ? 0u : j.used;
}

/* v39: analyzator modulace. Body jako cela cisla v jednotce sm*10^se Hz (nano.specs bez %f). */
static size_t build_mod_json(char *out, size_t out_sz, const ipc_mod_t *m)
{
    jbuf_t j; jinit(&j, out, out_sz);
    const uint32_t n = (m->n > IPC_MOD_N) ? 0u : m->n;
    float amax = (m->max > -m->min) ? m->max : -m->min;
    if (!(amax > 0.0f)) amax = 1e-6f;
    double sc = (double)amax / 30000.0, v = sc;
    int se = 0;
    while (v < 1e6)  { v *= 10.0; se--; }
    while (v >= 1e7) { v /= 10.0; se++; }
    const uint32_t hz = (uint32_t)m->f0;
    jputf(&j, "{\"ch\":%lu,\"dec\":%lu,\"step_us\":%lu,\"f0_hz\":%lu,\"f0_uhz\":%lu,\"sm\":%lu,\"se\":%d,\"v\":[",
          (unsigned long)m->ch, (unsigned long)m->dec, (unsigned long)(m->step_s * 1e6f + 0.5f), (unsigned long)hz,
          (unsigned long)((m->f0 - (double)hz) * 1e6), (unsigned long)v, se);
    for (uint32_t i = 0; i < n; i++) jputf(&j, "%s%ld", i ? "," : "", (long)((double)m->v[i] / sc));
    jputf(&j, "]}");
    return j.ovf ? 0u : j.used;
}

/* v22: surovy stav ramce FPGA a pocitadla odmitnuti (`fpga_freq_diag_fill`, CM7/Core/Src/fpga_freq.c) --
 * jako pole 32 cisel, aby CM4 nemusela znat vyznam; dekoduje se na PC (tools/fpga_diag.py). */
static size_t build_fpga_json(char *out, size_t out_sz)
{
    jbuf_t j; jinit(&j, out, out_sz);
    jputf(&j, "{\"g\":%lu,\"w\":[", (unsigned long)g_ipc.fpgadiag.gen);
    for (unsigned i = 0; i < IPC_FPGADIAG_N; i++)
        jputf(&j, "%s%lu", i ? "," : "", (unsigned long)g_ipc.fpgadiag.w[i]);
    jputf(&j, "]}");
    return j.ovf ? 0u : j.used;
}

static size_t build_sats_json(char *out, size_t out_sz, const ipc_snapshot_t *snap)
{
    jbuf_t j; jinit(&j, out, out_sz);
    unsigned n = snap->gps_sat_count;
    if (n > IPC_GPS_MAX_SATS) n = IPC_GPS_MAX_SATS;
    jputf(&j, "{\"n\":%u,\"s\":[", n);
    for (unsigned i = 0; i < n; i++) {
        const ipc_sat_t *st = &snap->gps_sats[i];
        jputf(&j, "%s[%u,%u,%u,%u,%u]", i ? "," : "",
              (unsigned)st->prn, (unsigned)st->elev, (unsigned)st->azim,
              (unsigned)st->snr, (unsigned)st->constel);
    }
    jputf(&j, "]}");
    return j.ovf ? 0u : j.used;
}

/* ── v12 (#6): dlouha historie z datalogu (naplneny `g_ipc.log`). Per-bod pole
 * `[t_unix, freq|null, ocxo_C|null, deska_C|null, vc_mV, vbat_mV|null, flags]`.
 * Poradi = jak je vratil CM7 (nejnovejsi prvni); prohlizec si to seradi podle `t`. */
/* ── v0.42.0 (TODO #251): vlastni decimovana historie v RAM CM4 ────────────────────────────────────────────────────────────
 * `/api/log` ji pouzije, kdyz pokryva pozadovany usek (stejny JSON jako z datalogu, plus "src":"cm4"); jinak jde puvodni cesta pres CM7
 * (datalog ve W25Q). Pyramida se plni z kazdeho NOVEHO mereni ve snapshotu (5 Hz tik z main.c). Zahazuje se pri prechodu REAL<->SIM a
 * po obnove CM7 (mrtvy -> zivy): historie nesmi prezit jako „pravda“ pres restart CM7. Logika a testy: hist_pyr.h, tests/host/t_hist_pyr.c. */
static hp_t     s_hp;
static uint32_t s_hp_seq_meas;
static uint8_t  s_hp_have_seq, s_hp_dead = 1u, s_hp_sim_prev;

void httpd_min_hist_feed(const ipc_snapshot_t *snap, uint32_t now_ms)
{
    if (snap == NULL) { s_hp_dead = 1u; return; }                      /* CM7 nepublikuje: nic nepridavat */
    uint8_t sim = (snap->flags & IPC_F_SIM) ? 1u : 0u;
    if (s_hp_dead || sim != s_hp_sim_prev) {                           /* obnova CM7 / zmena REAL<->SIM -> nova historie */
        hp_reset(&s_hp);
        s_hp_have_seq = 0u;
        s_hp_dead = 0u;
        s_hp_sim_prev = sim;
    }
    if (!(snap->sens_valid & IPC_V_FREQ)) return;
    if (s_hp_have_seq && snap->seq_meas == s_hp_seq_meas) return;      /* totez mereni jako minule */
    s_hp_seq_meas = snap->seq_meas; s_hp_have_seq = 1u;
    double f = (snap->freq4_hz > 0.0) ? snap->freq4_hz : (double)snap->freq_x100000 / 100000.0;
    if (!(f > 0.0)) return;
    int16_t to = (snap->sens_valid & IPC_V_T_OCXO)  ? snap->t_ocxo_c100  : HP_EMPTY16;
    int16_t tb = (snap->sens_valid & IPC_V_T_BOARD) ? snap->t_board_c100 : HP_EMPTY16;
    uint16_t vc   = (snap->sens_valid & IPC_V_VC)   ? snap->ocxo_vc_mv : 0u;
    uint16_t vbat = (snap->sens_valid & IPC_V_VBAT) ? snap->vbat_mv    : 0u;
    hp_feed2(&s_hp, now_ms / 1000u, snap->rtc_unix, f, netsvc_freq_hz(1u, now_ms), to, tb, vc, vbat);
}

/* JSON ve stejnem tvaru jako build_log_json (datalog): [t, f, T_ocxo, T_deska, Vc, VBAT, flags, f_min, f_max]. */
static size_t build_log_json_hp(char *out, size_t out_sz, const hp_pt_t *p, int n, uint32_t span_s)
{
    jbuf_t j; jinit(&j, out, out_sz);
    jputf(&j, "{\"total\":%lu,\"n\":%d,\"scanned\":%lu,\"full_env\":true,\"src\":\"cm4\",\"p\":[",
          (unsigned long)(span_s / HP_PERIOD_S[0]), n, (unsigned long)(span_s / HP_PERIOD_S[0]));
    for (int i = 0; i < n; i++) {
        char fb[24], lo[24], hi[24];
        double f = hp_get_f(&p[i]);
        fmt_scpi_hz_d(f, fb, sizeof fb);
        fmt_scpi_hz_d(f + (double)p[i].dmin, lo, sizeof lo);
        fmt_scpi_hz_d(f + (double)p[i].dmax, hi, sizeof hi);
        jputf(&j, "%s[%lu,%s,", i ? "," : "", (unsigned long)p[i].t, fb);
        int16_t tt[2] = { p[i].to, p[i].tb };
        for (int k = 0; k < 2; k++) {
            if (tt[k] != HP_EMPTY16) {
                int neg = tt[k] < 0, v = neg ? -tt[k] : tt[k];
                jputf(&j, "%s%d.%02d,", neg ? "-" : "", v / 100, v % 100);
            } else jputf(&j, "null,");
        }
        jputf(&j, "%u,", (unsigned)p[i].vc);
        if (p[i].vbat) jputf(&j, "%u,", (unsigned)p[i].vbat); else jputf(&j, "null,");
        jputf(&j, "0,%s,%s]", lo, hi);
    }
    jputf(&j, "]}");
    return j.ovf ? 0u : j.used;
}

static size_t build_log_json(char *out, size_t out_sz)
{
    jbuf_t j; jinit(&j, out, out_sz);
    unsigned n = g_ipc.log.resp_count;
    if (n > IPC_LOG_CHUNK) n = IPC_LOG_CHUNK;
    jputf(&j, "{\"total\":%lu,\"n\":%u,\"scanned\":%lu,\"full_env\":%s,\"p\":[",
          (unsigned long)ipc_log_total(&g_ipc.log), n,
          (unsigned long)g_ipc.log.resp_scanned,
          g_ipc.log.resp_full_env ? "true" : "false");
    for (unsigned i = 0; i < n; i++) {
        const ipc_log_rec_t *r = (const ipc_log_rec_t *)&g_ipc.log.rec[i];
        char fb[24];
        if (r->freq_x100000 != 0u) fmt_scpi_hz_d((double)r->freq_x100000 / 100000.0, fb, sizeof fb);
        else { fb[0] = 'n'; fb[1] = 'u'; fb[2] = 'l'; fb[3] = 'l'; fb[4] = '\0'; }
        jputf(&j, "%s[%lu,%s,", i ? "," : "", (unsigned long)r->t_unix, fb);
        if (r->t_ocxo_c100 != (int16_t)0x8000) {
            int neg = r->t_ocxo_c100 < 0, v = neg ? -r->t_ocxo_c100 : r->t_ocxo_c100;
            jputf(&j, "%s%d.%02d,", neg ? "-" : "", v / 100, v % 100);
        } else jputf(&j, "null,");
        if (r->t_board_c100 != (int16_t)0x8000) {
            int neg = r->t_board_c100 < 0, v = neg ? -r->t_board_c100 : r->t_board_c100;
            jputf(&j, "%s%d.%02d,", neg ? "-" : "", v / 100, v % 100);
        } else jputf(&j, "null,");
        jputf(&j, "%u,", (unsigned)r->ocxo_vc_mv);
        if (r->vbat_mv != 0u && r->vbat_mv != 0x8000u) jputf(&j, "%u,", (unsigned)r->vbat_mv);
        else jputf(&j, "null,");
        jputf(&j, "%u", (unsigned)r->flags);
        /* v13: min/max obalka kmitoctu v bucketu (0 = nedostupna). */
        if (r->freq_min_x100000 != 0u && r->freq_max_x100000 != 0u) {
            char lo[24], hi[24];
            fmt_scpi_hz_d((double)r->freq_min_x100000 / 100000.0, lo, sizeof lo);
            fmt_scpi_hz_d((double)r->freq_max_x100000 / 100000.0, hi, sizeof hi);
            jputf(&j, ",%s,%s", lo, hi);
        }
        jputf(&j, "]");
    }
    jputf(&j, "]}");
    return j.ovf ? 0u : j.used;
}

/* ── v17: trvaly zaznamnik chyb (okno CHYBY na displeji, `g_ipc.errlog`).
 * Kazdy zaznam uz nese HOTOVOU vetu z CM7 (`errlog_fmt_detail`) — web NEZNA
 * vyznam `a`/`b`/`sub` pro jednotlive druhy udalosti (viz komentar u
 * `ipc_errlog_rec_t`, ipc_shared.h), jen ji zobrazi. `k` = ERRLOG_K_* (errlog.h)
 * — barvu si SPA domysli sama (2=CRASH cervene, 1/11=BOOT/CFG ztlumene, jinak amber),
 * stejna trojice jako pouziva displej. */
static size_t build_errlog_json(char *out, size_t out_sz)
{
    jbuf_t j; jinit(&j, out, out_sz);
    unsigned n = g_ipc.errlog.resp_count;
    if (n > IPC_ERRLOG_CHUNK)     n = IPC_ERRLOG_CHUNK;
    if (n > HTTPD_ERRLOG_MAX_PTS) n = HTTPD_ERRLOG_MAX_PTS;
    jputf(&j, "{\"total\":%u,\"dropped\":%u,\"n\":%u,\"e\":[",
          (unsigned)g_ipc.errlog.resp_total, (unsigned)g_ipc.errlog.resp_dropped, n);
    for (unsigned i = 0; i < n; i++) {
        const ipc_errlog_rec_t *r = (const ipc_errlog_rec_t *)&g_ipc.errlog.rec[i];
        /* `tag` nemusi byt 0-terminovany (viz errlog.h) — kopie pro %s. */
        char tag[IPC_ERRLOG_TAG_LEN + 1];
        memcpy(tag, r->tag, IPC_ERRLOG_TAG_LEN);
        tag[IPC_ERRLOG_TAG_LEN] = '\0';
        jputf(&j, "%s{\"u\":%lu,\"t\":%lu,\"k\":%u,\"g\":\"%s\",\"x\":\"%s\",\"r\":%u}",
              i ? "," : "", (unsigned long)r->uptime_s, (unsigned long)r->t_unix,
              (unsigned)r->kind, tag, r->text, (unsigned)r->repeat);
    }
    jputf(&j, "]}");
    return j.ovf ? 0u : j.used;
}

/* uint64 -> desitkovy retezec (newlib-nano neumi %llu). `o` >= 21 B. */
static void u64dec(char *o, uint64_t v)
{
    char t[21]; unsigned n = 0;
    do { t[n++] = (char)('0' + (unsigned)(v % 10u)); v /= 10u; } while (v != 0u && n < sizeof t);
    for (unsigned i = 0; i < n; i++) o[i] = t[n - 1u - i];
    o[n] = '\0';
}

/* ── v26: surova mereni ze sdram_log (`g_ipc.raw`, STATUS #308 E). Kazde mereni prave jednou:
 * `r` = [seq, t_ms, f_uhz, flags] chronologicky od absolutniho indexu `first`; klient se pta dal
 * s `from = first + n` a `epoch` z odpovedi. `f_uhz` je kmitocet kanalu A v µHz (cele cislo,
 * presne — < 2^53 az do ~9 GHz, takze ho JS i PowerShell ctou bez ztraty). */
static size_t build_raw_json(char *out, size_t out_sz)
{
    jbuf_t j; jinit(&j, out, out_sz);
    unsigned n = g_ipc.raw.resp_count;
    if (n > IPC_RAW_CHUNK) n = IPC_RAW_CHUNK;
    uint8_t fl = g_ipc.raw.resp_flags;
    char g[21];
    u64dec(g, g_ipc.raw.resp_gate_ns);
    jputf(&j, "{\"ready\":%u,\"epoch\":%lu,\"head\":%lu,\"oldest\":%lu,\"first\":%lu,\"n\":%u,\"gate_ns\":%s,"
              "\"sim\":%u,\"trunc\":%u,\"newep\":%u,\"r\":[",
          (fl & IPC_RAW_F_READY) ? 1u : 0u, (unsigned long)g_ipc.raw.resp_epoch,
          (unsigned long)g_ipc.raw.resp_head, (unsigned long)g_ipc.raw.resp_oldest,
          (unsigned long)g_ipc.raw.resp_first, n, g,
          (fl & IPC_RAW_F_SIM) ? 1u : 0u, (fl & IPC_RAW_F_TRUNC) ? 1u : 0u, (fl & IPC_RAW_F_NEWEP) ? 1u : 0u);
    for (unsigned i = 0; i < n; i++) {
        const ipc_raw_rec_t *r = (const ipc_raw_rec_t *)&g_ipc.raw.rec[i];
        char f[21];
        u64dec(f, r->fa_uhz);
        jputf(&j, "%s[%lu,%lu,%s,%lu]", i ? "," : "", (unsigned long)r->seq, (unsigned long)r->t_ms,
              f, (unsigned long)r->flags);
    }
    jputf(&j, "]}");
    return j.ovf ? 0u : j.used;
}

/* Precte cele cislo z query stringu: `?...&key=NNN...`. @return hodnota nebo `def`. */
static long qparam(const char *path, const char *key, long def)
{
    const char *q = strchr(path, '?');
    if (q == NULL) return def;
    size_t klen = strlen(key);
    for (const char *p = q + 1; *p; ) {
        if (strncmp(p, key, klen) == 0 && p[klen] == '=')
            return atol(p + klen + 1);
        const char *amp = strchr(p, '&');
        if (amp == NULL) break;
        p = amp + 1;
    }
    return def;
}

/* Cesta zacina danym prefixem (pred pripadnym '?')? */
static int path_is(const char *path, const char *base)
{
    size_t bl = strlen(base);
    return strncmp(path, base, bl) == 0 && (path[bl] == '\0' || path[bl] == '?');
}

/* ── SPA: HTML+CSS+JS jako gzip pole ve flash. ──────────────────────────────
 * Zdroj je web/index.html (bezny HTML, bez omezeni na uvozovky); sestavuje ho
 * `python tools/spa/build_spa.py` do spa_data.h (generovano, needitovat).
 * Prohlizec dostane gzip tok s `Content-Encoding: gzip`. */

/* ── Odesilaci fronta (hlavicka + telo po kouscich pres tcp_sent). ───────────── */

/* 🔴 Uvolneni slotu: NEJDRIV odregistrovat callbacky, teprve pak zavrit
 * (audit F-0057). `tcp_close` pcb NEZRUSI — necha ho v `tcp_active_pcbs` ve
 * stavu FIN_WAIT_1/2 (az `TCP_FIN_WAIT_TIMEOUT` = 20 s, plus retransmise
 * `TCP_MAXRTX` = 12) i s `callback_arg`, ktery porad ukazuje na TENHLE slot.
 * Jenze `c->pcb = NULL` uz znamena „slot volny", takze `conn_alloc` ho hned
 * prideli NOVEMU spojeni — a pozdni `on_err` (RST po zavreni je u prohlizecu
 * bezny) nebo `on_poll` by pak zabily cizi, ziveho klienta.
 * Vzor je prevzaty z `on_poll`, ktery to delal spravne uz drive.
 * ⚠️ Navratovou hodnotu `tcp_close` zamerne nekontrolujeme: pri ERR_MEM si lwIP
 * sam nastavi `TF_CLOSEPEND` a dozavre z `tcp_tmr` (tcp.c:449-457), takze uz
 * neni co delat — a pcb na nas v tu chvili nemuze sahnout (arg je NULL). */
static void conn_free(http_conn_t *c);

static void conn_detach(struct tcp_pcb *pcb)
{
    tcp_arg(pcb, NULL);
    tcp_recv(pcb, NULL);
    tcp_sent(pcb, NULL);
    tcp_err(pcb, NULL);
    tcp_poll(pcb, NULL, 0);
}

static void conn_close(http_conn_t *c)
{
    struct tcp_pcb *pcb = c->pcb;
    conn_free(c);                        /* slot je volny az PO odregistraci nize */
    if (pcb == NULL) return;
    conn_detach(pcb);
    (void)tcp_close(pcb);
}

/* Tvrde zruseni (RST) — pouziva se tam, kde uz protejsek neodpovida. */
static void conn_abort(http_conn_t *c)
{
    struct tcp_pcb *pcb = c->pcb;
    conn_free(c);
    if (pcb == NULL) return;
    conn_detach(pcb);
    tcp_abort(pcb);
}

static void pump_send(http_conn_t *c)
{
    if (c->pcb == NULL) return;

    while (c->hdr_sent < c->hdr_len) {
        u16_t avail = tcp_sndbuf(c->pcb);
        if (avail == 0) return;
        size_t remain = c->hdr_len - c->hdr_sent;
        u16_t chunk = (remain < avail) ? (u16_t)remain : avail;
        if (tcp_write(c->pcb, c->hdr + c->hdr_sent, chunk, TCP_WRITE_FLAG_COPY) != ERR_OK) { tcp_output(c->pcb); return; }
        c->hdr_sent += chunk;
        tcp_output(c->pcb);
    }
    while (c->body_ptr != NULL && c->body_sent < c->body_len) {
        u16_t avail = tcp_sndbuf(c->pcb);
        if (avail == 0) return;
        size_t remain = c->body_len - c->body_sent;
        u16_t chunk = (remain < avail) ? (u16_t)remain : avail;
        if (tcp_write(c->pcb, c->body_ptr + c->body_sent, chunk, TCP_WRITE_FLAG_COPY) != ERR_OK) { tcp_output(c->pcb); return; }
        c->body_sent += chunk;
        tcp_output(c->pcb);
    }
    /* Vse zafronteovano (nemusi byt jeste ACKnuto) -> Connection: close muze
     * dobehnout, lwIP zbytek doruci pred FIN. */
    conn_close(c);
}

/* 🔴 `snprintf` vraci delku, kterou by POTREBOVAL, ne kolik zapsal. Brat ji jako
 * `hdr_len` bez orezu znamena, ze pri hlavicce delsi nez `HTTPD_HDRBUF_MAX` by
 * `pump_send` cetl ZA konec `c->hdr` a odeslal klientovi obsah sousednich poli
 * struktury — tedy `body_ptr` a kus predchoziho tela (audit F-0058).
 * Dnes je nejdelsi hlavicka SPA 200 OK = 141 B ze 160, takze to NENI dosazitelne;
 * je to pojistka pro pristi pridanou hlavicku, ktera by se do rezervy 19 B nevesla.
 * ⚠️ Vsechna ctyri mista, kde hlavicka vznika, musi jit TUDY. */
static void hdr_set(http_conn_t *c, int hn)
{
    size_t n = (hn > 0) ? (size_t)hn : 0u;
    if (n >= sizeof c->hdr) n = sizeof(c->hdr) - 1u;    /* orez, ne cteni za koncem */
    c->hdr_len  = n;
    c->hdr_sent = 0;
}

static void queue_response(http_conn_t *c, int code, const char *code_str,
                            const char *content_type, const char *body, size_t body_len)
{
    int hn = snprintf(c->hdr, sizeof c->hdr,
        "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %u\r\nConnection: close\r\n\r\n",
        code, code_str, content_type, (unsigned)body_len);
    hdr_set(c, hn);
    c->body_ptr = body; c->body_len = body_len; c->body_sent = 0;
    pump_send(c);
}
static void queue_text(http_conn_t *c, int code, const char *code_str, const char *text)
{
    queue_response(c, code, code_str, "text/plain", text, strlen(text));
}

/* ── Cache SPA ────────────────────────────────────────────────────────────────
 * ETag = hash obsahu web/index.html (spa_data.h, SPA_ETAG_STR): zmeni se prave
 * tehdy, kdyz se zmenila stranka, takze po flashi prohlizec spolehlive natahne
 * novou verzi a jinak dostane 304. `no-cache` (ne `no-store`): prohlizec smi mit
 * kopii, ale MUSI se zeptat. */
static const char SPA_ETAG[] = SPA_ETAG_STR;

static void queue_spa(http_conn_t *c, const http_req_t *r)
{
    if (r->inm[0] != '\0' && strcmp(r->inm, SPA_ETAG) == 0) {
        int hn = snprintf(c->hdr, sizeof c->hdr,
            "HTTP/1.1 304 Not Modified\r\nETag: %s\r\n"
            "Cache-Control: no-cache\r\nConnection: close\r\n\r\n", SPA_ETAG);
        hdr_set(c, hn);
        c->body_ptr = NULL; c->body_len = 0; c->body_sent = 0;
        pump_send(c);
        return;
    }
    int hn = snprintf(c->hdr, sizeof c->hdr,
        "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Encoding: gzip\r\n"
        "Vary: Accept-Encoding\r\nContent-Length: %u\r\n"
        "ETag: %s\r\nCache-Control: no-cache\r\nConnection: close\r\n\r\n",
        (unsigned)SPA_GZ_LEN, SPA_ETAG);
    hdr_set(c, hn);
    c->body_ptr = (const char *)SPA_GZ; c->body_len = SPA_GZ_LEN; c->body_sent = 0;
    pump_send(c);
}

/* ── v12 (#3): SSE (Server-Sent Events) — drzene spojeni, push pri novem mereni ── */
static uint32_t s_log_gen;   /* generace pozadavku na datalog (handshake s CM7) */
static uint32_t s_errlog_gen; /* v17: generace pozadavku na errlog (handshake s CM7) */
static uint32_t s_raw_gen;    /* v26: generace pozadavku na surova mereni (handshake s CM7) */

/* Dosle nedoposlanou SSE hlavicku (mala, obvykle projde napoprve). */
static void sse_finish_hdr(http_conn_t *c)
{
    if (c->pcb == NULL) return;
    while (c->hdr_sent < c->hdr_len) {
        u16_t avail = tcp_sndbuf(c->pcb);
        if (avail == 0) return;
        size_t remain = c->hdr_len - c->hdr_sent;
        u16_t chunk = (remain < avail) ? (u16_t)remain : avail;
        if (tcp_write(c->pcb, c->hdr + c->hdr_sent, chunk, TCP_WRITE_FLAG_COPY) != ERR_OK) return;
        c->hdr_sent += chunk;
    }
    tcp_output(c->pcb);
}

/* Zacne SSE stream: hlavicka bez Content-Length, spojeni zustane otevrene. */
static void sse_start(http_conn_t *c)
{
    int hn = snprintf(c->hdr, sizeof c->hdr,
        "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
        "Cache-Control: no-cache\r\nConnection: keep-alive\r\n\r\n");
    hdr_set(c, hn);
    c->body_ptr = NULL; c->body_len = 0; c->body_sent = 0;
    c->mode = HCONN_SSE; c->sse_seq = 0xFFFFFFFFu; c->defer_ms = HAL_GetTick();
    sse_finish_hdr(c);
}

/* Odesle jednu SSE udalost `data: <json>\n\n`. Best-effort: kdyz neni misto ve
 * sndbuf, tuhle udalost preskoci (dalsi za chvili). NEzavira spojeni. */
static void sse_push(http_conn_t *c, const char *json, size_t len)
{
    if (c->pcb == NULL || c->hdr_sent < c->hdr_len) return;
    if (tcp_sndbuf(c->pcb) < (u16_t)(len + 8u)) return;
    /* 🔴 Navratove hodnoty se KONTROLUJI (audit F-0059). Komentar u timeoutu nize
     * tvrdil, ze mrtvy SSE klient se pozna prave chybou `tcp_write` — jenze se
     * vsechny tri zahazovaly, takze ta obrana neexistovala.
     * Misto ve `sndbuf` je overene vyse pro vsechny tri kusy naraz, takze ERR_MEM
     * uprostred nemuze nastat; cokoli jineho nez ERR_OK znamena rozbite spojeni. */
    err_t e = tcp_write(c->pcb, "data: ", 6, TCP_WRITE_FLAG_COPY | TCP_WRITE_FLAG_MORE);
    if (e == ERR_OK) e = tcp_write(c->pcb, json, (u16_t)len, TCP_WRITE_FLAG_COPY | TCP_WRITE_FLAG_MORE);
    if (e == ERR_OK) e = tcp_write(c->pcb, "\n\n", 2, TCP_WRITE_FLAG_COPY);
    if (e != ERR_OK) { conn_abort(c); return; }
    tcp_output(c->pcb);
}

/* Periodicka obsluha odlozenych/drzenych spojeni. Throttle ~20 Hz (staci pro
 * latenci mereni ~4/s i timeout datalogu 2 s), aby smycka CM4 nebyla zbytecne
 * zatezovana ctenim snapshotu tisickrat za sekundu. */
void httpd_min_poll(void)
{
    static uint32_t s_next_ms;
    uint32_t now = HAL_GetTick();
    if ((int32_t)(now - s_next_ms) < 0) return;
    s_next_ms = now + 50u;

    for (unsigned i = 0; i < HTTPD_MAX_CONN; i++) {
        http_conn_t *c = &s_hconn[i];
        if (c->pcb == NULL) continue;

        if (c->mode == HCONN_LOG) {
            if (g_ipc.log.resp_gen == c->defer_gen) {            /* CM7 naplnil data */
                size_t n = build_log_json(c->bodybuf, sizeof c->bodybuf);
                c->mode = HCONN_NORMAL;
                /* 🔑 n == 0 = odpoved se nevesla do `bodybuf`. Radeji cistá chyba nez
                 * useknuty JSON — ten by klient hlasil jako poruchu datalogu (F-0056). */
                if (n == 0) queue_text(c, 503, "Service Unavailable", "odpoved se nevesla do bufferu\n");
                else        queue_response(c, 200, "OK", "application/json", c->bodybuf, n);
            } else if ((int32_t)(now - c->defer_ms) >= 0) {      /* timeout */
                c->mode = HCONN_NORMAL;
                queue_text(c, 504, "Gateway Timeout", "datalog (CM7) neodpovedel\n");
            }
        } else if (c->mode == HCONN_ERRLOG) {
            if (g_ipc.errlog.resp_gen == c->defer_gen) {          /* CM7 naplnil data */
                size_t n = build_errlog_json(c->bodybuf, sizeof c->bodybuf);
                c->mode = HCONN_NORMAL;
                if (n == 0) queue_text(c, 503, "Service Unavailable", "odpoved se nevesla do bufferu\n");
                else        queue_response(c, 200, "OK", "application/json", c->bodybuf, n);
            } else if ((int32_t)(now - c->defer_ms) >= 0) {      /* timeout */
                c->mode = HCONN_NORMAL;
                queue_text(c, 504, "Gateway Timeout", "errlog (CM7) neodpovedel\n");
            }
        } else if (c->mode == HCONN_RAW) {
            if (g_ipc.raw.resp_gen == c->defer_gen) {             /* CM7 naplnil data */
                size_t n = build_raw_json(c->bodybuf, sizeof c->bodybuf);
                c->mode = HCONN_NORMAL;
                if (n == 0) queue_text(c, 503, "Service Unavailable", "odpoved se nevesla do bufferu\n");
                else        queue_response(c, 200, "OK", "application/json", c->bodybuf, n);
            } else if ((int32_t)(now - c->defer_ms) >= 0) {      /* timeout */
                c->mode = HCONN_NORMAL;
                queue_text(c, 504, "Gateway Timeout", "raw (CM7) neodpovedel\n");
            }
        } else if (c->mode == HCONN_SSE) {
            sse_finish_hdr(c);
            ipc_snapshot_t snap;
            if (!(ipc_cm4_ready() && ipc_cm4_cm7_alive(now) && ipc_cm4_read(&snap))) continue;
            if (snap.seq_meas != c->sse_seq || (int32_t)(now - c->defer_ms) >= 1000) {
                size_t n = build_state_json(c->bodybuf, sizeof c->bodybuf, &snap);
                if (n) { sse_push(c, c->bodybuf, n); c->sse_seq = snap.seq_meas; c->defer_ms = now; }
            }
        }
    }
}

/* Zpracuje kompletni pozadavek (hlavicky + pripadne cele telo uz v bufferu). */
/* ── GET /metrics: textovy vystup pro Prometheus (web faze 5, 2026-12-15) ─────────────────────────────
 * Jen cteni, bez autorizace (stejne jako /api/state). Hodnoty ze stejneho snapshotu a stejnych poli jako JSON;
 * neplatna veliciny (bit `valid` nula) se NEVYPISE (Prometheus ma radsi chybejici radek nez nulu).
 * Bez `%f` (nano.specs): desetinna cisla se skladaji z celych casti. */
static void metric_c100(jbuf_t *j, const char *name, uint32_t valid_bit, int16_t c100)
{
    if (!valid_bit) return;
    int neg = (c100 < 0); int v = neg ? -c100 : c100;
    jputf(j, "# TYPE %s gauge\n%s %s%d.%02d\n", name, name, neg ? "-" : "", v / 100, v % 100);
}
static void metric_u(jbuf_t *j, const char *name, uint32_t valid_bit, unsigned long v)
{
    if (!valid_bit) return;
    jputf(j, "# TYPE %s gauge\n%s %lu\n", name, name, v);
}
static size_t build_metrics_text(char *out, size_t out_sz, const ipc_snapshot_t *snap)
{
    scpi_src_t s;
    if (!ipc_scpi_src_from_snap(&s, snap)) return 0;
    jbuf_t j; jinit(&j, out, out_sz);
    if (s.valid & SCPI_V_FREQ) {
        const uint64_t x = s.freq4_x100000;
        jputf(&j, "# TYPE gpsdo_frequency_hz gauge\ngpsdo_frequency_hz %lu.%05lu\n",
              (unsigned long)(x / 100000ull), (unsigned long)(x % 100000ull));
    }
    metric_u(&j, "gpsdo_gate_ns", s.valid & SCPI_V_FRAME, (unsigned long)s.gate_ns);
    metric_c100(&j, "gpsdo_temp_ocxo_celsius",  s.valid & SCPI_V_T_OCXO,  s.t_ocxo_c100);
    metric_c100(&j, "gpsdo_temp_board_celsius", s.valid & SCPI_V_T_BOARD, s.t_board_c100);
    metric_c100(&j, "gpsdo_temp_mcu_celsius",   s.valid & SCPI_V_T_MCU,   s.t_mcu_c100);
    metric_c100(&j, "gpsdo_temp_fpga_celsius",  s.valid & SCPI_V_T_FPGA,  s.t_fpga_c100);
    metric_u(&j, "gpsdo_ocxo_vc_millivolts", s.valid & SCPI_V_VC, (unsigned long)s.ocxo_vc_mv);
    metric_u(&j, "gpsdo_rf_millivolts",      s.valid & SCPI_V_RF, (unsigned long)s.rf_mv);
    jputf(&j, "# TYPE gpsdo_uptime_seconds counter\ngpsdo_uptime_seconds %lu\n", (unsigned long)s.uptime_s);
    {   /* blok smycky GPSDO: seqlock jako v build_state_json */
        ipc_gpsdo_t gd;
        for (int t = 0; t < 8; t++) {
            uint32_t g1 = g_ipc.gpsdo.gen;
            __DMB();
            gd = *(const ipc_gpsdo_t *)&g_ipc.gpsdo;
            __DMB();
            if (!(g1 & 1u) && g1 == g_ipc.gpsdo.gen) break;
        }
        jputf(&j, "# HELP gpsdo_loop_state 0 OFF, 1 WAIT, 2 FLL, 3 LOCK, 4 HOLD\n# TYPE gpsdo_loop_state gauge\ngpsdo_loop_state %u\n", (unsigned)gd.state);
        jputf(&j, "# TYPE gpsdo_locked gauge\ngpsdo_locked %u\n", (unsigned)gd.locked);
        jputf(&j, "# HELP gpsdo_fractional_offset_ppt odhad relativni odchylky OCXO x 1e12\n# TYPE gpsdo_fractional_offset_ppt gauge\ngpsdo_fractional_offset_ppt %ld\n", (long)gd.y_e12);
        jputf(&j, "# TYPE gpsdo_phase_error_ns gauge\ngpsdo_phase_error_ns %ld\n", (long)gd.x_ns);
        jputf(&j, "# TYPE gpsdo_pps_accepted_total counter\ngpsdo_pps_accepted_total %lu\n", (unsigned long)gd.pps_ok);
        jputf(&j, "# TYPE gpsdo_pps_rejected_total counter\ngpsdo_pps_rejected_total %lu\n", (unsigned long)gd.pps_rej);
    }
    {   unsigned n = g_ipc.ext.ntask; if (n > IPC_EXT_TASKS) n = IPC_EXT_TASKS;
        if (n) jputf(&j, "# TYPE gpsdo_task_cpu_percent gauge\n");
        for (unsigned i = 0; i < n; i++) {
            char nm[12]; memcpy(nm, (const void *)g_ipc.ext.task[i].name, sizeof nm); nm[sizeof nm - 1u] = '\0';
            for (unsigned q = 0; nm[q]; q++) if (nm[q] == '"' || nm[q] == '\\') nm[q] = '_';
            jputf(&j, "gpsdo_task_cpu_percent{task=\"%s\"} %u\n", nm, (unsigned)g_ipc.ext.task[i].cpu_pct);
        }
        if (n) jputf(&j, "# TYPE gpsdo_task_stack_free_words gauge\n");
        for (unsigned i = 0; i < n; i++) {
            char nm[12]; memcpy(nm, (const void *)g_ipc.ext.task[i].name, sizeof nm); nm[sizeof nm - 1u] = '\0';
            for (unsigned q = 0; nm[q]; q++) if (nm[q] == '"' || nm[q] == '\\') nm[q] = '_';
            jputf(&j, "gpsdo_task_stack_free_words{task=\"%s\"} %u\n", nm, (unsigned)g_ipc.ext.task[i].stack_free_w);
        }
        if (n) jputf(&j, "gpsdo_task_stack_free_words{task=\"CM4\"} %u\n", (unsigned)g_ipc.ext.cm4_stk_free_w);
    }
    return j.ovf ? 0u : j.used;
}

/* ── GET /api/sys (v33): verze obou jader + bitstreamu, zatizeni a volny zasobnik tasku CM7 ────────────── */
static void jstr_esc(jbuf_t *j, const volatile char *s, size_t cap)
{
    jputf(j, "\"");
    for (size_t i = 0; i < cap && s[i]; i++) {
        char ch = s[i];
        if (ch == '"' || ch == '\\' || (unsigned char)ch < 0x20u || (unsigned char)ch > 0x7Eu) ch = '_';
        jputf(j, "%c", ch);
    }
    jputf(j, "\"");
}
static size_t build_sys_json(char *out, size_t out_sz)
{
    jbuf_t j; jinit(&j, out, out_sz);
    jputf(&j, "{\"cm7\":");   jstr_esc(&j, g_ipc.ext.cm7_ver, sizeof g_ipc.ext.cm7_ver);
    jputf(&j, ",\"cm4\":");   jstr_esc(&j, g_ipc.ext.cm4_ver, sizeof g_ipc.ext.cm4_ver);
    jputf(&j, ",\"fpga_build\":"); jstr_esc(&j, g_ipc.ext.fpga_build, sizeof g_ipc.ext.fpga_build);
    jputf(&j, ",\"fpga_fw\":%u,\"fpga_caps\":%u,\"ipc\":%u,\"tasks\":[",
          (unsigned)g_ipc.ext.fpga_fw, (unsigned)g_ipc.ext.fpga_caps, (unsigned)IPC_VERSION);
    unsigned n = g_ipc.ext.ntask; if (n > IPC_EXT_TASKS) n = IPC_EXT_TASKS;
    for (unsigned i = 0; i < n; i++) {
        jputf(&j, "%s{\"n\":", i ? "," : "");
        jstr_esc(&j, g_ipc.ext.task[i].name, sizeof g_ipc.ext.task[i].name);
        jputf(&j, ",\"cpu\":%u,\"stk\":%u}", (unsigned)g_ipc.ext.task[i].cpu_pct, (unsigned)g_ipc.ext.task[i].stack_free_w);
    }
    jputf(&j, "%s{\"n\":\"CM4 (sit)\",\"cpu\":%u,\"stk\":%u}]}", n ? "," : "",      /* CM4 nema RTOS: cele jadro jako jedna polozka */
          (unsigned)g_ipc.cm4.cm4_cpu_pct, (unsigned)g_ipc.ext.cm4_stk_free_w);
    return j.ovf ? 0u : j.used;
}

static void dispatch(http_conn_t *c, const http_req_t *r)
{
    if (strcmp(r->method, "GET") == 0 && strcmp(r->path, "/") == 0) {
        queue_spa(c, r);   /* s ETag/304 — SPA ma ~62 kB, netahat ji pri kazdem reloadu */
        return;
    }
    if (strcmp(r->method, "GET") == 0 && strcmp(r->path, "/api/state") == 0) {
        ipc_snapshot_t snap;
        int have = ipc_cm4_ready() && ipc_cm4_cm7_alive(HAL_GetTick()) && ipc_cm4_read(&snap);
        size_t n = have ? build_state_json(c->bodybuf, sizeof c->bodybuf, &snap) : 0u;
        if (n == 0) { queue_text(c, 503, "Service Unavailable", "CM7 unreachable\n"); return; }
        queue_response(c, 200, "OK", "application/json", c->bodybuf, n);
        return;
    }
    if (strcmp(r->method, "GET") == 0 && strcmp(r->path, "/api/sys") == 0) {
        size_t n = build_sys_json(c->bodybuf, sizeof c->bodybuf);
        if (n == 0) { queue_text(c, 503, "Service Unavailable", "buffer\n"); return; }
        queue_response(c, 200, "OK", "application/json", c->bodybuf, n);
        return;
    }
    if (strcmp(r->method, "GET") == 0 && strcmp(r->path, "/metrics") == 0) {
        ipc_snapshot_t snap;
        int have = ipc_cm4_ready() && ipc_cm4_cm7_alive(HAL_GetTick()) && ipc_cm4_read(&snap);
        size_t n = have ? build_metrics_text(c->bodybuf, sizeof c->bodybuf, &snap) : 0u;
        if (n == 0) { queue_text(c, 503, "Service Unavailable", "CM7 unreachable\n"); return; }
        queue_response(c, 200, "OK", "text/plain; version=0.0.4", c->bodybuf, n);
        return;
    }
    if (strcmp(r->method, "POST") == 0 && strcmp(r->path, "/api/scpi") == 0) {
        if (r->content_length < 0 || (size_t)r->content_length > HTTPD_BODY_MAX) {
            queue_text(c, 411, "Length Required", "missing/oversized Content-Length\n");
            return;
        }
        size_t avail = c->rxlen - r->header_len;
        if (avail < (size_t)r->content_length) {
            /* ⚠️ Dnes NEDOSAZITELNE — `on_recv` na cele telo ceka uz PRED tim, nez
             * nastavi `c->dispatched` (viz tamni kontrola `content_length`), a delsi
             * telo nez `HTTPD_BODY_MAX` odchyti 411 vyse. Je to pojistka pro pripad,
             * ze by se poradi v `on_recv` zmenilo (audit F-0062).
             * 🔑 A MUSI odpovedet, ne mlcet: `dispatched` je uz nastaveno, takze dalsi
             * data se zahodi a klient by jinak cekal az do 15s timeoutu. */
            queue_text(c, 400, "Bad Request", "neuplne telo pozadavku\n");
            return;
        }

        char line[HTTPD_BODY_MAX + 1u];
        size_t n = (size_t)r->content_length;
        memcpy(line, c->rxbuf + r->header_len, n);
        while (n > 0 && (line[n-1] == '\n' || line[n-1] == '\r')) n--;   /* orizni EOL */
        line[n] = '\0';

        ipc_snapshot_t snap;
        int have = ipc_cm4_ready() && ipc_cm4_cm7_alive(HAL_GetTick()) && ipc_cm4_read(&snap);
        scpi_src_t src;
        if (have) ipc_scpi_src_from_snap(&src, &snap); else memset(&src, 0, sizeof src);
        src.read_log = NULL;
        /* W0+W5: zapis pusti jen kdyz je ovladani povolene A soucasne sedi
         * jmeno+heslo (viz komentar u check_auth — TCP 5025 ma jen prvni podminku). */
        /* F-0315: web_ctrl_en == 2 = uzivatel vypnul heslo v okne PRISTUP -> staci povoleni.
         * F-0316: a vzdy hlavicka X-GPSDO (posila ji SPA) -- bez ni jde o pozadavek, ktery mohla poslat cizi webova stranka
         * (`text/plain` POST je "simple request" bez preflightu); cteni projde, zapis -203. Heslo se pak ani nezkousi,
         * takze cizi stranka nemuze ani rozbehnout zamek F-0310. */
        src.set_cfg = (have && r->xg && snap.web_ctrl_en && (snap.web_ctrl_en == 2u || check_auth_guarded(r, &snap))) ? ipc_scpi_set_cfg : NULL;
        /* ⚠️ Kdyz snapshot MAME, ale zapis je presto zakazany, je to OCHRANA, ne
         * chybejici data -> parser vrati `-203 Command protected` misto -230.
         * Bez toho hlaseni posilalo uzivatele hledat HW poruchu (STATUS #130). */
        src.ctrl_locked = (have && src.set_cfg == NULL) ? 1u : 0u;

        static scpi_ctx_t ctx;              /* jednorazova zprava/spojeni -> staci sdilena */
        scpi_ctx_init(&ctx);
        size_t rn = scpi_process_ctx(&ctx, &src, line, c->bodybuf, sizeof c->bodybuf - 1u);
        if (rn > 0 && rn < sizeof(c->bodybuf) - 1u) { c->bodybuf[rn++] = '\n'; }
        queue_response(c, 200, "OK", "text/plain", c->bodybuf, rn);
        return;
    }
    /* v34: LXI identifikace (LXI Device Specification, kap. Identification). MDNS sluzba `_lxi._tcp` na ni odkazuje; nastroje
     * LXI Discovery Tool / Keysight Connection Expert ji cti. Jen cteni, bez autorizace (jako /api/state). */
    if (strcmp(r->method, "GET") == 0 && strcmp(r->path, "/lxi/identification") == 0) {
        jbuf_t j; jinit(&j, c->bodybuf, sizeof c->bodybuf);
        const uint32_t ip = lwip_app_ip();
        jputf(&j, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<LXIDevice xmlns=\"http://www.lxistandard.org/InstrumentIdentification/1.0\" "
                  "xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\" "
                  "xsi:schemaLocation=\"http://www.lxistandard.org/InstrumentIdentification/1.0 http://" "www.lxistandard.org/schemas/InstrumentIdentification/1.0/LXIIdentification.xsd\">\n"
                  "<Manufacturer>OK2HAZ</Manufacturer>\n<Model>GPSDO-FPGA citac</Model>\n<SerialNumber>0001</SerialNumber>\n"
                  "<FirmwareRevision>");
        for (size_t i = 0; i < sizeof g_ipc.ext.cm7_ver && g_ipc.ext.cm7_ver[i]; i++) {
            char ch = g_ipc.ext.cm7_ver[i];
            if (ch == '<' || ch == '>' || ch == '&' || (unsigned char)ch < 0x20u || (unsigned char)ch > 0x7Eu) ch = '_';
            jputf(&j, "%c", ch);
        }
        jputf(&j, "</FirmwareRevision>\n<ManufacturerDescription>GPSDO a dvoukanalovy reciprocni citac</ManufacturerDescription>\n"
                  "<HomepageURL>http://gpsdo.local/</HomepageURL>\n<DriverURL>http://gpsdo.local/</DriverURL>\n"
                  "<IPAddress>%u.%u.%u.%u</IPAddress>\n<Interface InterfaceType=\"LXI\" IPType=\"IPv4\" xsi:type=\"NetworkInformation\">\n"
                  "<InstrumentAddressString>TCPIP::%u.%u.%u.%u::5025::SOCKET</InstrumentAddressString>\n</Interface>\n"
                  "<LXIVersion>1.5</LXIVersion>\n</LXIDevice>\n",
              (unsigned)(ip & 255u), (unsigned)((ip >> 8) & 255u), (unsigned)((ip >> 16) & 255u), (unsigned)(ip >> 24),
              (unsigned)(ip & 255u), (unsigned)((ip >> 8) & 255u), (unsigned)((ip >> 16) & 255u), (unsigned)(ip >> 24));
        if (j.ovf) { queue_text(c, 503, "Service Unavailable", "buffer\n"); return; }
        queue_response(c, 200, "OK", "text/xml", c->bodybuf, j.used);
        return;
    }
    /* v34: stav sitovych sluzeb CM4 (bez tajemstvi: heslo MQTT/webu se nikdy nevraci). */
    if (strcmp(r->method, "GET") == 0 && strcmp(r->path, "/api/net") == 0) {
        const volatile ipc_netst_t *n = &g_ipc.netst;
        jbuf_t j; jinit(&j, c->bodybuf, sizeof c->bodybuf);
        jputf(&j, "{\"flags\":%u,\"dhcp\":%u,\"static_ok\":%u,\"ntp_offset_ms\":%d,\"telnet\":{\"on\":%u,\"sess\":%lu,\"authfail\":%lu},"
                  "\"ntp\":{\"req\":%lu,\"ok\":%lu,\"synced\":%u},\"influx\":{\"ok\":%lu,\"err\":%lu,\"period\":%u},"
                  "\"syslog\":{\"ok\":%lu,\"err\":%lu,\"evt\":%lu,\"drop\":%lu},\"mqtt\":{\"state\":%u,\"pub\":%lu,\"conn\":%lu,\"err\":%lu,\"period\":%u},"
                  "\"bb\":{\"cur\":%u,\"prev\":%u,\"boot\":%u},\"cm4_stack_free\":%u}",
              (unsigned)g_ipc.netcfg.flags, (unsigned)g_ipc.netcfg.dhcp, (unsigned)n->static_ok, (int)g_ipc.netcfg.ntp_offset_ms,
              (unsigned)n->telnet_on, (unsigned long)n->telnet_sess, (unsigned long)n->telnet_authfail,
              (unsigned long)n->ntp_req, (unsigned long)n->ntp_ok, (unsigned)g_ipc.tm.valid,
              (unsigned long)n->influx_ok, (unsigned long)n->influx_err, (unsigned)g_ipc.netcfg.influx.period_s,
              (unsigned long)n->syslog_ok, (unsigned long)n->syslog_err, (unsigned long)n->evt_taken, (unsigned long)g_ipc.evt.dropped,
              (unsigned)n->mqtt_state, (unsigned long)n->mqtt_pub, (unsigned long)n->mqtt_conn, (unsigned long)n->mqtt_err,
              (unsigned)g_ipc.netcfg.mqtt.period_s, (unsigned)n->bb_cur, (unsigned)n->bb_prev, netsvc_bb_boot(0), (unsigned)netsvc_stack_free());
        if (j.ovf) { queue_text(c, 503, "Service Unavailable", "buffer\n"); return; }
        queue_response(c, 200, "OK", "application/json", c->bodybuf, j.used);
        return;
    }
    /* v34: cerna skrinka CM4 -- vzorky po 2 s, tento beh (set=cur) a predchozi beh pred resetem (set=prev), od nejnovejsiho.
     * Radek = [up_s, unix, freq_hz, freq_mhz, t_ocxo_c100, t_board_c100, vc_mv, y_ppt, flags, sats, gpsdo_state, cpu7, cpu4, freq_b_hz, freq_b_mhz (-1 = kanal B nebyl mereny)]. */
    if (strcmp(r->method, "GET") == 0 && path_is(r->path, "/api/bb")) {
        int set = (qparam(r->path, "set", 0) != 0) ? 1 : 0;
        long n = qparam(r->path, "n", 32); if (n < 1) n = 1; if (n > 32) n = 32;
        long from = qparam(r->path, "from", 0); if (from < 0) from = 0;
        unsigned total = 0;
        (void)netsvc_bb_get(set, 0, &total);
        jbuf_t j; jinit(&j, c->bodybuf, sizeof c->bodybuf);
        jputf(&j, "{\"set\":%d,\"boot\":%u,\"total\":%u,\"from\":%ld,\"period_s\":2,\"r\":[", set, netsvc_bb_boot(set), total, from);
        long cnt = 0;
        for (; cnt < n; cnt++) {
            const bb_rec_t *b = (const bb_rec_t *)netsvc_bb_get(set, (unsigned)(from + cnt), NULL);
            if (b == NULL) break;
            jputf(&j, "%s[%lu,%lu,%lu,%u,%d,%d,%u,%d,%u,%u,%u,%u,%u,%ld,%d]", cnt ? "," : "", (unsigned long)b->up_s, (unsigned long)b->unix_s,
                  (unsigned long)b->freq_hz, BB_MHZ_A(b), (int)b->t_ocxo, (int)b->t_board, (unsigned)b->vc_mv, (int)b->y_ppt,
                  (unsigned)b->flags, BB_SATS(b), BB_STATE(b), (unsigned)b->cpu7, (unsigned)b->cpu4,
                  BB_B_OK(b) ? (long)b->freq_b_hz : -1L, BB_B_OK(b) ? (int)BB_MHZ_B(b) : -1);
        }
        jputf(&j, "]}");
        if (j.ovf) { queue_text(c, 503, "Service Unavailable", "buffer\n"); return; }
        queue_response(c, 200, "OK", "application/json", c->bodybuf, j.used);
        return;
    }
    /* v34: export historie CM4 jako CSV po strankach (chronologicky uvnitr stranky). Zdroj = pyramida v RAM CM4 (az 30 dni, hrube),
     * ne datalog na W25Q. `step` [s] >= 10, `n` <= 48 radku, `from` [s] pred koncem historie; dalsi (starsi) stranka = from + n*step.
     * 204 = za koncem historie. `hdr=0` vynecha zahlavi. Klient (SPA tlacitko, tools/export_csv.py) strany sklada. */
    if (strcmp(r->method, "GET") == 0 && path_is(r->path, "/api/export.csv")) {
        long step = qparam(r->path, "step", 60); if (step < 10) step = 10; if (step > 86400) step = 86400;
        long n = qparam(r->path, "n", 48); if (n < 1) n = 1; if (n > 48) n = 48;
        long from = qparam(r->path, "from", 0); if (from < 0) from = 0;
        const uint32_t span = hp_span_s(&s_hp);
        if ((uint32_t)from >= span) { queue_text(c, 204, "No Content", ""); return; }
        long nmax = (long)((span - (uint32_t)from) / (uint32_t)step);
        if (nmax < 1) { queue_text(c, 204, "No Content", ""); return; }
        if (n > nmax) n = nmax;
        static hp_pt_t hpx[48];
        int hn = hp_query(&s_hp, (uint32_t)from, (uint32_t)step, (unsigned)n, hpx);
        if (hn <= 0) { queue_text(c, 204, "No Content", ""); return; }
        jbuf_t j; jinit(&j, c->bodybuf, sizeof c->bodybuf);
        if (qparam(r->path, "hdr", 1) != 0) jputf(&j, "t_unix;freq_hz;freq_min_hz;freq_max_hz;t_ocxo_c;t_board_c;vc_mv;vbat_mv;freq_b_hz\n");
        for (int i = hn - 1; i >= 0; i--) {                      /* hp_query vraci od nejnovejsiho, CSV chceme chronologicky */
            char fb[24], lo[24], hi[24];
            const double f = hp_get_f(&hpx[i]);
            fmt_scpi_hz_d(f, fb, sizeof fb); fmt_scpi_hz_d(f + (double)hpx[i].dmin, lo, sizeof lo); fmt_scpi_hz_d(f + (double)hpx[i].dmax, hi, sizeof hi);
            jputf(&j, "%lu;%s;%s;%s;", (unsigned long)hpx[i].t, fb, lo, hi);
            const int16_t tt[2] = { hpx[i].to, hpx[i].tb };
            for (int k = 0; k < 2; k++) {
                if (tt[k] != HP_EMPTY16) { int ng = tt[k] < 0, v = ng ? -tt[k] : tt[k]; jputf(&j, "%s%d.%02d;", ng ? "-" : "", v / 100, v % 100); }
                else jputf(&j, ";");
            }
            jputf(&j, "%u;", (unsigned)hpx[i].vc);
            if (hpx[i].vbat) jputf(&j, "%u;", (unsigned)hpx[i].vbat); else jputf(&j, ";");
            const double gb = hp_get_g(&hpx[i]);                  /* kanal B: prazdne, kdyz v bodu nebyl mereny */
            if (gb > 0.0) { char gs[24]; fmt_scpi_hz_d(gb, gs, sizeof gs); jputf(&j, "%s\n", gs); } else jputf(&j, "\n");
        }
        if (j.ovf) { queue_text(c, 503, "Service Unavailable", "stranka se nevesla, snizte n\n"); return; }
        queue_response(c, 200, "OK", "text/csv; charset=utf-8", c->bodybuf, j.used);
        return;
    }
    /* v20: statistika stability z firmwaru (web kresli TYTEZ body jako displej). */
    if (strcmp(r->method, "GET") == 0 && path_is(r->path, "/api/stab")) {
        static ipc_stab_t st;               /* 1,2 kB: mimo zasobnik, httpd je jednovlaknovy */
        int have = ipc_cm4_ready() && ipc_cm4_cm7_alive(HAL_GetTick()) && ipc_cm4_read_stab(&st);
        if (!have) { queue_text(c, 503, "Service Unavailable", "CM7 unreachable\n"); return; }
        size_t n = build_stab_json(c->bodybuf, sizeof c->bodybuf, &st);
        if (n == 0) { queue_text(c, 503, "Service Unavailable", "odpoved se nevesla do bufferu\n"); return; }
        queue_response(c, 200, "OK", "application/json", c->bodybuf, n);
        return;
    }
    /* v39: mereni pod vlastni podlahou (A x B). */
    if (strcmp(r->method, "GET") == 0 && path_is(r->path, "/api/xcov")) {
        static ipc_xcov_t xc;               /* 0,5 kB mimo zasobnik */
        int have = ipc_cm4_ready() && ipc_cm4_cm7_alive(HAL_GetTick()) && ipc_cm4_read_xcov(&xc);
        if (!have) { queue_text(c, 503, "Service Unavailable", "CM7 unreachable\n"); return; }
        size_t n = build_xcov_json(c->bodybuf, sizeof c->bodybuf, &xc);
        if (n == 0) { queue_text(c, 503, "Service Unavailable", "odpoved se nevesla do bufferu\n"); return; }
        queue_response(c, 200, "OK", "application/json", c->bodybuf, n);
        return;
    }
    /* v39: strazce GPS. */
    if (strcmp(r->method, "GET") == 0 && path_is(r->path, "/api/guard")) {
        static ipc_guard_t gd;
        int have = ipc_cm4_ready() && ipc_cm4_cm7_alive(HAL_GetTick()) && ipc_cm4_read_guard(&gd);
        if (!have) { queue_text(c, 503, "Service Unavailable", "CM7 unreachable\n"); return; }
        size_t n = build_guard_json(c->bodybuf, sizeof c->bodybuf, &gd);
        if (n == 0) { queue_text(c, 503, "Service Unavailable", "odpoved se nevesla do bufferu\n"); return; }
        queue_response(c, 200, "OK", "application/json", c->bodybuf, n);
        return;
    }
    /* v39: samouci holdover. */
    if (strcmp(r->method, "GET") == 0 && path_is(r->path, "/api/holdover")) {
        static ipc_hold_t hd;
        int have = ipc_cm4_ready() && ipc_cm4_cm7_alive(HAL_GetTick()) && ipc_cm4_read_hold(&hd);
        if (!have) { queue_text(c, 503, "Service Unavailable", "CM7 unreachable\n"); return; }
        size_t n = build_hold_json(c->bodybuf, sizeof c->bodybuf, &hd);
        if (n == 0) { queue_text(c, 503, "Service Unavailable", "odpoved se nevesla do bufferu\n"); return; }
        queue_response(c, 200, "OK", "application/json", c->bodybuf, n);
        return;
    }
    /* v39: analyzator modulace -- GET /api/mod[?ch=0|1&dec=1..64]. */
    if (strcmp(r->method, "GET") == 0 && path_is(r->path, "/api/mod")) {
        static ipc_mod_t md;
        const char *q = strchr(r->path, '?'), *p;
        uint32_t ch = 0u, dec = 1u;
        if (q && (p = strstr(q, "ch=")) != NULL)  ch  = (p[3] == '1') ? 1u : 0u;
        if (q && (p = strstr(q, "dec=")) != NULL) dec = (uint32_t)strtoul(p + 4, NULL, 10);
        if (dec == 0u || dec > 64u) dec = 1u;
        int have = ipc_cm4_ready() && ipc_cm4_cm7_alive(HAL_GetTick()) && ipc_cm4_read_mod(ch, dec, &md);
        if (!have) { queue_text(c, 503, "Service Unavailable", "CM7 unreachable\n"); return; }
        size_t n = build_mod_json(c->bodybuf, sizeof c->bodybuf, &md);
        if (n == 0) { queue_text(c, 503, "Service Unavailable", "odpoved se nevesla do bufferu\n"); return; }
        queue_response(c, 200, "OK", "application/json", c->bodybuf, n);
        return;
    }
    /* v22: diagnostika FPGA (surovy ramec + pocitadla odmitnuti). */
    if (strcmp(r->method, "GET") == 0 && path_is(r->path, "/api/fpga")) {
        size_t n = build_fpga_json(c->bodybuf, sizeof c->bodybuf);
        if (n == 0) { queue_text(c, 503, "Service Unavailable", "odpoved se nevesla do bufferu\n"); return; }
        queue_response(c, 200, "OK", "application/json", c->bodybuf, n);
        return;
    }
    /* v12 (#5): GPS druzice pro sky plot. */
    if (strcmp(r->method, "GET") == 0 && path_is(r->path, "/api/sats")) {
        ipc_snapshot_t snap;
        int have = ipc_cm4_ready() && ipc_cm4_cm7_alive(HAL_GetTick()) && ipc_cm4_read(&snap);
        if (!have) { queue_text(c, 503, "Service Unavailable", "CM7 unreachable\n"); return; }
        size_t n = build_sats_json(c->bodybuf, sizeof c->bodybuf, &snap);
        if (n == 0) { queue_text(c, 503, "Service Unavailable", "odpoved se nevesla do bufferu\n"); return; }
        queue_response(c, 200, "OK", "application/json", c->bodybuf, n);
        return;
    }
    /* v12 (#3): SSE stream — drzene spojeni, push pri novem mereni. */
    if (strcmp(r->method, "GET") == 0 && path_is(r->path, "/api/stream")) {
        sse_start(c);
        return;
    }
    /* v12 (#6): dlouha historie z W25Q datalogu (24h/7d/30d). Odpoved je ODLOZENA —
     * data prijdou od CM7 pres IPC kanal; dokonci ji httpd_min_poll. */
    if (strcmp(r->method, "GET") == 0 && path_is(r->path, "/api/log")) {
        for (unsigned i = 0; i < HTTPD_MAX_CONN; i++)   /* jen jeden transfer soubezne (sdileny kanal) */
            if (s_hconn[i].mode == HCONN_LOG && &s_hconn[i] != c) {
                queue_text(c, 503, "Service Unavailable", "datalog zaneprazdnen\n"); return;
            }
        /* v0.42.0 (#251): z RAM CM4, kdyz pyramida pokryva pozadovany usek (nejde pres CM7, odpoved okamzita). */
        {
            long w0 = qparam(r->path, "win", 3600), n0 = qparam(r->path, "n", (long)HTTPD_LOG_MAX_PTS), f0 = qparam(r->path, "from", 0);
            if (n0 < 1) n0 = 1;
            if (n0 > (long)HTTPD_LOG_MAX_PTS) n0 = (long)HTTPD_LOG_MAX_PTS;
            if (w0 < 60) w0 = 60;
            if (f0 < 0) f0 = 0;
            long st0 = w0 / (n0 * 10);                    /* stejny vypocet kroku v zaznamech (po 10 s) jako nize u datalogu */
            if (st0 < 1) st0 = 1;
            static hp_pt_t hpo[HTTPD_LOG_MAX_PTS];
            int hn = hp_query(&s_hp, (uint32_t)f0 * 10u, (uint32_t)st0 * 10u, (unsigned)n0, hpo);
            if (hn > 0) {
                size_t hb = build_log_json_hp(c->bodybuf, sizeof c->bodybuf, hpo, hn, hp_span_s(&s_hp));
                if (hb > 0) { queue_response(c, 200, "OK", "application/json", c->bodybuf, hb); return; }
            }
        }
        long win = qparam(r->path, "win", 3600);
        long np  = qparam(r->path, "n", (long)HTTPD_LOG_MAX_PTS);
        if (np < 1) np = 1;
        if (np > (long)HTTPD_LOG_MAX_PTS) np = (long)HTTPD_LOG_MAX_PTS;   /* rozpocet hlida _Static_assert */
        if (win < 60) win = 60;
        long step = win / (np * 10);                     /* datalog perioda = 10 s */
        if (step < 1) step = 1;
        /* `from` = odkud (v zaznamech od nejnovejsiho) — klient si tak vyzada dalsi
         * davku a slozi delsi radu, nez se vejde do jednoho `bodybuf`. */
        long from = qparam(r->path, "from", 0);
        if (from < 0) from = 0;
        g_ipc.log.req_from  = (uint32_t)from;
        g_ipc.log.req_count = (uint16_t)np;
        g_ipc.log.req_step  = (uint16_t)step;
        g_ipc.log.req_env   = (qparam(r->path, "env", 1) != 0) ? 1u : 0u;
        IPC_DMB();
        g_ipc.log.req_gen   = ++s_log_gen;               /* az PO parametrech -> CM7 vidi konzistentne */
        /* ⚠️ Timeout 8 s (drive 2 s): s obalkou cte CM7 az IPC_LOG_SCAN_MAX zaznamu
         * po davkach IPC_LOG_SCAN_BUDGET na tik (100 Hz), coz je radove sekundy. */
        c->mode = HCONN_LOG; c->defer_gen = s_log_gen; c->defer_ms = HAL_GetTick() + 8000u;
        return;                                          /* odpoved dokonci httpd_min_poll */
    }
    /* v17: trvaly zaznamnik chyb (okno CHYBY na displeji) — stejny odlozeny
     * vzor jako /api/log, ale bez decimace/obalky (errlog je male strankovani,
     * ne dlouha historie), takze staci kratky timeout. */
    if (strcmp(r->method, "GET") == 0 && path_is(r->path, "/api/errlog")) {
        for (unsigned i = 0; i < HTTPD_MAX_CONN; i++)   /* jen jeden transfer soubezne (sdileny kanal) */
            if (s_hconn[i].mode == HCONN_ERRLOG && &s_hconn[i] != c) {
                queue_text(c, 503, "Service Unavailable", "errlog zaneprazdnen\n"); return;
            }
        long np = qparam(r->path, "n", (long)HTTPD_ERRLOG_MAX_PTS);
        if (np < 1) np = 1;
        if (np > (long)HTTPD_ERRLOG_MAX_PTS) np = (long)HTTPD_ERRLOG_MAX_PTS;   /* rozpocet hlida _Static_assert */
        /* `from` = odkud (v zaznamech od nejnovejsiho) — strankovani „starsi"/"novejsi". */
        long from = qparam(r->path, "from", 0);
        if (from < 0) from = 0;
        if (from > 0x0FFFFFFF) from = 0x0FFFFFFF;
        g_ipc.errlog.req_from  = (uint32_t)from | ((qparam(r->path, "d", 0) == 1) ? IPC_ERRLOG_DENIK : 0u);   /* d=1: denik kalibraci */
        g_ipc.errlog.req_count = (uint16_t)np;
        IPC_DMB();
        g_ipc.errlog.req_gen   = ++s_errlog_gen;          /* az PO parametrech -> CM7 vidi konzistentne */
        c->mode = HCONN_ERRLOG; c->defer_gen = s_errlog_gen; c->defer_ms = HAL_GetTick() + 1500u;
        return;                                          /* odpoved dokonci httpd_min_poll */
    }
    /* v26: surova mereni ze sdram_log (kazde mereni prave jednou, od kurzoru). Jen cteni, bez
     * autorizace (jako /api/state). `from` = absolutni index, `epoch` = z predchozi odpovedi (0 = od zacatku). */
    if (strcmp(r->method, "GET") == 0 && path_is(r->path, "/api/raw")) {
        for (unsigned i = 0; i < HTTPD_MAX_CONN; i++)   /* jen jeden transfer soubezne (sdileny kanal) */
            if (s_hconn[i].mode == HCONN_RAW && &s_hconn[i] != c) {
                queue_text(c, 503, "Service Unavailable", "raw zaneprazdnen\n"); return;
            }
        long np = qparam(r->path, "n", (long)IPC_RAW_CHUNK);
        if (np < 1) np = 1;
        if (np > (long)IPC_RAW_CHUNK) np = (long)IPC_RAW_CHUNK;   /* rozpocet hlida _Static_assert */
        long from = qparam(r->path, "from", 0);
        long ep   = qparam(r->path, "epoch", 0);
        g_ipc.raw.req_from  = (uint32_t)(from < 0 ? 0 : from);
        g_ipc.raw.req_epoch = (uint32_t)(ep < 0 ? 0 : ep);
        g_ipc.raw.req_count = (uint16_t)np;
        IPC_DMB();
        g_ipc.raw.req_gen   = ++s_raw_gen;               /* az PO parametrech -> CM7 vidi konzistentne */
        c->mode = HCONN_RAW; c->defer_gen = s_raw_gen; c->defer_ms = HAL_GetTick() + 1500u;
        return;                                          /* odpoved dokonci httpd_min_poll */
    }
    queue_text(c, 404, "Not Found", "not found\n");
}

/* ── Raw TCP callbacky ─────────────────────────────────────────────────────── */

static http_conn_t *conn_alloc(void)
{
    for (unsigned i = 0; i < HTTPD_MAX_CONN; i++)
        if (s_hconn[i].pcb == NULL) return &s_hconn[i];
    return NULL;
}
static void conn_free(http_conn_t *c) { c->pcb = NULL; c->rxlen = 0; c->dispatched = 0; c->body_ptr = NULL; c->mode = HCONN_NORMAL; }

static err_t on_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    http_conn_t *c = (http_conn_t *)arg;

    /* ⚠️ `arg`/slot se overuji stejne jako v `on_sent`/`on_poll` — tahle obsluha
     * jako jedina v souboru kontrolu nemela (audit F-0062), a po F-0057 je navic
     * potreba i test `c->pcb != pcb` (pozdni callback zavreneho pcb). */
    if (c == NULL) { tcp_arg(pcb, NULL); tcp_abort(pcb); if (p != NULL) pbuf_free(p); return ERR_ABRT; }
    if (c->pcb != pcb) { if (p != NULL) pbuf_free(p); tcp_arg(pcb, NULL); tcp_abort(pcb); return ERR_ABRT; }

    if (p == NULL) { conn_close(c); return ERR_OK; }
    if (err != ERR_OK) { pbuf_free(p); return err; }

    tcp_recved(pcb, p->tot_len);
    c->last_ms = HAL_GetTick();          /* zije -> timeout se pocita znovu */
    if (c->dispatched) { pbuf_free(p); return ERR_OK; }   /* uz jsme odpovedeli */

    size_t room = HTTPD_RXBUF_MAX - 1u - c->rxlen;
    /* 🔴 Delku si ULOZ PRED `pbuf_free` — po uvolneni je `p` mrtvy ukazatel.
     * Do 2026-09-06 se `p->tot_len` cetlo AZ ZA `pbuf_free(p)` (use-after-free).
     * Fungovalo to jen proto, ze lwIP vraci pbuf do poolu bez prepsani a mezi
     * uvolnenim a ctenim nikdo nealokoval — tedy nahodou, ne pravem. */
    size_t tot  = p->tot_len;
    size_t take = (tot < room) ? tot : room;
    if (take > 0) { pbuf_copy_partial(p, c->rxbuf + c->rxlen, (u16_t)take, 0); c->rxlen += (uint16_t)take; }
    c->rxbuf[c->rxlen] = '\0';
    pbuf_free(p);

    if (take < tot) {   /* pretekl RX buffer — dal se nevejde, odpovez a zavri */
        c->dispatched = 1;
        queue_text(c, 431, "Request Header Fields Too Large", "request too large\n");
        return ERR_OK;
    }

    http_req_t r;
    int pr = httpd_parse_request(c->rxbuf, c->rxlen, &r);
    if (pr < 0) { c->dispatched = 1; queue_text(c, 400, "Bad Request", "malformed request\n"); return ERR_OK; }
    if (pr == 0) return ERR_OK;                            /* hlavicky jeste neuplne */

    if (r.content_length > 0) {
        size_t avail = (c->rxlen >= r.header_len) ? (c->rxlen - r.header_len) : 0u;
        if (avail < (size_t)r.content_length) return ERR_OK;   /* cekej na zbytek tela */
    }
    c->dispatched = 1;
    dispatch(c, &r);
    return ERR_OK;
}

static err_t on_sent(void *arg, struct tcp_pcb *pcb, u16_t len)
{
    (void)len;
    http_conn_t *c = (http_conn_t *)arg;
    if (c == NULL) return ERR_OK;
    if (c->pcb != pcb) return ERR_OK;     /* pozdni ACK uz zavreneho pcb (F-0057) */
    /* 🔑 U SSE je tohle JEDINY zdroj `last_ms` — tedy potvrzeni, ze protejsek
     * data opravdu prevzal. Na tom stoji timeout drzeneho streamu nize. */
    c->last_ms = HAL_GetTick();
    if (c->mode == HCONN_SSE) { sse_finish_hdr(c); return ERR_OK; }   /* SSE se NEzavira */
    pump_send(c);
    return ERR_OK;
}

static void on_err(void *arg, err_t err) { (void)err; if (arg != NULL) conn_free((http_conn_t *)arg); }

/* ── Timeout necinneho spojeni ────────────────────────────────────────────────
 * 🔴 Do 2026-09-06 server NEMEL zadny timeout. Spojeni, ktere posle kus hlavicek
 * a pak zmlkne (spadly klient, vytazeny kabel, NAT, ktery zahodil stav), drzelo
 * slot NAVZDY — lwIP samo TCP keepalive nedela. Sloty jsou jen ctyri pouzitelne
 * (paty drzi SSE stream SPA), takze par takovych spojeni server umlci a jedina
 * naprava je restart CM4. To u pristroje, ktery ma byt videt po siti, nestaci.
 *
 * `tcp_poll` chodi ~2x/s (interval 4 = 4 x 250 ms). Pocita se od POSLEDNI
 * aktivity, ne od navazani.
 *
 * 🔴 SSE melo do auditu F-0059 timeout VYNETY UPLNE, s oduvodnenim, ze ho „hlida
 * `tcp_write` chyba a `on_err`" — jenze `sse_push` navratovou hodnotu zahazoval,
 * takze ta obrana neexistovala a klient, ktery zmizel bez FIN/RST (uspany notebook,
 * vypnuta Wi-Fi, NAT zahodil stav), drzel jeden z peti slotu minuty.
 * Nove ma SSE VLASTNI, velkorysy timeout — a mericko je `on_sent`, tedy cas
 * POSLEDNIHO POTVRZENEHO odeslani, ne posledniho pokusu. To je podstatne: do
 * `sndbuf` se mrtvemu klientovi zapise jeste par udalosti, ale ACK uz neprijde.
 * ⚠️ Legitimni ticho je kratke — `httpd_min_poll` posila udalost aspon 1x/s
 * (heartbeat vetev `now - defer_ms >= 1000`), takze 120 s bez jedineho ACK uz
 * znamena, ze protejsek neexistuje. Kdyz se stream presto zavre (napr. protoze
 * dlouho nezije CM7), SPA to pozna a spadne na 1Hz poll — ma to osetrene. */
#define HTTPD_IDLE_MS       15000u   /* necinne spojeni bez dokoncene odpovedi */
#define HTTPD_SSE_IDLE_MS  120000u   /* drzeny SSE stream bez potvrzeneho odeslani */

static err_t on_poll(void *arg, struct tcp_pcb *pcb)
{
    http_conn_t *c = (http_conn_t *)arg;
    if (c == NULL) { tcp_abort(pcb); return ERR_ABRT; }
    /* Pojistka k F-0057: pcb, ktere uz slot nevlastni, nesmi zabit spojeni,
     * ktere ten slot mezitim dostalo. */
    if (c->pcb != pcb) { tcp_arg(pcb, NULL); tcp_abort(pcb); return ERR_ABRT; }

    uint32_t idle = (uint32_t)(HAL_GetTick() - c->last_ms);
    uint32_t lim  = (c->mode == HCONN_SSE) ? HTTPD_SSE_IDLE_MS : HTTPD_IDLE_MS;
    if (idle < lim) return ERR_OK;
    /* `tcp_abort` (ne `tcp_close`): protejsek uz stejne neodpovida a RST slot
     * uvolni okamzite, kdezto poradne zavirani by cekalo na FIN, ktery neprijde. */
    conn_abort(c);
    return ERR_ABRT;
}

static err_t on_accept(void *arg, struct tcp_pcb *newpcb, err_t err)
{
    (void)arg;
    if (err != ERR_OK || newpcb == NULL) return ERR_VAL;

    http_conn_t *c = conn_alloc();
    if (c == NULL) { if (s_http_rej < 0xFFFFFFFFu) s_http_rej++; tcp_abort(newpcb); return ERR_ABRT; }   /* strop spojeni dosazen */
    c->pcb = newpcb; c->rxlen = 0; c->dispatched = 0; c->body_ptr = NULL; c->mode = HCONN_NORMAL;
    { unsigned u = http_slots_used(NULL); if (u > s_http_peak) s_http_peak = (uint8_t)u; }
    c->last_ms = HAL_GetTick();

    tcp_arg(newpcb, c);
    tcp_recv(newpcb, on_recv);
    tcp_sent(newpcb, on_sent);
    tcp_err(newpcb, on_err);
    tcp_poll(newpcb, on_poll, 4);          /* ~2x za sekundu */
    return ERR_OK;
}

void httpd_min_init(void)
{
    for (unsigned i = 0; i < HTTPD_MAX_CONN; i++) { s_hconn[i].pcb = NULL; s_hconn[i].mode = HCONN_NORMAL; }

    struct tcp_pcb *pcb = tcp_new();
    if (pcb == NULL) return;
    if (tcp_bind(pcb, IP_ADDR_ANY, HTTPD_PORT) != ERR_OK) { tcp_close(pcb); return; }

    struct tcp_pcb *lpcb = tcp_listen_with_backlog(pcb, HTTPD_MAX_CONN);
    if (lpcb == NULL) { tcp_close(pcb); return; }
    tcp_accept(lpcb, on_accept);
}
