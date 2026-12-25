/*
 * freertos_shared.h
 *
 * Sdílený stav a prototypy pro FreeRTOS tasky rozdělené z freertos.c.
 * Globály jsou DEFINOVANÉ v freertos.c (USER CODE Variables); zde jen extern.
 * Task entry pointy jsou implementované v freertos_task_*.c.
 */

#ifndef INC_FREERTOS_SHARED_H_
#define INC_FREERTOS_SHARED_H_

#include "ipc_shared.h"   /* ipc_uicfg_norm — format g_ui_cfg v2 */
#include <stdint.h>
#include "cmsis_os2.h"
#include "sensor_stat.h"   /* g_sensors[], sensor_update/fail (teploty + ADS1115) */

/* ── Synchronizace (definováno v freertos.c) ───────────────────────────── */
extern osMutexId_t i2c4MutexHandle;        /* I2C4: TMP117 0x48 + touch + backlight */
extern osMutexId_t i2c1MutexHandle;        /* I2C1: FPGA deska (TMP117 x2, ADS1115, Si5356) */
extern osMutexId_t uartTxMutexHandle;      /* serializace printf/_write */
/* QSPI (W25Q): defaultTask (syscfg auto-save) + UiTask (calib_save, JEDEC v oknech)
 * + UartTask (qspi* prikazy). ⚠️ Zamykej celou LOGICKOU operaci (w25q_store_write =
 * erase+payload+hlavicka), ne jednotliva w25q_* volani. Doporucene timeouty:
 * defaultTask kratky (~10 ms, nesmi zdrzet watchdog — pri neuspechu zkusi priste),
 * UiTask/UART delsi (erase az ~400 ms). */
extern osMutexId_t qspiMutexHandle;
extern osMessageQueueId_t UartRxQueueHandle;
extern osMessageQueueId_t GpsRxQueueHandle;   /* USART1 RX -> GpsTask (NEO-7M NMEA) */

/* ── Teploty / ADS1115 ──────────────────────────────────────────────────
 * Hodnota + platnost + statistika jsou v g_sensors[] (viz sensor_stat.h).
 * Zapisuje SensorsTask přes sensor_update()/sensor_fail(); čte UI + UART. */

/* Průměr ladicího napětí OCXO (AIN0, už po děliči) za okno VC10_WINDOW_MS, s rozlišením 1 µV
 * (STATUS #392: skoky kmitočtu OCXO ~0,5 ppb = ~0,5 mV Vc, `vc_mv` po 1 mV je nerozliší).
 * Zapisuje SensorsTask (`vc10_feed`), čte IPC (web `vc10_uv`) a UART `status` přes `vc10_get`.
 * Diagnostika: dvojici čte čtenář bez zámku, roztržené čtení dá nanejvýš jednu hodnotu s jiným `n`. */
#define VC10_WINDOW_MS 10000u
/* Vrátí počet vzorků posledního uzavřeného okna a do *uv jeho průměr [µV]; 0 = žádné okno nebo
 * okno starší než 3 × VC10_WINDOW_MS (ADS neodpovídá) -- *uv pak 0. */
uint16_t vc10_get(int32_t *uv);

/* ── Požadavek na obrazovku (UART -> UiTask): 3 = main, 4 = clear ──────── */
extern volatile uint8_t g_screen_req;
/* Injektor doteku pro diagnostiku (UART `tap <idx>`) — viz definice ve
 * `freertos.c`. Zapisuje UartTask, cte a nuluje VYHRADNE UiTask. */
extern volatile int8_t  g_tap_btn_req;
extern volatile int32_t g_tap_xy_req;   /* -1 = nic; jinak (x<<16)|y v souradnicich UI */
extern volatile int16_t g_bl_override;  /* -1 = jas podle nastaveni; vysetrovatel vlivu ho docasne prepise */
/* Export vsech oken na SD (UART `screenshot all`) — viz definice ve `freertos.c`. */
extern volatile int16_t  g_shot_view_req;
extern volatile uint32_t g_shot_view_done;
extern volatile int16_t  g_shot_view_got;    /* F-0303: skutecne vykreslene okno posledniho pozadavku (UART `view`) */

/* ── Požadavek na reset Allan/Histogram/Trend akumulace (UART "meas reset" ->
 * UiTask). Stejný důvod jako `g_screen_req`: `screen_main.c` stav smí měnit
 * jen UiTask (kreslí ho, není thread-safe). Servisuje `StartUiTask`. ─────── */
