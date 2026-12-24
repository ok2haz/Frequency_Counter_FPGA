/**
 * @file gnss_guard.h
 * @brief Strazce GPS (STATUS #464): rozpozna ruseni a podvrzeny signal z toho, co pristroj uz meri.
 *
 * Znaky: (1) 1PPS utika proti OCXO, (2) skok 1PPS, (3) poloha jinde, nez stoji antena, (4) pokles C/N0 vsech
 * druzic, (5) vsechny druzice silne a stejne silne (jeden vysilac), (6) indikator ruseni modulu (UBX-MON-HW).
 * Uroven: OK -> PODEZRENI (jeden slabsi znak) -> NEDUVERA (utikajici 1PPS, poloha dal nez 300 m s dalsim znakem,
 * nebo tri znaky naraz). Pri NEDUVERE smycka GPSDO nedisciplinuje (HOLD). Znak zanika po 60 s v klidu.
 *
 * ⚠️ Mez: velmi pomale podvrzeni (mensi nez 3 ns/s, tj. 3e-9) a podvrzeni uz pred startem tahle logika nepozna.
 *    Prahy jsou navrh z parametru OCXO a sumu 1PPS, ⬜ neoverene skutecnym rusenim.
 * Ciste C bez HAL/RTOS (host test `tests/host/t_gnss_guard.c`). Vola jediny task (defaultTask).
 */
#ifndef GNSS_GUARD_H
#define GNSS_GUARD_H

#include <math.h>
#include <stdint.h>
#include <string.h>

enum { GG_OK = 0, GG_SUSPECT = 1, GG_UNTRUSTED = 2 };

/* indexy znaku; masky = 1 << index */
enum { GG_I_DRIFT = 0, GG_I_JUMP, GG_I_POS, GG_I_POSFAR, GG_I_CN0DROP, GG_I_CN0FLAT, GG_I_JAM, GG_I_N };

#define GG_DRIFT_WIN_S     60u     /* okno pro utikani 1PPS */
#define GG_DRIFT_NS_PER_S  3.0     /* prumerna chyba periody nad tim = 1PPS utika (OCXO v LOCK ~0,01 ns/s) */
#define GG_JUMP_NS         300.0   /* jeden interval mimo o vic = skok */
#define GG_POS_M           50.0    /* a soucasne > 5x rozptyl zamereni */
#define GG_POSFAR_M        300.0
#define GG_CN0_DROP_DB     8.0
#define GG_CN0_FLAT_STD    1.5
#define GG_CN0_FLAT_MEAN   44.0
#define GG_CN0_FLAT_SATS   6u
#define GG_JAM_IND         100u
#define GG_CLEAR_S         60u     /* znak zanika po teto dobe bez splneni podminky */
#define GG_SELFREF_S       600u    /* bez zamereni: referencni poloha = prumer prvnich N fixu */
#define GG_MAX_SATS        32u

typedef struct {
    uint8_t  fix3d;
    uint8_t  ncn0;
    uint8_t  cn0[GG_MAX_SATS];     /* C/N0 sledovanych druzic [dB-Hz], > 0 */
    int32_t  lat_e7, lon_e7;
    uint8_t  ref_ok;               /* 1 = poloha ze zamereni (survey) */
    double   ref_lat, ref_lon;
    float    ref_spread_m;
    uint8_t  jam_valid, jam_ind, jam_state;   /* UBX-MON-HW: jamInd 0..255, flags.jammingState */
    uint8_t  armed;                /* 1 = smycka byla zamcena (hlida se utikani 1PPS) */
} gg_in_t;

typedef struct {
    float    e[GG_DRIFT_WIN_S];    /* chyba periody po sekundach [ns] */
    uint32_t ew, en;               /* zapis / pocet platnych */
    double   esum;
    uint32_t run[GG_I_N];          /* sekundy za sebou se splnenou podminkou */
    uint32_t hold[GG_I_N];         /* zbyvajici sekundy platnosti znaku */
    uint8_t  level, mask;
    uint32_t n_suspect, n_untrusted;   /* kolikrat se do urovne vstoupilo */
    double   base_cn0;             /* obvykle C/N0 (4 nejsilnejsi), 0 = zatim nezname */
    double   base_acc; uint32_t base_n;
    double   self_lat, self_lon; uint32_t self_n;
    float    dist_m, cn0_top, cn0_std;   /* pro vypis */
    double   drift_ns_s;
    uint8_t  jump_pending;
    uint8_t  jam_ind;
} gg_t;

