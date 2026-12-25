/**
 * @file    tmach.h
 * @brief   Stroj casu (STATUS #473): udalosti a prehled ze zaznamu segmentu v3 (25 ms bez mrtve doby, kanaly A a B).
 *
 * @details Ciste vypocty (hlavickove, host test `tests/host/t_tmach.c`), bez HAL. Z kazde dvojice sousednich segmentu
 *          tehoz kanalu vyjde casovy zbytek tau = dt - dx / f_ref [s]: o kolik dele (+) trval usek, nez by trval pri
 *          referencnim kmitoctu daneho behu. Zmena faze signalu je jednorazovy tau, zmena kmitoctu trvaly posun tau.
 *          Z tau se pozna:
 *            - SKOK faze (jednorazovy posun), ZTRACENE/PRIDANE hrany (posun o cely pocet period vstupu),
 *            - KMIT (posun a navrat), SKOK kmitoctu (trvaly posun) a VYPADEK (chybi signal nebo zaznamy).
 *          Vinik: stejna udalost na A i B ve stejnem segmentu = spolecna pricina (nase reference nebo tentyz zdroj),
 *          jinak jen dany vstup. Kmitocet se vztahuje k nasi referenci (GPSDO), takze jeji chyba je videt na obou.
 *
 * @note    Prahy: zbytek nad max(TM_K_SIGMA * sigma, TM_STEP_MIN_S) od medianu poslednich TM_WIN zbytku;
 *          skok kmitoctu = rozdil prumeru dvou sousednich oken nad max(TM_FSTEP_MIN_Y, 6 sigma / sqrt(TM_WIN)).
 *          Udalosti kratsi nez segment jsou videt jen jako posun faze (teziste segmentu).
 */
#ifndef TMACH_H
#define TMACH_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "fpga_v3.h"

#define TM_BIN_MS       2000u        /* sirka bodu prehledu */
#define TM_BINS         3300u        /* 6600 s = o neco vic nez kruh segmentu (~6500 s) */
#define TM_EVENTS       128u
#define TM_WIN          40u          /* okno mistniho odhadu [dvojice] = 1 s pri 25 ms */
#define TM_WIN_MIN      10u          /* mene vzorku = zatim nehlasit */
#define TM_K_SIGMA      8.0f
#define TM_STEP_MIN_S   30e-12f
#define TM_FSTEP_MIN_Y  5e-10        /* nejmensi hlaseny skok kmitoctu (pomerne) */
#define TM_NEW_SIGNAL_Y 1e-5         /* vetsi zmena = jiny signal, nova reference behu */
#define TM_OPEN_MAX     10u          /* delsi souvisla odchylka = skok kmitoctu, ne faze */
#define TM_DH           24u          /* historie rozdilu prumeru oken (vzorek kazdych TM_DH_STEP dvojic) */
#define TM_DH_STEP      8u
#define TM_DH_SKIP      10u          /* nejnovejsi vzorky (= 2 okna) se do prahu neberou, patri k prave mereneme deji */
#define TM_DH_K         5.0f         /* prah = nasobek obvykleho kolisani rozdilu (zkresleni faze TDC se zaznejem) */

#define TM_EV_STEP      1u           /* skok faze, size = posun [s] */
#define TM_EV_CYCLE     2u           /* ztracene (+) / pridane (-) hrany, extra = pocet, size = posun [s] */
#define TM_EV_GLITCH    3u           /* kmit (posun a navrat), size = spicka [s] */
#define TM_EV_FSTEP     4u           /* skok kmitoctu, size = pomerna zmena */
#define TM_EV_DROP      5u           /* vypadek, size = delka [s] */

#define TM_BL_ONE       0u           /* jen tento vstup */
#define TM_BL_BOTH      1u           /* stejne na A i B */

#define TM_NOTE_ACTION  0x01u        /* kratce po zasahu obsluhy (generator, nastaveni) */
#define TM_NOTE_LOOP    0x02u        /* smycka GPSDO mezitim menila stav nebo skokem kod DAC */
#define TM_NOTE_PPS     0x04u        /* skok 1PPS od GPS */
#define TM_NOTE_CAL     0x08u        /* rekalibrace TDC */
#define TM_NOTE_OTHER   0x10u        /* v tu chvili vypadl nebo se vratil druhy vstup (preslech) */
#define TM_OTHER_MS     600          /* soubeh s vypadkem druheho kanalu */
#define TM_P_OFF        7u           /* predelicka 7 = kanal vypnuty (FPGA ho nemeri), neni to vypadek */

