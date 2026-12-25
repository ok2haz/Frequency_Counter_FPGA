/**
 * @file    alarm.c
 * @brief   Zvukovy alarm na SIGNAL_LOST + ztratu GPS locku. Viz alarm.h.
 *
 * Model: alarm_tick() (~100 Hz z defaultTask) sleduje dva stavy a hlida jejich
 * PRECHOD (edge). Ztrata (OK->chyba) spusti pattern 3 kratkych pipnuti, obnoveni
 * (chyba->OK) jedno delsi. Pattern se prehrava neblokujicne pres HAL_GetTick.
 * Globalni mute (g_sound_muted) okamzite umlci vse.
 *
 * Boot bez falesneho alarmu: FPGA link i GPS lock zacinaji jako "jeste nikdy
 * nebyly OK" -> zadna hrana OK->chyba pri startu (alarm az kdyz link/lock ozije
 * a pak spadne).
 */
#include "alarm.h"
#include "beeper.h"
#include "bootled.h"        /* led_status_set: stavova LED D1 */
#include "led_pattern.h"
#include "si5356.h"
#include "freertos_shared.h"  /* g_si5356_status / g_si5356_ok */
#include "gps.h"
#include "meas_math.h"       /* g_meas_verdict + g_meas_cfg — limit pass/fail alarm (#44) */
#include "sensor_stat.h"     /* g_sensors[] — prahovy monitor VBAT/OCXO */
#include "stm32h7xx_hal.h"
#include "FreeRTOS.h"        /* taskENTER_CRITICAL v alarm_push_set_url */
#include "task.h"
#include "gpsdo.h"         /* guard_level (#464) */
#include "sdram_log.h"     /* vliv_quiet: pokus vysetrovatele nesmi rusit pipani alarmu */

/* Sdilene stavy (definice ve freertos.c). */
extern volatile unsigned char g_freq_stale;    /* 1 = FPGA signal lost / mrtvy link */
extern volatile unsigned char g_sound_muted;   /* 1 = globalni mute (Nastaveni) */

/* Pocitadla udalosti pro okno Alarmy (definice zde, extern v alarm.h). */
volatile unsigned int g_alarm_fpga_lost  = 0;  /* pocet ztrat FPGA signalu */
volatile unsigned int g_alarm_gps_lost   = 0;  /* pocet ztrat GPS locku */
volatile unsigned int g_alarm_limit_fail = 0;  /* pocet prechodu PASS->FAIL limitu (#44) */
volatile unsigned int g_alarm_vbat       = 0;  /* pocet poklesu VBAT pod prah */
volatile unsigned int g_alarm_ocxo       = 0;  /* pocet vybehnuti OCXO z pasma */
volatile unsigned int g_alarm_ocxo_dt    = 0;  /* pocet detekci "pec netopi" (ΔT) */
volatile unsigned int g_alarm_adev       = 0;  /* pocet prekroceni prahu σy@1s */

/* Prahovy monitor — konfigurace, stav, vstup z app vrstvy. */
mon_cfg_t g_mon_cfg;
volatile uint8_t g_mon_vbat_bad = 0;
volatile uint8_t g_mon_ocxo_bad = 0;
volatile uint8_t g_mon_ocxo_dt_bad = 0;
volatile uint8_t g_mon_adev_bad = 0;
volatile float   g_adev_1s      = 0.0f;
volatile float   g_adev_1s_cum  = 0.0f;   /* V4: sigma_y(1 s) od resetu (A2) - zobrazeni; g_adev_1s = okno <= 120 s pro monitor */
volatile uint8_t g_warmup       = 1;   /* dokud app nerekne jinak, zahrivame se (F-0088) */

