/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * File Name          : freertos.c
  * Description        : Code for freertos applications
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/
#include "FreeRTOS.h"
#include "task.h"
#include "main.h"
#include "FreeRTOS.h"
#include "cmsis_os2.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>            /* printf v MX_FREERTOS_Init */
#include "freertos_shared.h"  /* sdilene globaly + task prototypy (tasky jsou ve freertos_task_*.c) */
#include "gps.h"              /* gps_init/gps_feed_char — drain v defaultTask */
#include "rtc.h"              /* rtc_app_tick — sync RTC z GPS v defaultTask */
#include "syscfg.h"           /* syscfg_flash_tick — zrcadlo nastaveni do W25Q flash */
#include "datalog.h"          /* datalog_init/tick — zaznam stability do W25Q DATA (TODO #6) */
#include "flightrec.h"        /* flightrec_init/tick — kontext pred resetem (TODO #18) */
#include "kronika.h"
#include "denik.h"
#include "errlog.h"           /* trvaly zaznamnik chyb ve W25Q (historie, ne jen posledni) */
#include "sd_export.h"        /* sd_export_tick — detekce SD karty + auto-unmount (#28) */
#include "alarm.h"            /* alarm_tick — zvukovy alarm (SIGNAL_LOST/GPS) */
#include "gpsdo.h"            /* gpsdo_tick — smycka GPSDO (STATUS #305) */
#include "gpio_guard.h"       /* hlidac konfigurace GPIOG (PG8 SDCLK, PG11/13 ETH TX) */
#include "itcm_guard.h"       /* kanarek v ITCM: zapisy pres nulovy ukazatel */
#include "watchdog.h"         /* watchdog_supervise — IWDG refresh dle heartbeatu */
#include "fpga_freq.h"        /* fpga_freq_*_selftest — run_selftests() */
#include "screens/screen_main.h"   /* screen_main_selftest — run_selftests() */
#include "app_gpsdo.h"        /* app_gpsdo_selftest (Maidenhead lokator) */
#include "meas_math.h"        /* meas_math_selftest — Math/limity (#43/#44) */
#include "meas_present.h"     /* mp_selftest — prezentace mereni (#67) */
#include "scpi.h"             /* scpi_selftest — SCPI parser (#25) */
#include "setup.h"            /* setup_selftest — sanitizace sestavy */
#include "autocal.h"          /* autocal_selftest — verdikt self-checku */
#include "ipc_shared.h"       /* ipc_init/publish/service/selftest — IPC CM7<->CM4 (#19/#20) */
#include "netsvc.h"          /* v34: sitove sluzby CM4 (telnet, NTP, influx, syslog, mqtt) */
#include "membench.h"         /* membench_selftest — vzory benchmarku pameti */
#include "phase_noise.h"      /* pn_selftest — FFT fazovy sum L(f) (#45) */
#include "sdram_log.h"        /* sdram_log_selftest — indexovani datove cache */
#include "usb_console.h"      /* usb_console_tx_pump — dopumpovani CDC TX ringu */
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */
/* Makra tasku (RX_BUF_SIZE, RAM/SDRAM test adresy, …) jsou v jejich
 * freertos_task_*.c, kde se používají. */
/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
/* USER CODE BEGIN Variables */
/* Pozn.: RxBuffer/RxIndex a ram_buf/sdram_buf jsou privatni ve freertos_task_uart.c.
 * Globaly nize jsou sdilene (extern ve freertos_shared.h) -> definice zustavaji zde. */
/* Senzory: 3× TMP117 (0x48 I2C4 displej, 0x49/0x4A I2C1 FPGA deska) + 4× ADS1115
 * (vsechny 4 kanaly pres odporovy delic, viz freertos_task_sensors.c k_ads_pga:
 * AIN0=OCXO_VC gain 2,5, AIN1=VBUS gain ~21,04, AIN2=+3V3 gain 2,0, AIN3=+5V
 * gain ~1,4545). Hodnota + platnost + statistika (min/max/avg) + citace chyb
 * -> viz sensor_stat.h.
 * Zapisuje SensorsTask pres sensor_update()/sensor_fail(). Nulova init je OK
 * (samples=0 -> min/max/mean se lazy-inicializuji prvnim platnym vzorkem). */
sensor_stat_t g_sensors[SENS_COUNT] = {0};

/* Popisná metadata senzorů (label + jednotka) — jediný zdroj pravdy (UART `sensors`,
 * příp. UI). Pořadí = sensor_id_t (viz sensor_stat.h). */
const sensor_desc_t g_sensor_desc[SENS_COUNT] = {
  { "TMP117 0x48",   "C"  },   /* SENS_T48   */
  { "TMP117 0x49",   "C"  },   /* SENS_T49   */
  { "TMP117 0x4A",   "C"  },   /* SENS_T4A   */
  /* 🔴 2026-10-02: labely preskalovany na skutecne zapojeni z netlistu
   * FPGA_Module_2_1 (viz calib.c/sensor_stat.h pro plne zduvodneni) — AIN1 je
   * VBUS (ne RF_Level/AD8307, ten na desce fyzicky neni), AIN2 je +3V3 (ne 12V). */
  { "ADS AIN0(VC)",   "mV" },   /* SENS_ADS0  */
  { "ADS AIN1(VBUS)", "mV" },   /* SENS_ADS1  */
  { "ADS AIN2(+3V3)", "mV" },   /* SENS_ADS2  */
  { "ADS AIN3(5V)",   "mV" },   /* SENS_ADS3  */
  { "MCU jadro",     "C"  },   /* SENS_CORE_T */
  { "VREF",          "mV" },   /* SENS_VDDA (VREF+) */
  { "VBAT",          "mV" },   /* SENS_VBAT  */
};

/* Mutex pro sdileni I2C4 sbernice (TMP117 task + dotykove UI + backlight) */
osMutexId_t i2c4MutexHandle;

/* Mutex pro I2C1 sbernici (sensor task + scan1 prikaz) */
osMutexId_t i2c1MutexHandle;

/* Mutex pro UART TX (printf z vice tasku se nesmi michat) - pouziva _write v main.c */
osMutexId_t uartTxMutexHandle;
/* QSPI (W25Q) — od 2026-07-18 na flash sahaji TRI kontexty: defaultTask
 * (syscfg_flash_tick auto-save), UiTask (calib_save na ULOZIT, w25q_read_jedec
 * v oknech Pamet/Datalog) a UartTask (qspiid/qspitest/storetest/qspispeed).
 * ⚠️ Zamyka se na urovni LOGICKE operace, ne jednotlivych w25q_* volani —
 * w25q_store_write = erase + zapis payloadu + zapis hlavicky a ty MUSI probehnout
 * jako celek (jinak by soubezny zapis rozbil power-safe poradi). */
osMutexId_t qspiMutexHandle;

/* Pozadavek na obrazovku: UART nastavi, UiTask obslouzi (libprim/libui neni
 * thread-safe -> kresli VYHRADNE UiTask). 3 = "screen main", 4 = "clear". */
volatile uint8_t g_screen_req  = 0;

/* Pozadavek na reset Allan/Histogram/Trend akumulace (UART "meas reset" ->
 * UiTask, viz screen_main_stats_reset). Stejny duvod jako g_screen_req. */
volatile uint8_t g_stats_reset_req = 0;
volatile uint8_t g_vbat_fast = 0;
volatile uint8_t g_dual_web = 0;

/* INJEKTOR DOTEKU (diagnostika F-0140): UART `tap <idx>` zada stisk tlacitka
 * patky, UiTask ho provede PRESNE tou cestou, kterou jde skutecny prst —
 * stejny task, stejne misto smycky, stejne `app_gpsdo_handle_touch()`, jen bez
 * cteni FT5x06. Vzniklo proto, ze problikavani pri RUN/STOP se reprodukovalo
 * VYHRADNE fyzickym dotekem (dalkovy SCPI ekvivalent ho nedela), takze kazde
 * mereni doted vyzadovalo uzivatele u desky. -1 = nic nezada. */
volatile int8_t g_tap_btn_req = -1;
volatile int32_t g_tap_xy_req = -1;   /* UART `tap x y`: (x<<16)|y */
volatile int16_t g_bl_override = -1;  /* vysetrovatel vlivu: docasny jas (-1 = podle nastaveni), neuklada se */

/* Export VSECH oken na SD (UART "screenshot all"): UartTask zada cislo okna,
 * UiTask ho vykresli+flipne (kreslit smi jen UiTask) a potvrdi -done-, teprve
 * pak UartTask snimek ulozi na kartu. Stejny vzor jako `g_tap_btn_req`.
 * -1 = nic nezada. `g_shot_view_done` je pocitadlo (ne priznak), aby UartTask
 * poznal DOKONCENI konkretniho pozadavku i kdyby dve po sobe jdouci cisla
 * okna vysla se stejnym `s_view` (coz se u ~50 ruznych cisel nestane, ale
 * pocitadlo je zadarmo a je to odolnejsi nez 0/1 priznak). */
