/**
 * @file    calib.c
 * @brief   Viz calib.h.
 */
#include "calib.h"
#include "denik.h"
#include "kronika.h"         /* g_kron_cal */
#include "datalog.h"         /* datalog_now_unix */
#include "syscfg.h"
#include "gps.h"             /* g_gps_cable_* */
#include "stm32h7xx_hal.h"   /* HAL_GetTick */
#include "fpga_freq.h"
#include "gpsdo.h"
#include "ad5693.h"
#include "version.h"
#include <string.h>          /* memset blobu pred nactenim */
#include "w25q.h"
#include "w25q_store.h"
#include "w25q_map.h"
#include "freertos_shared.h"   /* qspiMutexHandle — W25Q sdili vic tasku */
#include "cmsis_os2.h"         /* osMutexAcquire/Release */
#include "errlog.h"   /* udalost: ulozena kalibrace */
#include "meas_present.h"   /* mp_ad8307_slope_ok — kontrola rozsahu pri nacteni (F-0165) */

/* Timeouty QSPI mutexu: boot (calib_load) i ULOZIT (calib_save) bezi v UiTask
 * na explicitni akci uzivatele, takze si muzou pockat i na bezici erase (~400 ms). */
#define CALIB_LOCK_MS 1000u

/* Vychozi (datasheet) hodnoty - stejne cisla jako drivejsi #define konstanty
 * v app_gpsdo.c / freertos_task_sensors.c, ted jen jednou zde. */
#define CALIB_DEFAULT_AD8307_SLOPE      25.0f
#define CALIB_DEFAULT_AD8307_INTERCEPT  (-84.0f)
/* 🔴 2026-10-02: PRESKALOVANO na skutecne delice z netlistu FPGA_Module_2_1
 * (overeno kicad-cli exportem, ne jen komentarem v kodu - viz
 * freertos_task_sensors.c pro plnou tabulku vsech 4 kanalu). Jmena poli
 * `gain_12v`/`gain_5v` jsou HISTORICKA (puvodni navrh desky) a NEODPOVIDAJI
 * uz tomu, co kanal fyzicky meri - AIN2 je dnes +3V3 (ne 12V), AIN3 je +5V
 * pres JINY delic nez puvodni komentar predpokladal. Prejmenovani poli je
 * samostatny (vetsi) zasah, odlozeno - viz AUDIT_STATUS.md.
 *   AIN2 (+3V3): R55=10k / R56=10k -> gain = (10+10)/10 = 2,0 (BYLO 4,768
 *     pro neexistujici "12V" delic 100k/4,99k, ktery je ve skutecnosti na AIN1)
 *   AIN3 (+5V):  R57=10k / R58=22k -> gain = (10+22)/22 = 32/22 ~= 1,4545
 *     (BYLO 1,971 pro delic 15k/10k, ktery na desce neni) */
#define CALIB_DEFAULT_GAIN_12V          (20.0f / 10.0f)         /* AIN2=+3V3, R55=10k/R56=10k: 2,0 */
#define CALIB_DEFAULT_GAIN_5V           (20.0f / 10.0f)         /* AIN3=+5V,  R57=10k/R58=10k (R58 vymenen z 22k 2026-10-11): 2,0 */
#define CALIB_LEGACY_GAIN_5V            (32.0f / 22.0f)         /* puvodni delic 10k/22k: ulozena hodnota ~1,4545 uz nesedi k desce */

#define CALIB_DEFAULT_GAIN_VC           (25.0f / 10.0f)         /* AIN0=OCXO Vc, R51=15k/R52=10k: 2,5 */
#define CALIB_DEFAULT_GAIN_VBUS         (105.1f / 5.1f)         /* AIN1=VBUS,    R53=100k/R54=5k1 (R54 4k99 nebyl osazen; 5k1 dosazen 2026-10-11): ~20,608 */

