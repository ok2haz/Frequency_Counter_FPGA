#pragma once
/**
 * @file app_gpsdo.h
 * @brief Entry points for the libui-based GPSDO screens (main + diagnostics).
 *
 * Rendering and touch handling must happen from a single context (UiTask).
 */

#include <stdbool.h>
#include <stdint.h>

#include "encoder.h"   /* encoder_ev_t — udalost predava volajici (UiTask) */

/** One-time init: bind libprim to the framebuffer, build static caches. */
void app_gpsdo_init(void);

/** Render the main screen into the hardware framebuffer (selects main view). */
void app_gpsdo_render_main(void);

/** Render the diagnostics screen (comm test, TMP117 temps, ADC). */
void app_gpsdo_render_diag(void);

/** Render the GPS/GNSS info screen (live: FIX/sats/HDOP/time/pos; GNSS pill). */
void app_gpsdo_render_gps(void);

/** Render the System Health screen (RTOS/heap/stacks/I2C/links; SYS pill). Live. */
void app_gpsdo_render_health(void);

/** Render the memory-usage submenu (opened from System Health "PAMET >"). Live.
 *  Interni FLASH/RAM (linker), RTOS heap, externi SDRAM 32 MB + W25Q 64 MB (JEDEC). */
void app_gpsdo_render_mem(void);

/** Render the histogram window (opened by tapping the Allan card on main).
 *  Distribution of fractional deviation y = (f-f0)/f0. */
void app_gpsdo_render_histogram(void);

/** Render the settings window (opened from System Health "NASTAVENI").
 *  Sound mute (alarm), display brightness, auto-dim on/off + delay. RTC BKP persist. */
void app_gpsdo_render_settings(void);

/** Render the fullscreen trend window (tap trend card on main): full ring history. */
void app_gpsdo_render_trend(void);

/** Render the "About" window (from Settings): FW/build/authors/uptime/selftest. */
void app_gpsdo_render_about(void);

/** Render the Menu hub (from main MENU button): grid of buttons to all windows. */
void app_gpsdo_render_menu(void);

/** Selftest of pure app helpers (Maidenhead locator). Part of UART "selftest". */
bool app_gpsdo_selftest(void);

/** Screensaver hodiny (auto-dim): velke RTC hodiny na cernem pozadi. UiTask
 *  vola enter pri usnuti (dim) a exit pri probuzeni — exit obnovi predchozi okno. */
void app_gpsdo_enter_screensaver(void);
void app_gpsdo_exit_screensaver(void);

/** Boot splash: logo + FW/build + prubeh selftestu. UiTask vola jednou pri startu
 *  (app_gpsdo_boot_splash), pak periodicky _tick (aktualizuje jen selftest radek). */
void app_gpsdo_boot_splash(void);
void app_gpsdo_boot_splash_tick(void);

/** Clear the framebuffer to the background color. */
void app_gpsdo_clear(void);

/**
 * @brief Handle a screen-space touch-down at (x,y). Switches between main and
 *        diagnostics via the MENU / back buttons.
 * @return true if a button was hit and the screen was re-rendered.
 */
bool app_gpsdo_handle_touch(int16_t x, int16_t y);

/** Vykresli + flipne okno `v` (interni `render_view()`) — pro export vsech
 *  oken na SD (UART `screenshot all`) a UART `view`. Volat VYHRADNE z UiTasku.
 *  F-0303: `v` mimo 0..255 = hlavni obrazovka (drive se oriznul na uint8_t). @return skutecne vykreslene okno (s_view). */
int  app_gpsdo_render_view_for_shot(int v);

/** #90 — po `app_gpsdo_handle_touch()` rika, jestli trefeny prvek byl opakovatelny
 *  „−/+" ovladac. UiTask podle toho zapne auto-repeat s akceleraci pri drzeni. */
bool app_gpsdo_touch_repeat_armed(void);

/** #90 — dlouhy stisk (>=600 ms) na (x,y) = protejsek dlouheho stisku encoderu.
 *  Dnes no-op mimo +/- (AUTO-TRIGGER ceka na vstupni modul #78); hook pro paritu.
 *  @return true pokud se neco obslouzilo. */
