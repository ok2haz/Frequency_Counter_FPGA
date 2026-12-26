/**
 * @file    kronika.h
 * @brief   KRONIKA pristroje: jeden souhrnny zaznam za hodinu, ~15 let zpet (STATUS #504).
 *
 * Datalog (10 s) po ~80 dnech prepisuje nejstarsi zaznamy, takze starnuti OCXO, baterie a ubytek druzic pres rocni obdobi v nem
 * nejde videt. Kronika drzi hodinove prumery: 32 B/h = 281 kB/rok, oblast 4 MB (w25q_map.h). Zapis 1x za hodinu, sektor (128
 * zaznamu) se maze 1x za 5 dni a kazdy jednou za ~15 let -> na zivotnosti flash se neprojevi.
 *
 * Tenhle soubor = CISTE vypocty bez HAL (host test tests/host/t_kronika.c). Zapis, doplneni z datalogu a CSV jsou v datalog.c.
 *
 * Zaznam 32 B, little-endian (seq a CRC16 doplnuje w25q_ring_append):
 *   0 u32 seq      4 u32 t_unix (konec useku)   8 u24 kod DAC x 256 (0xFFFFFF = neznamy)   11 u8 podil LOCK [%], 255 = neznamy
 *  12 i16 T OCXO  14 i16 T deska [0,01 C]      16 u8 T MCU  17 u8 T FPGA [0,5 C od -20 C, 255 = neni]
 *  18 u16 Vc [0,1 mV]                          20 u16 faze smycky v LOCK, efektivni hodnota [0,1 ns]
 *  22 u8 sum 1PPS [0,25 ns]  23 u8 druzic [0,25]  24 u8 HDOP x 10  25 u8 VBAT (kod datalogu: (mV - 2000) / 8)
 *  26 u8 odmitnute 1PPS  27 u8 chyby (errlog bez BOOT a NASTAV)  28 u8 pokryto [min]  29 u8 KRON_F_*  30 u16 CRC16
 */
#ifndef INC_KRONIKA_H_
#define INC_KRONIKA_H_

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>

#define KRON_REC          32u
#define KRON_LOCK_UNK     255u        /* podil LOCK neznamy (stare zaznamy datalogu bez stavu smycky) */
#define KRON_MIN_COVER_S  600u        /* kratsi usek se samostatne nezapise */

/* priznaky (bajt 29) */
#define KRON_F_BOOT   0x01u           /* v useku zacal beh pristroje */
#define KRON_F_POR    0x02u           /* ... po zapnuti napajeni (OCXO nabihal za studena) */
#define KRON_F_HOLD   0x04u           /* smycka byla v HOLD */
#define KRON_F_EXTREF 0x08u           /* externi reference */
#define KRON_F_REFERR 0x10u           /* vypadek referencnich hodin FPGA */
#define KRON_F_DLOG   0x20u           /* doplneno z datalogu (bez faze, sumu 1PPS a chyb) */
#define KRON_F_CAL    0x40u           /* v useku se zmenila kalibrace (viz denik) */

typedef struct {
    uint32_t seq, t_unix;
    double   dac;                     /* prumerny kod DAC [LSB]; < 0 = neznamy */
    uint8_t  lock_pct, rej, err, min, flags;
    float    t_ocxo, t_board, t_core, t_fpga;                 /* [C], NaN = neni */
    float    vc_mv, tie_ns, pm_ns, sats, hdop, vbat_mv;       /* NaN = neni */
} kron_rec_t;

static inline uint32_t kron_q(double v, double scale, uint32_t max)   /* NaN / mimo rozsah -> max (= neni) */
{
    if (!(v >= 0.0)) return max;
    const double q = v * scale + 0.5;
    return (q >= (double)max) ? max : (uint32_t)q;
}
static inline void kron_p16(uint8_t *b, uint32_t v) { b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8); }
static inline uint32_t kron_g16(const uint8_t *b)   { return (uint32_t)b[0] | ((uint32_t)b[1] << 8); }
static inline uint32_t kron_g32(const uint8_t *b)   { return kron_g16(b) | (kron_g16(b + 2) << 16); }
static inline uint32_t kron_t16(float t)                               /* teplota na int16 [0,01 C], 0x8000 = neni */
{
    if (!(t > -300.0f && t < 300.0f)) return 0x8000u;
    return (uint32_t)(uint16_t)(int16_t)lround((double)t * 100.0);
}
static inline float kron_gt16(const uint8_t *b)
{
    const int16_t v = (int16_t)kron_g16(b);
    return (v == INT16_MIN) ? NAN : (float)v * 0.01f;
}
static inline float kron_g8(uint8_t v, float scale, float off) { return (v == 255u) ? NAN : (float)v * scale + off; }

