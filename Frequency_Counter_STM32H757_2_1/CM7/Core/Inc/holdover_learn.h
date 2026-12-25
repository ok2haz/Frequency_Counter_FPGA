/**
 * @file holdover_learn.h
 * @brief Samouci holdover (STATUS #463): z hodinovych prumeru kodu DAC a teploty OCXO ve stavu LOCK fituje starnuti a
 *        teplotni koeficient a sam se zpetne overuje.
 * @details Ciste vypocty (hlavickove, host test `tests/host/t_holdover.c`). Model se pouzije JEN kdyz ve zpetnych
 *          zkouskach prokazatelne porazi drzeni posledniho kodu (`hl_result_t.use_model`).
 *          Chyba casu pri zkousce: x = K * soucet(kod_drzeny - kod_skutecny) * 3600 s -- kod ve stavu LOCK je to, co
 *          OCXO potrebovalo, takze rozdil je kmitocet, o ktery by bez GPS ujelo.
 */
#ifndef HOLDOVER_LEARN_H
#define HOLDOVER_LEARN_H

#include <stdint.h>
#include <math.h>

#define HL_N          320u     /* hodinovych bodu (13 dni); blob se vejde do sektoru W25Q */
#define HL_FIT_WIN    168u     /* fit z poslednich 7 dni */
#define HL_FIT_MIN     48u     /* nejmin bodu pro fit (2 dny) */
#define HL_TRIALS_MIN  24u     /* nejmin zpetnych zkousek pro pouziti modelu */
#define HL_GAIN       0.8      /* model musi mit RMS <= 0,8 x drzeni */
#define HL_MAGIC      0x314C4F48u   /* "HOL1" */

typedef struct {
    uint32_t hour;             /* unix / 3600 */
    float    code;             /* prumerny kod DAC za hodinu ve stavu LOCK [LSB] */
    int16_t  temp_c100;        /* prumerna teplota OCXO [0,01 C] */
    uint8_t  seg, _pad;        /* segment = beh OCXO bez vypnuti napajeni (posun kodu po zapnuti) */
} hl_point_t;

typedef struct {
    uint32_t   magic;
    uint16_t   n;              /* platnych bodu (serazene od nejstarsiho) */
    uint8_t    seg, _pad;
    hl_point_t pt[HL_N];
} hl_t;

typedef struct { double a, b; uint32_t n; uint8_t ok; } hl_fit_t;          /* a [LSB/h], b [LSB/C] */

#define HL_HZN 3u
typedef struct {
    uint8_t  use_model;                  /* rozhodnuti podle horizontu 4 h */
    uint32_t points, trials[HL_HZN];     /* horizonty 1, 4, 8 h */
    double   hold_ns[HL_HZN], model_ns[HL_HZN];   /* efektivni chyba casu [ns] */
    hl_fit_t fit;
} hl_result_t;

static const uint8_t HL_H[HL_HZN] = { 1u, 4u, 8u };

static inline void hl_reset(hl_t *h) { h->magic = HL_MAGIC; h->n = 0u; h->seg = 0u; h->_pad = 0u; }

static inline int hl_valid(const hl_t *h) { return h->magic == HL_MAGIC && h->n <= HL_N; }

/* Po zapnuti napajeni: dalsi body patri do noveho segmentu. */
static inline void hl_new_segment(hl_t *h) { if (h->n) h->seg = (uint8_t)(h->pt[h->n - 1u].seg + 1u); }

/* @return 1 = pridano (hodina musi byt novejsi nez posledni). */
static inline int hl_add(hl_t *h, uint32_t hour, double code, double temp_c)
{
    if (h->n && hour <= h->pt[h->n - 1u].hour) return 0;
    if (h->n == HL_N) { for (uint32_t i = 1u; i < HL_N; i++) h->pt[i - 1u] = h->pt[i]; h->n--; }
    hl_point_t *p = &h->pt[h->n++];
    p->hour = hour; p->code = (float)code; p->temp_c100 = (int16_t)lround(temp_c * 100.0); p->seg = h->seg; p->_pad = 0u;
    return 1;
}

/* Nejmensi ctverce kod = c_seg + a*hodina + b*teplota nad body pred indexem `end` (nejvys HL_FIT_WIN). Kazdy segment
 * ma vlastni prah (odecita se jeho prumer). */
