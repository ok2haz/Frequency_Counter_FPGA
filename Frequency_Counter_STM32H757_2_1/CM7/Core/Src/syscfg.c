/**
 * @file    syscfg.c
 * @brief   Viz syscfg.h.
 */
#include "syscfg.h"
#include "str_copy.h"
#include "w25q.h"
#include "w25q_store.h"
#include "w25q_map.h"
#include "freertos_shared.h"   /* g_brightness, g_theme_idx, g_tz_*, g_ui_cfg, qspiMutexHandle */
#include "datalog.h"   /* datalog_enabled/set_enabled — persist zap/vyp logovani;
                        * datalog_sd_det_force/forced — persist override PE3.
                        * (Do 2026-09-19 tu byl DVAKRAT a druhy radek nesl dva
                        *  komentare, z nichz jeden patril k prvnimu — audit F-0102.) */
#include "meas_math.h"         /* g_meas_cfg — persist Math/limity (#43/#44) */
#include "alarm.h"             /* g_mon_cfg — persist prahoveho monitoru */
#include "app_gpsdo.h"         /* app_gpsdo_meas_ui_* — persist okna MERENI (#67) */
#include "encoder.h"          /* encoder_div/_set_div — persist delice kroku */
#include "screens/screen_main.h" /* screen_main_*_layout_classic — persist rozlozeni */
#include "setup.h"             /* setup_store_ready — souhrn uloziste (F-0098) */
#include "calib.h"             /* calib_store_ready — souhrn uloziste (F-0098) */
#include "flightrec.h"         /* flightrec_ready — souhrn uloziste (F-0098) */
#include "errlog.h"            /* errlog_ready — souhrn uloziste (F-0098) */
#include "ad5693.h"            /* g_dac_persist — kod DAC ladeni OCXO obnoveny po startu */
#include "fpga_freq.h"
#include "gps.h"              /* g_gps_cable_* — delka a rychlostni faktor anteniho koaxu */
#include "si5356.h"           /* g_si_gen, si5356_gen_request — persist okna GENERATOR */
#include "sdram_log.h"        /* vliv_running */
#include "netsvc.h"           /* g_netsvc — persist sitovych sluzeb CM4 (v0.45.55) */
#include <stdio.h>            /* snprintf v syscfg_storage_text */
#include "cmsis_os2.h"         /* osMutexAcquire/Release — QSPI zamek */
#include "FreeRTOS.h"          /* taskENTER_CRITICAL — atomicky commit g_meas_cfg (F-0197) */
#include "task.h"
#include "stm32h7xx_hal.h"     /* HAL_GetTick */
#include <string.h>
#include <stddef.h>            /* offsetof — hlidani layoutu blobu (allan_dens ve vycpavce) */

/* Verzovany blob (magic se zmeni pri nekompatibilni zmene layoutu; store sam
 * overuje CRC16 -> magic jen potvrzuje ze bajty patri syscfg). Pole zabalena
 * bez paddingu-zavislosti (cteme/zapisujeme celou strukturu, kompilator stejny). */
/* ⚠️ Magic se MUSI zmenit pri kazde zmene layoutu blobu — jinak by se stary
 * zaznam nacetl jako novy a pole by se posunula. 2026-07-20 pribylo datalog_en
 * -> "SCFG" -> "SCF2". 2026-07-21 pribylo anim_en -> "SCF2" -> "SCF3", pak jeste
 * tyz den digit_anim_en -> "SCF3" -> "SCF4". 2026-07-24 pribyla bitmaska efektu
 * fx_en -> "SCF4" -> "SCF5". 2026-07-25 ODEBRAN digit_anim_en (zvyrazneni cislic
 * zruseno) -> "SCF5" -> "SCF6". 2026-08-01 pribyla persistence Math/limity
 * (g_meas_cfg, #43/#44) -> "SCF6" -> "SCF7", pak vysledek self-survey (poloha)
 * -> "SCF7" -> "SCF8". 2026-08-17 pribyl prahovy monitor (mon_cfg: VBAT/OCXO/ADEV)
 * -> "SCFA" -> "SCFB". 2026-08-22 sit + okno MERENI -> "SCFB" -> "SCFC" -> "SCFD"
 * (vzdaleny pristup: web_ctrl_en/web_user/web_pass). 2026-08-23 rozlozeni hlavni
 * obrazovky (layout_classic) -> "SCFD" -> "SCFE". 2026-08-24 zmena VYCHOZIHO
 * prahu VBAT 2,6 -> 2,8 V (CR2032 s 3,3 V nominalem) -> "SCFE" -> **"SCFF"**
 * (bump nutny, aby se novy vychozi prah projevil i na uz nakonfigurovanem kusu —
 * jinak by se z flash nacetl stary 2,6 V; lze i rucne v okne PRAHY bez bumpu).
 * Dusledek: prvni boot po teto zmene najde neznamy magic, nastaveni se vrati na
 * vychozi a pri prvni zmene se ulozi uz v novem formatu. */
/* 2026-09-07: pribylo `datalog_store` + `datalog_period_s` (volba uloziste a
 * cetnosti dlouhodobeho logu) -> "SCG0" -> "SCG1". 2026-09-23: pribylo
 * automaticke CSV zrcadlo na SD (mirror_en/_seq/_vsn) -> "SCG1" -> "SCG2". */
#define SYSCFG_BLOB_MAGIC   0x53434732u   /* "SCG2" */
#define SYSCFG_DEBOUNCE_MS  1500u         /* klid pred flash zapisem */
/* Timeouty QSPI mutexu. Boot (UiTask) muze pockat; auto-save z defaultTask NE —
 * defaultTask krmi watchdog (watchdog_supervise) a drenuje GPS frontu, takze pri
 * obsazene flash radeji hned odejde a zkusi to za dalsi tick (pending zustane). */
#define SYSCFG_LOCK_LOAD_MS 1000u
#define SYSCFG_LOCK_SAVE_MS 10u