extern volatile uint8_t g_stats_reset_req;
/* VBAT se normalne meri 1x za VBAT_PERIOD_S (600 s; mustek VBAT zatezuje clanek jen po dobu prevodu, STATUS #322). Dokud je
 * otevrene okno Kalibrace / pruvodce, nastavuje UiTask tenhle priznak a meri se kazdou sekundu, aby slo korekci ladit zive. */
extern volatile uint8_t g_vbat_fast;
/* v0.45.23: web / SCPI (`SENS:FREQ:DUAL 1`, IPC_CFG_DUAL) chce merit OBA kanaly; zapisuje UartTask / ipc_service, cte UiTask
 * (`app_gpsdo_tick` -> fpga_freq_dual_req). Nepersistuje se. */
extern volatile uint8_t g_dual_web;

/* ── Kmitočet z FPGA (FpgaTask -> UiTask) ──────────────────────────────── */
extern volatile char    g_freq_text[48];
extern volatile char    g_freq_info[64];
extern volatile uint8_t g_freq_dirty;
/* 1 = varovny pruh (zadani UI §12) prave lezi v pasu nejistoty pod velkym
 * cislem -> `screen_main_redraw_uncert` tam NESMI kreslit σ+N. Vlastnika
 * pixelu ma vzdy jen jeden; jinak se dve vrstvy prebijeji. */
extern volatile uint8_t g_freq_stale;      /* 1 = ztráta signálu -> UI ztlumí */
/* Numericky vybrany zdroj pro headline + statistiky (#1) — plní FpgaTask, čte screen_main. */
extern volatile uint64_t g_freq_x100000;   /* kmitočet × 1e5 (dělička /4 nebo /16 už zahrnuta) */
extern volatile uint32_t g_freq_seq;       /* SEQUENCE posledního platného rámce (kadence vzorků) */
extern volatile uint8_t  g_freq_valid;     /* 1 = platné měření (CRC+VALID+FRESH) */
/* Surová reciproká dvojice pro HI-RES headline (víc desetin než zaokrouhlené `x100000`). */
extern volatile uint64_t g_freq_edges;     /* počet period v okně (pin28 = /4) */
extern volatile uint64_t g_freq_gate_ns;   /* skutečná délka okna [ns] — jen zobrazení */
extern volatile uint64_t g_freq_gate_ps;   /* PŘESNÁ délka okna [ps] — všechny výpočty (fpga_meas_t.gate_ps) */
extern volatile uint8_t  g_freq_hires;     /* 1 = zdroj je /4 → lze dopočítat; 0 = /16 (edge_count chybí) */
extern volatile uint8_t  g_freq_chan;      /* kanál, ze kterého je poslední přijaté měření (0 = A, 1 = B; FW >= 0x041E) */
extern volatile uint8_t  g_freq_regr;      /* 1 = poslední měření použilo regresi (podlaha přesnosti hlavního čísla, 2026-10-21) */
extern volatile float    g_win_adev;       /* v0.40.4: relativni σy(τ = hradlo) z navazujicich oken; 0 = zatim nezname (FpgaTask) */
extern volatile uint32_t g_win_adev_n;     /* pocet rozdilu oken v aktualni rade */

/* ── Stav SPI/FPGA (FpgaTask -> UiTask) ────────────────────────────────── */
extern volatile char    g_spi_text[64];
extern volatile uint8_t g_spi_ok;          /* 1 = link živá -> zeleně */
extern volatile uint8_t g_spi_dirty;

/* ── Si5356 reference (zapisuje SensorsTask z I2C1, čte diagnostika) ────── */
extern volatile uint8_t g_si5356_status;   /* reg 218: bit0 SYS_CAL, bit2 LOS_CLKIN, bit4 PLL_LOL */
extern volatile uint8_t g_si5356_ok;       /* 1 = status úspěšně přečten */
/* 🔴 STICKY stav reference (registr 247), LATCH V FIRMWARE.
 * Registr 218 je ŽIVÝ, takže krátký výpadek 10 MHz mezi dvěma čteními (2×/s)
 * byl dosud NEVIDITELNÝ — a u kmitočtového normálu to znamená, že měření
 * pořízená mezitím jsou neplatná, aniž by to kdokoli poznal.
 * ⚠️ Drží se i v firmware (ne jen na čipu), aby uživatelské vynulování mohlo
 * proběhnout vědomě: `g_si5356_clr_req` → obslouží SensorsTask (vlastník I2C1).
 * ⚠️ `SI5356_LOS_XTAL` se do latche NEPOUŠTÍ — krystal není osazen, bit je
 * trvale 1 a zaplevelil by hlášení napořád. */
