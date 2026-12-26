/* Host test kroniky (#504) a kruhoveho zaznamu ve W25Q (w25q_store.c).
 * cc -std=c11 -O2 -Wall -Wextra -ICM7/Core/Inc tests/host/t_kronika.c -lm -o t_kronika && ./t_kronika
 * Mutace: python tests/host/mut_kronika.py */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "kronika.h"
#include "../../CM7/Core/Src/w25q_store.c"

/* ── Model flash NOR: zapis umi jen 1 -> 0, mazani po 4 kB ── */
#define SECT 6u
static uint8_t  fl[SECT * 4096u];
static uint32_t n_erase[SECT], n_prog, n_read, glitch_every;
static int      die_after = -1;                         /* po kolika zapsanych bajtech vypadne napajeni */

bool w25q_read(uint32_t a, uint8_t *b, uint32_t n)
{
    assert(a + n <= sizeof fl);
    memcpy(b, fl + a, n);
    if (glitch_every && ++n_read % glitch_every == 0u) b[n / 2u] |= 0x10u;    /* #415: 1 misto 0 */
    return true;
}
bool w25q_write(uint32_t a, const uint8_t *b, uint32_t n)
{
    assert(a + n <= sizeof fl);
    for (uint32_t i = 0; i < n; i++) {
        if (die_after == 0) return false;
        if (die_after > 0) die_after--;
        assert((fl[a + i] & b[i]) == b[i]);             /* zapis pres nesmazany bajt = znicena data */
        fl[a + i] &= b[i];
    }
    n_prog++;
    return true;
}
bool w25q_erase_sector(uint32_t a)
{
    if (die_after == 0) return false;
    memset(fl + a / 4096u * 4096u, 0xFF, 4096u); n_erase[a / 4096u]++;
    return true;
}

static void put(w25q_ring_t *r, uint32_t v)
{
    uint8_t b[32]; memset(b, 0, sizeof b); memcpy(b + 8, &v, 4);
    assert(w25q_ring_append(r, b));
}
static uint32_t val(const w25q_ring_t *r, uint32_t idx)
{
    uint8_t b[32];
    if (w25q_ring_read(r, idx, b, 1u) != 1u || !w25q_ring_ok(r, b)) return 0xFFFFFFFFu;
    uint32_t v; memcpy(&v, b + 8, 4); return v;
}

static void t_ring(void)
{
    memset(fl, 0xFF, sizeof fl);
    w25q_ring_t r;
    assert(!w25q_ring_init(&r, 0u, 1u, 32u) && !w25q_ring_init(&r, 0u, SECT, 48u));
    assert(w25q_ring_init(&r, 0u, SECT, 32u) && r.count == 0u && r.seq == 0u);
    /* 3000 zaznamu do 768 slotu; po kazdem restart, obsah musi byt vzdy souvisly az do nejnovejsiho */
    for (uint32_t i = 1; i <= 3000u; i++) {
        put(&r, i);
        w25q_ring_t q;
        assert(w25q_ring_init(&q, 0u, SECT, 32u));
        assert(q.head == r.head && q.count == r.count && q.seq == i && r.seq == i);
        assert(val(&q, q.count - 1u) == i);
        const uint32_t exp = i < 768u ? i : q.count;
        assert(q.count == exp && q.count <= 768u && (i <= 640u || q.count >= 640u));
        assert(val(&q, 0u) == i - q.count + 1u);
        if (i % 97u == 0u) r = q;
        if (i == 2900u) {                                                                    /* cteni pres konec oblasti */
            uint8_t w[100 * 32]; uint32_t seen = 0, x = 0, m;
            while ((m = w25q_ring_read(&r, x, w, 100u)) != 0u) {
                for (uint32_t k = 0; k < m; k++) { uint32_t v; memcpy(&v, w + 32u * k + 8u, 4); assert(v == 2900u - r.count + 1u + seen); seen++; }
                x += m;
            }
            assert(seen == r.count);
        }
    }
    for (uint32_t i = 0; i < SECT; i++) assert(n_erase[i] >= 3u && n_erase[i] <= 5u);      /* rovnomerne opotrebeni */
    /* cteni po davkach pres konec kruhu */
    uint8_t buf[100 * 32]; uint32_t got = 0, idx = 0, n;
    while ((n = w25q_ring_read(&r, idx, buf, 100u)) != 0u) {
        for (uint32_t k = 0; k < n; k++) { uint32_t v; assert(w25q_ring_ok(&r, buf + 32u * k)); memcpy(&v, buf + 32u * k + 8u, 4);
                                           assert(v == 3000u - r.count + 1u + got); got++; }
        idx += n;
    }
    assert(got == r.count);
    /* prechodna chyba cteni (kazde 5. cteni ma vadny bit) nesmi zmenit hlavu ani zahodit zaznam */
    w25q_ring_t g;
    for (glitch_every = 2u; glitch_every < 40u; glitch_every++)
        for (n_read = 0u; n_read < glitch_every; n_read += 1u) {
            const uint32_t keep = n_read;
            assert(w25q_ring_init(&g, 0u, SECT, 32u) && g.head == r.head && g.count == r.count && g.seq == 3000u);
            n_read = keep;
        }
    glitch_every = 5u;
    assert(w25q_ring_init(&g, 0u, SECT, 32u) && g.head == r.head && g.count == r.count && g.seq == 3000u);
    for (uint32_t i = 3001u; i <= 3100u; i++) { put(&g, i); assert(val(&g, g.count - 1u) == i); }
    assert(g.bad == 0u);
    glitch_every = 0u;
    assert(w25q_ring_clear(&g) && g.count == 0u);
    for (uint32_t i = 0; i < sizeof fl; i++) assert(fl[i] == 0xFFu);
    put(&g, 7u); assert(g.seq == 1u && val(&g, 0u) == 7u);
}

