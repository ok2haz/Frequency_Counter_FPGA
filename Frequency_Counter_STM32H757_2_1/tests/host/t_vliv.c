/* Host test vysetrovatele vlivu (CM7/Core/Inc/vliv.h): umele segmenty s driftem, sumem, posunem faze ve zmenenem
 * stavu a vypadky signalu. cc -std=c11 -O2 -ICM7/Core/Inc tests/host/t_vliv.c -lm */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "vliv.h"

#define UNIT_S   (1e-8 / 16384.0)
#define SEG_S    0.025

static double rnd(void) { return ((double)rand() + 0.5) / ((double)RAND_MAX + 1.0); }
static double gauss(void) { return sqrt(-2.0 * log(rnd())) * cos(6.283185307179586 * rnd()); }

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL radek %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

/* Scenar signalu: chyba kmitoctu (vuci f0), linearni drift kmitoctu [1/s], posun faze ve zmenenem stavu. */
typedef struct {
    double f_in, ferr, drift, eff, noise, blockn;       /* blockn = spolecny sum celeho bloku [s] */
    unsigned plog2;
} sc_t;

/* Zaznam segmentu seg: zpozdeni hran = d (posun + drift) v celem segmentu. */
static void make_rec(const sc_t *s, uint32_t seg, double d, uint64_t t_base, uint64_t x_lost, fpga_v3_rec_t *r)
{
    const double fp = s->f_in * (1.0 + s->ferr) / (double)(1u << s->plog2);
    const double t0 = seg * SEG_S;
    const uint64_t k0 = (uint64_t)ceil(t0 * fp), k1 = (uint64_t)ceil((t0 + SEG_S) * fp) - 1u;
    const uint32_t n = (uint32_t)(k1 - k0 + 1u);
    memset(r, 0, sizeof *r);
    r->ch = (uint8_t)(s->plog2 << 4);
    r->seg_idx = (uint16_t)seg;
    r->n = n;
    r->x0 = (k0 - x_lost + 0xFFFFFFF000ull) & 0xFFFFFFFFFFull;          /* preteceni citace hran behem pokusu */
    r->sx = (uint64_t)n * (n - 1u) / 2u;
    const double drift = 0.5 * s->drift * t0 * t0;
    const double first = (double)k0 / fp + d + drift, mean = 0.5 * (double)(n - 1u) / fp + s->noise * gauss();
    r->t0 = (uint64_t)(llround(first / UNIT_S) + (long long)t_base) & 0xFFFFFFFFFFFFull;
    r->st = (uint64_t)llround(mean * n / UNIT_S);
}

/* Cely pokus: nb bloku po 2,5 s (prvnich 0,6 s se zahodi). lost_at >= 0: v bloku lost_at chybi 500 hran. */
static uint32_t run(const sc_t *s, uint32_t nb, int lost_at, double *eff, double *ci, int *dead)
{
    vl_ph_t p;
    memset(&p, 0, sizeof p);
    const uint64_t t_base = 0xFFFFF0000000ull;                 /* preteceni casu TDC */
    uint64_t lost = 0u;
    uint32_t seg = 0u;
    for (; seg < 60u; seg++) {                                 /* 1,5 s v beznem stavu na f0 */
        fpga_v3_rec_t r;
        make_rec(s, seg, 0.0, t_base, lost, &r);
        vl_phase(&p, &r, UNIT_S, NULL);
    }
    if (!vl_fix_f0(&p)) return 0u;
    static double v[VL_MAX_BLOCKS];
    for (uint32_t k = 0u; k < nb; k++) {
        const double bn = s->blockn * gauss();
        vl_block_start(&p);
        for (uint32_t i = 0u; i < 100u; i++, seg++) {
            fpga_v3_rec_t r;
            if (lost_at >= 0 && k == (uint32_t)lost_at && i == 50u) lost = 500u;
            make_rec(s, seg, (vl_state(k) ? s->eff : 0.0) + bn, t_base, lost, &r);
            double x;
            if (vl_phase(&p, &r, UNIT_S, &x) && i >= 24u) vl_block_add(&p, x);
        }
        v[k] = vl_block_end(&p);
    }
    if (dead) *dead = p.dead;
    return vl_result(v, nb, eff, ci);
}