static inline void gg_reset(gg_t *g) { memset(g, 0, sizeof *g); }

/** Zahodit referencni polohu a obvykle C/N0 (po premisteni antény). */
static inline void gg_relearn(gg_t *g)
{
    g->self_n = 0u; g->base_cn0 = 0.0; g->base_acc = 0.0; g->base_n = 0u;
    for (int i = 0; i < GG_I_N; i++) { g->run[i] = 0u; g->hold[i] = 0u; }
}

/** 1PPS neslo pouzit (bez fixu, dira): okno pro utikani se zahodi. */
static inline void gg_pps_break(gg_t *g) { g->ew = 0u; g->en = 0u; g->esum = 0.0; g->drift_ns_s = 0.0; }

/** Jeden interval mezi hranami 1PPS: chyba e_ns za ns sekund (z hrubych taktu FPGA, bez sawtooth). */
static inline void gg_pps(gg_t *g, double e_ns, uint32_t ns)
{
    if (ns == 0u || ns > 40u) { gg_pps_break(g); return; }
    if (fabs(e_ns) > GG_JUMP_NS * (double)ns) { g->jump_pending = 1u; gg_pps_break(g); return; }
    for (uint32_t i = 0; i < ns && i < GG_DRIFT_WIN_S; i++) {
        const float v = (float)(e_ns / (double)ns);
        if (g->en == GG_DRIFT_WIN_S) g->esum -= (double)g->e[g->ew]; else g->en++;
        g->e[g->ew] = v; g->esum += (double)v;
        g->ew = (g->ew + 1u) % GG_DRIFT_WIN_S;
    }
}

static inline void gg_ind(gg_t *g, int i, int cond, uint32_t need_s)
{
    if (cond) {
        if (g->run[i] < 0xFFFFu) g->run[i]++;
        if (g->run[i] >= need_s) g->hold[i] = GG_CLEAR_S;
    } else {
        g->run[i] = 0u;
        if (g->hold[i]) g->hold[i]--;
    }
}

static inline double gg_dist_m(double lat1, double lon1, double lat2, double lon2)
{
    const double k = 3.14159265358979323846 / 180.0;
    const double dy = (lat2 - lat1) * k, dx = (lon2 - lon1) * k * cos((lat1 + lat2) * 0.5 * k);
    return 6371000.0 * sqrt(dx * dx + dy * dy);
}