#include "board_rev.h"
#if HW_REV_STM >= 21
#define CALIB_DEFAULT_VBAT_CORR         0.0f                    /* mV: rev. 2.1 nema diodu D3, BT1 je primo na vyvodu VBAT; chybu ADC lze dorovnat v okne Kalibrace */
#else
#define CALIB_DEFAULT_VBAT_CORR         75.6f                   /* mV: PRESNE ubytek diody D3 (multimetr 2026-10-18, viz calib.h); chyba ADC se NEodecita */
#endif

volatile calib_t g_calib = {
    CALIB_DEFAULT_AD8307_SLOPE, CALIB_DEFAULT_AD8307_INTERCEPT,
    CALIB_DEFAULT_GAIN_12V, CALIB_DEFAULT_GAIN_5V,
    CALIB_DEFAULT_GAIN_VC, CALIB_DEFAULT_GAIN_VBUS,
    CALIB_DEFAULT_VBAT_CORR,
};

/* Ulozeny format (store payload) - VERZOVANY magicem, nezavisly na sizeof(calib_t)
 * (budouci pole se pridaji na konec, magic se zmeni pri nekompatibilni zmene
 * layoutu). Store sam uz overuje CRC16 payloadu -> magic tu jen potvrzuje, ze
 * blob patri kalibraci (region by teoreticky mohl driv drzet neco jineho). */
#define CALIB_BLOB_MAGIC    0x43414C33u   /* "CAL3" (od 2026-10-18: + vbat_corr_mv) */
#define CALIB_BLOB_MAGIC_V2 0x43414C32u   /* "CAL2": blob bez vbat_corr_mv (+ gain_vc, gain_vbus) -> korekce zustane vychozi */
#define CALIB_BLOB_MAGIC_V1 0x43414C31u   /* "CAL1": starsi blob bez gain_vc/gain_vbus -> ty zustanou vychozi */
typedef struct {
    uint32_t magic;
    float    ad8307_slope_mv_db;
    float    ad8307_intercept_dbm;
    float    gain_12v;
    float    gain_5v;
    float    gain_vc;
    float    gain_vbus;
    float    vbat_corr_mv;
} calib_blob_t;
#define CALIB_BLOB_V1_SIZE 20u            /* sizeof puvodniho blobu CAL1 (magic + 4 floaty) */
#define CALIB_BLOB_V2_SIZE 28u            /* sizeof blobu CAL2 (magic + 6 floatu) */

/* Ulozena hodnota delice musi byt konecna a v rozumnem rozsahu; jinak se nechava vychozi. */
static float calib_gain_or(float g, float lo, float hi, float def)
{
    return (g == g && g >= lo && g <= hi) ? g : def;
}

/* Viz stejný `_Static_assert` v `syscfg.c` (audit F-0097, lekce L-0026). Dnes 20 B
 * ze 4080 — rezerva je obrovská, ale kalibrační MATICE nové desky (koeficient na
 * každou kombinaci cesty, útlumu a amplitudy, viz CLAUDE.md) se do jednoho sektoru
 * vejít NEMUSÍ, a tohle je místo, kde se to pozná při překladu. */
_Static_assert(sizeof(calib_blob_t) <= W25Q_STORE_MAX_BLOB,
               "kalibracni blob se nevejde do jednoho sektoru W25Q (W25Q_STORE_MAX_BLOB)");

static w25q_store_t s_store;
w25q_store_t *calib_store(void) { return &s_store; }

/* F-0098: bez tohohle nebylo jak poznat, ze CALIB store nenabehl — `g_calib` pak
 * zustane na datasheetovych vychozich a RF v dBm i vetve 12 V/5 V jsou
 * NEKALIBROVANE, aniz by to cokoli ohlasilo. */
int calib_store_ready(void) { return s_store.ready ? 1 : 0; }

