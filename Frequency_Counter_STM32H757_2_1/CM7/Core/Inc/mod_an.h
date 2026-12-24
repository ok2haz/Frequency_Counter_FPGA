/**
 * @file mod_an.h
 * @brief Analyzator modulace (STATUS #461), 1. etapa: rada kmitoctu z kruhu segmentu v3 (25 ms, bez mrtve doby).
 * @details Ciste vypocty (hlavickove, host test `tests/host/t_mod_an.c`). Kmitocet mezi dvema segmenty = rozdil teziste
 *          indexu hran / rozdil teziste casu (teziste = x0 + sx/n, t0 + st/n) krat predelicka. Bere se jen nejnovejsi
 *          SOUVISLY usek zvoleneho kanalu; mezera nebo segment bez hran radu ukonci.
 */
#ifndef MOD_AN_H
#define MOD_AN_H

#include <stdint.h>
#include <math.h>
#include "fpga_v3.h"

#define MOD_AN_GAP  0x01u     /* = SEG_LOG_F_GAP: pred zaznamem je mezera */

typedef int (*mod_get_t)(uint32_t back, fpga_v3_rec_t *r, uint8_t *stm);   /* back 0 = nejnovejsi */

typedef struct {
    int    n;                 /* bodu */
    double f0;                /* prumer [Hz] */
    double step_s;            /* rozestup bodu [s] */
    double sd, min, max;      /* odchylky od f0 [Hz] */
} mod_info_t;

/* Stredni kmitocet mezi starsim `a` a novejsim `b`; 0 = nelze. */
static inline double mod_pair_hz(const fpga_v3_rec_t *a, const fpga_v3_rec_t *b, double unit_s, double *dt_s)
{
    if (a->n < 2u || b->n < 2u) return 0.0;
    const double dx = (double)((b->x0 - a->x0) & 0xFFFFFFFFFFull) + (double)b->sx / b->n - (double)a->sx / a->n;
    const double dt = (double)((b->t0 - a->t0) & 0xFFFFFFFFFFFFull) + (double)b->st / b->n - (double)a->st / a->n;
    if (dt <= 0.0 || dx <= 0.0) return 0.0;
    if (dt_s) *dt_s = dt * unit_s;
    return dx / (dt * unit_s) * (double)(1u << FPGA_V3_REC_PLOG2(b));
}

/**
 * Naplni `out` odchylkami od prumeru, chronologicky (out[0] nejstarsi).
 * @param dec     kolik segmentu (25 ms) na jeden bod (>= 1)
 * @param unit_s  jednotka casu FPGA [s]
 * @param max     velikost `out`
 */
static inline mod_info_t mod_series(mod_get_t get, uint8_t ch, uint32_t dec, double unit_s, float *out, int max)
{
    mod_info_t m = { 0, 0.0, 0.0, 0.0, 0.0, 0.0 };
    fpga_v3_rec_t r, newer = { 0 };
    uint16_t last_idx = 0u;
    uint8_t stm = 0u, have = 0u, gap_older = 0u;
    uint32_t cnt = 0u;
    double f_ref = 0.0, step = 0.0;
    if (dec == 0u) dec = 1u;
    for (uint32_t i = 0; m.n < max && get(i, &r, &stm); i++) {
        if ((r.ch & 1u) != ch) continue;
        if (r.n < 2u || (r.flags & FPGA_V3_R_INVALID)) break;
        if (have && (gap_older || r.seg_idx != (uint16_t)(last_idx - 1u))) break;
        last_idx = r.seg_idx; gap_older = (uint8_t)(stm & MOD_AN_GAP);
        if (!have) { newer = r; have = 1u; cnt = 0u; continue; }
        if (++cnt < dec) continue;
        double dt = 0.0;
        const double f = mod_pair_hz(&r, &newer, unit_s, &dt);
        if (!(f > 0.0)) break;
        if (m.n == 0) f_ref = f;
        out[m.n++] = (float)(f - f_ref);      /* relativne k prvnimu bodu: float staci i pro 10 MHz */
        step += dt;
        newer = r; cnt = 0u;
    }
    if (m.n == 0) return m;
    for (int a = 0, b = m.n - 1; a < b; a++, b--) { const float t = out[a]; out[a] = out[b]; out[b] = t; }
    double s = 0.0, q = 0.0;
    for (int i = 0; i < m.n; i++) s += out[i];
    const double mean = s / m.n;
    m.f0 = f_ref + mean;
    m.step_s = step / m.n;
    m.min = 1e300; m.max = -1e300;
    for (int i = 0; i < m.n; i++) {
        const double d = out[i] - mean;
        out[i] = (float)d;
        q += d * d;
        if (d < m.min) m.min = d;
        if (d > m.max) m.max = d;
    }
    m.sd = (m.n > 1) ? sqrt(q / (m.n - 1)) : 0.0;
    return m;
}

#endif /* MOD_AN_H */