volatile int16_t g_shot_view_req  = -1;
volatile uint32_t g_shot_view_done = 0;
/* F-0303: okno, ktere se pri poslednim pozadavku SKUTECNE vykreslilo (`s_view` po render_view); zapisuje UiTask PRED
 * `g_shot_view_done++`, cte UART `view` (cislo bez vlastniho vykresleni = hlavni obrazovka, 13 = menu 12). -1 = zatim nic. */
volatile int16_t g_shot_view_got  = -1;
/* 1 = bezi mereni chybovosti I2C4 podle taktu (UART `i2cspeed`). Po tu dobu se
 * sbernice NESMI dotknout nikdo jiny: UiTask preskoci cteni dotyku i zapis jasu
 * a SensorsTask cteni TMP117 0x48. Bez toho by (a) cizi transakce pri rozhozenem
 * taktu kontaminovaly vysledek a (b) neuspesna cteni s plnym timeoutem POD mutexem
 * vyhladovela UiTask — presne to se stalo 2026-09-10, kdy black-box zaznamenal
 * `stall:UiTask`. */
volatile uint8_t g_i2c4_sweep = 0;

/* Naformatovany kmitocet z FPGA (FpgaTask zapise, UiTask vykresli) */
volatile char    g_freq_text[48] = "----------,-----Hz";
volatile char    g_freq_info[64] = "";                 /* vedlejsi udaje (gate/edges/ch) */
volatile uint8_t g_freq_dirty = 1;
volatile uint8_t g_freq_stale = 0;                     /* 1 = FPGA SIGNAL_LOST flag nebo mrtvy link -> UI ztlumi, alarm pipne */
/* Numericky vybrany zdroj (/4 nebo /16) pro headline + statistiky (#1). FpgaTask
 * plni vedle g_freq_text; screen_main je cte misto simulace freq_step(). */
volatile uint64_t g_freq_x100000 = 0;                  /* kmitocet × 1e5 (delicka uz zahrnuta) */
volatile uint32_t g_freq_seq = 0;                      /* SEQUENCE posledniho platneho ramce (kadence vzorku) */
volatile uint8_t  g_freq_valid = 0;                    /* 1 = platne mereni (CRC+VALID+FRESH, ne SIGNAL_LOST) */
/* Surova reciproka dvojice pro HI-RES dopocet headline (f = edges × 4 × 1e9 / gate_ns).
 * Da vic desetin nez zaokrouhlene `x100000`; plati JEN pro vetev /4 (viz g_freq_hires). */
volatile uint64_t g_freq_edges = 0;                    /* pocet period v okne (pin28 = /4) */
volatile uint64_t g_freq_gate_ns = 0;                  /* skutecna delka okna [ns] (zobrazeni) */
volatile uint64_t g_freq_gate_ps = 0;                  /* PRESNA delka okna [ps] (vsechny vypocty) */
volatile uint8_t  g_freq_chan  = 0;                    /* kanal posledniho prijateho mereni (FW >= 0x041E) */
volatile uint8_t  g_freq_regr  = 0;                    /* 1 = posledni mereni pouzilo regresi (fpga_meas_t.regr_used) */
volatile uint8_t  g_freq_hires = 0;                    /* 1 = zobrazeny zdroj je /4 a edges/gate jsou pouzitelne */

/* Stav SPI + komunikace s FPGA (FpgaTask zapise, UiTask vykresli) */
volatile char    g_spi_text[64] = "SPI WAIT";
volatile uint8_t g_spi_ok    = 0;                      /* 1 = link ziva -> zelene */
volatile uint8_t g_spi_dirty = 1;

/* Si5356 reference (SensorsTask zapise z I2C1, diagnostika cte) */
volatile uint8_t g_si5356_status = 0;
volatile uint8_t g_si5356_ok     = 0;
volatile uint8_t g_si5356_sticky  = 0;   /* reg 247 latch (viz freertos_shared.h) */
volatile uint8_t g_si5356_clr_req = 0;

/* RTC cas (defaultTask zapise pres rtc_app_tick, UART/UI cte).
 * ⚠️ UI ctenari (UiTask: screen_main/rtc_time_date, app_gpsdo diag/gps) ctou BEZ
 * zamku — ZAMERNE: torn read je mozny jen v ~200ns okne zapisu 1x/s a projevi se
 * nejvyse 100ms kosmetickym glitchem casu (dalsi tick prekresli spravne). Zadna
 * korupce (ctenari kopiruji do lokalu + nulou ukoncuji). UART cesta cte pod
 * taskENTER_CRITICAL (tam vadi i jednorazovy vypis). */
volatile char    g_rtc_text[24]  = "---------- --:--:--";   /* presny tvar: [0..9]=datum [11..18]=cas */
volatile uint8_t g_rtc_synced    = 0;
/* Lokalni cas dle zvolene zony (rtc_app_tick aplikuje g_tz_offset_h na UTC,
 * vc. prehoupnuti data). Hlavni obrazovka + screensaver; GPS okno/diag = UTC. */
volatile char    g_rtc_text_local[24] = "---------- --:--:--";

/* Sitova konfigurace — vychozi: DHCP zapnuty, staticke hodnoty jen jako rozumny
 * vychozi bod, kdyby ho uzivatel vypnul. Viz freertos_shared.h. */
volatile uint8_t  g_net_dhcp = 1u;
volatile uint32_t g_net_ip   = 0xC0A80164u;   /* 192.168.1.100 */
volatile uint32_t g_net_mask = 0xFFFFFF00u;   /* 255.255.255.0 */
volatile uint32_t g_net_gw   = 0xC0A80101u;   /* 192.168.1.1 */
volatile char    g_tz_label[8]   = "UTC";   /* "UTC" / "UTC+2" / "CET" / "CEST" (pise rtc_app_tick) */
volatile int8_t  g_tz_offset_h   = 0;       /* rucni posun od UTC [h], -12..+14, persist BKP_DR6 */
volatile uint8_t g_tz_auto       = 0;       /* 1 = AUTO CET/CEST (EU pravidlo), persist BKP_DR6 bit7 */

/* Ulozene UI nastaveni (persist v BKP_DR1): default = {FREQ, CH B, GATE 1s, RUN}
 * = bit1(chan=1) | bit2(gate=1) | bit4(run=1) = 0x16. MX_RTC_Init ho prepise
 * z BKP, pokud tam je platny magic (warm reset s drzenou backup domenou). */
volatile uint8_t g_ui_cfg        = 0xD8;   /* format v2 + IPC_UICFG_GT (ipc_shared.h): mode 0, kanal A, hradlo idx 2 = 0,25 s, RUN */
volatile uint8_t g_ui_cfg_dirty  = 0;

/* Systemove nastaveni (jas + mute + auto-dim), persist v BKP_DR2. MX_RTC_Init prepise z BKP. */
volatile uint8_t g_brightness    = 200;   /* backlight PWM (ATTINY) */
volatile uint8_t g_display_init_step = 0; /* 0 = bring-up displeje OK, jinak BOOTLED_STEP_* */
/* Ulozeny vysledek self-survey (persist syscfg flash; viz freertos_shared.h). */
volatile uint8_t  g_survey_valid  = 0;
volatile uint32_t g_survey_n      = 0;
volatile double   g_survey_lat = 0.0, g_survey_lon = 0.0;
volatile float    g_survey_alt = 0.0f, g_survey_spread = 0.0f;
volatile uint8_t g_sound_muted   = 0;     /* 0 = zvuk zapnut */
volatile uint8_t g_autodim_en    = 1;     /* 1 = auto-dim po necinnosti zapnut */
volatile uint16_t g_autodim_sec  = 300;   /* prodleva auto-dim [s] = 5 min default (preset 15..600) */
volatile uint8_t g_theme_idx     = 0;     /* schema 0..4 = tmave(def)/svetle/stredni/obrys/kontrast (UI_THEME_*) */
volatile uint8_t g_lang_en       = 0;     /* 0 = cesky (default) */
volatile uint8_t g_anim_enabled  = 1;     /* 1 = animace zapnute (default), persist BKP_DR6 bit8 */
volatile uint16_t g_fx_enabled   = FX_ALL;  /* bitmaska grafickych efektu (okno Animace->EFEKTY),
                                             * persist JEN v syscfg flash blobu (viz freertos_shared.h) */