void calib_load(void)
{
    /* Init + cteni pod jednim zamkem (w25q_init resetuje cip — mezi tim a ctenim
     * nesmi vlezt jiny kontext). */
    if (osMutexAcquire(qspiMutexHandle, CALIB_LOCK_MS) != osOK) return;
    calib_blob_t b;
    memset(&b, 0, sizeof b);
    uint32_t n = 0;
    if (w25q_init()) {   /* flash nedostupna -> g_calib zustava na vychozich */
        w25q_store_init(&s_store, W25Q_CALIB_BASE, W25Q_CALIB_SECTORS);
        n = w25q_store_read(&s_store, &b, sizeof b);
    }
    osMutexRelease(qspiMutexHandle);

    const bool v3 = (n == sizeof(b)) && (b.magic == CALIB_BLOB_MAGIC);
    const bool v2 = (v3 || ((n == CALIB_BLOB_V2_SIZE) && (b.magic == CALIB_BLOB_MAGIC_V2)));   /* v2 = ma gain_vc/vbus (CAL2 i CAL3) */
    const bool v1 = (n == CALIB_BLOB_V1_SIZE) && (b.magic == CALIB_BLOB_MAGIC_V1);
    if (v2 || v1) {
        /* F-0165: magic + CRC uloziste potvrzuji jen to, ze blob patri kalibraci,
         * ne ze dava smysl. Strmost mimo rozsah (nebo NaN prusecik) by vsechny
         * prevody RF shodila na „nevim" — radeji datasheetovy par, ktery aspon
         * meri. Strmost a prusecik jsou dvojice, proto se odmitaji spolecne. */
        if (mp_ad8307_slope_ok(b.ad8307_slope_mv_db) &&
            b.ad8307_intercept_dbm == b.ad8307_intercept_dbm) {
            g_calib.ad8307_slope_mv_db   = b.ad8307_slope_mv_db;
            g_calib.ad8307_intercept_dbm = b.ad8307_intercept_dbm;
        }
        g_calib.gain_12v             = b.gain_12v;
        g_calib.gain_5v              = b.gain_5v;
        /* 2026-10-11: R58 vymenen 22k -> 10k. Ulozeny gain u puvodniho delice (1,40-1.50) by 5 V ukazoval o ~27 % nizsi,
         * proto se pouzije novy vychozi; kalibrace multimetrem pak jde znovu ulozit. */
        if (b.gain_5v > 1.40f && b.gain_5v < 1.50f) g_calib.gain_5v = CALIB_DEFAULT_GAIN_5V;
        if (v2) {
            g_calib.gain_vc   = calib_gain_or(b.gain_vc,   0.2f, 4.0f,  CALIB_DEFAULT_GAIN_VC);
            g_calib.gain_vbus = calib_gain_or(b.gain_vbus, 5.0f, 40.0f, CALIB_DEFAULT_GAIN_VBUS);
        }
        if (v3) g_calib.vbat_corr_mv = calib_gain_or(b.vbat_corr_mv, -200.0f, 400.0f, CALIB_DEFAULT_VBAT_CORR);
    }
    /* jinak: zadny/nevalidni zaznam (nova/vymazana flash) -> vychozi hodnoty */
}

bool calib_save(void)
{
    if (!s_store.ready) return false;   /* calib_load nevolan nebo flash nedostupna */
    calib_blob_t b = {
        CALIB_BLOB_MAGIC,
        g_calib.ad8307_slope_mv_db,
        g_calib.ad8307_intercept_dbm,
        g_calib.gain_12v,
        g_calib.gain_5v,
        g_calib.gain_vc,
        g_calib.gain_vbus,
        g_calib.vbat_corr_mv,
    };
    if (osMutexAcquire(qspiMutexHandle, CALIB_LOCK_MS) != osOK) return false;
    bool ok = w25q_store_write(&s_store, &b, sizeof b);
    osMutexRelease(qspiMutexHandle);

    /* Zmena kalibrace posune VSECHNY nasledujici prepocty (RF dBm, 12V/5V) —
     * bez zaznamu by skok v logu vypadal jako zmena mereneho signalu.
     * 🔴 AZ TEDY, a jen pri uspechu (audit F-0094). Do 2026-09-17 bylo tohle
     * volani PRVNIM prikazem funkce, tedy pred kontrolou `s_store.ready`, pred
     * zamkem i pred zapisem — na vsech trech chybovych cestach pak v TRVALE
     * historii zustala veta „ulozena kalibrace napeti" o zmene, ktera se
     * neprovedla. Analyza pozdejsiho skoku v datech by pak hledala pricinu na
     * nespravnem miste. Neuspesny zapis patri pod ERRLOG_K_STORAGE (tam uz
     * hlasi `datalog_tick`), ne pod „nastaveni se zmenilo". */
    if (ok) (void)errlog_put(ERRLOG_K_CFG, ERRLOG_CFG_CALIB, 0u, 0u, "kalib");
    return ok;
}