bool app_gpsdo_handle_touch_long(int16_t x, int16_t y);

/** Obsluha rotacniho encoderu (Faze A). Vola VYHRADNE UiTask, ~100 Hz.
 *  @return 1 = neco se prekreslilo -> flipnout snimek. */
/** Obsluzi UZ VYCTENOU udalost encoderu (fokus / navigace / aktivace).
 *  @return 1 = neco se vykreslilo.
 *
 *  🔴 Udalost se PREDAVA, nepolluje se uvnitr: `encoder_poll()` je
 *  JEDNOKONZUMENTOVE API (druhy konzument si udalosti krade) a UiTask ji
 *  potrebuje videt DRIV — kvuli probuzeni z auto-dimu/sporice. */
int app_gpsdo_handle_encoder(const encoder_ev_t *ev);

/** Diagnostika registru zameritelnych tlacitek (UART `status`).
 *  ⚠️ `overflow` = 1 znamena, ze v nekterem okne je tlacitek vic nez `cap`
 *  a ta na konci NEJDOU zamerit encoderem — bez tohohle by to bylo tiche. */
void app_gpsdo_btnreg_stats(uint8_t *peak, uint8_t *overflow, uint8_t *cap);

/** Postup rekonstrukce ADEV pyramidy z datalogu (UART `status`).
 *  Dokud bezi, ZIVE vzorkovani statistiky STOJI — proto to musi byt videt.
 *  Kterykoli ukazatel smi byt NULL. @return `SEED_PROG_*`.
 *  ⚠️ Cekani na prvni realne mereni (F-0189) NENI beh: zive vzorkovani
 *  (i SIM fallback) pritom jede, takze se hlasi zvlast.
 *  ⚠️ Zdanlive vysoka hodnota `total` proti `done` je normalni: zaznamy bez
 *  platneho mereni (freq==0 / SIM) se preskakuji, takze `done` roste pomaleji. */
#define SEED_PROG_IDLE     0   /* nebezi (hotova, preskocena z jineho duvodu) */
#define SEED_PROG_RUN      1   /* vklada zaznamy, zive vzorkovani stoji */
#define SEED_PROG_WAIT     2   /* ceka na prvni realne mereni (reference signalu) */
#define SEED_PROG_SKIP_POR 3   /* preskocena: start po zapnuti napajeni (POR/BOR) */
int app_gpsdo_stats_seed_progress(uint32_t *done, uint32_t *left, uint32_t *total);
/** V1: brana Allan pyramidy podle ustaleni reference (UART `meas gate on|off`, `status full`). */
extern volatile uint8_t g_stats_refgate_en;

/** Hloubka navigacniho zasobniku (ZPET) pro UART `status`.
 *  @param peak     nejhlubsi dosazene zanoreni
 *  @param overflow 1 = zasobnik nekdy pretekl -> ZPET vedlo jinam, nez odkud se otevrelo
 *  @param cap      kapacita zasobniku
 *  Kterykoli ukazatel smi byt NULL. */
void app_gpsdo_nav_stats(uint8_t *peak, uint8_t *overflow, uint8_t *cap);

/** Kolikrat obsluha encoderu skutecne kreslila (diagnostika problikavani). */
uint32_t app_gpsdo_encoder_draws(void);

/** Citace kreslicich zdroju hlavni obrazovky (hledani problikavani).
 *  Poradi: [0]=flip [1]=flash tlacitka [2]=stats anim [3]=trend anim
 *          [4]=SYS xfade [5]=velke cislo [6]=encoder. Pole aspon 7 prvku.
 *  ⚠️ Cist pres UART dvakrat a odecist — zadna sonda (halt cile zabiji I2C4). */
void app_gpsdo_ui_counters(uint32_t *out7);

/** Nejvyssi aktivni varovani (zadani UI §12); 0 = zadne. Nizsi cislo = zavaznejsi.
 *  ⚠️ Slouzi k overeni logiky pres UART `status`, bez pohledu na displej. */
