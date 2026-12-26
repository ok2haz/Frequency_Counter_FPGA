/**
  ******************************************************************************
  * @file    netsvc.c
  * @brief   Sitove sluzby CM4 (v0.45.55, IPC v34): telnet konzole, NTP server, InfluxDB (UDP), syslog (UDP),
  *          MQTT publikace (Home Assistant), staticka IP, cerna skrinka.
  * @details Vse je raw lwIP (NO_SYS=1), bez blokovani. Nastaveni cte z IPC bloku `netcfg` (CM7 ho drzi v syscfg),
  *          vysledky vraci do `netst`. Sluzby bezi z hlavni smycky: `netsvc_poll()` kazdou iteraci (~1 ms,
  *          most konzole), `netsvc_slow()` 5x/s (odesilani, MQTT automat, cerna skrinka).
  *          Staticka RAM sluzeb je ~3 kB (jeden sdileny scratch buffer pro vsechny odchozi zpravy: bare-metal,
  *          zadny souběh -- sluzby se v jednom ticku striduji).
  * @note    Telnet je NESIFROVANY a heslo jde sitem otevrene. Pouzivat jen v duveryhodne LAN.
  ******************************************************************************
  */
#include "netsvc.h"
#include "lwip_app.h"
#include "lwip/tcp.h"
#include "lwip/udp.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "ipc_cm4.h"
#include "eth.h"
#include "stm32h7xx_hal.h"
#include "../../../CM7/Core/Inc/gpsdo.h"
#include <string.h>

/* ── pomocne: seqlock cteni nastaveni a kotvy casu ─────────────────────────────────────────────────────────────────── */
static ipc_netcfg_t s_cfg;            /* posledni platna kopie nastaveni */
static uint8_t s_cfg_ok;              /* 1 = CM7 uz nastaveni publikoval */

static void cfg_refresh(void)
{
    for (int i = 0; i < 8; i++) {
        uint32_t g1 = g_ipc.netcfg.gen;
        if (g1 & 1u) continue;
        IPC_DMB();
        ipc_netcfg_t t;
        memcpy(&t, (const void *)&g_ipc.netcfg, sizeof t);
        IPC_DMB();
        if (g_ipc.netcfg.gen == g1) { if (g1 != 0u) { s_cfg = t; s_cfg_ok = 1u; } return; }
    }
}

/* UTC okamzik = kotva z CM7 + uplynuly cas podle TIM5 (1 MHz). 0 = kotva neplati (RTC nesrovnano / CM7 stoji > 2 s). */
static int time_now(uint32_t *u, uint32_t *f_us)
{
    ipc_time_t t;
    int ok = 0;
    for (int i = 0; i < 8 && !ok; i++) {
        uint32_t g1 = g_ipc.tm.gen;
        if (g1 & 1u) continue;
        IPC_DMB();
        memcpy(&t, (const void *)&g_ipc.tm, sizeof t);
        IPC_DMB();
        if (g_ipc.tm.gen == g1 && g1 != 0u) ok = 1;
    }
    if (!ok || !t.valid || !t.tim_ok) return 0;
    const uint32_t d = (uint32_t)(TIM5->CNT - t.tick_us);
    if (d > 2000000u) return 0;
    int64_t us = (int64_t)t.frac_us + (int64_t)d + (int64_t)s_cfg.ntp_offset_ms * 1000;
    int64_t sec = (int64_t)t.unix_s;
    while (us >= 1000000) { us -= 1000000; sec++; }
    while (us < 0)        { us += 1000000; sec--; }
    *u = (uint32_t)sec; *f_us = (uint32_t)us;
    return 1;
}

/* ── formatovani bez printf (nano.specs bez float) ──────────────────────────────────────────────────────────────────── */
static char *put_s(char *p, const char *s) { while (*s) *p++ = *s++; return p; }
static char *put_u(char *p, uint64_t v)
{
    char t[21]; int n = 0;
    do { t[n++] = (char)('0' + (int)(v % 10u)); v /= 10u; } while (v);
    while (n) *p++ = t[--n];
    return p;
}
/* v je cislo x 10^dec (se znamenkem). */
static char *put_fix(char *p, int64_t v, unsigned dec)
{
    if (v < 0) { *p++ = '-'; v = -v; }
    uint64_t sc = 1u;
    for (unsigned i = 0; i < dec; i++) sc *= 10u;
    p = put_u(p, (uint64_t)v / sc);
    if (dec) {
        *p++ = '.';
        uint64_t fr = (uint64_t)v % sc;
        for (uint64_t d = sc / 10u; d; d /= 10u) { *p++ = (char)('0' + (int)((fr / d) % 10u)); }
    }
    return p;
}
static char *put_jstr(char *p, const char *s, char *end)
{
    for (; *s && p < end - 2; s++) {
        if (*s == '"' || *s == '\\') *p++ = '\\';
        if ((unsigned char)*s < 0x20u) { *p++ = ' '; continue; }
        *p++ = *s;
    }
    return p;
}
/* unix -> "YYYY-MM-DDTHH:MM:SSZ" (Hinnant civil_from_days) */
static char *put_iso(char *p, uint32_t t)
{
    uint32_t days = t / 86400u, sod = t % 86400u;
    int32_t z = (int32_t)days + 719468;
    int32_t era = z / 146097;
    uint32_t doe = (uint32_t)(z - era * 146097);
    uint32_t yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    int32_t y = (int32_t)yoe + era * 400;
    uint32_t doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    uint32_t mp = (5u * doy + 2u) / 153u;
    uint32_t d = doy - (153u * mp + 2u) / 5u + 1u;
    uint32_t m = mp < 10u ? mp + 3u : mp - 9u;
    if (m <= 2u) y++;
    p = put_u(p, (uint32_t)y); *p++ = '-';
    *p++ = (char)('0' + m / 10u); *p++ = (char)('0' + m % 10u); *p++ = '-';
    *p++ = (char)('0' + d / 10u); *p++ = (char)('0' + d % 10u); *p++ = 'T';
    *p++ = (char)('0' + sod / 36000u); *p++ = (char)('0' + (sod / 3600u) % 10u); *p++ = ':';
    *p++ = (char)('0' + (sod % 3600u) / 600u); *p++ = (char)('0' + ((sod % 3600u) / 60u) % 10u); *p++ = ':';
    *p++ = (char)('0' + (sod % 60u) / 10u); *p++ = (char)('0' + sod % 10u); *p++ = 'Z';
    return p;
}

/* Jeden scratch pro vsechny odchozi zpravy (bare-metal, zadny souběh). */
static char s_tx[768];

/* ── stav site ──────────────────────────────────────────────────────────────────────────────────────────────────────── */
static uint32_t s_ip_net;             /* nase IP v sitovem poradi (0 = zadna) */
static uint8_t  s_gps_valid;
static uint8_t  s_web_en;             /* web_ctrl_en ze snapshotu */
static char     s_web_user[16], s_web_pass[20];
static uint32_t s_now;
static char     s_id[5];              /* 4 hex znaky z UID, do client id MQTT a topicu */