/* Bajty 0..3 (seq) a 30..31 (CRC) doplni w25q_ring_append. */
static inline void kron_pack(const kron_rec_t *r, uint8_t b[KRON_REC])
{
    memset(b, 0, KRON_REC);
    kron_p16(b + 4, r->t_unix); kron_p16(b + 6, r->t_unix >> 16);
    const uint32_t d = kron_q(r->dac, 256.0, 0xFFFFFFu);
    kron_p16(b + 8, d); b[10] = (uint8_t)(d >> 16);
    b[11] = r->lock_pct;
    kron_p16(b + 12, kron_t16(r->t_ocxo));
    kron_p16(b + 14, kron_t16(r->t_board));
    b[16] = (uint8_t)kron_q((double)r->t_core + 20.0, 2.0, 255u);
    b[17] = (uint8_t)kron_q((double)r->t_fpga + 20.0, 2.0, 255u);
    kron_p16(b + 18, kron_q(r->vc_mv, 10.0, 0xFFFFu));
    kron_p16(b + 20, kron_q(r->tie_ns, 10.0, 0xFFFFu));
    b[22] = (uint8_t)kron_q(r->pm_ns, 4.0, 255u);
    b[23] = (uint8_t)kron_q(r->sats, 4.0, 255u);
    b[24] = (uint8_t)kron_q(r->hdop, 10.0, 255u);
    b[25] = 0u;
    if (r->vbat_mv >= 2008.0f && r->vbat_mv <= 4040.0f) b[25] = (uint8_t)(((double)r->vbat_mv - 2000.0) / 8.0 + 0.5);
    b[26] = r->rej; b[27] = r->err; b[28] = r->min; b[29] = r->flags;
}

static inline void kron_unpack(const uint8_t b[KRON_REC], kron_rec_t *r)
{
    r->seq = kron_g32(b); r->t_unix = kron_g32(b + 4);
    const uint32_t d = kron_g16(b + 8) | ((uint32_t)b[10] << 16);
    r->dac = (d == 0xFFFFFFu) ? -1.0 : (double)d / 256.0;
    r->lock_pct = b[11];
    r->t_ocxo = kron_gt16(b + 12); r->t_board = kron_gt16(b + 14);
    r->t_core = kron_g8(b[16], 0.5f, -20.0f); r->t_fpga = kron_g8(b[17], 0.5f, -20.0f);
    const uint32_t vc = kron_g16(b + 18), x = kron_g16(b + 20);
    r->vc_mv  = (vc == 0xFFFFu) ? NAN : (float)vc * 0.1f;
    r->tie_ns = (x == 0xFFFFu)  ? NAN : (float)x * 0.1f;
    r->pm_ns = kron_g8(b[22], 0.25f, 0.0f); r->sats = kron_g8(b[23], 0.25f, 0.0f); r->hdop = kron_g8(b[24], 0.1f, 0.0f);
    r->vbat_mv = b[25] ? 2000.0f + 8.0f * (float)b[25] : NAN;
    r->rej = b[26]; r->err = b[27]; r->min = b[28]; r->flags = b[29];
}

/* ── Sber hodinoveho useku ───────────────────────────────────────────────────────────────────────────────────────────────── */

typedef struct {                      /* jeden vzorek: zive po 10 s, nebo zaznam datalogu */
    uint32_t t_unix;                  /* 0 = cas neznamy -> vzorek se nepouzije */
    uint16_t dt_s;                    /* kolik sekund zastupuje */
    int8_t   lock;                    /* 1 = LOCK, 0 = jiny stav, -1 = neznamy */
    uint8_t  flags;                   /* KRON_F_* */
    uint16_t rej, err;                /* prirustky od minuleho vzorku */
    double   dac;                     /* < 0 = neznamy */
    float    t_ocxo, t_board, t_core, t_fpga, vc_mv, tie_ns, pm_ns, sats, hdop, vbat_mv;
} kron_samp_t;

enum { KRON_M_DACL, KRON_M_DACA, KRON_M_TO, KRON_M_TB, KRON_M_TC, KRON_M_TF, KRON_M_VC, KRON_M_X2, KRON_M_PM, KRON_M_SAT,
       KRON_M_HD, KRON_M_VB, KRON_M_N };