typedef struct {
    uint32_t t_ms;                   /* prijeti prvniho postizeneho zaznamu */
    uint32_t seq;                    /* absolutni poradi zaznamu v kruhu segmentu (pro lupu) */
    float    size;                   /* viz TM_EV_* */
    int32_t  extra;                  /* TM_EV_CYCLE: pocet period vstupu */
    uint16_t seg_idx;                /* cislo segmentu (stejne pro A a B) */
    uint16_t len;                    /* delka v segmentech */
    uint8_t  ch, kind, blame, note;
} tm_event_t;

typedef struct { float ya, yb; float ra, rb; } tm_bin_t;    /* prumer y (NaN = bez dat) a nejvetsi |zbytek| [s] */

typedef struct {
    uint8_t  have, dropped, open, quiet, plog2;
    uint16_t idx;                    /* seg_idx posledniho platneho zaznamu */
    uint64_t x0, t0;                 /* posledni zaznam */
    double   xc, tc;                 /* teziste indexu a casu (sx / n, st / n) */
    double   f_ref;                  /* referencni kmitocet behu po predelicce [Hz]; 0 = sbira se */
    double   f_first;                /* prvni mereni behu (baze pro sber reference) */
    double   prev_fin;               /* kmitocet na vstupu pred zmenou (predelicky / skokem) [Hz]; 0 = nic k porovnani */
    float    prev_tau;               /* soucet zbytku odlisnych dvojic [s] (kmit, kdyz se kmitocet vrati) */
    uint8_t  skip;                   /* kolik divnych dvojic se po skoku preskocilo */
    float    y_off;                  /* posun grafu: zmeny, po kterych se ucila nova reference */
    uint16_t ref_n;
    float    win[2u * TM_WIN];       /* kruh zbytku tau [s]; NaN = vyrazeny */
    uint16_t wn, wp;
    float    sigma, med;             /* z posledniho okna TM_WIN */
    float    prev_r;                 /* zbytek predchozi dvojice vuci medianu */
    float    net, peak;              /* rozpracovana udalost faze */
    uint32_t ev_ms, ev_seq;
    uint16_t ev_idx, ev_len;
    uint16_t fhold;                  /* po skoku kmitoctu chvili nehlasit dalsi */
    float    dh[TM_DH];              /* historie rozdilu prumeru oken [s] */
    uint8_t  dn, dp, dcnt, armed;    /* armed = kolik dvojic jeste hledat vrchol rozbihajiciho se skoku */
    float    a_peak;                 /* nejvetsi rozdil od nahozeni */
    uint32_t a_ms, a_seq;
    uint16_t a_idx;
    uint32_t drop_ms, drop_seq;
    uint16_t drop_idx;
    double   last_dt;                /* delka posledni dvojice [s] = delka segmentu */
} tm_ch_t;

typedef struct {
    tm_ch_t    ch[2];
    tm_event_t ev[TM_EVENTS];
    uint32_t   ev_total;
    tm_bin_t   bin[TM_BINS];
    uint32_t   bin_id;               /* cislo rozpracovaneho bodu (t_ms / TM_BIN_MS) */
    uint32_t   bin_first;            /* prvni bod, ktery ma smysl (od startu nebo nulovani) */
    double     acc_y[2];
    float      acc_r[2];
    uint32_t   acc_n[2];
    uint8_t    started;
    uint32_t   cnt[2][6];            /* udalosti od startu po kanalu a druhu (TM_EV_*) */
    uint32_t   n_lost[2];            /* kolikrat kanal ztratil signal (hned na zacatku, ne az po navratu) */
} tm_state_t;

static inline void tm_bin_clear(tm_bin_t *b)
{
    b->ya = NAN; b->yb = NAN; b->ra = 0.0f; b->rb = 0.0f;
}

/* Vynulovani (nulovana pamet = take platny prazdny stav, az na NaN v prehledu -- proto se vola vzdy). */
static inline void tm_init(tm_state_t *s)
{
    memset(s, 0, sizeof *s);
    for (uint32_t i = 0; i < TM_BINS; i++) tm_bin_clear(&s->bin[i]);
}

/* Posun rozpracovaneho bodu prehledu na cas t_ms (uzavre dosavadni bod, preskocene necha bez dat). */
static inline void tm_bin_advance(tm_state_t *s, uint32_t t_ms)
{
    const uint32_t id = t_ms / TM_BIN_MS;
    if (!s->started) { s->started = 1u; s->bin_id = id; s->bin_first = id; return; }
    if ((int32_t)(id - s->bin_id) <= 0) return;
    tm_bin_t *b = &s->bin[s->bin_id % TM_BINS];
    b->ya = s->acc_n[0] ? (float)(s->acc_y[0] / s->acc_n[0]) : NAN;
    b->yb = s->acc_n[1] ? (float)(s->acc_y[1] / s->acc_n[1]) : NAN;
    b->ra = s->acc_r[0]; b->rb = s->acc_r[1];
    uint32_t skip = id - s->bin_id;
    if (skip > TM_BINS) skip = TM_BINS;
    for (uint32_t k = 1; k <= skip; k++) tm_bin_clear(&s->bin[(s->bin_id + k) % TM_BINS]);
    s->bin_id = id;
    for (int c = 0; c < 2; c++) { s->acc_y[c] = 0.0; s->acc_r[c] = 0.0f; s->acc_n[c] = 0u; }
}