static int have_ip(void) { return s_ip_net != 0u; }

/* ══ Cerna skrinka ═══════════════════════════════════════════════════════════════════════════════════════════════════════
 * Dva kruhy po 192 vzorcich (32 B, vzorek kazdych 2 s = 6,4 min) v SRAM3 (sekce `.RxArraySection` je ve linkeru jen vstup do
 * `.eth_dma` NOLOAD -- obsah PREZIJE reset, ne vypnuti napajeni). Pri startu se platny kruh "tento beh" s >= 30 vzorky
 * zkopiruje do "predchozi beh" (kratky beh po padu predchozi neprepise), a "tento beh" zacne znovu. Cte ji web `/api/bb`
 * a funguje i kdyz CM7 uz nepublikuje (vzorky pak maji up_s = 0). */
#define BB_N   192u

typedef struct { uint32_t magic; uint16_t head, count; uint32_t boot; uint32_t chk; } bb_hdr_t;
typedef struct { bb_hdr_t h; bb_rec_t r[BB_N]; } bb_ring_t;
#define BB_MAGIC 0x32424233u           /* "3BB2" (v0.45.56: novy tvar zaznamu s kanalem B) */
static bb_ring_t s_bb_cur __attribute__((section(".RxArraySection"), aligned(4)));
static bb_ring_t s_bb_prev __attribute__((section(".RxArraySection"), aligned(4)));
static uint32_t s_bb_next_ms;

static uint32_t bb_chk(const bb_hdr_t *h) { return (h->magic ^ ((uint32_t)h->head << 16 | h->count) ^ (h->boot * 2654435761u)) + 0x5A5AA5A5u; }
static int bb_valid(const bb_ring_t *b) { return b->h.magic == BB_MAGIC && b->h.chk == bb_chk(&b->h) && b->h.head < BB_N && b->h.count <= BB_N; }
static void bb_seal(bb_ring_t *b) { b->h.chk = bb_chk(&b->h); }

static void bb_init(void)
{
    uint32_t boot = 1u;
    if (bb_valid(&s_bb_cur)) {
        boot = s_bb_cur.h.boot + 1u;
        if (s_bb_cur.h.count >= 30u) memcpy(&s_bb_prev, &s_bb_cur, sizeof s_bb_prev);
    }
    if (!bb_valid(&s_bb_prev)) { memset(&s_bb_prev.h, 0, sizeof s_bb_prev.h); }
    s_bb_cur.h.magic = BB_MAGIC; s_bb_cur.h.head = 0; s_bb_cur.h.count = 0; s_bb_cur.h.boot = boot;
    bb_seal(&s_bb_cur);
    g_ipc.netst.bb_cur = 0u;
    g_ipc.netst.bb_prev = bb_valid(&s_bb_prev) ? s_bb_prev.h.count : 0u;
}

static int64_t  s_fv[2];                 /* kmitocet x 1e7 podle kanalu (plni chan_track) */
static uint32_t s_fv_ms[2];
static uint8_t  s_fv_ok[2];

static void bb_sample(const ipc_snapshot_t *s, uint32_t cpu4)
{
    bb_rec_t r;
    memset(&r, 0, sizeof r);
    if (s != NULL) {
        r.up_s = s->uptime_s; r.unix_s = s->rtc_unix;
        uint32_t pk = 0u, now = HAL_GetTick();
        if (s_fv_ok[0] && (uint32_t)(now - s_fv_ms[0]) < 10000u) { uint64_t m = (uint64_t)(s_fv[0] / 10000); r.freq_hz = (uint32_t)(m / 1000u); pk |= (uint32_t)(m % 1000u); }
        else if (s->freq4_hz > 0.0) { uint64_t m = (uint64_t)(s->freq4_hz * 1000.0 + 0.5); r.freq_hz = (uint32_t)(m / 1000u); pk |= (uint32_t)(m % 1000u); }
        if (s_fv_ok[1] && (uint32_t)(now - s_fv_ms[1]) < 10000u) { uint64_t m = (uint64_t)(s_fv[1] / 10000); r.freq_b_hz = (uint32_t)(m / 1000u); pk |= ((uint32_t)(m % 1000u) << 10) | (1u << 28); }
        r.t_ocxo = s->t_ocxo_c100; r.t_board = s->t_board_c100; r.vc_mv = s->ocxo_vc_mv;
        int32_t y = g_ipc.gpsdo.y_e12; r.y_ppt = (int16_t)(y > 32767 ? 32767 : (y < -32768 ? -32768 : y));
        r.flags = (uint16_t)(s->flags & 0xFFFFu);
        pk |= ((uint32_t)(g_ipc.gpsdo.state & 7u) << 20) | ((uint32_t)(s->gps_num_sat > 31u ? 31u : s->gps_num_sat) << 23);
        r.pk = pk;
        r.cpu7 = (uint8_t)(s->cm7_cpu_pct > 255u ? 255u : s->cm7_cpu_pct);
    }
    r.cpu4 = (uint8_t)(cpu4 > 255u ? 255u : cpu4);
    s_bb_cur.r[s_bb_cur.h.head] = r;
    s_bb_cur.h.head = (uint16_t)((s_bb_cur.h.head + 1u) % BB_N);
    if (s_bb_cur.h.count < BB_N) s_bb_cur.h.count++;
    bb_seal(&s_bb_cur);
    g_ipc.netst.bb_cur = s_bb_cur.h.count;
}

/* Pro web: n-ty vzorek od NEJNOVEJSIHO (0 = posledni). set 0 = tento beh, 1 = predchozi. NULL = neni. */
const void *netsvc_bb_get(int set, unsigned idx, unsigned *total)
{
    const bb_ring_t *b = set ? &s_bb_prev : &s_bb_cur;
    if (!bb_valid(b)) { if (total) *total = 0; return NULL; }
    if (total) *total = b->h.count;
    if (idx >= b->h.count) return NULL;
    return &b->r[(b->h.head + BB_N - 1u - idx) % BB_N];
}
unsigned netsvc_bb_boot(int set) { const bb_ring_t *b = set ? &s_bb_prev : &s_bb_cur; return bb_valid(b) ? b->h.boot : 0u; }

/* ══ Odesilani UDP (InfluxDB, syslog) ═══════════════════════════════════════════════════════════════════════════════════ */
static struct udp_pcb *s_utx;

static int udp_out(const ipc_target_t *t, const char *data, unsigned n)
{
    if (s_utx == NULL || !have_ip() || t->port == 0u) return 0;
    struct pbuf *p = pbuf_alloc(PBUF_TRANSPORT, (u16_t)n, PBUF_RAM);
    if (p == NULL) return 0;
    memcpy(p->payload, data, n);
    ip_addr_t a; IP_ADDR4(&a, t->ip[0], t->ip[1], t->ip[2], t->ip[3]);
    err_t e = udp_sendto(s_utx, p, &a, t->port);
    pbuf_free(p);
    return e == ERR_OK;
}

