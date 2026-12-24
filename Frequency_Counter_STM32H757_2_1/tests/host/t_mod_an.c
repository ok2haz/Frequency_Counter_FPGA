/* Host test mod_an.h (#461): FM signal slozeny do zaznamu segmentu -> zdvih, perioda, mezery. */
#include <stdio.h>
#include "mod_an.h"

static int fails;
#define OK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } else printf("ok: %s\n", m); } while (0)
#define UNIT (10e-9 / 16384.0)
#define NS 400
#define PI 3.14159265358979323846

static fpga_v3_rec_t ring[NS];
static uint8_t flg[NS];
static int nr = NS;
static int get(uint32_t back, fpga_v3_rec_t *r, uint8_t *stm)
{
    if (back >= (uint32_t)nr) return 0;
    *r = ring[nr - 1 - back]; *stm = flg[nr - 1 - back];
    return 1;
}

int main(void)
{
    /* 1 MHz +- 1 kHz, modulace 2 Hz; segment 25 ms; predelicka 4 (hrany delene) */
    const double fc = 1e6, dev = 1e3, fm = 2.0, L = 0.025;
    double ph = 0.0, t = 0.0;
    uint64_t x = 0xFFFFFFF000ull;                       /* pres preteceni 40 b */
    const uint64_t t_base = 0xFFFFFFFF0000ull;          /* pres preteceni 48 b */
    for (int s = 0; s < NS; s++) {
        double sx = 0.0, st = 0.0, t0 = 0.0;
        uint32_t n = 0;
        const uint64_t x0 = x;
        while (t < (s + 1) * L) {
            const double f = (fc + dev * sin(2 * PI * fm * t)) / 4.0;
            const double te = t + (1.0 - ph) / f;       /* dalsi delena hrana */
            t = te; ph = 0.0;
            if (n == 0) t0 = te;
            sx += n; st += (te - t0) / UNIT; n++; x++;
        }
        ring[s] = (fpga_v3_rec_t){ .seg_idx = (uint16_t)(65500 + s), .ch = 0x20, .n = n, .x0 = x0 & 0xFFFFFFFFFFull,
                                   .t0 = (t_base + (uint64_t)(t0 / UNIT)) & 0xFFFFFFFFFFFFull,
                                   .sx = (uint64_t)sx, .st = (uint64_t)st };
    }
    static float out[512];
    mod_info_t m = mod_series(get, 0, 1, UNIT, out, 512);
    printf("  n %d f0 %.3f krok %.5f min %.1f max %.1f\n", m.n, m.f0, m.step_s, m.min, m.max);
    /* prumer pres 25 ms tlumi 2 Hz modulaci na sinc(0,05) */
    OK(m.n == NS - 1 && fabs(m.f0 - fc) < 2.0 && fabs(m.step_s - L) < 1e-4, "delka, stred, krok");
    OK(fabs(m.max - dev) < 15.0 && fabs(m.min + dev) < 15.0, "zdvih 1 kHz (vcetne preteceni citacu)");
    int zc = 0;
    for (int i = 1; i < m.n; i++) if (out[i - 1] < 0 && out[i] >= 0) zc++;
    OK(zc >= 19 && zc <= 21, "perioda modulace 2 Hz (20 cyklu za 10 s)");
    m = mod_series(get, 0, 4, UNIT, out, 512);
    OK(m.n == (NS - 1) / 4 && fabs(m.step_s - 0.1) < 1e-3, "decimace 4 -> krok 100 ms");
    flg[NS - 50] = MOD_AN_GAP;
    m = mod_series(get, 0, 1, UNIT, out, 512);
    OK(m.n == 49, "mezera ukonci radu");
    OK(mod_series(get, 1, 1, UNIT, out, 512).n == 0, "kanal bez zaznamu = prazdno");
    printf(fails ? "t_mod_an: FAIL\n" : "t_mod_an: PASS\n");
    return fails ? 1 : 0;
}