typedef struct {
    double   s[KRON_M_N], w[KRON_M_N];
    uint32_t t_last, cover_s, lock_s, state_s;
    uint32_t rej, err;
    uint8_t  flags;
} kron_acc_t;

static inline void kron_acc_reset(kron_acc_t *a) { memset(a, 0, sizeof *a); }

static inline void kron_acc_m(kron_acc_t *a, int i, double v, double w) { if (v == v) { a->s[i] += v * w; a->w[i] += w; } }
static inline double kron_mean(const kron_acc_t *a, int i) { return (a->w[i] > 0.0) ? a->s[i] / a->w[i] : (double)NAN; }

static inline void kron_acc_close(const kron_acc_t *a, kron_rec_t *r)
{
    memset(r, 0, sizeof *r);
    r->t_unix = a->t_last;
    /* starnuti nese jen rizeny OCXO: kod se prumeruje z LOCK, a teprve kdyz v useku LOCK nebyl, ze vseho */
    const double d = (a->w[KRON_M_DACL] > 0.0) ? kron_mean(a, KRON_M_DACL) : kron_mean(a, KRON_M_DACA);
    r->dac = (d == d) ? d : -1.0;
    r->lock_pct = (a->state_s * 2u >= a->cover_s && a->state_s != 0u)
                  ? (uint8_t)((100u * a->lock_s + a->state_s / 2u) / a->state_s) : (uint8_t)KRON_LOCK_UNK;
    r->t_ocxo = (float)kron_mean(a, KRON_M_TO); r->t_board = (float)kron_mean(a, KRON_M_TB);
    r->t_core = (float)kron_mean(a, KRON_M_TC); r->t_fpga  = (float)kron_mean(a, KRON_M_TF);
    r->vc_mv  = (float)kron_mean(a, KRON_M_VC); r->tie_ns  = (float)sqrt(kron_mean(a, KRON_M_X2));
    r->pm_ns  = (float)kron_mean(a, KRON_M_PM); r->sats    = (float)kron_mean(a, KRON_M_SAT);
    r->hdop   = (float)kron_mean(a, KRON_M_HD); r->vbat_mv = (float)kron_mean(a, KRON_M_VB);
    r->rej = (uint8_t)(a->rej > 255u ? 255u : a->rej);
    r->err = (uint8_t)(a->err > 255u ? 255u : a->err);
    const uint32_t m = (a->cover_s + 30u) / 60u;
    r->min = (uint8_t)(m > 255u ? 255u : m);
    r->flags = a->flags;
}

/* Prida vzorek. @return 1 = predchozi usek skoncil a je v `out` (zacala nova hodina, nebo byla v datech mezera). Usek kratsi nez
 * KRON_MIN_COVER_S se pripoji k dalsi hodine; po mezere pres hodinu (nebo skoku casu zpet) se zahodi. */
static inline int kron_add(kron_acc_t *a, const kron_samp_t *p, kron_rec_t *out)
{
    if (p->t_unix == 0u) return 0;
    int done = 0;
    if (a->cover_s != 0u) {
        const int32_t gap = (int32_t)(p->t_unix - a->t_last);
        const int far = gap > 3600 || gap < -(int32_t)p->dt_s;
        if (far || p->t_unix / 3600u != a->t_last / 3600u) {
            if (a->cover_s >= KRON_MIN_COVER_S) { kron_acc_close(a, out); done = 1; kron_acc_reset(a); }
            else if (far) kron_acc_reset(a);
        }
    }
    const double w = p->dt_s;
    a->t_last = p->t_unix; a->cover_s += p->dt_s;
    a->flags |= p->flags; a->rej += p->rej; a->err += p->err;
    if (p->lock >= 0) { a->state_s += p->dt_s; if (p->lock) a->lock_s += p->dt_s; }
    if (p->dac >= 0.0) { kron_acc_m(a, KRON_M_DACA, p->dac, w); if (p->lock == 1) kron_acc_m(a, KRON_M_DACL, p->dac, w); }
    kron_acc_m(a, KRON_M_TO, p->t_ocxo, w); kron_acc_m(a, KRON_M_TB, p->t_board, w);
    kron_acc_m(a, KRON_M_TC, p->t_core, w); kron_acc_m(a, KRON_M_TF, p->t_fpga, w);
    kron_acc_m(a, KRON_M_VC, p->vc_mv, w);
    if (p->lock == 1) { kron_acc_m(a, KRON_M_X2, (double)p->tie_ns * p->tie_ns, w); kron_acc_m(a, KRON_M_PM, p->pm_ns, w); }
    kron_acc_m(a, KRON_M_SAT, p->sats, w); kron_acc_m(a, KRON_M_HD, p->hdop, w); kron_acc_m(a, KRON_M_VB, p->vbat_mv, w);
    return done;
}

