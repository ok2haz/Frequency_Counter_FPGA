/**
  ******************************************************************************
  * @file    scpi_tcp.c
  * @brief   SCPI server na TCP portu 5025 (F6 / W3) — raw lwIP API, NO_SYS=1.
  *
  * Stejne SCPI jadro jako USB (`scpi.c`, `scpi_process_ctx`) — jen jiny transport.
  * Zadna vlastni prikazova sada, viz WEB_UI_PLAN.md §2 ("SCPI jako jedina ovladaci
  * plocha"). Kazde spojeni ma VLASTNI `scpi_ctx_t` (chybova fronta + status registry
  * per session, presne proto existuje).
  *
  * ⚠️ Zdroj dat je CTEN ZNOVU pro kazdy prikaz (`ipc_cm4_read` + `ipc_scpi_src_from_snap`),
  * ne jednou pri prijeti spojeni — snapshot se meni ~2 Hz na CM7 a klient muze poslat
  * prikazy s odstupem minut. `set_cfg` se prirazuje jen kdyz `snap.web_ctrl_en` neni 0
  * (1 i 2 — heslo 5025 nezna; okno PRISTUP na CM7, W0); jinak zustane NULL a parser SET
  * odmitne kodem -203 (`ctrl_locked`, viz `WEB_UI_PLAN.md` W3).
  * F-0316: radek, ktery vypada jako HTTP (prohlizec / cizi webova stranka), spojeni zrusi
  * (`line_is_http`), takze se telo takoveho pozadavku nikdy neprovede.
  *
  * ⚠️ `read_log` je zamerne NULL (MMEM:DATA? pres TCP jeste nejde — chce IPC okno
  * pro cteni datalogu, #26, odlozeno). Parser to hlasi cistou SCPI chybou, ne padem.
  ******************************************************************************
  */
#include "scpi_tcp.h"

#include "lwip/tcp.h"
#include <string.h>

/* Relativni cesta - regen CM4/.cproject bere -I../../CM7/Core/Inc pri
 * KAZDE regeneraci (viz CUBEMX_CHECKLIST.md); nezavisi na te -I ceste. */
#include "../../../CM7/Core/Inc/scpi.h"
#include "ipc_cm4.h"
#include "main.h"          /* HAL_GetTick */

#define SCPI_TCP_PORT       5025u
#define SCPI_TCP_MAX_CONN   4u      /* soubezna spojeni; MEMP_NUM_TCP_PCB=10 ma rezervu */
#define SCPI_TCP_RXLINE_MAX 96u     /* stejny rad jako UART RX_BUF_SIZE — jeden prikaz/radek */
#define SCPI_TCP_TXBUF_MAX  200u    /* SCPI odpovedi jsou kratke (stejny rad jako `scpi ipc` 160 B) */

typedef struct {
    struct tcp_pcb *pcb;    /* NULL = slot volny */
    scpi_ctx_t ctx;
    char     rxbuf[SCPI_TCP_RXLINE_MAX];
    uint16_t rxlen;
    uint8_t  drop;         /* radek pretekl -> zahazuj AZ DO konce radku */
    uint32_t last_ms;      /* posledni aktivita -> timeout necinneho spojeni */
} scpi_conn_t;

/* Staticky pool — ZADNY malloc/mem_malloc navic mimo to, co uz lwIP dela pro pbuf/pcb.
 * CM4 nema heap rezervu na dynamickou alokaci per-spojeni. */
static scpi_conn_t s_conn[SCPI_TCP_MAX_CONN];
/* Vytizeni poolu (STATUS #307): plni on_accept, cte scpi_tcp_stats (-> /api/state `conn`). */
static uint32_t s_rej;
static uint8_t  s_peak;
static uint32_t s_http_abort;   /* F-0316: spojeni zrusena, protoze poslala HTTP (cizi webova stranka / prohlizec) */

static scpi_conn_t *conn_alloc(void)
{
    for (unsigned i = 0; i < SCPI_TCP_MAX_CONN; i++)
        if (s_conn[i].pcb == NULL) return &s_conn[i];
    return NULL;
}

