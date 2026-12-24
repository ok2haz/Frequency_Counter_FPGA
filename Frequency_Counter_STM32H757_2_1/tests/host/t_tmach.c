/* Host test stroje casu (CM7/Core/Inc/tmach.h): umele segmenty A a B se sumem, skokem faze, skokem kmitoctu,
 * ztracenou hranou, kmitem a vypadkem. cc -std=c11 -O2 -ICM7/Core/Inc tests/host/t_tmach.c -lm */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "tmach.h"

#define UNIT_S   (1e-8 / 16384.0)     /* 100 MHz / 16384 */
#define SEG_S    0.025

typedef struct {
    double f_in;              /* kmitocet na vstupu [Hz] */
    unsigned plog2;
    double step_at, step_s;   /* skok faze (hrany od step_at o step_s pozdeji) */
    double f_at, f_y;         /* skok kmitoctu o f_y (pomerne) od f_at */
    double glitch_at, glitch_s, glitch_len;
    double drop_from, drop_to;
    double noise_s;           /* sum teziste segmentu */
    double beat_hz, beat_s;   /* periodicke zkresleni faze (TDC vs. hodiny): amplituda a kmitocet zazneje */
    double off_from, off_to;  /* kanal vypnuty (predelicka 7) */
    double sw_at, sw_f;       /* prepnuti predelicky na plog2 sw_p (a kmitocet sw_f) v case sw_at */
    unsigned sw_p;
    uint32_t bad_seg, lost;   /* v segmentu bad_seg chybi `lost` hran (zdroj kratce zastaven) */
    double sw_gap;            /* pred prepnutim predelicky tolik sekund bez zaznamu (neplatne) */
} sig_t;

static double rnd(void) { return ((double)rand() + 0.5) / ((double)RAND_MAX + 1.0); }
static double gauss(void) { return sqrt(-2.0 * log(rnd())) * cos(6.283185307179586 * rnd()); }

/* Zpozdeni hrany v case t [s]. */
static double delay(const sig_t *g, double t)
{
    double d = 0.0;
    if (g->step_s != 0.0 && t >= g->step_at) d += g->step_s;
    if (g->f_y != 0.0 && t >= g->f_at) d -= (t - g->f_at) * g->f_y;
    if (g->glitch_s != 0.0 && t >= g->glitch_at && t < g->glitch_at + g->glitch_len) d += g->glitch_s;
    if (g->beat_s != 0.0) d += g->beat_s * sin(6.283185307179586 * g->beat_hz * t);
    return d;
}

static void make_rec(const sig_t *g, uint32_t seg, unsigned ch, fpga_v3_rec_t *r)
{
    const int sw = g->sw_at > 0.0 && seg * SEG_S >= g->sw_at - 1e-9;
    const unsigned plog2 = sw ? g->sw_p : g->plog2;
    const double fp = ((sw && g->sw_f > 0.0) ? g->sw_f : g->f_in) / (double)(1u << plog2);
    const double t0 = seg * SEG_S, t1 = t0 + SEG_S;
    memset(r, 0, sizeof *r);
    r->ch = (uint8_t)(ch | (plog2 << 4));
    r->seg_idx = (uint16_t)seg;
    if (g->sw_gap > 0.0 && t0 >= g->sw_at - g->sw_gap - 1e-9 && t0 < g->sw_at + g->sw_gap - 1e-9) {
        r->flags = FPGA_V3_R_INVALID;                        /* jako na desce: cast se starou, cast s novou predelickou */
        return;
    }
    if (g->off_to > g->off_from && t0 >= g->off_from && t0 < g->off_to) { r->ch = (uint8_t)(ch | (7u << 4)); return; }
    if (sw && t0 < g->sw_at + SEG_S - 1e-9) r->flags = FPGA_V3_R_INVALID;       /* prechodny segment */
    if (g->drop_to > g->drop_from && t0 >= g->drop_from && t0 < g->drop_to) return;   /* bez signalu: n = 0 */
    const uint64_t k0 = (uint64_t)ceil(t0 * fp), k1 = (uint64_t)ceil(t1 * fp) - 1u;
    const uint32_t n = (uint32_t)(k1 - k0 + 1u);
    /* Soucet zpozdeni pres hrany: vzorkovano v 64 bodech segmentu (skoky uvnitr segmentu se rozdeli). */
    const double first = (double)k0 / fp + delay(g, (double)k0 / fp);
    double sum = 0.0;
    for (int i = 0; i < 64; i++) {
        const double frac = (i + 0.5) / 64.0;
        const double te = ((double)k0 + frac * (n - 1)) / fp;
        sum += te + delay(g, te) - first;
    }
    const double mean = sum / 64.0 + g->noise_s * gauss();
    const uint32_t miss = (g->lost && seg == g->bad_seg) ? g->lost : 0u;
    r->n = n - miss;
    r->x0 = (k0 - ((g->lost && seg > g->bad_seg) ? g->lost : 0u)) & 0xFFFFFFFFFFull;
    r->sx = (uint64_t)n * (n - 1u) / 2u;
    r->t0 = (uint64_t)llround(first / UNIT_S) & 0xFFFFFFFFFFFFull;
    r->st = (uint64_t)llround(mean * (n - miss) / UNIT_S);
    r->sx = (uint64_t)(n - miss) * (n - miss - 1u) / 2u;
}

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL radek %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static tm_state_t S;
static tm_bin_t bin;
static const fpga_v3_rec_t *RING;
static uint32_t RING_N;
static int ring_get(uint32_t seq, fpga_v3_rec_t *r, uint8_t *stm)
{
    if (seq >= RING_N) return 0;
    *r = RING[seq]; if (stm) *stm = 0u;
    return 1;
}

