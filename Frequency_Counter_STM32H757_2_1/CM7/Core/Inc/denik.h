/**
 * @file    denik.h
 * @brief   DENIK KALIBRACI (STATUS #505): kdy, o kolik a za jakych podminek se zmenila kazda kalibracni hodnota.
 *
 * Denik nezapisuje jednotliva tlacitka a prikazy, ale SLEDUJE HODNOTY, se kterymi pristroj prave meri (denik_tick, 1x/s):
 * at zmena prisla z displeje, UARTu, webu nebo z obnovy, zapise se jednou, 10 s po posledni uprave. Ulozene hodnoty se po
 * startu porovnaji s poslednim zaznamem, takze se pozna i ztrata kalibrace (navrat na vychozi). Hodnoty, ktere zanikaji
 * vypnutim (zpozdeni B-A, nula A-B, linearita, TDC z pinu), se zapisuji jen pri zmereni.
 *
 * Oblast 64 kB = 1024 zaznamu po 64 B (kruh). Zaznam, little-endian (seq a CRC16 doplnuje w25q_ring_append):
 *  0 u32 seq  4 u32 t_unix (0 = cas neznamy)  8 u8 DN_*  9 u8 DN_F_*  10 u16 verze FPGA
 * 12 i16 T OCXO  14 i16 T deska  16 i16 T FPGA [0,01 C, 0x8000 = neni]  18 u16 kod DAC
 * 20 f64 puvodni  28 f64 nova hodnota  36 f32 smerodatna odchylka (NaN = neni)  40 u32 pocet vzorku
 * 44 u32 uptime [s]  48 char[12] verze firmwaru  60 u16 rezerva  62 u16 CRC16
 */
#ifndef INC_DENIK_H_
#define INC_DENIK_H_

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

#define DENIK_REC  64u

/* ⚠️ Cisla jsou ve flash: pridavat jen na konec, neprecislovavat. */
enum { DN_RF_SLOPE = 1, DN_RF_ICPT, DN_G3V3, DN_G5V, DN_GVC, DN_GVBUS, DN_VBAT, DN_TS_ANT, DN_TS_A, DN_TS_B, DN_CAB_M, DN_CAB_VF,
       DN_SKEW, DN_ZERO, DN_PW_HI, DN_PW_LO, DN_LIN_A, DN_LIN_B, DN_TDC_A, DN_TDC_B, DN_RESTORE, DN_N };
#define DN_PERSIST_LAST DN_CAB_VF       /* 1..tady = hodnoty ulozene ve flash (porovnavaji se i po startu) */

#define DN_F_OLD   0x01u                /* puvodni hodnota existovala */
#define DN_F_NEW   0x02u                /* nova hodnota plati (0 = zruseno) */
#define DN_F_INIT  0x04u                /* prvni zapis vychoziho stavu, ne zmena */
#define DN_F_START 0x08u                /* rozdil zjisten po startu (napr. kalibrace se ztratila) */
#define DN_F_LOCK  0x10u                /* smycka GPSDO byla v LOCK */

typedef struct {
    uint32_t seq, t_unix, n, uptime_s;
    uint8_t  kind, flags;
    uint16_t fpga_fw, dac;
    float    t_ocxo, t_board, t_fpga, sd;
    double   old_v, new_v;
    char     fw[13];
} denik_rec_t;