volatile uint8_t g_sys_cfg_dirty = 0;
volatile uint8_t g_reboot_req    = 0;     /* Menu->Restart -> defaultTask udela NVIC_SystemReset */
/* 1 = pri bootu byla platna syscfg BKP (warm reset, BKP prezila) -> syscfg_load
 * NEpretahne z flash (BKP je nejnovejsi). 0 = studeny start (BKP smazana
 * power-cyclem) -> flash je autoritativni. Nastavuje MX_RTC_Init (DR2 magic). */
volatile uint8_t g_syscfg_bkp_valid = 0;

/* Diagnostika resetu: RCC->RSR zachycene v main.c; crash black-box z BKP (rtc.c);
 * vysledek boot selftestu (defaultTask). Health okno + UART je zobrazuji. */
volatile uint32_t g_reset_rsr    = 0;
volatile char     g_reset_text[12] = "---";
volatile uint8_t  g_reset_bad    = 0;
volatile uint8_t  g_cm4_absent   = 0;  /* 1 = CM4 (D2) nenabehl pri bootu -> bezime degradovane, viz main.c */
volatile uint8_t  g_cm4_alive    = 0;  /* 1 = CM4 heartbeat v IPC roste (defaultTask z ipc_cm4_alive) */
volatile uint16_t g_rtc_set_y = 0;   /* rucni nastaveni RTC (SCPI) — viz freertos_shared.h */
volatile uint8_t  g_rtc_set_mo = 0, g_rtc_set_d = 0;
volatile uint8_t  g_rtc_set_h = 0, g_rtc_set_mi = 0, g_rtc_set_s = 0;
volatile uint8_t  g_rtc_set_pend = 0;
volatile uint8_t  g_ui_cfg_req      = 0;  /* SCPI -> UiTask: pozadovany stav mereni */
volatile uint8_t  g_ui_cfg_req_pend = 0;  /* 1 = ceka na aplikaci (viz freertos_shared.h) */
volatile uint8_t  g_cm4_cpu_pct  = 0;  /* CM4 vlastni zatez [%] z IPC heartbeatu -> header "CM4:xx%" */
volatile uint8_t  g_cm4_net_up   = 0;  /* 1 = ETH link UP (z CM4 pres IPC v5, F1); 0 = down/bez CM4 */
volatile uint8_t  g_cm4_eth_ok   = 0;  /* 1 = HAL_ETH_Init na CM4 proslo (IPC v6, F3) */
volatile uint32_t g_cm4_phy_id   = 0;  /* PHY ID precteny CM4 pres MDIO (0x0007C131 = LAN8742A) */
volatile uint8_t  g_cm4_ipc_ver  = 0;  /* IPC_VERSION obrazu CM4; != IPC_VERSION => nesoulad bank */
/* ── Vzdaleny pristup (WEB_UI_PLAN W0). Autentizace pro web; TCP 5025 ma jen vypinac.
 * ⚠️ `g_web_ctrl_en` je hlavni vypinac OVLADANI (ne cteni): zapis muze zkazit
 * bezici mereni, takze musi jit vypnout bez ohledu na heslo. Vychozi VYPNUTO.
 * Hodnoty: 0 = zakazano, 1 = povoleno + heslo (web), 2 = povoleno BEZ hesla (F-0315,
 * okno PRISTUP; opetovne POVOLIT vraci 1). Web navic vzdy chce hlavicku X-GPSDO (F-0316).
 * ⚠️ Heslo se generuje na pristroji a jen se ZOBRAZI (okno PRISTUP) — pristroj
 * nema klavesnici, takze zadavani po znacich by bylo trapeni. */
volatile uint8_t  g_web_ctrl_en = 0;
volatile char     g_web_user[16] = "admin";
volatile char     g_web_pass[20] = "";     /* prazdne = jeste nevygenerovano */
/* F-0309: skutecna nahoda pro generovani hesla. Modul HAL RNG neni zapnuty
 * (HAL_RNG_MODULE_ENABLED), proto primo registry. Jadro RNG bere HSI48 (vychozi
 * RNGSEL), ten se zapne zde. Vraci 1 = *out je platne slovo z HW RNG, 0 = RNG
 * neodpovedel / hlasi chybu seed (volajici pouzije zalozni michani).
 * Volat jen z jednoho tasku (UiTask, tlacitko v okne PRISTUP) — bez zamku. */
int sys_rng_u32(uint32_t *out)
{
    RCC->CR |= RCC_CR_HSI48ON;
    for (uint32_t i = 0; i < 200000u && !(RCC->CR & RCC_CR_HSI48RDY); i++) { }
    if (!(RCC->CR & RCC_CR_HSI48RDY)) return 0;
    RCC->AHB2ENR |= RCC_AHB2ENR_RNGEN;
    (void)RCC->AHB2ENR;                       /* zpozdeni po zapnuti hodin */
    if (!(RNG->CR & RNG_CR_RNGEN)) RNG->CR |= RNG_CR_RNGEN;
    uint32_t skip = 0u;
    for (uint32_t i = 0; i < 200000u; i++) {
        uint32_t sr = RNG->SR;
        if (sr & (RNG_SR_SEIS | RNG_SR_CEIS)) {   /* chyba seedu/hodin: vycisti a zkus znovu */
            RNG->SR = 0u;
            /* F-0332: po chybe seedu se jadro restartuje (RNGEN 0 -> 1) a prvnich 12 slov se zahodi -- referencni
             * manualy rodiny uvadeji jedno nebo druhe podle revize RNG, deje se oboji. Bez toho mohl SECS zustat,
             * DRDY uz neprisel a heslo potichu vzniklo ze zalozniho xorshiftu. ⬜ chybovou vetev nejde na desce vyvolat. */
            if (sr & RNG_SR_SEIS) { RNG->CR &= ~RNG_CR_RNGEN; RNG->CR |= RNG_CR_RNGEN; skip = 12u; }
            continue;
        }
        if (sr & RNG_SR_DRDY) {
            const uint32_t v = RNG->DR;
            if (skip) { skip--; continue; }
            *out = v; return 1;
        }
    }
    return 0;
}
volatile uint32_t g_cm4_stall_count = 0;  /* pocet hran CM4 alive->dead (stall:CM4, defaultTask) */
volatile char     g_crash_text[16] = "";

/**
  ******************************************************************************
  * @file    gpio_guard.c
  * @brief   Hlida a opravuje konfiguraci KRITICKYCH pinu na GPIOG.
  *
  * 🔴 PROC TOHLE EXISTUJE (2026-09-06, oboji zmereno na HW sondou):
  *   - `PG8` = `FMC_SDCLK` mel `MODER` = 11 (ANALOG), zatimco `AFR` mel spravne
  *     AF12 -> SDRAM nedostavala hodiny, cetla same nuly -> CERNY DISPLEJ,
  *     `membench` 10,5 M chybnych bitu, `sdramlog` sam vypnuty (STATUS #196).
  *   - `PG11` = `ETH_TX_EN` mel `MODER` = AF, ale `AFR` nibble = 0 misto AF11
  *     -> MAC data odeslal, DMA deskriptor se dokoncil bez chyby, ale PHY nikdy
  *     nedostal povoleni vysilat, takze na drat nesel ani jeden ramec ->
  *     deska nedostala IP z DHCP (STATUS #205). Overeno: po obnoveni AF11
  *     prisla adresa do 25 s a HTTP i ping zacaly odpovidat.
  *
  * 🔑 SPOLECNY JMENOVATEL: na `GPIOG` sahaji OBE JADRA
  *      CM7 — FMC (PG0,1,2,4,5,8,15), QUADSPI NCS (PG6), LED_1
  *      CM4 — ETH (PG11,13), LED_2 (PG7), ETH_RES (PG14), ETH_INT (PG12)
  *    a `HAL_GPIO_Init` dela nad `MODER`/`AFR`/`OSPEEDR`/`PUPDR` NEATOMICKE
  *    read-modify-write. Ztraceny zapis (jedno jadro precte registr, druhe ho
  *    mezitim zmeni, prvni zapise svou zastaralou kopii) presne odpovida obema
  *    nalezum: v obou pripadech se ztratila JEN JEDNA polozka (u PG8 `MODER`,
  *    u PG11 `AFR`), zatimco sousedni pin ve stejnem volani prezil.
  *
  * ⚠️ Tohle je OBRANA, ne odstraneni priciny. Spravne reseni je serializovat
  * konfiguraci sdilenych GPIO mezi jadry (HSEM), pripadne nedovolit druhemu
  * jadru na tentyz port sahat. Dokud to nebude, hlidac to opravi a hlavne
  * SPOCITA — `status` ukaze, kolikrat uz musel zasahnout, takze se pozna,
  * jestli k tomu dochazi jen pri startu, nebo porad.
  *
  * ⚠️ Hlidac zapisuje jen kdyz je hodnota SPATNE (zadny zbytecny provoz na
  * sbernici) a sam pouziva read-modify-write — muze tedy teoreticky prohrat
  * tentyz zavod. Nevadi: pri dalsim tiku to opravi znovu.
  ******************************************************************************
  */
