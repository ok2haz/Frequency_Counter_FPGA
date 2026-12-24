/* Host test jadra xcov.h (STATUS #460).
 *   python -m ziglang cc -std=c11 -O2 -Wall -Wextra -ICM7/Core/Inc tests/host/t_xcov.c -o t_xcov && ./t_xcov
 */
#include <stdio.h>
#include <stdlib.h>
#include "xcov.h"

static int fails;
#define OK(c, ...) do { if (!(c)) { fails++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint64_t s_r = 0x9E3779B97F4A7C15ull;
static double urand(void) { s_r ^= s_r << 13; s_r ^= s_r >> 7; s_r ^= s_r << 17; return (double)(s_r >> 11) / 9007199254740992.0; }
static double grand(void) { const double u = urand() + 1e-300, v = urand(); return sqrt(-2.0 * log(u)) * cos(6.283185307179586 * v); }

static void run(xcov_t *x, int n, double sc, double sa, double sb, uint32_t *seq, int gap_every)
{
    const double f0 = 1e7;
    for (int i = 0; i < n; i++) {
        const double c = sc * grand();
        (*seq)++;
        if (gap_every && (i % gap_every) == gap_every - 1) (*seq)++;          /* jedno zmeskane okno */
        (void)xcov_feed(x, f0 * (1.0 + c + sa * grand()), f0 * (1.0 + c + sb * grand()), 0.25, *seq, 0u);
    }
}

int main(void)
{
    static xcov_t x;
    xcov_point_t p;
    uint32_t seq = 0;

    /* 1) spolecny bily sum 5e-12, nezavisly 2e-11: ADEV_A ~ sqrt(sc^2 + sa^2), X ~ sc (detekce potrebuje hodne clenu) */
    run(&x, 400000, 5e-12, 2e-11, 1.5e-11, &seq, 0);
    for (uint32_t k = 0; k < 8; k++) {
        OK(xcov_point(&x, k, &p), "bod %u", k);
        const double m = sqrt((double)(1u << k));
        const double ea = sqrt(25e-24 + 4e-22) / m, ec = 5e-12 / m;
        OK(fabs(p.adev_a / ea - 1.0) < 0.05, "ADEV_A k=%u %g cekano %g", k, p.adev_a, ea);
        OK(!p.upper, "k=%u ma byt prukazne (n=%u x=%g)", k, p.n, p.xdev);
        OK(fabs(p.xdev / ec - 1.0) < 0.25, "X k=%u %g cekano %g err %g", k, p.xdev, ec, p.err);
    }
    OK(x.gaps == 0 && x.glitches == 0 && x.windows == 400000, "cista rada: gaps %u gl %u", x.gaps, x.glitches);

    /* 2) zadny spolecny sum: kovariance neprukazna -> horni mez hluboko pod ADEV_A */
    xcov_reset(&x); seq = 0;
    run(&x, 200000, 0.0, 2e-11, 2e-11, &seq, 0);
    OK(xcov_point(&x, 0, &p), "bod 0");
    OK(p.upper && !p.negative && p.xdev < 0.15 * p.adev_a, "nezavisle kanaly: upper %u X %g ADEV %g", p.upper, p.xdev, p.adev_a);

    /* 3) zaporna korelace (preslech) musi byt oznacena */
    xcov_reset(&x); seq = 0;
    for (int i = 0; i < 20000; i++) {
        const double c = 1e-11 * grand();
        (void)xcov_feed(&x, 1e7 * (1.0 + c), 1e7 * (1.0 - c), 0.25, ++seq, 0u);
    }
    OK(xcov_point(&x, 0, &p) && p.upper && p.negative, "zaporna kovariance: upper %u neg %u", p.upper, p.negative);

    /* 4) jednotliva chybejici okna: kratke urovne se rozpoji, dlouhe jedou dal */
    xcov_reset(&x); seq = 0;
    run(&x, 100000, 2e-12, 2e-11, 2e-11, &seq, 500);
    OK(x.gaps == 199 || x.gaps == 200, "pocet der %u", x.gaps);
    OK(xcov_point(&x, 12, &p), "tau 1024 s musi vzniknout i s dirami (n=%u)", x.lv[12].n);
    OK(xcov_point(&x, 0, &p) && fabs(p.adev_a / sqrt(4e-24 + 4e-22) - 1.0) < 0.05, "ADEV s dirami %g", p.adev_a);

    /* 5) jiny signal na B se nezapocita; skok spolecneho kmitoctu vynuluje; porucha jednoho kanalu se zahodi */
    xcov_reset(&x); seq = 0;
    OK(xcov_feed(&x, 1e7, 1e7 + 100.0, 0.25, 1, 0u) == 0 && x.differ >= 1, "ruzne signaly");
    run(&x, 100, 0.0, 1e-11, 1e-11, &seq, 0);
    const uint32_t r0 = x.resets;
    OK(xcov_feed(&x, 1e7 * (1.0 + 1e-4), 1e7 * (1.0 + 1e-4), 0.25, seq + 1u, 0u) == 1 && x.resets == r0 + 1u && x.windows == 1u, "skok kmitoctu");
    OK(xcov_feed(&x, 1e7 * (1.0 + 1e-4), 1e7 * (1.0 + 1e-4), 0.25, seq + 2u, 0u) == 1, "dalsi okno");
    OK(xcov_feed(&x, 1e7 * (1.0 + 1e-4 + 5e-8), 1e7 * (1.0 + 1e-4), 0.25, seq + 3u, 0u) == 0 && x.glitches == 1u, "porucha jednoho kanalu");
    OK(xcov_feed(&x, 1e7 * (1.0 + 1e-4 + 5e-8), 1e7 * (1.0 + 1e-4 + 5e-8), 0.25, seq + 4u, 0u) == 1, "spolecny skok projde");
    OK(xcov_feed(&x, 1e7 * (1.0 + 1e-4), 1e7 * (1.0 + 1e-4), 1.0, seq + 5u, 0u) == 1 && x.windows == 1u, "zmena hradla nuluje");

    printf(fails ? "t_xcov: %d FAIL\n" : "t_xcov: PASS\n", fails);
    return fails ? 1 : 0;
}