extern volatile uint8_t g_si5356_sticky;   /* reg 247, kumulativně (bez LOS_XTAL) */
extern volatile uint8_t g_si5356_clr_req;  /* 1 = vynulovat sticky (žádost pro SensorsTask) */
/* Automatická re-inicializace Si5356 při trvalé ztrátě zámku (STATUS #295, `si5356_lock_watch`
 * ve freertos_task_sensors.c). Píše jen SensorsTask; `status` řádek REFERENCE. */
#define SI5356_REINIT_RES_NONE   0u   /* žádný pokus */
#define SI5356_REINIT_RES_LOCK   1u   /* po initu bez LOS_CLKIN/PLL_LOL */
#define SI5356_REINIT_RES_FAULT  2u   /* zápisy OK, ale po initu stále FAULT (nebo status nečten) */
#define SI5356_REINIT_RES_WRERR  3u   /* některý zápis neACKoval */
#define SI5356_REINIT_RES_NACK   4u   /* čip neodpověděl na 0x70 */
extern volatile uint32_t g_si5356_reinit_cnt;   /* pokusů od startu (saturuje 0xFFFF) */
extern volatile uint32_t g_si5356_reinit_ms;    /* HAL tick posledního pokusu */
extern volatile uint8_t  g_si5356_reinit_res;   /* SI5356_REINIT_RES_* posledního pokusu */
extern volatile uint8_t  g_si5356_locked_once;  /* 1 = od startu aspoň jednou bez FAULT */

/* ── RTC (zapisuje defaultTask přes rtc_app_tick, čte UART/UI) ───────────────
 * RTC běží z LSE (32.768 kHz), disciplinuje se z GPS UTC. Text "YYYY-MM-DD HH:MM:SS".
 * g_rtc_synced: 1 = už srovnán z GPS, 0 = volný běh od bootu. */
extern volatile char    g_rtc_text[24];
extern volatile uint8_t g_rtc_synced;
/* ── Rucni nastaveni RTC (SCPI `SYST:DATE`/`SYST:TIME`) ─────────────────────────
 * ⚠️ RTC registry vlastni VYHRADNE defaultTask (`rtc_app_tick`) — SCPI bezi
 * v UartTasku a NESMI do nich sahat. Zapise proto jen pozadavek a defaultTask ho
 * aplikuje. Stejny vzor jako `g_ui_cfg_req` pro stav mereni.
 * ⚠️ Rucne nastaveny cas prezije jen do dalsiho GPS fixu — GPS je autoritativni
 * a `rtc_try_sync` ho prepise (prvni fix hned). Rucni set ma tedy smysl jen bez
 * antény; SCPI to hlasi v odpovedi `SYST:TIME?` nepremo pres `g_rtc_synced`. */
extern volatile uint16_t g_rtc_set_y;    /* rok 2000..2099 */
extern volatile uint8_t  g_rtc_set_mo, g_rtc_set_d;
extern volatile uint8_t  g_rtc_set_h, g_rtc_set_mi, g_rtc_set_s;
extern volatile uint8_t  g_rtc_set_pend; /* bit0 = nastav datum, bit1 = nastav cas */
/* Lokalni cas dle casove zony (Nastaveni): rtc_app_tick aplikuje g_tz_offset_h
 * na UTC (vc. prehoupnuti data) -> g_rtc_text_local + g_tz_label ("UTC"/"UTC+2").
 * Hlavni obrazovka + screensaver ctou local; GPS okno + diag zustavaji UTC. */
extern volatile char    g_rtc_text_local[24];

/* ── Sitova konfigurace (okno Sit, s_view=35). Persist v syscfg blobu (W25Q).
 * ⚠️ Dnes je to POUZE ULOZENA KONFIGURACE — nic ji nekonzumuje, protoze ETH je
 * blokovana hardwarem (PHY dostava 10 MHz misto 25, viz ETH_BRINGUP_CHECKLIST
 * §2). Az bude clock spraveny a prijde lwIP (etapa F5), pouzije se beze zmeny:
 * `g_net_dhcp` -> `dhcp_start()` vs `netif_set_addr()`. Adresy v HOST poradi
 * (0xC0A80164 = 192.168.1.100). */
extern volatile uint8_t  g_net_dhcp;      /* 1 = DHCP klient, 0 = staticka adresa */
extern volatile uint32_t g_net_ip;        /* staticka IP */
extern volatile uint32_t g_net_mask;      /* maska */
extern volatile uint32_t g_net_gw;        /* brana */
extern volatile char    g_tz_label[8];
extern volatile int8_t  g_tz_offset_h;    /* -12..+14 h, persist BKP_DR6 (UiTask pise, defaultTask cte) */
extern volatile uint8_t g_tz_auto;        /* 1 = AUTO CET/CEST (EU pravidlo), persist BKP_DR6 bit7 */