void mon_cfg_defaults(mon_cfg_t *c)
{
    if (c == NULL) return;
    /* VBAT: zalozni CR2032, SENS_VBAT od 2026-10-18 nese napeti BATERIE (pin + dioda D3 + korekce ADC, STATUS #322; drive napeti na
     * pinu). Nominal CR2032 = 3,0 V, vyhrada "vymen brzy" = 2,70 V (koleno vybijeci krivky), kriticke 2,40 V (autocal FAIL); stale daleko
     * nad spodni hranici BKP/RTC domeny (~1,65 V). ZAPNUTO. Drive 2,8 V na PINU = ~2,95 V na baterii, tedy falesny alarm u skoro nove. */
    c->vbat_en    = 1;
    c->vbat_lo_mv = 2700.0f;
    /* OCXO absolutni pasmo = HRUBA POJISTKA proti prehrati, ne detekce rozladene
     * pece (tu resi ΔT, viz `MON_OCXO_DT_MIN_C`).
     * 🔴 Strop 55 -> 75 °C (2026-09-01): 55 bylo odvozene z JEDNOHO mereni
     * (49,7–51,5 °C ustaleny stav) a ukazalo se jako moc tesne — pri pouhych
     * 32,9 °C na desce uz plast dosahl 55,1 °C a varovani svitilo trvale.
     * Plast sleduje okoli, takze v zavrene krabicce nebo v lete by to byl
     * konstantni sum, ktery se prestane cist. 75 °C nechava rezervu ~20 °C
     * nad nejtepleji zmerenym stavem a porad chyti skutecne prehrati.
     * ⚠️ Spodni mez 45 °C ma TENTYZ nedostatek v opacnem smeru (v chladne
     * mistnosti muze plast legitimne klesnout pod ni) — nechana zamerne,
     * protoze uzivatel zadal zmenu jen stropu; viz STATUS. */
    c->ocxo_en    = 1;
    c->ocxo_lo_c  = 45.0f;
    c->ocxo_hi_c  = 75.0f;
    /* ADEV: ⚠️ VYCHOZI VYPNUTO — σy@1s se dnes pocita ze SIMULACE headline
     * (~1e-8), takze jakykoli realisticky prah by pipal na sum. Zapnout az
     * po zprovozneni FPGA linku (#2). Hodnota 1e-9 = rozumny start pro OCXO. */
    c->adev_en    = 0;
    c->adev_max   = 1e-9f;
}

void alarm_reset_counters(void)
{
    g_alarm_fpga_lost = 0;
    g_alarm_gps_lost = 0;
    g_alarm_limit_fail = 0;
    g_alarm_vbat = 0;
    g_alarm_ocxo = 0;
    g_alarm_ocxo_dt = 0;
    g_alarm_adev = 0;
}

/* ── Neblokujici prehravac patternu (sekvence ON/OFF pulzu) ──────────────────
 * 🔴 Stav patternu smi menit VYHRADNE defaultTask (`alarm_tick`). Kdo chce
 * pipnout z jine ulohy, nastavi POZADAVEK — `alarm_click()` (UiTask) a
 * `alarm_test()` (UartTask). `volatile` je tu proto, ze pozadavky prichazi
 * z jinych uloh (audit F-0103). */
static volatile unsigned char  s_pulses_left;   /* zbyva ON pulzu */
static volatile unsigned short s_on_ms, s_off_ms;
static volatile unsigned char  s_phase;         /* 0 idle, 1 ON, 2 OFF */
static volatile unsigned int   s_phase_until;   /* HAL_GetTick() konce faze */

/* SD karta (viz `alarm_sd_card` nize) deklarovana uz tady, aby na ni mohl
 * sahnout `pattern_start()` — dvouton a bezny pattern sdileji jeden pipak,
 * takze start jednoho musi zrusit rozehrany druhy. */
static volatile unsigned char s_sd_req;    /* 0 nic, 1 vlozeni, 2 vyjmuti */
static unsigned char  s_sd_phase;          /* 0 idle, 1 prvni ton, 2 druhy ton */
static unsigned int   s_sd_until;
static unsigned short s_sd_f2;             /* kmitocet druhe faze */

