/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    rtc.c
  * @brief   This file provides code for the configuration
  *          of the RTC instances.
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
#include "rtc.h"
#include "str_copy.h"

/* USER CODE BEGIN 0 */
#include "FreeRTOS.h"          /* taskENTER_CRITICAL kolem zapisu g_rtc_text */
#include "task.h"
#include "gps.h"               /* gps_get() — disciplinujeme RTC z GPS UTC */
#include "freertos_shared.h"   /* g_rtc_text / g_rtc_synced (def. ve freertos.c) */
#include <stdio.h>
#include <string.h>
#include "bootled.h"
#include "netsvc.h"          /* rtc_time_anchor -- kotva UTC pro NTP na CM4 */
#include "datalog.h"         /* datalog_unix_from_ymdhms */

#define RTC_RESYNC_MS   600000u   /* re-sync z GPS kazdych 10 min (drift LSE ~ppm) */
#define RTC_TICK_MS       1000u   /* throttle rtc_app_tick: max 1x/s */

/* Stav synchronizace (privatni, mutuje VYHRADNE defaultTask v rtc_app_tick). */
static uint8_t  s_synced    = 0;   /* 1 = RTC srovnan z GPS (jinak volny beh od bootu) */
static uint32_t s_last_sync = 0;   /* HAL_GetTick posledniho syncu */
static uint32_t s_last_tick = 0;   /* throttle */
static uint8_t  s_bkup_read = 0;   /* 1 = uz jsme po bootu precetli BKP_DR0 */

/* Sanity GPS casu pred zapisem do RTC (parser muze dat 0 pole pri necitelne vete). */
static int gps_time_sane(const gps_data_t *g)
{
  return g->valid &&
         g->year  >= 2024 && g->year  <= 2099 &&
         g->month >= 1    && g->month <= 12 &&
         g->day   >= 1    && g->day   <= 31 &&
         g->hour  <= 23   && g->minute <= 59 && g->second <= 60;
}
/* USER CODE END 0 */

RTC_HandleTypeDef hrtc;