/* ── DENIK KALIBRACI (#505, viz denik.h) ─────────────────────────────────────────────────────────────────────────────────── */
static w25q_ring_t       s_dn;
static denik_watch_t     s_dnw[DN_N];
static volatile uint32_t s_dn_ver;

static volatile uint32_t s_dn_restored;
void     denik_note_restore(uint32_t parts) { s_dn_restored = parts; }
uint32_t denik_count(void)   { return s_dn.count; }
uint32_t denik_version(void) { return s_dn_ver; }
int      denik_ready(void)   { return s_dn.ready ? 1 : 0; }

uint32_t denik_read_raw(uint32_t idx, uint8_t *buf, uint32_t n)
{
    if (osMutexAcquire(qspiMutexHandle, 200u) != osOK) return 0u;
    const uint32_t got = w25q_ring_read(&s_dn, idx, buf, n);
    osMutexRelease(qspiMutexHandle);
    return got;
}
int denik_get(uint32_t back, denik_rec_t *r)
{
    uint8_t b[DENIK_REC];
    const uint32_t n = s_dn.count;
    if (back >= n || denik_read_raw(n - 1u - back, b, 1u) != 1u || !w25q_ring_ok(&s_dn, b)) return 0;
    denik_unpack(b, r);
    return 1;
}

void denik_init(void)
{
    if (osMutexAcquire(qspiMutexHandle, 500u) != osOK) return;
    const bool ok = w25q_ring_init(&s_dn, W25Q_DENIK_BASE, W25Q_DENIK_SECTORS, DENIK_REC);
    osMutexRelease(qspiMutexHandle);
    if (!ok) return;
    /* posledni znama hodnota ulozenych kalibraci; porovna se s tim, co pristroj nacetl */
    denik_rec_t r;
    for (uint32_t i = s_dn.count; i-- > 0u; )
        if (denik_get(i, &r) && r.kind >= 1u && r.kind <= DN_PERSIST_LAST) {
            s_dnw[r.kind].rec = r.new_v; s_dnw[r.kind].have_rec = (r.flags & DN_F_NEW) ? 1u : 0u;
        }
}