static void conn_free(scpi_conn_t *c)
{
    c->pcb = NULL;
    c->rxlen = 0;
    c->drop = 0;
}

/* 🔴 Odregistrace VSECH callbacku pred uvolnenim slotu — tentyz duvod jako
 * v `httpd_min.c` (audit F-0057): `tcp_close` pcb nezrusi, necha ho v aktivnim
 * seznamu i s `callback_arg`, a slot uz je pritom volny pro dalsiho klienta.
 * Tady se `tcp_arg`/`tcp_recv` odregistrovaly uz drive, `tcp_err`/`tcp_poll` ne. */
static void conn_detach(struct tcp_pcb *pcb)
{
    tcp_arg(pcb, NULL);
    tcp_recv(pcb, NULL);
    tcp_err(pcb, NULL);
    tcp_poll(pcb, NULL, 0);
}

/* F-0316: ochrana protokolu. Prohlizec umi poslat na libovolny port HTTP pozadavek (`fetch('http://<IP>:5025/', {method:'POST',
 * body:'ABOR\n'})` z cizi stranky), radkovy parser by hlavicky odmitl chybami a TELO PROVEDL jako prikaz. Radek, ktery vypada
 * jako zacatek HTTP pozadavku nebo jeho hlavicka, proto spojeni okamzite zrusi -- driv nez prijde telo. Zadny prikaz SCPI
 * takhle nezacina (hlavicky SCPI nemaji mezeru pred parametrem ani pomlcku ve slove). */
static int line_is_http(const char *s)
{
    static const char *const M[] = {"GET ", "POST ", "PUT ", "HEAD ", "OPTIONS ", "DELETE ", "PATCH ", "CONNECT ", "TRACE "};
    for (unsigned i = 0; i < sizeof M / sizeof M[0]; i++)
        if (strncmp(s, M[i], strlen(M[i])) == 0) return 1;
    if (strstr(s, "HTTP/1.") != NULL) return 1;
    const char *h = "host:";                        /* hlavicka Host bez ohledu na velikost pismen */
    unsigned k = 0;
    while (h[k] && (s[k] | 0x20) == h[k]) k++;
    return h[k] == '\0';
}

/* Zpracuje jeden radek (uz bez LF/CR) a odesle odpoved. Cte snapshot ZNOVU pro
 * kazdy prikaz — viz komentar u souboru. */
static void process_line(scpi_conn_t *c)
{
    scpi_src_t src;
    ipc_snapshot_t snap;
    int have = ipc_cm4_ready() && ipc_cm4_cm7_alive(HAL_GetTick()) && ipc_cm4_read(&snap);

    if (have) {
        ipc_scpi_src_from_snap(&src, &snap);
    } else {
        memset(&src, 0, sizeof src);   /* vse neplatne -> SCPI NaN, ne pad ani stara data */
    }
    src.read_log = NULL;                                          /* #26, odlozeno */
    src.set_cfg  = (have && snap.web_ctrl_en) ? ipc_scpi_set_cfg : NULL;
    /* ⚠️ Zakazane ovladani je OCHRANA, ne chybejici data -> `-203` misto -230.
     * TCP 5025 nema Basic Auth (VISA raw socket nezna HTTP hlavicky), takze tu
     * rozhoduje jen `web_ctrl_en` — viz CLAUDE.md. */
    src.ctrl_locked = (have && src.set_cfg == NULL) ? 1u : 0u;   /* bez snapshotu je to -230, ne ochrana */

    static char txbuf[SCPI_TCP_TXBUF_MAX];
    size_t n = scpi_process_ctx(&c->ctx, &src, c->rxbuf, txbuf, sizeof(txbuf) - 2u);
    if (n == 0) return;                          /* akce bez odpovedi (*RST apod.) */

    txbuf[n++] = '\r'; txbuf[n++] = '\n';         /* SCPI-99 socket transport konvence */

    if (c->pcb != NULL && tcp_sndbuf(c->pcb) >= n) {
        /* TCP_WRITE_FLAG_COPY: `txbuf` je jen jeden static buffer sdileny vsemi
         * spojenimi (bezpecne — NO_SYS=1, vse na jednom „vlakne"), lwIP si musi
         * obsah zkopirovat driv, nez ho pretezeme dalsim prikazem. */
        if (tcp_write(c->pcb, txbuf, (u16_t)n, TCP_WRITE_FLAG_COPY) == ERR_OK) {
            tcp_output(c->pcb);
        }
        /* ⚠️ Zadne oseteni ERR_MEM/kratkeho sndbuf: TCP_SND_BUF = 4*MSS (~5,8 kB,
         * viz lwipopts.h) je o rady vetsi nez SCPI_TCP_TXBUF_MAX, takze zamitnuti
         * zapisu by znamenalo rozbite spojeni, ne normalni provoz — nestoji za
         * frontu/retry mechanismus, ktery by W4 (velke HTTP odpovedi) uz potrebuje. */
    }
}