/* Median n hodnot (vkladaci trideni kopie, n <= TM_WIN). */
static inline float tm_median(float *v, uint32_t n)
{
    for (uint32_t i = 1; i < n; i++) {
        const float x = v[i];
        uint32_t j = i;
        while (j > 0u && v[j - 1u] > x) { v[j] = v[j - 1u]; j--; }
        v[j] = x;
    }
    if (n == 0u) return 0.0f;
    return (n & 1u) ? v[n / 2u] : 0.5f * (v[n / 2u - 1u] + v[n / 2u]);
}

/* Median a robustni sigma (1,4826 * MAD) z poslednich TM_WIN zbytku. @return pocet pouzitych */
static inline uint32_t tm_local(tm_ch_t *c)
{
    float v[TM_WIN];
    uint32_t n = 0u;
    const uint32_t back = (c->wn < TM_WIN) ? c->wn : TM_WIN;
    for (uint32_t i = 0; i < back; i++) {
        const float x = c->win[(c->wp + 2u * TM_WIN - 1u - i) % (2u * TM_WIN)];
        if (!isnan(x)) v[n++] = x;
    }
    if (n == 0u) return 0u;
    c->med = tm_median(v, n);
    for (uint32_t i = 0; i < n; i++) v[i] = fabsf(v[i] - c->med);
    c->sigma = 1.4826f * tm_median(v, n);
    return n;
}

static inline void tm_win_reset(tm_ch_t *c)
{
    c->wn = 0u; c->wp = 0u; c->prev_r = 0.0f; c->open = 0u; c->quiet = 0u;
    c->dn = 0u; c->dp = 0u; c->dcnt = 0u; c->armed = 0u;
}

/* Vlozi udalost a urci vinika podle druheho kanalu. */
static inline void tm_add_event(tm_state_t *s, tm_event_t *e)
{
    const uint32_t have = (s->ev_total < TM_EVENTS) ? s->ev_total : TM_EVENTS;
    for (uint32_t k = 0; k < have && k < 8u; k++) {
        tm_event_t *o = &s->ev[(s->ev_total - 1u - k) % TM_EVENTS];
        if (o->ch == e->ch || o->kind != e->kind) continue;
        const int d = (int)(int16_t)(e->seg_idx - o->seg_idx);
        if (d > (int)TM_OPEN_MAX || d < -(int)TM_OPEN_MAX) continue;
        if (e->kind != TM_EV_DROP) {
            const float a = e->size, b = o->size;
            if (a * b <= 0.0f) continue;
            const float r = a / b;
            if (r < 0.5f || r > 2.0f) continue;
        }
        o->blame = TM_BL_BOTH; e->blame = TM_BL_BOTH;
        break;
    }
    if (e->kind != TM_EV_DROP) {                          /* skok jednoho vstupu, kdyz druhy zmizel/naskocil */
        const tm_ch_t *q = &s->ch[e->ch & 1u ? 0 : 1];
        if (q->dropped && (int32_t)(e->t_ms - q->drop_ms) > -TM_OTHER_MS) e->note |= TM_NOTE_OTHER;
        for (uint32_t k = 0; k < have && k < 8u; k++) {
            const tm_event_t *o = &s->ev[(s->ev_total - 1u - k) % TM_EVENTS];
            if (o->ch == e->ch || o->kind != TM_EV_DROP) continue;
            const int32_t d0 = (int32_t)(e->t_ms - o->t_ms);
            const int32_t d1 = d0 - (int32_t)(o->size * 1000.0f);
            if ((d0 > -TM_OTHER_MS && d0 < TM_OTHER_MS) || (d1 > -TM_OTHER_MS && d1 < TM_OTHER_MS))
                e->note |= TM_NOTE_OTHER;
        }
    }
    s->ev[s->ev_total % TM_EVENTS] = *e;
    s->ev_total++;
    if (e->kind < 6u) s->cnt[e->ch & 1u][e->kind]++;
}

/* Stav kanalu: 0 = nemeri se (predelicka 7), 1 = signal, 2 = bez signalu nebo jeste nic. */
static inline uint8_t tm_channel_state(const tm_state_t *s, uint8_t ch)
{
    const tm_ch_t *c = &s->ch[ch & 1u];
    if (c->plog2 == TM_P_OFF) return 0u;
    return (c->have && !c->dropped) ? 1u : 2u;
}

