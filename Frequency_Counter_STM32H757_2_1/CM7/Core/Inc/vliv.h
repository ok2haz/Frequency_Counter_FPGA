/**
 * @file    vliv.h
 * @brief   Vysetrovatel vlivu (STATUS #475): posun faze A a B pri stridavem prepinani jednoho vlivu.
 *
 * @details Ciste vypocty (hlavickove, host test `tests/host/t_vliv.c`), bez HAL. Pokus jde po blocich; stav bloku
 *          (bezny / zmeneny) stridá Thue-Morseova posloupnost ABBA BAAB..., ktera je na nasobcich 8 bloku kolma na
 *          linearni i kvadraticky drift. Efekt = koeficient stavu z prokladu p = a + b k + c k^2 + E s (nejmensi ctverce),
 *          95% interval ze zbytku (Student). Stavy se strida rychle, takze pomaly (kladne korelovany) sum efekt zkresli
 *          mene, nez odpovida rozptylu zbytku - interval je u nej spis opatrny (test 4b).
 *          Faze zaznamu: x = t - n_hran / f0 [s] z tezist segmentu, sbirana prubezne (unwrap t0 48 b a x0 40 b). Vypadek
 *          signalu nebo ztracene hrany (skok faze nad VL_SLIP_S) kanal z pokusu vyradi: faze uz neni srovnatelna.
 */
#ifndef VLIV_H
#define VLIV_H

#include <stdint.h>
#include <string.h>
#include <math.h>
#include "fpga_v3.h"

#define VL_MAX_BLOCKS  64u
#define VL_MIN_REC     10u              /* nejmene zaznamu pro platny blok */
#define VL_SLIP_S      20e-9            /* skok faze proti dosavadnimu tempu: vypadek signalu / ztracene hrany */

/* Bezny (0) / zmeneny (1) stav bloku k (Thue-Morse: 0110 1001 1001 0110 ...). */
static inline uint8_t vl_state(uint32_t k)
{
    uint32_t v = k;
    v ^= v >> 16; v ^= v >> 8; v ^= v >> 4; v ^= v >> 2; v ^= v >> 1;
    return (uint8_t)(v & 1u);
}

/* Prubezna faze jednoho kanalu. */
typedef struct {
    uint8_t  have, dead, plog2, have_rate;
    uint64_t x0, t0;                    /* posledni platny zaznam */
    double   xc, tc;                    /* jeho teziste */
    double   t_rel, x_rel;              /* soucet prirustku od prvniho zaznamu [s], [hrany za predelickou] */
    double   f0;                        /* hran za predelickou za sekundu; 0 = jeste neurceno */
    double   rate;                      /* posledni tempo faze (pro odhaleni skoku) */
    double   sum;                       /* soucet faze v rozpracovanem bloku [s] */
    uint32_t n;                         /* pocet zaznamu v bloku */
} vl_ph_t;

/* Prida zaznam. @return 1 = faze *out [s] platna (az po urceni f0) */
static inline int vl_phase(vl_ph_t *p, const fpga_v3_rec_t *r, double unit_s, double *out)
{
    if (p->dead || r->n < 2u || (r->flags & FPGA_V3_R_INVALID)) return 0;
    const uint8_t plog2 = FPGA_V3_REC_PLOG2(r);
    if (plog2 == 7u) return 0;
    const double xc = (double)r->sx / r->n, tc = (double)r->st / r->n;
    if (!p->have) {
        p->have = 1u; p->plog2 = plog2; p->t_rel = 0.0; p->x_rel = 0.0;
    } else {
        if (plog2 != p->plog2) { p->dead = 1u; return 0; }
        const double dt = ((double)((r->t0 - p->t0) & 0xFFFFFFFFFFFFull) + tc - p->tc) * unit_s;
        const double dx = (double)((r->x0 - p->x0) & 0xFFFFFFFFFFull) + xc - p->xc;
        if (p->f0 > 0.0 && dt > 0.0) {
            const double res = dt - dx / p->f0;
            if (p->have_rate && fabs(res - p->rate * dt) > VL_SLIP_S) { p->dead = 1u; return 0; }
            p->rate = res / dt;
            p->have_rate = 1u;
        }
        p->t_rel += dt;
        p->x_rel += dx;
    }
    p->x0 = r->x0; p->t0 = r->t0; p->xc = xc; p->tc = tc;
    if (!(p->f0 > 0.0)) return 0;
    if (out) *out = p->t_rel - p->x_rel / p->f0;
    return 1;
}

/* Urci f0 z nasbiraneho useku (volat po ~1 s v beznem stavu). @return 0 = malo dat */
static inline int vl_fix_f0(vl_ph_t *p)
{
    if (!p->have || p->dead || !(p->t_rel > 0.2) || !(p->x_rel > 0.0)) return 0;
    p->f0 = p->x_rel / p->t_rel;
    return 1;
}