/* Pocty zasahu — vystavene do `status`. */
volatile uint32_t g_gpio_guard_fix_sdclk;   /* PG8  FMC_SDCLK */
volatile uint32_t g_gpio_guard_fix_txen;    /* PG11 ETH_TX_EN */
volatile uint32_t g_gpio_guard_fix_total;

/* Kolikrat CSS ohlasil ztratu HSE. Nenulove = casova zakladna NEPLATI a vsechna
 * mereni od te chvile jsou bezcenna, i kdyz pristroj dal bezi (HW se prepnul na
 * HSI). ⚠️ Zapisuje `NMI_Handler`, proto `volatile` a bez zamku. */
volatile uint16_t g_css_fail;

/* Vysledek kontroly napajeni a hodin z bootu (`pwrclk_check()` v main.c).
 * 🔴 PROC to existuje (audit F-0001): `HAL_PWREx_ConfigSupply()` v
 * `SystemClock_Config()` se vola BEZ kontroly navratove hodnoty, pritom umi
 * po ~1 s vratit chybu (timeout ACTVOSRDY nebo SMPSEXTRDY). Kod pak tise
 * nastavi VOS0 a 480 MHz nad napajenim, ktere na to nemusi byt pripravene —
 * a projevi se to jako "obcas nenabehne" nebo nahodny HardFault.
 * Kontroluje se proto DOSAZENY STAV registru, ne navratova hodnota: rekne
 * pravdu i tehdy, kdyz HAL vratil HAL_OK, ale VOS0 stejne nesedlo.
 * ⚠️ Jen cteni registru, zadny zapis — na bezici konfiguraci nesaha. */
/* Kompenzacni cela I/O + CSI, ktery ji napaji (main.c USER CODE SysInit).
 * 1 = nabehlo. Cte `status`. Cela dorovnava budici silu rychlych I/O (FMC)
 * proti rozptylu VDD/procesu/teploty — bez ni se data na externi sbernici
 * vzorkuji na hrane okna. */
/* Kolikrat se nepodarilo nastavit TMP117 na 500ms cyklus (audit F-0022).
 * Nenulove = cidlo meri jinou kadenci, nez se predpoklada. Cte `status`. */
/* Kolikrat se `flightrec_dump` neprovedl, protoze nedostal QSPI mutex (F-0018).
 * Z hooku pretečeni stacku je to VZDY (bezi v PendSV). Cte `status`. */
volatile uint16_t g_flightrec_lost;
volatile uint16_t g_flightrec_staged;

volatile uint16_t g_tmp117_cfg_fail;

volatile uint8_t  g_csi_ready;
volatile uint8_t  g_iocomp_ready;
volatile uint8_t  g_vrefbuf_boot_ok;
volatile uint8_t  g_vrefbuf_retry;
volatile uint32_t g_vref_bad_n;
volatile uint16_t g_vref_bad_mv;

volatile uint8_t  g_pwrclk_bad;        /* bitmaska PWRCLK_BAD_*, 0 = vse sedi */
volatile uint32_t g_pwrclk_sysclk_hz;  /* skutecny SYSCLK dle RCC registru */
volatile uint32_t g_pwrclk_hclk_hz;    /* skutecny HCLK (AXI) */
volatile uint8_t  g_pwrclk_wrhighfreq; /* FLASH_ACR.WRHIGHFREQ [5:4] — mereni k F-0006 */

/* ── Pozadavky na BLOKUJICI operace nad QSPI (obsluhuje UartTask) ───────────
 * 🔴 PROC: `datalog_init()` (sken hlavy pres desetitisice zaznamu) a
 * `errlog_erase()` (64 sektoru = jednotky SEKUND) se puvodne volaly PRIMO
 * z dotykove obsluhy, tedy v **UiTasku** — a ten kresli a ma watchdog
 * heartbeat s limitem 2,5 s. Projev: tlacitko vypada mrtve („po stisku se nic
 * nestane"), v horsim pripade IWDG reset.
 * Reseni je projektovy vzor request/pend: dotyk jen nastavi pozadavek a praci
 * udela **UartTask**, ktery watchdog nehlida (stejne jako `g_membench_req`
 * nebo `g_sd_req`).
 * ⚠️ `calib_save()` v teto tride ZUSTAVA zamerne: je to JEDEN sektor
 * (50-400 ms, ne sekundy) a okno Kalibrace potrebuje jeho vysledek hned, aby
 * mohlo ohlasit ULOZENO/CHYBA. Prevod na asynchronni by zmenil chovani UI. */
volatile uint8_t g_datalog_store_req  = 0xFFu;   /* 0xFF = nic, jinak nove uloziste */
volatile uint16_t g_datalog_period_req;          /* 0 = nic, jinak nova perioda [s] */
volatile uint8_t g_errlog_erase_req;             /* 1 = smazat cely errlog */
volatile uint8_t g_qspi_req_busy;                /* 1 = UartTask prave pracuje (pro UI) */

/* Kontrolovane piny. AF se overuje jen kdyz pin MA byt v AF rezimu. */
#define PIN_SDCLK   8u
#define PIN_TXEN    11u
#define PIN_TXD0    13u

#define GG_MODE_AF  2u   /* MODER: 10 = alternate function (vlastni jmeno, MODE_AF koliduje s HAL) */          /* MODER: 10 = alternate function */
#define AF_FMC      12u
#define AF_ETH      11u

/* Vrati 1 kdyz musel opravit. */
/* ── Hlidane piny ──────────────────────────────────────────────────────────
 * 🔴 ROZSIRENO 2026-09-08 z GPIOG na VSECHNY ctyri porty, kde lezi ETH.
 * Puvodni hlidac koukal jen na GPIOG (PG8 FMC_SDCLK, PG11 TX_EN, PG13 TXD0),
 * protoze prave tam se dve vady nasly — a to bylo poruseni vlastniho pravidla
 * „prohledej celou TRIDU" (SKILL §6l). RMII rozhrani je totiz rozprostrene
 * pres GPIOA/B/C/G a na KAZDEM z tech portu si CM7 neco konfiguruje sam:
 *   GPIOA: `encoder.c` bere PA8/PA9   -> ohrozeny PA1/PA2/PA7
 *   GPIOB: `fpga_freq_init` bere PB12, I2C1 PB8/9, USART1 PB14
 *          -> ohrozeny **PB13 (ETH_TXD1)**, ktery lezi presne mezi nimi
 *   GPIOC: `encoder.c` bere PC13      -> ohrozeny PC1/PC4/PC5
 * `HAL_GPIO_Init` dela nad MODER/AFR neatomicke read-modify-write, takze
 * ztraceny zapis jednoho jadra tise vrati cizi pin (SKILL §6n).
 * ⚠️ Ztrata AF na TXD1 je obzvlast zakerna: PHY vyjedna link (autonegotiace
 * bezi mezi PHY a switchem, MAC do ni nemluvi), takze `status` hlasi
 * „UP 100 Mbit full" a pritom neprojde ani jeden ramec -> „ceka na DHCP".
 * ⚠️ Vsechny ETH piny jsou na H7 v AF11, FMC v AF12.
 * ⚠️ Novy pin sdileneho portu patri SEM, ne do vlastni kontroly. */
static const struct {
    GPIO_TypeDef *port;
    uint8_t       pin;
    uint8_t       af;
    const char   *name;
} GG_PINS[] = {
    { GPIOG,  8u, 12u, "SDCLK"  },
    { GPIOG, 11u, 11u, "TX_EN"  },
    { GPIOG, 13u, 11u, "TXD0"   },
    { GPIOB, 13u, 11u, "TXD1"   },
    { GPIOA,  1u, 11u, "REFCLK" },
    { GPIOA,  2u, 11u, "MDIO"   },
    { GPIOA,  7u, 11u, "CRSDV"  },
    { GPIOC,  1u, 11u, "MDC"    },
    { GPIOC,  4u, 11u, "RXD0"   },
    { GPIOC,  5u, 11u, "RXD1"   },
};
#define GG_PIN_N ((uint32_t)(sizeof GG_PINS / sizeof GG_PINS[0]))

/* Kolikrat se KTERY pin musel opravit — bez rozpadu po pinech by neslo poznat,
 * jestli zavod postihuje jeden pin, nebo cely port. */
volatile uint16_t g_gpio_guard_fix_pin[GG_PIN_N];
uint32_t    gpio_guard_pin_count(void)        { return GG_PIN_N; }
const char *gpio_guard_pin_name(uint32_t i)   { return (i < GG_PIN_N) ? GG_PINS[i].name : "?"; }