/* Udalost s hodnotami rozpracovane udalosti kanalu. */
static inline tm_event_t tm_ev_of(const tm_ch_t *c, uint8_t ch, uint8_t kind, float size)
{
    tm_event_t e;
    memset(&e, 0, sizeof e);
    e.t_ms = c->ev_ms; e.seq = c->ev_seq; e.seg_idx = c->ev_idx; e.len = c->ev_len;
    e.ch = ch; e.kind = kind; e.size = size;
    return e;
}

/* Uzavreni udalosti faze: kmit / ztracene hrany / skok. */
static inline void tm_close_phase(tm_state_t *s, tm_ch_t *c, uint8_t ch)
{
    const double f_in = c->f_ref * (double)(1u << c->plog2);
    tm_event_t e;
    c->open = 0u;
    if (fabsf(c->net) < 0.35f * c->peak) {
        e = tm_ev_of(c, ch, TM_EV_GLITCH, c->peak);
    } else {
        const double per = (double)c->net * f_in;
        const double whole = floor(per + 0.5);
        if ((whole >= 1.0 || whole <= -1.0) && fabs(per - whole) < 0.1) {
            e = tm_ev_of(c, ch, TM_EV_CYCLE, c->net);
            e.extra = (int32_t)whole;
        } else {
            e = tm_ev_of(c, ch, TM_EV_STEP, c->net);
        }
    }
    tm_add_event(s, &e);
}

/* Skok kmitoctu: prumer zbytku novejsiho okna minus starsiho. Po prekroceni prahu se jeste az TM_WIN dvojic hleda
 * vrchol (tam je rozdil roven cele zmene), teprve pak se hlasi. Prah roste s obvyklym kolisanim tohoto rozdilu. */
static inline void tm_fstep(tm_state_t *s, tm_ch_t *c, uint8_t ch, uint32_t t_ms, uint32_t seq, uint16_t idx, double dt)
{
    double a = 0.0, b = 0.0;
    uint32_t na = 0u, nb = 0u;
    for (uint32_t i = 0; i < 2u * TM_WIN; i++) {
        const float x = c->win[(c->wp + 2u * TM_WIN - 1u - i) % (2u * TM_WIN)];
        if (isnan(x)) continue;
        if (i < TM_WIN) { b += x; nb++; } else { a += x; na++; }
    }
    if (na < TM_WIN / 2u || nb < TM_WIN / 2u) return;
    const float d = (float)(b / nb - a / na);
    if (++c->dcnt >= TM_DH_STEP) {
        c->dcnt = 0u;
        c->dh[c->dp] = fabsf(d);
        c->dp = (uint8_t)((c->dp + 1u) % TM_DH);
        if (c->dn < TM_DH) c->dn++;
    }
    if (!c->armed) {
        if (c->fhold || c->dn < TM_DH_SKIP + 4u) return;
        float v[TM_DH];
        uint32_t n = 0u;
        for (uint32_t i = TM_DH_SKIP; i < c->dn; i++) v[n++] = c->dh[(c->dp + TM_DH - 1u - i) % TM_DH];
        float lim = (float)(TM_FSTEP_MIN_Y * dt);
        const float noise = 6.0f * c->sigma / 6.32f;                    /* 6 sigma / sqrt(TM_WIN) */
        const float wander = TM_DH_K * 1.4826f * tm_median(v, n);
        if (noise > lim) lim = noise;
        if (wander > lim) lim = wander;
        if (fabsf(d) <= lim) return;
        c->armed = TM_WIN; c->a_peak = d; c->a_ms = t_ms; c->a_seq = seq; c->a_idx = idx;
        return;
    }
    if (d * c->a_peak > 0.0f && fabsf(d) > fabsf(c->a_peak)) { c->a_peak = d; c->a_ms = t_ms; c->a_seq = seq; c->a_idx = idx; }
    if (--c->armed && d * c->a_peak > 0.0f && fabsf(d) > 0.6f * fabsf(c->a_peak)) return;
    c->armed = 0u;
    const uint32_t back_ms = (uint32_t)(TM_WIN * dt * 1e3);
    c->ev_ms = c->a_ms - back_ms; c->ev_seq = (c->a_seq >= 2u * TM_WIN) ? c->a_seq - 2u * TM_WIN : 0u;
    c->ev_idx = (uint16_t)(c->a_idx - TM_WIN); c->ev_len = TM_WIN;
    tm_event_t e = tm_ev_of(c, ch, TM_EV_FSTEP, (float)(-(double)c->a_peak / dt));
    tm_add_event(s, &e);
    c->fhold = 2u * TM_WIN;
}