/* ── Starnuti OCXO z kodu DAC ────────────────────────────────────────────────────────────────────────────────────────────────
 * Smycka drzi kmitocet podle GPS, takze kod DAC = zrcadlovy obraz toho, kam by OCXO usel sam: y_ocxo = -K * kod.
 * Model: kod = c_i + a * t + b * (T - Tprumer), c_i zvlast pro kazdy usek bez vypnuti (po zapnuti napajeni se OCXO usadi jinde,
 * spolecna konstanta by ten skok vydavala za starnuti). Prvni KRON_FIT_SETTLE_S po zapnuti se vynechavaji (nabeh).
 * Nejistota: rezidua jsou korelovana (GPS, teplota), proto se pocet bodu zmensi podle jejich korelace r1: n_ef = n (1-r1)/(1+r1);
 * bez toho by vysla mnohem mensi, nez je (stejne pravidlo jako F-0173).
 * 🔴 Zapnuti se pozna i z MEZERY v zaznamech (hodiny doplnene z datalogu priznak POR nemaji) a neznamy je i zacatek zaznamu.
 * 🔴 Odlehle hodiny (zasah do DAC, vypadek reference) se vyradi opakovane mezi KRON_FIT_CLIP sigma: dve takove na desce nafoukly
 * rezidua na 26 LSB a hlavne zakryly jejich korelaci, takze n_ef vyslo ~119 ze 122 a nejistota byla nesmyslne mala (L-0370). */
#define KRON_FIT_CLIP      3.5
#define KRON_FIT_MAXSEG    256u         /* useku (kazdy aspon den behu); dalsi se nepouziji a `more` to rekne */
#define KRON_FIT_SETTLE_S  86400u
#define KRON_FIT_MIN_N     24u
#define KRON_FIT_MIN_DAYS  1.0

typedef int (*kron_rd_fn)(void *ctx, uint32_t i, kron_rec_t *r);      /* i = 0 nejstarsi; 0 = zaznam neni citelny */

typedef struct {
    uint8_t  ok, temp_ok;             /* temp_ok = teplotni clen je v modelu (teplota se v useku dost menila) */
    uint8_t  more;
    uint32_t n, seg, rej;             /* rej = vyrazene odlehle hodiny */
    double   days;                    /* rozpeti pouzitych dat */
    double   a, ua;                   /* [LSB/den], standardni nejistota */
    double   b, ub;                   /* [LSB/C] */
    double   rms, neff;               /* rezidua [LSB], efektivni pocet bodu */
} kron_fit_t;

typedef struct { uint32_t t_prev, t_por, seg; int started; } kron_seg_t;

/* @return 1 = zaznam patri do prolozeni; s->seg = cislo useku. Mez 1,5 h: jeden necitelny zaznam (mezera 1 h) usek nedeli. */
static inline int kron_seg_step(kron_seg_t *s, const kron_rec_t *r, uint32_t t_from)
{
    if (r->t_unix < t_from || r->t_unix == 0u) return 0;
    const uint32_t beg = r->t_unix - 60u * r->min;
    const int brk = !s->started || (int32_t)(beg - s->t_prev) > 5400 || (r->flags & KRON_F_POR);
    if (brk) { s->t_por = beg; s->seg++; s->started = 1; }
    s->t_prev = r->t_unix;
    if (r->t_unix - s->t_por < KRON_FIT_SETTLE_S) return 0;
    if (r->dac < 0.0 || !(r->t_ocxo == r->t_ocxo) || (r->flags & (KRON_F_EXTREF | KRON_F_HOLD | KRON_F_REFERR))) return 0;
    return r->lock_pct == KRON_LOCK_UNK || r->lock_pct >= 90u;
}