/* ── Uložené UI nastavení (persist v RTC BKP_DR1) ───────────────────────────
 * bit0 mode, bit1 chan, bity2:3 gate, bit4 running. UiTask (screen_main_button_action)
 * ho přepakuje při změně tlačítka + nastaví dirty; defaultTask (rtc_save_uicfg_if_dirty)
 * zapíše do BKP. Načtení z BKP dělá MX_RTC_Init před schedulerem. */
extern volatile uint8_t g_ui_cfg;
extern volatile uint8_t g_ui_cfg_dirty;
/* ── Dalkove nastaveni stavu mereni (SCPI `SENS:FREQ:GATE/CHAN`, `INIT`/`ABOR`).
 * ⚠️ Stav mereni (`st` v screen_main.c) vlastni VYHRADNE UiTask — SCPI bezi
 * v UartTasku, takze do nej NESMI sahat primo. Misto toho zapise POZADAVEK
 * (stejne kodovani jako `g_ui_cfg`) a UiTask ho aplikuje ve svem tiku
 * (`screen_main_apply_cfg_req`) vcetne prekresleni footeru. Stejny vzor jako
 * `g_screen_req` pro kresleni. */
extern volatile uint8_t g_ui_cfg_req;       /* pozadovana hodnota (kodovani g_ui_cfg) */
extern volatile uint8_t g_ui_cfg_req_pend;  /* 1 = ceka na aplikaci UiTaskem */

/* ── Systemove nastaveni (persist v RTC BKP_DR2) ────────────────────────────
 * Jas displeje (0-255, backlight PWM pres ATTINY), globalni mute zvuku a auto-dim
 * (ztlumeni po necinnosti). UiTask (okno Nastaveni) meni + nastavi dirty;
 * defaultTask (rtc_save_syscfg_if_dirty) zapise do BKP. Nacteni z BKP dela
 * MX_RTC_Init pred schedulerem. */
/* 🔴 Vysledek bring-upu displeje z `main.c`. 0 = OK, jinak `BOOTLED_STEP_*`
 * kroku, ktery selhal.
 * PROC to existuje: selhani bring-upu NENI fatalni — `main.c` udela
 * `goto display_skip` a pristroj bezi DAL (dotyk, UART, mereni, CM4). Displej
 * je pritom cerny a `[ERR] ...` hlasky z bring-upu se NIKAM nedostanou, protoze
 * konzole jede po USB CDC, ktere v te chvili jeste neni vyctene. Bez tohohle
 * priznaku nelze u cerneho displeje zjistit, jestli selhal panel, nebo se jen
 * nic nekresli (nalezeno 2026-09-01 pri hledani prave takove poruchy). */
extern volatile uint8_t g_display_init_step;
/* Pocet podteceni FIFO LTDC (definovano v `app/hal/stm32/prim_stm32_hal.c`,
 * cteno pri kazdem flipu). Nenulove = LTDC nestiha nacitat pixely z pameti ->
 * POSKOZENE SNIMKY na panelu, tedy problem PROPUSTNOSTI, ne kreslicího kodu.
 * Most pres globál, protoze Core vrstva nema `app/` na include ceste. */
extern volatile uint32_t g_ltdc_underrun;
/* Diagnostika DMA2D (audit F-0033) — za normalniho provozu vse nulove.
 * Definice v `CM7/app/hal/stm32/prim_stm32_hal.c`. */
extern volatile uint32_t g_d2d_errors;
extern volatile uint32_t g_d2d_timeouts;
extern volatile uint32_t g_ltdc_flip_timeouts;
extern volatile uint32_t g_d2d_wait_max_cyc;   /* nejdelsi cekani, takty jadra */
/* Kolikrat cekani na DMA2D preteklo `D2D_SPIN_FAST` (levny spin bez cteni
 * casovace) a padlo do POMALE, casove ridene vetve `d2d_wait()`. Od F-0140
 * (copy-forward kopiruje plnosirkove pruhy, vic dat) tam padaji i bezne
 * partial redrawy, ne jen celoobrazovkove — proto tahle vetev od 2026-09-24
 * mezi kontrolami pousti scheduler (`osDelay(1)`), aby se cekani na HW
 * prestalo pocitat jako "UiTask zanepraznen" (zmereno: CPU% ~65 -> 80-93 %
 * po F-0140, beze zmeny skutecne prace — cistý dusledek delsiho busy-spinu). */