static void pattern_start(unsigned char pulses, unsigned short on_ms, unsigned short off_ms)
{
    if (vliv_quiet()) return;   /* pokus vysetrovatele: pipnuti je jeden ze zkoumanych vlivu */
    s_sd_phase = 0;   /* prerusi pripadny bezici SD dvouton (viz vyse) */
    s_pulses_left = pulses;
    s_on_ms = on_ms;
    s_off_ms = off_ms;
    s_phase = 1;
    s_phase_until = HAL_GetTick() + on_ms;
    beeper_set(true);
}

static void pattern_stop(void)
{
    s_phase = 0;
    s_pulses_left = 0;
    beeper_set(false);
}

static void pattern_service(void)
{
    if (s_phase == 0) return;
    unsigned int now = HAL_GetTick();
    if (s_phase == 1) {                      /* ON dobehl? */
        if ((int)(now - s_phase_until) < 0) return;
        beeper_set(false);
        if (--s_pulses_left == 0) { s_phase = 0; return; }
        s_phase = 2;
        s_phase_until = now + s_off_ms;
    } else {                                 /* OFF dobehl? -> dalsi ON */
        if ((int)(now - s_phase_until) < 0) return;
        beeper_set(true);
        s_phase = 1;
        s_phase_until = now + s_on_ms;
    }
}

/* ── SD karta: nezavisly dvouton pri vlozeni/vyjmuti (uzivatelsky pozadavek
 * 2026-09-23) ────────────────────────────────────────────────────────────
 * Ostatni alarmy jsou vzdy 800 Hz (`pattern_start` pres `beeper_set`) — tenhle
 * potrebuje DVA RUZNE kmitocty, proto vlastni maly nekolizujici prehravac.
 * Porad vyhradne z defaultTasku (`alarm_tick`), stejne vlastnictvi pipaku
 * jako `pattern_service`. Vlozeni = stoupajici ton (nizky->vysoky), vyjmuti
 * = klesajici (vysoky->nizky) — zrcadlove, rozeznatelne na sluch bez pocitani
 * pipnuti. Volajici (sd_export_tick, tentyz task) jen nastavi pozadavek —
 * viz zduvodneni u `alarm_click`. */
#define SD_TONE_LO_HZ   440u    /* A4 */
#define SD_TONE_HI_HZ  1175u    /* D6 — vic nez oktava nad LO, jasne odlisitelne */
#define SD_TONE_MS       90u

/** Pozadavek na dvouton pri zasunuti/vytazeni SD karty. Thread-safe: jen
 *  nastavi flag, prehraje ho `alarm_tick` (defaultTask). Ma prednost pred
 *  bezicim alarm patternem (je to vzdy vedomy fyzicky zasah uzivatele) —
 *  spusteni SD tonu predchazi `pattern_stop()` v `alarm_tick`.
 *  POZOR, OPACNE to NEPLATI (F-0144): kazde volani `pattern_start()` (klik,
 *  `beep test`, hrana prahoveho monitoru VBAT/OCXO/ADEV, FPGA/GPS/limit hrana)
 *  nuluje `s_sd_phase` uz prvnim radkem, takze utne rozehrany SD dvouton.
 *  Vedome ponechano: uzke casove okno, kosmeticky slyshitelny jev bez dopadu
 *  na funkci. */
void alarm_sd_card(bool inserted)
{
    s_sd_req = inserted ? 1u : 2u;
}

static void sd_tone_stop(void)
{
    s_sd_phase = 0;
    beeper_set(false);
}

static void sd_tone_service(void)
{
    if (s_sd_phase == 0) return;
    unsigned int now = HAL_GetTick();
    if ((int)(now - s_sd_until) < 0) return;
    if (s_sd_phase == 1) {
        beeper_tone(s_sd_f2);
        s_sd_phase = 2;
        s_sd_until = now + SD_TONE_MS;
    } else {
        sd_tone_stop();
    }
}