static err_t on_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    scpi_conn_t *c = (scpi_conn_t *)arg;

    /* ⚠️ Stejna kontrola jako v `on_poll` — tahle obsluha ji nemela (audit F-0062),
     * a po F-0057 je potreba i test `c->pcb != pcb` (pozdni callback zavreneho pcb). */
    if (c == NULL) { tcp_arg(pcb, NULL); tcp_abort(pcb); if (p != NULL) pbuf_free(p); return ERR_ABRT; }
    if (c->pcb != pcb) { if (p != NULL) pbuf_free(p); tcp_arg(pcb, NULL); tcp_abort(pcb); return ERR_ABRT; }

    if (p == NULL) {                              /* protejsek zavrel spojeni */
        conn_free(c);
        conn_detach(pcb);
        (void)tcp_close(pcb);                     /* ERR_MEM si lwIP dozavre sam */
        return ERR_OK;
    }
    if (err != ERR_OK) { pbuf_free(p); return err; }

    tcp_recved(pcb, p->tot_len);
    c->last_ms = HAL_GetTick();

    for (struct pbuf *q = p; q != NULL; q = q->next) {
        const char *d = (const char *)q->payload;
        for (u16_t i = 0; i < q->len; i++) {
            char ch = d[i];
            if (ch == '\n' || ch == '\r') {
                /* Konec radku ruzi zahazovani AZ TADY — teprve ted zacina novy prikaz. */
                if (c->drop) { c->drop = 0; c->rxlen = 0; }
                else if (c->rxlen > 0) {
                    c->rxbuf[c->rxlen] = '\0';
                    if (line_is_http(c->rxbuf)) {        /* F-0316: HTTP na 5025 -> spojeni pryc, zbytek dat se neprovede */
                        s_http_abort++;
                        conn_free(c);
                        conn_detach(pcb);
                        pbuf_free(p);
                        tcp_abort(pcb);
                        return ERR_ABRT;
                    }
                    process_line(c);
                    c->rxlen = 0;
                }
            } else if (c->drop) {
                /* uvnitr prilis dlouheho radku — zahazuj */
            } else if (c->rxlen < SCPI_TCP_RXLINE_MAX - 1u) {
                c->rxbuf[c->rxlen++] = ch;
            } else {
                /* 🔴 Radek delsi nez buffer se zahazuje CELY, az do konce radku.
                 * Do 2026-09-06 se tu jen nulovalo `rxlen`, takze se hned zacalo
                 * plnit znovu a OCAS prilis dlouheho radku se provedl jako prikaz:
                 * `<100 znaku smeti>SENS:FREQ:GATE 100\n` skutecne prestavilo
                 * branu. Komentar pritom uz tehdy tvrdil, ze se tomu brani —
                 * kod delal opak. */
                c->drop  = 1;
                c->rxlen = 0;
            }
        }
    }
    pbuf_free(p);
    return ERR_OK;
}