/**
 * Jeden zaznam z kruhu segmentu (v poradi, jak prisly).
 * @param gap     pred zaznamem je ztrata souvislosti (SEG_LOG_F_GAP)
 * @param t_ms    cas prijeti (ms od startu)
 * @param seq     absolutni poradi zaznamu v kruhu
 * @param unit_s  jednotka casu FPGA [s]
 */
static inline void tm_push(tm_state_t *s, const fpga_v3_rec_t *r, int gap, uint32_t t_ms, uint32_t seq, double unit_s)
{
    const uint8_t ch = (uint8_t)(r->ch & 1u);
    tm_ch_t *c = &s->ch[ch];
    tm_bin_advance(s, t_ms);

    const uint8_t plog2 = FPGA_V3_REC_PLOG2(r);
    if (plog2 == TM_P_OFF) {                             /* kanal se nemeri (rezim jednoho kanalu): beh zapomenout */
        c->have = 0u; c->dropped = 0u; c->f_ref = 0.0; c->ref_n = 0u; c->prev_fin = 0.0; c->plog2 = plog2;
        c->y_off = 0.0f;
        tm_win_reset(c);
        return;
    }
    if (c->have && plog2 != c->plog2 && !c->dropped) {   /* jina predelicka: novy beh, zadny vypadek */
        if (c->open) tm_close_phase(s, c, ch);
        if (c->f_ref > 0.0) {
            c->prev_fin = c->f_ref * (double)(1u << c->plog2); c->prev_tau = 0.0f;
            c->ev_ms = t_ms; c->ev_seq = seq; c->ev_idx = r->seg_idx; c->ev_len = 1u;
        }
        c->have = 0u; c->f_ref = 0.0; c->ref_n = 0u; c->plog2 = plog2;
        tm_win_reset(c);
    }
    if (r->n < 2u || (r->flags & FPGA_V3_R_INVALID)) {
        if (!c->dropped && (c->have || c->f_ref > 0.0)) {
            if (c->open) tm_close_phase(s, c, ch);
            c->dropped = 1u; c->drop_ms = t_ms; c->drop_seq = seq; c->drop_idx = r->seg_idx;
            s->n_lost[ch]++;
        }
        c->have = 0u;
        return;
    }

    const double xc = (double)r->sx / r->n;
    const double tc = (double)r->st / r->n;
    const int follow = c->have && !gap && r->seg_idx == (uint16_t)(c->idx + 1u) && plog2 == c->plog2;

    if (!follow) {
        if (c->have && !c->dropped && (gap || r->seg_idx != (uint16_t)(c->idx + 1u))) {
            if (c->open) tm_close_phase(s, c, ch);
            c->dropped = 1u; c->drop_ms = t_ms; c->drop_seq = seq; c->drop_idx = (uint16_t)(c->idx + 1u);
            s->n_lost[ch]++;
        }
        if (plog2 != c->plog2 && c->f_ref > 0.0) {     /* jina predelicka i po vypadku: reference patri stare */
            c->prev_fin = c->f_ref * (double)(1u << c->plog2); c->prev_tau = 0.0f; c->skip = 0u;
            c->ev_ms = t_ms; c->ev_seq = seq; c->ev_idx = r->seg_idx; c->ev_len = 1u;
            c->f_ref = 0.0; c->ref_n = 0u;
        }
        if (c->dropped) {
            tm_event_t e;
            memset(&e, 0, sizeof e);
            const uint16_t miss = (uint16_t)(r->seg_idx - c->drop_idx);
            const double seg_s = (c->last_dt > 0.0) ? c->last_dt : 0.025;
            double dur = (double)miss * seg_s;
            const double wall = (double)(t_ms - c->drop_ms) * 1e-3;
            if (wall > 1600.0) dur = wall;                     /* cislo segmentu pretece po ~1638 s */
            e.t_ms = c->drop_ms; e.seq = c->drop_seq; e.seg_idx = c->drop_idx;
            e.len = miss ? miss : 1u; e.ch = ch; e.kind = TM_EV_DROP;
            e.size = (float)(dur > 0.0 ? dur : seg_s);
            if (!(plog2 != c->plog2 && miss <= 10u)) tm_add_event(s, &e);   /* mezera pri prepnuti predelicky */
            c->dropped = 0u;
        }
        tm_win_reset(c);
        c->have = 1u; c->idx = r->seg_idx; c->x0 = r->x0; c->t0 = r->t0; c->xc = xc; c->tc = tc; c->plog2 = plog2;
        return;
    }

    const double dx = (double)((r->x0 - c->x0) & 0xFFFFFFFFFFull) + xc - c->xc;
    const double dt = ((double)((r->t0 - c->t0) & 0xFFFFFFFFFFFFull) + tc - c->tc) * unit_s;
    c->idx = r->seg_idx; c->x0 = r->x0; c->t0 = r->t0; c->xc = xc; c->tc = tc;
    if (!(dt > 0.0) || !(dx > 0.0)) return;
    c->last_dt = dt;
    const double f = dx / dt;

    if (c->f_ref > 0.0 && fabs(f / c->f_ref - 1.0) > TM_NEW_SIGNAL_Y) {
        if (c->open) tm_close_phase(s, c, ch);
        c->ev_ms = t_ms; c->ev_seq = seq; c->ev_idx = r->seg_idx; c->ev_len = 1u;
        c->prev_fin = c->f_ref * (double)(1u << c->plog2);      /* vyhodnoti se z nove reference (prvni dvojice */
        c->prev_tau = (float)(dt - dx / c->f_ref);              /* muze byt jen kratky vypadek zdroje) */
        c->skip = 0u;
        c->f_ref = 0.0; c->ref_n = 0u;
        tm_win_reset(c);
    }

    if (c->f_ref <= 0.0) {                                   /* sber reference behu: median prvnich TM_WIN mereni */
        const double f_old = c->prev_fin / (double)(1u << c->plog2);
        if (c->prev_fin > 0.0 && c->skip < 8u && fabs(f / f_old - 1.0) > 1e-3) {
            c->skip++;                                       /* dvojice s krátkym vypadkem zdroje: nesbirat, cas secist */
            if (seq != c->ev_seq && c->prev_tau != 0.0f) c->prev_tau += (float)(dt - dx / f_old);
            return;
        }
        /* baze pro male rozdily: stara reference (presnost float), jinak prvni mereni noveho behu */
        if (c->ref_n == 0u) c->f_first = (c->prev_fin > 0.0 && fabs(f / f_old - 1.0) <= 1e-3) ? f_old : f;
        c->win[c->ref_n] = (float)(f / c->f_first - 1.0);
        if (++c->ref_n >= TM_WIN) {
            float v[TM_WIN];
            memcpy(v, c->win, sizeof v);
            c->f_ref = c->f_first * (1.0 + (double)tm_median(v, TM_WIN));
            tm_win_reset(c);
            if (c->prev_fin > 0.0) {             /* po skoku nebo zmene predelicky: jiny kmitocet nez predtim? */
                const double rel = c->f_ref * (double)(1u << c->plog2) / c->prev_fin - 1.0;
                c->prev_fin = 0.0;
                if (fabs(rel) > 3e-9) {
                    tm_event_t e = tm_ev_of(c, ch, TM_EV_FSTEP, (float)rel);
                    tm_add_event(s, &e);
                } else if (c->prev_tau != 0.0f) {                  /* kmitocet tentyz: jen kratka porucha */
                    tm_event_t e = tm_ev_of(c, ch, TM_EV_GLITCH, c->prev_tau);
                    tm_add_event(s, &e);
                }
                c->prev_tau = 0.0f;
                c->y_off = (fabs(rel) < 1e-3) ? c->y_off + (float)rel : 0.0f;    /* uplne jiny signal: od nuly */
            }
            c->ref_n = 0u;
        }
        return;
    }

    const float tau = (float)(dt - dx / c->f_ref);
    const uint32_t nloc = tm_local(c);
    const float res = (nloc != 0u) ? tau - c->med : tau;
    float thr = TM_K_SIGMA * c->sigma;
    if (thr < TM_STEP_MIN_S) thr = TM_STEP_MIN_S;
    const int flag = nloc >= TM_WIN_MIN && fabsf(res) > thr;

    if (!c->open && flag) {
        c->open = 1u; c->quiet = 0u;
        c->net = c->prev_r + res;                            /* zacatek skoku mohl byt pod prahem uz v minule dvojici */
        c->peak = fabsf(res);
        c->ev_ms = t_ms; c->ev_seq = seq; c->ev_idx = r->seg_idx; c->ev_len = 1u;
    } else if (c->open) {
        c->net += res; c->ev_len++;
        if (flag) { c->quiet = 0u; if (fabsf(res) > c->peak) c->peak = fabsf(res); }
        else c->quiet++;
        if (c->quiet >= 2u) {
            tm_close_phase(s, c, ch);
        } else if (c->ev_len >= TM_OPEN_MAX && c->quiet == 0u) {   /* trvala odchylka = skok kmitoctu */
            tm_event_t e = tm_ev_of(c, ch, TM_EV_FSTEP, (float)(-(double)res / dt));
            tm_add_event(s, &e);
            tm_win_reset(c);
            c->fhold = 2u * TM_WIN;
            return;
        }
    }
    c->prev_r = flag ? 0.0f : res;

    c->win[c->wp] = flag ? NAN : tau;
    c->wp = (uint16_t)((c->wp + 1u) % (2u * TM_WIN));
    if (c->wn < 2u * TM_WIN) c->wn++;

    if (c->fhold) c->fhold--;
    if (!c->open && c->wn >= 2u * TM_WIN) tm_fstep(s, c, ch, t_ms, seq, r->seg_idx, dt);

    const float y = (float)(-(double)tau / dt) + c->y_off;
    s->acc_y[ch] += y; s->acc_n[ch]++;
    if (fabsf(res) > s->acc_r[ch]) s->acc_r[ch] = fabsf(res);
}