static void run(const sig_t *a, const sig_t *b, double dur)
{
    tm_init(&S);
    uint32_t seq = 0u;
    for (uint32_t seg = 0; seg * SEG_S < dur; seg++) {
        for (unsigned ch = 0; ch < 2u; ch++) {
            fpga_v3_rec_t r;
            make_rec(ch ? b : a, seg, ch, &r);
            tm_push(&S, &r, 0, 1000u + seg * 25u, seq++, UNIT_S);
        }
    }
}

static const char *kind_name(int k)
{
    static const char *n[] = { "?", "skok faze", "hrany", "kmit", "skok kmitoctu", "vypadek" };
    return n[(k >= 0 && k <= 5) ? k : 0];
}

static void dump(void)
{
    tm_event_t e;
    for (uint32_t i = S.ev_total < 20u ? S.ev_total : 20u; i-- > 0u; )
        if (tm_event_get(&S, i, &e))
            printf("   %8.3f s  %c  %-14s size %.4g extra %d len %u %s\n", (e.t_ms - 1000u) * 1e-3, e.ch ? 'B' : 'A',
                   kind_name(e.kind), e.size, (int)e.extra, e.len, e.blame ? "A i B" : "jen");
}

static uint32_t find(uint8_t ch, uint8_t kind, tm_event_t *out)
{
    uint32_t n = 0u;
    tm_event_t e;
    for (uint32_t i = 0; tm_event_get(&S, i, &e); i++)
        if (e.ch == ch && e.kind == kind) { if (out) *out = e; n++; }
    return n;
}

static sig_t base(double f, double noise)
{
    sig_t g;
    memset(&g, 0, sizeof g);
    g.f_in = f; g.noise_s = noise;
    return g;
}