static int check_pin(GPIO_TypeDef *port, uint32_t pin, uint32_t want_af)
{
    uint32_t mshift = pin * 2u;
    uint32_t areg   = pin >> 3u;             /* 0 = piny 0-7, 1 = piny 8-15 */
    uint32_t ashift = (pin & 7u) * 4u;

    uint32_t moder = port->MODER;
    uint32_t afr   = port->AFR[areg];
    int bad = 0;

    if (((moder >> mshift) & 3u) != GG_MODE_AF) bad = 1;
    if (((afr   >> ashift) & 0xFu) != want_af) bad = 1;
    if (!bad) return 0;

    /* Poradi jako v `HAL_GPIO_Init`: nejdriv AF, pak teprve MODER — jinak by
     * pin na okamzik jel v alternativni funkci s CHYBNYM mapovanim. */
    afr &= ~(0xFu << ashift);
    afr |=  (want_af << ashift);
    port->AFR[areg] = afr;

    moder &= ~(3u << mshift);
    moder |=  (GG_MODE_AF << mshift);
    port->MODER = moder;

    return 1;
}

/* ── HSEM 1: serializace konfigurace SDILENYCH GPIO (#208) ──────────────────
 * 🔴 PRICINA, kterou to resi: `HAL_GPIO_Init` dela nad `MODER`/`AFR`/`OTYPER`
 * **neatomicke read-modify-write**. Kdyz stejny port konfiguruji obe jadra,
 * ztraceny zapis tise vrati cizi pin — a stalo se to uz trikrat: PG8
 * (cerny displej), PG11 (deska bez IP) a nejspis PB13 (link UP, ale DHCP nic).
 * `gpio_guard_tick()` vadu jen OPRAVUJE; tenhle zamek ji ma nedopustit.
 *
 * ⚠️ BEST-EFFORT, ZAMERNE. Ceka se omezene a pri neuspechu se pokracuje BEZ
 * zamku — deadlock pri bootu by byl horsi nez zavod, ktery navic hlidac
 * zachyti. Zamek tedy okno zuzuje, negarantuje.
 * ⚠️ HSEM 0 uz pouziva bootovaci gate CM7<->CM4, proto ID 1.
 * ⚠️ Nepokryva to, co konfiguruji GENEROVANE `MX_*_Init` na CM7 (jsou mimo
 * USER CODE, takze je nelze regen-safe obalit) — tam zustava hlidac. */
#define GPIO_HSEM_ID 1u

void gpio_cfg_lock(void)
{
    for (uint32_t i = 0; i < 50000u; i++) {          /* ~jednotky ms, bez blokovani */
        if (HAL_HSEM_FastTake(GPIO_HSEM_ID) == HAL_OK) return;
    }
    /* nezdarilo se -> jedeme dal, hlidac je zachytna sit */
}

void gpio_cfg_unlock(void)
{
    HAL_HSEM_Release(GPIO_HSEM_ID, 0);
}

void gpio_guard_tick(void)
{
    gpio_cfg_lock();
    for (uint32_t i = 0; i < GG_PIN_N; i++) {
        if (!check_pin(GG_PINS[i].port, GG_PINS[i].pin, GG_PINS[i].af)) continue;

        if (g_gpio_guard_fix_pin[i] < 0xFFFFu) g_gpio_guard_fix_pin[i]++;
        g_gpio_guard_fix_total++;
        /* Puvodni dve pocitadla zustavaji, aby se `status` a historie nerozesly. */
        if (i == 0u) g_gpio_guard_fix_sdclk++;
        else         g_gpio_guard_fix_txen++;

        /* Do TRVALE historie — z jednoho behu se nepozna, jestli cetnost roste,
         * a prave to je otazka, kterou #208 potrebuje. */
        (void)errlog_put(ERRLOG_K_GPIO, (uint8_t)i, g_gpio_guard_fix_total,
                         GG_PINS[i].pin, GG_PINS[i].name);
    }
    gpio_cfg_unlock();
}

/* ── Kanarek v ITCM: hlidac zapisu pres nulovy ukazatel (popis v itcm_guard.h) ── */
#define ITCM_GUARD_WORDS  (64u * 1024u / 4u)

/* volatile: prekladac nesmi z konstanty 0 odvodit nulovy ukazatel. Pristup pres nej je v C
 * nedefinovany a GCC by ho smel nahradit instrukci `udf` (pad) nebo ho vypustit. */
static volatile uintptr_t s_itcm_base = D1_ITCMRAM_BASE;
static uint8_t  s_itcm_state;          /* ITCM_GUARD_* */
static volatile uint8_t s_itcm_test;   /* 1 = pristi nalez vyrobil `itcm test` (UartTask) */
static uint32_t s_itcm_last_ms;

volatile uint32_t g_itcm_hits;
volatile uint32_t g_itcm_words;
volatile uint32_t g_itcm_first_addr;
volatile uint32_t g_itcm_first_val;
volatile uint32_t g_itcm_first_up_s;
volatile uint32_t g_itcm_last_addr;
volatile uint32_t g_itcm_last_up_s;

/* Vzor zavisly na adrese: zapis libovolne konstanty (0, 0xFFFFFFFF, ukazatel) se od nej skoro jiste
 * lisi. Slovo 0 ma hodnotu 0x5A5AC3A5, takze je videt i zapis nuly na adresu 0. */
static inline uint32_t itcm_pat(uint32_t i) { return 0x5A5AC3A5u ^ (i * 0x9E3779B1u); }

uint8_t itcm_guard_state(void) { return s_itcm_state; }

void itcm_guard_init(void)
{
    volatile uint32_t *p = (volatile uint32_t *)s_itcm_base;
    if ((SCB->ITCMCR & SCB_ITCMCR_EN_Msk) == 0u) { s_itcm_state = ITCM_GUARD_FAIL; return; }
    for (uint32_t i = 0; i < ITCM_GUARD_WORDS; i++) p[i] = itcm_pat(i);
    __DSB();
    for (uint32_t i = 0; i < ITCM_GUARD_WORDS; i++) {
        if (p[i] != itcm_pat(i)) { s_itcm_state = ITCM_GUARD_FAIL; return; }
    }
    s_itcm_last_ms = HAL_GetTick();
    s_itcm_state = ITCM_GUARD_ON;
}

void itcm_guard_tick(void)
{
    if (s_itcm_state != ITCM_GUARD_ON) return;
    uint32_t now = HAL_GetTick();
    if ((uint32_t)(now - s_itcm_last_ms) < 1000u) return;
    s_itcm_last_ms = now;

    volatile uint32_t *p = (volatile uint32_t *)s_itcm_base;
    uint32_t bad = 0, lo = 0, val = 0;
    for (uint32_t i = 0; i < ITCM_GUARD_WORDS; i++) {
        uint32_t v = p[i], w = itcm_pat(i);
        if (v == w) continue;
        if (bad == 0u) { lo = i * 4u; val = v; }
        bad++;
        p[i] = w;                      /* obnovit, aby byl videt i pristi zapis */
    }
    if (bad == 0u) return;

    uint32_t up = now / 1000u;
    g_itcm_words += bad;
    if (g_itcm_hits == 0u) { g_itcm_first_addr = lo; g_itcm_first_val = val; g_itcm_first_up_s = up; }
    g_itcm_last_addr = lo;
    g_itcm_last_up_s = up;
    g_itcm_hits++;
    /* Do TRVALE historie: zapis pres NULL muze predchazet padu, po resetu by RAM citac zmizel. */
    (void)errlog_put(ERRLOG_K_ITCM, (uint8_t)(bad > 255u ? 255u : bad), lo, val,
                     s_itcm_test ? "TEST" : "NULL");
    s_itcm_test = 0u;
}

void itcm_guard_inject(void)
{
    s_itcm_test = 1u;
    *(volatile uint32_t *)(s_itcm_base + 4u) = 0xDEADBEEFu;   /* = ((struct x *)NULL)->pole na offsetu 4 */
}