static inline hl_fit_t hl_fit(const hl_t *h, uint32_t end)
{
    hl_fit_t f = { 0.0, 0.0, 0u, 0u };
    const uint32_t lo = (end > HL_FIT_WIN) ? end - HL_FIT_WIN : 0u;
    double shh = 0.0, stt = 0.0, sht = 0.0, shy = 0.0, sty = 0.0;
    for (uint32_t i = lo; i < end; ) {
        uint32_t j = i;
        double mh = 0.0, mt = 0.0, my = 0.0;
        for (; j < end && h->pt[j].seg == h->pt[i].seg; j++) {
            mh += (double)(h->pt[j].hour - h->pt[lo].hour); mt += 0.01 * h->pt[j].temp_c100; my += h->pt[j].code;
        }
        const uint32_t m = j - i;
        mh /= m; mt /= m; my /= m;
        for (uint32_t k = i; k < j; k++) {
            const double x = (double)(h->pt[k].hour - h->pt[lo].hour) - mh, t = 0.01 * h->pt[k].temp_c100 - mt,
                         y = h->pt[k].code - my;
            shh += x * x; stt += t * t; sht += x * t; shy += x * y; sty += t * y;
        }
        if (m >= 2u) f.n += m;
        i = j;
    }
    if (f.n < HL_FIT_MIN || shh <= 0.0) return f;
    const double det = shh * stt - sht * sht;
    if (stt / f.n > 0.01 && det > 1e-6 * shh * stt) {      /* teplota se hybala (sd > 0,1 C) a neni jen kopie casu */
        f.a = (shy * stt - sty * sht) / det;
        f.b = (sty * shh - shy * sht) / det;
    } else {
        f.a = shy / shh;
    }
    f.ok = 1u;
    return f;
}

/* Zmena kodu proti drzenemu po `hours` hodinach od ztraty GPS a pri zmene teploty `dtemp` [C]. */
static inline double hl_delta(const hl_fit_t *f, double hours, double dtemp) { return f->ok ? f->a * hours + f->b * dtemp : 0.0; }

/* Zpetne zkousky: od kazdeho bodu `i` (drzen kod bodu i-1) pres H navazujicich hodin tehoz segmentu; fit jen z bodu
 * pred `i`. `kdac` = |df/f| na 1 LSB. */
static inline void hl_verify(const hl_t *h, double kdac, hl_result_t *r)
{
    const uint32_t n = h->n;
    double sh[HL_HZN] = { 0.0 }, sm[HL_HZN] = { 0.0 };
    r->points = n; r->use_model = 0u;
    for (uint32_t z = 0; z < HL_HZN; z++) { r->trials[z] = 0u; r->hold_ns[z] = 0.0; r->model_ns[z] = 0.0; }
    r->fit = hl_fit(h, n);
    for (uint32_t i = HL_FIT_MIN; i < n; i++) {
        const hl_point_t *p0 = &h->pt[i - 1u];
        const hl_fit_t f = hl_fit(h, i);
        if (!f.ok) continue;
        double eh = 0.0, em = 0.0;
        uint32_t z = 0u;
        for (uint32_t k = 0; k < HL_H[HL_HZN - 1u] && i + k < n; k++) {
            const hl_point_t *p = &h->pt[i + k];
            if (p->seg != p0->seg || p->hour != p0->hour + 1u + k) break;      /* dira: zkouska konci */
            eh += (double)p0->code - p->code;
            em += (double)p0->code + hl_delta(&f, 1.0 + k, 0.01 * (p->temp_c100 - p0->temp_c100)) - p->code;
            if (z < HL_HZN && k + 1u == HL_H[z]) {
                const double s = kdac * 3600.0 * 1e9;
                sh[z] += (eh * s) * (eh * s); sm[z] += (em * s) * (em * s); r->trials[z]++; z++;
            }
        }
    }
    for (uint32_t z = 0; z < HL_HZN; z++)
        if (r->trials[z]) { r->hold_ns[z] = sqrt(sh[z] / r->trials[z]); r->model_ns[z] = sqrt(sm[z] / r->trials[z]); }
    r->use_model = (uint8_t)(r->fit.ok && r->trials[1] >= HL_TRIALS_MIN && r->model_ns[1] < HL_GAIN * r->hold_ns[1]);
}

#endif /* HOLDOVER_LEARN_H */
