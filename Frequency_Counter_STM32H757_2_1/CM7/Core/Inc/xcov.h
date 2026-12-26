/**
 * @file xcov.h
 * @brief Krizova (Groslambertova) kovariance dvou kanalu citace -- mereni pod vlastni podlahou (STATUS #460).
 *
 * Tentyz signal jde do A i B. Sum obou TDC je z velke casti nezavisly, takze se v soucinu rozdilu
 * zprumeruje a zustane jen to, co maji kanaly spolecne (zdroj proti referenci):
 *     AVAR_A(tau) = <dA^2>/2,   COV(tau) = <dA*dB>/2,   dA = rozdil prumeru dvou navazujicich bloku delky tau.
 * NEPOMUZE proti sumu spolecnemu obema kanalum (OCXO, Si5356, preslech A-B).
 *
 * Tau = hradlo * 2^k. Uroven 0 jde z oken (krok = tau), vyssi urovne z pulbloku (krok = tau/2).
 * Kratka dira (<= 1 % pulbloku) se toleruje, delsi uroven rozpojí (soucty zustavaji).
 *
 * Ciste C bez HAL/RTOS (host test `tests/host/t_xcov.c`). Zapisuje jen FpgaTask, ctou kopie.
 */
#ifndef XCOV_H
#define XCOV_H

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "pow10i.h"
#include "str_copy.h"

#define XCOV_LEVELS      18u      /* tau = hradlo .. hradlo * 2^17 (0,25 s .. 9 h) */
#define XCOV_MIN_TERMS    8u      /* mene clenu = neukazovat */
#define XCOV_SIG_MATCH   1e-6     /* |fa - fb| / fa nad tim = na A a B nejsou stejne signaly */
#define XCOV_SIG_CHANGE  1e-5     /* skok proti referenci = jiny signal -> vynulovat */
#define XCOV_GLITCH      2e-8     /* rozdil dA - dB mezi sousednimi okny nad tim = porucha jednoho kanalu */

typedef struct {
    double   ra[4], rb[4];        /* posledni pulbloky (nejstarsi prvni) */
    double   sum_a, sum_b;        /* rozpracovany pulblok */
    uint32_t cnt;                 /* oken v rozpracovanem pulbloku */
    uint32_t nr;                  /* platnych pulbloku v ringu (max 4) */
    double   saa, sbb, sab, sp2;  /* soucty dA^2, dB^2, dA*dB, (dA*dB)^2 */
    uint32_t n;                   /* pocet clenu */
} xcov_level_t;

typedef struct {
    xcov_level_t lv[XCOV_LEVELS];
    double   f0;                  /* reference [Hz]; 0 = zatim zadne okno */
    double   gate_s;              /* delka okna [s] */
    double   last_a, last_b;      /* posledni prijate okno (y) */
    uint32_t last_seq;
    uint32_t windows;             /* prijatych oken od vynulovani */
    uint32_t gaps;                /* preruseni navaznosti */
    uint32_t glitches;            /* okna zahozena pro nesoulad A/B */
    uint32_t resets;              /* vynulovani pro jiny signal / hradlo / kanal */
    uint32_t differ;              /* okna, kde A a B nemely stejny kmitocet */
    uint8_t  ch;                  /* kanal prvniho slotu */
    uint8_t  have;                /* last_* platne */
} xcov_t;

typedef struct {
    double   tau_s;
    double   adev_a, adev_b;      /* bezna odchylka obou kanalu */
    double   xdev;                /* sqrt(COV), kdyz je prukazna; jinak horni mez */
    double   err;                 /* 1 sigma odmocniny (jen kdyz upper == 0) */
    uint32_t n;                   /* pocet clenu */
    uint8_t  upper;               /* 1 = xdev je jen horni mez ("<") */
    uint8_t  negative;            /* 1 = kovariance prukazne zaporna (preslech / soudelny kmitocet) */
} xcov_point_t;

static inline void xcov_reset(xcov_t *x)
{
    const uint32_t r = x->resets, g = x->gaps, gl = x->glitches, df = x->differ;
    memset(x, 0, sizeof *x);
    x->resets = r + 1u; x->gaps = g; x->glitches = gl; x->differ = df;
}

static inline uint32_t xcov_half_len(uint32_t k) { return k ? (1u << (k - 1u)) : 1u; }

static inline void xcov_term(xcov_level_t *l, double da, double db)
{
    const double p = da * db;
    l->saa += da * da; l->sbb += db * db; l->sab += p; l->sp2 += p * p; l->n++;
}

static inline void xcov_level_push(xcov_level_t *l, uint32_t k, double a, double b)
{
    l->sum_a += a; l->sum_b += b;
    if (++l->cnt < xcov_half_len(k)) return;
    const double ha = l->sum_a / (double)l->cnt, hb = l->sum_b / (double)l->cnt;
    l->sum_a = 0.0; l->sum_b = 0.0; l->cnt = 0u;
    l->ra[0] = l->ra[1]; l->ra[1] = l->ra[2]; l->ra[2] = l->ra[3]; l->ra[3] = ha;
    l->rb[0] = l->rb[1]; l->rb[1] = l->rb[2]; l->rb[2] = l->rb[3]; l->rb[3] = hb;
    if (l->nr < 4u) l->nr++;
    if (k == 0u) {
        if (l->nr >= 2u) xcov_term(l, l->ra[3] - l->ra[2], l->rb[3] - l->rb[2]);
    } else if (l->nr >= 4u) {
        xcov_term(l, 0.5 * ((l->ra[3] + l->ra[2]) - (l->ra[1] + l->ra[0])),
                     0.5 * ((l->rb[3] + l->rb[2]) - (l->rb[1] + l->rb[0])));
    }
}