typedef struct {
    uint32_t magic;
    uint8_t  brightness;
    uint8_t  sound_muted;
    uint8_t  autodim_en;
    uint16_t autodim_sec;
    uint8_t  theme_idx;     /* 0..4 = UI_THEME_* (drive "theme_light" 0/1 — stejny bajt/offset, kompat.) */
    uint8_t  lang_en;
    int8_t   tz_offset_h;
    uint8_t  tz_auto;
    uint8_t  ui_cfg;
    uint8_t  datalog_en;   /* 1 = zaznam stability bezi (okno Datalog) */
    uint8_t  datalog_store;    /* datalog_store_t: 0 AUTO / 1 FLASH / 2 SD */
    uint16_t datalog_period_s; /* perioda vzorkovani [s]; 0 = vychozi */
    uint8_t  anim_en;      /* 1 = animace zapnute (okno Animace) */
    uint16_t fx_en;        /* bitmaska grafickych efektu (FX_*), viz freertos_shared.h */
    /* Math/limity (#43/#44). Flash je jediny zdroj (nejsou v BKP) -> aplikuji se
     * VZDY (jako fx_en). Doubles az na konci = 8B alignment padding neni problem
     * (cely blob se cte/pise stejnym kompilatorem, CRC kryje). */
    uint8_t  meas_math_en;
    uint8_t  meas_null_en;
    uint8_t  meas_limit_en;
    uint8_t  meas_alarm_en;
    double   meas_m;
    double   meas_b;
    double   meas_null_ref;
    double   meas_lo;
    double   meas_hi;
    /* Vysledek self-survey (poloha) — aplikuje se VZDY (jako fx/meas). */
    uint8_t  survey_valid;
    /* Anteni koax (okno NASTAVENI GPS). ⚠️ Lezi ve BYVALE VYCPAVCE mezi `survey_valid` a `survey_n` (offset 73..75)
     * — velikost blobu (192 B) ani offsety ostatnich poli se nezmenily (hlida _Static_assert nize), magic se
     * NEZVEDA. Stary blob ma na tom miste nuly (`pack` nuluje vcetne vycpavek) = 0 m, vychozi faktor. */
    uint8_t  gps_cable_vf;     /* rychlostni faktor [%]; 0 = vychozi */
    uint16_t gps_cable_dm;     /* delka [0,1 m]; 0 = nekompenzovat */
    uint32_t survey_n;
    double   survey_lat, survey_lon;
    float    survey_alt, survey_spread;
    /* Sit (okno Sit, s_view=35). Dnes se JEN UKLADA — ETH je blokovana HW
     * (PHY dostava 10 MHz misto 25). Az prijde lwIP, cte se odsud. */
    uint8_t  net_dhcp;
    uint32_t net_ip, net_mask, net_gw;
    /* Override card-detect (PE3). Na teto desce cte PE3 HIGH i se zasunutou
     * kartou, takze bez override neprojde ani `BSP_SD_Init` (vrati NENI KARTA).
     * Persist proto, ze jinak by se `sd force on` muselo psat po kazdem bootu
     * a auto-mount i tlacitko EXPORT by byly k nicemu. */
    uint8_t  sd_det_force;
    /* Prahovy monitor realnych velicin (okno PRAHY, s_view=39). NENI v BKP ->
     * flash je jediny zdroj, takze se aplikuje VZDY (jako fx/meas/survey). */
    uint8_t  mon_vbat_en, mon_ocxo_en, mon_adev_en;
    float    mon_vbat_lo_mv;
    float    mon_ocxo_lo_c, mon_ocxo_hi_c;
    float    mon_adev_max;
    /* Okno MERENI (#67): rezim/jednotka/nominal zabalene v jednom bajtu.
     * Vlastnikem stavu je app vrstva, sem se jen zrcadli (app_gpsdo_meas_ui_*). */
    uint8_t  meas_ui;
    /* ── Vzdaleny pristup (okno PRISTUP, s_view=42; WEB_UI_PLAN W0) ──────────
     * Autentizace pro SCPI/TCP i web. ⚠️ `web_ctrl_en` je HLAVNI VYPINAC ovladani:
     * cteni je neskodne, ale zapis (RUN/STOP, brana) muze zkazit bezici mereni,
     * takze musi jit vypnout bez ohledu na heslo. Vychozi = VYPNUTO.
     * 0 = zakazano, 1 = povoleno + heslo, 2 = povoleno BEZ hesla (F-0315; jina hodnota z flash = 1). */
    uint8_t  web_ctrl_en;
    char     web_user[16];
    char     web_pass[20];
    /* Rozlozeni hlavni obrazovky (0 = hybridni/vychozi, 1 = klasicke). Neni v BKP
     * -> flash je jediny zdroj a aplikuje se VZDY (jako fx_en/anim_en). */
    uint8_t  layout_classic;
    /* Delic kroku TIM1 na jednu ZAPADKU encoderu (1/2/4). Jedina HW-zavisla
     * konstanta UI vrstvy — persistuje, aby se kvuli ni nemuselo preflashovat.
     * ⚠️ 0 (stary blob) je neplatna hodnota a `encoder_set_div` ji ignoruje,
     * takze zustane vychozi 4. */
    uint8_t  enc_div;
    /* Automaticke CSV zrcadlo datalogu na SD (viz datalog.h). NENI v BKP ->
     * flash je jediny zdroj, aplikuje se VZDY (jako fx/meas/survey/monitor).
     * `mirror_seq`/`mirror_vsn` = vodotisk + HW identita karty, ke ktere patri
     * (viz `datalog_mirror_vsn` proc CID, ne FAT volume serial). */
    uint8_t  mirror_en;
    /* Hustota bodu Allanova grafu (0 = 3, 1 = 5, 2 = 9 na dekadu; 2026-09-27).
     * ⚠️ Lezi ve BYVALE VYCPAVCE za `mirror_en` — velikost blobu (192 B) ani
     * offset `mirror_seq` (184) se nezmenily (hlida _Static_assert nize), takze
     * magic se NEZVEDA a uzivatel neprijde o nastaveni. Stary blob ma na tom
     * miste nulu (`pack` nuluje vcetne vycpavky od #43) = vychozi 3 na dekadu. */
    uint8_t  allan_dens;
    /* Kod DAC ladeni OCXO (AD5693R) z posledniho behu; 0 = nic neulozeno (vychozi
     * 0 V po zapnuti). ⚠️ Lezi v posledni zbyle vycpavce pred `mirror_seq` —
     * velikost blobu (192 B) ani offset `mirror_seq` (184) se nezmenily, magic se
     * NEZVEDA. Stary blob ma na tomhle miste nulu = nic se neobnovuje. */
    uint16_t dac_code;
    uint32_t mirror_seq;
    uint32_t mirror_vsn;
    /* v0.40.3: GENERATOR Si5356 (CLK2/3, CLK4/5, CLK6/7, okno s_view=52 a UART `gen`). ⚠️ ZA KONCEM puvodnich 192 B
     * (SYSCFG_BLOB_V1): uloziste vraci delku ulozeneho blobu, stary blob (192 B) se cte dal se stejnym magicem a
     * generator zustane na vychozi mape REGMAP -- uzivatel o zbytek nastaveni neprijde. `gen_valid` = 1: pole plati. */
    uint32_t gen_hz[SI5356_GEN_N];
    uint8_t  gen_on[SI5356_GEN_N];
    /* bit0 = pole generatoru plati; bit1 = rezim poctu platnych cislic hlavniho cisla (0 = podle signalu, 1 = podle rozliseni
     * citace; v0.40.9). Blob je zaplneny presne (208 B bez vycpavky), proto je prepinac v nevyuzitem bitu, ne v novem poli:
     * velikost ani magic se nemeni a stary blob (gen_valid = 1) cte digits = 0 = vychozi. */
    uint8_t  gen_valid;
    /* v0.41.0 (TODO #249): webhook alarmu pres sit. ZA koncem blobu v0.40.3..v0.40.11 (208 B): uloziste vraci delku ulozeneho
     * blobu, stary blob (192 / 208 B) se cte dal se stejnym magicem a webhook zustane vypnuty. */
    uint8_t  push_en;
    uint8_t  push_ip[4];
    uint16_t push_port;
    char     push_path[APUSH_PATH_MAX];
    /* v0.45.55: sitove sluzby CM4 (telnet, NTP, InfluxDB, syslog, MQTT). ZA koncem blobu v0.41.0..v0.45.54 (264 B): stary blob se cte dal
     * se stejnym magicem a sluzby zustanou vypnute. Staticka IP (`net_*`) lezi uz drive v blobu. */
    uint8_t      ns_flags;                /* IPC_NET_FL_* */
    uint8_t      ns_pad;
    int16_t      ns_ntp_off;              /* korekce NTP [ms] */
    ipc_target_t ns_influx, ns_syslog, ns_mqtt;
    char         ns_mqtt_user[16];
    char         ns_mqtt_pass[16];
    /* v1.5.31: opravy razitek UTC [ns]. ZA koncem blobu v0.45.55..v1.5.30 (328 B): stary blob se cte dal, opravy 0. */
    int32_t      ts_ant_ns __attribute__((aligned(8)));
    int32_t      ts_a_ns, ts_b_ns;
} syscfg_blob_t;
#define SYSCFG_BLOB_V4  328u   /* delka blobu v0.45.55 .. v1.5.30 (bez oprav razitek) */
#define SYSCFG_BLOB_V3  264u   /* delka blobu v0.41.0 .. v0.45.54 (bez sitovych sluzeb) */
#define SYSCFG_BLOB_V1  192u   /* delka blobu do v0.40.2 (bez generatoru) */
#define SYSCFG_BLOB_V2  208u   /* delka blobu v0.40.3 .. v0.40.11 (bez webhooku) */

