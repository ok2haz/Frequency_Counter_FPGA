/* t_fpga_v3.c -- host test modulu fpga_v3 (protokol v3, docs/PROTOKOL_V3.md), 2026-10-22.
 * Preklad a beh (z adresare Frequency_Counter_STM32H757):
 *   cc -std=c11 -O2 -Wall -Wextra -ICM7/Core/Inc CM7/Core/Src/fpga_v3.c CM7/Core/Src/fpga_crc.c \
 *      CM7/Core/Src/fpga_tdccal.c tests/host/t_fpga_v3.c -lm -o /tmp/t_fpga_v3 && /tmp/t_fpga_v3
 * Overuje: (1) fpga_v3_selftest() = tytez testy jako na cili; (2) scenare s vypisem (kmitocty 100 Hz .. 30 MHz, sum
 * 0 / 30 / 100 ps, kanal B jiny kmitocet); (3) dlouhy beh 10 MHz, sum 100 ps, 400 oken: rozptyl odhadu z tezist
 * segmentu (LSQ) musi byt vyrazne mensi nez dvoubodovy (smysl v3); (4) pocitadlo CRC na znamem vektoru;
 * (5) fpga_v3_grp_break (preruseni okna jednoho kanalu); (6) nizke kmitocty 33 Hz .. 0,3 Hz a vypadek signalu;
 * (7) prijem se zpozdenym ACK jako u RTL (fpga_v3_link_take: duplicity, mezera, reset FPGA);
 * (8) model smycky FpgaTasku: hradlo 50 ms .. 1 s, kazde okno prave jednou a souvisle, transakce za sekundu;
 * (9) jednorazove deje: casy udalosti, interval A->B (start/stop), zpozdeni A/B, 200 s ticho (T0 pretece);
 * (10) jemny cas 1PPS (FW 0x0502): PFLAGS, PPS_STATUS, d, volba jemny / hruby (fpga_v3_pps_fine);
 * (11) automaticky rozsah predelicky (fpga_v3_range_select); (12) emulator s predelickou (FW 0x0503): okna v periodach;
 * (13) hlavicka PSRAM (FW 0x0505): DEEP_N, DEEP_ST, latence, okno, potvrzeni T_RAW (bajt 127). */
#include "fpga_v3.h"
#include "fpga_crc.h"
#include "fpga_tdccal.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

static fpga_v3_emu_t E;
static fpga_v3_grp_t G;
static uint8_t F[FPGA_V3_LEN], M[FPGA_V3_LEN];
static fpga_v3_rec_t R[FPGA_V3_REC_MAX];
static int fails = 0;

#define CHECK(c, ...) do { if (!(c)) { fails++; printf("  CHYBA: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct { int nwin[2], nlsq[2]; double sum2[2], sumL[2], ss2[2], ssL[2], max2[2], maxL[2]; int gaps; } res_t;

static double   s_par_ps = 0.0;    /* v0.44.4: stridava slozka znacek po segmentech v emulatoru (obe kanaly) */
static uint32_t s_off = 0u;        /* v0.44.4: posun mrizky oken [segmenty] */

static void run(double fa, double fb, double sig, uint32_t nseg, uint32_t k, uint32_t seed, int bad_frame, res_t *o)
{
    memset(o, 0, sizeof *o);
    fpga_v3_emu_init(&E, fa, fb, sig, seed);
    E.par_ps[0] = E.par_ps[1] = s_par_ps;
    fpga_v3_grp_init(&G, k);
    if (s_off) (void)fpga_v3_grp_phase(&G, s_off);
    uint32_t expect = 0, fr = 0;
    const double ft[2] = { fa, fb };
    for (uint32_t s = 0; s < nseg; s += 6) {                   /* 6 segmentu = 12 zaznamu na ramec: obsazene bloky 1 a 2 */
        for (int q = 0; q < 6; q++) fpga_v3_emu_segment(&E);
        fpga_v3_emu_frame(&E, F);
        if ((int)fr == bad_frame) F[2 * FPGA_V3_BLK + 2 + 14] ^= 0x40u;   /* blok 2, zaznam 0 (kanal A), bajt T0 */
        fr++;
        fpga_v3_hdr_t h; uint32_t n_ok = 0;
        int rc = fpga_v3_parse(F, &h, R, &n_ok);
        if (rc != FPGA_V3_OK) { printf("  parse rc %d\n", rc); fails++; return; }
        if (h.rec_first != expect) o->gaps++;
        for (uint32_t i = 0; i < n_ok; i++) {
            fpga_v3_win_t w;
            if (fpga_v3_grp_feed(&G, &R[i], h.clk_mhz, &w)) {
                const int c = w.ch;
                const double e2 = w.f_2pt_hz / ft[c] - 1.0, eL = w.f_lsq_hz / ft[c] - 1.0;
                o->nwin[c]++; o->sum2[c] += e2; o->ss2[c] += e2 * e2;
                if (fabs(e2) > o->max2[c]) o->max2[c] = fabs(e2);
                if (w.lsq_ok) {                                  /* LSQ jen s >= 2 segmenty s hranou */
                    o->nlsq[c]++; o->sumL[c] += eL; o->ssL[c] += eL * eL;
                    if (fabs(eL) > o->maxL[c]) o->maxL[c] = fabs(eL);
                }
            }
        }
        expect = h.rec_first + n_ok;
        fpga_v3_build_ack(M, fr, expect);
        fpga_v3_emu_rx(&E, M);
    }
}

static double sd(double s, double ss, int n) { return n > 1 ? sqrt((ss - s * s / n) / (n - 1)) : 0.0; }

/* v0.45.39 (STATUS #369): okna kanalu A i B s chybou znacek podle faze taktu (emulator ph_a/ph_b, oba kanaly stejne)
 * a s korekci teziste segmentu sc (NULL = bez korekce) */
static void run_ph(double f, double sig, const double pa[3], const double pb[3], const fpga_v3_segc_t *sc,
                   uint32_t nseg, uint32_t seed, res_t *o)
{
    memset(o, 0, sizeof *o);
    fpga_v3_emu_init(&E, f, f, sig, seed);
    for (int c = 0; c < 2; c++) for (int k = 0; k < 3; k++) { E.ph_a[c][k] = pa[k]; E.ph_b[c][k] = pb[k]; }
    E.gap_frac = 0.013;   /* v0.45.41: cast znacek vynechana (maska CS) jako na desce */
    fpga_v3_grp_init(&G, 10u);
    uint32_t expect = 0, fr = 0;
    for (uint32_t s = 0; s < nseg; s += 6) {
        for (int q = 0; q < 6; q++) fpga_v3_emu_segment(&E);
        fpga_v3_emu_frame(&E, F);
        fr++;
        fpga_v3_hdr_t h; uint32_t n_ok = 0;
        if (fpga_v3_parse(F, &h, R, &n_ok) != FPGA_V3_OK) { fails++; return; }
        if (h.rec_first != expect) o->gaps++;
        for (uint32_t i = 0; i < n_ok; i++) {
            fpga_v3_win_t w;
            G.segc[0] = G.segc[1] = sc;
            if (fpga_v3_grp_feed(&G, &R[i], h.clk_mhz, &w) && w.lsq_ok) {
                const int c = w.ch;
                const double eL = w.f_lsq_hz / f - 1.0;
                o->nlsq[c]++; o->sumL[c] += eL; o->ssL[c] += eL * eL;
                if (fabs(eL) > o->maxL[c]) o->maxL[c] = fabs(eL);
            }
        }
        expect = h.rec_first + n_ok;
        fpga_v3_build_ack(M, fr, expect);
        fpga_v3_emu_rx(&E, M);
    }
}

/* udalost pro test fpga_v3_ab_feed; N >= 3 = souhrn (presna jen prvni hrana) */
static fpga_v3_ev_t evk(uint8_t ch, uint64_t t_u, uint32_t n, double per_u)
{
    fpga_v3_ev_t e;
    memset(&e, 0, sizeof e);
    e.ch = ch; e.kind = (n >= 3u) ? FPGA_V3_EV_BURST : FPGA_V3_EV_EDGE; e.n = n; e.t_u = t_u; e.per_u = per_u;
    return e;
}