static inline void dn_p(uint8_t *b, const void *v, size_t n) { memcpy(b, v, n); }     /* obe strany little-endian (Cortex-M, PC) */
static inline uint16_t dn_t16(float t)
{
    return (uint16_t)((t > -300.0f && t < 300.0f) ? (int16_t)lroundf(t * 100.0f) : INT16_MIN);
}
static inline float dn_gt(const uint8_t *b)
{
    int16_t v; memcpy(&v, b, 2);
    return (v == INT16_MIN) ? NAN : (float)v * 0.01f;
}
static inline void denik_pack(const denik_rec_t *r, uint8_t b[DENIK_REC])
{
    memset(b, 0, DENIK_REC);
    dn_p(b + 4, &r->t_unix, 4); b[8] = r->kind; b[9] = r->flags; dn_p(b + 10, &r->fpga_fw, 2);
    const uint16_t t[3] = { dn_t16(r->t_ocxo), dn_t16(r->t_board), dn_t16(r->t_fpga) };
    dn_p(b + 12, t, 6); dn_p(b + 18, &r->dac, 2);
    dn_p(b + 20, &r->old_v, 8); dn_p(b + 28, &r->new_v, 8); dn_p(b + 36, &r->sd, 4); dn_p(b + 40, &r->n, 4);
    dn_p(b + 44, &r->uptime_s, 4); dn_p(b + 48, r->fw, 12);
}
static inline void denik_unpack(const uint8_t b[DENIK_REC], denik_rec_t *r)
{
    memset(r, 0, sizeof *r);
    memcpy(&r->seq, b, 4); memcpy(&r->t_unix, b + 4, 4); r->kind = b[8]; r->flags = b[9]; memcpy(&r->fpga_fw, b + 10, 2);
    r->t_ocxo = dn_gt(b + 12); r->t_board = dn_gt(b + 14); r->t_fpga = dn_gt(b + 16); memcpy(&r->dac, b + 18, 2);
    memcpy(&r->old_v, b + 20, 8); memcpy(&r->new_v, b + 28, 8); memcpy(&r->sd, b + 36, 4); memcpy(&r->n, b + 40, 4);
    memcpy(&r->uptime_s, b + 44, 4); memcpy(r->fw, b + 48, 12);
}

/* Nazev, jednotka a pocet desetin: jeden zdroj pro displej, UART, CSV i web. */
typedef struct { const char *name, *unit; uint8_t dec; } denik_item_t;
static inline const denik_item_t *denik_item(uint8_t kind)
{
    static const denik_item_t T[DN_N] = {
        [0] = { "?", "", 3 },
        [DN_RF_SLOPE] = { "RF strmost", "mV/dB", 3 },      [DN_RF_ICPT] = { "RF průsečík", "dBm", 2 },
        [DN_G3V3] = { "dělič +3V3", "", 5 },               [DN_G5V] = { "dělič +5V", "", 5 },
        [DN_GVC] = { "dělič Vc", "", 5 },                  [DN_GVBUS] = { "dělič VBUS", "", 4 },
        [DN_VBAT] = { "korekce VBAT", "mV", 1 },           [DN_TS_ANT] = { "zpoždění antény", "ns", 0 },
        [DN_TS_A] = { "zpoždění vstupu A", "ns", 0 },      [DN_TS_B] = { "zpoždění vstupu B", "ns", 0 },
        [DN_CAB_M] = { "kabel GPS", "m", 1 },              [DN_CAB_VF] = { "kabel GPS, faktor", "%", 0 },
        [DN_SKEW] = { "zpoždění B-A", "ps", 1 },           [DN_ZERO] = { "nula A-B", "ps", 1 },
        [DN_PW_HI] = { "šířka pulzu, high", "ps", 1 },     [DN_PW_LO] = { "šířka pulzu, low", "ps", 1 },
        [DN_LIN_A] = { "linearita A (špička)", "ps", 1 },  [DN_LIN_B] = { "linearita B (špička)", "ps", 1 },
        [DN_TDC_A] = { "TDC A z pinu, kódů", "", 0 },      [DN_TDC_B] = { "TDC B z pinu, kódů", "", 0 },
        [DN_RESTORE] = { "obnova ze zálohy, částí", "", 0 },
    };
    return &T[kind < DN_N ? kind : 0];
}

static inline int denik_num(char *b, size_t n, double v, int dec)        /* nano.specs neumi %f */
{
    if (!(fabs(v) < 1e12)) return snprintf(b, n, "?");
    double p = 1.0; for (int i = 0; i < dec; i++) p *= 10.0;
    const double q = floor(fabs(v) * p + 0.5), hi = floor(q / p);
    const char *s = (v < 0.0 && q > 0.0) ? "-" : "";
    const unsigned long top = (unsigned long)(hi / 1e6), low = (unsigned long)(hi - 1e6 * (double)top), fr = (unsigned long)(q - hi * p);
    int k = top ? snprintf(b, n, "%s%lu%06lu", s, top, low) : snprintf(b, n, "%s%lu", s, low);
    if (dec > 0 && k > 0 && (size_t)k < n) k += snprintf(b + k, n - (size_t)k, ".%0*lu", dec, fr);
    return k;
}