extern volatile uint32_t g_d2d_slow_entries;
/* Mrtvy cas DMA2D mezi AXI pristupy (`DMA2D_AMTCR.DT`) — brani tomu, aby DMA2D
 * vyhladovel LTDC pri copy-forwardu. 0 = vypnuto. Ladi se za behu (`d2ddt`). */
extern volatile uint8_t  g_d2d_deadtime;
void prim_stm32_set_deadtime(uint8_t dt);
/* Diagnostika F-0140: porovna DVA framebuffery pixel po pixelu a vrati pocet
 * odlisnych pixelu + obalovy obdelnik odlisnosti. Odlisuje dve vady, ktere
 * vypadaji stejne ("problikne"): POSKOZENY SNIMEK pri scan-outu (buffery se
 * shoduji, vada vznikla az cestou na panel) vs. NESOULAD BUFFERU (jeden drzi
 * stary obsah -> problikne pokazde, kdyz na nej prijde rada). ⚠️ Cte ~1,5 MB
 * SDRAM a invaliduje cache — volat JEN z UartTasku (neni hlidany watchdogem). */
uint32_t prim_stm32_fb_compare(int a, int b, int16_t *bx, int16_t *by,
                               int16_t *bw, int16_t *bh);
int prim_stm32_front_index(void);
int prim_stm32_back_index(void);
uint32_t prim_stm32_fb_back_count(int i);       /* kolikrat byl buffer cilem copy-forwardu */
uint32_t prim_stm32_fb_last_copy_rects(void);   /* 0 = nic, 0xFFFFFFFF = plna kopie */
uint32_t prim_stm32_fb_full_copies(void);
/* Rozklad podteceni FIFO na faze `prim_stm32_present()` (F-0140):
 * 0 = pri kresleni aplikace, 1 = pri cekani na dokresleni, 2 = kolem flipu,
 * 3 = BEHEM copy-forwardu. Rozlisuje „aplikace kresli moc" od „copy-forward
 * zabira sbernici" — tedy dve UPLNE jine opravy. */
uint32_t prim_stm32_ur_phase(int i);
/* Kolikrat se seznam dirty obdelniku slucoval na pasy misto plne kopie snimku (`fbdiff`, STATUS #435 krok 2). */
uint32_t prim_stm32_fb_coalesced(void);
/* Kolikrat se glow nevykreslil, protoze oblast prekrocila strop masky
 * (`glow.c`). ⚠️ MUSI zustat 0 — prekroceni je jinak TICHE. Vypisuje `status`. */
extern uint32_t g_prim_glow_skipped;

extern volatile uint8_t g_brightness;    /* jas 0-255 (default 200) */
extern volatile uint8_t g_sound_muted;   /* 1 = zvuk vypnut (default 0) */
extern volatile uint8_t g_autodim_en;    /* 1 = auto-dim po necinnosti (default 1) */
extern volatile uint16_t g_autodim_sec;  /* prodleva auto-dim [s] (default 60, preset 15..600) */
extern volatile uint8_t g_theme_idx;     /* schema 0..4 = tmave/svetle/stredni/obrys/kontrast (UI_THEME_*, BKP_DR6 bit0+bity9:10) */
extern volatile uint8_t g_lang_en;       /* 0 = cesky (default), 1 = english (BKP_DR6) */
extern volatile uint8_t g_anim_enabled;  /* 1 = animace ZAP (default), 0 = okamzity skok (okno Animace, BKP_DR6 bit8) */

/* Stav linek I2C4 pro `status` (bit0 SCL, bit1 SDA, bit2 BUSY) — viz
 * freertos_task_ui.c. Cte se primo z IDR/ISR, takze rekne pravdu i o zaseknute
 * sbernici (dotyk + TMP117 0x48 + ATTINY podsviceni jsou vsichni na I2C4). */
uint8_t i2c4_line_state(void);

/** 1 = bezi `i2cspeed` (mereni chybovosti I2C4 podle taktu). Ostatni konzumenti
 *  I2C4 (touch a jas v UiTask, TMP117 0x48 v SensorsTask) musi po tu dobu bus
 *  nechat na pokoji — viz komentar u definice ve `freertos.c`. */
extern volatile uint8_t g_i2c4_sweep;
/* Bezpodminecne uvolneni sbernice (9 taktu + STOP) a tvrdy reset periferie
 * pres APB4RSTR. Obojí volat POD `i2c4MutexHandle`. Definice ve
 * `freertos_task_ui.c`, pouziva je i stupnovana diagnostika `i2c4` v UartTasku. */