/* Udalost `back` od nejnovejsi (0). @return 0 = neni */
static inline int tm_event_get(const tm_state_t *s, uint32_t back, tm_event_t *out)
{
    const uint32_t have = (s->ev_total < TM_EVENTS) ? s->ev_total : TM_EVENTS;
    if (back >= have) return 0;
    *out = s->ev[(s->ev_total - 1u - back) % TM_EVENTS];
    return 1;
}

/* Uzavreny bod prehledu `back` bodu pred rozpracovanym (1 = posledni uzavreny). @return 0 = mimo zaznam */
static inline int tm_bin_get(const tm_state_t *s, uint32_t back, tm_bin_t *out)
{
    if (!s->started || back == 0u || back >= TM_BINS || (uint32_t)(s->bin_id - s->bin_first) < back) return 0;
    *out = s->bin[(s->bin_id - back) % TM_BINS];
    return 1;
}

/* ---- text ---- */

/* Cislo s `dec` desetinami (desetinna carka) a znamenkem, bez %f. */
static inline void tm_fmt_dec(char *b, size_t n, double v, int dec)
{
    long sc = 1;
    for (int i = 0; i < dec; i++) sc *= 10;
    const double a = (v < 0.0) ? -v : v;
    const long q = (long)(a * (double)sc + 0.5);
    const char *sg = (v < 0.0 && q) ? "-" : "+";
    if (dec == 0) snprintf(b, n, "%s%ld", sg, q);
    else          snprintf(b, n, "%s%ld,%0*ld", sg, q / sc, dec, q % sc);
}