/* 🔴 Strop blobu je vlastnost UKLADACE, ne komentare (audit F-0097, lekce L-0026).
 * `w25q_store_write` vrati `false`, kdyz payload nepretece jeden sektor — jenze
 * tise: `syscfg_save` by zacal vracet `false` navzdy a `syscfg_flash_tick` by to
 * zkousel 100x/s, nastaveni by se prestalo ukladat a `status` by nerekl nic.
 * Projevilo by se to jako „nastaveni neprezije power-cyklus", tedy symptom, ktery
 * se hleda uplne jinde. Blob uz vyrostl nejmene dvanactkrat (viz historie magicu
 * vyse), takze to neni teoreticka mez. Dnes 192 B ze 4080. */
_Static_assert(sizeof(syscfg_blob_t) <= W25Q_STORE_MAX_BLOB,
               "syscfg blob se nevejde do jednoho sektoru W25Q (W25Q_STORE_MAX_BLOB)");
/* `allan_dens` recykluje vycpavku (viz pole) — kdyby se layout posunul, stary blob
   by se cetl posunuty a magic se to nedozvi. Zmereno pred i po: 192 B, 184. */
_Static_assert(sizeof(syscfg_blob_t) == 344u && offsetof(syscfg_blob_t, ts_ant_ns) == SYSCFG_BLOB_V4 &&
               offsetof(syscfg_blob_t, gen_hz) == SYSCFG_BLOB_V1 &&
               offsetof(syscfg_blob_t, ns_flags) == SYSCFG_BLOB_V3 &&
               offsetof(syscfg_blob_t, push_en) == SYSCFG_BLOB_V2 &&
               offsetof(syscfg_blob_t, mirror_seq) == 184u &&
               offsetof(syscfg_blob_t, dac_code) == 182u &&
               offsetof(syscfg_blob_t, gps_cable_dm) == 74u && offsetof(syscfg_blob_t, survey_n) == 76u,
               "syscfg blob zmenil layout -- to vyzaduje novy magic (SYSCFG_BLOB_MAGIC)");

static w25q_store_t s_store;

