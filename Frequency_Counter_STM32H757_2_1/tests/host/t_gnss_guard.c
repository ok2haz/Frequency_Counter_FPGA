/* Host test gnss_guard.h (STATUS #464).
 *   zig cc -std=c11 -O2 -Wall -Wextra -ICM7/Core/Inc tests/host/t_gnss_guard.c -lm -o t && ./t
 */
#include <stdio.h>
#include <stdlib.h>
#include "gnss_guard.h"

static int fails;
#define OK(c, ...) do { if (!(c)) { fails++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint64_t s_r = 0x1234567890ABCDEFull;
static double urand(void) { s_r ^= s_r << 13; s_r ^= s_r >> 7; s_r ^= s_r << 17; return (double)(s_r >> 11) / 9007199254740992.0; }
static double grand(void) { const double u = urand() + 1e-300, v = urand(); return sqrt(-2.0 * log(u)) * cos(6.283185307179586 * v); }

/* smisena poloha, aby v testu nebyly skutecne souradnice */
#define LAT0 50.0
#define LON0 15.0

static gg_in_t nominal(void)
{
    gg_in_t in;
    memset(&in, 0, sizeof in);
    in.fix3d = 1u; in.armed = 1u;
    in.ncn0 = 10u;
    static const uint8_t c[10] = {45, 42, 40, 38, 36, 33, 30, 28, 25, 22};
    for (int i = 0; i < 10; i++) in.cn0[i] = (uint8_t)(c[i] + (int)(grand() * 1.0));
    in.lat_e7 = (int32_t)((LAT0 + grand() * 2e-5) * 1e7);        /* ~2 m */
    in.lon_e7 = (int32_t)((LON0 + grand() * 3e-5) * 1e7);
    return in;
}

/* n sekund: 1PPS se sumem 20 ns (hrubych 10 ns) a pripadnym driftem rate [ns/s] */
static int run(gg_t *g, int n, double rate, gg_in_t *fix, double *x_prev)
{
    int level = 0;
    static double t_drift;
    for (int i = 0; i < n; i++) {
        t_drift += rate;
        double x = 10.0 * floor((t_drift + 20.0 * grand()) / 10.0);
        gg_pps(g, x - *x_prev, 1u);
        *x_prev = x;
        gg_in_t in = nominal();
        if (fix) { if (fix->lat_e7) { in.lat_e7 = fix->lat_e7; in.lon_e7 = fix->lon_e7; }
                   if (fix->ncn0) { in.ncn0 = fix->ncn0; memcpy(in.cn0, fix->cn0, sizeof in.cn0); }
                   if (fix->jam_valid) { in.jam_valid = 1u; in.jam_ind = fix->jam_ind; } }
        level = gg_second(g, &in);
    }
    return level;
}

int main(void)
{
    static gg_t g;
    double x = 0.0;
    gg_in_t f;
    char r[96];

    /* 1) 6 h klidu: zadny poplach */
    gg_reset(&g);
    int bad = 0;
    for (int i = 0; i < 21600; i++) bad += run(&g, 1, 0.0, NULL, &x) != GG_OK;
    OK(bad == 0, "falesne poplachy: %d s (maska 0x%02X)", bad, g.mask);
    OK(g.base_cn0 > 35.0 && g.base_cn0 < 45.0, "obvykle C/N0 %g", g.base_cn0);

    /* 2) pomaly odtah 1PPS 10 ns/s -> NEDUVERA do 2 minut, po navratu OK */
    int lv = run(&g, 120, 10.0, NULL, &x);
    OK(lv == GG_UNTRUSTED && (g.mask & (1u << GG_I_DRIFT)), "odtah: uroven %d maska 0x%02X drift %g", lv, g.mask, g.drift_ns_s);
    lv = run(&g, 200, 0.0, NULL, &x);
    OK(lv == GG_OK, "navrat po odtahu: %d maska 0x%02X", lv, g.mask);

    /* 3) jeden skok 1 us -> PODEZRENI, po minute OK */
    x -= 1000.0;
    lv = run(&g, 1, 0.0, NULL, &x);
    OK(lv == GG_SUSPECT && (g.mask & (1u << GG_I_JUMP)), "skok: %d 0x%02X", lv, g.mask);
    lv = run(&g, 70, 0.0, NULL, &x);
    OK(lv == GG_OK, "po skoku: %d 0x%02X", lv, g.mask);

    /* 4) poloha o 2 km vedle sama -> jen PODEZRENI (mohl se prenest pristroj) */
    memset(&f, 0, sizeof f);
    f.lat_e7 = (int32_t)((LAT0 + 0.018) * 1e7); f.lon_e7 = (int32_t)(LON0 * 1e7);
    lv = run(&g, 30, 0.0, &f, &x);
    OK(lv == GG_SUSPECT && (g.mask & (1u << GG_I_POSFAR)), "poloha sama: %d 0x%02X dist %g", lv, g.mask, g.dist_m);
    /* ... spolu se stejne silnymi druzicemi -> NEDUVERA */
    f.ncn0 = 9u; for (int i = 0; i < 9; i++) f.cn0[i] = 50u;
    lv = run(&g, 40, 0.0, &f, &x);
    OK(lv == GG_UNTRUSTED, "podvrzeni: %d 0x%02X", lv, g.mask);
    gg_reason(g.mask, r, sizeof r);
    OK(strstr(r, "poloha") != NULL && strstr(r, "stejne") != NULL, "duvod '%s'", r);
    lv = run(&g, 100, 0.0, NULL, &x);
    OK(lv == GG_OK, "konec podvrzeni: %d 0x%02X", lv, g.mask);

    /* 5) ruseni: pokles vsech druzic + indikator modulu */
    memset(&f, 0, sizeof f);
    f.ncn0 = 6u; for (int i = 0; i < 6; i++) f.cn0[i] = (uint8_t)(22 + i);
    f.jam_valid = 1u; f.jam_ind = 180u;
    lv = run(&g, 30, 0.0, &f, &x);
    OK(lv == GG_SUSPECT && (g.mask & (1u << GG_I_CN0DROP)) && (g.mask & (1u << GG_I_JAM)), "ruseni: %d 0x%02X top %g base %g", lv, g.mask, g.cn0_top, g.base_cn0);

    /* 6) nezamcena smycka utikani nehlida (dosedani po startu) */
    gg_reset(&g); x = 0.0;
    for (int i = 0; i < 300; i++) {
        gg_pps(&g, 50.0, 1u);
        gg_in_t in = nominal(); in.armed = 0u;
        (void)gg_second(&g, &in);
    }
    OK(g.level == GG_OK, "bez zamceni: %d 0x%02X", g.level, g.mask);

    printf(fails ? "t_gnss_guard: %d FAIL\n" : "t_gnss_guard: PASS\n", fails);
    return fails ? 1 : 0;
}