void itcm_guard_print(void)
{
    switch (s_itcm_state) {
    case ITCM_GUARD_ON:
        if (g_itcm_hits == 0u) {
            /* Vypisovat i nulu: ticho by znamenalo "nevim", tohle "zkontrolovano a cisto". */
            printf("ITCM KANAREK: 0 zapisu pres nulovy ukazatel (hlida 64 kB od adresy 0, 1x/s)\n");
        } else {
            printf("ITCM KANAREK: %lu zapisu, %lu slov <== zapis pres nulovy ukazatel\n",
                   (unsigned long)g_itcm_hits, (unsigned long)g_itcm_words);
            printf("    prvni 0x%04lX = 0x%08lX v %lu s, posledni 0x%04lX v %lu s (uptime)\n",
                   (unsigned long)g_itcm_first_addr, (unsigned long)g_itcm_first_val,
                   (unsigned long)g_itcm_first_up_s, (unsigned long)g_itcm_last_addr,
                   (unsigned long)g_itcm_last_up_s);
        }
        break;
    case ITCM_GUARD_FAIL:
        printf("ITCM KANAREK: NEHLIDA - ITCM vypnuta nebo se vzor neprecetl (ITCMCR=0x%08lX)\n",
               (unsigned long)SCB->ITCMCR);
        break;
    default:
        printf("ITCM KANAREK: jeste nezapnut\n");
        break;
    }
}

volatile uint32_t g_crash_pc   = 0;   /* stacknute PC (HF/MemMan/BusFlt/UsgFlt), 0 = ramec necitelny */
volatile uint32_t g_crash_cfsr = 0;   /* SCB->CFSR z posledniho HardFaultu */
volatile uint32_t g_crash_bfar = 0;   /* SCB->MMFAR/BFAR = adresa, ktera fault zpusobila */
volatile uint32_t g_crash_lr   = 0;   /* stacknute LR = odkud se skocilo (caller) */
volatile uint32_t g_crash_hfsr = 0;   /* SCB->HFSR (VECTTBL/FORCED/DEBUGEVT) */
volatile uint8_t  g_selftest_res = 0;
volatile uint8_t  g_selftest_detail[SELFTEST_N] = {0};  /* per-test 0=--- 1=PASS 2=FAIL (poradi viz freertos_shared.h) */

/* Pure-logic unit testy (zadny HW). Boot (defaultTask) + UART "selftest" +
 * okno Selftest (UiTask, tlacitko SPUSTIT). Nastavi g_selftest_res (souhrn) +
 * g_selftest_detail[] (per-test, okno Selftest).
 *
 * ⚠️ NENI REENTRANTNI (2026-08-12): nektere testy drzi velke buffery jako
 * `static`, aby nepretekly stack malych tasku — `gps_selftest` (gsv_state_t +
 * gps_sat_t[24]) a `scpi_selftest` (2x scpi_src_t), stejne jako odjakziva
 * `ipc_selftest`. Bez toho `gps_selftest` protrhl stack defaultTasku a prepsal
 * FreeRTOS heap (viz #10). Puvodni komentar tvrdil "zadny sdileny stav" — to uz
 * neplati, takze souběh TRI volajicich musi hlidat tenhle zamek.
 * Souběžne volani se neceka: vrati posledni znamy vysledek (testy trvaji ~ms,
 * kolize je stejne teoreticka a blokovat UiTask by bylo horsi).
 *
 * ⚠️ VOLAT AZ ZA BEZICIM SCHEDULEREM. Vsechna tri volani to splnuji
 * (StartDefaultTask, UartTask "selftest", UiTask SPUSTIT). Pred
 * vTaskStartScheduler ma port `uxCriticalNesting` inicializovane na
 * 0xaaaaaaaa, takze by ho `taskEXIT_CRITICAL()` snizil na nenulu a
 * prerusen by uz NIKDY nepovolil -> HAL_Delay/SysTick by zamrzly.
 * (Scheduler ho pri startu nuluje, proto je za nim par enter/exit v poradku.) */
int run_selftests(void)
{
  static volatile uint8_t s_running;
  taskENTER_CRITICAL();
  if (s_running) { taskEXIT_CRITICAL(); return g_selftest_res == 1; }
  s_running = 1;
  taskEXIT_CRITICAL();

  uint8_t r[SELFTEST_N];
  r[0] = fpga_freq_crc_selftest()    ? 1 : 2;
  r[1] = fpga_freq_select_selftest() ? 1 : 2;
  r[2] = gps_selftest()              ? 1 : 2;
  r[3] = screen_main_selftest()      ? 1 : 2;
  r[4] = app_gpsdo_selftest()        ? 1 : 2;
  r[5] = rtc_selftest()              ? 1 : 2;   /* kalendar (tz prehoupnuti) + EU DST hranice */
  r[6] = datalog_selftest()          ? 1 : 2;   /* serializace 32B zaznamu + CRC + kalendar->unix */
  r[7] = meas_math_selftest()        ? 1 : 2;   /* Math Mx+B + NULL + limit pass/fail vektory (#43/#44) */
  r[8] = setup_selftest()            ? 1 : 2;   /* sanitizace slotu sestavy (clamp jas/dim/zona/M) */
  r[9] = autocal_selftest()          ? 1 : 2;   /* verdikt self-checku (PASS/WARN/FAIL pasma) */
  r[10] = mp_selftest()              ? 1 : 2;   /* prezentace: perioda/nominal/jednotky/statistika/TFOM (#67) */
  r[11] = scpi_selftest()            ? 1 : 2;   /* SCPI parser: case/kratka-dlouha forma/hierarchie (#25) */
  r[12] = ipc_selftest()             ? 1 : 2;   /* IPC seqlock parita + cmd/resp ring push/pop/wrap (#19/#20) */
  r[13] = membench_selftest()        ? 1 : 2;   /* generatory vzoru + pocitani chybnych bitu (okno PAMETI) */
  r[14] = pn_selftest()              ? 1 : 2;   /* FFT korektnost + PSD normalizace + L(f) prevod (#45) */
  r[15] = sdram_log_selftest()       ? 1 : 2;   /* indexovani ringu datove cache pred i po pretoceni */
  int pass = 0;
  for (int i = 0; i < SELFTEST_N; i++) { g_selftest_detail[i] = r[i]; if (r[i] == 1) pass++; }
  int ok = (pass == SELFTEST_N);
  g_selftest_res = ok ? 1 : 2;
  printf("SELFTEST: %d/%d %s\n", pass, SELFTEST_N, ok ? "PASS" : "FAIL");
  if (!ok) {
    /* Bez tohohle je napr. "13/14 FAIL" nedohledatelne — cislo indexu je mapa do
     * komentaru u r[] vyse i do okna Selftest (g_selftest_detail). */
    printf("  FAIL:");
    for (int i = 0; i < SELFTEST_N; i++) if (r[i] != 1) printf(" #%d", i);
    printf("\n");
    if (r[11] != 1)   /* SCPI je ~90 assertu v jedne navratove hodnote */
      printf("  SCPI: prvni chyba na scpi.c:%d\n", scpi_selftest_fail_line());
  }
  s_running = 0;                 /* ⚠️ uvolnit zamek — bez toho by se testy spustily JEN JEDNOU */
  return ok;
}

/* RTOS zdravi (UiTask zapise, diagnostika cte) */
volatile uint32_t g_rtos_heap_free = 0;
volatile uint32_t g_rtos_heap_min  = 0;
volatile uint32_t g_rtos_cpu_pct   = 0;
volatile uint32_t g_uptime_s       = 0;

/* Manualne vytvorene tasky (NEJSOU v .ioc): handle + attributes drzime v USER CODE,
 * jinak by je CubeMX regen smazal (osThreadNew jsou v USER CODE RTOS_THREADS). */
osThreadId_t UiTaskHandle;
const osThreadAttr_t UiTask_attributes = {
  .name = "UiTask",
  .stack_size = 2048 * 4,                /* 8 KB: render plne obrazovky (libprim/libui) se do 4 KB nevejde */
  .priority = (osPriority_t) osPriorityBelowNormal,
};
osThreadId_t FpgaTaskHandle;
const osThreadAttr_t FpgaTask_attributes = {
  .name = "FpgaTask",
  .stack_size = 768 * 4,                 /* 3072 B (v0.33.0, sluzba kalibrace TDC bezi z FpgaTasku); 2560 B od v0.30.4, 2048 B do v0.30.3; halda je od v0.30.3 48 kB */
  .priority = (osPriority_t) osPriorityNormal,
};
/* DacTask: dither DAC OCXO po 5 ms (STATUS #317, freertos_task_sensors.c). Nejvyssi priorita z taskow, ale
 * pracuje ~0,1 ms z kazdych 5 ms; mutex I2C1 bere s timeoutem 2 ms a pri selhani zapisu se tlumi. */
osThreadId_t DacTaskHandle;
const osThreadAttr_t DacTask_attributes = {
  .name = "DacTask",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityAboveNormal,
};
/* GpsRxQueue: USART1 RX (ISR) -> defaultTask drain. 2048 B ~= 2,1 s @ 9600.
 * 256 B (266 ms) nestacilo: pod zatezi se defaultTask zdrzi dele a bajty GPS se
 * zahazovaly (errlog "fronta GPS plna", brutal soak 2026-12-14, STATUS #413).
 * GPS NMEA parsujeme v idle defaultTask (NE vlastni task) — heap (15 KB) uz
 * nepojme 6. task; defaultTask stejne jen idloval. */