/* "12 -> 15 ns", "nastaveno 15 ns", "zrušeno (bylo 15 ns)", "výchozí stav 15 ns" */
static inline void denik_text(const denik_rec_t *r, char *b, size_t n)
{
    const denik_item_t *it = denik_item(r->kind);
    char o[24], w[24];
    denik_num(o, sizeof o, r->old_v, it->dec); denik_num(w, sizeof w, r->new_v, it->dec);
    const char *sp = it->unit[0] ? " " : "";
    if (!(r->flags & DN_F_NEW))      snprintf(b, n, "zrušeno (bylo %s%s%s)", o, sp, it->unit);
    else if (r->flags & DN_F_INIT)   snprintf(b, n, "výchozí stav %s%s%s", w, sp, it->unit);
    else if (!(r->flags & DN_F_OLD)) snprintf(b, n, "%s%s%s", w, sp, it->unit);
    else                             snprintf(b, n, "%s -> %s%s%s%s", o, w, sp, it->unit, (r->flags & DN_F_START) ? " (po startu)" : "");
}

/* "26.12.26 14:20" (UTC); neznamy cas = pomlcky */
static inline void denik_time(uint32_t t, char *b, size_t n)
{
    if (t == 0u) { snprintf(b, n, "--.--.-- --:--"); return; }
    const uint32_t z = t / 86400u + 719468u, era = z / 146097u, doe = z - era * 146097u;          /* H. Hinnant, civil_from_days */
    const uint32_t yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u, doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    const uint32_t mp = (5u * doy + 2u) / 153u, d = doy - (153u * mp + 2u) / 5u + 1u, m = (mp < 10u) ? mp + 3u : mp - 9u;
    const uint32_t y = yoe + era * 400u + (m <= 2u ? 1u : 0u);
    snprintf(b, n, "%02u.%02u.%02u %02u:%02u", (unsigned)(d % 100u), (unsigned)(m % 100u), (unsigned)(y % 100u), (unsigned)(t % 86400u / 3600u), (unsigned)(t % 3600u / 60u));
}

/* Sledovani jedne hodnoty. `have`/`v` = stav pristroje ted, `t` = sekundy. @return 1 = zapsat zmenu (stara hodnota je v *old_*). */
typedef struct { double rec, cand; uint32_t t_cand; uint8_t have_rec, have_cand, wait; } denik_watch_t;
#define DENIK_SETTLE_S 10u
static inline int denik_same(int ha, double a, int hb, double b) { return ha == hb && (!ha || a == b); }
static inline int denik_step(denik_watch_t *w, int have, double v, uint32_t t)
{
    if (denik_same(have, v, w->have_rec, w->rec)) { w->wait = 0u; return 0; }
    if (!w->wait || !denik_same(have, v, w->have_cand, w->cand)) { w->wait = 1u; w->have_cand = (uint8_t)have; w->cand = v; w->t_cand = t; return 0; }
    return t - w->t_cand >= DENIK_SETTLE_S;
}
static inline void denik_commit(denik_watch_t *w) { w->rec = w->cand; w->have_rec = w->have_cand; w->wait = 0u; }

/* ── Sluzba (calib.c) ── */
void     denik_init(void);
void     denik_tick(void);                                /* defaultTask, 1x/s */
uint32_t denik_count(void);
uint32_t denik_version(void);                             /* roste s kazdym zapisem (zmenovy klic okna, spoustec zalohy) */
int      denik_ready(void);
int      denik_get(uint32_t back, denik_rec_t *r);        /* 0 = nejnovejsi; @return 1 = platny */
uint32_t denik_read_raw(uint32_t idx, uint8_t *buf, uint32_t n);      /* idx 0 = nejstarsi; pro zalohu */
int      denik_csv_header(char *b, size_t n);
int      denik_csv_row(char *b, size_t n, const denik_rec_t *r);

void     denik_note_restore(uint32_t parts);
bool     denik_import_begin(void);                        /* obnova ze zalohy; false = pristroj ma vlastni historii */
bool     denik_import(uint8_t *b, uint32_t n);

#endif /* INC_DENIK_H_ */