/* RTC init function */
void MX_RTC_Init(void)
{

  /* USER CODE BEGIN RTC_Init 0 */
  bootled_step(BOOTLED_STEP_RTC);
  /* USER CODE END RTC_Init 0 */

  RTC_TimeTypeDef sTime = {0};
  RTC_DateTypeDef sDate = {0};

  /* USER CODE BEGIN RTC_Init 1 */

  /* USER CODE END RTC_Init 1 */

  /** Initialize RTC Only
  */
  hrtc.Instance = RTC;
  hrtc.Init.HourFormat = RTC_HOURFORMAT_24;
  hrtc.Init.AsynchPrediv = 127;
  hrtc.Init.SynchPrediv = 255;
  hrtc.Init.OutPut = RTC_OUTPUT_DISABLE;
  hrtc.Init.OutPutPolarity = RTC_OUTPUT_POLARITY_HIGH;
  hrtc.Init.OutPutType = RTC_OUTPUT_TYPE_OPENDRAIN;
  hrtc.Init.OutPutRemap = RTC_OUTPUT_REMAP_NONE;
  if (HAL_RTC_Init(&hrtc) != HAL_OK)
  {
    Error_Handler();
  }

  /* USER CODE BEGIN Check_RTC_BKUP */
  /* Nacti ulozene UI nastaveni (mode/chan/gate/running) z BKP_DR1 -> g_ui_cfg.
   * Bezi v main() pred schedulerem, takze g_ui_cfg je platny drive nez UiTask
   * poprve kresli (screen_main_init ho rozbali do st). Cteni BKP nevyzaduje DBP;
   * neplatny magic -> g_ui_cfg zustane default z freertos.c. */
  uint32_t uicfg = HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR1);
  if ((uicfg & 0xFFFFFF00u) == RTC_UICFG_MAGIC) g_ui_cfg = ipc_uicfg_norm((uint8_t)(uicfg & 0xFFu));

  /* Systemove nastaveni (jas/mute) z BKP_DR2. Neplatny magic -> default z freertos.c.
   * Platny magic = warm reset (BKP prezila) -> g_syscfg_bkp_valid=1 -> syscfg_load
   * (flash) NEpretahne (BKP je nejnovejsi). Neplatny = studeny start -> flash autorit. */
  uint32_t syscfg = HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR2);
  if ((syscfg & 0xFFFF0000u) == RTC_SYSCFG_MAGIC) {
    g_brightness  = (uint8_t)(syscfg & 0xFFu);
    g_sound_muted = (uint8_t)((syscfg >> 8) & 0x01u);
    g_autodim_en  = (uint8_t)((syscfg >> 9) & 0x01u);
    uint16_t dsec = (uint16_t)(((syscfg >> 10) & 0x3Fu) * 15u);   /* bity10:15 = s/15 */
    if (dsec >= 15u) g_autodim_sec = dsec;                        /* 0 -> ponech default 60 */
    g_syscfg_bkp_valid = 1;
  }

  /* Systemove nastaveni 2 (schema/jazyk/casova zona) z BKP_DR6. */
  uint32_t syscfg2 = HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR6);
  if ((syscfg2 & 0xFFFF0000u) == RTC_SYSCFG2_MAGIC) {
    /* Schema = 3 bity: bit0 (nizsi, = puvodni "svetle") + bit9 + bit10 (vyssi
     * dva, >>8 je posunou na bity 1..2). Stare zaznamy maji bit9/bit10=0 ->
     * 0/1 = tmave/svetle jako drive (zpetne kompatibilni). Index 0..4 (UI_THEME_*). */
    g_theme_idx   = (uint8_t)((syscfg2 & 0x01u) | ((syscfg2 >> 8) & 0x06u));
    g_lang_en     = (uint8_t)((syscfg2 >> 1) & 0x01u);
    /* bity2:6 = casova zona kodovana (tz + 13): 1..27 = -12..+14 h.
     * 0 = zaznam z doby PRED touto featurou (bity byly 0) -> ponech default UTC.
     * bit7 = AUTO CET/CEST (ma prednost pred rucnim posunem). */
    uint32_t tzc = (syscfg2 >> 2) & 0x1Fu;
    if (tzc >= 1u && tzc <= 27u) g_tz_offset_h = (int8_t)((int32_t)tzc - 13);
    g_tz_auto = (uint8_t)((syscfg2 >> 7) & 0x01u);
    g_anim_enabled = (uint8_t)((syscfg2 >> 8) & 0x01u);   /* bit8 = animace ZAP/VYP (okno Animace) */
  }

  /* Crash black-box (BKP_DR3..5, zapsal FreeRTOS hook pred IWDG resetem):
   * kind + jmeno tasku -> g_crash_text ("stack:UiTask" / "malloc fail"), pak
   * smazat (reportuje se jen jednou, do dalsiho crashe). */
  uint32_t cr = HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR3);
  if ((cr & 0xFFFF0000u) == RTC_CRASH_MAGIC) {
    char name[9];
    uint32_t n0 = HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR4);
    uint32_t n1 = HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR5);
    for (int i = 0; i < 4; i++) { name[i] = (char)(n0 >> (8 * i)); name[4 + i] = (char)(n1 >> (8 * i)); }
    name[8] = '\0';
    uint32_t kind = (cr & 0xFFu);
    if (kind == 1u)
      snprintf((char *)g_crash_text, sizeof(g_crash_text), "stack:%s", name);
    else if (kind == 3u)
      /* Zapsal watchdog_supervise tesne pred vyprsenim IWDG: task prestal koupat
       * (heartbeat > 2,5 s). Bez tohoto by byl prosty watchdog reset nemy. */
      snprintf((char *)g_crash_text, sizeof(g_crash_text), "stall:%s", name);
    else if (kind == 4u) {
      /* HardFault (od 2026-08-13): DR4 (=n0) = stacknute **PC** = presna
       * instrukce, kde to spadlo (`addr2line` na .elf). DR5 (=n1) = SCB->CFSR,
       * DR7 = SCB->BFAR = adresa, ktera BusFault zpusobila.
       * Drive se ukladalo LR (navrat do volajiciho) a handler byl bezna C funkce
       * s prologem, takze pro fault v handler modu vracel nesmysl. */
      g_crash_pc   = n0;
      g_crash_cfsr = n1;
      g_crash_bfar = HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR7);
      g_crash_lr   = HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR8);   /* odkud se skocilo (caller) */
      g_crash_hfsr = HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR9);   /* VECTTBL/FORCED/DEBUGEVT */
      char t = (n1 & 0x0000FF00u) ? 'B'        /* BusFault   */
             : (n1 & 0xFFFF0000u) ? 'U'        /* UsageFault */
             : (n1 & 0x000000FFu) ? 'M' : '?'; /* MemManage  */
      snprintf((char *)g_crash_text, sizeof(g_crash_text), "HF@%08lX%c",
               (unsigned long)n0, t);
    }
    else if (kind == 5u) {
      /* Error_Handler: DR4 = posledni `bootled_step()`, tj. ktery init spadl.
       * ⚠️ Kroky 15..17 NEJSOU init periferie, ale selhani JESTE PRED prvnim
       * sledovanym initem — typicky `SystemClock_Config` (audit F-0007/F-0108).
       * Tam `hal_err@15` nikomu nic nerekne, zato „hal_err@HSE" rovnou ukazuje,
       * kterym smerem merit. Stav oscilatoru nese DR12 (razitko 0x05CE). */
      const uint32_t step = n0 & 0xFFu;
      if (step >= 15u && step <= 17u) {
        const char *osc = (step == 15u) ? "HSE" : (step == 16u) ? "LSE" : "early";
        snprintf((char *)g_crash_text, sizeof(g_crash_text), "hal_err@%s", osc);
      } else {
        snprintf((char *)g_crash_text, sizeof(g_crash_text), "hal_err@%lu",
                 (unsigned long)step);         /* krok je uint8_t -> max 3 cifry */
      }
    }
    else if (kind == 6u)
      /* configASSERT: DR4 = __LINE__ v tom souboru FreeRTOS, kde assert selhal. */
      snprintf((char *)g_crash_text, sizeof(g_crash_text), "assert:L%lu",
               (unsigned long)(n0 & 0xFFFFu));  /* maskou drzim <= 5 cifer */
    else if (kind >= 7u && kind <= 10u) {
      /* 7 = NMI/CSS (n0 = RCC->CR), 8..10 = MemManage/BusFault/UsageFault se
       * stejnym obsahem DR4/5/7/8/9 jako HardFault (n0 = PC, 0 = ramec necitelny). */
      if (kind != 7u) {
        g_crash_pc   = n0;
        g_crash_cfsr = n1;
        g_crash_bfar = HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR7);
        g_crash_lr   = HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR8);
        g_crash_hfsr = HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR9);
      }
      static const char *k7[4] = { "NMI", "MemMan", "BusFlt", "UsgFlt" };
      snprintf((char *)g_crash_text, sizeof(g_crash_text), "%s@%08lX",
               k7[kind - 7u], (unsigned long)n0);
    }
    else if (kind == 2u)
      snprintf((char *)g_crash_text, sizeof(g_crash_text), "malloc fail");
    else
      /* ⚠️ Drive sem spadl KAZDY neznamy kind a hlasil se jako „malloc fail" —
       * novy druh crashe by se tise vydaval za jiny. */
      snprintf((char *)g_crash_text, sizeof(g_crash_text), "crash? %lu",
               (unsigned long)(kind & 0xFFu));
    HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR3, 0u);
  }

  /* Pokud RTC uz bezel a byl srovnan z GPS (magic v BKP_DR0) a backup domena
   * prezila reset (VBAT/napajeni drzi), NEPREPISUJ cas defaultni 0:00 hodnotou
   * nize — RTC si nese spravny cas dal. Pri studenem startu (BKP=0) se guard
   * minul a defaultni cas se nastavi, dokud ho GPS nesrovna. */
  if (HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR0) == RTC_SYNC_MAGIC) {
    return;
  }
  /* USER CODE END Check_RTC_BKUP */

  /** Initialize RTC and set the Time and Date
  */
  sTime.Hours = 0;
  sTime.Minutes = 0;
  sTime.Seconds = 0;
  sTime.DayLightSaving = RTC_DAYLIGHTSAVING_NONE;
  sTime.StoreOperation = RTC_STOREOPERATION_RESET;
  if (HAL_RTC_SetTime(&hrtc, &sTime, RTC_FORMAT_BIN) != HAL_OK)
  {
    Error_Handler();
  }
  sDate.WeekDay = RTC_WEEKDAY_MONDAY;
  sDate.Month = RTC_MONTH_JUNE;
  sDate.Date = 29;
  sDate.Year = 26;

  if (HAL_RTC_SetDate(&hrtc, &sDate, RTC_FORMAT_BIN) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN RTC_Init 2 */

  /* USER CODE END RTC_Init 2 */

}