/* ── Vyhodnoceni stavu + hranove spousteni ── */
static unsigned char s_fpga_bad_prev = 1;    /* boot = predpokladej mrtvy link (zadna OK->bad hrana) */
static unsigned char s_fpga_ever = 0;        /* uz nekdy byl link OK (jinak start tichy) */
static unsigned char s_gps_lock_prev = 0;    /* boot = jeste nikdy zamknuto */
static unsigned char s_gps_ever = 0;         /* uz nekdy byl lock (jinak neresime jeho ztratu) */
static unsigned char s_meas_fail_prev = 0;   /* limit FAIL v predchozim vyhodnoceni */
static unsigned char s_meas_ever = 0;        /* uz nekdy byl PASS (jinak: zapnuti limitu na spatne hodnote nepipne) */

/* Pozadavky z JINYCH uloh: volajici jen nastavi flag, prehraje ho alarm_tick
 * (jeden vlastnik pattern stavu = defaultTask -> zadny cross-task zapis do
 * s_phase). Touch click prichazi z UiTasku, test z UartTasku.
 * ⚠️ `alarm_test()` to do 2026-09-17 PORUSOVAL — volal `pattern_start()` primo
 * z UartTasku, tedy presne ten cross-task zapis, ktery tenhle komentar zakazuje
 * (audit F-0103). */
static volatile unsigned char s_click_req;
static volatile unsigned char s_test_req;
static volatile unsigned char s_wig_req;   /* viklotest: 1 kratke, 2 dvoji, 3 dlouhe (vypadek) */
void alarm_click(void) { s_click_req = 1; }
void alarm_wiggle(unsigned char kind) { if (kind > s_wig_req) s_wig_req = kind; }   /* dulezitejsi prebije */
static unsigned char s_hum;                 /* vysetrovatel vlivu: souvisly ton (vlastnik = defaultTask) */
void alarm_hum(unsigned char on)
{
    s_hum = on;
    if (!on) beeper_set(false);
}

/* ── Prahovy monitor (VBAT / OCXO pasmo / σy@1s) ─────────────────────────────
 * Sticky vyhodnoceni s hysterezi: jakmile je stav "mimo", vrati se do OK az kdyz
 * hodnota zaleze o `hyst` DOVNITR meze. Bez toho by velicina sedici presne na
 * prahu prepinala pri kazdem vyhodnoceni (5x/s) a pipala donekonecna.
 * Jednostranne meze se zadavaji nesmyslne velkou protilehlou hodnotou. */
#define MON_INF  1e30f

/* Aktualni ΔT = plast OCXO (0x49) - deska (0x48). Vystaveno i pro UI/UART, aby
 * se dalo overit bez sondy (viz `status`). */
int mon_ocxo_dt(float *dt_c)
{
    const sensor_stat_t *t  = &g_sensors[SENS_T49];
    const sensor_stat_t *tb = &g_sensors[SENS_T48];
    if (!t->samples || !t->valid || !tb->samples || !tb->valid) return 0;
    if (dt_c) *dt_c = t->last - tb->last;
    return 1;
}

static uint8_t band_eval(uint8_t prev_bad, float v, float lo, float hi, float hyst)
{
    if (prev_bad) return (v > lo + hyst && v < hi - hyst) ? 0u : 1u;
    return (v < lo || v > hi) ? 1u : 0u;
}

/* Jedna podminka: hrana OK->mimo pipne a zvedne citac; mimo->OK pipne kratce.
 * `ever` = uz byla nekdy v poradku. Bez toho by trvale spatna hodnota (napr.
 * vybita zaloznі baterie) pipala pri KAZDEM bootu — na displeji ji stejne vidis
 * (SYS pilulka + okno Alarmy), takze zvuk by byl jen otravny. Stejna filozofie
 * jako "start tichy" u FPGA/GPS vyse. */