/* Velikost udalosti s jednotkou: cas (ps/ns/us), pomerna zmena (ppt/ppb/ppm; ppm az od 1 ppm) nebo delka. */
static inline void tm_fmt_size(const tm_event_t *e, char *b, size_t n)
{
    const double v = (double)e->size, a = (v < 0.0) ? -v : v;
    char num[24];
    if (e->kind == TM_EV_DROP) {
        if (a < 10.0)       { tm_fmt_dec(num, sizeof num, a, 2); snprintf(b, n, "%s s", num + 1); }
        else if (a < 600.0) { snprintf(b, n, "%lu s", (unsigned long)(a + 0.5)); }
        else                { snprintf(b, n, "%lu min", (unsigned long)(a / 60.0 + 0.5)); }
    } else if (e->kind == TM_EV_FSTEP && a > 1e-3) {
        snprintf(b, n, "novy signal");
    } else if (e->kind == TM_EV_FSTEP) {
        if (a >= 1e-6)      { tm_fmt_dec(num, sizeof num, v * 1e6, (a >= 1e-4) ? 0 : 1); snprintf(b, n, "%s ppm", num); }
        else if (a >= 1e-9) { tm_fmt_dec(num, sizeof num, v * 1e9, 1);  snprintf(b, n, "%s ppb", num); }
        else                { tm_fmt_dec(num, sizeof num, v * 1e12, 1); snprintf(b, n, "%s ppt", num); }
    } else {
        if (a < 1e-9)       { tm_fmt_dec(num, sizeof num, v * 1e12, 0); snprintf(b, n, "%s ps", num); }
        else if (a < 1e-6)  { tm_fmt_dec(num, sizeof num, v * 1e9, 2);  snprintf(b, n, "%s ns", num); }
        else                { tm_fmt_dec(num, sizeof num, v * 1e6, 2);  snprintf(b, n, "%s us", num); }
        if (e->kind == TM_EV_CYCLE) {
            const size_t k = strlen(b);
            if (k < n) snprintf(b + k, n - k, " (%+ld per.)", (long)e->extra);
        }
    }
}

/* Stari udalosti "m:ss" nebo "h:mm:ss". */
static inline void tm_fmt_age(uint32_t age_s, char *b, size_t n)
{
    if (age_s >= 3600u) snprintf(b, n, "%lu:%02lu:%02lu", (unsigned long)(age_s / 3600u),
                                 (unsigned long)((age_s / 60u) % 60u), (unsigned long)(age_s % 60u));
    else snprintf(b, n, "%lu:%02lu", (unsigned long)(age_s / 60u), (unsigned long)(age_s % 60u));
}