void HAL_RTC_MspInit(RTC_HandleTypeDef* rtcHandle)
{

  RCC_PeriphCLKInitTypeDef PeriphClkInitStruct = {0};
  if(rtcHandle->Instance==RTC)
  {
  /* USER CODE BEGIN RTC_MspInit 0 */

  /* USER CODE END RTC_MspInit 0 */

  /** Initializes the peripherals clock
  */
    PeriphClkInitStruct.PeriphClockSelection = RCC_PERIPHCLK_RTC;
    PeriphClkInitStruct.RTCClockSelection = RCC_RTCCLKSOURCE_LSE;
    if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInitStruct) != HAL_OK)
    {
      Error_Handler();
    }

    /* RTC clock enable */
    __HAL_RCC_RTC_ENABLE();
  /* USER CODE BEGIN RTC_MspInit 1 */

  /* USER CODE END RTC_MspInit 1 */
  }
}

void HAL_RTC_MspDeInit(RTC_HandleTypeDef* rtcHandle)
{

  if(rtcHandle->Instance==RTC)
  {
  /* USER CODE BEGIN RTC_MspDeInit 0 */

  /* USER CODE END RTC_MspDeInit 0 */
    /* Peripheral clock disable */
    __HAL_RCC_RTC_DISABLE();
  /* USER CODE BEGIN RTC_MspDeInit 1 */

  /* USER CODE END RTC_MspDeInit 1 */
  }
}

/* USER CODE BEGIN 1 */

/* Zapis selhaneho `configASSERT` do crash black-boxu (kind 6, DR4 = radek).
 * ⚠️ Vola se z FreeRTOS makra `configASSERT`, tedy MUZE bezet z ISR i s
 * vypnutymi preruseními — proto zadny HAL, jen prime zapisy do BKP registru
 * (stejny idiom jako `watchdog.c` a `HardFault_Handler`). Magic AZ NAPOSLED,
 * aby necely zapis nevypadal jako platny zaznam. */
void rtc_crash_assert(unsigned long line)
{
  /* ⚠️ DBP nejdriv (audit F-0107). Zapis do zalohovane domeny vyzaduje odemcene
   * `PWR->CR1.DBP`; dnes ho drzi odemcene `HAL_PWR_EnableBkUpAccess()` volane
   * ze `SystemClock_Config()` a nic ho nezamyka zpet — jenze to je generovany
   * kod BEZ `USER CODE` bloku, takze se ta zavislost da regeneraci posunout.
   * Kdyby k tomu doslo, selhal by prave zaznam o selhanem `configASSERT`, tedy
   * diagnostika chyby. Ostatnich pet primych zapisovatelu (`watchdog.c`,
   * `freertos_hooks.c`, `main.c` Error_Handler, NMI a HardFault v
   * `stm32h7xx_it.c`) si `DBP` odemyka samo, stejne jako Mem/Bus/UsageFault
   * (spolecny `fault_capture` tamtez). */
  PWR->CR1 |= PWR_CR1_DBP;
  RTC->BKP4R = (uint32_t)line;
  RTC->BKP5R = 0u;
  RTC->BKP3R = RTC_CRASH_MAGIC | 6u;
}