/* Naplni blob z aktualnich g_* globalu. */
static void pack(syscfg_blob_t *b)
{
    /* ⚠️ Vynuluj VCETNE paddingu: syscfg_flash_tick porovnava cely blob memcmp,
     * a s u16/double poli vznikaji mezi u8 poli padding bajty. Bez vynulovani by
     * padding drzel nahodne stack smeti -> memcmp by hlasil "zmenu" a spoustel
     * zbytecne flash zapisy (wear). (Pred pridanim doublů #43/#44 latentni.) */
    memset(b, 0, sizeof *b);
    b->magic        = SYSCFG_BLOB_MAGIC;
    b->brightness   = g_brightness;
    b->sound_muted  = g_sound_muted;
    b->autodim_en   = g_autodim_en;
    b->autodim_sec  = g_autodim_sec;
    b->theme_idx    = g_theme_idx;
    b->lang_en      = g_lang_en;
    b->tz_offset_h  = g_tz_offset_h;
    b->tz_auto      = g_tz_auto;
    b->ui_cfg       = g_ui_cfg;
    b->datalog_en   = datalog_enabled() ? 1u : 0u;
    b->datalog_store    = datalog_get_store();
    b->datalog_period_s = datalog_period_s();
    b->anim_en      = g_anim_enabled ? 1u : 0u;
    b->fx_en        = (uint16_t)(g_fx_enabled & FX_ALL);
    b->meas_math_en  = g_meas_cfg.math_en ? 1u : 0u;
    b->meas_null_en  = g_meas_cfg.null_en ? 1u : 0u;
    b->meas_limit_en = g_meas_cfg.limit_en ? 1u : 0u;
    b->meas_alarm_en = g_meas_cfg.alarm_en ? 1u : 0u;
    b->meas_m        = g_meas_cfg.m;
    b->meas_b        = g_meas_cfg.b;
    b->meas_null_ref = g_meas_cfg.null_ref;
    b->meas_lo       = g_meas_cfg.lo;
    b->meas_hi       = g_meas_cfg.hi;
    b->survey_valid  = g_survey_valid ? 1u : 0u;
    b->gps_cable_vf  = g_gps_cable_vf;
    b->gps_cable_dm  = g_gps_cable_dm;
    b->survey_n      = g_survey_n;
    b->survey_lat    = g_survey_lat;
    b->survey_lon    = g_survey_lon;
    b->survey_alt    = g_survey_alt;
    b->survey_spread = g_survey_spread;
    b->net_dhcp      = g_net_dhcp ? 1u : 0u;
    b->net_ip        = g_net_ip;
    b->net_mask      = g_net_mask;
    b->net_gw        = g_net_gw;
    b->sd_det_force  = datalog_sd_det_forced() ? 1u : 0u;
    b->mon_vbat_en    = g_mon_cfg.vbat_en ? 1u : 0u;
    b->mon_ocxo_en    = g_mon_cfg.ocxo_en ? 1u : 0u;
    b->mon_adev_en    = g_mon_cfg.adev_en ? 1u : 0u;
    b->mon_vbat_lo_mv = g_mon_cfg.vbat_lo_mv;
    b->mon_ocxo_lo_c  = g_mon_cfg.ocxo_lo_c;
    b->mon_ocxo_hi_c  = g_mon_cfg.ocxo_hi_c;
    b->mon_adev_max   = g_mon_cfg.adev_max;
    b->meas_ui        = app_gpsdo_meas_ui_get();
    b->web_ctrl_en    = (g_web_ctrl_en == 2u) ? 2u : (g_web_ctrl_en ? 1u : 0u);   /* 2 = bez hesla (F-0315) */
    /* Blob je cely vynulovany memsetem vyse, takze staci zkopirovat s rezervou
     * na terminator (pojistka proti nezakoncenemu retezci v globalu). */
    str_copy(b->web_user, sizeof b->web_user, (const char *)g_web_user);
    str_copy(b->web_pass, sizeof b->web_pass, (const char *)g_web_pass);
    b->layout_classic = screen_main_layout_is_classic() ? 1u : 0u;
    b->enc_div        = encoder_div();
    b->mirror_en      = datalog_mirror_enabled() ? 1u : 0u;
    b->allan_dens     = (uint8_t)screen_main_allan_density();
    b->dac_code       = g_dac_persist;
    b->mirror_seq    = datalog_mirror_seq();
    b->mirror_vsn     = datalog_mirror_vsn();
    for (unsigned i = 0; i < SI5356_GEN_N; i++) {
        b->gen_hz[i] = g_si_gen[i].freq_hz;
        b->gen_on[i] = g_si_gen[i].on ? 1u : 0u;
    }
    /* bit0 = pole generatoru plati, bit1 = rezim cislic, bity 4:2 = rozsirena merici funkce SM_FX_* (v0.44.5; 0/1 = FREQ/PER
     * plati z g_ui_cfg, tady se ukladaji jen >= SM_FX_TI) */
    {   const int fx = screen_main_mode();
        b->gen_valid = (uint8_t)(1u | (screen_main_digits_res() ? 2u : 0u)
                                 | ((fx >= SM_FX_TI && fx < SM_FX_N) ? (uint8_t)((fx & 7) << 2) : 0u)); }
    b->push_en   = g_apush_en ? 1u : 0u;
    for (int i = 0; i < 4; i++) b->push_ip[i] = g_apush_ip[i];
    b->push_port = g_apush_port;
    for (unsigned i = 0; i < APUSH_PATH_MAX; i++) b->push_path[i] = g_apush_path[i];
    b->push_path[APUSH_PATH_MAX - 1u] = '\0';
    b->ns_flags   = g_netsvc.flags;
    b->ns_ntp_off = g_netsvc.ntp_offset_ms;
    b->ns_influx  = g_netsvc.influx;
    b->ns_syslog  = g_netsvc.syslog;
    b->ns_mqtt    = g_netsvc.mqtt;
    memcpy(b->ns_mqtt_user, g_netsvc.mqtt_user, sizeof b->ns_mqtt_user);
    memcpy(b->ns_mqtt_pass, g_netsvc.mqtt_pass, sizeof b->ns_mqtt_pass);
    b->ts_ant_ns = g_ts_ant_ns; b->ts_a_ns = g_ts_in_ns[0]; b->ts_b_ns = g_ts_in_ns[1];
}