/* Jeden pruchod. `p` = predchozi vysledek (NULL = nic nevyrazovat), `c` = konstanty useku: vstup z `p`, vystup teto iterace. */
static inline void kron_fit_pass(kron_rd_fn rd, void *ctx, uint32_t n_rec, uint32_t t_from, const kron_fit_t *p, const double *cp, double *c, kron_fit_t *f)
{
#define KRON_OUT_(r) (p != NULL && p->rms > 0.0 && fabs((r).dac - p->a * ((double)((r).t_unix - t_from) / 86400.0) - p->b * (double)(r).t_ocxo - cp[s.seg - 1u]) > KRON_FIT_CLIP * p->rms)
    memset(f, 0, sizeof *f);
    for (uint32_t i = 0; i < KRON_FIT_MAXSEG; i++) c[i] = (cp != NULL) ? cp[i] : 0.0;
    /* 1. pruchod: soucty odchylek od prumeru useku (Welford), secteme pres useky */
    double Sxx = 0, Szz = 0, Sxz = 0, Sxy = 0, Szy = 0;
    double n = 0, mx = 0, mz = 0, my = 0;
    uint32_t cur = 0, t0 = 0, t1 = 0, segs = 0;
    kron_seg_t s; kron_rec_t r;
    memset(&s, 0, sizeof s);
    for (uint32_t i = 0; i < n_rec; i++) {
        if (!rd(ctx, i, &r) || !kron_seg_step(&s, &r, t_from)) continue;
        if (s.seg > KRON_FIT_MAXSEG) { f->more = 1u; break; }
        if (KRON_OUT_(r)) { f->rej++; continue; }
        if (t0 == 0u) t0 = r.t_unix;
        t1 = r.t_unix;
        if (s.seg != cur) { cur = s.seg; segs++; n = mx = mz = my = 0; }
        const double x = (double)(r.t_unix - t_from) / 86400.0, z = (double)r.t_ocxo, y = r.dac;
        n += 1.0;
        const double dx = x - mx, dz = z - mz, dy = y - my;
        mx += dx / n; mz += dz / n; my += dy / n;
        Sxx += dx * (x - mx); Szz += dz * (z - mz); Sxz += dx * (z - mz); Sxy += dx * (y - my); Szy += dz * (y - my);
        f->n++;
    }
    f->seg = segs; f->days = (double)(t1 - t0) / 86400.0;
    if (f->n < KRON_FIT_MIN_N + segs || f->days < KRON_FIT_MIN_DAYS || !(Sxx > 0.0)) return;
    /* teplotni clen jen kdyz ma smysl: smerodatna odchylka teploty > 0,05 C a neni to jen jina podoba casu */
    const double det = Sxx * Szz - Sxz * Sxz;
    f->temp_ok = (Szz / (double)f->n > 0.0025 && det > 0.05 * Sxx * Szz) ? 1u : 0u;
    if (f->temp_ok) { f->a = (Sxy * Szz - Szy * Sxz) / det; f->b = (Szy * Sxx - Sxy * Sxz) / det; }
    else            f->a = Sxy / Sxx;

    /* 2. pruchod: rezidua. Konstantu useku nahradi prumer rezidui, proto se scitaji i jejich prumery po usecich. */
    double see = 0, slag = 0, em = 0, prev = 0; int havep = 0;
    memset(&s, 0, sizeof s); cur = 0; n = 0;
    for (uint32_t i = 0; i < n_rec; i++) {
        if (!rd(ctx, i, &r) || !kron_seg_step(&s, &r, t_from)) continue;
        if (s.seg > KRON_FIT_MAXSEG) break;
        if (KRON_OUT_(r)) continue;
        if (s.seg != cur) { cur = s.seg; n = 0; em = 0; havep = 0; }
        const double x = (double)(r.t_unix - t_from) / 86400.0;
        const double e = r.dac - f->a * x - f->b * (double)r.t_ocxo;
        n += 1.0;
        const double de = e - em; em += de / n; c[s.seg - 1u] = em; see += de * (e - em);
        if (havep) slag += (e - prev) * (e - prev);
        prev = e; havep = 1;
    }
    const double dof = (double)f->n - (double)segs - (f->temp_ok ? 2.0 : 1.0);
    if (!(see > 0.0) || dof < 1.0) { f->ok = 1u; f->neff = (double)f->n; return; }
    f->rms = sqrt(see / dof);
    /* korelace sousednich rezidui z rozptylu rozdilu: <(e2-e1)^2> = 2 s^2 (1 - r1) */
    double r1 = 1.0 - slag / (2.0 * see);
    if (r1 < 0.0) r1 = 0.0;
    if (r1 > 0.99) r1 = 0.99;
    f->neff = (double)f->n * (1.0 - r1) / (1.0 + r1);
    const double infl = sqrt((double)f->n / f->neff);
    if (f->temp_ok) { f->ua = f->rms * sqrt(Szz / det) * infl; f->ub = f->rms * sqrt(Sxx / det) * infl; }
    else            f->ua = f->rms / sqrt(Sxx) * infl;
    f->ok = 1u;
#undef KRON_OUT_
}