static inline void vl_block_start(vl_ph_t *p) { p->sum = 0.0; p->n = 0u; }

static inline void vl_block_add(vl_ph_t *p, double phase) { p->sum += phase; p->n++; }

/* Prumerna faze bloku [s]; NaN = malo zaznamu nebo vyrazeny kanal. */
static inline double vl_block_end(const vl_ph_t *p)
{
    return (!p->dead && p->n >= VL_MIN_REC) ? p->sum / (double)p->n : (double)NAN;
}

/* Kvantil Studentova rozdeleni pro 95% oboustranny interval. */
static inline double vl_t975(uint32_t df)
{
    static const float t[30] = {12.706f, 4.303f, 3.182f, 2.776f, 2.571f, 2.447f, 2.365f, 2.306f, 2.262f, 2.228f,
                                2.201f, 2.179f, 2.160f, 2.145f, 2.131f, 2.120f, 2.110f, 2.101f, 2.093f, 2.086f,
                                2.080f, 2.074f, 2.069f, 2.064f, 2.060f, 2.056f, 2.052f, 2.048f, 2.045f, 2.042f};
    if (df == 0u) return 0.0;
    if (df <= 30u) return (double)t[df - 1u];
    return (df <= 60u) ? 2.01 : 1.98;
}

/**
 * Vysledek z hodnot bloku v[0..nb-1] (NaN = neplatny).
 * @param effect  efekt "zmeneny - bezny" [s]
 * @param ci      polovina 95% intervalu [s]
 * @return pocet platnych bloku; 0 = vysledek neni (malo bloku v nekterem stavu)
 */
static inline uint32_t vl_result(const double *v, uint32_t nb, double *effect, double *ci)
{
    double A[4][5];                             /* normalni rovnice, 5. sloupec = prava strana */
    double inv[4][4];
    memset(A, 0, sizeof A);
    *effect = 0.0; *ci = 0.0;
    double ref = 0.0;
    uint32_t n = 0u, na = 0u, nbs = 0u;
    for (uint32_t k = 0u; k < nb; k++) {
        if (isnan(v[k])) continue;
        if (n == 0u) ref = v[k];
        const double u = ((double)k - 0.5 * (double)(nb - 1u)) / (double)nb;
        const double s = vl_state(k) ? 0.5 : -0.5;
        const double f[4] = {1.0, u, u * u, s};
        for (int i = 0; i < 4; i++) {
            for (int j = 0; j < 4; j++) A[i][j] += f[i] * f[j];
            A[i][4] += f[i] * (v[k] - ref);
        }
        n++;
        if (vl_state(k)) nbs++; else na++;
    }
    if (n < 8u || na < 3u || nbs < 3u) return 0u;
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) inv[i][j] = (i == j) ? 1.0 : 0.0;
    for (int c = 0; c < 4; c++) {               /* Gauss-Jordan s vyberem pivotu */
        int piv = c;
        for (int r = c + 1; r < 4; r++) if (fabs(A[r][c]) > fabs(A[piv][c])) piv = r;
        if (fabs(A[piv][c]) < 1e-12) return 0u;
        if (piv != c) {
            for (int j = 0; j < 5; j++) { const double t = A[c][j]; A[c][j] = A[piv][j]; A[piv][j] = t; }
            for (int j = 0; j < 4; j++) { const double t = inv[c][j]; inv[c][j] = inv[piv][j]; inv[piv][j] = t; }
        }
        const double d = A[c][c];
        for (int j = 0; j < 5; j++) A[c][j] /= d;
        for (int j = 0; j < 4; j++) inv[c][j] /= d;
        for (int r = 0; r < 4; r++) {
            if (r == c) continue;
            const double m = A[r][c];
            for (int j = 0; j < 5; j++) A[r][j] -= m * A[c][j];
            for (int j = 0; j < 4; j++) inv[r][j] -= m * inv[c][j];
        }
    }
    double rss = 0.0;
    for (uint32_t k = 0u; k < nb; k++) {
        if (isnan(v[k])) continue;
        const double u = ((double)k - 0.5 * (double)(nb - 1u)) / (double)nb;
        const double s = vl_state(k) ? 0.5 : -0.5;
        const double e = v[k] - ref - (A[0][4] + A[1][4] * u + A[2][4] * u * u + A[3][4] * s);
        rss += e * e;
    }
    *effect = A[3][4];
    const double se2 = rss / (double)(n - 4u) * inv[3][3];
    *ci = vl_t975(n - 4u) * sqrt(se2 > 0.0 ? se2 : 0.0);
    return n;
}

#endif /* VLIV_H */