/* vypadek napajeni po libovolnem poctu zapsanych bajtu: predchozi zaznamy zustanou, dalsi jde zapsat */
static void t_power(void)
{
    for (int start = 120; start <= 136; start += 4)
        for (int d = 0; d <= 32; d++) {
            memset(fl, 0xFF, sizeof fl);
            w25q_ring_t r; assert(w25q_ring_init(&r, 0u, SECT, 32u));
            for (int i = 1; i <= start; i++) put(&r, (uint32_t)i);
            uint8_t b[32]; memset(b, 0xA5, sizeof b);
            die_after = d;
            (void)w25q_ring_append(&r, b);
            die_after = -1;
            assert(w25q_ring_init(&r, 0u, SECT, 32u));
            put(&r, 5000u); put(&r, 5001u);
            assert(val(&r, r.count - 1u) == 5001u && val(&r, r.count - 2u) == 5000u);
            assert(val(&r, 0u) == 1u);
            uint32_t good = 0;
            for (uint32_t i = 0; i < r.count; i++) if (val(&r, i) != 0xFFFFFFFFu) good++;
            assert(good == (uint32_t)start + (d == 32 ? 3u : 2u));
            assert(w25q_ring_init(&r, 0u, SECT, 32u) && val(&r, r.count - 1u) == 5001u);
        }
}

/* zapis selze bez restartu (napajeni zustalo): opakovany pokus nesmi psat pres nedopsany slot */
static void t_retry(void)
{
    memset(fl, 0xFF, sizeof fl);
    w25q_ring_t r; assert(w25q_ring_init(&r, 0u, SECT, 32u));
    for (uint32_t i = 1; i <= 10u; i++) put(&r, i);
    uint8_t b[32]; memset(b, 0, sizeof b);
    die_after = 9; assert(!w25q_ring_append(&r, b)); die_after = -1;
    put(&r, 11u); put(&r, 12u);
    assert(r.bad == 1u && r.count == 13u && val(&r, 12u) == 12u && val(&r, 11u) == 11u && val(&r, 10u) == 0xFFFFFFFFu && val(&r, 0u) == 1u);
    w25q_ring_t q; assert(w25q_ring_init(&q, 0u, SECT, 32u) && q.count == r.count && q.head == r.head && q.seq == r.seq);
}