/* Pocet dni v mesici (gregoriansky kalendar vc. prestupnych let). */
static uint8_t rtc_month_days(uint16_t y, uint8_t m)
{
  static const uint8_t md[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
  if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
  return md[m - 1];
}

/* Aplikuje posun casove zony [h] na UTC datum+cas, vc. prehoupnuti pres
 * pulnoc/mesic/rok obema smery. Posun je celociselny pocet hodin -> minuty
 * a sekundy se nemeni. */
static void rtc_apply_tz(uint16_t *y, uint8_t *mo, uint8_t *d, int *h, int tz)
{
  *h += tz;
  if (*h >= 24) {
    *h -= 24;
    if (++(*d) > rtc_month_days(*y, *mo)) { *d = 1; if (++(*mo) > 12) { *mo = 1; (*y)++; } }
  } else if (*h < 0) {
    *h += 24;
    if (--(*d) < 1) { if (--(*mo) < 1) { *mo = 12; (*y)--; } *d = rtc_month_days(*y, *mo); }
  }
}

/* Den v tydnu (Sakamotova metoda), 0 = nedele. Gregoriansky kalendar. */
static int rtc_dow(int y, int m, int d)
{
  static const int t[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (m < 3) y -= 1;
  return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

int rtc_cest_active(uint16_t y, uint8_t month, uint8_t day, uint8_t hour_utc)
{
  /* EU: CEST od posledni nedele brezna 01:00 UTC do posledni nedele rijna
   * 01:00 UTC. Posledni nedele mesice s L dny = L - dow(y, m, L). */
  if (month > 3 && month < 10) return 1;    /* duben..zari = vzdy CEST */
  if (month < 3 || month > 10) return 0;    /* listopad..unor = vzdy CET */
  int last_sun = 31 - rtc_dow((int)y, (int)month, 31);   /* brezen i rijen maji 31 dni */
  if (month == 3)
    return (day > last_sun) || (day == last_sun && hour_utc >= 1);
  /* month == 10 */
  return (day < last_sun) || (day == last_sun && hour_utc < 1);
}

bool rtc_selftest(void)
{
  int ok = 1;
  /* rtc_apply_tz: prehoupnuti pres pulnoc / mesic / rok / prestupny unor. */
  struct { uint16_t y; uint8_t mo, d; int h, tz;
           uint16_t ey; uint8_t emo, ed; int eh; } V[] = {
    { 2026, 12, 31, 23, +2,  2027,  1,  1,  1 },   /* pres rok nahoru */
    { 2026,  1,  1,  0, -1,  2025, 12, 31, 23 },   /* pres rok dolu */
    { 2026,  2, 28, 23, +2,  2026,  3,  1,  1 },   /* neprestupny unor */
    { 2024,  2, 28, 23, +2,  2024,  2, 29,  1 },   /* prestupny unor */
    { 2026,  3,  1,  0, -1,  2026,  2, 28, 23 },   /* dolu do unora */
    { 2026,  7, 15, 12,  0,  2026,  7, 15, 12 },   /* nulovy posun */
  };
  for (unsigned i = 0; i < sizeof V / sizeof V[0]; i++) {
    uint16_t y = V[i].y; uint8_t mo = V[i].mo, d = V[i].d; int h = V[i].h;
    rtc_apply_tz(&y, &mo, &d, &h, V[i].tz);
    if (y != V[i].ey || mo != V[i].emo || d != V[i].ed || h != V[i].eh) ok = 0;
  }
  /* rtc_cest_active: hranice DST 2026 (posledni nedele = 29.3. / 25.10.). */
  ok &= (rtc_cest_active(2026,  3, 29, 0) == 0);   /* tesne pred prechodem */
  ok &= (rtc_cest_active(2026,  3, 29, 1) == 1);   /* prechod na CEST */
  ok &= (rtc_cest_active(2026,  7, 15, 12) == 1);  /* leto */
  ok &= (rtc_cest_active(2026, 10, 25, 0) == 1);   /* tesne pred navratem */
  ok &= (rtc_cest_active(2026, 10, 25, 1) == 0);   /* navrat na CET */
  ok &= (rtc_cest_active(2026,  1, 10, 12) == 0);  /* zima */
  return ok != 0;
}

/* ══════════════ Disciplinace LSE podle GPS (viz rtc.h) ══════════════════════ */
/* ⚠️ Okno 8 min (ne kratsi): sum jednoho mereni je dany rozlisenim faze (~4 ms
 * na kazdem konci) plus jitterem detekce hrany, dohromady ~6 ms. Pri 8 min to
 * vyjde ~12 ppm/okno; pri 2 min by to bylo ~50 ppm a prumer by konvergoval
 * 4x pomaleji. 8 min se navic pohodlne vejde do 10minutoveho resync intervalu,
 * takze na kazdy interval pripadne prave jedno okno. */
#define LSE_MIN_WINDOW_MS   480000u
#define LSE_TRUST_WINDOWS   12u       /* od kolika oken je prumer duveryhodny (~2 h) */
#define LSE_CALIB_MIN_MS    3600000u  /* korekci prepisovat nejvys 1x za hodinu */
#define LSE_PPM_SANE        250.0f    /* mimo tohle to neni drift, ale chyba mereni */

static uint8_t  s_lse_sec_prev = 0xFFu;  /* posledni videna GPS sekunda (detekce hrany) */
static uint8_t  s_lse_have_ref = 0;
static int32_t  s_lse_ref_ph;            /* referencni faze [ms] */
static uint32_t s_lse_ref_tick;          /* HAL_GetTick reference */
static float    s_lse_ppm_last = 0.0f;
static float    s_lse_ppm_avg  = 0.0f;
static uint32_t s_lse_n        = 0;
/* Co je zapsane v RTC_CALR [ppm]. 🔴 F-0158: `RTC_CALR` zije v backup domene
 * a PREZIJE reset, tahle promenna v RAM ne — do 2026-09-26 startovala na 0,
 * takze prvni korekce po kazdem resetu pocitala `avg - 0`, i kdyz uz v registru
 * nejaka korekce byla. U spravne zkalibrovaneho krystalu (prumer ≈ 0) tim
 * SPRAVNOU kalibraci odstranila. Proto se pri prvnim vzorku nacte z registru
 * (`s_lse_cal_loaded`, viz `rtc_lse_cal_from_reg`). */
static float    s_lse_cal_ppm  = 0.0f;
static uint8_t  s_lse_cal_loaded = 0;
static uint32_t s_lse_cal_ms   = 0;      /* kdy se naposled psalo */

float    rtc_lse_ppm(void)       { return s_lse_ppm_avg; }
float    rtc_lse_ppm_last(void)  { return s_lse_ppm_last; }
uint32_t rtc_lse_windows(void)   { return s_lse_n; }
float    rtc_lse_calib_ppm(void) { return s_lse_cal_ppm; }

void rtc_lse_reset(void)
{
    s_lse_have_ref = 0; s_lse_n = 0;
    s_lse_ppm_avg = s_lse_ppm_last = 0.0f;
    s_lse_sec_prev = 0xFFu;
}

/* Faze RTC vuci GPS sekunde [ms], zabalena do <-30000, +30000>.
 * ⚠️ `HAL_RTC_GetTime` MUSI predchazet `GetDate` (cteni TR odemyka shadow
 * registry) — a `SubSeconds`/`SecondFraction` plati jen z te same GetTime. */
static int32_t rtc_phase_ms(const gps_data_t *g)
{
    RTC_TimeTypeDef t = {0};
    RTC_DateTypeDef d = {0};
    if (HAL_RTC_GetTime(&hrtc, &t, RTC_FORMAT_BIN) != HAL_OK) return INT32_MIN;
    (void)HAL_RTC_GetDate(&hrtc, &d, RTC_FORMAT_BIN);

    /* SubSeconds odpocitava DOLU od SecondFraction -> zlomek uplynule sekundy. */
    uint32_t sf = t.SecondFraction ? t.SecondFraction : 255u;
    int32_t frac_ms = (int32_t)(((uint32_t)(sf - t.SubSeconds) * 1000u) / (sf + 1u));

    int32_t rtc_ms = (int32_t)t.Seconds * 1000 + frac_ms;
    int32_t gps_ms = (int32_t)g->second * 1000;
    int32_t diff   = rtc_ms - gps_ms;
    while (diff >  30000) diff -= 60000;   /* obe jsou sekundy v ramci minuty */
    while (diff < -30000) diff += 60000;
    return diff;
}

/* Zapise korekci do RTC_CALR (smooth calibration, okno 32 s).
 * ppm > 0 znamena "RTC bezi napred" -> musime ho ZPOMALIT.
 * Krok CALM je 2^-20 = 0,9537 ppm; CALP pridava +512 pulzu (+488 ppm). */
static void rtc_lse_apply_calib(float drift_ppm)
{
    /* ⚠️ RECALPF: po zapisu do RTC_CALR je registr BLOKOVANY az do konce
     * nasledujiciho 32s kalibracniho cyklu. `HAL_RTCEx_SetSmoothCalib` na nej
     * ceka TESNOU SMYCKOU s timeoutem 1000 ms — a my bezime v defaultTask, ktery
     * krmi IWDG (pravidlo projektu: zadny spin > ~10 ms). Kdyz je priznak
     * nastaveny, radeji tenhle kruh preskocime a zkusime za hodinu znovu; nic se
     * neztrati, korekce je stejne pomala velicina.
     * (H757 nema TAMP -> HAL jde vetvi s RTC_ISR, ne ICSR.) */
    if ((RTC->ISR & RTC_ISR_RECALPF) != 0u) return;

    float want = -drift_ppm;                     /* korekce ma drift vyrusit */
    int32_t units = (int32_t)(want / 0.95367432f + (want >= 0 ? 0.5f : -0.5f));
    uint32_t calp = RTC_SMOOTHCALIB_PLUSPULSES_RESET;
    if (units > 0) { calp = RTC_SMOOTHCALIB_PLUSPULSES_SET; units = 512 - units; }
    else           { units = -units; }
    if (units < 0)   units = 0;
    if (units > 511) units = 511;
    if (HAL_RTCEx_SetSmoothCalib(&hrtc, RTC_SMOOTHCALIB_PERIOD_32SEC,
                                 calp, (uint32_t)units) == HAL_OK) {
        s_lse_cal_ppm = ((calp == RTC_SMOOTHCALIB_PLUSPULSES_SET ? 512.0f : 0.0f)
                         - (float)units) * 0.95367432f;
        s_lse_cal_ms  = HAL_GetTick();
        /* 🔴 F-0158: s novou korekci ZACINA NOVA EPOCHA MERENI. Do 2026-09-26 se
         * tady prumer nenuloval, takze pak michal okna namerena pod starou
         * kalibraci (merila `D + C_old`) s okny pod novou (`D + C_new`), a vzorec
         * `avg - s_lse_cal_ppm` v `rtc_lse_sample` odecetl jen tu NOVOU. Simulace
         * presne podle kodu (drift +10 ppm): zbytek osciloval -10..+6 ppm a
         * neustalil se ani po 4 dnech; s nulovanim hned +0,46 ppm = kvantizacni
         * mez kroku 0,9537 ppm. Stejny princip jako u ADEV/trend pyramidy: nemichat
         * vzorky z nesoumeritelnych rezimu.
         * ⚠️ Nuluje se i fazova reference: novy `RTC_CALR` se uplatni az od
         * dalsiho 32s cyklu, takze prvni okno po zapisu obsahuje nejvys 32 s
         * stare kalibrace (<= 7 % 480s okna) — prijatelne, drift je pomala
         * velicina. Dalsi korekce prijde nejdriv za LSE_TRUST_WINDOWS oken. */
        s_lse_n = 0;
        s_lse_ppm_avg = 0.0f;
        s_lse_have_ref = 0;
    }
}

/* Nacte skutecnou hodnotu `RTC_CALR` do `s_lse_cal_ppm` (F-0158). Vola se jednou,
 * z `rtc_lse_sample` (defaultTask — jediny task, ktery smi sahat na RTC). Bere
 * jen 32s periodu (CALW8/CALW16 = 0), kterou tenhle modul zapisuje; jine
 * nastaveni by spocital spatne, proto ho nechava na 0. */
static void rtc_lse_cal_from_reg(void)
{
    uint32_t calr = RTC->CALR;
    if ((calr & (RTC_CALR_CALW8 | RTC_CALR_CALW16)) == 0u) {
        float calp = (calr & RTC_CALR_CALP) ? 512.0f : 0.0f;
        float calm = (float)(calr & RTC_CALR_CALM);
        s_lse_cal_ppm = (calp - calm) * 0.95367432f;
    }
    s_lse_cal_loaded = 1;
}

/* Vzorkovac driftu — vola se na KAZDEM pruchodu rtc_app_tick (tj. tempem
 * defaultTasku, ne 1x/s), aby se hrana GPS sekundy zachytila co nejdriv. */
static void rtc_lse_sample(void)
{
    if (!s_lse_cal_loaded) rtc_lse_cal_from_reg();   /* F-0158: CALR prezil reset */
    gps_data_t g;
    gps_get(&g);
    if (!gps_time_sane(&g)) { s_lse_sec_prev = 0xFFu; return; }
    if (g.second == s_lse_sec_prev) return;       /* zadna nova GPS sekunda */
    s_lse_sec_prev = g.second;

    int32_t ph = rtc_phase_ms(&g);
    if (ph == INT32_MIN) return;
    uint32_t now = HAL_GetTick();

    if (!s_lse_have_ref) {                        /* prvni bod po syncu = reference */
        s_lse_ref_ph = ph; s_lse_ref_tick = now; s_lse_have_ref = 1;
        return;
    }

    uint32_t dt = now - s_lse_ref_tick;
    if (dt < LSE_MIN_WINDOW_MS) return;           /* prilis kratke okno -> velky sum */

    float ppm = (float)(ph - s_lse_ref_ph) * 1000.0f / (float)dt;
    /* Novy referencni bod = tenhle (okna navazuji, faze se nekumuluje pres sync). */
    s_lse_ref_ph = ph; s_lse_ref_tick = now;

    if (ppm > LSE_PPM_SANE || ppm < -LSE_PPM_SANE) return;   /* vypadek, ne drift */
    s_lse_ppm_last = ppm;
    s_lse_n++;
    s_lse_ppm_avg += (ppm - s_lse_ppm_avg) / (float)s_lse_n;  /* bezici prumer */

    /* Korekci zapisujeme az kdyz je prumer duveryhodny, a nejvys 1x za hodinu —
     * casty prepis CALR by menil takt pod rukama prave beziciho mereni. */
    if (s_lse_n >= LSE_TRUST_WINDOWS &&
        (s_lse_cal_ms == 0 || (now - s_lse_cal_ms) >= LSE_CALIB_MIN_MS)) {
        /* Korekce se SKLADA: CALR uz nejakou drzi a prumer meri drift PO ni.
         * ⚠️ Plati to jen diky dvema vecem z F-0158: prumer se po kazdem zapisu
         * nuluje (obsahuje tedy jen okna pod AKTUALNI kalibraci) a `s_lse_cal_ppm`
         * se po resetu nacte z registru (jinak by po kazdem resetu platilo
         * `avg - 0`). Bez obou by vzorec michal epochy. */
        rtc_lse_apply_calib(s_lse_ppm_avg - s_lse_cal_ppm);
    }
}

/* Srovna RTC podle aktualniho GPS fixu (pokud je platny a nadesel cas re-syncu).
 * Vola se jen z rtc_app_tick (defaultTask). */
static void rtc_try_sync(void)
{
  gps_data_t g;
  gps_get(&g);
  if (!gps_time_sane(&g)) return;

  uint32_t now = HAL_GetTick();
  if (s_synced && (now - s_last_sync) < RTC_RESYNC_MS) return;   /* prvni fix hned, pak 10 min */

  RTC_TimeTypeDef t = {0};
  RTC_DateTypeDef d = {0};
  t.Hours   = g.hour;  t.Minutes = g.minute;  t.Seconds = g.second;
  t.DayLightSaving = RTC_DAYLIGHTSAVING_NONE;
  t.StoreOperation = RTC_STOREOPERATION_RESET;
  d.Year    = (uint8_t)(g.year - 2000);
  d.Month   = g.month;
  d.Date    = g.day;
  d.WeekDay = RTC_WEEKDAY_MONDAY;     /* nepouzivame, HAL ale chce platnou hodnotu */

  if (HAL_RTC_SetTime(&hrtc, &t, RTC_FORMAT_BIN) != HAL_OK) return;
  if (HAL_RTC_SetDate(&hrtc, &d, RTC_FORMAT_BIN) != HAL_OK) return;
  HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR0, RTC_SYNC_MAGIC);   /* prezije warm reset */
  s_synced = 1;
  s_last_sync = now;
  /* ⚠️ Srovnani casem SKOKOVE meni fazi -> stara reference driftu uz neplati.
   * Bez tohohle by dalsi okno namerilo skok jako obri "drift". */
  s_lse_have_ref = 0;
  s_lse_sec_prev = 0xFFu;
}

/* Kotva UTC pro NTP server na CM4 (v34): UTC okamzik z RTC + hodnota volne bezeciho TIM5 (1 MHz) ve stejnem okamziku.
 * CM4 pri dotazu precte TIM5 a pricte uplynuly cas od kotvy, takze presnost nezavisi na tom, jak casto se kotva obnovuje.
 * Rozliseni je dane RTC (1/256 s = 3,9 ms, prediv 127/255) a fazi NMEA vuci sekunde UTC (viz `rtc_phase_ms`, desitky az stovky ms) --
 * proto je NTP stratum 1 jen "GPS discipline, presnost ~desitky ms" a konstantni zpozdeni jde vyrovnat `net ntp offset <ms>`.
 * ⚠️ Volat VYHRADNE z defaultTasku (vlastni RTC registry); `HAL_RTC_GetTime` MUSI predchazet `GetDate`. Kriticka sekce drzi dvojici
 * (TIM5, RTC) pohromade -- preruseni mezi nimi by posunulo kotvu o delku preruseni. */
int rtc_time_anchor(uint32_t *unix_s, uint32_t *frac_us, uint32_t *tick_us)
{
  if (!g_rtc_synced) return 0;
  RTC_TimeTypeDef t = {0};
  RTC_DateTypeDef d = {0};
  taskENTER_CRITICAL();
  const uint32_t k = TIM5->CNT;
  const HAL_StatusTypeDef a = HAL_RTC_GetTime(&hrtc, &t, RTC_FORMAT_BIN);
  const HAL_StatusTypeDef b = HAL_RTC_GetDate(&hrtc, &d, RTC_FORMAT_BIN);
  taskEXIT_CRITICAL();
  if (a != HAL_OK || b != HAL_OK) return 0;
  const uint32_t sf = t.SecondFraction ? t.SecondFraction : 255u;       /* SubSeconds odpocitava DOLU od SecondFraction */
  const uint32_t frac = (uint32_t)(((uint64_t)(sf - t.SubSeconds) * 1000000u) / (sf + 1u));
  *unix_s = datalog_unix_from_ymdhms(2000 + d.Year, d.Month, d.Date, t.Hours, t.Minutes, t.Seconds);
  *frac_us = frac;
  *tick_us = k;
  return 1;
}

void rtc_app_tick(void)
{
  /* ⚠️ ZAMERNE PRED throttlem: vzorkovac driftu musi bezet tempem defaultTasku
   * (~100 Hz), aby hranu GPS sekundy zachytil co nejdriv. Pri 1 Hz by se s 1 Hz
   * GPS aktualizaci aliasovalo a latence detekce by kolisala o celou sekundu.
   * ⚠️ A stoji to zanedbatelne: `gps_get` je kopie ~200 B v kriticke sekci,
   * tedy ~0,2 us pri 480 MHz -> 100x/s = ~20 us/s = 0,002 % CPU. (Zapsano
   * proto, ze `alarm.c` z teze kopie driv odvozoval opak — audit F-0112.) */
  rtc_lse_sample();

  uint32_t now = HAL_GetTick();
  if ((now - s_last_tick) < RTC_TICK_MS) return;   /* throttle ~1 Hz */
  s_last_tick = now;

  /* Po bootu zjisti, jestli RTC uz drzi platny cas z minula (backup domena). */
  if (!s_bkup_read) {
    s_bkup_read = 1;
    if (HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR0) == RTC_SYNC_MAGIC) s_synced = 1;
  }

  /* ⚠️ Rucni set (SCPI `SYST:DATE`/`SYST:TIME`) se aplikuje TADY — RTC registry
   * patri vyhradne tomuhle tasku. Poradi je zamerne PRED `rtc_try_sync()`: kdyz
   * je GPS fix, prepise rucni hodnotu hned v temze tiku, takze se pristroj nikdy
   * neustali na horsim zdroji casu, nez ma k dispozici. */
  if (g_rtc_set_pend) {
    uint8_t what = g_rtc_set_pend;
    g_rtc_set_pend = 0;
    RTC_TimeTypeDef st; RTC_DateTypeDef sd;
    /* Doplnit chybejici polovinu ze soucasneho RTC (GetTime PRED GetDate!). */
    if (HAL_RTC_GetTime(&hrtc, &st, RTC_FORMAT_BIN) == HAL_OK &&
        HAL_RTC_GetDate(&hrtc, &sd, RTC_FORMAT_BIN) == HAL_OK) {
      if (what & 0x02u) { st.Hours = g_rtc_set_h; st.Minutes = g_rtc_set_mi; st.Seconds = g_rtc_set_s; }
      if (what & 0x01u) { sd.Year = (uint8_t)(g_rtc_set_y - 2000u); sd.Month = g_rtc_set_mo; sd.Date = g_rtc_set_d; }
      st.DayLightSaving = RTC_DAYLIGHTSAVING_NONE;
      st.StoreOperation = RTC_STOREOPERATION_RESET;
      sd.WeekDay = RTC_WEEKDAY_MONDAY;         /* nepouzivame, HAL chce platnou hodnotu */
      if (HAL_RTC_SetTime(&hrtc, &st, RTC_FORMAT_BIN) == HAL_OK &&
          HAL_RTC_SetDate(&hrtc, &sd, RTC_FORMAT_BIN) == HAL_OK) {
        /* ⚠️ `s_synced` NEnastavujeme a magic do BKP NEpiseme: rucne zadany cas
         * NENI disciplinovany z GPS. UI i UART tak dal spravne hlasi "no GPS". */
      }
    }
  }

  rtc_try_sync();

  /* Aktualni RTC cas -> g_rtc_text. POZOR: GetTime MUSI predchazet GetDate
   * (cteni TR odemkne shadow registry, jinak by se DR "zaseklo"). */
  RTC_TimeTypeDef t;
  RTC_DateTypeDef d;
  if (HAL_RTC_GetTime(&hrtc, &t, RTC_FORMAT_BIN) != HAL_OK) return;
  if (HAL_RTC_GetDate(&hrtc, &d, RTC_FORMAT_BIN) != HAL_OK) return;

  char buf[32];   /* realne 19 zn., ale buf > worst-case 25 -> bez -Wformat-truncation */
  snprintf(buf, sizeof(buf), "%04u-%02u-%02u %02u:%02u:%02u",
           2000u + d.Year, d.Month, d.Date, t.Hours, t.Minutes, t.Seconds);

  /* Lokalni cas dle zvolene zony (Nastaveni): rucni posun g_tz_offset_h, nebo
   * AUTO CET/CEST (EU pravidlo z UTC data). Cele hodiny, prehoupnuti data. */
  int tz; char tzl[8];
  if (g_tz_auto) {
    int cest = rtc_cest_active((uint16_t)(2000u + d.Year), d.Month, d.Date, t.Hours);
    tz = cest ? 2 : 1;
    snprintf(tzl, sizeof(tzl), "%s", cest ? "CEST" : "CET");
  } else {
    tz = (int)g_tz_offset_h;
    if (tz == 0) snprintf(tzl, sizeof(tzl), "UTC");
    else         snprintf(tzl, sizeof(tzl), "UTC%+d", tz);
  }
  uint16_t ly = (uint16_t)(2000u + d.Year);
  uint8_t  lm = d.Month, ld = d.Date;
  int      lh = (int)t.Hours;
  rtc_apply_tz(&ly, &lm, &ld, &lh, tz);
  char lbuf[32];
  snprintf(lbuf, sizeof(lbuf), "%04u-%02u-%02u %02u:%02u:%02u",
           (unsigned)ly, (unsigned)lm, (unsigned)ld, (unsigned)lh, t.Minutes, t.Seconds);

  taskENTER_CRITICAL();
  str_copy((char *)g_rtc_text, sizeof g_rtc_text, buf);
  str_copy((char *)g_rtc_text_local, sizeof g_rtc_text_local, lbuf);
  str_copy((char *)g_tz_label, sizeof g_tz_label, tzl);
  g_rtc_synced = s_synced;
  taskEXIT_CRITICAL();
}

/* Ulozi UI nastaveni do BKP_DR1 jen pri zmene. Vola defaultTask (jediny kontext
 * pristupu k RTC/BKP). Dirty se cisti PRED zapisem -> soubezna zmena z UiTasku
 * se neztrati (persistne se pri pristim ticku). */
void rtc_save_uicfg_if_dirty(void)
{
  if (!g_ui_cfg_dirty) return;
  g_ui_cfg_dirty = 0;
  HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR1, RTC_UICFG_MAGIC | (uint32_t)g_ui_cfg);
}