void syscfg_load(void)
{
    /* Vychozi prahy JAKO PRVNI — `g_mon_cfg` je prosty globál (vynulovany), takze
     * bez tohohle by pri prazdne flash / starem magicu / neuspesnem zamku platily
     * nuly: `vbat_lo_mv = 0` = nikdy nealarmuje, `ocxo_hi_c = 0` = alarmuje vzdy.
     * Nastavit je MUSIME i na chybovych cestach, proto pred zamkem. */
    mon_cfg_defaults(&g_mon_cfg);

    /* Cely init+cteni pod jednim zamkem — mezi w25q_init (SW reset cipu) a ctenim
     * nesmi vlezt jiny kontext, jinak by cetl z prave resetovaneho cipu. */
    if (osMutexAcquire(qspiMutexHandle, SYSCFG_LOCK_LOAD_MS) != osOK) return;

    syscfg_blob_t b;
    memset(&b, 0, sizeof b);              /* blob V1 (192 B) necha konec = 0 -> gen_valid 0 */
    uint32_t n = 0;
    bool store_ok = false;
    if (w25q_init() && w25q_store_init(&s_store, W25Q_CONFIG_BASE, W25Q_CONFIG_SECTORS)) {
        /* Cteme VZDY (i warm reset): g_fx_enabled NENI v BKP, flash je jeho jediny
         * zdroj. Ostatni pole se z flash aplikuji jen pri studenem startu (nize). */
        n = w25q_store_read(&s_store, &b, sizeof b);
        store_ok = true;
    }
    osMutexRelease(qspiMutexHandle);

    /* Kod DAC ladeni OCXO: aplikuj VZDY (neni v BKP) a hned, dokud existuje cesta
     * `return` nize. `loaded` se nastavi jen kdyz je uloziste dostupne — prazdna
     * flash / stary magic znamena „nic ulozeno" (0 V), ale nedostupne uloziste
     * nesmi obnovu spustit s nulou (na rozdil od neexistujiciho kodu). */
    if (store_ok) {
        if ((n == sizeof(b) || n == SYSCFG_BLOB_V4 || n == SYSCFG_BLOB_V3 || n == SYSCFG_BLOB_V2 || n == SYSCFG_BLOB_V1) && b.magic == SYSCFG_BLOB_MAGIC) g_dac_persist = b.dac_code;
        g_dac_persist_loaded = 1u;
    }

    if ((n != sizeof(b) && n != SYSCFG_BLOB_V4 && n != SYSCFG_BLOB_V3 && n != SYSCFG_BLOB_V2 && n != SYSCFG_BLOB_V1) || b.magic != SYSCFG_BLOB_MAGIC) return;   /* prazdno/nova flash/stary magic */

    /* Opravy razitek UTC: nejsou v BKP -> aplikuj vzdy (stary blob = 0). Mimo rozsah = 0. */
    {   const int32_t a = b.ts_ant_ns, x = b.ts_a_ns, y = b.ts_b_ns;
        g_ts_ant_ns = (a >= -FPGA_TS_ANT_MAX_NS && a <= FPGA_TS_ANT_MAX_NS) ? a : 0;
        g_ts_in_ns[0] = (x >= -FPGA_TS_IN_MAX_NS && x <= FPGA_TS_IN_MAX_NS) ? x : 0;
        g_ts_in_ns[1] = (y >= -FPGA_TS_IN_MAX_NS && y <= FPGA_TS_IN_MAX_NS) ? y : 0; }

    /* GENERATOR: NENI v BKP -> aplikuj VZDY (jako fx/meas). Po startu ma cip vychozi mapu REGMAP (si5356_init v main),
     * zadost jen tam, kde se ulozene nastaveni lisi; zapis dela SensorsTask (vlastnik I2C1). Mimo rozsah = vychozi. */
    if (b.gen_valid & 1u) {
        for (unsigned i = 0; i < SI5356_GEN_N; i++) {
            const uint32_t f = b.gen_hz[i];
            if (f < SI5356_GEN_F_MIN_HZ || f > SI5356_GEN_F_MAX_HZ) continue;
            if (f != g_si_gen[i].freq_hz || (b.gen_on[i] != 0u) != (g_si_gen[i].on != 0u))
                si5356_gen_request(i, f, b.gen_on[i] != 0u);
        }
    }

    /* Webhook alarmu (TODO #249): NENI v BKP -> aplikuj VZDY, ale jen z plneho blobu (starsi bloby ho nemaji = vypnuto).
     * Neplatna adresa/cesta (poskozeny blob) -> vypnuto, bez pokusu o odeslani. */
    if (n == sizeof(b)) {   /* sitove sluzby CM4 (v0.45.55): jen z plneho blobu; neplatny cil (port 0, perioda mimo rozsah) -> vypnuto */
        netsvc_cfg_t c;
        memset(&c, 0, sizeof c);
        c.flags = b.ns_flags & (IPC_NET_FL_TELNET | IPC_NET_FL_NTP | IPC_NET_FL_INFLUX | IPC_NET_FL_SYSLOG | IPC_NET_FL_MQTT);
        c.ntp_offset_ms = (b.ns_ntp_off >= -2000 && b.ns_ntp_off <= 2000) ? b.ns_ntp_off : 0;
        c.influx = b.ns_influx; c.syslog = b.ns_syslog; c.mqtt = b.ns_mqtt;
        if (c.influx.port == 0u) c.flags &= (uint8_t)~IPC_NET_FL_INFLUX;
        if (c.syslog.port == 0u) c.flags &= (uint8_t)~IPC_NET_FL_SYSLOG;
        if (c.mqtt.port == 0u)   c.flags &= (uint8_t)~IPC_NET_FL_MQTT;
        if (c.influx.period_s < 1u || c.influx.period_s > 3600u) c.influx.period_s = 10u;
        if (c.mqtt.period_s < 1u || c.mqtt.period_s > 3600u)     c.mqtt.period_s = 10u;
        memcpy(c.mqtt_user, b.ns_mqtt_user, sizeof c.mqtt_user); c.mqtt_user[sizeof c.mqtt_user - 1u] = '\0';
        memcpy(c.mqtt_pass, b.ns_mqtt_pass, sizeof c.mqtt_pass); c.mqtt_pass[sizeof c.mqtt_pass - 1u] = '\0';
        g_netsvc = c;
    }
    if (n == sizeof(b) || n == SYSCFG_BLOB_V3) {
        char ub[24 + APUSH_PATH_MAX];
        snprintf(ub, sizeof ub, "%u.%u.%u.%u:%u%s", (unsigned)b.push_ip[0], (unsigned)b.push_ip[1], (unsigned)b.push_ip[2],
                 (unsigned)b.push_ip[3], (unsigned)b.push_port, b.push_path);
        b.push_path[APUSH_PATH_MAX - 1u] = '\0';
        if (alarm_push_set_url(ub)) g_apush_en = b.push_en ? 1u : 0u;
    }

    /* Efektove flagy: aplikuj VZDY (BKP je nedrzi -> flash autoritativni i pri warm
     * resetu; max o debounce okno starsi nez by byl BKP, kdyby ho drzel). */
    g_fx_enabled = (uint16_t)(b.fx_en & FX_ALL);

    /* Math/limity: taky NENI v BKP -> aplikuj VZDY (jako fx). Preset indexy (M,
     * pasmo) v UI se dopocitaji z g_meas_cfg pri otevreni okna (math_sync_idx).
     * 🔴 F-0197: commitovat ATOMICKY, ne pole po poli — `g_meas_cfg` cte
     * `alarm_tick()` z defaultTasku (vyssi priorita nez UiTask, kde tahle
     * funkce bezi) a primy zapis by mohl preemtovanym ctenim videt roztrzenou
     * kombinaci poli. Stejny vzor jako `scpi.c`/`ipc.c`/okno MATH/`setup_load()`
     * (F-0052, F-0096, L-0018).
     * 🔴 F-0199: `c` se MUSI nejdriv NACIST z `g_meas_cfg` (jako u vsech tri
     * sesterskych mist) — bez toho zustanou vyplnove bajty struktury (mezery
     * pred `double` poli, zarovnani 8 B) neurcite (obsah zasobniku UiTasku)
     * a `g_meas_cfg = c;` je pak zapise do globalu. Dnes bez pozorovatelneho
     * dopadu (jediny `memcmp` nad `g_meas_cfg`, `ipc.c:630-636`, porovnava
     * dve kopie ze stejneho zdroje ve stejnem okamziku), ale je to deviace
     * od vlastniho citovaneho vzoru — priste by na tom mohl zavislet kod,
     * ktery `g_meas_cfg` porovnava/kopiruje jako syrove bajty. */
    {
        meas_cfg_t c;
        taskENTER_CRITICAL(); c = g_meas_cfg; taskEXIT_CRITICAL();
        c.math_en  = b.meas_math_en ? 1 : 0;
        c.null_en  = b.meas_null_en ? 1 : 0;
        c.limit_en = b.meas_limit_en ? 1 : 0;
        c.alarm_en = b.meas_alarm_en ? 1 : 0;
        c.m        = (b.meas_m != 0.0) ? b.meas_m : 1.0;   /* 0 by byl mrtvy scale */
        c.b        = b.meas_b;
        c.null_ref = b.meas_null_ref;
        c.lo       = b.meas_lo;
        c.hi       = b.meas_hi;
        if (c.lo > c.hi) {   /* invertovane pasmo (stary/poskozeny blob) -> prohodit (F-0096) */
            double t = c.lo; c.lo = c.hi; c.hi = t;
        }
        taskENTER_CRITICAL(); g_meas_cfg = c; taskEXIT_CRITICAL();
    }
    /* Self-survey poloha: NENI v BKP -> aplikuj VZDY (jako fx/meas). */
    g_survey_valid  = b.survey_valid ? 1 : 0;
    /* Koax: neplatna delka (poskozeny blob) -> 0 = nekompenzovat; faktor mimo rozsah resi gps_cable_delay_ns(). */
    g_gps_cable_dm  = (b.gps_cable_dm <= GPS_CABLE_DM_MAX) ? b.gps_cable_dm : 0u;
    g_gps_cable_vf  = b.gps_cable_vf;
    if (g_gps_cable_dm != 0u) gps_cable_changed();   /* TP5 z gps_init odesla 0 ns; ulozenou hodnotu posli hned */
    g_survey_n      = b.survey_n;
    g_survey_lat    = b.survey_lat;
    g_survey_lon    = b.survey_lon;
    g_survey_alt    = b.survey_alt;
    g_survey_spread = b.survey_spread;
    /* Prahovy monitor: NENI v BKP -> aplikuj VZDY (jako fx/meas/survey).
     * Sanitizace: nesmyslny rozsah by monitor zablokoval (nikdy nealarmuje) nebo
     * naopak rozdrncal (alarmuje porad) — pri nesmyslu zustavaji defaulty. */
    g_mon_cfg.vbat_en = b.mon_vbat_en ? 1 : 0;
    g_mon_cfg.ocxo_en = b.mon_ocxo_en ? 1 : 0;
    g_mon_cfg.adev_en = b.mon_adev_en ? 1 : 0;
    if (b.mon_vbat_lo_mv > 1000.0f && b.mon_vbat_lo_mv < 3600.0f)
        g_mon_cfg.vbat_lo_mv = b.mon_vbat_lo_mv;
    /* STATUS #322: SENS_VBAT je od 2026-10-18 napeti BATERIE, ne pinu. Ulozeny STARY vychozi prah 2800 mV (na pinu) se prevede na novy
     * vychozi 2700 mV; vlastni hodnota uzivatele (jina nez 2800) zustava. Bez magic bumpu, aby se neztratilo zbytek nastaveni. */
    if (g_mon_cfg.vbat_lo_mv == 2800.0f) g_mon_cfg.vbat_lo_mv = 2700.0f;
    if (b.mon_ocxo_lo_c < b.mon_ocxo_hi_c &&
        b.mon_ocxo_lo_c > -40.0f && b.mon_ocxo_hi_c < 125.0f) {
        g_mon_cfg.ocxo_lo_c = b.mon_ocxo_lo_c;
        g_mon_cfg.ocxo_hi_c = b.mon_ocxo_hi_c;
    }
    if (b.mon_adev_max > 0.0f) g_mon_cfg.adev_max = b.mon_adev_max;

    /* Okno MERENI: NENI v BKP -> aplikuj VZDY (jako fx/meas/survey/monitor).
     * Sanitizaci rozsahu resi `app_gpsdo_meas_ui_set`. */
    app_gpsdo_meas_ui_set(b.meas_ui);
    /* Vzdaleny pristup (W0). ⚠️ Vypinac ovladani se NEDEDI z niceho jineho — pri
     * neznamem magicu (prvni boot po teto zmene) zustane 0 = ovladani VYPNUTE,
     * coz je spravny vychozi stav: radeji nedostupne nez nechranene. */
    g_web_ctrl_en = (b.web_ctrl_en == 2u) ? 2u : (b.web_ctrl_en ? 1u : 0u);
    /* Kopiruj s vynucenym terminatorem — blob prisel z flash a muze byt poskozeny
     * (CRC sice sedi, ale format je starsi/cizi), takze retezci nedaveruj. */
    memcpy((void *)g_web_user, b.web_user, sizeof b.web_user);
    memcpy((void *)g_web_pass, b.web_pass, sizeof b.web_pass);
    g_web_user[sizeof b.web_user - 1] = '\0';
    g_web_pass[sizeof b.web_pass - 1] = '\0';
    /* Rozlozeni hlavni obrazovky — jako fx/anim se aplikuje VZDY (neni v BKP).
     * ⚠️ `syscfg_load` bezi v `app_gpsdo_init` PRED prvnim renderem, takze se
     * obrazovka rovnou vykresli ve zvolenem rozlozeni (zadny problik). */
    screen_main_set_layout_classic(b.layout_classic ? 1 : 0);
    screen_main_set_allan_density(b.allan_dens);   /* mimo 0..2 -> 0 (vychozi) */
    screen_main_set_digits_res((b.gen_valid & 2u) ? 1 : 0);
    if (b.gen_valid & 1u) screen_main_restore_fx((b.gen_valid >> 2) & 7u);   /* v0.44.5: rozsirena merici funkce */
    encoder_set_div(b.enc_div);   /* neplatnou hodnotu (0 ze stareho blobu) ignoruje */

    g_net_dhcp      = b.net_dhcp ? 1u : 0u;
    g_net_ip        = b.net_ip;
    g_net_mask      = b.net_mask;
    g_net_gw        = b.net_gw;
    datalog_sd_det_force(b.sd_det_force ? 1 : 0);

    /* Datalog (zap/vyp, uloziste, perioda): NENI v BKP -> flash je jediny zdroj,
     * takze se aplikuje VZDY (jako fx/meas/survey/monitor/layout).
     * 🔴 Do 2026-09-17 tyhle tri radky lezely POD `return` nize, tedy ve skupine
     * poli, ktera drzi BKP — jenze zadne z nich v BKP neni (DR1/DR2/DR6 nesou jen
     * jas, mute, auto-dim, schema, jazyk, zonu, animace a `g_ui_cfg`; viz
     * `rtc.c` USER CODE Check_RTC_BKUP). Po KAZDEM teplem resetu — tedy po
     * reflashi, po Menu->Restart i po watchdogu — se proto nastaveni tise vracelo
     * na vychozi ON / AUTO / 10 s. Pres power-cyklus to fungovalo, takze to
     * vypadalo jako nahoda. Audit F-0089.
     * ⚠️ Poradi: perioda PRED ulozistem — `datalog_set_store` dela re-init,
     * ktery si periodu cte pri planovani prvniho vzorku.
     * ⚠️ `datalog_cfg_quiet` MUSI obalit obe volani: bez nej by kazdy reset zapsal
     * do trvale historie falesnou „zmenu nastaveni uzivatelem" (F-0093) — a po
     * tomhle presunu uz ne jen pri studenem startu, ale pokazde. */
    datalog_cfg_quiet(true);
    datalog_set_enabled(b.datalog_en != 0);
    if (b.datalog_period_s) datalog_set_period_s(b.datalog_period_s);
    datalog_set_store(b.datalog_store);
    datalog_cfg_quiet(false);

    /* Zrcadlo na SD: NENI v BKP -> aplikuj VZDY (jako datalog vyse). Jen
     * obnovi stav (vodotisk + identita karty) — samotne otevreni/dopsani
     * souboru dela az `datalog_mirror_service()` z UartTasku. */
    datalog_mirror_restore(b.mirror_en != 0, b.mirror_seq, b.mirror_vsn);

    /* Ostatni pole: pri WARM resetu ma prednost BKP (uz drzi nejnovejsi) -> nechat. */
    if (g_syscfg_bkp_valid) return;

    /* Sanitizace (CRC uz sedi, ale kdyby layout/verze poskodila rozsah). */
    g_brightness  = (b.brightness < 25) ? 25 : b.brightness;
    g_sound_muted = b.sound_muted ? 1 : 0;
    g_autodim_en  = b.autodim_en ? 1 : 0;
    g_autodim_sec = (b.autodim_sec >= 15 && b.autodim_sec <= 600) ? b.autodim_sec : 300;   /* default 5 min */
    g_theme_idx   = (uint8_t)(b.theme_idx & 0x07u);   /* 0..4 (UI_THEME_*); stary blob mel 0/1, sedi */
    g_lang_en     = b.lang_en ? 1 : 0;
    g_tz_offset_h = (b.tz_offset_h < -12) ? -12 : (b.tz_offset_h > 14 ? 14 : b.tz_offset_h);
    g_tz_auto     = b.tz_auto ? 1 : 0;
    g_ui_cfg      = ipc_uicfg_norm(b.ui_cfg);
    /* ⚠️ Datalog uz je obnoveny VYSE (nad `return`) — v BKP neni, viz F-0089. */
    g_anim_enabled = b.anim_en ? 1 : 0;
}