static void t_pack(void)
{
    kron_rec_t r, q; uint8_t b[32];
    memset(&r, 0, sizeof r);
    r.t_unix = 1766750400u; r.dac = 24927.8046875; r.lock_pct = 97; r.rej = 3; r.err = 255; r.min = 60; r.flags = 0x41;
    r.t_ocxo = 45.37f; r.t_board = -12.5f; r.t_core = 61.5f; r.t_fpga = 38.0f; r.vc_mv = 1902.3f; r.tie_ns = 7.4f; r.pm_ns = 9.25f;
    r.sats = 11.75f; r.hdop = 0.8f; r.vbat_mv = 3040.0f;
    kron_pack(&r, b); kron_unpack(b, &q);
    assert(q.t_unix == r.t_unix && fabs(q.dac - r.dac) < 0.002 && q.lock_pct == 97 && q.rej == 3 && q.err == 255 && q.min == 60 && q.flags == 0x41);
    assert(fabsf(q.t_ocxo - 45.37f) < 0.006f && fabsf(q.t_board + 12.5f) < 0.006f && q.t_core == 61.5f && q.t_fpga == 38.0f);
    assert(fabsf(q.vc_mv - 1902.3f) < 0.06f && fabsf(q.tie_ns - 7.4f) < 0.06f && q.pm_ns == 9.25f && q.sats == 11.75f);
    assert(fabsf(q.hdop - 0.8f) < 0.01f && fabsf(q.vbat_mv - 3040.0f) <= 4.0f);
    /* neznamo zustane neznamo, nula zustane nula, preteceni nesmi vyrobit platne cislo */
    r.dac = -1.0; r.t_ocxo = r.t_board = r.t_core = r.t_fpga = r.vc_mv = r.tie_ns = r.pm_ns = r.sats = r.hdop = r.vbat_mv = NAN;
    kron_pack(&r, b); kron_unpack(b, &q);
    assert(q.dac < 0.0 && isnan(q.t_ocxo) && isnan(q.t_board) && isnan(q.t_core) && isnan(q.t_fpga) && isnan(q.vc_mv));
    assert(isnan(q.tie_ns) && isnan(q.pm_ns) && isnan(q.sats) && isnan(q.hdop) && isnan(q.vbat_mv));
    r.dac = 0.0; r.vc_mv = 0.0f; r.sats = 0.0f; r.tie_ns = 1e9f; r.pm_ns = 1e9f; r.t_core = -40.0f;
    kron_pack(&r, b); kron_unpack(b, &q);
    assert(q.dac == 0.0 && q.vc_mv == 0.0f && q.sats == 0.0f && isnan(q.tie_ns) && isnan(q.pm_ns) && isnan(q.t_core));
}

static kron_samp_t smp(uint32_t t, double dac, int lock)
{
    kron_samp_t p; memset(&p, 0, sizeof p);
    p.t_unix = t; p.dt_s = 10; p.lock = (int8_t)lock; p.dac = dac;
    p.t_ocxo = 45.0f; p.t_board = 30.0f; p.t_core = NAN; p.t_fpga = 35.0f; p.vc_mv = 1900.0f; p.tie_ns = 3.0f; p.pm_ns = 8.0f;
    p.sats = 10.0f; p.hdop = 0.9f; p.vbat_mv = 3000.0f;
    return p;
}