/* Kmitocet po kanalech: snapshot nese jen POSLEDNI ramec (A nebo B podle `channel_id`), pri mereni obou kanalu se strida. Proto se
 * kazdy ramec zapise k svemu kanalu (cteni snapshotu ~50x/s se seqlockem) a sluzby pak publikuji `freq_a_hz` i `freq_b_hz`. */
static uint32_t s_fv_seq[2];
static void chan_track(void)
{
    static uint32_t s_t;
    uint32_t now = HAL_GetTick();
    if ((uint32_t)(now - s_t) < 20u) return;
    s_t = now;
    uint32_t q1 = g_ipc.snap.seq;
    if ((q1 & 1u) || g_ipc.snap.magic != IPC_MAGIC) return;
    IPC_DMB();
    uint32_t sm = g_ipc.snap.seq_meas, valid = g_ipc.snap.sens_valid;
    uint8_t ch = g_ipc.snap.channel_id;
    double fh = g_ipc.snap.freq4_hz; uint64_t fx = g_ipc.snap.freq4_x100000, f2 = g_ipc.snap.freq16_x100000;
    IPC_DMB();
    if (g_ipc.snap.seq != q1 || ch > 1u || !(valid & IPC_V_FREQ)) return;
    if (s_fv_ok[ch] && s_fv_seq[ch] == sm) return;
    s_fv[ch] = (fh > 0.0) ? (int64_t)(fh * 1e7 + 0.5) : (int64_t)(fx * 100u);
    s_fv_seq[ch] = sm; s_fv_ms[ch] = now; s_fv_ok[ch] = 1u;
    /* druhy kanal ze SEKUNDARNIHO slotu ramce (`freq16_x100000`, jmeno historicke): plati jen s IPC_V_DIV16, 5 desetin */
    if ((valid & IPC_V_DIV16) && f2 != 0u) { const unsigned o = 1u - ch; s_fv[o] = (int64_t)(f2 * 100u); s_fv_seq[o] = sm; s_fv_ms[o] = now; s_fv_ok[o] = 1u; }
}

double netsvc_freq_hz(unsigned ch, uint32_t now_ms)
{
    if (ch > 1u || !s_fv_ok[ch] || (uint32_t)(now_ms - s_fv_ms[ch]) >= 10000u) return 0.0;
    return (double)s_fv[ch] / 1e7;
}

typedef struct { const char *k; int64_t v; uint8_t dec; } metric_t;
#define MET_N 16u
static unsigned collect(const ipc_snapshot_t *s, metric_t *m)
{
    unsigned n = 0;
    const uint32_t v = s->sens_valid;
    if (v & IPC_V_FREQ) {
        int64_t f = (s->freq4_hz > 0.0) ? (int64_t)(s->freq4_hz * 1e7 + 0.5) : (int64_t)(s->freq4_x100000 * 100u);
        m[n++] = (metric_t){ "freq_hz", f, 7 };
    }
    for (unsigned c = 0; c < 2u; c++)        /* posledni znamy kmitocet kazdeho kanalu (starsi nez 10 s se nevypisuje) */
        if (s_fv_ok[c] && (uint32_t)(s_now - s_fv_ms[c]) < 10000u) m[n++] = (metric_t){ c ? "freq_b_hz" : "freq_a_hz", s_fv[c], 7 };
    if (v & IPC_V_T_OCXO)  m[n++] = (metric_t){ "t_ocxo", s->t_ocxo_c100, 2 };
    if (v & IPC_V_T_BOARD) m[n++] = (metric_t){ "t_board", s->t_board_c100, 2 };
    if (v & IPC_V_T_MCU)   m[n++] = (metric_t){ "t_mcu", s->t_mcu_c100, 2 };
    if (v & IPC_V_VC)      m[n++] = (metric_t){ "vc_mv", s->ocxo_vc_mv, 0 };
    m[n++] = (metric_t){ "sats", s->gps_num_sat, 0 };
    m[n++] = (metric_t){ "hdop", (int64_t)(s->gps_hdop * 100.0f + 0.5f), 2 };
    m[n++] = (metric_t){ "gpsdo_state", g_ipc.gpsdo.state, 0 };
    m[n++] = (metric_t){ "y_ppt", g_ipc.gpsdo.y_e12, 0 };
    m[n++] = (metric_t){ "x_ns", g_ipc.gpsdo.x_ns, 0 };
    m[n++] = (metric_t){ "cpu_cm7", s->cm7_cpu_pct, 0 };
    m[n++] = (metric_t){ "uptime_s", s->uptime_s, 0 };
    return n;
}

static const char *ns_state_name(unsigned s)
{
    switch (s) { case GPSDO_OFF: return "OFF"; case GPSDO_WAIT: return "WAIT"; case GPSDO_FLL: return "FLL";
                 case GPSDO_LOCK: return "LOCK"; case GPSDO_HOLD: return "HOLD"; default: return "?"; }
}

static uint32_t s_influx_ms, s_mqtt_state_ms;
static void influx_tick(const ipc_snapshot_t *s)
{
    if (!(s_cfg.flags & IPC_NET_FL_INFLUX) || s == NULL || !have_ip()) return;
    if (s_influx_ms != 0u && (uint32_t)(s_now - s_influx_ms) < (uint32_t)s_cfg.influx.period_s * 1000u) return;
    s_influx_ms = s_now ? s_now : 1u;
    metric_t m[MET_N];
    unsigned n = collect(s, m);
    char *p = put_s(s_tx, "gpsdo,host=gpsdo ");
    for (unsigned i = 0; i < n; i++) {
        if (i) *p++ = ',';
        p = put_s(p, m[i].k); *p++ = '=';
        p = put_fix(p, m[i].v, m[i].dec);
    }
    *p++ = '\n';
    if (udp_out(&s_cfg.influx, s_tx, (unsigned)(p - s_tx))) g_ipc.netst.influx_ok++; else g_ipc.netst.influx_err++;
}

/* ══ MQTT (publikace, 3.1.1, QoS 0) ═══════════════════════════════════════════════════════════════════════════════════════ */
enum { MQ_OFF, MQ_IDLE, MQ_CONN, MQ_ACK, MQ_UP };
static struct tcp_pcb *s_mq;
static uint8_t  s_mq_st;
static uint32_t s_mq_t0, s_mq_retry_ms, s_mq_ka_ms, s_mq_backoff = 5000u;
static uint8_t  s_mq_disc;            /* kolik konfiguraci discovery uz odeslano */
static uint8_t  s_mq_rx_st; static uint32_t s_mq_rx_len, s_mq_rx_mul; static uint8_t s_mq_rx_hdr, s_mq_rx_pos, s_mq_rx_b[2];
static char     s_base[20];           /* "gpsdo/xxxx" */

static void mq_set(uint8_t st) { s_mq_st = st; g_ipc.netst.mqtt_state = (st == MQ_OFF) ? 0u : (st == MQ_UP) ? 2u : 1u; }