void i2c4_bus_clear(void);
void i2c4_hw_reset(void);
/* 1 = diagnosticky build bez runtime zapisu na ATTINY (experiment k mrtve I2C4). */
int i2c4_diag_no_attiny_write(void);
/* Pocitadla zapisu jasu na ATTINY + stav ztlumeni — bez nich nejde overit,
 * jestli test zapisu vubec neco zapsal (pri sporici se zapis nekona). */
void i2c4_bl_stats(uint32_t *ok, uint32_t *skip, uint8_t *dimmed);
/* Graficke efekty: bitmaska g_fx_enabled (okno Animace -> EFEKTY). Definice
 * bitu + globalu v samostatnem bezzavislostnim headeru (sdili firmware i app). */
#include "fx_flags.h"
extern volatile uint8_t g_sys_cfg_dirty; /* 1 = zmena -> defaultTask ulozi do BKP */
/* Ulozeny vysledek self-survey (persist v syscfg flash blobu, zapisuje se na STOP;
 * survey_stop() plni, syscfg_load obnovuje). g_survey_valid=1 -> data platna. */
extern volatile uint8_t  g_survey_valid;
extern volatile uint32_t g_survey_n;
extern volatile double   g_survey_lat, g_survey_lon;
extern volatile float    g_survey_alt, g_survey_spread;
extern volatile uint8_t g_reboot_req;    /* 1 = softwarovy restart (Menu->Restart); provede defaultTask */
extern volatile uint8_t g_syscfg_bkp_valid; /* 1 = syscfg BKP platna pri bootu (warm reset) -> syscfg_load netahne z flash */

/* ── Diagnostika resetu + selftest (24/7 auto-recovery reporting) ───────────
 * g_reset_rsr = RCC->RSR zachycene v main.c (pak RMVF clear -> priste cerstve).
 * g_crash_text = crash black-box z BKP_DR3..5 ("stack:UiTask" / "malloc fail"),
 * prazdny = zadny zaznam. g_selftest_res: 0 = nespusten, 1 = PASS, 2 = FAIL. */
extern volatile uint32_t g_reset_rsr;
extern volatile char     g_reset_text[12];  /* dekodovana pricina ("WATCHDOG!"...) */
extern volatile uint8_t  g_reset_bad;       /* 1 = IWDG/WWDG (cervene v Health) */
extern volatile char     g_crash_text[16];
/* Detail posledniho HardFaultu nebo MemManage/BusFault/UsageFault (crash black-box,
 * BKP_DR4/5/7/8/9): PC, CFSR, MMFAR/BFAR +
 * LR = ODKUD se skocilo (faulting PC casto nic nerekne) a HFSR (bit31 DEBUGEVT
 * = fault zpusobila ladici sonda, ne kod). Tiskne UART `status`. */
extern volatile uint32_t g_crash_pc, g_crash_cfsr, g_crash_bfar;
extern volatile uint32_t g_crash_lr, g_crash_hfsr;
extern volatile uint8_t  g_selftest_res;
/* Per-test vysledky selftestu (0=nespusten, 1=PASS, 2=FAIL). Poradi = poradi
 * volani v run_selftests: [0]=CRC16, [1]=hystereze /4<->/16, [2]=GPS parser,
 * [3]=format/histogram (screen_main), [4]=Maidenhead lokator (app_gpsdo),
 * [5]=kalendar/DST (rtc_selftest), [6]=datalog zaznam+CRC+cas (datalog_selftest),
 * [7]=Math/limity (meas_math #43/#44), [8]=setup sanitizace (#54),
 * [9]=autocal verdikt (#68), [10]=prezentace mereni (meas_present #67),
 * [11]=SCPI parser (scpi_selftest #25), [12]=IPC seqlock+ring (ipc_selftest #19/#20),
 * [13]=vzory + pocitani chybnych bitu (membench_selftest, okno PAMETI).
 * Zobrazuje okno Selftest (menu) — pri zmene poradi aktualizuj i jeho popisky. */
#define SELFTEST_N 16
extern volatile uint8_t  g_selftest_detail[SELFTEST_N];
/* g_cm4_absent = 1: CM4 (domena D2) nenabehl behem boot handshake (prazdna/vadna
 * bank2 nebo BCM4=0 v option bytes). Displej bezi na CM7 -> pokracujeme degradovane
 * misto tiche tmy (Error_Handler). Ukazuje se v Health karte System + SYS pill amber. */
extern volatile uint8_t  g_cm4_absent;
/* g_cm4_alive = 1: CM4 heartbeat v IPC snapshotu roste (< ~3 s) -> CM4 bezi A
 * komunikuje pres SRAM4. Nastavuje defaultTask z ipc_cm4_alive() (#20). Rozlisuje
 * "nabehl a mluvi" (alive) od "D2 ready ale IPC ticho" (absent=0, alive=0). Dokud
 * bez beziciho CM4 zustava 0. (CM4 od 2026-08-14 na HW BEZI — driv se myslelo,
 * ze nebootuje, ale maskoval ho pripojeny debugger; viz CLAUDE.md Dvoujadro.) */