static void t_acc(void)
{
    kron_acc_t a; kron_rec_t r; kron_acc_reset(&a);
    const uint32_t H = 490000u * 3600u;
    int n = 0;
    /* 1. hodina: 40 min LOCK kod 100, 20 min FLL kod 400 -> prumer jen z LOCK, podil 67 % */
    for (uint32_t t = 0; t < 7200u; t += 10u) {
        kron_samp_t p = smp(H + t, (t < 2400u || t >= 3600u) ? 100.0 : 400.0, t < 2400u || t >= 3600u);
        if (t == 100u) { p.rej = 2; p.err = 3; p.flags = KRON_F_BOOT; }
        p.tie_ns = ((t / 10u) & 1u) ? 4.0f : 0.0f;
        if (kron_add(&a, &p, &r)) {
            n++;
            assert(t == 3600u && r.t_unix == H + 3590u && r.dac == 100.0 && r.lock_pct == 67 && r.min == 60);
            assert(r.rej == 2 && r.err == 3 && r.flags == KRON_F_BOOT && isnan(r.t_core) && fabsf(r.t_ocxo - 45.0f) < 1e-4f);
            assert(fabsf(r.tie_ns - sqrtf(8.0f)) < 1e-3f);
        }
    }
    assert(n == 1 && a.cover_s == 3600u && a.rej == 0u && a.flags == 0u);
    /* konec logu: mezera 5 h -> usek se uzavre s casem posledniho vzorku */
    kron_samp_t p = smp(H + 7200u + 5u * 3600u, 50.0, 0);
    assert(kron_add(&a, &p, &r) == 1 && r.t_unix == H + 7190u && r.min == 60);
    /* 5 min pred hodinou se samostatne nezapise, pripoji se k dalsi */
    kron_acc_reset(&a);
    n = 0;
    for (uint32_t t = 3300u; t < 7300u; t += 10u) { p = smp(H + t, 200.0, 0); if (kron_add(&a, &p, &r)) { n++; assert(r.min == 65 && r.dac == 200.0 && r.lock_pct == 0); } }
    assert(n == 1);
    /* kratky beh a pak dlouha mezera: zahodi se, do dalsiho useku nepretece */
    kron_acc_reset(&a);
    for (uint32_t t = 0; t < 300u; t += 10u) { p = smp(H + t, 1.0, 1); assert(!kron_add(&a, &p, &r)); }
    p = smp(H + 20000u, 9.0, 1); assert(!kron_add(&a, &p, &r) && a.cover_s == 10u && kron_mean(&a, KRON_M_DACL) == 9.0);
    kron_acc_reset(&a);                                              /* totez pri skoku casu zpet */
    for (uint32_t t = 0; t < 300u; t += 10u) { p = smp(H + t, 1.0, 1); assert(!kron_add(&a, &p, &r)); }
    p = smp(H - 9000u, 9.0, 1); assert(!kron_add(&a, &p, &r) && a.cover_s == 10u);
    /* cas zpet o hodiny (oprava RTC) = novy usek; neznamy cas se nepocita; neznamy stav -> podil 255 */
    kron_acc_reset(&a);
    for (uint32_t t = 0; t < 1000u; t += 10u) { p = smp(H + t, 5.0, -1); assert(!kron_add(&a, &p, &r)); }
    p = smp(0u, 5.0, 1); assert(!kron_add(&a, &p, &r) && a.cover_s == 1000u);
    p = smp(H - 9000u, 5.0, 1); assert(kron_add(&a, &p, &r) == 1 && r.lock_pct == KRON_LOCK_UNK && r.dac == 5.0 && r.min == 17);
}

/* ── Starnuti: umela data se znamym sklonem, teplotou, skoky po vypnuti a korelovanym sumem ── */
static kron_rec_t *D; static uint32_t DN;
static int rd(void *c, uint32_t i, kron_rec_t *r) { (void)c; if (i % 211u == 210u) return 0; *r = D[i]; return 1; }
static double gs(void) { double u = 0; for (int i = 0; i < 12; i++) u += rand() / (double)RAND_MAX; return u - 6.0; }