static void mq_kill(int err)
{
    if (s_mq) { tcp_err(s_mq, NULL); tcp_recv(s_mq, NULL); tcp_sent(s_mq, NULL); tcp_poll(s_mq, NULL, 0); tcp_abort(s_mq); s_mq = NULL; }
    if (err) { g_ipc.netst.mqtt_err++; g_ipc.netst.mqtt_state = 3u; s_mq_st = MQ_IDLE; }
    else mq_set(MQ_IDLE);
    s_mq_retry_ms = s_now ? s_now : 1u;
    if (err && s_mq_backoff < 60000u) s_mq_backoff *= 2u;
}

/* Sestavi paket PUBLISH do s_tx a odesle. 1 = odeslano. */
static int mq_pub(const char *topic, const char *pay, unsigned plen, int retain)
{
    if (s_mq == NULL || s_mq_st != MQ_UP) return 0;
    unsigned tl = (unsigned)strlen(topic), rem = 2u + tl + plen;
    if (rem > 16000u || rem + 4u > sizeof s_tx) return 0;
    if (tcp_sndbuf(s_mq) < rem + 4u) return 0;
    uint8_t *q = (uint8_t *)s_tx;
    *q++ = (uint8_t)(0x30u | (retain ? 1u : 0u));
    if (rem < 128u) *q++ = (uint8_t)rem; else { *q++ = (uint8_t)(0x80u | (rem & 0x7Fu)); *q++ = (uint8_t)(rem >> 7); }
    *q++ = (uint8_t)(tl >> 8); *q++ = (uint8_t)tl; memcpy(q, topic, tl); q += tl; memcpy(q, pay, plen); q += plen;
    if (tcp_write(s_mq, s_tx, (u16_t)(q - (uint8_t *)s_tx), TCP_WRITE_FLAG_COPY) != ERR_OK) return 0;
    (void)tcp_output(s_mq);
    g_ipc.netst.mqtt_pub++;
    return 1;
}

typedef struct { const char *key, *name, *unit, *dcl; } ha_t;
static const ha_t HA[] = {
    { "freq_a_hz", "Kmitocet kanal A", "Hz",  "frequency" },
    { "freq_b_hz", "Kmitocet kanal B", "Hz",  "frequency" },
    { "t_ocxo",    "Teplota OCXO",    "\xC2\xB0""C", "temperature" },
    { "t_board",   "Teplota desky",   "\xC2\xB0""C", "temperature" },
    { "vc_mv",     "OCXO Vc",         "mV",  "voltage" },
    { "sats",      "Druzice",         NULL,  NULL },
    { "hdop",      "HDOP",            NULL,  NULL },
    { "y_ppt",     "Odchylka OCXO",   "ppt", NULL },
    { "x_ns",      "Faze OCXO-GPS",   "ns",  NULL },
};
#define HA_N (sizeof HA / sizeof HA[0])

static int mq_disc_send(unsigned i)
{
    char top[64], *p = top;
    p = put_s(p, "homeassistant/sensor/gpsdo_"); p = put_s(p, s_id); *p++ = '/'; p = put_s(p, HA[i].key); p = put_s(p, "/config"); *p = 0;
    char pay[420]; p = pay;
    p = put_s(p, "{\"name\":\""); p = put_s(p, HA[i].name);
    p = put_s(p, "\",\"uniq_id\":\"gpsdo_"); p = put_s(p, s_id); *p++ = '_'; p = put_s(p, HA[i].key);
    p = put_s(p, "\",\"stat_t\":\""); p = put_s(p, s_base); p = put_s(p, "/state\",\"avty_t\":\""); p = put_s(p, s_base);
    p = put_s(p, "/status\",\"val_tpl\":\"{{ value_json."); p = put_s(p, HA[i].key); p = put_s(p, " }}\"");
    if (HA[i].unit) { p = put_s(p, ",\"unit_of_meas\":\""); p = put_s(p, HA[i].unit); *p++ = '"'; }
    if (HA[i].dcl)  { p = put_s(p, ",\"dev_cla\":\""); p = put_s(p, HA[i].dcl); *p++ = '"'; }
    p = put_s(p, ",\"stat_cla\":\"measurement\",\"dev\":{\"ids\":[\"gpsdo_"); p = put_s(p, s_id);
    p = put_s(p, "\"],\"name\":\"GPSDO citac\",\"mf\":\"OK2HAZ\",\"mdl\":\"GPSDO + FPGA citac\"}}");
    return mq_pub(top, pay, (unsigned)(p - pay), 1);
}

static void mq_state_pub(const ipc_snapshot_t *s)
{
    metric_t m[MET_N];
    unsigned n = collect(s, m);
    char pay[420], *p = pay;
    *p++ = '{';
    for (unsigned i = 0; i < n; i++) {
        if (i) *p++ = ',';
        *p++ = '"'; p = put_s(p, m[i].k); p = put_s(p, "\":"); p = put_fix(p, m[i].v, m[i].dec);
    }
    p = put_s(p, ",\"state\":\""); p = put_s(p, ns_state_name(g_ipc.gpsdo.state)); p = put_s(p, "\"}");
    const unsigned pl = (unsigned)(p - pay);
    char top[32]; p = put_s(top, s_base); p = put_s(p, "/state"); *p = 0;
    (void)mq_pub(top, pay, pl, 0);
}

static void mq_event_pub(const ipc_evt_rec_t *r)
{
    char pay[200], *p = pay;
    p = put_s(p, "{\"t\":"); p = put_u(p, r->t_unix); p = put_s(p, ",\"sev\":"); p = put_u(p, r->sev); p = put_s(p, ",\"msg\":\"");
    p = put_jstr(p, r->text, pay + sizeof pay - 4); p = put_s(p, "\"}");
    const unsigned pl = (unsigned)(p - pay);
    char top[32]; p = put_s(top, s_base); p = put_s(p, "/event"); *p = 0;
    (void)mq_pub(top, pay, pl, 0);
}

static err_t mq_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    (void)arg;
    if (p == NULL) { mq_kill(0); return ERR_ABRT; }
    if (err != ERR_OK) { pbuf_free(p); return err; }
    for (struct pbuf *q = p; q; q = q->next) {
        const uint8_t *d = (const uint8_t *)q->payload;
        for (u16_t i = 0; i < q->len; i++) {
            uint8_t b = d[i];
            switch (s_mq_rx_st) {
            case 0: s_mq_rx_hdr = b; s_mq_rx_len = 0; s_mq_rx_mul = 1; s_mq_rx_pos = 0; s_mq_rx_st = 1; break;
            case 1: s_mq_rx_len += (uint32_t)(b & 0x7Fu) * s_mq_rx_mul; s_mq_rx_mul *= 128u;
                    if (!(b & 0x80u)) s_mq_rx_st = s_mq_rx_len ? 2 : 0;
                    break;
            default:
                if (s_mq_rx_pos < 2u) s_mq_rx_b[s_mq_rx_pos] = b;
                s_mq_rx_pos++;
                if (--s_mq_rx_len == 0u) {
                    s_mq_rx_st = 0;
                    if ((s_mq_rx_hdr & 0xF0u) == 0x20u && s_mq_st == MQ_ACK) {       /* CONNACK */
                        if (s_mq_rx_b[1] == 0u) { mq_set(MQ_UP); s_mq_disc = 0; s_mq_backoff = 5000u; g_ipc.netst.mqtt_conn++; s_mq_ka_ms = s_now; s_mqtt_state_ms = 0u;
                            char top[32], *t = put_s(top, s_base); t = put_s(t, "/status"); *t = 0; (void)mq_pub(top, "online", 6, 1); }
                        else { tcp_recved(pcb, p->tot_len); pbuf_free(p); mq_kill(1); return ERR_ABRT; }
                    }
                }
            }
        }
    }
    tcp_recved(pcb, p->tot_len);
    pbuf_free(p);
    return ERR_OK;
}

