/**
 * @file    alarm.h
 * @brief   Zvukovy alarm (beeper) na kriticke udalosti: ztrata FPGA signalu
 *          (SIGNAL_LOST / mrtvy link) a ztrata GPS locku.
 *
 * Hranove spouseni (jen na PRECHODU OK->chyba, zadny 1 Hz spam), non-blocking
 * pattern prehravany z alarm_tick(). Ztrata = 3 pipnuti, obnoveni = 1 pipnuti.
 * Respektuje globalni mute (g_sound_muted) z Nastaveni. Vola defaultTask ~100 Hz.
 */
#ifndef ALARM_H
#define ALARM_H

#include <stdbool.h>
#include <stdint.h>
#include "alarm_push.h"

/** Periodicky tik (~100 Hz z defaultTask): vyhodnoti stavy + prehraje pattern. */
void alarm_tick(void);

/** Spusti testovaci pipnuti (UART "beep test"). Mute plati i pro test
 *  (alarm_tick ho okamzite umlci) — UART odpoved na to upozorni. */
void alarm_test(void);

/** Pozadavek na kratky "click" (dotek tlacitka, ~12 ms). Thread-safe: jen
 *  nastavi flag, prehraje ho alarm_tick (defaultTask) — smi volat UiTask.
 *  Mute plati; bezici alarm pattern ma prednost (click se zahodi). */
void alarm_click(void);
/** Pipnuti viklotestu: 1 = kratke (skok/kmit), 2 = dvoji (hrany), 3 = dlouhe (vypadek). Jen z defaultTask. */
void alarm_wiggle(unsigned char kind);
/** Souvisly ton jako vliv pro vysetrovatele (jen defaultTask). */
void alarm_hum(unsigned char on);

/** Pozadavek na dvouton pri vlozeni/vyjmuti SD karty (true = vlozeni, false =
 *  vyjmuti). Thread-safe: jen nastavi flag, prehraje ho alarm_tick
 *  (defaultTask). Vlozeni = stoupajici ton, vyjmuti = klesajici — zrcadlove.
 *  Ma prednost pred bezicim alarm patternem; mute plati stejne jako jinde. */
void alarm_sd_card(bool inserted);

/* Pocitadla alarmovych udalosti (okno Alarmy). */
extern volatile unsigned int g_alarm_fpga_lost;   /* pocet ztrat FPGA signalu */
extern volatile unsigned int g_alarm_gps_lost;    /* pocet ztrat GPS locku */
extern volatile unsigned int g_alarm_limit_fail;  /* pocet prechodu PASS->FAIL limitu (#44) */

/** Vynuluje vsechna tri pocitadla (UART "meas reset" + tlacitko v okne Alarmy).
 *  Nesaha na hranove guardy uvnitr alarm_tick (s_*_ever) — ty rizeni, jestli se
 *  ma pripistnout dalsi udalost, ne kolik jich uz bylo; reset citace na tom nic
 *  nemeni. */
void alarm_reset_counters(void);

/* ══════════════ Prahovy monitor realnych velicin (okno PRAHY, s_view=39) ══════
 * Do 2026-08-17 alarm hlidal jen UDALOSTI (FPGA link, GPS lock, limit pass/fail)
 * — z deseti senzoru, ktere merи 24/7 realna data, ANI JEDEN. Tohle to doplnuje:
 * tri prahove podminky nad skutecne merenymi velicinami.
 *
 * ⚠️ HYSTEREZE je povinna. Analogova velicina sedici presne na prahu by bez ni
 * prepinala stav pri kazdem vyhodnoceni (5x/s) a pipala donekonecna. */
typedef struct {
    /* VBAT = zalozni CR2032 pro RTC/BKP domenu. Kdyz dojde, TICHE se ztraci cas
     * a nastaveni pri kazdem odpojeni napajeni — degradace, kterou jinak nelze
     * zaznamenat, dokud se neprojevi. Prah = "vymen brzy", ne "uz je pozde". */
    uint8_t vbat_en;
    float   vbat_lo_mv;        /* pod = alarm */

    /* OCXO teplota. ⚠️ TMP117 0x49 sedi na PLASTI OCXO, NE v peci — pec reguluje
     * krystal na svuj vnitrni setpoint, ktery je zvenku neviditelny. Teplota
     * plaste je smes tepla unikajiciho z pece a okoli, takze LEGITIMNE sleduje
     * okoli. Absolutni pasmo je proto jen HRUBA POJISTKA proti prehrati/podchlazeni;
     * skutecne "pec topi" resi ΔT kriterium nize. */
    uint8_t ocxo_en;
    float   ocxo_lo_c, ocxo_hi_c;

    /* σy@1s nad prahem = kratkodoba stabilita se zhorsila.
     * ⚠️ DNES SE POCITA ZE SIMULACE headline (viz #2 v STATUS.md) — proto je
     * tenhle prah VYCHOZI VYPNUTY. Az pojede realny FPGA link, staci ho zapnout;
     * mechanika je hotova a spravna. Zapnout ho DRIV znamena pipat na sum. */
    uint8_t adev_en;
    float   adev_max;          /* nad = alarm */
} mon_cfg_t;