static void t_seg(void)                                             /* ktere hodiny do prolozeni patri */
{
    kron_seg_t s; memset(&s, 0, sizeof s);
    kron_rec_t r; memset(&r, 0, sizeof r); r.min = 60; r.dac = 1.0; r.t_ocxo = 45.0f; r.lock_pct = 100;
    uint32_t t = 1766750400u;
    for (int i = 0; i < 30; i++, t += 3600u) { r.t_unix = t; assert(kron_seg_step(&s, &r, 0u) == (i >= 23) && s.seg == 1u); }
#define STEP_(want) do { r.t_unix = t; t += 3600u; assert(kron_seg_step(&s, &r, 0u) == (want) && s.seg == 1u); } while (0)
    r.flags = KRON_F_HOLD; STEP_(0); r.flags = KRON_F_EXTREF; STEP_(0); r.flags = KRON_F_REFERR; STEP_(0); r.flags = KRON_F_DLOG | KRON_F_BOOT; STEP_(1); r.flags = 0;
    r.lock_pct = 89; STEP_(0); r.lock_pct = 90; STEP_(1); r.lock_pct = KRON_LOCK_UNK; STEP_(1);
    r.dac = -1.0; STEP_(0); r.dac = 1.0; r.t_ocxo = NAN; STEP_(0); r.t_ocxo = 45.0f; STEP_(1);
    t += 3600u; STEP_(1);                                            /* jeden chybejici zaznam usek nedeli */
    t += 7200u; r.t_unix = t; assert(!kron_seg_step(&s, &r, 0u) && s.seg == 2u);
    t += 3600u * 30u; r.t_unix = t; assert(!kron_seg_step(&s, &r, 0u) && s.seg == 3u);
}