static void mq_errcb(void *arg, err_t e) { (void)arg; (void)e; s_mq = NULL; mq_kill(1); }

static err_t mq_connected(void *arg, struct tcp_pcb *pcb, err_t err)
{
    (void)arg;
    if (err != ERR_OK) { mq_kill(1); return ERR_ABRT; }
    /* CONNECT: proto "MQTT" lvl 4, flags: clean + will(retain) [+ user][+ pass], keepalive 60 s */
    char cid[16], *c = put_s(cid, "gpsdo-"); c = put_s(c, s_id); *c = 0;
    char wt[32], *w = put_s(wt, s_base); w = put_s(w, "/status"); *w = 0;
    const char *user = s_cfg.mqtt_user, *pass = s_cfg.mqtt_pass;
    uint8_t flags = 0x02u | 0x04u | 0x20u;
    if (user[0]) { flags |= 0x80u; if (pass[0]) flags |= 0x40u; }
    uint8_t *q = (uint8_t *)s_tx + 2;                           /* delka se doplni (max 2 B) */
    *q++ = 0; *q++ = 4; memcpy(q, "MQTT", 4); q += 4; *q++ = 4; *q++ = flags; *q++ = 0; *q++ = 60;
    unsigned l;
    l = (unsigned)strlen(cid); *q++ = 0; *q++ = (uint8_t)l; memcpy(q, cid, l); q += l;
    l = (unsigned)strlen(wt);  *q++ = 0; *q++ = (uint8_t)l; memcpy(q, wt, l); q += l;
    *q++ = 0; *q++ = 7; memcpy(q, "offline", 7); q += 7;
    if (user[0]) { l = (unsigned)strlen(user); *q++ = 0; *q++ = (uint8_t)l; memcpy(q, user, l); q += l;
                   if (pass[0]) { l = (unsigned)strlen(pass); *q++ = 0; *q++ = (uint8_t)l; memcpy(q, pass, l); q += l; } }
    unsigned rem = (unsigned)(q - ((uint8_t *)s_tx + 2));       /* < 128 */
    s_tx[1] = (char)rem; s_tx[0] = 0x10;
    tcp_recv(pcb, mq_recv);
    if (tcp_write(pcb, s_tx, (u16_t)(rem + 2u), TCP_WRITE_FLAG_COPY) != ERR_OK || tcp_output(pcb) != ERR_OK) { mq_kill(1); return ERR_ABRT; }
    s_mq_rx_st = 0;
    mq_set(MQ_ACK); s_mq_t0 = s_now;
    return ERR_OK;
}

static void mq_tick(const ipc_snapshot_t *s)
{
    if (!(s_cfg.flags & IPC_NET_FL_MQTT) || !have_ip() || s_cfg.mqtt.port == 0u) {
        if (s_mq_st != MQ_OFF) { if (s_mq && s_mq_st == MQ_UP) { static const uint8_t d[2] = { 0xE0, 0 }; (void)tcp_write(s_mq, d, 2, 0); (void)tcp_output(s_mq); } mq_kill(0); mq_set(MQ_OFF); }
        return;
    }
    if (s_mq_st == MQ_OFF) { mq_set(MQ_IDLE); s_mq_retry_ms = 0u; }
    if (s_mq_st == MQ_IDLE) {
        if (s_mq_retry_ms != 0u && (uint32_t)(s_now - s_mq_retry_ms) < s_mq_backoff) return;
        s_mq = tcp_new();
        if (s_mq == NULL) { s_mq_retry_ms = s_now ? s_now : 1u; return; }
        tcp_err(s_mq, mq_errcb);
        ip_addr_t a; IP_ADDR4(&a, s_cfg.mqtt.ip[0], s_cfg.mqtt.ip[1], s_cfg.mqtt.ip[2], s_cfg.mqtt.ip[3]);
        mq_set(MQ_CONN); s_mq_t0 = s_now;
        if (tcp_connect(s_mq, &a, s_cfg.mqtt.port, mq_connected) != ERR_OK) mq_kill(1);
        return;
    }
    if ((s_mq_st == MQ_CONN || s_mq_st == MQ_ACK) && (uint32_t)(s_now - s_mq_t0) > 8000u) { mq_kill(1); return; }
    if (s_mq_st != MQ_UP) return;
    if (s_mq_disc < HA_N) { if (mq_disc_send(s_mq_disc)) s_mq_disc++; return; }
    if (s != NULL && (s_mqtt_state_ms == 0u || (uint32_t)(s_now - s_mqtt_state_ms) >= (uint32_t)s_cfg.mqtt.period_s * 1000u)) {
        s_mqtt_state_ms = s_now ? s_now : 1u; mq_state_pub(s); s_mq_ka_ms = s_now;
    }
    if ((uint32_t)(s_now - s_mq_ka_ms) >= 30000u) {            /* PINGREQ, kdyz dlouho nic neslo */
        static const uint8_t ping[2] = { 0xC0, 0 };
        if (tcp_write(s_mq, ping, 2, 0) == ERR_OK) (void)tcp_output(s_mq);
        s_mq_ka_ms = s_now;
    }
}

/* ══ syslog + udalosti z CM7 ═══════════════════════════════════════════════════════════════════════════════════════════ */
static void syslog_send(uint8_t sev, uint32_t t_unix, const char *msg)
{
    if (!(s_cfg.flags & IPC_NET_FL_SYSLOG)) return;
    char *p = s_tx;
    *p++ = '<'; p = put_u(p, 16u * 8u + (sev & 7u)); p = put_s(p, ">1 ");
    if (t_unix) p = put_iso(p, t_unix); else *p++ = '-';
    p = put_s(p, " gpsdo gpsdo - - - ");
    p = put_jstr(p, msg, s_tx + sizeof s_tx - 2);
    if (udp_out(&s_cfg.syslog, s_tx, (unsigned)(p - s_tx))) g_ipc.netst.syslog_ok++; else g_ipc.netst.syslog_err++;
}

static void evt_drain(void)
{
    for (int n = 0; n < 4; n++) {
        uint32_t t = g_ipc.evt.tail;
        if (t == g_ipc.evt.head) break;
        IPC_DMB();
        ipc_evt_rec_t r;
        memcpy(&r, (const void *)&g_ipc.evt.rec[t & (IPC_EVT_N - 1u)], sizeof r);
        IPC_DMB();
        g_ipc.evt.tail = t + 1u;
        r.text[IPC_EVT_TXT - 1u] = '\0';
        g_ipc.netst.evt_taken++;
        syslog_send(r.sev, r.t_unix, r.text);
        mq_event_pub(&r);
    }
}

