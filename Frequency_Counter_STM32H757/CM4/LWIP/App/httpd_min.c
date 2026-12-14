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
#define HTTPD_HDRBUF_MAX    160u    /* nase VYSTUPNI HTTP hlavicka (mala, pevna) */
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
    hp_feed(&s_hp, now_ms / 1000u, snap->rtc_unix, f, to, tb, vc, vbat);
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
          (unsigned long)g_ipc.log.resp_total, n,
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

/* ── SPA: HTML+CSS+JS pohromade v `.rodata`. ─────────────────────────────────
 * ⚠️ ZADNE dvojite uvozovky uvnitr — HTML atributy a JS retezce pouzivaji
 * VYHRADNE jednoduche uvozovky, aby se cely blok dal zapsat jako C retezcovy
 * literal (sousedni retezce se v C spojuji) bez escapovani. Zadny build krok
 * navic (zadny xxd/makefsdata) — presne duvod z komentare v hlavicce souboru. */
static const char SPA_HTML[] =
"<!DOCTYPE html>\n"
"<html lang='cs' data-t='amber'><head><meta charset='utf-8'>\n"
"<meta name='viewport' content='width=device-width,initial-scale=1'>\n"
"<title>GPSDO citac</title>\n"
"<style>\n"
"/* ---- paleta: decentni BIOS (jantar na tmave), + modra a svetla varianta ---- */\n"
":root,:root[data-t='amber']{\n"
"--bg:#0a0d13; --pnl:#111721; --pnl2:#161d29; --line:#26303f; --line2:#3a4759;\n"
"--ink:#d6d2c8; --ink2:#9aa4b2; --dim:#5d6878;\n"
"--acc:#e0a83a; --ok:#7fae5f; --warn:#e0a83a; --bad:#cc5f5f;\n"
"--c0:#e0a83a; --c1:#6b9bd1; --c2:#b08cc4; --c3:#7fae5f;\n"
"--track:#1b2330; --glow:rgba(224,168,58,.18); --hd:#0e1420;\n"
"--sh:0 1px 0 rgba(0,0,0,.30),0 8px 22px -15px rgba(0,0,0,.85);\n"
"}\n"
":root[data-t='blue']{\n"
"--bg:#060d1a; --pnl:#0d1a30; --pnl2:#112238; --line:#1f3352; --line2:#2f4a70;\n"
"--ink:#c8d4e4; --ink2:#8ba0bd; --dim:#556d8c;\n"
"--acc:#79b0e8; --ok:#6fbf8f; --warn:#e0b355; --bad:#e07878;\n"
"--c0:#79b0e8; --c1:#e0b355; --c2:#b090d8; --c3:#6fbf8f;\n"
"--track:#12233a; --glow:rgba(121,176,232,.16); --hd:#0a1526;\n"
"--sh:0 1px 0 rgba(0,0,0,.35),0 8px 22px -15px rgba(0,0,0,.9);\n"
"}\n"
":root[data-t='light']{\n"
"--bg:#e8e6e1; --pnl:#f7f6f3; --pnl2:#eeece7; --line:#c9c5bc; --line2:#a8a49a;\n"
"--ink:#1e2430; --ink2:#4a5364; --dim:#7b8394;\n"
"--acc:#a06f10; --ok:#3f7a2e; --warn:#a06f10; --bad:#a83232;\n"
"--c0:#a06f10; --c1:#2f6ba8; --c2:#7a4f96; --c3:#3f7a2e;\n"
"--track:#dcd9d2; --glow:rgba(160,111,16,.12); --hd:#e0ddd6;\n"
"--sh:0 1px 0 rgba(0,0,0,.04),0 6px 16px -12px rgba(0,0,0,.26);\n"
"}\n"
"*{box-sizing:border-box;margin:0;padding:0}\n"
/* Tabularni cislice GLOBALNE. Bez nich meni kazda aktualizovana hodnota sirku
 * (proporcionalni `1` je uzsi nez `0`) a cely radek se pri kazdem pollu
 * kolebe - je to nejvic viditelny rozdil mezi dashboardem a pristrojem.
 * Na tridach `.mono` uz to bylo, ale hodnoty v `.big`, `.row`, `.tab`,
 * `.drow` a `.stg` mono tridu NEMAJI. */
"body{background:var(--bg);color:var(--ink);font-variant-numeric:tabular-nums;\n"
"font:13px/1.5 system-ui,Segoe UI,Roboto,Helvetica,Arial,sans-serif;padding:12px}\n"
".mono{font-family:ui-monospace,SFMono-Regular,Consolas,monospace;font-variant-numeric:tabular-nums}\n"
".wrap{max-width:1300px;margin:0 auto;display:flex;flex-direction:column;gap:12px}\n"
"\n"
"/* ---- header ---- */\n"
"header{display:flex;align-items:center;gap:8px;flex-wrap:wrap;\n"
"background:var(--hd);border:1px solid var(--line);border-radius:4px;padding:9px 12px}\n"
".brand{display:flex;align-items:baseline;gap:10px;margin-right:auto}\n"
".brand b{font:600 14px/1 ui-monospace,Consolas,monospace;letter-spacing:.06em;color:var(--acc)}\n"
".brand span{font:11px/1 ui-monospace,Consolas,monospace;color:var(--dim)}\n"
".pill{display:inline-flex;align-items:center;gap:7px;background:var(--pnl);\n"
"border:1px solid var(--line);border-radius:3px;padding:5px 10px;\n"
"font:11px/1 ui-monospace,Consolas,monospace;color:var(--ink2)}\n"
".dot{width:7px;height:7px;border-radius:1px;background:var(--dim);flex:none}\n"
".dot.ok{background:var(--ok)} .dot.warn{background:var(--warn)}\n"
".dot.bad{background:var(--bad);animation:bl 1.4s steps(2) infinite}\n"
"@keyframes bl{50%{opacity:.2}}\n"
".tbtn{background:var(--pnl);border:1px solid var(--line2);color:var(--ink2);border-radius:3px;\n"
"padding:5px 11px;font:11px/1 ui-monospace,Consolas,monospace;cursor:pointer;letter-spacing:.06em}\n"
".tbtn:hover{color:var(--acc);border-color:var(--acc)}\n"
".tbtn.lock{opacity:.55;border-style:dashed}\n"
"\n"
"/* ---- panely ---- */\n"
/* Karta ma hloubku pres `--sh` (per tema - svetle tema by tmavy stin zaspinil).
 * Prvni vrstva je ostra 1px linka = odsazeni od pozadi, druha mekky ambient. */
".card{background:var(--pnl);border:1px solid var(--line);border-radius:4px;\n"
"padding:0 13px 13px;box-shadow:var(--sh)}\n"
/* Hlavicka karty dostala svisly akcentni prouzek: v mrizce mnoha stejnych panelu
 * dava oku zachytny bod, kde karta zacina (drive splyvaly do jedne plochy). */
".ttl{font:11px/1 ui-monospace,Consolas,monospace;letter-spacing:.1em;color:var(--acc);\n"
"display:flex;align-items:center;gap:8px;margin:0 -13px 12px;padding:8px 13px;\n"
"background:var(--hd);border-bottom:1px solid var(--line);\n"
"border-left:2px solid var(--acc);border-radius:3px 3px 0 0}\n"
".ttl .r{margin-left:auto;letter-spacing:0;color:var(--ink2)}\n"
".ttl .zo{color:var(--dim);letter-spacing:0}\n"
"\n"
"/* ---- hero ---- */\n"
".hero{background:radial-gradient(900px 200px at 50% -30px,var(--glow),transparent 70%),var(--pnl);\n"
"border:1px solid var(--line);border-radius:4px;padding:16px 14px 13px;text-align:center;\n"
"box-shadow:var(--sh)}\n"
".hlbl{font:10px/1 ui-monospace,Consolas,monospace;letter-spacing:.24em;color:var(--dim)}\n"
".freq{font-family:ui-monospace,Consolas,monospace;font-variant-numeric:tabular-nums;\n"
"font-size:clamp(28px,7vw,58px);font-weight:600;line-height:1.06;color:var(--acc);\n"
"margin:9px 0 4px;word-break:break-all}\n"
".freq[data-na]{color:var(--dim)}\n"
"/* Emulace: vyrazny pruh u headline, aby se nedala zamenit za mereni. */\n"
".simtag{display:none;margin-left:10px;padding:2px 8px;border-radius:3px;\n"
"background:var(--warn);color:var(--bg);letter-spacing:.08em;font-weight:600}\n"
".simtag[data-on]{display:inline-block}\n"
".hero[data-sim]{border-color:var(--warn)}\n"
/* 🔴 ZASTARALA DATA. Kdyz `fetch` selze, `render()` se uz nezavola a velke cislo
 * zustane svitit presne tak, jak bylo — tedy jako PLATNY, AKTUALNI udaj. To je
 * u pristroje nebezpecnejsi nez zadny udaj. Displej to dela spravne (pri
 * `g_freq_stale` ztlumi kmitocet do seda), web to doted nedelal.
 * Ztlumi se cele cislo VCETNE jednotky, podtrzeni a nejistych cislic — jinak by
 * modre podtrzeni `posledni duveryhodne cislice` svitilo dal a lhalo nejvic.
 * (Zadna ASCII dvojita uvozovka v komentari — rozbiji extrakci SPA, viz #133.) */
".freq[data-stale]{color:var(--dim)}\n"
".freq[data-stale] u,.freq[data-stale] i.fu,.freq[data-stale] i.fs{color:var(--dim)}\n"
".freq[data-stale] b.fc{border-bottom-color:var(--dim)}\n"
".hero[data-stale]{border-color:var(--bad)}\n"
".staletag{display:none;margin-left:10px;padding:2px 8px;border-radius:3px;\n"
"background:var(--bad);color:var(--bg);letter-spacing:.08em;font-weight:600}\n"
".staletag[data-on]{display:inline-block}\n"
/* Pruh alarmu. Data (`alarms`, `mon`, `sys_level`, `selftest`) v /api/state uz
 * byla, ale prakticky se nezobrazovala — clovek se o problemu dozvedel jen kdyz
 * si nascroloval na kartu STAV. To je u pristroje spatne: veci, ktere maji
 * upozornit, musi byt VIDET bez hledani. Pruh sedi nahore a je skryty, dokud
 * neni co rici (zadny trvaly banner -vse ok-, ktery by clovek prestal vnimat). */
".alarm{display:none;border-radius:4px;padding:9px 13px;\n"
"font:11px/1.6 ui-monospace,Consolas,monospace;letter-spacing:.04em;\n"
"border:1px solid var(--bad);background:var(--pnl);color:var(--ink);\n"
"box-shadow:var(--sh)}\n"
".alarm[data-on]{display:block}\n"
".alarm[data-sev=warn]{border-color:var(--warn)}\n"
".alarm b{color:var(--bad);letter-spacing:.1em;margin-right:9px}\n"
".alarm[data-sev=warn] b{color:var(--warn)}\n"
".alarm i{font-style:normal;color:var(--dim);margin-left:9px}\n"
/* Kotvova navigace. ZAMERNE to NEJSOU zalozky, ktere by karty schovavaly -
 * pristroj se cte -vse na jeden pohled- a schovana karta = informace, o ktere
 * clovek nevi. Tohle jen SKOCI na sekci; vsechno ostatni zustava na strance. */
".nav{position:sticky;top:0;z-index:5;display:flex;flex-wrap:wrap;gap:5px;\n"
"padding:7px 0;margin-bottom:4px;background:var(--bg);border-bottom:1px solid var(--line)}\n"
".nav a{text-decoration:none;color:var(--dim);border:1px solid var(--line);\n"
"border-radius:3px;padding:4px 9px;font:10px/1.4 ui-monospace,Consolas,monospace;\n"
"letter-spacing:.08em}\n"
".nav a:hover{color:var(--ink);border-color:var(--acc)}\n"
/* scroll-margin: bez nej by lepici pruh prekryl nadpis kotvene karty. */
".card{scroll-margin-top:46px}\n"
".freq u{font-size:.34em;color:var(--ink2);margin-left:.3em;font-weight:400;text-decoration:none}\n"
"/* Headline zrcadli DISPLEJ: posledni duveryhodna cislice modre podtrzena,\n"
"   za ni nejista mista mensim pismem v odstinu sedi. */\n"
".freq b.fc{font-weight:inherit;border-bottom:3px solid var(--acc);padding-bottom:1px}\n"
/* Nejiste cislice (jako displej, STATUS #278): fs = prvni nejista za podtrzenou,
   VELKE pismo jako ostatni; fu = zbytek, mensi a citelne (--ink2, ne temne --dim). */
".freq i.fs{font-style:normal}   /* barva zdedena = stejna jako platne cislice */\n"
".freq i.fu{font-style:normal;font-size:.72em;color:var(--ink2)}\n"
"/* Kratky zablesk pri NOVEM mereni - dashboard tim dava najevo, ze data zijou. */\n"
"@keyframes hit{from{filter:brightness(1.55)}to{filter:brightness(1)}}\n"
".freq[data-hit]{animation:hit .25s ease-out}\n"
"/* Koncovy bod krivky (aktualni hodnota). HTML overlay, ne SVG: viewBox je\n"
"   roztazeny (preserveAspectRatio none), takze SVG kruh by byl elipsa. */\n"
".eod{position:absolute;width:7px;height:7px;margin:-4px 0 0 -4px;border-radius:50%;\n"
"background:var(--c0);box-shadow:0 0 0 2px var(--pnl2);display:none;pointer-events:none}\n"
".card{transition:border-color .15s}\n"
".card:hover{border-color:var(--line2)}\n"
"button:focus-visible,input:focus-visible{outline:2px solid var(--acc);outline-offset:1px}\n"
".why{font-size:12px;color:var(--warn);min-height:1.3em}\n"
".hgrid{display:grid;grid-template-columns:repeat(auto-fit,minmax(112px,1fr));gap:1px;\n"
"background:var(--line);border:1px solid var(--line);margin-top:13px}\n"
".hgrid div{background:var(--pnl2);padding:7px 9px;text-align:left}\n"
/* 9px bylo pod hranici citelnosti na hi-dpi displeji (a je to popisek hodnoty
 * v hlavicce, ne dekorace) -> 10px, coz je i nejmensi velikost pouzita jinde. */
".hgrid .k{font:10px/1.4 ui-monospace,Consolas,monospace;color:var(--dim);letter-spacing:.08em}\n"
".hgrid .v{font-family:ui-monospace,Consolas,monospace;font-size:14px;margin-top:2px}\n"
".hgrid .v[data-na]{color:var(--dim)}\n"
"\n"
"/* ---- grafy ---- */\n"
".charts{display:grid;grid-template-columns:repeat(auto-fit,minmax(340px,1fr));gap:12px}\n"
/* Vyska grafu roste s oknem prohlizece: na notebooku zustava puvodnich 128 px,
 * na velkem monitoru se natahne az na 210 px (drive fixnich 128 px nechavalo
 * polovinu obrazovky prazdnou). Strop je nutny - bez nej by graf na 4K displeji
 * vytlacil vsechno ostatni pod prehyb. */
/* ═══ RAM GRAFU ═══════════════════════════════════════════════════════════
 * `.cw` = cely ramecek vcetne okraju pro popisky; `.pa` = KRESLICI PLOCHA,
 * do ktere sahaji jen data. Vsechna procenta (krivky, mrizka, koncovy bod,
 * krizek odectu) jsou vztazena k `.pa`.
 * !! Doted svg vyplnovalo cely `.cw` a popisky lezely NA nem. Se dvema
 * popisky v rozich to neslo poznat; s popiskem u kazde mrizkove cary jimi
 * krivka prochazi. Proto vlastni sloupec vlevo a pruh dole.
 * !! `.pa` NESMI mit `overflow:hidden` — popisky z ni vystupuji doleva
 * (`right:100%`). Orez resi `.cw` a samo SVG (to se orezava k viewBoxu). */
".cw{position:relative;height:clamp(150px,19vh,232px);\n"
"border:1px solid var(--line);background:var(--pnl2);\n"
/* `zoom-in` JEN tam, kde detail opravdu existuje (`data-z`). Pet grafu ho
 * nema a kurzor u nich sliboval akci, ktera se po kliknuti nestane. */
"overflow:hidden;\n"
/* Levy sloupec 56 px: nejsirsi popisek je `1.23e-11` (ALLAN) = 8 znaku, pri
 * monospace 10 px ~ 48 px, plus 7 px odsazeni od osni linky. Jednotka uz v nem
 * neni (kresli se jednou nahore), takze rezerva staci. Horni okraj 14 px kvuli
 * te jednotce. ⚠️ Kdyz pribude graf s delsim popiskem, ZVETSI `--pl` — `.cw`
 * ma `overflow:hidden`, takze prilis siroky popisek se TISE orizne zleva. */
"--pl:56px; --pr:12px; --pt:14px; --pb:19px}\n"
".pa{position:absolute;top:var(--pt);right:var(--pr);bottom:var(--pb);left:var(--pl);\n"
/* Osni linka je PLNA a vyraznejsi nez carkovana mrizka - oddeluje data od
 * okraje a dava grafu ram, ktery mrizka sama neudela. */
"border-left:1px solid var(--line2);border-bottom:1px solid var(--line2)}\n"
".cw[data-z]{cursor:zoom-in}\n"
".cw:hover{border-color:var(--line2)}\n"
/* Pristupnost: stranka ma tri `keydown` obsluhy, takze se ovlada i klavesnici -
 * bez viditelneho fokusu ale nebylo poznat, kde uzivatel prave je.
 * `:focus-visible` (ne `:focus`) -> mys fokusovy ramecek nevyvola. */
":focus-visible{outline:2px solid var(--acc);outline-offset:2px}\n"
"svg{width:100%;height:100%;display:block}\n"
/* Pomocne osy (mrizka). 2026-10-16: byly prilis slabe (--line = barva RAMECKU, v tmavem tematu #26303f na #111721),
 * proto --line2 a vyssi kryti. Porad carkovane a pod krivkou (.ln 1,6 px, plna barva). */
".g{stroke:var(--line2);stroke-width:1;vector-effect:non-scaling-stroke;\n"
"stroke-dasharray:3 4;opacity:.95}\n"
/* Svisla (casova) mrizka. Slabsi nez vodorovna zamerne: vodorovna se CTE
 * (patri k ose Y s popisky), svisla jen deli cas na ctvrtiny okna - kdyby mela
 * stejnou vahu, delala by z grafu kostkovany papir a prebila krivku. */
".gv{stroke:var(--line2);stroke-width:1;vector-effect:non-scaling-stroke;\n"
"stroke-dasharray:2 5;opacity:.8}\n"
/* Vedlejsi LOG mrizka (mantisy 2..9 uvnitr dekady) - log-log grafy (ALLAN, faz.
   sum). Jeste slabsi nez hlavni dekadove cary: jen naznaci log rozlozeni. */
".gm{stroke:var(--line2);stroke-width:1;vector-effect:non-scaling-stroke;\n"
"stroke-dasharray:1 5;opacity:.55}\n"
".gvm{stroke:var(--line2);stroke-width:1;vector-effect:non-scaling-stroke;\n"
"stroke-dasharray:1 5;opacity:.5}\n"
/* `stroke-linecap:round` dodelava to, co uz delal `linejoin`: konce useku pri
 * dire v datech (a osamocene body) nejsou uriznute natvrdo. */
".ln{fill:none;stroke-width:1.6;vector-effect:non-scaling-stroke;\n"
"stroke-linejoin:round;stroke-linecap:round}\n"
/* Skryty nosic <defs> - nesmi zabirat misto ani chytat mys. */
".defs{position:absolute;width:0;height:0;overflow:hidden}\n"
/* ═══ MOBIL (STATUS #134) ══════════════════════════════════════════════════
 * Do 2026-09-05 nemela SPA ani jednu `@media`. Mrizky s `auto-fit minmax` se
 * prelevaly samy, ale mrizky s PEVNYMI sloupci se slozit nemaji jak:
 *   `.row`  = 76px 1fr 92px       `.drow` = 96px repeat(5,1fr)  (sest sloupcu!)
 * Na ~360px displeji se rozjely mimo kartu. Telefon je pritom prave to, cim si
 * clovek GPSDO zkontroluje z dilny — u pristroje ma displej.
 * ⚠️ Jen JEDEN breakpoint: vic jich znamena vic stavu k overeni, a tenhle web
 * ma dva rezimy pouziti (stul / telefon), ne spojite spektrum. */
"@media (max-width:640px){\n"
"  body{padding:6px}\n"
"  .wrap{gap:8px}\n"
"  .card{padding:0 9px 9px}\n"
"  .ttl{margin:0 -9px 9px;padding:7px 9px}\n"
  /* Bargraf: popisek a hodnota uz nemaji pevnou sirku, jinak na jmeno nezbyde. */
"  .row{grid-template-columns:64px 1fr 76px;gap:6px}\n"
  /* Sest sloupcu na telefon nejde — tabulka rad se meni na bloky pod sebou. */
"  .drow{grid-template-columns:1fr auto;gap:2px 8px}\n"
"  .drow span{text-align:right}\n"
"  .drow[data-hd]{display:none}   /* hlavicka bez sloupcu nedava smysl */\n"
"  .kv{grid-template-columns:auto 1fr}\n"
"  .tab{grid-template-columns:auto 1fr;gap:3px 8px}\n"
"  .tab i{display:none}           /* poznamka vpravo se na uzke sirce nevejde */\n"
  /* Dotykove cile: 44 px je bezne minimum, tlacitka mela 5px padding. */
"  .seg button,.btn,.tbtn{min-height:40px;padding-left:12px;padding-right:12px}\n"
"  .freq{font-size:clamp(26px,11vw,40px)}\n"
"  .hero{padding:12px 10px 10px}\n"
"}\n"
/* ═══ TISK / ULOZENI DO PDF ══════════════════════════════════════════════
 * Kalibracni protokol se vytiskne nebo ulozi jako PDF primo z prohlizece.
 * !! Tisk NEPREPINA paletu na svetlou tridou — vynucuje si vlastni barvy,
 * protoze `data-t` urcuje uzivatel a tmave pozadi by na papire znamenalo
 * vytisknout cernou plochu pres celou stranku (a v mnoha ovladacich se
 * pozadi stejne netiskne, takze by svetly text zmizel na bilem papire).
 * Prvky, kterymi se ovlada pristroj, na papir nepatri vubec. */
"@media print{\n"
"  :root,:root[data-t=amber],:root[data-t=blue],:root[data-t=light]{\n"
"    --bg:#fff; --pnl:#fff; --pnl2:#fff; --line:#bbb; --line2:#888;\n"
"    --ink:#000; --ink2:#333; --dim:#666;\n"
"    --acc:#000; --ok:#000; --warn:#000; --bad:#000;\n"
"    --c0:#000; --c1:#555; --c2:#888; --c3:#aaa;\n"
"    --track:#eee; --glow:transparent; --hd:#fff; --sh:none}\n"
"  body{padding:0;font-size:10px}\n"
"  .wrap{max-width:none;gap:6px}\n"
  /* Ovladani, konzole a navigace na papir nepatri - jsou to akce, ne udaje. */
"  .ctl,.nav,.seg,.btn,.zo,.lock,.scpi,.acc,#msg{display:none!important}\n"
  /* Karta se nesmi rozlomit pres dve stranky - graf bez osy je k nicemu. */
"  .card{break-inside:avoid;page-break-inside:avoid;border:1px solid #bbb}\n"
"  .charts,.cols{display:block}\n"
"  .card{margin-bottom:6px}\n"
"  .cw{height:150px}\n"
  /* Pruh alarmu se tiskne, kdyz sviti: na protokolu je to podstatny udaj. */
"  .alarm{border-color:#000}\n"
"}\n"
/* Zastavky prechodu. `stop-color` pres promennou -> prepnuti tematu prebarvi
 * i vyplne pod krivkami. Horni kraj ~.34, dolni uplne pruhledny. */
".sa0{stop-color:var(--c0);stop-opacity:.34} .sb0{stop-color:var(--c0);stop-opacity:0}\n"
".sa1{stop-color:var(--c1);stop-opacity:.30} .sb1{stop-color:var(--c1);stop-opacity:0}\n"
".sab{stop-color:var(--bad);stop-opacity:.55} .sbb{stop-color:var(--bad);stop-opacity:.12}\n"
/* Plocha pod krivkou: driv `opacity:.13` po cele vysce = placka. Svisly prechod
 * dava grafu hloubku a nechava spodni cast citelnou pro mrizku a osu X. */
".ar{stroke:none;fill:url(#g0)}\n"
/* OCXO Vc kresli modrou radou -> vlastni prechod, at plocha nekrici zlute. */
".ar.f1{fill:url(#g1)}\n"
".env{fill:var(--c0);opacity:.2;stroke:none}\n"
".fit{stroke-dasharray:5 4;stroke-width:1.2;opacity:.9}\n"
/* Zmrazena referencni krivka: tenci, ztlumena a carkovana, aby bylo na
 * prvni pohled jasne, ktera je ZIVA. Barvu bere z --dim, ne z rady —
 * jinak by pri shode barev nesla od ziveho prubehu odlisit. */
".rf{stroke:var(--dim);stroke-width:1.1;stroke-dasharray:3 3;opacity:.85}\n"
".fl{stroke:var(--dim);stroke-width:1;stroke-dasharray:7 3 1 3;opacity:.8}\n"
".s0{stroke:var(--c0)} .s1{stroke:var(--c1)} .s2{stroke:var(--c2)} .s3{stroke:var(--c3)}\n"
".f0{fill:var(--c0)} .f1{fill:var(--c1)}\n"
/* Histogram: sloupce se sazi z JS pres innerHTML, takze musi mit JEDNOTLIVOU
 * tridu bez mezery (`class=hb`) — viceslovna trida jde jen v tomhle statickem
 * literalu, kde smim psat apostrofy. Viz pravidla SPA v CLAUDE.md. */
/* Sloupec histogramu; `hb2` = bin lezici dal nez 2 sigma od prumeru. Ocasy maji
 * vlastni barvu, protoze prave ony rozhodnou, jestli je rozdeleni gaussovske,
 * nebo ma vystrelky - a v jednobarevnem histogramu se ztratily. */
/* Sloupce dostaly svisly prechod: `gradientUnits` je ve vychozim stavu
 * `objectBoundingBox`, takze KAZDY sloupec fade-uje sam za sebe od vrcholu
 * dolu - obrys rozdeleni tim vystoupi vic nez u plnych obdelniku. */
".hb{fill:url(#g0)}\n"
".hb2{fill:url(#gb)}\n"
/* Spektrogram: peti-urovnova skala odchylky. Jednoslovne tridy, protoze se
 * sloupce sazi z JS pres innerHTML (atributy bez uvozovek). Studena = pod
 * prumerem, tepla = nad; stred je zamerne nevyrazny, at vyniknou vychylky. */
".sp0{fill:var(--c1);opacity:.85} .sp1{fill:var(--c1);opacity:.40}\n"
".sp2{fill:var(--line2);opacity:.30}\n"
".sp3{fill:var(--c0);opacity:.45} .sp4{fill:var(--c0);opacity:.90}\n"
/* Odecet z grafu: svisly krizek + bublina s hodnotami. Oba elementy vyrabi JS
 * pres `createElement` (ne innerHTML), takze se nedostanou do konfliktu
 * s pravidlem `atributy bez uvozovek` - trida se nastavuje `className`.
 * POZOR: v tomhle souboru nepis do komentaru ani ASCII dvojitou uvozovku -
 * nastroje, ktere ze zdrojaku vytahuji SPA literal, si na ni rozbiji parovani. */
".cx{position:absolute;top:0;bottom:0;width:1px;background:var(--ink2);opacity:.55;\n"
"pointer-events:none;display:none}\n"
".tip{position:absolute;top:4px;pointer-events:none;display:none;z-index:3;\n"
"background:var(--pnl);border:1px solid var(--line2);padding:4px 7px;\n"
"font:10px/1.55 ui-monospace,Consolas,monospace;color:var(--ink);white-space:nowrap}\n"
".tip u{display:block;color:var(--dim);text-decoration:none;margin-bottom:2px}\n"
".tip i{display:inline-block;width:8px;height:2px;margin-right:5px;vertical-align:middle}\n"
".tip i.k0{background:var(--c0)} .tip i.k1{background:var(--c1)}\n"
".tip i.k2{background:var(--c2)} .tip i.k3{background:var(--c3)}\n"
/* Popisky osy Y sedi VEDLE kreslici plochy (v levem okraji), zarovnane
 * doprava k osni lince - tak, jak se sazi kazdy poradny graf. */
".yl{position:absolute;inset:0;pointer-events:none;\n"
"font:10px/1 ui-monospace,Consolas,monospace;font-variant-numeric:tabular-nums;\n"
"color:var(--dim)}\n"
".yl b{position:absolute;right:100%;margin-right:7px;font-weight:400;\n"
"white-space:nowrap;text-align:right}\n"
".yl .t{top:0} .yl .b{bottom:0}\n"
/* Popisky osy Y generovane k MRIZCE (trida `ya`). Doted mely grafy tri pevne
 * cary na 25/50/75 % a jen dva popisky (min/max), takze z mrizky neslo nic
 * odecist a na ose stala syrova cisla jako 11,9473. Nove sedi kazdy popisek
 * na sve care a rozsah je zaokrouhleny na cely krok (1/2/5 x 10^n).
 * Popisek je vysredkovany na caru; krajni dva by se pri tom orizly o polovinu
 * (`.cw` ma `overflow:hidden`), takze horni se posune POD caru a dolni NAD ni. */
".yl b.ya{transform:translateY(-50%)}\n"
".yl b.yat{transform:none;margin-top:2px}\n"
".yl b.yab{transform:translateY(-100%);margin-top:-2px}\n"
/* Jednotka osy: JEDNOU nad sloupcem popisku, ne u kazdeho dilku. Krome toho,
 * ze tak to dela kazdy poradny graf, je to i jediny zpusob, jak se popisky
 * do sloupce vejdou — `-120 dBc/Hz` u kazdeho dilku bylo 11 znaku ~ 66 px
 * do 45 px siroke mezery, tedy oriznute o ctyri znaky zleva. */
".yl b.yu{top:0;transform:translateY(-100%);margin-top:-3px;\n"
"letter-spacing:.1em;color:var(--ink2)}\n"
"/* PRAVA osa (graf Vc: vlevo kod DAC, vpravo napeti): zrcadlo .yl, popisky vedle plochy ZA pravou hranou. */\n"
".yl.yr b{right:auto;left:100%;margin-right:0;margin-left:7px;text-align:left}\n"
".xl.xa b.xu{left:auto;right:0;transform:none;letter-spacing:.1em;color:var(--ink2)}\n"
/* Hodnotova osa X (histogram, ALLAN, fazovy sum): popisky na libovolnych
 * pozicich -> absolutne, ne flexem. Krajni se zarovnaji dovnitr grafu. */
".xl.xa{display:block}\n"
".xl.xa b{position:absolute;top:0;transform:translateX(-50%);white-space:nowrap}\n"
".xl.xa b.xf{transform:none;left:0}\n"
".xl.xa b.xe{transform:translateX(-100%)}\n"
/* Casova osa pod grafem. Doted mely grafy JEN osu Y, takze z obrazku neslo
 * poznat, jak dlouhy usek je videt - to slo zjistit jen najetim mysi.
 * `space-between` sazi 2 popisky na kraje, 3 popisky (histogram) i doprostred. */
/* Osa X lezi POD kreslici plochou (v dolnim okraji), ne pres ni: `top:100%`
 * = tesne pod osni linkou, takze popisky uz nemuzou prekryt data. */
".xl{position:absolute;left:0;right:0;top:100%;margin-top:5px;pointer-events:none;\n"
"display:flex;justify-content:space-between;\n"
"font:10px/1 ui-monospace,Consolas,monospace;font-variant-numeric:tabular-nums;\n"
"color:var(--dim)}\n"
".xl b{font-weight:400}\n"
/* Krajni popisky se zarovnaji dovnitr, aby nevisely pres ramecek. */
".xl b:first-child{transform:translateX(-1px)}\n"
".xl b:last-child{transform:translateX(1px)}\n"
".lg{display:flex;gap:11px;flex-wrap:wrap;margin-top:7px;\n"
"font:10px/1.6 ui-monospace,Consolas,monospace;color:var(--ink2)}\n"
".lg i{display:inline-block;width:10px;height:2px;margin-right:5px;vertical-align:middle}\n"
".lg i.k0{background:var(--c0)} .lg i.k1{background:var(--c1)}\n"
".lg i.k2{background:var(--c2)} .lg i.k3{background:var(--c3)}\n"
".lg i.kb{background:var(--bad)}\n"
".lg span[data-s]{cursor:pointer;user-select:none;padding:1px 8px;border-radius:11px;border:1px solid var(--line2)}\n"
".lg span[data-s] i{height:3px}\n"
".lg span.hint{opacity:.5;font-size:10px;margin-left:auto}\n"
".lg span[data-s]:hover{color:var(--acc)}\n"
".lg span.off,.dst div.off{opacity:.38;text-decoration:line-through}\n"
".lg span[data-s].off{border-style:dashed}\n"
".dst div[data-s]{cursor:pointer}\n"
"/* pas STAVU smycky GPSDO pod grafem: sloupec = cast okna, barva = stav (OFF/WAIT/FLL/LOCK/HOLD/bez dat) */\n"
".gpst{display:flex;height:9px;margin-top:6px;border:1px solid var(--line)}\n"
".gpst i{flex:1}\n"
".gpst i.s0{background:var(--line2)} .gpst i.s1{background:var(--warn)} .gpst i.s2{background:var(--c2)}\n"
".gpst i.s3{background:var(--ok)} .gpst i.s4{background:var(--acc)} .gpst i.sn{background:transparent}\n"
/* Prazdny stav ma vypadat jako zamer, ne jako chybejici text: mensi, prostrkany,
 * verzalkami a s vlastnim podkladem, aby prekryl mrizku pod sebou. */
".nod{position:absolute;inset:0;display:flex;align-items:center;justify-content:center;\n"
"color:var(--dim);font:10px/1 ui-monospace,Consolas,monospace;\n"
"letter-spacing:.14em;text-transform:uppercase;background:var(--pnl2)}\n"
"\n"
"/* ---- ovladani ---- */\n"
".ctl{display:flex;gap:16px;flex-wrap:wrap;align-items:flex-end}\n"
".grp{display:flex;flex-direction:column;gap:5px}\n"
".grp>span{font:9px/1 ui-monospace,Consolas,monospace;letter-spacing:.12em;color:var(--dim)}\n"
".seg{display:inline-flex;background:var(--pnl2);border:1px solid var(--line);padding:2px;gap:2px}\n"
".seg button{border:0;background:transparent;color:var(--ink2);\n"
"padding:7px 13px;font:12px/1 ui-monospace,Consolas,monospace;cursor:pointer}\n"
".seg button:hover:not(:disabled){color:var(--ink);background:var(--line)}\n"
".seg button.on{background:var(--acc);color:var(--bg);font-weight:600}\n"
".seg button.run.on{background:var(--ok);color:var(--bg)}\n"
".seg button.stop.on{background:var(--bad);color:var(--bg)}\n"
"button:disabled{opacity:.3;cursor:not-allowed}\n"
".btn{background:var(--pnl2);border:1px solid var(--line2);color:var(--ink);\n"
"padding:8px 15px;font:12px/1 ui-monospace,Consolas,monospace;cursor:pointer}\n"
".btn:hover:not(:disabled){border-color:var(--acc);color:var(--acc)}\n"
"input{background:var(--bg);border:1px solid var(--line2);color:var(--ink);\n"
"padding:8px 10px;font:12px ui-monospace,Consolas,monospace;width:150px}\n"
"input:focus{outline:0;border-color:var(--acc)}\n"
".lock{font:11px ui-monospace,Consolas,monospace;color:var(--warn);margin-top:9px}\n"
"\n"
"/* ---- radky ---- */\n"
".row{display:grid;grid-template-columns:76px 1fr 92px;gap:9px;align-items:center;\n"
"padding:4px 0;font:11px ui-monospace,Consolas,monospace}\n"
".row .n{color:var(--ink2)}\n"
".row .val{text-align:right;font-size:12px}\n"
".row .val[data-na]{color:var(--dim)}\n"
".bar{position:relative;height:8px;background:var(--track);border:1px solid var(--line);overflow:hidden}\n"
".bar i{position:absolute;left:0;top:0;bottom:0;background:var(--acc);transition:width .3s}\n"
".bar u{position:absolute;top:-1px;bottom:-1px;width:2px;background:var(--ink2);opacity:.7}\n"
".bar.ok i{background:var(--ok)} .bar.warn i{background:var(--warn)} .bar.bad i{background:var(--bad)}\n"
"\n"
"/* ---- gps ---- */\n"
".gps{display:flex;gap:15px;align-items:center;flex-wrap:wrap}\n"
".donut{width:92px;height:92px;border-radius:50%;flex:none;display:grid;place-items:center;\n"
"background:conic-gradient(var(--dim) 0deg,var(--track) 0deg)}\n"
".donut>div{width:70px;height:70px;border-radius:50%;background:var(--pnl);display:grid;\n"
"place-items:center;text-align:center;line-height:1.15}\n"
".donut b{font:21px ui-monospace,Consolas,monospace}\n"
".donut i{font:8px/1 ui-monospace,Consolas,monospace;color:var(--dim);font-style:normal;letter-spacing:.1em}\n"
".kv{display:grid;grid-template-columns:auto auto;gap:4px 13px;\n"
"font:11px ui-monospace,Consolas,monospace;align-content:center}\n"
".kv b{color:var(--dim);font-weight:400}\n"
".zoomable{cursor:zoom-in}\n"
".sky{margin-top:11px;text-align:center;cursor:zoom-in}\n"
".sky svg{width:160px;height:160px}\n"
".skc{fill:none;stroke:var(--line);stroke-width:1}\n"
".skt{fill:var(--dim);font:8px ui-monospace,monospace;text-anchor:middle}\n"
".skp{fill:var(--dim);font:7px ui-monospace,monospace;text-anchor:middle}\n"
"/* ---- stav / diagnostika ---- */\n"
".stg{display:grid;grid-template-columns:1fr auto;gap:5px 12px;\n"
"font:11px ui-monospace,Consolas,monospace;align-items:center}\n"
".stg b{color:var(--ink2);font-weight:400}\n"
".stg span{text-align:right;font-size:12px}\n"
".cok{padding:2px 8px;border-radius:3px;background:rgba(127,174,95,.18);color:var(--ok)}\n"
".cwarn{padding:2px 8px;border-radius:3px;background:rgba(224,168,58,.18);color:var(--warn)}\n"
".cbad{padding:2px 8px;border-radius:3px;background:rgba(204,95,95,.2);color:var(--bad)}\n"
"\n"
".tab{display:grid;grid-template-columns:auto 1fr auto;gap:3px 12px;\n"
"font:11px ui-monospace,Consolas,monospace;margin-top:9px}\n"
".tab b{color:var(--dim);font-weight:400}\n"
".tab span{text-align:right}\n"
".tab i{font-style:normal;color:var(--dim);font-size:10px;text-align:right}\n"
".tab span[data-st=ok]{color:var(--ok)} .tab span[data-st=bad]{color:var(--bad)}\n"
".ttl .r[data-st=ok]{color:var(--ok)} .ttl .r[data-st=bad]{color:var(--bad)}\n"
".ttl .r[data-st=na]{color:var(--dim)}\n"
".big{display:flex;align-items:baseline;gap:8px;margin:0 0 8px}\n"
".big b{font:600 24px/1 ui-monospace,Consolas,monospace;color:var(--acc)}\n"
".big b[data-na]{color:var(--dim)}\n"
".big span{font:9px/1 ui-monospace,Consolas,monospace;color:var(--dim);letter-spacing:.12em}\n"
/* Kuzel holdoveru: ilustrativni obalka driftu OCXO (sirka dle STAVU, jako na displeji). */
".cone{position:relative;height:58px;margin:4px 0 8px}\n"
".cone svg{display:block;width:100%;height:100%}\n"
".cone .cl,.cone .cr{position:absolute;top:2px;font:9px/1 ui-monospace,Consolas,monospace;color:var(--dim)}\n"
".cone .cl{left:2px} .cone .cr{right:2px}\n"
".warnrow{font:10px/1.5 ui-monospace,Consolas,monospace;color:var(--warn);margin-top:6px}\n"
/* Radek se ZJISTENIM (typ sumu), ne s varovanim -> klidna barva. */
".nrow{font:10px/1.5 ui-monospace,Consolas,monospace;color:var(--ink2);margin-top:6px}\n"
".cols{display:grid;grid-template-columns:repeat(auto-fit,minmax(290px,1fr));gap:12px}\n"
".msg{margin-top:9px;font:11px/1.6 ui-monospace,Consolas,monospace;color:var(--ink2);\n"
"white-space:pre-wrap;word-break:break-all;min-height:1.5em}\n"
".msg.err{color:var(--bad)} .msg.ok{color:var(--ok)}\n"
".log{max-height:170px;overflow:auto;margin-top:9px;border-top:1px solid var(--line);padding-top:7px}\n"
".log div{font:11px/1.6 ui-monospace,Consolas,monospace;color:var(--ink2);\n"
"border-bottom:1px solid var(--line);padding:3px 0}\n"
".log div b{color:var(--acc);font-weight:400}\n"
".log div.e{color:var(--bad)}\n"
"footer{color:var(--dim);font:10px ui-monospace,Consolas,monospace;text-align:center;padding:2px 0 10px}\n"
"\n"
"/* ---- detailni okno grafu ---- */\n"
".ovl{position:fixed;inset:0;background:rgba(0,0,0,.72);display:none;z-index:9;\n"
"padding:20px;overflow:auto}\n"
".ovl.on{display:block}\n"
".dlg{max-width:1180px;margin:0 auto;background:var(--pnl);border:1px solid var(--line2)}\n"
".dhead{display:flex;align-items:center;gap:10px;background:var(--hd);\n"
"border-bottom:1px solid var(--line);padding:9px 13px;\n"
"font:12px/1 ui-monospace,Consolas,monospace;letter-spacing:.08em;color:var(--acc)}\n"
".dhead .r{margin-left:auto}\n"
".dbody{padding:13px}\n"
".dcw{position:relative;height:min(52vh,430px);border:1px solid var(--line);\n"
"background:var(--pnl2);margin-bottom:10px}\n"
".dax{position:absolute;inset:0;pointer-events:none;font:10px ui-monospace,Consolas,monospace;color:var(--dim)}\n"
".dax b{position:absolute;right:6px;font-weight:400;transform:translateY(-50%);\n"
"background:var(--pnl2);padding:0 3px}\n"
".dax u{position:absolute;bottom:3px;text-decoration:none;transform:translateX(-50%)}\n"
".dax b.l{right:auto;left:6px}\n"
"/* Detail grafu (2026-10-17): pomocne osy byly malo kontrastni - mrizka --line2 a popisky --dim na tmavem panelu. */\n"
".dcw .g,.dcw .gv,.dcw .gm,.dcw .gvm{stroke:var(--ink2);opacity:.75}\n"
".dcw .dax{color:var(--ink2)}\n"
".dst{display:grid;grid-template-columns:repeat(auto-fit,minmax(128px,1fr));gap:1px;\n"
"background:var(--line);border:1px solid var(--line)}\n"
".dst div{background:var(--pnl2);padding:8px 10px}\n"
".dst .k{font:9px/1.4 ui-monospace,Consolas,monospace;color:var(--dim);letter-spacing:.08em}\n"
".dst .v{font:15px ui-monospace,Consolas,monospace;margin-top:2px}\n"
".dnote{font:10px/1.6 ui-monospace,Consolas,monospace;color:var(--dim);margin-top:9px}\n"
"/* ---- tabulka rad (detail teplot/napajeni/...) ---- */\n"
".dtab{margin-top:10px;border:1px solid var(--line);overflow:auto}\n"
".drow{display:grid;grid-template-columns:96px repeat(5,1fr);gap:8px;align-items:center;\n"
"padding:5px 10px;border-bottom:1px solid var(--line);\n"
"font:11px ui-monospace,Consolas,monospace}\n"
".drow:last-child{border-bottom:0}\n"
".drow[data-hd]{background:var(--hd);color:var(--dim);font-size:9px;letter-spacing:.1em}\n"
".drow b{font-weight:400;display:flex;align-items:center;gap:6px}\n"
".drow b em{width:10px;height:2px;font-style:normal;flex:none}\n"
".drow span{text-align:right}\n"
".drow span.hi{color:var(--ink)}\n"
"/* ---- tabulka druzic (detail GPS) ---- */\n"
".sattab{margin-top:10px;border:1px solid var(--line);max-height:34vh;overflow:auto}\n"
".satrow{display:grid;grid-template-columns:52px 74px 62px 62px 1fr 62px;gap:9px;\n"
"align-items:center;padding:5px 10px;border-bottom:1px solid var(--line);\n"
"font:11px ui-monospace,Consolas,monospace}\n"
".satrow:last-child{border-bottom:0}\n"
".satrow b{color:var(--ink);font-weight:600}\n"
".satrow i{color:var(--dim);font-style:normal;font-size:10px}\n"
".satrow u{color:var(--ink2);text-decoration:none;font-size:10px}\n"
".satrow em{text-align:right;font-style:normal;color:var(--ink)}\n"
".satbar{height:7px;background:var(--track);border:1px solid var(--line);overflow:hidden}\n"
".satbar span{display:block;height:100%}\n"
/* ---- tabulka trvaleho zaznamniku chyb (okno CHYBY, /api/errlog) ---- */
".etab{margin-top:10px;border:1px solid var(--line);max-height:34vh;overflow:auto}\n"
".erow{display:grid;grid-template-columns:64px 70px 1fr 34px;gap:9px;align-items:start;\n"
"padding:5px 10px;border-bottom:1px solid var(--line);\n"
"font:11px ui-monospace,Consolas,monospace}\n"
".erow:last-child{border-bottom:0}\n"
".erow[data-hd]{background:var(--hd);color:var(--dim);font-size:9px;letter-spacing:.1em}\n"
".erow u{color:var(--ink2);text-decoration:none}\n"
".erow b{font-weight:600}\n"
".erow b[data-k=bad]{color:var(--bad)}\n"
".erow b[data-k=dim]{color:var(--dim)}\n"
".erow b[data-k=warn]{color:var(--warn)}\n"
".erow em{font-style:normal;color:var(--ink2);text-align:right}\n"
"</style></head><body><div class='wrap'>\n"
"\n"
/* Sdilene SVG prechody. Jeden skryty <svg> na zacatku dokumentu; ostatni grafy
 * se na nej odkazuji pres `fill=url(#g0)` - `url(#id)` plati v ramci CELEHO
 * dokumentu, takze staci definovat jednou misto <defs> v kazdem grafu.
 * Barvy jdou pres CSS tridy na <stop> (`stop-color:var(--c0)`), aby prechody
 * respektovaly prepnuti tematu - napsat je natvrdo do atributu by je zmrazilo. */
"<svg class='defs' aria-hidden='true'><defs>\n"
"<linearGradient id='g0' x1='0' y1='0' x2='0' y2='1'>\n"
"<stop offset='0' class='sa0'/><stop offset='1' class='sb0'/></linearGradient>\n"
"<linearGradient id='g1' x1='0' y1='0' x2='0' y2='1'>\n"
"<stop offset='0' class='sa1'/><stop offset='1' class='sb1'/></linearGradient>\n"
"<linearGradient id='gb' x1='0' y1='0' x2='0' y2='1'>\n"
"<stop offset='0' class='sab'/><stop offset='1' class='sbb'/></linearGradient>\n"
"</defs></svg>\n"
"\n"
"<header>\n"
"<div class='brand'><b>GPSDO / CITAC KMITOCTU</b><span id='ip'></span></div>\n"
"<span class='pill'><i class='dot' id='dLink'></i><span id='tLink'>FPGA</span></span>\n"
"<span class='pill'><i class='dot' id='dGps'></i><span id='tGps'>GPS</span></span>\n"
"<span class='pill'><i class='dot' id='dRef'></i><span id='tRef'>REF</span></span>\n"
"<span class='pill'><i class='dot' id='dRun'></i><span id='tRun'>STAV</span></span>\n"
"<button class='tbtn' id='bTheme'>VZHLED</button>\n"
"</header>\n"
"\n"
"<div class='nav'>\n"
"<a href='#cFreq'>KMITOCET</a><a href='#cAdev'>ALLAN</a><a href='#cStat'>STATISTIKA</a>\n"
"<a href='#cUnc'>NEJISTOTA</a><a href='#cHist'>HISTOGRAM</a><a href='#cDev'>ODCHYLKA</a>\n"
"<a href='#cSpec'>SPEKTRO</a><a href='#cPn'>FAZ. SUM</a><a href='#cTfom'>HOLDOVER</a>\n"
"<a href='#cDual'>DVOJKANAL</a><a href='#cLink'>LINKA</a><a href='#cRf'>RF VSTUP</a>\n"
"<a href='#cRef'>REFERENCE</a>\n"
"<a href='#cTemp'>TEPLOTY</a><a href='#cPwr'>NAPAJENI</a><a href='#cGq'>GPS</a>\n"
"<a href='#cStav'>STAV</a><a href='#cMath'>MATH</a><a href='#cScpi'>SCPI</a>\n"
"</div>\n"
"\n"
"<div class='alarm' id='alarm'></div>\n"
"\n"
"<div class='hero' id='hero'>\n"
"<div class='hlbl'>KMITOCET<span id='simTag' class='simtag'>EMULACE (fpgasim) - NENI MERENI</span>\n"
"<span id='staleTag' class='staletag'>ZASTARALE - SPOJENI NEODPOVIDA</span></div>\n"
"<div class='freq mono' id='freq' data-na='1'>--</div>\n"
"<div class='why' id='why'></div>\n"
"<div class='hgrid'>\n"
"<div><div class='k'>PERIODA</div><div class='v' id='mPer' data-na='1'>--</div></div>\n"
"<div><div class='k'>KANAL B</div><div class='v' id='mF16' data-na='1'>--</div></div>\n"
"<div><div class='k'>BRANA NASTAV.</div><div class='v' id='mGset'>--</div></div>\n"
"<div><div class='k'>BRANA ZMERENA</div><div class='v' id='mGact' data-na='1'>--</div></div>\n"
"<div><div class='k'>VSTUP</div><div class='v' id='mChan'>--</div></div>\n"
"<div><div class='k'>DOBA BEHU</div><div class='v' id='mUp'>--</div></div>\n"
"</div>\n"
"</div>\n"
"\n"
"<div class='card'>\n"
"<div class='ttl'>[ OVLADANI ]<span class='r' id='lastUpd'></span></div>\n"
"<div class='ctl'>\n"
"<div class='grp'><span>MERENI</span><div class='seg' id='segRun'>\n"
"<button class='run' data-r='1'>RUN</button><button class='stop' data-r='0'>STOP</button></div></div>\n"
"<div class='grp'><span>BRANA</span><div class='seg' id='segGate'>\n"
"<button data-g='0'>0,05 s</button><button data-g='1'>0,1 s</button>\n"
"<button data-g='2'>0,25 s</button><button data-g='3'>1 s</button>\n"
"<button data-g='4'>10 s</button><button data-g='5'>100 s</button></div></div>\n"
"<div class='grp'><span>VSTUP</span><div class='seg' id='segChan'>\n"
"<button data-c='0'>A</button><button data-c='1'>B</button></div></div>\n"
"<div class='grp'><span>KANALY</span><div class='seg' id='segDual'>\n"
"<button data-k='0'>JEDEN</button><button data-k='1'>A + B</button></div></div>\n"
"<div class='grp'><span>OKNO GRAFU</span><div class='seg' id='segWin'>\n"
"<button data-w='60'>1 min</button><button data-w='300'>5 min</button>\n"
"<button data-w='900'>15 min</button><button data-w='3600'>1 h</button>\n"
"<button data-w='21600'>6 h</button><button data-w='86400'>24 h</button>\n"
"<button data-w='604800'>7 dni</button>\n"
"<button data-w='2592000'>30 dni</button></div></div>\n"
"<div class='grp'><span>EXPORT</span><button class='btn' id='bCsv'>CSV</button></div>\n"
/* Tri palety byly plne definovane uz driv, ale `<html data-t=amber>` bylo
 * natvrdo -> ZADNA z nich nebyla dosazitelna. Svetla se hodi na denni svetlo
 * u pristroje, modra k tisku. Volba se uklada spolu s ostatnimi (`gpref`). */
"<div class='grp'><span>VZHLED</span><div class='seg' id='segTheme'>\n"
"<button data-t='amber'>JANTAR</button><button data-t='blue'>MODRA</button>\n"
"<button data-t='light'>SVETLA</button></div></div>\n"
/* Zmrazeni = referencni krivky pod zivymi. Odpovida na otazku, kterou si clovek
 * u GPSDO klade porad: zmenilo se to potom, co jsem neco udelal? */
"<div class='grp'><span>POROVNANI</span><button class='btn' id='bFreeze'>ZMRAZIT</button></div>\n"
"</div>\n"
"<div class='lock' id='lock'></div>\n"
"<div class='msg' id='msg'></div>\n"
"<div class='nrow' id='frzNote'></div>\n"
"<div class='warnrow' id='dlNote'></div>\n"
"</div>\n"
"\n"
"<div class='charts'>\n"
"\n"
"<div class='card' id='cFreq'>\n"
"<div class='ttl'>[ KMITOCET ]<span class='zo'>klikni = detail</span><span class='r mono' id='stFreq'>--</span></div>\n"
"<div class='cw' data-z='freq'>\n"
"<div class='pa'>\n"
"<svg viewBox='0 0 100 100' preserveAspectRatio='none'>\n"
"<g id='gyFreq'></g>\n"
"<line class='gv' x1='25' y1='0' x2='25' y2='100'/><line class='gv' x1='50' y1='0' x2='50' y2='100'/><line class='gv' x1='75' y1='0' x2='75' y2='100'/>\n"
"<polygon class='env' id='envFreq'/>\n"
"<polyline class='ln rf' id='rFreq'/>\n"
"<polygon class='ar' id='aFreq'/><polyline class='ln s0' id='lFreq'/>\n"
"<polyline class='ln fit s1' id='lFit'/>\n"
"</svg>\n"
"<div class='yl' id='ylFreq'></div>\n"
"<div class='xl' id='xlFreq'></div>\n"
"<div class='nod' id='nFreq'>ceka na mereni...</div>\n"
"<i class='eod' id='efreq'></i>\n"
"</div>\n"
"</div>\n"
"<div class='lg'><span><i class='k0'></i>odchylka od prumeru okna</span>\n"
"<span><i class='k1'></i>linearni proklad (drift)</span></div>\n"
"</div>\n"
"\n"
"<div class='card' id='cDual'>\n"
"<div class='ttl'>[ DVOJKANAL ]<span class='r mono' id='stDual'>--</span></div>\n"
"<div class='tab' id='tDual'></div>\n"
"<div class='nrow' id='dualNote'></div>\n"
"<div class='warnrow' id='dualWarn'></div>\n"
"</div>\n"
"\n"
"<div class='card' id='cTemp'>\n"
"<div class='ttl'>[ TEPLOTY ]<span class='zo'>klikni = detail</span><span class='r mono' id='stTemp'>--</span></div>\n"
"<div class='cw' data-z='temp'>\n"
"<div class='pa'>\n"
"<svg viewBox='0 0 100 100' preserveAspectRatio='none'>\n"
"<g id='gyTemp'></g>\n"
"<line class='gv' x1='25' y1='0' x2='25' y2='100'/><line class='gv' x1='50' y1='0' x2='50' y2='100'/><line class='gv' x1='75' y1='0' x2='75' y2='100'/>\n"
"<polyline class='ln s0' id='lT0'/><polyline class='ln s1' id='lT1'/>\n"
"<polyline class='ln s2' id='lT2'/><polyline class='ln s3' id='lT3'/>\n"
"</svg>\n"
"<div class='yl' id='ylTemp'></div>\n"
"<div class='xl' id='xlTemp'></div>\n"
"<div class='nod' id='nTemp'>ceka na data...</div>\n"
"<i class='eod' id='etemp'></i>\n"
"</div>\n"
"</div>\n"
"<div class='lg'><span data-g='temp' data-s='0'><i class='k0'></i>OCXO</span><span data-g='temp' data-s='1'><i class='k1'></i>deska</span>\n"
"<span data-g='temp' data-s='2'><i class='k2'></i>MCU</span><span data-g='temp' data-s='3'><i class='k3'></i>FPGA</span><span class='hint'>klik na krivku = skryt / zobrazit</span></div>\n"
"</div>\n"
"\n"
"<div class='card'>\n"
"<div class='ttl'>[ OCXO Vc ]<span class='zo'>klikni = detail</span><span class='r mono' id='stVc'>--</span></div>\n"
"<div class='cw' data-z='vc' style='--pl:64px;--pr:50px'>\n"
"<div class='pa'>\n"
"<svg viewBox='0 0 100 100' preserveAspectRatio='none'>\n"
"<g id='gyVc'></g>\n"
"<line class='gv' x1='25' y1='0' x2='25' y2='100'/><line class='gv' x1='50' y1='0' x2='50' y2='100'/><line class='gv' x1='75' y1='0' x2='75' y2='100'/>\n"
"<polygon class='ar f1' id='aVc'/><polyline class='ln s1' id='lVc'/><polyline class='ln s0' id='lVcD'/>\n"
"</svg>\n"
"<div class='yl' id='ylVc'></div>\n"
"<div class='yl yr' id='yrVc'></div>\n"
"<div class='xl' id='xlVc'></div>\n"
"<div class='nod' id='nVc'>ceka na data...</div>\n"
"<i class='eod' id='evc'></i>\n"
"</div>\n"
"</div>\n"
"<div class='lg'><span data-g='vc' data-s='0'><i class='k1'></i>Vc namereno (ADC, EFC 0-4 V)</span><span data-g='vc' data-s='1'><i class='k0'></i>povel DAC</span><span class='mono' id='vcDac'>--</span>\n"
"<span class='mono' id='vcRng' style='display:none;color:var(--warn)'></span>\n"
"<span class='mono' id='vcGps'>GPSDO --</span><span class='hint'>klik na krivku = skryt / zobrazit</span></div>\n"
"</div>\n"
"\n"
"<div class='card' id='cGp'>\n"
"<div class='ttl'>[ GPSDO: TIE a stav smycky ]<span class='zo'>klikni = detail</span><span class='r mono' id='stGp'>--</span></div>\n"
"<div class='ctl'>\n"
"<div class='grp'><span>ZOBRAZ</span><div class='seg' id='segGp'>\n"
"<button data-p='0'>TIE ns</button><button data-p='1'>y ppb</button><button data-p='2'>KOD DAC</button></div></div>\n"
"</div>\n"
"<div class='cw' data-z='gp' style='--pl:64px'>\n"
"<div class='pa'>\n"
"<svg viewBox='0 0 100 100' preserveAspectRatio='none'>\n"
"<g id='gyGp'></g>\n"
"<line class='gv' x1='25' y1='0' x2='25' y2='100'/><line class='gv' x1='50' y1='0' x2='50' y2='100'/><line class='gv' x1='75' y1='0' x2='75' y2='100'/>\n"
"<polyline class='ln s0' id='lGp'/>\n"
"</svg>\n"
"<div class='yl' id='ylGp'></div>\n"
"<div class='xl' id='xlGp'></div>\n"
"<div class='nod' id='nGp'>ceka na data...</div>\n"
"<i class='eod' id='egp'></i>\n"
"</div>\n"
"</div>\n"
"<div class='gpst' id='gpStrip'></div>\n"
"<div class='lg'><span class='mono' id='gpInfo'>GPSDO --</span></div>\n"
"<div class='lg'><span><i class='k3'></i>LOCK</span><span><i class='k2'></i>FLL</span><span><i class='k0'></i>HOLD</span><span><i class='kb'></i>WAIT/OFF</span></div>\n"
"</div>\n"
"\n"
"<div class='card' id='cPwr'>\n"
"<div class='ttl'>[ NAPAJENI ]<span class='zo'>klikni = detail</span><span class='r mono' id='stPwr'>--</span></div>\n"
"<div class='cw' data-z='pwr'>\n"
"<div class='pa'>\n"
"<svg viewBox='0 0 100 100' preserveAspectRatio='none'>\n"
"<g id='gyPwr'></g>\n"
"<line class='gv' x1='25' y1='0' x2='25' y2='100'/><line class='gv' x1='50' y1='0' x2='50' y2='100'/><line class='gv' x1='75' y1='0' x2='75' y2='100'/>\n"
"<polyline class='ln s0' id='lP0'/><polyline class='ln s3' id='lP1'/>\n"
"<polyline class='ln s1' id='lP2'/><polyline class='ln s2' id='lP3'/>\n"
"</svg>\n"
"<div class='yl' id='ylPwr'></div>\n"
"<div class='xl' id='xlPwr'></div>\n"
"<div class='nod' id='nPwr'>ceka na data...</div>\n"
"<i class='eod' id='epwr'></i>\n"
"</div>\n"
"</div>\n"
"<div class='lg'><span data-g='pwr' data-s='0'><i class='k0'></i>3V3</span><span data-g='pwr' data-s='1'><i class='k3'></i>5 V</span>\n"
"<span data-g='pwr' data-s='2'><i class='k1'></i>VREF</span><span data-g='pwr' data-s='3'><i class='k2'></i>VBAT</span><span class='hint'>klik na krivku = skryt / zobrazit</span></div>\n"
"</div>\n"
"\n"
"</div>\n"
"\n"
"<div class='charts'>\n"
"\n"
"<div class='card' id='cAdev'>\n"
"<div class='ttl'>[ ALLAN sigma_y(tau) ]<span class='zo'>klikni = detail</span><span class='r mono' id='stAdev'>--</span></div>\n"
"<div class='big'><b id='aHead' data-na='1'>--</b><span id='aHeadL'>SIGMA_Y</span></div>\n"
"<div class='ctl'>\n"
"<div class='grp'><span>METRIKA</span><div class='seg' id='segMet'>\n"
"<button data-m='adev'>ADEV</button><button data-m='tdev'>TDEV</button>\n"
"<button data-m='mtie'>MTIE</button></div></div>\n"
"<div class='grp'><span>BODY/DEK</span><div class='seg' id='segDen'>\n"
"<button data-d='3'>3</button><button data-d='5'>5</button><button data-d='9'>9</button></div></div>\n"
"</div>\n"
"<div class='cw' data-z='adev'>\n"
"<div class='pa'>\n"
"<svg viewBox='0 0 100 100' preserveAspectRatio='none'>\n"
"<g id='gyAd'></g>\n"
"<g id='gxAd'></g>\n"
"<polyline class='ln rf' id='rAdev'/>\n"
"<polyline class='ln fl' id='lAdevF'/>\n"
"<polyline class='ln s3' id='lAdev'/>\n"
"</svg>\n"
"<div class='yl' id='ylAd'></div>\n"
"<div class='xl' id='xlAd'></div>\n"
"<div class='nod' id='nAdev'>ceka na mereni z FPGA...</div>\n"
"</div>\n"
"</div>\n"
"<div class='tab' id='tAdev'></div>\n"
"<div class='nrow' id='nzAd'></div>\n"
"<div class='warnrow' id='aWarn'></div>\n"
"</div>\n"
"\n"
"<div class='card'>\n"
"<div class='ttl'>[ DRIFT A OFFSET ]<span class='r mono' id='stDrift'>--</span></div>\n"
"<div class='big'><b id='dHead' data-na='1'>--</b><span>ZA DEN</span></div>\n"
"<div class='tab' id='tDrift'></div>\n"
"<div class='ctl' style='margin-top:11px'>\n"
"<div class='grp'><span>NOMINAL [Hz]</span><input id='nom' class='mono' placeholder='10000000'></div>\n"
"<div class='grp'><span>&nbsp;</span><button class='btn' id='bNom'>= AKTUALNI</button></div>\n"
"</div>\n"
"<div class='warnrow' id='dWarn'></div>\n"
"</div>\n"
"\n"
"</div>\n"
"\n"
"<div class='cols'>\n"
"<div class='card' id='cStat'>\n"
"<div class='ttl'>[ STATISTIKA MERENI ]<span class='r mono' id='stStat'>--</span></div>\n"
"<div class='ctl'>\n"
"<div class='grp'><span>VELICINA</span><div class='seg' id='segStat'>\n"
"<button data-s='0'>FREKV.</button><button data-s='1'>PERIODA</button>\n"
"</div></div>\n"
"</div>\n"
"<div class='tab' id='tStat'></div>\n"
"<div class='warnrow' id='sWarn'></div>\n"
"</div>\n"
"\n"
"<div class='card' id='cUnc'>\n"
"<div class='ttl'>[ NEJISTOTA MERENI ]<span class='r mono' id='stUnc'>--</span></div>\n"
"<div class='big'><b id='uHead' data-na='1'>--</b><span>U (k=2)</span></div>\n"
"<div class='tab' id='tUnc'></div>\n"
"<div class='warnrow' id='uWarn'></div>\n"
"</div>\n"
"\n"
"<div class='card' id='cHist'>\n"
"<div class='ttl'>[ HISTOGRAM ]<span class='zo'>klikni = detail</span><span class='r mono' id='stHist'>--</span></div>\n"
"<div class='cw' data-z='hist'>\n"
"<div class='pa'>\n"
"<svg viewBox='0 0 100 100' preserveAspectRatio='none'>\n"
"<g id='gyH'></g>\n"
"<g id='hBars'></g>\n"
"<line class='ln s3' id='hMean' x1='0' y1='0' x2='0' y2='100'/>\n"
"<line class='ln s1' id='hMed' x1='0' y1='0' x2='0' y2='100'/>\n"
"</svg>\n"
"<div class='yl' id='ylH'></div>\n"
"<div class='xl' id='xlH'></div>\n"
"<div class='nod' id='nHist'>ceka na mereni z FPGA...</div>\n"
"</div>\n"
"</div>\n"
"<div class='lg'><span><i class='k3'></i>prumer</span><span><i class='k1'></i>median</span>\n"
"<span><i class='kb'></i>nad 2 sigma</span></div>\n"
"<div class='warnrow' id='hWarn'></div>\n"
"</div>\n"
"</div>\n"
"\n"
"<div class='cols'>\n"
"<div class='card' id='cDev'>\n"
"<div class='ttl'>[ ODCHYLKA x N ]<span class='r mono' id='stDev'>--</span></div>\n"
"<div class='big'><b id='dvHead' data-na='1'>--</b><span id='dvMulL'>x1</span></div>\n"
"<div class='tab' id='tDev'></div>\n"
"<div class='ctl' style='margin-top:11px'>\n"
"<div class='grp'><span>ZESILENI</span><div class='seg' id='segMul'>\n"
"<button data-x='1'>x1</button><button data-x='10'>x10</button>\n"
"<button data-x='100'>x100</button><button data-x='1000'>x1k</button>\n"
"<button data-x='1000000'>x1M</button></div></div>\n"
"<div class='grp'><span>&nbsp;</span><button class='btn' id='bNul'>NUL (f0 = ted)</button></div>\n"
"</div>\n"
"<div class='warnrow' id='dvWarn'></div>\n"
"</div>\n"
"\n"
"<div class='card' id='cSpec'>\n"
"<div class='ttl'>[ SPEKTROGRAM Df ]<span class='zo'>klikni = detail</span><span class='r mono' id='stSpec'>--</span></div>\n"
"<div class='cw' data-z='spec'>\n"
"<div class='pa'>\n"
"<svg viewBox='0 0 100 100' preserveAspectRatio='none'><g id='specBars'></g></svg>\n"
"<div class='yl' id='ylSp'></div>\n"
"<div class='nod' id='nSpec'>ceka na mereni...</div>\n"
"</div>\n"
"</div>\n"
"<div class='xl' id='xlSp'></div>\n"
"<div class='warnrow' id='spWarn'></div>\n"
"</div>\n"
"</div>\n"
"\n"
"<div class='cols'>\n"
"<div class='card' id='cGq'>\n"
"<div class='ttl'>[ KVALITA GPS V CASE ]<span class='zo'>klikni = detail</span><span class='r mono' id='stGq'>--</span></div>\n"
"<div class='cw' data-z='gq'>\n"
"<div class='pa'>\n"
"<svg viewBox='0 0 100 100' preserveAspectRatio='none'>\n"
"<g id='gyGq'></g>\n"
"<polyline class='ln s3' id='lSat'/><polyline class='ln s1' id='lHdop'/>\n"
"</svg>\n"
"<div class='yl' id='ylGq'></div>\n"
"<div class='xl' id='xlGq'></div>\n"
"<div class='nod' id='nGq'>ceka na GPS...</div>\n"
"</div>\n"
"</div>\n"
"<div class='lg'><span><i class='k3'></i>druzice</span><span><i class='k1'></i>HDOP</span></div>\n"
"<div class='warnrow' id='gqWarn'></div>\n"
"</div>\n"
"\n"
"<div class='card' id='cPn'>\n"
"<div class='ttl'>[ FAZOVY SUM L(f) ]<span class='zo'>klikni = detail</span><span class='r mono' id='stPn'>--</span></div>\n"
"<div class='big'><b id='pnHead' data-na='1'>--</b><span>dBc/Hz</span></div>\n"
"<div class='cw' data-z='pn'>\n"
"<div class='pa'>\n"
"<svg viewBox='0 0 100 100' preserveAspectRatio='none'>\n"
"<g id='gyPn'></g>\n"
"<g id='gxPn'></g>\n"
"<polyline class='ln rf' id='rPn'/>\n"
"<polyline class='ln s2' id='lPn'/>\n"
"</svg>\n"
"<div class='yl' id='ylPn'></div>\n"
"<div class='nod' id='nPn'>ceka na mereni...</div>\n"
"</div>\n"
"</div>\n"
"<div class='xl' id='xlPn'></div>\n"
"<div class='warnrow' id='pnWarn'></div>\n"
"</div>\n"
"\n"
"<div class='card' id='cTfom'>\n"
"<div class='ttl'>[ HOLDOVER / TFOM ]<span class='r mono' id='stTf'>--</span></div>\n"
"<div class='big'><b id='tfHead' data-na='1'>--</b><span id='tfLbl'></span></div>\n"
"<div class='cone'><svg viewBox='0 0 100 40' preserveAspectRatio='none'>\n"
"<line class='g' x1='0' x2='100' y1='20' y2='20' />\n"
"<polygon id='cnFill' points='' />\n"
"<polyline class='ln' id='cnTop' points='' /><polyline class='ln' id='cnBot' points='' />\n"
"</svg><span class='cl'>drift OCXO</span><span class='cr' id='cnLbl'>+1 h</span></div>\n"
"<div class='tab' id='tTf'></div>\n"
"<div class='warnrow' id='tfWarn'></div>\n"
"</div>\n"
"</div>\n"
"\n"
"<div class='cols'>\n"
"<div class='card'><div class='ttl'>[ TEPLOTY ]<span class='zo'>klikni = detail</span></div>\n"
"<div id='gTemp' class='zoomable' data-z='temp'></div></div>\n"
"<div class='card'><div class='ttl'>[ NAPAJENI ]<span class='zo'>klikni = detail</span></div>\n"
"<div id='gPwr' class='zoomable' data-z='pwr'></div></div>\n"
"<div class='card'><div class='ttl'>[ GPS ]<span class='zo'>klikni = detail</span>\n"
"<span class='r mono' id='gHdop'>--</span></div>\n"
"<div class='gps zoomable' data-z='gps'>\n"
"<div class='donut' id='dnut'><div><b id='dnN'>--</b><i>SAT</i></div></div>\n"
"<div class='kv'>\n"
"<b>FIX</b><span id='gFix'>--</span><b>CAS UTC</b><span id='gTime'>--</span>\n"
"<b>POLOHA</b><span id='gPos'>--</span><b>VYSKA</b><span id='gAlt'>--</span>\n"
"<b>REFERENCE</b><span id='gRef'>--</span><b>RF</b><span id='gRf'>--</span>\n"
"</div>\n"
"</div>\n"
"<div class='row' style='margin-top:9px'><div class='n'>RF</div>\n"
"<div class='bar' id='bRf'><i style='width:0%'></i></div><div class='val' id='vRf'>--</div></div>\n"
"<div class='sky' data-z='gps'><svg viewBox='-100 -100 200 200' preserveAspectRatio='xMidYMid meet'>\n"
"<circle class='skc' r='92'/><circle class='skc' r='61'/><circle class='skc' r='31'/>\n"
"<line class='skc' x1='-92' y1='0' x2='92' y2='0'/><line class='skc' x1='0' y1='-92' x2='0' y2='92'/>\n"
"<text class='skt' x='0' y='-95'>S</text><text class='skt' x='0' y='101'>J</text>\n"
"<text class='skt' x='99' y='3'>V</text><text class='skt' x='-99' y='3'>Z</text>\n"
"<g id='skg'></g></svg>\n"
"<div style='font:9px ui-monospace,monospace;color:var(--dim)'>sky plot - stred = zenit, barva = C/N0</div></div>\n"
"</div>\n"
"</div>\n"
"\n"
"<div class='cols'>\n"
"<div class='card' id='cLink'>\n"
"<div class='ttl'>[ LINKA FPGA / CITAC ]<span class='r mono' id='stLink'>--</span></div>\n"
"<div class='tab' id='tLnk'></div>\n"
"<div class='warnrow' id='linkWarn'></div>\n"
"</div>\n"
"\n"
"<div class='card' id='cRf'>\n"
"<div class='ttl'>[ RF VSTUP / AD8307 ]<span class='r mono' id='stRf'>--</span></div>\n"
"<div class='tab' id='tRf'></div>\n"
"<div class='nrow' id='rfNote'></div>\n"
"</div>\n"
"\n"
"<div class='card' id='cRef'>\n"
"<div class='ttl'>[ REFERENCE Si5356 ]<span class='r mono' id='stRef2'>--</span></div>\n"
"<div class='tab' id='tRef2'></div>\n"
"<div class='nrow' id='refNote'></div>\n"
"</div>\n"
"\n"
"<div class='card' id='cStav'><div class='ttl'>[ STAV / DIAGNOSTIKA ]</div>\n"
"<div class='stg' id='stg'></div></div>\n"
"\n"
"<div class='card' id='cMath'><div class='ttl'>[ MATH / LIMITY ]<span class='r' id='vVerdict'>--</span></div>\n"
"<div class='big'><b id='mathOut' class='mono' style='font-size:15px'>Y = --</b></div>\n"
"<div class='ctl'><div class='grp'><span>M (nasobic)</span><input id='mM' class='mono' style='width:100px' value='1'></div>\n"
"<div class='grp'><span>B [Hz]</span><input id='mB' class='mono' style='width:100px' value='0'></div>\n"
"<div class='grp'><span>&nbsp;</span><button class='btn' id='bMath'>MATH --</button></div></div>\n"
"<div class='ctl' style='margin-top:9px'><div class='grp'><span>&nbsp;</span><button class='btn' id='bNull'>NULL: zachytit</button></div>\n"
"<div class='grp'><span>&nbsp;</span><button class='btn' id='bNullOff'>NULL: vypnout</button></div></div>\n"
"<div class='ctl' style='margin-top:9px'><div class='grp'><span>LIMIT LO [Hz]</span><input id='mLo' class='mono' style='width:120px'></div>\n"
"<div class='grp'><span>LIMIT HI [Hz]</span><input id='mHi' class='mono' style='width:120px'></div>\n"
"<div class='grp'><span>&nbsp;</span><button class='btn' id='bLim'>LIMITY --</button></div></div>\n"
"<div class='msg' id='mmsg'></div></div>\n"
"\n"
"<div class='card'><div class='ttl'>[ CAS (RTC / UTC) ]</div>\n"
"<div class='ctl'><div class='grp'><span>DATUM (RRRR,MM,DD)</span><input id='rD' class='mono' style='width:150px' placeholder='2026,08,24'></div></div>\n"
"<div class='ctl' style='margin-top:9px'><div class='grp'><span>CAS (HH,MM,SS)</span><input id='rT' class='mono' style='width:150px' placeholder='12,00,00'></div>\n"
"<div class='grp'><span>&nbsp;</span><button class='btn' id='bRtc'>NASTAVIT</button></div></div>\n"
"<div class='msg' id='rmsg'>Rucni cas ma smysl jen bez GPS anteny - GPS ho pak zase prepise.</div></div>\n"
"</div>\n"
"\n"
"<div class='card' id='cScpi'>\n"
"<div class='ttl'>[ SCPI KONZOLE ]<span class='r'>Enter odesle</span></div>\n"
"<div class='ctl'>\n"
"<div class='grp'><span>PRIKAZ</span><input id='c' style='width:300px' placeholder='MEAS:FREQ?'></div>\n"
"<div class='grp'><span>&nbsp;</span><button class='btn' id='bSend'>ODESLAT</button></div>\n"
"<div class='grp'><span>&nbsp;</span><button class='btn' id='bClr'>VYCISTIT</button></div>\n"
"</div>\n"
"<div class='log' id='log'></div>\n"
"</div>\n"
"\n"
"<div class='card' id='cErr'>\n"
"<div class='ttl'>[ CHYBY / LOG ]<span class='r mono' id='stErr'>--</span></div>\n"
"<div class='etab' id='errBody'></div>\n"
"<div class='ctl' style='margin-top:9px'>\n"
"<div class='grp'><span>&nbsp;</span><button class='btn' id='bErrNewer'>NOVEJSI</button></div>\n"
"<div class='grp'><span>&nbsp;</span><button class='btn' id='bErrOlder'>STARSI</button></div>\n"
"</div>\n"
"<div class='nrow' id='errNote'>Nejnovejsi udalosti nahore. NOVEJSI/STARSI strankuji po 20.</div>\n"
"</div>\n"
"\n"
"<div class='card'>\n"
"<div class='ttl'>[ PRISTUP ]</div>\n"
"<div class='ctl'>\n"
"<div class='grp'><span>JMENO</span><input id='u' value='admin'></div>\n"
"<div class='grp'><span>HESLO</span><input id='p' type='password'></div>\n"
"<div class='grp'><span>&nbsp;</span><button class='btn' id='bLogin'>PRIHLASIT</button></div>\n"
"</div>\n"
"<div class='msg' id='amsg'></div>\n"
"</div>\n"
"\n"
"<footer id='ft'></footer>\n"
"</div>\n"
"\n"
"<div class='ovl' id='ovl'><div class='dlg'>\n"
"<div class='dhead'><span id='dTtl'>DETAIL</span>\n"
"<span class='r'><button class='tbtn' id='dAdRst' style='display:none'>RESET ALLAN</button> <button class='tbtn' id='dX'>ZAVRIT [ESC]</button></span></div>\n"
"<div class='ctl' id='dAdCtl' style='display:none;padding:8px 13px 0'>\n"
"<div class='grp'><span>METRIKA</span><div class='seg' id='segMet2'>\n"
"<button data-m='adev'>ADEV</button><button data-m='tdev'>TDEV</button>\n"
"<button data-m='mtie'>MTIE</button></div></div>\n"
"<div class='grp'><span>BODY/DEK</span><div class='seg' id='segDen2'>\n"
"<button data-d='3'>3</button><button data-d='5'>5</button><button data-d='9'>9</button></div></div>\n"
"</div>\n"
"<div class='dbody'>\n"
"<div class='dcw'><svg id='dSvg' viewBox='0 0 100 100' preserveAspectRatio='none'></svg>\n"
"<div class='dax' id='dAx'></div></div>\n"
"<div class='dst' id='dSt'></div>\n"
"<div id='dSat'></div>\n"
"<div class='dnote' id='dNote'></div>\n"
"</div></div></div>\n"
"\n"
"<script>\n"
"var $=function(i){return document.getElementById(i);};\n"
"var SVGNS='http://www.w3.org/2000/svg';\n"
"var GATE=[0.05,0.1,0.25,1,10,100];   /* stejne presety jako scpi_gate_s (firmware) */\n"
"var MAXH=3600, win=300;\n"
"var H={f:[],t0:[],t1:[],t2:[],t3:[],vc:[],vd:[],p0:[],p1:[],p2:[],p3:[],ns:[],hd:[],gx:[],gy:[],gc:[],gs:[]};\n"
"var NOMV={p0:3300,p1:5000,p2:2500,p3:3300};\n"
"var lastOk=0, zoom=null, pollTimer=0;\n"
"var lastPush=0;   /* [s] posledni vzorek v historii grafu - throttle 1 Hz (F-0080) */\n"
"/* Pocet vyjimek pri vykreslovani (F-0081). Drive je SSE cesta polykala prazdnym\n"
"   `catch(e){}` a poll je hlasil jako spojeni selhalo, tedy jako chybu SITE.\n"
"   Tichy preskok smi byt tichy jen kdyz je SPOCITANY (L-0017) - cislo je videt\n"
"   v paticce a prvni vyskyt to rekne i nahlas. */\n"
"var renderErr=0;\n"
"function renderFail(e){\n"
"  renderErr++;\n"
"  if(renderErr===1) say('msg','chyba vykresleni: '+e+' - data ze site chodi, chyba je v teto strance','err');\n"
"}\n"
"\n"
"/* -- Historie SKUTECNYCH MERENI (oddelena od 1Hz pollingu) ------------------\n"
" * !! Allan a drift se NESMI pocitat z pollovaci historie: poll bezi 1 Hz, ale\n"
" * mereni chodi jinym tempem podle brany, takze bychom tentyz vzorek zapocitali\n"
" * nekolikrat. Opakovane hodnoty vypadaji jako dokonala stabilita -> sigma_y by\n"
" * vysla nesmyslne NIZKA. Proto se sem prida vzorek jen kdyz se zmeni seq_meas.\n"
" * !! Allan take vyzaduje ROVNOMERNE rozestupy, takze pri zmene brany se buffer\n"
" * zahodi (jinak by se michala dve ruzna tau0).\n"
" * !! sigma_tau/offset/drift z IPC snapshotu se ZAMERNE nepouzivaji - CM7 je\n"
" * neplni, protoze jejich zdroj je zatim simulace headline (viz ipc.c). */\n"
"var MAXM=2000, M={t:[],f:[],k:[]};\n"
"var lastSeq=-1, lastGate=-1, nom=null, nomAuto=1, lastAdev=null;\n"
"var stabA=null, stabMetric='adev', stabTau0=1;   /* body a metrika NAHLEDU Allanu - detail kresli totez (osy, podlaha) */\n"
"/* !! SOUVISLOST rady (audit F-0190). `seq_meas` roste o 1 s KAZDYM merenim\n"
" * FPGA, takze mezera v nem = mereni, ktere do `M` neprislo. Drive se\n"
" * kontrolovala jen ZMENA, ne souvislost: bez SSE (zalozni 1 Hz poll, proxy,\n"
" * vycerpana spojeni) prislo jen posledni mereni za sekundu - vzorek 0,25 s\n"
" * s rozestupem ~1 s, mrtva doba 75 %, a ADEV vysla 2x (bily FM) az 23x\n"
" * (bily PM) vysoko se sklonem bileho FM (F-0171 na displeji).\n"
" * Ojedinela dira (SSE udalost zahozena pri plnem sndbuf, reload stranky)\n"
" * zkresli ADEV jen o podil chybejicich mereni, proto se toleruje do MMISS\n"
" * RADY; vic = rada zacne znovu. `M.k[i]` = kolik mereni chybelo PRED\n"
" * vzorkem i, `mMiss` = jejich soucet v bufferu (pro tau0, viz `mTau0`). */\n"
"var MMISS=0.01, mMiss=0, mCut=0, mWhy='';\n"
"var metric='adev';   /* adev | tdev | mtie - prepinac na karte ALLAN */\n"
"var aDen=3;          /* 3 | 5 | 9 bodu na dekadu tau - prepinac na karte ALLAN */\n"
"\n"
"/* -- Prezitie historie mereni pres F5 (localStorage) ------------------------\n"
" * Bez toho reload zahodil cely buffer a Allan/drift zacinaly od nuly.\n"
" * !! Data se obnovi JEN kdyz je mezera od posledniho vzorku kratka. Allan\n"
" * potrebuje ROVNOMERNE rozestupy, takze slepit vzorky pres nekolikaminutovou\n"
" * diru (zavreny prohlizec) by dalo nesmyslne sigma_y - radeji zacit znovu.\n"
" * Stejny duvod, proc se buffer zahazuje pri zmene brany. */\n"
"var MGAP=30;   /* max. mezera [s], pres kterou se jeste smi navazat */\n"
"/* -- Persistence nastaveni UI ---------------------------------------------- */\n"
"/* Do teto verze prezily reload jen MERENI (gm), tema (gt) a prihlaseni (gu/gp).\n"
"   Okno grafu, metrika stability, FREKV/PERIODA i zesileni x N se pri kazdem F5\n"
"   vratily na vychozi, coz pri ladeni otravovalo nejvic. Vlastni klic (`gpref`),\n"
"   at se to neplete s bufferem mereni, ktery ma vlastni pravidla stari.\n"
"   !! Vzdy v try/catch: v soukromem okne nebo pri zakazanem uloziti localStorage\n"
"   VYHAZUJE, a rozbit kvuli nastaveni cely dashboard by bylo absurdni. */\n"
"/* == Zmrazit a porovnat ====================================================\n"
"   Ulozi AKTUALNE VYKRESLENE body tri klicovych krivek a kresli je pod zive.\n"
"   !! Uklada se hotovy retezec `points` (uz v % plochy), NE zdrojova data:\n"
"   reference ma zustat presne tim obrazkem, ktery clovek videl v okamziku\n"
"   zmrazeni. Kdyby se prepocitavala, zmena okna nebo meritka by ji posunula\n"
"   a porovnani by prestalo znamenat, co slibuje.\n"
"   Dusledek, ktery je nutne priznat: po zmene OKNA GRAFU nebo brany uz\n"
"   reference nesedi na stejnou osu -> sama se zahodi (viz `freezeDrop`). */\n"
"var FRZ=null;\n"
"var FRZPAIR=[['lFreq','rFreq'],['lAdev','rAdev'],['lPn','rPn']];\n"
"function freezeApply(){\n"
"  var i,e;\n"
"  for(i=0;i<FRZPAIR.length;i++){\n"
"    e=$(FRZPAIR[i][1]); if(!e) continue;\n"
"    e.setAttribute('points',FRZ?(FRZ.p[i]||''):'');\n"
"  }\n"
"  var b=$('bFreeze');\n"
"  if(b) b.textContent=FRZ?'ZRUSIT ZMRAZENI':'ZMRAZIT';\n"
"  var n=$('frzNote');\n"
"  if(n) n.textContent=FRZ?('porovnani proti stavu z '+FRZ.t\n"
"    +' (carkovane) | okno '+dur(FRZ.w)+', brana idx '+FRZ.g):'';\n"
"}\n"
"function freezeToggle(){\n"
"  if(FRZ){ FRZ=null; freezeApply(); saveUi(); return; }\n"
"  var p=[],i,e;\n"
"  for(i=0;i<FRZPAIR.length;i++){\n"
"    e=$(FRZPAIR[i][0]);\n"
"    p.push(e?(e.getAttribute('points')||''):'');\n"
"  }\n"
"  var any=0; for(i=0;i<p.length;i++) if(p[i]) any=1;\n"
"  if(!any){ say('msg','neni co zmrazit - grafy jsou zatim prazdne','err'); return; }\n"
"  FRZ={p:p,t:new Date().toLocaleTimeString(),w:(dlWin>0?dlWin:win),g:lastGate};\n"
"  freezeApply(); saveUi();\n"
"}\n"
"/* Zmena meritka osy X (okno, brana) referenci znehodnoti - zahodit a rict to. */\n"
"function freezeDrop(why){\n"
"  if(!FRZ) return;\n"
"  FRZ=null; freezeApply(); saveUi();\n"
"  say('msg','zmrazene porovnani zruseno: '+why,'');\n"
"}\n"
"/* == Paleta ================================================================ */\n"
"var THEMES=['amber','blue','light'];\n"
"var THN={amber:'JANTAR',blue:'MODRA',light:'SVETLA'};\n"
"var theme='amber';\n"
"/* JEDINE misto, ktere vzhled uplatnuje (audit F-0084). Drive existovaly dve\n"
"   nezavisle cesty - tlacitko v hlavicce (`setTheme`, klic `gt`) a segmentovy\n"
"   prepinac (`theme`, klic `gpref.th`) - a kazda o te druhe nevedela: po kliknuti\n"
"   na jednu ukazovala druha starou hodnotu a po F5 mohla byt paleta modra,\n"
"   zatimco tlacitko psalo VZHLED: JANTAR. */\n"
"function themeApply(){\n"
"  document.documentElement.setAttribute('data-t',theme);\n"
"  segset('segTheme','data-t',theme);\n"
"  var b=$('bTheme'); if(b) b.textContent='VZHLED: '+(THN[theme]||theme);\n"
"}\n"
"function saveUi(){\n"
"  try{ localStorage.setItem('gpref',JSON.stringify(\n"
"    {w:win,dw:dlWin,m:metric,ad:aDen,sp:statPer,dm:devMul,th:theme,\n"
"     /* Zmrazena reference se uklada taky - jinak by ji obnoveni stranky\n"
"        zahodilo prave ve chvili, kdy ji clovek nejvic potrebuje (mereni\n"
"        pred zasahem / po nem casto deli hodiny). */\n"
"     fz:FRZ})); }catch(e){}\n"
"}\n"
"function loadUi(){\n"
"  try{\n"
"    var o=JSON.parse(localStorage.getItem('gpref')||'null'); if(!o) return;\n"
"    if(o.m==='adev'||o.m==='tdev'||o.m==='mtie') metric=o.m;\n"
"    if(o.ad===3||o.ad===5||o.ad===9) aDen=o.ad;\n"
"    if(o.sp===0||o.sp===1) statPer=o.sp;\n"
"    if(o.dm>0) devMul=o.dm;\n"
"    /* Okno: dlouha okna (>3600) jedou z datalogu pres fetchLog, takze se\n"
"       obnovuji jinak nez zive okno - proto obe hodnoty zvlast. */\n"
"    if(o.dw>0){ dlWin=o.dw; }\n"
"    else if(o.w>0){ win=o.w; }\n"
"    if(THEMES.indexOf(o.th)>=0) theme=o.th;\n"
"    /* Reference se prijme jen kdyz je to skutecne pole retezcu - z ciziho\n"
"       nebo poskozeneho `gpref` by jinak slo do `setAttribute` cokoli. */\n"
"    if(o.fz&&o.fz.p&&o.fz.p.length===FRZPAIR.length){\n"
"      var okz=1,q;\n"
"      for(q=0;q<o.fz.p.length;q++) if(typeof o.fz.p[q]!=='string') okz=0;\n"
"      if(okz) FRZ={p:o.fz.p,t:String(o.fz.t||'?'),w:+o.fz.w||0,g:o.fz.g};\n"
"    }\n"
"  }catch(e){}\n"
"}\n"
"function saveM(){\n"
"  try{ localStorage.setItem('gm',JSON.stringify({t:M.t,f:M.f,k:M.k,q:lastSeq,g:lastGate,n:nom,na:nomAuto})); }catch(e){}\n"
"}\n"
"/* Pole konecnych cisel? (F-0085) Prazdne pole je taky duvod zacit znovu. */\n"
"function okNums(a){\n"
"  if(!a||typeof a.length!=='number'||!a.length) return 0;\n"
"  for(var i=0;i<a.length;i++) if(typeof a[i]!=='number'||!isFinite(a[i])) return 0;\n"
"  return 1;\n"
"}\n"
"function loadM(){\n"
"  try{\n"
"    var o=JSON.parse(localStorage.getItem('gm')||'null');\n"
"    /* Typy se kontroluji stejne jako u zmrazene reference v `loadUi` (F-0085):\n"
"       drive stacilo `o.t.length` a pro retezec abc vysel `gap` = NaN, coz obe\n"
"       porovnani propustila (NaN neni ani < ani >) - do statistiky, Allanovy\n"
"       odchylky i fazoveho sumu pak tekly nesmysly bez jedine hlasky. */\n"
"    if(!o||!okNums(o.t)||!okNums(o.f)||o.t.length!==o.f.length) return;\n"
"    /* F-0190: bez `seq_meas` posledniho vzorku (stary format) nejde overit,\n"
"       kolik mereni behem reloadu chybelo -> radeji zacit znovu. */\n"
"    if(!okNums(o.k)||o.k.length!==o.f.length||typeof o.q!=='number'||!isFinite(o.q)) return;\n"
"    var gap=Date.now()/1000-o.t[o.t.length-1];\n"
"    if(gap<0||gap>MGAP) return;            /* prilis stara data -> zacni znovu */\n"
"    M.t=o.t; M.f=o.f; M.k=o.k; lastSeq=o.q; lastGate=(o.g===undefined)?-1:o.g;\n"
"    mMiss=0; for(var i=0;i<M.k.length;i++) mMiss+=M.k[i];\n"
"    if(o.n){ nom=o.n; nomAuto=o.na?1:0; $('nom').value=String(nom); }\n"
"  }catch(e){}\n"
"}\n"
"function mClear(){ M.t=[]; M.f=[]; M.k=[]; mMiss=0; }\n"
"/* Prida mereni `q` (seq_meas) s kmitoctem f v case now do `M` (F-0190).\n"
"   Vraci 1 = pridano, 0 = totez mereni uz v bufferu je. `>>>0` = seq je\n"
"   uint32 a smi pretect; cislo, ktere se VRATI (reset FPGA, restart\n"
"   emulatoru), dava obrovskou mezeru -> rada zacne znovu, jak ma. */\n"
"function ingestM(q,f,now){\n"
"  if(q===lastSeq) return 0;\n"
"  var k=(lastSeq<0)?0:((q-lastSeq-1)>>>0);\n"
"  lastSeq=q;\n"
"  if(k>0){\n"
"    var n=M.f.length;\n"
"    /* chybejici / vsechna mereni, ktera rada pokryva (vcetne tohoto) */\n"
"    if(mMiss+k>MMISS*(n+1+mMiss+k)){\n"
"      mWhy=streaming?('vypadek mereni (chybelo '+k+' za sebou) - rada zacala znovu')\n"
"        :('bez SSE (poll 1 Hz) prichazi jen kazde '+(k+1)+'. mereni - Allan, drift'\n"
"          +' a fazovy sum potrebuji souvislou radu');\n"
"      mClear(); mCut++; k=0;\n"
"    } else mMiss+=k;\n"
"  }\n"
"  M.t.push(now); M.f.push(f); M.k.push(k);\n"
"  if(M.f.length>MAXM){ mMiss-=M.k[0]||0; M.t.shift(); M.f.shift(); M.k.shift(); }\n"
"  return 1;\n"
"}\n"
"/* tau0 = SKUTECNY prumerny rozestup mereni: rozpeti casu deleno poctem\n"
"   rozestupu VCETNE chybejicich mereni uvnitr rady (F-0190). Dira pred\n"
"   prvnim vzorkem (`M.k[0]`) uz lezi mimo rozpeti. */\n"
"function mTau0(n){\n"
"  var inner=mMiss-(M.k[0]||0);\n"
"  return (M.t[n-1]-M.t[0])/(n-1+(inner>0?inner:0));\n"
"}\n"
"/* v12: DL = dlouha historie z datalogu (24h/7d/30d); null = zive okno z H[]. */\n"
"var DL=null, dlWin=0, webCtl=0, mathEn=0, nullEn=0, limEn=0, streaming=0;\n"
"var SAT=null, LAST=null;   /* posledni /api/sats a /api/state - pro detailni okna */\n"
"/* Kompaktni doba [s] -> text. Pouziva se pro osu X i pro rozsah historie. */\n"
"function dur(s){ s=Math.round(s);\n"
"  if(s<120) return s+' s';\n"
"  if(s<7200) return Math.round(s/60)+' min';\n"
"  if(s<172800) return (Math.round(s/360)/10)+' h';\n"
"  return (Math.round(s/8640)/10)+' d'; }\n"
"/* zdroj dat pro maly graf: v rezimu DL z datalogu, jinak zive okno H[]. */\n"
"function src(k){\n"
"  if(DL){ var mp={f:'f',t0:'o',t1:'b',vc:'vc',p3:'vbat'};\n"
"    return (mp[k]!==undefined)?DL[mp[k]]:[]; }\n"
"  return tail(k);\n"
"}\n"
"\n"
"function push(k,v){ var a=H[k]; a.push(v); if(a.length>MAXH) a.shift(); }\n"
"function tail(k){ var a=H[k]; return a.slice(Math.max(0,a.length-win)); }\n"
"function clean(a){ var o=[],i; for(i=0;i<a.length;i++) if(a[i]!==null&&a[i]!==undefined) o.push(a[i]); return o; }\n"
"\n"
"/* -- pomocne -------------------------------------------------------------- */\n"
"function span(arrs){\n"
"  var lo=null,hi=null,i,j,a;\n"
"  for(j=0;j<arrs.length;j++){ a=clean(arrs[j]);\n"
"    for(i=0;i<a.length;i++){ if(lo===null||a[i]<lo)lo=a[i]; if(hi===null||a[i]>hi)hi=a[i]; } }\n"
"  if(lo===null) return null;\n"
"  if(hi-lo<1e-12){ lo-=1; hi+=1; }\n"
"  var pad=(hi-lo)*0.12;\n"
/* Meze se zaokrouhli VEN na cely dilek osy. Krivka se tim nezdeformuje (meni se
 * jen meritko), osa dostane hezka cisla — a protoze se mez posouva po krocich,
 * graf pri kazdem novem vzorku neposkakuje, jak to delal se syrovym min/max. */
"  var ax=niceAxis(lo-pad,hi+pad,4); return [ax.lo,ax.hi];\n"
"}\n"
"function pointsOf(arr,lo,hi){\n"
"  var n=arr.length,rng=hi-lo,p='',i,x,y,seen=0;\n"
"  if(rng<=0) rng=1;\n"
"  for(i=0;i<n;i++){\n"
"    if(arr[i]===null||arr[i]===undefined) continue;\n"
"    x=(n<2?0:i*100/(n-1)); y=100-(arr[i]-lo)*100/rng;\n"
"    if(y<0)y=0; if(y>100)y=100;\n"
"    p+=x.toFixed(2)+','+y.toFixed(2)+' '; seen++;\n"
"  }\n"
"  return seen>1?p:'';\n"
"}\n"
"function poly(id,arr,lo,hi,fillId){\n"
"  var p=pointsOf(arr,lo,hi);\n"
"  $(id).setAttribute('points',p);\n"
"  if(fillId) $(fillId).setAttribute('points',p?('0,100 '+p+'100,100'):'');\n"
"  return p!=='';\n"
"}\n"
"/* == Osy: hezke deleni 1/2/5 x 10^n =======================================\n"
"   Rozsah se rozsiri VEN na cely krok, takze na ose stoji 11,95 a ne 11,9473,\n"
"   a graf pri kazdem novem vzorku neposkakuje (mez se meni po krocich).\n"
"   `want` = kolik dilku zhruba chci; skutecny pocet vyjde o par vic nebo min. */\n"
"/* Offset kmitoctu na ose fazoveho sumu: pod 1 Hz je potreba vic desetin,\n"
"   nad 1 Hz uz ne - pevny pocet by dal bud '0.02' misto '0.016', nebo '10.000'. */\n"
"function fmtOff(v){\n"
"  if(!isFinite(v)) return '';\n"
"  var a=Math.abs(v);\n"
"  return (a<0.1?v.toFixed(3):a<1?v.toFixed(2):v.toFixed(1))+' Hz';\n"
"}\n"
"function niceStep(raw){\n"
"  if(!(raw>0)||!isFinite(raw)) return 1;\n"
"  var e=Math.pow(10,Math.floor(Math.log10(raw))), m=raw/e;\n"
"  return (m<=1?1:m<=2?2:m<=5?5:10)*e;\n"
"}\n"
"function niceAxis(lo,hi,want){\n"
"  if(!isFinite(lo)||!isFinite(hi)){ lo=0; hi=1; }\n"
"  if(hi<=lo){ var c=lo; lo=c-0.5; hi=c+0.5; }\n"
"  var st=niceStep((hi-lo)/((want>0)?want:4));\n"
"  var a=Math.floor(lo/st+1e-9)*st, b=Math.ceil(hi/st-1e-9)*st;\n"
"  var n=Math.round((b-a)/st), t=[], i, v;\n"
"  /* Pojistka: kdyby zaokrouhleni dalo nesmyslny pocet dilku, radeji puvodni\n"
"     rozsah a dva popisky nez tisic car. */\n"
"  if(!(n>0)||n>40) return {lo:lo,hi:hi,step:hi-lo,t:[lo,hi]};\n"
"  for(i=0;i<=n;i++){ v=a+i*st; t.push((Math.abs(v)<st*1e-9)?0:v); }\n"
"  return {lo:a,hi:b,step:st,t:t};\n"
"}\n"
"/* Log osa: dilky na dekadach. `lo`/`hi` jsou uz DEKADICKE LOGARITMY. */\n"
"function niceAxisLog(lo,hi){\n"
"  if(!isFinite(lo)||!isFinite(hi)||hi<=lo) return {lo:lo,hi:hi,step:1,t:[lo,hi],log:1};\n"
"  var a=Math.floor(lo), b=Math.ceil(hi), n=b-a, st=1, t=[], i;\n"
"  while(n/st>8) st++;                 /* pri mnoha dekadach popisuj kazdou n-tou */\n"
"  for(i=a;i<=b;i+=st) t.push(i);\n"
"  return {lo:a,hi:b,step:st,t:t,log:1};\n"
"}\n"
"/* Vykresli osu Y: mrizka do <g id=gid> + popisek ke KAZDE care.\n"
"   !! `gid` smi byt null (graf bez vlastni mrizky) - pak se kresli jen popisky. */\n"
"/* Pocet desetin ODVOZENY Z KROKU osy. Bez toho ma popisek pevny pocet desetin\n"
"   (`toFixed(5)`) a pri sirokem rozsahu z nej vyleze `+1234.50000` = 11 znaku,\n"
"   coz se do leveho sloupce nevejde a orizne se to. Krok 0,005 -> 3 desetiny,\n"
"   krok 20 -> zadna. */\n"
"function axDec(step){\n"
"  if(!(step>0)||!isFinite(step)) return 0;\n"
"  var d=Math.ceil(-Math.log10(step)); if(d<0)d=0; if(d>6)d=6; return d;\n"
"}\n"
"function axNum(ax,sign){\n"
"  var d=axDec(ax.step);\n"
"  /* Mimo rozumny rozsah prejdi na vedecky zapis. Bez toho vylezou dva druhy\n"
"     nesmyslu: pri kroku pod 1e-6 se desetiny orizly na sest a VSECHNY dilky\n"
"     vysly `0.000000` (osa bez informace), a nad 1e5 narostla cela cast na\n"
"     deset znaku, ktere se do leveho sloupce nevejdou a tise se orezou. */\n"
"  var sci=(ax.step<1e-6)||(Math.max(Math.abs(ax.lo),Math.abs(ax.hi))>=1e6);\n"
"  return function(v){\n"
"    var t=sci?((v===0)?'0':v.toExponential(1)):v.toFixed(d);\n"
"    return ((sign&&v>0)?'+':'')+t;\n"
"  };\n"
"}\n"
"/* `f` smi byt null -> cislo se zformatuje podle kroku osy.\n"
"   `unit` se kresli JEDNOU nad osou, ne ke kazdemu dilku: tak to dela kazdy\n"
"   poradny graf a hlavne se tim popisky vejdou do sloupce (`-120 dBc/Hz` u\n"
"   kazdeho dilku byl 11 znaku = 66 px do 45 px siroke mezery). */\n"
"function axY(gid,ylId,ax,f,unit){\n"
"  var g=gid?$(gid):null, yl=$(ylId), s='', h='', i, v, p, rng=ax.hi-ax.lo;\n"
"  if(!f) f=axNum(ax,0);\n"
"  if(unit) h+='<b class=yu>'+unit+'</b>';\n"
"  if(!(rng>0)) rng=1;\n"
"  /* `ax.map` = vlastni prevod hodnoty na % vysky (histogram: skala sloupcu\n"
"     neni totozna s rozsahem osy, mrizka by se jinak posunula proti nim). */\n"
"  for(i=0;i<ax.t.length;i++){\n"
"    v=ax.t[i]; p=ax.map?ax.map(v):(100-(v-ax.lo)*100/rng);\n"
"    if(p<-0.05||p>100.05) continue;\n"
"    s+='<line class=g x1=0 y1='+p.toFixed(2)+' x2=100 y2='+p.toFixed(2)+' />';\n"
"    h+='<b class='+(p<4?'yat':(p>96?'yab':'ya'))+' style=top:'+p.toFixed(2)+'%>'\n"
"      +f(ax.log?Math.pow(10,v):v)+'</b>';\n"
"  }\n"
"  /* Vedlejsi LOG cary (mantisy 2..9 v kazde dekade) - jen log osa, jen do mrizky. */\n"
"  if(ax.log&&g){ var dd,kk,lv,pm;\n"
"    for(dd=Math.floor(ax.lo);dd<ax.hi;dd++) for(kk=2;kk<10;kk++){ lv=dd+Math.log10(kk);\n"
"      pm=ax.map?ax.map(lv):(100-(lv-ax.lo)*100/rng); if(pm<-0.05||pm>100.05) continue;\n"
"      s+='<line class=gm x1=0 y1='+pm.toFixed(2)+' x2=100 y2='+pm.toFixed(2)+' />'; } }\n"
"  if(g) g.innerHTML=s;\n"
"  if(yl) yl.innerHTML=h;\n"
"}\n"
"/* Hodnotova osa X (ne casova): svisla mrizka + popisky na dilcich. */\n"
"function axX(gid,xlId,ax,f,unit){\n"
"  var g=gid?$(gid):null, xl=$(xlId), s='', h='', i, v, p, rng=ax.hi-ax.lo;\n"
"  if(!f) f=axNum(ax,0);\n"
"  if(!(rng>0)) rng=1;\n"
"  for(i=0;i<ax.t.length;i++){\n"
"    v=ax.t[i]; p=(v-ax.lo)*100/rng;\n"
"    if(p<-0.05||p>100.05) continue;\n"
"    s+='<line class=gv x1='+p.toFixed(2)+' y1=0 x2='+p.toFixed(2)+' y2=100 />';\n"
"    h+='<b class='+(p<4?'xf':(p>96?'xe':'xm'))+' style=left:'+p.toFixed(2)+'%>'\n"
"      +f(ax.log?Math.pow(10,v):v)+'</b>';\n"
"  }\n"
"  /* Vedlejsi LOG svisle cary (mantisy 2..9) - jen log osa, jen do mrizky. */\n"
"  if(ax.log&&g){ var dd,kk,lv,pm;\n"
"    for(dd=Math.floor(ax.lo);dd<ax.hi;dd++) for(kk=2;kk<10;kk++){ lv=dd+Math.log10(kk);\n"
"      pm=(lv-ax.lo)*100/rng; if(pm<-0.05||pm>100.05) continue;\n"
"      s+='<line class=gvm x1='+pm.toFixed(2)+' y1=0 x2='+pm.toFixed(2)+' y2=100 />'; } }\n"
"  if(g) g.innerHTML=s;\n"
"  if(unit) h+='<b class=xu>'+unit+'</b>';\n"
"  if(xl){ xl.className='xl xa'; xl.innerHTML=h; }\n"
"}\n"
"/* Obal pro casove grafy: `ylId` = kontejner .yl, `gid` = <g> s mrizkou.\n"
"   !! Drive to byla dvojice id dvou <b> (horni/dolni popisek); ted se popisky\n"
"   generuji, takze <b> v markupu zadne nejsou a predava se rovnou kontejner. */\n"
"function ylab(ylId,gid,lo,hi,f,unit){ axY(gid,ylId,niceAxis(lo,hi,4),f,unit); }\n"
"/* Pozice POSLEDNIHO platneho bodu v procentech plochy - pro koncovy bod krivky\n"
" * (kresli se jako HTML overlay, aby ho roztazeny viewBox nezdeformoval na elipsu). */\n"
"function lastXY(arr,lo,hi){\n"
"  var n=arr.length,rng=hi-lo,i;\n"
"  if(rng<=0) rng=1;\n"
"  for(i=n-1;i>=0;i--) if(arr[i]!==null&&arr[i]!==undefined){\n"
"    var y=100-(arr[i]-lo)*100/rng; if(y<0)y=0; if(y>100)y=100;\n"
"    return [(n<2?0:i*100/(n-1)), y];\n"
"  }\n"
"  return null;\n"
"}\n"
"function fx(v,d){ return (v===null||v===undefined)?'--':v.toFixed(d===undefined?2:d); }\n"
"function sci(v){ if(v===null||v===undefined||!isFinite(v)) return '--'; return v.toExponential(2); }\n"
"function stats(a){\n"
"  var c=clean(a),i,s=0,q=0; if(!c.length) return null;\n"
"  for(i=0;i<c.length;i++) s+=c[i]; var m=s/c.length;\n"
"  for(i=0;i<c.length;i++) q+=(c[i]-m)*(c[i]-m);\n"
"  return {n:c.length,min:Math.min.apply(null,c),max:Math.max.apply(null,c),\n"
"          mean:m,sd:Math.sqrt(q/Math.max(1,c.length-1)),last:c[c.length-1]};\n"
"}\n"
"\n"
"/* -- POPIS GRAFU: jeden zdroj pravdy pro maly nahled i detailni okno -------- */\n"
"/* -- selektivni zapinani/vypinani krivek (jen WEB): legenda grafu klikem skryje/zobrazi radu.\n"
"   Skryta rada se nekresli, NEJDE do autoskaly osy ani do odectu pod kurzorem; tabulky hodnot\n"
"   zustavaji. Stav se pamatuje v prohlizeci (localStorage 'ghid'), klic grafu = 'temp'/'pwr'. */\n"
"var HID={};\n"
"try{ HID=JSON.parse(localStorage.getItem('ghid')||'{}')||{}; }catch(e){ HID={}; }\n"
"function hidOn(g,i){ return !!(HID[g]&&HID[g][i]); }\n"
"function legSync(){\n"
"  var e=document.querySelectorAll('[data-s]'),i,o;\n"
"  for(i=0;i<e.length;i++){ o=hidOn(e[i].getAttribute('data-g'),+e[i].getAttribute('data-s'));\n"
"    if(e[i].classList.contains('off')!==o) e[i].classList.toggle('off',o); }\n"
"}\n"
"function togSer(g,i){\n"
"  var a=HID[g]||(HID[g]=[]); a[i]=a[i]?0:1;\n"
"  try{ localStorage.setItem('ghid',JSON.stringify(HID)); }catch(e){}\n"
"  drawAll(); if(zoom) drawZoom(); legSync();\n"
"}\n"
"document.addEventListener('click',function(e){\n"
"  var n=e.target&&e.target.closest?e.target.closest('[data-s]'):null;\n"
"  if(!n||!n.getAttribute('data-g')) return;\n"
"  togSer(n.getAttribute('data-g'),+n.getAttribute('data-s'));\n"
"});\n"
"function spec(k){\n"
"  var i,j,s={k:k,series:[],fmt:function(v){return v.toFixed(2);},note:'',title:''};\n"
"  if(k==='freq'){\n"
"    var fa=src('f'), fc=clean(fa), m=0;\n"
"    for(i=0;i<fc.length;i++) m+=fc[i]; if(fc.length) m/=fc.length;\n"
"    var dev=[]; for(i=0;i<fa.length;i++) dev.push((fa[i]===null||fa[i]===undefined)?null:fa[i]-m);\n"
"    s.title='KMITOCET - odchylka od prumeru okna'; s.base=m;\n"
"    s.series=[{n:'odchylka',c:0,a:dev}];\n"
"    /* Obalka min-max v bucketu (jen dlouha historie): prosta decimace by vykyv\n"
"     * MEZI vzorky neukazala. Nejsou to samostatne rady - kresli se jako pasmo. */\n"
"    if(DL&&DL.lo){\n"
"      var lo=[],hi=[],anyE=0;\n"
"      for(i=0;i<DL.lo.length;i++){\n"
"        var a1=DL.lo[i], b1=DL.hi[i];\n"
"        lo.push((a1===null||a1===undefined)?null:a1-m);\n"
"        hi.push((b1===null||b1===undefined)?null:b1-m);\n"
"        if(a1!==null&&a1!==undefined) anyE=1;\n"
"      }\n"
"      if(anyE){ s.env={lo:lo,hi:hi}; }\n"
"    }\n"
"    s.fmt=function(v){ return (v>=0?'+':'')+v.toFixed(5)+' Hz'; };\n"
"    s.unit='Hz';   /* na ose se kresli JEDNOU nahore, ne u kazdeho dilku */\n"
"    s.note='Graf ukazuje ODCHYLKU od prumeru okna, ne absolutni hodnotu - v celych Hz by na 10 MHz nebylo videt nic. '\n"
"      +(DL?'Zdroj: datalog z W25Q (decimovano).':'Zdroj: poll 1 Hz z prohlizece.');\n"
"  } else if(k==='temp'){\n"
"    s.title='TEPLOTY';\n"
"    s.series=[{n:'OCXO',c:0,a:src('t0')},{n:'DESKA',c:1,a:src('t1')},\n"
"              {n:'MCU',c:2,a:src('t2')},{n:'FPGA',c:3,a:src('t3')}];\n"
"    s.fmt=function(v){ return v.toFixed(2)+' C'; }; s.unit='C';\n"
"    s.note='FPGA = TMP117 0x4A (teplota FPGA desky). MCU je filtrovano (IIR ~8 s), po startu proto pomalu nabiha.'\n"
"      +(DL?' V dlouhych oknech chybi i MCU: datalog uklada jen OCXO a desku.':'');\n"
"  } else if(k==='vc'){\n"
"    s.title='LADICI NAPETI OCXO (Vc)';\n"
"    s.series=[{n:'Vc (ADC)',c:1,a:src('vc')},{n:'povel DAC',c:0,a:src('vd'),\n"
"              fmt:function(v){ return (v*DAC_K).toFixed(1)+' LSB'; }}];   /* rada je v mV, odecet v kodu (= leva osa) */\n"
"    s.fmt=function(v){ return (v/1000).toFixed(4)+' V'; };\n"
"    /* Osa je v mV (rada je v mV), jen se u ni napise jednotka. */\n"
"    s.unit='mV';\n"
"    s.note='Vc ukazuje, jak si disciplinacni smycka doladuje oscilator. Trvaly beh k jednomu kraji = OCXO dochazi ladici rozsah.'\n"
"      +' Druha krivka = POVEL DAC (kod ze smycky, zlomek = dither) prepocteny na mV; od namereneho Vc se muze lisit o ofset/delic ADC (dnes cca 17 mV, priciny neoverena).'\n"
"      +' Kazda osa ma SVE meritko: vlevo kod DAC (povel), vpravo Vc (ADC) - obe krivky proto vyplni vysku grafu i pri ofsetu.'\n"
"      +' Klikem na legendu jde krivku skryt (zmizi i jeji osa).'\n"
"      +(LAST&&LAST.dac&&LAST.dac.code!==null?(' DAC: kod '+LAST.dac.code+' (1 LSB = 0,076 mV'\n"
"        /* F-0302: strmost K ze smycky (gpsdo.kdac_e13), ne pevne cislo (drive 3,4e-11, od v0.45.21 je vychozi 3,85e-11) */\n"
"        +(LAST.gpsdo&&LAST.gpsdo.kdac_e13?(' = '+(LAST.gpsdo.kdac_e13/100).toFixed(2)+'e-11 relativne, K smycky'):'')+').'):'');\n"
"  } else if(k==='gp'){\n"
"    var gk=['gx','gy','gc'][gpSel], gn=['TIE [ns]','y [ppb]','kod DAC [LSB]'][gpSel];\n"
"    s.title='GPSDO - '+gn;\n"
"    s.series=[{n:gn,c:0,a:tail(gk)}];\n"
"    s.fmt=[function(v){ return Math.round(v)+' ns'; },\n"
"           function(v){ return (v>=0?'+':'')+v.toFixed(3)+' ppb'; },\n"
"           function(v){ return v.toFixed(2)+' LSB'; }][gpSel];\n"
"    s.unit=['ns','ppb','LSB'][gpSel];\n"
"    s.note=['TIE = surova fazova chyba smycky proti GPS 1PPS (po sawtooth korekci); meri se jen ve stavu LOCK.',\n"
"            'y = odhad relativni odchylky OCXO od GPS (FLL: prumer okna, LOCK: filtr 60 s).',\n"
"            'Povel kodu DAC (zlomek = dither). Dlouhodobe posouvani kodu = stareni OCXO.'][gpSel]\n"
"      +' Osa Y se nastavuje podle bodu ve stavu LOCK, rozbeh FLL se zakresli na okraj.';\n"
"  } else {\n"
"    var ks=['p0','p1','p2','p3'], nm=['3V3','5 V','VREF','VBAT'], cc=[0,3,1,2];\n"
"    s.title='NAPAJENI - odchylka od nominalu [mV]';\n"
"    /* Odchylka v MILIVOLTECH, ne v procentech. `p0..p3` i `NOMV` uz jsou v mV,\n"
"       takze rozdil je rovnou mV - zadne prepocty.\n"
"       Drive to byla procenta s oduvodnenim, ze v mV 12 V zplosti ostatni vetve.\n"
"       To je na SPOLECNE ose pravda, ale procento je u napajeci vetve spatna\n"
"       jednotka: zvlneni, ubytek na vodici i sum zdroje se udavaji v mV a\n"
"       ,+0,25 %' si clovek stejne musi v hlave prevest. Zplosteni resi ODECET\n"
"       POD KURZOREM - ten da presnou hodnotu kazde rady i kdyz splyva s osou. */\n"
"    for(j=0;j<4;j++){\n"
"      var a=src(ks[j]), nv=NOMV[ks[j]], o=[];\n"
"      for(i=0;i<a.length;i++) o.push((a[i]===null||a[i]===undefined)?null:(a[i]-nv));\n"
"      s.series.push({n:nm[j],c:cc[j],a:o,nom:nv});\n"
"    }\n"
"    /* Krivka i osa Y jsou ODCHYLKA -> mV se znamenkem. */\n"
"    s.fmt=function(v){ return (v>=0?'+':'')+v.toFixed(1)+' mV'; }; s.unit='mV';\n"
"    /* UROVEN (aktualni/min/max) ve VOLTECH: k odchylce se pricte nominal rady,\n"
"       takze v tabulce stoji skutecnych 11.952 V misto -48.0 mV. */\n"
"    s.fmtLvl=function(v,se){ return ((se.nom+v)/1000).toFixed(3)+' V'; };\n"
"    /* ROZPTYL (rozkmit, smerodatna odchylka) v mV a BEZ znamenka - obe veliciny\n"
"       jsou z definice nezaporne, tak at u nich nesviti zbytecne +. */\n"
"    s.fmtSpr=function(v){ return v.toFixed(1)+' mV'; };\n"
"    s.note='Odchylka od nominalu v mV (3,3 V / 5 V / 2,5 V / 3,3 V). Osa je SPOLECNA vsem'\n"
"      +' vetvim, takze vetev s nejvetsim rozkmitem urcuje meritko a stabilni vetve mohou'\n"
"      +' vypadat ploche - jejich hodnotu prectes odectem pod kurzorem.'\n"
"      +(DL?' V dlouhych oknech je jen VBAT: 3V3/5 V/VREF datalog neuklada.':'');\n"
"  }\n"
"  var arrs=[], nvis=0;\n"
"  for(j=0;j<s.series.length;j++){ s.series[j].hid=hidOn(k,j); if(!s.series[j].hid) nvis++; }\n"
"  for(j=0;j<s.series.length;j++) if(!s.series[j].hid||!nvis) arrs.push(s.series[j].a);\n"
"  if(s.env){ arrs.push(s.env.lo); arrs.push(s.env.hi); }   /* pasmo musi byt v meritku */\n"
"  s.span=span(arrs);\n"
"  /* Graf Vc: KAZDA osa sve meritko - vlevo kod DAC (rada povelu), vpravo Vc (rada ADC). Rozsah povelu\n"
"     se zaokrouhluje v jednotkach KODU (hezka cisla na leve ose) a prevadi zpet na mV, ve kterych je rada. */\n"
"  if(k==='vc'){\n"
"    var cd=[], a1=s.series[1].a;\n"
"    for(j=0;j<a1.length;j++) cd.push((a1[j]===null||a1[j]===undefined)?null:a1[j]*DAC_K);\n"
"    var sd=s.series[1].hid?null:span([cd]);\n"
"    s.spans=[s.series[0].hid?null:span([s.series[0].a]), sd?[sd[0]/DAC_K,sd[1]/DAC_K]:null];\n"
"  }\n"
"  if(k==='gp'){   /* rozsah osy z bodu ve stavu LOCK (>= 10), at rozbeh FLL nezplosti ustalenou cast */\n"
"    var gst=tail('gs'), la=[], q=0;\n"
"    for(j=0;j<gst.length&&j<s.series[0].a.length;j++) if(gst[j]===3){ la.push(s.series[0].a[j]); q++; }\n"
"    if(q>=10) s.span=span([la]);\n"
"  }\n"
"  return s;\n"
"}\n"
"/* Pasmo min-max jako vyplneny polygon: hi zleva doprava, lo zpet. */\n"
"function envPoints(e,lo,hi){\n"
"  var n=e.hi.length,rng=hi-lo,i,up='',dn='',seen=0;\n"
"  if(rng<=0) rng=1;\n"
"  function yy(v){ var y=100-(v-lo)*100/rng; return y<0?0:(y>100?100:y); }\n"
"  for(i=0;i<n;i++){\n"
"    if(e.hi[i]===null||e.hi[i]===undefined||e.lo[i]===null||e.lo[i]===undefined) continue;\n"
"    var x=(n<2?0:i*100/(n-1));\n"
"    up+=x.toFixed(2)+','+yy(e.hi[i]).toFixed(2)+' ';\n"
"    dn=x.toFixed(2)+','+yy(e.lo[i]).toFixed(2)+' '+dn;\n"
"    seen++;\n"
"  }\n"
"  return seen>1?(up+dn):'';\n"
"}\n"
"\n"
"/* -- detailni okno --------------------------------------------------------- */\n"
"function mk(tag,cls){ var e=document.createElementNS(SVGNS,tag); if(cls) e.setAttribute('class',cls); return e; }\n"
"\n"
"/* Rozpad detailu po JEDNOTLIVYCH radach (teploty, napajeci vetve, ...).\n"
" * Souhrn nad grafem ukazuje min/max/prumer jen PRVNI rady, takze u vice senzoru\n"
" * se z nej nedalo poznat, ktery z nich se pohnul. Tady ma kazdy senzor svuj radek.\n"
" * Statistika se pocita z prave zobrazeneho okna, ne za celou dobu behu. */\n"
/* UROVEN a ROZPTYL jsou dve ruzne veliciny a chteji jinou jednotku: vetev STOJI
   na 11,952 V (to se cte ve voltech), ale jeji zvlneni je 48 mV (to se cte
   v milivoltech). Spec proto smi vedle `fmt` nabidnout `fmtLvl` (uroven - dostane
   i radu, aby si mohla pricist nominal) a `fmtSpr` (rozptyl). Kdo je nema,
   spadne zpet na `fmt` a chova se jako driv. */
"function fLvl(s,v,se){ return s.fmtLvl?s.fmtLvl(v,se):s.fmt(v); }\n"
"function fSpr(s,v){ return s.fmtSpr?s.fmtSpr(v):s.fmt(v); }\n"
"function seriesTable(s){\n"
"  /* !! Trida musi byt JEDNOHODNOTOVA (atributy z innerHTML jsou bez uvozovek),\n"
"   * takze hlavickovy radek se znaci data-atributem, ne druhou tridou. */\n"
"  var h='<div class=dtab><div class=drow data-hd=1><b>SENZOR</b><span>AKTUALNI</span>'\n"
"    +'<span>MIN</span><span>MAX</span><span>ROZKMIT</span><span>SMER.ODCH.</span></div>';\n"
"  var any=0,j;\n"
"  for(j=0;j<s.series.length;j++){\n"
"    var st=stats(s.series[j].a);\n"
"    if(!st){\n"
"      h+='<div class=drow><b><em style=background:var(--c'+s.series[j].c+')></em>'\n"
"        +s.series[j].n+'</b><span>--</span><span>--</span><span>--</span>'\n"
"        +'<span>--</span><span>--</span></div>';\n"
"      continue; }\n"
"    any=1;\n"
"    /* AKTUALNI/MIN/MAX = urovne -> `fLvl`; ROZKMIT a SMER.ODCH. = rozptyly -> `fSpr`. */\n"
"    var se=s.series[j];\n"
"    h+='<div class=drow><b><em style=background:var(--c'+se.c+')></em>'\n"
"      +se.n+'</b><span class=hi>'+fLvl(s,st.last,se)+'</span><span>'+fLvl(s,st.min,se)\n"
"      +'</span><span>'+fLvl(s,st.max,se)+'</span><span>'+fSpr(s,st.max-st.min)\n"
"      +'</span><span>'+fSpr(s,st.sd)+'</span></div>';\n"
"  }\n"
"  h+='</div>';\n"
"  return any?h:'';\n"
"}\n"
"function openZoom(k){ zoom=k; $('ovl').className='ovl on'; drawZoom(); }\n"
"function closeZoom(){ zoom=null; $('ovl').className='ovl'; }\n"
"\n"
"function drawZoom(){\n"
"  if(!zoom) return;\n"
"  /* RESET jen v detailu Allan a v detailu trendu kmitoctu; popisek podle detailu */\n"
"  $('dAdRst').style.display=(zoom==='adev'||zoom==='freq')?'inline':'none';\n"
"  $('dAdCtl').style.display=(zoom==='adev')?'flex':'none';   /* metrika a hustota bodu i v DETAILU (karta je pod overlayem neprichytna) */\n"
"  if(!$('dAdRst').disabled) $('dAdRst').textContent=(zoom==='freq')?'RESET TREND':'RESET ALLAN';\n"
"  $('dAdRst').className='tbtn'+(webCtl?'':' lock');\n"
"  $('dAdRst').title=webCtl?'Vynuluje Allan, histogram a trend na pristroji':'Vzdalene ovladani je na pristroji VYPNUTE (Nastaveni > SIT > PRISTUP) - reset je zamcen';\n"
"  var svg=$('dSvg'), ax=$('dAx'), i, j;\n"
"  while(svg.firstChild) svg.removeChild(svg.firstChild);\n"
"  ax.innerHTML='';\n"
"  /* Sky plot potrebuje ctvercovy pomer, grafy naopak roztazeny na celou plochu. */\n"
"  if(zoom==='gps'){ svg.setAttribute('viewBox','-100 -100 200 200');\n"
"                    svg.setAttribute('preserveAspectRatio','xMidYMid meet');\n"
"                    drawZoomGps(svg,ax); return; }\n"
"  svg.setAttribute('viewBox','0 0 100 100');\n"
"  svg.setAttribute('preserveAspectRatio','none');\n"
"  $('dSat').innerHTML='';   /* tabulka druzic patri jen do GPS detailu */\n"
"\n"
"  if(zoom==='adev'){ drawZoomAdev(svg,ax); return; }\n"
"  if(zoom==='pn'){ drawZoomPn(svg,ax); return; }\n"
"  if(zoom==='hist'){ drawZoomHist(svg,ax); return; }\n"
"  if(zoom==='spec'){ drawZoomSpec(svg,ax); return; }\n"
"  if(zoom==='gq'){ drawZoomGq(svg,ax); return; }\n"
"\n"
"  var s=spec(zoom);\n"
"  $('dTtl').textContent=s.title;\n"
"  $('dNote').textContent=s.note;\n"
"  if(!s.span){ $('dSt').innerHTML=''; return; }\n"
"  var lo=s.span[0], hi=s.span[1];\n"
"\n"
"  for(i=1;i<10;i++){ var g=mk('line','g');\n"
"    g.setAttribute('x1',0); g.setAttribute('x2',100);\n"
"    g.setAttribute('y1',i*10); g.setAttribute('y2',i*10); svg.appendChild(g); }\n"
"  /* Graf Vc: obe krivky maji sve meritko (spec -> s.spans), popisek dilku nese obe hodnoty: kod DAC | Vc. */\n"
"  var zv=(s.k==='vc')?vcSpan(s,0):null, zd=(s.k==='vc'&&s.spans&&s.spans[1])?s.spans[1]:null;\n"
"  for(i=0;i<=4;i++){\n"
"    var b=document.createElement('b'); b.style.top=(i*25)+'%';\n"
"    if(zv){   /* Vc: vlevo kod DAC (povel), vpravo napeti (ADC) - jako v karte */\n"
"      if(zd){ var bl=document.createElement('b'); bl.className='l'; bl.style.top=(i*25)+'%';\n"
"              bl.textContent=Math.round((zd[1]-(zd[1]-zd[0])*i/4)*DAC_K)+' LSB'; ax.appendChild(bl); }\n"
"      b.textContent=s.spans[0]?s.fmt(zv[1]-(zv[1]-zv[0])*i/4):'';\n"
"    } else b.textContent=s.fmt(hi-(hi-lo)*i/4);\n"
"    ax.appendChild(b);\n"
"  }\n"
"  /* !! Osa X musi vychazet z CASU, ne z poctu vzorku: v rezimu datalogu je jeden\n"
"   * vzorek step*10 s (u okna 24 h klidne 30 min), takze puvodni 'vzorek = 1 s'\n"
"   * popisovalo 24 h jako '48 s'. V zivem okne vzorek = 1 s (poll 1 Hz). */\n"
"  var n=s.series[0].a.length;\n"
"  var totalS=(DL&&DL.t.length>1)?(DL.t[DL.t.length-1]-DL.t[0]):n;\n"
"  for(i=0;i<=4;i++){\n"
"    var u=document.createElement('u'); u.style.left=(i*25)+'%';\n"
"    var age=totalS*(1-i/4);\n"
"    u.textContent=(age<1?'ted':('-'+dur(age)));\n"
"    ax.appendChild(u);\n"
"  }\n"
"  for(j=0;j<s.series.length;j++){\n"
"    if(s.series[j].hid) continue;\n"
"    var pl=mk('polyline','ln s'+s.series[j].c), zs=(s.k==='vc')?vcSpan(s,j):[lo,hi];\n"
"    pl.setAttribute('points',pointsOf(s.series[j].a,zs[0],zs[1]));\n"
"    svg.appendChild(pl);\n"
"  }\n"
"  var h='';\n"
"  for(j=0;j<s.series.length;j++){\n"
"    var st=stats(s.series[j].a);\n"
"    h+='<div'+((s.k==='temp'||s.k==='pwr'||s.k==='vc')?(' data-g='+s.k+' data-s='+j+(s.series[j].hid?' class=off':'')):'')+'><div class=k>'+s.series[j].n+'</div><div class=v>'+(st?(s.series[j].fmt||s.fmt)(st.last):'--')+'</div></div>';\n"
"  }\n"
"  var s0=stats(s.series[0].a);\n"
"  if(s0){\n"
"    h+='<div><div class=k>MIN</div><div class=v>'+s.fmt(s0.min)+'</div></div>';\n"
"    h+='<div><div class=k>MAX</div><div class=v>'+s.fmt(s0.max)+'</div></div>';\n"
"    h+='<div><div class=k>PP</div><div class=v>'+s.fmt(s0.max-s0.min)+'</div></div>';\n"
"    h+='<div><div class=k>PRUMER</div><div class=v>'+s.fmt(s0.mean)+'</div></div>';\n"
"    h+='<div><div class=k>SMER. ODCH.</div><div class=v>'+s.fmt(s0.sd)+'</div></div>';\n"
"    h+='<div><div class=k>VZORKU</div><div class=v>'+s0.n+'</div></div>';\n"
"  }\n"
"  $('dSt').innerHTML=h;\n"
"  $('dSat').innerHTML=seriesTable(s);   /* rozpad po jednotlivych senzorech/vetvich */\n"
"}\n"
"\n"
"/* -- detail GPS: velky sky plot + prehled druzic ---------------------------- */\n"
"var CONST=['GPS','GLONASS','Galileo','BeiDou'];\n"
"function cnCol(cn){ return cn>=40?'var(--ok)':(cn>=25?'var(--warn)':'var(--bad)'); }\n"
"function drawZoomGps(svg,ax){\n"
"  $('dTtl').textContent='GPS - sky plot a druzice';\n"
"  $('dNote').textContent='Stred = zenit (elevace 90 st.), okraj = obzor. Kruznice po 30 st. elevace, '\n"
"    +'azimut 0 st. = sever po smeru hodin. Barva = C/N0: zelena >=40, zluta >=25, cervena niz. '\n"
"    +'Prazdne kolecko = druzice v dosahu, ale netrackovana. Prefix pismene = souhvezdi (G/R/E/C).';\n"
"  var i, e;\n"
"  /* Mrizka: elevacni kruznice + svetove strany. */\n"
"  var rings=[92,61,31];\n"
"  for(i=0;i<rings.length;i++){ e=mk('circle','skc'); e.setAttribute('r',rings[i]); svg.appendChild(e); }\n"
"  e=mk('line','skc'); e.setAttribute('x1',-92); e.setAttribute('y1',0);\n"
"  e.setAttribute('x2',92); e.setAttribute('y2',0); svg.appendChild(e);\n"
"  e=mk('line','skc'); e.setAttribute('x1',0); e.setAttribute('y1',-92);\n"
"  e.setAttribute('x2',0); e.setAttribute('y2',92); svg.appendChild(e);\n"
"  var dirs=[['S',0,-95],['J',0,101],['V',99,3],['Z',-99,3]];\n"
"  for(i=0;i<dirs.length;i++){ e=mk('text','skt'); e.setAttribute('x',dirs[i][1]);\n"
"    e.setAttribute('y',dirs[i][2]); e.textContent=dirs[i][0]; svg.appendChild(e); }\n"
"  var elv=[['60',0,-58],['30',0,-28]];\n"
"  for(i=0;i<elv.length;i++){ e=mk('text','skp'); e.setAttribute('x',elv[i][1]);\n"
"    e.setAttribute('y',elv[i][2]); e.textContent=elv[i][0]; svg.appendChild(e); }\n"
"\n"
"  var S=(SAT&&SAT.s)?SAT.s.slice(0):[];\n"
"  for(i=0;i<S.length;i++){\n"
"    var prn=S[i][0], el=S[i][1], az=S[i][2], cn=S[i][3], co=S[i][4];\n"
"    var r=92*(90-el)/90; if(r<0)r=0;\n"
"    var a=az*Math.PI/180, x=r*Math.sin(a), y=-r*Math.cos(a);\n"
"    e=mk('circle'); e.setAttribute('cx',x.toFixed(1)); e.setAttribute('cy',y.toFixed(1));\n"
"    e.setAttribute('r',cn>0?6:4);\n"
"    e.setAttribute('fill',cn>0?cnCol(cn):'none');\n"
"    e.setAttribute('stroke',cn>0?'var(--pnl)':'var(--dim)');\n"
"    e.setAttribute('stroke-width',cn>0?'0.8':'1.2'); svg.appendChild(e);\n"
"    e=mk('text','skp'); e.setAttribute('x',x.toFixed(1)); e.setAttribute('y',(y-8).toFixed(1));\n"
"    e.textContent=(('GREC').charAt(co)||'G')+prn; svg.appendChild(e);\n"
"  }\n"
"\n"
"  /* Souhrn + tabulka druzic serazenych podle C/N0 (nejsilnejsi prvni). */\n"
"  var g=(LAST&&LAST.gps)?LAST.gps:{}, used=g.num_sat||0;\n"
"  var trk=0, sum=0;\n"
"  for(i=0;i<S.length;i++) if(S[i][3]>0){ trk++; sum+=S[i][3]; }\n"
"  var fm=g.fix_mode||0;\n"
"  var h='';\n"
"  h+='<div><div class=k>FIX</div><div class=v>'+(fm>=3?'3D':(fm===2?'2D':'bez fixu'))+'</div></div>';\n"
"  h+='<div><div class=k>POUZITO / VIDENO</div><div class=v>'+used+' / '+S.length+'</div></div>';\n"
"  h+='<div><div class=k>TRACKOVANO</div><div class=v>'+trk+'</div></div>';\n"
"  h+='<div><div class=k>PRUMER C/N0</div><div class=v>'+(trk?Math.round(sum/trk)+' dB':'--')+'</div></div>';\n"
"  h+='<div><div class=k>HDOP</div><div class=v>'+(g.hdop===null||g.hdop===undefined?'--':g.hdop)+'</div></div>';\n"
"  h+='<div><div class=k>CAS UTC</div><div class=v>'+(g.time||'--')+'</div></div>';\n"
"  h+='<div><div class=k>POLOHA</div><div class=v>'+((g.lat===null||g.lat===undefined)?'--':(g.lat+', '+g.lon))+'</div></div>';\n"
"  h+='<div><div class=k>VYSKA</div><div class=v>'+((g.alt_m===null||g.alt_m===undefined)?'--':(g.alt_m+' m'))+'</div></div>';\n"
"  $('dSt').innerHTML=h;\n"
"\n"
"  S.sort(function(p,q){ return q[3]-p[3]; });\n"
"  var t='<div class=sattab>';\n"
"  for(i=0;i<S.length;i++){\n"
"    var w=Math.min(100,S[i][3]*2);\n"
"    t+='<div class=satrow><b>'+(('GREC').charAt(S[i][4])||'G')+S[i][0]+'</b>'\n"
"      +'<i>'+(CONST[S[i][4]]||'?')+'</i>'\n"
"      +'<u>el '+S[i][1]+' st.</u><u>az '+S[i][2]+' st.</u>'\n"
"      +'<div class=satbar><span style=width:'+w+'%;background:'+cnCol(S[i][3])+'></span></div>'\n"
"      +'<em>'+(S[i][3]>0?S[i][3]+' dB':'--')+'</em></div>';\n"
"  }\n"
"  t+='</div>';\n"
"  if(!S.length) t='<div class=dnote>Zadne druzice - ceka se na prvni data z prijimace.</div>';\n"
"  $('dSat').innerHTML=t;   /* vlastni kontejner -> prepise se, nehromadi se */\n"
"}\n"
"\n"
"/* Detail fazoveho sumu: log-log L(f), stejna data jako karta (pnCompute). */\n"
"function drawZoomPn(svg,ax){\n"
"  $('dTtl').textContent='FAZOVY SUM L(f) - dBc/Hz vs offset [Hz]';\n"
"  $('dNote').textContent='L(f) z realnych mereni. fs~1 Hz -> jen nizke offsety do Nyquistu (fs/2); Welch 50 %.';\n"
"  var n=M.f.length,i;\n"
"  if(n<PN_N){ $('dSt').innerHTML=''; return; }\n"
"  var tau0=mTau0(n); if(!(tau0>0)){ $('dSt').innerHTML=''; return; }\n"
"  var fs=1/tau0, mean=0; for(i=0;i<n;i++) mean+=M.f[i]; mean/=n;\n"
"  if(!(mean>0)){ $('dSt').innerHTML=''; return; }\n"
"  var y=[]; for(i=0;i<n;i++) y.push((M.f[i]-mean)/mean);\n"
"  var r=pnCompute(y,mean,fs), P=r.pts;\n"
"  if(!P.length){ $('dSt').innerHTML=''; return; }\n"
"  var lo=P[0].l,hi=P[0].l; for(i=1;i<P.length;i++){ if(P[i].l<lo)lo=P[i].l; if(P[i].l>hi)hi=P[i].l; }\n"
"  if(hi-lo<10){ var md=(hi+lo)/2; lo=md-5; hi=md+5; }\n"
"  var ay=niceAxis(lo,hi,6); lo=ay.lo; hi=ay.hi;\n"
"  var axl=niceAxisLog(Math.log10(P[0].f),Math.log10(P[P.length-1].f));\n"
"  var xlo=axl.lo,xhi=axl.hi,k,lv,xm;\n"
"  for(i=0;i<ay.t.length;i++){ var vv=ay.t[i], yy=100-(vv-lo)*100/(hi-lo); if(yy<-0.05||yy>100.05) continue;\n"
"    var g=mk('line','g'); g.setAttribute('x1',0);g.setAttribute('x2',100);g.setAttribute('y1',yy);g.setAttribute('y2',yy); svg.appendChild(g);\n"
"    var b=document.createElement('b'); b.style.top=yy+'%'; b.textContent=vv.toFixed(0); ax.appendChild(b); }\n"
"  for(i=Math.floor(xlo);i<=xhi;i++){ var xx=(xhi>xlo)?((i-xlo)*100/(xhi-xlo)):0;\n"
"    if(xx>=-0.05&&xx<=100.05){ var gv=mk('line','gv'); gv.setAttribute('x1',xx);gv.setAttribute('x2',xx);gv.setAttribute('y1',0);gv.setAttribute('y2',100); svg.appendChild(gv);\n"
"      var u=document.createElement('u'); u.style.left=xx+'%'; u.textContent=fmtOff(i); ax.appendChild(u); }\n"
"    if(i<xhi) for(k=2;k<10;k++){ lv=i+Math.log10(k); xm=(lv-xlo)*100/(xhi-xlo); if(xm<0||xm>100) continue;\n"
"      var gm=mk('line','gvm'); gm.setAttribute('x1',xm);gm.setAttribute('x2',xm);gm.setAttribute('y1',0);gm.setAttribute('y2',100); svg.appendChild(gm); } }\n"
"  var p='';\n"
"  for(i=0;i<P.length;i++){ var x=(xhi>xlo)?((Math.log10(P[i].f)-xlo)*100/(xhi-xlo)):0, yv=100-(P[i].l-lo)*100/(hi-lo);\n"
"    if(yv<0)yv=0; if(yv>100)yv=100; p+=x.toFixed(2)+','+yv.toFixed(2)+' '; }\n"
"  var pl=mk('polyline','ln s2'); pl.setAttribute('points',p); svg.appendChild(pl);\n"
"  var h='';\n"
"  for(i=0;i<P.length;i++) h+='<div><div class=k>'+fmtOff(Math.log10(P[i].f))+'</div><div class=v>'+P[i].l.toFixed(1)+' dBc/Hz</div></div>';\n"
"  $('dSt').innerHTML=h;\n"
"}\n"
"/* Detail histogramu: jemnejsi sloupce (48), normalni krivka a momenty rozdeleni. */\n"
"function drawZoomHist(svg,ax){\n"
"  $('dTtl').textContent='HISTOGRAM - odchylky kmitoctu od prumeru okna';\n"
"  var f=clean(M.f),n=f.length,i,k;\n"
"  if(n<8){ $('dSt').innerHTML=''; $('dNote').textContent='Zatim '+n+' mereni, histogram potrebuje aspon 8.'; return; }\n"
"  $('dNote').textContent='Cervene = nad 2 sigma. Cerchovana krivka = normalni rozdeleni se stejnym prumerem a sigma. '\n"
"    +'Sikmost a spicatost (excess) 0 = gaussovske rozdeleni; vyssi spicatost = tezke ocasy (vystrelky).';\n"
"  var m=0; for(i=0;i<n;i++) m+=f[i]; m/=n;\n"
"  var d=[],s2=0,s3=0,s4=0,q;\n"
"  for(i=0;i<n;i++) d.push(f[i]-m);\n"
"  var mn=Math.min.apply(null,d), mxv=Math.max.apply(null,d), lo=mn, hi=mxv;\n"
"  if(!(hi>lo)){ lo-=5e-6; hi+=5e-6; }\n"
"  var NB=48,cnt=[];\n"
"  for(i=0;i<NB;i++) cnt.push(0);\n"
"  for(i=0;i<n;i++){ k=Math.floor((d[i]-lo)/(hi-lo)*NB); if(k<0)k=0; if(k>=NB)k=NB-1; cnt[k]++; }\n"
"  var ymax=0; for(i=0;i<NB;i++) if(cnt[i]>ymax) ymax=cnt[i];\n"
"  for(i=0;i<n;i++){ q=d[i]*d[i]; s2+=q; s3+=q*d[i]; s4+=q*q; }\n"
"  var sp=Math.sqrt(s2/n), sg=stats(d), lim=sg?2*sg.sd:0, bw=(hi-lo)/NB, pw=100/NB;\n"
"  var pk=(sp>0)?(n*bw/(sp*Math.sqrt(2*Math.PI))):0;\n"
"  if(pk>ymax) ymax=pk;\n"
"  var ayH=niceAxis(0,ymax,5),vv,yy,g,b,u,r,p;\n"
"  for(i=0;i<ayH.t.length;i++){ vv=ayH.t[i]; yy=100-vv/ymax*96; if(yy<-0.05||yy>100.05) continue;\n"
"    g=mk('line','g'); g.setAttribute('x1',0); g.setAttribute('x2',100); g.setAttribute('y1',yy); g.setAttribute('y2',yy); svg.appendChild(g);\n"
"    b=document.createElement('b'); b.style.top=yy+'%'; b.textContent=String(Math.round(vv)); ax.appendChild(b); }\n"
"  var axH=niceAxis(lo,hi,5),xx;\n"
"  for(i=0;i<axH.t.length;i++){ vv=axH.t[i]; xx=(vv-lo)*100/(hi-lo); if(xx<-0.05||xx>100.05) continue;\n"
"    g=mk('line','gv'); g.setAttribute('x1',xx); g.setAttribute('x2',xx); g.setAttribute('y1',0); g.setAttribute('y2',100); svg.appendChild(g);\n"
"    u=document.createElement('u'); u.style.left=xx+'%'; u.textContent=(vv>=0?'+':'')+vv.toFixed(5); ax.appendChild(u); }\n"
"  for(i=0;i<NB;i++){\n"
"    var bh=cnt[i]/ymax*96, mid=lo+(i+0.5)*bw;\n"
"    r=mk('rect',(cnt[i]>0&&lim>0&&Math.abs(mid)>lim)?'hb2':'hb');\n"
"    r.setAttribute('x',(i*pw+0.2).toFixed(2)); r.setAttribute('y',(100-bh).toFixed(2));\n"
"    r.setAttribute('width',(pw-0.4).toFixed(2)); r.setAttribute('height',bh.toFixed(2)); svg.appendChild(r);\n"
"  }\n"
"  if(sp>0){ p='';\n"
"    for(i=0;i<=120;i++){ var gx=lo+(hi-lo)*i/120, gy=100-pk*Math.exp(-gx*gx/(2*sp*sp))/ymax*96;\n"
"      p+=(i*100/120).toFixed(2)+','+gy.toFixed(2)+' '; }\n"
"    var gl=mk('polyline','ln rf'); gl.setAttribute('points',p); svg.appendChild(gl); }\n"
"  var sr=d.slice(0); sr.sort(function(a1,b1){ return a1-b1; });\n"
"  var md=(n%2)?sr[(n-1)/2]:(sr[n/2-1]+sr[n/2])/2;\n"
"  var lm=mk('line','ln s3'), ld=mk('line','ln s1'), xm=(0-lo)/(hi-lo)*100, xd=(md-lo)/(hi-lo)*100;\n"
"  lm.setAttribute('x1',xm); lm.setAttribute('x2',xm); lm.setAttribute('y1',0); lm.setAttribute('y2',100); svg.appendChild(lm);\n"
"  ld.setAttribute('x1',xd); ld.setAttribute('x2',xd); ld.setAttribute('y1',0); ld.setAttribute('y2',100); svg.appendChild(ld);\n"
"  var nOut=0; for(i=0;i<n;i++) if(lim>0&&Math.abs(d[i])>lim) nOut++;\n"
"  function z5(v){ return (v>=0?'+':'')+v.toFixed(5)+' Hz'; }\n"
"  function cell(kk,vv2){ return '<div><div class=k>'+kk+'</div><div class=v>'+vv2+'</div></div>'; }\n"
"  var h=cell('VZORKU N',n)+cell('PRUMER',m.toFixed(5)+' Hz')+cell('MEDIAN',(m+md).toFixed(5)+' Hz')\n"
"    +cell('SIGMA (n-1)',sg?sg.sd.toFixed(5)+' Hz':'--')+cell('MIN',z5(mn))+cell('MAX',z5(mxv))\n"
"    +cell('PEAK-PEAK',(mxv-mn).toFixed(5)+' Hz')\n"
"    +cell('SIKMOST',sp>0?(s3/n/(sp*sp*sp)).toFixed(2):'--')\n"
"    +cell('SPICATOST',sp>0?(s4/n/(sp*sp*sp*sp)-3).toFixed(2):'--')\n"
"    +cell('NAD 2 SIGMA',nOut+' ('+(100*nOut/n).toFixed(1)+' %)')+cell('BIN',bw.toFixed(6)+' Hz');\n"
"  $('dSt').innerHTML=h;\n"
"}\n"
"/* Detail kvality GPS: pocet druzic (osa vlevo) a HDOP (osa vpravo) kazdy se SVOU osou - v karte je HDOP kresleny 3x zvetseny. */\n"
"function drawZoomGq(svg,ax){\n"
"  $('dTtl').textContent='KVALITA GPS v case - druzice a HDOP';\n"
"  var ns=tail('ns'), hd=tail('hd'), cs=clean(ns), hc=clean(hd), i, b, u;\n"
"  $('dNote').textContent='Zdroj: zive okno relace (datalog sats a hdop zatim neposila). Zelena = pocet druzic (osa vlevo), '\n"
"    +'druha krivka = HDOP (osa vpravo, nizsi = lepsi). Propady poctu druzic a skoky HDOP ukazou zastineni anteny.';\n"
"  if(cs.length<2){ $('dSt').innerHTML=''; return; }\n"
"  var topS=Math.max(12,Math.max.apply(null,cs)), topH=3;\n"
"  for(i=0;i<hc.length;i++) if(hc[i]>topH) topH=hc[i];\n"
"  for(i=1;i<10;i++){ var g=mk('line','g');\n"
"    g.setAttribute('x1',0); g.setAttribute('x2',100); g.setAttribute('y1',i*10); g.setAttribute('y2',i*10); svg.appendChild(g); }\n"
"  for(i=0;i<=4;i++){\n"
"    b=document.createElement('b'); b.className='l'; b.style.top=(i*25)+'%';\n"
"    b.textContent=Math.round(topS*(1-i/4))+' sat'; ax.appendChild(b);\n"
"    b=document.createElement('b'); b.style.top=(i*25)+'%';\n"
"    b.textContent=(topH*(1-i/4)).toFixed(1); ax.appendChild(b);\n"
"  }\n"
"  var tot=DL?dlWin:(ns.length-1);\n"
"  for(i=0;i<=4;i++){\n"
"    u=document.createElement('u'); u.style.left=(i*25)+'%';\n"
"    u.textContent=(i===4)?'ted':('-'+dur(tot*(1-i/4))); ax.appendChild(u);\n"
"  }\n"
"  var pS=mk('polyline','ln s3'); pS.setAttribute('points',pointsOf(ns,0,topS)); svg.appendChild(pS);\n"
"  if(hc.length>1){ var pH=mk('polyline','ln s1'); pH.setAttribute('points',pointsOf(hd,0,topH)); svg.appendChild(pH); }\n"
"  var sS=stats(ns), sH=stats(hd);\n"
"  function cell(kk,vv){ return '<div><div class=k>'+kk+'</div><div class=v>'+vv+'</div></div>'; }\n"
"  $('dSt').innerHTML=cell('DRUZIC TED',sS.last)+cell('PRUMER',sS.mean.toFixed(1))+cell('MINIMUM',sS.min)+cell('MAXIMUM',sS.max)\n"
"    +(sH?(cell('HDOP TED',sH.last.toFixed(1))+cell('HDOP PRUMER',sH.mean.toFixed(1))+cell('HDOP MAX',sH.max.toFixed(1))):'')\n"
"    +cell('VZORKU',sS.n)+cell('OKNO',dur(tot));\n"
"}\n"
"/* Detail spektrogramu Df: barevny pas pres celou plochu + krivka odchylky s osou v Hz. */\n"
"function drawZoomSpec(svg,ax){\n"
"  $('dTtl').textContent='SPEKTROGRAM Df - odchylka od prumeru okna v case';\n"
"  var f=clean(src('f')),n=f.length,i;\n"
"  if(n<8){ $('dSt').innerHTML=''; $('dNote').textContent='Zatim '+n+' mereni, spektrogram potrebuje aspon 8.'; return; }\n"
"  $('dNote').textContent='Barevny pas: modra = pod prumerem, zluta = nad. Krivka je tataz odchylka v Hz. '\n"
"    +'Periodicita (teplotni cyklus, klimatizace) se projevi pravidelnym stridanim pasu.'\n"
"    +(DL?' Zdroj: datalog z W25Q (decimovano).':' Zdroj: zive okno.');\n"
"  var m=0; for(i=0;i<n;i++) m+=f[i]; m/=n;\n"
"  var d=[],mx=0,q,w=100/n,r,c;\n"
"  for(i=0;i<n;i++){ q=f[i]-m; d.push(q); if(Math.abs(q)>mx) mx=Math.abs(q); }\n"
"  if(!(mx>0)) mx=1e-9;\n"
"  for(i=0;i<n;i++){\n"
"    q=d[i]/mx;\n"
"    c=(q>0.5)?'sp4':(q>0.15)?'sp3':(q>-0.15)?'sp2':(q>-0.5)?'sp1':'sp0';\n"
"    r=mk('rect',c); r.setAttribute('x',(i*w).toFixed(3)); r.setAttribute('y',0);\n"
"    r.setAttribute('width',(w+0.05).toFixed(3)); r.setAttribute('height',100); svg.appendChild(r);\n"
"  }\n"
"  var g=mk('line','g'), b, u;\n"
"  g.setAttribute('x1',0); g.setAttribute('x2',100); g.setAttribute('y1',50); g.setAttribute('y2',50); svg.appendChild(g);\n"
"  for(i=0;i<=4;i++){\n"
"    b=document.createElement('b'); b.style.top=(i*25)+'%';\n"
"    q=mx-2*mx*i/4; b.textContent=(q>=0?'+':'')+q.toFixed(5); ax.appendChild(b);\n"
"  }\n"
"  var tot=DL?dlWin:(n-1);\n"
"  for(i=0;i<=4;i++){\n"
"    u=document.createElement('u'); u.style.left=(i*25)+'%';\n"
"    u.textContent=(i===4)?'ted':('-'+dur(tot*(1-i/4))); ax.appendChild(u);\n"
"  }\n"
"  var pl=mk('polyline','ln s3'); pl.setAttribute('points',pointsOf(d,-mx,mx)); svg.appendChild(pl);\n"
"  var st=stats(d);\n"
"  function cell(kk,vv){ return '<div><div class=k>'+kk+'</div><div class=v>'+vv+'</div></div>'; }\n"
"  function z5(v){ return (v>=0?'+':'')+v.toFixed(5)+' Hz'; }\n"
"  $('dSt').innerHTML=cell('ROZSAH','+-'+mx.toFixed(5)+' Hz')+cell('MIN',z5(st.min))+cell('MAX',z5(st.max))\n"
"    +cell('PEAK-PEAK',(st.max-st.min).toFixed(5)+' Hz')+cell('SMER. ODCH.',st.sd.toFixed(5)+' Hz')\n"
"    +cell('VZORKU',st.n)+cell('OKNO',dur(tot))+cell('PRUMER',m.toFixed(5)+' Hz');\n"
"}\n"
"function drawZoomAdev(svg,ax){\n"
"  var met=stabMetric||'adev';\n"
"  $('dTtl').textContent=metLabel(met)+' sigma_y(tau) - log-log';\n"
"  $('dNote').textContent='Prekryvajici se (overlapping) odhad z realnych mereni z FPGA (metrika podle volby na karte), tau0 = skutecny rozestup mereni. '\n"
"    +'Osy jsou dekadicke, vedlejsi cary = mantisy 2..9; carka-tecka = podlaha citace (TDC), pod ni meri citac, ne oscilator. '\n"
"    +'Cim vic paru, tim duveryhodnejsi odhad - relativni nejistota klesa zhruba jako 1/sqrt(2N).'\n"
"    +(webCtl?'':' RESET ALLAN je zamcen: vzdalene ovladani je na pristroji vypnute (Nastaveni > SIT > PRISTUP).');\n"
"  var A=stabA||lastAdev,i,j;\n"
"  if(!A||A.length<2){\n"
"    /* Prazdny detail BEZ vysvetleni byl matouci: rekni proc a co delat. */\n"
"    $('dSt').innerHTML='<div><div class=k>STAV</div><div class=v>zatim malo bodu</div></div>';\n"
"    $('dNote').textContent+=' ZATIM NENI CO KRESLIT: Allan potrebuje aspon 2 body. '\n"
"      +((LAST&&LAST.uptime_s!==undefined&&LAST.uptime_s<1200)?'Pristroj po zapnuti (uptime '+LAST.uptime_s+' s) ceka na ustaleni reference OCXO, pyramida zacne ~15 min po zapnuti. ':'')\n"
"      +'Web pocita vlastni Allan az z 4 mereni (zatim '+M.f.length+').';\n"
"    return; }\n"
"  var lt=[],ls=[];\n"
"  for(i=0;i<A.length;i++){ lt.push(Math.log(A[i].tau)/Math.LN10);\n"
"    ls.push(A[i].sig>0?Math.log(A[i].sig)/Math.LN10:null); }\n"
"  var cs=clean(ls); if(cs.length<2){ $('dSt').innerHTML=''; return; }\n"
"  /* STEJNE osy jako na nahledu: cele dekady, vedlejsi log cary, popisky na dekadach, podlaha citace. */\n"
"  var lh=axLim(cs,met,A,stabTau0), ay=niceAxisLog(lh[0],lh[1]), axl=niceAxisLog(lt[0],lt[lt.length-1]);\n"
"  var slo=ay.lo, shi=ay.hi, tlo=axl.lo, thi=axl.hi, rY=(shi>slo)?(shi-slo):1, rX=(thi>tlo)?(thi-tlo):1;\n"
"  var dd,kk,pm,gl,b,u;\n"
"  function hl(p,c){ var g=mk('line',c); g.setAttribute('x1',0); g.setAttribute('x2',100); g.setAttribute('y1',p); g.setAttribute('y2',p); svg.appendChild(g); }\n"
"  function vl(p,c){ var g=mk('line',c); g.setAttribute('y1',0); g.setAttribute('y2',100); g.setAttribute('x1',p); g.setAttribute('x2',p); svg.appendChild(g); }\n"
"  for(dd=Math.floor(slo);dd<shi;dd++) for(kk=2;kk<10;kk++){ pm=100-(dd+Math.log(kk)/Math.LN10-slo)*100/rY; if(pm>=0&&pm<=100) hl(pm,'gm'); }\n"
"  for(dd=Math.floor(tlo);dd<thi;dd++) for(kk=2;kk<10;kk++){ pm=(dd+Math.log(kk)/Math.LN10-tlo)*100/rX; if(pm>=0&&pm<=100) vl(pm,'gvm'); }\n"
"  for(i=0;i<ay.t.length;i++){ pm=100-(ay.t[i]-slo)*100/rY; if(pm<-0.05||pm>100.05) continue; hl(pm,'g');\n"
"    b=document.createElement('b'); b.style.top=pm+'%'; b.textContent=sci(Math.pow(10,ay.t[i])); ax.appendChild(b); }\n"
"  for(i=0;i<axl.t.length;i++){ pm=(axl.t[i]-tlo)*100/rX; if(pm<-0.05||pm>100.05) continue; vl(pm,'gv');\n"
"    u=document.createElement('u'); u.style.left=pm+'%'; if(pm<4) u.style.transform='none'; else if(pm>96) u.style.transform='translateX(-100%)';\n"
"    u.textContent=dur(Math.pow(10,axl.t[i])); ax.appendChild(u); }\n"
"  /* podlaha citace (kvantizace TDC), stejny vzorec jako na nahledu */\n"
"  var tdc=(LAST&&LAST.tdc_ps)?LAST.tdc_ps*1e-12*Math.sqrt(12):0, pf='', fExit=0;\n"
"  for(j=0;tdc>0&&j<A.length;j++){\n"
"    var fv=floorOf(met,A[j].tau,stabTau0,tdc);\n"
"    var fy=100-(Math.log(fv)/Math.LN10-slo)*100/rY;\n"
"    if(fy>100){ fExit=A[j].tau; break; }   /* pod osou - rozsah osy rizi jen krivka, podlaha ji netahne */\n"
"    if(fy<0) continue;\n"
"    pf+=((lt[j]-tlo)*100/rX).toFixed(2)+','+fy.toFixed(2)+' ';\n"
"  }\n"
"  if(fExit) $('dNote').textContent+=' Podlaha citace lezi pod osou od tau '+dur(fExit)+' (osa se ridi krivkou).';\n"
"  if(pf){ var pfl=mk('polyline','ln s2'); pfl.setAttribute('points',pf); pfl.setAttribute('stroke-dasharray','6 3 1 3'); svg.appendChild(pfl); }\n"
"  var p='';\n"
"  for(i=0;i<A.length;i++){\n"
"    if(ls[i]===null) continue;\n"
"    var x=(lt[i]-tlo)*100/rX, yy=100-(ls[i]-slo)*100/rY;\n"
"    if(yy<0)yy=0; if(yy>100)yy=100;\n"
"    p+=x.toFixed(2)+','+yy.toFixed(2)+' ';\n"
"  }\n"
"  var pl=mk('polyline','ln s3'); pl.setAttribute('points',p); svg.appendChild(pl);\n"
"  var h='';\n"
"  for(i=0;i<A.length;i++)\n"
"    h+='<div><div class=k>tau '+(A[i].tau<1?A[i].tau.toFixed(2):A[i].tau.toFixed(0))\n"
"      +' s</div><div class=v>'+sci(A[i].sig)+'</div></div>';\n"
"  h+='<div><div class=k>PARU (posl.)</div><div class=v>'+A[A.length-1].n+'</div></div>';\n"
"  $('dSt').innerHTML=h;\n"
"}\n"
"\n"
"/* -- formatovani ----------------------------------------------------------- */\n"
"function grp3(t){ var o='',c=0,i; for(i=t.length-1;i>=0;i--){ o=t.charAt(i)+o; if((++c)%3===0&&i>0)o=' '+o; } return o; }\n"
"function fmtFreq(v){\n"
"  if(v===null||v===undefined) return null;\n"
"  var neg=v<0; if(neg)v=-v;\n"
"  var ip=Math.floor(v), fp=Math.round((v-ip)*100000);\n"
"  if(fp>=100000){ip++;fp=0;}\n"
"  var fs=String(fp); while(fs.length<5) fs='0'+fs;\n"
"  return (neg?'-':'')+grp3(String(ip))+','+fs;\n"
"}\n"
"/* Headline jako na DISPLEJI (displej je AUTORITA): posledni DUVERYHODNA cislice\n"
" * modre podtrzena, za ni NEJISTA mista mensim pismem a svetlejsim odstinem.\n"
" * Hranice se NEPOCITA napevno (driv vzdy 3. desetina, bez ohledu na rozliseni\n"
" * - proto podtrhavala JINE cislo nez displej). Bere se ze SKUTECNEHO rozliseni,\n"
" * presne jako firmware `freq_uncertain_frac`: u_res = NAMERENA sigma_y@1s Z\n"
" * FIRMWARU (`sy1e15` v /api/state = tataz g_adev_1s co displej -> JEDEN zdroj,\n"
" * takze podtrhavaji TOTEZ cislo; driv klientske sigmaAtTau(1) = jina sigma_y = jine\n"
" * cislo), jinak teoreticke sqrt2*tdc/gate; res_hz = u_res*f; nejista je kazda cislice\n"
" * od konce, jejiz mistni hodnota je pod res_hz (smi zasahnout i do cele casti,\n"
" * F-0177). Zobrazuje 7 desetin (hi-res /4 jako displej). */\n"
"function fmtFreqHtml(v){\n"
"  if(v===null||v===undefined) return null;\n"
"  var neg=v<0; if(neg)v=-v;\n"
"  var NF=7, iv=Math.floor(v), fp=Math.round((v-iv)*1e7);\n"
"  if(fp>=1e7){ fp-=1e7; iv+=1; }\n"
"  var ipS=String(iv), fsS=String(fp); while(fsS.length<NF) fsS='0'+fsS;\n"
"  var s=LAST, sy=(s&&s.sy1e15>0)?s.sy1e15*1e-15:0;\n"
"  /* podlaha = rozliseni hradla; namerena sigma ji smi jen zvetsit (synchronni\n"
"   * signal ma konstantni kvantizaci -> sigma ~0, viz freq_uncertain_frac) */\n"
"  var uFl=(s&&s.tdc_ps&&(+s.gate_ns)>0)?Math.SQRT2*(s.tdc_ps*1e-12)/((+s.gate_ns)*1e-9):0;\n"
"  var uRes=(sy>uFl)?sy:uFl;\n"
"  var resHz=uRes*v, nUnc;\n"
"  if(resHz>0){ nUnc=0; var pv=Math.pow(10,-NF); while(pv<resHz&&nUnc<NF+12){nUnc++;pv*=10;} }\n"
"  else nUnc=2;   /* bez rozliseni (jeste zadny ADEV, mrtve hradlo) -> puvodni vzhled */\n"
"  var total=ipS.length+NF;\n"
"  if(nUnc<1)nUnc=1; if(nUnc>total-1)nUnc=total-1;\n"
"  var nCert=total-nUnc;   /* duveryhodnych cislic ZLEVA (1-based); nCert = posledni podtrzena */\n"
"  function wr(ch,pos){\n"
"    if(pos<nCert) return ch;\n"
"    if(pos===nCert) return '<b class=fc>'+ch+'</b>';\n"
"    if(pos===nCert+1) return '<i class=fs>'+ch+'</i>';\n"
"    return '<i class=fu>'+ch+'</i>';\n"
"  }\n"
"  var out=neg?'-':'', il=ipS.length, i, rem;\n"
"  for(i=0;i<il;i++){ out+=wr(ipS.charAt(i),i+1); rem=il-1-i; if(rem>0&&rem%3===0) out+='.'; }\n"
"  out+=',';\n"
"  for(i=0;i<NF;i++) out+=wr(fsS.charAt(i),il+i+1);\n"
"  return out;\n"
"}\n"
"function fmtPer(v){\n"
"  if(!v) return null; var p=1/v;\n"
"  if(p<1e-6) return (p*1e9).toFixed(4)+' ns';\n"
"  if(p<1e-3) return (p*1e6).toFixed(4)+' us';\n"
"  if(p<1) return (p*1e3).toFixed(5)+' ms';\n"
"  return p.toFixed(6)+' s';\n"
"}\n"
"function upt(t){ var d=Math.floor(t/86400),h=Math.floor(t%86400/3600),m=Math.floor(t%3600/60),s=t%60;\n"
"  if(d) return d+' d '+h+' h'; if(h) return h+' h '+m+' m'; if(m) return m+' m '+s+' s'; return s+' s'; }\n"
"function setv(id,v){ var e=$(id); if(v===null||v===undefined){e.textContent='--';e.setAttribute('data-na','1');}\n"
"  else {e.textContent=v;e.removeAttribute('data-na');} }\n"
"function pill(d,t,txt,st){ $(d).className='dot'+(st?' '+st:''); $(t).textContent=txt; }\n"
"\n"
"/* -- Allan / proklad ------------------------------------------------------- */\n"
"/* Prekryvajici se (overlapping) sigma_y(tau) z fazi x[k+1] = x[k] + y[k]*tau0:\n"
" *   sigma_y^2(tau) = 1/(2*(N-2m)*tau^2) * SUM (x[i+2m] - 2*x[i+m] + x[i])^2\n"
" * !! Prekryvajici varianta (posun po JEDNOM vzorku) vytezi z tychz dat N-2m\n"
" * clenu misto N/m, takze na delsich tau je odhad radove duveryhodnejsi. */\n"
"/* Nasobky tau0 bodu Allanova grafu: mantisy podle hustoty (3 = 1-2-5,\n"
"   5 = 1-2-3-5-7, 9 = 1..9) x 10^k, jen kde 3m <= N. STEJNA mrizka jako displej\n"
"   (screen_main.c DENS_M), volba BODY/DEK v karte ALLAN. Do 2026-09-27 se m\n"
"   zdvojovalo (1,2,4,8,...) - body webu a displeje lezely na ruznych tau.\n"
"   Bez `den` (testy, klasifikace sumu) = 1-2-5. */\n"
"function mGrid(N,den){\n"
"  var M=(den===5)?[1,2,3,5,7]:((den===9)?[1,2,3,4,5,6,7,8,9]:[1,2,5]),o=[],d=1,i;\n"
"  for(;3*d<=N;d*=10) for(i=0;i<M.length;i++) if(3*M[i]*d<=N) o.push(M[i]*d);\n"
"  return o;\n"
"}\n"
"function adev(y,tau0,den){\n"
"  var N=y.length; if(N<4||!(tau0>0)) return [];\n"
"  var x=[0],i; for(i=0;i<N;i++) x.push(x[i]+y[i]*tau0);\n"
"  var out=[],G=mGrid(N,den),g,m;\n"
"  for(g=0;g<G.length;g++){\n"
"    m=G[g];\n"
"    var s=0,cnt=0,d;\n"
"    for(i=0;i+2*m<x.length;i++){ d=x[i+2*m]-2*x[i+m]+x[i]; s+=d*d; cnt++; }\n"
"    if(cnt>0){ var t=m*tau0; out.push({tau:t,sig:Math.sqrt(s/(2*cnt*t*t)),n:cnt,m:m}); }\n"
"  }\n"
"  return out;\n"
"}\n"
"/* MODIFIKOVANA Allanova odchylka. Proc vubec: MDEV odlisi BILY a BLIKAVY fazovy\n"
"   sum, ktere maji v ADEV STEJNY sklon - z ADEV samotne se tedy nepozna, ktery to je.\n"
"   Druha (a tady dulezitejsi) role: TDEV je definovana z MDEV, ne z ADEV.\n"
"   Prumeruje se pres m vzorku faze, pak druha diference: MDEV^2 =\n"
"   1/(2 m^2 tau^2 (Nx-3m+1)) * sum_j ( sum_{i=j}^{j+m-1} (x[i+2m]-2x[i+m]+x[i]) / m )^2\n"
"   !! Nx = pocet FAZI = y.length+1, takze j jde do N-3m+1 VCETNE (F-0170: smycka\n"
"   koncila o clen driv a x[N] se nepouzilo nikdy - tataz vada jako F-0166 ve\n"
"   firmwaru). Hlida tools/spa/stat_test.js proti SP1065 z fazi.\n"
"   F-0182: vnitrni soucet m clenu se NEPOCITA znovu pro kazde j (to bylo O(N*m)\n"
"   na kazde m, pri N=2000 a ~4 zpravach/s desitky ms na mobilu), ale KLOUZAVYM\n"
"   OKNEM nad d[k] = x[k+2m]-2x[k+m]+x[k] (= cleny ADEV pro tentyz m): pri posunu\n"
"   j o jednu se pricte d[j+m] a odecte d[j]. !! NE prefixovymi soucty FAZE:\n"
"   faze pri driftu roste kvadraticky, jeji soucty kubicky a rozdil dvou velkych\n"
"   souctu rusi cislice - s offsetem 1e-6 to dalo relativni chybu 4e-5, okno nad\n"
"   d[k] (linearni faze v nem uz zmizela) pod 1e-14. Viz\n"
"   docs/audit/sim/2026-09-27_mdev_presnost.js. */\n"
"function mdev(y,tau0,den){\n"
"  var N=y.length; if(N<4||!(tau0>0)) return [];\n"
"  var x=[0],i; for(i=0;i<N;i++) x.push(x[i]+y[i]*tau0);\n"
"  var out=[],d=[],G=mGrid(N,den),g,m;\n"
"  for(g=0;g<G.length;g++){\n"
"    m=G[g];\n"
"    var s=0,cnt=0,j,w=0,K=N-2*m,a;\n"
"    for(i=0;i<=K;i++) d[i]=x[i+2*m]-2*x[i+m]+x[i];\n"
"    for(i=0;i<m;i++) w+=d[i];                 /* okno pro j=0: d[0..m-1] */\n"
"    for(j=0;j+3*m<=N+1;j++){\n"
"      a=w/m; s+=a*a; cnt++;\n"
"      if(j+m<=K) w+=d[j+m]-d[j];              /* okno pro j+1 */\n"
"    }\n"
"    if(cnt>0){ var t=m*tau0; out.push({tau:t,sig:Math.sqrt(s/(2*t*t*cnt)),n:cnt,m:m}); }\n"
"  }\n"
"  return out;\n"
"}\n"
"/* Prevede zvolenou metriku na body {tau,sig}. !!  TDEV se pocita z MDEV, NE z ADEV:\n"
"   `TDEV = tau*MDEV/sqrt(3)`. Z ADEV to plati jen kdyz MDEV ~ ADEV, tedy prave NE\n"
"   u fazoveho sumu - pristroj tuhle chybu uz jednou mel a opravil ji, tak ji sem\n"
"   nezavlecme znovu (CLAUDE.md, metrologicka vrstva).\n"
"   !!  MTIE je ODHAD (~sqrt(3)*tau*ADEV) - presny chce ulozenou fazi (#36). */\n"
"/* == Urceni typu sumu ze sklonu sigma_y(tau) ===============================\n"
"   sigma_y(tau) ~ tau^mu, a mu rika, JAKY sum prevlada:\n"
"     mu=-1    bily NEBO blikavy fazovy sum (PM) - ADEV je NEROZLISI\n"
"     mu=-1/2  bily kmitoctovy (FM)\n"
"     mu= 0    blikavy kmitoctovy (flicker floor - podlaha oscilatoru)\n"
"     mu=+1/2  nahodna prochazka kmitoctu (RW FM)\n"
"     mu=+1    linearni drift kmitoctu\n"
"    Bily a blikavy PM se rozlisi az MDEV: tau^-3/2 vs tau^-1. PRAVE PROTO\n"
"   se MDEV pocita - bez nej se ta informace spocitala a zahodila. */\n"
"function logSlope(P){\n"
"  var sx=0,sy=0,sxx=0,sxy=0,k=0,i,X,Y;\n"
"  for(i=0;i<P.length;i++){\n"
"    if(!(P[i].sig>0)||!(P[i].tau>0)) continue;\n"
"    X=Math.log10(P[i].tau); Y=Math.log10(P[i].sig);\n"
"    sx+=X; sy+=Y; sxx+=X*X; sxy+=X*Y; k++;\n"
"  }\n"
"  if(k<2) return null;\n"
"  var d=k*sxx-sx*sx; if(!(Math.abs(d)>1e-15)) return null;\n"
"  return (k*sxy-sx*sy)/d;\n"
"}\n"
"function noiseName(mu,muM){\n"
"  var T=[[-1,'fazovy sum (PM)'],[-0.5,'bily kmitoctovy (bily FM)'],\n"
"         [0,'blikavy kmitoctovy (flicker floor)'],\n"
"         [0.5,'nahodna prochazka kmitoctu (RW FM)'],[1,'drift kmitoctu']];\n"
"  var b=0,i; for(i=1;i<T.length;i++) if(Math.abs(mu-T[i][0])<Math.abs(mu-T[b][0])) b=i;\n"
"  var nm=T[b][1];\n"
"  /* Jen u mu=-1 ma smysl sahnout po MDEV - jinde ADEV rozhodne sam. */\n"
"  if(b===0&&muM!==null&&muM!==undefined)\n"
"    nm=(muM<-1.25)?'bily fazovy sum (bily PM)':'blikavy fazovy sum (flicker PM)';\n"
"  return nm;\n"
"}\n"
"/* Vrati popis pro kartu ALLAN. Kratka a dlouha tau se posuzuji ZVLAST - u\n"
"   oscilatoru se typ sumu s tau meni a jedno cislo pres celou krivku by to\n"
"   zprumerovalo do nesmyslu. */\n"
"function noiseDesc(A,M){\n"
"  if(!A||A.length<3) return '';\n"
"  var mu=logSlope(A), muM=M?logSlope(M):null;\n"
"  if(mu===null) return '';\n"
"  var h=Math.ceil(A.length/2), lo=A.slice(0,h), hi=A.slice(h-1);\n"
"  var m1=logSlope(lo), m2=logSlope(hi);\n"
"  var s='dominuje '+noiseName(mu,muM)+' (sklon tau^'+(mu>=0?'+':'')+mu.toFixed(2)+')';\n"
"  if(m1!==null&&m2!==null&&Math.abs(m1-m2)>0.35)\n"
"    s+=' | kratka tau: '+noiseName(m1,muM)+' -> dlouha tau: '+noiseName(m2,muM);\n"
"  if(A.length<5) s+=' | !! malo bodu, sklon je jen orientacni';\n"
"  return s;\n"
"}\n"
"/* Podlaha citace = zrcadlo `adev_floor_base` (screen_main.c): kvantizace TDC je\n"
"   bily fazovy sum, sigma_x = tdc/sqrt(12), navazujici okna -> ADEV tdc/(2 tau),\n"
"   MDEV tdc/(2 tau sqrt m) -> TDEV = tau*MDEV/sqrt3 = tdc/(2 sqrt(3m)),\n"
"   MTIE ~ sqrt3*tau*ADEV. Pod carou krivka ukazuje citac, ne oscilator. Plati\n"
"   pro signal ASYNCHRONNI k referenci citace. Overeno simulaci\n"
"   docs/audit/sim/2026-09-26_podlaha_tdc.js. */\n"
"function floorOf(kind,tau,tau0,tdc){\n"
"  var m=Math.max(1,Math.round(tau/tau0)), a;\n"
"  if(kind==='tdev') return tdc/(2*Math.sqrt(3*m));\n"
"  a=tdc/(2*tau);\n"
"  return (kind==='mtie')?Math.sqrt(3)*tau*a:a;\n"
"}\n"
"/* Meze osy Y [log10 min, max]: krivka + podlaha citace (2026-10-18), ale podlaha nejvys 7,5 dekady pod nejvyssi bod,\n"
"   aby u dlouhych tau (podlaha jde k 1e-16) nestahla cely graf. Zrcadlo `allan_metric_yrange` na displeji. */\n"
"function axLim(cs,kind,A,tau0){\n"
"  var lo=Math.min.apply(null,cs), hi=Math.max.apply(null,cs), flo=1e9, j, l, tdc=(LAST&&LAST.tdc_ps)?LAST.tdc_ps*1e-12*Math.sqrt(12):0;\n"
"  for(j=0;tdc>0&&j<A.length;j++){ l=Math.log(floorOf(kind,A[j].tau,tau0,tdc))/Math.LN10; if(l<flo) flo=l; }\n"
"  if(flo<lo) lo=Math.max(flo,hi-7.5);\n"
"  return [lo,hi];\n"
"}\n"
"/* Ad/Md = uz spocitana ADEV/MDEV nad tymiz y (F-0182: drawStab je potrebuje\n"
"   tak jako tak, tak at se nepocitaji dvakrat); bez nich si je spocita sama. */\n"
"function stabPoints(y,tau0,kind,Ad,Md){\n"
"  var i,A,o=[];\n"
"  if(kind==='tdev'){\n"
"    A=Md||mdev(y,tau0);\n"
"    for(i=0;i<A.length;i++) o.push({tau:A[i].tau,sig:A[i].tau*A[i].sig/Math.sqrt(3),n:A[i].n,m:A[i].m});\n"
"  } else if(kind==='mtie'){\n"
"    A=Ad||adev(y,tau0);\n"
"    for(i=0;i<A.length;i++) o.push({tau:A[i].tau,sig:Math.sqrt(3)*A[i].tau*A[i].sig,n:A[i].n,m:A[i].m});\n"
"  } else { o=Ad||adev(y,tau0); }\n"
"  return o;\n"
"}\n"
"function metLabel(k){ return k==='tdev'?'TDEV':(k==='mtie'?'MTIE':'SIGMA_Y'); }\n"
"function metUnit(k){ return (k==='tdev'||k==='mtie')?' s':''; }\n"
"/* !! Vraci i korelaci r a pocet bodu n - bez nich by se proklad SUMU cetl jako\n"
"   zmereny drift (prukaznost rozhoduje `fitSig`, ktera n potrebuje). */\n"
"function fit(y,tau0){\n"
"  var N=y.length; if(N<3||!(tau0>0)) return null;\n"
"  var sx=0,sy=0,sxx=0,sxy=0,syy=0,i,t;\n"
"  for(i=0;i<N;i++){ t=i*tau0; sx+=t; sy+=y[i]; sxx+=t*t; sxy+=t*y[i]; syy+=y[i]*y[i]; }\n"
"  var dn=N*sxx-sx*sx; if(Math.abs(dn)<1e-30) return null;\n"
"  var den=Math.sqrt(dn*(N*syy-sy*sy));\n"
"  var sl=(N*sxy-sx*sy)/dn, ic=(sy-sl*sx)/N, e0=0, e1=0, ep=0, e, my=sy/N, yv=0;\n"
"  /* F-0173: lag-1 autokorelace rezidui (primo, dvema pruchody - body mame v poli) */\n"
"  for(i=0;i<N;i++){ e=y[i]-ic-sl*i*tau0; e0+=e*e; if(i) e1+=e*ep; ep=e; yv+=(y[i]-my)*(y[i]-my); }\n"
"  var rho=(e0>1e-9*yv&&e0>0)?e1/e0:0; if(!(rho<=1)) rho=(rho>1)?1:0; if(rho<-1) rho=-1;\n"
"  return {a:sl, r:den>0?(N*sxy-sx*sy)/den:0, n:N, rho:rho};\n"
"}\n"
"/* Efektivni pocet bodu: n(1-rho)/(1+rho) pro rho>0 (Santer 2000), jinak n. */\n"
"function effN(n,rho){ return (rho>0)?n*(1-rho)/(1+rho):n; }\n"
"/* Prukaznost smernice: dvoustranny t-test korelace na hladine 5 %, TATAZ\n"
"   tabulka i logika jako `mp_fit_significant` (meas_present.c), aby web\n"
"   a displej davaly pro tataz data tentyz verdikt (F-0170, L-0018). Drive\n"
"   pevne |r| >= 0,5 bez ohledu na pocet bodu: pri n=5 proslo i r=0,6 (mez\n"
"   je 0,878), pri stovkach bodu neproslo skutecne r=0,3. NaN -> neprukazne.\n"
"   Nad df=30 konzervativne 2,042 (df=200 by bylo 1,972).\n"
"   !! F-0173: df = floor(n_eff)-2 z autokorelace rezidui (`rho`, viz fit) -\n"
"   s df = n-2 test predpokladal NEZAVISLA rezidua a na pomalu putujicich datech\n"
"   hlasil falesny drift v 63-91 % pripadu (docs/audit/sim/). Zaporna rho se\n"
"   neuplatnuje. Totez dela `mp_fit_significant` (hlida stat_test.js). */\n"
"var T95=[12.706,4.303,3.182,2.776,2.571,2.447,2.365,2.306,2.262,2.228,2.201,2.179,2.160,2.145,2.131,2.120,2.110,2.101,2.093,2.086,2.080,2.074,2.069,2.064,2.060,2.056,2.052,2.048,2.045,2.042];\n"
"function fitSig(r,n,rho){\n"
"  if(!(n>=3)||!(r===r)) return false;\n"
"  var ne=effN(n,rho); if(!(ne>=3)) return false;\n"
"  var df=Math.floor(ne-2), tc=(df<=30)?T95[df-1]:2.042, r2=r*r;\n"
"  if(!(r2<1)) return true;\n"
"  return Math.abs(r)*Math.sqrt(df/(1-r2))>=tc;\n"
"}\n"
"\n"
"/* -- sit ------------------------------------------------------------------- */\n"
"/* Heslo zije v `sessionStorage`, NE v `localStorage` (audit F-0082): v local-\n"
"   Storage prezilo zavreni prohlizece a zustalo tam navzdy v otevrene podobe.\n"
"   sessionStorage plati do zavreni zalozky a F5 prezije, takze pohodli zustava.\n"
"   !! Vzdy v try/catch - v soukromem okne nebo pri zakazanem ulozisti to VYHAZUJE\n"
"   a rozbit kvuli tomu cely dashboard by bylo absurdni (stejne jako u `gpref`).\n"
"   !! Jmeno (`gu`) zustava v localStorage - neni to tajemstvi a predvyplnene pole\n"
"   setri praci pri kazdem prihlaseni. */\n"
"function pwGet(){ try{ return sessionStorage.getItem('gp')||''; }catch(e){ return ''; } }\n"
"function pwSet(v){ try{ sessionStorage.setItem('gp',v); }catch(e){} }\n"
"function auth(){ var u=localStorage.getItem('gu')||'', p=pwGet();\n"
"  if(!u&&!p) return null; return 'Basic '+btoa(u+':'+p); }\n"
"/* F-0316: X-GPSDO = vlastni hlavicka, bez ktere server nic nezapise (cizi stranka ji bez preflightu poslat nemuze). */\n"
"function post(line){\n"
"  var h={'Content-Type':'text/plain','X-GPSDO':'1'}, a=auth(); if(a) h['Authorization']=a;\n"
"  return fetch('/api/scpi',{method:'POST',headers:h,body:line}).then(function(r){return r.text();});\n"
"}\n"
"function say(id,t,cls){ var e=$(id); e.textContent=t; e.className='msg'+(cls?' '+cls:''); }\n"
"function isErr(t){ return t.charAt(0)==='-'&&t.indexOf(',')>0; }\n"
"function logln(cmd,res,err){\n"
"  var d=document.createElement('div'); if(err) d.className='e';\n"
"  var b=document.createElement('b'); b.textContent=cmd+'  ';\n"
"  d.appendChild(b); d.appendChild(document.createTextNode(res));\n"
"  var L=$('log'); L.insertBefore(d,L.firstChild);\n"
"  while(L.childNodes.length>60) L.removeChild(L.lastChild);\n"
"}\n"
"function cmd(line){\n"
"  say('msg',line+' ...','');\n"
"  post(line).then(function(t){ t=t.trim();\n"
"    say('msg',line+'  ->  '+(t||'OK'),isErr(t)?'err':'ok');\n"
"    logln(line,t||'OK',isErr(t)); setTimeout(poll,260);\n"
"  }).catch(function(e){ say('msg','chyba spojeni: '+e,'err'); });\n"
"}\n"
"function scon(line){\n"
"  post(line).then(function(t){ t=t.trim(); logln(line,t||'(bez odpovedi)',isErr(t)); })\n"
"  .catch(function(e){ logln(line,'chyba spojeni: '+e,1); });\n"
"}\n"
"function login(){\n"
"  var u=$('u').value.trim(), p=$('p').value;\n"
"  if(!u){u='admin';$('u').value=u;}\n"
"  if(!p){ say('amsg','Zadej heslo, ktere ukazuje okno PRISTUP na displeji.','err'); return; }\n"
"  localStorage.setItem('gu',u); pwSet(p);\n"
"  say('amsg','overuji...','');\n"
"  post('*IDN?').then(function(){ return fetch('/api/state').then(function(r){return r.json();}); })\n"
"  .then(function(s){ var d=s.auth_debug||{};\n"
"    if(!s.web_ctrl_en) say('amsg','Ovladani je na pristroji ZAKAZANE - povol ho v okne PRISTUP.','err');\n"
"    else if(d.match) say('amsg','Prihlaseno, ovladani povoleno.','ok');\n"
"    else if(!d.header_present) say('amsg','Prohlizec neposlal prihlaseni - vypln jmeno i heslo.','err');\n"
"    else say('amsg','Neplatne jmeno nebo heslo (prislo '+d.decoded_len+' B).','err');\n"
"    render(s);\n"
"  }).catch(function(e){ say('amsg','chyba: '+e,'err'); });\n"
"}\n"
"\n"
"/* -- radky s barem --------------------------------------------------------- */\n"
"function rows(host,items){\n"
"  var h='',i,it;\n"
"  for(i=0;i<items.length;i++){ it=items[i];\n"
"    h+='<div class=row><div class=n>'+it.n+'</div>'\n"
"      +'<div class=bar'+(it.st?' '+it.st:'')+'><i style=width:'+it.pct.toFixed(1)+'%></i>'\n"
"      +(it.mark===undefined?'':'<u style=left:'+it.mark.toFixed(1)+'%></u>')+'</div>'\n"
"      +'<div class=val'+(it.v===null?' data-na=1':'')+'>'+(it.v===null?'--':it.v)+'</div></div>';\n"
"  }\n"
"  $(host).innerHTML=h;\n"
"}\n"
"function pctOf(v,lo,hi){ if(v===null||v===undefined) return 0;\n"
"  var p=(v-lo)*100/(hi-lo); return p<0?0:(p>100?100:p); }\n"
"function railSt(v,nv){ if(v===null||v===undefined) return '';\n"
"  var d=Math.abs(v-nv)/nv; return d<0.05?'ok':(d<0.15?'warn':'bad'); }\n"
"/* Ladici rozsah EFC OCXO je 0-4 V (Bliley 6891). Do 5 % od kraje = dochazi rozsah:\n"
"   smycka uz nema kam ladit (nebo DAC stoji na 0 V po startu bez ulozeneho kodu). */\n"
"var VC_FS=4000, VC_LO=200, VC_HI=3800;\n"
"function vcSt(v){ if(v===null||v===undefined) return '';\n"
"  return (v<VC_LO||v>VC_HI)?'warn':'ok'; }\n"
"var GST=['OFF','WAIT','FLL','LOCK','HOLD'], gpSel=0;   /* gpSel: 0 TIE, 1 y, 2 kod DAC */\n"
"function drawGp(s){\n"
"  var g=s.gpsdo, el=$('gpInfo'), st=$('gpStrip');\n"
"  if(!g){ el.textContent='GPSDO: firmware bez smycky (stary CM7?)'; st.innerHTML=''; return; }\n"
"  var WHY=['','DAC nenalezen','FPGA bez 1PPS','GPS bez fixu','externi reference','hodiny FPGA','divergence','vypnuto','kvalita GNSS'];\n"
"  var t=g.state+(g.locked?' (ZAMCENO)':'')+(g.why?' - '+(WHY[g.why]||'?'):'');\n"
"  if(g.state==='FLL'||g.state==='LOCK'||g.state==='HOLD')\n"
"    t+=' | y '+(g.y_ppt/1000).toFixed(3)+' ppb | faze '+g.xr_ns+' ns | kod '+g.code\n"
"      +' | K '+(g.kdac_e13/100).toFixed(2)+'e-11 | tau '+g.tau_s+' s | 1PPS '+g.pps_ok+'/'+g.pps_rej+' | saw '+g.saw;\n"
"  el.textContent=t;\n"
"  el.style.color=g.locked?'var(--ok)':(g.state==='HOLD'||g.state==='FLL'?'var(--warn)':'');\n"
"  var a=tail('gs'), n=a.length, i, idx, v, h='';\n"
"  for(i=0;i<100;i++){\n"
"    idx=n?Math.min(n-1,Math.floor((i+1)*n/100)-1):-1; v=(idx>=0)?a[idx]:null;\n"
"    h+='<i class='+((v===null||v===undefined||v<0)?'sn':('s'+v))+'></i>';\n"
"  }\n"
"  st.innerHTML=h;\n"
"}\n"
"function drawVc(s){\n"
"  var d=s.dac, e=$('vcDac'), w=$('vcRng'), v=s.vc_mv;\n"
"  var R=['bez ulozeneho kodu','kod obnoven z flash','kod ponechan (reset STM)',\n"
"         'obnova SELHALA','ulozeny kod mimo rozsah'];\n"
"  if(!d||!d.present) e.textContent='DAC nenalezen | ADC '+((v===null||v===undefined)?'--':Math.round(v/ADC_VC_MV)+' LSB (1 LSB = 0,156 mV)');\n"
"  else e.textContent='DAC '+(d.code===null?'--':d.code+' LSB ('+(d.code*5/65.536).toFixed(1)+' mV; 1 LSB = 0,076 mV)')\n"
"    +' | ADC '+((v===null||v===undefined)?'--':Math.round(v/ADC_VC_MV)+' LSB (1 LSB = 0,156 mV)')\n"
"    +' | '+(d.restore_done?(R[d.restore]||'?'):'obnova ceka');\n"
"  var lim=(v!==null&&v!==undefined)&&(v<VC_LO||v>VC_HI);\n"
"  w.style.display=lim?'inline':'none';\n"
"  if(lim) w.textContent=v<VC_LO?'DOCHAZI LADICI ROZSAH (dolni kraj)':'DOCHAZI LADICI ROZSAH (horni kraj)';\n"
"  /* Smycka GPSDO (#305): stav, odchylka OCXO proti GPS [ppb] a fazova chyba proti 1PPS. */\n"
"  var g=s.gpsdo, gs=$('vcGps');\n"
"  if(!g){ gs.textContent='GPSDO --'; return; }\n"
"  var WHY=['','DAC nenalezen','FPGA bez 1PPS','GPS bez fixu','externi reference','hodiny FPGA','divergence','vypnuto','kvalita GNSS'];\n"
"  var t='GPSDO '+g.state+(g.locked?' (ZAMCENO)':'')+(g.why?' - '+(WHY[g.why]||'?'):'');\n"
"  if(g.state==='FLL'||g.state==='LOCK'||g.state==='HOLD')\n"
"    t+=' | y '+(g.y_ppt/1000).toFixed(3)+' ppb | faze '+g.x_ns+' ns | kod '+g.code+' | 1PPS '+g.pps_ok;\n"
"  gs.textContent=t;\n"
"  gs.style.color=g.locked?'var(--ok)':(g.state==='HOLD'||g.state==='FLL'?'var(--warn)':'');\n"
"}\n"
"\n"
"/* -- render ---------------------------------------------------------------- */\n"
"function render(s){\n"
"  /* !! `lastOk` se nastavuje AZ NA KONCI render() (audit F-0081). Drive stalo\n"
"     tady, takze razitko -data dorazila- platilo jeste pred vykreslenim: kdyz\n"
"     render uprostred vyhodil, hlidac stari (`STALE_AFTER_S`) to nemel jak\n"
"     poznat a stranka hlasila AKTUALNI se zamrzlymi cisly. `LAST` se nastavuje\n"
"     hned - potrebuje ho prekresleni detailu. */\n"
"  LAST=s;\n"
"  setStale(0);            /* prisla data -> headline je zase platny */\n"
"\n"
"  var f=fmtFreqHtml(s.freq_hz), fe=$('freq');\n"
"  if(f===null){ fe.textContent='--'; fe.setAttribute('data-na','1'); }\n"
"  else { fe.innerHTML=f+'<u>Hz</u>'; fe.removeAttribute('data-na'); }\n"
"  /* Zablesk pri NOVEM mereni (ne pri kazdem pollu) -> je videt, ze data tecou. */\n"
"  if(s.seq_meas!==undefined&&s.seq_meas!==lastSeq&&f!==null){\n"
"    fe.setAttribute('data-hit','1');\n"
"    setTimeout(function(){ fe.removeAttribute('data-hit'); },260);\n"
"  }\n"
"\n"
"  /* !! Emulace se MUSI poznat na prvni pohled - jinak by web vydaval data z\n"
"   * fpgasim za mereni (displej, UART i datalog je oznacuji). */\n"
"  if(s.sim){ $('simTag').setAttribute('data-on','1'); $('hero').setAttribute('data-sim','1'); }\n"
"  else { $('simTag').removeAttribute('data-on'); $('hero').removeAttribute('data-sim'); }\n"
"\n"
"  var why='';\n"
"  if(!s.running) why='Mereni je zastavene - stiskni RUN.';\n"
"  else if(!s.spi_ok) why='Neni spojeni s FPGA deskou (SPI link DOWN).';\n"
"  else if(s.signal_lost) why='FPGA nehlasi zadny vstupni signal.';\n"
"  else if(f===null) why='Ceka se na prvni platne mereni...';\n"
"  $('why').textContent=why;\n"
"\n"
"  setv('mPer',fmtPer(s.freq_hz));\n"
"  /* v0.40.4: KANAL B absolutne (primarni slot = kanal vybrany CHAN, viz chAB) */\n"
"  var f16=fmtFreq(chAB(s).b); setv('mF16',f16===null?null:f16+' Hz');\n"
"  $('mGset').textContent=String(+s.set_gate_s).replace('.',',')+' s';\n"
"  setv('mGact',s.gate_ns===null?null:(s.gate_ns/1e6).toFixed(1)+' ms');\n"
"  $('mChan').textContent=s.set_chan?'B':'A';\n"
"  $('mUp').textContent=upt(s.uptime_s);\n"
"\n"
"  pill('dLink','tLink',s.spi_ok?'FPGA OK':'FPGA DOWN',s.spi_ok?'ok':'bad');\n"
"  var fm=s.gps.fix_mode;\n"
"  pill('dGps','tGps',(fm>=3?'GPS 3D':fm===2?'GPS 2D':'GPS --')+' '+s.gps.num_sat,\n"
"       fm>=3?'ok':(fm===2?'warn':'bad'));\n"
"  var rb=(!s.si5356_ok)||((s.si5356_status&0x18)!==0);\n"
"  pill('dRef','tRef',rb?'REF CHYBA':'REF OK',rb?'bad':'ok');\n"
"  pill('dRun','tRun',s.running?'MERI':'STOP',s.running?'ok':'warn');\n"
"\n"
"  /* Do historie grafu jen JEDEN vzorek za sekundu (audit F-0080). Drive se\n"
"   * pridaval bod na kazde vykresleni, jenze vychozi cesta je SSE a server\n"
"   * tlaci udalost pri KAZDEM novem mereni (httpd_min.c: `seq_meas != sse_seq\n"
"   * || >= 1000 ms`), tedy pri brane 0,25 s asi 4x za sekundu. Osa X pritom\n"
"   * pocita body jako sekundy (`xlab`, odecet pod kurzorem), takze rikala az\n"
"   * 4x delsi cas, nez data pokryvala, a okno 1 h (MAXH=3600 bodu) ve\n"
"   * skutecnosti drzelo ctvrthodinu. Timto je 1 bod = 1 s zase pravda.\n"
"   * !! Mereni pro Allan/drift/fazovy sum tim NETRPI - ta jdou do bufferu `M`,\n"
"   * ktery se plni podle `seq_meas` a o tempo pollu se neopira (viz komentar\n"
"   * u `M` vyse). Tady jde vylucne o obrazek v case.\n"
"   * !! Prah 0,95 s, ne 1,0: pri pollu chodi data po ~1000 ms s jitterem a\n"
"   * presna mez by kazdy druhy vzorek zahodila. */\n"
"  var nowS=Date.now()/1000;\n"
"  if(nowS-lastPush>=0.95){\n"
"    lastPush=nowS;\n"
"    push('f',s.freq_hz); push('t0',s.temp_ocxo_c); push('t1',s.temp_board_c);\n"
"    push('t2',s.temp_mcu_c); push('t3',s.temp_fpga_c); push('vc',s.vc_mv);\n"
"    /* GPSDO (#37): TIE jen ve stavu LOCK, y a kod ve stavech, kdy smycka ridi (FLL/LOCK/HOLD) */\n"
"    var gg=s.gpsdo, gact=gg&&(gg.state==='FLL'||gg.state==='LOCK'||gg.state==='HOLD');\n"
"    push('gx',(gg&&gg.state==='LOCK')?gg.xr_ns:null);\n"
"    push('gy',gact?gg.y_ppt/1000:null);\n"
"    push('gc',gact?gg.code:null);\n"
"    push('gs',gg?GST.indexOf(gg.state):null);\n"
"    /* Povel DAC [mV] do grafu Vc (#310): ve stavech, kdy smycka ridi, kod se zlomkem (dither), jinak zapsany cely kod. */\n"
"    var dcode=(gact&&gg.code>0)?gg.code:((s.dac&&s.dac.code!==null&&s.dac.code!==undefined)?s.dac.code:null);\n"
"    push('vd',dcode===null?null:dcode/DAC_K);\n"
"    push('p0',s.v12_mv); push('p1',s.v5_mv); push('p2',s.vref_mv); push('p3',s.vbat_mv);\n"
"    /* GPS kvalita v case (#4): druzice + HDOP do teze historie jako teploty. */\n"
"    /* `num_sat` (druzice POUZITE ve fixu), ne `nsat` (audit F-0079): `s.gps.nsat`\n"
"       v JSON neexistuje - `nsat` lezi o uroven vys a znamena druzice V DOHLEDU.\n"
"       Ukladalo se proto same `null` a karta KVALITA GPS se NIKDY nevykreslila.\n"
"       Vedome `num_sat`: karta ji porovnava s HDOP, a HDOP se pocita prave\n"
"       z druzic pouzitych ve fixu. Tutez velicinu uklada datalog (`sats`), takze\n"
"       web a okno KVALITA GPS na pristroji mluvi o temze. */\n"
"    push('ns',(s.gps&&s.gps.num_sat!==undefined)?s.gps.num_sat:null);\n"
"    push('hd',(s.gps&&s.gps.hdop!==null&&s.gps.hdop!==undefined)?s.gps.hdop:null);\n"
"  }\n"
"\n"
"  if(s.set_gate_idx!==lastGate){ mClear(); mWhy=''; lastGate=s.set_gate_idx;\n"
"    freezeDrop('zmenila se brana'); }\n"
"  /* `lastSeq` se posouva JEN s platnym merenim - neplatne (ztrata signalu)\n"
"     je tak v rade dira, kterou `ingestM` spocita. */\n"
"  if(s.seq_meas!==undefined&&s.freq_hz!==null&&s.freq_hz!==undefined\n"
"     &&ingestM(s.seq_meas,s.freq_hz,Date.now()/1000)){\n"
"    if(nomAuto&&nom===null){ nom=autoNom(s.freq_hz); $('nom').value=String(nom); }\n"
"  }\n"
"  drawAll(); drawStab(); drawStats(); drawHist(); drawUnc();\n"
"  drawDev(); drawSpec(); drawGq(); drawTfom(); drawPn(); drawAlarm(s);\n"
"  drawDual(s); drawLink(s); drawRef(s); drawMath(s); drawRf(s); drawVc(s); drawGp(s);\n"
"  if(zoom) drawZoom();\n"
"\n"
"  rows('gTemp',[\n"
"   /* !! `st` znamena STAV, ne identitu rady (audit F-0083). Drive tu bylo\n"
"      natvrdo `st:'bad'` u OCXO a `st:'warn'` u MCU, takze OCXO melo trvale\n"
"      CERVENY bar i pri uplne normalni teplote - a cervena ma na teto strance\n"
"      jasny vyznam (pilulka, karta STAV, alarmni pruh). Byl to falesny poplach,\n"
"      ktery navic protirecil radku OCXO teplota: OK o kus niz.\n"
"      Nove se bere verdikt prahoveho monitoru z pristroje (`mon.ocxo`, pasmo\n"
"      45-55  C v `g_mon_cfg`); ostatni rady zadny prah nemaji, takze zadny stav\n"
"      nepredstiraji. */\n"
"   {n:'OCXO',pct:pctOf(s.temp_ocxo_c,20,80),v:fx(s.temp_ocxo_c)+' C',\n"
"    st:(s.mon&&s.mon.ocxo)?'bad':'ok'},\n"
"   {n:'DESKA',pct:pctOf(s.temp_board_c,20,80),v:fx(s.temp_board_c)+' C'},\n"
"   {n:'MCU',pct:pctOf(s.temp_mcu_c,20,80),v:fx(s.temp_mcu_c)+' C'},\n"
"   {n:'FPGA',pct:pctOf(s.temp_fpga_c,20,80),v:s.temp_fpga_c===null?null:fx(s.temp_fpga_c)+' C'}]);\n"
"\n"
"  rows('gPwr',[\n"
"   {n:'3V3',pct:pctOf(s.v12_mv,0,4000),mark:pctOf(3300,0,4000),\n"
"    v:s.v12_mv===null?null:(s.v12_mv/1000).toFixed(3)+' V',st:railSt(s.v12_mv,3300)},\n"
"   {n:'5 V',pct:pctOf(s.v5_mv,0,6000),mark:pctOf(5000,0,6000),\n"
"    v:s.v5_mv===null?null:(s.v5_mv/1000).toFixed(3)+' V',st:railSt(s.v5_mv,5000)},\n"
"   {n:'VREF',pct:pctOf(s.vref_mv,0,3300),mark:pctOf(2500,0,3300),\n"
"    v:s.vref_mv===null?null:(s.vref_mv/1000).toFixed(3)+' V',st:railSt(s.vref_mv,2500)},\n"
"   {n:'VBAT',pct:pctOf(s.vbat_mv,0,3600),mark:pctOf(3000,0,3600),\n"
"    v:s.vbat_mv===null?null:(s.vbat_mv<1500?'chybi':(s.vbat_mv/1000).toFixed(3)+' V'),\n"
"    st:(s.vbat_mv!==null&&s.vbat_mv<2700)?'warn':'ok'},\n"
"   {n:'OCXO Vc',pct:pctOf(s.vc_mv,0,VC_FS),v:s.vc_mv===null?null:(s.vc_mv/1000).toFixed(3)+' V',\n"
"    st:vcSt(s.vc_mv)}]);\n"
"\n"
"  var ns=s.gps.num_sat, deg=Math.min(ns,12)*30;\n"
"  var col=fm>=3?'var(--ok)':(fm===2?'var(--warn)':'var(--bad)');\n"
"  $('dnut').style.background='conic-gradient('+col+' 0deg '+deg+'deg,var(--track) '+deg+'deg 360deg)';\n"
"  $('dnN').textContent=ns;\n"
"  $('gFix').textContent=fm>=3?'3D':(fm===2?'2D':'bez fixu');\n"
"  $('gTime').textContent=s.gps.time;\n"
"  var gp=s.gps;\n"
"  $('gPos').textContent=(gp.lat===null||gp.lat===undefined)?'--':(gp.lat+', '+gp.lon);\n"
"  $('gAlt').textContent=(gp.alt_m===null||gp.alt_m===undefined)?'--':(gp.alt_m+' m');\n"
"  $('gHdop').textContent=(gp.hdop===null||gp.hdop===undefined)?'--':('HDOP '+gp.hdop);\n"
"  $('gRef').textContent=rb?'CHYBA':'OK';\n"
"  var dbm=(s.rf_dbm===undefined||s.rf_dbm===null)?null:s.rf_dbm;\n"
"  var rtx=dbm===null?(s.rf_mv===null?'--':s.rf_mv+' mV'):dbm.toFixed(1)+' dBm';\n"
"  $('gRf').textContent=rtx; $('vRf').textContent=rtx;\n"
"  $('bRf').firstChild.style.width=(dbm===null?pctOf(s.rf_mv,0,2000):pctOf(dbm,-80,10)).toFixed(1)+'%';\n"
"\n"
"  segset('segRun','data-r',s.running?1:0);\n"
"  segset('segGate','data-g',s.set_gate_idx);\n"
"  segset('segChan','data-c',s.set_chan);\n"
"  segset('segDual','data-k',s.dual?1:0);\n"
"  var dis=!s.web_ctrl_en, bs=document.querySelectorAll('#segRun button,#segGate button,#segChan button,#segDual button');\n"
"  for(var i=0;i<bs.length;i++) bs[i].disabled=dis;\n"
"  $('lock').textContent=dis?'Ovladani je na pristroji ZAKAZANE. Povol ho v Nastaveni > SIT > PRISTUP.':'';\n"
"\n"
"  /* v12 (#1): stav ovladani MATH/LIMITY/CAS + zamek dle web_ctrl_en. */\n"
"  webCtl=s.web_ctrl_en?1:0;\n"
"  if(s.math){ mathEn=s.math.en?1:0; nullEn=s.math.null_en?1:0; limEn=s.math.limit_en?1:0; }\n"
"  $('bMath').textContent='MATH '+(mathEn?'ZAP':'VYP');\n"
"  $('bLim').textContent='LIMITY '+(limEn?'ZAP':'VYP');\n"
"  var cb=document.querySelectorAll('#bMath,#bNull,#bNullOff,#bLim,#bRtc,#mM,#mB,#mLo,#mHi,#rD,#rT');\n"
"  for(var k=0;k<cb.length;k++) cb[k].disabled=dis;\n"
"  $('vVerdict').textContent=(nullEn?'NULL ':'')+(mathEn?'MATH ':'')+(limEn?'LIMITY':'')||'vypnuto';\n"
"  renderStg(s);\n"
"\n"
"  $('ft').textContent='IPC v'+s.cm4.ipc_version+'  |  server na jadru CM4 (lwIP)  |  '\n"
"    +(streaming?'push (SSE)':'poll 1 Hz')+'  |  historie '+H.f.length+' vzorku  |  mereni '+M.f.length\n"
"    +(renderErr?('  |  chyb vykresleni '+renderErr):'');\n"
"  lastOk=Date.now();   /* az tady: dukaz, ze render DOBEHL (F-0081) */\n"
"}\n"
"\n"
"/* v12 (#4): karta STAV / DIAGNOSTIKA - alarmy, prahy, selftest, sys level. */\n"
"function renderStg(s){\n"
"  var sl=s.sys_level, slc=sl>=2?'cbad':(sl>=1?'cwarn':'cok'), slt=sl>=2?'CHYBA':(sl>=1?'DEGRADACE':'OK');\n"
"  var st=s.selftest, stc=st===2?'cbad':(st===1?'cok':'cwarn'), stt=st===2?'FAIL':(st===1?'PASS':'---');\n"
"  var a=s.alarms||{f:0}, m=s.mon||{};\n"
"  var h='';\n"
"  h+='<b>SYSTEM</b><span><span class='+slc+'>'+slt+'</span></span>';\n"
"  h+='<b>SELFTEST</b><span><span class='+stc+'>'+stt+'</span></span>';\n"
"  h+='<b>VBAT prah</b><span><span class='+(m.vbat?'cbad':'cok')+'>'+(m.vbat?'MIMO':'OK')+'</span></span>';\n"
"  h+='<b>OCXO teplota</b><span><span class='+(m.ocxo?'cbad':'cok')+'>'+(m.ocxo?'MIMO':'OK')+'</span></span>';\n"
"  h+='<b>alarmy FPGA / GPS / limit</b><span>'+a.fpga+' / '+a.gps+' / '+a.lim+'</span>';\n"
"  h+='<b>alarmy VBAT / OCXO / ADEV</b><span>'+a.vbat+' / '+a.ocxo+' / '+a.adev+'</span>';\n"
"  var ri=resetInfo(s.reset_rsr);\n"
"  if(ri) h+='<b>posledni reset</b><span><span class='+(ri.bad?'cbad':'cok')+'>'\n"
"    +ri.t+'</span></span>';\n"
"  $('stg').innerHTML=h;\n"
"}\n"
"\n"
"/* Graf Vc: KAZDA osa SVE meritko (s.spans, viz spec) - vlevo KOD DAC podle krivky povelu (1 LSB = 0,0763 mV,\n"
"   mala zmena je videt), vpravo napeti [V] podle namereneho Vc. Kazda krivka se kresli ve svem rozsahu, takze\n"
"   ofset ADC proti povelu (~17 mV) uz jednu z nich nezplosti. Skryta krivka = jeji osa zmizi. Mrizka patri\n"
"   leve ose, bez povelu prave. */\n"
"var DAC_K=65536/5000, ADC_VC_MV=0.15625;   /* ADC_VC_MV = 2,048 V/32768 x 2,5 (delic AIN0); presne dle gain_vc v kalibraci */\n"
"function vcSpan(s,j){ return (s.spans&&s.spans[j])?s.spans[j]:s.span; }\n"
"function vcAxes(s){\n"
"  var sv=s.spans?s.spans[0]:null, sd=s.spans?s.spans[1]:null;\n"
"  $('ylVc').innerHTML=''; $('yrVc').innerHTML=''; $('gyVc').innerHTML='';\n"
"  if(sd){ var lo=sd[0], rng=(sd[1]>sd[0])?(sd[1]-sd[0]):1;\n"
"    var ax=niceAxis(sd[0]*DAC_K,sd[1]*DAC_K,4);\n"
"    ax.map=function(v){ return 100-(v/DAC_K-lo)*100/rng; };\n"
"    axY('gyVc','ylVc',ax,function(v){ return String(Math.round(v)); },'DAC kod'); }\n"
"  if(sv){ var lv=sv[0], rv=(sv[1]>sv[0])?(sv[1]-sv[0]):1;\n"
"    var ay=niceAxis(sv[0]/1000,sv[1]/1000,4);\n"
"    ay.map=function(v){ return 100-(v*1000-lv)*100/rv; };\n"
"    axY(sd?null:'gyVc','yrVc',ay,function(v){ return v.toFixed(ay.step<0.001?4:(ay.step<0.01?3:2)); },'V'); }\n"
"}\n"
"function drawAll(){\n"
"  legSync();\n"
"  var j,k, KS=['freq','temp','vc','pwr','gp'];\n"
"  var IDS={freq:['lFreq'],temp:['lT0','lT1','lT2','lT3'],vc:['lVc','lVcD'],pwr:['lP0','lP1','lP2','lP3'],gp:['lGp']};\n"
"  var FILL={freq:'aFreq',vc:'aVc'};\n"
"  var NOD={freq:'nFreq',temp:'nTemp',vc:'nVc',pwr:'nPwr',gp:'nGp'};\n"
"  var YT={freq:['ylFreq','gyFreq'],temp:['ylTemp','gyTemp'],\n"
"          vc:['ylVc','gyVc'],pwr:['ylPwr','gyPwr'],gp:['ylGp','gyGp']};\n"
"  var ST={freq:'stFreq',temp:'stTemp',vc:'stVc',pwr:'stPwr',gp:'stGp'};\n"
"  for(k=0;k<KS.length;k++){\n"
"    var key=KS[k], s=spec(key), ids=IDS[key], any=0;\n"
"    HOV[key]=s;   /* posledni popis grafu -> odecet pod kurzorem (hovMove) */\n"
"    xlab(key,s);  /* casova osa pod grafem */\n"
"    /* Pasmo min-max (jen graf kmitoctu v rezimu datalogu). */\n"
"    if(key==='freq') $('envFreq').setAttribute('points',\n"
"      (s.env&&s.span)?envPoints(s.env,s.span[0],s.span[1]):'');\n"
"    if(s.span){\n"
"      for(j=0;j<ids.length;j++)\n"
"      { var sj=(key==='vc')?vcSpan(s,j):s.span;   /* graf Vc: kazda krivka ve svem meritku */\n"
"        if(poly(ids[j],s.series[j].hid?[]:s.series[j].a,sj[0],sj[1],j===0?FILL[key]:null)||(s.series[j].hid&&clean(s.series[j].a).length>1)) any=1; }\n"
"    } else for(j=0;j<ids.length;j++) poly(ids[j],[],0,1,j===0?FILL[key]:null);\n"
"    $(NOD[key]).style.display=any?'none':'flex';\n"
"    /* Koncovy bod = aktualni hodnota prvni rady (barva rady). */\n"
"    var s0p=(key==='vc')?vcSpan(s,0):s.span;\n"
"    var dot=$('e'+key), p=(any&&!s.series[0].hid)?lastXY(s.series[0].a,s0p[0],s0p[1]):null;\n"
"    if(dot){\n"
"      if(p){ dot.style.display='block'; dot.style.left=p[0]+'%'; dot.style.top=p[1]+'%';\n"
"             dot.style.background='var(--c'+s.series[0].c+')'; }\n"
"      else dot.style.display='none';\n"
"    }\n"
"    if(any){\n"
"      /* !! `s.fmt` se na osu ZAMERNE NEPOUZIVA: ma pevny pocet desetin a\n"
"         jednotku u kazde hodnoty, takze popisek narostl az na 11 znaku a do\n"
"         leveho sloupce (45 px) se neveslo ani 8. Osa si cislo zformatuje\n"
"         podle sveho kroku; `s.fmt` zustava pro odecet pod kurzorem. */\n"
"      if(key==='vc') vcAxes(s); else ylab(YT[key][0],YT[key][1],s.span[0],s.span[1],null,s.unit);\n"
"      var st=stats(s.series[0].a);\n"
"      /* Aktualni hodnota = UROVEN, `pp` = ROZPTYL -> kazde svou jednotkou. */\n"
"      $(ST[key]).textContent=st?(fLvl(s,st.last,s.series[0])\n"
"                                 +'  pp '+fSpr(s,st.max-st.min)):'--';\n"
"    } else { $(ST[key]).textContent='--';\n"
"      /* Bez dat vyprazdni i osu - jinak by mrizka a popisky zustaly viset\n"
"         u prazdneho grafu a tvrdily rozsah, ktery uz neplati. */\n"
"      $(YT[key][0]).innerHTML=''; $(YT[key][1]).innerHTML='';\n"
"      if(key==='vc') $('yrVc').innerHTML=''; }\n"
"  }\n"
"}\n"
"\n"
"/* -- stabilita ------------------------------------------------------------- */\n"
"function autoNom(f){\n"
"  if(f>=1e6) return Math.round(f/1e6)*1e6;\n"
"  if(f>=1e3) return Math.round(f/1e3)*1e3;\n"
"  return f;\n"
"}\n"
"/* v20: statistika stability Z FIRMWARU (/api/stab) - TYTEZ body jako graf\n"
"   na displeji (pristroj je autorita: ma vyrazena okna TDC artefaktu i chybne\n"
"   napocitana okna, ktera web v rade mereni nevidi). Vlastni vypocet z rady\n"
"   mereni zustava jen jako ZALOHA, kdyz firmware data nedava (SIM, stary CM7).\n"
"   Bod = [tau, adev, mdev, hdev, pocet clenu, mantisa 1..9]. */\n"
"var FWS=null;\n"
"function pollStab(){ fetch('/api/stab').then(function(r){ return r.ok?r.json():null; })\n"
"  .then(function(d){ FWS=d; }).catch(function(){ FWS=null; }); }\n"
"function fwPts(col,den){\n"
"  if(!FWS||!FWS.real||!FWS.p||!FWS.p.length) return null;\n"
"  var K=(den===5)?[1,2,3,5,7]:((den===9)?[1,2,3,4,5,6,7,8,9]:[1,2,5]), o=[], i, q;\n"
"  for(i=0;i<FWS.p.length;i++){ q=FWS.p[i];\n"
"    if(K.indexOf(q[5])<0||!(q[col]>0)) continue;\n"
"    o.push({tau:q[0],sig:q[col],n:q[4],m:q[5]}); }\n"
"  /* Mene nez 3 body z pristroje = nelze kreslit krivku (po zapnuti pyramida ceka na ustaleni reference ~15 min a ukazuje jen tau 1 s):\n"
"     radeji vlastni vypocet webu z rady mereni, nez prazdny graf a prazdny detail. */\n"
"  return o.length>=3?o:null;\n"
"}\n"
"function drawStab(){\n"
"  var n=M.f.length,i,j;\n"
"  var fA=fwPts(1,aDen), fM=fwPts(2,aDen);\n"
"  if(n<4&&!fA){\n"
"    lastAdev=null; stabA=null;\n"
"    $('nAdev').style.display='flex'; $('stAdev').textContent='--';\n"
"    $('tAdev').innerHTML=''; setv('aHead',null);\n"
"    /* F-0190: rada, ktera se porad zacina znovu (poll), rekne PROC. */\n"
"    $('aWarn').textContent=(mWhy?mWhy+' | ':'')+(n?('zatim '+n+' mereni - Allan potrebuje aspon 4'):'');\n"
"    $('lFit').setAttribute('points',''); $('lAdevF').setAttribute('points','');\n"
"    setv('dHead',null); $('tDrift').innerHTML=''; $('stDrift').textContent='--'; $('dWarn').textContent='';\n"
"    return;\n"
"  }\n"
"  /* tau0 = SKUTECNY prumerny rozestup mereni (ne nastavena brana): tempo urcuje\n"
"   * FPGA a pri nizkych kmitoctech se reciproke okno legitimne protahne. */\n"
"  var ctau0=(n>=4)?mTau0(n):0, tau0=fA?FWS.tau0:ctau0;   /* ctau0 = rada webu, tau0 = Allan */\n"
"  var mean=0; for(i=0;i<n;i++) mean+=M.f[i]; mean/=n;\n"
"  var y=[]; for(i=0;i<n;i++) y.push((M.f[i]-mean)/mean);\n"
"\n"
"  /* ADEV se pocita VZDY (potrebuje ho rozpocet nejistoty pres `sigmaAtTau`),\n"
"     krivka se pak kresli podle zvolene metriky. */\n"
"  lastAdev=fA||adev(y,ctau0,aDen);\n"
"  var Md=fA?(fM||[]):mdev(y,ctau0,aDen);     /* jednou: TDEV z ni (+ klasifikace pri 1-2-5) */\n"
"  var A=stabPoints(y,tau0,metric,lastAdev,Md);\n"
"  stabA=A.length?A:null; stabMetric=metric; stabTau0=tau0;\n"
"  if(A.length){\n"
"    var lt=[],ls=[];\n"
"    for(j=0;j<A.length;j++){ lt.push(Math.log(A[j].tau)/Math.LN10);\n"
"      ls.push(A[j].sig>0?Math.log(A[j].sig)/Math.LN10:null); }\n"
"    var cs=clean(ls);\n"
"    if(cs.length>1){\n"
"      /* Obe osy jsou LOGARITMICKE -> dilky na dekadach (10^-11, 10^-10, ...),\n"
"         ne na syrovem min/max. Rozsah se rozsiri na cele dekady, takze krivka\n"
"         sedi na mrizce, kterou lze skutecne odecist. */\n"
"      var lh=axLim(cs,metric,A,tau0), ay=niceAxisLog(lh[0],lh[1]);\n"
"      var ax=niceAxisLog(lt[0],lt[lt.length-1]);\n"
"      var slo=ay.lo, shi=ay.hi, tlo=ax.lo, thi=ax.hi, p='';\n"
"      for(j=0;j<A.length;j++){\n"
"        if(ls[j]===null) continue;\n"
"        var xx=(thi>tlo)?((lt[j]-tlo)*100/(thi-tlo)):0;\n"
"        var yy=100-(ls[j]-slo)*100/(shi-slo);\n"
"        if(yy<0)yy=0; if(yy>100)yy=100;\n"
"        p+=xx.toFixed(2)+','+yy.toFixed(2)+' ';\n"
"      }\n"
"      $('lAdev').setAttribute('points',p);\n"
"      var tdc=(LAST&&LAST.tdc_ps)?LAST.tdc_ps*1e-12*Math.sqrt(12):0, pf='', fExit=0;\n"
"      for(j=0;tdc>0&&j<A.length;j++){\n"
"        var fv=floorOf(metric,A[j].tau,tau0,tdc);\n"
"        var fy=100-(Math.log(fv)/Math.LN10-slo)*100/(shi-slo);\n"
"        if(fy>100){ fExit=A[j].tau; break; }   /* pod osou - podlaha s tau uz jen klesa; osu ridi jen krivka */\n"
"        if(fy<0) continue;         /* nad osou (koherentni signal) - nekreslit na hrane */\n"
"        pf+=((thi>tlo)?((lt[j]-tlo)*100/(thi-tlo)):0).toFixed(2)+','+fy.toFixed(2)+' ';\n"
"      }\n"
"      $('lAdevF').setAttribute('points',pf);\n"
"      axY('gyAd','ylAd',ay,sci);\n"
"      axX('gxAd','xlAd',ax,function(v){ return dur(v); },'tau');\n"
"      $('nAdev').style.display='none';\n"
"    }\n"
"    setv('aHead',sci(A[0].sig)+metUnit(metric));\n"
"    $('aHeadL').textContent=metLabel(metric)+' @ '+A[0].tau.toFixed(A[0].tau<1?2:0)+' s';\n"
"    $('stAdev').textContent=(fA?'PRISTROJ ':'WEB ')+'tau0 '+tau0.toFixed(2)+' s  n='+(fA?FWS.n:n);\n"
"    var h='';\n"
"    /* Tabulka = body mrizky 1-2-5 i pri hustsim grafu (jinak by pri 9/dek\n"
"       ukazala jen tau0..6 tau0). */\n"
"    /* #309: driv prvnich 6 bodu (tau 1..50 s): ty maji ring plny (n <= 60) a s casem se nemeni, kdezto nova data pribyvaji\n"
"       u DLOUHYCH tau - karta proto vypadala zamrzle a jen detail je ukazal. Ted 6 radku rovnomerne pres cely rozsah vcetne nejdelsiho tau. */\n"
"    var G=[], R=[], mm;\n"
"    for(j=0;j<A.length;j++){\n"
"      mm=A[j].m||1; while(mm>=10&&mm%10===0) mm/=10;\n"
"      if(mm===1||mm===2||mm===5) G.push(j);\n"
"    }\n"
"    if(G.length<=6) R=G; else for(i=0;i<6;i++) R.push(G[Math.round(i*(G.length-1)/5)]);\n"
"    for(i=0;i<R.length;i++){ j=R[i];\n"
"      h+='<b>tau '+A[j].tau.toFixed(A[j].tau<1?2:0)+' s</b><span>'+sci(A[j].sig)\n"
"        +'</span><i>'+A[j].n+' paru</i>';\n"
"    }\n"
"    $('tAdev').innerHTML=h;\n"
"    var last=A[A.length-1];\n"
"    var aw=[];\n"
"    if(last.n<10) aw.push('nejdelsi tau ma jen '+last.n+' paru - jen orientacni, nech to bezet dele');\n"
"    if(pf) aw.push('carka-tecka: podlaha citace (TDC), pod ni meri citac, ne oscilator'+(fExit?' - od tau '+dur(fExit)+' lezi pod osou':''));\n"
"    if(fA) aw.push('statistika z pristroje (tytez body jako displej)');\n"
"    if(fA&&FWS.rn!==undefined) aw.push('Hampel (izolovane odlehle vzorky, 7 MAD): vyrazeno '+FWS.ro+' z '+FWS.rn+(((FWS.rm||0)&4)?'':' - FILTR VYP')+' | pohled: '+['od resetu','okno ~600','RAW bez filtru'][(FWS.rm||0)&3]);\n"
"    if(fA) aw.push('n = clenu od resetu Allanu (overlapping, cleny jsou korelovane - nejistota klesa pomaleji nez 1/sqrt(n))');\n"
"    else {\n"
"      aw.push('!! vlastni vypocet webu - '+((FWS&&FWS.real&&FWS.p&&FWS.p.length)\n"
"        ?('pristroj zatim ma jen '+FWS.p.length+' bod(y) Allanu: po zapnuti se reference ustaluje (OCXO ~15 min) a pyramida se nepocita')\n"
"        :'pristroj statistiku nedava'));\n"
"      if(mMiss>0) aw.push('v rade chybi '+mMiss+' mereni (do 1 % - zkresleni pod nejistotou)');\n"
"    }\n"
"    $('aWarn').textContent=aw.join(' | ');\n"
"    /* Typ sumu se urcuje VZDY z ADEV (+MDEV na rozliseni PM), ne ze zobrazene\n"
"       metriky - sklony TDEV/MTIE jsou posunute o tau a klasifikace by lhala. */\n"
"    /* Typ sumu VZDY z mrizky 1-2-5 - je to vlastnost dat, ne zvolene hustoty\n"
"       (stejne jako displej `noise_desc`). */\n"
"    $('nzAd').textContent=(aDen===3)?noiseDesc(lastAdev,Md)\n"
"      :(fA?noiseDesc(fwPts(1,3),fwPts(2,3)):noiseDesc(adev(y,ctau0,3),mdev(y,ctau0,3)));\n"
"  } else $('nzAd').textContent='';\n"
"\n"
"  var F=(n>=4)?fit(y,ctau0):null;\n"
"  if(!F&&n<4){ setv('dHead',null); $('tDrift').innerHTML=''; $('stDrift').textContent='--';\n"
"    $('dWarn').textContent=''; $('lFit').setAttribute('points',''); }\n"
"  if(F){\n"
"    var perDay=F.a*86400, ok=fitSig(F.r,F.n,F.rho);\n"
"    setv('dHead',(perDay>=0?'+':'')+sci(perDay));\n"
"    $('stDrift').textContent='r = '+F.r.toFixed(3);\n"
"    $('dWarn').textContent=ok?'':'proklad je NEPRUKAZNY (t-test 5 %, n='+F.n\n"
"      +', efektivne '+Math.floor(effN(F.n,F.rho))+') - zatim to vypada jako sum, ne drift';\n"
"    var fa=tail('f'), fc=clean(fa);\n"
"    if(ok&&fc.length>1&&!DL){\n"
"      var fmn=0; for(i=0;i<fc.length;i++) fmn+=fc[i]; fmn/=fc.length;\n"
"      var dv=[]; for(i=0;i<fa.length;i++) dv.push((fa[i]===null||fa[i]===undefined)?null:fa[i]-fmn);\n"
"      var sp=span([dv]);\n"
"      if(sp){\n"
"        var L=fa.length, q='';\n"
"        for(i=0;i<L;i++){\n"
"          var v=F.a*(i*ctau0)*mean, yy2=100-(v-sp[0])*100/(sp[1]-sp[0]);\n"
"          if(yy2<-50||yy2>150){ q=''; break; }\n"
"          if(yy2<0)yy2=0; if(yy2>100)yy2=100;\n"
"          q+=(L<2?0:i*100/(L-1)).toFixed(2)+','+yy2.toFixed(2)+' ';\n"
"        }\n"
"        $('lFit').setAttribute('points',q);\n"
"      }\n"
"    } else $('lFit').setAttribute('points','');\n"
"\n"
"    var off=(nom&&nom>0)?(mean-nom)/nom:null;\n"
"    var hh='<b>PRUMER</b><span>'+fmtFreq(mean)+' Hz</span><i>'+n+' mereni</i>';\n"
"    hh+='<b>OFFSET</b><span>'+(off===null?'--':((off>=0?'+':'')+sci(off)))+'</span><i>'\n"
"      +(off===null?'zadej nominal':((off*1e9).toFixed(1)+' ppb'))+'</i>';\n"
"    hh+='<b>DRIFT</b><span>'+(perDay>=0?'+':'')+sci(perDay)+'</span><i>za den</i>';\n"
"    hh+='<b>ROZSAH</b><span>'+(Math.max.apply(null,M.f)-Math.min.apply(null,M.f)).toFixed(5)\n"
"      +' Hz</span><i>pp</i>';\n"
"    hh+='<b>OKNO</b><span>'+upt(Math.round(M.t[n-1]-M.t[0]))+'</span><i>tau0 '+ctau0.toFixed(2)+' s</i>';\n"
"    $('tDrift').innerHTML=hh;\n"
"  }\n"
"}\n"
"\n"
"/* Casova osa pod grafem. Delku okna bere ze STEJNEHO `spec()`, ze ktereho se\n"
"   kresli krivka - jinak by popisek tvrdil neco jineho, nez je videt.\n"
"   V rezimu datalogu je to zvolene okno (`dlWin`), pri zivem pollu pocet vzorku\n"
"   (rozestup ~1 s). Prava strana je vzdy `ted`. */\n"
"var XL={freq:'xlFreq',temp:'xlTemp',vc:'xlVc',pwr:'xlPwr',gp:'xlGp'};\n"
"/* Pet popisku na ctvrtinach okna. Svisla mrizka (`.gv`) je na 25/50/75 %, takze\n"
"   popisky sedi PRAVE NA NI - driv byly jen dva na krajich a ze tri car uvnitr\n"
"   se nedalo nic odecist. `space-between` je rozsadi na 0/25/50/75/100 %. */\n"
"function xlab(key,s){\n"
"  var id=XL[key]; if(!id) return;\n"
"  var el=$(id), n=0,j,h='';\n"
"  for(j=0;j<s.series.length;j++) if(s.series[j].a&&s.series[j].a.length>n) n=s.series[j].a.length;\n"
"  el.className='xl';\n"
"  if(n<2){ el.innerHTML=''; return; }\n"
"  var tot=DL?dlWin:(n-1);\n"
"  for(j=4;j>=0;j--) h+='<b>'+(j?('-'+dur(tot*j/4)):'ted')+'</b>';\n"
"  el.innerHTML=h;\n"
"}\n"
"\n"
"/* -- Odecet hodnot pod kurzorem (krizek + bublina) ------------------------- */\n"
"/* Grafy dosud nesly precist: bylo videt, ZE nekde je spicka, ale ne JAKA a KDY.\n"
"   Odecet cte `HOV[kind]` = tentyz `spec()`, ze ktereho se graf kreslil, takze\n"
"   se nemuze rozejit s krivkou (jeden zdroj pravdy - stejne pravidlo jako zoom).\n"
"   Elementy se vyrabi `createElement`, ne innerHTML -> zadne uvozovky v atributech. */\n"
"var HOV={}, HOVK={freq:1,temp:1,vc:1,pwr:1,gp:1};\n"
"function hovInit(){\n"
"  var ws=document.getElementsByClassName('cw'),i,w,k;\n"
"  for(i=0;i<ws.length;i++){\n"
"    w=ws[i]; k=w.getAttribute('data-z');\n"
"    if(!k||!HOVK[k]) continue;\n"
"    var pa=w.getElementsByClassName('pa')[0]||w;\n"
"    w.hpa=pa;\n"
"    var cx=document.createElement('div'); cx.className='cx'; pa.appendChild(cx);\n"
"    var tp=document.createElement('div'); tp.className='tip'; pa.appendChild(tp);\n"
"    w.hcx=cx; w.htip=tp; w.hkind=k;\n"
"    w.addEventListener('mousemove',hovMove);\n"
"    w.addEventListener('mouseleave',hovOut);\n"
"    /* Dotyk (#134): `mousemove` na telefonu neprijde, takze by odecet nesel\n"
"       vubec. `touchmove` ma souradnice v `touches[0]`, proto se prebali na tvar,\n"
"       ktery `hovMove` uz umi (`clientX`). `passive` = neblokovat scroll. */\n"
"    w.addEventListener('touchstart',hovTouch,{passive:true});\n"
"    w.addEventListener('touchmove', hovTouch,{passive:true});\n"
"    w.addEventListener('touchend',  hovOut);\n"
"  }\n"
"}\n"
"function hovTouch(e){\n"
"  if(!e.touches||!e.touches.length) return;\n"
"  hovMove({currentTarget:e.currentTarget, clientX:e.touches[0].clientX});\n"
"}\n"
"function hovOut(e){\n"
"  var w=e.currentTarget;\n"
"  if(w.hcx) w.hcx.style.display='none';\n"
"  if(w.htip) w.htip.style.display='none';\n"
"}\n"
"function hovMove(e){\n"
"  var w=e.currentTarget, s=HOV[w.hkind];\n"
"  if(!s||!s.series||!s.series.length){ hovOut(e); return; }\n"
"  var n=0,j;\n"
"  for(j=0;j<s.series.length;j++) if(s.series[j].a&&s.series[j].a.length>n) n=s.series[j].a.length;\n"
"  if(n<2){ hovOut(e); return; }\n"
"  /* POZOR: `getBoundingClientRect`, NE `offsetX` - ten je relativni k prvku POD\n"
"     kurzorem (svg / overlay), takze by se pri prejezdu mezi potomky skakalo. */\n"
"  var r=(w.hpa||w).getBoundingClientRect(), bw=r.width||1, x=e.clientX-r.left;\n"
"  if(x<0) x=0; if(x>bw) x=bw;\n"
"  var idx=Math.round(x/bw*(n-1));\n"
"  if(idx<0) idx=0; if(idx>=n) idx=n-1;\n"
"  /* Cas: pri pollu z prohlizece je rozestup ~1 s, takze index od PRAVEHO okraje\n"
"     je stari vzorku. V rezimu datalogu je krok decimovany a nerovnomerny -> tam\n"
"     se poctive ukazuje poradi bodu misto vymysleneho casu. */\n"
"  var head = DL ? ('bod '+(idx+1)+'/'+n)\n"
"                : (idx===n-1 ? 'posledni' : ('-'+(n-1-idx)+' s'));\n"
"  var h='<u>'+head+'</u>', any=0;\n"
"  for(j=0;j<s.series.length;j++){\n"
"    var se=s.series[j], v=(se.a&&idx<se.a.length)?se.a[idx]:null;\n"
"    if(se.hid) continue;\n"
"    if(v===null||v===undefined) continue;\n"
"    any=1;\n"
"    h+='<i class=k'+se.c+'></i>'+se.n+' '+(se.fmt||s.fmt)(v)+'<br>';\n"
"  }\n"
"  if(!any){ hovOut(e); return; }\n"
"  w.hcx.style.left=x+'px'; w.hcx.style.display='block';\n"
"  w.htip.innerHTML=h; w.htip.style.display='block';\n"
"  /* Bublina se u praveho okraje prevesi doleva, at nevyleze z karty. */\n"
"  var tw=w.htip.offsetWidth||120;\n"
"  var lx=(x+tw+14>bw)?(x-tw-8):(x+8);\n"
"  if(lx<2) lx=2;\n"
"  w.htip.style.left=lx+'px';\n"
"}\n"
"\n"
"/* -- Pricina resetu: zrcadlo `main.c` ----------------------------------------\n"
"   Dekoduje syrove `RCC->RSR`. POradi priorit MUSI sedet s `main.c` (RSR muze\n"
"   nest vic priznaku naraz - typicky PIN+POR po zapnuti - a kdyby web volil\n"
"   jiny, hlasil by jinou pricinu nez UART `status`).\n"
"   Bity (STM32H7 RM0399): 21 BOR, 22 PIN, 23 POR, 24 SFT1, 26 IWDG1, 28 WWDG1,\n"
"   30 LPWR1. WATCHDOG a WWDG jsou ZAVAZNE (system zatuhl a zotavil se sam). */\n"
"function resetInfo(rsr){\n"
"  if(rsr===null||rsr===undefined) return null;\n"
"  if(rsr&(1<<26)) return {t:'WATCHDOG',bad:1,n:'system zatuhl a byl auto-resetovan'};\n"
"  if(rsr&(1<<28)) return {t:'WWDG',bad:1,n:'okenni watchdog'};\n"
"  if(rsr&(1<<24)) return {t:'SW reset',bad:0,n:'restart ze softwaru'};\n"
"  if(rsr&(1<<23)) return {t:'power-on',bad:0,n:'normalni zapnuti'};\n"
"  if(rsr&(1<<21)) return {t:'brownout',bad:0,n:'pokles napajeni'};\n"
"  if(rsr&(1<<22)) return {t:'NRST pin',bad:0,n:'tlacitko / sonda'};\n"
"  if(rsr&(1<<30)) return {t:'low-power',bad:0,n:''};\n"
"  return {t:'---',bad:0,n:'RSR bez priznaku'};\n"
"}\n"
"\n"
"/* -- RF vstup + kalibrace AD8307 ---------------------------------------------\n"
"   Log-detektor prevadi vykon na napeti; z nej se pocita dBm vztahem\n"
"      dBm = mV / slope + intercept.\n"
"   !!  Karta ukazuje i SAMOTNE KOEFICIENTY, protoze prave ony rikaji, jestli je\n"
"   odecet duveryhodny: dokud sedi datasheetove typicke hodnoty (25 mV/dB,\n"
"   -84 dBm), je to ODHAD, ne kalibrovane mereni. Skutecna kalibrace se uklada\n"
"   do CALIB store ve W25Q (okno Kalibrace na pristroji). */\n"
"var AD_TYP_SLOPE=25.0, AD_TYP_INTER=-84.0;\n"
"function drawRf(s){\n"
"  function row(n,v,note){ return '<b>'+n+'</b><span>'+v+'</span><i>'+(note||'')+'</i>'; }\n"
"  if(!s){ $('tRf').innerHTML=''; $('stRf').textContent='--';\n"
"          $('rfNote').textContent=''; return; }\n"
"  var c=s.ad8307||{}, sl=c.slope_mv_db, ic=c.intercept_dbm;\n"
"  var mv=(s.rf_mv===null||s.rf_mv===undefined)?null:s.rf_mv;\n"
"  var db=(s.rf_dbm===null||s.rf_dbm===undefined)?null:s.rf_dbm;\n"
"  var h='';\n"
"  h+=row('Urovan RF',(db===null)?'--':(db.toFixed(1)+' dBm'),\n"
"         (mv===null)?'':(mv+' mV z AD8307'));\n"
"  h+=row('Strmost',(sl===undefined)?'--':(sl.toFixed(2)+' mV/dB'),\n"
"         'typ. '+AD_TYP_SLOPE.toFixed(0));\n"
"  h+=row('Intercept',(ic===undefined)?'--':(ic.toFixed(1)+' dBm'),\n"
"         'typ. '+AD_TYP_INTER.toFixed(0));\n"
"  /* Shoda s datasheetem = koeficienty se nikdy nekalibrovaly. */\n"
"  var typ=(sl!==undefined&&ic!==undefined\n"
"           &&Math.abs(sl-AD_TYP_SLOPE)<0.01&&Math.abs(ic-AD_TYP_INTER)<0.05);\n"
"  h+=row('Zdroj koeficientu',typ?'DATASHEET':'KALIBRACE',\n"
"         typ?'nekalibrovano':'z CALIB ve W25Q');\n"
"  $('tRf').innerHTML=h;\n"
"  $('stRf').textContent=(db===null)?'--':(db.toFixed(1)+' dBm');\n"
"  $('rfNote').textContent=typ\n"
"    ? '!! Plati datasheetove typicke hodnoty, takze uroven je ODHAD (rozptyl kus'\n"
"      +' od kusu i s teplotou). Kalibruj v okne Kalibrace na pristroji.'\n"
"    : 'Koeficienty z kalibrace ulozene ve W25Q.';\n"
"}\n"
"\n"
"/* -- MATH + LIMITY: zrcadlo `meas_math.c` ------------------------------------\n"
"   Poradi operaci MUSI sedet s pristrojem, jinak by web ukazoval jinou hodnotu\n"
"   nez displej nad temiz daty:\n"
"     y = math_en ? (m*x + b) : x;   if (null_en) y -= null_ref;\n"
"   Meze jsou do PASS INKLUZIVNI (`y < lo` LO, `y > hi` HI). */\n"
"function mathY(s,x){\n"
"  if(!s||!s.math||x===null||x===undefined) return null;\n"
"  var c=s.math, y=c.en?((c.m===undefined?1:c.m)*x+(c.b===undefined?0:c.b)):x;\n"
"  if(c.null_en) y-=(c.null_ref===undefined?0:c.null_ref);\n"
"  return y;\n"
"}\n"
"/* 0=vypnuto 1=PASS 2=pod mezi 3=nad mezi (jako `meas_verdict_t`) */\n"
"function limitVerdict(s,y){\n"
"  if(!s||!s.math||!s.math.limit_en||y===null||y===undefined) return 0;\n"
"  if(y<s.math.lo) return 2;\n"
"  if(y>s.math.hi) return 3;\n"
"  return 1;\n"
"}\n"
"function drawMath(s){\n"
"  var e=$('vVerdict'); if(!e) return;\n"
"  var x=(s&&s.freq_hz!==undefined)?s.freq_hz:null;\n"
"  var y=mathY(s,x), v=limitVerdict(s,y);\n"
"  var LBL=['--','PASS','FAIL LO','FAIL HI'];\n"
"  e.textContent=LBL[v];\n"
"  e.setAttribute('data-st',(v===1)?'ok':((v===0)?'na':'bad'));\n"
"  var m=$('mathOut');\n"
"  if(m) m.textContent=(y===null)?'Y = --'\n"
"    :('Y = '+fmtFreq(y)+'   (X = '+((x===null)?'--':fmtFreq(x))+')');\n"
"}\n"
"\n"
"/* -- DVOJKANAL (zrcadlo okna s_view=46) -------------------------------------\n"
"   CH A a CH B jsou DVA SYMETRICKE VSTUPY, bez delicky: primo DC-200 MHz\n"
"   (SY100ELT23L), nad tim pres preddelic /10 (MC12080) do 1,1 GHz a jen\n"
"   frekvence. Nejsou to odbocky jednoho citace.\n"
"   !! DUSLEDEK PRO ZOBRAZENI: kanaly jsou NEZAVISLE, takze na kazdem muze byt\n"
"   JINY signal -> rozdil B-A se NEHODNOTI jako chyba a nevyvolava varovani.\n"
"   Smysl ma jen tehdy, kdyz uzivatel privede na oba vstupy tentyz signal (pak\n"
"   je to skutecne overeni shody obou drah); jinak je to prosty rozdil dvou\n"
"   ruznych mereni - a karta to takhle i pise.\n"
"   !! Prechodny stav: dnesni firmware plni obe hodnoty z pozic stavajiciho 64B\n"
"   ramce; podoba protokolu pro novou desku neni rozhodnuta (STATUS, otevrene\n"
"   otazky). Karta proto nezavisi na tom, ktera pozice co znamena. */\n"
"/* v0.40.4: ABSOLUTNI kanaly. `freq_hz` je PRIMARNI slot = kanal vybrany CHAN (`channel`), `freq16_hz` ten druhy --\n"
"   pri CHAN = B byly A a B prohozene (displej to resi fpga_meas_freq_ch, web dosud ne). */\n"
"function chAB(s){\n"
"  var p=(s&&s.freq_hz!==undefined)?s.freq_hz:null, q=(s&&s.freq16_hz!==undefined)?s.freq16_hz:null;\n"
"  return (s&&s.channel===1)?{a:q,b:p}:{a:p,b:q};\n"
"}\n"
"function drawDual(s){\n"
"  var ab=chAB(s), a=ab.a, b=ab.b;\n"
"  function row(n,v,note){\n"
"    return '<b>'+n+'</b><span>'+(v===null||v===undefined?'--':(fmtFreq(v)+' Hz'))\n"
"      +'</span><i>'+note+'</i>';\n"
"  }\n"
"  var lost=s&&s.signal_lost, dead=s&&!s.spi_ok;\n"
"  var stA=dead?'link mrtvy':(lost?'ztrata signalu':(a===null?'bez dat':'meri'));\n"
"  var stB=dead?'link mrtvy':(b===null?'bez dat':'meri');\n"
"  var h=row('CH A',a,stA)+row('CH B',b,stB);\n"
"  if(a!==null&&b!==null&&a>0){\n"
"    var d=b-a, rel=d/a;\n"
"    /* Rozdil je UDAJ, ne verdikt: nezavisle kanaly bezne meri ruzne signaly. */\n"
"    h+='<b>Rozdil B-A</b><span>'+(d>=0?'+':'')+d.toFixed(5)+' Hz</span><i>'\n"
"      +sci(rel)+' rel.</i>';\n"
"    $('stDual').textContent='A i B';\n"
"  } else {\n"
"    $('stDual').textContent=dead?'--':((a!==null||b!==null)?'jen jeden kanal':'--');\n"
"  }\n"
"  $('dualWarn').textContent='';\n"
"  $('tDual').innerHTML=h;\n"
"  /* Od FW 0x0400 (carry-chain TDC) jsou CH A a CH B DVA TDC KANALY FPGA, ne odbocky /4 a /16 jednoho citace (zadne deleni\n"
"     na desce neni). `freq16_hz` v JSONu je z historickych duvodu CH B (nazev pole zustava kvuli kompatibilite API). */\n"
"  $('dualNote').textContent='CH A a CH B jsou dva symetricke vstupy (dva TDC kanaly FPGA, spolecne hodiny 100 MHz). Je-li na obou tentyz signal,'\n"
"    +' rozdil B-A je kontrola mereni; pri ruznych signalech je to jen rozdil dvou mereni. Rozsah dnes do ~30 MHz bez deliciho clenu;'\n"
"    +' vstupni modul DC-200 MHz / 1,1 GHz (preddelic /10) se teprve stavi.';\n"
"  /* v0.45.23: bez prepinace KANALY = A + B FPGA mereny kanal rozlisuje: nemereny kanal potlaci (ochrana proti presluchu,\n"
"     snizuje sum znacky mereneho), takze radek druheho kanalu je prazdny / nepresny. Prepinac to rekne pristroji. */\n"
"  if(s&&s.dual!==undefined&&!s.dual)\n"
"    $('dualNote').textContent+=' Pozor: prepinac KANALY je na JEDEN - FPGA nemereny kanal potlacuje (ochrana proti presluchu); pro oba kanaly najednou zvol A + B v ovladani.';\n"
"}\n"
"\n"
"/* -- LINKA FPGA / CITAC ------------------------------------------------------\n"
"   Odpovida na otazku, kterou headline sam nezodpovi: JAK RYCHLE data chodi a\n"
"   jestli skutecne hradlo odpovida nastavenemu. Tempo se meri z prirustku\n"
"   `seq_meas` - kdyz klesne, mereni se protahuje (nizky kmitocet nebo problem). */\n"
"var MRATE=[];\n"
"function rateNote(s){\n"
"  if(!s||s.seq_meas===undefined) return null;\n"
"  var n=MRATE.length;\n"
"  if(n===0||MRATE[n-1].q!==s.seq_meas){ MRATE.push({q:s.seq_meas,t:Date.now()/1000}); }\n"
"  if(MRATE.length>24) MRATE.shift();\n"
"  if(MRATE.length<3) return null;\n"
"  var f=MRATE[0], l=MRATE[MRATE.length-1], dt=l.t-f.t, dq=l.q-f.q;\n"
"  if(!(dt>0)||!(dq>0)) return null;\n"
"  return dq/dt;\n"
"}\n"
"function drawLink(s){\n"
"  function row(n,v,note){ return '<b>'+n+'</b><span>'+v+'</span><i>'+(note||'')+'</i>'; }\n"
"  if(!s){ $('tLnk').innerHTML=''; $('stLink').textContent='--';\n"
"          $('linkWarn').textContent=''; return; }\n"
"  var h='';\n"
"  h+=row('SPI link',s.spi_ok?'ZIVY':'MRTVY',s.spi_ok?'':'FPGA neodpovida');\n"
"  h+=row('Zdroj dat',s.sim?'EMULACE (fpgasim)':'FPGA',\n"
"         s.sim?'NENI mereni':'');\n"
"  var gs=(s.set_gate_s!==undefined&&s.set_gate_s!==null)?(s.set_gate_s+' s'):'--';\n"
"  h+=row('Brana nastavena',gs,'');\n"
"  /* !! Skutecne hradlo z ramce, ne nastaveni: reciproke okno se u nizkych\n"
"     kmitoctu legitimne protahne, a prave to je tady videt. */\n"
"  var ga=(s.gate_ns!==null&&s.gate_ns!==undefined)?(s.gate_ns/1e9).toFixed(6)+' s':'--';\n"
"  h+=row('Brana skutecna',ga,'z ramce FPGA');\n"
"  var r=rateNote(s);\n"
"  h+=row('Tempo mereni',(r===null)?'--':(r.toFixed(2)+' /s'),\n"
"         (r===null)?'sbira se':'z prirustku SEQ');\n"
"  h+=row('SEQ',(s.seq_meas===undefined)?'--':String(s.seq_meas),'');\n"
"  h+=row('Kanal FPGA',(s.channel===undefined)?'--':String(s.channel),\n"
"         'nastaveno: '+((s.set_chan===undefined)?'--':(s.set_chan?'B':'A')));\n"
"  if(s.tdc_ps) h+=row('Sum znacky TDC',s.tdc_ps+' ps',s.tdc_meas?'sigma, zmereno za behu':'sigma, konstanta (bez mereni)');\n"
"  $('tLnk').innerHTML=h;\n"
"  $('stLink').textContent=s.spi_ok?((r===null)?'link OK':(r.toFixed(1)+'/s')):'DOWN';\n"
"  $('linkWarn').textContent=s.spi_ok?'':'SPI link neodpovida - vsechna mereni'\n"
"    +' na teto strance jsou zastarala nebo prazdna';\n"
"}\n"
"\n"
"/* -- REFERENCE Si5356 --------------------------------------------------------\n"
"    BIT 2 (LOS_XTAL) SE ZAMERNE NEHODNOTI: krystal XA/XB na desce NENI\n"
"   osazeny (piny uzemnene), takze ten bit je TRVALE 1. Kdyby se bral vazne,\n"
"   hlasila by karta trvalou poruchu reference. Skutecnou ztratu 10 MHz na pinu\n"
"   hlasi bit 3 (LOS_CLKIN) - a POZOR, PLL_LOL se pri fyzicke ztrate vstupu\n"
"   NEASERTUJE (AN565: LOL = rozdil >5000 ppm na PFD, ne odpojeny vstup). */\n"
"function drawRef(s){\n"
"  if(!s||s.si5356_status===undefined){ $('tRef2').innerHTML='';\n"
"    $('stRef2').textContent='--'; $('refNote').textContent=''; return; }\n"
"  var st=s.si5356_status, ok=s.si5356_ok;\n"
"  function bit(n,mask,inv,note){\n"
"    var bad=(st&mask)!==0; if(inv) bad=!bad;\n"
"    return '<b>'+n+'</b><span data-st='+(bad?'bad':'ok')+'>'\n"
"      +(bad?'CHYBA':'OK')+'</span><i>'+(note||'')+'</i>';\n"
"  }\n"
"  var h='';\n"
"  h+='<b>Cteni registru</b><span data-st='+(ok?'ok':'bad')+'>'\n"
"    +(ok?'OK':'NECTENO')+'</span><i>reg 218 pres I2C1</i>';\n"
"  h+=bit('LOS_CLKIN (bit 3)',0x08,0,'ztrata 10 MHz na vstupu');\n"
"  h+=bit('PLL_LOL (bit 4)',0x10,0,'smycka rozpadla');\n"
"  h+=bit('SYS_CAL (bit 0)',0x01,0,'kalibrace bezi');\n"
"  h+='<b>Surova hodnota</b><span>0x'+(st<16?'0':'')+st.toString(16).toUpperCase()\n"
"    +'</span><i>bit 2 se ignoruje</i>';\n"
"  $('tRef2').innerHTML=h;\n"
"  var bad=!ok||((st&0x18)!==0);\n"
"  $('stRef2').textContent=bad?'CHYBA':'LOCK OK';\n"
"  $('refNote').textContent='Bit 2 (LOS_XTAL) je bez osazeneho krystalu trvale 1'\n"
"    +' a nehodnoti se. Presnost citace = presnost techto 100 MHz, tedy ppm'\n"
"    +' vstupnich 10 MHz.';\n"
"}\n"
"\n"
"/* -- Pruh alarmu ------------------------------------------------------------\n"
"   Rozlisuje AKTUALNI stav od HISTORIE: `mon.*` a `sys_level` rikaji, co je\n"
"   spatne TED (a jen to rozsviti pruh), `alarms.*` jsou POCITADLA, kolikrat to\n"
"   za beh zapipalo - ta se pripoji jako doplnujici informace, ale samy o sobe\n"
"   pruh nevyvolaji. Jinak by po jedinem davnem vypadku svitil pruh navzdy. */\n"
"function drawAlarm(s){\n"
"  var e=$('alarm'); if(!s){ e.removeAttribute('data-on'); return; }\n"
"  var mon=s.mon||{}, al=s.alarms||{}, bad=[], warn=[];\n"
"  if(s.freq_hz===null||s.freq_hz===undefined) bad.push('BEZ MERENI');\n"
"  if(s.sys_level>=2) bad.push('SYS ERR');\n"
"  else if(s.sys_level==1) warn.push('SYS degradovan');\n"
"  if(s.selftest===2) bad.push('SELFTEST FAIL');\n"
"  if(mon.vbat) warn.push('VBAT pod prahem');\n"
"  /* STATUS #386: pod 1,5 V (VBAT_MISSING_MV, sensor_stat.h) baterie CHYBI - firmware alarm vybite nehlasi */\n"
"  if(s.vbat_mv!==null&&s.vbat_mv!==undefined&&s.vbat_mv<1500) warn.push('VBAT: baterie chybi');\n"
"  if(mon.ocxo) warn.push('OCXO mimo teplotni pasmo');\n"
"  if(mon.adev) warn.push('sigma_y nad prahem');\n"
"  /* LIMIT FAIL se pocita KLIENTEM (`limitVerdict` = zrcadlo `meas_limit_eval`).\n"
"     Driv tu stalo, ze to nejde, protoze web nema koeficienty - to byl omyl:\n"
"     snapshot je nese a `/api/state` je nove vypisuje (STATUS #184). */\n"
"  var lv=limitVerdict(s,mathY(s,s.freq_hz));\n"
"  if(lv===2) bad.push('LIMIT: pod dolni mezi');\n"
"  if(lv===3) bad.push('LIMIT: nad horni mezi');\n"
"  var list=bad.concat(warn);\n"
"  if(!list.length){ e.removeAttribute('data-on'); return; }\n"
"  /* Pocitadla jen jako doplnek - rikaji kolikrat, ne ze je to ted. */\n"
"  var cnt=[],k,NM={fpga:'signal',gps:'GPS',lim:'limit',vbat:'VBAT',ocxo:'OCXO',adev:'sigma_y'};\n"
"  for(k in NM) if(al[k]>0) cnt.push(NM[k]+' '+al[k]+'x');\n"
"  e.setAttribute('data-sev',bad.length?'bad':'warn');\n"
"  e.innerHTML='<b>'+(bad.length?'! POZOR':'! UPOZORNENI')+'</b>'+list.join(' | ')\n"
"    +(cnt.length?('<i>za beh: '+cnt.join(', ')+'</i>'):'');\n"
"  e.setAttribute('data-on','1');\n"
"}\n"
"\n"
"/* -- Odchylka x N (zrcadlo okna s_view=47, styl Adret) --------------------- */\n"
"/* Meri se odchylka od nominalu a ZESILUJE se: df*N. Duvod: na 10 MHz je osm\n"
"   shodnych cislic a devata se hybe - clovek pri ladeni potrebuje videt tu\n"
"   devatou velkou, ne hledat ji v rade. NUL nastavi f0 na aktualni hodnotu. */\n"
"var devMul=1, devF0=null;\n"
"function drawDev(){\n"
"  var s=LAST, hz=(s&&s.freq_hz!==null&&s.freq_hz!==undefined)?s.freq_hz:null;\n"
"  if(hz===null){ setv('dvHead',null); $('tDev').innerHTML='';\n"
"                 $('stDev').textContent='--'; $('dvWarn').textContent=''; return; }\n"
"  var f0=(devF0!==null)?devF0:(nom!==null?nom:autoNom(hz));\n"
"  var df=hz-f0;\n"
"  setv('dvHead',(df>=0?'+':'')+(df*devMul).toFixed(6)+' Hz');\n"
"  $('dvMulL').textContent='x'+(devMul>=1000000?'1M':(devMul>=1000?(devMul/1000)+'k':devMul));\n"
"  $('stDev').textContent='f0 '+f0.toFixed(3)+' Hz';\n"
"  var rel=f0>0?df/f0:0;\n"
"  var h='';\n"
"  h+='<b>ODCHYLKA df</b><span>'+(df>=0?'+':'')+df.toFixed(6)+' Hz</span><i></i>';\n"
"  /* Pravidlo jako na displeji: ppm az od 1 ppm; pod tim jen ppb NA DESETINY (zadani 2026-10-18, kdekoliv v pristroji). */\n"
"  h+='<b>RELATIVNE</b><span>'+(rel*1e9).toFixed(1)+' ppb</span><i>'+((Math.abs(rel)<1e-6)?'pod 1 ppm':((rel*1e6).toFixed(3)+' ppm'))+'</i>';\n"
"  h+='<b>ZESILENE</b><span>'+(df*devMul).toFixed(6)+' Hz</span><i>x'+devMul+'</i>';\n"
"  $('tDev').innerHTML=h;\n"
"  $('dvWarn').textContent=(devF0!==null)?'f0 nastaveno tlacitkem NUL (nepersistuje)'\n"
"                                        :'f0 = nominal z karty DRIFT';\n"
"}\n"
"\n"
"/* -- Spektrogram Df (heat strip) ------------------------------------------ */\n"
"/* Barevny pas: X = cas, barva = odchylka od prumeru okna. Ukaze PERIODICITU\n"
"   (teplotni cyklus, klimatizace), ktera se v carovem grafu ztraci mezi sumem.\n"
"   !!  Sloupce se sazi pres innerHTML -> jednoslovna trida (`class=sp0`). */\n"
"function drawSpec(){\n"
"  var f=clean(src('f')), i, host=$('specBars');\n"
"  if(f.length<8){ host.innerHTML=''; $('nSpec').style.display='flex';\n"
"                  $('stSpec').textContent='--'; $('ylSp').innerHTML='';\n"
"                  $('xlSp').innerHTML='';\n"
"                  $('spWarn').textContent=''; return; }\n"
"  $('nSpec').style.display='none';\n"
"  var m=0; for(i=0;i<f.length;i++) m+=f[i]; m/=f.length;\n"
"  var d=[],mx=0;\n"
"  for(i=0;i<f.length;i++){ var v=f[i]-m; d.push(v); if(Math.abs(v)>mx) mx=Math.abs(v); }\n"
"  if(mx<=0) mx=1e-9;\n"
"  var w=100/d.length, h='';\n"
"  for(i=0;i<d.length;i++){\n"
"    var q=d[i]/mx;                       /* -1..+1 */\n"
"    var c=(q>0.5)?'sp4':(q>0.15)?'sp3':(q>-0.15)?'sp2':(q>-0.5)?'sp1':'sp0';\n"
"    h+='<rect class='+c+' x='+(i*w).toFixed(3)+' y=0 width='+(w+0.05).toFixed(3)+' height=100 />';\n"
"  }\n"
"  host.innerHTML=h;\n"
"  axY(null,'ylSp',niceAxis(-mx,mx,2),null,'Hz');\n"
"  var totSp=DL?dlWin:(d.length-1), hSp='';\n"
"  for(var kSp=4;kSp>=0;kSp--) hSp+='<b>'+(kSp?('-'+dur(totSp*kSp/4)):'ted')+'</b>';\n"
"  $('xlSp').className='xl'; $('xlSp').innerHTML=hSp;\n"
"  $('stSpec').textContent='rozsah +-'+mx.toFixed(5)+' Hz';\n"
"  $('spWarn').textContent='barva = odchylka od prumeru okna (modra pod, zluta nad)';\n"
"}\n"
"\n"
"/* -- Kvalita GPS v case ---------------------------------------------------- */\n"
"/* Odpovida na otazku, kterou zivy sky plot NEzodpovi: je moje antena dobre\n"
"   umistena? Pocet druzic a HDOP v case ukazou vypadky a zacloneni.\n"
"   !!  Zdroj je ZIVY poll (H.ns/H.hd), ne datalog: `/api/log` sice `sats`/`hdop10`\n"
"   ve strukture MA, ale NEEMITUJE je (bod je [t_unix, freq, ocxo_C, deska_C,\n"
"   vc_mV, vbat_mV, flags, (lo,hi)]). Proto zatim jen okno relace.\n"
"   (Drive tu stalo, ze telo odpovedi je tesne pod `HTTPD_BODYBUF_MAX` 4096 B;\n"
"   od opravy F-0056 je strop 6144 B a rozpocet 48x100 + 80 = 4880 B, tedy 1264 B\n"
"   volnych. Hlavne uz preteceni nehrozi TISE: hlida ho `_Static_assert` a\n"
"   `build_log_json` pri prekroceni vrati 0 -> 503 misto utnuteho JSON.) */\n"
"function drawGq(){\n"
"  var ns=tail('ns'), hd=tail('hd'), i;\n"
"  var cs=clean(ns);\n"
"  if(cs.length<2){ $('lSat').setAttribute('points',''); $('lHdop').setAttribute('points','');\n"
"                   $('nGq').style.display='flex'; $('stGq').textContent='--';\n"
"                   $('ylGq').innerHTML=''; $('gyGq').innerHTML='';\n"
"                   $('xlGq').innerHTML='';\n"
"                   $('gqWarn').textContent=''; return; }\n"
"  $('nGq').style.display='none';\n"
"  /* Spolecna osa 0..max(druzice, 3*HDOP) - HDOP se skaluje, aby byl videt\n"
"     vedle poctu druzic (jinak by lezel na nule). */\n"
"  var mxs=Math.max.apply(null,cs), mxh=0;\n"
"  var hc=clean(hd); for(i=0;i<hc.length;i++) if(hc[i]>mxh) mxh=hc[i];\n"
"  var top=Math.max(mxs,1); if(mxh*3>top) top=mxh*3;\n"
"  function poly2(a,sc){\n"
"    var p='',k;\n"
"    for(k=0;k<a.length;k++){\n"
"      if(a[k]===null||a[k]===undefined) continue;\n"
"      var x=(a.length>1)?(k*100/(a.length-1)):0;\n"
"      var y=100-(a[k]*sc)*100/top; if(y<0)y=0; if(y>100)y=100;\n"
"      p+=x.toFixed(2)+','+y.toFixed(2)+' ';\n"
"    }\n"
"    return p;\n"
"  }\n"
"  $('lSat').setAttribute('points',poly2(ns,1));\n"
"  $('lHdop').setAttribute('points',poly2(hd,3));\n"
"  axY('gyGq','ylGq',niceAxis(0,top,4),\n"
"      function(v){ return String(Math.round(v)); },'sat');\n"
"  var totGq=DL?dlWin:(ns.length-1), hGq='';   /* `ns`, NE `cs`: krivka se kresli\n"
"     ze syrove rady vcetne der, takze delku okna urcuje ona */\n"
"  for(var kGq=4;kGq>=0;kGq--) hGq+='<b>'+(kGq?('-'+dur(totGq*kGq/4)):'ted')+'</b>';\n"
"  $('xlGq').className='xl'; $('xlGq').innerHTML=hGq;\n"
"  var last=cs[cs.length-1], mins=Math.min.apply(null,cs);\n"
"  var avg=0; for(i=0;i<cs.length;i++) avg+=cs[i]; avg/=cs.length;\n"
"  $('stGq').textContent=last+' sat';\n"
"  $('gqWarn').textContent='druzice: ted '+last+' | prumer '+avg.toFixed(1)+' | minimum '+mins\n"
"    +(hc.length?(' | HDOP max '+Math.max.apply(null,hc).toFixed(1)):'')\n"
"    +' (HDOP kresleno 3x zvetsene)';\n"
"}\n"
"\n"
"/* -- Fazovy sum L(f) (zrcadlo phase_noise.c, #45) --------------------------\n"
"   Sy(f) z FFT frakcnich fluktuaci -> Sfi(f)=(f0/f)^2*Sy -> L=10*log10(Sfi/2).\n"
"   !! NFFT=64 je ZAMERNE stejne jako PN_NFFT v pristroji. Biny f_k=k*fs/64 ale\n"
"   sedi s displejem JEN pri stejnem fs: web ma fs=1/tau0 z kazdeho mereni (~4 Hz),\n"
"   displej 1 Hz, takze 'nejblizsi 0,1 Hz' je tu 0,125 Hz a tam 0,094 Hz (F-0175;\n"
"   drive tu stalo 'sedi bin po binu'). Pokud je dat vic, NEZJEMNUJE se mrizka,\n"
"   ale prumeruje se |X|^2 (Welch, 50% prekryv, jako pn_compute) - stejne biny,\n"
"   mensi rozptyl odhadu (jeden periodogram ma smerodatnou odchylku ~5,6 dB!).\n"
"   !! F-0175: PERIODICKY Hann (2*pi*i/N) a odecet prumeru KAZDEHO segmentu, jako\n"
"   pristroj po F-0161 - symetricky Hann s globalnim prumerem prosakoval lokalni\n"
"   offset segmentu (putovani kmitoctu) do nizkych binu.\n"
"   !! fs~1 Hz -> Nyquist 0,5 Hz -> POUZE NIZKE OFFSETY (~0,016..0,5 Hz).\n"
"   Klasicke L(f) v kHz-MHz potrebuje gap-free timestamping z FPGA (#62). */\n"
"var PN_N=64;\n"
"function pnFft(re,im,n){\n"
"  var i,j,bit,t,len,ang,wr,wi,k,cr,ci,ur,ui,vr,vi,tr,ti,ncr;\n"
"  for(i=1,j=0;i<n;i++){\n"
"    bit=n>>1; for(;j&bit;bit>>=1) j^=bit; j^=bit;\n"
"    if(i<j){ t=re[i];re[i]=re[j];re[j]=t; t=im[i];im[i]=im[j];im[j]=t; }\n"
"  }\n"
"  for(len=2;len<=n;len<<=1){\n"
"    ang=-2*Math.PI/len; wr=Math.cos(ang); wi=Math.sin(ang);\n"
"    for(i=0;i<n;i+=len){\n"
"      cr=1; ci=0;\n"
"      for(k=0;k<len/2;k++){\n"
"        ur=re[i+k]; ui=im[i+k]; vr=re[i+k+len/2]; vi=im[i+k+len/2];\n"
"        tr=vr*cr-vi*ci; ti=vr*ci+vi*cr;\n"
"        re[i+k]=ur+tr; im[i+k]=ui+ti;\n"
"        re[i+k+len/2]=ur-tr; im[i+k+len/2]=ui-ti;\n"
"        ncr=cr*wr-ci*wi; ci=cr*wi+ci*wr; cr=ncr;\n"
"      }\n"
"    }\n"
"  }\n"
"}\n"
"function pnCompute(y,f0,fs){\n"
"  var n=y.length,i,k,s;\n"
"  if(n<PN_N||!(f0>0)||!(fs>0)) return {pts:[],segs:0};\n"
"  var w=[],wpow=0,segs=0,base,m;\n"
"  for(i=0;i<PN_N;i++){ w.push(0.5*(1-Math.cos(2*Math.PI*i/PN_N))); wpow+=w[i]*w[i]; }\n"
"  var acc=[]; for(k=0;k<PN_N;k++) acc.push(0);\n"
"  for(base=n-PN_N; base>=0&&segs<32; base-=PN_N/2){\n"
"    var re=[],im=[]; segs++;\n"
"    for(m=0,i=0;i<PN_N;i++) m+=y[base+i]; m/=PN_N;\n"
"    for(i=0;i<PN_N;i++){ re.push(w[i]*(y[base+i]-m)); im.push(0); }\n"
"    pnFft(re,im,PN_N);\n"
"    for(k=0;k<PN_N;k++) acc[k]+=re[k]*re[k]+im[k]*im[k];\n"
"  }\n"
"  var norm=2/(fs*wpow*segs), o=[];\n"
"  for(k=1;k<PN_N/2;k++){\n"
"    var fk=k*fs/PN_N, sy=norm*acc[k];\n"
"    var sphi=(f0/fk)*(f0/fk)*sy;\n"
"    o.push({f:fk,l:(sphi>0)?10*Math.log10(0.5*sphi):-400});\n"
"  }\n"
"  return {pts:o,segs:segs};\n"
"}\n"
"function drawPn(){\n"
"  var n=M.f.length,i;\n"
"  var no=$('nPn'), warn=$('pnWarn');\n"
"  function none(msg){\n"
"    $('lPn').setAttribute('points',''); no.style.display='flex';\n"
"    $('stPn').textContent='--'; setv('pnHead',null);\n"
"    $('ylPn').innerHTML=''; $('gyPn').innerHTML=''; $('gxPn').innerHTML=''; $('xlPn').innerHTML='';\n"
"    no.textContent=msg; warn.textContent='';\n"
"  }\n"
"  if(n<PN_N){ none((mWhy?mWhy+' | ':'')+'potrebuje '+PN_N+' mereni (zatim '+n+')'); return; }\n"
"  var tau0=mTau0(n);\n"
"  if(!(tau0>0)){ none('neplatny rozestup mereni'); return; }\n"
"  var fs=1/tau0;\n"
"  var mean=0; for(i=0;i<n;i++) mean+=M.f[i]; mean/=n;\n"
"  if(!(mean>0)){ none('ceka na mereni...'); return; }\n"
"  var y=[]; for(i=0;i<n;i++) y.push((M.f[i]-mean)/mean);\n"
"  var r=pnCompute(y,mean,fs);\n"
"  if(!r.pts.length){ none('ceka na mereni...'); return; }\n"
"  no.style.display='none';\n"
"  /* Log osa X (offset f), linearni osa Y (uz je v dB). */\n"
"  var P=r.pts, lo=P[0].l, hi=P[0].l;\n"
"  for(i=1;i<P.length;i++){ if(P[i].l<lo)lo=P[i].l; if(P[i].l>hi)hi=P[i].l; }\n"
"  if(hi-lo<10){ var mid=(hi+lo)/2; lo=mid-5; hi=mid+5; }\n"
"  /* Y je uz v dB (logaritmus), takze linearni dilky; X je offset -> dekady. */\n"
"  var ayPn=niceAxis(lo,hi,4);\n"
"  var axPn=niceAxisLog(Math.log10(P[0].f),Math.log10(P[P.length-1].f));\n"
"  lo=ayPn.lo; hi=ayPn.hi;\n"
"  var xlo=axPn.lo, xhi=axPn.hi, p='';\n"
"  for(i=0;i<P.length;i++){\n"
"    var xx=(xhi>xlo)?((Math.log10(P[i].f)-xlo)*100/(xhi-xlo)):0;\n"
"    var yy=100-(P[i].l-lo)*100/(hi-lo); if(yy<0)yy=0; if(yy>100)yy=100;\n"
"    p+=xx.toFixed(2)+','+yy.toFixed(2)+' ';\n"
"  }\n"
"  $('lPn').setAttribute('points',p);\n"
"  axY('gyPn','ylPn',ayPn,function(v){ return v.toFixed(0); },'dBc/Hz');\n"
"  axX('gxPn','xlPn',axPn,function(v){ return fmtOff(v); },'Hz');\n"
"  /* Headline = bin nejblizsi 0,1 Hz - tentyz offset, ktery ukazuje okno ANALYZA. */\n"
"  var bi=0, bd=Math.abs(P[0].f-0.1);\n"
"  for(i=1;i<P.length;i++){ var d=Math.abs(P[i].f-0.1); if(d<bd){ bd=d; bi=i; } }\n"
"  setv('pnHead',P[bi].l.toFixed(1));\n"
"  $('stPn').textContent='@ '+P[bi].f.toFixed(3)+' Hz';\n"
"  warn.textContent='f0 '+fmtFreq(mean)+' Hz | fs '+fs.toFixed(2)+' Hz | '+r.segs\n"
"    +' segmentu po '+PN_N+' | rozliseni '+(fs/PN_N).toFixed(4)+' Hz'\n"
"    +' | POUZE nizke offsety do '+(fs/2).toFixed(2)+' Hz (Nyquist)'\n"
"    +(r.segs<4?' | !! malo segmentu, rozptyl odhadu az +-5,6 dB':'');\n"
"}\n"
"\n"
"/* -- Holdover / TFOM (zrcadlo mp_tfom) ------------------------------------- */\n"
"/* TFOM 0..9, NIZSI = LEPSI (konvence GPSDO/NMEA). !!  Je to ODHAD z kvality GPS,\n"
"   ne zmerena casova chyba - ta bude az z 1PPS TIC (#36). Stejna pravidla jako\n"
"   `mp_tfom()` v pristroji, aby web a displej nerikaly kazdy neco jineho. */\n"
"function tfomOf(valid,fixMode,sats,hdop,holdover,warmup){\n"
"  if(warmup)                 return {lvl:9,lab:'WARMUP'};\n"
"  if(holdover)               return {lvl:6,lab:'HOLDOVER'};\n"
"  if(!valid||fixMode<2)      return {lvl:8,lab:'NO LOCK'};\n"
"  if(fixMode<3)              return {lvl:4,lab:'2D FIX'};\n"
"  if(hdop>0&&hdop<=1&&sats>=6) return {lvl:1,lab:'LOCK'};\n"
"  if(hdop>0&&hdop<=2&&sats>=4) return {lvl:2,lab:'LOCK'};\n"
"  return {lvl:3,lab:'LOCK'};\n"
"}\n"
"var everFix=0, cnLab='', cnSince=0;\n"
"/* Kuzel = zrcadlo `holdover_cone_draw` na displeji: sirka obalky podle STAVU (LOCK uzky, HOLDOVER roste s dobou\n"
"   ve stavu, WARMUP stredni, NO LOCK siroky). !! ILUSTRATIVNI - sirka neni zmerena (skutecny odhad az ze stari OCXO, #303). */\n"
"function drawCone(t){\n"
"  var now=Date.now(), wf, col, half, y1, y2;\n"
"  if(t.lab!==cnLab){ cnLab=t.lab; cnSince=now; }\n"
"  var sec=(now-cnSince)/1000;\n"
"  if(t.lab==='LOCK'){ wf=0.12; col='var(--ok)'; }\n"
"  else if(t.lab==='HOLDOVER'){ wf=Math.min(0.92,0.30+sec/600*0.20); col='var(--warn)'; }\n"
"  else if(t.lab==='WARMUP'){ wf=0.45; col='var(--ink2)'; }\n"
"  else if(t.lab==='2D FIX'){ wf=0.30; col='var(--warn)'; }\n"
"  else { wf=0.92; col='var(--bad)'; }\n"
"  half=wf*18; y1=(20-half).toFixed(2); y2=(20+half).toFixed(2);\n"
"  $('cnFill').setAttribute('points','0,20 100,'+y1+' 100,'+y2);\n"
"  $('cnFill').style.fill=col; $('cnFill').style.opacity='0.22';\n"
"  $('cnTop').setAttribute('points','0,20 100,'+y1); $('cnBot').setAttribute('points','0,20 100,'+y2);\n"
"  $('cnTop').style.stroke=col; $('cnBot').style.stroke=col;\n"
"  $('cnLbl').textContent='+1 h (ilustrativni)';\n"
"}\n"
"function drawTfom(){\n"
"  var s=LAST;\n"
"  if(!s||!s.gps){ setv('tfHead',null); $('tfLbl').textContent='';\n"
"                  $('tTf').innerHTML=''; $('stTf').textContent='--';\n"
"                  $('tfWarn').textContent=''; return; }\n"
"  /* Blok `gps` v /api/state nese `fix_mode`, `num_sat`, `lat`, `lon`, `alt_m`,\n"
"     `hdop` a `time` - ZADNE `valid` ani `nsat` (audit F-0078). `!!undefined` je\n"
"     false, takze `valid` byl vzdy nepravda: vetve `2D FIX` i `LOCK` ve `tfomOf`\n"
"     byly NEDOSAZITELNE a karta hlasila `NO LOCK` i pri zdravem 3D fixu, zatimco\n"
"     hlavicka stranky ze STEJNE odpovedi svitila `GPS 3D`. Pocet druzic byl 0.\n"
"     Platnost fixu se odvozuje z `fix_mode >= 2` - tedy TIMTEZ kriteriem, jakym\n"
"     se ridi pilulka GPS v hlavicce (`pill('dGps',...)`), aby obe mista nemohla\n"
"     tvrdit kazde neco jineho. */\n"
"  var g=s.gps, fm=+g.fix_mode||0, valid=(fm>=2), ns=+g.num_sat||0;\n"
"  var hd=(g.hdop===null||g.hdop===undefined)?0:+g.hdop;\n"
"  if(valid&&fm>=2) everFix=1;\n"
"  /* HOLDOVER = fix uz JEDNOU byl a ted neni (stejne kriterium jako pristroj). */\n"
"  var hold=(!valid&&everFix)?1:0;\n"
"  /* Warm-up ze snapshotu (F-0088) - tentyz `warmup_ready()`, ktery pouziva\n"
"     displej, takze web a pristroj uz nemohou tvrdit kazdy neco jineho. Drive\n"
"     tu stalo `uptime_s<300`, coz je jen polovina kriteria (chybela ustalena\n"
"     teplota OCXO) -> po studenem startu se obe strany rozchazely.\n"
"     !! SPA i `build_state_json` jsou v TEMZE obrazu CM4, takze tady nemuze jit\n"
"     o rozjete verze: kdyby pole chybelo, je to chyba jednoho commitu. */\n"
"  var warm=s.warmup?1:0;\n"
"  var t=tfomOf(valid,fm,ns,hd,hold,warm);\n"
"  setv('tfHead',String(t.lvl)); $('tfLbl').textContent=t.lab;\n"
"  drawCone(t);\n"
"  $('stTf').textContent=(t.lvl<=2?'dobry':(t.lvl<=6?'zhorseny':'bez locku'));\n"
"  var h='';\n"
"  h+='<b>STAV</b><span>'+t.lab+'</span><i>TFOM '+t.lvl+'</i>';\n"
"  h+='<b>FIX</b><span>'+(valid?(fm>=3?'3D':'2D'):'ne')+'</span><i>'+ns+' sat</i>';\n"
"  h+='<b>HDOP</b><span>'+(hd?hd.toFixed(1):'--')+'</span><i></i>';\n"
"  h+='<b>HOLDOVER</b><span>'+(hold?'ANO':'ne')+'</span><i>'+(everFix?'fix uz byl':'fix jeste nebyl')+'</i>';\n"
"  h+='<b>WARM-UP</b><span>'+(warm?'ANO':'ne')+'</span><i>uptime '+(s.uptime_s||0)+' s</i>';\n"
"  $('tTf').innerHTML=h;\n"
"  $('tfWarn').textContent='TFOM je ODHAD z kvality GPS, ne zmerena casova chyba'\n"
"    +' (ta az z 1PPS TIC). Nizsi = lepsi.';\n"
"}\n"
"\n"
"/* -- Rozpocet nejistoty (zrcadlo okna ANALYZA na pristroji) ---------------- */\n"
"/* Tri NEZAVISLE prispevky, scitaji se KVADRATICKY (nekorelovane zdroje):\n"
"     u_res = sqrt(2)*tdc/gate   kvantizace na obou hranach hradla\n"
"     u_sta = sigma_y(tau)       stabilita reference pri tau = delka hradla\n"
"     u_ref = ref_ppb * 1e-9     systematicka presnost GPSDO vuci UTC\n"
"   !!  `tdc_ps` a `ref_ppb` prichazi z FIRMWARU (`/api/state`), NEJSOU zadratovane\n"
"   ve webu - krok TDC uz jednou byl na trech mistech a rozesel se.\n"
"   !!  Vraci se ROZSIRENA nejistota U = k*u pri **k=2** (~95 %), a to MUSI byt\n"
"   u cisla napsane: u a U se lisi dvojnasobne. */\n"
"function sigmaAtTau(tau){\n"
"  if(!lastAdev||!lastAdev.length) return 0;\n"
"  /* nejblizsi spocitane tau (log-log krok je hruby, interpolace by predstirala\n"
"     presnost, kterou ta data nemaji) */\n"
"  var best=lastAdev[0], bd=Math.abs(Math.log(lastAdev[0].tau/tau)), i;\n"
"  for(i=1;i<lastAdev.length;i++){\n"
"    var d=Math.abs(Math.log(lastAdev[i].tau/tau));\n"
"    if(d<bd){ bd=d; best=lastAdev[i]; }\n"
"  }\n"
"  return best.sig||0;   /* pole se jmenuje `sig` (viz adev()), NE `dev` */\n"
"}\n"
"function drawUnc(){\n"
"  var s=LAST;\n"
"  if(!s||s.freq_hz===null||s.freq_hz===undefined||!s.tdc_ps){\n"
"    setv('uHead',null); $('tUnc').innerHTML=''; $('stUnc').textContent='--';\n"
"    $('uWarn').textContent=''; return;\n"
"  }\n"
"  /* F-0174: SKUTECNE hradlo z ramce (`gate_ns`), NE nastaveni `set_gate_s` - to\n"
"     se do FPGA vubec nedostane (STATUS #83); pri nastavenych 100 s hlasil web\n"
"     400x lepsi rozliseni, nez jake bylo (pristroj to mel opravene, web ne).\n"
"     Nezname hradlo -> '--', ne tise dosazena 1 s (dvojce F-0159). */\n"
"  var hz=s.freq_hz, gate=(+s.gate_ns>0)?(+s.gate_ns*1e-9):0;\n"
"  if(!(gate>0)){\n"
"    setv('uHead',null); $('tUnc').innerHTML=''; $('stUnc').textContent='--';\n"
"    $('uWarn').textContent='bez mereni - skutecne hradlo nezname'; return;\n"
"  }\n"
"  var uRes=Math.SQRT2*(s.tdc_ps*1e-12)/gate;\n"
"  var uSta=sigmaAtTau(gate);\n"
"  var uRef=((s.ref_ppb_x100||0)/100)*1e-9;\n"
"  var uTot=Math.sqrt(uRes*uRes+uSta*uSta+uRef*uRef);\n"
"  var U=2*uTot;\n"
"  setv('uHead', sci(U*hz)+' Hz');\n"
"  $('stUnc').textContent=sci(U)+' rel';\n"
"  /* Rozklad: bez nej neni poznat, CO nejistotu zene - to je cela pointa. */\n"
"  var h='';\n"
"  function row(n,v,note){\n"
"    h+='<b>'+n+'</b><span>'+sci(v)+'</span><i>'+note+'</i>';\n"
"  }\n"
"  row('rozliseni hradla',uRes,'sqrt2*'+(s.tdc_ps/1000)+' ns / '+gate.toFixed(3)+' s');\n"
"  row('stabilita ref.',  uSta, uSta?('sigma_y @ '+gate.toFixed(3)+' s'):'zatim bez ADEV');\n"
"  row('presnost ref.',   uRef, ((s.ref_ppb_x100||0)/100)+' ppb ('+(s.ref_meas?'zmereno':'odhad')+', podle stavu smycky)');\n"
"  h+='<b>CELKEM u (k=1)</b><span>'+sci(uTot)+'</span><i>kvadraticky</i>';\n"
"  h+='<b>U (k=2)</b><span>'+sci(U)+'</span><i>~95 %</i>';\n"
"  $('tUnc').innerHTML=h;\n"
"  /* Kolik cifer vysledku ma smysl cist. */\n"
"  var dg=uTot>0?Math.round(-Math.log(uTot)/Math.LN10):15;\n"
"  if(dg<1)dg=1; if(dg>15)dg=15;\n"
"  var dom=(uRes>=uSta&&uRes>=uRef)?'rozliseni hradla'\n"
"         :((uSta>=uRef)?'stabilita reference':'presnost reference');\n"
"  $('uWarn').textContent='smysluplnych cifer: '+dg+' | nejistotu zene: '+dom\n"
"    +(uSta?'':' | sigma_y jeste neni spocitana, prispevek chybi');\n"
"}\n"
"\n"
"/* -- Statistika mereni + histogram ---------------------------------------- */\n"
"/* POZOR: perioda ma VLASTNI statistiku, NEPREPOCITAVA se z frekvencni. Prumer\n"
"   period neni prevraceny prumer kmitoctu (Jensenova nerovnost) a sigma_T neni\n"
"   sigma_f/f^2 - prevod hotove frekvencni statistiky by dal jina cisla nez\n"
"   pristroj, ktery to pocita poctive (viz STATUS #109). Web ma k dispozici jen\n"
"   freq_hz, takze vzorek periody je 1/f; pristroj umi navic primo Dt/N. */\n"
"var statPer=0;\n"
"/* Az do femtosekund: sigma periody na 10 MHz je radove 1e-16 s, takze pri\n"
"   nejnizsi jednotce 'ps' by se zobrazila jako 0.0004 ps (zmereno). */\n"
"function fmtSec(v,dec){\n"
"  var a=Math.abs(v);\n"
"  if(a>=1) return v.toFixed(dec)+' s';\n"
"  if(a>=1e-3) return (v*1e3).toFixed(dec)+' ms';\n"
"  if(a>=1e-6) return (v*1e6).toFixed(dec)+' us';\n"
"  if(a>=1e-9) return (v*1e9).toFixed(dec)+' ns';\n"
"  if(a>=1e-12) return (v*1e12).toFixed(dec)+' ps';\n"
"  return (v*1e15).toFixed(dec)+' fs';\n"
"}\n"
"function drawStats(){\n"
"  var f=clean(M.f),i,per=[];\n"
"  if(f.length<2){\n"
"    $('tStat').innerHTML=''; $('stStat').textContent='--';\n"
"    $('sWarn').textContent=f.length?('zatim '+f.length+' mereni'):'';\n"
"    return;\n"
"  }\n"
"  for(i=0;i<f.length;i++) if(f[i]>0) per.push(1/f[i]);\n"
"  var a=statPer?per:f, st=stats(a);\n"
"  if(!st){ $('tStat').innerHTML=''; $('stStat').textContent='--'; return; }\n"
"  /* 6 desetin: pri 4 vysly MIN i MAX shodne '100.0000 ns', protoze rozptyl\n"
"     period je o rady nize nez jejich vlastni velikost (zmereno). */\n"
"  var ff=statPer?function(v){return fmtSec(v,6);}\n"
"                :function(v){return v.toFixed(5)+' Hz';};\n"
"  var h='';\n"
"  h+='<b>VZORKU N</b><span>'+st.n+'</span><i></i>';\n"
"  h+='<b>PRUMER</b><span>'+ff(st.mean)+'</span><i></i>';\n"
"  h+='<b>SIGMA (n-1)</b><span>'+ff(st.sd)+'</span><i></i>';\n"
"  h+='<b>MIN</b><span>'+ff(st.min)+'</span><i></i>';\n"
"  h+='<b>MAX</b><span>'+ff(st.max)+'</span><i></i>';\n"
"  h+='<b>PEAK-PEAK</b><span>'+ff(st.max-st.min)+'</span><i></i>';\n"
"  $('tStat').innerHTML=h;\n"
"  $('stStat').textContent='N='+st.n;\n"
"  $('sWarn').textContent=statPer\n"
"    ?'Vzorky periody = 1/f z kazdeho mereni (ne prevod hotove statistiky).'\n"
"    :'';\n"
"}\n"
"\n"
"/* Rozdeleni odchylek od prumeru okna. Rekne to, co Allan ani trend neukazou:\n"
"   jestli je sum gaussovsky, dvouvrcholovy (prepinani), nebo ma ocas od\n"
"   vystrelku. Sloupce se sazi pres innerHTML, proto `class=hb` bez uvozovek. */\n"
"function drawHist(){\n"
"  var f=clean(M.f),i,k,host=$('hBars');\n"
"  if(f.length<8){\n"
"    host.innerHTML=''; $('nHist').style.display='flex';\n"
"    $('stHist').textContent='--'; $('ylH').innerHTML='';\n"
"    $('gyH').innerHTML=''; $('xlH').innerHTML='';\n"
"    $('hWarn').textContent=f.length?('zatim '+f.length+' mereni - histogram potrebuje aspon 8'):'';\n"
"    return;\n"
"  }\n"
"  $('nHist').style.display='none';\n"
"  var m=0; for(i=0;i<f.length;i++) m+=f[i]; m/=f.length;\n"
"  var d=[]; for(i=0;i<f.length;i++) d.push(f[i]-m);\n"
"  var lo=Math.min.apply(null,d), hi=Math.max.apply(null,d);\n"
"  if(!(hi>lo)){ lo-=5e-6; hi+=5e-6; }\n"
"  var NB=24,cnt=[];\n"
"  for(i=0;i<NB;i++) cnt.push(0);\n"
"  for(i=0;i<d.length;i++){ k=Math.floor((d[i]-lo)/(hi-lo)*NB);\n"
"    if(k<0)k=0; if(k>=NB)k=NB-1; cnt[k]++; }\n"
"  var mx=0; for(i=0;i<NB;i++) if(cnt[i]>mx) mx=cnt[i];\n"
"  /* Ocasy (dal nez 2 sigma od prumeru) maji vlastni barvu - prave ony rozhodnou,\n"
"     jestli je rozdeleni gaussovske, nebo v nem sedi vystrelek. */\n"
"  var sg=stats(d), lim=sg?2*sg.sd:0;\n"
"  var bw=100/NB,hh='';\n"
"  /* Zakladna je na y=100: popisky osy X uz lezi MIMO kreslici plochu (v dolnim\n"
"     okraji ramecku), takze sloupce muzou vyuzit celou vysku. */\n"
"  for(i=0;i<NB;i++){ var bh=mx?(cnt[i]/mx*96):0;\n"
"    var mid=lo+(i+0.5)*(hi-lo)/NB;\n"
"    /* Jen NEPRAZDNY bin - prazdnemu je trida k nicemu a v DOM by matla. */\n"
"    var cls=(cnt[i]>0&&lim>0&&Math.abs(mid)>lim)?'hb2':'hb';\n"
"    hh+='<rect class='+cls+' x='+(i*bw+0.5).toFixed(2)+' y='+(100-bh).toFixed(2)\n"
"      +' width='+(bw-1).toFixed(2)+' height='+bh.toFixed(2)+' />';\n"
"  }\n"
"  host.innerHTML=hh;\n"
"  var sr=d.slice(0); sr.sort(function(p,q){ return p-q; });\n"
"  var md=(sr.length%2)?sr[(sr.length-1)/2]:(sr[sr.length/2-1]+sr[sr.length/2])/2;\n"
"  var xm=(0-lo)/(hi-lo)*100, xd=(md-lo)/(hi-lo)*100;\n"
"  $('hMean').setAttribute('x1',xm.toFixed(2)); $('hMean').setAttribute('x2',xm.toFixed(2));\n"
"  $('hMed').setAttribute('x1',xd.toFixed(2)); $('hMed').setAttribute('x2',xd.toFixed(2));\n"
"  /* Osa Y = cetnost. Dilky na celych POCTECH (zaokrouhleni nahoru na hezky\n"
"     krok), takze z mrizky jde odecist, kolik vzorku v binu je.\n"
"     !! Meritko sloupcu zustava na `mx` a zaklad na y=88 - osa se kresli jen\n"
"     jako popis, prekreslovat sloupce podle zaokrouhlene meze by je zmensilo. */\n"
"  var ayH=niceAxis(0,mx,3);\n"
"  ayH.map=function(v){ return 100-(mx?v/mx*96:0); };\n"
"  axY('gyH','ylH',ayH,function(v){ return String(Math.round(v)); },'n');\n"
"  /* Osa X = odchylka v Hz. Dilky na hezkych hodnotach; nula (prumer okna) na\n"
"     ne padne sama, protoze `niceAxis` deli od nuly. */\n"
"  axX(null,'xlH',niceAxis(lo,hi,4),null,'Hz');\n"
"  $('stHist').textContent='N='+f.length;\n"
"  /* Rozsah uz je na ose X, tady zustava jen to, co z osy neplyne. */\n"
"  $('hWarn').textContent='bin '+((hi-lo)/NB).toFixed(6)+' Hz'\n"
"    +(sg?(', sigma '+sg.sd.toFixed(5)+' Hz (cervene = nad 2 sigma)'):'');\n"
"}\n"
"\n"
"function segset(id,attr,val){\n"
"  var bs=$(id).getElementsByTagName('button'),i,base;\n"
"  for(i=0;i<bs.length;i++){\n"
"    base=bs[i].getAttribute('data-base');\n"
"    if(base===null){ base=bs[i].className; bs[i].setAttribute('data-base',base); }\n"
"    bs[i].className=(bs[i].getAttribute(attr)===String(val))?(base?base+' on':'on'):base;\n"
"  }\n"
"}\n"
/* 🔴 Oznaci headline jako ZASTARALY. Bez tohohle zustane pri vypadku spojeni
   velke cislo svitit jako platne mereni (render() se uz nezavola) — a stara
   hodnota tvarici se jako aktualni je u pristroje horsi nez zadna.
   Zrcadli chovani displeje, ktery pri `g_freq_stale` kmitocet ztlumi. */
"var STALE_AFTER_S = 5;   /* ~5 zmeskanych pollu (1 Hz) */\n"
"function setStale(on){\n"
"  var e=$('freq'), h=$('hero'), t=$('staleTag');\n"
"  if(on){ e.setAttribute('data-stale','1'); h.setAttribute('data-stale','1');\n"
"          t.setAttribute('data-on','1'); }\n"
"  else  { e.removeAttribute('data-stale'); h.removeAttribute('data-stale');\n"
"          t.removeAttribute('data-on'); }\n"
"}\n"
"function poll(){\n"
"  fetch('/api/state').then(function(r){ if(!r.ok) throw new Error('HTTP '+r.status); return r.json(); })\n"
"  /* !! render() ma VLASTNI catch (F-0081): kdyby byl ve spolecnem retezu,\n"
"     ohlasila by se chyba vykreslovani jako chyba SITE - tedy diagnoza\n"
"     misto pozorovani (L-0011), a hledalo by se to na siti. */\n"
"  .then(function(st){ try{ render(st); }catch(e){ renderFail(e); } })\n"
"  .catch(function(e){\n"
"    var cm7=(String(e&&e.message)==='HTTP 503'); /* 503 = CM4 zije a odpovida, ale CM7 nepublikuje data (TODO #250) */\n"
"    pill('dLink','tLink',cm7?'CM7 STOJI':'NEODPOVIDA','bad'); $('lastUpd').textContent=cm7?'CM7 nepublikuje data':'spojeni selhalo';\n"
"    setStale(1);\n"
"  });\n"
"}\n"
"setInterval(function(){\n"
"  if(!lastOk) return;\n"
"  var a=Math.round((Date.now()-lastOk)/1000);\n"
"  $('lastUpd').textContent=a<2?'aktualni':('pred '+a+' s');\n"
"  /* Pojistka na TICHY vypadek: SSE stream muze prestat tect, aniz by `fetch`\n"
"     selhal (zadny `catch`). Stari dat je jediny spolehlivy signal. */\n"
"  if(a>=STALE_AFTER_S) setStale(1);\n"
"},1000);\n"
"\n"
"function wire(id,attr,fn){\n"
"  $(id).addEventListener('click',function(e){\n"
"    var t=e.target; if(t.tagName!=='BUTTON') return;\n"
"    var v=t.getAttribute(attr); if(v!==null) fn(v);\n"
"  });\n"
"}\n"
"/* v12 (#5): sky plot z /api/sats (stred=zenit, azimut 0=sever nahoru). */\n"
"function drawSky(d){\n"
"  var g=$('skg'); while(g.firstChild) g.removeChild(g.firstChild);\n"
"  if(!d||!d.s) return; var CC='GREC',i;\n"
"  for(i=0;i<d.s.length;i++){ var s=d.s[i], prn=s[0], el=s[1], az=s[2], cn=s[3], co=s[4];\n"
"    var r=92*(90-el)/90; if(r<0)r=0; var a=az*Math.PI/180, x=r*Math.sin(a), y=-r*Math.cos(a);\n"
"    var col=cn>=40?'var(--ok)':(cn>=25?'var(--warn)':'var(--bad)');\n"
"    var c=document.createElementNS(SVGNS,'circle');\n"
"    c.setAttribute('cx',x.toFixed(1)); c.setAttribute('cy',y.toFixed(1));\n"
"    c.setAttribute('r',cn>0?5:3); c.setAttribute('fill',cn>0?col:'var(--dim)');\n"
"    c.setAttribute('stroke','var(--pnl)'); c.setAttribute('stroke-width','0.6'); g.appendChild(c);\n"
"    var t=document.createElementNS(SVGNS,'text'); t.setAttribute('x',x.toFixed(1));\n"
"    t.setAttribute('y',(y-7).toFixed(1)); t.setAttribute('class','skp');\n"
"    t.textContent=(CC.charAt(co)||'G')+prn; g.appendChild(t); }\n"
"}\n"
"function pollSats(){ fetch('/api/sats').then(function(r){return r.json();})\n"
"  .then(function(d){ SAT=d; drawSky(d); if(zoom==='gps') drawZoom(); }).catch(function(){}); }\n"
"\n"
"/* v12/v13 (#6): dlouha historie (24h/7d/30d) z W25Q datalogu pres /api/log.\n"
" * !! Jedna odpoved se vejde do ~48 bodu (strop `bodybuf` na CM4), takze pro delsi\n"
" * radu se posklada z VICE DAVEK pomoci `from` (posun v zaznamech od nejnovejsiho).\n"
" * Davky jdou po sobe, ne soubezne - datalog kanal je jen jeden (jinak 503). */\n"
"var DLCHUNKS=4, DLN=48;\n"
"function fetchLog(w){\n"
"  var acc={t:[],f:[],o:[],b:[],vc:[],vbat:[],lo:[],hi:[]}, meta=null;\n"
"  $('dlNote').textContent='nacitam historii z datalogu (W25Q)...';\n"
"  function chunk(k){\n"
"    if(dlWin!==w) return;                        /* uzivatel mezitim prepnul okno */\n"
"    var step=Math.max(1,Math.floor(w/(DLCHUNKS*DLN*10)));\n"
"    /* !! Server dava kazdemu bodu krok win/(n*10), takze mu patri CTVRTINA okna (jedna davka\n"
"       = 1/DLCHUNKS okna); s celym `win` kryla kazda davka cele okno a sesite davky se prekryvaly. */\n"
"    fetch('/api/log?win='+Math.floor(w/DLCHUNKS)+'&n='+DLN+'&from='+(k*DLN*step))\n"
"    .then(function(r){ if(!r.ok) throw new Error('HTTP '+r.status); return r.json(); })\n"
"    .then(function(d){\n"
"      if(dlWin!==w) return;\n"
"      if(!meta) meta=d;\n"
"      var P=d.p||[], i;\n"
"      for(i=0;i<P.length;i++){ var p=P[i];\n"
"        acc.t.push(p[0]); acc.f.push(p[1]); acc.o.push(p[2]); acc.b.push(p[3]);\n"
"        acc.vc.push(p[4]); acc.vbat.push(p[5]);\n"
"        acc.lo.push(p.length>7?p[7]:null); acc.hi.push(p.length>8?p[8]:null); }\n"
"      $('dlNote').textContent='nacitam historii... '+acc.t.length+' bodu';\n"
"      if(P.length>=DLN && k+1<DLCHUNKS) chunk(k+1); else done();\n"
"    }).catch(function(e){\n"
"      if(acc.t.length) done();                   /* co doslo, to zobraz */\n"
"      else { $('dlNote').textContent='historie se nenacetla: '+e\n"
"        +' - bezi datalog? (CM7 odpovida pres IPC)'; DL=null; }\n"
"    });\n"
"  }\n"
"  function done(){ finishLog(w,acc,meta); }\n"
"  chunk(0);\n"
"}\n"
"function finishLog(w,acc,d){\n"
"  (function(){\n"
"    var D={t:[],f:[],o:[],b:[],vc:[],vbat:[],lo:[],hi:[]}, P=acc.t.length, i;\n"
"    /* Davky chodi od NEJNOVEJSIHO; graf chce nejstarsi vlevo -> otoc. */\n"
"    for(i=P-1;i>=0;i--){\n"
"      D.t.push(acc.t[i]); D.f.push(acc.f[i]); D.o.push(acc.o[i]); D.b.push(acc.b[i]);\n"
"      D.vc.push(acc.vc[i]); D.vbat.push(acc.vbat[i]);\n"
"      D.lo.push(acc.lo[i]); D.hi.push(acc.hi[i]); }\n"
"    if(!P){ DL=null;\n"
"      $('dlNote').textContent='Datalog je zatim prazdny - zapni ho (okno Datalog / UART datalog on) '\n"
"        +'a nech pristroj bezet; zaznam se uklada kazdych 10 s.';\n"
"      drawAll(); return; }\n"
"    DL=D;\n"
"    /* !! Hlasi se SKUTECNE pokryty rozsah z casovych znacek, ne pozadovane okno:\n"
"     * kdyz log jeste nema tolik historie, CM7 zmensi krok a vrati vse, co ma -\n"
"     * napsat sem '30 dni' by bylo lzive. t=0 => RTC tehdy nebyl srovnany z GPS. */\n"
"    var span0=D.t[0], span1=D.t[D.t.length-1], msg;\n"
"    if(span0>0&&span1>span0) msg='historie '+dur(span1-span0)+' ('+P+' bodu, krok '\n"
"      +dur((span1-span0)/Math.max(1,P-1))+')';\n"
"    else msg='historie: '+P+' bodu (bez casovych znacek - RTC nebyl srovnany z GPS)';\n"
"    if(span0>0&&span1-span0<w*0.9) msg+=' - v logu zatim neni celych '+dur(w);\n"
"    /* Obalka: pasmo min-max v bucketu. Kdyz se cetl jen PODVZOREK, MUSI to byt\n"
"     * videt - obalka z casti zaznamu neni skutecne minimum a maximum. */\n"
"    if(d&&d.scanned) msg+=' | obalka z '+d.scanned+' zaznamu'\n"
"      +(d.full_env?' (uplna)':' (PODVZOREK - skutecne extremy mohou byt vetsi)');\n"
"    $('dlNote').textContent=msg+'. Z '+((d&&d.total)||0)+' zaznamu. Kmitocet null = tehdy nebyl '\n"
"      +'FPGA link. (Napajeni 12/5/VREF a MCU/FPGA teploty datalog neuklada.)';\n"
"    drawAll(); if(zoom) drawZoom();\n"
"  })();\n"
"}\n"
"\n"
"/* v12 (#6): export zobrazenych dat do CSV (bez backslashe kvuli SPA literalu). */\n"
"function exportCsv(){\n"
"  var NL=String.fromCharCode(10), rows=[], i;\n"
"  function q(v){ return (v===null||v===undefined)?'':v; }\n"
"  if(DL){ rows.push('t_unix;freq_Hz;ocxo_C;deska_C;vc_mV;vbat_mV');\n"
"    for(i=0;i<DL.t.length;i++) rows.push(DL.t[i]+';'+q(DL.f[i])+';'+q(DL.o[i])+';'+q(DL.b[i])+';'+q(DL.vc[i])+';'+q(DL.vbat[i])); }\n"
"  else { rows.push('sample;t_unix;freq_Hz'); for(i=0;i<M.f.length;i++) rows.push(i+';'+Math.round(M.t[i])+';'+q(M.f[i])); }\n"
"  var blob=new Blob([rows.join(NL)],{type:'text/csv'});\n"
"  var a=document.createElement('a'); a.href=URL.createObjectURL(blob);\n"
"  a.download=DL?'gpsdo_historie.csv':'gpsdo_mereni.csv'; document.body.appendChild(a); a.click();\n"
"  document.body.removeChild(a); setTimeout(function(){ URL.revokeObjectURL(a.href); },1000);\n"
"}\n"
"\n"
/* v17: trvaly zaznamnik chyb (okno CHYBY na displeji), pres /api/errlog.
 * !! Kazdy zaznam uz nese HOTOVOU vetu z CM7 (errlog_fmt_detail) - web NEZNA
 * vyznam cisel pro jednotlive druhy udalosti (byl by to duplikat znalosti,
 * ktera uz jednou zije na CM7, a casem by se rozesla). Barva se domysli jen
 * z druhu udalosti (k), stejna trojice jako pouziva displej: CRASH cervene,
 * BOOT/NASTAV ztlumene, jinak amber. */
"var errFrom=0, ERRN=20;\n"
"var EKNAME={1:'BOOT',2:'CRASH',3:'I2C',4:'UART',5:'SENZOR',6:'FPGA',7:'REF',8:'ULOZ',9:'GPIO',10:'SIT',11:'NASTAV',12:'GPS!',13:'TDC',14:'REFRST'};\n"
"function ekName(k){ return EKNAME[k]||'?'; }\n"
"function ekClass(k){ return k===2?'bad':((k===1||k===11)?'dim':'warn'); }\n"
"function durBeh(s){\n"
"  s=Math.floor(s); var h=Math.floor(s/3600), m=Math.floor(s/60)%60, ss=s%60;\n"
"  if(h>0) return h+'h'+(m<10?'0':'')+m+'m';\n"
"  if(m>0) return m+'m'+(ss<10?'0':'')+ss+'s';\n"
"  return s+'s';\n"
"}\n"
"/* F-0324: text ze serveru do innerHTML jen escapovany (dnes konstanty, ale nesmi z toho byt ulozeny XSS). */\n"
"function hesc(s){ return String(s).split('&').join('&amp;').split('<').join('&lt;').split('>').join('&gt;'); }\n"
"function renderErrlog(d){\n"
"  var e=d.e||[], i, h='<div class=erow data-hd=1><u>BEH</u><u>DRUH</u><u>DETAIL</u><u></u></div>';\n"
"  for(i=0;i<e.length;i++){\n"
"    var r=e[i];\n"
"    h+='<div class=erow><u>'+durBeh(r.u)+'</u><b data-k='+ekClass(r.k)+'>'+ekName(r.k)+'</b>'\n"
"      +'<span>'+hesc(r.x)+'</span><em>'+(r.r?('x'+(r.r+1)):'')+'</em></div>';\n"
"  }\n"
"  $('errBody').innerHTML=e.length?h:'<div class=erow>Zatim zadna chyba - to je dobra zprava.</div>';\n"
"  $('stErr').textContent=d.total+' zaznamu'+(d.dropped?(', ring zahodil '+d.dropped):'');\n"
"  $('errNote').textContent='Zobrazeno '+e.length+' z '+d.total+' zaznamu, od pozice '+errFrom+'.'\n"
"    +(d.dropped?(' Ring zahodil '+d.dropped+' (log byl plny).'):'');\n"
"}\n"
"function fetchErrlog(from){\n"
"  errFrom=from<0?0:from;\n"
"  fetch('/api/errlog?n='+ERRN+'&from='+errFrom)\n"
"  .then(function(r){ if(!r.ok) throw new Error('HTTP '+r.status); return r.json(); })\n"
"  .then(renderErrlog)\n"
"  .catch(function(e){ $('errNote').textContent='zaznamnik chyb se nenacetl: '+e; });\n"
"}\n"
"\n"
"/* v12 (#3): SSE push s automatickym fallbackem na 1 Hz poll. */\n"
"function startStream(){\n"
"  var es=null, fell=0;\n"
"  function fb(){ if(fell) return; fell=1; streaming=0; if(es) es.close(); if(!pollTimer) pollTimer=setInterval(poll,1000); }\n"
"  if(!window.EventSource){ fb(); return; }\n"
"  try{ es=new EventSource('/api/stream'); }catch(e){ fb(); return; }\n"
"  es.onopen=function(){ streaming=1; if(pollTimer){ clearInterval(pollTimer); pollTimer=0; } };\n"
"  es.onmessage=function(ev){ try{ render(JSON.parse(ev.data)); }catch(e){ renderFail(e); } };\n"
"  es.onerror=function(){ if(es.readyState===2) fb(); };\n"
"  setTimeout(function(){ if(!streaming) fb(); },4000);\n"
"}\n"
"\n"
"/* v12 (#1): ovladani MATH / LIMITY / NULL / CAS pres SCPI (stejna cesta jako konzole). */\n"
"function fnum(id){ var v=parseFloat($(id).value); return isFinite(v)?v:null; }\n"
"$('bMath').addEventListener('click',function(){ var m=fnum('mM'), b=fnum('mB');\n"
"  if(m!==null) scon('CALC:MATH:M '+m); if(b!==null) scon('CALC:MATH:B '+b);\n"
"  cmd('CALC:MATH:STAT '+(mathEn?'OFF':'ON')); });\n"
"$('bNull').addEventListener('click',function(){ cmd('CALC:NULL:ACQ'); });\n"
"$('bNullOff').addEventListener('click',function(){ cmd('CALC:NULL:STAT OFF'); });\n"
"$('bLim').addEventListener('click',function(){ var lo=fnum('mLo'), hi=fnum('mHi');\n"
"  if(lo!==null) scon('CALC:LIM:LOW '+lo); if(hi!==null) scon('CALC:LIM:UPP '+hi);\n"
"  cmd('CALC:LIM:STAT '+(limEn?'OFF':'ON')); });\n"
"$('bRtc').addEventListener('click',function(){ var d=$('rD').value.trim(), t=$('rT').value.trim();\n"
"  if(d) scon('SYST:DATE '+d); if(t) scon('SYST:TIME '+t);\n"
"  say('rmsg','cas odeslan (uplatni se jen bez GPS fixu)','ok'); });\n"
"$('bCsv').addEventListener('click',exportCsv);\n"
"$('bErrNewer').addEventListener('click',function(){ fetchErrlog(Math.max(0,errFrom-ERRN)); });\n"
"$('bErrOlder').addEventListener('click',function(){ fetchErrlog(errFrom+ERRN); });\n"
"$('bFreeze').addEventListener('click',freezeToggle);\n"
"wire('segTheme','data-t',function(v){ theme=v; themeApply(); saveUi(); });\n"
"\n"
"wire('segRun','data-r',function(v){ cmd(v==='1'?'INIT':'ABOR'); });\n"
"wire('segGate','data-g',function(v){ cmd('SENS:FREQ:GATE '+GATE[+v]); });\n"
"wire('segChan','data-c',function(v){ cmd('SENS:FREQ:CHAN '+v); });\n"
"wire('segDual','data-k',function(v){ cmd('SENS:FREQ:DUAL '+v); });   /* v0.45.23: merit OBA kanaly (jinak FPGA nemereny kanal potlaci) */\n"
"wire('segWin','data-w',function(v){ var w=+v; segset('segWin','data-w',w);\n"
"  if(w!==(dlWin>0?dlWin:win)) freezeDrop('zmenilo se okno grafu');\n"
"  if(w>3600){ dlWin=w; fetchLog(w); }\n"
"  else { win=w; DL=null; dlWin=0; $('dlNote').textContent=''; drawAll(); if(zoom) drawZoom(); }\n"
"  saveUi(); });\n"
"wire('segStat','data-s',function(v){ statPer=+v; segset('segStat','data-s',statPer); drawStats(); saveUi(); });\n"
"function setMetric(v){ metric=v; segset('segMet','data-m',v); segset('segMet2','data-m',v); drawStab(); if(zoom) drawZoom(); saveUi(); }\n"
"wire('segMet','data-m',setMetric); wire('segMet2','data-m',setMetric);\n"
"wire('segGp','data-p',function(v){ gpSel=+v; segset('segGp','data-p',gpSel); drawAll(); if(zoom) drawZoom(); });\n"
"function setDen(v){ aDen=+v; segset('segDen','data-d',v); segset('segDen2','data-d',v); drawStab(); if(zoom) drawZoom(); saveUi(); }\n"
"wire('segDen','data-d',setDen); wire('segDen2','data-d',setDen);\n"
"wire('segMul','data-x',function(v){ devMul=+v; segset('segMul','data-x',devMul); drawDev(); saveUi(); });\n"
"$('bNul').addEventListener('click',function(){\n"
"  if(LAST&&LAST.freq_hz!==null&&LAST.freq_hz!==undefined){ devF0=LAST.freq_hz; drawDev(); }\n"
"});\n"
"$('bLogin').addEventListener('click',login);\n"
"$('bSend').addEventListener('click',function(){ var l=$('c').value.trim(); if(l) scon(l); });\n"
"$('bClr').addEventListener('click',function(){ $('log').innerHTML=''; });\n"
"$('c').addEventListener('keydown',function(e){ if(e.key==='Enter'){ var l=$('c').value.trim(); if(l) scon(l); } });\n"
"$('p').addEventListener('keydown',function(e){ if(e.key==='Enter') login(); });\n"
"$('nom').addEventListener('change',function(){\n"
"  var v=parseFloat($('nom').value); nom=(isFinite(v)&&v>0)?v:null; nomAuto=0; drawStab();\n"
"});\n"
"$('bNom').addEventListener('click',function(){\n"
"  if(!M.f.length) return;\n"
"  var m=0,i; for(i=0;i<M.f.length;i++) m+=M.f[i];\n"
"  nom=m/M.f.length; nomAuto=0; $('nom').value=nom.toFixed(5); drawStab();\n"
"});\n"
"\n"
"/* klik na kterykoli graf -> detailni okno */\n"
"var cws=document.querySelectorAll('[data-z]');\n"
"for(var q=0;q<cws.length;q++)\n"
"  cws[q].addEventListener('click',function(){ openZoom(this.getAttribute('data-z')); });\n"
"$('dX').addEventListener('click',closeZoom);\n"
"$('dAdRst').addEventListener('click',function(){\n"
"  var b=$('dAdRst'), z=zoom; b.disabled=true;\n"
"  function done(msg){ b.textContent=msg; setTimeout(function(){ b.disabled=false; if(zoom) drawZoom(); },2500); }\n"
"  /* Firmware vynuluje Allan + histogram + trend (stejne jako RESET na displeji); web si k tomu vycisti\n"
"     vlastni rady: u Allanu radu mereni M, u trendu kmitoctu historii grafu H.f. */\n"
"  post('CALC:AVER:CLE').then(function(t){ t=t.trim();\n"
"    if(isErr(t)){\n"
"      /* -203 = zapis zamcen: bud je vzdalene ovladani na pristroji VYPNUTE, nebo chybi/je spatne prihlaseni */\n"
"      done(webCtl?'PRIHLAS SE V PANELU OVLADANI':'ZAKAZANO: ZAPNI OVLADANI NA PRISTROJI'); return; }\n"
"    if(z==='freq'){ H.f.length=0; DL=null; }\n"
"    else { mClear(); mWhy=''; FWS=null; lastAdev=null; setTimeout(pollStab,600); }\n"
"    done('VYNULOVANO'); if(zoom) drawZoom();\n"
"  }).catch(function(){ done('CHYBA SPOJENI'); });\n"
"});\n"
"$('ovl').addEventListener('click',function(e){ if(e.target===$('ovl')) closeZoom(); });\n"
"document.addEventListener('keydown',function(e){ if(e.key==='Escape') closeZoom(); });\n"
"\n"
"/* Tlacitko v hlavicce jen CYKLUJE tyz stav, ktery ma segmentovy prepinac\n"
"   (F-0084) - zadny vlastni klic, zadna vlastni funkce. `THO` bylo navic kopii\n"
"   `THEMES`, takze zmizelo taky. */\n"
"$('bTheme').addEventListener('click',function(){\n"
"  theme=THEMES[(THEMES.indexOf(theme)+1)%THEMES.length];\n"
"  themeApply(); saveUi();\n"
"});\n"
"/* Migrace po F-0084: stary klic `gt` se precte naposledy (kdyz jeste neni\n"
"   `gpref`) a smaze - jinak by zustal lezet navzdy a pletl se do toho\n"
"   pri pristim cteni. Tentyz uklid jako u hesla, viz L-0037. */\n"
"try{ var lgt=localStorage.getItem('gt');\n"
"  if(lgt){ if(!localStorage.getItem('gpref')&&THEMES.indexOf(lgt)>=0) theme=lgt;\n"
"    localStorage.removeItem('gt'); } }catch(e){}\n"
"$('ip').textContent=location.host;\n"
"$('u').value=localStorage.getItem('gu')||'admin';\n"
"/* Uklid po starsi verzi (F-0082): heslo, ktere tam nechala, by jinak v\n"
"   localStorage zustalo lezet navzdy - a to prave u lidi, kteri web uz\n"
"   pouzivali. Maze se bez ohledu na to, jestli je prave prihlaseno. */\n"
"try{ if(localStorage.getItem('gp')!==null){ localStorage.removeItem('gp');\n"
"  say('amsg','Heslo se nove uklada jen do zavreni zalozky - prihlas se znovu.',''); } }catch(e){}\n"
"loadUi();   /* MUSI byt pred segset(): ten kresli stav podle promennych */\n"
"segset('segWin','data-w',dlWin>0?dlWin:win);\n"
"segset('segStat','data-s',statPer);\n"
"segset('segMet','data-m',metric); segset('segMet2','data-m',metric);\n"
"segset('segGp','data-p',gpSel);\n"
"segset('segDen','data-d',aDen); segset('segDen2','data-d',aDen);\n"
"segset('segMul','data-x',devMul);\n"
"themeApply();     /* paleta driv nez prvni render, at stranka neproblikne */\n"
"freezeApply();    /* obnovena reference se musi hned objevit pod krivkami */\n"
"if(dlWin>0) fetchLog(dlWin);   /* obnovene dlouhe okno se musi dotahnout z logu */\n"
"hovInit();                                 /* odecet pod kurzorem nad grafy */\n"
"loadM();                                   /* historie mereni pres F5 (kdyz je mezera mala) */\n"
"setInterval(saveM,15000);                  /* periodicky, at prezije i pad zalozky */\n"
"window.addEventListener('beforeunload',saveM);\n"
"poll(); startStream(); pollSats(); setInterval(pollSats,3000); fetchErrlog(0);\n"
"pollStab(); setInterval(function(){ pollStab(); drawStab(); if(zoom) drawZoom(); },2000);\n"
"</script></body></html>\n";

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

/* ── Cache SPA: stranka ma ~62 kB a bez toho se tahla pri KAZDEM reloadu. ──────
 * ETag = cas prekladu TOHOTO souboru: zmeni se prave tehdy, kdyz se zmenila SPA
 * (jiny soubor se prelozi bez dopadu sem), takze po flashi prohlizec spolehlive
 * natahne novou verzi a jinak dostane 304. Verze firmwaru by nestacila — behem
 * vyvoje se SPA meni bez bumpu verze a prohlizec by drzel starou stranku. */
static const char SPA_ETAG[] = "\"" __DATE__ __TIME__ "\"";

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
    /* `no-cache` (ne `no-store`): prohlizec smi mit kopii, ale MUSI se zeptat —
     * odpoved je pak levny 304 misto 62 kB. */
    int hn = snprintf(c->hdr, sizeof c->hdr,
        "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: %u\r\n"
        "ETag: %s\r\nCache-Control: no-cache\r\nConnection: close\r\n\r\n",
        (unsigned)(sizeof(SPA_HTML) - 1u), SPA_ETAG);
    hdr_set(c, hn);
    c->body_ptr = SPA_HTML; c->body_len = sizeof(SPA_HTML) - 1u; c->body_sent = 0;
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
        g_ipc.errlog.req_from  = (uint32_t)from;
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