/* ⚠️ Neni reentrantni (static pole, 4 kB); vola jen UartTask. Vyrazeni zavisi jen na predchozim vysledku, takze se hodina muze i vratit. */
static inline void kron_fit(kron_rd_fn rd, void *ctx, uint32_t n_rec, uint32_t t_from, kron_fit_t *f)
{
    static double c[2][KRON_FIT_MAXSEG];
    kron_rec_t r;
    kron_fit_t p;
    if (t_from == 0u) for (uint32_t i = 0; i < n_rec && t_from == 0u; i++) if (rd(ctx, i, &r)) t_from = r.t_unix;   /* pocatek osy: at jsou cisla mala */
    kron_fit_pass(rd, ctx, n_rec, t_from, NULL, NULL, c[0], f);
    for (uint32_t k = 0; k < 8u && f->ok; k++) {
        const uint32_t rej = f->rej, n = f->n;
        p = *f;
        kron_fit_pass(rd, ctx, n_rec, t_from, &p, c[k & 1u], c[(k + 1u) & 1u], f);
        if (f->rej == rej && f->n == n && k != 0u) break;
        if (f->rej == 0u) break;
    }
}

/* ── Rada pro graf: okno `win_s` konci v `t_end`, `np` dilku; prazdny dilek = NaN (mezera, pristroj nebezel) ───────────────── */
static inline int kron_bin(uint32_t t_unix, uint32_t t_end, uint32_t win_s, int np)
{
    if (t_unix > t_end || t_end - t_unix >= win_s) return -1;
    const int i = np - 1 - (int)((uint64_t)(t_end - t_unix) * (uint32_t)np / win_s);
    return (i < 0) ? 0 : i;
}

/* ── Sluzba (datalog.c) ─────────────────────────────────────────────────────────────────────────────────────────────────── */
void     kron_init(void);                                 /* defaultTask pri startu, po errlog_init */
void     kron_tick(void);                                 /* defaultTask; throttle 10 s uvnitr */
void     kron_service(void);                              /* UartTask: jednorazove doplneni z datalogu po startu */
uint32_t kron_count(void);
uint32_t kron_lost(void);
int      kron_ready(void);                                /* 0 = oblast nenabehla, 1 = ceka na doplneni, 2 = bezi */
extern volatile uint8_t g_kron_cal;                       /* denik: v prave bezicim useku se zmenila kalibrace */

/* Cteni: idx 0 = nejstarsi. `kron_read_raw` da slozene zaznamy (n * KRON_REC B), `kron_get` overi CRC a rozbali. */
uint32_t kron_read_raw(uint32_t idx, uint8_t *buf, uint32_t n);
int      kron_get(const uint8_t *b, kron_rec_t *r);
int      kron_rd_uart(void *ctx, uint32_t i, kron_rec_t *r);   /* kron_rd_fn s vyrovnavaci pameti; jen UartTask */
void     kron_rd_reset(void);                             /* pred kazdym pruchodem pres kron_rd_uart */
int      kron_csv_header(char *b, size_t n);
int      kron_csv_row(char *b, size_t n, const kron_rec_t *r);

/* Rady pro graf: KRON_NP dilku pres okno koncici ted, prazdny dilek = NaN. Jen UiTask. */
#define KRON_NP 120u
enum { KRON_S_TOCXO, KRON_S_TBOARD, KRON_S_VC, KRON_S_VBAT, KRON_S_DAC, KRON_S_TCORE, KRON_S_TFPGA, KRON_S_N };
uint32_t kron_series_load(uint32_t win_s);                /* @return pocet pouzitych zaznamu */
const float *kron_series(uint32_t field);

bool     kron_import_begin(void);                         /* obnova ze zalohy; false = pristroj ma vlastni historii (> 128 h) */
bool     kron_import(uint8_t *b, uint32_t n);
bool     kron_import_end(void);

#endif /* INC_KRONIKA_H_ */