/* Ulozi systemove nastaveni (jas + mute + auto-dim) do BKP_DR2 jen pri zmene. Viz rtc.h. */
void rtc_save_syscfg_if_dirty(void)
{
  if (!g_sys_cfg_dirty) return;
  g_sys_cfg_dirty = 0;
  uint32_t v = RTC_SYSCFG_MAGIC | (uint32_t)g_brightness
             | ((uint32_t)(g_sound_muted ? 1u : 0u) << 8)
             | ((uint32_t)(g_autodim_en ? 1u : 0u) << 9)
             | (((uint32_t)(g_autodim_sec / 15u) & 0x3Fu) << 10);   /* bity10:15 = s/15 */
  HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR2, v);
  uint32_t v2 = RTC_SYSCFG2_MAGIC
              | ((uint32_t)(g_theme_idx & 0x01u))                            /* bit0  = schema (nizsi bit) */
              | ((uint32_t)(g_lang_en ? 1u : 0u) << 1)
              | ((((uint32_t)((int32_t)g_tz_offset_h + 13)) & 0x1Fu) << 2)   /* bity2:6 = tz+13 (1..27) */
              | ((uint32_t)(g_tz_auto ? 1u : 0u) << 7)                       /* bit7 = AUTO CET/CEST */
              | ((uint32_t)(g_anim_enabled ? 1u : 0u) << 8)                  /* bit8 = animace ZAP/VYP */
              | ((uint32_t)((g_theme_idx >> 1) & 0x03u) << 9);               /* bity9:10 = schema (vyssi dva bity) */
  HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR6, v2);
}

/* Zneplatni nastaveni v zalohovanych registrech (DR1, DR2, DR6): syscfg_load pak vezme vsechno z flash. Jen defaultTask, tesne pred
 * restartem po obnove ze zalohy (zaloha.h). */
void rtc_forget_settings(void)
{
  HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR1, 0u);
  HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR2, 0u);
  HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR6, 0u);
}
/* USER CODE END 1 */