static void mon_edge(uint8_t bad, volatile uint8_t *state, uint8_t *ever,
                     volatile unsigned int *cnt)
{
    if (!bad) {
        /* ⚠️ Navratove pipnuti JEN kdyz uz drive byl dobry stav (`*ever`) — jinak
         * by kazdy boot pipl. Zmereno na HW 2026-08-18: VBAT ma pri startu
         * transient (min 2516 mV proti ustalenym 2932), tedy POD vychozim prahem
         * 2600 mV. Prvni vyhodnoceni by dalo bad=1, druhe bad=0 -> "navrat do
         * mezi" a pipnuti pri KAZDEM zapnuti pristroje. Stejny guard uz maji
         * FPGA i GPS vetve nize. */
        if (*state && *ever) {                         /* navrat do mezi */
            if (!g_sound_muted) pattern_start(1, 150, 0);
        }
        *ever = 1;
    } else if (!*state && *ever) {                     /* prave vybehlo z meze */
        /* Delsi/pomalejsi pattern nez u FPGA (80 ms) a GPS (120 ms) — prahovy
         * monitor je "neco se pomalu kazi", ne "prave se ztratil signal". */
        if (!g_sound_muted) pattern_start(3, 200, 120);
        (*cnt)++;
    }
    *state = bad;
}

static void mon_eval(void)
{
    static uint8_t s_vbat_ever = 0, s_ocxo_ever = 0, s_adev_ever = 0;
    /* ΔT: `_ever` = guard prvniho dobreho stavu (mon_edge), `_armed` = pec uz
     * jednou prokazatelne topila (viz komentar u vyhodnoceni nize). */
    static uint8_t s_ocxo_dt_ever = 0, s_ocxo_dt_armed = 0;

    /* VBAT — jen pri platnem cteni; neplatny senzor NENI duvod k alarmu. */
    if (g_mon_cfg.vbat_en) {
        const sensor_stat_t *b = &g_sensors[SENS_VBAT];
        if (vbat_missing(b)) {
            /* STATUS #386: baterie CHYBI (plovouci vstup pod VBAT_MISSING_MV), ne vybita -> zadny alarm; `_ever` se nuluje,
             * takze po vlozeni baterie zacne hlidani zase od tiche prvni dobre hodnoty. Stav hlasi `status` a Diagnostika. */
            g_mon_vbat_bad = 0; s_vbat_ever = 0;
        } else if (b->samples && b->valid) {
            uint8_t bad = band_eval(g_mon_vbat_bad, b->last,
                                    g_mon_cfg.vbat_lo_mv, MON_INF, 30.0f);
            mon_edge(bad, &g_mon_vbat_bad, &s_vbat_ever, &g_alarm_vbat);
        }
    } else { g_mon_vbat_bad = 0; s_vbat_ever = 0; }

    /* OCXO — DVE nezavisla kriteria (viz `mon_ocxo_dt` a alarm.h):
     *  (1) absolutni pasmo na plasti = hruba pojistka proti prehrati,
     *  (2) ΔT proti desce = "pec opravdu topi".
     * Drzi se ZVLAST, aby hlaseni rikalo pravdu: "mimo pasmo" a "pec netopi"
     * jsou ruzne poruchy s ruznou zavaznosti. */
    if (g_mon_cfg.ocxo_en) {
        const sensor_stat_t *t  = &g_sensors[SENS_T49];
        const sensor_stat_t *tb = &g_sensors[SENS_T48];
        if (t->samples && t->valid) {
            uint8_t bad = band_eval(g_mon_ocxo_bad, t->last,
                                    g_mon_cfg.ocxo_lo_c, g_mon_cfg.ocxo_hi_c, 0.5f);
            mon_edge(bad, &g_mon_ocxo_bad, &s_ocxo_ever, &g_alarm_ocxo);
        }
        if (t->samples && t->valid && tb->samples && tb->valid) {
            float dt = t->last - tb->last;
            /* 🔴 ARMOVANI: po studenem startu ΔT stoupa od nuly, takze dokud pec
             * jednou prokazatelne netopila, se NEVYHODNOCUJE. Bez toho by kazdy
             * nabeh hlasil "pec netopi". Mrtva pec od zacatku se armuje nikdy —
             * tam ji chyti absolutni pasmo (plast zustane u teploty desky). */
            if (dt >= MON_OCXO_DT_MIN_C) s_ocxo_dt_armed = 1;
            if (s_ocxo_dt_armed) {
                uint8_t bad = band_eval(g_mon_ocxo_dt_bad, dt, MON_OCXO_DT_MIN_C,
                                        MON_INF, MON_OCXO_DT_HYST_C);
                mon_edge(bad, &g_mon_ocxo_dt_bad, &s_ocxo_dt_ever, &g_alarm_ocxo_dt);
            }
        }
    } else { g_mon_ocxo_bad = 0; s_ocxo_ever = 0;
             g_mon_ocxo_dt_bad = 0; s_ocxo_dt_ever = 0; s_ocxo_dt_armed = 0; }

    /* σy@1s (plni app vrstva do g_adev_1s). 0 = jeste neni dost vzorku ->
     * nevyhodnocovat, jinak by "0 < prah" vypadala jako perfektni stabilita. */
    if (g_mon_cfg.adev_en) {
        float a = g_adev_1s;
        if (a > 0.0f) {
            uint8_t bad = band_eval(g_mon_adev_bad, a, -MON_INF,
                                    g_mon_cfg.adev_max, g_mon_cfg.adev_max * 0.1f);
            mon_edge(bad, &g_mon_adev_bad, &s_adev_ever, &g_alarm_adev);
        }
    } else { g_mon_adev_bad = 0; s_adev_ever = 0; }
}