int main(void)
{
    printf("== fpga_v3 host test ==\n");
    { const uint8_t v[] = "123456789"; uint16_t c = fpga_crc16_sw(v, 9); CHECK(c == 0x29B1u, "CRC vektor 0x%04X", c); }

    int st = fpga_v3_selftest();
    printf("fpga_v3_selftest(): %s (radek %d)\n", st ? "PASS" : "FAIL", fpga_v3_selftest_fail_line());
    CHECK(st, "fpga_v3_selftest");

    static const struct { double fa, fb, sig; const char *nm; } SC[] = {
        { 10e6, 0.0, 0.0, "10 MHz, bez sumu" }, { 12345678.9, 1e6, 30.0, "12,345 MHz + B 1 MHz, 30 ps" },
        { 30e6, 0.0, 100.0, "30 MHz, 100 ps" }, { 1000.0, 0.0, 100.0, "1 kHz, 100 ps" },
        { 100.0, 0.0, 100.0, "100 Hz (2,5 hrany/segment), 100 ps" }, { 2e6 + 0.123, 17e6, 50.0, "2,000000123 MHz + B 17 MHz" },
    };
    for (unsigned i = 0; i < sizeof SC / sizeof SC[0]; i++) {
        res_t o; run(SC[i].fa, SC[i].fb, SC[i].sig, 200u, 10u, 10u + i, -1, &o);
        printf("  %-40s oken A %3d  max|e| 2pt %.2e  LSQ %.2e | B %3d  max|e| 2pt %.2e  LSQ %.2e | mezery %d\n", SC[i].nm,
               o.nwin[0], o.max2[0], o.maxL[0], o.nwin[1], o.max2[1], o.maxL[1], o.gaps);
        CHECK(o.nwin[0] >= 15 && o.gaps == 0 && o.nlsq[0] == o.nwin[0], "%s: oken %d (LSQ %d), mezery %d", SC[i].nm,
              o.nwin[0], o.nlsq[0], o.gaps);
        const double tol = (SC[i].sig > 0.0) ? 20.0 * SC[i].sig * 1e-12 / 0.25 : 1e-11;   /* 20 sigma dvoubodove */
        CHECK(o.max2[0] < tol && o.maxL[0] < tol, "%s: chyba nad %.1e", SC[i].nm, tol);
        if (SC[i].fb > 0.0) CHECK(o.nwin[1] >= 15 && o.max2[1] < tol && o.maxL[1] < tol, "%s: kanal B", SC[i].nm);
    }

    /* vadny blok v kazdem 5. ramci: opakovani od ACK, zadna mezera, okna dal */
    { res_t o; run(5e6, 0.0, 0.0, 400u, 10u, 77u, 5, &o);
      printf("  vadny blok 2 v ramci 5: oken %d, mezery %d, max|e| %.2e\n", o.nwin[0], o.gaps, o.max2[0]);
      CHECK(o.gaps == 0 && o.nwin[0] >= 35 && o.maxL[0] < 1e-11, "vadny blok: oken %d mezery %d LSQ %.2e", o.nwin[0], o.gaps, o.maxL[0]); }

    /* dlouhy beh: rozptyl LSQ vs dvoubodovy (10 MHz, 100 ps, 400 oken po 0,25 s) */
    { res_t o; run(10e6, 0.0, 100.0, 4010u, 10u, 99u, -1, &o);
      const double s2 = sd(o.sum2[0], o.ss2[0], o.nwin[0]), sL = sd(o.sumL[0], o.ssL[0], o.nwin[0]);
      const double teor2 = sqrt(2.0) * 100e-12 / 0.25;
      printf("  10 MHz, 100 ps, %d oken: sigma 2pt %.3e (teorie %.3e), sigma LSQ %.3e, pomer %.0fx\n",
             o.nwin[0], s2, teor2, sL, s2 / sL);
      CHECK(o.nwin[0] >= 390, "dlouhy beh: oken %d", o.nwin[0]);
      CHECK(s2 > 0.7 * teor2 && s2 < 1.3 * teor2, "dvoubodova sigma %.3e mimo teorii %.3e", s2, teor2);
      CHECK(sL < s2 / 10.0, "LSQ neni vyrazne lepsi nez dvoubodovy (%.3e vs %.3e)", sL, s2); }

    /* v0.44.4 (STATUS #360): znacky se po segmentech stridaji o +-5 ps, VYCHOZI grp_init (clen parity zapnuty). Bez nej
     * by stredni chyba LSQ okna (K 10) byla -0,61 * 5 ps / 0,25 s = ~1,2e-11 se znamenkem podle parity mrizky. */
    { res_t o[2];
      s_par_ps = 5.0;
      for (int k = 0; k < 2; k++) { s_off = (uint32_t)k; run(10e6 + 0.041, 10e6 + 0.041, 100.0, 4010u, 10u, 360u + (uint32_t)k, -1, &o[k]); }
      s_par_ps = 0.0; s_off = 0u;
      double m[2][2];
      for (int k = 0; k < 2; k++) for (int c = 0; c < 2; c++) m[k][c] = o[k].nlsq[c] ? o[k].sumL[c] / o[k].nlsq[c] : 1.0;
      printf("  stridava slozka 5 ps po segmentech, vychozi clen parity: stredni chyba LSQ A %+.2e / %+.2e, B %+.2e / %+.2e"
             " (posun mrizky 0 / 1, oken %d / %d)\n", m[0][0], m[1][0], m[0][1], m[1][1], o[0].nlsq[0], o[1].nlsq[0]);
      CHECK(o[0].nlsq[0] >= 390 && o[1].nlsq[0] >= 390 && o[0].nlsq[1] >= 390 && o[1].nlsq[1] >= 390, "parita: malo oken LSQ");
      CHECK(fabs(m[0][0]) < 2e-12 && fabs(m[1][0]) < 2e-12 && fabs(m[0][1]) < 2e-12 && fabs(m[1][1]) < 2e-12,
            "parita: stredni chyba LSQ zavisi na parite mrizky"); }

    /* v0.44.4: kdy se clen parity (ne)pouzije. K 3: 3 parametry bez stupne volnosti -> ne; K 4 -> ano; 16 Hz pri K 10
     * (perioda 2,5 segmentu, hrany v segmentech 0, 2, 5, 7 kazdeho okna = parita + + - -): x a p zavisle (r^2 0,8) -> ne */
    { static const struct { double f; uint32_t k; int want; const char *nm; } PC[] = {
          { 10e6, 3u, 0, "K 3, 10 MHz" }, { 10e6, 4u, 1, "K 4, 10 MHz" }, { 16.0, 10u, 0, "K 10, 16 Hz (r^2 0,8)" } };
      for (unsigned i = 0; i < sizeof PC / sizeof PC[0]; i++) {
          fpga_v3_emu_init(&E, PC[i].f, 0.0, 30.0, 500u + i);
          fpga_v3_emu_set_phase(&E, 0, 0.001);
          fpga_v3_grp_init(&G, PC[i].k);
          int nw = 0, npar = 0; uint32_t fr = 0;
          for (uint32_t s = 0; s < 600u; s += 6u) {
              for (int q = 0; q < 6; q++) fpga_v3_emu_segment(&E);
              fpga_v3_emu_frame(&E, F); fr++;
              fpga_v3_hdr_t h; uint32_t n_ok = 0;
              if (fpga_v3_parse(F, &h, R, &n_ok) != FPGA_V3_OK) { fails++; break; }
              for (uint32_t j = 0; j < n_ok; j++) {
                  fpga_v3_win_t w;
                  if (fpga_v3_grp_feed(&G, &R[j], h.clk_mhz, &w) && w.ch == 0u && w.lsq_ok) { nw++; npar += w.lsq_par; }
              }
              fpga_v3_build_ack(M, fr, h.rec_first + n_ok);
              fpga_v3_emu_rx(&E, M);
          }
          printf("  clen parity %-24s oken LSQ %3d, s clenem %3d\n", PC[i].nm, nw, npar);
          CHECK(nw >= 10 && npar == (PC[i].want ? nw : 0), "clen parity %s: oken %d, s clenem %d", PC[i].nm, nw, npar);
      } }

    /* (10) v0.37.0 (FW 0x0502): jemny cas 1PPS. Ramec z emulatoru, do hlavicky PTS s nenulovym zlomkem, PFLAGS, PPS_STATUS,
     * d a hruby citac; jemny cas se pouzije jen s CAPS bit17 + PCLK bezi + PFLAGS bit1, jinak hruby (zlomek 0). */
    {
        fpga_v3_emu_init(&E, 10e6, 0.0, 0.0, 77u);
        fpga_v3_emu_frame(&E, F);
        const uint64_t pts = (0x2ABCDEF01ull << 14) | (5u << 11);          /* takt 0x2ABCDEF01, poloha IDES8 5 */
        for (int i = 0; i < 6; i++) { F[72 + i] = (uint8_t)(pts >> (8 * i)); F[88 + i] = (uint8_t)((pts - (100000000ull << 14)) >> (8 * i)); }
        F[68] = 7u; F[84] = 6u; F[78] = 3u; F[94] = 1u; F[79] = 0xFEu; F[95] = 2u;
        /* FW 0x0506: bajty 100..107 (hruby cas) = 0, hruby cas je PTS >> 14 (predchozi hrana: PFLAGS bit1 = 0 ->
         * PTS = hruby x 16384); nenulove bajty by STM brat nesmelo -> zapsat smeti */
        for (int i = 0; i < 8; i++) F[100 + i] = 0x5Au;
        F[26] |= 0x02u; F[50] = 0x33u;                                     /* CAPS bit17; epocha 3, bit1 platne, bit0 PCLK */
        fpga_v3_blk_seal(F);
        fpga_v3_hdr_t h; uint32_t n_ok = 0, tk = 0; uint16_t fr = 0;
        const uint32_t tp = (uint32_t)((pts - (100000000ull << 14)) >> 14);   /* takt predchozi hrany */
        CHECK(fpga_v3_parse(F, &h, R, &n_ok) == FPGA_V3_OK, "1PPS jemny: parse");
        CHECK(h.pps[0].d == -2 && h.pps[1].d == 2 && h.pps[0].pflags == 3u && FPGA_V3_PPS_EPOCH(h.pps_status) == 3u,
              "1PPS jemny: d %d/%d, PFLAGS %u, epocha %u", h.pps[0].d, h.pps[1].d, h.pps[0].pflags, FPGA_V3_PPS_EPOCH(h.pps_status));
        CHECK(fpga_v3_pps_fine(&h, 0, &tk, &fr) == 1 && tk == 0xABCDEF01u && fr == (5u << 11),
              "1PPS jemny: takty 0x%08lX zlomek %u", (unsigned long)tk, (unsigned)fr);
        CHECK(fpga_v3_pps_fine(&h, 1, &tk, &fr) == 0 && tk == tp && fr == 0u, "1PPS predchozi hruby (PFLAGS bit1 = 0)");
        fpga_v3_hdr_t h2 = h; h2.caps &= ~FPGA_V3_CAP_PPS_IDES;
        CHECK(fpga_v3_pps_fine(&h2, 0, &tk, &fr) == 0 && tk == 0xABCDEF01u && fr == 0u, "1PPS bez CAPS bit17 = hruby (PTS >> 14)");
        h2 = h; h2.pps_status &= (uint8_t)~FPGA_V3_PPS_ST_LOCK;
        CHECK(fpga_v3_pps_fine(&h2, 0, &tk, &fr) == 0 && tk == 0xABCDEF01u, "1PPS bez PCLK = hruby (PTS >> 14)");
    }
    /* (13) v0.39.0 (FW 0x0505): hlavicka PSRAM -- DEEP_N (u24), DEEP_ST, latence zapisu, posledni okno */
    {
        fpga_v3_emu_init(&E, 10e6, 0.0, 0.0, 99u);
        fpga_v3_emu_frame(&E, F);
        F[124] = 0x2Au; F[125] = 0xAAu; F[126] = 0x0Au; F[127] = 0x85u;      /* bajt 127: kanal B, 5 prijatych (Gray) */
        F[128] = (uint8_t)(FPGA_V3_DS_RDY | FPGA_V3_DS_WDONE); F[129] = 4u; F[130] = 0x55u; F[131] = 0x05u;
        fpga_v3_blk_seal(F);
        fpga_v3_hdr_t h; uint32_t n_ok = 0;
        CHECK(fpga_v3_parse(F, &h, R, &n_ok) == FPGA_V3_OK, "PSRAM: parse");
        CHECK(h.deep_n == 0x0AAA2Au && h.deep_st == (FPGA_V3_DS_RDY | FPGA_V3_DS_WDONE) && h.deep_wsel == 4u && h.deep_win == 0x0555u,
              "PSRAM: DEEP_N 0x%06lX, stav 0x%02X, latence %u, okno 0x%04X", (unsigned long)h.deep_n, (unsigned)h.deep_st,
              (unsigned)h.deep_wsel, (unsigned)h.deep_win);
        CHECK(h.deep_ack == 0x85u && FPGA_V3_DACK_N(h.deep_ack) == 5u && (h.deep_ack & FPGA_V3_DACK_CH),
              "PSRAM: bajt 127 = 0x%02X (potvrzeni T_RAW, audit F-0272)", (unsigned)h.deep_ack);
    }

    /* (11) v0.38.0: automaticky rozsah predelicky -- rozmitani 0,1 Hz .. 420 MHz nahoru a dolu: f/P <= 33 MHz (krome /16),
     * vysledek stabilni (znovu stejna volba), dolu az pod 27 MHz na P/2; pevne body a hystereze */
    {
        int bad = 0; uint8_t p = 0u;
        for (double f = 0.1; f < 420e6; f *= 1.01) {
            const uint8_t q = fpga_v3_range_select(p, f);
            if (q < FPGA_V3_RANGE_MAXLOG2 && f / (double)(1u << q) > FPGA_V3_RANGE_UP_HZ) bad++;
            if (fpga_v3_range_select(q, f) != q) bad++;
            p = q;
        }
        for (double f = 420e6; f > 0.1; f /= 1.01) {
            const uint8_t q = fpga_v3_range_select(p, f);
            if (q < FPGA_V3_RANGE_MAXLOG2 && f / (double)(1u << q) > FPGA_V3_RANGE_UP_HZ) bad++;
            if (q > 0u && f / (double)(1u << (q - 1u)) < FPGA_V3_RANGE_DOWN_HZ) bad++;
            p = q;
        }
        CHECK(bad == 0, "rozsah: rozmitani, %d chyb", bad);
        CHECK(fpga_v3_range_select(0u, 10e6) == 0u && fpga_v3_range_select(0u, 200e6) == 3u && fpga_v3_range_select(0u, 400e6) == 4u,
              "rozsah: 10 / 200 / 400 MHz -> %u %u %u", fpga_v3_range_select(0u, 10e6), fpga_v3_range_select(0u, 200e6),
              fpga_v3_range_select(0u, 400e6));
        CHECK(fpga_v3_range_select(2u, 60e6) == 2u && fpga_v3_range_select(1u, 60e6) == 1u, "rozsah: hystereze 60 MHz drzi P 2 i 4");
        CHECK(fpga_v3_range_select(3u, 0.0) == 3u, "rozsah: bez odhadu beze zmeny");
        /* audit F-0273: sonda 0 = pod 16 kHz -> P = 1 (driv zustalo napr. /16); sonda 12500 = 200 MHz -> /8 */
        CHECK(fpga_v3_range_probe(4u, 0u) == 0u && fpga_v3_range_probe(0u, 12500u) == 3u && fpga_v3_range_probe(3u, 1u) == 0u,
              "rozsah ze sondy: 0 -> %u, 12500 -> %u, 1 -> %u", fpga_v3_range_probe(4u, 0u), fpga_v3_range_probe(0u, 12500u),
              fpga_v3_range_probe(3u, 1u));
    }

    /* (12) v0.38.0: emulator s predelickou jako RTL. B 143,3 MHz: SET_CONFIG 0x07 B = 3 (/8), pozdeji 4 (/16); okna B maji
     * f = P x hrany / cas (2pt i LSQ), p_log2 okna, zadne okno pres zmenu P; PRESC a PROBE v hlavicce, 2 neplatne B. */
    {
        const double fb = 143.3e6;
        fpga_v3_emu_init(&E, 10e6, fb, 30.0, 88u); fpga_v3_grp_init(&G, 4u);
        fpga_v3_build_cfg(M, 1u, FPGA_V3_CFG_PRESC, 1u, 3u); fpga_v3_emu_rx(&E, M);
        uint32_t expect = 0, fr = 0; int nw[5] = { 0 }, ninv = 0, badw = 0, mixed = 0; double maxe = 0.0;
        uint8_t pr_seen = 0xFFu; uint16_t probe_b = 0u;
        for (uint32_t s = 0; s < 240u; s += 6) {
            if (s == 120u) { fpga_v3_build_cfg(M, 2u, FPGA_V3_CFG_PRESC, 1u, 4u); fpga_v3_emu_rx(&E, M); }
            for (int q = 0; q < 6; q++) fpga_v3_emu_segment(&E);
            fpga_v3_emu_frame(&E, F); fr++;
            fpga_v3_hdr_t h; uint32_t n_ok = 0;
            if (fpga_v3_parse(F, &h, R, &n_ok) != FPGA_V3_OK) { badw++; break; }
            if (s == 60u) { pr_seen = h.presc[1]; probe_b = h.probe[1]; }
            for (uint32_t i = 0; i < n_ok; i++) {
                if ((R[i].ch & 1u) && (R[i].flags & FPGA_V3_R_INVALID)) ninv++;
                fpga_v3_win_t w;
                if (fpga_v3_grp_feed(&G, &R[i], h.clk_mhz, &w) && w.ch == 1u) {
                    nw[w.p_log2 <= 4u ? w.p_log2 : 0u]++;
                    const double e2 = fabs(w.f_2pt_hz / fb - 1.0), eL = w.lsq_ok ? fabs(w.f_lsq_hz / fb - 1.0) : 0.0;
                    if (e2 > maxe) maxe = e2;
                    if (eL > maxe) maxe = eL;
                    if (w.p_log2 != 3u && w.p_log2 != 4u) mixed++;
                }
            }
            expect = h.rec_first + n_ok;
            fpga_v3_build_ack(M, fr + 10u, expect); fpga_v3_emu_rx(&E, M);
        }
        printf("  predelicka: B 143,3 MHz, oken P/8 %d, P/16 %d, neplatnych B %d, max |e| %.1e, PRESC B 0x%02X, PROBE B %u\n",
               nw[3], nw[4], ninv, maxe, (unsigned)pr_seen, (unsigned)probe_b);
        CHECK(badw == 0 && nw[3] >= 10 && nw[4] >= 10 && mixed == 0, "predelicka: okna P/8 %d P/16 %d (jine P %d)", nw[3], nw[4], mixed);
        CHECK(maxe < 1e-8, "predelicka: kmitocet okna B %.2e", maxe);
        CHECK(ninv == 4, "predelicka: neplatne zaznamy B kolem 2 zmen = 4 (je %d)", ninv);
        CHECK(pr_seen == 3u && probe_b == (uint16_t)(fb / 16000.0), "predelicka: PRESC B 0x%02X, PROBE B %u", (unsigned)pr_seen, (unsigned)probe_b);
    }

    /* preteceni kruhu za behu (STM chvili necte): okno NESMI preklenout mezeru -> kazde okno ma presne K segmentu */
    {
        fpga_v3_emu_init(&E, 3e6, 0.0, 0.0, 55u); fpga_v3_grp_init(&G, 10u);
        uint32_t expect = 0, fr = 0; int nwin = 0, bad_len = 0, gaps = 0;
        const double up = fpga_v3_unit_ps(100u);
        for (uint32_t s = 0; s < 600u; s += 2) {
            fpga_v3_emu_segment(&E); fpga_v3_emu_segment(&E);
            if (s >= 200u && s < 300u) continue;                    /* 100 segmentu bez cteni -> kruh (64) pretece */
            fpga_v3_emu_frame(&E, F); fr++;
            fpga_v3_hdr_t h; uint32_t n_ok = 0;
            if (fpga_v3_parse(F, &h, R, &n_ok) != FPGA_V3_OK) { fails++; break; }
            if (h.rec_first != expect) gaps++;
            for (uint32_t i = 0; i < n_ok; i++) {
                fpga_v3_win_t w;
                if (fpga_v3_grp_feed(&G, &R[i], h.clk_mhz, &w) && w.ch == 0u) {
                    nwin++;
                    if (fabs((double)w.gate_units * up * 1e-12 - 0.25) > 2.0 / 3e6) bad_len++;
                }
            }
            expect = h.rec_first + n_ok;
            fpga_v3_build_ack(M, fr, expect); fpga_v3_emu_rx(&E, M);
        }
        printf("  preteceni kruhu: oken %d, mezer %d, oken s delkou != K*L %d\n", nwin, gaps, bad_len);
        CHECK(gaps >= 1 && nwin >= 40 && bad_len == 0, "preteceni: mezery %d, oken %d, spatna delka %d", gaps, nwin, bad_len);
    }

    /* kanal 30 s bez signalu (mezi znackami > 2^40 jednotek = 26,8 s) a pak zase signal: rozbaleni T0 musi vzit 48 b */
    {
        fpga_v3_emu_init(&E, 2e6, 0.0, 0.0, 66u); fpga_v3_grp_init(&G, 10u);
        uint32_t expect = 0, fr = 0; int nwin_after = 0; double maxe = 0.0;
        double tc_before = 0.0, tc_after = 0.0; uint32_t sf_before = 0, sf_after = 0; int have_after = 0;
        for (uint32_t s = 0; s < 1500u; s += 2) {
            if (s == 100u) E.f_hz[0] = 0.0;                         /* signal pryc na 30 s */
            if (s == 1300u) { E.f_hz[0] = 2e6; E.t_next[0] = 1.234e-7; }
            fpga_v3_emu_segment(&E); fpga_v3_emu_segment(&E);
            fpga_v3_emu_frame(&E, F); fr++;
            fpga_v3_hdr_t h; uint32_t n_ok = 0;
            if (fpga_v3_parse(F, &h, R, &n_ok) != FPGA_V3_OK) { fails++; break; }
            for (uint32_t i = 0; i < n_ok; i++) {
                fpga_v3_win_t w;
                const int got = fpga_v3_grp_feed(&G, &R[i], h.clk_mhz, &w);
                if (got && w.ch == 0u && s < 100u) { tc_before = w.tc0; sf_before = w.seg_first; }
                else if (got && w.ch == 0u && s > 1300u) {
                    if (!have_after) { tc_after = w.tc0; sf_after = w.seg_first; have_after = 1; }
                    nwin_after++;
                    if (fabs(w.f_2pt_hz / 2e6 - 1.0) > maxe) maxe = fabs(w.f_2pt_hz / 2e6 - 1.0);
                }
            }
            expect = h.rec_first + n_ok;
            fpga_v3_build_ack(M, fr, expect); fpga_v3_emu_rx(&E, M);
        }
        /* absolutni cas: rozdil tezist prvnich segmentu = uplynule segmenty * L (+- 1 perioda + faze vlozena pri navratu) */
        const double dt_s = (tc_after - tc_before) * fpga_v3_unit_ps(100u) * 1e-12;
        const double expect_s = (double)(uint16_t)(sf_after - sf_before) * 0.025;
        printf("  30 s bez signalu a zpet: oken po navratu %d, max|e| %.2e, posun tc0 %.6f s (segmenty %.6f s)\n",
               nwin_after, maxe, dt_s, expect_s);
        CHECK(have_after && fabs(dt_s - expect_s) < 1e-3, "absolutni cas tc0 nenavazuje pres mezeru (%.6f vs %.6f s)", dt_s, expect_s);
        CHECK(nwin_after >= 15 && maxe < 1e-10, "po dlouhe mezere: oken %d, max|e| %.2e", nwin_after, maxe);
    }

    /* kanal B se vyhodnocuje taky (poskozeny zaznam kanalu A v bloku 2 + B s jinym kmitoctem) */
    { res_t o; run(4e6, 7e5, 0.0, 400u, 10u, 88u, 7, &o);
      printf("  vadny blok + kanal B: oken A %d B %d, mezery %d, max|e| A %.2e B %.2e\n", o.nwin[0], o.nwin[1], o.gaps, o.max2[0], o.max2[1]);
      CHECK(o.gaps == 0 && o.nwin[0] >= 35 && o.nwin[1] >= 35 && o.max2[0] < 1e-11 && o.max2[1] < 1e-11, "vadny blok + B"); }

    /* nizke kmitocty (perioda > L = 25 ms, vetsina segmentu N = 0): okno se prodlouzi do prvni hrany v dalsi bunce
     * mrizky K segmentu (od v0.42.12; driv do prvni hrany po K segmentech -> pri 10 Hz okna ~12 segmentu, ~95 oken,
     * ted 12/8 segmentu, prumer K, ~120 oken), kmitocet dvoubodove presne; LSQ jen kdyz okno ma >= 2 segmenty s hranou.
     * Pod 0,4 Hz (perioda > 2,5 s) ztrata signalu jako ve v2 -> zadne okno. */
    {
        static const struct { double f; uint32_t nseg; int nmin, nmax; const char *nm; } LF[] = {
            { 33.0, 1200u, 100, 125, "33 Hz (N 0/1)" }, { 10.0, 1200u, 110, 125, "10 Hz" },
            { 1.0, 2400u, 55, 60, "1 Hz" }, { 0.5, 2400u, 25, 30, "0,5 Hz" }, { 0.3, 2400u, 0, 0, "0,3 Hz (ztrata)" },
        };
        for (unsigned i = 0; i < sizeof LF / sizeof LF[0]; i++) {
            res_t o; run(LF[i].f, 0.0, 30.0, LF[i].nseg, 10u, 40u + i, -1, &o);
            const double tol = 20.0 * sqrt(2.0) * 30e-12 / 0.25;
            printf("  %-40s oken %3d (LSQ %3d)  max|e| 2pt %.2e  LSQ %.2e | mezery %d\n", LF[i].nm, o.nwin[0], o.nlsq[0],
                   o.max2[0], o.maxL[0], o.gaps);
            CHECK(o.nwin[0] >= LF[i].nmin && o.nwin[0] <= LF[i].nmax && o.gaps == 0, "%s: oken %d (cekano %d..%d)",
                  LF[i].nm, o.nwin[0], LF[i].nmin, LF[i].nmax);
            CHECK(o.max2[0] < tol && o.maxL[0] < tol, "%s: chyba 2pt %.2e LSQ %.2e nad %.1e", LF[i].nm, o.max2[0], o.maxL[0], tol);
        }
    }

    /* vypadek signalu: okno, ktere by ho preklenulo, ma spatny kmitocet (chybi hrany) -> musi se zahodit.
     * (a) 5 MHz, 1 segment bez signalu (3 periody << L -> kazdy prazdny segment = ztrata);
     * (b) 1 Hz, 4 s bez signalu (> 3 periody i > 2,5 s). Kazde okno musi mit spravny kmitocet. */
    for (int v = 0; v < 2; v++) {
        const double f = v ? 1.0 : 5e6;
        const uint32_t off0 = v ? 800u : 100u, off1 = v ? 960u : 101u, nseg = v ? 2400u : 400u;
        fpga_v3_emu_init(&E, f, 0.0, 0.0, 90u + (uint32_t)v); fpga_v3_grp_init(&G, 10u);
        uint32_t expect = 0, fr = 0; int nwin = 0; double maxe = 0.0;
        for (uint32_t s = 0; s < nseg; s += 6) {
            for (int q = 0; q < 6; q++) {
                const uint32_t si = s + (uint32_t)q;
                E.f_hz[0] = (si >= off0 && si < off1) ? 0.0 : f;   /* emulator: bez signalu hrany nepribyvaji */
                fpga_v3_emu_segment(&E);
            }
            fpga_v3_emu_frame(&E, F); fr++;
            fpga_v3_hdr_t h; uint32_t n_ok = 0;
            if (fpga_v3_parse(F, &h, R, &n_ok) != FPGA_V3_OK) { fails++; break; }
            for (uint32_t i = 0; i < n_ok; i++) {
                fpga_v3_win_t w;
                if (fpga_v3_grp_feed(&G, &R[i], h.clk_mhz, &w) && w.ch == 0u) {
                    nwin++;
                    if (fabs(w.f_2pt_hz / f - 1.0) > maxe) maxe = fabs(w.f_2pt_hz / f - 1.0);
                }
            }
            expect = h.rec_first + n_ok;
            fpga_v3_build_ack(M, fr, expect); fpga_v3_emu_rx(&E, M);
        }
        printf("  vypadek signalu %s: oken %d, max|e| %.2e\n", v ? "1 Hz, 4 s   " : "5 MHz, 25 ms", nwin, maxe);
        CHECK(nwin >= (v ? 50 : 30) && maxe < 1e-9, "vypadek %d: oken %d, max|e| %.2e (okno preklenulo vypadek)", v, nwin, maxe);
    }

    /* prijem se zpozdenym ACK (model RTL): kazdy zaznam prave jednou; preteceni (STM 3 s necte) = jedna mezera s poctem
     * ztracenych zaznamu; reset FPGA = resynchronizace */
    {
        static fpga_v3_link_t L;
        fpga_v3_link_init(&L);
        fpga_v3_emu_init(&E, 5e6, 2e6, 0.0, 123u);
        fpga_v3_emu_frame(&E, F);
        uint32_t got = 0, bad = 0, lost_expect = 0;
        for (uint32_t t = 0; t < 400u; t++) {
            const int pause = (t >= 100u && t < 102u);                    /* 2 transakce vynechane = 2 x 60 segmentu */
            if (t == 300u) { fpga_v3_emu_init(&E, 5e6, 2e6, 0.0, 124u); fpga_v3_emu_frame(&E, F); }
            if (!pause) {
                fpga_v3_hdr_t h; uint32_t n_ok = 0, i0 = 0; int gap = 0;
                if (fpga_v3_parse(F, &h, R, &n_ok) != FPGA_V3_OK) { bad++; break; }
                const uint32_t n = fpga_v3_link_take(&L, &h, n_ok, &i0, &gap);
                for (uint32_t i = 0; i < n; i++)
                    if (R[i0 + i].seg_idx != (uint16_t)((h.rec_first + i0 + i) >> 1) || R[i0 + i].ch != ((h.rec_first + i0 + i) & 1u)) bad++;
                got += n;
                fpga_v3_build_ack(M, t, L.expect);
            }
            const int nseg = pause ? 60 : 4;                               /* 4 segmenty = 8 zaznamu na transakci */
            for (int q = 0; q < nseg; q++) fpga_v3_emu_segment(&E);
            if (pause && t == 100u) lost_expect = E.rec_head;              /* (hrube; presny pocet ztracenych z mezery) */
            fpga_v3_emu_frame(&E, F);
            if (!pause) fpga_v3_emu_rx(&E, M);
        }
        printf("  zpozdeny ACK: zaznamu %u, duplicit %u, mezer %u (ztraceno %u), resync %u, chyb %u\n",
               (unsigned)got, (unsigned)L.dups, (unsigned)L.gaps, (unsigned)L.gap_recs, (unsigned)L.resync, (unsigned)bad);
        (void)lost_expect;
        CHECK(bad == 0 && L.dups > 1000 && L.gaps == 1 && L.gap_recs > 0 && L.resync == 1, "zpozdeny ACK / mezera / resync");
        CHECK(got + L.gap_recs >= 2400u, "prijato + ztraceno = vse (%u + %u)", (unsigned)got, (unsigned)L.gap_recs);
    }

    /* model smycky FpgaTasku (poll_v3): volani po `delay` ms (FpgaTask: hradlo <= 50 ms -> 10 ms, <= 100 ms -> 25 ms, jinak 50 ms),
     * transakce jen pri prazdne fronte a nejdriv `pms` ms po predchozi, fronta 8 oken, jedno okno na volani, emulator se
     * zpozdenym ACK (jako RTL). Hradlo 50 ms (K = 2) a 1 s (K = 40), 60 s: kazde okno prave jednou a souvisle. */
    {
        static const struct { uint32_t k, delay, pms; } TC[] = { { 2u, 10u, 40u }, { 2u, 10u, 0u }, { 40u, 50u, 40u }, { 4u, 25u, 40u } };
        for (unsigned c = 0; c < sizeof TC / sizeof TC[0]; c++) {
            static fpga_v3_link_t L;
            static fpga_v3_win_t Q[8];
            fpga_v3_link_init(&L);
            fpga_v3_emu_init(&E, 10e6, 3.3e6, 30.0, 300u + c);
            fpga_v3_grp_init(&G, TC[c].k);
            fpga_v3_emu_frame(&E, F);
            uint32_t qr = 0, qw = 0, qdrop = 0, xfers = 0, wins = 0, bad = 0, gap = 0, last_x = 0, t_last = 0;
            uint32_t seg_ms = 0, next_end = 0; int have = 0; double maxe = 0.0;
            for (uint32_t t = 0; t < 60000u; t += TC[c].delay + 1u) {           /* +1 ms: prenos 1024 B + zpracovani */
                while (seg_ms + 25u <= t) { fpga_v3_emu_segment(&E); seg_ms += 25u; }   /* FPGA: segment po 25 ms */
                if (qr == qw && (t - t_last) >= TC[c].pms) {
                    t_last = t; xfers++;
                    fpga_v3_hdr_t h; uint32_t n_ok = 0, i0 = 0; int g = 0;
                    if (fpga_v3_parse(F, &h, R, &n_ok) != FPGA_V3_OK) { bad++; break; }
                    const uint32_t n = fpga_v3_link_take(&L, &h, n_ok, &i0, &g);
                    if (g && L.frames > 1u) gap++;
                    for (uint32_t i = 0; i < n; i++) {
                        fpga_v3_win_t w;
                        if (fpga_v3_grp_feed(&G, &R[i0 + i], 100u, &w) && w.ch == 0u) {
                            if ((uint32_t)(qw - qr) >= 8u) { qr++; qdrop++; }
                            Q[qw % 8u] = w; qw++;
                        }
                    }
                    fpga_v3_build_ack(M, xfers, L.expect);
                    fpga_v3_emu_frame(&E, F);                                   /* dalsi ramec PRED zpracovanim ACK (RTL) */
                    fpga_v3_emu_rx(&E, M);
                }
                if (qr != qw) {                                                 /* FpgaTask dostane jedno okno */
                    const fpga_v3_win_t *w = &Q[qr % 8u]; qr++; wins++;
                    if (have && (uint16_t)(w->seg_first - next_end) != 0u) bad++;   /* souvislost: konec = zacatek dalsiho */
                    if (have && w->x_first != last_x) bad++;                     /* dvoubodove teleskopuje: prvni znacka = konec predchoziho */
                    next_end = (uint16_t)(w->seg_first + w->nseg); last_x = w->x_first + w->edges; have = 1;
                    if (fabs(w->f_2pt_hz / 10e6 - 1.0) > maxe) maxe = fabs(w->f_2pt_hz / 10e6 - 1.0);
                }
            }
            const uint32_t expect_w = 60000u / (25u * TC[c].k) - 2u;
            printf("  FpgaTask K %2u (hradlo %4u ms), volani po %2u ms, transakce >= %2u ms: oken %u (cekano >= %u), transakci %.1f/s, "
                   "duplicit %u, mezer %u, zahozeno %u, chyb %u, max|e| %.1e\n", (unsigned)TC[c].k, (unsigned)(25u * TC[c].k),
                   (unsigned)TC[c].delay, (unsigned)TC[c].pms, (unsigned)wins, (unsigned)expect_w, xfers / 60.0, (unsigned)L.dups,
                   (unsigned)gap, (unsigned)qdrop, (unsigned)bad, maxe);
            CHECK(bad == 0 && gap == 0 && qdrop == 0 && wins >= expect_w && maxe < 1e-8,
                  "FpgaTask K %u: oken %u, mezer %u, zahozeno %u, chyb %u", (unsigned)TC[c].k, (unsigned)wins, (unsigned)gap, (unsigned)qdrop, (unsigned)bad);
        }
    }

    /* fpga_v3_ab_feed po krocich (casy v jednotkach T/16384): (1) B predchozi periody v teze davce pred dalsim A -- bez
     * serazeni by A prisel pred stopem (ignorovan) a start by se ztratil; (2) stop jen PO startu (B v tomtez okamziku
     * neni stop); (3) souhrn B zacal pred startem a trva pres nej -> start zahodit (prvni hrana B po startu neznama) */
    {
        static fpga_v3_ab_t P; fpga_v3_ev_t e[2]; int64_t dt[4]; uint32_t n1, n2, n3; int64_t d2;
        fpga_v3_ab_init(&P, 1000000u);
        e[0] = evk(0u, 1000u, 1u, 0.0);
        n1 = fpga_v3_ab_feed(&P, e, 1u, dt, 4u);                               /* start 1000 */
        e[0] = evk(0u, 2000u, 1u, 0.0); e[1] = evk(1u, 1500u, 1u, 0.0);       /* poradi ovladace: A, pak B */
        n2 = fpga_v3_ab_feed(&P, e, 2u, dt, 4u); d2 = dt[0];                   /* stop 1500, start 2000 */
        e[0] = evk(1u, 2500u, 1u, 0.0);
        n3 = fpga_v3_ab_feed(&P, e, 1u, dt, 4u);                               /* stop 2500 */
        CHECK(n1 == 0u && n2 == 1u && d2 == 500 && n3 == 1u && dt[0] == 500 && P.lost == 0u,
              "ab_feed serazeni: %u %u %u, dt %lld", (unsigned)n1, (unsigned)n2, (unsigned)n3, (long long)d2);
        fpga_v3_ab_init(&P, 1000000u);
        e[0] = evk(0u, 3000u, 1u, 0.0); e[1] = evk(1u, 3000u, 1u, 0.0);
        n1 = fpga_v3_ab_feed(&P, e, 2u, dt, 4u);                               /* B soucasne se startem: neni stop */
        e[0] = evk(1u, 3300u, 1u, 0.0);
        n2 = fpga_v3_ab_feed(&P, e, 1u, dt, 4u);
        CHECK(n1 == 0u && n2 == 1u && dt[0] == 300 && P.n == 1u, "ab_feed stop po startu: %u %u, dt %lld",
              (unsigned)n1, (unsigned)n2, (long long)dt[0]);
        fpga_v3_ab_init(&P, 1000000u);
        e[0] = evk(0u, 5000u, 1u, 0.0); e[1] = evk(1u, 4900u, 5u, 100.0);     /* souhrn B 4900..5300 pres start 5000 */
        n1 = fpga_v3_ab_feed(&P, e, 2u, dt, 4u);
        e[0] = evk(1u, 6000u, 1u, 0.0);
        n2 = fpga_v3_ab_feed(&P, e, 1u, dt, 4u);
        CHECK(n1 == 0u && n2 == 0u && P.lost == 1u && !P.armed, "ab_feed souhrn B pres start: %u %u, ztraceno %u",
              (unsigned)n1, (unsigned)n2, (unsigned)P.lost);
        /* (4) start do jedne periody za prvni hranou souhrnu B: stop = druha hrana = T0 + perioda (14000 - 15000 + 10000);
         * (5) v0.45.23: start 1,5 periody za ni (25500 + 1500 = 27000) -> stop = T0 + 2 periody uvnitr souhrnu (500);
         *     do v0.45.22 se zahodil;
         * (6) prvni hrana B blize startu nez FPGA_V3_AB_GUARD_U (soucasna, B = A): zahodit */
        int64_t d5;
        fpga_v3_ab_init(&P, 1000000u);
        e[0] = evk(0u, 15000u, 1u, 0.0); e[1] = evk(1u, 14000u, 5u, 10000.0);
        n1 = fpga_v3_ab_feed(&P, e, 2u, dt, 4u); d2 = dt[0];
        e[0] = evk(0u, 27000u, 1u, 0.0); e[1] = evk(1u, 25500u, 5u, 1000.0);
        n2 = fpga_v3_ab_feed(&P, e, 2u, dt, 4u); d5 = dt[0];
        e[0] = evk(0u, 50000u, 1u, 0.0); e[1] = evk(1u, 50000u - FPGA_V3_AB_GUARD_U + 1u, 5u, 10000.0);
        n3 = fpga_v3_ab_feed(&P, e, 2u, dt, 4u);
        CHECK(n1 == 1u && d2 == 9000 && n2 == 1u && d5 == 500 && n3 == 0u && P.n == 2u && P.lost == 1u && !P.armed,
              "ab_feed druha hrana souhrnu B: %u dt %lld, %u dt %lld, %u, n %u, ztraceno %u", (unsigned)n1, (long long)d2,
              (unsigned)n2, (long long)d5, (unsigned)n3, (unsigned)P.n, (unsigned)P.lost);
        /* v0.45.23: souhrn B s predelickou P = 16 (T0 = kazda 16. hrana pinu, perioda pinu 1000):
         * (7) start 6,5 periody PRED T0 -> stop = prvni hrana pinu po startu = T0 - 6 period (500), ne T0 (6500);
         * (8) start 37,5 periody za T0 -> stop T0 + 38 period (500);
         * (9) bez predelicky start za koncem souhrnu (k > N - 1) -> zahodit;
         * (10) start dlouho pred souhrnem bez predelicky -> stop = T0 (B do T0 nemel hranu) */
        int64_t d7, d8, d10; uint32_t n4;
        fpga_v3_ab_init(&P, 100000000u);
        e[0] = evk(0u, 93500u, 1u, 0.0); e[1] = evk(1u, 100000u, 80u, 1000.0); e[1].plog2 = 4u;
        n1 = fpga_v3_ab_feed(&P, e, 2u, dt, 4u); d7 = dt[0];
        e[0] = evk(0u, 137500u, 1u, 0.0); e[1] = evk(1u, 100000u, 80u, 1000.0); e[1].plog2 = 4u;
        n2 = fpga_v3_ab_feed(&P, e, 2u, dt, 4u); d8 = dt[0];
        e[0] = evk(0u, 204500u, 1u, 0.0); e[1] = evk(1u, 200000u, 5u, 1000.0);
        n3 = fpga_v3_ab_feed(&P, e, 2u, dt, 4u);
        e[0] = evk(0u, 300000u, 1u, 0.0); e[1] = evk(1u, 400000u, 5u, 1000.0);
        n4 = fpga_v3_ab_feed(&P, e, 2u, dt, 4u); d10 = dt[0];
        CHECK(n1 == 1u && d7 == 500 && n2 == 1u && d8 == 500 && n3 == 0u && n4 == 1u && d10 == 100000 && P.n == 3u && P.lost == 1u,
              "ab_feed souhrn B s predelickou: %u dt %lld, %u dt %lld, za koncem %u, pred souhrnem %u dt %lld, n %u, ztraceno %u",
              (unsigned)n1, (long long)d7, (unsigned)n2, (long long)d8, (unsigned)n3, (unsigned)n4, (long long)d10,
              (unsigned)P.n, (unsigned)P.lost);
        /* F-0297: vzdalenost k nejblizsi hrane B (ab.nr) jen pro starty uvnitr souhrnu: (7) a (8) +500 (nejblizsi hrana je
         * tu i stopem), (9) za koncem souhrnu a (10) dal nez P period pred T0 se nepocitaji */
        CHECK(P.nr.n == 2u && fabs(fpga_v3_stat_mean(&P.nr) - 500.0) < 1e-6, "ab_feed nejblizsi hrana B: n %u, stredni %.3f",
              (unsigned)P.nr.n, fpga_v3_stat_mean(&P.nr));
    }

    /* F-0297 (v0.45.25): NULA A-B ze znamenkove vzdalenosti k nejblizsi hrane B. Tentyz signal 10 MHz na A i B, B = A + delta,
     * sum znacek, nahodna faze vuci hranici segmentu 25 ms: prumer ab.nr musi dat delta i pro delta <= 0, kde prumer
     * intervalu "prvni hrana B po startu" dava ~perioda nebo diru -GUARD..0 (docs/audit/sim/2026-11-17_null_wrap.c), a ab.nr
     * musi zapocitat KAZDY start (i ty, ktere ochrana zahodi). */
    {
        static fpga_v3_ab_t P; fpga_v3_ev_t e[2]; int64_t dt[4];
        static const double DL[5] = { -500.0, -90.0, 0.0, 90.0, 500.0 };   /* delta B - A [ps] */
        const double U = 10000.0 / 16384.0, per = 100000.0;                 /* jednotka T/16384 pri 100 MHz [ps], 10 MHz */
        uint32_t rs = 777u;
        for (int i = 0; i < 5; i++) {
            double imean = 0.0; uint32_t ni = 0u;
            fpga_v3_ab_init(&P, 100000000000ull);
            for (uint32_t s = 0; s < 4000u; s++) {
                double r[3];
                for (int j = 0; j < 3; j++) { rs = rs * 1664525u + 1013904223u; r[j] = (double)(rs >> 8) / 16777216.0; }
                const double S = 1e9 + (double)s * 25e9, a = S + r[0] * per;   /* prvni hrana A segmentu, faze nahodna */
                double b = a + DL[i];                                           /* odpovidajici hrana B */
                if (b - per >= S) b -= per;                                     /* prvni hrana B segmentu muze byt predchozi */
                if (b < S) b += per;                                            /* ... nebo az nasledujici */
                e[0] = evk(0u, (uint64_t)((a + (r[1] - 0.5) * 240.0) / U + 0.5), 249999u, per / U);   /* sum +-120 ps */
                e[1] = evk(1u, (uint64_t)((b + (r[2] - 0.5) * 240.0) / U + 0.5), 249999u, per / U);
                const uint32_t k = fpga_v3_ab_feed(&P, e, 2u, dt, 4u);
                for (uint32_t q = 0; q < k; q++) { imean += (double)dt[q] * U; ni++; }
            }
            const double nm = fpga_v3_stat_mean(&P.nr) * U, ns = fpga_v3_stat_sd(&P.nr) * U;
            printf("  nula A-B: delta %+5.0f ps -> nejblizsi hrana %+7.1f ps (n %u, sigma %3.0f ps), prumer intervalu %+9.1f ps (n %u)\n",
                   DL[i], nm, (unsigned)P.nr.n, ns, ni ? imean / ni : 0.0, (unsigned)ni);
            CHECK(P.nr.n == 4000u && fabs(nm - DL[i]) < 8.0 && ns < 150.0,
                  "nula A-B delta %+.0f ps: nejblizsi hrana %+.1f ps, sigma %.0f ps, n %u", DL[i], nm, ns, (unsigned)P.nr.n);
        }
    }

    /* #395 (v0.45.31): okno stopu w_u. Tentyz signal 10 MHz na A i B (souhrny jako vyse), B = A + delta:
     *  (a) w_u = -WIN: soubeh hran (delta -500..+500 ps, t394 -126 ps) -> KAZDY start da interval ~delta (s w_u = 0 se
     *      pri delta <= ~GUARD vetsina startu zahodi a zbytek je ~0 / ~perioda);
     *  (b) zaporna NULA (t394: -8 874 ps) -> w_u = NULA - WIN, intervaly ~NULA, tj. po odectu 0 (driv cela perioda);
     *  (c) bezny odstup 30 ns: w_u = -WIN dava tytez intervaly jako w_u = 0. */
    {
        static fpga_v3_ab_t P; fpga_v3_ev_t e[2]; int64_t dt[4];
        const double U = 10000.0 / 16384.0, per = 100000.0;
        static const double DL[7] = { -500.0, -126.0, 0.0, 126.0, 500.0, -8874.0, 30000.0 };
        for (int i = 0; i < 7; i++) {
            for (int wv = 0; wv < 2; wv++) {
                uint32_t rs = 4242u + (uint32_t)i;                               /* tataz posloupnost pro w = 0 i w != 0 */
                double s1 = 0.0, s2 = 0.0; uint32_t ni = 0u;
                fpga_v3_ab_init(&P, 100000000000ull);
                if (wv) P.w_u = (i == 5 ? (int64_t)floor(DL[i] / U + 0.5) : 0) - (int64_t)FPGA_V3_AB_WIN_U;
                for (uint32_t s = 0; s < 4000u; s++) {
                    double r[3];
                    for (int j = 0; j < 3; j++) { rs = rs * 1664525u + 1013904223u; r[j] = (double)(rs >> 8) / 16777216.0; }
                    const double S = 1e9 + (double)s * 25e9, a = S + r[0] * per;
                    double b = a + DL[i];
                    if (b - per >= S) b -= per;
                    if (b < S) b += per;
                    e[0] = evk(0u, (uint64_t)((a + (r[1] - 0.5) * 240.0) / U + 0.5), 249999u, per / U);
                    e[1] = evk(1u, (uint64_t)((b + (r[2] - 0.5) * 240.0) / U + 0.5), 249999u, per / U);
                    const uint32_t k = fpga_v3_ab_feed(&P, e, 2u, dt, 4u);
                    for (uint32_t q = 0; q < k; q++) { const double v = (double)dt[q] * U; s1 += v; s2 += v * v; ni++; }
                }
                const double m = ni ? s1 / ni : 0.0, sg = sd(s1, s2, (int)ni);
                printf("  okno #395: delta %+7.0f ps, w %s -> intervalu %4u, ztraceno %4u, stredni %+10.1f ps, sigma %8.1f ps\n",
                       DL[i], wv ? "NULA-1ns" : "0       ", (unsigned)ni, (unsigned)P.lost, m, sg);
                if (wv) {
                    CHECK(ni == 4000u && P.lost == 0u && fabs(m - DL[i]) < 8.0 && sg < 150.0,
                          "okno #395 delta %+.0f ps: intervalu %u, ztraceno %u, stredni %+.1f, sigma %.1f", DL[i], (unsigned)ni,
                          (unsigned)P.lost, m, sg);
                } else if (i == 1) {
                    CHECK(P.lost > 1000u, "okno #395: bez okna se pri soubehu -126 ps ma zahazovat (ztraceno %u)", (unsigned)P.lost);
                } else if (i == 6) {
                    CHECK(ni == 4000u && fabs(m - DL[i]) < 8.0, "okno #395: bez okna bezny odstup 30 ns (stredni %+.1f)", m);
                }
            }
        }
        /* (d) jednotlive hrany (N = 1): B 100 jednotek PRED startem je stop jen s oknem; (e) bez okna az dalsi B */
        fpga_v3_ab_init(&P, 1000000u); P.w_u = -(int64_t)FPGA_V3_AB_WIN_U;
        e[0] = evk(0u, 10000u, 1u, 0.0); e[1] = evk(1u, 9900u, 1u, 0.0);
        uint32_t n1 = fpga_v3_ab_feed(&P, e, 2u, dt, 4u); const int64_t d1 = dt[0];
        e[0] = evk(1u, 30000u, 1u, 0.0);
        uint32_t n2 = fpga_v3_ab_feed(&P, e, 1u, dt, 4u);
        CHECK(n1 == 1u && d1 == -100 && n2 == 0u && P.n == 1u && !P.armed, "okno #395 jednotliva hrana B pred startem: %u dt %lld, %u",
              (unsigned)n1, (long long)d1, (unsigned)n2);
        fpga_v3_ab_init(&P, 1000000u);
        e[0] = evk(0u, 10000u, 1u, 0.0); e[1] = evk(1u, 9900u, 1u, 0.0);
        n1 = fpga_v3_ab_feed(&P, e, 2u, dt, 4u);
        e[0] = evk(1u, 30000u, 1u, 0.0);
        n2 = fpga_v3_ab_feed(&P, e, 1u, dt, 4u);
        CHECK(n1 == 0u && n2 == 1u && dt[0] == 20000, "okno #395 bez okna: B pred startem neni stop (%u %u dt %lld)",
              (unsigned)n1, (unsigned)n2, (long long)dt[0]);
        /* (f) stara hrana B (dal nez okno pred startem) stopem neni */
        fpga_v3_ab_init(&P, 1000000u); P.w_u = -(int64_t)FPGA_V3_AB_WIN_U;
        e[0] = evk(1u, 5000u, 1u, 0.0); n1 = fpga_v3_ab_feed(&P, e, 1u, dt, 4u);
        e[0] = evk(0u, 10000u, 1u, 0.0); n2 = fpga_v3_ab_feed(&P, e, 1u, dt, 4u);
        CHECK(n1 == 0u && n2 == 0u && P.armed, "okno #395: stara hrana B neni stop (%u %u armed %u)", (unsigned)n1, (unsigned)n2,
              (unsigned)P.armed);
        /* (h) s oknem: start dlouho pred souhrnem B (signal B zacina v T0) -> stop = T0 jako bez okna, ne neexistujici hrana
         *     T0 - perioda; (i) hrana B do GUARD pred BODEM OKNA (start + w_u) = dvojznacne -> start zahodit */
        fpga_v3_ab_init(&P, 100000000u); P.w_u = -(int64_t)FPGA_V3_AB_WIN_U;
        e[0] = evk(0u, 300000u, 1u, 0.0); e[1] = evk(1u, 400000u, 5u, 1000.0);
        n1 = fpga_v3_ab_feed(&P, e, 2u, dt, 4u);
        CHECK(n1 == 1u && dt[0] == 100000, "okno #395 start pred souhrnem B: %u dt %lld", (unsigned)n1, (long long)dt[0]);
        fpga_v3_ab_init(&P, 100000000u); P.w_u = -(int64_t)FPGA_V3_AB_WIN_U;
        e[0] = evk(0u, 50000u, 1u, 0.0); e[1] = evk(1u, 50000u - FPGA_V3_AB_WIN_U - 100u, 5u, 10000.0);
        n1 = fpga_v3_ab_feed(&P, e, 2u, dt, 4u);
        CHECK(n1 == 0u && P.lost == 1u, "okno #395 hrana B tesne pred bodem okna: %u, ztraceno %u", (unsigned)n1, (unsigned)P.lost);
        /* (g) zaporny interval ze zaznamu se znackami pri CS (pr_rec): mez CS se porovnava se znamenkem, ne pres uint64 */
        static fpga_v3_pr_t Q; fpga_v3_rec_t ra, rb; fpga_v3_ev_t e1[1];
        memset(&ra, 0, sizeof ra); memset(&rb, 0, sizeof rb); rb.ch = 1u;
        fpga_v3_pr_init(&Q, 4000000000ull); Q.ab.w_u = -(int64_t)FPGA_V3_AB_WIN_U;
        ra.seg_idx = 20u; e1[0] = evk(0u, 10000u, 1u, 0.0); n1 = fpga_v3_pr_rec(&Q, &ra, e1, 1u, 0, 1.0, dt, 4u);
        rb.seg_idx = 20u; rb.flags = FPGA_V3_R_CS; e1[0] = evk(1u, 9900u, 1u, 0.0); n2 = fpga_v3_pr_rec(&Q, &rb, e1, 1u, 0, 1.0, dt, 4u);
        CHECK(n1 == 0u && n2 == 1u && dt[0] == -100 && Q.lost_cs == 0u, "okno #395 zaporny interval pri CS: %u %u dt %lld, lost_cs %u",
              (unsigned)n1, (unsigned)n2, (long long)dt[0], (unsigned)Q.lost_cs);
    }

    /* fpga_v3_pr_rec (zaznamy -> parovani jako v ovladaci): zaznam se znackami pri CS (bit3) se paruje, ale interval,
     * na kterem se podili, plati jen < FPGA_V3_AB_CS_LIM_U (v0.45.2; driv se zahodil cely segment a pri spojitem signalu
     * tak kazda transakce SPI stala jeden interval, t365); po prepnuti zdroje B (fpga_v3_pr_switch) az za zaznamem B
     * s drzenim (FLAGS bit0); A a B ruznych segmentu */
    {
        static fpga_v3_pr_t Q; fpga_v3_rec_t ra, rb; fpga_v3_ev_t e1[1]; int64_t dt[4]; uint32_t n1, n2, n3, n4, n5;
        const uint64_t L = FPGA_V3_AB_CS_LIM_U;
        int64_t d1 = 0, d2 = 0;
        memset(&ra, 0, sizeof ra); memset(&rb, 0, sizeof rb); rb.ch = 1u;
        fpga_v3_pr_init(&Q, 4000000000ull);
        /* (1) B pri CS, kratky interval -> plati */
        ra.seg_idx = 10u; e1[0] = evk(0u, 1000u, 1u, 0.0); n1 = fpga_v3_pr_rec(&Q, &ra, e1, 1u, 0, 1.0, dt, 4u);
        rb.seg_idx = 10u; rb.flags = FPGA_V3_R_CS; e1[0] = evk(1u, 1200u, 1u, 0.0); n2 = fpga_v3_pr_rec(&Q, &rb, e1, 1u, 0, 1.0, dt, 4u);
        d1 = dt[0];
        const uint64_t ts1 = Q.t_st[0];                  /* v0.45.3: cas startu k intervalu (perioda taktu start/stop) */
        /* (2) A pri CS, kratky interval -> plati */
        ra.seg_idx = 11u; ra.flags = FPGA_V3_R_CS; e1[0] = evk(0u, 2000u, 1u, 0.0); (void)fpga_v3_pr_rec(&Q, &ra, e1, 1u, 0, 1.0, dt, 4u);
        rb.seg_idx = 11u; rb.flags = 0u; e1[0] = evk(1u, 2300u, 1u, 0.0); n3 = fpga_v3_pr_rec(&Q, &rb, e1, 1u, 0, 1.0, dt, 4u);
        d2 = dt[0];
        CHECK(ts1 == 1000u && Q.t_st[0] == 2000u, "pr_rec cas startu: %llu %llu", (unsigned long long)ts1, (unsigned long long)Q.t_st[0]);
        CHECK(n1 == 0u && n2 == 1u && d1 == 200 && n3 == 1u && d2 == 300 && Q.cs_a == 1u && Q.cs_b == 1u && Q.lost_cs == 0u,
              "pr_rec CS kratky interval: %u %u dt %lld, %u dt %lld, cs %u/%u", (unsigned)n1, (unsigned)n2, (long long)d1,
              (unsigned)n3, (long long)d2, (unsigned)Q.cs_a, (unsigned)Q.cs_b);
        /* (3) B pri CS, interval >= mez -> zahodit; (4) A pri CS v tomtez segmentu, interval >= mez -> zahodit */
        ra.seg_idx = 12u; ra.flags = 0u; e1[0] = evk(0u, 10000u, 1u, 0.0); (void)fpga_v3_pr_rec(&Q, &ra, e1, 1u, 0, 1.0, dt, 4u);
        rb.seg_idx = 12u; rb.flags = FPGA_V3_R_CS; e1[0] = evk(1u, 10000u + L, 1u, 0.0); n1 = fpga_v3_pr_rec(&Q, &rb, e1, 1u, 0, 1.0, dt, 4u);
        ra.seg_idx = 13u; ra.flags = FPGA_V3_R_CS; e1[0] = evk(0u, 20000u + L, 1u, 0.0); (void)fpga_v3_pr_rec(&Q, &ra, e1, 1u, 0, 1.0, dt, 4u);
        rb.seg_idx = 13u; rb.flags = 0u; e1[0] = evk(1u, 20001u + 2u * L, 1u, 0.0); n2 = fpga_v3_pr_rec(&Q, &rb, e1, 1u, 0, 1.0, dt, 4u);
        /* (5) start ze zaznamu A pri CS bez B v tomtez segmentu, stop az v cistem segmentu za mez -> zahodit */
        ra.seg_idx = 14u; ra.flags = FPGA_V3_R_CS; e1[0] = evk(0u, 30000u + 3u * L, 1u, 0.0); (void)fpga_v3_pr_rec(&Q, &ra, e1, 1u, 0, 1.0, dt, 4u);
        rb.seg_idx = 14u; rb.flags = 0u; (void)fpga_v3_pr_rec(&Q, &rb, e1, 0u, 0, 1.0, dt, 4u);
        ra.seg_idx = 15u; ra.flags = 0u; (void)fpga_v3_pr_rec(&Q, &ra, e1, 0u, 0, 1.0, dt, 4u);
        rb.seg_idx = 15u; e1[0] = evk(1u, 30005u + 4u * L, 1u, 0.0); n3 = fpga_v3_pr_rec(&Q, &rb, e1, 1u, 0, 1.0, dt, 4u);
        /* (6) cisty start i stop za mez -> plati (mez jen pro CS) */
        ra.seg_idx = 16u; e1[0] = evk(0u, 40000u + 5u * L, 1u, 0.0); (void)fpga_v3_pr_rec(&Q, &ra, e1, 1u, 0, 1.0, dt, 4u);
        rb.seg_idx = 16u; e1[0] = evk(1u, 40000u + 6u * L, 1u, 0.0); n4 = fpga_v3_pr_rec(&Q, &rb, e1, 1u, 0, 1.0, dt, 4u);
        d1 = dt[0];
        /* (7) neplatny B (bit0) -> start pryc */
        ra.seg_idx = 17u; e1[0] = evk(0u, 50000u + 7u * L, 1u, 0.0); (void)fpga_v3_pr_rec(&Q, &ra, e1, 1u, 0, 1.0, dt, 4u);
        rb.seg_idx = 17u; rb.flags = FPGA_V3_R_INVALID; n5 = fpga_v3_pr_rec(&Q, &rb, e1, 0u, 0, 1.0, dt, 4u);
        rb.flags = 0u;
        CHECK(n1 == 0u && n2 == 0u && n3 == 0u && Q.lost_cs == 3u && n4 == 1u && d1 == (int64_t)L && n5 == 0u && !Q.ab.armed &&
              Q.inv_b == 1u && Q.ab.n == 3u,
              "pr_rec CS dlouhy interval: %u %u %u ztraceno CS %u, cisty %u dt %lld, neplatny %u, n %u", (unsigned)n1, (unsigned)n2,
              (unsigned)n3, (unsigned)Q.lost_cs, (unsigned)n4, (long long)d1, (unsigned)n5, (unsigned)Q.ab.n);
        fpga_v3_pr_init(&Q, 1000000u);
        ra.seg_idx = 12u; e1[0] = evk(0u, 3000u, 1u, 0.0); (void)fpga_v3_pr_rec(&Q, &ra, e1, 1u, 0, 1.0, dt, 4u);
        rb.seg_idx = 13u; e1[0] = evk(1u, 3400u, 1u, 0.0); n1 = fpga_v3_pr_rec(&Q, &rb, e1, 1u, 0, 1.0, dt, 4u);
        CHECK(n1 == 1u && dt[0] == 400, "pr_rec A a B ruznych segmentu: %u, dt %lld", (unsigned)n1, (long long)dt[0]);
        fpga_v3_pr_switch(&Q);
        ra.seg_idx = 14u; e1[0] = evk(0u, 4000u, 1u, 0.0); (void)fpga_v3_pr_rec(&Q, &ra, e1, 1u, 0, 1.0, dt, 4u);
        rb.seg_idx = 14u; e1[0] = evk(1u, 4100u, 1u, 0.0); n1 = fpga_v3_pr_rec(&Q, &rb, e1, 1u, 0, 1.0, dt, 4u);  /* stary zdroj */
        ra.seg_idx = 15u; e1[0] = evk(0u, 5000u, 1u, 0.0); (void)fpga_v3_pr_rec(&Q, &ra, e1, 1u, 0, 1.0, dt, 4u);
        rb.seg_idx = 15u; rb.flags = FPGA_V3_R_INVALID; n2 = fpga_v3_pr_rec(&Q, &rb, e1, 0u, 0, 1.0, dt, 4u);        /* drzeni */
        rb.flags = 0u;
        ra.seg_idx = 16u; e1[0] = evk(0u, 6000u, 1u, 0.0); (void)fpga_v3_pr_rec(&Q, &ra, e1, 1u, 0, 1.0, dt, 4u);
        rb.seg_idx = 16u; e1[0] = evk(1u, 6300u, 1u, 0.0); n3 = fpga_v3_pr_rec(&Q, &rb, e1, 1u, 0, 1.0, dt, 4u);
        CHECK(n1 == 0u && n2 == 0u && n3 == 1u && dt[0] == 300, "pr_rec prepnuti zdroje B: %u %u %u, dt %lld",
              (unsigned)n1, (unsigned)n2, (unsigned)n3, (long long)dt[0]);
    }

    /* jednorazove deje (fpga_v3_ev_from_rec, fpga_v3_ab_feed, fpga_v3_skew_add) nad emulatorem se zpozdenym ACK: zaznamy jako
     * v ovladaci (fpga_v3_pr_rec: udalosti teze hranice segmentu, A pak B, se paruji spolu). Scenare: (a) 7 Hz, B = A +
     * 1,234 ms (jednotlive hrany, i pres hranici segmentu); (b) 1 kHz, B = A + 123,456 us (souhrny N = 25: presne jen prvni
     * hrany); (c) B = A: kalibrace zpozdeni a interval (souhrn B pres start -> zahodit); (d) A 2 Hz, 200 s bez signalu (T0 pretece), pak zase -> cas udalosti navazuje; (e) 7 Hz, B = A +
     * 140 ms (B pred dalsim A v tomtez segmentu: serazeni). Bez ztrat startu: intervalu = udalosti A. */
    {
        /* need = 1: kazdy start musi dat interval (intervalu >= udalosti A - 4) */
        static const struct { double f, d_s; uint32_t nseg, silent0, silent1; int skew; const char *nm; int need; } EV[] = {
            { 7.0, 1.234e-3, 1600u, 0u, 0u, 0, "7 Hz, B = A + 1,234 ms", 0 },
            { 1000.0, 123.456e-6, 800u, 0u, 0u, 0, "1 kHz, B = A + 123,456 us (souhrny)", 1 },
            { 1000.0, 950.0e-6, 800u, 0u, 0u, 0, "1 kHz, B = A + 950 us (B v segmentu prvni)", 1 },
            { 1000.0, 0.0, 400u, 0u, 0u, 1, "1 kHz, B = A: kalibrace zpozdeni", 0 },
            { 1000.0, 0.0, 400u, 0u, 0u, 0, "1 kHz, B = A: interval", 0 },
            { 2.0, 5.0e-3, 9200u, 400u, 8400u, 0, "2 Hz, B = A + 5 ms, 200 s ticho", 0 },
            { 7.0, 140.0e-3, 1600u, 0u, 0u, 0, "7 Hz, B = A + 140 ms (B pred dalsim A)", 0 },
        };
        for (unsigned c = 0; c < sizeof EV / sizeof EV[0]; c++) {
            static fpga_v3_link_t L; static fpga_v3_evu_t U; static fpga_v3_pr_t PR; static fpga_v3_stat_t ST;
            fpga_v3_link_init(&L); fpga_v3_evu_init(&U); fpga_v3_pr_init(&PR, 2000000000000ull);   /* max 1,22 s */
            fpga_v3_stat_init(&ST);
            fpga_v3_emu_init(&E, EV[c].f, EV[c].f, 30.0, 500u + c);
            fpga_v3_emu_set_phase(&E, 1, E.t_next[0] + EV[c].d_s);
            fpga_v3_emu_frame(&E, F);
            fpga_v3_ev_t ea[2];
            uint32_t nev = 0, bad = 0, t_ms = 0; double t_prev_a = -1.0, maxgap = 0.0;
            const double up = fpga_v3_unit_ps(100u);
            for (uint32_t s = 0; s < EV[c].nseg; s += 4) {
                for (int q = 0; q < 4; q++) {
                    const uint32_t si = s + (uint32_t)q;
                    const double f = (si >= EV[c].silent0 && si < EV[c].silent1) ? 0.0 : EV[c].f;
                    if (E.f_hz[0] == 0.0 && f > 0.0) { E.t_next[0] = 0.0101; E.t_next[1] = 0.0101 + EV[c].d_s; }
                    E.f_hz[0] = f; E.f_hz[1] = f;
                    fpga_v3_emu_segment(&E);
                }
                t_ms += 100u;
                fpga_v3_hdr_t h; uint32_t n_ok = 0, i0 = 0; int g = 0;
                if (fpga_v3_parse(F, &h, R, &n_ok) != FPGA_V3_OK) { bad++; break; }
                const uint32_t n = fpga_v3_link_take(&L, &h, n_ok, &i0, &g);
                for (uint32_t i = 0; i < n; i++) {
                    const fpga_v3_rec_t *r = &R[i0 + i];
                    const uint32_t na = fpga_v3_ev_from_rec(&U, r, 100u, t_ms, ea);
                    if (r->ch == 0u) {
                        for (uint32_t k = 0; k < na; k++) {            /* cas udalosti A proti skutecnosti: navaznost */
                            const double ts = (double)ea[k].t_u * up * 1e-12;
                            if (EV[c].silent1 && r->seg_idx == (uint16_t)EV[c].silent1 && k == 0) {
                                /* prvni hrana po tichu: absolutni cas obnovy = zacatek segmentu silent1 + 10,1 ms (T0 mezitim
                                 * pretekl -- 200 s > 171,8 s; rozbaleni z casu STM) */
                                const double tex = (double)EV[c].silent1 * 0.025 + 0.0101;
                                if (fabs(ts - tex) > fabs(maxgap)) maxgap = ts - tex;
                                t_prev_a = -1.0;
                            }
                            if (t_prev_a >= 0.0) {
                                const double per = 1.0 / EV[c].f, gap = ts - t_prev_a, kk = floor(gap / per + 0.5);
                                if (fabs(gap - kk * per) > fabs(maxgap)) maxgap = gap - kk * per;
                            }
                            t_prev_a = ts; nev++;
                        }
                    }
                    int64_t dt[4];
                    const uint32_t nd = fpga_v3_pr_rec(&PR, r, ea, na, EV[c].skew, up, dt, 4u);
                    for (uint32_t k = 0; k < nd; k++) {
                        const double ps = (double)dt[k] * up;
                        fpga_v3_stat_add(&ST, ps);
                        if (fabs(ps - EV[c].d_s * 1e12) > 300.0) bad++;
                    }
                }
                fpga_v3_build_ack(M, s, L.expect);
                fpga_v3_emu_frame(&E, F);
                fpga_v3_emu_rx(&E, M);
            }
            const double mean = fpga_v3_stat_mean(&ST), sd = fpga_v3_stat_sd(&ST);
            printf("  deje %-38s udalosti A %5u, intervalu %4u (ztraceno %u), stredni %.6f us sigma %.1f ps, zpozdeni %4u x %.1f ps, chyb %u, max odchylka casu A %.1e s\n",
                   EV[c].nm, (unsigned)nev, (unsigned)ST.n, (unsigned)PR.ab.lost, mean * 1e-6, sd, (unsigned)PR.sk.n, fpga_v3_stat_mean(&PR.sk),
                   (unsigned)bad, fabs(maxgap));
            CHECK(bad == 0 && fabs(maxgap) < 1e-9, "%s: chyb %u, odchylka casu %.2e s", EV[c].nm, (unsigned)bad, maxgap);
            CHECK(!EV[c].need || ST.n + 4u >= nev, "%s: intervalu %u z %u startu", EV[c].nm, (unsigned)ST.n, (unsigned)nev);
            if (EV[c].skew) {
                CHECK(PR.sk.n >= 100u && fabs(fpga_v3_stat_mean(&PR.sk)) < 10.0 && ST.n == 0u, "%s: zpozdeni %u x %.1f ps",
                      EV[c].nm, (unsigned)PR.sk.n, fpga_v3_stat_mean(&PR.sk));
            } else if (EV[c].d_s == 0.0) {
                CHECK(ST.n >= 100u, "%s: intervalu %u", EV[c].nm, (unsigned)ST.n);
            } else {
                CHECK(ST.n >= (c == 1 ? 25u : 8u) && fabs(mean - EV[c].d_s * 1e12) < 30.0 && sd < 80.0,
                      "%s: intervalu %u, stredni %.1f ps (ceka %.1f), sigma %.1f", EV[c].nm, (unsigned)ST.n, mean, EV[c].d_s * 1e12, sd);
                CHECK(ST.n + 2u >= nev && PR.ab.lost == 0u, "%s: intervalu %u z %u startu, ztraceno %u", EV[c].nm, (unsigned)ST.n,
                      (unsigned)nev, (unsigned)PR.ab.lost);
            }
        }
    }

    /* fpga_v3_grp_break: rozpracovane okno kanalu zahodi, druhy kanal necha. Synteticke zaznamy 40 kHz (1000 hran
     * na segment, perioda 4,096e7 jednotek, 10 znacek), K = 4: bez preruseni prvni okno = segmenty 0..3; s prerusenim
     * kanalu A pred segmentem 2 od v0.42.12 segmenty 4..7 (okno zacina jen na hranici mrizky K segmentu, spolecne
     * pro oba kanaly; driv 2..5); preruseni kanalu B kanal A neovlivni. */
    for (int brk = 0; brk < 3; brk++) {             /* 0 = bez preruseni, 1 = kanal A, 2 = kanal B */
        fpga_v3_grp_init(&G, 4u);
        fpga_v3_win_t w; int got = 0; uint32_t sf = 0xFFFFFFFFu, ns = 0; double f2 = 0.0;
        for (uint32_t s = 0; s < 12u && !got; s++) {
            if (s == 2u && brk) fpga_v3_grp_break(&G, (uint8_t)(brk - 1));
            const uint64_t P = 40960000ull, n = 10u;
            fpga_v3_rec_t r = { (uint16_t)s, 0u, 0u, (uint32_t)n, 1000ull * s, 1000ull * P * s,
                                n * (n - 1u) / 2u, P * n * (n - 1u) / 2u };
            if (fpga_v3_grp_feed(&G, &r, 100u, &w)) { got = 1; sf = w.seg_first; ns = w.nseg; f2 = w.f_2pt_hz; }
        }
        const uint32_t sf_exp = (brk == 1) ? 4u : 0u;
        printf("  grp_break %s: prvni okno seg %u..%u, f %.6f Hz\n", brk == 0 ? "zadny " : brk == 1 ? "kanal A" : "kanal B",
               (unsigned)sf, (unsigned)(sf + ns - 1u), f2);
        CHECK(got && sf == sf_exp && ns == 4u && fabs(f2 - 40000.0) < 1e-6,
              "grp_break %d: okno seg_first %u (cekano %u), nseg %u, f %.6f", brk, (unsigned)sf, (unsigned)sf_exp,
              (unsigned)ns, f2);
    }

    /* v0.43.0 (FW 0x0509, krok 1): kalibrace ze vstupniho pinu. Model retezu: 250 kodu se sirkou 25..55 (soucet = takt),
     * referencni histogram ring oscilatoru 2^20 udalosti umerne sirkam. */
    {
        static uint32_t ho[512], hp[512];
        uint32_t w[250], sw = 0u, acc = 0u;
        uint64_t s = 12345u;
        for (int k = 0; k < 250; k++) {
            s = s * 6364136223846793005ull + 1442695040888963407ull;
            w[k] = 25u + (uint32_t)((s >> 33) % 31u);
            sw += w[k];
        }
        memset(ho, 0, sizeof ho);
        for (int k = 0; k < 250; k++) { ho[k] = (uint32_t)(((uint64_t)w[k] << 20) / sw); acc += ho[k]; }
        ho[249] += (1u << 20) - acc;
        uint16_t nz = 0u; int16_t dev = 0;
        int r = fpga_v3_calpin_check(ho, ho, 512u, 250u, &nz, &dev);
        printf("  calpin: rovnomerny zdroj -> %d (kodu %u, osmina %+d promile)\n", r, (unsigned)nz, (int)dev);
        CHECK(r == 0 && nz == 250u && dev >= -1 && dev <= 1, "calpin rovnomerny: %d, nz %u, dev %d", r, (unsigned)nz, (int)dev);
        /* referencni tabulka spatne o ~1 % taktu (3 periody zvlneni sirek po 4 %) projde */
        for (int k = 0; k < 250; k++) hp[k] = (uint32_t)((double)ho[k] * (1.0 + 0.04 * sin(6.283185307 * 3.0 * k / 250.0)));
        r = fpga_v3_calpin_check(hp, ho, 512u, 250u, &nz, &dev);
        printf("  calpin: zvlneni sirek 4 %% -> %d (osmina %+d promile)\n", r, (int)dev);
        CHECK(r == 0 && dev > -30 && dev < 30 && dev != 0, "calpin zvlneni: %d, dev %d", r, (int)dev);
        /* soudelny zdroj: hrany jen v 5 kodech */
        memset(hp, 0, sizeof hp);
        for (int k = 100; k < 105; k++) hp[k] = 200000u;
        r = fpga_v3_calpin_check(hp, ho, 512u, 250u, &nz, &dev);
        printf("  calpin: soudelny zdroj -> %d (kodu %u)\n", r, (unsigned)nz);
        CHECK(r == 1 && nz == 5u, "calpin soudelny: %d, nz %u", r, (unsigned)nz);
        /* faze prosla takt 1,3x: prvnich 30 % taktu dvojnasobne */
        for (int k = 0; k < 250; k++) hp[k] = ho[k];
        acc = 0u;
        for (int k = 0; k < 250 && acc < (uint32_t)(0.3 * (1u << 20)); k++) { acc += ho[k]; hp[k] *= 2u; }
        r = fpga_v3_calpin_check(hp, ho, 512u, 250u, &nz, &dev);
        printf("  calpin: faze 1,3 taktu -> %d (osmina %+d promile)\n", r, (int)dev);
        CHECK(r == 2 && dev > 400, "calpin 1,3 taktu: %d, dev %d", r, (int)dev);
        /* faze prosla takt 1,03x: osmina +~170 promile -> odmitnout */
        for (int k = 0; k < 250; k++) hp[k] = ho[k];
        acc = 0u;
        for (int k = 0; k < 250 && acc < (uint32_t)(0.03 * (1u << 20)); k++) { acc += ho[k]; hp[k] *= 2u; }
        r = fpga_v3_calpin_check(hp, ho, 512u, 250u, &nz, &dev);
        CHECK(r == 2 && dev > 100, "calpin 1,03 taktu: %d, dev %d", r, (int)dev);
        /* bez reference: jen pocet kodu; 250 < 9/10 z 300 */
        r = fpga_v3_calpin_check(ho, NULL, 512u, 0u, &nz, &dev);
        CHECK(r == 0 && dev == 0, "calpin bez reference: %d, dev %d", r, (int)dev);
        r = fpga_v3_calpin_check(ho, ho, 512u, 300u, &nz, &dev);
        CHECK(r == 1, "calpin nz_ref 300: %d", r);
        memset(hp, 0, sizeof hp);
        r = fpga_v3_calpin_check(hp, NULL, 512u, 250u, &nz, &dev);
        CHECK(r == 3 && nz == 0u, "calpin prazdny: %d", r);
        /* rovnomernost faze PRED sberem (posun faze vuci taktu 10 ns za hranu = zlomek 100 MHz / f): zlaty rez
         * (11 603 104 Hz) skoro dokonaly; 10 MHz + 0,041 Hz vse v jedne osmine; 10 MHz + 1 Hz faze projde takt 1,05x
         * za 2^20 hran (nerovnomerny); 10 MHz + 10,5 Hz 11x (rovnomerny) */
        const int16_t cg = fpga_v3_calpin_cover(11603104.0, 1u << 20);
        const int16_t cs = fpga_v3_calpin_cover(10000000.041, 1u << 20);
        const int16_t cp = fpga_v3_calpin_cover(10000001.0, 1u << 20);
        const int16_t cr = fpga_v3_calpin_cover(10000010.5, 1u << 20);
        printf("  calpin pokryti faze 2^20 hran [promile]: 11 603 104 Hz %+d, 10 MHz +0,041 Hz %+d, +1 Hz %+d, +10,5 Hz %+d\n",
               (int)cg, (int)cs, (int)cp, (int)cr);
        CHECK(cg >= -2 && cg <= 2, "pokryti zlaty rez %d", (int)cg);
        CHECK(cs > 6000, "pokryti 10 MHz + 0,041 Hz %d", (int)cs);
        CHECK(cp > 100, "pokryti 10 MHz + 1 Hz %d", (int)cp);
        CHECK(cr > -20 && cr < 20, "pokryti 10 MHz + 10,5 Hz %d", (int)cr);
    }

    /* ── v0.45.7: chyba casovani podle faze taktu proti koherentnimu generatoru (fpga_v3_lin_*) ── */
    {
        const double tu10 = fpga_v3_lin_tu(27648u, 0u, 1u, 0u);                    /* MS 220 celociselne = presne 10 MHz */
        const double tu41 = fpga_v3_lin_tu(27647u, 213052243u, 213076844u, 0u);    /* `gen` 10 000 000,041 Hz (t374) */
        printf("  lin: perioda 10 MHz %.6f, 10 MHz + 0,041 Hz %.6f jednotek\n", tu10, tu41);
        CHECK(fabs(tu10 - 163840.0) < 1e-9, "lin tu 10 MHz %.9f", tu10);
        CHECK(fabs(tu41 - 163839.99933) < 2e-5, "lin tu +0,041 Hz %.6f", tu41);
        CHECK(fabs(fpga_v3_lin_tu(27648u, 0u, 1u, 2u) - 4.0 * 163840.0) < 1e-6, "lin tu R = 4");
        CHECK(fpga_v3_lin_tu(1u, 2u, 0u, 0u) == 0.0, "lin tu P3 = 0");
        /* v0.45.47 (#406): zaznej s referenci 10 MHz -- nasobky, podily 10 MHz/n, nevazany kmitocet, mimo rozsah */
        {
            int32_t rl;
            double b1 = fpga_v3_ref_beat(10000001.0, &rl);
            CHECK(fabs(b1 - 1.0) < 1e-6 && rl == 1, "beat 10 MHz + 1 Hz: %.6f rel %ld", b1, (long)rl);
            b1 = fpga_v3_ref_beat(19999998.0, &rl);
            CHECK(fabs(b1 - 2.0) < 1e-6 && rl == 2, "beat 20 MHz - 2 Hz: %.6f rel %ld", b1, (long)rl);
            b1 = fpga_v3_ref_beat(5000000.5, &rl);
            CHECK(fabs(b1 - 1.0) < 1e-6 && rl == -2, "beat 5 MHz + 0,5 Hz (2f): %.6f rel %ld", b1, (long)rl);
            b1 = fpga_v3_ref_beat(1000000.1, &rl);
            CHECK(fabs(b1 - 1.0) < 1e-6 && rl == -10, "beat 1 MHz + 0,1 Hz (10f): %.6f rel %ld", b1, (long)rl);
            b1 = fpga_v3_ref_beat(12500000.0, &rl);
            CHECK(fabs(b1 - 2.5e6) < 1e-3 && rl == 1, "beat 12,5 MHz mimo pasmo: %.1f rel %ld", b1, (long)rl);
            b1 = fpga_v3_ref_beat(7000000.0, &rl);
            CHECK(fabs(b1 - 3.0e6) < 1e-3 && rl == 1, "beat 7 MHz: %.1f rel %ld", b1, (long)rl);
            b1 = fpga_v3_ref_beat(500000.0, &rl);
            CHECK(b1 < 0.0 && rl == 0, "beat 500 kHz bez vztahu: %.1f rel %ld", b1, (long)rl);
            b1 = fpga_v3_ref_beat(0.0, &rl);
            CHECK(b1 < 0.0 && rl == 0, "beat 0 Hz");
        }

        /* syntetika: e(phi) = 400 sin + 150 cos(2x) jednotek, sum ~160 jednotek, linearni drift 300 jednotek pres beh */
        static fpga_v3_lin_t L;
        fpga_v3_lin_init(&L, tu41);
        uint64_t s = 777u;
        const uint64_t x0 = 123456789u, t0 = 5000000000000ull;
        const uint32_t NE = 24000u;
        const double xspan = (double)NE * 250000.0;
        for (uint32_t k = 0; k < NE; k++) {
            const uint64_t x = x0 + (uint64_t)k * 250000u + (k * 7u) % 5u;
            /* skutecny cas hrany od t0 vcetne driftu zpozdeni (drift posouva i fazi, ve ktere TDC hranu meri) */
            const double dr = 300.0 * (double)(x - x0) / xspan;
            const double tt = (double)(x - x0) * tu41 + dr;
            const double ph = fmod((double)(t0 % 16384u) + tt, 16384.0) / 16384.0;
            double nz = 0.0;
            for (int q = 0; q < 4; q++) { s = s * 6364136223846793005ull + 1442695040888963407ull; nz += (double)(s >> 11) / 9007199254740992.0 - 0.5; }
            const double e = 400.0 * sin(6.283185307179586 * ph) + 150.0 * cos(12.566370614359172 * ph);
            fpga_v3_lin_add(&L, x, t0 + (uint64_t)llround(tt + e + 277.0 * nz));
        }
        int16_t tab[FPGA_V3_LIN_NB];
        fpga_v3_lin_res_t lr;
        const int okt = fpga_v3_lin_table(&L, 100u, tab, &lr);
        double se = 0.0, emu = 0.0;
        double ev[FPGA_V3_LIN_NB], evn[FPGA_V3_LIN_NB];
        /* ocekavana tabulka: e prumerovana podle NAMERENE faze (skutecna + e), bez sumu -- tak ji vidi firmware i korekce */
        for (uint32_t k = 0; k < FPGA_V3_LIN_NB; k++) { ev[k] = 0.0; evn[k] = 0.0; }
        for (uint32_t q = 0; q < 16384u * 4u; q++) {
            const double ph = ((double)q + 0.5) / (16384.0 * 4.0);
            const double e = 400.0 * sin(6.283185307179586 * ph) + 150.0 * cos(12.566370614359172 * ph);
            double pm = fmod(ph * 16384.0 + e + 16384.0, 16384.0);
            const uint32_t k = (uint32_t)(pm * FPGA_V3_LIN_NB / 16384.0) % FPGA_V3_LIN_NB;
            ev[k] += e; evn[k] += 1.0;
        }
        for (uint32_t k = 0; k < FPGA_V3_LIN_NB; k++) { ev[k] = (evn[k] > 0.0) ? ev[k] / evn[k] : 0.0; emu += ev[k]; }
        emu /= (double)FPGA_V3_LIN_NB;
        for (uint32_t k = 0; k < FPGA_V3_LIN_NB; k++) se += ((double)tab[k] - (ev[k] - emu)) * ((double)tab[k] - (ev[k] - emu));
        se = sqrt(se / (double)FPGA_V3_LIN_NB);
        printf("  lin: tabulka %d, znacek %lu (nejmene v dilu %lu), sum v dilu %.1f, rozkmit %.0f, odchylka od e %.1f jednotek, drift %.1f\n",
               okt, (unsigned long)lr.n, (unsigned long)lr.nmin, lr.rms_in, lr.pp, se, lr.drift);
        CHECK(okt == 1 && lr.n == NE, "lin tabulka %d n %lu", okt, (unsigned long)lr.n);
        CHECK(se < 20.0, "lin tabulka proti e: rms %.1f", se);
        CHECK(lr.pp > 760.0 && lr.pp < 900.0, "lin rozkmit %.0f (e: -550 .. +283)", lr.pp);
        CHECK(lr.rms_in > 120.0 && lr.rms_in < 220.0, "lin sum v dilu %.1f", lr.rms_in);
        CHECK(fabs(lr.drift * xspan * 1e-9 - 300.0) < 30.0, "lin drift %.2f", lr.drift * xspan * 1e-9);
        /* korekce: po odecteni tabulky zbyva jen sum (druhy pruchod stejnymi daty) */
        fpga_v3_lin_t L2;
        fpga_v3_lin_init(&L2, tu41);
        s = 777u;
        for (uint32_t k = 0; k < NE; k++) {
            const uint64_t x = x0 + (uint64_t)k * 250000u + (k * 7u) % 5u;
            const double tt = (double)(x - x0) * tu41 + 300.0 * (double)(x - x0) / xspan;
            const double ph = fmod((double)(t0 % 16384u) + tt, 16384.0) / 16384.0;
            double nz = 0.0;
            for (int q = 0; q < 4; q++) { s = s * 6364136223846793005ull + 1442695040888963407ull; nz += (double)(s >> 11) / 9007199254740992.0 - 0.5; }
            const double e = 400.0 * sin(6.283185307179586 * ph) + 150.0 * cos(12.566370614359172 * ph);
            const uint64_t tm = t0 + (uint64_t)llround(tt + e + 277.0 * nz);
            fpga_v3_lin_add(&L2, x, tm - (uint64_t)(int64_t)fpga_v3_lin_corr(tab, tm));
        }
        int16_t tab2[FPGA_V3_LIN_NB];
        fpga_v3_lin_res_t lr2;
        (void)fpga_v3_lin_table(&L2, 100u, tab2, &lr2);
        printf("  lin: po korekci rozkmit %.0f (pred %.0f) jednotek\n", lr2.pp, lr.pp);
        CHECK(lr2.pp < 120.0, "lin po korekci rozkmit %.0f", lr2.pp);
        /* interpolace: rampa 100*k, stred dilu 5 = 500, mezi 5 a 6 = 550. v0.45.9: na hranici periody NE kruhove (skok 6300
         * mezi dily 63 a 0 by dal 3150) -- faze 0 = extrapolace z dilu 0,1 = -50, faze 16383 = z dilu 62,63 = 6350 */
        int16_t rp[FPGA_V3_LIN_NB];
        for (uint32_t k = 0; k < FPGA_V3_LIN_NB; k++) rp[k] = (int16_t)(100 * (int)k);
        const int32_t c5 = fpga_v3_lin_corr(rp, 7u * 16384u + 5u * 256u + 128u);
        const int32_t c55 = fpga_v3_lin_corr(rp, 5u * 256u + 256u);
        const int32_t c0 = fpga_v3_lin_corr(rp, 3u * 16384u);
        const int32_t cn = fpga_v3_lin_corr(rp, 63u * 256u + 128u);
        const int32_t ce = fpga_v3_lin_corr(rp, 5u * 16384u + 16383u);
        const int32_t c1 = fpga_v3_lin_corr(rp, 2u * 16384u + 64u);
        CHECK(c5 == 500 && c55 == 550 && c0 == -50 && cn == 6300 && ce == 6350 && c1 == -25,
              "lin interpolace %ld %ld %ld %ld %ld %ld", (long)c5, (long)c55, (long)c0, (long)cn, (long)ce, (long)c1);
        /* v0.45.9: pila e = 160*(faze - 0,5) jednotek (skok 160 = ~98 ps na hranici periody, jako t374 kanal B); tabulka =
         * prumery dilu. Korekce v krajnich puldilech musi sedet (kruhova interpolace tam chybovala az o 80 jednotek). */
        {
            int16_t sw[FPGA_V3_LIN_NB];
            for (uint32_t k = 0; k < FPGA_V3_LIN_NB; k++) sw[k] = (int16_t)lround(160.0 * (((double)k + 0.5) / FPGA_V3_LIN_NB - 0.5));
            double wmax = 0.0;
            for (uint32_t q = 0; q < 16384u; q++) {
                const double e = 160.0 * ((double)q / 16384.0 - 0.5);
                const double d = fabs((double)fpga_v3_lin_corr(sw, 9u * 16384u + q) - e);
                if (d > wmax) wmax = d;
            }
            printf("  lin: pila se skokem 160 na hranici periody -> nejvetsi chyba korekce %.1f jednotek\n", wmax);
            CHECK(wmax < 3.0, "lin pila pres hranici periody: chyba %.1f", wmax);
        }
        rp[10] = -1001; rp[11] = -1000;
        CHECK(fpga_v3_lin_corr(rp, 10u * 256u + 128u + 128u) == -1001 || fpga_v3_lin_corr(rp, 10u * 256u + 128u + 128u) == -1000,
              "lin interpolace zaporna");
        /* pomala rotace faze (3 otacky za beh) a drift 3000 jednotek: dily se navstevuji v ruznych casech -> bez odstraneni
         * driftu by tabulka nesla drift (e = 0, ocekava se plocha tabulka) */
        {
            static fpga_v3_lin_t L5;
            const double tus = 163840.0 + (16384.0 * 3.0 / (double)NE) / 250000.0;
            fpga_v3_lin_init(&L5, tus);
            for (uint32_t k = 0; k < NE; k++) {
                const uint64_t x = x0 + (uint64_t)k * 250000u;
                const double tt = (double)(x - x0) * tus + 3000.0 * (double)k / (double)NE;
                fpga_v3_lin_add(&L5, x, t0 + (uint64_t)llround(tt));
            }
            int16_t t5[FPGA_V3_LIN_NB];
            fpga_v3_lin_res_t r5;
            (void)fpga_v3_lin_table(&L5, 10u, t5, &r5);
            printf("  lin: pomala rotace + drift 3000 -> rozkmit tabulky %.0f jednotek\n", r5.pp);
            CHECK(r5.pp < 30.0, "lin pomala rotace s driftem: rozkmit %.0f", r5.pp);
        }
        /* malo dat: odmitnout */
        fpga_v3_lin_t L3;
        fpga_v3_lin_init(&L3, tu41);
        for (uint32_t k = 0; k < 500u; k++) fpga_v3_lin_add(&L3, x0 + (uint64_t)k * 250000u, t0 + (uint64_t)llround((double)k * 250000.0 * tu41));
        CHECK(fpga_v3_lin_table(&L3, 100u, tab2, &lr2) == 0, "lin malo dat");
        /* v0.45.46 (#408): prazdny dil (mezera v kodech TDC) se doplni interpolaci ze sousedu; nejvys 4 dily, nejvys 2 za sebou,
         * na kraji periody nejblizsi platny dil (bez prechodu 63 -> 0) */
        {
            static fpga_v3_lin_t Lm;
            int16_t tm[FPGA_V3_LIN_NB];
            fpga_v3_lin_res_t rm;
            Lm = L; Lm.n[20] = 0u; Lm.s[20] = Lm.ss[20] = Lm.sd[20] = 0.0;
            const int ok1 = fpga_v3_lin_table(&Lm, 100u, tm, &rm);
            const double mid = 0.5 * ((double)tm[19] + (double)tm[21]);
            printf("  lin: prazdny dil 20 -> tabulka %d, doplneno %lu, dil 20 %d (sousede %d %d, bez mezery %d)\n", ok1,
                   (unsigned long)rm.nfill, tm[20], tm[19], tm[21], tab[20]);
            CHECK(ok1 == 1 && rm.nfill == 1u && fabs((double)tm[20] - mid) <= 1.0 && abs(tm[20] - tab[20]) < 25,
                  "lin doplneni dilu 20: ok %d nfill %lu dil %d sousede %d %d", ok1, (unsigned long)rm.nfill, tm[20], tm[19], tm[21]);
            Lm = L; Lm.n[0] = 3u;                          /* dil 0 pod mezi (3 < 100): kraj periody -> kopie dilu 1 */
            const int ok2 = fpga_v3_lin_table(&Lm, 100u, tm, &rm);
            CHECK(ok2 == 1 && rm.nfill == 1u && tm[0] == tm[1], "lin doplneni dilu 0: ok %d dil0 %d dil1 %d", ok2, tm[0], tm[1]);
            Lm = L; Lm.n[30] = Lm.n[31] = Lm.n[32] = 0u;  /* 3 za sebou -> odmitnout */
            CHECK(fpga_v3_lin_table(&Lm, 100u, tm, &rm) == 0 && rm.nmin == 0u, "lin 3 dily za sebou odmitnuto");
            Lm = L; Lm.n[3] = Lm.n[13] = Lm.n[23] = Lm.n[33] = Lm.n[43] = 0u;   /* 5 dilu -> odmitnout */
            CHECK(fpga_v3_lin_table(&Lm, 100u, tm, &rm) == 0 && rm.nfill == 5u, "lin 5 dilu odmitnuto (nfill %lu)", (unsigned long)rm.nfill);
        }
        /* nekoherentni signal (nahodna prochazka faze): sum v dilu velky -> volajici odmitne */
        fpga_v3_lin_t L4;
        fpga_v3_lin_init(&L4, tu41);
        double rw = 0.0;
        for (uint32_t k = 0; k < NE; k++) {
            s = s * 6364136223846793005ull + 1442695040888963407ull;
            rw += ((double)(s >> 11) / 9007199254740992.0 - 0.5) * 400.0;
            const uint64_t x = x0 + (uint64_t)k * 250000u;
            fpga_v3_lin_add(&L4, x, t0 + (uint64_t)llround((double)(x - x0) * tu41 + rw));
        }
        (void)fpga_v3_lin_table(&L4, 100u, tab2, &lr2);
        printf("  lin: nekoherentni signal -> sum v dilu %.0f jednotek\n", lr2.rms_in);
        CHECK(lr2.rms_in > 1000.0, "lin nekoherentni sum %.0f", lr2.rms_in);
    }

    /* v0.45.39 (STATUS #369, docs/audit/2026-12-01_sw-korekce-faze.md): korekce teziste segmentu tabulkou e(phi).
     * Emulator pricita znacce chybu e(phi) = sum_k a cos + b sin (k = 1..3, perioda taktu 10 ns); tabulka pro korekci
     * = tataz funkce ve stredech 64 dilu (jako fpga_v3_lin_table). (a) koherentni 10,000000041 MHz: chyba se
     * v segmentu nezprumeruje -> velka chyba okna, korekce ji musi stahnout aspon 10x; (b) nesoudelny 13,7123 MHz:
     * chyba se zprumeruje sama, korekce nesmi zhorsit; (c) 30,0000001 MHz (3 faze na periodu signalu): Fourierova
     * vetev, korekce musi pomoci. */
    {
        static const double pa[3] = { 120.0, 40.0, 20.0 }, pb[3] = { 60.0, 0.0, 15.0 };
        static const double zero[3] = { 0.0, 0.0, 0.0 };
        const double up = fpga_v3_unit_ps(100u);
        int16_t tab[FPGA_V3_LIN_NB];
        /* tabulka je funkci NAMERENE faze (jako fpga_v3_lin_table na desce: dil = t_u & 0x3FFF namerene znacky), tedy
         * pro stred dilu phm hledame skutecnou fazi phi s phi + e(phi) = phm (iterace, |e'| < 1) a do tabulky e(phi) */
        for (uint32_t k = 0; k < FPGA_V3_LIN_NB; k++) {
            const double phm = 256.0 * (double)k + 128.0;
            double ph = phm, v = 0.0;
            for (int it = 0; it < 30; it++) {
                v = 0.0;
                for (int h = 1; h <= 3; h++) {
                    const double a = 2.0 * 3.14159265358979323846 * (double)h * ph / 16384.0;
                    v += (pa[h - 1] * cos(a) + pb[h - 1] * sin(a)) / up;
                }
                ph = phm - v;
            }
            tab[k] = (int16_t)lround(v);
        }
        static fpga_v3_segc_t sc;
        fpga_v3_segc_set(&sc, tab);
        static const struct { double f; double minred; const char *nm; } PH[] = {
            { 10e6 + 0.041, 10.0, "koherentni 10,000000041 MHz" },
            { 13712300.0, 0.0, "nesoudelny 13,7123 MHz" },
            { 30e6 + 0.1, 3.0, "30,0000001 MHz (3 faze)" },
        };
        for (unsigned i = 0; i < sizeof PH / sizeof PH[0]; i++) {
            res_t o0, o1, oz;
            run_ph(PH[i].f, 5.0, zero, zero, NULL, 2010u, 900u + i, &oz);
            run_ph(PH[i].f, 5.0, pa, pb, NULL, 2010u, 900u + i, &o0);
            run_ph(PH[i].f, 5.0, pa, pb, &sc, 2010u, 900u + i, &o1);
            for (int c = 0; c < 2; c++) {
                const double sz = sd(oz.sumL[c], oz.ssL[c], oz.nlsq[c]);
                const double s0 = sd(o0.sumL[c], o0.ssL[c], o0.nlsq[c]), s1 = sd(o1.sumL[c], o1.ssL[c], o1.nlsq[c]);
                /* chyba zpusobena fazi (nad sumem): v kvadrature */
                const double x0 = sqrt(fmax(s0 * s0 - sz * sz, 0.0)), x1 = sqrt(fmax(s1 * s1 - sz * sz, 0.0));
                printf("  segc %-30s %c: sigma LSQ bez chyby %.2e | s chybou %.2e | s korekci %.2e (oken %d, chyba faze %.2e -> %.2e)\n",
                       PH[i].nm, 'A' + c, sz, s0, s1, o1.nlsq[c], x0, x1);
                CHECK(o1.nlsq[c] >= 150 && o0.gaps == 0 && o1.gaps == 0, "segc %s %c: oken %d", PH[i].nm, 'A' + c, o1.nlsq[c]);
                if (PH[i].minred > 0.0)
                    CHECK(x0 > 3.0 * sz && x1 < x0 / PH[i].minred, "segc %s %c: chyba faze %.2e -> %.2e (cil %.0fx)",
                          PH[i].nm, 'A' + c, x0, x1, PH[i].minred);
                else
                    CHECK(s1 < 1.1 * s0 + 0.2 * sz, "segc %s %c: korekce zhorsila %.2e -> %.2e", PH[i].nm, 'A' + c, s0, s1);
            }
        }
        /* segc_corr primo: koherentni zaznam (vsechny znacky tataz faze) = tabulka; prazdny zaznam = 0 */
        fpga_v3_rec_t rr;
        memset(&rr, 0, sizeof rr);
        rr.n = 1000u; rr.t0 = 5000u; rr.st = (uint64_t)(163840.0 * 1000.0 * 999.0 / 2.0);   /* rozestup presne 10 taktu */
        const double cv = fpga_v3_segc_corr(&sc, &rr);
        CHECK(fabs(cv - (double)fpga_v3_lin_corr(tab, 5000u)) < 1.0, "segc koherentni %.1f vs tabulka %d", cv,
              (int)fpga_v3_lin_corr(tab, 5000u));
        rr.n = 0u;
        CHECK(fpga_v3_segc_corr(&sc, &rr) == 0.0, "segc prazdny zaznam");

        /* v0.45.40: tabulka z TEZIST SEGMENTU (fpga_v3_lin_add_seg) z emulatoru s touz chybou musi sedet s ocekavanou
         * tabulkou tab (funkce namerene faze); rozbaleny X0/T0 bere z G.c[ch] po fpga_v3_grp_feed jako ovladac */
        {
            const double f = 10e6 + 0.041;
            static fpga_v3_lin_t LS[2];
            const double tu = 16384.0 * 1e8 / f;                     /* perioda signalu [T/16384] pri taktu 100 MHz */
            fpga_v3_lin_init(&LS[0], tu); fpga_v3_lin_init(&LS[1], tu);
            fpga_v3_emu_init(&E, f, f, 80.0, 4242u);                  /* sum jedne znacky 80 ps jako na desce */
            for (int c = 0; c < 2; c++) for (int k = 0; k < 3; k++) { E.ph_a[c][k] = pa[k]; E.ph_b[c][k] = pb[k]; }
            E.gap_frac = 0.013;                                       /* v0.45.41: maska CS jako na desce */
            fpga_v3_grp_init(&G, 10u);
            uint32_t expect = 0, fr = 0;
            for (uint32_t s2 = 0; s2 < 4800u; s2 += 6) {             /* 2 min po 25 ms */
                for (int q = 0; q < 6; q++) fpga_v3_emu_segment(&E);
                fpga_v3_emu_frame(&E, F);
                fr++;
                fpga_v3_hdr_t h; uint32_t n_ok = 0;
                if (fpga_v3_parse(F, &h, R, &n_ok) != FPGA_V3_OK) { fails++; break; }
                for (uint32_t i = 0; i < n_ok; i++) {
                    fpga_v3_win_t w;
                    (void)fpga_v3_grp_feed(&G, &R[i], h.clk_mhz, &w);
                    const uint8_t c = (uint8_t)(R[i].ch & 1u);
                    if (R[i].n > 0u && !(R[i].flags & FPGA_V3_R_INVALID))
                        fpga_v3_lin_add_seg(&LS[c], G.c[c].x_prev, G.c[c].t_prev, &R[i]);
                }
                expect = h.rec_first + n_ok;
                fpga_v3_build_ack(M, fr, expect);
                fpga_v3_emu_rx(&E, M);
            }
            for (int c = 0; c < 2; c++) {
                int16_t ts[FPGA_V3_LIN_NB];
                fpga_v3_lin_res_t lr;
                const int ok = fpga_v3_lin_table(&LS[c], 20u, ts, &lr);
                double mu = 0.0, sq = 0.0;
                for (uint32_t k = 0; k < FPGA_V3_LIN_NB; k++) mu += (double)tab[k];
                mu /= (double)FPGA_V3_LIN_NB;
                for (uint32_t k = 0; k < FPGA_V3_LIN_NB; k++) { const double dd = (double)ts[k] - ((double)tab[k] - mu); sq += dd * dd; }
                const double rmsd = sqrt(sq / (double)FPGA_V3_LIN_NB) * up;
                printf("  lin ze segmentu %c: segmentu %u (nejmene v dilu %u), rozdil od ocekavane tabulky rms %.2f ps, "
                       "rozptyl v dilu %.1f ps, drift %.2f ps/1e9 hran\n", 'A' + c, (unsigned)lr.n, (unsigned)lr.nmin, rmsd,
                       lr.rms_in * up, lr.drift * up);
                CHECK(ok && lr.n >= 2000u && rmsd < 3.0, "lin ze segmentu %c: ok %d, segmentu %u, rozdil %.2f ps", 'A' + c, ok,
                      (unsigned)lr.n, rmsd);
            }
        }
    }

    printf(fails ? "FAIL (%d)\n" : "PASS\n", fails);
    return fails ? 1 : 0;
}