static void t_fit(void)
{
    D = malloc(20000u * sizeof *D);
    int in2 = 0, runs = 200; double sua = 0, sd2 = 0;
    for (int q = 0; q < runs; q++) {
        srand(1000 + q);
        DN = 24u * 60u; double ou = 0, off = 24000.0;
        for (uint32_t i = 0; i < DN; i++) {
            kron_rec_t *r = &D[i]; memset(r, 0, sizeof *r);
            r->t_unix = 1766750400u + 3600u * i; r->min = 60; r->lock_pct = 100;
            if (i == 500u) { off += 40.0; r->flags = KRON_F_POR; }                     /* vypnuti: OCXO se usadil jinde */
            const double T = 45.0 + 0.4 * sin(6.283185307 * i / 24.0);
            ou = 0.8 * ou + gs() * 0.6;                                                 /* korelovane rezidua, r1 = 0,8 */
            r->t_ocxo = (float)T;
            r->dac = off + 1.5 * (i / 24.0) + 6.0 * (T - 45.0) + ou;
            if (i >= 500u && i < 524u) r->dac += 100.0;                                 /* nabeh po zapnuti se nesmi pocitat */
            if (i == 700u) { r->flags = KRON_F_HOLD; r->dac = 0.0; }
            if (i == 701u) { r->lock_pct = 20; r->dac = 0.0; }
        }
        kron_fit_t f; kron_fit(rd, NULL, DN, 0u, &f);
        assert(f.ok && f.temp_ok && f.seg == 2u && f.n > 1350u && f.n < 1400u && fabs(f.days - 58.95) < 0.1 && f.rej < 12u);
        assert(fabs(f.b - 6.0) < 1.0);
        if (fabs(f.a - 1.5) < 2.0 * f.ua) in2++;
        sua += f.ua; sd2 += (f.a - 1.5) * (f.a - 1.5);
    }
    const double u = sua / runs, sd = sqrt(sd2 / runs);
    printf("starnuti: udavana nejistota %.4f, skutecny rozptyl %.4f LSB/den, do 2u %d/%d\n", u, sd, in2, runs);
    assert(u > 0.7 * sd && u < 1.6 * sd && in2 > runs * 88 / 100);
    /* malo dat, jedna hodnota, okno mimo data */
    kron_fit_t f;
    kron_fit(rd, NULL, 20u, 0u, &f); assert(!f.ok);
    kron_fit(rd, NULL, 0u, 0u, &f);  assert(!f.ok && f.n == 0u);
    kron_fit(rd, NULL, DN, 0xFFFFFF00u, &f); assert(!f.ok);
    /* dve hodiny s cizim kodem, vypadek reference a mezera bez priznaku POR s nabehem po ni (tak to vypada z datalogu) */
    in2 = 0; sua = sd2 = 0;
    for (int q = 0; q < runs; q++) {
        srand(5000 + q); DN = 24u * 12u; double ou = 0;
        for (uint32_t i = 0; i < DN; i++) {
            kron_rec_t *r = &D[i]; memset(r, 0, sizeof *r);
            r->t_unix = 1766750400u + 3600u * i + (i >= 120u ? 50000u : 0u); r->min = 60; r->lock_pct = KRON_LOCK_UNK; r->flags = KRON_F_DLOG;
            ou = 0.8 * ou + gs() * 0.6;
            r->t_ocxo = 45.0f; r->dac = 24900.0 + 1.5 * (r->t_unix - 1766750400u) / 86400.0 + ou;
            if (i >= 120u) r->dac += 30.0 - 90.0 * exp(-(double)(i - 120u) / 5.0);
            if (i < 20u) r->dac -= 60.0;                                             /* zacatek zaznamu: nevime, jak dlouho OCXO bezi */
            if (i == 60u) r->dac -= 95.0;
            if (i == 200u) r->dac += 110.0;
            if (i == 90u) { r->dac += 5.0; r->flags |= KRON_F_REFERR; }
        }
        kron_fit(rd, NULL, DN, 0u, &f);
        assert(f.ok && f.seg == 2u && f.rej >= 2u && f.rej < 8u && f.n <= DN - 49u && f.neff < 0.5 * f.n && f.rms < 2.0);
        if (fabs(f.a - 1.5) < 2.0 * f.ua) in2++;
        sua += f.ua; sd2 += (f.a - 1.5) * (f.a - 1.5);
    }
    printf("s odlehlymi hodinami: udavana %.4f, skutecny rozptyl %.4f LSB/den, do 2u %d/%d\n", sua / runs, sqrt(sd2 / runs), in2, runs);
    assert(in2 > runs * 80 / 100 && sua / runs > 0.6 * sqrt(sd2 / runs));
    /* prilis mnoho useku */
    for (uint32_t i = 0; i < 20000u; i++) { memset(&D[i], 0, sizeof D[i]); D[i].t_unix = 1700000000u + 3600u * i + (i / 30u) * 9000u; D[i].min = 60; D[i].lock_pct = 100; D[i].t_ocxo = 45.0f; D[i].dac = 100.0 + (i % 7u); }
    DN = 20000u; kron_fit(rd, NULL, DN, 0u, &f); assert(f.ok && f.more && f.seg <= KRON_FIT_MAXSEG); DN = 24u * 60u;
    for (uint32_t i = 0; i < DN; i++) { memset(&D[i], 0, sizeof D[i]); D[i].t_unix = 1766750400u + 3600u * i; D[i].min = 60; }
    /* teplota stoji: teplotni clen se nepouzije, sklon zustane */
    for (uint32_t i = 0; i < DN; i++) { D[i].t_ocxo = 45.0f; D[i].dac = 100.0 + 2.0 * (i / 24.0); D[i].flags = 0; D[i].lock_pct = 255; }
    kron_fit(rd, NULL, DN, 0u, &f); assert(f.ok && !f.temp_ok && f.seg == 1u && fabs(f.a - 2.0) < 1e-6 && f.b == 0.0);
    /* teplota roste spolu s casem: oba vlivy se musi rozdelit */
    for (uint32_t i = 0; i < DN; i++) { const double d = i / 24.0, T = 40.0 + 0.1 * d + sin(i / 10.0); D[i].t_ocxo = (float)T; D[i].dac = 100.0 + 2.0 * d + 5.0 * T; }
    kron_fit(rd, NULL, DN, 0u, &f); assert(f.ok && f.temp_ok && fabs(f.a - 2.0) < 1e-3 && fabs(f.b - 5.0) < 1e-3);
    free(D);
}

static void t_bin(void)
{
    assert(kron_bin(1000u, 1000u, 120u, 120) == 119 && kron_bin(881u, 1000u, 120u, 120) == 0);
    assert(kron_bin(880u, 1000u, 120u, 120) == -1 && kron_bin(1001u, 1000u, 120u, 120) == -1);
    int last = -1;
    for (uint32_t t = 0; t < 315360000u; t += 3600000u) { const int i = kron_bin(1u + t, 315360000u, 315360000u, 120); assert(i >= last && i < 120); last = i; }
    assert(last == 119 || last == 118);
}

int main(void)
{
    t_ring(); t_power(); t_retry(); t_pack(); t_acc(); t_seg(); t_fit(); t_bin();
    puts("t_kronika: PASS");
    return 0;
}