extern mon_cfg_t g_mon_cfg;

/* ── Webhook alarmu pres sit (TODO #249, v0.41.0): nastaveni drzi CM7 (syscfg), odesila CM4 (IPC blok `push`).
 * Cil = IPv4 + port + cesta (http, bez DNS a TLS), viz alarm_push.h. Odesilani NEZAVISI na mute. */
extern volatile uint8_t  g_apush_en;                   /* 1 = odesilat */
extern uint8_t           g_apush_ip[4];
extern uint16_t          g_apush_port;
extern char              g_apush_path[APUSH_PATH_MAX];
extern volatile uint16_t g_apush_test;                 /* kazde zvyseni = CM4 odesle testovaci udalost */
/** Nastavi cil z "http://a.b.c.d[:port][/cesta]". 1 = platne a ulozeno do globalu, 0 = nic se nezmenilo. */
int alarm_push_set_url(const char *url);

/* ── ΔT kriterium "pec topi" ────────────────────────────────────────────────
 * 🔴 PROC NE absolutni teplota: 0x49 meri PLAST, ktery sleduje okoli (viz vyse).
 * Zmereno 2026-09-01: deska 31,1 -> 32,9 °C a plast 51,5 -> 55,1 °C, tedy
 * ΔT 20,4 -> 22,2 °C. ΔT je RADOVE STABILNEJSI nez absolutni hodnota a pri mrtve
 * peci jde k nule — je to tedy primy indikator "topi", temer imunni vuci okoli.
 *
 * ⚠️ Prah 10 °C ma 2x rezervu na obe strany (mereno ~21, mrtva pec ~0-2), takze
 * NENI nastavitelny — knob s takovou rezervou by jen svadel k rozladeni.
 * ⚠️ Kriterium se ARMUJE az kdyz ΔT jednou prekroci prah: po studenem startu
 * ΔT stoupa od nuly a bez armovani by hlasilo "pec netopi" cely nabeh. */
#define MON_OCXO_DT_MIN_C    10.0f
#define MON_OCXO_DT_HYST_C    1.0f

/** Aktualni ΔT [°C]. @return 1 = platne (oba senzory ctou), 0 = nezname. */
int mon_ocxo_dt(float *dt_c);

/** Vychozi prahy (volá syscfg pri neznamem/chybejicim zaznamu). */
void mon_cfg_defaults(mon_cfg_t *c);

/* Aktualni stav podminek — 1 = mimo mez. Cte SYS pilulka (`compute_sys_level`)
 * i okno Alarmy/PRAHY. Zapisuje vyhradne `alarm_tick` (defaultTask). */
extern volatile uint8_t g_mon_vbat_bad;
extern volatile uint8_t g_mon_ocxo_bad;
/* ΔT = T(plast OCXO 0x49) − T(deska 0x48). 1 = pec NETOPI. */
extern volatile uint8_t g_mon_ocxo_dt_bad;
extern volatile uint8_t g_mon_adev_bad;

/* Pocitadla prekroceni (nuluje `alarm_reset_counters`). */
extern volatile unsigned int g_alarm_vbat;
extern volatile unsigned int g_alarm_ocxo;
extern volatile unsigned int g_alarm_ocxo_dt;
extern volatile unsigned int g_alarm_adev;

/** σy@1s pro prahove vyhodnoceni. Publikuje APP vrstva
 *  (`app_gpsdo_tick_stats_sample` ze `screen_main_adev_1s()`), cte `alarm_tick`.
 *  ⚠️ Stejny vzor jako `g_meas_verdict`: Core vrstva nesmi sahat do `app/screens/`,
 *  takze se hodnota preda pres globál. 0 = jeste neni dost vzorku. */
extern volatile float g_adev_1s;
extern volatile float g_adev_1s_cum;   /* V4: sigma_y(1 s) od resetu statistiky (zobrazeni, snapshot) */

/** 1 = OCXO se jeste zahriva (`warmup_ready()` v app vrstve: platna teplota
 *  plaste, dT plast-deska >= MON_OCXO_DT_MIN_C, uptime >= 900 s po zapnuti
 *  napajeni (jinak 300 s) A |dT/dt| < 0,3 °C/min). Publikuje `app_gpsdo_tick_stats_sample`, cte
 *  `ipc_publish` do snapshotu -> odtud web (audit F-0088).
 *  ⚠️ Tentyz most jako `g_adev_1s` a `g_meas_verdict` — Core vrstva nesmi
 *  volat do `app/screens/`. Vychozi 1 = „zahriva se": dokud app vrstva
 *  nedobehne prvni tik, je poctivejsi tvrdit warm-up nez lock. */
extern volatile uint8_t g_warmup;

#endif /* ALARM_H */