bool syscfg_save(void)
{
    if (!s_store.ready) return false;   /* syscfg_load nevolan / flash nedostupna */
    syscfg_blob_t b;
    pack(&b);
    /* Kratky timeout: volajici (syscfg_flash_tick z defaultTask) pri neuspechu
     * jen nechá pending=1 a zkusi to za dalsi tick — zadne blokovani watchdogu. */
    if (osMutexAcquire(qspiMutexHandle, SYSCFG_LOCK_SAVE_MS) != osOK) return false;
    bool ok = w25q_store_write(&s_store, &b, sizeof b);
    osMutexRelease(qspiMutexHandle);
    return ok;
}

int syscfg_store_ready(void) { return s_store.ready ? 1 : 0; }

uint32_t syscfg_store_writes(void) { return s_store.ready ? s_store.seq : 0u; }

static uint32_t s_store_retries;
uint32_t syscfg_store_retries(void) { return s_store_retries; }

/* Nejvys tolik pokusu a nejmene takhle daleko od sebe — stejne zduvodneni jako
 * u `errlog_tick` (F-0098): `w25q_init()` resetuje cip a `w25q_store_init` skenuje
 * sektory, takze v defaultTasku (krmi watchdog) se to nesmi opakovat bez stropu. */
#define SYSCFG_RETRY_MAX  5u
#define SYSCFG_RETRY_MS   10000u