/* ══ NTP server (UDP 123) ═══════════════════════════════════════════════════════════════════════════════════════════════ */
static struct udp_pcb *s_ntp;
static void ntp_put_ts(uint8_t *o, uint32_t u, uint32_t f_us)
{
    uint32_t s = u + 2208988800u, fr = (uint32_t)(((uint64_t)f_us << 32) / 1000000u);
    o[0] = (uint8_t)(s >> 24); o[1] = (uint8_t)(s >> 16); o[2] = (uint8_t)(s >> 8); o[3] = (uint8_t)s;
    o[4] = (uint8_t)(fr >> 24); o[5] = (uint8_t)(fr >> 16); o[6] = (uint8_t)(fr >> 8); o[7] = (uint8_t)fr;
}
static void ntp_recv(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr, u16_t port)
{
    (void)arg;
    uint8_t rq[48];
    if (p == NULL) return;
    int ok = (p->tot_len >= 48u);
    if (ok) pbuf_copy_partial(p, rq, 48, 0);
    pbuf_free(p);
    if (!ok || (rq[0] & 7u) != 3u) return;                        /* jen dotaz klienta (mode 3) */
    g_ipc.netst.ntp_req++;
    if (!(s_cfg.flags & IPC_NET_FL_NTP)) return;
    { static uint32_t w0, cnt; if ((uint32_t)(s_now - w0) >= 1000u) { w0 = s_now; cnt = 0; } if (++cnt > 30u) return; }   /* strop 30 odpovedi/s */
    uint32_t u, f;
    uint8_t rs[48]; memset(rs, 0, sizeof rs);
    uint8_t vn = (uint8_t)((rq[0] >> 3) & 7u); if (vn < 1u || vn > 4u) vn = 4u;
    if (time_now(&u, &f)) {
        if (s_gps_valid) { rs[0] = (uint8_t)(vn << 3 | 4u); rs[1] = 1; memcpy(&rs[12], "GPS", 3); rs[10] = 0x0C; rs[11] = 0xCD; }   /* disperze ~50 ms */
        else             { rs[0] = (uint8_t)(vn << 3 | 4u); rs[1] = 4; memcpy(&rs[12], "LOCL", 4); rs[9] = 1; }                      /* disperze 1 s: GPS ztracen */
        rs[2] = rq[2]; rs[3] = (uint8_t)-8;
        ntp_put_ts(&rs[16], u, 0u);
        memcpy(&rs[24], &rq[40], 8);
        ntp_put_ts(&rs[32], u, f);
        (void)time_now(&u, &f);
        ntp_put_ts(&rs[40], u, f);
    } else {
        rs[0] = (uint8_t)(3u << 6 | vn << 3 | 4u); rs[1] = 16; rs[2] = rq[2]; memcpy(&rs[24], &rq[40], 8);   /* nesynchronizovano */
    }
    struct pbuf *o = pbuf_alloc(PBUF_TRANSPORT, 48, PBUF_RAM);
    if (o == NULL) return;
    memcpy(o->payload, rs, 48);
    if (udp_sendto(pcb, o, addr, port) == ERR_OK && rs[1] != 16u) g_ipc.netst.ntp_ok++;
    pbuf_free(o);
}

/* ══ telnet konzole (TCP 23) ═══════════════════════════════════════════════════════════════════════════════════════════ */
enum { TN_USER, TN_PASS, TN_SHELL };
static struct tcp_pcb *s_tn_lis, *s_tn;
static struct { uint8_t stage, iac, cr, idx, tries; char line[96]; char user[16]; uint32_t idle_ms; } tn;
static uint8_t s_tn_fail; static uint32_t s_tn_lock_ms;

/* Vystup se pri obsluze prijatych dat sklada do jednoho bufferu a odesila JEDNIM tcp_write: po znaku zapisy v jednom volani tn_recv
 * (echo + odpoved) se na desce ztracely (v0.45.56, vice znaku najednou nedalo zadny vystup). */
static char s_tn_ob[192]; static uint16_t s_tn_ol; static uint8_t s_tn_buf;
static void tn_flush(void)
{
    if (s_tn && s_tn_ol) { (void)tcp_write(s_tn, s_tn_ob, s_tn_ol, TCP_WRITE_FLAG_COPY); (void)tcp_output(s_tn); }
    s_tn_ol = 0u;
}
static void tn_send(const char *s)
{
    if (!s_tn) return;
    const size_t n = strlen(s);
    if (!s_tn_buf) { (void)tcp_write(s_tn, s, (u16_t)n, TCP_WRITE_FLAG_COPY); (void)tcp_output(s_tn); return; }
    if (s_tn_ol + n > sizeof s_tn_ob) tn_flush();
    if (n > sizeof s_tn_ob) { (void)tcp_write(s_tn, s, (u16_t)n, TCP_WRITE_FLAG_COPY); return; }
    memcpy(&s_tn_ob[s_tn_ol], s, n); s_tn_ol = (uint16_t)(s_tn_ol + n);
}
static void tn_detach(void) { g_ipc.con.attached = 0u; g_ipc.netst.telnet_on = 0u; }
static void tn_kill(int abort_conn)
{
    struct tcp_pcb *p = s_tn;
    tn_flush();
    s_tn = NULL; tn_detach(); s_tn_ol = 0u;
    if (!p) return;
    tcp_err(p, NULL); tcp_recv(p, NULL); tcp_sent(p, NULL); tcp_poll(p, NULL, 0);
    if (abort_conn || tcp_close(p) != ERR_OK) tcp_abort(p);
}
static void tn_err(void *arg, err_t e) { (void)arg; (void)e; s_tn = NULL; tn_detach(); }

static int tn_secret_eq(const char *a, const char *b)       /* porovnani bez zkratky podle delky shody */
{
    unsigned d = 0, i;
    for (i = 0; i < 20u; i++) { char x = a[i], y = b[i]; d |= (unsigned)(x ^ y); if (!x || !y) { d |= (unsigned)(x != y); break; } }
    return d == 0u;
}

static void tn_enter_shell(void)
{
    tn.stage = TN_SHELL; tn.idx = 0; s_tn_fail = 0;
    g_ipc.con.tx_tail = g_ipc.con.tx_head;                   /* zahod starou frontu vystupu */
    g_ipc.con.rx_tail = g_ipc.con.rx_head;
    IPC_DMB();
    g_ipc.con.attached = 1u; g_ipc.netst.telnet_on = 1u; g_ipc.netst.telnet_sess++;
    tn_send("\r\nGPSDO konzole (jako USB, `help`). Odhlaseni: exit nebo Ctrl-D.\r\n");
}

