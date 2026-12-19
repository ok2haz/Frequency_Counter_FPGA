/**
 * @file    calib.c
 * @brief   Viz calib.h.
 */
#include "calib.h"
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