/* 🔑 JEDINY zdroj faktu o pripravenosti uloziste. Oba konzumenty (UART `status`,
 * displej) ho pouzivaji pres tuhle funkci nebo pres `syscfg_storage_text` — nikdo
 * si tu petici necte sam. Tim se nemuze zopakovat F-0100 (treti konzument, ktery
 * si vyklada tytez udaje po svem). */
int syscfg_storage_ready_count(void)
{
    return syscfg_store_ready() + calib_store_ready() + setup_store_ready()
         + flightrec_ready()    + errlog_ready();
}

int syscfg_storage_text(char *buf, size_t n)
{
    snprintf(buf, n, "syscfg %s | calib %s | sestavy %s | flightrec %s | errlog %s",
             syscfg_store_ready() ? "OK" : "--", calib_store_ready() ? "OK" : "--",
             setup_store_ready()  ? "OK" : "--", flightrec_ready()   ? "OK" : "--",
             errlog_ready()       ? "OK" : "--");
    return syscfg_storage_ready_count();
}

w25q_store_t *syscfg_store(void) { return &s_store; }

/* ── Zaloha na SD (zaloha.h). Hesla do souboru nepatri; pri obnove zustanou ta, ktera v pristroji jsou. ── */
static volatile bool s_frozen;
void syscfg_freeze(bool on) { s_frozen = on; }