static int tn_line(void)                                      /* 1 = spojeni zruseno */
{
    tn.line[tn.idx] = '\0';
    if (tn.stage == TN_USER) {
        strncpy(tn.user, tn.line, sizeof tn.user - 1u); tn.user[sizeof tn.user - 1u] = '\0';
        tn.stage = TN_PASS; tn.idx = 0; tn_send("\r\nPassword: ");
    } else if (tn.stage == TN_PASS) {
        int ok = s_web_pass[0] && tn_secret_eq(tn.user, s_web_user) & tn_secret_eq(tn.line, s_web_pass);
        tn.idx = 0;
        if (ok) { tn_enter_shell(); }
        else {
            g_ipc.netst.telnet_authfail++;
            if (++s_tn_fail >= 5u) s_tn_lock_ms = s_now ? s_now : 1u;
            tn_send("\r\nNeplatne prihlaseni.\r\n");
            if (++tn.tries >= 3u || s_tn_lock_ms) { tn_kill(0); return 1; }
            tn.stage = TN_USER; tn_send("login: ");
        }
    } else {
        tn_send("\r\n");
        if (tn.idx == 0u) return 0;
        if (strcmp(tn.line, "exit") == 0 || strcmp(tn.line, "quit") == 0 || strcmp(tn.line, "logout") == 0) { tn_send("Nashledanou.\r\n"); tn_kill(0); return 1; }
        uint32_t h = g_ipc.con.rx_head;
        if ((uint32_t)(h - g_ipc.con.rx_tail) + tn.idx + 1u > IPC_CON_RX) { tn_send("ERR vstup plny, zkus znovu\r\n"); tn.idx = 0; return 0; }
        for (unsigned i = 0; i < tn.idx; i++) g_ipc.con.rx[(h++) & (IPC_CON_RX - 1u)] = (uint8_t)tn.line[i];
        g_ipc.con.rx[(h++) & (IPC_CON_RX - 1u)] = '\n';
        IPC_DMB();
        g_ipc.con.rx_head = h;
        tn.idx = 0;
    }
    return 0;
}

static err_t tn_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    (void)arg;
    if (p == NULL) { tn_kill(0); return ERR_ABRT; }
    if (err != ERR_OK) { pbuf_free(p); return err; }
    tn.idle_ms = s_now;
    s_tn_buf = 1u;
    const u16_t tot = p->tot_len;
    for (struct pbuf *q = p; q; q = q->next) {
        const uint8_t *d = (const uint8_t *)q->payload;
        for (u16_t i = 0; i < q->len; i++) {
            uint8_t c = d[i];
            if (tn.iac == 0u) { if (c == 255u) { tn.iac = 1; continue; } }
            else if (tn.iac == 1u) { tn.iac = (c >= 251u && c <= 254u) ? 2 : (c == 250u) ? 3 : 0; continue; }
            else if (tn.iac == 2u) { tn.iac = 0; continue; }
            else if (tn.iac == 3u) { if (c == 255u) tn.iac = 4; continue; }
            else { tn.iac = (c == 240u) ? 0 : 3; continue; }
            int echo = (tn.stage != TN_PASS);
            if (c == '\r' || c == '\n') {
                if (c == '\n' && tn.cr) { tn.cr = 0; continue; }
                tn.cr = (c == '\r');
                tcp_recved(pcb, 0);
                if (tn_line()) { s_tn_buf = 0u; pbuf_free(p); return ERR_ABRT; }
            } else if (c == 0u && tn.cr) { tn.cr = 0; }
            else {
                tn.cr = 0;
                if (c == 4u && tn.stage == TN_SHELL) { tn_send("\r\nNashledanou.\r\n"); tn_kill(0); s_tn_buf = 0u; pbuf_free(p); return ERR_ABRT; }
                if (c == 3u) { tn.idx = 0; tn_send("^C\r\n"); }
                else if (c == 8u || c == 127u) { if (tn.idx) { tn.idx--; if (echo) tn_send("\b \b"); } }
                else if (c >= 32u && c < 127u && tn.idx < sizeof tn.line - 1u) { tn.line[tn.idx++] = (char)c; if (echo) { char e[2] = { (char)c, 0 }; tn_send(e); } }
            }
        }
    }
    tn_flush(); s_tn_buf = 0u;
    tcp_recved(pcb, tot);
    pbuf_free(p);
    return ERR_OK;
}

static err_t tn_accept(void *arg, struct tcp_pcb *pcb, err_t err)
{
    (void)arg;
    if (err != ERR_OK || pcb == NULL) return ERR_VAL;
    const char *refuse = NULL;
    if (!(s_cfg.flags & IPC_NET_FL_TELNET)) refuse = "telnet je vypnuty\r\n";
    else if (s_web_en == 0u) refuse = "vzdalene ovladani je zakazano (Nastaveni -> SIT -> PRISTUP)\r\n";
    else if (s_tn != NULL) refuse = "konzole je obsazena\r\n";
    else if (s_tn_lock_ms && (uint32_t)(s_now - s_tn_lock_ms) < 60000u) refuse = "prilis mnoho chybnych hesel, zkus za minutu\r\n";
    if (refuse) { (void)tcp_write(pcb, refuse, (u16_t)strlen(refuse), 0); (void)tcp_output(pcb); tcp_arg(pcb, NULL); tcp_recv(pcb, NULL); if (tcp_close(pcb) != ERR_OK) { tcp_abort(pcb); return ERR_ABRT; } return ERR_OK; }
    s_tn_lock_ms = 0;
    s_tn = pcb;
    memset(&tn, 0, sizeof tn);
    tn.idle_ms = s_now;
    tcp_arg(pcb, NULL); tcp_recv(pcb, tn_recv); tcp_err(pcb, tn_err);
    tcp_nagle_disable(pcb);
    static const uint8_t neg[6] = { 255, 251, 1, 255, 251, 3 };       /* WILL ECHO, WILL SUPPRESS-GO-AHEAD */
    (void)tcp_write(pcb, neg, 6, 0);
    if (s_web_en == 2u) tn_enter_shell();
    else { tn.stage = TN_USER; tn_send("GPSDO\r\nlogin: "); }
    return ERR_OK;
}

/* ══ verejne rozhrani ════════════════════════════════════════════════════════════════════════════════════════════════════ */
/* Hlidani zasobniku CM4 (v0.45.56): pamet mezi koncem .bss (`_end`) a vrcholem zasobniku se pri startu vyplni vzorem, `netsvc_stack_free`
 * hleda prvni zmenene slovo odspodu. Bez toho se nedalo zjistit, kolik zasobniku zbyva. ⚠️ Namereno 2026-12-26 pod
 * zatezi (web + SCPI, 7000 dotazu): hloubka 3 312 B; pred uvolnenim PBUF_POOL (lwipopts.h, #494) mel zasobnik jen 3 864 B. Hodnotu
 * publikuje `netsvc_slow` do IPC (`ext.cm4_stk_free_w`) -> UART `status`, /api/sys, /metrics; velikost hlida tools/flash_budget.py. */