osMessageQueueId_t GpsRxQueueHandle;
const osMessageQueueAttr_t GpsRxQueue_attributes = {
  .name = "GpsRxQueue"
};
/* USER CODE END Variables */
/* Definitions for defaultTask */
osThreadId_t defaultTaskHandle;
const osThreadAttr_t defaultTask_attributes = {
  .name = "defaultTask",
  .stack_size = 896 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};
/* Definitions for UartTask */
osThreadId_t UartTaskHandle;
const osThreadAttr_t UartTask_attributes = {
  .name = "UartTask",
  .stack_size = 2048 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};
/* Definitions for I2C4Task */
osThreadId_t I2C4TaskHandle;
const osThreadAttr_t I2C4Task_attributes = {
  .name = "I2C4Task",
  .stack_size = 384 * 4,
  .priority = (osPriority_t) osPriorityLow,
};
/* Definitions for UartRxQueue */
osMessageQueueId_t UartRxQueueHandle;
const osMessageQueueAttr_t UartRxQueue_attributes = {
  .name = "UartRxQueue"
};

/* Private function prototypes -----------------------------------------------*/
/* USER CODE BEGIN FunctionPrototypes */
/* Manualne vytvorene tasky (NEJSOU v .ioc) — prototypy zde v USER CODE, aby je
 * regen nesmazal (driv byly v generovane sekci -> USB regen je odstranil). */
void StartUiTask(void *argument);
void StartFpgaTask(void *argument);
/* USER CODE END FunctionPrototypes */

void StartDefaultTask(void *argument);
void StartUartTask(void *argument);
void StartI2C4(void *argument);

extern void MX_USB_DEVICE_Init(void);
void MX_FREERTOS_Init(void); /* (MISRA C 2004 rule 8.1) */

/**
  * @brief  FreeRTOS initialization
  * @param  None
  * @retval None
  */
void MX_FREERTOS_Init(void) {
  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* USER CODE BEGIN RTOS_MUTEX */
  i2c4MutexHandle  = osMutexNew(NULL);   /* chrani I2C4 (TMP117 + touch + backlight) */
  i2c1MutexHandle  = osMutexNew(NULL);   /* chrani I2C1 (FPGA deska: TMP117 x2, ADS1115) */
  uartTxMutexHandle = osMutexNew(NULL);  /* serializuje printf/_write */
  qspiMutexHandle  = osMutexNew(NULL);   /* chrani W25Q (syscfg/calib/UART prikazy) */
  /* USER CODE END RTOS_MUTEX */

  /* USER CODE BEGIN RTOS_SEMAPHORES */
  /* USER CODE END RTOS_SEMAPHORES */

  /* USER CODE BEGIN RTOS_TIMERS */
  /* start timers, add new ones, ... */
  /* USER CODE END RTOS_TIMERS */

  /* Create the queue(s) */
  /* creation of UartRxQueue */
  UartRxQueueHandle = osMessageQueueNew (64, sizeof(uint8_t), &UartRxQueue_attributes);

  /* USER CODE BEGIN RTOS_QUEUES */
  GpsRxQueueHandle = osMessageQueueNew(2048, sizeof(uint8_t), &GpsRxQueue_attributes);
  /* USER CODE END RTOS_QUEUES */

  /* Create the thread(s) */
  /* creation of defaultTask */
  defaultTaskHandle = osThreadNew(StartDefaultTask, NULL, &defaultTask_attributes);

  /* creation of UartTask */
  UartTaskHandle = osThreadNew(StartUartTask, NULL, &UartTask_attributes);

  /* creation of I2C4Task */
  I2C4TaskHandle = osThreadNew(StartI2C4, NULL, &I2C4Task_attributes);

  /* USER CODE BEGIN RTOS_THREADS */
  UiTaskHandle = osThreadNew(StartUiTask, NULL, &UiTask_attributes);
  if (UiTaskHandle == NULL) {
    printf("[ERR] UiTask se nevytvoril - malo FreeRTOS heapu (configTOTAL_HEAP_SIZE)\n");
  }
  FpgaTaskHandle = osThreadNew(StartFpgaTask, NULL, &FpgaTask_attributes);
  if (FpgaTaskHandle == NULL) {
    printf("[ERR] FpgaTask se nevytvoril - malo FreeRTOS heapu\n");
  }
  DacTaskHandle = osThreadNew(DacTask_run, NULL, &DacTask_attributes);
  if (DacTaskHandle == NULL) {
    printf("[ERR] DacTask se nevytvoril - malo FreeRTOS heapu, dither DAC pojede jen 2 Hz v SensorsTasku\n");
  }
  /* GpsTask zrusen — GPS NMEA se drainuje v defaultTask (heap setreni). */
  /* USER CODE END RTOS_THREADS */

  /* USER CODE BEGIN RTOS_EVENTS */
  /* add events, ... */
  /* USER CODE END RTOS_EVENTS */

}