static bool blob_len_ok(const syscfg_blob_t *b, uint32_t len)
{
    return b->magic == SYSCFG_BLOB_MAGIC && (len == sizeof *b || len == SYSCFG_BLOB_V1 || len == SYSCFG_BLOB_V2 ||
                                             len == SYSCFG_BLOB_V3 || len == SYSCFG_BLOB_V4);
}
bool syscfg_backup_strip(uint8_t *p, uint32_t len)
{
    syscfg_blob_t *b = (syscfg_blob_t *)(void *)p;
    if (!blob_len_ok(b, len)) return false;
    memset(b->web_pass, 0, sizeof b->web_pass);
    if (len >= SYSCFG_BLOB_V4) memset(b->ns_mqtt_pass, 0, sizeof b->ns_mqtt_pass);
    return true;
}
bool syscfg_backup_merge(uint8_t *p, uint32_t len)
{
    static syscfg_blob_t cur;
    syscfg_blob_t *b = (syscfg_blob_t *)(void *)p;
    if (!blob_len_ok(b, len)) return false;
    pack(&cur);
    memcpy(b->web_pass, cur.web_pass, sizeof b->web_pass);
    if (len >= SYSCFG_BLOB_V4) memcpy(b->ns_mqtt_pass, cur.ns_mqtt_pass, sizeof b->ns_mqtt_pass);
    if (cur.dac_code != 0u) b->dac_code = cur.dac_code;            /* dnesni pracovni bod OCXO, ne ten z doby zalohy */
    b->mirror_seq = cur.mirror_seq; b->mirror_vsn = cur.mirror_vsn;
    return true;
}

void syscfg_flash_tick(void)
{
    if (s_frozen) return;          /* probehla obnova ze zalohy, ceka se na restart */
    if (vliv_running()) return;    /* vysetrovatel docasne prepina generator: neukladat mezistavy */
    /* 🔴 ZACHRANA NEPOVEDENEHO INITU (audit F-0098). `syscfg_load()` pri bootu
     * odchazi na `osMutexAcquire(...) != osOK`, takze jedna nestastna sekunda
     * znamenala, ze se nastaveni uz NIKDY neulozi — `syscfg_save()` vraci false
     * navzdy a uzivatel to pozna teprve tim, ze se mu po restartu ztratilo
     * nastaveni. Bez retry, bez pocitadla, bez radku v `status`.
     * ⚠️ Znovu se pripravuje POUZE ULOZISTE, blob se ZNOVU NECTE — v RAM uz muze
     * byt novejsi nastaveni od uzivatele a precteni stare verze by ho pretlacilo.
     * `w25q_store_init` jen naskenuje sektory a nastavi `ready`/`seq`; payload
     * nikam nekopiruje, takze je to presne to, co je potreba. */
    if (!s_store.ready) {
        static uint32_t s_last_try;
        if (s_store_retries >= SYSCFG_RETRY_MAX) return;
        uint32_t now = HAL_GetTick();
        if (s_last_try != 0u && (now - s_last_try) < SYSCFG_RETRY_MS) return;
        s_last_try = now ? now : 1u;
        s_store_retries++;
        if (osMutexAcquire(qspiMutexHandle, SYSCFG_LOCK_SAVE_MS) != osOK) return;
        if (w25q_init()) (void)w25q_store_init(&s_store, W25Q_CONFIG_BASE, W25Q_CONFIG_SECTORS);
        osMutexRelease(qspiMutexHandle);
        return;
    }

    static syscfg_blob_t snap;
    static uint8_t  have_snap = 0;
    static uint8_t  pending   = 0;
    static uint32_t change_ms = 0;

    syscfg_blob_t cur;
    pack(&cur);

    if (!have_snap) { snap = cur; have_snap = 1; return; }   /* baseline pri bootu, bez zapisu */

    if (memcmp(&cur, &snap, sizeof cur) != 0) {
        snap = cur; change_ms = HAL_GetTick(); pending = 1;   /* zmena -> resetuj debounce */
    } else if (pending && (uint32_t)(HAL_GetTick() - change_ms) >= SYSCFG_DEBOUNCE_MS) {
        if (syscfg_save()) pending = 0;   /* po klidu jeden zapis; pri chybe zkusi priste */
    }
}