extern uint32_t _end;
extern void *_sbrk(ptrdiff_t incr);
#define STK_PAT 0xA5C3A5C3u
static void stack_paint(void)
{
    uint32_t *p = &_end, *sp = (uint32_t *)__get_MSP();
    while (p + 64u < sp) *p++ = STK_PAT;                  /* nechat 256 B pod aktualnim vrcholem */
}
unsigned netsvc_stack_free(void)
{
    /* Od konce newlib haldy (`_sbrk(0)`), ne od `_end`: malloc roste nahoru ze stejneho mista a nulove bajty haldy by jinak vypadaly jako zasobnik. */
    const uint32_t *p = (const uint32_t *)(((uintptr_t)_sbrk(0) + 3u) & ~3u);
    const uint32_t *b = p;
    while (p < (const uint32_t *)0x10040000u && *p == STK_PAT) p++;
    return (unsigned)((uintptr_t)p - (uintptr_t)b);
}

void netsvc_init(void)
{
    stack_paint();
    __HAL_RCC_TIM5_CLK_ENABLE();                                   /* CM7 ho nastavuje; tady jen hodiny pro cteni CNT */
    memset((void *)&g_ipc.netst, 0, sizeof g_ipc.netst);           /* blok vlastni CM4 */
    /* ⚠️ UID (0x1FF1E800) z CM4 konci BusFaultem -- identifikator se bere z posledních dvou bajtu MAC. */
    uint32_t u = heth.Init.MACAddr ? ((uint32_t)heth.Init.MACAddr[4] << 8 | heth.Init.MACAddr[5]) : 0x0001u;
    for (int i = 0; i < 4; i++) { unsigned n = (u >> (12 - 4 * i)) & 15u; s_id[i] = (char)(n < 10u ? '0' + n : 'a' + n - 10u); }
    s_id[4] = 0;
    char *p = put_s(s_base, "gpsdo/"); p = put_s(p, s_id); *p = 0;
    bb_init();
    s_utx = udp_new();
    s_ntp = udp_new();
    if (s_ntp && udp_bind(s_ntp, IP4_ADDR_ANY, 123) == ERR_OK) udp_recv(s_ntp, ntp_recv, NULL); else if (s_ntp) { udp_remove(s_ntp); s_ntp = NULL; }
    s_tn_lis = tcp_new();
    if (s_tn_lis && tcp_bind(s_tn_lis, IP4_ADDR_ANY, 23) == ERR_OK) { s_tn_lis = tcp_listen(s_tn_lis); if (s_tn_lis) tcp_accept(s_tn_lis, tn_accept); }
    else if (s_tn_lis) { tcp_abort(s_tn_lis); s_tn_lis = NULL; }
}

/* kazdou iteraci smycky: vystup konzole -> klient */
void netsvc_poll(void)
{
    chan_track();
    if (s_tn == NULL || tn.stage != TN_SHELL) return;
    uint32_t t = g_ipc.con.tx_tail, h = g_ipc.con.tx_head;
    uint32_t avail = h - t;
    if (avail == 0u) return;
    uint32_t snd = tcp_sndbuf(s_tn);
    if (snd < 64u) return;
    if (avail > snd) avail = snd;
    if (avail > 1024u) avail = 1024u;
    uint32_t off = t & (IPC_CON_TX - 1u), first = IPC_CON_TX - off;
    if (first > avail) first = avail;
    IPC_DMB();
    if (tcp_write(s_tn, (const void *)&g_ipc.con.tx[off], (u16_t)first, TCP_WRITE_FLAG_COPY) != ERR_OK) return;
    if (avail > first) (void)tcp_write(s_tn, (const void *)&g_ipc.con.tx[0], (u16_t)(avail - first), TCP_WRITE_FLAG_COPY);
    (void)tcp_output(s_tn);
    g_ipc.con.tx_tail = t + avail;
}

void netsvc_slow(const ipc_snapshot_t *snap, uint32_t now, uint32_t cpu4)
{
    static uint8_t s_ip_prev_valid, s_boot_sent;
    s_now = now;
    static uint32_t s_stk_ms;
    if (s_stk_ms == 0u || (uint32_t)(now - s_stk_ms) >= 1000u) {        /* cela oblast se cte ~0,2 ms -> staci 1x za sekundu */
        s_stk_ms = now | 1u;
        g_ipc.ext.cm4_stk_free_w = (uint16_t)(netsvc_stack_free() / 4u);
    }
    cfg_refresh();
    if (snap) {
        s_gps_valid = (snap->flags & IPC_F_GPS_VALID) ? 1u : 0u;
        s_web_en = snap->web_ctrl_en;
        memcpy(s_web_user, snap->web_user, sizeof s_web_user); s_web_user[sizeof s_web_user - 1u] = '\0';
        memcpy(s_web_pass, snap->web_pass, sizeof s_web_pass); s_web_pass[sizeof s_web_pass - 1u] = '\0';
    } else { s_web_en = 0u; }
    s_ip_net = lwip_app_ip();

    /* staticka IP / DHCP podle nastaveni z CM7 (dokud CM7 nic nepublikoval, zustava DHCP) */
    if (s_cfg_ok) {
        uint32_t ip = (uint32_t)s_cfg.ip[0] | (uint32_t)s_cfg.ip[1] << 8 | (uint32_t)s_cfg.ip[2] << 16 | (uint32_t)s_cfg.ip[3] << 24;
        uint32_t mk = (uint32_t)s_cfg.mask[0] | (uint32_t)s_cfg.mask[1] << 8 | (uint32_t)s_cfg.mask[2] << 16 | (uint32_t)s_cfg.mask[3] << 24;
        uint32_t gw = (uint32_t)s_cfg.gw[0] | (uint32_t)s_cfg.gw[1] << 8 | (uint32_t)s_cfg.gw[2] << 16 | (uint32_t)s_cfg.gw[3] << 24;
        int want = (!s_cfg.dhcp && ip != 0u && mk != 0u);
        lwip_app_set_static(want, ip, mk, gw);
        g_ipc.netst.static_ok = (want && s_ip_net == ip) ? 1u : 0u;
    }

    /* zmena IP -> zprava do syslogu (a MQTT udalosti) */
    if (have_ip() && (!s_ip_prev_valid || !s_boot_sent)) {
        s_boot_sent = 1; s_ip_prev_valid = 1;
        char m[48], *p = put_s(m, "CM4 start, IP ");
        for (int i = 0; i < 4; i++) { p = put_u(p, (s_ip_net >> (8 * i)) & 255u); if (i < 3) *p++ = '.'; }
        *p = 0;
        syslog_send(5, snap ? snap->rtc_unix : 0u, m);
    } else if (!have_ip()) s_ip_prev_valid = 0;

    if (snap) { g_ipc.con.attached = (s_tn != NULL && tn.stage == TN_SHELL) ? 1u : 0u; }
    if (s_tn != NULL && (uint32_t)(now - tn.idle_ms) > 600000u) { tn_send("\r\nNeaktivita, odhlaseno.\r\n"); tn_kill(1); }
    evt_drain();
    influx_tick(snap);
    mq_tick(snap);
    if ((uint32_t)(now - s_bb_next_ms) >= 2000u) { s_bb_next_ms = now; bb_sample(snap, cpu4); }
}