/* USER CODE BEGIN Header_StartDefaultTask */
/**
  * @brief  Function implementing the defaultTask thread.
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_StartDefaultTask */
void StartDefaultTask(void *argument)
{
  /* init code for USB_DEVICE */
  MX_USB_DEVICE_Init();
  /* USER CODE BEGIN StartDefaultTask */
  (void)argument;   /* signaturu urcuje CMSIS-RTOS; MUSI byt uvnitr USER CODE bloku,
                     * jinak by to CubeMX regen smazal a varovani se vratilo. */
  gps_init();   /* USART1 -> 9600 8N1 + nahodi RX IT (NEO-7M) */
  run_selftests();   /* boot selftest (pure-logic, ~ms); FAIL -> cerveny indikator v Health */
  /* Datalog az TADY (ne v main.c): potrebuje bezici scheduler kvuli qspiMutexHandle.
   * Na poradi vuci syscfg_load (UiTask) NEZALEZI — init jen najde pozici zapisu,
   * priznak zap/vyp nastavuje syscfg_load pozdeji pres datalog_set_enabled. */
  datalog_init();
  flightrec_init();            /* kontext pred resetem (#18) — po w25q_init */
  /* ⚠️ Poradi: `errlog_init` az po `w25q_init`, `errlog_boot_record` az po
   * `MX_RTC_Init` (ta dekoduje crash black-box do `g_crash_text` a v BKP ho
   * smaze) — jinak by se do trvale historie nedostala prave ta chyba, kvuli
   * ktere log vznikl. */
  errlog_init();
  errlog_boot_record();
  kron_init();          /* kronika (#504) a denik kalibraci (#505): jen najdou konec zaznamu */
  denik_init();
  itcm_guard_init();    /* kanarek v ITCM; az po errlog_init, nalez se zapisuje do zaznamniku */
  /* 🔑 Start dobehl az sem, takze pripadny predchozi `Error_Handler` uz neni
   * aktualni: vynuluj jeho priznak, aby pristi HAL chyba zase smela zkusit
   * restart. Bez toho by se resetovalo jen JEDNOU ZA ZIVOT desky (BKP prezije
   * reset) — nalez kritickeho auditu 2026-09-08.
   * ⚠️ `DBP` nejdriv (audit F-0107): kdyby byla zalohovana domena zamcena,
   * tenhle zapis by TISE propadl a logika „Error_Handler resetuje nejvys jednou
   * za pokus o start" by se zvrhla v „uz nikdy" — presne to, pred cim varuje
   * komentar vyse. Dnes `DBP` drzi odemcene `SystemClock_Config`, ale to je
   * generovany kod bez `USER CODE`, takze se na nej nespolehame. */
  PWR->CR1 |= PWR_CR1_DBP;
  RTC->BKP10R = 0u;
  ipc_init();   /* orazitkuj IPC snapshot v SRAM4 (magic/verze) — CM4 ho po bootu overi (#19/#20) */
  netsvc_init();   /* v34: TIM5 (1 MHz, sdileny s CM4 jako zdroj casu pro NTP) */
  /* Blok `cm4` vlastni CM4 a nuluje si ho SAMA (`ipc_cm4_init`) — `ipc_init` uz na
   * nej nesaha, jinak by jednorazovy zapis CM4 tise smazal (audit F-0017).
   * Vyjimka je jediny pripad, kdy je DOLOZENE, ze CM4 publikovat nebude: vyprsel
   * boot gate. Teprve tehdy smi CM7 blok vycistit — pri studenem startu bez CM4 by
   * v nem jinak zustalo nahodne smeti ze SRAM4. */
  if (g_cm4_absent) ipc_clear_cm4_block();
  /* Infinite loop */
  for(;;)
  {
    /* Drain GPS RX fronty (ISR -> GpsRxQueue) a krmeni NMEA parseru. Non-blocking
     * get; pri 9600 ~10 B/10 ms, fronta 2048 B pokryje zdrzeni smycky do ~2 s. */
    uint8_t gc;
    while (osMessageQueueGet(GpsRxQueueHandle, &gc, NULL, 0) == osOK) {
      gps_feed_char((char)gc);
    }
    gps_tick();       /* TP5 (1PPS do FPGA) znovu 1x/min — konfigurace zije jen v RAM modulu (F-0219) */
    gpsdo_tick();     /* smycka GPSDO: 1PPS z FPGA -> povel DAC OCXO (STATUS #305; DAC zapisuje SensorsTask) */
    rtc_app_tick();   /* sync RTC z GPS UTC + format g_rtc_text (throttle 1 Hz uvnitr) */
    rtc_save_uicfg_if_dirty();   /* persist UI nastaveni (mode/chan/gate/run) do BKP pri zmene */
    rtc_save_syscfg_if_dirty();  /* persist systemove nastaveni (jas/mute) do BKP pri zmene */
    syscfg_flash_tick();         /* zrcadlo nastaveni do W25Q flash (debounced, prezije power-cycle) */
    /* Konfigurace GPIOG se za behu ZTRACELA (PG8 = FMC_SDCLK -> cerny displej,
     * PG11 = ETH_TX_EN -> zadny odeslany ramec). Na port sahaji obe jadra
     * neatomickym read-modify-write; hlidac to opravi a spocita. Viz gpio_guard.c. */
    gpio_guard_tick();
    itcm_guard_tick();           /* kanarek v ITCM: zapis pres nulovy ukazatel (throttle 1 s uvnitr) */
    datalog_tick();              /* zaznam stability do W25Q DATA (throttle 10 s uvnitr) */
    tmach_service();             /* stroj casu: udalosti a prehled z kruhu segmentu (STATUS #473) */
    vliv_service();              /* vysetrovatel vlivu (STATUS #475) */
    kron_tick();                 /* hodinova kronika (vzorek po 10 s, zapis 1x za hodinu) */
    denik_tick();                /* denik kalibraci: zmena hodnoty -> zaznam (throttle 1 s) */
    errlog_tick();               /* vyliti RAM ringu chyb do W25Q ERRLOG (kratky QSPI timeout) */
    flightrec_tick();            /* flight recorder: 1x/s do RAM (do flash az pri poruse) */
    sd_export_tick();            /* SD: detekce karty + auto-unmount (LEVNY; mount/export = UartTask) */
    alarm_tick();     /* zvukovy alarm: hrana OK->SIGNAL_LOST / ztrata GPS locku (respektuje mute) */
    ipc_publish();    /* CM7 -> CM4 snapshot do SRAM4 (seqlock, event-driven uvnitr) (#19/#20) */
    netsvc_tick();    /* v34: kotva casu pro NTP, nastaveni sitovych sluzeb, radky z telnetu */
    ipc_service();    /* zpracuj pripadne prikazy z CM4 (cmd ring) */
    ipc_datalog_service();  /* v12: obsluz pripadny pozadavek CM4 na dlouhou historii z W25Q (#6) */
    ipc_errlog_service();   /* v17: obsluz pripadny pozadavek CM4 na trvaly zaznamnik chyb z W25Q */
    ipc_raw_service();      /* v26: obsluz pripadny pozadavek CM4 na surova mereni ze sdram_log (web /api/raw) */
    g_cm4_alive = (uint8_t)ipc_cm4_alive();   /* CM4 heartbeat liveness -> CPU blok "4:OK/--/off" */
    g_cm4_cpu_pct = g_cm4_alive ? (uint8_t)ipc_cm4_cpu_pct() : 0u;   /* -> header "CM4:xx%" */
    g_cm4_net_up  = g_cm4_alive ? (uint8_t)ipc_cm4_net(NULL, NULL, NULL) : 0u;  /* ETH link -> Health "NET:" (v5, F1) */
    {   /* ETH bring-up z CM4 -> Health "PHY:" (v6, F3). PHY ID cteny CM4 pres HAL/MDIO
         * je dukaz, ze ethernet obsluhuje CM4 (CM7 `eth` je jen bit-bang diagnostika). */
        uint32_t phy = 0;
        g_cm4_eth_ok = g_cm4_alive ? (uint8_t)ipc_cm4_eth(&phy) : 0u;
        g_cm4_phy_id = g_cm4_alive ? phy : 0u;
        /* Nesoulad IPC verzi bank (v6): CM4 pri neshode IGNORUJE snapshot, ale heartbeat
         * publikuje dal -> bez teto kontroly to vypada jako zdrava CM4 ("4:xx%"). */
        g_cm4_ipc_ver = g_cm4_alive ? ipc_cm4_ipc_version() : 0u;
    }
    /* stall:CM4 detekce — hrany heartbeatu. CM4 stall NEresetuje CM7 (NAVRH §11.4);
     * CM7 to jen pozoruje + loguje + pocita. NEsahá na crash black-box (ten je
     * "pricina posledniho resetu CM7"). Armuje se az po 1. ozivu.
     * ⚠️ OPRAVENO 2026-08-23: hlaska drive tvrdila „CM4 IWDG2 by se mel zotavit",
     * jenze `iwdg2_init()` je v CM4 `main.c` ZAKOMENTOVANY (IWDG2 ma reset scope
     * SYSTEM-WIDE, viz CLAUDE.md) — CM4 se tedy sama NEZOTAVI a zustane mrtva az
     * do resetu cele desky. Ta veta uzivatele uklidnovala, kdyz nemela. */
    {
      static uint8_t s_cm4_prev, s_cm4_ever;
      if (g_cm4_alive && !s_cm4_prev) {                 /* dead->alive */
        if (s_cm4_ever) printf("[CM4] obnoveno (IPC heartbeat opet roste)\n");
        s_cm4_ever = 1;
      } else if (!g_cm4_alive && s_cm4_prev && s_cm4_ever) {   /* alive->dead = stall */
        g_cm4_stall_count++;
        /* ⚠️ Tohle je JEDINA stopa po padu CM4, jakou dnes mame — CM4 ma
         * `HardFault_Handler` jako tichy `while(1)` a IWDG2 je zamerne vypnuty
         * (jeho reset scope je system-wide). Duvod padu se ztrati; do errlogu
         * jde aspon to, ZE a KDY k nemu doslo. Plne reseni = #226 (PC/CFSR
         * z CM4 pres IPC), coz chce bump IPC_VERSION. */
        (void)errlog_put(ERRLOG_K_NET, 1u, g_cm4_stall_count, 0u, "CM4");
        printf("[CM4] stall:CM4 — heartbeat zamrzl (%lu.). IWDG2 je VYPNUTY -> CM4 zustane"
               " mrtva az do resetu desky (ETH/SCPI/web nejedou).\n",
               (unsigned long)g_cm4_stall_count);
      }
      s_cm4_prev = g_cm4_alive;
    }
    watchdog_supervise();  /* IWDG refresh jen kdyz UiTask+FpgaTask koply (jinak reset) */
    if (g_reboot_req) {                    /* Menu -> Restart: persist stihne dobehnout vyse */
      osDelay(50);
      if (g_reboot_req == 2u) rtc_forget_settings();   /* obnova ze zalohy: po startu plati nastaveni z flash */
      NVIC_SystemReset();                  /* softwarovy reset (uz se nevraci) */
    }
    usb_console_tx_pump();   /* dopumpuj CDC TX ring (ocasek po USBD_BUSY by jinak
                              * cekal az na dalsi printf); prazdny ring = okamzity return */
    osDelay(10);   /* 100 Hz: GPS drain (9600 bd ~10 B/tick, fronta 2048 hl.) + rtc + usb pump */
  }
  /* USER CODE END StartDefaultTask */
}

/* USER CODE BEGIN Header_StartUartTask */
/**
* @brief Function implementing the UartTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartUartTask */
void StartUartTask(void *argument)
{
  /* USER CODE BEGIN StartUartTask */
  UartTask_run(argument);   /* implementace ve freertos_task_uart.c (regen-safe) */
  /* USER CODE END StartUartTask */
}

/* USER CODE BEGIN Header_StartI2C4 */
/**
* @brief Function implementing the I2C4Task thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartI2C4 */
void StartI2C4(void *argument)
{
  /* USER CODE BEGIN StartI2C4 */
  SensorsTask_run(argument);   /* implementace ve freertos_task_sensors.c (regen-safe) */
  /* USER CODE END StartI2C4 */
}

/* Private application code --------------------------------------------------*/
/* USER CODE BEGIN Application */
/* USER CODE END Application */