/* Hodnota, se kterou pristroj prave meri. @return 1 = plati. */
static int dn_value(uint8_t k, double *v, float *sd, uint32_t *n)
{
    static fpga_lin_info_t     li;                        /* mimo zasobnik; jen defaultTask */
    static fpga_tdccal_info_t  ti;
    *sd = NAN; *n = 0u;
    switch (k) {
    case DN_RF_SLOPE: *v = g_calib.ad8307_slope_mv_db;   return 1;
    case DN_RF_ICPT:  *v = g_calib.ad8307_intercept_dbm; return 1;
    case DN_G3V3:     *v = g_calib.gain_12v;             return 1;
    case DN_G5V:      *v = g_calib.gain_5v;              return 1;
    case DN_GVC:      *v = g_calib.gain_vc;              return 1;
    case DN_GVBUS:    *v = g_calib.gain_vbus;            return 1;
    case DN_VBAT:     *v = g_calib.vbat_corr_mv;         return 1;
    case DN_TS_ANT:   *v = g_ts_ant_ns;                  return 1;
    case DN_TS_A:     *v = g_ts_in_ns[0];                return 1;
    case DN_TS_B:     *v = g_ts_in_ns[1];                return 1;
    case DN_CAB_M:    *v = g_gps_cable_dm / 10.0;        return 1;
    case DN_CAB_VF:   *v = g_gps_cable_vf;               return 1;
    case DN_SKEW: { double s; const int ok = fpga_freq_pw_skew(v, &s, n); *sd = (float)s; return ok ? 1 : 0; }
    case DN_ZERO:     return fpga_freq_ti_offset(v) ? 1 : 0;
    case DN_PW_HI:  { double x; return fpga_freq_pw_corr_get(v, &x) ? 1 : 0; }
    case DN_PW_LO:  { double x; return fpga_freq_pw_corr_get(&x, v) ? 1 : 0; }
    case DN_LIN_A: case DN_LIN_B: {
        const uint32_t c = k - DN_LIN_A;
        if (c == 0u) fpga_freq_lin_info(&li);
        if (!li.ok[c]) return 0;
        int lo = li.tab[c][0], hi = lo;
        for (uint32_t i = 1; i < FPGA_V3_LIN_NB; i++) { if (li.tab[c][i] < lo) lo = li.tab[c][i]; if (li.tab[c][i] > hi) hi = li.tab[c][i]; }
        *v = (hi - lo) * 0.6103515625; *n = li.n[c];
        return 1; }
    case DN_TDC_A: case DN_TDC_B: {
        const uint32_t c = k - DN_TDC_A;
        if (c == 0u) fpga_freq_tdccal_info(&ti);
        *v = ti.pin_nz[c];
        return ti.src[c] == 1u; }
    default: return 0;
    }
}

static float dn_sens(sensor_id_t id) { return (g_sensors[id].valid && g_sensors[id].samples) ? g_sensors[id].last : NAN; }

static int dn_write(uint8_t kind, uint8_t flags, double o, double v, float sd, uint32_t n)
{
    static gpsdo_status_t gs;
    denik_rec_t r;
    memset(&r, 0, sizeof r);
    r.kind = kind; r.flags = flags; r.old_v = o; r.new_v = v; r.sd = sd; r.n = n;
    r.t_unix = datalog_now_unix(); r.uptime_s = g_uptime_s;
    r.t_ocxo = dn_sens(SENS_T49); r.t_board = dn_sens(SENS_T48); r.t_fpga = dn_sens(SENS_T4A);
    r.dac = g_dac.code_valid ? g_dac.code : 0u;
    gpsdo_get(&gs);
    if (gs.state == GPSDO_LOCK) r.flags |= DN_F_LOCK;
    static fpga_meas_t m;
    if (fpga_freq_get_frame(&m)) r.fpga_fw = m.fw_version;
    strncpy(r.fw, FW_VERSION_STR, 12);
    uint8_t b[DENIK_REC];
    denik_pack(&r, b);
    if (osMutexAcquire(qspiMutexHandle, 10u) != osOK) return 0;      /* zkusi se za sekundu */
    const bool ok = w25q_ring_append(&s_dn, b);
    osMutexRelease(qspiMutexHandle);
    if (ok) { s_dn_ver++; if (!(flags & DN_F_INIT)) g_kron_cal = 1u; }
    return ok ? 1 : 0;
}

