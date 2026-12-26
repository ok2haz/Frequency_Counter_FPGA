/* Host test deniku kalibraci (#505) a formatu zalohy (#506).
 * cc -std=c11 -O2 -Wall -Wextra -ICM7/Core/Inc tests/host/t_denik.c -lm -o t_denik && ./t_denik */
#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include "denik.h"
#include "zaloha.h"

static void num(double v, int dec, const char *want)
{
    char b[24]; denik_num(b, sizeof b, v, dec);
    if (strcmp(b, want)) { printf("denik_num(%g,%d) = %s, cekano %s\n", v, dec, b, want); abort(); }
}
int main(void)
{
    num(0.0, 0, "0"); num(-0.04, 1, "0.0"); num(-0.05, 1, "-0.1"); num(1.9996, 3, "2.000"); num(25.0, 3, "25.000");
    num(-84.25, 2, "-84.25"); num(1234567.875, 1, "1234567.9"); num(12000005.0, 0, "12000005"); num(0.00001, 5, "0.00001"); num(NAN, 1, "?");

    denik_rec_t r, q; uint8_t b[DENIK_REC];
    memset(&r, 0, sizeof r);
    r.t_unix = 1766750400u; r.kind = DN_SKEW; r.flags = DN_F_NEW | DN_F_LOCK; r.fpga_fw = 0x0512; r.t_ocxo = 45.37f; r.t_board = -3.5f; r.t_fpga = NAN;
    r.dac = 24927; r.old_v = 0.0; r.new_v = -12.345678901234; r.sd = 1.5f; r.n = 4096; r.uptime_s = 77; strcpy(r.fw, "v1.5.34");
    denik_pack(&r, b); denik_unpack(b, &q);
    assert(q.t_unix == r.t_unix && q.kind == r.kind && q.flags == r.flags && q.fpga_fw == 0x0512 && q.dac == 24927 && q.new_v == r.new_v);
    assert(fabsf(q.t_ocxo - 45.37f) < 1e-3f && fabsf(q.t_board + 3.5f) < 1e-3f && isnan(q.t_fpga) && q.sd == 1.5f && q.n == 4096u && q.uptime_s == 77u);
    assert(!strcmp(q.fw, "v1.5.34") && b[0] == 0 && b[62] == 0 && b[63] == 0);

    char t[80];
    denik_text(&r, t, sizeof t); assert(!strcmp(t, "-12.3 ps"));
    r.flags |= DN_F_OLD; r.old_v = 3.0; denik_text(&r, t, sizeof t); assert(!strcmp(t, "3.0 -> -12.3 ps"));
    r.flags |= DN_F_START; denik_text(&r, t, sizeof t); assert(!strcmp(t, "3.0 -> -12.3 ps (po startu)"));
    r.flags = DN_F_OLD; denik_text(&r, t, sizeof t); assert(!strcmp(t, "zrušeno (bylo 3.0 ps)"));
    r.flags = DN_F_NEW | DN_F_INIT; r.kind = DN_G5V; r.new_v = 2.0; denik_text(&r, t, sizeof t); assert(!strcmp(t, "výchozí stav 2.00000"));
    for (int k = 1; k < DN_N; k++) assert(denik_item((uint8_t)k)->name != NULL && denik_item((uint8_t)k)->unit != NULL);
    assert(denik_item(255)->name[0] == '?');

    denik_time(0u, t, sizeof t); assert(!strcmp(t, "--.--.-- --:--"));
    denik_time(1784550896u, t, sizeof t); assert(!strcmp(t, "20.07.26 12:34"));
    denik_time(951868799u, t, sizeof t); assert(!strcmp(t, "29.02.00 23:59"));
    denik_time(1767225600u, t, sizeof t); assert(!strcmp(t, "01.01.26 00:00"));

    /* sledovani hodnoty */
    denik_watch_t w; memset(&w, 0, sizeof w);
    assert(!denik_step(&w, 0, 0.0, 0u));                              /* nic nebylo, nic neni */
    assert(!denik_step(&w, 1, 5.0, 1u) && !denik_step(&w, 1, 5.0, 10u) && denik_step(&w, 1, 5.0, 11u));
    denik_commit(&w); assert(!denik_step(&w, 1, 5.0, 12u) && w.rec == 5.0 && w.have_rec);
    for (uint32_t s = 20u; s < 40u; s++) assert(!denik_step(&w, 1, s, s));   /* drzene tlacitko: kazdou sekundu jina hodnota */
    assert(!denik_step(&w, 1, 39.0, 48u) && denik_step(&w, 1, 39.0, 49u));
    assert(!denik_step(&w, 1, 5.0, 50u) && !w.wait);                   /* navrat na puvodni = zadna zmena */
    assert(!denik_step(&w, 0, 0.0, 60u) && denik_step(&w, 0, 7.0, 70u)); denik_commit(&w); assert(!w.have_rec && !denik_step(&w, 0, 1.0, 71u));

    /* zaloha: CRC jako zlib, hlavicka se pozna a poskozena odmitne */
    assert(zal_crc(0u, "123456789", 9u) == 0xCBF43926u && zal_crc(zal_crc(0u, "1234", 4u), "56789", 5u) == 0xCBF43926u);
    zal_hdr_t h, g; uint8_t hb[ZAL_HDR];
    memset(&h, 0, sizeof h); h.ver = ZAL_VER; h.nsec = 6; h.len = 12345u; h.t_unix = 1766750400u; h.uid[2] = 0xDEADBEEFu; strcpy(h.fw, "v1.5.34");
    zal_hdr_pack(&h, hb);
    assert(zal_hdr_unpack(hb, &g) && g.len == 12345u && g.nsec == 6 && g.uid[2] == 0xDEADBEEFu && !strcmp(g.fw, "v1.5.34") && g.t_unix == h.t_unix);
    for (int i = 0; i < (int)ZAL_HDR; i++) { hb[i] ^= 4u; assert(!zal_hdr_unpack(hb, &g)); hb[i] ^= 4u; }
    h.ver = 2; zal_hdr_pack(&h, hb); assert(!zal_hdr_unpack(hb, &g));
    /* vymena desky: cizi ani bohatsi zaloha se sama neprepise, dokud z ni nebyla obnova */
    const uint32_t me[3] = { 1, 2, 3 }, other[3] = { 1, 2, 4 };
    assert(zal_may_replace(me, 90000u, me, 80000u, 0) && !zal_may_replace(other, 90000u, me, 80000u, 0) && zal_may_replace(other, 90000u, me, 64u, 1));
    assert(!zal_may_replace(me, 90000u, me, 1024u, 0) && zal_may_replace(me, 4000u, me, 0u, 0));
    puts("t_denik: PASS");
    return 0;
}