void alarm_tick(void)
{
    /* 🔴 Po dobu blokujici boot melodie (UiTask) se pipaku NEDOTYKAME — jinak
     * by `s_on` v `beeper.c` mel dva zapisovatele a ztraceny zapis by ho rozesel
     * se skutecnym stavem TIM7 (audit F-0103). Pozadavky zustanou ve flagu
     * a obslouzi se hned v dalsim tiku. */
    if (beeper_melody_busy()) return;

    /* Mute: umlci okamzite (i rozehrany pattern nebo SD dvouton). */
    if (g_sound_muted && (s_phase != 0 || s_sd_phase != 0 || beeper_is_on())) {
        pattern_stop();
        sd_tone_stop();
    }
    /* Presne casovani pipnuti — kazdy tik (~100 Hz), jen kdyz neni mute. */
    if (!g_sound_muted) {
        pattern_service();
        sd_tone_service();
        if (s_hum && s_phase == 0 && s_sd_phase == 0 && !beeper_is_on()) beeper_set(true);
    }

    /* Touch click (~12 ms tick @800 Hz): jen kdyz nehraje alarm pattern. */
    if (s_click_req) {
        s_click_req = 0;
        if (!g_sound_muted && s_phase == 0) pattern_start(1, 12, 0);
    }
    /* Testovaci pipnuti z konzole (UART `beep test`). Na rozdil od kliku ma
     * PREDNOST pred bezicim patternem — uzivatel si o nej rekl vedome a ceka
     * odezvu; mute ho ale umlci stejne jako vsechno ostatni. */
    if (s_test_req) {
        s_test_req = 0;
        if (!g_sound_muted) pattern_start(2, 100, 100);
    }
    /* Viklotest (okno s_view=63): kazda udalost signalu ihned, novy dej prebije dobihajici. */
    if (s_wig_req) {
        const unsigned char k = s_wig_req;
        s_wig_req = 0;
        if (!g_sound_muted) {
            if (k == 3u) pattern_start(1, 300, 0);
            else if (k == 2u) pattern_start(2, 40, 50);
            else pattern_start(1, 35, 0);
        }
    }
    /* SD karta: vlozeni/vyjmuti (pozadavek ze sd_export_tick, tentyz task). */
    if (s_sd_req) {
        unsigned char req = s_sd_req;
        s_sd_req = 0;
        if (!g_sound_muted && !vliv_quiet()) {
            pattern_stop();     /* SD udalost ma prednost pred bezicim alarmem */
            unsigned short f1 = (req == 1u) ? SD_TONE_LO_HZ : SD_TONE_HI_HZ;
            s_sd_f2            = (req == 1u) ? SD_TONE_HI_HZ : SD_TONE_LO_HZ;
            beeper_tone(f1);
            s_sd_phase = 1;
            s_sd_until = HAL_GetTick() + SD_TONE_MS;
        }
    }

    /* Vyhodnoceni stavu (hrany) jen 5x/s — rychleji to NEMA SMYSL: vstupni data
     * se rychleji nemeni (GPS 1 Hz, senzory 2 Hz).
     * ⚠️ Do 2026-09-17 tu jako duvod stalo „gps_get kopiruje ~200B v kriticke
     * sekci". To je sice pravda, ale jako duvod ke skrceni to NEOBSTOJI a
     * odporovalo si to s `rtc.c`, ktery tutez funkci vola ~100x/s: kopie ~200 B
     * pri 480 MHz stoji radove 0,2 us, tedy 100x/s = ~20 us/s = 0,002 % CPU.
     * Cena je zanedbatelna; rozhoduje kadence dat (audit F-0112). */
    static unsigned int last_eval;
    unsigned int now = HAL_GetTick();
    if ((now - last_eval) < 200u) return;
    last_eval = now;

    /* ── Prahovy monitor realnych velicin ────────────────────────────────────
     * ⚠️ Vyhodnocuje se PRED mute vetvi nize a nezavisle na ni: `g_mon_*_bad`
     * cte SYS pilulka a okna, takze musi odrazet skutecnost i pri ztlumenem
     * zvuku. Mute umlcuje POUZE pipnuti. */
    mon_eval();

    gps_data_t g; gps_get(&g);
    unsigned char fpga_bad = g_freq_stale ? 1 : 0;
    unsigned char lock = (g.valid || g.fix_mode >= 2) ? 1 : 0;
    /* Limit pass/fail (#44): aktivni jen kdyz limity i alarm zapnute. FAIL = LO|HI.
     * s_meas_ever se armuje jen skutecnym PASS -> zapnuti limitu na uz spatne
     * hodnote nezpusobi pipnuti (az prechod PASS->FAIL). Vypnuti limitu resetuje. */
    unsigned char meas_active = (g_meas_cfg.limit_en && g_meas_cfg.alarm_en) ? 1 : 0;
    unsigned char meas_fail = (g_meas_verdict == MEAS_LO || g_meas_verdict == MEAS_HI) ? 1 : 0;

    /* Stavova LED D1 (bootled.c, led_pattern.h): dychani = zdravy provoz, pomale blikani = varovani, rychle = chyba.
     * Nezavisle na mute (LED je opticky vystup). ERR: ztrata signalu / ztrata reference Si5356 / limit FAIL.
     * WARN: GPS bez fixu nebo nektery prahovy monitor mimo mez. */
    {
        unsigned char ref_bad = (g_si5356_ok && (g_si5356_status & SI5356_FAULT_MASK)) ? 1 : 0;
        unsigned char mon_bad = (g_mon_vbat_bad || g_mon_ocxo_bad || g_mon_ocxo_dt_bad || g_mon_adev_bad) ? 1 : 0;
        led_status_note((uint8_t)((fpga_bad ? 1u : 0u) | (ref_bad ? 2u : 0u) | ((meas_active && meas_fail) ? 4u : 0u) | (!lock ? 8u : 0u) | (mon_bad ? 16u : 0u)));
        led_status_set((fpga_bad || ref_bad || (meas_active && meas_fail)) ? LED_MODE_ERR
                       : ((!lock || mon_bad) ? LED_MODE_WARN : LED_MODE_OK));
    }

    if (g_sound_muted) {
        /* drz prev stavy aktualni, aby po odmuteni nepipl na starou (davno proslou) hranu */
        if (!fpga_bad) s_fpga_ever = 1;
        s_fpga_bad_prev = fpga_bad;
        if (lock) s_gps_ever = 1;
        s_gps_lock_prev = lock;
        if (!meas_active) { s_meas_fail_prev = 0; s_meas_ever = 0; }
        else { if (g_meas_verdict == MEAS_PASS) s_meas_ever = 1; s_meas_fail_prev = meas_fail; }
        return;
    }

    /* FPGA signal: prvni link-up po startu je TICHY (s_fpga_ever), pak OK->lost =
     * alarm (3 pipnuti), lost->OK = 1 pipnuti (obnoveni). */
    if (!fpga_bad && s_fpga_bad_prev) {
        if (s_fpga_ever) pattern_start(1, 150, 0);   /* obnoveni (ne prvni link-up) */
        s_fpga_ever = 1;
    } else if (fpga_bad && !s_fpga_bad_prev && s_fpga_ever) {
        pattern_start(3, 80, 80);                    /* ztrata signalu */
        g_alarm_fpga_lost++;                         /* pocitadlo pro okno Alarmy */
    }
    s_fpga_bad_prev = fpga_bad;

    /* GPS lock: ztrata jen kdyz uz nekdy byl (bench bez anteny se nikdy nezamkne). */
    if (lock && !s_gps_lock_prev) {
        if (s_gps_ever) pattern_start(1, 150, 0);   /* re-lock potvrzeni (ne pri prvnim) */
        s_gps_ever = 1;
    } else if (!lock && s_gps_lock_prev && s_gps_ever) {
        pattern_start(2, 120, 120);                 /* ztrata locku */
        g_alarm_gps_lost++;                         /* pocitadlo pro okno Alarmy */
    }
    s_gps_lock_prev = lock;

    /* Limit pass/fail: PASS->FAIL = 4 pipnuti, FAIL->PASS = 1 (obnoveni). */
    if (!meas_active) {
        s_meas_fail_prev = 0; s_meas_ever = 0;      /* vypnuto -> zadna hrana pri pristim zapnuti */
    } else {
        if (meas_fail && !s_meas_fail_prev && s_meas_ever) {
            pattern_start(4, 70, 70);               /* mimo meze */
            g_alarm_limit_fail++;
        } else if (!meas_fail && s_meas_fail_prev) {
            pattern_start(1, 150, 0);               /* zpet v mezich */
        }
        if (g_meas_verdict == MEAS_PASS) s_meas_ever = 1;   /* arm jen realnym PASS */
        s_meas_fail_prev = meas_fail;
    }

    {   /* #464: straz GPS -- vstup do NEDUVERY = 3 dlouha pipnuti, navrat do OK = 1. */
        static uint8_t s_guard_prev;
        const uint8_t gl = guard_level();
        if (gl >= 2u && s_guard_prev < 2u) pattern_start(3, 200, 200);
        else if (gl == 0u && s_guard_prev >= 2u) pattern_start(1, 150, 0);
        s_guard_prev = gl;
    }
}

