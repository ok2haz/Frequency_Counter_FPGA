/* Host test holdover_learn.h (#463): se starnutim a teplotnim koeficientem se model pouzije, na nahodne prochazce ne. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "holdover_learn.h"

static int fails;
#define OK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } else printf("ok: %s\n", m); } while (0)
static double rnd(void) { double s = 0; for (int i = 0; i < 12; i++) s += rand() / (double)RAND_MAX; return s - 6.0; }

int main(void)
{
    static hl_t h;
    hl_result_t r;
    const double K = 3.85e-11;
    srand(7);

    /* starnuti 0,8 LSB/h, teplota +-1 C s koeficientem -6 LSB/C, sum 0,5 LSB */
    hl_reset(&h);
    for (uint32_t i = 0; i < 300u; i++) {
        const double t = 45.0 + sin(i * 2.0 * 3.14159265 / 24.0);
        hl_add(&h, 490000u + i, 24000.0 + 0.8 * i - 6.0 * (t - 45.0) + 0.5 * rnd(), t);
    }
    hl_verify(&h, K, &r);
    printf("  a %.3f LSB/h, b %.2f LSB/C, 4 h: drzeni %.0f ns, model %.0f ns, zkousek %u\n", r.fit.a, r.fit.b,
           r.hold_ns[1], r.model_ns[1], (unsigned)r.trials[1]);
    OK(fabs(r.fit.a - 0.8) < 0.05 && fabs(r.fit.b + 6.0) < 0.3, "fit najde starnuti i teplotni koeficient");
    OK(r.use_model && r.model_ns[1] < 0.3 * r.hold_ns[1], "model porazi drzeni");

    /* cista nahodna prochazka: model nesmi byt pouzit */
    hl_reset(&h);
    double c = 24000.0;
    for (uint32_t i = 0; i < 300u; i++) { c += 1.5 * rnd(); hl_add(&h, 490000u + i, c, 45.0); }
    hl_verify(&h, K, &r);
    printf("  prochazka 4 h: drzeni %.0f ns, model %.0f ns\n", r.hold_ns[1], r.model_ns[1]);
    OK(!r.use_model, "na nahodne prochazce se model nepouzije");

    /* skok kodu po zapnuti napajeni = novy segment, fit ho neuvidi jako starnuti */
    hl_reset(&h);
    for (uint32_t i = 0; i < 100u; i++) hl_add(&h, 490000u + i, 24000.0 + 0.5 * i + 0.3 * rnd(), 45.0);
    hl_new_segment(&h);
    for (uint32_t i = 120u; i < 220u; i++) hl_add(&h, 490000u + i, 23000.0 + 0.5 * i + 0.3 * rnd(), 45.0);
    hl_verify(&h, K, &r);
    OK(fabs(r.fit.a - 0.5) < 0.03, "posun mezi segmenty neovlivni starnuti");

    /* malo dat */
    hl_reset(&h);
    for (uint32_t i = 0; i < 30u; i++) hl_add(&h, 490000u + i, 24000.0, 45.0);
    hl_verify(&h, K, &r);
    OK(!r.use_model && !r.fit.ok && hl_delta(&r.fit, 4.0, 0.0) == 0.0, "pod 48 bodu zadny model");

    /* kruh a poradi */
    hl_reset(&h);
    for (uint32_t i = 0; i < HL_N + 10u; i++) hl_add(&h, 1000u + i, 1.0, 45.0);
    OK(h.n == HL_N && h.pt[0].hour == 1010u && !hl_add(&h, 1000u, 1.0, 45.0), "preplneni zahodi nejstarsi, starsi hodina se nebere");
    OK(sizeof(hl_t) <= 4080u, "blob se vejde do sektoru");

    printf(fails ? "t_holdover: FAIL\n" : "t_holdover: PASS\n");
    return fails ? 1 : 0;
}