static void on_err(void *arg, err_t err)
{
    (void)err;
    /* PCB uz je v tuhle chvili od lwIP neplatny — jen uvolni slot. */
    if (arg != NULL) conn_free((scpi_conn_t *)arg);
}

/* Timeout necinneho spojeni. Bez nej drzi klient, ktery zmizel bez FIN (spadla
 * aplikace, vytazeny kabel, NAT zahodil stav), jeden ze CTYR slotu navzdy —
 * lwIP samo TCP keepalive nedela. VISA relace ale muze legitimne mlcet dlouho
 * mezi dotazy, takze je timeout velkorysy: 5 minut, ne sekundy. */
#define SCPI_TCP_IDLE_MS  300000u

static err_t on_poll(void *arg, struct tcp_pcb *pcb)
{
    scpi_conn_t *c = (scpi_conn_t *)arg;
    if (c == NULL) { tcp_abort(pcb); return ERR_ABRT; }
    if (c->pcb != pcb) { tcp_arg(pcb, NULL); tcp_abort(pcb); return ERR_ABRT; }   /* F-0057 */
    if ((uint32_t)(HAL_GetTick() - c->last_ms) < SCPI_TCP_IDLE_MS) return ERR_OK;
    conn_free(c);
    conn_detach(pcb); tcp_abort(pcb);
    return ERR_ABRT;
}

static err_t on_accept(void *arg, struct tcp_pcb *newpcb, err_t err)
{
    (void)arg;
    if (err != ERR_OK || newpcb == NULL) return ERR_VAL;

    scpi_conn_t *c = conn_alloc();
    if (c == NULL) {
        /* Strop soubeznych spojeni dosazen — slusne odmitni, nenechavej viset. */
        if (s_rej < 0xFFFFFFFFu) s_rej++;
        tcp_abort(newpcb);
        return ERR_ABRT;
    }
    c->pcb = newpcb;
    {   uint8_t u = 0u;                                   /* peak vcetne tohoto spojeni (pcb se priradilo vyse) */
        for (unsigned i = 0; i < SCPI_TCP_MAX_CONN; i++) if (s_conn[i].pcb != NULL) u++;
        if (u > s_peak) s_peak = u;
    }
    c->rxlen = 0;
    c->drop = 0;
    c->last_ms = HAL_GetTick();
    scpi_ctx_init(&c->ctx);

    tcp_arg(newpcb, c);
    tcp_recv(newpcb, on_recv);
    tcp_err(newpcb, on_err);
    tcp_poll(newpcb, on_poll, 8);      /* ~1x za sekundu staci */
    tcp_nagle_disable(newpcb);   /* kratke prikazy/odpovedi — latence pred propustnosti */
    return ERR_OK;
}

void scpi_tcp_stats(uint8_t *used, uint8_t *max, uint8_t *peak, uint32_t *rej)
{
    if (used) { uint8_t u = 0u; for (unsigned i = 0; i < SCPI_TCP_MAX_CONN; i++) if (s_conn[i].pcb != NULL) u++; *used = u; }
    if (max)  *max  = (uint8_t)SCPI_TCP_MAX_CONN;
    if (peak) *peak = s_peak;
    if (rej)  *rej  = s_rej;
}

uint32_t scpi_tcp_http_aborts(void) { return s_http_abort; }

void scpi_tcp_init(void)
{
    for (unsigned i = 0; i < SCPI_TCP_MAX_CONN; i++) s_conn[i].pcb = NULL;

    struct tcp_pcb *pcb = tcp_new();
    if (pcb == NULL) return;                       /* degradovane: bez PCB zadny server */
    if (tcp_bind(pcb, IP_ADDR_ANY, SCPI_TCP_PORT) != ERR_OK) { tcp_close(pcb); return; }

    struct tcp_pcb *lpcb = tcp_listen_with_backlog(pcb, SCPI_TCP_MAX_CONN);
    if (lpcb == NULL) { tcp_close(pcb); return; }
    tcp_accept(lpcb, on_accept);
}