extern volatile uint8_t  g_cm4_alive;
extern volatile uint8_t  g_cm4_net_up;   /* 1 = ETH link UP (z CM4, IPC v5, F1); Health "NET:" */
extern volatile uint8_t  g_cm4_eth_ok;   /* 1 = HAL_ETH_Init na CM4 proslo (IPC v6, F3) */
extern volatile uint32_t g_cm4_phy_id;   /* PHY ID z CM4 pres MDIO; 0x0007C131 = LAN8742A */
extern volatile uint8_t  g_cm4_ipc_ver;  /* IPC_VERSION obrazu CM4; != IPC_VERSION => nesoulad bank */
extern volatile uint8_t  g_web_ctrl_en;  /* vzdalene OVLADANI: 0 = zakazano, 1 = povoleno s heslem, 2 = povoleno BEZ hesla (F-0315); cteni je vzdy */
extern volatile char     g_web_user[16]; /* prihlasovaci jmeno pro web (HTTP Basic); TCP 5025 jmeno ani heslo nema */
extern volatile char     g_web_pass[20]; /* heslo (HW RNG, 10 znaku, F-0309); "" = nevygenerovano */
/* g_cm4_stall_count = kolikrat CM4 prestal odpovidat PO tom, co uz jednou zil
 * (hrana alive->dead, defaultTask). Rozlisuje "nikdy nenabehl" (g_cm4_absent) od
 * "bezel a zasekl se" — druhe je pro CM4 vlastni IWDG2 (self-reset), CM7 to jen
 * pozoruje + loguje "stall:CM4" (NEsahá na crash black-box, ten je o resetu CM7). */
extern volatile uint32_t g_cm4_stall_count;
int run_selftests(void);   /* pure-logic testy (boot + UART "selftest"); 1 = vse OK */

/* ── RTOS zdraví (zapisuje UiTask ~2×/s, čte diagnostika) ───────────────── */
extern volatile uint32_t g_rtos_heap_free; /* xPortGetFreeHeapSize() [B] */
extern volatile uint32_t g_rtos_heap_min;  /* min-ever-free heap [B] */
extern volatile uint32_t g_rtos_cpu_pct;   /* zátěž CPU [%] (100 - idle) */
extern volatile uint32_t g_uptime_s;       /* doba běhu [s] */
/* Pocet detekci vypadku HSE (CSS). Nenulove = casova zakladna neplati. */
extern volatile uint16_t g_css_fail;

/* ── Kontrola napajeni a hodin z bootu (audit F-0001) ──────────────────────
 * Plni `pwrclk_check()` v `main.c` (USER CODE), cte UART `status`.
 * Overuje DOSAZENY stav registru, ne navratovou hodnotu HAL — viz freertos.c. */
#define PWRCLK_BAD_SUPPLY    (1u << 0)  /* PWR_CR3 nenese ocekavanou konfiguraci napajeni */
#define PWRCLK_BAD_SMPSEXT   (1u << 1)  /* SMPSEXTRDY = 0 (externi vetev SMPS nepripravena) */
#define PWRCLK_BAD_ACTVOS    (1u << 2)  /* ACTVOSRDY = 0 (regulator neustalen) */
#define PWRCLK_BAD_VOS0      (1u << 3)  /* VOS0 neni aktivni (VOS!=scale1+ODEN nebo VOSRDY=0) */
#define PWRCLK_BAD_SYSCLK    (1u << 4)  /* SYSCLK != 480 MHz */
#define PWRCLK_BAD_HCLK      (1u << 5)  /* HCLK (AXI) != 240 MHz */
#define PWRCLK_BAD_LATENCY   (1u << 6)  /* FLASH latency != 4 WS */
/* Kompenzacni cela I/O (SYSCFG CCCSR) a CSI, ktery ji napaji. 1 = nabehlo. */
extern volatile uint16_t g_flightrec_lost;    /* zahozene dumpy (F-0018) */
/* Dumpy, ktere se do flash dostaly AZ PO RESTARTU pres SDRAM staging (F-0018).
 * Nenulove = predchozi beh skoncil pretečenim zasobniku nebo vycerpanim heapu
 * a zaznam se zachranil dvoufazovym zapisem. */
extern volatile uint16_t g_flightrec_staged;