/* ---- lupa: prubeh faze jednoho kanalu z kruhu ---- */

typedef int (*tm_get_t)(uint32_t seq, fpga_v3_rec_t *r, uint8_t *stm);      /* seq = absolutni poradi v kruhu */

/* Jeden pruchod dvojicemi kanalu `ch` v zaznamech seq0..seq1; pro kazdou platnou dvojici vola cb (pos = cislo segmentu
 * od prvniho zaznamu kanalu; to ma cislo segmentu *origin). Mezera, predelicka nebo zaznam bez hran dvojici prerusi. */
static inline void tm_pairs(tm_get_t get, uint32_t seq0, uint32_t seq1, uint8_t ch, double unit_s,
                            void (*cb)(void *ctx, uint32_t pos, double dt, double dx), void *ctx, uint16_t *origin)
{
    fpga_v3_rec_t p, r;
    uint8_t stm = 0u, have = 0u, first = 1u;
    uint16_t seg0 = 0u;
    for (uint32_t q = seq0; (int32_t)(seq1 - q) >= 0; q++) {
        if (!get(q, &r, &stm)) { have = 0u; continue; }
        if ((r.ch & 1u) != ch) continue;
        if (first) { seg0 = r.seg_idx; first = 0u; }
        const uint32_t pos = (uint16_t)(r.seg_idx - seg0);
        if (r.n < 2u || (r.flags & FPGA_V3_R_INVALID)) { have = 0u; continue; }
        if (have) {
            if (!(stm & 1u) && r.seg_idx == (uint16_t)(p.seg_idx + 1u) && FPGA_V3_REC_PLOG2(&r) == FPGA_V3_REC_PLOG2(&p)) {
                const double dx = (double)((r.x0 - p.x0) & 0xFFFFFFFFFFull) + (double)r.sx / r.n - (double)p.sx / p.n;
                const double dt = ((double)((r.t0 - p.t0) & 0xFFFFFFFFFFFFull) + (double)r.st / r.n - (double)p.st / p.n)
                                  * unit_s;
                if (dt > 0.0 && dx > 0.0) cb(ctx, pos, dt, dx);
            }
        }
        p = r; have = 1u;
    }
    if (origin) *origin = seg0;
}

typedef struct {
    double   f0, sum;               /* zakladni kmitocet: prumer z dvojic do pozice `ref_pos` */
    uint32_t n, ref_pos;
    double   x;                     /* bezici faze [s] */
    float   *out;
    uint32_t max, used;
} tm_det_t;

static inline void tm_det_ref(void *ctx, uint32_t pos, double dt, double dx)
{
    tm_det_t *d = (tm_det_t *)ctx;
    if (pos > d->ref_pos) return;
    const double f = dx / dt;
    if (d->n == 0u) d->f0 = f;
    if (fabs(f / d->f0 - 1.0) > 1e-7) return;                /* skok uvnitr zakladu nezapocitat */
    d->sum += f - d->f0; d->n++;
}

static inline void tm_det_run(void *ctx, uint32_t pos, double dt, double dx)
{
    tm_det_t *d = (tm_det_t *)ctx;
    if (pos >= d->max) return;
    d->x += dt - dx / d->f0;
    d->out[pos] = (float)d->x;
    if (pos + 1u > d->used) d->used = pos + 1u;
}

/**
 * Faze x [s] kanalu `ch` po segmentech (x[i] = po i-tem segmentu od prvniho; NaN = bez dat), vztazena ke kmitoctu
 * z prvni tretiny useku: pred udalosti je prubeh vodorovny, skok faze = schod, skok kmitoctu = zlom.
 * @param span    predpokladana delka useku [segmenty] (z ni se bere prvni tretina jako zaklad)
 * @param origin  cislo segmentu pozice 0 (NULL = nezajima)
 * @return pocet vyplnenych pozic (0 = neni z ceho)
 */
static inline uint32_t tm_detail(tm_get_t get, uint32_t seq0, uint32_t seq1, uint8_t ch, double unit_s,
                                 uint32_t span, float *x, uint32_t max, uint16_t *origin)
{
    tm_det_t d;
    memset(&d, 0, sizeof d);
    d.out = x; d.max = max; d.ref_pos = span / 3u + 1u;
    for (uint32_t i = 0; i < max; i++) x[i] = NAN;
    tm_pairs(get, seq0, seq1, ch, unit_s, tm_det_ref, &d, origin);
    if (d.n == 0u) return 0u;
    d.f0 += d.sum / d.n;
    tm_pairs(get, seq0, seq1, ch, unit_s, tm_det_run, &d, origin);
    return d.used;
}

#endif /* TMACH_H */