void alarm_test(void)
{
    /* ⚠️ JEN POZADAVEK, zadny primy zapis do stavu patternu — volajici je
     * UartTask, vlastnikem stavu je defaultTask (audit F-0103). Do 2026-09-17
     * se tu volal `pattern_start()` primo. */
    s_test_req = 1;
}

/* ── Webhook alarmu (TODO #249) ─────────────────────────────────────────────── */
volatile uint8_t  g_apush_en = 0u;
uint8_t           g_apush_ip[4] = { 0u, 0u, 0u, 0u };
uint16_t          g_apush_port = 80u;
char              g_apush_path[APUSH_PATH_MAX] = "/";
volatile uint16_t g_apush_test = 0u;

int alarm_push_set_url(const char *url)
{
    uint8_t ip[4]; uint16_t port; char path[APUSH_PATH_MAX];
    if (!apush_parse_url(url, ip, &port, path, sizeof path)) return 0;
    /* Cil se commituje najednou (zapisuje UartTask, cte defaultTask pri publikaci do IPC; roztrzena kombinace by na okamzik
     * poslala pozadavek na napul zmenenou adresu). Kriticka sekce staci: je to par bajtu. */
    taskENTER_CRITICAL();
    for (int i = 0; i < 4; i++) g_apush_ip[i] = ip[i];
    g_apush_port = port;
    for (size_t i = 0; i < sizeof path; i++) g_apush_path[i] = path[i];
    taskEXIT_CRITICAL();
    return 1;
}