extern volatile uint16_t g_tmp117_cfg_fail;   /* nezdarena konfigurace TMP117 (F-0022) */
extern volatile uint8_t  g_csi_ready;
extern volatile uint8_t  g_iocomp_ready;
/* VREFBUF (reference ADC3) a vernost VREF+ (STATUS #384/#385, pozadavky HW rev. 2.1): zapis main.c (start) a SensorsTask, cte `status`. */
extern volatile uint8_t  g_vrefbuf_boot_ok;   /* 1 = VRR nabehl uz pri startu v main.c */
extern volatile uint8_t  g_vrefbuf_retry;     /* pocet opakovanych zapnuti ze SensorsTasku (strop VREFBUF_RETRY_MAX) */
extern volatile uint32_t g_vref_bad_n;        /* pocet cyklu ADC3 (1 Hz) s VREF+ mimo VREF_OK_MIN..MAX_MV */
extern volatile uint16_t g_vref_bad_mv;       /* posledni VREF+ mimo meze [mV] */
extern volatile uint8_t  g_pwrclk_bad;        /* 0 = vse sedi */
extern volatile uint32_t g_pwrclk_sysclk_hz;
extern volatile uint32_t g_pwrclk_hclk_hz;
extern volatile uint8_t  g_pwrclk_wrhighfreq; /* FLASH_ACR.WRHIGHFREQ [5:4] (F-0006) */
/* Ktere okno UI je prave otevrene + kolikrat se okno zmenilo. Slouzi
 * k odliseni "dotyk neprisel" od "okno se otevrelo a hned zavrelo". */
extern volatile uint8_t  g_ui_view;
extern volatile uint32_t g_ui_view_changes;

/* Pozadavky na blokujici QSPI operace — nastavuje UI (dotyk), provadi UartTask.
 * ⚠️ Z UiTasku je NESMIS volat primo: kresli a ma watchdog heartbeat (2,5 s),
 * zatimco `errlog_erase` trva jednotky sekund. Viz `qspi_req_service()`. */
extern volatile uint8_t  g_datalog_store_req;
extern volatile uint16_t g_datalog_period_req;
extern volatile uint8_t  g_errlog_erase_req;
extern volatile uint8_t  g_qspi_req_busy;
void qspi_req_service(void);

/* ── Task implementace ─────────────────────────────────────────────────── */
/* CubeMX generuje StartUartTask/StartI2C4 stuby ve freertos.c; jejich USER CODE
 * tělo jen zavolá tyto implementace -> CubeMX regen build NErozbije (žádná
 * duplicita symbolu, jména se nekryjí s generovanými StartXxx). */
void UartTask_run(void *argument);         /* freertos_task_uart.c */
void SensorsTask_run(void *argument);      /* freertos_task_sensors.c */

/* Ručně vytvořené tasky (osThreadNew v USER CODE RTOS_THREADS) -> CubeMX je
 * negeneruje, definované přímo v split souborech. */
void StartUiTask(void *argument);          /* freertos_task_ui.c */
void StartFpgaTask(void *argument);        /* freertos_task_fpga.c */
void DacTask_run(void *argument);          /* freertos_task_sensors.c — dither DAC OCXO, vychozi 100 Hz, max 200 Hz (STATUS #317) */

/* ── Run-time stats časová báze (freertos_hooks.c) ─────────────────────── */
void RunTimeStats_Init(void);
uint32_t RunTimeStats_GetCount(void);

/* Teplotni rekalibrace TDC (freertos_task_fpga.c) — pro radek `status`. */
extern volatile uint32_t g_tdc_recal_count;   /* pocet teplotnich rekalibraci TDC */
extern volatile uint8_t  g_tdc_recal_hold;    /* #411: 1 = teplotni rekalibrace odlozena (bezi `fpga lin cal`) */
extern volatile int16_t  g_tdc_cal_temp_c10;  /* teplota posledni kalibrace, ×10 °C */
extern volatile uint32_t g_tdc_bootcal_count; /* v0.45.51 (#410): kalibraci TDC po ustaleni hodin (start STM / vypadek hodin) */
/* Prah driftu FPGA teploty pro rekalibraci TDC [°C]. Jediny zdroj: cte ho rekalibrace (freertos_task_fpga.c)
 * i pilulka CAL v hlavicce (screen_main.c, U28 revize UI 2026-11-26: od prahu je tabulka „stara"). */
#define TDC_RECAL_DELTA_C   3.0f
extern volatile uint32_t g_tdc_spike_count;   /* pocet oken vyrazenych jako obri-bin artefakt (cesta A) */

#endif /* INC_FREERTOS_SHARED_H_ */