uint8_t app_gpsdo_warn_active(const char **txt, int *count);

/** Periodic tick (~2 Hz from UiTask): refreshes the diagnostics values. */
void app_gpsdo_tick(void);
/** #460: okno ALLAN ukazuje pohled A×B (zapne i sber). Vola UART `xcov view` pred `view 23`. */
void app_gpsdo_allan_xview(uint8_t on);

/** Hodinovy tik (~10 Hz z UiTask): na hlavni obrazovce prekresli cas/datum z GPS
 *  + horni listu (GNSS lock / pocet druzic) pri zmene fixu. */
void app_gpsdo_tick_clock(uint32_t ms_since_boot);

/** Animace simulovaneho signal bargrafu (~10 Hz z UiTask, jen RUN, hlavni obrazovka). */
void app_gpsdo_tick_signal(void);

/** Simulace kmitoctu (~20 Hz z UiTask, jen hlavni obrazovka): per-segment dirty redraw. */
void app_gpsdo_tick_freq(void);

/** Animace/demo okno (~20 Hz z UiTask, jen s_view=24): ease-out krok RF bargrafu. */
void app_gpsdo_tick_anim(void);

/** GPSDO statistika ze simulovaneho kmitoctu: vzorkovani frakcni odchylky (~1 Hz). */
void app_gpsdo_tick_stats_sample(void);

/** GPSDO statistika: zive prekresleni trend + offset/sigma (~1 Hz). */
void app_gpsdo_tick_stats_draw(void);

/** GPSDO statistika: zive prekresleni Allan grafu (~1 Hz, tezsi render). */
void app_gpsdo_tick_allan_draw(void);

/**
 * @brief Present coalescing: jeden flip pro vsechny nahromadene zmeny z ticku.
 *        Vola UiTask na ~30 Hz gate (ticky uz neflipuji samy). Vrati 1 pri flipu.
 */
int app_gpsdo_flush(void);

/* Banner "DOTYK NEDOSTUPNY" pri trvale mrtve I2C4 (dead=1 kresli, dead=0 uklidi).
 * Vola UiTask; firmware sbernici ozivit NEUMI (ATTINY je dostupny jen po ni),
 * takze jde vylozene o to, aby uzivatel videl, ze pristroj nezamrzl. */
void app_gpsdo_touch_dead(int dead);

/** Naplanuje rekonstrukci ADEV pyramidy z datalogu — dlouha tau tak prezijou
 *  restart. Samotne cteni bezi PO DAVKACH z `app_gpsdo_tick_stats_sample`
 *  (jeden zaznam = blokujici QSPI cteni, najednou by to shodilo watchdog). */
void app_gpsdo_stats_seed_start(void);

/* ── Persist nastaveni okna MERENI (#67) ─────────────────────────────────────
 * Rezim/jednotka/nominal jsou `static` v app vrstve (jediny vlastnik = UiTask),
 * takze misto dalsiho globálu je vystaveno explicitni API a `syscfg.c` si stav
 * jen zabali do blobu. Zabaleno v jednom bajtu: bit0 = rezim (0 FREKV/1 PERIODA),
 * bity1:3 = jednotka odchylky, bity4:6 = index nominalu. */
uint8_t app_gpsdo_meas_ui_get(void);
void    app_gpsdo_meas_ui_set(uint8_t packed);

/** Kolikrat se `fmt_fixed()` musela omezit — bud dostala pocet desetin mimo
 *  podporovany rozsah 0..3, nebo by `v * 10^desetin` pretekl int32 (audit F-0053).
 *  🔴 Nenulove cislo znamena, ze se NEKDE na displeji ukazuje ZAOKROUHLENA hodnota
 *  misto pozadovane — a driv se to stavalo TISE (σ hlasila „0 Hz", STATUS #132).
 *  Cte to UART `status`; vzor je `FONTY: preskocenych glyfu` (lekce L-0017). */
uint32_t app_gpsdo_fmt_clamped(void);