int main(void)
{
    srand(1u);
    double m, c;
    int dead;
    /* 1) posun 40 ps pri sumu 5 ps a chybe f0 1e-9 */
    sc_t s = {10000000.0, 1e-9, 0.0, 40e-12, 5e-12, 0.0, 4u};
    uint32_t n = run(&s, 32u, -1, &m, &c, &dead);
    CHECK(n == 32u && !dead && fabs(m - 40e-12) < 1.5e-12 && c < 2e-12, "posun 40 ps: n %u m %.3g ci %.3g", n, m, c);
    /* 2) zadny vliv */
    sc_t z = {150000000.0, 2e-9, 0.0, 0.0, 5e-12, 0.0, 3u};
    n = run(&z, 32u, -1, &m, &c, &dead);
    CHECK(n == 32u && fabs(m) < 2.5 * c && c < 2e-12, "zadny vliv: m %.3g ci %.3g", m, c);
    /* 3) zaporny posun 500 ps (preslech) a drift kmitoctu 2e-11/s (kvadraticky ve fazi: 70 ns za pokus) */
    sc_t d = {10000000.0, -3e-9, 2e-11, -500e-12, 5e-12, 0.0, 4u};
    n = run(&d, 32u, -1, &m, &c, &dead);
    CHECK(n == 32u && !dead && fabs(m + 500e-12) < 2e-12 && c < 3e-12, "drift: n %u m %.4g ci %.3g", n, m, c);
    n = run(&d, 16u, -1, &m, &c, &dead);
    CHECK(n == 16u && fabs(m + 500e-12) < 3e-12, "drift 16 bloku: n %u m %.4g", n, m);
    /* 4) interval: 40 behu bez vlivu se sumem bloku, 95 % intervalu ma obsahovat nulu */
    sc_t b = {10000000.0, 0.0, 0.0, 0.0, 5e-12, 10e-12, 4u};
    int cover = 0;
    for (int k = 0; k < 40; k++) {
        run(&b, 32u, -1, &m, &c, &dead);
        if (fabs(m) <= c) cover++;
    }
    CHECK(cover >= 35, "pokryti intervalu %d/40", cover);
    /* 4b) pomaly sum bloku (AR(1) rho 0,8): interval ma byt spis opatrny */
    {
        cover = 0;
        for (int k = 0; k < 40; k++) {
            double v[32], w = 0.0;
            for (int i = 0; i < 32; i++) { w = 0.8 * w + 0.6 * 10e-12 * gauss(); v[i] = w; }
            vl_result(v, 32u, &m, &c);
            if (fabs(m) <= c) cover++;
        }
        CHECK(cover >= 37, "AR(1) pokryti %d/40", cover);
    }
    /* 5) ztracene hrany (500 period v bloku 20): kanal se vyradi, bloky pred nim se pocitaji */
    n = run(&s, 32u, 20, &m, &c, &dead);
    CHECK(dead && n == 20u, "ztracene hrany: dead %d n %u", dead, n);
    n = run(&s, 32u, 3, &m, &c, &dead);
    CHECK(dead && n == 0u, "ztracene hrany na zacatku: dead %d n %u", dead, n);
    /* 6) posloupnost a kvantily */
    {
        static const uint8_t tm[16] = {0, 1, 1, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 1, 1, 0};
        for (uint32_t k = 0u; k < 16u; k++) CHECK(vl_state(k) == tm[k], "stav %u", k);
        CHECK(fabs(vl_t975(7u) - 2.365) < 1e-3 && vl_t975(200u) > 1.9 && vl_t975(200u) < 2.0, "kvantily");
    }
    /* 7) zmena predelicky behem pokusu: kanal se zneplatni */
    {
        vl_ph_t p;
        memset(&p, 0, sizeof p);
        fpga_v3_rec_t r;
        sc_t a = {10000000.0, 0.0, 0.0, 0.0, 0.0, 0.0, 4u};
        make_rec(&a, 0u, 0.0, 0u, 0u, &r); vl_phase(&p, &r, UNIT_S, NULL);
        a.plog2 = 0u;
        make_rec(&a, 1u, 0.0, 0u, 0u, &r); vl_phase(&p, &r, UNIT_S, NULL);
        CHECK(p.dead == 1u && !vl_fix_f0(&p), "predelicka: dead %u", p.dead);
    }
    /* 8) neplatne bloky se vynechaji; malo bloku = bez vysledku */
    {
        double v[16];
        for (int i = 0; i < 16; i++) v[i] = vl_state((uint32_t)i) ? 3e-12 : 0.0;
        v[5] = NAN; v[9] = NAN;
        n = vl_result(v, 16u, &m, &c);
        CHECK(n == 14u && fabs(m - 3e-12) < 1e-15, "neplatne: n %u m %.3g", n, m);
        for (int i = 6; i < 16; i++) v[i] = NAN;
        n = vl_result(v, 16u, &m, &c);
        CHECK(n == 0u, "malo bloku: n %u", n);
    }
    printf("t_vliv: %s", fails ? "FAIL" : "PASS");
    if (fails) printf(" (%d)", fails);
    printf("\n");
    return fails ? 1 : 0;
}