void denik_tick(void)
{
    static uint32_t s_ms;
    const uint32_t now = HAL_GetTick();
    if ((uint32_t)(now - s_ms) < 1000u) return;
    s_ms = now;
    /* do nacteni nastaveni plati vychozi hodnoty: ty se za zmenu nesmi vydavat; stejne tak emulace FPGA */
    if (!s_dn.ready || g_uptime_s < 20u || !s_store.ready || !syscfg_store_ready() || fpga_sim_active()) return;
    if (s_dn_restored != 0u && dn_write(DN_RESTORE, DN_F_NEW, 0.0, (double)s_dn_restored, NAN, 0u)) s_dn_restored = 0u;
    static uint8_t s_started;
    static uint32_t s_t0;
    if (!s_started) { s_started = 1u; s_t0 = g_uptime_s; }
    for (uint8_t k = 1; k < DN_RESTORE; k++) {
        double v = 0.0; float sd; uint32_t n;
        const int have = dn_value(k, &v, &sd, &n);
        denik_watch_t *w = &s_dnw[k];
        if (!denik_step(w, have, v, g_uptime_s)) continue;
        uint8_t f = (uint8_t)((w->have_rec ? DN_F_OLD : 0u) | (have ? DN_F_NEW : 0u));
        if (k <= DN_PERSIST_LAST) {
            if (!w->have_rec) f |= DN_F_INIT;             /* prvni zaznam teto hodnoty */
            else if (g_uptime_s - s_t0 <= DENIK_SETTLE_S + 5u) f |= DN_F_START;
        }
        if (dn_write(k, f, w->rec, v, sd, n)) denik_commit(w);
        else return;
    }
}

int denik_csv_header(char *b, size_t n)
{
    return snprintf(b, n, "seq;unix_utc;velicina;puvodni;nova;jednotka;smerodatna_odchylka;vzorku;t_ocxo_C;t_deska_C;t_fpga_C;kod_dac;lock;"
                          "druh;firmware;fpga;uptime_s\r\n");
}
int denik_csv_row(char *b, size_t n, const denik_rec_t *r)
{
    const denik_item_t *it = denik_item(r->kind);
    char o[24] = "", w[24] = "", s[24] = "", t[3][12] = { "", "", "" };
    if (r->flags & DN_F_OLD) denik_num(o, sizeof o, r->old_v, it->dec);
    if (r->flags & DN_F_NEW) denik_num(w, sizeof w, r->new_v, it->dec);
    if (r->sd == r->sd && r->n) denik_num(s, sizeof s, r->sd, it->dec + 1);
    const float tt[3] = { r->t_ocxo, r->t_board, r->t_fpga };
    for (int i = 0; i < 3; i++) if (tt[i] == tt[i]) denik_num(t[i], sizeof t[i], tt[i], 2);
    return snprintf(b, n, "%lu;%lu;%s;%s;%s;%s;%s;%lu;%s;%s;%s;%u;%u;%s;%s;0x%04X;%lu\r\n", (unsigned long)r->seq, (unsigned long)r->t_unix,
                    it->name, o, w, it->unit, s, (unsigned long)r->n, t[0], t[1], t[2], (unsigned)r->dac, (r->flags & DN_F_LOCK) ? 1u : 0u,
                    (r->flags & DN_F_INIT) ? "vychozi" : (r->flags & DN_F_START) ? "po startu" : (r->flags & DN_F_NEW) ? "zmena" : "zruseno",
                    r->fw, r->fpga_fw, (unsigned long)r->uptime_s);
}

/* Obnova ze zalohy (UartTask): denik se prevezme jen do pristroje, ktery ma sam nanejvys vychozi stav (nova deska). */
bool denik_import_begin(void)
{
    denik_rec_t r;
    if (!s_dn.ready) return false;
    for (uint32_t i = 0; i < s_dn.count; i++) if (denik_get(i, &r) && !(r.flags & DN_F_INIT)) return false;
    if (osMutexAcquire(qspiMutexHandle, 1000u) != osOK) return false;
    const bool ok = w25q_ring_clear(&s_dn);
    osMutexRelease(qspiMutexHandle);
    return ok;
}
bool denik_import(uint8_t *b, uint32_t n)
{
    bool ok = true;
    if (osMutexAcquire(qspiMutexHandle, 1000u) != osOK) return false;
    for (uint32_t i = 0; i < n && ok; i++) if (w25q_ring_ok(&s_dn, b + i * DENIK_REC)) ok = w25q_ring_append(&s_dn, b + i * DENIK_REC);
    osMutexRelease(qspiMutexHandle);
    return ok;
}