/** Jednou za sekundu. @return uroven GG_*. */
static inline int gg_second(gg_t *g, const gg_in_t *in)
{
    /* C/N0: prumer 4 nejsilnejsich a rozptyl vsech */
    float top[4] = {0, 0, 0, 0};
    double s1 = 0.0, s2 = 0.0;
    const unsigned n = in->ncn0 > GG_MAX_SATS ? GG_MAX_SATS : in->ncn0;
    for (unsigned i = 0; i < n; i++) {
        float v = (float)in->cn0[i];
        s1 += v; s2 += (double)v * v;
        for (int j = 0; j < 4; j++) if (v > top[j]) { const float t = top[j]; top[j] = v; v = t; }
    }
    const int ntop = n >= 4u ? 4 : (int)n;
    double mt = 0.0;
    for (int j = 0; j < ntop; j++) mt += top[j];
    mt = ntop ? mt / ntop : 0.0;
    const double mean = n ? s1 / n : 0.0;
    double var = n ? s2 / n - mean * mean : 0.0;
    if (var < 0.0) var = 0.0;
    g->cn0_top = (float)mt; g->cn0_std = (float)sqrt(var);

    /* poloha */
    double rlat = in->ref_lat, rlon = in->ref_lon;
    int have_ref = in->ref_ok;
    float spread = in->ref_spread_m;
    const double lat = in->lat_e7 * 1e-7, lon = in->lon_e7 * 1e-7;
    if (!have_ref) {
        if (in->fix3d && g->self_n < GG_SELFREF_S) {
            g->self_n++;
            g->self_lat += (lat - g->self_lat) / (double)g->self_n;
            g->self_lon += (lon - g->self_lon) / (double)g->self_n;
        }
        if (g->self_n >= GG_SELFREF_S) { have_ref = 1; rlat = g->self_lat; rlon = g->self_lon; spread = 0.0f; }
    }
    g->dist_m = (have_ref && in->fix3d) ? (float)gg_dist_m(rlat, rlon, lat, lon) : 0.0f;

    g->drift_ns_s = (g->en >= GG_DRIFT_WIN_S) ? g->esum / (double)g->en : 0.0;
    g->jam_ind = in->jam_valid ? in->jam_ind : 0u;

    double pos_lim = 5.0 * (double)spread;
    if (pos_lim < GG_POS_M) pos_lim = GG_POS_M;
    gg_ind(g, GG_I_DRIFT, in->armed && fabs(g->drift_ns_s) > GG_DRIFT_NS_PER_S, 1u);
    gg_ind(g, GG_I_JUMP, g->jump_pending, 1u);
    g->jump_pending = 0u;
    gg_ind(g, GG_I_POS, have_ref && g->dist_m > pos_lim, 10u);
    gg_ind(g, GG_I_POSFAR, have_ref && g->dist_m > GG_POSFAR_M, 5u);
    gg_ind(g, GG_I_CN0DROP, g->base_cn0 > 0.0 && n > 0u && mt < g->base_cn0 - GG_CN0_DROP_DB, 10u);
    gg_ind(g, GG_I_CN0FLAT, n >= GG_CN0_FLAT_SATS && g->cn0_std < GG_CN0_FLAT_STD && mean > GG_CN0_FLAT_MEAN, 30u);
    gg_ind(g, GG_I_JAM, in->jam_valid && (in->jam_ind >= GG_JAM_IND || in->jam_state == 3u), 5u);

    uint8_t mask = 0u;
    int cnt = 0;
    for (int i = 0; i < GG_I_N; i++) if (g->hold[i]) { mask |= (uint8_t)(1u << i); cnt++; }

    int level = GG_OK;
    if (cnt) level = GG_SUSPECT;
    if ((mask & (1u << GG_I_DRIFT)) || ((mask & (1u << GG_I_POSFAR)) && (mask & (uint8_t)~((1u << GG_I_POSFAR) | (1u << GG_I_POS)))) || cnt >= 3) {
        level = GG_UNTRUSTED;
        if ((mask & (1u << GG_I_POSFAR)) && (mask & (1u << GG_I_POS)) && cnt < 3 && !(mask & (1u << GG_I_DRIFT))) level = GG_SUSPECT;
    }
    if (level == GG_SUSPECT && g->level == GG_OK) g->n_suspect++;
    if (level == GG_UNTRUSTED && g->level != GG_UNTRUSTED) g->n_untrusted++;
    g->level = (uint8_t)level; g->mask = mask;

    /* obvykle C/N0 se uci jen v klidu */
    if (level == GG_OK && in->fix3d && n >= 4u) {
        if (g->base_cn0 == 0.0) {
            g->base_acc += mt;
            if (++g->base_n >= 60u) g->base_cn0 = g->base_acc / (double)g->base_n;
        } else {
            g->base_cn0 += (mt - g->base_cn0) / 3600.0;
        }
    }
    return level;
}

/** Kratky popis masky znaku, napr. "1PPS utika, poloha". */
static inline void gg_reason(uint8_t mask, char *b, size_t n)
{
    static const char *const NM[GG_I_N] = {"1PPS utika", "skok 1PPS", "poloha", "poloha daleko", "pokles C/N0", "stejne C/N0", "ruseni"};
    size_t p = 0;
    if (n == 0u) return;
    b[0] = '\0';
    for (int i = 0; i < GG_I_N; i++) {
        if (!(mask & (1u << i))) continue;
        const char *s = NM[i];
        if (p && p + 2u < n) { b[p++] = ','; b[p++] = ' '; }
        while (*s && p + 1u < n) b[p++] = *s++;
        b[p] = '\0';
    }
}

#endif /* GNSS_GUARD_H */