/** `missing` oken chybi: urovne, pro ktere je to vic nez 1 % pulbloku, se rozpoji. */
static inline void xcov_gap(xcov_t *x, uint32_t missing)
{
    if (missing == 0u) return;
    x->gaps++;
    for (uint32_t k = 0; k < XCOV_LEVELS; k++) {
        xcov_level_t *l = &x->lv[k];
        if ((uint64_t)missing * 100u <= (uint64_t)xcov_half_len(k)) continue;
        l->sum_a = 0.0; l->sum_b = 0.0; l->cnt = 0u; l->nr = 0u;
    }
}

/**
 * Jedno platne okno obou kanalu ze stejneho hradla.
 * @param fa_hz, fb_hz  kmitocty [Hz] (> 0)
 * @param gate_s        delka okna [s]
 * @param seq           poradove cislo okna (mezera = zmeskana okna)
 * @param ch            ktery fyzicky kanal je prvni slot
 * @return 1 = zapocteno, 0 = zahozeno (porucha / ruzne signaly)
 */
static inline int xcov_feed(xcov_t *x, double fa_hz, double fb_hz, double gate_s, uint32_t seq, uint8_t ch)
{
    if (!(fa_hz > 0.0) || !(fb_hz > 0.0) || !(gate_s > 0.0)) return 0;
    if (fabs(fa_hz - fb_hz) > XCOV_SIG_MATCH * fa_hz) { x->differ++; x->have = 0u; return 0; }
    if (x->f0 > 0.0 && (ch != x->ch || fabs(gate_s - x->gate_s) > 0.1 * x->gate_s
                        || fabs(fa_hz / x->f0 - 1.0) > XCOV_SIG_CHANGE)) xcov_reset(x);
    if (x->f0 == 0.0) { x->f0 = fa_hz; x->gate_s = gate_s; x->ch = ch; }
    const double a = fa_hz / x->f0 - 1.0, b = fb_hz / x->f0 - 1.0;
    if (x->windows) {
        uint32_t missing = seq - x->last_seq - 1u;
        if (missing > 0x00FFFFFFu) missing = 0x00FFFFFFu;          /* skok zpet / restart zdroje */
        if (x->have && missing == 0u && fabs((a - x->last_a) - (b - x->last_b)) > XCOV_GLITCH) {
            x->glitches++; x->have = 0u;
            return 0;                                              /* dira se zapocte u dalsiho okna */
        }
        xcov_gap(x, missing);
    }
    for (uint32_t k = 0; k < XCOV_LEVELS; k++) xcov_level_push(&x->lv[k], k, a, b);
    x->last_a = a; x->last_b = b; x->last_seq = seq; x->have = 1u; x->windows++;
    return 1;
}

/** Bod grafu pro uroven `k`. @return 1 = dost clenu. */
static inline int xcov_point(const xcov_t *x, uint32_t k, xcov_point_t *p)
{
    if (k >= XCOV_LEVELS) return 0;
    const xcov_level_t *l = &x->lv[k];
    if (l->n < XCOV_MIN_TERMS) return 0;
    const double n = (double)l->n;
    const double cov = l->sab / (2.0 * n);
    double var = l->sp2 / n - (l->sab / n) * (l->sab / n);
    if (var < 0.0) var = 0.0;
    const double serr = sqrt(var / (n * 0.5)) / 2.0;              /* sousedni cleny se prekryvaji: n_ef = n/2 */
    memset(p, 0, sizeof *p);
    p->tau_s  = x->gate_s * (double)(1u << k);
    p->adev_a = sqrt(l->saa / (2.0 * n));
    p->adev_b = sqrt(l->sbb / (2.0 * n));
    p->n      = l->n;
    if (cov > 2.0 * serr) {
        p->xdev = sqrt(cov);
        p->err  = 0.5 * (sqrt(cov + serr) - sqrt(cov - serr));
    } else {
        p->upper    = 1u;
        p->negative = (cov < -2.0 * serr) ? 1u : 0u;
        p->xdev     = sqrt((cov > 0.0 ? cov : 0.0) + 2.0 * serr);
    }
    return 1;
}

/** Male cislo jako "2.1e-12" bez %f (nano.specs); <= 0 -> "-". */
static inline void xcov_fmt(char *b, size_t n, double v)
{
    if (!(v > 0.0)) { (void)snprintf(b, n, "-"); return; }
    int e = (int)floor(log10(v));
    int m = (int)(v * pow10i(-e) * 10.0 + 0.5);
    if (m >= 100) { m = 10; e++; }
    char t[40];   /* rozsahy int podle GCC; skutecny vysledek ma nejvys 8 znaku */
    (void)snprintf(t, sizeof t, "%d.%de%d", m / 10, m % 10, e);
    str_copy(b, n, t);
}

/* Rozhrani instance ve FpgaTasku (freertos_task_fpga.c). */
void     xcov_app_enable(uint8_t on);      /* 1 = sbirat (a vynutit mereni obou kanalu), 0 = stop */
uint8_t  xcov_app_enabled(void);
void     xcov_app_reset(void);             /* zahodit soucty (provede FpgaTask) */
int      xcov_app_point(uint32_t k, xcov_point_t *p);
void     xcov_app_info(uint32_t *windows, uint32_t *gaps, uint32_t *glitches, uint32_t *resets,
                       uint32_t *differ, double *f0_hz, double *gate_s);

#endif /* XCOV_H */