int main(void)
{
    tm_event_t e;
    srand(12345);

    /* 1) klid: 600 s, zadna udalost */
    sig_t a = base(10000040.0, 3e-12), b = base(10000040.0, 3e-12);
    run(&a, &b, 600.0);
    CHECK(S.ev_total == 0u, "klid: %u udalosti", (unsigned)S.ev_total);
    if (S.ev_total) dump();

    /* 2) skok faze +500 ps jen na A */
    a = base(10000040.0, 3e-12); b = base(10000040.0, 3e-12);
    a.step_at = 20.01; a.step_s = 500e-12;
    run(&a, &b, 40.0);
    CHECK(S.ev_total == 1u, "skok faze: %u udalosti", (unsigned)S.ev_total);
    CHECK(find(0, TM_EV_STEP, &e) == 1u && fabs(e.size - 500e-12) < 80e-12 && e.blame == TM_BL_ONE,
          "skok faze A: size %.3g blame %u", e.size, e.blame);
    CHECK(fabs((e.t_ms - 1000u) * 1e-3 - 20.0) < 0.2, "skok faze: cas %.3f", (e.t_ms - 1000u) * 1e-3);
    if (fails) dump();

    /* 3) skok kmitoctu +2e-9 na obou (nase reference) */
    a = base(10000040.0, 3e-12); b = base(150012345.678, 3e-12); b.plog2 = 3;
    a.f_at = 30.0; a.f_y = 2e-9; b.f_at = 30.0; b.f_y = 2e-9;
    run(&a, &b, 60.0);
    CHECK(find(0, TM_EV_FSTEP, &e) == 1u && fabs(e.size - 2e-9) < 5e-10 && e.blame == TM_BL_BOTH,
          "skok kmitoctu A: size %.3g blame %u", e.size, e.blame);
    CHECK(find(1, TM_EV_FSTEP, &e) == 1u && fabs(e.size - 2e-9) < 5e-10 && e.blame == TM_BL_BOTH,
          "skok kmitoctu B: size %.3g blame %u", e.size, e.blame);
    CHECK(S.ev_total == 2u, "skok kmitoctu: %u udalosti", (unsigned)S.ev_total);
    if (fails) dump();

    /* 4) ztracena hrana na B: vsechny dalsi hrany o jednu periodu pozdeji */
    a = base(10000040.0, 3e-12); b = base(10000040.0, 3e-12);
    b.step_at = 25.012; b.step_s = 1.0 / 10000040.0;
    run(&a, &b, 40.0);
    CHECK(find(1, TM_EV_CYCLE, &e) == 1u && e.extra == 1 && e.blame == TM_BL_ONE, "hrana B: extra %d", (int)e.extra);
    CHECK(S.ev_total == 1u, "hrana: %u udalosti", (unsigned)S.ev_total);
    if (fails) dump();

    /* 5) vypadek A na 0,5 s */
    a = base(10000040.0, 3e-12); b = base(10000040.0, 3e-12);
    a.drop_from = 20.0; a.drop_to = 20.5;
    run(&a, &b, 40.0);
    CHECK(S.n_lost[0] == 1u && S.n_lost[1] == 0u && S.cnt[0][TM_EV_DROP] == 1u && tm_channel_state(&S, 0u) == 1u,
          "pocitadla vypadku: %u %u", (unsigned)S.n_lost[0], (unsigned)S.cnt[0][TM_EV_DROP]);
    CHECK(find(0, TM_EV_DROP, &e) == 1u && fabs(e.size - 0.5f) < 0.06f && e.blame == TM_BL_ONE,
          "vypadek A: delka %.3f", e.size);
    CHECK(S.ev_total == 1u, "vypadek: %u udalosti", (unsigned)S.ev_total);
    if (fails) dump();

    /* 6) kmit na A: 40 ms zpozdeni o 2 ns a zpet */
    a = base(10000040.0, 3e-12); b = base(10000040.0, 3e-12);
    a.glitch_at = 15.0; a.glitch_len = 0.040; a.glitch_s = 2e-9;
    run(&a, &b, 30.0);
    CHECK(find(0, TM_EV_GLITCH, &e) == 1u && e.size > 5e-10f, "kmit A: %u, size %.3g", find(0, TM_EV_GLITCH, NULL), e.size);
    CHECK(find(1, TM_EV_GLITCH, NULL) == 0u && find(0, TM_EV_STEP, NULL) == 0u, "kmit: navic");
    if (fails) dump();

    /* 7) sumny zdroj na A (50 ps na segment): zadne falesne udalosti, velky skok se pozna */
    a = base(10000040.0, 50e-12); b = base(10000040.0, 3e-12);
    run(&a, &b, 600.0);
    CHECK(S.ev_total == 0u, "sumny zdroj: %u udalosti", (unsigned)S.ev_total);
    if (S.ev_total) dump();
    a.step_at = 100.01; a.step_s = 20e-9;
    run(&a, &b, 130.0);
    CHECK(find(0, TM_EV_STEP, &e) == 1u && fabs(e.size - 20e-9) < 2e-9, "sumny skok: %.3g", e.size);
    if (fails) dump();

    /* 8) prehled: uzavrene body maji y blizko nuly a po skoku kmitoctu y = +2e-9 */
    a = base(10000040.0, 3e-12); b = base(10000040.0, 3e-12);
    a.f_at = 30.0; a.f_y = 2e-9;
    run(&a, &b, 60.0);
    tm_bin_t p;
    CHECK(tm_bin_get(&S, 2u, &p) && fabsf(p.ya - 2e-9f) < 3e-10f && fabsf(p.yb) < 3e-10f, "prehled: ya %.3g yb %.3g", p.ya, p.yb);
    CHECK(tm_bin_get(&S, 25u, &p) && fabsf(p.ya) < 3e-10f, "prehled pred skokem: ya %.3g", p.ya);

    /* 9) zkresleni faze 0,3 ns se zaznejem 0,5 / 2 / 7 Hz (signal blizko 10 MHz): zadne falesne udalosti */
    for (int k = 0; k < 3; k++) {
        static const double bf[3] = { 0.5, 2.0, 7.0 };
        a = base(10000002.0, 3e-12); b = base(10000002.0, 3e-12);
        a.beat_hz = bf[k]; a.beat_s = 300e-12; b.beat_hz = bf[k]; b.beat_s = 300e-12;
        run(&a, &b, 600.0);
        CHECK(S.ev_total == 0u, "zaznej %.1f Hz: %u udalosti", bf[k], (unsigned)S.ev_total);
        if (S.ev_total) dump();
    }
    /* 10) tentyz zaznej a skutecny skok kmitoctu 2e-8 se porad pozna */
    a = base(10000002.0, 3e-12); b = base(10000002.0, 3e-12);
    a.beat_hz = 2.0; a.beat_s = 300e-12; a.f_at = 100.0; a.f_y = 2e-8;
    run(&a, &b, 130.0);
    CHECK(find(0, TM_EV_FSTEP, &e) >= 1u && fabs(e.size - 2e-8) < 6e-9, "zaznej + skok: size %.3g", e.size);
    if (fails) dump();

    /* 11) lupa: skok faze 500 ps je videt jako schod, pred nim nula */
    a = base(10000040.0, 3e-12); b = base(10000040.0, 3e-12);
    a.step_at = 10.01; a.step_s = 500e-12;
    {
        static fpga_v3_rec_t ring[1200];
        for (uint32_t seg = 0; seg < 600u; seg++) { make_rec(&a, seg, 0u, &ring[2u * seg]); make_rec(&b, seg, 1u, &ring[2u * seg + 1u]); }
        RING = ring; RING_N = 1200u;
        static float x[700];
        uint16_t org = 99u;
        const uint32_t n = tm_detail(ring_get, 0u, 1199u, 0u, UNIT_S, 600u, x, 700u, &org);
        CHECK(org == 0u, "lupa: pocatek %u", org);
        CHECK(n >= 598u && fabsf(x[100]) < 100e-12f && fabsf(x[550] - 500e-12f) < 100e-12f,
              "lupa: n %u, x100 %.3g, x550 %.3g", (unsigned)n, x[100], x[550]);
        const uint32_t nb = tm_detail(ring_get, 0u, 1199u, 1u, UNIT_S, 600u, x, 700u, NULL);
        CHECK(nb >= 598u && fabsf(x[550]) < 100e-12f, "lupa B: x550 %.3g", x[550]);
    }

    /* 13) kanal vypnuty (P 7) a zase zapnuty: zadne udalosti */
    a = base(10000040.0, 3e-12); b = base(10000040.0, 3e-12);
    b.off_from = 10.0; b.off_to = 13.0;
    run(&a, &b, 40.0);
    CHECK(S.ev_total == 0u, "vypnuty kanal: %u udalosti", (unsigned)S.ev_total);
    if (S.ev_total) dump();
    /* 14) prepnuti predelicky pri stejnem kmitoctu (prechodny neplatny segment): zadne udalosti */
    a = base(10000040.0, 3e-12); b = base(10000040.0, 3e-12);
    a.sw_at = 15.0; a.sw_p = 2u;
    run(&a, &b, 40.0);
    CHECK(S.ev_total == 0u, "prepnuti predelicky: %u udalosti", (unsigned)S.ev_total);
    if (S.ev_total) dump();
    /* 15) jiny signal s jinou predelickou: jedna udalost "novy signal" */
    a = base(10000000.0, 3e-12); b = base(10000000.0, 3e-12);
    b.sw_at = 15.0; b.sw_p = 3u; b.sw_f = 150e6;
    run(&a, &b, 40.0);
    CHECK(S.ev_total == 1u && find(1, TM_EV_FSTEP, &e) == 1u && fabs(e.size - 14.0) < 0.01,
          "novy signal: %u udalosti, size %.4g", (unsigned)S.ev_total, e.size);
    if (fails) dump();
    {
        char s[40];
        tm_fmt_size(&e, s, sizeof s);
        CHECK(!strcmp(s, "novy signal"), "text %s", s);
    }

    /* 16) preladeni s kratkym zastavenim zdroje (1,2 ms): skok kmitoctu 1e-7, ne "novy signal" */
    a = base(10000040.0, 3e-12); b = base(10000040.0, 3e-12);
    a.bad_seg = 800u; a.lost = 12000u; a.f_at = 800u * SEG_S; a.f_y = 1e-7;
    run(&a, &b, 40.0);
    CHECK(S.ev_total == 1u && find(0, TM_EV_FSTEP, &e) == 1u && fabs(e.size - 1e-7) < 3e-9,
          "preladeni: %u udalosti, size %.4g", (unsigned)S.ev_total, e.size);
    CHECK(tm_bin_get(&S, 2u, &bin) && fabs(bin.ya - 1e-7f) < 5e-9f, "graf po preladeni: ya %.4g", bin.ya);
    if (fails) dump();
    /* 17) jen kratke zastaveni zdroje, kmitocet stejny: jeden kmit */
    a = base(10000040.0, 3e-12); b = base(10000040.0, 3e-12);
    a.bad_seg = 800u; a.lost = 12000u;
    run(&a, &b, 40.0);
    CHECK(S.ev_total == 1u && find(0, TM_EV_GLITCH, &e) == 1u && fabs(e.size - 1.2e-3) < 1e-4,
          "zastaveni: %u udalosti, size %.4g", (unsigned)S.ev_total, e.size);
    if (fails) dump();
    /* 18) skok faze A v dobe, kdy zmizel signal B: poznamka o druhem vstupu */
    a = base(10000040.0, 3e-12); b = base(10000040.0, 3e-12);
    a.step_at = 20.05; a.step_s = -600e-12; b.drop_from = 20.0; b.drop_to = 21.0;
    run(&a, &b, 40.0);
    CHECK(find(0, TM_EV_STEP, &e) == 1u && (e.note & TM_NOTE_OTHER), "preslech: note %u", e.note);
    if (fails) dump();

    /* 19) prepnuti kanalu jako na desce: neplatne useky pred i po zmene predelicky, stejny signal: nic */
    a = base(10000040.0, 3e-12); b = base(150000000.0, 3e-12);
    a.sw_at = 15.0; a.sw_p = 4u; a.sw_gap = 0.05;
    b.plog2 = 3u; b.sw_at = 15.0; b.sw_p = 4u; b.sw_gap = 0.05;
    run(&a, &b, 40.0);
    CHECK(S.ev_total == 0u, "prepnuti s mezerou: %u udalosti", (unsigned)S.ev_total);
    if (S.ev_total) dump();

    /* 12) text: jednotky podle pravidla (ppm az od 1 ppm) */
    {
        tm_event_t ev; char s[40];
        memset(&ev, 0, sizeof ev);
        ev.kind = TM_EV_FSTEP; ev.size = 2e-9f;    tm_fmt_size(&ev, s, sizeof s); CHECK(!strcmp(s, "+2,0 ppb"), "%s", s);
        ev.size = -172.5e-9f;                      tm_fmt_size(&ev, s, sizeof s); CHECK(!strcmp(s, "-172,5 ppb"), "%s", s);
        ev.size = 5e-6f;                           tm_fmt_size(&ev, s, sizeof s); CHECK(!strcmp(s, "+5,0 ppm"), "%s", s);
        ev.size = 6e-10f;                          tm_fmt_size(&ev, s, sizeof s); CHECK(!strcmp(s, "+600,0 ppt"), "%s", s);
        ev.kind = TM_EV_STEP; ev.size = 1.234e-9f; tm_fmt_size(&ev, s, sizeof s); CHECK(!strcmp(s, "+1,23 ns"), "%s", s);
        ev.kind = TM_EV_CYCLE; ev.size = 1e-7f; ev.extra = 1; tm_fmt_size(&ev, s, sizeof s); CHECK(!strcmp(s, "+100,00 ns (+1 per.)"), "%s", s);
        ev.kind = TM_EV_DROP; ev.size = 0.5f;      tm_fmt_size(&ev, s, sizeof s); CHECK(!strcmp(s, "0,50 s"), "%s", s);
        tm_fmt_age(3725u, s, sizeof s);            CHECK(!strcmp(s, "1:02:05"), "%s", s);
    }

    printf("sizeof(tm_state_t) = %u B\n", (unsigned)sizeof(tm_state_t));
    printf(fails ? "t_tmach: FAIL (%d)\n" : "t_tmach: PASS\n", fails);
    return fails != 0;
}
