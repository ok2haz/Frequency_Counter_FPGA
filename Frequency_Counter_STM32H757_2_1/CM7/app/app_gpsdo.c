/**
 * @file app_gpsdo.c
 * @brief Glue: init libprim+HAL, drive the main and diagnostics screens, and
 *        route touch to the MENU / back buttons. Single-context (UiTask).
 */

#include "app_gpsdo.h"
#include "str_copy.h"
#include "anim.h"                /* anim_t/anim_reset/anim_set/anim_step — sdileno se screen_main.c */
#include "screens/screen_main.h"
#include "hal/stm32/prim_stm32_hal.h"
#include "sensor_stat.h"        /* g_sensors[] (hodnota + valid + statistika) */
#include "encoder.h"   /* Faze A: gesta encoderu (UI_ENCODER_NAVRH.md) */
#include "fx_flags.h"           /* g_fx_enabled + FX_* — graficke efekty (OCXO budik, holdover kuzel, spektrogram) */
#include "gps.h"                /* gps_get() — zive GPS data do GNSS okna */
#include "gpsdo.h"              /* gpsdo_get/gpsdo_hist_at — okno GPSDO TIE (s_view=45) */
#include <stdlib.h>             /* labs — okno GPSDO TIE */
#include "w25q.h"               /* w25q_read_jedec — externi flash v okne PAMET */
#include "w25q_map.h"           /* W25Q_DATA_BASE/SIZE — okno Datalog */
#include "datalog.h"            /* datalog_get_status/set_enabled — okno Datalog */
#include "denik.h"
#include "kronika.h"
#include "zaloha.h"
#include "sd_export.h"          /* stav SD + g_sd_req — okno SD karta (s_view=37) */
#include "membench.h"           /* benchmark pameti + g_membench_req — okno PAMETI (s_view=43) */
#include "sensor_hist.h"        /* sensor_hist_series — RAM historie pro okno Grafy (#31) */
#include "ipc_shared.h"         /* IPC_VERSION — detekce nesouladu bank v System Health (v6).
                                 * Cisty sdileny header (jen stdint, zadny HAL), stejny na obou jadrech. */
#include "alarm.h"              /* g_alarm_* pocitadla — okno Alarmy */
#include "si5356.h"      /* SI5356_* bitove masky — JEDINY zdroj */
#include "fpga_freq.h"          /* fpga_freq_get_last/format_val — okno Citac */
#include "xcov.h"               /* krizova kovariance A x B (#460) */
#include "sdram_log.h"          /* sdram_log_stat — okno SPOJITE MERENI (s_view=56) */
#include "calib.h"              /* g_calib, calib_load/save — okno Kalibrace */
#include "meas_math.h"          /* g_meas_cfg + Math/limity (#43/#44) — okno MATH */
#include "meas_present.h"       /* perioda/jednotky/nominal/statistika/TFOM (#67) — okno MERENI */
#include "setup.h"              /* uloz/nacti sestavu — okno SESTAVY (s_view=33) */
#include "autocal.h"            /* autokalibrace / self-check — tlacitko AUTO-CAL v Kalibraci */
#include "netsvc.h"             /* g_netsvc + ipc_netst — okno SITOVE SLUZBY (s_view=59) */
#include "syscfg.h"             /* syscfg_load — nastaveni z W25Q flash (prezije power-cycle) */
#include "cmsis_os2.h"          /* osThreadGetStackSpace (volny stack tasku) */
#include "FreeRTOS.h"           /* taskENTER_CRITICAL — atomicka publikace g_survey_* (S2) */
#include "task.h"
#include "freertos_shared.h"    /* g_freq_valid/g_freq_seq — kadence vzorku statistiky (#1) */
#include "sram1.h"              /* SRAM1_BSS: lupa stroje casu */
#include <prim/prim.h>
#include <ui/ui.h>
#include <stdio.h>
#include <string.h>
#include <math.h>    /* sinf/cosf — sky plot druzic (GPS okno) */
#include "version.h" /* FW_VERSION_FULL — okno "O pristroji" + splash (== UART) */

/* Firmware sensor globals (defined in freertos.c). */
extern volatile char    g_spi_text[64];          /* FPGA SPI status line */
extern volatile uint8_t g_spi_ok;                /* 1 = link alive */
extern volatile char    g_freq_info[64];         /* FPGA quality: gate/PH/SEQ line */
extern volatile uint8_t g_si5356_status;         /* reg 218: SYS_CAL/LOS_CLKIN/PLL_LOL */
extern volatile uint8_t g_si5356_ok;             /* 1 = status read OK */
extern volatile uint32_t g_rtos_heap_free;       /* free heap [B] */
extern volatile uint32_t g_rtos_heap_min;        /* min-ever-free heap [B] */
extern volatile uint32_t g_rtos_cpu_pct;         /* CPU load [%] */
extern volatile uint32_t g_uptime_s;             /* uptime [s] */
extern volatile char     g_rtc_text[24];         /* "YYYY-MM-DD HH:MM:SS" (RTC z LSE, sync z GPS) — UTC */
extern volatile char     g_rtc_text_local[24];   /* totez v lokalni zone (screensaver, okno Cas) */
extern volatile char     g_tz_label[8];          /* "UTC"/"UTC+2"/"CET"/"CEST" (pise rtc_app_tick) */
/* Sitova konfigurace (okno Sit, s_view=35) — persist v syscfg blobu. */
extern volatile uint8_t  g_net_dhcp;
extern volatile uint32_t g_net_ip, g_net_mask, g_net_gw;
extern volatile int8_t   g_tz_offset_h;          /* casova zona -12..+14 h (okno Cas) */
extern volatile uint8_t  g_tz_auto;              /* 1 = AUTO CET/CEST (EU pravidlo) */
int rtc_cest_active(uint16_t y, uint8_t month, uint8_t day, uint8_t hour_utc); /* rtc.h (cista fce) */
extern volatile uint8_t  g_rtc_synced;           /* 1 = RTC srovnan z GPS */
extern volatile uint8_t  g_brightness;           /* jas displeje 0-255 (okno Nastaveni) */
extern volatile uint8_t  g_sound_muted;          /* 1 = zvuk vypnut */
extern volatile uint8_t  g_autodim_en;           /* 1 = auto-dim po necinnosti */
extern volatile uint16_t g_autodim_sec;          /* prodleva auto-dim [s] (preset 15..600) */
extern volatile uint8_t  g_theme_idx;            /* schema 0..4 = tmave/svetle/stredni/obrys/kontrast (UI_THEME_*) */
extern volatile uint8_t  g_lang_en;              /* 0 = cesky, 1 = english (texty postupne) */
/* g_anim_enabled je deklarovan v anim.h (sdileno se screen_main.c). */
extern volatile uint8_t  g_sys_cfg_dirty;        /* 1 = zmena jas/mute/dim -> persist do BKP */
/* Ulozeny vysledek self-survey (persist syscfg flash; survey_stop plni). */
extern volatile uint8_t  g_survey_valid;
extern volatile uint32_t g_survey_n;
extern volatile double   g_survey_lat, g_survey_lon;
extern volatile float    g_survey_alt, g_survey_spread;
extern volatile char     g_reset_text[12];       /* pricina posledniho resetu (main.c) */
extern volatile uint8_t  g_reset_bad;            /* 1 = watchdog reset (cervene) */
extern volatile char     g_crash_text[16];       /* crash black-box z BKP ("stack:UiTask") */
extern volatile uint8_t  g_selftest_res;         /* boot selftest: 0=--- 1=PASS 2=FAIL */
/* g_selftest_detail[SELFTEST_N] + g_freq_stale nyni z freertos_shared.h (viz #include vyse) */
#include "errlog.h"    /* okno CHYBY — trvaly zaznamnik ve W25Q */
extern volatile uint8_t  g_freq_stale;           /* 1 = ztrata signalu / mrtvy link (okno Citac) */
extern volatile uint8_t  g_cm4_absent;           /* 1 = CM4 (D2) nenabehl pri bootu */
extern volatile uint8_t  g_cm4_alive;            /* 1 = CM4 heartbeat ziva (IPC) */
extern volatile uint8_t  g_cm4_net_up;           /* 1 = ETH link UP (z CM4, IPC v5, F1) -> Health "NET:" */
extern volatile uint8_t  g_cm4_eth_ok;           /* 1 = HAL_ETH_Init na CM4 proslo (IPC v6, F3) */
extern volatile uint32_t g_cm4_phy_id;           /* PHY ID z CM4 pres MDIO (0x0007C131 = LAN8742A) */
extern volatile uint8_t  g_cm4_ipc_ver;          /* IPC_VERSION obrazu CM4; != IPC_VERSION = nesoulad bank */
extern volatile uint8_t  g_web_ctrl_en;          /* OVLADANI: 0 zakazano, 1 povoleno + heslo, 2 BEZ hesla (W0, F-0315) */
extern volatile char     g_web_user[16];
extern volatile char     g_web_pass[20];
extern int sys_rng_u32(uint32_t *out);   /* freertos.c, HW RNG (F-0309) */
int run_selftests(void);                         /* pure-logic testy — okno Selftest (SPUSTIT) */

/* FreeRTOS task handles (defined in freertos.c) — pro volny stack v System Health. */
extern osThreadId_t UiTaskHandle, FpgaTaskHandle, UartTaskHandle,
                    I2C4TaskHandle, defaultTaskHandle;

/* Linker symboly (adresy) pro vyuziti interni FLASH/RAM v okne PAMET. */
extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss;

/* Si5356 status bits (reg 218 / 0xDA) — bitova mapa OVERENA z AN565 (drivejsi
 * bit2=LOS_CLKIN byla chyba). bit2 = LOS_XTAL: krystalovy vstup XA/XB je na
 * teto desce uzemneny (bez krystalu, 10 MHz jde do CLKIN pin 4) -> bit2 je
 * TRVALE 1 a IGNORUJE se. bit3 = skutecny LOS_CLKIN. ⚠️ PLL_LOL se pri
 * fyzicke ztrate vstupu NEasertuje (AN565: LOL = rozdil >5000 ppm na PFD)
 * -> ztratu 10 MHz reference hlasi prave LOS_CLKIN (bit3) = cervena. */
/* ⚠️ Bitove masky Si5356 uz se tu NEDEFINUJI — jediny zdroj je `si5356.h`
 * (do 2026-09-02 byly dvakrat, viz komentar tam). */

static prim_fb_t s_fb;
static int s_inited = 0;
static int s_view = 0;          /* 0=main 1=diag 2=gps ... 23=allan — plny seznam oken v CLAUDE.md */

/* Present coalescing: vysokofrekvencni ticky (clock/signal/freq) jen renderuji a
 * nastavi s_dirty; jeden flip pak udela app_gpsdo_flush() (UiTask ho vola na ~30Hz
 * gate). Snizi pocet VBR flipu + sjednoti copy-forward. Vzacne udalosti (touch,
 * prepnuti obrazovky, render/clear) prezentuji hned pres present_now(). */
static int s_dirty = 0;
static void present_now(void) { prim_stm32_present(); s_dirty = 0; }

/* Forward decl — goto_view/nav i touch je potrebuji pred definici nize. */
static void app_gpsdo_render_anim(void);       /* Animace/prepinace (s_view=24) */
static void app_gpsdo_render_animdemo(void);   /* Prehled vsech animaci ve smycce (s_view=25) */
static void app_gpsdo_render_efekty(void);     /* EFEKTY (s_view=27) — goto_view: spawnuje Status ribbon */
/* Jednotny dispatch s_view -> render fn (definice na konci souboru, kde jsou vsechny
 * render fn hotove). Pouziva ho nav_back i navrat ze screensaveru. */
static void render_view(uint8_t v);
/* JEDINE misto, kde se meni `s_view` (definice u pameti fokusu nize) — nese s sebou
 * diagnostiku okna i obnovu fokusu. Viz komentar u definice. */
static void view_set(uint8_t v);

/* ── Flash tlacitka/pilulky pri stisku (2px accent OBRYS pres prvek) ──────────
 * `rad` = zaobleni dle prvku (UI_DIM_BUTTON_RADIUS tlacitko / UI_DIM_PILL_RADIUS
 * pilulka). Obrys NEzakryva text — kresli se PRES uz vykresleny prvek (popisek
 * zustava), takze netreba label ani re-render obsahu. Neblokuje: nakresli + flipne,
 * akce volajiciho hned potom prekresli + flipne. Diky double-buffered vsync flipu
 * (present_now ceka na dokonceni PREDCHOZIHO) se obrys zobrazi 1 frame (~17 ms =
 * page-flip floor, mene fyzicky nejde).
 * ⚠️ VOLA SE JEN u in-place prvku, ktere po stisku ZUSTANOU (anim/cas/trend
 * toggly; RUN/GATE/CHAN maji vlastni flash). U NAVIGACNICH tlacitek/pilulek se
 * ZAMERNE nevola — tam by ten 1 frame navic jen zdrzoval prepnuti okna (2026-07-22,
 * odezva = sama zmena obrazovky). Obrys jde mimo dirty-rect copy-forward -> volat
 * jen pred akci, ktera dotceny rect prekresli. Gate g_anim_enabled. */
static void tap_flash_r(prim_rect_t r, int16_t rad)
{
    if (!g_anim_enabled || r.w <= 6 || r.h <= 6) return;
    prim_set_target(&s_fb);
    prim_reset_clip();
    prim_stroke_rect_rounded(r, rad, 2, UI_COLOR_ACC);
    present_now();
}
static inline void tap_flash(prim_rect_t r)      { tap_flash_r(r, UI_DIM_BUTTON_RADIUS); }
static inline void tap_flash_pill(prim_rect_t r) { tap_flash_r(r, UI_DIM_PILL_RADIUS); }

/* ── Spolecny prolog okna (TODO #12/A1) ──────────────────────────────────────
 * `app_gpsdo_init(); prim_set_target(&s_fb); prim_reset_clip();` byl doslova
 * zkopirovany v 24 render funkcich (radove dalsich ~70 radku) — kazda kopie
 * byla dalsi misto, kde se mohl rozejit init/target/clip. window_prep() to
 * sjednocuje; window_first(N) navic vyresi "je tohle prvni vstup do okna N?"
 * (zmena s_view) pro oken s live-redraw dispatchem (app_gpsdo_tick). Poradi
 * `view_set(N)` vuci prep() NEZALEZI (nezavisle stavy) — volajici ho muze
 * zavolat pred i za window_prep()/window_first(), podle toho, co je citelnejsi. */
static void btnreg_reset(void);   /* registr tlacitek pro fokus (def. nize) */
static void btnreg_observer(const prim_rect_t *rect);   /* def. nize (registr fokusu) */

static void window_prep(void)
{
    app_gpsdo_init();
    prim_set_target(&s_fb);
    prim_reset_clip();
}
/* Diagnostika oken: bez ni neslo z UART poznat, jestli se okno vubec
 * OTEVRELO — "po stisku dlazdice se nic nestane" mohlo znamenat jak
 * neprijaty dotyk, tak okno, ktere se otevre a hned zavre. */
volatile uint8_t  g_ui_view = 0;
volatile uint32_t g_ui_view_changes = 0;

/* ⚠️ Diagnostiku `g_ui_view` uz tahle funkce NEPLNI — vlastni ji `view_set()`.
 * Duvod (audit F-0047): 17 ze ~45 oken `window_first` vubec nevola (jdou rovnou
 * pres `window_prep()`), takze do diagnostiky nikdy nezapsala — a protoze si
 * hodnota drzela PREDCHOZI okno, `status` u hlavni obrazovky i u MENU hlasil
 * cizi okno. Meridlo, ktere nepokryva vetsinu rozsahu, je horsi nez zadne. */
static int window_first(uint8_t view_id)
{
    window_prep();
    return (s_view != (int)view_id);
}

/* Back button on the diagnostics screen. */
/* Back button lives in the bottom bar, in the same slot as the main MENU. */
static const prim_rect_t BACK_RECT = {650, 417, 133, 61};
/* System Health footer = GRAFY | ZPET. Okno SENZORY zruseno (jeho obsah je cely v DIAGNOSTICE). */
/* "GRAFY" tlacitko v System Health -> okno Grafy (casovy prubeh senzoru, s_view=29). */
static const prim_rect_t HEALTH_GRAPH_BTN_RECT = {18, 417, 200, 61};
/* SESTERSKA okna analyzy stability: ALLAN (s_view=23, log-log graf) <-> HISTOGRAM
 * (s_view=6, rozdeleni) <-> SPEKTROGRAM Δf (s_view=26). Prepina SDILENA ZALOZKA
 * (VIEW_TABS, segmented v patce vlevo) BEZ nav_push -> BACK z libovolneho vede
 * tam, odkud byla trojice otevrena (tap na Allan nahled na hl. obrazovce = main).
 * Patka: [zalozky vlevo] [ovladac konkretniho pohledu stred] [ZPET vpravo]. */
static const prim_rect_t VIEW_TABS_RECT = {18, 417, 300, 61};    /* zalozky ALLAN/HIST/SPEKTR */
static const char *const VIEW_TAB_LABELS[3] = {"ALLAN", "HIST", "SPEKTR"};
/* U21 (revize UI 2026-11-26): sirky 180/120 -> 130/170 -- "BEZ TREND" (9 zn. x 13 px = 117) se do 120 px
 * nevesel, "Y: LIN" (6 zn.) ma v 130 px rezervu. */
static const prim_rect_t LOGY_RECT       = {330, 417, 130, 61};  /* histogram: lin/log Y (footer stred) */
static const prim_rect_t DETREND_RECT    = {470, 417, 170, 61};  /* histogram: odecet trendu (pred BACK@650) */
static const prim_rect_t ALLAN_METRIC_RECT = {330, 417, 300, 61}; /* allan: prepinac ADEV/TDEV/MTIE (footer stred) */
/* 5 segmentu v 300 px = 60 px/segment = 7,0 mm — presne na projektovem minimu
 * dotykoveho cile (UI_SIZES.md). Uz se nesmi pridat sesty. */
static const char *const ALLAN_METRIC_SEG[5] = {"ADEV", "MDEV", "HDEV", "TDEV", "MTIE"};

/* Sdilena zalozka (segmented) — vybrany = aktivni pohled (0=ALLAN 1=HIST 2=SPEKTR). */
static void view_tabs_render(int active)
{
    ui_segmented_t sc = {.rect = VIEW_TABS_RECT, .labels = VIEW_TAB_LABELS,
                         .n = 3, .selected = (uint8_t)active};
    ui_segmented_render(&sc);
}
/* Trend okno: RELATIVNI +/- casove okno (presety 10/20/30/60/120 s), hodnota mezi. */
static const prim_rect_t TREND_MINUS = {18, 417, 90, 61};
static const prim_rect_t TREND_PLUS  = {214, 417, 90, 61};
/* RESET TRENDU (2026-10-16): vynuluje trend + Allan + histogram (screen_main_stats_reset). Maze nasbirana data
 * -> DVOJI STISK (prvni armuje 5 s). Stred patky mezi '+' (konci 304) a ZPET (zacina 650). */
static const prim_rect_t TREND_RESET_RECT = {330, 417, 200, 61};
static const prim_rect_t TREND_TMACH_RECT = {538, 417, 104, 61};   /* "STROJ >": okno Stroj casu (s_view=62) */
static uint8_t  s_trend_rst_armed;
static uint32_t s_trend_rst_t;
/* Presety casoveho okna trendu. ⚠️ int32_t (NE int16_t) — 60 dni = 5 184 000 s
 * by v int16 preteklo. Dlouha okna kresli decimacni pyramida (screen_main.c
 * trend_feed): krok se automaticky prizpusobi, u 30 d je ~18 h/vzorek. */
static const int32_t TREND_PRESETS[] = {
    60,                 /* 1 min  */
    600,                /* 10 min */
    3600,               /* 1 h    */
    21600,              /* 6 h    */
    86400,              /* 1 den  */
    604800,             /* 7 dni  */
    2592000,            /* 30 dni */
    5184000,            /* 60 dni */
};
#define TREND_PRESET_N ((int)(sizeof(TREND_PRESETS)/sizeof(TREND_PRESETS[0])))
static const prim_rect_t HIST_PLOT_RECT  = {26, 96, 540, 300};
static const prim_rect_t HIST_TABLE_RECT = {582, 100, 180, 292};
/* Footer Diagnostiky (hub pro technicka podokna): DIAGRAM | PAMET | SELFTEST.
 * Vse konci pred BACK_RECT (x=650) — footer pravidlo y>=416 patri tlacitkum. */
/* Footer Diagnostiky (2026-08-29): jedine tlacitko "NASTROJE >" (drive DIAGRAM/
 * PAMET/SELFTEST — presunuty do mrizky NASTROJE, s_view=48). */
static const prim_rect_t DIAG_TOOLS_BTN_RECT = {18, 417, 210, 61};
/* RESET MIN/MAX senzoru (drive tlacitko v okne SENZORY, ted v Diagnostice, kde se min/max zobrazuje).
 * Konci na x=450, tedy pred BACK_RECT (650). Vynuluje jen RAM statistiku, bez potvrzeni. */
static const prim_rect_t DIAG_SENS_RESET_RECT = {240, 417, 210, 61};
/* Ovladace v okne Nastaveni (2 sloupce jako diag): levy = Zvuk / Jas / Auto-dim,
 * pravy = Vzhled (schema) / Jazyk (+ rezerva na dalsi polozky).
 * ⚠️ TODO #11(1b) HOTOVO 2026-07-19: 56 px (6,6 mm) -> 64 px (7,5 mm, nad
 * doporucenym minimem 7 mm). MUTE/THEME/LANG mely v kartach dost rezervy
 * (button koncil 16-24 px pred spodnim okrajem karty) -> zmena JEN vysky
 * bez zasahu do karet c1/c4/c5. Jas (c2) a Auto-dim (c3) mely rezervu jen
 * 10-12 px -> karty c2/c3 se zvetsily o 8 px kazda (viz app_gpsdo_render_settings),
 * cerpano ze 42 px volneho prostoru pred paticnkou (bylo 368->410 px). */
/* Zvuk zap/vyp v okne ALARMY. U11 (revize UI 2026-11-26): presunuto do karty vpravo k radku "Zvuk:" (y 196..256);
 * drive {230,354,148,64} lezelo pod kartou (konci 362) a zasahovalo do patky. */
static const prim_rect_t MUTE_RECT   = {580, 196, 180, 60};
static const prim_rect_t BR_MINUS    = {30, 112, 72, 64};     /* Jas - (y 188->112, layout 2026-08-15) */
static const prim_rect_t BR_PLUS     = {110, 112, 72, 64};    /* Jas + */
static const prim_rect_t ADEN_RECT   = {30, 232, 140, 64};    /* Auto-dim zap/vyp (y 308->232) */
static const prim_rect_t DIM_MINUS   = {182, 232, 64, 64};    /* prodleva - (56->64 px: 6,6 -> 7,5 mm, UI_SIZES 2026-08-15) */
static const prim_rect_t DIM_PLUS    = {310, 232, 64, 64};    /* prodleva + */
/* ── Prava polovina okna Nastaveni = MRIZKA 2x5 (2026-08-13) ────────────────
 * Nastaveni se stalo rozcestnikem: Menu se vyprazdnilo na placeholdery a vsechno,
 * co je konfigurace (Cas, Alarmy, Kalibrace, Animace, Sit), se presunulo sem.
 * Leva polovina zustava primym ovladanim (zvuk / jas / auto-dim).
 * Geometrie: x=410/600 (w=182, mezera 8), y=72/140/208/276/344 (h=62, mezera 6);
 * posledni rada konci na 406, footer zacina 417. Dotykovy cil 62 px = 7,3 mm,
 * tesne nad projektovym minimem 7 mm (viz UI_SIZES.md). */
/* ⚠️ 2026-08-29 (3. iterace): Nastaveni = JEN KONFIGURACE. Diagnosticke nastroje
 * (Reference Si5356 / Benchmark pameti / SD karta) se presunuly do rozcestniku
 * MENU (jsou to nastroje, ne nastaveni). Zbyva 9 dlazdic -> mrizka 3x3, stejna
 * geometrie sloupcu jako Menu (w=246, x=18/278/538), radky y=68/154/240.
 * Primé ovladace (jas/auto-dim/zvuk/vzhled) zily uz driv v podoknech DISPLEJ/ALARMY. */
#define SETNAV_W   246
#define SETNAV_H   76
#define SETNAV_XA   18
#define SETNAV_XB  278
#define SETNAV_XC  538
static const prim_rect_t DISPNAV_RECT = {SETNAV_XA,  68, SETNAV_W, SETNAV_H};  /* -> Displej (36) */
static const prim_rect_t LANG_RECT    = {SETNAV_XB,  68, SETNAV_W, SETNAV_H};  /* Jazyk (prepinac) */
static const prim_rect_t ALRMNAV_RECT = {SETNAV_XC,  68, SETNAV_W, SETNAV_H};  /* -> Alarmy (18) */
static const prim_rect_t CASNAV_RECT  = {SETNAV_XA, 154, SETNAV_W, SETNAV_H};  /* -> Cas (22) */
static const prim_rect_t NET_RECT     = {SETNAV_XB, 154, SETNAV_W, SETNAV_H};  /* -> Sit (35) */
static const prim_rect_t KALIBNAV_RECT= {SETNAV_XC, 154, SETNAV_W, SETNAV_H};  /* -> Kalibrace (15) */
static const prim_rect_t ANIMNAV_RECT = {SETNAV_XA, 240, SETNAV_W, SETNAV_H};  /* -> Animace (24) */
/* Vzhled (prepinac) — uz NENI v Nastaveni, zije v okne DISPLEJ (prava karta).
 * ⚠️ Souradnice natvrdo: `DG_RX` (= DG_MX 18 + DG_COLW 376 + DG_GAP 12 = 406) je
 * definovane az nize v souboru, takze se tu na nej odkazat neda. 406 + 14 = 420. */
static const prim_rect_t THEME_RECT   = {420, 112, 200, 64};   /* Vzhled (y 190->112) */
/* Rozlozeni hlavni obrazovky — pravy sloupec okna DISPLEJ, symetricky pod
 * kartou Vzhled (stejne y jako Auto-dim vlevo). */
static const prim_rect_t LAYOUT_RECT  = {420, 230, 240, 64};
/* Hustota bodu Allanova grafu — leva spodni karta okna DISPLEJ (2026-09-27).
 * Header karty ma baseline rect.y+25 = 339, tlacitko zacina az na 346 a konci
 * 406 < 410 (spodek karty); vyska 60 px = projektove minimum dotyku (7 mm). */
static const prim_rect_t ALLAN_DENS_RECT = {30, 346, 150, 60};
/* Okno Cas (s_view=22, dlazdice v Menu): rezim AUTO CET/CEST vs rucni posun.
 * TODO #11(1b) HOTOVO: 56->64 px, vsude dost rezervy (viz komentare u volajicich). */
static const prim_rect_t TZ_AUTO_RECT = {30, 236, 200, 64};   /* AUTO <-> RUCNI */
static const prim_rect_t TZ_MINUS     = {30, 310, 72, 64};    /* rucni posun - */
static const prim_rect_t TZ_PLUS      = {250, 310, 72, 64};   /* rucni posun + */
static const prim_rect_t SETUP_ENTER_RECT = {SETNAV_XB, 240, SETNAV_W, SETNAV_H}; /* -> SESTAVY (33) */
static const prim_rect_t ABOUT_RECT  = {SETNAV_XC, 240, SETNAV_W, SETNAV_H};  /* -> O pristroji (10) */
static const prim_rect_t GENNAV_RECT = {SETNAV_XA, 326, SETNAV_W, SETNAV_H};  /* -> Generator (52) */
static const prim_rect_t GPSNAV_RECT = {SETNAV_XB, 326, SETNAV_W, SETNAV_H};  /* -> Nastaveni GPS (53) */
/* Reference / SD karta / Benchmark pameti se presunuly do MENU (nastroje, ne nastaveni). */
/* Okno SESTAVY (s_view=33): vyber slotu (-/+) + ULOZIT/NACIST/SMAZAT ve footeru. */
static const prim_rect_t SET_SLOT_MINUS = {40, 116, 64, 64};
static const prim_rect_t SET_SLOT_PLUS  = {214, 116, 64, 64};
static const prim_rect_t SETUP_SAVE_RECT  = {18,  417, 150, 61};
static const prim_rect_t SETUP_LOAD_RECT  = {176, 417, 150, 61};
static const prim_rect_t SETUP_ERASE_RECT = {334, 417, 150, 61};

static bool in_rect(int16_t x, int16_t y, prim_rect_t r)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

/* ── Navigacni zasobnik (BACK se vraci k tomu, odkud okno OTEVRENO) ──────────
 * Pri kazdem forward prechodu se pushne aktualni s_view; BACK popne a vykresli.
 * Umoznuje "z okna oteviraneho z Menu -> BACK zpet do Menu" i vnoreni
 * (Menu->Nastaveni->O pristroji). app_gpsdo_render_main resetuje (koren). */
static uint8_t s_nav_stack[6];
static int     s_nav_sp = 0;
static uint8_t s_nav_peak;   /* nejhlubsi dosazene zanoreni (diagnostika `status`) */
static uint8_t s_nav_ovf;    /* 1 = zasobnik nekdy pretekl -> ZPET vedlo jinam */
/* ⚠️ Preteceni se do 2026-09-11 TISE ignorovalo (audit F-0048): podminka pole
 * neprepsala, ale zahozena polozka znamena, ze `nav_back()` vede o uroven jinam,
 * nez odkud se okno otevrelo — a hledalo by se to v `render_view`, protoze presne
 * tenhle symptom uz jednou vyrobil rozjety dispatch (viz komentar nize). Nejhlubsi
 * dnes dosazitelna cesta ma 5 urovni (hl. obrazovka -> MENU -> Nastaveni -> Animace
 * -> Efekty -> Status ribbon), takze rezerva je JEDINA uroven.
 * Strop se bere ze `sizeof`, ne z literalu — pri zvetseni pole se nema co rozejit. */
#define NAV_DEPTH ((int)(sizeof s_nav_stack / sizeof s_nav_stack[0]))
static void nav_push(uint8_t from)
{
    if (s_nav_sp >= NAV_DEPTH) { s_nav_ovf = 1; return; }
    s_nav_stack[s_nav_sp++] = from;
    if (s_nav_sp > (int)s_nav_peak) s_nav_peak = (uint8_t)s_nav_sp;
}
static void app_gpsdo_render_net(void);      /* Sit / ETH (s_view=35) */
static void app_gpsdo_render_access(void);   /* Pristup: jmeno/heslo (s_view=42) */
static void app_gpsdo_render_netsvc(void);   /* Sitove sluzby: telnet, NTP, InfluxDB, syslog, MQTT (s_view=59) */
static void app_gpsdo_render_display(void);  /* Displej: jas + auto-dim (s_view=36) */
static void app_gpsdo_render_sd(void);       /* SD karta (s_view=37) */
static void app_gpsdo_render_membench(void); /* Pameti / benchmark (s_view=43) */
static void app_gpsdo_render_kalib(void);    /* Kalibrace (s_view=15) — spawnuje pruvodce */
static void app_gpsdo_render_alarms(void);   /* Alarmy (s_view=18) — spawnuje okno PRAHY */
/* ⚠️ Drive tu byl `goto_view` = vlastni switch s_view->render fn. Zrusen 2026-08-29
 * ve prospech sdileneho `render_view` (konec souboru), ktery pouziva i navrat ze
 * screensaveru — dva rozjete switche zapominaly na nova okna a ZPET/probuzeni
 * z nich vedlo na hlavni obrazovku misto spravneho okna (napr. Benchmark/GPS). */
static void nav_back(void)
{
    uint8_t v = (s_nav_sp > 0) ? s_nav_stack[--s_nav_sp] : 0;
    render_view(v);
}

void app_gpsdo_init(void)
{
    if (s_inited) return;
    /* Nastaveni z W25Q flash (prezije power-cycle) PRED tematem/renderem — pri
     * studenem startu (BKP smazana) je flash autoritativni pro jas/schema/zonu/... */
    syscfg_load();
    ui_theme_select(g_theme_idx);   /* ulozene schema PRED prvnim renderem */
    ui_button_set_observer(btnreg_observer);
    /* ⚠️ I segmentove prepinace — bez toho encoder nedosahne na zalozky ani
     * na prepinac metriky v okne ALLAN (viz `ui_segmented_set_observer`). */
    ui_segmented_set_observer(btnreg_observer);   /* fokus: seznam tlacitek se plni sam */
    prim_stm32_init(&s_fb);
    screen_main_init();
    calib_load();   /* W25Q CALIB store -> g_calib (blokujici, ~ms; prazdno = vychozi hodnoty) */
    setup_init();   /* W25Q SETUP store -> ulozene sestavy (okno SESTAVY) */
    /* Rekonstrukce dlouhych tau z datalogu — jen se NAPLANUJE, samotne cteni
     * bezi po davkach z tick_stats_sample (blokujici QSPI nesmi do initu, ktery
     * drzi prvni render obrazovky). */
    app_gpsdo_stats_seed_start();
    s_inited = 1;
}

void app_gpsdo_render_main(void)
{
    window_prep();
    btnreg_reset();   /* hl. obrazovka nekresli `window_chrome` -> reset zde */
    view_set(0);
    s_nav_sp = 0;    /* hlavni obrazovka = koren navigace */
    screen_main_render();
    /* Tap-cile, ktere nejsou tlacitka (pilulky GNSS/SYS, Allan nahled, trend karta)
     * -> do registru fokusu, jinak by byly encoderem nedostupne. Aktivace pak jde
     * pres `app_gpsdo_handle_touch()` na stred rectu, tedy toutez cestou jako prst. */
    {
        prim_rect_t tr[4];
        int tn = screen_main_focus_rects(tr, 4);
        for (int i = 0; i < tn; i++) btnreg_observer(&tr[i]);
    }
    present_now();          /* flip hotovy snimek na displej (tearing-free) */
}

/* ── Diagnostics screen ─────────────────────────────────────── */

/* Rozklad float na (cele, des) bez %f (nano.specs), decimals 1..3. Ciste
 * cislo — sjednocuje aritmetiku ctyr drivejsich temer identickych kopii
 * (fmt_temp, fmt_d1, fmt_fN, fmt_minmax), viz TODO #12/A2. Vraci JEN cisla
 * (ne string): fmt_minmax kombinuje DVA vysledky do jednoho snprintf, stejne
 * jako puvodne — samostatny mezikrok "naformatuj do bufferu, pak %s%s slep"
 * by kaskadovite roztahl GCC -Wformat-truncation worst-case pres vic bufferu
 * (overeno pri prvnim pokusu: rostouci buf[24]->32 si vyzadalo i key[26]...). */
static void fixed_split(float v, int decimals, int32_t *whole, int32_t *frac)
{
    int32_t scale = 1;
    for (int i = 0; i < decimals; i++) scale *= 10;
    int32_t t = (int32_t)(v * (float)scale + (v >= 0.0f ? 0.5f : -0.5f));
    *whole = t / scale;
    *frac  = t % scale; if (*frac < 0) *frac = -*frac;
}

/* Jedna hodnota -> "cele.des" (decimals 1..3). ZADNA jednotka/sentinel navic
 * — to resi volajici (fmt_temp pridava " C", fmt_d1 ma "--" sentinel).
 * ⚠️ sgn: pro v v (-1;0) je cela cast 0 a %ld minus nevytiskne — bez explicitni
 * predpony by "-0.5" vyslo jako "0.5" (ZTRATA ZNAMENKA; pre-existujici chyba
 * vsech ctyr puvodnich fmt_* kopii, nalezena revizi 2026-07-19 — realne
 * zasahne zaporne teploty -0.99..-0.01 °C). */
/* Kolikrat se `fmt_fixed` musela omezit (mimo rozsah desetin, nebo by pretekl
 * int32). Cte to UART `status` — tichy preskok je pripustny JEN s pocitadlem
 * (L-0017), a tady je to o to dulezitejsi, ze spatny vysledek vypada verohodne. */
static uint32_t s_fmt_clamped;

uint32_t app_gpsdo_fmt_clamped(void) { return s_fmt_clamped; }

/* 🔴 DVE tiche pasti, obe vynucene na rozhrani (audit F-0053, lekce L-0015).
 *
 * 1) ROZSAH DESETIN JE 0..3, ne 1..3. `default:` NENI chybova vetev — je to
 *    legitimni implementace NULY (`fixed_split(v,0,…)` da scale 1, frac 0, takze
 *    `%ld` je spravne) a spolehaji na ni ctyri skutecni volajici: min/max
 *    v seznamu senzoru a teplotni pasmo OCXO v okne PRAHY. ⚠️ Proto se `decimals`
 *    NESMI orezavat na 3 bezpodminecne — z „45" by se stalo „45.000". Komentar
 *    u teto funkce i nalez tvrdily 1..3; byla to nepravda.
 *    Nad 3 se ale driv tise vytisknula JEN CELA CAST. Realne to uz koslo
 *    (STATUS #132): σ (n-1) v okne MERENI hlasila vzdy „0 Hz" a rozsirena
 *    nejistota U (k=2) v okne ANALYZA „+-0 Hz" — tedy prave to cislo, kvuli
 *    kteremu to okno existuje.
 *
 * 2) MEZ NENI JEN NA DESETINACH, ALE I NA HODNOTE. `fixed_split` pocita
 *    `t = (int32_t)(v * 10^decimals + 0.5)`, takze skutecne omezeni je
 *    |v| * 10^decimals < 2,15e9 — pri 3 desetinach tedy |v| < ~2,15e6. Nad tim
 *    int32 PRETECE a vysledek je nesmysl, ktery se zase nijak neohlasi. Tuhle
 *    cestu spousti HODNOTA, ne argument, takze by ji nikdo nenasel grepem.
 *
 * ⚠️ Riziko neni hypoteticke: ctyri volani nemaji `decimals` jako literal
 * (promenna `deci`, `HBAR[].deci`, `KALIB_ROWS[].decimals` a spocitane
 * `(v<10)?2:1`) — novy radek v tabulce se ctyrkou je presne ta cesta zpatky.
 * ⚠️ ZADNY `configASSERT` — spadlo by to uprostred kresleni a IWDG by desku
 * shodil kvuli formatovaci drobnosti. */
static void fmt_fixed(char *buf, size_t n, float v, int decimals)
{
    /* (1) rozsah desetin */
    int d = decimals;
    if (d < 0) d = 0;
    if (d > 3) d = 3;
    /* (2) aby `v * 10^d` vlezlo do int32: zmensuj `d`, dokud se to nevejde.
     * Pouziva se `float` porovnani proti bezpecne mezi (2e9 < INT32_MAX), aby
     * se samo porovnani nepocitalo v pretecenem int. */
    float av = (v < 0.0f) ? -v : v;
    /* 🔴 F-0163: smycka nize bezi `while (d > 0)`, takze pripad `d = 0` NIKDY
     * neotestovala — pro |v| >= 2,15e9 skoncila na d = 0 a `fixed_split`
     * udelal `(int32_t)(v + 0.5)` = PRETECENI (UB). NaN a Inf prosly taky
     * (`NaN * scale < 2e9f` je nepravda -> d kleslo na 0). A kdyz byl `decimals`
     * od zacatku 0, `s_fmt_clamped` se nezvedl — presne ta ticha vada, kvuli
     * ktere pocitadlo vzniklo (L-0017, oprava F-0053 vynucovala mez jen napul).
     * Forma `!(av < 2e9f)` chyti NaN, +-Inf i prilis velke konecne cislo. */
    if (!(av < 2.0e9f)) {
        s_fmt_clamped++;
        snprintf(buf, n, "--");
        return;
    }
    /* ⚠️ Mez 2e9 hlida jen PRETECENI int32, ne PRESNOST. Vstup je `float`
     * (24bitova mantisa), takze nad `|v| · 10^d ≈ 2^24 = 1,68e7` ma `v * scale`
     * krok vetsi nez 1 a posledni vytistene cislice uz v datech nejsou. Dnesni
     * volajici (teploty, napeti v mV, dBm, ppm) jsou hluboko pod tim; kdo sem
     * posle vetsi hodnotu s desetinami, musi pouzit `fmt_sdec` (double). */
    while (d > 0) {
        float scale = 1.0f;
        for (int i = 0; i < d; i++) scale *= 10.0f;
        if (av * scale < 2.0e9f) break;
        d--;
    }
    if (d != decimals) s_fmt_clamped++;

    int32_t w, f;
    fixed_split(v, d, &w, &f);
    const char *sgn = (v < 0.0f && w == 0 && f != 0) ? "-" : "";
    switch (d) {
    case 1: snprintf(buf, n, "%s%ld.%01ld", sgn, (long)w, (long)f); break;
    case 2: snprintf(buf, n, "%s%ld.%02ld", sgn, (long)w, (long)f); break;
    case 3: snprintf(buf, n, "%s%ld.%03ld", sgn, (long)w, (long)f); break;
    /* `d == 0` (vcetne omezeneho pripadu) — cela cast je tu SPRAVNA odpoved. */
    default: snprintf(buf, n, "%ld", (long)w); break;
    }
}

/* Teplota "23.45 C" (2 des. + jednotka). */
/* ⚠️ `deci` NENI kosmetika: TMP117 ma krok 0,0078 °C (dve desetiny jsou skutecne
 * nesena informace), kdezto cidlo v kremiku MCU ma sum v jednotkach °C — druha
 * desetina by tam byla vymyslena. Presne ten druh „dopisovani nul, ktere mereni
 * nenese", proti kteremu stoji zbytek projektu. */
static void fmt_temp_d(char *buf, size_t n, float v, int deci)
{
    char num[16];
    fmt_fixed(num, sizeof num, v, deci);
    snprintf(buf, n, "%s C", num);
}
/* Kolik desetin ma smysl u daneho teplotniho senzoru. */
static int temp_deci(uint8_t id) { return (id == (uint8_t)SENS_CORE_T) ? 1 : 2; }

static void fmt_temp(char *buf, size_t n, float v) { fmt_temp_d(buf, n, v, 2); }

/* ── Dvousloupcový layout diagnostiky ──────────────────────────────────── */
#define DG_MX    18                              /* outer margin */
#define DG_GAP   12                              /* column gap */
#define DG_COLW  376                             /* column width */
#define DG_LX    DG_MX                           /* left column x */
#define DG_RX    (DG_MX + DG_COLW + DG_GAP)      /* right column x */
#define DG_LLBL  (DG_LX + 12)                    /* left col label x */
#define DG_RLBL  (DG_RX + 12)                    /* right col label x */
#define DG_LVAL  (DG_LX + DG_COLW - 14)          /* left col value right edge */
#define DG_RVAL  (DG_RX + DG_COLW - 14)          /* right col value right edge */

/* TODO #12/A4 (castecne): celoplosna karta jednoho okna existovala v 5 ruznych
 * variantach geometrie (y 58 vs 62, h 200..346) — spodni hrana kolisala 13-55 px
 * pred paticnkou bez zjevneho duvodu. Tyhle dve konstanty pojmenovavaji dve
 * SKUTECNE pouzivane (identicke) varianty (5+5 oken), aby se aspon nerozchazely
 * NAHODOU pri budouci uprave jednoho z nich. ⚠️ Zbyle vyjimky (About, Kalibrace,
 * Citac/Cas, Komunikace) maji vlastni obsah ruzne vysoky — sjednotit i je na
 * jednu spolecnou vysku by chtelo overit polohu radku v kazdem z nich zvlast
 * (riziko prekryvu); ponechano jako samostatny TODO. */
static const prim_rect_t DG_CARD_FULL_A = {DG_LX, 58, 764, 346};  /* Pamet/Histogram/Allan/Trend */
static const prim_rect_t DG_CARD_FULL_B = {DG_LX, 62, 764, 300};  /* Reference/Datalog/Alarmy/Survey/Sestavy/SD */
/* Vysoka varianta: konci 407, tj. 10 px nad footerem (417) — pro okna s hodne
 * obsahem (Selftest, Holdover). Zadani z HW pruchodu 2026-08-15. */
static const prim_rect_t DG_CARD_FULL_TALL = {DG_LX, 62, 764, 345};
/* TODO #12/A4 dokonceno 2026-07-19: Citac + Cas mely stejnou geometrii, jen
 * duplikovanou (ne zamerne odlisnou jako zbyle vyjimky). O pristroji (2 karty
 * 200+130), Kalibrace (348) a Komunikace (320) zustavaji SAMOSTATNE — kazda
 * pouzita jen jednou, pojmenovani konstanty by tam nebylo DRY, jen navic
 * neduvod uvrstva (viz zasada "no premature abstraction"). Timhle je A4
 * uzavrena — vic skutecne duplicitni geometrie v souboru neni. */
static const prim_rect_t DG_CARD_FULL_C = {DG_LX, 62, 764, 340};  /* Citac/Cas */

/* GPS okno ma NEsymetricke sloupce: levy (Druzice: sky/bar prepinatelne dotykem)
 * je siroky, pravy (cas/poloha/timepulse/prijimac) zmenseny ~1/3. */
#define GPS_LX    DG_MX                           /* 18 */
#define GPS_LW    502                             /* levy sloupec (Druzice) — siroky */
#define GPS_LLBL  (GPS_LX + 12)                   /* 30 */
#define GPS_RX    532                             /* pravy sloupec x (right-aligned na 782) */
#define GPS_RW    250                             /* pravy sloupec sirka (~2/3 z 376) */
/* Tlacitko SURVEY (footer pravy sloupec, pred BACK@650) -> okno Self-survey (s_view=32). */
static const prim_rect_t GPS_SURVEY_BTN = {532, 417, 112, 61};
/* ⚠️ Vstup do okna KVALITA GPS je TAP NA KARTU "Prijimac", ne footer tlacitko.
 * Duvod (chyba z prvni verze, 2026-08-17): footer tohoto okna je obsazeny —
 * karta Druzice je ZAMERNA vyjimka roztazena az po spodni okraj (x 18..520,
 * y 160..478, viz komentar u jejiho renderu), takze cela leva polovina radku
 * y=417 je karta; v pravem sloupci uz sedi SURVEY (532..644) a ZPET (650..783).
 * Tlacitko umistene do {330,417,...} leželo CELE uvnitr karty Druzice a bargraf
 * ho pri kazdem obnoveni (2x/s) prekreslil -> na displeji nebylo videt.
 * Tap na kartu je navic zavedeny idiom teto codebase (Allan, trend, prepinac
 * bar/sky na teze obrazovce) vcetne ztlumeneho '↗' v headeru. */
static const prim_rect_t GPS_QUAL_RECT  = {GPS_RX, 330, GPS_RW, 74};   /* karta Prijimac */
#define GPS_RLBL  (GPS_RX + 12)                   /* 544 */

/* GPS okno: karta Druzice — prepinani zobrazeni (bargraf <-> sky plot) dotykem.
 * Roztazena az po spodni okraj (160..478). */
static const prim_rect_t GPS_SAT_RECT = {GPS_LX, 160, GPS_LW, 318};
static bool s_gps_polar = false;   /* false = bargraf C/N0 (default), true = polarni sky plot */

/* A static label drawn once into the chrome (left, sans). */
/* Popisek (menu) řádku diagnostiky: STEJNÝ font jako živá hodnota (mono_18),
 * odlišený jen barvou — tlumená (INK_3) vs světlá hodnota (INK). */
static void dlabel(int16_t x, int16_t y, const char *s)
{
    prim_draw_text((prim_point_t){x, y}, s, &ui_font_mono_18, UI_COLOR_INK_3,
                   PRIM_ALIGN_LEFT);
}

/* ── Box-cisteny zivy text (TODO #12/A3) ─────────────────────────────────────
 * dval/dtext/dtext_c byly tri skoro identicke funkce lisici se jen zarovnanim
 * — a navic se rozchazely v geometrii boxu (dval `baseline-17`, ostatni dve
 * `baseline-16` — 1px nesrovnalost, objevena pri teto revizi). dtext_a je
 * spolecny zaklad (LEFT/CENTER/RIGHT), sjednoceny na `baseline-16`; dtext/
 * dtext_c jsou uz jen tenke obalky (volajici beze zmeny), dval zustava
 * vlastni specializovanou funkci (fixni font mono_18, barva dle `valid`,
 * "!" znacka pro neplatna data) postavenou nad stejnym zakladem. */
typedef enum { DTEXT_LEFT, DTEXT_CENTER, DTEXT_RIGHT } dtext_align_t;

static void dtext_a(int16_t pos, int16_t baseline, int16_t boxw, const char *v,
                    prim_color_t col, const prim_font_t *font, dtext_align_t align)
{
    int16_t box_x = (align == DTEXT_LEFT)   ? pos
                   : (align == DTEXT_CENTER) ? (int16_t)(pos - boxw / 2)
                   :                           (int16_t)(pos - boxw);
    prim_rect_t box = {box_x, (int16_t)(baseline - 16), boxw, 22};
    prim_fill_rect(box, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_set_clip(box);
    prim_align_t palign = (align == DTEXT_LEFT)   ? PRIM_ALIGN_LEFT
                         : (align == DTEXT_CENTER) ? PRIM_ALIGN_CENTER
                         :                            PRIM_ALIGN_RIGHT;
    prim_draw_text((prim_point_t){pos, baseline}, v, font, col, palign);
    prim_reset_clip();
}

/* Right-aligned live value: clear its box then redraw. valid==0 → dimmed + red "!". */
static void dval(int16_t xr, int16_t baseline, int16_t boxw, const char *v, int valid)
{
    dtext_a(xr, baseline, boxw, v, valid ? UI_COLOR_INK : UI_COLOR_INK_3,
           &ui_font_mono_18, DTEXT_RIGHT);
    if (!valid)
        prim_draw_text((prim_point_t){(int16_t)(xr - boxw + 2), baseline}, "!",
                       &ui_font_mono_18, UI_COLOR_BAD, PRIM_ALIGN_LEFT);
}

/* Left-aligned live text in a cleared box (status lines, colorized).
 * Text se OŘÍZNE na šířku boxu -> dlouhý řetězec (SPI stav, velké SEQ/CRC)
 * nepřeteče kartu. */
static void dtext(int16_t x, int16_t baseline, int16_t boxw, const char *v,
                  prim_color_t col, const prim_font_t *font)
{ dtext_a(x, baseline, boxw, v, col, font, DTEXT_LEFT); }

/* Center-aligned live text in a cleared box (GPS okno). */
static void dtext_c(int16_t cx, int16_t baseline, int16_t boxw, const char *v,
                    prim_color_t col, const prim_font_t *font)
{ dtext_a(cx, baseline, boxw, v, col, font, DTEXT_CENTER); }

/* Jako dtext(), ale clear/clip box se pocita ze SKUTECNYCH metrik fontu
 * (ascent/descent), ne z napevno danych 22 px v dtext_a. dtext_a je ladena pro
 * mono_14/16/18 (ascent<=18) a pouziva se na desitkach mist -> nemenit globalne.
 * Pro vyssi fonty (mono_20/25, okno PRISTUP) ale ten napevny box orizne HORNI
 * cast glyfu (mono_25 ma ascent 26 -> orizne se 10 px z 26, tedy pres tretinu
 * znaku) -> pismena splynou/zmizi a heslo na displeji vypada kratsi nebo jinak,
 * nez skutecne je (nahlaseno 2026-08-23: opsane heslo z displeje nesedelo). */
static void dtext_tall(int16_t x, int16_t baseline, int16_t boxw, const char *v,
                       prim_color_t col, const prim_font_t *font)
{
    prim_rect_t box = {x, (int16_t)(baseline - font->ascent), boxw,
                       (int16_t)(font->ascent + font->descent)};
    prim_fill_rect(box, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_set_clip(box);
    prim_draw_text((prim_point_t){x, baseline}, v, font, col, PRIM_ALIGN_LEFT);
    prim_reset_clip();
}

/* ── Spolecna hlavicka okna: pozadi + BACK + nadpis ─────────────────────────
 * Tenhle blok byl doslova zkopirovany v 19 render funkcich — kazda kopie byla
 * dalsi misto, kde se mohly rozejit souradnice (viz historie oprav layoutu
 * 2026-07-18). Volajici pak uz jen dokresli sve karty/tlacitka.
 * title_y: WIN_TITLE_Y (38) pro vetsinu oken; okno Nastaveni ma hustsi layout
 * a nadpis o 4 px vys (WIN_TITLE_Y_TIGHT) — proto je to parametr, ne konstanta. */
#define WIN_TITLE_Y        38
#define WIN_TITLE_Y_TIGHT  34

/* Obnoveni pozadi okna (gradient z bg_cache) v obdelniku -- pro mazani oblasti MIMO kartu (pas mezi kartou a
 * patkou, stavove radky). U12 (revize UI 2026-11-26): drive se tyto pasy mazaly plnou barvou BG_0, ktera je
 * tmavsi nez gradient, takze pod kartami Datalog / Sestavy / SD karta / Kvalita GPS zustaval cerny pruh. */
static void bg_restore(prim_rect_t r)
{
    prim_blit(r, screen_main_bg() + (int32_t)r.y * UI_DIM_SCREEN_W + r.x,
              UI_DIM_SCREEN_W * (int16_t)sizeof(prim_pixel_t));
}

static void window_chrome(const char *title, int16_t title_y)
{
    /* 🔴 Reset registru zameritelnych tlacitek patri SEM, ne do `window_prep()`:
     * `window_prep` vola i ZIVE prekreslovana okna z ticku (napr. render_diag
     * ~2x/s), kde se pri `first == 0` tlacitka NEkresli — registr by se dvakrat
     * za sekundu vyprazdnil a fokus by v nich nefungoval. `window_chrome` se
     * naopak vola prave jednou pri PLNEM renderu okna. */
    btnreg_reset();
    prim_blit((prim_rect_t){0, 0, UI_DIM_SCREEN_W, UI_DIM_SCREEN_H},
              screen_main_bg(), UI_DIM_SCREEN_W * (int16_t)sizeof(prim_pixel_t));
    ui_button_t back = {.rect = BACK_RECT, .variant = UI_BUTTON_NORMAL, .label = "< ZPĚT"};
    ui_button_render(&back);
    prim_draw_text((prim_point_t){UI_DIM_SCREEN_W / 2, title_y}, title,
                   &ui_font_mono_25, UI_COLOR_ACC, PRIM_ALIGN_CENTER);
}

/* GPS souradnice -> "dd.ddddddH" (bez float v printf, integer extrakce). */
/* stupne x 1e7 -> "50.1285066N" (7 desetin). Bere celociselnou hodnotu z
 * `gps_data_t` (F-0070) — zadny float cast, tedy ani zadne UB pri poskozenem
 * vstupu (F-0067). */
static void fmt_ll(int32_t e7, char pos, char neg, char *out, size_t n)
{
    char h = (e7 >= 0) ? pos : neg;
    uint32_t a = (uint32_t)(e7 < 0 ? -(int64_t)e7 : (int64_t)e7);
    snprintf(out, n, "%lu.%07lu%c",
             (unsigned long)(a / 10000000u), (unsigned long)(a % 10000000u), h);
}

/* float DOP/1-desetinne -> "1.7" (bez %f); "--" pro neplatne (<=0). Obracene
 * poradi argumentu (v,out,n) oproti fmt_fixed(buf,n,v,decimals) — puvodni
 * volani v draw_gps_values zustavaji beze zmeny. */
static void fmt_d1(float v, char *out, size_t n)
{
    if (v <= 0.0f) { snprintf(out, n, "--"); return; }
    fmt_fixed(out, n, v, 1);
}

/* Round a float reading to long without pulling in <math.h>. */
static long lround_f(float v) { return (long)(v >= 0.0f ? v + 0.5f : v - 0.5f); }

/* anim_t/anim_reset/anim_set/anim_step jsou v anim.h (sdileno se screen_main.c). */

/* Maidenhead lokator (10 znaku, 5 paru: field/square/subsquare/ext/ext2),
 * napr. "JN89NS85KN". Vstup = zem. sirka/delka [°]. Pary 3+5 velkymi pismeny. */
static void fmt_locator(float lat, float lon, char *out, size_t n)
{
    double lo = (double)lon + 180.0;   /* 0..360 */
    double la = (double)lat + 90.0;    /* 0..180 */
    if (lo < 0) lo = 0; else if (lo >= 360) lo = 359.999999;
    if (la < 0) la = 0; else if (la >= 180) la = 179.999999;
    char b[11];
    b[0] = (char)('A' + (int)(lo / 20.0));  b[1] = (char)('A' + (int)(la / 10.0));
    lo = fmod(lo, 20.0);  la = fmod(la, 10.0);
    b[2] = (char)('0' + (int)(lo / 2.0));   b[3] = (char)('0' + (int)(la / 1.0));
    lo = fmod(lo, 2.0);   la = fmod(la, 1.0);
    b[4] = (char)('A' + (int)(lo / (2.0 / 24.0)));  b[5] = (char)('A' + (int)(la / (1.0 / 24.0)));
    lo = fmod(lo, 2.0 / 24.0);   la = fmod(la, 1.0 / 24.0);
    b[6] = (char)('0' + (int)(lo / (2.0 / 240.0))); b[7] = (char)('0' + (int)(la / (1.0 / 240.0)));
    lo = fmod(lo, 2.0 / 240.0);  la = fmod(la, 1.0 / 240.0);
    b[8] = (char)('A' + (int)(lo / (2.0 / 5760.0)));b[9] = (char)('A' + (int)(la / (1.0 / 5760.0)));
    b[10] = '\0';
    snprintf(out, n, "%s", b);
}

/* Selftest cistych app helperu (Maidenhead lokator — nova, snadno chybova logika).
 * Bez sdileneho stavu -> bezpecne za behu; soucast UART "selftest"/boot selftestu. */
bool app_gpsdo_selftest(void)
{
    char loc[16]; int ok = 1;
    fmt_locator(49.52f, 17.55f, loc, sizeof loc);   /* interni bod -> field/square/subsquare */
    ok &= (strncmp(loc, "JN89SM", 6) == 0);
    fmt_locator(0.0f, 0.0f, loc, sizeof loc);        /* rovnik + nulty poledník -> pole "JJ" */
    ok &= (loc[0] == 'J' && loc[1] == 'J');
    printf("app: fmt_locator selftest %s (%s)\n", ok ? "OK" : "FAIL", loc);
    return ok != 0;
}

/* Compact "min/max" with 1 decimal from a sensor's stats. */
static void fmt_minmax(char *buf, size_t n, const sensor_stat_t *s)
{
    if (s->samples == 0) { snprintf(buf, n, "--/--"); return; }
    /* clamp na realny rozsah senzoru (teploty ±125.0) pred fmt_fixed — samo
     * o sobe by na tomto rozsahu nepretekly, klamp jen drzi vystup rozumny
     * pri necekane hodnote (senzor error apod). Puvodne se klampoval az
     * zaokrouhleny int (×10, hranice 9999 = 999.9); ekvivalentni na floatu. */
    float lo = s->min, hi = s->max;
    if (lo > 999.9f) lo = 999.9f; else if (lo < -999.9f) lo = -999.9f;
    if (hi > 999.9f) hi = 999.9f; else if (hi < -999.9f) hi = -999.9f;
    int32_t lw, lf, hw, hf;
    fixed_split(lo, 1, &lw, &lf);
    fixed_split(hi, 1, &hw, &hf);
    /* Klamp na VYSTUPU fixed_split (i kdyz uz vstupni float je klampnuty vyse):
     * GCC -Wformat-truncation nedokaze protahnout rozsahovou analyzu pres
     * float aritmetiku uvnitr fixed_split, takze bez tohohle vidi lw/hw jako
     * "cely int32" -> az 26 B do buf[24]. S explicitnim klampem primo na
     * hodnotach predanych do snprintf uz rozsah spocita (shoduje se s tim,
     * jak to delal puvodni kod pred timto sjednocenim). */
    if (lw > 999) lw = 999; else if (lw < -999) lw = -999;
    if (hw > 999) hw = 999; else if (hw < -999) hw = -999;
    /* sgn: stejna oprava ztraty znamenka u -0.x jako ve fmt_fixed (viz tam). */
    const char *ls = (lo < 0.0f && lw == 0 && lf != 0) ? "-" : "";
    const char *hs = (hi < 0.0f && hw == 0 && hf != 0) ? "-" : "";
    snprintf(buf, n, "%s%d.%d/%s%d.%d", ls, (int)lw, (int)lf, hs, (int)hw, (int)hf);
}

/* Change-detect: vrati 1 (a aktualizuje cache) kdyz se 'now' lisi od 'cache'. */
static int dchg(char *cache, size_t n, const char *now)
{
    if (strncmp(cache, now, n) == 0) return 0;
    str_copy(cache, n, now);
    return 1;
}

/* Redraw dynamic values. force=1 -> prekresli VSE (po blitu chrome jsou hodnoty
 * smazane); force=0 (tick) -> jen pole, ktera se ZMENILA -> usetri DMA2D fill +
 * cache invalidaci + CPU text u nemennych poli (vetsina). */
/* Vrati 1 pokud se NECO prekreslilo (-> volajici flipne present), jinak 0. */
static int draw_diag_values(int force)
{
    static char c_tv[4][20], c_tm[4][20], c_adc[4][20], c_mcu[2][20];
    static char c_spi[68], c_fpga[68], c_si[20], c_sys[5][20];
    char buf[24], key[26];
    int drew = force;   /* force -> vse se kresli */

    /* ── Levy sloupec: teploty (hodnota + min/max), poradi = labely v chrome:
     * STM board (0x48) / MCU jadro (ADC3) / OCXO (0x49) / FPGA board (0x4A).
     * ⚠️ Radkovy layout: label (DG_LLBL, sirka do ~140 px — nejdelsi "FPGA board"
     * ma 110 px @ mono_18) | min/max (DG_LLBL+140, 100 px) | hodnota (DG_LVAL,
     * 100 px). Puvodni min/max box zacinal na DG_LLBL+96=126 px — to je UVNITR
     * label "FPGA board"/"STM board"/"MCU jadro" (koncí ~129-140 px), takze
     * kazdy zivy prekres min/max SMAZAL (fill_rect pred textem) kus labelu ->
     * neciteny/uriznuty text. Posunuto + zuzeno tak, aby zadny box nezasahoval
     * do sousedniho textu (min. 20 px rezerva na obe strany). */
    static const sensor_id_t tid[4] = { SENS_T48, SENS_CORE_T, SENS_T49, SENS_T4A };
    static const int16_t     ty[4]  = { 104, 130, 156, 182 };
    for (int i = 0; i < 4; i++) {
        const sensor_stat_t *s = &g_sensors[tid[i]];
        fmt_minmax(buf, sizeof(buf), s);
        if (force || dchg(c_tm[i], sizeof(c_tm[i]), buf)) {
            dtext((int16_t)(DG_LLBL + 140), ty[i], 100, buf, UI_COLOR_INK_3, &ui_font_sans_18); drew = 1; }
        fmt_temp_d(buf, sizeof(buf), s->last, temp_deci(tid[i]));
        snprintf(key, sizeof(key), "%c%s", s->valid ? 'V' : 'X', buf);  /* vykresleni zalezi i na valid */
        if (force || dchg(c_tv[i], sizeof(c_tv[i]), key)) {
            dval(DG_LVAL, ty[i], 100, buf, s->valid); drew = 1; }
    }

    /* Napeti: ADS1115 AIN0..3 (258/284/310/336) + MCU VREF/VBAT (362/388). Roztec 26.
     * Box zuzen na 100 px (bylo 120) — realny obsah "1234 mV" ~88 px @ mono_18,
     * 120 px byla zbytecna rezerva ("blok siresi nez text uvnitr"). */
    for (int k = 0; k < 4; k++) {
        const sensor_stat_t *a = &g_sensors[SENS_ADS0 + k];
        snprintf(buf, sizeof(buf), "%ld mV", lround_f(a->last));
        snprintf(key, sizeof(key), "%c%s", a->valid ? 'V' : 'X', buf);
        if (force || dchg(c_adc[k], sizeof(c_adc[k]), key)) {
            dval(DG_LVAL, (int16_t)(258 + k * 26), 100, buf, a->valid); drew = 1; }
    }
    for (int k = 0; k < 2; k++) {
        const sensor_stat_t *mv = &g_sensors[SENS_VDDA + k];
        if (k == 1 && vbat_missing(mv)) snprintf(buf, sizeof(buf), "chybí");   /* STATUS #386: bez CR2032, ne vybita */
        else snprintf(buf, sizeof(buf), "%ld mV", lround_f(mv->last));
        snprintf(key, sizeof(key), "%c%s", mv->valid ? 'V' : 'X', buf);
        if (force || dchg(c_mcu[k], sizeof(c_mcu[k]), key)) {
            dval(DG_LVAL, (int16_t)(362 + k * 26), 100, buf, mv->valid); drew = 1; }
    }

    /* ── Pravy sloupec ── */
    /* FPGA: SPI status (barva dle g_spi_ok -> klic vc. ok) + merici kvalita. */
    char sig[68];
    snprintf(sig, sizeof(sig), "%c%s", g_spi_ok ? 'O' : 'X', (const char *)g_spi_text);
    if (force || dchg(c_spi, sizeof(c_spi), sig)) {
        /* mono_14 ZAMERNE (jediny 14px text v oknech): NOLINK radek ma az 38 zn
         * (38x10=380 px @16 > box 352 -> orizl by se RX0/CRC ocas; @14 = 304 px OK). */
        dtext(DG_RLBL, 104, DG_COLW - 24, (const char *)g_spi_text,
              g_spi_ok ? UI_COLOR_OK : UI_COLOR_BAD, &ui_font_mono_14); drew = 1; }
    /* ⚠️ TODO #11(2b): NEbumpovano — absolutni worst-case (vsechny chybove
     * priznaky + max SEQ/gate soucasne) uz na mono_16 preteka box 352 px,
     * na mono_18 jeste vic (overeno tabulkou fontu); realny obsah je kratsi,
     * ale bez jistoty to radsi nechat na soucasnem fontu. */
    if (force || dchg(c_fpga, sizeof(c_fpga), (const char *)g_freq_info)) {
        dtext(DG_RLBL, 132, DG_COLW - 24, (const char *)g_freq_info, UI_COLOR_INK_2, &ui_font_sans_16); drew = 1; }

    /* Reference Si5356: lock status (retezec 1:1 se statusem -> staci porovnat si).
     * LOS_CLKIN (bit3) = ztrata 10 MHz reference = CERVENA (LOL se pri fyzicke
     * ztrate vstupu neasertuje — viz SI5356_* definice). LOS_XTAL ignorovan. */
    const char *si; prim_color_t sic;
    if (!g_si5356_ok)                                   { si = "N/A (I2C)";   sic = UI_COLOR_INK_3; }
    else if (g_si5356_status & SI5356_LOS_CLKIN)        { si = "LOS CLKIN!";  sic = UI_COLOR_BAD; }
    else if (g_si5356_status & SI5356_PLL_LOL)          { si = "PLL UNLOCK!"; sic = UI_COLOR_BAD; }
    else if (g_si5356_status & SI5356_SYS_CAL)          { si = "CALIB...";    sic = UI_COLOR_VIOLET; }
    else                                                { si = "LOCK OK";     sic = UI_COLOR_OK; }
    if (force || dchg(c_si, sizeof(c_si), si)) {
        dtext(DG_RLBL, 206, DG_COLW - 24, si, sic, &ui_font_mono_18); drew = 1; }

    /* System / RTOS / RTC. Box zuzen na 110 px (bylo 150) — heap je max 32768 B
     * (configTOTAL_HEAP_SIZE) = "32768 B" ~77 px @ mono_18, "23:59:59"/"100 %"
     * jeste kratsi; 110 px necha ~30 px rezervu vc. mista na "!" pri neplatne
     * hodnote, misto 73 px prazdneho bloku navic. */
    snprintf(buf, sizeof(buf), "%lu B", (unsigned long)g_rtos_heap_free);
    if (force || dchg(c_sys[0], sizeof(c_sys[0]), buf)) { dval(DG_RVAL, 288, 110, buf, 1); drew = 1; }
    snprintf(buf, sizeof(buf), "%lu B", (unsigned long)g_rtos_heap_min);
    if (force || dchg(c_sys[1], sizeof(c_sys[1]), buf)) { dval(DG_RVAL, 314, 110, buf, 1); drew = 1; }
    snprintf(buf, sizeof(buf), "%lu %%", (unsigned long)g_rtos_cpu_pct);
    if (force || dchg(c_sys[2], sizeof(c_sys[2]), buf)) { dval(DG_RVAL, 340, 110, buf, 1); drew = 1; }
    { uint32_t s = g_uptime_s;
      snprintf(buf, sizeof(buf), "%lu:%02lu:%02lu",
               (unsigned long)(s / 3600u), (unsigned long)((s / 60u) % 60u),
               (unsigned long)(s % 60u)); }
    if (force || dchg(c_sys[3], sizeof(c_sys[3]), buf)) { dval(DG_RVAL, 366, 110, buf, 1); drew = 1; }

    /* RTC: cas HH:MM:SS z g_rtc_text ("YYYY-MM-DD HH:MM:SS"). synced=0 -> ztlumeny
     * + "no GPS" (jeste nesrovnano z GPS). Klic vc. sync stavu (rozhoduje o barve). */
    { char rt[24]; uint8_t rsy;
      strncpy(rt, (const char *)g_rtc_text, sizeof rt - 1); rt[sizeof rt - 1] = '\0';
      rsy = g_rtc_synced;
      if (rsy && strlen(rt) >= 19) snprintf(buf, sizeof(buf), "%.8s", rt + 11);
      else                         snprintf(buf, sizeof(buf), "no GPS");
      snprintf(key, sizeof(key), "%c%s", rsy ? 'V' : 'X', buf);
      if (force || dchg(c_sys[4], sizeof(c_sys[4]), key)) { dval(DG_RVAL, 392, 110, buf, rsy); drew = 1; } }

    return drew;
}

void app_gpsdo_render_diag(void)
{
    int first = window_first(1);
    if (first) {
        /* First entry: draw the static chrome + labels exactly once. */
        view_set(1);
        window_chrome("DIAGNOSTIKA", WIN_TITLE_Y);
        /* Footer: jedine tlacitko NASTROJE > (s_view=48) — Blok.schema / Pamet /
         * Selftest / Benchmark / SD karta / Reference jsou tam v mrizce (2026-08-29). */
        ui_button_t toolsbtn = {.rect = DIAG_TOOLS_BTN_RECT, .variant = UI_BUTTON_NORMAL,
                                .label = "NÁSTROJE >"};
        ui_button_render(&toolsbtn);
        ui_button_t srstbtn = {.rect = DIAG_SENS_RESET_RECT, .variant = UI_BUTTON_NORMAL,
                               .label = "RESET MIN/MAX"};
        ui_button_render(&srstbtn);

        /* Left column: Teploty (vc. MCU jadra) + Napeti (ADS1115 + MCU).
         * ⚠️ FOOTER PRAVIDLO: spodni lista (y >= 416) je VZDY dedikovana
         * tlacitkum -> obsah konci <= 404. (Drivejsi 3. karta "MCU" sahala
         * do 472 = do listy; jeji radky jsou slouceny sem, roztec 26 px.) */
        ui_card_t c_temp = {.rect = {DG_LX, 58, DG_COLW, 144},
                            .header_label = "Teploty  (last  min/max)"};
        ui_card_render_chrome(&c_temp);
        dlabel(DG_LLBL, 104, "STM board");    /* TMP117 0x48 (I2C4) */
        dlabel(DG_LLBL, 130, "MCU jádro");    /* ADC3 interni senzor */
        dlabel(DG_LLBL, 156, "OCXO");         /* TMP117 0x49 (I2C1, FPGA deska) */
        dlabel(DG_LLBL, 182, "FPGA board");   /* TMP117 0x4A (I2C1, neosazen) */

        ui_card_t c_adc = {.rect = {DG_LX, 212, DG_COLW, 192},
                           .header_label = "Napětí (ADS1115 + MCU)"};
        ui_card_render_chrome(&c_adc);
        dlabel(DG_LLBL, 258, "AIN0 OCXO_VC");      /* AIN0: ladici napeti OCXO */
        /* 🔴 2026-10-02: AIN1 je VBUS, ne RF_Level (AD8307 na desce neni —
         * viz RF_LEVEL_HW_PRESENT, calib.h); AIN2 preskalovano z "12V" na
         * "+3V3" (overeno netlistem FPGA_Module_2_1). */
        dlabel(DG_LLBL, 284, "AIN1 VBUS");
        dlabel(DG_LLBL, 310, "AIN2 (+3V3)");
        dlabel(DG_LLBL, 336, "AIN3 (5V)");
        dlabel(DG_LLBL, 362, "VREF");
        dlabel(DG_LLBL, 388, "VBAT");

        /* Right column: FPGA + Reference + System. */
        ui_card_t c_fpga = {.rect = {DG_RX, 58, DG_COLW, 92},
                            .header_label = "Komunikace + měření FPGA"};
        ui_card_render_chrome(&c_fpga);

        ui_card_t c_ref = {.rect = {DG_RX, 160, DG_COLW, 72},
                           .header_label = "Reference Si5356 (100MHz)"};
        ui_card_render_chrome(&c_ref);

        ui_card_t c_sys = {.rect = {DG_RX, 242, DG_COLW, 162},
                           .header_label = "System / RTOS / RTC"};
        ui_card_render_chrome(&c_sys);
        dlabel(DG_RLBL, 288, "Heap free");
        dlabel(DG_RLBL, 314, "Heap min");
        dlabel(DG_RLBL, 340, "CPU");
        dlabel(DG_RLBL, 366, "Uptime");
        dlabel(DG_RLBL, 392, "RTC (UTC)");
    }
    /* present (flip) jen kdyz se neco prekreslilo (first=1 vzdy kresli chrome+vse). */
    if (draw_diag_values(first)) present_now();
}

/* Zive hodnoty GPS okna (s_view=2). force=1 po vykresleni chrome -> vse;
 * force=0 (tick) -> jen zmenena pole. Vrati 1 pokud se neco prekreslilo. */
static int draw_gps_values(int force)
{
    static char c_fix[16], c_sat[24], c_bars[64], c_dop[28], c_time[20], c_date[16];
    static char c_lat[24], c_lon[24], c_alt[20], c_tp[20], c_loc[24], c_rx[40];
    char buf[64], a[16], b[16];
    gps_data_t g;
    gps_get(&g);
    int drew = force;

    /* ── Radek 1 karty FIX (bez nadpisu): "FIX: 3D/2D/No signal" (velke, vlevo) +
     * Time Pulse (vpravo). Time Pulse: s fixem 1PPS (zarovnany na UTC, jde na
     * FPGA PIN33), bez fixu 10 Hz (gps_config_timepulse). ⚠️ STM pulz nevidi —
     * popisek je odvozeny z fixu NMEA, ne zmereny. ── */
    const char *fs; prim_color_t fc;
    if      (g.valid && g.fix_mode == 3) { fs = "FIX: 3D";        fc = UI_COLOR_OK; }
    else if (g.valid && g.fix_mode == 2) { fs = "FIX: 2D";        fc = UI_COLOR_OK; }
    else if (g.fix_quality > 0)          { fs = "FIX: OK";        fc = UI_COLOR_OK; }
    else                                 { fs = "FIX: No signal"; fc = UI_COLOR_INK_3; }
    if (force || dchg(c_fix, sizeof c_fix, fs)) {
        /* ⚠️ box MUSI zacinat nad baseline: mono_25 kresli 25 px NAHORU od 96,
         * tj. od 71 — puvodni box od 74 nechaval horni 3 px stareho textu
         * (audit 2026-08-15, stejna trida chyby jako u FORMAT varovani v SD okne). */
        prim_fill_rect((prim_rect_t){GPS_LLBL, 70, 288, 34}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        prim_draw_text((prim_point_t){GPS_LLBL, 96}, fs, &ui_font_mono_25, fc, PRIM_ALIGN_LEFT);
        drew = 1; }

    const char *tp; prim_color_t tc;
    if (g.fix_quality) { tp = "Time Pulse 1PPS";    tc = UI_COLOR_OK; }
    else               { tp = "Time Pulse 10 Hz";   tc = UI_COLOR_WARN; }
    /* #464: kdyz straz GPS neco hlasi, ma prednost pred popiskem pulzu (podrobnosti: UART `guard`, web, zaznamnik chyb) */
    if      (guard_level() >= 2u) { tp = "Stráž: NEDŮVĚRA";  tc = UI_COLOR_BAD; }
    else if (guard_level() == 1u) { tp = "Stráž: PODEZŘENÍ"; tc = UI_COLOR_WARN; }
    if (force || dchg(c_tp, sizeof c_tp, tp)) {
        prim_fill_rect((prim_rect_t){300, 74, (int16_t)(GPS_LX + GPS_LW - 14 - 300), 30},
                       UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        prim_draw_text((prim_point_t){(int16_t)(GPS_LX + GPS_LW - 14), 96}, tp,
                       &ui_font_mono_18, tc, PRIM_ALIGN_RIGHT); drew = 1; }

    /* ── Radek 2 karty FIX: pocet druzic (vlevo) + HDOP/PDOP (vpravo, presunuto sem) ── */
    snprintf(buf, sizeof buf, "%u / %u družic", g.num_sat, g.sats_in_view);
    if (force || dchg(c_sat, sizeof c_sat, buf)) {
        dtext(GPS_LLBL, 134, 200, buf, UI_COLOR_INK_3, &ui_font_sans_18); drew = 1; }
    fmt_d1(g.hdop, a, sizeof a); fmt_d1(g.pdop, b, sizeof b);
    snprintf(buf, sizeof buf, "HDOP %s   PDOP %s", a, b);
    if (force || dchg(c_dop, sizeof c_dop, buf)) {
        prim_fill_rect((prim_rect_t){300, 118, (int16_t)(GPS_LX + GPS_LW - 14 - 300), 24},
                       UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        /* ⚠️ TODO #11(2b): NEbumpovano — box ~206 px, i kratsi "HDOP 9.9 PDOP 9.9"
         * uz na mono_18 preteka (overeno tabulkou fontu), box neni dtext-clipovany
         * (jen fill_rect clear) -> preteceni by bylo VIDITELNE, ne tiche. */
        prim_draw_text((prim_point_t){(int16_t)(GPS_LX + GPS_LW - 14), 134}, buf,
                       &ui_font_mono_16, UI_COLOR_INK_3, PRIM_ALIGN_RIGHT); drew = 1; }
    /* naznak prepinani zobrazeni druzic (staticky) vpravo v hlavicce karty Druzice */
    if (force)
        prim_draw_text((prim_point_t){(int16_t)(GPS_LX + GPS_LW - 14), 186},
                       "TAP: bar/sky", &ui_font_mono_14, UI_COLOR_INK_4, PRIM_ALIGN_RIGHT);

    /* Druzice: JEDNO zobrazeni na plnou sirku sloupce — bargraf C/N0 nebo polarni
     * sky plot (az/el), prepinatelne dotykem (s_gps_polar). Barva = C/N0. */
    {
        gps_sat_t sv[GPS_MAX_SATS];
        /* RINEX písmeno souhvězdí (gps_constel_t: GPS/GLONASS/Galileo/BeiDou) —
         * prefix PRN (G05/R68/E12/C07) odliší souhvězdí; barva zůstává = C/N0. */
        static const char k_constel_ltr[GPS_CONSTEL_N] = { 'G', 'R', 'E', 'C' };
        int nsv = g.sat_count;                        /* uint8_t 0..GPS_MAX_SATS -> vzdy >=0 */
        if (nsv > GPS_MAX_SATS) nsv = GPS_MAX_SATS;   /* pojistka proti pretekani sv[] */
        for (int i = 0; i < nsv; i++) sv[i] = g.sats[i];
        for (int i = 1; i < nsv; i++) {               /* insertion sort podle snr desc */
            gps_sat_t t = sv[i]; int j = i - 1;
            while (j >= 0 && sv[j].snr < t.snr) { sv[j + 1] = sv[j]; j--; }
            sv[j + 1] = t;
        }
        int n = nsv > 14 ? 14 : nsv;                  /* bary: az 14 (siroky sloupec) */
        /* zmenovy klic: mod + pocet + hash az/el/snr VSECH druzic (+ C/N0 baru) */
        uint32_t skyh = s_gps_polar ? 0xA5u : 0x5Au;
        for (int i = 0; i < nsv; i++)
            skyh = skyh * 31u + sv[i].prn + (uint32_t)(sv[i].azim / 4u) * 7u
                 + (uint32_t)(sv[i].elev / 4u) * 13u + (sv[i].snr / 8u)
                 + (uint32_t)sv[i].constel * 17u;
        char key[64]; int kp = snprintf(key, sizeof key, "%d_%08lx", n, (unsigned long)skyh);
        for (int i = 0; i < n && kp < (int)sizeof key - 5; i++)
            kp += snprintf(key + kp, sizeof key - kp, ".%u", sv[i].snr);
        if (force || dchg(c_bars, sizeof c_bars, key)) {
            /* clear cele plochy druzic (194..476) — karta jde az po spodni okraj */
            prim_fill_rect((prim_rect_t){GPS_LLBL, 194, GPS_LW - 24, 282},
                           UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
            if (nsv == 0) {
                dtext_c((int16_t)(GPS_LX + GPS_LW / 2), 330, GPS_LW - 24,
                        "Hledám družice...", UI_COLOR_WARN, &ui_font_sans_18);
            } else if (s_gps_polar) {
                /* ── Sky plot na plnou plochu: velky kruh r=132, stred=zenit, N nahore ── */
                const int16_t scx = (int16_t)(GPS_LX + GPS_LW / 2), scy = 332, sr = 132;
                /* prim_draw_circle (ne prim_draw_arc 0..360) — plny kruh nedela
                 * atan2f per-pixel (ring_sector); u r=132 to je ~70k atan2f/kruh. */
                prim_draw_circle((prim_point_t){scx, scy}, sr,                   1, UI_COLOR_LINE);
                prim_draw_circle((prim_point_t){scx, scy}, (int16_t)(sr * 2 / 3), 1, UI_COLOR_LINE);
                prim_draw_circle((prim_point_t){scx, scy}, (int16_t)(sr / 3),     1, UI_COLOR_LINE);
                prim_draw_line((prim_point_t){(int16_t)(scx - sr), scy},
                               (prim_point_t){(int16_t)(scx + sr), scy}, 1, UI_COLOR_LINE);
                prim_draw_line((prim_point_t){scx, (int16_t)(scy - sr)},
                               (prim_point_t){scx, (int16_t)(scy + sr)}, 1, UI_COLOR_LINE);
                prim_draw_text((prim_point_t){scx, (int16_t)(scy - sr + 15)}, "N",
                               &ui_font_mono_14, UI_COLOR_INK_3, PRIM_ALIGN_CENTER);
                prim_draw_text((prim_point_t){(int16_t)(scx + sr - 12), (int16_t)(scy + 5)}, "E",
                               &ui_font_mono_14, UI_COLOR_INK_4, PRIM_ALIGN_RIGHT);
                for (int i = 0; i < nsv; i++) {       /* tecky: azimut 0=N po smeru hodin */
                    float azr = (float)sv[i].azim * 0.0174533f;
                    float rr  = (float)sr * (float)(90 - (sv[i].elev > 90 ? 90 : sv[i].elev)) / 90.0f;
                    int16_t px = (int16_t)(scx + sinf(azr) * rr);
                    int16_t py = (int16_t)(scy - cosf(azr) * rr);
                    uint8_t snr = sv[i].snr;
                    prim_color_t col = (snr >= 38) ? UI_COLOR_OK :
                                       (snr >= 25) ? UI_COLOR_WARN :
                                       (snr > 0)   ? UI_COLOR_BAD : UI_COLOR_INK_4;
                    prim_fill_circle((prim_point_t){px, py}, (int16_t)(snr > 0 ? 6 : 3), col);
                    if (snr > 0) {                    /* PRN vedle tecky */
                        char pr[8]; snprintf(pr, sizeof pr, "%c%u",
                            (sv[i].constel < GPS_CONSTEL_N) ? k_constel_ltr[sv[i].constel] : '?', sv[i].prn);
                        prim_draw_text((prim_point_t){(int16_t)(px + 8), (int16_t)(py + 4)}, pr,
                                       &ui_font_mono_14, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
                    }
                }
            } else {
                /* ── C/N0 bargraf na plnou plochu (az 14 nejsilnejsich) ── */
                const int16_t base = 452;             /* dolni hrana sloupcu (u spodniho okraje) */
                const int16_t maxh = 238;             /* vyska pro C/N0 = 55 dB-Hz */
                const int16_t area = (int16_t)(GPS_LW - 24);
                int16_t slot = (int16_t)(area / n);
                int16_t bw = (int16_t)(slot * 2 / 3);
                if (bw < 3) bw = 3;
                for (int i = 0; i < n; i++) {
                    uint8_t snr = sv[i].snr;
                    prim_color_t col = (snr >= 38) ? UI_COLOR_OK :
                                       (snr >= 25) ? UI_COLOR_WARN :
                                       (snr > 0)   ? UI_COLOR_BAD : UI_COLOR_INK_4;
                    int16_t cx = (int16_t)(GPS_LLBL + i * slot + slot / 2);
                    int16_t h  = (int16_t)((snr > 55 ? 55 : snr) * maxh / 55);
                    if (h < 2) h = 2;
                    prim_fill_rect((prim_rect_t){(int16_t)(cx - bw / 2), (int16_t)(base - h),
                                   bw, h}, col, PRIM_BLEND_REPLACE);
                    if (snr > 0) {                    /* C/N0 nad sloupcem */
                        char sn[6]; snprintf(sn, sizeof sn, "%u", snr);
                        prim_draw_text((prim_point_t){cx, (int16_t)(base - h - 4)}, sn,
                                       &ui_font_mono_14, UI_COLOR_INK_3, PRIM_ALIGN_CENTER);
                    }
                    char pr[8]; snprintf(pr, sizeof pr, "%c%u",
                        (sv[i].constel < GPS_CONSTEL_N) ? k_constel_ltr[sv[i].constel] : '?', sv[i].prn);
                    prim_draw_text((prim_point_t){cx, 468}, pr, &ui_font_mono_14,
                                   UI_COLOR_INK_3, PRIM_ALIGN_CENTER);
                }
            }
            drew = 1;
        }
    }

    /* (HDOP/PDOP presunuty nahoru k FIX — radek 2 karty FIX.) */

    /* cas + datum z RTC (LSE, disciplinovany GPS). RTC tika i bez fixu -> karta
     * je vzdy zive; synced=0 (volny beh od bootu) ztlumime. g_rtc_text =
     * "YYYY-MM-DD HH:MM:SS" -> [0..9] datum, [11..18] cas. */
    char rt[24]; uint8_t rsy;
    strncpy(rt, (const char *)g_rtc_text, sizeof rt - 1); rt[sizeof rt - 1] = '\0';
    rsy = g_rtc_synced;
    snprintf(buf, sizeof buf, "%s UTC", (strlen(rt) >= 19) ? rt + 11 : "--:--:--");
    if (force || dchg(c_time, sizeof c_time, buf)) {
        dtext(GPS_RLBL, 104, GPS_RW - 24, buf, rsy ? UI_COLOR_INK : UI_COLOR_INK_3,
              &ui_font_mono_18); drew = 1; }
    snprintf(buf, sizeof buf, "%.10s", rt);   /* datum "YYYY-MM-DD" (sync stav nese barva casu) */
    if (force || dchg(c_date, sizeof c_date, buf)) {
        dtext(GPS_RLBL, 126, GPS_RW - 24, buf, UI_COLOR_INK_3, &ui_font_sans_18); drew = 1; }

    /* poloha */
    if (g.valid) fmt_ll(g.lat_e7, 'N', 'S', a, sizeof a); else snprintf(a, sizeof a, "--");
    snprintf(buf, sizeof buf, "Lat  %s", a);
    if (force || dchg(c_lat, sizeof c_lat, buf)) {
        dtext(GPS_RLBL, 190, GPS_RW - 24, buf, UI_COLOR_INK_3, &ui_font_mono_18); drew = 1; }
    if (g.valid) fmt_ll(g.lon_e7, 'E', 'W', a, sizeof a); else snprintf(a, sizeof a, "--");
    snprintf(buf, sizeof buf, "Lon  %s", a);
    if (force || dchg(c_lon, sizeof c_lon, buf)) {
        dtext(GPS_RLBL, 214, GPS_RW - 24, buf, UI_COLOR_INK_3, &ui_font_mono_18); drew = 1; }
    if (g.fix_quality) snprintf(buf, sizeof buf, "Alt  %ld m", lround_f(g.alt_m));
    else               snprintf(buf, sizeof buf, "Alt  --");
    if (force || dchg(c_alt, sizeof c_alt, buf)) {
        dtext(GPS_RLBL, 238, GPS_RW - 24, buf, UI_COLOR_INK_3, &ui_font_mono_18); drew = 1; }

    /* Lokator (Maidenhead grid) — karta bez nadpisu, jen "Locator <hodnota>"
     * (vetsim pismem, vycentrovano ve volne karte 252..320). */
    char loc[16];
    /* Lokator ma rozliseni ~stovky metru, takze `float` tu staci a signatura
     * (vcetne selftestu s literaly) zustava beze zmeny. */
    if (g.valid) fmt_locator((float)g.lat_e7 * 1e-7f, (float)g.lon_e7 * 1e-7f, loc, sizeof loc);
    else         snprintf(loc, sizeof loc, "----------");
    snprintf(buf, sizeof buf, "Locator %s", loc);
    if (force || dchg(c_loc, sizeof c_loc, buf)) {
        dtext(GPS_RLBL, 294, GPS_RW - 24, buf, g.valid ? UI_COLOR_ACC : UI_COLOR_INK_3,
              &ui_font_mono_18); drew = 1; }

    /* Prijimac: zive statistiky linky (naparsovane vety + platne fixy) — rostou,
     * dokud GPS tece -> dukaz zivosti (staticke "NEO-7M" je v chrome). */
    snprintf(buf, sizeof buf, "Vet:%lu Fix:%lu",
             (unsigned long)g.sentences, (unsigned long)g.fixes);
    /* ⚠️ TODO #11(2b): NEbumpovano na mono_18 — pocitadla rostou bez limitu
     * (roky provozu), realny 7-8 mistny stav uz PRETEKA i pri soucasnem
     * mono_16 (226 px box, overeno tabulkou fontu) -> bump by to jen zhorsil. */
    if (force || dchg(c_rx, sizeof c_rx, buf)) {
        dtext(GPS_RLBL, 384, GPS_RW - 24, buf, UI_COLOR_INK_2, &ui_font_mono_16); drew = 1; }

    return drew;
}

/* GPS / GNSS okno (tap na GNSS pill, ZPET zpet na main). Zive (refresh ~2x/s
 * v app_gpsdo_tick). First entry kresli chrome, pak jen zmenena pole. */
void app_gpsdo_render_gps(void)
{
    int first = window_first(2);
    if (first) {
        view_set(2);
        window_chrome("GNSS / GPS", WIN_TITLE_Y);

        /* Levy (siroky) sloupec: FIX (bez nadpisu — FIX/druzice/DOP/TimePulse jsou
         * uvnitr) + Druzice roztazena AZ PO SPODNI OKRAJ (vyjimka z footer pravidla —
         * BACK je vpravo, levy sloupec ho nekryje). */
        ui_card_t c_fix = {.rect = {GPS_LX, 58, GPS_LW, 96}};   /* bez header_label */
        ui_card_render_chrome(&c_fix);
        ui_card_t c_sat = {.rect = {GPS_LX, 160, GPS_LW, 318},   /* 160..478 = spodni okraj */
                           .header_label = "Družice"};
        ui_card_render_chrome(&c_sat);
        /* Pravy (uzsi) sloupec: cas/poloha/lokator/prijimac. */
        ui_card_t c_time = {.rect = {GPS_RX, 58, GPS_RW, 76}, .header_label = "Čas / datum (UTC)"};
        ui_card_render_chrome(&c_time);
        ui_card_t c_pos = {.rect = {GPS_RX, 144, GPS_RW, 98}, .header_label = "Poloha"};
        ui_card_render_chrome(&c_pos);
        ui_card_t c_loc = {.rect = {GPS_RX, 252, GPS_RW, 68}};   /* Lokator — bez nadpisu */
        ui_card_render_chrome(&c_loc);
        ui_card_t c_rx = {.rect = GPS_QUAL_RECT,
                          .header_label = "Přijímač NEO-7M"};
        ui_card_render_chrome(&c_rx);
        /* Ztlumene '↗' hned za titulkem = naznak, ze karta je klikaci (tap -> okno
         * KVALITA GPS). Pozice se pocita STEJNE jako u Allan/trend karet na hlavni
         * obrazovce (sirka titulku z tabulky fontu + 6 px), aby to sedelo i kdyby
         * se popisek zmenil. */
        {   const char *rxt = "Přijímač NEO-7M";
            int16_t hx = (int16_t)(GPS_QUAL_RECT.x + UI_DIM_CARD_PAD_X
                                   + prim_text_width(rxt, &ui_font_sans_18) + 6);
            prim_draw_text((prim_point_t){hx, (int16_t)(GPS_QUAL_RECT.y + UI_DIM_CARD_PAD_Y + 16)},
                           "↗", &ui_font_sans_18, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
        }
        ui_button_t sv = {.rect = GPS_SURVEY_BTN, .variant = UI_BUTTON_NORMAL, .label = "SURVEY"};   /* U21: "SURVEY >" (104 px) v 112 px tlacitku */
        ui_button_render(&sv);
    }
    if (draw_gps_values(first)) present_now();
}

/* ── System Health okno (s_view=3) ────────────────────────────────────────
 * Otevre se tapem na SYS pill (vedle GNSS). Hlubsi pohled nez diagnostika:
 * RTOS pamet+CPU, volny stack tasku (osThreadGetStackSpace), I2C chybovost
 * (z g_sensors err citacu), stav linku (FPGA/Si5356/senzory) a napajeci vetve.
 * Live refresh ~2x/s pres app_gpsdo_tick (stejny first/values split jako diag). */

/* Agreguje I2C chybovost ze skupiny senzoru: streak = max souvislych chyb,
 * total = soucet chyb od bootu. (Health = streak==0 -> ted OK.) */
static void i2c_health(const sensor_id_t *ids, int n, uint16_t *streak, uint32_t *total)
{
    uint16_t st = 0; uint32_t tot = 0;
    for (int i = 0; i < n; i++) {
        const sensor_stat_t *s = &g_sensors[ids[i]];
        if (s->err_streak > st) st = s->err_streak;
        tot += s->err_total;
    }
    *streak = st; *total = tot;
}

/* Prekresli dynamicke hodnoty System Health. force=1 -> vse (po blitu chrome),
 * force=0 (tick) -> jen zmenena pole. Vrati 1 pokud neco kreslil. */
static int draw_health_values(int force)
{
    static char c_rtos[3][20], c_stk[5][16], c_i2c[2][40], c_lnk[3][40];
    char buf[48], key[52];   /* "I2C1 FPGA: CHYBA (<u32>)" az 29 zn. -> bez truncation */
    int drew = force;

    /* ── Levy sloupec: RTOS pamet / CPU / uptime ── */
    snprintf(buf, sizeof(buf), "%lu B", (unsigned long)g_rtos_heap_free);
    if (force || dchg(c_rtos[0], sizeof(c_rtos[0]), buf)) { dval(DG_LVAL, 104, 150, buf, 1); drew = 1; }
    snprintf(buf, sizeof(buf), "%lu B", (unsigned long)g_rtos_heap_min);
    if (force || dchg(c_rtos[1], sizeof(c_rtos[1]), buf)) { dval(DG_LVAL, 132, 150, buf, 1); drew = 1; }
    snprintf(buf, sizeof(buf), "%lu %%", (unsigned long)g_rtos_cpu_pct);
    if (force || dchg(c_rtos[2], sizeof(c_rtos[2]), buf)) { dval(DG_LVAL, 160, 150, buf, 1); drew = 1; }
    /* Uptime presunut do karty "System" (pravy sloupec) — c_rtos[3] nevyuzito. */

    /* ── Levy sloupec: volny stack tasku (high-water headroom, bajty) ── */
    osThreadId_t thr[5] = { UiTaskHandle, FpgaTaskHandle, UartTaskHandle,
                            I2C4TaskHandle, defaultTaskHandle };
    static const int16_t sy[5] = { 264, 292, 320, 348, 376 };
    for (int i = 0; i < 5; i++) {
        uint32_t fb = thr[i] ? osThreadGetStackSpace(thr[i]) : 0;
        snprintf(buf, sizeof(buf), "%lu B", (unsigned long)fb);
        /* < 64 B headroom = varovani (cerveny '!'); jinak svetla hodnota. */
        if (force || dchg(c_stk[i], sizeof(c_stk[i]), buf)) {
            dval(DG_LVAL, sy[i], 120, buf, fb >= 64); drew = 1; }
    }

    /* ── Pravy sloupec: I2C chybovost (celobarevne radky) ── */
    static const sensor_id_t i2c1_ids[5] = { SENS_T49, SENS_ADS0, SENS_ADS1,
                                             SENS_ADS2, SENS_ADS3 };  /* T4A vynechan (neosazen) */
    static const sensor_id_t i2c4_ids[1] = { SENS_T48 };
    uint16_t s1, s4; uint32_t t1, t4;
    i2c_health(i2c1_ids, 5, &s1, &t1);
    i2c_health(i2c4_ids, 1, &s4, &t4);
    snprintf(buf, sizeof(buf), "I2C1 FPGA: %s (%lu)", s1 ? "CHYBA" : "OK", (unsigned long)t1);
    snprintf(key, sizeof(key), "%c%s", s1 ? 'X' : 'O', buf);
    if (force || dchg(c_i2c[0], sizeof(c_i2c[0]), key)) {
        dtext(DG_RLBL, 104, DG_COLW - 24, buf, s1 ? UI_COLOR_BAD : UI_COLOR_OK, &ui_font_mono_18); drew = 1; }
    snprintf(buf, sizeof(buf), "I2C4 panel: %s (%lu)", s4 ? "CHYBA" : "OK", (unsigned long)t4);
    snprintf(key, sizeof(key), "%c%s", s4 ? 'X' : 'O', buf);
    if (force || dchg(c_i2c[1], sizeof(c_i2c[1]), key)) {
        dtext(DG_RLBL, 132, DG_COLW - 24, buf, s4 ? UI_COLOR_BAD : UI_COLOR_OK, &ui_font_mono_18); drew = 1; }

    /* ── Pravy sloupec: periferie / linky ── */
    /* v0.40.9: k stavu linku pribyva pocet chyb SPI v3 (transakce s chybou / vsechny transakce, `spi err`), aby bylo videt
     * zhorseni kvality linky bez UART. Jen cteni statistik FpgaTasku. Nenulovy pocet = amber (link jede, rameci se opakuji). */
    fpga_spi_errstat_t spe;
    fpga_spi_err_stats(&spe);
    {   char fr[12];
        if (spe.frames >= 10000u) snprintf(fr, sizeof fr, "%luk", (unsigned long)(spe.frames / 1000u));
        else                      snprintf(fr, sizeof fr, "%lu", (unsigned long)spe.frames);
        if (g_spi_ok && spe.frames > 0u)
            snprintf(buf, sizeof(buf), "FPGA SPI: OK chyb %lu/%s", (unsigned long)spe.err, fr);
        else
            snprintf(buf, sizeof(buf), "FPGA SPI: %s", g_spi_ok ? "LINK OK" : "NO LINK");
    }
    snprintf(key, sizeof(key), "%c%s", g_spi_ok ? (spe.err ? 'W' : 'O') : 'X', buf);
    if (force || dchg(c_lnk[0], sizeof(c_lnk[0]), key)) {
        dtext(DG_RLBL, 200, DG_COLW - 24, buf,
              g_spi_ok ? (spe.err ? UI_COLOR_WARN : UI_COLOR_OK) : UI_COLOR_BAD, &ui_font_mono_18); drew = 1; }
    const char *si; prim_color_t sic;
    if (!g_si5356_ok)                            { si = "N/A (I2C)";   sic = UI_COLOR_INK_3; }
    else if (g_si5356_status & SI5356_LOS_CLKIN) { si = "LOS CLKIN!";  sic = UI_COLOR_BAD; }
    else if (g_si5356_status & SI5356_PLL_LOL)   { si = "PLL UNLOCK!"; sic = UI_COLOR_BAD; }
    else if (g_si5356_status & SI5356_SYS_CAL)   { si = "CALIB...";    sic = UI_COLOR_VIOLET; }
    else                                         { si = "LOCK OK";     sic = UI_COLOR_OK; }
    snprintf(buf, sizeof(buf), "Ref Si5356: %s", si);
    if (force || dchg(c_lnk[1], sizeof(c_lnk[1]), buf)) {
        dtext(DG_RLBL, 228, DG_COLW - 24, buf, sic, &ui_font_mono_18); drew = 1; }
    int nok = 0; for (int i = 0; i < SENS_COUNT; i++) if (g_sensors[i].valid) nok++;
    snprintf(buf, sizeof(buf), "Senzory: %d/%d OK", nok, (int)SENS_COUNT);
    snprintf(key, sizeof(key), "%c%s", (nok >= SENS_COUNT - 1) ? 'O' : 'X', buf);  /* -1: 0x4A neosazen */
    if (force || dchg(c_lnk[2], sizeof(c_lnk[2]), key)) {
        dtext(DG_RLBL, 256, DG_COLW - 24, buf,
              (nok >= SENS_COUNT - 1) ? UI_COLOR_OK : UI_COLOR_WARN, &ui_font_mono_18); drew = 1; }

    /* ── Pravy sloupec: karta System (napajeni souhrnne / uptime / reset / selftest).
     * Konkretni napeti vetvi jsou v Diagnostice; tady jen verdikt. ── */
    static char c_sys2[5][40];
    { const sensor_stat_t *v12 = &g_sensors[SENS_ADS2];
      const sensor_stat_t *v5  = &g_sensors[SENS_ADS3];
      const char *ps; prim_color_t pc;
      if (v12->samples == 0 || v5->samples == 0 || !v12->valid || !v5->valid) {
          ps = "Unkn"; pc = UI_COLOR_INK_3;
      } else {
          long m12 = lround_f(v12->last), m5 = lround_f(v5->last);
          /* 🔴 2026-10-02: v12 (AIN2) je fyzicky +3V3, ne 12V (viz calib.c) —
           * druhy nezavisly vyskyt stejne chyby jako warn_rail_bad(). */
          int ok12 = (m12 > 2970 && m12 < 3630);      /* +3V3 ±10 % */
          int ok5  = (m5  > 4500  && m5  < 5500);     /* 5 V ±10 % */
          if (ok12 && ok5) { ps = "OK";   pc = UI_COLOR_OK; }
          else             { ps = "FAIL"; pc = UI_COLOR_BAD; }
      }
      snprintf(buf, sizeof(buf), "Power supplies: %s", ps);
      /* TODO #11(2b) 2026-07-19: bump na mono_18 tam, kde se vejde (overeno
       * tabulkou fontu). Tenhle radek ("Power supplies: FAIL" max 20 zn.) i
       * Uptime nize maji velkou rezervu (352 px box, realny obsah <200 px). */
      if (force || dchg(c_sys2[0], sizeof(c_sys2[0]), buf)) {
          dtext(DG_RLBL, 328, DG_COLW - 24, buf, pc, &ui_font_mono_18); drew = 1; } }
    { uint32_t s = g_uptime_s;
      snprintf(buf, sizeof(buf), "Uptime: %lu:%02lu:%02lu", (unsigned long)(s / 3600u),
               (unsigned long)((s / 60u) % 60u), (unsigned long)(s % 60u));
      if (force || dchg(c_sys2[1], sizeof(c_sys2[1]), buf)) {
          dtext(DG_RLBL, 350, DG_COLW - 24, buf, UI_COLOR_INK_2, &ui_font_mono_18); drew = 1; } }
    if (g_crash_text[0])
        snprintf(buf, sizeof(buf), "Reset: %s %s", (const char *)g_reset_text,
                 (const char *)g_crash_text);
    else
        snprintf(buf, sizeof(buf), "Reset: %s", (const char *)g_reset_text);
    int rbad = g_reset_bad || g_crash_text[0];
    /* ⚠️ TODO #11(2b): NEbumpovano — nejdelsi radek Reset ("Reset: " +
     * g_reset_text[12] + " " + g_crash_text[16]) = 34 zn. = 340 px pri
     * mono_16 (bezva bez rezervy, box 352 px); pri mono_18 by to bylo
     * 374 px > 352 -> orizlo by se (overeno tabulkou fontu). */
    if (force || dchg(c_sys2[2], sizeof(c_sys2[2]), buf)) {
        dtext(DG_RLBL, 372, DG_COLW - 24, buf,
              rbad ? UI_COLOR_BAD : UI_COLOR_INK_3, &ui_font_mono_16); drew = 1; }
    /* Selftest + CM4 (D2) sdili jeden radek (oba kratke fixni retezce - "Selftest:
     * FAIL" max 14 zn. v boxu 190 px, "CM4:ABSENT" max 10 zn. v boxu 156 px;
     * pri mono_18 (advance 11) to je 154 resp. 110 px - porad s rezervou, zadne
     * riziko prekryvu, overeno tabulkou fontu). Drive samostatny radek CM4 na
     * baseline 416 kolidoval s paticnimi tlacitky (zacinaji na y=417). */
    snprintf(buf, sizeof(buf), "Selftest: %s",
             g_selftest_res == 1 ? "PASS" : (g_selftest_res == 2 ? "FAIL" : "---"));
    if (force || dchg(c_sys2[3], sizeof(c_sys2[3]), buf)) {
        dtext(DG_RLBL, 394, 190, buf,
              g_selftest_res == 1 ? UI_COLOR_OK
              : (g_selftest_res == 2 ? UI_COLOR_BAD : UI_COLOR_INK_3), &ui_font_mono_18);
        drew = 1; }

    /* CM4 (D2) boot + stav ETH linky (F1, IPC v5). CM4 ABSENT = degradovany rezim
     * (prazdna bank2 / BCM4=0), amber. Kdyz CM4 bezi, pripoj NET stav (link z CM4;
     * dnes vzdy "down" nez prijde lwIP ve F5). Mono_16 (advance 10) -> "CM4:OK
     * NET:down" = 150 px do boxu 156 px (overeno). */
    /* ⚠️ Do boxu 156 px se pri mono_16 (advance 10) vejde 15 znaku — "CM4:OK NET:down"
     * je presne na doraz, takze PRIPOJIT dalsi udaj NELZE. Misto toho se ukazuje ten
     * udaj, ktery v danem stavu neco rika: dokud link nejede (tj. do lwIP ve F5) je
     * "NET:down" konstanta bez informace, kdezto PHY ID je zivy dukaz, ze CM4 mluvi
     * s LAN8742A pres MDIO (= kriterium F3). Jakmile link nabehne, prebira NET. */
    if (g_cm4_absent)
        snprintf(buf, sizeof(buf), "CM4:ABSENT");
    /* ⚠️ Nesoulad IPC verzi bank ma PREDNOST: v tomhle stavu CM4 zije a heartbeat bezi
     * (takze header ukazuje "4:xx%"), ale snapshot IGNORUJE — displej by jinak klamal.
     * "CM4:IPCv5!=6" = 12 znaku, vejde se. Lecba = preflashnout OBE banky. */
    else if (g_cm4_ipc_ver != (uint8_t)IPC_VERSION)
        snprintf(buf, sizeof(buf), "CM4:IPCv%u!=%u",
                 (unsigned)g_cm4_ipc_ver, (unsigned)IPC_VERSION);
    else if (g_cm4_net_up)
        snprintf(buf, sizeof(buf), "CM4:OK NET:UP");
    else if (g_cm4_eth_ok && g_cm4_phy_id != 0u)
        snprintf(buf, sizeof(buf), "CM4:OK PHY:%04X", (unsigned)(g_cm4_phy_id & 0xFFFFu));
    else
        snprintf(buf, sizeof(buf), "CM4:OK ETH:--");
    if (force || dchg(c_sys2[4], sizeof(c_sys2[4]), buf)) {
        dtext((int16_t)(DG_RLBL + 196), 394, (int16_t)(DG_COLW - 24 - 196), buf,
              (g_cm4_ipc_ver != (uint8_t)IPC_VERSION) ? UI_COLOR_BAD   /* nesoulad = mereni/data z CM4 nejsou platna */
              : g_cm4_absent                          ? UI_COLOR_WARN
              : (g_cm4_eth_ok ? UI_COLOR_OK : UI_COLOR_WARN), &ui_font_mono_16);
        drew = 1; }

    return drew;
}

void app_gpsdo_render_health(void)
{
    int first = window_first(3);
    if (first) {
        view_set(3);
        window_chrome("SYSTEM HEALTH", WIN_TITLE_Y);
        ui_button_t grf = {.rect = HEALTH_GRAPH_BTN_RECT, .variant = UI_BUTTON_NORMAL, .label = "GRAFY"};
        ui_button_render(&grf);

        /* Levy: RTOS + Stack tasku. */
        ui_card_t c_rtos = {.rect = {DG_LX, 58, DG_COLW, 122},
                            .header_label = "RTOS / Paměť"};
        ui_card_render_chrome(&c_rtos);
        dlabel(DG_LLBL, 104, "Heap free");
        dlabel(DG_LLBL, 132, "Heap min");
        dlabel(DG_LLBL, 160, "CPU");
        /* Uptime presunut do karty "System" (pravy sloupec). */

        ui_card_t c_stk = {.rect = {DG_LX, 218, DG_COLW, 186},
                           .header_label = "Stack tasku (volno)"};
        ui_card_render_chrome(&c_stk);
        dlabel(DG_LLBL, 264, "UiTask");
        dlabel(DG_LLBL, 292, "FpgaTask");
        dlabel(DG_LLBL, 320, "UartTask");
        dlabel(DG_LLBL, 348, "I2C4Task");
        dlabel(DG_LLBL, 376, "Default");

        /* Pravy: I2C + Linky + Napajeni. */
        ui_card_t c_i2c = {.rect = {DG_RX, 58, DG_COLW, 86},
                           .header_label = "I2C sběrnice (chyby)"};
        ui_card_render_chrome(&c_i2c);

        ui_card_t c_lnk = {.rect = {DG_RX, 154, DG_COLW, 116},
                           .header_label = "Periferie / linky"};
        ui_card_render_chrome(&c_lnk);

        ui_card_t c_pwr = {.rect = {DG_RX, 280, DG_COLW, 128},
                           .header_label = "System"};
        ui_card_render_chrome(&c_pwr);
        /* vsechny radky (Napajeni/Uptime/Reset/Selftest) kresli draw_health_values
         * celobarevne (dtext) — konkretni napeti jsou v Diagnostice */
    }
    if (draw_health_values(first)) present_now();
}

/* Roztec radku v oknech s dvousloupcovym seznamem (PAMET). Puvodne z okna SENZORY (zruseno). */
#define SENS_R0   132                /* y prvniho radku */
#define SENS_DY    32                /* rozteč radku */

/* ── Okno GRAFY (s_view=29): casovy prubeh teplot + napajeni (STATUS.md #31) ──
 * Vstup: tlacitko GRAFY v System Health. Kombinovany datovy zdroj:
 *   - KRATKA okna (<=1 h) z RAM decimacni pyramidy (sensor_hist.c) — hladke, od
 *     bootu, vsechny senzory;
 *   - DLOUHA okna (6 h / 1 den / 7 dni) z datalogu (W25Q) — jen veliciny, ktere
 *     datalog uklada (OCXO+deska teplota, OCXO Vc); ostatni serie se u dlouhych
 *     oken vynechaji (v grafu neni cara). Vpravo vertikalni bargrafy AKTUALNICH
 *     hodnot napajecich vetvi s nominalnim markerem (#32) — vzdy z g_sensors[]. */
#define GRAPH_MAXPTS 120
static float s_gbuf[GRAPH_MAXPTS];   /* sdilena serie (jen UiTask kresli) */

/* Presety casoveho okna + zdroj (dlog=1 -> datalog, jinak RAM). */
static const struct { int32_t secs; uint8_t dlog; } GRAPH_PRESETS[] = {
    {180,   0},   /* 3 min  (RAM)     */
    {900,   0},   /* 15 min (RAM)     */
    {3600,  0},   /* 1 h    (RAM)     */
    {21600, 1},   /* 6 h    (datalog) */
    {86400, 1},   /* 1 den  (datalog) */
    {604800,1},   /* 7 dni  (datalog) */
    {2592000,2},   /* 30 dni (kronika, #504) */
    {31536000,2},  /* 1 rok  */
    {315360000,2}, /* 10 let */
};
#define GRAPH_PRESET_N ((int)(sizeof(GRAPH_PRESETS)/sizeof(GRAPH_PRESETS[0])))
static int s_graph_idx = 1;   /* default 15 min */

static const prim_rect_t GRAPH_MINUS = {18, 417, 90, 61};
static const prim_rect_t GRAPH_PLUS  = {214, 417, 90, 61};
/* SESTERSKA dvojice (bez nav_push, jako ALLAN<->HIST): GRAFY (s_view=29, casovy
 * prubeh) <-> PREHLED KANALU (s_view=30, horizontalni bargrafy aktualnich hodnot).
 * Tlacitko ve footeru obou oken prepina mezi nimi; BACK z obou vede tam, odkud
 * byla dvojice otevrena (System Health). */
static const prim_rect_t GRAPH_BARS_BTN = {330, 417, 200, 61};  /* GRAFY -> PREHLED */
static const prim_rect_t HBARS_GRAF_BTN = {18,  417, 200, 61};  /* PREHLED -> GRAFY */

/* Karty: vlevo dva grafy (teploty nahore, OCXO Vc dole), vpravo bargrafy. */
static const prim_rect_t GRAPH_CARD_T  = {18, 58, 544, 176};   /* teploty */
static const prim_rect_t GRAPH_CARD_V  = {18, 242, 544, 168};  /* OCXO Vc  */
static const prim_rect_t GRAPH_CARD_B  = {576, 58, 208, 352};  /* bargrafy */
static const prim_rect_t GRAPH_PLOT_T  = {26, 96, 528, 106};   /* plocha grafu teplot */
static const prim_rect_t GRAPH_PLOT_V  = {26, 280, 528, 116};  /* plocha grafu Vc */

/* Serie teplot (poradi = legenda; barvy viz graph_line_col). */
static const struct { uint8_t id; const char *name; } GRAPH_TEMP[4] = {
    { SENS_T48,    "STM"  },
    { SENS_CORE_T, "MCU"  },
    { SENS_T49,    "OCXO" },
    { SENS_T4A,    "FPGA" },
};
/* Barva serie (UI_COLOR_* jsou runtime makra -> nelze do static init). */
static prim_color_t graph_line_col(int i)
{
    switch (i) { case 0: return UI_COLOR_ACC; case 1: return UI_COLOR_OK;
                 case 2: return UI_COLOR_WARN; default: return UI_COLOR_BAD; }
}

/* v1.5.4: baterie VBAT je v bargrafech ZELENA od 2,7 V (= vychozi prah vystrahy `mon_cfg`), ne jen v pasmu +-15 % kolem nominalu:
 * clanek CR2032 je za zivota 3,3 -> 2,7 V a obvykly stav nema svitit zlute. Pod 2,7 V (vybita) a bez baterie (~0,8 V) je zluta. */
#define VBAT_GREEN_MIN_MV 2700.f

/* Vertikalni bargrafy vpravo — napajeci vetve + Vc, s nominalni hodnotou.
 * 🔴 2026-10-02: AIN2 label/meze preskalovany z "12V" na "+3V3" (viz calib.c
 * pro plne zduvodneni netlistem FPGA_Module_2_1). */
static const struct { uint8_t id; const char *lab; float lo, hi, nom; } GRAPH_BAR[5] = {
    { SENS_ADS2, "3V3", 2970.f, 3630.f, 3300.f },
    { SENS_ADS3, "5V",   4500.f,  5500.f,  5000.f },
    { SENS_VDDA, "REF",  2300.f,  2700.f,  2500.f },
    /* v1.5.4: baterie ma nominal 3,3 V (rev. 2.1) presne ve 2/3 stopy (2,1 + 1,8 * 2/3 = 3,3 V); zelena od 2,7 V (viz graph_bar_ok). */
    { SENS_VBAT, "BAT",  2100.f,  3900.f,  3300.f },
    { SENS_ADS0, "Vc",      0.f,  3300.f,  1650.f },
};

/* Datalog nese jen 4 z merenych velicin -> mapovani senzor->pole (-1 = neni).
 * VBAT pribyl 2026-08-17 (bajt 27 zaznamu) — u dlouhych oken tedy nove jde
 * videt i stárnutí zalozni CR2032. Zaznamy porizene driv ho nemaji a
 * `graph_series_dlog` je preskoci (drzi posledni platnou hodnotu). */
#define GRAPH_DAC 0xFEu   /* kod DAC neni senzor, ale kresli se stejne (dolni graf, jen datalog a kronika) */
static int graph_dlog_field(uint8_t sens)
{ return sens == SENS_T49 ? 0 : sens == SENS_T48 ? 1 : sens == SENS_ADS0 ? 2
       : sens == SENS_VBAT ? 3 : sens == GRAPH_DAC ? 4 : -1; }
/* Kronika ma navic MCU a FPGA. */
static int graph_kron_field(uint8_t sens)
{ return sens == SENS_T49 ? KRON_S_TOCXO : sens == SENS_T48 ? KRON_S_TBOARD : sens == SENS_ADS0 ? KRON_S_VC : sens == SENS_VBAT ? KRON_S_VBAT
       : sens == GRAPH_DAC ? KRON_S_DAC : sens == SENS_CORE_T ? KRON_S_TCORE : sens == SENS_T4A ? KRON_S_TFPGA : -1; }

/* Nacte serii z DATALOGU (field 0=OCXO t, 1=deska t, 2=OCXO Vc, 3=VBAT) do out (oldest→new). */
static int graph_series_dlog(int field, int32_t win_s, float *out, int max_out,
                             float *mn, float *mx, int32_t *span_s)
{
    datalog_status_t st; datalog_get_status(&st);
    if (!st.ready || st.records < 2) return 0;
    int32_t nrec_win = win_s / (int32_t)datalog_period_s(); if (nrec_win < 2) nrec_win = 2;
    int32_t nrec = (nrec_win < (int32_t)st.records) ? nrec_win : (int32_t)st.records;
    int npts = (int)nrec; if (npts > max_out) npts = max_out; if (npts < 2) return 0;
    int32_t stride = nrec / npts; if (stride < 1) stride = 1;
    float mnv = 1e30f, mxv = -1e30f, last = 0; int havelast = 0;
    for (int i = 0; i < npts; i++) {
        uint32_t fn = (uint32_t)((npts - 1 - i) * stride);   /* oldest→newest */
        datalog_rec_t r; float v = 0; int ok = 0;
        if (datalog_read_back(fn, &r)) {
            int16_t raw = (field == 0) ? r.t_ocxo_c100
                        : (field == 1) ? r.t_board_c100
                        : (field == 2) ? r.ocxo_vc_mv : r.vbat_mv;
            ok = (field == 4) ? (r.dac_code != DATALOG_DAC_NONE) : (raw != DATALOG_INVALID16);
            /* Teploty jsou v setinach °C, napeti (Vc i VBAT) uz v mV. */
            v  = (field == 4) ? (float)r.dac_code : (field >= 2) ? (float)raw : (float)raw * 0.01f;
        }
        if (!ok) v = havelast ? last : 0;
        else     { last = v; havelast = 1; }
        out[i] = v;
        if (v < mnv) mnv = v;
        if (v > mxv) mxv = v;
    }
    if (mn) *mn = mnv;
    if (mx) *mx = mxv;
    if (span_s) *span_s = (int32_t)(npts - 1) * stride * (int32_t)datalog_period_s();
    return npts;
}

/* Jednotny fetch serie do s_gbuf (RAM nebo datalog dle use_dlog). */
static int graph_fetch(uint8_t sens, int32_t win_s, int use_dlog,
                       float *mn, float *mx, int32_t *span)
{
    if (use_dlog == 2) {                                 /* kronika: osa je skutecny cas, mezera = NaN (pristroj nebezel) */
        const float *src = kron_series((uint32_t)graph_kron_field(sens));
        int c = 0; float lo = 1e30f, hi = -1e30f;
        if (src == NULL) return 0;
        for (int i = 0; i < GRAPH_MAXPTS; i++) {
            s_gbuf[i] = src[i];
            if (src[i] != src[i]) continue;
            c++; if (src[i] < lo) lo = src[i]; if (src[i] > hi) hi = src[i];
        }
        if (mn) *mn = lo;
        if (mx) *mx = hi;
        if (span) *span = win_s;
        return (c >= 1) ? GRAPH_MAXPTS : 0;
    }
    if (use_dlog) {
        int f = graph_dlog_field(sens);
        if (f < 0) return 0;
        return graph_series_dlog(f, win_s, s_gbuf, GRAPH_MAXPTS, mn, mx, span);
    }
    return sensor_hist_series((sensor_id_t)sens, win_s, s_gbuf, GRAPH_MAXPTS,
                              mn, mx, NULL, span);
}

/* Polyline z s_gbuf (n bodu) do plochy `in`, mapovano [vmin..vmax] -> vyska. */
static void graph_plot(prim_rect_t in, int n, float vmin, float vmax, prim_color_t col)
{
    if (n < 2) return;
    float span = vmax - vmin; if (span < 1e-6f) span = 1.0f;
    int16_t px = in.x, py = 0;
    int pen = 0;                                         /* 0 = pred timhle bodem mezera (NaN) -> nespojovat */
    for (int i = 0; i < n; i++) {
        if (s_gbuf[i] != s_gbuf[i]) { pen = 0; continue; }
        int16_t x = (int16_t)(in.x + (int32_t)i * (in.w - 1) / (n - 1));
        float t = (s_gbuf[i] - vmin) / span; if (t < 0) t = 0; if (t > 1) t = 1;
        int16_t y = (int16_t)(in.y + in.h - 1 - (int)(t * (in.h - 1)));
        if (pen) prim_draw_line((prim_point_t){px, py}, (prim_point_t){x, y}, 2, col);
        else if (i + 1 == n || s_gbuf[i + 1] != s_gbuf[i + 1]) prim_fill_circle((prim_point_t){x, y}, 2, col);   /* osamoceny bod */
        px = x; py = y; pen = 1;
    }
}

/* Mrizka grafu: podklad BG_CARD + 3 vodorovne delici cary (ctvrtiny). */
static void graph_grid(prim_rect_t in)
{
    prim_fill_rect(in, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    for (int q = 1; q < 4; q++) {
        int16_t y = (int16_t)(in.y + (int32_t)q * (in.h - 1) / 4);
        prim_draw_line((prim_point_t){in.x, y},
                       (prim_point_t){(int16_t)(in.x + in.w - 1), y}, 1, UI_COLOR_INK_5);
    }
}

/* Graf teplot: sdilena osa pres vsechny dostupne serie + legenda s akt. hodnotou. */
static void graph_render_temps(int32_t win_s, int use_dlog)
{
    float gmn = 1e30f, gmx = -1e30f; int any = 0;
    int cnt[4];
    for (int k = 0; k < 4; k++) {
        float mn, mx;
        cnt[k] = graph_fetch(GRAPH_TEMP[k].id, win_s, use_dlog, &mn, &mx, NULL);
        if (cnt[k] >= 2) { if (mn < gmn) gmn = mn; if (mx > gmx) gmx = mx; any = 1; }
    }
    graph_grid(GRAPH_PLOT_T);
    if (!any) {
        prim_draw_text((prim_point_t){(int16_t)(GRAPH_PLOT_T.x + GRAPH_PLOT_T.w / 2),
                       (int16_t)(GRAPH_PLOT_T.y + GRAPH_PLOT_T.h / 2)},
                       "čekám na data", &ui_font_sans_18, UI_COLOR_INK_4, PRIM_ALIGN_CENTER);
    } else {
        float pad = (gmx - gmn) * 0.08f; if (pad < 0.1f) pad = 0.1f;
        gmn -= pad; gmx += pad;
        for (int k = 0; k < 4; k++) {
            if (cnt[k] < 2) continue;
            int c2 = graph_fetch(GRAPH_TEMP[k].id, win_s, use_dlog, NULL, NULL, NULL);
            if (c2 >= 2) graph_plot(GRAPH_PLOT_T, c2, gmn, gmx, graph_line_col(k));
        }
        /* Y popisky (min/max osy) vlevo. */
        char b[16];
        fmt_fixed(b, sizeof b, gmx, 1);
        dtext(GRAPH_PLOT_T.x + 2, (int16_t)(GRAPH_PLOT_T.y + 14), 70, b, UI_COLOR_INK_3, &ui_font_mono_14);
        fmt_fixed(b, sizeof b, gmn, 1);
        dtext(GRAPH_PLOT_T.x + 2, (int16_t)(GRAPH_PLOT_T.y + GRAPH_PLOT_T.h - 4), 70, b, UI_COLOR_INK_3, &ui_font_mono_14);
    }
    /* Legenda: [•] name value, 4 polozky v rade pod grafem. */
    for (int k = 0; k < 4; k++) {
        int16_t lx = (int16_t)(GRAPH_CARD_T.x + 12 + k * 132);
        int16_t ly = 222;
        char v[24];
        const sensor_stat_t *s = &g_sensors[GRAPH_TEMP[k].id];
        int avail = (cnt[k] >= 2);
        prim_fill_circle((prim_point_t){(int16_t)(lx + 4), (int16_t)(ly - 5)}, 4,
                         avail ? graph_line_col(k) : UI_COLOR_INK_5);
        if (s->samples) { char n[12]; fmt_fixed(n, sizeof n, s->last, 1);
                          snprintf(v, sizeof v, "%s %s", GRAPH_TEMP[k].name, n); }
        else            snprintf(v, sizeof v, "%s --", GRAPH_TEMP[k].name);
        dtext((int16_t)(lx + 14), ly, 116, v,
              avail ? UI_COLOR_INK_2 : UI_COLOR_INK_4, &ui_font_mono_14);
    }
}

/* ── Dolni graf: OCXO Vc ↔ VBAT, prepinatelne TAPEM ─────────────────────────
 * VBAT (zalozni CR2032) se od 2026-08-17 loguje do datalogu, takze u dlouhych
 * oken jde videt jeji stárnutí — a to je jediny zpusob, jak odhadnout, KDY ji
 * vymenit (prahovy alarm krikne az kdyz je pozde).
 * ⚠️ Zamerne PREPINAC, ne dve serie v jednom grafu: Vc se pohybuje kolem 1,9 V
 * a VBAT kolem 2,9 V, takze spolecny autoscale by obe kresliky zmackl do ~30 %
 * vysky. Tap na kartu je navic zavedeny idiom (karta Druzice bar↔sky). */
static uint8_t s_graph_lo;            /* 0 = OCXO Vc (vychozi), 1 = VBAT, 2 = kod DAC (starnuti OCXO; jen datalog a kronika) */

static void graph_render_vc(int32_t win_s, int use_dlog)
{
    float mn, mx; int32_t span = 0;
    int n = graph_fetch(s_graph_lo == 1u ? (uint8_t)SENS_VBAT : s_graph_lo == 2u ? GRAPH_DAC : (uint8_t)SENS_ADS0, win_s, use_dlog, &mn, &mx, &span);
    graph_grid(GRAPH_PLOT_V);
    if (n < 2) {
        prim_draw_text((prim_point_t){(int16_t)(GRAPH_PLOT_V.x + GRAPH_PLOT_V.w / 2),
                       (int16_t)(GRAPH_PLOT_V.y + GRAPH_PLOT_V.h / 2)},
                       "čekám na data", &ui_font_sans_18, UI_COLOR_INK_4, PRIM_ALIGN_CENTER);
        return;
    }
    float pad = (mx - mn) * 0.08f; if (pad < 1.0f) pad = 1.0f;
    graph_plot(GRAPH_PLOT_V, n, mn - pad, mx + pad,
               s_graph_lo == 1u ? UI_COLOR_WARN : UI_COLOR_ACC);
    char b[16], o[40], sp[16];
    fmt_fixed(b, sizeof b, mx, 0);
    dtext(GRAPH_PLOT_V.x + 2, (int16_t)(GRAPH_PLOT_V.y + 14), 80, b, UI_COLOR_INK_3, &ui_font_mono_14);
    fmt_fixed(b, sizeof b, mn, 0);
    dtext(GRAPH_PLOT_V.x + 2, (int16_t)(GRAPH_PLOT_V.y + GRAPH_PLOT_V.h - 4), 80, b, UI_COLOR_INK_3, &ui_font_mono_14);
    screen_main_fmt_dur(sp, sizeof sp, span);
    snprintf(o, sizeof o, "%ld %s rozsah  ~%s", lround_f(mx - mn), s_graph_lo == 2u ? "LSB" : "mV", sp);
    dtext((int16_t)(GRAPH_PLOT_V.x + GRAPH_PLOT_V.w - 200), (int16_t)(GRAPH_PLOT_V.y + 14),
          200, o, UI_COLOR_INK_3, &ui_font_mono_14);
}

/* Vertikalni bargrafy vpravo: aktualni hodnota vetve + nominalni marker (#32). */
static void graph_render_bars(void)
{
    for (int k = 0; k < 5; k++) {
        int16_t bx = (int16_t)(585 + k * 42);   /* uzsi bary (22 px), vetsi rozestup */
        const sensor_stat_t *s = &g_sensors[GRAPH_BAR[k].id];
        float lo = GRAPH_BAR[k].lo, hi = GRAPH_BAR[k].hi, nom = GRAPH_BAR[k].nom;
        float val = s->last;
        int16_t pct = (int16_t)((val - lo) * 100.f / (hi - lo));
        if (pct < 0) pct = 0;
        if (pct > 100) pct = 100;
        int16_t nomp = (int16_t)((nom - lo) * 100.f / (hi - lo));
        int ok = s->valid && s->samples &&
                 (GRAPH_BAR[k].id == SENS_VBAT ? (val >= VBAT_GREEN_MIN_MV)
                  : ((val > nom - (hi - lo) * 0.15f) && (val < nom + (hi - lo) * 0.15f)));
        /* 55 segmentu (3 px, VGAP 1 -> plni stopu 219 px presne) = jemne rozliseni. */
        ui_bargraph_t bar = {
            .rect = {bx, 118, 22, 219}, .value_pct = s->samples ? pct : 0,
            .color = s->samples ? (ok ? UI_COLOR_OK : UI_COLOR_WARN) : UI_COLOR_INK_5,
            .vertical = 1, .segs = 55, .nominal_pct = nomp };
        ui_bargraph_render(&bar);
        /* hodnota nad barem (V) + popisek pod nim (stred = bx+11). */
        char v[12];
        if (s->samples) fmt_fixed(v, sizeof v, val / 1000.f, 1);
        else            snprintf(v, sizeof v, "--");
        dtext_c((int16_t)(bx + 11), 112, 42, v,
                s->valid ? UI_COLOR_INK : UI_COLOR_INK_3, &ui_font_mono_14);
        dtext_c((int16_t)(bx + 11), 356, 42, GRAPH_BAR[k].lab, UI_COLOR_INK_3, &ui_font_mono_14);
    }
}

/* Footer: presety okna (-/+) + hodnota + zdroj (RAM/datalog). */
static void graph_render_footer(void)
{
    ui_button_t m = {.rect = GRAPH_MINUS, .variant = UI_BUTTON_NORMAL, .label = "-"};
    ui_button_t p = {.rect = GRAPH_PLUS,  .variant = UI_BUTTON_NORMAL, .label = "+"};
    ui_button_render(&m);
    ui_button_render(&p);
    prim_fill_rect_rounded((prim_rect_t){112, 419, 98, 57}, 6, UI_COLOR_BG_CARD, PRIM_BLEND_OVER);
    char v[16];
    screen_main_fmt_dur(v, sizeof v, GRAPH_PRESETS[s_graph_idx].secs);
    prim_draw_text((prim_point_t){161, 450}, v, &ui_font_mono_22, UI_COLOR_INK, PRIM_ALIGN_CENTER);
    prim_draw_text((prim_point_t){161, 470},
                   GRAPH_PRESETS[s_graph_idx].dlog == 2 ? "kronika" : GRAPH_PRESETS[s_graph_idx].dlog ? "datalog" : "RAM",
                   &ui_font_mono_14, UI_COLOR_INK_4, PRIM_ALIGN_CENTER);
    /* Prepinac na sesterske okno PREHLED KANALU (horizontalni bargrafy). */
    ui_button_t hb = {.rect = GRAPH_BARS_BTN, .variant = UI_BUTTON_NORMAL,
                      .label = "PŘEHLED >"};
    ui_button_render(&hb);
}

/* Prekresli VSECHEN dynamicky obsah (grafy + bargrafy). Kazdy kus si cisti box. */
static void graph_render_dynamic(void)
{
    int32_t win = GRAPH_PRESETS[s_graph_idx].secs;
    int dlog = GRAPH_PRESETS[s_graph_idx].dlog;
    if (dlog == 2) (void)kron_series_load((uint32_t)win);
    graph_render_temps(win, dlog);
    graph_render_vc(win, dlog);
    graph_render_bars();
}

static void app_gpsdo_render_graphs(void)
{
    static uint32_t s_key;
    int first = window_first(29);
    if (first) {
        if (s_graph_lo == 2u && !GRAPH_PRESETS[s_graph_idx].dlog) s_graph_lo = 0u;   /* kod DAC v RAM historii neni */
        view_set(29);
        window_chrome("GRAFY", WIN_TITLE_Y);
        ui_card_t ct = {.rect = GRAPH_CARD_T, .header_label = "Teploty [C] v case"};
        ui_card_render_chrome(&ct);
        ui_card_t cv = {.rect = GRAPH_CARD_V,
                        .header_label = s_graph_lo == 2u ? "Kód DAC OCXO [LSB]" : s_graph_lo ? "VBAT: záložní baterie [mV]"
                                                     : "OCXO ladicí napětí [mV]"};
        ui_card_render_chrome(&cv);
        /* Naznak prepinatelnosti — stejny vzor jako "TAP: bar/sky" u karty Druzice. */
        prim_draw_text((prim_point_t){(int16_t)(GRAPH_CARD_V.x + GRAPH_CARD_V.w - 12),
                                      (int16_t)(GRAPH_CARD_V.y + 25)},
                       GRAPH_PRESETS[s_graph_idx].dlog ? "TAP: Vc/VBAT/DAC" : "TAP: Vc/VBAT", &ui_font_mono_14, UI_COLOR_INK_4, PRIM_ALIGN_RIGHT);
        ui_card_t cb = {.rect = GRAPH_CARD_B, .header_label = "Napájecí větve [V]"};
        ui_card_render_chrome(&cb);
        graph_render_footer();
    }
    /* Change-key: RAM okna se hybou 1x/s (uptime — cteni z RAM je levne). DATALOG
     * okna se renderuji JEN pri vstupu / zmene presetu (klic stabilni per preset):
     * jeden render dela az stovky blokujicich QSPI read_back -> periodicke
     * obnovovani by v UiTasku porusilo pravidlo "zadny spin >10 ms" (viz CLAUDE.md).
     * Dlouha historie je stejne minuty/hodiny stara, takze 1x pri otevreni staci. */
    uint32_t key;
    if (GRAPH_PRESETS[s_graph_idx].dlog)
        key = 0x20000000u | (uint32_t)s_graph_idx;                 /* stabilni per preset */
    else
        key = ((uint32_t)s_graph_idx << 24) ^ g_uptime_s;         /* 1x/s posun */
    if (first || key != s_key) {
        s_key = key;
        graph_render_dynamic();
        present_now();
    }
}

/* ── Okno PREHLED KANALU (s_view=30) — horizontalni bargrafy AKTUALNICH hodnot ──
 * Sesterske okno k GRAFY (#31): kdezto GRAFY ukazuje casovy prubeh, tady jsou
 * vsechny kanaly (teploty + napajeni + OCXO Vc + RF) jako vodorovne bary s
 * nominalnim markerem a cislenou hodnotou -> odchylka od ocekavane hodnoty na
 * prvni pohled. Vsechna data jsou REALNA (g_sensors[], SensorsTask 2 Hz), na
 * rozdil od simulovaneho headline. Prepina se tlacitkem (bez nav_push).
 *
 * Layout radku: [label vlevo] [track uprostred + fill + nominal] [hodnota vpravo].
 * Track/hodnota se prekresluji jen pri ZMENE (per-radek dchg-styl), label je
 * staticky (kresli se pri prvnim vstupu). */
#define HBAR_ROWS 10
static const int16_t HB_LBL_X   = 32;    /* label vlevo                     */
static const int16_t HB_TRACK_X = 210;   /* zacatek stopy baru              */
static const int16_t HB_TRACK_W = 452;   /* sirka stopy (210..662)          */
static const int16_t HB_VAL_XR  = 770;   /* prava hrana boxu hodnoty        */
static const int16_t HB_VAL_W   = 100;   /* box hodnoty (670..770)          */
static const prim_rect_t HB_CARD_T = {18, 58,  764, 150};   /* Teploty  */
static const prim_rect_t HB_CARD_V = {18, 216, 764, 194};   /* Napajeni */

/* Popis radku: id senzoru, label, rozsah baru [lo..hi], nominal (<=lo = zadny
 * marker/ok-warn, jen valid=zelena), scale (last -> zobrazovana jednotka),
 * pocet desetin, jednotka. RF (index 9) ma rf=1 = prepocet mV->dBm z g_calib.
 *
 * `deci` (2026-08-16, na vyzadani): teploty na SETINY, napeti na TISICINY —
 * ADS1115 ma 16 bit na +-4,096 V (125 uV/LSB) a TMP117 0,0078 C/LSB, takze ta
 * mista nesou skutecne rozliseni, nedopisuji se nuly. Vic uz nema smysl: sum
 * poslednich mV je vetsi nez krok. ⚠️ Strop je `HB_VAL_W` = 100 px pri mono_16
 * (10 px/znak) = **10 znaku**; nejdelsi realny retezec je "-61.2 dBm" (9) a
 * "13.092 V" (8) — dalsi desetinne misto u dBm uz by se do boxu neveslo.
 * `fmt_fixed` umi `decimals` jen 1..3 (jinak utne na cele cislo). */
static const struct {
    uint8_t id; const char *lab; float lo, hi, nom, scale; uint8_t deci;
    const char *unit; uint8_t rf;
} HBAR[HBAR_ROWS] = {
    { SENS_T48,    "STM board",  0.f, 70.f,  -1.f, 1.f,     2, " C",   0 },
    /* ⚠️ `deci` 1 (ostatni teploty 2): cidlo v kremiku ma sum v jednotkach °C,
     * druha desetina by byla vymyslena — viz `temp_deci`. */
    { SENS_CORE_T, "MCU jádro",  0.f, 90.f,  -1.f, 1.f,     1, " C",   0 },
    { SENS_T49,    "OCXO",       0.f, 70.f,  -1.f, 1.f,     2, " C",   0 },
    { SENS_T4A,    "FPGA board", 0.f, 70.f,  -1.f, 1.f,     2, " C",   0 },
    /* ⚠️ `lo`/`hi`/`nom` MUSI byt v ZOBRAZOVANE jednotce (tedy uz po `scale`), ne
     * v syrove hodnote senzoru. Do 2026-08-16 tu byly MILIVOLTY (10800/13200/12000),
     * zatimco `hbar_disp()` prevadi syrovych 13092 mV na 13.092 V -> porovnavaly se
     * volty s milivolty, `bar` vyslo zaporne a clamp ho srazil na 0. Vysledek: bar
     * byl PRAZDNY, ackoli hodnota vpravo (jde pres tentyz `hbar_disp`) byla spravne.
     * REF marker to nechytil, protoze se pocita primo z `nom` — tedy mV proti mV. */
    /* 🔴 2026-10-02: AIN2 preskalovano z "12V"/10,8-13,2V na "+3V3"/2,97-3,63V
     * (viz calib.c pro plne zduvodneni netlistem FPGA_Module_2_1). */
    { SENS_ADS2,   "AIN2 +3V3", 2.97f,  3.63f,  3.30f,  0.001f, 3, " V",   0 },
    { SENS_ADS3,   "AIN3 5V",     4.5f,   5.5f,   5.0f,  0.001f, 3, " V",   0 },
    { SENS_VDDA,   "REF 2V5",     2.3f,   2.7f,   2.5f,  0.001f, 3, " V",   0 },
    { SENS_VBAT,   "VBAT",        2.1f,   3.9f,   3.3f,  0.001f, 3, " V",   0 },   /* v1.5.4: nominal 3,3 V presne ve 2/3 stopy; zelena od 2,7 V (hbar_row_draw) */
    { SENS_ADS0,   "AIN0 OCXO Vc", 0.0f,   3.3f,   1.65f, 0.001f, 3, " V",   0 },
    { SENS_ADS1,   "RF level",    -80.f,   10.f,  -100.f, 1.f,     1, " dBm", 1 },  /* nom < lo = zadny REF marker (RF nema ocekavanou hodnotu) */
};
/* Stred radku (y) pro index r (0..3 = karta Teploty, 4..9 = karta Napajeni). */
static int16_t hbar_cy(int r)
{
    return (r < 4) ? (int16_t)(110 + r * 28)          /* 110/138/166/194     */
                   : (int16_t)(266 + (r - 4) * 26);   /* 266..396 (6 radku)  */
}

/* ── Segmentovany horizontalni bar (#47 granularita) ─────────────────────────
 * Stopa je slozena z HB_SEGS malych segmentu; vyplneny usek = AKTUALNI hodnota,
 * plus barevne markery MIN / MAX / REFERENCNI (nominal) prekresli svuj segment
 * -> na prvni pohled aktualni hodnota vs. dosud videny rozsah [min,max] i
 * ocekavana (nominalni) hodnota. Barvy viz legenda (hbar_legend):
 *   AKT = zelena/amber vypln, REF = accent, MIN = violet, MAX = cervena. */
/* Granularita horizontalnich baru — vyvoj 2026-08-12:
 *   45 segmentu: sw = (452 - 44*2)/45 = 8 px, krok 2,22 %   (puvodni)
 *   56 segmentu: sw = (452 - 55*2)/56 = 6 px, krok 1,79 %
 *   64 segmentu: sw = (452 - 63*2)/64 = 5 px, krok 1,56 %   <- ted
 * Geometrie je parametricka (hb_seg si sw dopocita, hb_marker_idx skaluje pct),
 * takze staci menit HB_SEGS. Segmenty zaberou 64*5 + 63*2 = 446 z 452 px; 6 px
 * vpravo zustane nevyuzitych — zamerne se to nedorovnava, aby hb_seg zustalo
 * trivialni (pouziva ho i kresleni markeru).
 *
 * ⚠️ FYZIKALNI STROP: panel ma 8,54 px/mm, takze 5px segment = 0,59 mm. Markery
 * MIN/MAX/REF kresli JEDINY segment — pod ~4 px (0,47 mm) uz je barevny prouzek
 * spatne rozeznatelny. Dalsi zjemneni pri HB_SGAP=2 srazi sw na 4 px; jit vys
 * znamena zmensit i mezeru na 1 px (napr. 75 segmentu = sw 5 px, krok 1,33 %),
 * coz ale setre "LED bar" vzhled -> bar zacne splyvat v plnou listu. */
#define HB_SEGS  64          /* pocet segmentu (452 px / 7 px na segment vc. mezery) */
#define HB_SGAP  2           /* mezera mezi segmenty [px]                            */

/* Prepocet SYROVE hodnoty senzoru (s->last/min/max) na zobrazovanou jednotku. */
static float hbar_disp(int r, float raw)
{
    if (HBAR[r].rf) {   /* AD8307 — jediny prevod `mp_ad8307_dbm` (F-0165) */
        float d;
        /* Neplatna strmost -> NaN = „nevim": text vyjde „--" (`fmt_fixed`),
         * bar prazdny (`hbar_pct_disp`). Drive se tise dosadilo 25 mV/dB.
         * 🔴 2026-10-02: AD8307 na teto desce neni (RF_LEVEL_HW_PRESENT,
         * calib.h) — stejna „nevim" cesta, aby se nezobrazilo cislo ze
         * spatneho vstupu (AIN1 je VBUS). */
        return (RF_LEVEL_HW_PRESENT &&
                mp_ad8307_dbm(raw, g_calib.ad8307_slope_mv_db,
                             g_calib.ad8307_intercept_dbm, &d)) ? d : NAN;
    }
    return raw * HBAR[r].scale;
}
/* Zobrazovana hodnota -> pct (0..100) v rozsahu baru [lo..hi]. */
static int16_t hbar_pct_disp(int r, float disp)
{
    float bar = (disp - HBAR[r].lo) / (HBAR[r].hi - HBAR[r].lo);
    /* `!(bar >= 0)` chyti i NaN (F-0165: „nevim" z `hbar_disp`) — jinak by
     * `(int16_t)(NaN*100)` bylo UB. */
    if (!(bar >= 0.f)) bar = 0.f; else if (bar > 1.f) bar = 1.f;
    return (int16_t)(bar * 100.f + 0.5f);
}
/* Obdelnik segmentu i uvnitr stopy tr (vyska = stopa bez 1px okraje). */
static prim_rect_t hb_seg(prim_rect_t tr, int16_t i)
{
    int16_t sw = (int16_t)((tr.w - (HB_SEGS - 1) * HB_SGAP) / HB_SEGS);
    if (sw < 1) sw = 1;
    int16_t sx = (int16_t)(tr.x + i * (sw + HB_SGAP));
    return (prim_rect_t){ sx, (int16_t)(tr.y + 1), sw, (int16_t)(tr.h - 2) };
}
/* Segment, ktery kryje danou pct pozici (marker). */
static int16_t hb_marker_idx(int16_t pct)
{
    int16_t i = (int16_t)((int32_t)pct * HB_SEGS / 100);
    if (i >= HB_SEGS) i = (int16_t)(HB_SEGS - 1);
    if (i < 0) i = 0;
    return i;
}

/* Zobrazovana hodnota radku r + odpovidajici bar_pct (0..100). Vraci 1 kdyz
 * jsou platna data (samples>0). RF prepocita mV->dBm z kalibrace. */
static int hbar_value(int r, char *out, size_t n, int16_t *pct_out)
{
    const sensor_stat_t *s = &g_sensors[HBAR[r].id];
    if (!s->samples) { snprintf(out, n, "--"); *pct_out = 0; return 0; }
    float disp = hbar_disp(r, s->last);
    *pct_out = hbar_pct_disp(r, disp);
    char num[16]; fmt_fixed(num, sizeof num, disp, HBAR[r].deci);
    snprintf(out, n, "%s%s", num, HBAR[r].unit);
    return 1;
}

/* Kompaktni legenda barev markeru — ve footeru vpravo od tlacitka "< GRAFY"
 * (kresli se jednou). ⚠️ NELZE vedle nadpisu: window_chrome kresli titulek
 * CENTROVANE (SCREEN_W/2, mono_25) a "PREHLED KANALU" saha az ~x=505 -> kolize. */
static void hbar_legend(void)
{
    struct { const char *t; prim_color_t c; } it[4] = {
        { "AKT", UI_COLOR_OK },     { "REF", UI_COLOR_ACC },
        { "MIN", UI_COLOR_VIOLET }, { "MAX", UI_COLOR_BAD },
    };
    int16_t x = 250;                 /* za tlacitkem GRAFY (18..218), y = stred footeru */
    for (int i = 0; i < 4; i++) {
        prim_fill_rect((prim_rect_t){x, 440, 14, 14}, it[i].c, PRIM_BLEND_OVER);
        prim_draw_text((prim_point_t){(int16_t)(x + 18), 452}, it[i].t,
                       &ui_font_mono_16, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
        x = (int16_t)(x + 78);
    }
}

/* Prekresli dynamickou cast JEDNOHO radku (track + segmenty + markery + hodnota).
 * Cely radek se nejdriv vycisti (REPLACE) -> mark_dirty pokryje copy-forward. */
static void hbar_row_bar(int r, int16_t pct, int16_t minp, int16_t maxp,
                         int valid, int samples)
{
    int16_t cy = hbar_cy(r);
    /* Vycisti zonu STOPY (label vlevo je staticky, box hodnoty vpravo si cisti
     * `dtext_a` sam) — clear je zaroven ten `mark_dirty`, na ktery se veze
     * copy-forward zaobleni stopy (`aa_corner` jde mimo DMA2D). */
    prim_fill_rect((prim_rect_t){HB_TRACK_X, (int16_t)(cy - 11), HB_TRACK_W, 22},
                   UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    /* Stopa (podklad). */
    prim_rect_t tr = {HB_TRACK_X, (int16_t)(cy - 7), HB_TRACK_W, 14};
    prim_fill_rect_rounded(tr, 3, UI_COLOR_INK_5, PRIM_BLEND_OVER);
    prim_stroke_rect_rounded(tr, 3, 1, UI_COLOR_LINE);
    if (samples) {
        int has_nom = (HBAR[r].nom > HBAR[r].lo);
        int ok = 1;
        if (has_nom) {
            float dev  = (HBAR[r].hi - HBAR[r].lo) * 0.15f;
            float disp = HBAR[r].lo + (HBAR[r].hi - HBAR[r].lo) * pct / 100.f;
            ok = (disp > HBAR[r].nom - dev) && (disp < HBAR[r].nom + dev);
            if (HBAR[r].id == SENS_VBAT) ok = (disp >= VBAT_GREEN_MIN_MV / 1000.f);   /* v1.5.4: baterie zelena od 2,7 V */
        }
        /* AKTUALNI = vyplneny usek segmentu (zelena/amber dle odchylky). */
        prim_color_t base = valid ? (ok ? UI_COLOR_OK : UI_COLOR_WARN) : UI_COLOR_INK_4;
        int16_t lit = (int16_t)(((int32_t)pct * HB_SEGS + 50) / 100);
        for (int16_t i = 0; i < lit; i++)
            prim_fill_rect(hb_seg(tr, i), base, PRIM_BLEND_OVER);
        /* Markery kresli PRES vypln (at jsou videt i uvnitr zelene): */
        prim_fill_rect(hb_seg(tr, hb_marker_idx(minp)), UI_COLOR_VIOLET, PRIM_BLEND_OVER); /* MIN */
        prim_fill_rect(hb_seg(tr, hb_marker_idx(maxp)), UI_COLOR_BAD,    PRIM_BLEND_OVER); /* MAX */
        if (has_nom) {                                                  /* REFERENCNI (nominal) */
            int16_t refp = hbar_pct_disp(r, HBAR[r].nom);
            prim_fill_rect(hb_seg(tr, hb_marker_idx(refp)), UI_COLOR_ACC, PRIM_BLEND_OVER);
        }
    }
}

/* Hodnota vpravo (vlastni box-clear) — oddelena od stopy, protoze se meni
 * MNOHEM casteji: pri 3 desetinach preblikne kazdy mV sumu, zatimco bar se
 * hne az pri ~1 % rozsahu (u 12V vetve 24 mV). Kdyby oboji kreslil jeden
 * `hbar_row_draw` jako do 2026-08-16, prekresloval by se pri kazdem tiku
 * cely radek vcetne 64 segmentu — pri 2 Hz a peti napetovych radcich zbytecne. */
static void hbar_row_val(int r, int valid, int samples, const char *val)
{
    dtext_a(HB_VAL_XR, (int16_t)(hbar_cy(r) + 6), HB_VAL_W, val,
            samples ? (valid ? UI_COLOR_INK : UI_COLOR_INK_3) : UI_COLOR_INK_4,
            &ui_font_mono_16, DTEXT_RIGHT);
}

static void app_gpsdo_render_hbars(void)
{
    static int16_t  s_pct[HBAR_ROWS], s_minp[HBAR_ROWS], s_maxp[HBAR_ROWS];
    static char     s_val[HBAR_ROWS][16];
    static uint8_t  s_valid[HBAR_ROWS];
    int first = window_first(30);
    if (first) {
        view_set(30);
        window_chrome("PŘEHLED KANÁLU", WIN_TITLE_Y);
        hbar_legend();
        ui_card_t ct = {.rect = HB_CARD_T, .header_label = "Teploty [C]"};
        ui_card_render_chrome(&ct);
        ui_card_t cv = {.rect = HB_CARD_V, .header_label = "Napájení + RF"};
        ui_card_render_chrome(&cv);
        /* Staticke labely radku (kresli se jednou; dynamicka cast je vpravo). */
        for (int r = 0; r < HBAR_ROWS; r++)
            prim_draw_text((prim_point_t){HB_LBL_X, (int16_t)(hbar_cy(r) + 6)},
                           HBAR[r].lab, &ui_font_mono_16, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
        /* Prepinac zpet na GRAFY (sesterske okno). */
        ui_button_t gb = {.rect = HBARS_GRAF_BTN, .variant = UI_BUTTON_NORMAL,
                          .label = "< GRAFY"};
        ui_button_render(&gb);
    }
    /* Per-radek zmena: prekresli jen radky, kde se zmenilo pct/min/max nebo text. */
    int drew = first;
    for (int r = 0; r < HBAR_ROWS; r++) {
        char val[16]; int16_t pct;
        const sensor_stat_t *s = &g_sensors[HBAR[r].id];
        int valid = s->valid;
        hbar_value(r, val, sizeof val, &pct);
        int16_t minp = s->samples ? hbar_pct_disp(r, hbar_disp(r, s->min)) : 0;
        int16_t maxp = s->samples ? hbar_pct_disp(r, hbar_disp(r, s->max)) : 0;
        /* ⚠️ `valid` MUSI byt v obou klicich: pri vypadku senzoru drzi `last`
         * posledni dobrou hodnotu, takze se pct ani text NEZMENI — bez tohohle
         * by radek zustal zeleny a vypadek by nebyl videt (chyba do 2026-08-16). */
        int vchg = first || (uint8_t)valid != s_valid[r];
        if (vchg || pct != s_pct[r] || minp != s_minp[r] || maxp != s_maxp[r]) {
            s_pct[r] = pct; s_minp[r] = minp; s_maxp[r] = maxp;
            hbar_row_bar(r, pct, minp, maxp, valid, s->samples);
            drew = 1;
        }
        if (vchg || strcmp(val, s_val[r]) != 0) {
            snprintf(s_val[r], sizeof s_val[r], "%s", val);
            hbar_row_val(r, valid, s->samples, val);
            drew = 1;
        }
        s_valid[r] = (uint8_t)valid;
    }
    if (drew) present_now();
}

/* ── Okno MATH / LIMITY (s_view=31, #43 Math Mx+B + #44 limit pass/fail) ──────
 * Aplikuje na mereny kmitocet (screen_main_freq_hz — DNES SIMULACE, po #2 realny)
 * transformaci Y = M*X + B (+ relativni NULL) a limitni pass/fail test. Konfigurace
 * v g_meas_cfg (meas_math.h); prubezne vyhodnoceni + alarm bezi i mimo okno
 * (app_gpsdo_tick_stats_sample -> g_meas_verdict -> alarm.c). Vstup: dlazdice
 * "Math/Limity" v Menu. */
static const double MATH_M_PRESETS[]    = {0.5, 1.0, 2.0, 10.0, 100.0};
#define MATH_M_N ((int)(sizeof(MATH_M_PRESETS)/sizeof(MATH_M_PRESETS[0])))
static const double MATH_BAND_PRESETS[] = {0.001, 0.01, 0.1, 1.0, 10.0};
#define MATH_BAND_N ((int)(sizeof(MATH_BAND_PRESETS)/sizeof(MATH_BAND_PRESETS[0])))
#define MATH_B_STEP 1.0                 /* krok offsetu B [Hz] na tap */
static int s_math_m_idx  = 1;           /* ×1.0 */
static int s_math_band_idx = 3;         /* ±1 Hz */

/* Rozvrzeni (dve karty). ⚠️ Tlacitka h=64 (7,5 mm) — projektovy standard dotyk.
 * cile z TODO #11 (56 px = 6,6 mm bylo pod hranici 7 mm). */
static const prim_rect_t MATH_CARD_A = {18, 58,  764, 182};   /* Vypocet Y=M*X+B  */
static const prim_rect_t MATH_CARD_B = {18, 246, 764, 166};   /* Limity pass/fail */
#define MATH_LBL_X    40
#define MATH_VAL_XR   760              /* prava hrana boxu X/Y hodnoty */
#define MATH_VAL_W    420
#define MATH_X_BASE   112   /* -8 px: pod Y vznikl tolerancni pas */
#define MATH_Y_BASE   144   /* dtext_a cisti 128..150; pas zacina na 150 */
/* Tlacitka karty A (rada, y=170 h=64 -> 170..234, karta konci 240). */
static const prim_rect_t MATH_BTN_MATH = {30, 170, 150, 64};
static const prim_rect_t MATH_BTN_M    = {192, 170, 120, 64};
static const prim_rect_t MATH_BTN_BM   = {324, 170, 64, 64};   /* B - */
static const prim_rect_t MATH_BOX_B    = {392, 170, 84, 64};   /* hodnota B */
static const prim_rect_t MATH_BTN_BP   = {480, 170, 64, 64};   /* B + */
static const prim_rect_t MATH_BTN_NULL = {556, 170, 204, 64};
/* Karta B (badge nahore, tlacitka y=346 h=64 -> 346..410, karta konci 412). */
static const prim_rect_t MATH_BADGE    = {30, 288, 190, 54};   /* verdikt PASS/FAIL */
static const prim_rect_t MATH_BTN_LIM  = {30, 346, 160, 64};
static const prim_rect_t MATH_BTN_BANDM= {200, 346, 120, 64};  /* pasmo - */
static const prim_rect_t MATH_BTN_BANDP= {330, 346, 120, 64};  /* pasmo + */
static const prim_rect_t MATH_BTN_ALRM = {460, 346, 200, 64};

/* Kmitocet [Hz] -> "10000000.00000 Hz" (bez %f — nano.specs; integer extrakce,
 * 5 desetin jako headline). Zaporne (po NULL) se znamenkem. */
static void fmt_hz(double v, char *out, size_t n)
{
    /* 🔴 F-0160: NaN projde `a >= 4.2e9` (porovnani s NaN je vzdy nepravda)
     * a `(uint32_t)NaN` je UB — na Cortex-M7 `VCVT` da 0, takze se tiskla
     * VEROHODNA „0.00000 Hz". NaN je dosazitelne pres SCPI (viz
     * `meas_limit_eval`). SCPI dvojce `fmt_scpi_hz_d` to melo osetrene
     * odjakziva; tahle kopie ne (L-0012). */
    if (v != v) { snprintf(out, n, "-- Hz"); return; }
    const char *sgn = (v < 0.0) ? "-" : "";
    double a = (v < 0.0) ? -v : v;
    if (a >= 4.2e9) { snprintf(out, n, "%s>4G Hz", sgn); return; }   /* uint32 strop (i +-Inf) */
    uint32_t whole = (uint32_t)a;
    uint32_t frac  = (uint32_t)((a - (double)whole) * 100000.0 + 0.5);
    if (frac >= 100000u) { whole++; frac -= 100000u; }
    snprintf(out, n, "%s%lu.%05lu Hz", sgn, (unsigned long)whole, (unsigned long)frac);
}

/* ── double -> "+cele.des" s `dec` (0..5) desetinami, VZDY se znamenkem ────────
 * ⚠️ ZADNE `%f` — projekt linkuje **nano.specs BEZ float formatovani** (overeno
 * v mapfile: `_printf_float`/`_dtoa_r` nejsou slinkovane), takze `%f` vytiskne
 * PRAZDNO. Stejny duvod jako u `fmt_hz`/`fmt_fixed`; tenhle helper navic drzi
 * double presnost (fmt_fixed bere float) a umi az 5 desetin (fmt_fixed 3) —
 * potrebuje to okno Odchylka xN (ppm/ppb na 5 mist).
 * `dec` se sanituje na 0..5, |v| nad 4,2e9 (strop unsigned long) se zkrati. */
static void fmt_sdec(char *out, size_t n, double v, int dec)
{
    /* F-0160: NaN by proslo mezi `a >= 4.2e9` a skoncilo `(unsigned long)NaN` = UB
     * (viz `fmt_hz` o par radku vyse — stejna vada, stejna oprava). */
    if (v != v) { snprintf(out, n, "--"); return; }
    const char *sgn = (v < 0.0) ? "-" : "+";
    double a = (v < 0.0) ? -v : v;
    if (dec < 0) dec = 0;
    if (dec > 5) dec = 5;
    if (a >= 4.2e9) { snprintf(out, n, "%s>4G", sgn); return; }
    unsigned long scale = 1;
    for (int i = 0; i < dec; i++) scale *= 10ul;
    unsigned long w = (unsigned long)a;
    unsigned long f = (unsigned long)((a - (double)w) * (double)scale + 0.5);
    if (f >= scale) { w++; f -= scale; }
    switch (dec) {
    case 1:  snprintf(out, n, "%s%lu.%01lu", sgn, w, f); break;
    case 2:  snprintf(out, n, "%s%lu.%02lu", sgn, w, f); break;
    case 3:  snprintf(out, n, "%s%lu.%03lu", sgn, w, f); break;
    case 4:  snprintf(out, n, "%s%lu.%04lu", sgn, w, f); break;
    case 5:  snprintf(out, n, "%s%lu.%05lu", sgn, w, f); break;
    default: snprintf(out, n, "%s%lu",       sgn, w);    break;
    }
}

/* `fmt_sdec` bez vynuceneho '+' (zaporna hodnota si '-' nechava).
 * 🔴 POUZIVAT MISTO `fmt_fixed` VSUDE, KDE JE `dec >= 4`: `fmt_fixed` ma
 * `switch` jen pro 1..3 desetiny a pro cokoli vyssiho TISE spadne do
 * `default:`, ktery vytiskne POUZE CELOU CAST — bez jakehokoli varovani.
 * Realne to znamenalo, ze σ v okne MERENI (5 desetin) hlasila vzdy „0 Hz"
 * (σ dobreho OCXO je hluboko pod 1 Hz), perioda „100 ns" misto „100.0000 ns"
 * a nejistota U v okne ANALYZA „+-0 Hz". Nalezeno pri #109 -> STATUS #132.
 * `fmt_sdec` je navic double, ne float (min. 15 platnych cislic misto 7). */
static void fmt_dec_u(char *b, size_t n, double v, int dec)
{
    char t[32];
    fmt_sdec(t, sizeof t, v, dec);
    str_copy(b, n, (t[0] == '+') ? t + 1 : t);
}

/* Odchylka ve zvolene RELATIVNI jednotce -> text s jednotkou. Pravidlo (zadani uzivatele 2026-10-18, „kdekoliv v pristroji“):
 * pokud by ppm bylo POD 1 (|rel| < 1e-6), pise se misto nej ppb A JEN NA DESETINY (1 desetina); ppb a ppt vubec jen na desetiny.
 * ppm (>= 1 ppm) ma 4 desetiny. `unit` je pozadovana jednotka z mp_unit_t (Hz/rel tu nejsou). `rel` = (f - nominal)/nominal. */
static void fmt_rel_unit(char *b, size_t n, double rel, mp_unit_t unit, int sign)
{
    mp_unit_t u = unit;
    double a = (rel < 0.0) ? -rel : rel;
    if (u == MP_UNIT_PPM && a < 1e-6) u = MP_UNIT_PPB;   /* ppm pod nulou (< 1) -> ppb */
    double v; int dec;
    switch (u) {
    case MP_UNIT_PPM: v = rel * 1e6;  dec = 4; break;
    case MP_UNIT_PPB: v = rel * 1e9;  dec = 1; break;
    case MP_UNIT_PPT: v = rel * 1e12; dec = 1; break;
    default:          v = rel;        dec = 5; break;
    }
    char t[32];
    if (sign) fmt_sdec(t, sizeof t, v, dec); else fmt_dec_u(t, sizeof t, v, dec);
    snprintf(b, n, "%s %s", t, mp_unit_label(u));
}

/* Dopocita UI preset indexy (M, pasmo) z g_meas_cfg — po nacteni z flash
 * (syscfg) drzi cfg hodnoty, ale indexy jsou app-lokalni. M je v cfg presne
 * (round-trip pres flash zachova bit-vzor), pasmo = (hi-lo)/2 s tolerance. */
static void math_sync_idx(void)
{
    s_math_m_idx = 1;                                   /* fallback x1.0 */
    for (int i = 0; i < MATH_M_N; i++)
        if (MATH_M_PRESETS[i] == g_meas_cfg.m) { s_math_m_idx = i; break; }
    double band = (g_meas_cfg.hi - g_meas_cfg.lo) * 0.5;
    for (int i = 0; i < MATH_BAND_N; i++) {
        double d = band - MATH_BAND_PRESETS[i]; if (d < 0) d = -d;
        if (d < MATH_BAND_PRESETS[i] * 0.01) { s_math_band_idx = i; break; }
    }
}

/* Pri zapnutych limitech nastavi meze = aktualni Y ± pasmo (bench "null then band").
 * Pracuje nad PREDANOU kopii `c`, ne primo nad `g_meas_cfg` — volajici commituje
 * celou kopii atomicky (F-0052), takze dvojice lo/hi nikdy neunikne roztrzena. */
static void math_recenter_limits(meas_cfg_t *c)
{
    double y = meas_math_apply(c, screen_main_freq_hz());
    double band = MATH_BAND_PRESETS[s_math_band_idx];
    c->lo = y - band;
    c->hi = y + band;
}

/* Verdikt badge (zive — barva dle stavu). */
static void math_draw_badge(meas_verdict_t v)
{
    const char *t; prim_color_t bg;
    switch (v) {
    case MEAS_PASS: t = "PASS";    bg = UI_COLOR_OK;    break;
    case MEAS_LO:   t = "FAIL LO"; bg = UI_COLOR_BAD;   break;
    case MEAS_HI:   t = "FAIL HI"; bg = UI_COLOR_BAD;   break;
    default:        t = "---";     bg = UI_COLOR_INK_5; break;   /* limity vypnute */
    }
    prim_fill_rect(MATH_BADGE, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_fill_rect_rounded(MATH_BADGE, 8, bg, PRIM_BLEND_OVER);
    prim_draw_text((prim_point_t){(int16_t)(MATH_BADGE.x + MATH_BADGE.w / 2),
                   (int16_t)(MATH_BADGE.y + MATH_BADGE.h / 2 + 8)},
                   t, &ui_font_mono_22, UI_COLOR_BG_0, PRIM_ALIGN_CENTER);
}

/* ── Tolerancni pas (okno MATH/LIMITY) ──────────────────────────────────────
 * 🔴 PROC: limitni tester ma jedinou otazku — „kde jsem vuci mezim a jak daleko".
 * Verdikt PASS/FAIL ji zodpovi jen napul (tesne uvnitr a hluboko uvnitr vypada
 * stejne) a Lo/Hi jako dve cisla v Hz uz vubec. Kazdy bench limit tester ma
 * proto pruh; tohle je on.
 *
 * ⚠️ Stupnice je **2x pasmo**, takze PASS zona zabira prostrednich 50 % a je
 * videt i JAK DALEKO za limitem jsi. Kdyby stupnice byla jen [lo..hi], vsechny
 * poruchy by vypadaly stejne (zaraz na kraji).
 * ⚠️ Znacka se KLAMPUJE na okraj — mimo stupnici se kresli cervene, takze se
 * „mimo rozsah" nepleteje s „tesne za limitem". */
static const prim_rect_t MATH_BAR_CLR = { 36, 150, 728, 16 };
static const prim_rect_t MATH_BAR_TR  = { 40, 152, 720, 12 };

static void math_limit_bar(double y)
{
    prim_fill_rect(MATH_BAR_CLR, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);

    double lo = g_meas_cfg.lo, hi = g_meas_cfg.hi;
    if (!g_meas_cfg.limit_en || hi <= lo) {
        /* U16 (revize UI 2026-11-26): bez limitu se stopa nekresli -- text pres ni (INK_4 na INK_5) byl necitelny. */
        prim_draw_text((prim_point_t){(int16_t)(MATH_BAR_TR.x + MATH_BAR_TR.w / 2),
                                      (int16_t)(MATH_BAR_TR.y + 11)},
                       "limity vypnute", &ui_font_sans_14, UI_COLOR_INK_4, PRIM_ALIGN_CENTER);
        return;
    }
    prim_fill_rect_rounded(MATH_BAR_TR, 3, UI_COLOR_INK_5, PRIM_BLEND_OVER);
    /* PASS zona = prostrednich 50 % stopy. */
    int16_t q = (int16_t)(MATH_BAR_TR.w / 4);
    prim_fill_rect_rounded((prim_rect_t){(int16_t)(MATH_BAR_TR.x + q), (int16_t)(MATH_BAR_TR.y + 1),
                                         (int16_t)(MATH_BAR_TR.w / 2), (int16_t)(MATH_BAR_TR.h - 2)},
                           2, UI_COLOR_OK, PRIM_BLEND_OVER);
    /* Znacka Y: p=0 na `lo`, p=1 na `hi` -> x = 25 % + p*50 % stupnice. */
    double p = (y - lo) / (hi - lo);
    double xf = 0.25 + 0.5 * p;
    int    out = (xf < 0.0 || xf > 1.0);
    if (xf < 0.0) xf = 0.0;
    if (xf > 1.0) xf = 1.0;
    int16_t mx = (int16_t)(MATH_BAR_TR.x + (int16_t)(xf * (MATH_BAR_TR.w - 5)));
    prim_color_t mc = out ? UI_COLOR_BAD
                          : ((p < 0.0 || p > 1.0) ? UI_COLOR_BAD : UI_COLOR_BG_0);
    prim_fill_rect((prim_rect_t){mx, (int16_t)(MATH_BAR_TR.y - 2), 5,
                                 (int16_t)(MATH_BAR_TR.h + 4)}, mc, PRIM_BLEND_OVER);
}

/* Staticke prvky (karty + labely + poznamka) — jen pri prvnim vstupu. */
static void math_render_static(void)
{
    ui_card_t ca = {.rect = MATH_CARD_A, .header_label = "Výpočet   Y = M * X + B"};
    ui_card_render_chrome(&ca);
    ui_card_t cb = {.rect = MATH_CARD_B, .header_label = "Limity   (PASS / FAIL)"};
    ui_card_render_chrome(&cb);
    prim_draw_text((prim_point_t){MATH_LBL_X, MATH_X_BASE}, "X (měřeno)",
                   &ui_font_mono_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    prim_draw_text((prim_point_t){MATH_LBL_X, MATH_Y_BASE}, "Y (výsledek)",
                   &ui_font_mono_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    prim_draw_text((prim_point_t){30, 462},
                   "Aplikuje se na měřený kmitočet (hlavní číslo).",   /* U09: driv "dnes simulace, viz #2" */
                   &ui_font_sans_16, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
}

/* Ovladace + Lo/Hi/pasmo text (stavove — pri vstupu a po kazdem tapu). */
static void math_render_controls(void)
{
    prim_fill_rect((prim_rect_t){26, 166, 748, 72},  UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_fill_rect((prim_rect_t){26, 284, 748, 128}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);

    /* Karta A: MATH / M / B-/B+/ NULL. */
    ui_button_t bm = {.rect = MATH_BTN_MATH,
                      .variant = g_meas_cfg.math_en ? UI_BUTTON_RUN : UI_BUTTON_NORMAL,
                      .label = g_meas_cfg.math_en ? "MATH ZAP" : "MATH VYP"};
    ui_button_render(&bm);
    char mb[16]; fmt_fixed(mb, sizeof mb, g_meas_cfg.m, 1);
    char ml[20]; snprintf(ml, sizeof ml, "M x%s", mb);
    ui_button_t bM = {.rect = MATH_BTN_M, .variant = UI_BUTTON_NORMAL, .label = ml};
    ui_button_render(&bM);
    ui_button_t bBm = {.rect = MATH_BTN_BM, .variant = UI_BUTTON_NORMAL, .label = "B -"};
    ui_button_t bBp = {.rect = MATH_BTN_BP, .variant = UI_BUTTON_NORMAL, .label = "B +"};
    ui_button_render(&bBm); ui_button_render(&bBp);
    prim_fill_rect_rounded(MATH_BOX_B, 6, UI_COLOR_BG_0, PRIM_BLEND_OVER);
    { char bv[16]; double b = g_meas_cfg.b; fmt_fixed(bv, sizeof bv, b < 0 ? -b : b, 1);
      char bt[20]; snprintf(bt, sizeof bt, "%s%s", b < 0 ? "-" : "+", bv);
      prim_draw_text((prim_point_t){(int16_t)(MATH_BOX_B.x + MATH_BOX_B.w / 2), 208},
                     bt, &ui_font_mono_16, UI_COLOR_INK, PRIM_ALIGN_CENTER); }
    ui_button_t bN = {.rect = MATH_BTN_NULL,
                      .variant = g_meas_cfg.null_en ? UI_BUTTON_ACTIVE : UI_BUTTON_NORMAL,
                      .label = g_meas_cfg.null_en ? "NUL Y ZAP" : "NUL Y VYP"};
    ui_button_render(&bN);

    /* Karta B: Lo/Hi + pasmo text. */
    char tmp[28], line[40];
    fmt_hz(g_meas_cfg.lo, tmp, sizeof tmp); snprintf(line, sizeof line, "Lo  %s", tmp);
    prim_draw_text((prim_point_t){240, 308}, line, &ui_font_mono_16, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
    fmt_hz(g_meas_cfg.hi, tmp, sizeof tmp); snprintf(line, sizeof line, "Hi  %s", tmp);
    prim_draw_text((prim_point_t){240, 336}, line, &ui_font_mono_16, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
    fmt_hz(MATH_BAND_PRESETS[s_math_band_idx], tmp, sizeof tmp);
    snprintf(line, sizeof line, "Pásmo +/- %s", tmp);
    prim_draw_text((prim_point_t){560, 308}, line, &ui_font_mono_16, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);

    ui_button_t bL = {.rect = MATH_BTN_LIM,
                      .variant = g_meas_cfg.limit_en ? UI_BUTTON_RUN : UI_BUTTON_NORMAL,
                      .label = g_meas_cfg.limit_en ? "LIMITY ZAP" : "LIMITY VYP"};
    ui_button_render(&bL);
    ui_button_t bpm = {.rect = MATH_BTN_BANDM, .variant = UI_BUTTON_NORMAL, .label = "PÁSMO -"};
    ui_button_t bpp = {.rect = MATH_BTN_BANDP, .variant = UI_BUTTON_NORMAL, .label = "PÁSMO +"};
    ui_button_render(&bpm); ui_button_render(&bpp);
    ui_button_t bA = {.rect = MATH_BTN_ALRM,
                      .variant = g_meas_cfg.alarm_en ? UI_BUTTON_RUN : UI_BUTTON_NORMAL,
                      .label = g_meas_cfg.alarm_en ? "ALARM ZAP" : "ALARM VYP"};
    ui_button_render(&bA);
    /* ⚠️ Pas se prekresluje i TADY: zmena pasma/limitu posune stupnici, i kdyz se
     * Y nezmenilo (a `math_render_live` by ho pak nechal se starym meritkem). */
    math_limit_bar(meas_math_apply(&g_meas_cfg, screen_main_freq_hz()));
}

/* Zive: X, Y, verdikt badge, pocet FAIL (change-detect). */
static int math_render_live(int force)
{
    static char cX[28], cY[28], cV[24];
    double x = screen_main_freq_hz();
    double y = meas_math_apply(&g_meas_cfg, x);
    char bx[28], by[28];
    fmt_hz(x, bx, sizeof bx);
    fmt_hz(y, by, sizeof by);
    int drew = force;
    if (force || dchg(cX, sizeof cX, bx)) {
        dtext_a(MATH_VAL_XR, MATH_X_BASE, MATH_VAL_W, bx, UI_COLOR_INK, &ui_font_mono_18, DTEXT_RIGHT);
        drew = 1;
    }
    if (force || dchg(cY, sizeof cY, by)) {
        dtext_a(MATH_VAL_XR, MATH_Y_BASE, MATH_VAL_W, by, UI_COLOR_ACC, &ui_font_mono_18, DTEXT_RIGHT);
        math_limit_bar(y);          /* znacka se hybe s Y */
        drew = 1;
    }
    meas_verdict_t v = meas_limit_eval(&g_meas_cfg, y);
    char vb[24]; snprintf(vb, sizeof vb, "%d %u", (int)v, g_alarm_limit_fail);
    if (force || dchg(cV, sizeof cV, vb)) {
        math_draw_badge(v);
        char fc[20]; snprintf(fc, sizeof fc, "FAIL: %u", g_alarm_limit_fail);
        dtext_a(560, 336, 200, fc, UI_COLOR_INK_2, &ui_font_mono_16, DTEXT_LEFT);
        drew = 1;
    }
    return drew;
}

static void app_gpsdo_render_math(void)
{
    int first = window_first(31);
    if (first) {
        view_set(31);
        math_sync_idx();                 /* preset indexy z (nactene) g_meas_cfg */
        window_chrome("MATH / LIMITY", WIN_TITLE_Y);
        math_render_static();
        math_render_controls();
    }
    if (math_render_live(first)) present_now();
}

/* ── Podokno PAMET (s_view=5), otevre se z System Health ──────────────────
 * Vyuziti pameti: interni FLASH/RAM (staticky z linker symbolu), RTOS heap
 * (live), externi SDRAM 32 MB + W25Q 64 MB (JEDEC). Staticke hodnoty se kresli
 * jednou (first); live se refreshuje jen RTOS heap. JEDEC se cte 1x pri otevreni
 * (⚠️ QSPI zatim bez mutexu — kolize s UART qspi* je nepravdepodobna, viz TODO). */
static int draw_mem_values(int force)
{
    static char c[20];
    char buf[24];
    int drew = force;
    /* POUZITE heap (konzistentni s "pouzite/celkem" hlavickou i FLASH/RAM sloupci):
     * used = celkem - volne. U08 (revize UI 2026-11-26): celkem = configTOTAL_HEAP_SIZE (48 KB od v0.30.3);
     * do te doby natvrdo 32 KB, takze okno ukazovalo 11/32 KB misto ~27/48 KB. */
    const uint32_t total = (uint32_t)configTOTAL_HEAP_SIZE;
    uint32_t used  = (total > g_rtos_heap_free) ? (total - g_rtos_heap_free) : 0u;
    snprintf(buf, sizeof buf, "%lu/%lu KB", (unsigned long)(used / 1024u), (unsigned long)(total / 1024u));
    if (force || dchg(c, sizeof c, buf)) {
        dval(DG_LVAL, SENS_R0 + 2 * SENS_DY, 175, buf, 1); drew = 1;   /* RTOS heap pouzite */
    }
    return drew;
}

void app_gpsdo_render_mem(void)
{
    int first = window_first(5);
    if (first) {
        view_set(5);
        window_chrome("PAMĚŤ", WIN_TITLE_Y);
        ui_card_t card = {.rect = DG_CARD_FULL_A,
                          .header_label = "Využití paměti  (použité / celkem)"};
        ui_card_render_chrome(&card);

        prim_draw_text((prim_point_t){DG_LLBL, 104}, "INTERNÍ", &ui_font_mono_18,
                       UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){DG_RLBL, 104}, "EXTERNÍ", &ui_font_mono_18,
                       UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
        dlabel(DG_LLBL, SENS_R0 + 0 * SENS_DY, "FLASH (CM7)");
        dlabel(DG_LLBL, SENS_R0 + 1 * SENS_DY, "RAM D1");
        dlabel(DG_LLBL, SENS_R0 + 2 * SENS_DY, "RTOS heap");
        dlabel(DG_LLBL, SENS_R0 + 3 * SENS_DY, "FLASH (CM4)");
        dlabel(DG_LLBL, SENS_R0 + 4 * SENS_DY, "RAM (CM4)");
        dlabel(DG_RLBL, SENS_R0 + 0 * SENS_DY, "SDRAM (FMC)");
        dlabel(DG_RLBL, SENS_R0 + 1 * SENS_DY, "QSPI W25Q");
        dlabel(DG_RLBL, SENS_R0 + 2 * SENS_DY, "  JEDEC");
        /* F-0098: pripravenost peti blob storu, ktere v te W25Q ZIJI (nastaveni,
         * kalibrace, sestavy, letovy zapisovac, zaznamnik chyb). Patri to sem,
         * protoze je to stav TOHO cipu o dva radky vys — a byla to do teto opravy
         * TICHA vada: neuspesny init byl trvaly a nikde se neprojevil.
         * ⚠️ Rady 3 a 4 praveho sloupce byly volne, takze zadna zmena rozlozeni. */
        dlabel(DG_RLBL, SENS_R0 + 3 * SENS_DY, "  úložiště");

        char b[24];
        /* interni FLASH (CM7 bank 1024 KB): image = _sidata + velikost .data - 0x08000000 */
        uint32_t fl = ((uint32_t)&_sidata + ((uint32_t)&_edata - (uint32_t)&_sdata)) - 0x08000000u;
        snprintf(b, sizeof b, "%lu/1024 KB", (unsigned long)(fl / 1024u));
        dval(DG_LVAL, SENS_R0 + 0 * SENS_DY, 175, b, 1);
        /* interni RAM_D1 (512 KB): staticky .data + .bss */
        uint32_t rm = ((uint32_t)&_edata - (uint32_t)&_sdata) + ((uint32_t)&_ebss - (uint32_t)&_sbss);
        snprintf(b, sizeof b, "%lu/512 KB", (unsigned long)(rm / 1024u));
        dval(DG_LVAL, SENS_R0 + 1 * SENS_DY, 175, b, 1);
        /* F-0098: kolik z peti blob storu ve W25Q je pripravenych. Kratky tvar
         * (do boxu se cela veta nevejde) — detail je v UART `status` na radku
         * `ULOZISTE:`. ⚠️ Cislo bere z `syscfg_storage_ready_count()`, tedy z TEHOZ
         * zdroje jako ten radek, aby se ty dva udaje nemohly rozejit (F-0100). */
        { int nrdy = syscfg_storage_ready_count();
          snprintf(b, sizeof b, "%d/5 %s", nrdy, (nrdy == 5) ? "OK" : "CHYBÍ");
          dval(DG_RVAL, SENS_R0 + 3 * SENS_DY, 175, b, nrdy == 5); }

        /* CM4 (v16, IPC) — staticka velikost obrazu, ale zavisi na CM4 zijici
         * (magic zapsan). Bez CM4 (jeste nenabootovala / neni k dispozici)
         * ukaze "--", ne 0/1024 KB, aby to nevypadalo jako prazdny obraz. */
        uint32_t cm4_fl = 0, cm4_rm = 0;
        int cm4_ok = ipc_cm4_mem(&cm4_fl, &cm4_rm);
        if (cm4_ok) snprintf(b, sizeof b, "%lu/1024 KB", (unsigned long)(cm4_fl / 1024u));
        else        snprintf(b, sizeof b, "--/1024 KB");
        dval(DG_LVAL, SENS_R0 + 3 * SENS_DY, 175, b, cm4_ok);
        if (cm4_ok) snprintf(b, sizeof b, "%lu/128 KB", (unsigned long)(cm4_rm / 1024u));
        else        snprintf(b, sizeof b, "--/128 KB");
        dval(DG_LVAL, SENS_R0 + 4 * SENS_DY, 175, b, cm4_ok);
        /* externi (staticke velikosti) */
        dval(DG_RVAL, SENS_R0 + 0 * SENS_DY, 175, "32 MB", 1);   /* SDRAM FMC */
        dval(DG_RVAL, SENS_R0 + 1 * SENS_DY, 175, "64 MB", 1);   /* W25Q */
        uint32_t id = w25q_read_jedec();
        snprintf(b, sizeof b, "%06lX %s", (unsigned long)id, id == W25Q_JEDEC_ID ? "OK" : "--");
        dval(DG_RVAL, SENS_R0 + 2 * SENS_DY, 175, b, id == W25Q_JEDEC_ID);
    }
    if (draw_mem_values(first)) present_now();
}

/* Tlacitko lin/log Y v histogram okne (label odrazi aktualni stav osy). */
static void render_logy_btn(void)
{
    ui_button_t b = {.rect = LOGY_RECT, .variant = UI_BUTTON_NORMAL,
                     .label = screen_main_hist_logy() ? "Y: LOG" : "Y: LIN"};
    ui_button_render(&b);
}

/* Tlacitko odectu trendu v histogram okne: label nese STAV (jako Y: LIN/LOG). */
static void render_detrend_btn(void)
{
    ui_button_t b = {.rect = DETREND_RECT, .variant = UI_BUTTON_NORMAL,
                     .label = screen_main_hist_detrend() ? "BEZ TREND" : "SUROVY"};
    ui_button_render(&b);
}

/* ── Histogram okno (s_view=6): otevre se tapem na Allan kartu (hlavni obrazovka).
 * Leva cast = histogram distribuce y (mean/median/Gauss, lin/log Y), prava cast =
 * σy(τ) Allan tabulka. Ploty dela screen_main (ma data ring + ADEV pyramidu).
 * Change-key skip: prekresli se JEN pri zmene dat (stats_version, ~1x/s pri
 * RUN) nebo lin/log osy — pri STOPu tick nic nedela (zadny sort/Gauss/ADEV
 * naprazdno, zadny zbytecny flip). Vzorkovani bezi nezavisle na okne. */
void app_gpsdo_render_histogram(void)
{
    static uint32_t s_hist_key;
    int first = window_first(6);
    if (first) {
        view_set(6);
        window_chrome("HISTOGRAM", WIN_TITLE_Y);
        ui_card_t card = {.rect = DG_CARD_FULL_A,
                          .header_label = "Rozdělení y = (f-f0)/f0   |   Allan σy(τ)"};
        ui_card_render_chrome(&card);
        /* svisly delic mezi plotem a tabulkou */
        prim_draw_line((prim_point_t){572, 92}, (prim_point_t){572, 398}, 1, UI_COLOR_LINE);
        view_tabs_render(1);   /* zalozky ALLAN/HIST/SPEKTR (aktivni = HIST) */
    }
    uint32_t key = screen_main_stats_version()
                 ^ (screen_main_hist_logy() ? 0x80000000u : 0u)
                 ^ (screen_main_hist_detrend() ? 0x40000000u : 0u);
    if (first || key != s_hist_key) {
        s_hist_key = key;
        render_logy_btn();                       /* label sleduje lin/log stav */
        render_detrend_btn();                    /* a odecet trendu */
        screen_main_render_histogram(HIST_PLOT_RECT);
        screen_main_render_stats_table(HIST_TABLE_RECT);
        present_now();
    }
}

/* ── ALLAN fullscreen (s_view=23): velky log-log graf σy(τ) + tabulka. ───────
 * Otevira se tapem na Allan NAHLED na hlavni obrazovce (ktery od 2026-07-19
 * nema popisky os — tohle okno je ma). Tlacitko HISTOGRAM prepne na sesterske
 * okno rozdeleni (a tam zpet tlacitko ALLAN) — prepinani je BEZ nav_push,
 * takze BACK z obou vede tam, odkud byla dvojice otevrena. Sdili geometrii
 * plot/tabulka s histogramem (HIST_PLOT/TABLE_RECT). Zive pres change-key
 * stats_version (~1x/s pri RUN; vzorkovani bezi i mimo okno). */
/* Prepinac metriky (segmented) v okne ALLAN — vybrany = aktualni metrika. */
static void allan_metric_render(void)
{
    ui_segmented_t sc = {.rect = ALLAN_METRIC_RECT, .labels = ALLAN_METRIC_SEG,
                         .n = 5, .selected = (uint8_t)screen_main_allan_metric()};
    ui_segmented_render(&sc);
}

/* RESET ALLAN (2026-10-16): vynuluje Allan/histogram/trend (screen_main_stats_reset). Maze nasbirana data
 * (hodiny az dny) -> DVOJI STISK: prvni jen armuje (5 s), druhy provede. Lezi v pravem sloupci pod tabulkou
 * tau, protoze patka je plna (zalozky + 5 metrik + ZPET) a dotykovy cil nesmi pod 60 px. Tabulka tau konci
 * nejdele na y~326 (5 radku + 2 radky 'sum'), tlacitko zacina na 334. ⚠️ Tabulka cisti CELY svuj rect
 * (582,100,180,292), tedy i toto misto -> po kazdem jejim vykresleni se tlacitko kresli znovu. */
static const prim_rect_t ALLAN_RESET_RECT = {582, 334, 88, 62};   /* V3: pul sirky; druhou polovinu ma prepinac pohledu */
static const prim_rect_t ALLAN_WIN_RECT   = {674, 334, 88, 62};   /* V3: VSE (od resetu) <-> OKNO (~600 clenu kazde stage) */
#define ALLAN_RESET_ARM_S 5u
static uint8_t  s_allan_rst_armed;
static uint32_t s_allan_rst_t;

static uint8_t s_allan_x;          /* #460: 1 = okno ALLAN ukazuje krizovou kovarianci A×B */

void app_gpsdo_allan_xview(uint8_t on)
{
    s_allan_x = on ? 1u : 0u;          /* jeden bajt, cte UiTask */
    if (on) xcov_app_enable(1u);
}

static void allan_reset_btn_render(void)
{
    ui_button_t b = {.rect = ALLAN_RESET_RECT,
                     .variant = s_allan_rst_armed ? UI_BUTTON_STOP : UI_BUTTON_NORMAL,
                     .label = s_allan_rst_armed ? "OK?" : "RESET"};
    prim_fill_rect(ALLAN_RESET_RECT, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);   /* zmena labelu/barvy */
    ui_button_render(&b);
    /* VSE = od resetu, OKNO = ~600 clenu, RAW = bez filtru odlehlych, A×B = krizova kovariance kanalu (#460) */
    static const char *const WL[4] = {"VŠE", "OKNO", "RAW", "A×B"};
    const int wv = s_allan_x ? 3 : (screen_main_allan_win() % 3);
    ui_button_t w = {.rect = ALLAN_WIN_RECT, .variant = wv ? UI_BUTTON_ACTIVE : UI_BUTTON_NORMAL, .label = WL[wv]};
    prim_fill_rect(ALLAN_WIN_RECT, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    ui_button_render(&w);
}

static void app_gpsdo_render_allan(void)
{
    static uint32_t s_allan_key;
    static uint8_t  s_allan_rst_c = 0xFF, s_allan_win_c = 0xFF;
    int first = window_first(23);
    if (first) s_allan_rst_armed = 0u;
    if (first) {
        view_set(23);
        /* ⚠️ Titulek jen ASCII — mono_25 (font nadpisu) NEMA recke glyfy σ/τ
         * (chybejici glyf se preskoci -> "ALLAN y()"); metriku nese prepinac dole
         * + Y osa. Header karty (sans_18, plny charset) je NEUTRALNI (metrika se
         * prepina) -> "Stabilita ...". */
        window_chrome("ALLAN", WIN_TITLE_Y);
        ui_card_t card = {.rect = DG_CARD_FULL_A,
                          .header_label = "Stabilita, log-log (X = τ [s])"};
        ui_card_render_chrome(&card);
        /* svisly delic mezi grafem a tabulkou (stejny jako v histogramu) */
        prim_draw_line((prim_point_t){572, 92}, (prim_point_t){572, 398}, 1, UI_COLOR_LINE);
        view_tabs_render(0);     /* zalozky ALLAN/HIST/SPEKTR (aktivni = ALLAN) */
        allan_metric_render();   /* prepinac ADEV/TDEV/MTIE (footer stred) */
    }
    uint32_t key = screen_main_stats_version();
    int arm_to = s_allan_rst_armed && (g_uptime_s - s_allan_rst_t) >= ALLAN_RESET_ARM_S;
    if (arm_to) s_allan_rst_armed = 0u;                       /* vyprsel cas na potvrzeni */
    const uint8_t wvc = (uint8_t)(s_allan_x ? 3 : screen_main_allan_win());
    /* pohled A×B ma vlastni data (okna z FpgaTasku) -> obnova jednou za sekundu i bez noveho vzorku statistiky */
    if (s_allan_x) key = (key << 8) ^ g_uptime_s;
    if (first || key != s_allan_key || s_allan_rst_c != s_allan_rst_armed || s_allan_win_c != wvc) {
        s_allan_key = key;
        s_allan_rst_c = s_allan_rst_armed;
        s_allan_win_c = wvc;
        if (s_allan_x) {
            screen_main_render_xcov_big(HIST_PLOT_RECT);
            screen_main_render_xcov_table(HIST_TABLE_RECT);
        } else {
            screen_main_render_allan_big(HIST_PLOT_RECT);
            screen_main_render_stats_table(HIST_TABLE_RECT);
        }
        allan_reset_btn_render();                             /* tabulka zrovna vycistila i jeho misto */
        present_now();
    }
}

/* Krok relativniho casoveho okna trendu (mezi presety). */
static void trend_secs_step(int dir)
{
    int cur = screen_main_trend_secs(), idx = 0;
    for (int k = 0; k < TREND_PRESET_N; k++) if (TREND_PRESETS[k] <= cur) idx = k;
    idx += dir;
    if (idx < 0) idx = 0; else if (idx >= TREND_PRESET_N) idx = TREND_PRESET_N - 1;
    screen_main_trend_set_secs(TREND_PRESETS[idx]);
}

/* -/+ tlacitka + hodnota okna mezi nimi (dolni lista trend okna). */
static void render_trend_scale_btns(void)
{
    ui_button_t m = {.rect = TREND_MINUS, .variant = UI_BUTTON_NORMAL, .label = "-"};
    ui_button_t p = {.rect = TREND_PLUS,  .variant = UI_BUTTON_NORMAL, .label = "+"};
    ui_button_render(&m);
    ui_button_render(&p);
    prim_fill_rect_rounded((prim_rect_t){112, 419, 98, 57}, 6, UI_COLOR_BG_CARD, PRIM_BLEND_OVER);
    char v[16];
    screen_main_fmt_dur(v, sizeof v, (int32_t)screen_main_trend_secs());   /* "10 min" / "6 h" / "30 d" */
    prim_draw_text((prim_point_t){161, 455}, v, &ui_font_mono_22, UI_COLOR_INK, PRIM_ALIGN_CENTER);
    /* RESET TRENDU (dvoji stisk): footer ma pozadi okna, takze se pred prekreslenim vraci pozadi */
    prim_blit(TREND_RESET_RECT, screen_main_bg() + (int)TREND_RESET_RECT.y * UI_DIM_SCREEN_W + TREND_RESET_RECT.x,
              UI_DIM_SCREEN_W * (int16_t)sizeof(prim_pixel_t));
    ui_button_t rb = {.rect = TREND_RESET_RECT, .variant = s_trend_rst_armed ? UI_BUTTON_STOP : UI_BUTTON_NORMAL,
                      .label = s_trend_rst_armed ? "POTVRDIT" : "RESET TREND"};
    ui_button_render(&rb);
    ui_button_t tm = {.rect = TREND_TMACH_RECT, .variant = UI_BUTTON_NORMAL, .label = "STROJ >"};
    ui_button_render(&tm);
}

/* ── Trend fullscreen okno (s_view=9): tap na trend kartu na hlavni obrazovce.
 * Posledni s_trend_secs (30/60/120 s, tlacitka dole). Change-key skip. */
void app_gpsdo_render_trend(void)
{
    static uint32_t s_trend_key;
    int first = window_first(9);
    if (first) s_trend_rst_armed = 0u;
    if (!first && s_trend_rst_armed && (g_uptime_s - s_trend_rst_t) >= 5u) {   /* cas na potvrzeni vyprsel */
        s_trend_rst_armed = 0u;
        prim_set_target(&s_fb); prim_reset_clip();
        render_trend_scale_btns();
        present_now();
    }
    if (first) {
        view_set(9);
        window_chrome("TREND  y = (f-f0)/f0", WIN_TITLE_Y);
        render_trend_scale_btns();
        ui_card_t card = {.rect = DG_CARD_FULL_A,
                          .header_label = "Frakční odchylka v case"};
        ui_card_render_chrome(&card);
    }
    if (first || screen_main_stats_version() != s_trend_key) {
        s_trend_key = screen_main_stats_version();
        screen_main_render_trend_big((prim_rect_t){(int16_t)(DG_LX + 8), 96, (int16_t)(764 - 16), 300});
        present_now();
    }
}

/* ── Okno "O pristroji" (s_view=10): z Nastaveni. FW verze/build, autori, uptime,
 * selftest, (sériové cislo pozdeji z CALIB store). Staticke + uptime tick. */
void app_gpsdo_render_about(void)
{
    int first = window_first(10);
    if (first) {
        view_set(10);
        window_chrome("O PŘÍSTROJI", WIN_TITLE_Y);
        ui_card_t c1 = {.rect = {DG_LX, 62, 764, 200}, .header_label = "GPSDO / čítač kmitočtu"};
        ui_card_render_chrome(&c1);
        prim_draw_text((prim_point_t){DG_LLBL, 108}, "Firmware:", &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){(int16_t)(DG_LLBL + 160), 108}, FW_VERSION_FULL, &ui_font_mono_18, UI_COLOR_INK, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){DG_LLBL, 140}, "Build:", &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){(int16_t)(DG_LLBL + 160), 140}, __DATE__ " " __TIME__, &ui_font_mono_18, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){DG_LLBL, 172}, "Autoři:", &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){(int16_t)(DG_LLBL + 160), 172}, "OK2HAZ & OK2JNJ", &ui_font_mono_18, UI_COLOR_ACC, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){DG_LLBL, 204}, "MCU:", &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){(int16_t)(DG_LLBL + 160), 204}, "STM32H757 (CM7+CM4) @ 480 MHz", &ui_font_mono_18, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){DG_LLBL, 236}, "Serial:", &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){(int16_t)(DG_LLBL + 160), 236}, "(nepřiděleno)", &ui_font_mono_18, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);

        ui_card_t c2 = {.rect = {DG_LX, 274, 764, 130}, .header_label = "Stav"};
        ui_card_render_chrome(&c2);
        prim_draw_text((prim_point_t){DG_LLBL, 320}, "Uptime:", &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){DG_LLBL, 356}, "Selftest:", &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    }
    /* zive: uptime (1x/s staci) + selftest verdikt (kresli se ve stejnem bloku,
     * change-detektor drzi jen uptime `c_up` — verdikt se meni jen s ním). */
    static char c_up[20];
    char buf[24];
    uint32_t s = g_uptime_s;
    snprintf(buf, sizeof buf, "%lu:%02lu:%02lu", (unsigned long)(s / 3600u),
             (unsigned long)((s / 60u) % 60u), (unsigned long)(s % 60u));
    if (first || dchg(c_up, sizeof c_up, buf)) {
        dtext((int16_t)(DG_LLBL + 160), 320, 300, buf, UI_COLOR_INK, &ui_font_mono_18);
        snprintf(buf, sizeof buf, "%s", g_selftest_res == 1 ? "PASS" : (g_selftest_res == 2 ? "FAIL" : "---"));
        dtext((int16_t)(DG_LLBL + 160), 356, 200, buf,
              g_selftest_res == 1 ? UI_COLOR_OK : (g_selftest_res == 2 ? UI_COLOR_BAD : UI_COLOR_INK_4),
              &ui_font_mono_18);
        present_now();
    }
}

/* Zmena jasu o delta (krok), clamp [25..255] (nikdy uplna tma -> vzdy videt na ovladani).
 * Zapisuje g_brightness; HW aplikaci dela UiTask pod I2C4 mutexem. */
static void brightness_step(int delta)
{
    int v = (int)g_brightness + delta;
    if (v < 25) v = 25;
    if (v > 255) v = 255;
    g_brightness = (uint8_t)v;
    g_sys_cfg_dirty = 1;
}

/* Preset prodlevy auto-dim [s]; -/+ kroci mezi nimi. */
static const uint16_t DIM_PRESETS[] = {15, 30, 60, 120, 300, 600};
#define DIM_PRESET_N ((int)(sizeof(DIM_PRESETS) / sizeof(DIM_PRESETS[0])))

static void autodim_step(int dir)
{
    int i = 0;
    for (int k = 0; k < DIM_PRESET_N; k++) if (DIM_PRESETS[k] <= g_autodim_sec) i = k;
    i += dir;
    if (i < 0) i = 0; else if (i >= DIM_PRESET_N) i = DIM_PRESET_N - 1;
    g_autodim_sec = DIM_PRESETS[i];
    g_sys_cfg_dirty = 1;
}

/* ── Partial updaty ovladacu Nastaveni ──────────────────────────────────────
 * Tap na +/- apod. NEprekresluje cele okno (bg blit + 5 karet ~40-80 ms =
 * citelna latence), jen dotceny ovladac (~jednotky ms). Kazdy helper si vycisti
 * svou oblast (BG_CARD) POD hlavickou karty a prekresli button/hodnotu. */
static void settings_upd_mute(void)
{
    /* ⚠️ Od 2026-08-13 zije tenhle ovladac v okne ALARMY (s_view=18), ne v
     * Nastaveni — vypnuti zvuku patri k tomu, co umlcuje. U11: jen tlacitko v karte
     * (stav ukazuje radek "Zvuk:"); ikona reproduktoru pod kartou odstranena. */
    prim_fill_rect(MUTE_RECT, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    bool muted = g_sound_muted;
    ui_button_t mb = {.rect = MUTE_RECT, .variant = UI_BUTTON_NORMAL,
                      .label = muted ? "ZAPNOUT" : "VYPNOUT"};
    ui_button_render(&mb);
}

/* Track/procenta jsou centrovane na stred BR_MINUS/PLUS (y=188,h=64 -> stred
 * 220; drive h=56 -> stred216). Posunuto +4 px se zvetsenim tlacitek.
 * Parametrizovano hodnotou (ne primo g_brightness) — item 1 animaci ("eased
 * jas"): skutecny HW backlight (g_brightness) se aplikuje OKAMZITE (UiTask,
 * ws_panel_set_backlight), ale VIZUALNI bar na obrazovce plynule dojizdi
 * (s_settings_br, viz settings_tick_jas) — hardwarove stmivani nesmi mit lag,
 * jen kresleny ukazatel. */
static void settings_draw_jas_bar(int16_t br)
{
    prim_fill_rect((prim_rect_t){194, 122, 188, 48}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_rect_t track = {196, 128, 118, 32};
    prim_fill_rect(track, UI_COLOR_BG_0, PRIM_BLEND_REPLACE);
    int16_t fillw = (int16_t)((int32_t)track.w * br / 255);
    if (fillw > 0)
        prim_fill_rect((prim_rect_t){track.x, track.y, fillw, track.h}, UI_COLOR_ACC, PRIM_BLEND_OVER);
    prim_stroke_rect_rounded(track, 2, 1, UI_COLOR_LINE);
    char pb[8]; snprintf(pb, sizeof pb, "%d%%", (int)br * 100 / 255);
    prim_draw_text((prim_point_t){324, 152}, pb, &ui_font_mono_22, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
}

/* Plny (okamzity) render na aktualni g_brightness — pouzito jen pri OTEVRENI
 * okna (kdy ma bar rovnou ukazovat spravnou hodnotu, zadny nabeh). */
static void settings_upd_jas(void) { settings_draw_jas_bar((int16_t)g_brightness); }

/* Eased dojezd baru k g_brightness (~20 Hz z app_gpsdo_tick_anim, jen s_view=7).
 * anim_step respektuje g_anim_enabled (VYP -> okamzity skok, chovani jako pred
 * timhle bodem). Kreslí se JEN pri zmene (anim_step vraci 0 v klidu). */
static anim_t s_settings_br;
static void settings_tick_jas(void)
{
    anim_set(&s_settings_br, (float)g_brightness);
    if (anim_step(&s_settings_br, 0.21f, 0.6f)) {
        prim_set_target(&s_fb);
        prim_reset_clip();
        settings_draw_jas_bar((int16_t)(s_settings_br.cur + 0.5f));
        s_dirty = 1;   /* flip odlozen na flush */
    }
}

/* Hodnota prodlevy centrovana mezi DIM_MINUS/PLUS (x=279, stejne jako drive);
 * y posunuto s ADEN_RECT/DIM_* (300->308, h56->64, stred 328->340). */
static void settings_upd_dim(void)
{
    ui_button_t adb = {.rect = ADEN_RECT, .variant = UI_BUTTON_NORMAL,
                       .label = g_autodim_en ? "VYPNOUT" : "ZAPNOUT"};   /* label=AKCE (F-0141) */
    ui_button_render(&adb);
    prim_fill_rect((prim_rect_t){248, 238, 60, 60}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    char tb[12]; snprintf(tb, sizeof tb, "%u s", (unsigned)g_autodim_sec);
    /* U21 (revize UI 2026-11-26): mono_18 misto mono_22 -- "600 s" (65 px) v mezere 64 px mezi -/+ lezel pod tlacitky. */
    prim_draw_text((prim_point_t){278, 272}, tb, &ui_font_mono_18,
                   g_autodim_en ? UI_COLOR_INK_2 : UI_COLOR_INK_4, PRIM_ALIGN_CENTER);
}

/* Nazvy 5 schemat (index = UI_THEME_*). Bez prefixu "VZHLED:" — karta nad
 * tlacitkem uz ma header "Vzhled", a "KONTRAST" s prefixem (16 zn.) by pri
 * mono_22 (13 px/zn.) pretekl 200px tlacitko. Cyklicke (viz touch handler). */
static const char *const THEME_LABELS[UI_THEME_COUNT] = {
    "TMAVÉ", "SVĚTLÉ", "STŘEDNÍ", "OBRYS", "KONTRAST" };

static void settings_upd_theme(void)
{
    uint8_t ti = g_theme_idx < UI_THEME_COUNT ? g_theme_idx : 0;
    ui_button_t tb = {.rect = THEME_RECT, .variant = UI_BUTTON_NORMAL,
                      .label = THEME_LABELS[ti]};
    ui_button_render(&tb);
}
/* Prepinac rozlozeni hlavni obrazovky. Label nese STAV (jako Vzhled/Jazyk),
 * protoze rozlozeni neni akce, ale volba ze dvou rovnocennych variant. */
static void settings_upd_layout(void)
{
    ui_button_t lb = {.rect = LAYOUT_RECT, .variant = UI_BUTTON_NORMAL,
                      .label = screen_main_layout_is_classic() ? "KLASICKÉ" : "HYBRIDNÍ"};
    prim_fill_rect(LAYOUT_RECT, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);  /* meni se label */
    ui_button_render(&lb);
}
/* Hustota Allanova grafu. Label nese STAV (mantisy τ v dekade) jako Vzhled /
 * Rozlozeni; vedle pocet bodu. Sirky zmerene z tabulek fontu: nejdelsi label
 * "1-2-3-5-7" mono_22 = 117 px (tlacitko 150), radky sans_16 <= 186 px od x=192
 * (karta konci na 394). Pred kreslenim clear — meni se label i text. */
static const char *const ALLAN_DENS_LABELS[3] = { "1-2-5", "1-2-3-5-7", "1 AŽ 9" };
static const char *const ALLAN_DENS_TEXT[3]   = { "3 body na dekadu", "5 bodů na dekadu",
                                                  "9 bodů na dekadu" };
static void settings_upd_allan(void)
{
    int d = screen_main_allan_density();
    if (d < 0 || d > 2) d = 0;
    prim_fill_rect(ALLAN_DENS_RECT, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_fill_rect((prim_rect_t){190, 350, 200, 52}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    ui_button_t b = {.rect = ALLAN_DENS_RECT, .variant = UI_BUTTON_NORMAL,
                     .label = ALLAN_DENS_LABELS[d]};
    ui_button_render(&b);
    prim_draw_text((prim_point_t){192, 370}, ALLAN_DENS_TEXT[d],
                   &ui_font_sans_16, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
    prim_draw_text((prim_point_t){192, 394},
                   d ? "hustší křivka, stejná data" : "výchozí",
                   &ui_font_sans_16, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
}
static void settings_upd_lang(void)
{
    ui_button_t lb = {.rect = LANG_RECT, .variant = UI_BUTTON_NORMAL,
                      .label = g_lang_en ? "JAZYK: ENGLISH" : "JAZYK: ČESKY"};
    ui_button_render(&lb);
}

/* Krok rucniho posunu zony. V AUTO rezimu prvni stisk -/+ prepne na RUCNI a
 * naseje ho z prave platneho CET/CEST posunu (zadny skok na stare cislo). */
static void tz_step(int dir)
{
    if (g_tz_auto) {
        g_tz_auto = 0;
        g_tz_offset_h = (int8_t)(strncmp((const char *)g_tz_label, "CEST", 4) == 0 ? 2 : 1);
    }
    int tz = (int)g_tz_offset_h + dir;
    if (tz < -12) tz = -12;
    if (tz > 14)  tz = 14;
    g_tz_offset_h = (int8_t)tz;
    g_sys_cfg_dirty = 1;
}

/* ── Okno Nastaveni (s_view=7): CISTY ROZCESTNIK KONFIGURACE (z Menu nebo z
 * System Health). Mrizka 3x3 = 9 dlazdic, `Jazyk` je PREPINAC (label nese stav),
 * zbytek naviguje do tematickych podoken. Staticke (neni v ticku), prekresli se
 * cele pri tapu. Zapisuje g_* + dirty pro BKP persist (DR2 + DR6). */
void app_gpsdo_render_settings(void)
{
    window_prep();
    view_set(7);
    window_chrome("NASTAVENÍ", WIN_TITLE_Y_TIGHT);
    anim_reset(&s_settings_br, (float)g_brightness);   /* bez nabehu pri OTEVRENI okna */

    settings_upd_lang();
    static const struct { const prim_rect_t *r; const char *label; } SETNAV[] = {
        { &DISPNAV_RECT,    "DISPLEJ >"     },   /* jas/auto-dim/vzhled/rozlozeni uvnitr */
        { &ALRMNAV_RECT,    "ALARMY >"      },   /* mute + prahy */
        { &CASNAV_RECT,     "ČAS >"         },
        { &NET_RECT,        "SÍŤ >"         },
        { &KALIBNAV_RECT,   "KALIBRACE >"   },
        { &ANIMNAV_RECT,    "ANIMACE >"     },   /* footer: EFEKTY / PRIKLADY */
        { &SETUP_ENTER_RECT,"SESTAVY >"     },
        { &ABOUT_RECT,      "O PŘÍSTROJI >" },
        { &GENNAV_RECT,     "GENERÁTOR >"   },   /* CLK2/3, CLK4/5, CLK6/7 (Si5356) */
        { &GPSNAV_RECT,     "GPS >"         },   /* antenni koax -> zpozdeni 1PPS */
    };
    for (unsigned i = 0; i < sizeof SETNAV / sizeof SETNAV[0]; i++) {
        ui_button_t nb = {.rect = *SETNAV[i].r, .variant = UI_BUTTON_NORMAL,
                          .label = SETNAV[i].label};
        ui_button_render(&nb);
    }

    present_now();
}

/* ── Screensaver hodiny (s_view=8): pri auto-dim misto ztlumene obrazovky velke
 * RTC hodiny na CERNEM pozadi (temer zhasnute pixely + jas 20/255 = setri panel).
 * Pozice se posouva s minutou (anti burn-in styl). Exit obnovi predchozi okno. */
static uint8_t s_prev_view = 0;
static char    s_saver_hms[10] = "";        /* zmenovy klic (prekresli 1x/s) */
static prim_rect_t s_saver_rect = {0,0,0,0}; /* minule kreslena oblast (k smazani) */

static void saver_draw(void)
{
    prim_set_target(&s_fb);
    prim_reset_clip();
    char rt[24];   /* lokalni zona (Nastaveni) — screensaver jsou "nastenne" hodiny */
    strncpy(rt, (const char *)g_rtc_text_local, sizeof rt - 1); rt[sizeof rt - 1] = '\0';
    /* "YYYY-MM-DD HH:MM:SS" -> datum [0..9], cas [11..18] */
    if (strlen(rt) < 19) return;
    if (strncmp(s_saver_hms, rt + 11, 8) == 0) return;   /* stejna sekunda */
    memcpy(s_saver_hms, rt + 11, 8); s_saver_hms[8] = '\0';

    /* drift pozice: kazdou minutu jinde (male kruzeni ±24 px) */
    int mi = (rt[14] - '0') * 10 + (rt[15] - '0');
    int16_t ox = (int16_t)(((mi % 5) - 2) * 12);
    int16_t oy = (int16_t)((((mi / 5) % 5) - 2) * 10);
    int16_t cx = (int16_t)(400 + ox), by = (int16_t)(250 + oy);   /* stred / baseline */

    /* smaz minulou oblast, pak spocitej novou (cas + datum pod nim).
     * Font hodin = ui_font_mono_75 (stejny jako headline kmitoctu na main). */
    if (s_saver_rect.w) prim_fill_rect(s_saver_rect, PRIM_RGB(0,0,0), PRIM_BLEND_REPLACE);
    char hh[3] = {rt[11], rt[12], 0}, mm[3] = {rt[14], rt[15], 0}, ss[3] = {rt[17], rt[18], 0};
    int16_t dw = prim_text_width("00", &ui_font_mono_75);
    int16_t colw = 28;                                   /* mezera na dvojtecku */
    int16_t total = (int16_t)(3 * dw + 2 * colw);
    int16_t x = (int16_t)(cx - total / 2);
    s_saver_rect = (prim_rect_t){(int16_t)(x - 4), (int16_t)(by - 82),
                                 (int16_t)(total + 8), 146};
    prim_draw_text((prim_point_t){x, by}, hh, &ui_font_mono_75, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
    prim_draw_text((prim_point_t){(int16_t)(x + dw + colw), by}, mm,
                   &ui_font_mono_75, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
    prim_draw_text((prim_point_t){(int16_t)(x + 2 * (dw + colw)), by}, ss,
                   &ui_font_mono_75, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    /* dvojtecky rucne (mono_75 ma jen cislice) */
    for (int c = 0; c < 2; c++) {
        int16_t dx = (int16_t)(x + dw * (c + 1) + colw * c + colw / 2 - 5);
        prim_fill_rect((prim_rect_t){dx, (int16_t)(by - 50), 10, 10}, UI_COLOR_INK_3, PRIM_BLEND_OVER);
        prim_fill_rect((prim_rect_t){dx, (int16_t)(by - 24), 10, 10}, UI_COLOR_INK_3, PRIM_BLEND_OVER);
    }
    /* datum + casove pasmo ("2026-07-16 CEST", pasmo dle volby v okne Cas) —
     * mono_25 (vetsi nez drivejsi 18) at je citelne pres mistnost; porad se
     * vejde do mazaci oblasti s_saver_rect (siroka dle cislic, konci by+64). */
    char db[26];
    snprintf(db, sizeof db, "%.10s %s", rt, (const char *)g_tz_label);
    prim_draw_text((prim_point_t){cx, (int16_t)(by + 44)}, db,
                   &ui_font_mono_25, UI_COLOR_INK_4, PRIM_ALIGN_CENTER);
    present_now();
}

void app_gpsdo_enter_screensaver(void)
{
    app_gpsdo_init();
    if (s_view == 8) return;
    s_prev_view = s_view;
    view_set(8);
    prim_set_target(&s_fb);
    prim_reset_clip();
    prim_fill_rect((prim_rect_t){0, 0, UI_DIM_SCREEN_W, UI_DIM_SCREEN_H},
                   PRIM_RGB(0, 0, 0), PRIM_BLEND_REPLACE);
    s_saver_hms[0] = '\0';
    s_saver_rect = (prim_rect_t){0, 0, 0, 0};
    saver_draw();
    present_now();   /* i kdyby RTC text jeste nebyl platny (saver_draw return) */
}

void app_gpsdo_exit_screensaver(void)
{
    if (s_view != 8) return;
    /* ⚠️ Obnova okna, na kterem uzivatel usnul. ZAMERNE jen KONZERVATIVNI sada
     * "levnych" oken — zbytek probudi na hlavni obrazovku. Blbuvzdorna varianta
     * `render_view(s_prev_view)` (2026-08-29) zamrzla dotykovou vrstvu: probuzeni
     * v nekterych oknech (patrne ta s blokujicim datalog_read_back / cold-render
     * stavem) nechalo s_view=8 nebo zabralo UiTask smycku -> touch mrtvy.
     * `render_view` se dal pouziva pro nav_back (tam jsou cile vzdy bezpecne). */
    switch (s_prev_view) {
    case 1:  app_gpsdo_render_diag();      break;
    case 2:  app_gpsdo_render_gps();       break;
    case 3:  app_gpsdo_render_health();    break;
    case 5:  app_gpsdo_render_mem();       break;
    case 6:  app_gpsdo_render_histogram(); break;
    case 7:  app_gpsdo_render_settings();  break;
    case 9:  app_gpsdo_render_trend();     break;
    case 10: app_gpsdo_render_about();     break;
    case 12: app_gpsdo_render_menu();      break;
    default: app_gpsdo_render_main();      break;
    }
}

/* ── Boot splash: logo + FW/build + prubeh selftestu. Cerne pozadi, velky
 * nazev + akcentni linka; radek "Selftest" se prekresluje z g_selftest_res.
 * ── Fade-in (item 9): volajici (StartUiTask) drzi splash pres 10 volani
 * app_gpsdo_boot_splash_tick() po 100 ms (~1 s) PRED hlavni obrazovkou — na
 * rozdil od bezneho UiTask cyklu je tohle jednorazova sekvence PRED
 * schedulerovou smyckou, takze plny redraw kazdy tik (misto dirty-rect) je
 * v poradku (10x pri bootu, ne za behu). Obsah se kresli s barvou linearne
 * interpolovanou cerna->cil (fade_color) — kazdy tik NEJDRIV vycisti cele
 * pozadi na cernou (ne jen prekresli pres predchozi), jinak by se AA hrany
 * textu kumulovaly pres sebe (na rozdil od digit-highlight/button-flash
 * tricku tady barva mezi tiky NENI identicka, takze "presna stejna kresba
 * dvakrat" trik nefunguje — potrebuje skutecny clear). */
#define SPLASH_FADE_TICKS 5   /* = pocet tiku splash smycky (freertos_task_ui.c);
                               * 2026-08-15 zkraceno 8 -> 5 spolu se splash 10 -> 5 tiku */
static int s_splash_frame = 0;

static prim_color_t fade_color(prim_color_t c, float t)   /* t=0 cerna, t=1 cilova barva */
{
    if (t >= 1.0f) return c;
    if (t <= 0.0f) return PRIM_RGB(0, 0, 0);
    return PRIM_RGB((uint8_t)(PRIM_R(c) * t), (uint8_t)(PRIM_G(c) * t), (uint8_t)(PRIM_B(c) * t));
}

static void splash_draw_content(float t)
{
    prim_fill_rect((prim_rect_t){0, 0, UI_DIM_SCREEN_W, UI_DIM_SCREEN_H},
                   PRIM_RGB(0, 0, 0), PRIM_BLEND_REPLACE);
    prim_draw_text((prim_point_t){UI_DIM_SCREEN_W / 2, 180}, "GPSDO",
                   &ui_font_mono_75, fade_color(UI_COLOR_ACC, t), PRIM_ALIGN_CENTER);
    prim_draw_text((prim_point_t){UI_DIM_SCREEN_W / 2, 218}, "čítač kmitočtu",
                   &ui_font_sans_18, fade_color(UI_COLOR_INK_2, t), PRIM_ALIGN_CENTER);
    prim_draw_line((prim_point_t){260, 240}, (prim_point_t){540, 240}, 2, fade_color(UI_COLOR_LINE_HI, t));
    prim_draw_text((prim_point_t){UI_DIM_SCREEN_W / 2, 268}, FW_VERSION_FULL "   " __DATE__,
                   &ui_font_mono_18, fade_color(UI_COLOR_INK_3, t), PRIM_ALIGN_CENTER);
    prim_draw_text((prim_point_t){UI_DIM_SCREEN_W / 2, 452}, "OK2HAZ & OK2JNJ",
                   &ui_font_mono_18, fade_color(UI_COLOR_INK_4, t), PRIM_ALIGN_CENTER);
}

static void splash_status(void)   /* prekresli JEN status radek (selftest) */
{
    prim_set_target(&s_fb);
    prim_reset_clip();
    prim_fill_rect((prim_rect_t){0, 300, UI_DIM_SCREEN_W, 40}, PRIM_RGB(0, 0, 0), PRIM_BLEND_REPLACE);
    const char *st; prim_color_t sc;
    if      (g_selftest_res == 1) { st = "Selftest: PASS";  sc = UI_COLOR_OK; }
    else if (g_selftest_res == 2) { st = "Selftest: FAIL";  sc = UI_COLOR_BAD; }
    else                          { st = "Selftest ...";    sc = UI_COLOR_INK_3; }
    prim_draw_text((prim_point_t){UI_DIM_SCREEN_W / 2, 326}, st,
                   &ui_font_mono_18, sc, PRIM_ALIGN_CENTER);
    present_now();
}

void app_gpsdo_boot_splash(void)
{
    window_prep();
    view_set(11);
    s_splash_frame = 0;
    if (!g_anim_enabled) {   /* VYP -> rovnou cilove barvy, zadny fade */
        splash_draw_content(1.0f);
        s_splash_frame = SPLASH_FADE_TICKS;
    } else {
        splash_draw_content(0.0f);   /* t=0: cerna na cerne = neviditelne (prvni snimek fade-in) */
    }
    splash_status();
}

void app_gpsdo_boot_splash_tick(void)
{
    if (s_view != 11) return;
    if (s_splash_frame < SPLASH_FADE_TICKS) {
        s_splash_frame++;
        prim_set_target(&s_fb);
        prim_reset_clip();
        splash_draw_content((float)s_splash_frame / (float)SPLASH_FADE_TICKS);
    }
    splash_status();   /* zivy selftest radek — beze zmeny, bezi kazdy tik i po dojetem fade */
}

/* ── Menu (rozcestnik, s_view=12): z hlavni obrazovky tlacitkem MENU. Mrizka 3×4.
 * MENU = MERENI + MONITORING + NASTROJE (vc. diagnostickych: Benchmark / SD karta /
 * Reference Si5356). Cista KONFIGURACE je v podokne Nastaveni. Kontextova okna
 * GPS/Histogram/Trend jsou dostupna primo z hl. obrazovky pres pilulku/tap.
 * Staticke (neni v ticku). ── Reorganizace 3. iterace 2026-08-29. */
extern volatile uint8_t g_reboot_req;
/* fwd decl pro dlazdice MENU_ITEMS (ukazatel na render fn) — a spol. */
static void app_gpsdo_render_reference(void);       /* Reference Si5356 (s_view=14) */
static void app_gpsdo_render_gpsq(void);            /* Kvalita GPS (s_view=38) */
/* kalib + alarms uz maji fwd deklaraci u `goto_view` vyse (spawnuji podokna). */
static void app_gpsdo_render_holdover(void);
static void app_gpsdo_render_datalog(void);
static void app_gpsdo_render_counter(void);
static void app_gpsdo_render_analyza(void);   /* ANALYZA (s_view=41) — treti sourozenec rotace */
static void app_gpsdo_render_selftest(void);
static void app_gpsdo_render_cas(void);
static void app_gpsdo_render_anim(void);
static void app_gpsdo_render_math(void);   /* Math/limity (s_view=31, #43/#44) */
static void app_gpsdo_render_meas(void);   /* Mereni: prezentace (s_view=34, #67) */
static void app_gpsdo_render_confirm_restart(void);
static void app_gpsdo_render_waterfall(void);   /* Spektrogram Δf (s_view=26) */
static void waterfall_tick(void);
static void app_gpsdo_render_ribbon(void);       /* Status ribbon demo (s_view=28) — z footeru EFEKTY */
static void app_gpsdo_render_meas_menu(void);
void app_gpsdo_render_func(void);          /* FUNKCE MERENI (s_view=49) */
void app_gpsdo_render_help(void);          /* NAPOVEDA (s_view=50) */    /* MERENI rozcestnik (s_view=44) */
static void app_gpsdo_render_tools(void);        /* NASTROJE pod Diagnostikou (s_view=48) */
static void app_gpsdo_render_generator(void);    /* GENERATOR - vystupy Si5356 (s_view=52) */
static void app_gpsdo_render_gpscfg(void);       /* NASTAVENI GPS - antenni koax (s_view=53) */
static void app_gpsdo_render_errlog(void);       /* CHYBY — trvaly log ve W25Q (s_view=51) */
static void kv_row_live(int16_t y, const char *k, const char *v, prim_color_t vc, int first); /* def niz */
static void kv_margin_bar(int16_t base_y, int pct, prim_color_t c, const char *label); /* def niz */
static void fmt_sci_ppb(double rel, char *b, size_t n);                                /* def niz (okno ANALYZA) */
static void app_gpsdo_render_ti(void);           /* GPSDO TIE + stav smycky (s_view=45) */
static void app_gpsdo_render_dualch(void);       /* Dvojkanal A + B + RF bargraf (s_view=46) */
static void app_gpsdo_render_devmult(void);      /* Odchylka x N — ADRET 4110 styl (s_view=47) */
static void app_gpsdo_render_events(void);       /* UDALOSTI: interval A-B, sirka pulzu, kalibrace zpozdeni (s_view=55) */
static void app_gpsdo_render_contin(void);       /* SPOJITE MERENI: totalizace a prijem bez mrtve doby (s_view=56) */
static void app_gpsdo_render_lab(void);          /* LABORATOR (s_view=65) */
static bool vliv_touch(int16_t x, int16_t y);    /* VYSETROVATEL VLIVU (s_view=64) */
static void app_gpsdo_render_denik(void);        /* DENIK KALIBRACI + zaloha na SD (s_view=66) */
static void app_gpsdo_render_autocal(void);      /* AUTOKALIBRACE: samokontrola + kalibrace TDC + zpozdeni/nula (s_view=57) */
static void app_gpsdo_render_adret(void);        /* ADRET: faze normalu (s_view=54) */
static void app_gpsdo_render_commdiag(void);     /* Blokove schema (s_view=21) — dlazdice v NASTROJE */
/* ── Rozcestniky 3. iterace 2026-08-29 (viz CLAUDE.md) ─────────────────────────
 * MENU (top) = 4 velke dlazdice: Nastaveni / System Health / Diagnostika / Mereni.
 *   - MERENI (s_view=44) = 3×4 podrozcestnik meracich funkci.
 *   - Diagnostika ma ve footeru "NASTROJE >" (s_view=48) = Blok.schema / Pamet /
 *     Selftest / Benchmark / SD karta / Reference.
 * Kontextova okna (GPS/Trend/Spektrogram) dal jen z hl. obrazovky pres pilulku/tap. */
/* ════════════════════════════════════════════════════════════════════════
 * SEZNAM SE ZAMERENIM (fokus) — Faze A prechodu na encoder (UI_ENCODER_NAVRH.md)
 *
 * Rozcestniky uz nejsou mrizka tlacitek, ale SEZNAM zalomeny do sloupcu.
 * 🔴 **PORADI V POLI = PORADI ENCODERU = VIZUALNI PORADI.** Polozky se sazi
 * PO SLOUPCICH (dolu prvnim sloupcem, pak dolu druhym) — je to seznam zalomeny
 * do sloupcu, ne mrizka ctena po radcich. Diky tomu ma encoder jednorozmerne
 * poradi a nemusi resit pohyb do stran.
 *
 * ⚠️ Vyska radku je parametr layoutu, ne konstanta: MENU ma 4 polozky a vysoke
 * radky (vyplni telo), MERENI 12 a nizke. Projektove minimum dotykoveho cile
 * je 60 px (7 mm) — zadny layout nesmi jit pod nej.
 *
 * ⚠️ FOKUS SE NEKRESLI, dokud uzivatel nesahl na encoder (`encoder_seen()`).
 * Pri cistem ovladani dotykem by ramecek fokusu jen matl. */
/* ── REGISTR TLACITEK aktualniho okna (fokus mimo seznamy) ─────────────────
 * Seznam se plni SAM pri kresleni okna: `ui_button_render` vola pozorovatele
 * (viz ui/button.h), takze zadne z ~45 oken nemusi svoje tlacitka vyjmenovavat
 * a nemuze se rozejit s tim, co je opravdu na obrazovce.
 *
 * ⚠️ Aktivace zamereneho tlacitka jde pres `app_gpsdo_handle_touch()` na STRED
 * jeho obdelniku — obe ovladaci cesty tim padem sdileji tutez logiku a nemuzou
 * se rozejit v chovani. */
#define BTNREG_MAX 24
static prim_rect_t s_btnreg[BTNREG_MAX];
static uint8_t     s_btnreg_n;

static void btnreg_reset(void) { s_btnreg_n = 0; }

static uint8_t s_btnreg_peak;      /* nejvyssi dosazeny pocet (diagnostika `status`) */
static uint8_t s_btnreg_ovf;       /* 1 = nekdy se registr preplnil -> konec okna nelze zamerit */

/* Kolikrat obsluha encoderu SKUTECNE kreslila. ⚠️ Merici bod: kdyz displej
 * problikava a tohle cislo neroste, encoder v tom nema prsty. */
static uint32_t s_enc_draws;
uint32_t app_gpsdo_encoder_draws(void) { return s_enc_draws; }

void app_gpsdo_btnreg_stats(uint8_t *peak, uint8_t *overflow, uint8_t *cap)
{
    if (peak)     *peak     = s_btnreg_peak;
    if (overflow) *overflow = s_btnreg_ovf;
    if (cap)      *cap      = BTNREG_MAX;
}

/* Hloubka navigacniho zasobniku pro `status` — stejny vzor jako registr tlacitek
 * vyse. Bez nej bylo preteceni tiche a projevilo by se jen jako „ZPET vede jinam". */
void app_gpsdo_nav_stats(uint8_t *peak, uint8_t *overflow, uint8_t *cap)
{
    if (peak)     *peak     = s_nav_peak;
    if (overflow) *overflow = s_nav_ovf;
    if (cap)      *cap      = (uint8_t)NAV_DEPTH;
}

static void btnreg_observer(const prim_rect_t *r)
{
    /* ⚠️ Preteceni znamena, ze tlacitka na konci okna NEJDOU zamerit — a bez
     * tohohle priznaku by to bylo tiche. `status` to hlasi. */
    if (s_btnreg_n >= BTNREG_MAX) { s_btnreg_ovf = 1; return; }
    for (int i = 0; i < s_btnreg_n; i++)          /* dedup: partial redraw kresli znovu */
        if (s_btnreg[i].x == r->x && s_btnreg[i].y == r->y) return;
    s_btnreg[s_btnreg_n++] = *r;
    if (s_btnreg_n > s_btnreg_peak) s_btnreg_peak = s_btnreg_n;
}

/* ── PAMET FOKUSU PER OKNO (zadani UI §7 „menu si pamatuje posledni volbu") ── */
#define S_VIEW_MAX 67   /* 0..57; 59 = SITOVE SLUZBY; 60 = SIT DIAGNOSTIKA; 49 = FUNKCE, 50 = NAPOVEDA, 51 = CHYBY, 52 = GENERATOR, 53 = NASTAVENI GPS, 54 = ADRET FAZE, 55 = UDALOSTI, 56 = SPOJITE, 57 = AUTOKALIBRACE, 58 = PRUVODCE KALIBRACE, 61 = ZPOZDENI RAZITEK, 62 = STROJ CASU, 63 = VIKLOTEST, 64 = VYSETROVATEL, 65 = LABORATOR */
static int8_t s_focus_of[S_VIEW_MAX];
static int8_t s_focus;                        /* fokus AKTUALNIHO okna */
/* Okno, ve kterem uz je znacka fokusu vykreslena (0xFF = zadne). Prvni otoceni
 * knoflikem ji ma ZOBRAZIT, i kdyz se index nezmeni — a po kazde zmene okna se
 * musi nakreslit znovu. ⚠️ Nuluje ho `view_set()`, tedy i pri navigaci PRSTEM;
 * dokud to bylo schovane jako `static` uvnitr obsluhy encoderu, prezilo prechod
 * okna a pamet fokusu se pak preskocila (audit F-0051). */
static uint8_t s_focus_shown = 0xFF;

static void focus_load(uint8_t view)
{
    s_focus = (view < S_VIEW_MAX) ? s_focus_of[view] : 0;
    if (s_focus < 0) s_focus = 0;
}
static void focus_store(uint8_t view)
{
    if (view < S_VIEW_MAX) s_focus_of[view] = s_focus;
}

/* ── JEDINE MISTO, KDE SE MENI `s_view` ──────────────────────────────────────
 * Drive se `s_view = N;` psalo na 53 mistech a dve navazne ucetnictvi se resila
 * jinde: diagnostika okna ve `window_first()` a pamet fokusu az v obsluze
 * encoderu. Obojí se proto rozeslo s realitou:
 *   - F-0047: 17 oken `window_first` nevola -> `g_ui_view` je nikdy neohlasi
 *     a `status` misto nich ukazuje PREDCHOZI okno (tedy aktivne lze);
 *   - F-0051: `focus_load()` mel jedine volani, schovane za `s_shown_view !=
 *     s_view` v obsluze encoderu -> pri navratu do okna bez otoceni knoflikem
 *     se ulozeny fokus nenacetl (zadani UI §7 neplatilo).
 * Ted plati jedno pravidlo: KDO MENI OKNO, MENI HO TUDY — a diagnostika i fokus
 * se vezou s tim. Nove okno tedy nema co zapomenout.
 * ⚠️ Sentinel `s_view = 0xFF` (vynuceni plneho renderu po zmene tematu/presetu)
 * sem ZAMERNE NEPATRI: to neni prechod na jine okno, ale zneplatneni, po kterem
 * stejne hned prijde skutecny `view_set()` z render funkce. */
static void view_set(uint8_t v)
{
    if ((int)v == s_view) return;    /* zivy redraw tehoz okna neni prechod */
    focus_store((uint8_t)s_view);    /* zapamatuj, kde fokus v opoustenem okne byl */
    s_view = (int)v;
    g_ui_view = v;
    g_ui_view_changes++;
    focus_load(v);                   /* obnov fokus ciloveho okna (zadani UI §7) */
    s_focus_shown = 0xFF;            /* v novem okne se znacka musi nakreslit znovu */
}

typedef struct { const char *label; void (*fn)(void); } menu_item_t;

typedef struct {
    const menu_item_t *items;
    uint8_t n, rows;                 /* pocet polozek a radku na sloupec */
    int16_t x0, y0, col_w, row_h, col_gap, row_gap;
} menu_list_t;

static prim_rect_t list_rect(const menu_list_t *L, int i)
{
    int col = i / L->rows, row = i % L->rows;
    return (prim_rect_t){ (int16_t)(L->x0 + col * (L->col_w + L->col_gap)),
                          (int16_t)(L->y0 + row * (L->row_h + L->row_gap)),
                          L->col_w, L->row_h };
}

/* Jeden radek seznamu. Vizualne stejny jazyk jako normalni tlacitka v cele
 * appce (`UI_BUTTON_NORMAL`: plna vypln + tenky ramecek + centrovany popisek)
 * — drive mela dlazdice vlastni „seznamovy" styl (karta-barva, text vlevo,
 * sipka vpravo), ktery vypadal jako jiny druh ovladaciho prvku (nahlaseno
 * uzivatelem 2026-09-23). ">" v popisku odpovida existujicimu vzoru
 * navigacnich tlacitek jinde v appce (napr. "PRISTUP >").
 * ⚠️ NEjde pres `ui_button_render()` primo — ta by dlazdici sama
 * zaregistrovala do `s_btnreg` (pozorovatel `ui_button_set_observer`), cimz
 * by se zdvojila s vlastnim enkoderovym fokusem tohohle seznamu (`s_focus`),
 * ktery uz polozky seznamu do spolecneho prostoru fokusu pocita zvlast (viz
 * komentar u `cur_list()`). Barvy jsou proto opsane rucne, stejne jako
 * `style_of(UI_BUTTON_NORMAL)` v `libui/src/button.c`.
 * `focused` (kurzor enkoderu) je ZAMERNE odlisny koncept od stavu tlacitka
 * (`UI_BUTTON_ACTIVE`) i od `tap_flash` (docasny obrys pri stisku) — je
 * trvaly a kresli se jako accent ramecek PRES uz hotovou dlazdici, stejnym
 * principem jako `tap_flash`. */
static void list_item_draw(const menu_list_t *L, int i, int focused)
{
    prim_rect_t r = list_rect(L, i);
    /* ⚠️ Clear (REPLACE) PRED vsim ostatnim — pravidlo partial redrawu; bez nej
     * by dirty-rect copy-forward pres 3 buffery problikaval. */
    prim_fill_rect_rounded(r, UI_DIM_BUTTON_RADIUS, UI_COLOR_BTN_NORM_TOP, PRIM_BLEND_REPLACE);
    prim_stroke_rect_rounded(r, UI_DIM_BUTTON_RADIUS, 1, UI_COLOR_BTN_NORM_BORDER);
    char lbl[28];
    snprintf(lbl, sizeof lbl, "%s >", L->items[i].label);
    prim_draw_text((prim_point_t){(int16_t)(r.x + r.w / 2), (int16_t)(r.y + r.h / 2 + 8)},
                   lbl, &ui_font_mono_22, UI_COLOR_INK_2, PRIM_ALIGN_CENTER);
    if (focused) prim_stroke_rect_rounded(r, UI_DIM_BUTTON_RADIUS, 3, UI_COLOR_ACC);
}

static void list_draw(const menu_list_t *L)
{
    int show = encoder_seen();
    for (int i = 0; i < L->n; i++) list_item_draw(L, i, show && i == s_focus);
}

/* Zasah dotykem: vrati index polozky pod bodem, jinak -1. */
static int list_hit(const menu_list_t *L, int16_t x, int16_t y)
{
    for (int i = 0; i < L->n; i++) {
        prim_rect_t r = list_rect(L, i);
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) return i;
    }
    return -1;
}

#define MENU_N 4
static const menu_item_t MENU_ITEMS[MENU_N] = {
    { "NASTAVENÍ",     app_gpsdo_render_settings  },
    { "DIAGNOSTIKA",   app_gpsdo_render_diag      },
    { "SYSTEM HEALTH", app_gpsdo_render_health    },
    { "MĚŘENÍ",        app_gpsdo_render_meas_menu },
};
/* 2 sloupce x 2 radky, vysoke radky (160 px = 18,7 mm) — telo 56..416 se vyplni.
 * Poradi PO SLOUPCICH: Nastaveni, Diagnostika | System Health, Mereni. */
static const menu_list_t MENU_LIST = {
    MENU_ITEMS, MENU_N, 2, /*x0*/44, /*y0*/68, /*col_w*/346, /*row_h*/160,
    /*col_gap*/20, /*row_gap*/12
};
/* Podrozcestnik MERENI (s_view=44) — 3×4 mrizka, stejna geometrie jako drivejsi
 * top Menu (w=248, x=14/276/538, h=76, y=68/154/240/326). */
#define MEAS_N 15
/* MERENI (s_view=44). 3 sloupce x 5 radku (v0.45.23: 62 px, bylo 4 x 76 px), poradi PO SLOUPCICH:
 *   sl.1 = zakladni odecty a jednorazove deje, sl.2 = spojite mereni, analyza a zaznam, sl.3 = specialni funkce
 *   (v0.45.26: posledni = AUTOKALIBRACE, mrizka 3 x 5 je tim plna). */
static const menu_item_t MEAS_ITEMS[MEAS_N] = {
    /* „Funkce" nahradila „Citac": vyber funkce podle zadani §4 IMPLIKUJE
     * navrat na hlavni obrazovku, takze zvlastni polozka „Citac" byla nadbytecna. */
    { "FUNKCE",       app_gpsdo_render_func     },   /* s_view=49 */
    { "ČÍTAČ DETAIL", app_gpsdo_render_counter  },   /* s_view=19 (FPGA reciproke) */
    { "PREZENTACE",   app_gpsdo_render_meas     },   /* s_view=34 (#67) */
    { "DVOJKANÁL",    app_gpsdo_render_dualch   },   /* s_view=46 */
    { "UDÁLOSTI",     app_gpsdo_render_events   },   /* s_view=55 (interval A-B, sirka pulzu, kalibrace zpozdeni) */

    { "SPOJITÉ",      app_gpsdo_render_contin   },   /* s_view=56 (totalizace, prijem bez mrtve doby) */
    { "ANALÝZA",      app_gpsdo_render_analyza  },   /* s_view=41 */
    { "HISTOGRAM",    app_gpsdo_render_histogram},   /* s_view=6 */
    { "DATALOG",      app_gpsdo_render_datalog  },   /* s_view=17 */
    { "KVALITA GPS",  app_gpsdo_render_gpsq     },   /* s_view=38 */

    { "MATH/LIMITY",  app_gpsdo_render_math     },   /* s_view=31 */
    { "HOLDOVER",     app_gpsdo_render_holdover },   /* s_view=16 */
    { "GPSDO TIE",    app_gpsdo_render_ti       },   /* s_view=45 (TIE + stav smycky) */
    { "ODCHYLKA XN",  app_gpsdo_render_devmult  },   /* s_view=47 */
    { "AUTOKALIBRACE", app_gpsdo_render_autocal },   /* s_view=57 (samokontrola, kalibrace TDC, zpozdeni B-A / nula A-B) */
};
static const menu_list_t MEAS_LIST = {
    /* 5 radku po 62 px (> 60 px dotykove minimum) + 4 mezery po 8 px = 342 px: 68..410, footer zacina na 417 */
    MEAS_ITEMS, MEAS_N, 5, /*x0*/14, /*y0*/68, /*col_w*/248, /*row_h*/62,
    /*col_gap*/14, /*row_gap*/8
};
/* Podstranka NASTROJE (s_view=48) — z footeru Diagnostiky. 3×2 mrizka. */
#define TOOLS_N 9
/* NASTROJE (s_view=48) — z footeru Diagnostiky. 3 sloupce x 3 radky, po sloupcich.
 * U26 (revize UI 2026-11-26): ukazkova okna Priklady animaci (25) a Status ribbon (28) sem presunuta z footeru
 * oken Animace (24) a Efekty (27) -- nejsou to nastaveni, ale servisni ukazky. Okno 24 zustava v Nastaveni,
 * protoze nese globalni prepinac animaci. */
static const menu_item_t TOOLS_ITEMS[TOOLS_N] = {
    { "BLOK. SCHÉMÁ", app_gpsdo_render_commdiag },   /* s_view=21 */
    { "PAMĚŤ",        app_gpsdo_render_mem      },   /* s_view=5  */
    { "SELFTEST",     app_gpsdo_render_selftest },   /* s_view=20 */
    { "BENCHMARK",    app_gpsdo_render_membench },   /* s_view=43 */
    { "SD KARTA",     app_gpsdo_render_sd       },   /* s_view=37 */
    { "REFERENCE",    app_gpsdo_render_reference},   /* s_view=14 */
    { "CHYBY",        app_gpsdo_render_errlog   },   /* s_view=51 */
    { "UKÁZKY ANIM.", app_gpsdo_render_animdemo },   /* s_view=25 */
    { "STATUS RIBBON", app_gpsdo_render_ribbon  },   /* s_view=28 */
};
static const menu_list_t TOOLS_LIST = {
    /* ⚠️ 9 polozek (od U26; drive 7) = 3x3. Vyska radku 96 -> 80, aby
     * spodni radek koncil na y=364 a nezasahoval do footeru (y=417).
     * 80 px = 9,4 mm, tedy porad nad minimem dotykoveho cile (60 px). */
    TOOLS_ITEMS, TOOLS_N, 3, /*x0*/14, /*y0*/92, /*col_w*/248, /*row_h*/80,
    /*col_gap*/14, /*row_gap*/16
};
/* LABORATOR (s_view=65): nove vysetrovaci nastroje nad kruhem segmentu a mereni. Vstup z patky MERENI. */
static void app_gpsdo_render_stroj(void);        /* STROJ CASU (s_view=62) */
static void app_gpsdo_render_viklo(void);        /* VIKLOTEST (s_view=63) */
static void app_gpsdo_render_vliv(void);         /* VYSETROVATEL VLIVU (s_view=64) */
static const menu_item_t LAB_ITEMS[] = {
    { "STROJ ČASU",        app_gpsdo_render_stroj },
    { "VIKLOTEST",         app_gpsdo_render_viklo },
    { "VYŠETŘOVATEL VLIVŮ", app_gpsdo_render_vliv },
};
#define LAB_N ((int)(sizeof(LAB_ITEMS) / sizeof(LAB_ITEMS[0])))
static const menu_list_t LAB_LIST = {
    LAB_ITEMS, LAB_N, 4, /*x0*/14, /*y0*/68, /*col_w*/376, /*row_h*/72, /*col_gap*/20, /*row_gap*/10
};
static const prim_rect_t MEAS_LAB_RECT = {18, 417, 260, 61};   /* v patce MERENI */

/* Seznam, ktery je prave na obrazovce (NULL = okno bez seznamu).
 * ⚠️ JEDINY zdroj tohoto mapovani. Dokud zilo jako lokalni vyraz v obsluze
 * encoderu, nemelo k nemu `btnreg_sync_focus()` pristup a pocitalo fokus BEZ
 * posunu o `ln` — tedy v jinem indexovem prostoru nez `enc_paint()` (audit
 * F-0046). Kdo si to mapovani okopiruje, ten nalez si zopakuje (L-0018). */
static const menu_list_t *cur_list(void)
{
    return (s_view == 12) ? &MENU_LIST
         : (s_view == 44) ? &MEAS_LIST
         : (s_view == 48) ? &TOOLS_LIST
         : (s_view == 65) ? &LAB_LIST : NULL;
}

/* Restart ve footeru (stejna urovan jako BACK_RECT {650,417}, vlevo od nej). */
static const prim_rect_t MENU_RESTART_RECT = {460, 417, 170, 61};
/* `? NAPOVEDA` v patce MENU — resi rozpor §5 vs §13 (dlouhy stisk zustava
 * jednoznacne „zpet") a drzi napovedu dostupnou i samotnym dotykem. */
static const prim_rect_t MENU_HELP_RECT    = {268, 417, 180, 61};

/* Obsah Menu BEZ s_view/present — sdili ho render_menu a modalni dialog
 * potvrzeni restartu (ten si menu prekresli jako podklad pod ztmavenim). */
static void menu_draw_body(void)
{
    window_chrome("MENU", WIN_TITLE_Y);
    list_draw(&MENU_LIST);
    /* Restart ve footeru vpravo (vedle ZPET) — systemova akce mimo mrizku. */
    ui_button_t rst = {.rect = MENU_RESTART_RECT, .variant = UI_BUTTON_ACTIVE, .label = "RESTART"};
    ui_button_render(&rst);
    ui_button_t hlp = {.rect = MENU_HELP_RECT, .variant = UI_BUTTON_NORMAL, .label = "? NÁPOVĚDA"};
    ui_button_render(&hlp);
}

void app_gpsdo_render_menu(void)
{
    window_prep();
    view_set(12);
    menu_draw_body();
    present_now();
}

void app_gpsdo_render_meas_menu(void)   /* s_view=44 — podrozcestnik meracich funkci */
{
    window_prep();
    view_set(44);
    window_chrome("MĚŘENÍ", WIN_TITLE_Y);
    list_draw(&MEAS_LIST);
    ui_button_t lab = {.rect = MEAS_LAB_RECT, .variant = UI_BUTTON_NORMAL, .label = "LABORATOŘ >"};
    ui_button_render(&lab);
    present_now();
}


/* ── Okno CHYBY (s_view=51) — trvaly zaznamnik chyb z W25Q ───────────────────
 * Bez tohohle okna byl `errlog` NEOBJEVITELNY: nevi o nem `status` a jedina
 * cesta k nemu vedla pres UART. To zaroven porusovalo projektove pravidlo,
 * ze kazda funkce musi byt dosazitelna dotykem I encoderem.
 *
 * 🔴 RENDERUJE SE JEN PRI VSTUPU (a po smazani), NE periodicky. Kazdy radek je
 * jedno `errlog_read_back()`, tedy cteni z QSPI pod mutexem — a UiTask ma
 * watchdog heartbeat, takze se v nem nesmi cekat dlouho. Stejny duvod, proc se
 * neobnovuji okna GRAFY a KVALITA GPS. Chyby navic nepribyvaji tak rychle, aby
 * to vadilo; pro zivy pohled je `status`.
 */
#define EL_ROWS      8
/* U14 (revize UI 2026-11-26): zahlavi sloupcu (EL_ROW0 - 22) bylo na 78 = pres nadpis karty (baseline 87).
 * Ted zahlavi 106, prvni radek 128, krok 32 -> posledni radek 352, karta konci 362. */
#define EL_ROW0      128
#define EL_ROW_H     32
static const prim_rect_t EL_ERASE_RECT = {18, 417, 240, 61};
static uint8_t s_el_erase_stage;      /* dvoji potvrzeni jako u SD FORMAT */
static uint32_t s_el_erase_arm_s;

/* Sloupce radku — sirsi DETAIL nahradil drivejsi holy dump `a/b` (viz
 * `errlog_fmt_detail` v errlog.h/flightrec.c: JEDEN zdroj pravdy pro to, co
 * ta dve cisla u ktereho druhu udalosti znamenaji). */
#define EL_COL_TIME  DG_LLBL
#define EL_COL_KIND  (DG_LLBL + 78)
#define EL_COL_DET   (DG_LLBL + 172)
#define EL_COL_RIGHT 780

static void app_gpsdo_render_errlog(void)
{
    int first = window_first(51);
    if (first) {
        view_set(51);
        s_el_erase_stage = 0;
    }
    window_chrome("CHYBY", WIN_TITLE_Y);

    char hdr[64];
    uint32_t total = errlog_count();
    snprintf(hdr, sizeof hdr, "Trvalý záznam (W25Q): %lu záznamů, ring zahodil %lu",   /* U23: bez U+2014 */
             (unsigned long)total, (unsigned long)errlog_dropped());
    ui_card_t c = {.rect = DG_CARD_FULL_B, .header_label = hdr};
    ui_card_render_chrome(&c);

    if (total == 0u) {
        prim_draw_text((prim_point_t){DG_LLBL, EL_ROW0 + 40},
                       "Zatím žádná chyba, to je dobrá zpráva.",   /* U23 */
                       &ui_font_sans_18, UI_COLOR_OK, PRIM_ALIGN_LEFT);
    } else {
        /* Zahlavi sloupcu + delici cara — bez nich pusobil vypis jako neoznaceny
         * sloupec cisel (puvodni stiznost "neprehledne"). */
        prim_draw_text((prim_point_t){EL_COL_TIME, EL_ROW0 - 22}, "BĚH",
                       &ui_font_sans_14, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){EL_COL_KIND, EL_ROW0 - 22}, "DRUH",
                       &ui_font_sans_14, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){EL_COL_DET, EL_ROW0 - 22}, "DETAIL",
                       &ui_font_sans_14, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
        prim_fill_rect((prim_rect_t){DG_LLBL, (int16_t)(EL_ROW0 - 6), 750, 1},
                       UI_COLOR_LINE, PRIM_BLEND_REPLACE);
    }

    /* ⚠️ Jedno zamknuti QSPI na vsechny radky misto osmi (UiTask ma heartbeat). */
    static errlog_rec_t s_el_rows[EL_ROWS];
    uint32_t nrows = errlog_read_batch(0u, EL_ROWS, s_el_rows);
    for (uint32_t i = 0; i < nrows; i++) {
        errlog_rec_t r = s_el_rows[i];
        int y = EL_ROW0 + (int)i * EL_ROW_H;

        /* Cas behu je srozumitelnejsi nez unixove razitko — a funguje i kdyz
         * RTC jeste nebylo srovnane z GPS (t_unix == 0). */
        char left[28];
        uint32_t up = r.uptime_s;
        if (r.kind == ERRLOG_K_BOOT) snprintf(left, sizeof left, "start");   /* U20: BOOT se zapisuje pri startu, "0s" nic nerikalo */
        else if (up >= 3600u) snprintf(left, sizeof left, "%luh%02lum",
                                  (unsigned long)(up / 3600u), (unsigned long)((up / 60u) % 60u));
        else if (up >= 60u) snprintf(left, sizeof left, "%lum%02lus",
                                     (unsigned long)(up / 60u), (unsigned long)(up % 60u));
        else snprintf(left, sizeof left, "%lus", (unsigned long)up);

        char detail[ERRLOG_DETAIL_LEN];
        errlog_fmt_detail(&r, detail, sizeof detail);

        /* Barva podle zavaznosti: CRASH cervene, BOOT a NASTAV ztlumene
         * (nejsou to poruchy), zbytek amber. */
        prim_color_t col = (r.kind == ERRLOG_K_CRASH) ? UI_COLOR_BAD
                         : (r.kind == ERRLOG_K_BOOT || r.kind == ERRLOG_K_CFG) ? UI_COLOR_INK_3
                         : UI_COLOR_WARN;

        prim_draw_text((prim_point_t){EL_COL_TIME, y}, left, &ui_font_mono_16,
                       UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){EL_COL_KIND, y}, errlog_kind_name(r.kind),
                       &ui_font_mono_16, col, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){EL_COL_DET, y}, detail, &ui_font_mono_16,
                       UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
        if (r.repeat) {
            char rep[12];
            snprintf(rep, sizeof rep, "x%u", (unsigned)(r.repeat + 1u));
            prim_draw_text((prim_point_t){EL_COL_RIGHT, y}, rep, &ui_font_mono_16,
                           UI_COLOR_INK_4, PRIM_ALIGN_RIGHT);
        }
        /* Radkova delici cara — pri hustem vypisu drzi oko na spravnem radku
         * i kdyz DETAIL sloupec u sousedu vyjde delsi/kratsi. */
        if (i + 1u < nrows) {
            prim_fill_rect((prim_rect_t){DG_LLBL, (int16_t)(y + 22), 750, 1},
                           UI_COLOR_LINE, PRIM_BLEND_REPLACE);
        }
    }

    /* SMAZAT + dvoji potvrzeni (stejny vzor jako datalog / SD FORMAT). */
    ui_button_t eb = {.rect = EL_ERASE_RECT,
                      .variant = s_el_erase_stage ? UI_BUTTON_STOP : UI_BUTTON_NORMAL,
                      .label = (s_el_erase_stage == 2) ? "SMAZAT! 2/2"
                             : (s_el_erase_stage == 1) ? "POTVRDIT 1/2" : "SMAZAT LOG"};
    ui_button_render(&eb);
    /* ZPET kresli window_chrome() (F-0141: driv se tu kreslilo znovu, jinym
     * textem "ZPET" bez sipky, misto spravneho "< ZPET" — zbytecne dvoji
     * kresleni stejneho tlacitka). */
    /* 🔴 Okno MUSI flipnout SAMO. Vola se z tabulky `TOOLS_ITEMS` pres ukazatel
     * (`TOOLS_ITEMS[i].fn()`) a volajici za nej flip nedodela: obsluha tapu jen
     * vrati `true` a UiTask na to reaguje POUZE zvukovou odezvou `alarm_click()`.
     * Bez tohohle radku se cele okno nakreslilo do ZADNIHO bufferu a nikdy se
     * neukazalo — dlazdice „Chyby" pusobila mrtve, prestoze `s_view` uz
     * bylo 51. Navenek to vypadalo jako „tlacitko nic nedela, jen klikne";
     * ten klik byl pritom dukaz, ze dotyk obslouzeny BYL.
     * ⚠️ Vsech ostatnich 21 oken v `MENU_ITEMS`/`MEAS_ITEMS`/`TOOLS_ITEMS` flip
     * uvnitr ma — tohle bylo jedine, ktere ho nemelo. Hlida to nove
     * `scripts/check_lessons.sh` (sekce „okna z dlazdicovych tabulek"). */
    present_now();
}

void app_gpsdo_render_tools(void)   /* s_view=48 — NASTROJE (z footeru Diagnostiky) */
{
    window_prep();
    view_set(48);
    window_chrome("NÁSTROJE", WIN_TITLE_Y);
    list_draw(&TOOLS_LIST);
    present_now();
}

/* ═══ MERICI FUNKCE — TI / Dvojkanal / Odchylka xN ══════════════════════════ */

/* ════════════════════════════════════════════════════════════════════════
 * TYPOGRAFIE KMITOCTU V OKNECH MERICICH FUNKCI
 *
 * 🔴 PROC: hlavni obrazovka ma pro velke cislo propracovana pravidla
 * (CLAUDE.md „Typografie velkeho cisla"): tisice tecka, posledni DUVERYHODNA
 * cislice modre podtrzena, cislice POD rozlisenim hradla mensim fontem a sede.
 * Okna merici funkce (Dvojkanal, Odchylka xN, TI) kreslila do ted plochy
 * `mono_30` bez jakehokoli rozliseni duveryhodnosti — tentyz udaj tedy mluvil
 * na dvou mistech dvema ruznymi jazyky a v oknech pusobilo vsech 5 desetin
 * stejne platne. Tohle je TATAZ rec o oktavu niz.
 *
 * ⚠️ `mono_30` je SUBSETOVANY na `0123456789,.+-` a `mono_25` na cislice +
 * pismena + ` :.,-/()=?Δ` — ani jeden NEMA 'H'/'z', `mono_25` nema ani '+'.
 * Jednotka se proto kresli zvlast `sans_18` a do zeslabeneho ocasu jdou VYHRADNE
 * koncove cislice. Chybejici glyf by se TISE preskocil (zadny fallback).
 *
 * ⚠️ Podtrzeni i ocas leti pres `prim_fill_rect`/`prim_draw_text`, ktere v teto
 * ceste `mark_dirty` nedelaji vsude — proto KAZDY volajici uz ma pred sebou
 * clear (fill REPLACE) cele zony. Neporusovat.
 */

/* Kolik koncovych desetin lezi POD rozlisenim reciprokeho hradla.
 * Stejne kriterium jako headline (`freq_uncertain_frac`): sigma_res = √2·tdc/gate
 * je FRAKCNI, takze v Hz je to `f · √2 · tdc / gate`. `dec` = kolik desetin
 * retezec vubec nese. Vysledek je oriznuty na [0, dec-1], aby aspon jedna
 * cislice zustala duveryhodna (jinak by cele cislo bylo sede a podtrzeni by
 * nemelo co oznacit). */
/* RELATIVNI rozliseni okna (screen_main_res_floor_rel: regrese nebo dvoubodove √2·tdc/gate), 0 = nezname.
 * ⚠️ Zamerne relativni: pak plati pro JAKOUKOLI zobrazovanou velicinu — Hz,
 * periodu v ns i nasobenou odchylku — a nemusi se to pro kazdou pocitat znovu. */
static double card_relres(void)
{
    /* 2026-10-21: tataz podlaha jako hlavni cislo (s regresi, kdyz ji okna pouzivaji) -- driv vzdy dvoubodova √2·tdc/gate */
    return screen_main_res_floor_rel();
}

/* Kolik koncovych desetin lezi POD rozlisenim. `magnitude` je v ZOBRAZOVANE
 * jednotce (Hz, ns, ...), takze funguje i pro periodu — rozliseni je relativni.
 * Oriznuto na [0, dec-1], aby aspon jedna cislice zustala duveryhodna (jinak by
 * bylo cele cislo sede a modre podtrzeni by nemelo co oznacit). */
static int card_uncert_digits_m(double magnitude, int dec)
{
    double rel = card_relres();
    if (dec <= 1 || magnitude <= 0.0 || rel <= 0.0) return 0;
    double res = magnitude * rel;
    int unc = 0;
    double pv = 0.1;
    for (int k = 0; k < dec; k++) { if (pv < res) unc++; pv *= 0.1; }
    if (unc > dec - 1) unc = dec - 1;
    return unc;
}

static int card_uncert_digits(double f_hz, int dec) { return card_uncert_digits_m(f_hz, dec); }

/* Vykresli `num` (ciselny retezec BEZ jednotky) v typografii hlavni obrazovky.
 * `unc` = kolik KONCOVYCH znaku je nejistych (mensi font, sede). Posledni
 * duveryhodna cislice dostane modre podtrzeni. Vraci celkovou sirku vc. jednotky. */
static int16_t card_freq_draw(int16_t x, int16_t base, const char *num,
                              int unc, prim_color_t ink, const char *unit)
{
    int L = (int)strlen(num);
    if (unc < 0) unc = 0;
    if (unc > L - 1) unc = (L > 1) ? L - 1 : 0;
    int hl = L - unc;
    /* U13 (revize UI 2026-11-26): hlava musi koncit CISLICI -- jinak podtrzeni posledni duveryhodne cislice padne
     * pod desetinnou tecku/carku ("+2._10 ns" v okne Udalosti). Oddelovac se presune do sede casti. */
    while (hl > 1 && (num[hl - 1] < '0' || num[hl - 1] > '9')) hl--;

    char head[40];
    if (hl > (int)sizeof head - 1) hl = (int)sizeof head - 1;
    memcpy(head, num, (size_t)hl);
    head[hl] = '\0';

    prim_draw_text((prim_point_t){x, base}, head, &ui_font_mono_30, ink, PRIM_ALIGN_LEFT);
    int16_t wh = prim_text_width(head, &ui_font_mono_30);

    /* Modre podtrzeni POSLEDNI duveryhodne cislice — sirka jednoho glyfu
     * (mono => sirka cele hlavy minus hlava bez posledniho znaku). */
    if (hl > 1 && ink != UI_COLOR_INK_3) {
        char h2[40];
        memcpy(h2, head, (size_t)(hl - 1)); h2[hl - 1] = '\0';
        int16_t w2 = prim_text_width(h2, &ui_font_mono_30);
        prim_fill_rect((prim_rect_t){(int16_t)(x + w2), (int16_t)(base + 5),
                                     (int16_t)(wh - w2), 3},
                       UI_COLOR_ACC, PRIM_BLEND_REPLACE);
    }

    int16_t wt = 0;
    if (unc > 0) {
        prim_draw_text((prim_point_t){(int16_t)(x + wh), base}, num + hl,
                       &ui_font_mono_25, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
        wt = prim_text_width(num + hl, &ui_font_mono_25);
    }
    int16_t wu = 0;
    if (unit && unit[0]) {
        prim_draw_text((prim_point_t){(int16_t)(x + wh + wt + 8), base}, unit,
                       &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        wu = (int16_t)(8 + prim_text_width(unit, &ui_font_sans_18));
    }
    return (int16_t)(wh + wt + wu);
}


/* ── GPSDO / TIE (s_view=45, STATUS #37/#305): FAZOVA CHYBA OCXO vs GPS 1PPS a STAV SMYCKY ──────────────
 * Dlazdice „GPSDO TIE" v MERENI (driv placeholder TI 1PPS). Data dava smycka `gpsdo.h`: zivy stav
 * (`gpsdo_get`) a historie 1 bod / 10 s, 720 bodu = 2 h (`gpsdo_hist_at`). Prepinac TIE / y / KOD:
 *   TIE  = surova fazova chyba smycky [ns] -- JEN ve stavu LOCK (FLL ji nema, v HOLD se nemeri),
 *   y    = odhad relativni odchylky OCXO [ppb] (FLL: okno, LOCK: filtr 60 s),
 *   KOD  = povel DAC [LSB] (zlomek je dither).
 * Osa Y se nastavi podle bodu ve stavu LOCK (kdyz jich je >= 10), jinak ze vsech; body mimo se
 * zakresli na okraj, aby rozbeh FLL (stovky ppb) nezplostil ustalenou cast. Pod grafem pas STAVU smycky
 * (kazdy sloupec = stav toho bodu). Prekresluje se kazdy tik (2 Hz) cely -- uz bez change-key skipu,
 * protoze se stejne meni zive cisla (a skip by porusil pravidlo o trech framebufferech).
 * ⚠️ Zadne %f (nano.specs): hodnoty se tisknou celociselne po prenasobeni. */
static const prim_rect_t GP_SEG_RECT = {18, 417, 300, 61};          /* prepinac TIE / y / KOD (footer vlevo) */
static const char *const GP_SEG_LBL[3] = {"TIE", "y", "KÓD"};
static uint8_t s_gp_mode;                                           /* 0 = TIE [ns], 1 = y [ppb], 2 = kod DAC */

static prim_color_t gp_state_color(uint8_t st)
{
    switch (st) {
    case GPSDO_LOCK: return UI_COLOR_OK;
    case GPSDO_FLL:  return UI_COLOR_VIOLET;
    case GPSDO_HOLD: return UI_COLOR_ACC;
    case GPSDO_WAIT: return UI_COLOR_WARN;
    default:         return UI_COLOR_INK_4;
    }
}

/* Hodnota bodu v jednotce zvoleneho modu. @return 0 = bod se v tomto modu nekresli. */
static int gp_value(const gpsdo_hist_pt_t *p, int mode, double *v)
{
    if (mode == 0) { if (p->state != GPSDO_LOCK) return 0; *v = (double)p->x_ns; return 1; }
    if (mode == 1) { *v = (double)p->y_ppt * 1e-3; return 1; }          /* ppt -> ppb */
    *v = (double)p->code_q16 / 65536.0; return 1;
}

/* Hezky rozsah osy (1/2/5 x 10^n), ~4 dilky. */
static void gp_nice(double lo, double hi, double *olo, double *ohi, double *step)
{
    double span = hi - lo;
    if (span < 1e-9) { lo -= 1.0; hi += 1.0; span = 2.0; }
    double raw = span / 4.0, e = 1.0;
    while (raw >= 10.0 * e) e *= 10.0;
    while (raw < e) e /= 10.0;
    double m = raw / e;
    double st = ((m <= 1.0) ? 1.0 : (m <= 2.0) ? 2.0 : (m <= 5.0) ? 5.0 : 10.0) * e;
    double a = lo / st, b = hi / st;
    long fa = (long)a; if ((double)fa > a) fa--;                        /* floor */
    long cb = (long)b; if ((double)cb < b) cb++;                        /* ceil */
    *olo = (double)fa * st; *ohi = (double)cb * st; *step = st;
}

/* Cislo s `dec` desetinami bez %f. */
static void gp_fmt(char *b, size_t n, double v, int dec)
{
    long sc = 1; for (int i = 0; i < dec; i++) sc *= 10;
    double a = (v < 0.0) ? -v : v;
    long q = (long)(a * (double)sc + 0.5);
    if (dec == 0) snprintf(b, n, "%s%ld", (v < 0.0 && q) ? "-" : "", q);
    else          snprintf(b, n, "%s%ld.%0*ld", (v < 0.0 && q) ? "-" : "", q / sc, dec, q % sc);
}

static void gp_plot(prim_rect_t area)
{
    prim_fill_rect(area, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_rect_t in = {(int16_t)(area.x + 62), (int16_t)(area.y + 8), (int16_t)(area.w - 70), (int16_t)(area.h - 34)};
    uint16_t n = gpsdo_hist_count();
    if (n < 2) {
        prim_draw_text((prim_point_t){(int16_t)(in.x + in.w / 2), (int16_t)(in.y + in.h / 2)},
                       "čeká na data (1 bod / 10 s)...", &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_CENTER);
        return;
    }
    /* rozsah osy: z bodu LOCK, kdyz jich je dost, jinak ze vsech */
    gpsdo_hist_pt_t pt;
    uint16_t nl = 0;
    for (uint16_t i = 0; i < n; i++) if (gpsdo_hist_at(i, &pt) && pt.state == GPSDO_LOCK) nl++;
    int lock_only = (nl >= 10u);
    double lo = 0.0, hi = 0.0; int have = 0;
    for (uint16_t i = 0; i < n; i++) {
        double v;
        if (!gpsdo_hist_at(i, &pt) || (lock_only && pt.state != GPSDO_LOCK) || !gp_value(&pt, s_gp_mode, &v)) continue;
        if (!have) { lo = hi = v; have = 1; } else { if (v < lo) lo = v; if (v > hi) hi = v; }
    }
    if (!have) {
        prim_draw_text((prim_point_t){(int16_t)(in.x + in.w / 2), (int16_t)(in.y + in.h / 2)},
                       s_gp_mode == 0 ? "TIE se měří jen ve stavu LOCK" : "zatím žádná data",
                       &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_CENTER);
        return;
    }
    double alo, ahi, st;
    gp_nice(lo, hi, &alo, &ahi, &st);
    int dec = (st >= 1.0) ? 0 : (st >= 0.1) ? 1 : (st >= 0.01) ? 2 : 3;
    double rng = ahi - alo; if (rng <= 0.0) rng = 1.0;
    /* vodorovna mrizka + popisky osy Y (nulova cara vyraznejsi) */
    for (double v = alo; v <= ahi + st * 0.001; v += st) {
        int16_t y = (int16_t)((double)in.y + (double)in.h - (v - alo) * (double)in.h / rng + 0.5);
        int zero = (v > -st * 0.001 && v < st * 0.001);
        prim_draw_line((prim_point_t){in.x, y}, (prim_point_t){(int16_t)(in.x + in.w), y}, 1,
                       zero ? UI_COLOR_INK_4 : screen_main_plot_grid_color());
        char lb[24]; gp_fmt(lb, sizeof lb, v, dec);
        prim_draw_text((prim_point_t){(int16_t)(in.x - 6), (int16_t)(y + 5)}, lb, &ui_font_mono_14, UI_COLOR_INK_3,
                       PRIM_ALIGN_RIGHT);
    }
    /* svisla mrizka po ctvrtinach + popisky casu (stare -> ted) */
    char tl[16];
    for (int k = 0; k <= 4; k++) {
        int16_t x = (int16_t)(in.x + k * (in.w - 1) / 4);
        if (k > 0 && k < 4) prim_draw_line((prim_point_t){x, in.y}, (prim_point_t){x, (int16_t)(in.y + in.h)}, 1,
                                           screen_main_plot_grid_color());
        if (k == 4) snprintf(tl, sizeof tl, "ted");
        else { screen_main_fmt_dur(tl, (int)sizeof tl, (int32_t)((uint32_t)n * GPSDO_HIST_PERIOD_S * (uint32_t)(4 - k) / 4u)); }
        char lab[20]; if (k == 4) snprintf(lab, sizeof lab, "%s", tl); else snprintf(lab, sizeof lab, "-%s", tl);
        prim_draw_text((prim_point_t){x, (int16_t)(in.y + in.h + 18)}, lab, &ui_font_mono_14, UI_COLOR_INK_3,
                       (k == 0) ? PRIM_ALIGN_LEFT : (k == 4) ? PRIM_ALIGN_RIGHT : PRIM_ALIGN_CENTER);
    }
    /* krivka: dva sousedni platne body se spoji, mimo rozsah na okraj */
    int have_prev = 0; prim_point_t pp = {0, 0};
    for (uint16_t i = 0; i < n; i++) {
        double v;
        if (!gpsdo_hist_at(i, &pt) || !gp_value(&pt, s_gp_mode, &v)) { have_prev = 0; continue; }
        if (v < alo) v = alo;
        if (v > ahi) v = ahi;
        prim_point_t cp = {(int16_t)(in.x + (int32_t)i * (in.w - 1) / (n - 1)),
                           (int16_t)((double)in.y + (double)in.h - (v - alo) * (double)in.h / rng + 0.5)};
        if (have_prev) prim_draw_line(pp, cp, 2, UI_COLOR_ACC);
        pp = cp; have_prev = 1;
    }
}

/* Pas STAVU smycky: sloupec = bod historie, barva = stav (OFF/WAIT/FLL/LOCK/HOLD) + legenda. */
static void gp_state_strip(prim_rect_t area)
{
    prim_fill_rect(area, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    uint16_t n = gpsdo_hist_count();
    int16_t sx = (int16_t)(area.x + 62), sw = (int16_t)(area.w - 70);
    gpsdo_hist_pt_t pt;
    if (n >= 2) {
        for (int16_t x = 0; x < sw; x++) {
            uint16_t i = (uint16_t)((int32_t)x * (n - 1) / (sw > 1 ? sw - 1 : 1));
            if (gpsdo_hist_at(i, &pt))
                prim_fill_rect((prim_rect_t){(int16_t)(sx + x), area.y, 1, 10}, gp_state_color(pt.state), PRIM_BLEND_REPLACE);
        }
    }
    static const uint8_t ST[5] = {GPSDO_OFF, GPSDO_WAIT, GPSDO_FLL, GPSDO_LOCK, GPSDO_HOLD};
    int16_t lx = sx;
    for (int k = 0; k < 5; k++) {
        const char *nm = gpsdo_state_name(ST[k]);
        prim_fill_rect((prim_rect_t){lx, (int16_t)(area.y + 18), 10, 10}, gp_state_color(ST[k]), PRIM_BLEND_REPLACE);
        prim_draw_text((prim_point_t){(int16_t)(lx + 14), (int16_t)(area.y + 27)}, nm, &ui_font_mono_14, UI_COLOR_INK_3,
                       PRIM_ALIGN_LEFT);
        lx = (int16_t)(lx + 14 + 9 * (int16_t)strlen(nm) + 14);
    }
}

static void gp_row(int16_t y, const char *label, const char *val, prim_color_t vc)
{
    prim_draw_text((prim_point_t){582, y}, label, &ui_font_sans_16, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    prim_draw_text((prim_point_t){762, y}, val, &ui_font_mono_16, vc, PRIM_ALIGN_RIGHT);
}

static void app_gpsdo_render_ti(void)
{
    int first = window_first(45);
    if (first) {
        view_set(45);
        window_chrome("GPSDO  TIE a stav smyčky", WIN_TITLE_Y);
        ui_card_t c = {.rect = DG_CARD_FULL_A, .header_label = "Fázová chyba OCXO vs GPS 1PPS, stav smyčky"};
        ui_card_render_chrome(&c);
        prim_draw_line((prim_point_t){572, 92}, (prim_point_t){572, 398}, 1, UI_COLOR_LINE);
    }
    gpsdo_status_t s;
    gpsdo_get(&s);

    /* stavovy radek */
    prim_rect_t sl = {26, 94, 540, 30};
    prim_fill_rect(sl, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    char b[96];
    snprintf(b, sizeof b, "%s%s", gpsdo_state_name(s.state), s.locked ? "  ZAMČENO" : "");
    prim_draw_text((prim_point_t){30, 118}, b, &ui_font_mono_22, gp_state_color(s.state), PRIM_ALIGN_LEFT);
    if (s.why != GPSDO_WHY_NONE)
        prim_draw_text((prim_point_t){566, 117}, gpsdo_why_text(s.why), &ui_font_sans_16, UI_COLOR_WARN, PRIM_ALIGN_RIGHT);
    else {
        snprintf(b, sizeof b, "v tomto stavu %lu s", (unsigned long)s.state_s);
        prim_draw_text((prim_point_t){566, 117}, b, &ui_font_sans_16, UI_COLOR_INK_3, PRIM_ALIGN_RIGHT);
    }

    gp_plot((prim_rect_t){26, 130, 540, 226});
    gp_state_strip((prim_rect_t){26, 362, 540, 36});

    /* pravy sloupec: cisla */
    prim_rect_t tb = {578, 94, 188, 304};
    prim_fill_rect(tb, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    long yp = (long)(s.y * 1e12 + (s.y >= 0.0 ? 0.5 : -0.5));          /* ppt */
    snprintf(b, sizeof b, "%c%ld.%03ld", yp < 0 ? '-' : '+', labs(yp) / 1000, labs(yp) % 1000);
    gp_row(118, "y [ppb]", b, UI_COLOR_INK);
    snprintf(b, sizeof b, "%+ld", (long)(s.x_raw_ns + (s.x_raw_ns >= 0.0 ? 0.5 : -0.5)));
    gp_row(148, "fáze [ns]", s.state == GPSDO_LOCK ? b : "--", UI_COLOR_INK);
    long cd = (long)(s.code * 100.0 + 0.5);
    snprintf(b, sizeof b, "%ld.%02ld", cd / 100, cd % 100);
    gp_row(178, "kód DAC", b, UI_COLOR_INK);
    long kk = (long)(s.kdac * 1e13 + 0.5);
    snprintf(b, sizeof b, "%ld.%02lde-11", kk / 100, kk % 100);
    gp_row(208, "K / LSB", b, UI_COLOR_INK_2);
    snprintf(b, sizeof b, "%lu s", (unsigned long)(s.tau_s + 0.5));
    gp_row(238, "tau PLL", b, UI_COLOR_INK_2);
    snprintf(b, sizeof b, "%lu/%lu", (unsigned long)s.pps_ok, (unsigned long)s.pps_rej);
    gp_row(268, "1PPS ok/rej", b, s.pps_rej ? UI_COLOR_WARN : UI_COLOR_INK_2);
    snprintf(b, sizeof b, "%lu", (unsigned long)s.pps_gap);
    gp_row(298, "diry 1PPS", b, s.pps_gap ? UI_COLOR_WARN : UI_COLOR_INK_2);
    static const char *const SW[4] = {"vypnuta", "+q", "-q", "bez dat"};
    gp_row(328, "sawtooth", s.saw < 4u ? SW[s.saw] : "?", UI_COLOR_INK_2);
    snprintf(b, sizeof b, "%ld/%ld", (long)(s.saw_var[2] + 0.5f), (long)(s.saw_var[0] + 0.5f));
    gp_row(358, "rozptyl q/bez", b, UI_COLOR_INK_3);
    /* Nejkratsi rozumne tau smycky (gpsdo.h): jen zobrazeni. Pod aktualnim tau = varovani. */
    gpsdo_tau_adv_t ad;
    gpsdo_tau_advise(&ad);
    if (ad.bound == 2u) snprintf(b, sizeof b, "--");
    else snprintf(b, sizeof b, "%s%lu s", ad.bound == 1u ? ">=" : "", (unsigned long)(ad.tau_rec + 0.5f));
    gp_row(388, "tau min.", b, (ad.bound != 2u && s.tau_s < ad.tau_rec) ? UI_COLOR_WARN : UI_COLOR_INK_2);

    ui_segmented_t sg = {.rect = GP_SEG_RECT, .labels = GP_SEG_LBL, .n = 3, .selected = s_gp_mode};
    ui_segmented_render(&sg);
    present_now();
}

/* ── Dvojkanal (s_view=46): CH A + CH B NAD SEBOU, kmitocet + RF bargraf ──────
 * CH A a CH B jsou dva NEZAVISLE kanaly (`fpga_meas_freq_ch(m, 0/1)`); /4 a /16 odbocky jsou historie (2026-10-27:
 * komentar opraven, kod uz kanaly bral takto). RF uroven z jednoho AD8307 (ADS AIN1) — HW ma JEDEN detektor,
 * takze obe karty ukazuji tutez hodnotu (zamerne, at je bar u kazdeho kanalu).
 * Karty jsou plne sirky pod sebou. Zive (2 Hz tik).
 *
 * 2026-11-06: puvodni rozlozeni (kmitocet, RF bar, stavovy radek) zustava; kmitocet vetsim fontem (cislice
 * mono_52, oddelovace a nejiste cislice mono_30, jednotka sans_32 — stavajici fonty; kdyz se mono_52 nevejde
 * do DUALCH_FW, vse mono_30 jako drive). Vpravo od kmitoctu sloupec doplnujicich udaju (perioda, okno,
 * pocet period, predelicka) a v hlavicce "hlavni cislo" + rozliseni. Kazdy doplnujici udaj se kresli JEN
 * kdyz je platny (mereni kanalu OK, hodnota v ramci nenulova).
 *
 * SVISLY ROZPOCET karty (vse relativne k jejimu hornimu okraji `cy`, vyska 178):
 *   cy+25   hlavicka vlevo (sans_18, ui_card_render_chrome); vpravo cy+6..cy+31 clear + "hlavni cislo"
 *           a rozliseni (sans_16) jen u kanalu v primarnim slotu ramce
 *   cy+33.. cy+92   clear + kmitocet x CX..CX+FW (baseline cy+82: mono_52 cislice cy+43..cy+82,
 *                   podtrzeni cy+87..cy+89) | clear + sloupec udaju x IX..IX+IW (mono_16, baseline
 *                   cy+50 / cy+69 / cy+88)
 *   cy+94.. cy+138  clear + RF bar (text baseline cy+114, stopa cy+122..cy+132)
 *   cy+142..cy+170  clear + stavovy radek (mono_18 baseline cy+162)
 * Zadne dva clear obdelniky se neprekryvaji a posledni konci 8 px nad dnem karty. */
#define DUALCH_CA_Y   52    /* horni hrana karty CH A (52..230) */
#define DUALCH_CB_Y  236    /* horni hrana karty CH B (236..414; footer zacina 417) */
#define DUALCH_CH    178    /* vyska karty */
#define DUALCH_CX    (DG_LX + 14)   /* x obsahu uvnitr karty */
#define DUALCH_CW    736            /* sirka obsahu (764 - 2*14) */
/* Delici cara stavoveho radku: vlevo stav kanalu, vpravo rozdil A-B.
 * ⚠️ Kazda pulka ma vlastni zmenovy klic -> clear obdelniky se NESMI prekryvat. */
#define DUALCH_ST_W  360
#define DUALCH_DX    (DUALCH_CX + 368)
#define DUALCH_DW    (DUALCH_CW - 368)
/* Vodorovne rozdeleni zony kmitoctu: vlevo cislo (sirka DUALCH_FW), vpravo sloupec udaju (mono_16, 10 px/znak
 * -> 21 znaku). ⚠️ Kazda cast ma vlastni zmenovy klic -> clear obdelniky se NESMI prekryvat. */
#define DUALCH_FW    510
#define DUALCH_IX    (DUALCH_CX + 520)
#define DUALCH_IW    (DUALCH_CW - 520)

/* RF bar vcetne ciselne hodnoty vpravo nahore ("-61.2 dBm").
 * ⚠️ Clear PRED renderem je POVINNY: `ui_bargraph_render` value text jen kresli,
 * necisti — kratsi hodnota by nechala ocas te delsi. Clear zacina 8 px nad
 * `rect.y`, protoze text ma baseline na +12 a mono_18 ascent 18 (= presahuje
 * nad rect). ⚠️ Hodnota se sklada `fmt_fixed`, NE `%f` — nano.specs nema float
 * formatovani (viz fmt_sdec). */
static void dualch_bar(int16_t y, float dbm)
{
    /* pasmo -80..+10 dBm (= RF_DBM_MIN/MAX, definovane az niz v souboru -> literaly).
     * NaN = „nevim" (F-0165) -> prazdny bar; `(int)NaN` by bylo UB. */
    int p = (dbm == dbm) ? (int)((dbm + 80.f) * 100.f / 90.f) : 0;
    if (p < 0)   p = 0;
    if (p > 100) p = 100;
    char num[12], vt[20];
    fmt_fixed(num, sizeof num, dbm, 1);
    snprintf(vt, sizeof vt, "%s dBm", num);
    prim_fill_rect((prim_rect_t){DUALCH_CX, (int16_t)(y - 8), DUALCH_CW, 44},
                   UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    ui_bargraph_t bg = {.rect = {DUALCH_CX, y, DUALCH_CW, 40}, .value_pct = (int16_t)p,
                        .color = UI_COLOR_ACC, .label = "RF vstup", .value_text = vt, .segs = 40};
    ui_bargraph_render(&bg);
}

/* Velky kmitocet: cislice `big` (mono_52 — subset JEN cislice; nebo mono_30), vse ostatni (oddelovace '.' ',',
 * "--") a nejiste koncove cislice mono_30, jednotka sans_32 ("Hz" v subsetu je). Chybejici glyf by se tise
 * preskocil, proto se znak do velkeho fontu posila jen kdyz je to cislice.
 * `draw` = 0 jen meri. Vraci sirku vcetne jednotky; `sig` (smi byt NULL) = pocet duveryhodnych cislic. */
static int16_t dualch_big_run(int16_t x, int16_t base, const char *num, int unc, prim_color_t ink,
                              const prim_font_t *big, int draw, int *sig)
{
    int L = (int)strlen(num);
    if (unc < 0) unc = 0;
    if (unc > L - 1) unc = (L > 1) ? L - 1 : 0;
    int hl = L - unc, nsig = 0;
    int16_t cx = x, last_x = -1, last_w = 0;
    for (int i = 0; i < L; i++) {
        char g[2] = { num[i], '\0' };
        int dig = (num[i] >= '0' && num[i] <= '9');
        const prim_font_t *f = (i < hl && dig) ? big : &ui_font_mono_30;
        prim_color_t c = (i < hl) ? ink : UI_COLOR_INK_4;
        int16_t w = prim_text_width(g, f);
        if (draw) prim_draw_text((prim_point_t){cx, base}, g, f, c, PRIM_ALIGN_LEFT);
        if (i < hl && dig) { last_x = cx; last_w = w; nsig++; }
        cx = (int16_t)(cx + w);
    }
    /* Modre podtrzeni POSLEDNI duveryhodne cislice (jako hlavni obrazovka a card_freq_draw). */
    if (draw && last_x >= 0 && nsig > 1 && ink != UI_COLOR_INK_3)
        prim_fill_rect((prim_rect_t){last_x, (int16_t)(base + 5), last_w, 3}, UI_COLOR_ACC, PRIM_BLEND_REPLACE);
    cx = (int16_t)(cx + 10);
    if (draw) prim_draw_text((prim_point_t){cx, base}, "Hz", &ui_font_sans_32, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    cx = (int16_t)(cx + prim_text_width("Hz", &ui_font_sans_32));
    if (sig) *sig = nsig;
    return (int16_t)(cx - x);
}

/* Kmitocet kanalu velkym pismem. ⚠️ `fpga_freq_format_val` pripoji "Hz" natvrdo -> odriznout, jednotku kresli
 * `dualch_big_run`. Font cislic: mono_52, pokud se cele cislo vejde do DUALCH_FW, jinak mono_30. */
static void dualch_freq(int16_t cy, uint64_t x100000, int seen)
{
    char s[40];
    if (seen) fpga_freq_format_val(x100000, s, sizeof s);
    else      snprintf(s, sizeof s, "--");     /* `seen` = 0 i pro kanal bez signalu (volajici) */
    size_t L = strlen(s);
    if (L > 2 && s[L - 2] == 'H' && s[L - 1] == 'z') s[L - 2] = '\0';
    L = strlen(s);
    while (L > 0 && s[L - 1] == ' ') s[--L] = '\0';

    /* `seen` = kanal opravdu meri (dualch_status); spolecne g_freq_stale patri jen vybranemu kanalu (v0.44.5) */
    int stale = !seen;
    prim_color_t fc = stale ? UI_COLOR_INK_3 : UI_COLOR_INK;
    /* Kolik desetin retezec nese (za carkou) -> kolik z nich je pod rozlisenim. */
    const char *comma = strchr(s, ',');
    int dec = comma ? (int)strlen(comma + 1) : 0;
    int unc = stale ? 0 : card_uncert_digits((double)x100000 / 100000.0, dec);

    const prim_font_t *big = &ui_font_mono_52;
    if (dualch_big_run(0, 0, s, unc, fc, big, 0, NULL) > DUALCH_FW) big = &ui_font_mono_30;
    prim_fill_rect((prim_rect_t){DUALCH_CX, (int16_t)(cy + 33), DUALCH_FW, 60},
                   UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    (void)dualch_big_run(DUALCH_CX, (int16_t)(cy + 82), s, unc, fc, big, 1, NULL);
}

/* Pocet duveryhodnych cislic kmitoctu kanalu (stejne kriterium jako vykresleni) -> kolik cislic ma perioda. */
static int dualch_sig_digits(uint64_t x100000)
{
    char s[40];
    fpga_freq_format_val(x100000, s, sizeof s);
    const char *comma = strchr(s, ',');
    int dec = 0;
    if (comma) for (const char *p = comma + 1; *p >= '0' && *p <= '9'; p++) dec++;
    int unc = card_uncert_digits((double)x100000 / 100000.0, dec), n = 0;
    for (const char *p = s; *p; p++) if (*p >= '0' && *p <= '9') n++;
    n -= unc;
    return (n < 1) ? 1 : n;
}

/* Tri radky doplnujicich udaju kanalu `ch` (0 A, 1 B) do sloupce vpravo od kmitoctu (kazdy max ~21 znaku).
 * Prazdne, kdyz mereni kanalu neni platne. `ln[0]` perioda (reciproka dvojice Δt/N, nasobitel jen
 * z `fpga_freq_hires_mul`, se stejnym poctem platnych cislic jako kmitocet), `ln[1]` delka okna,
 * `ln[2]` pocet period a predelicka (jen v3 s CAPS PRESC). Kazdy buffer ma `n` B. */
static void dualch_info_text(char ln[3][32], size_t n, const fpga_meas_t *m, int ch, int ok,
                             const fpga_v3_info_t *vi)
{
    ln[0][0] = ln[1][0] = ln[2][0] = '\0';
    if (!ok) return;
    const int prim = ((ch != 0) == (fpga_meas_chb_primary(m) != 0));
    const uint64_t fx = fpga_meas_freq_ch(m, ch);
    const uint64_t edges = prim ? m->edge_count : (uint64_t)m->edges_b;
    const uint64_t dt = prim ? m->gate_ps : m->dt_b_ps;
    if (fx == 0u) return;
    const double hz = (double)fx / 100000.0;
    const uint32_t mul = (edges && dt) ? fpga_freq_hires_mul(fx, edges, dt) : 0u;
    const double t = mp_period_sample_s(edges, dt, mul, hz);
    if (t > 0.0) {
        double sc = 1.0;
        const char *u = mp_time_unit(t, &sc);
        const double v = t / sc;
        int id = 1;
        for (double p = 10.0; v >= p && id < 12; p *= 10.0) id++;
        char b[24];
        fmt_dec_u(b, sizeof b, v, dualch_sig_digits(fx) - id);   /* fmt_sdec si dec orizne na 0..5 */
        snprintf(ln[0], n, "T %s %s", b, u);
    }
    char nb[16] = "", p[12] = "";
    if (edges && dt) {
        char b[20];
        fmt_dec_u(b, sizeof b, (double)dt / 1e9, 3);
        snprintf(ln[1], n, "okno %s ms", b);
        snprintf(nb, sizeof nb, "N %lu", (unsigned long)edges);
    }
    if (vi->proto == 3u && (vi->caps & FPGA_V3_CAP_PRESC)) {
        const uint8_t pr = vi->presc[ch & 1];
        if (pr & FPGA_V3_PRESC_PEND) snprintf(p, sizeof p, "/? mění");
        else snprintf(p, sizeof p, "/%u %s", 1u << (pr & 0x07u),
                      vi->pr_mode[ch & 1] == 0xFFu ? "auto" : "pev");
    }
    snprintf(ln[2], n, "%s%s%s", nb, (nb[0] && p[0]) ? " " : "", p);
}

/* Stav kanalu `ch` (0 A, 1 B) — PRO KAZDY KANAL ZVLAST (2026-11-06).
 * 🔴 SIGNAL_LOST (watchdog) i OVERFLOW plati jen pro kanal v PRIMARNIM slotu ramce: v3 sklada mereni z oken
 * primarniho kanalu (`s3_emit`), druhy kanal je jen pribalene okno tychz segmentu (`wb`) — kdyz na nem signal
 * neni, prijde edges_b = 0 / kmitocet 0 BEZ chyboveho bitu. Drive se proto u kanalu bez signalu ukazovalo „OK“.
 * Sekundarni kanal: kmitocet 0 = bez signalu. Kdyz primarni kanal signal ztratil, ramce stoji a o sekundarnim
 * nic nevime (hodnoty jsou z posledniho okna) -> „nemeri se“, ne OK.
 * `*present` = 1 jen kdyz kanal opravdu meri (vraceno "OK"). */
static const char *dualch_status(int seen, const fpga_meas_t *m, int ch, int sec_live, int *present)
{
    *present = 0;
    if (!seen || !fpga_freq_link_ok())                  return "bez linku";
    const int prim = ((ch != 0) == (fpga_meas_chb_primary(m) != 0));
    const int lost = (m->error_flags & FPGA_ERR_SIGNAL_LOST) != 0;
    if (prim) {
        if (lost)                                       return "BEZ SIGNÁLU";
        if (fpga_meas_err_ch(m, ch))                    return "chyba měření (dt = 0)";
        if (m->error_flags & FPGA_ERR_OVERFLOW)         return "přetečení hradla";
    } else {
        /* v0.44.5 (STATUS #361): pri ztrate signalu vybraneho kanalu nese sekundarni slot samostatne okno druheho
         * kanalu (fpga_freq_v3_sec, dosadi volajici); bez nej (v2, okno starsi nez 2,5 s) druhy kanal signal nema. */
        if (lost && !sec_live)                          return "BEZ SIGNÁLU";
        if (fpga_meas_err_ch(m, ch))                    return "chyba měření (dt = 0)";
    }
    if (fpga_meas_freq_ch(m, ch) == 0u)                 return "BEZ SIGNÁLU";
    *present = 1;
    return "OK";
}

/* ── Kanalova matematika A+B / A-B / A/B ────────────────────────────────────
 * 🔴 PROC vic nez jen rozdil: u dvou symetrickych vstupu je kazda z operaci na
 * neco jina — **A-B** je test shody (pri spolecnem signalu z kalibracniho rele
 * musi vyjit PRESNE nula, takze je to nejlevnejsi kontrola cele datove cesty
 * obou kanalu), **A/B** odhali celociselny nebo racionalni pomer (deleny signal,
 * harmonicka) nezavisle na absolutni hodnote, a **A+B** je proste soucet.
 *
 * ⚠️ VZDY S JEDNOTKOU. Soucet i rozdil jsou kmitocty -> "Hz"; pomer je
 * BEZROZMERNY, takze za nim jednotka byt NESMI (dopsat tam "Hz" by byla chyba,
 * ne kosmetika). Do 2026-09-01 se rozdil kreslil jako holé cislo bez jednotky.
 *
 * ⚠️ Pocita se z `x100000` (LSB = 10 uHz) celociselne, ne z naformatovanych
 * retezcu. Pomer az v double — jinak by celociselne deleni dalo vzdy 1. */
#define DC_OP_N 3
static const char *DC_OP_L[DC_OP_N] = { "A+B", "A-B", "A/B" };
static uint8_t s_dc_op = 1;          /* vychozi A-B = test shody kanalu */

/* Tlacitka volby operace ve footeru (pred BACK_RECT x=650).
 * ⚠️ Sirka 130 a rozestup 10 -> kazde je nad projektovym minimem dotykoveho
 * cile 60 px. Jdou pres `ui_button_render`, takze se samy zapisou do registru
 * zameritelnych tlacitek -> encoder je obslouzi bez dalsiho kodu. */
static const prim_rect_t DC_OP_RECT[DC_OP_N] = {
    { 18, 417, 130, 61 }, { 158, 417, 130, 61 }, { 298, 417, 130, 61 },
};

static void dualch_ops_draw(void)
{
    for (int i = 0; i < DC_OP_N; i++) {
        ui_button_t b = {.rect = DC_OP_RECT[i],
                         .variant = (i == (int)s_dc_op) ? UI_BUTTON_ACTIVE : UI_BUTTON_NORMAL,
                         .label = DC_OP_L[i]};
        ui_button_render(&b);
    }
}

/* Naformatuje vysledek zvolene operace VCETNE jednotky do `out`. */
static void dualch_result_text(char *out, size_t n, int64_t a, int64_t b, int seen)
{
    if (!seen) { snprintf(out, n, "%s: --", DC_OP_L[s_dc_op]); return; }
    char v[32];
    if (s_dc_op == 0) {                       /* A+B [Hz] */
        fpga_freq_format_val((uint64_t)(a + b), v, sizeof v);   /* pripoji "Hz" sam */
        snprintf(out, n, "A+B: %s", v);
    } else if (s_dc_op == 1) {                /* A-B [Hz] */
        fmt_sdec(v, sizeof v, (double)(a - b) / 100000.0, 5);
        snprintf(out, n, "A-B: %s Hz", v);
    } else {                                  /* A/B [-] (bezrozmerne) */
        if (b == 0) { snprintf(out, n, "A/B: --"); return; }
        fmt_sdec(v, sizeof v, (double)a / (double)b, 5);
        snprintf(out, n, "A/B: %s", v);
    }
}

/* Vysledek na PRAVE strane stavoveho radku karty CH B. */
static void dualch_result(int64_t a_x100000, int64_t b_x100000, int seen)
{
    char t[40];
    dualch_result_text(t, sizeof t, a_x100000, b_x100000, seen);
    prim_fill_rect((prim_rect_t){DUALCH_DX, (int16_t)(DUALCH_CB_Y + 142), DUALCH_DW, 28},
                   UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    /* Zelene, kdyz operace potvrzuje shodu kanalu (A-B == 0, resp. A/B == 1);
     * jinak akcent. Bez mereni sede. */
    int match = (s_dc_op == 1) ? (a_x100000 == b_x100000)
              : (s_dc_op == 2) ? (a_x100000 == b_x100000 && b_x100000 != 0) : 0;
    prim_color_t c = (!seen) ? UI_COLOR_INK_3 : (match ? UI_COLOR_OK : UI_COLOR_ACC);
    prim_draw_text((prim_point_t){(int16_t)(DUALCH_DX + DUALCH_DW), (int16_t)(DUALCH_CB_Y + 162)},
                   t, &ui_font_mono_18, c, PRIM_ALIGN_RIGHT);
}

static void app_gpsdo_render_dualch(void)
{
    int first = window_first(46);
    static char c_fa[40], c_fb[40], c_rf[16], c_sa[36], c_sb[36], c_dl[40];
    static char c_in[2][100], c_hd[2][56];   /* U25: UTF-8 diakritika = 2 B na znak */
    if (first) {
        view_set(46);
        window_chrome("DVOJKANÁL", WIN_TITLE_Y);
        ui_card_t a = {.rect = {DG_LX, DUALCH_CA_Y, 764, DUALCH_CH}, .header_label = "CH A"};
        ui_card_t b = {.rect = {DG_LX, DUALCH_CB_Y, 764, DUALCH_CH}, .header_label = "CH B"};
        ui_card_render_chrome(&a);
        ui_card_render_chrome(&b);
        dualch_ops_draw();
        c_fa[0] = c_fb[0] = c_rf[0] = c_sa[0] = c_sb[0] = c_dl[0] = '\0';
        c_in[0][0] = c_in[1][0] = c_hd[0][0] = c_hd[1][0] = '\0';
    }
    fpga_meas_t m;
    int seen = fpga_freq_get_last(&m) ? 1 : 0;
    int drew = 0;
    /* v0.44.5 (STATUS #361): vybrany kanal bez signalu -> mereni stoji, ale druhy kanal se meri dal: jeho samostatne
     * okno (v3) se dosadi do SEKUNDARNIHO slotu lokalni kopie ramce. Jen pro toto okno; statistika ani datalog ho nevidi.
     * Bez jedineho mereni od startu (signal jen na druhem kanalu) se kopie slozi z nuly. */
    int sec_live = 0;
    {
        fpga_v3_sec_t sc;
        if (fpga_freq_v3_sec(&sc) && fpga_freq_link_ok()
            && (!seen || (m.error_flags & FPGA_ERR_SIGNAL_LOST))) {
            if (!seen) {
                memset(&m, 0, sizeof m);
                m.error_flags = FPGA_ERR_SIGNAL_LOST;
                seen = 1;
            }
            m.caps |= FPGA_CAP_CHAN;                 /* prirazeni slotu podle vybraneho kanalu okna */
            m.channel_id     = sc.prim;
            m.freq16_x100000 = sc.x100000;
            m.edges_b        = (uint32_t)sc.edges;
            m.dt_b_ps        = sc.dt_ps;
            m.status2       &= (uint8_t)~FPGA_ST2_DIV16_ERR;
            sec_live = 1;
        }
    }

    /* Kmitocty obou kanalu (zmenovy klic = naformatovany retezec). */
    char s[40];
    /* ABSOLUTNI kanaly (FW >= 0x041E: primarni slot ramce = kanal vybrany tlacitkem CHAN). */
    const uint64_t fa = seen ? fpga_meas_freq_ch(&m, 0) : 0u, fb = seen ? fpga_meas_freq_ch(&m, 1) : 0u;
    /* Stav KAZDEHO kanalu zvlast: kanal bez signalu ukaze "--" (seda), ne nulu ani stare cislo. */
    const char *st[2];
    int pres[2];
    st[0] = dualch_status(seen, &m, 0, sec_live, &pres[0]);
    st[1] = dualch_status(seen, &m, 1, sec_live, &pres[1]);
    if (pres[0]) fpga_freq_format_val(fa, s, sizeof s); else snprintf(s, sizeof s, "--");
    if (first || dchg(c_fa, sizeof c_fa, s)) {
        dualch_freq(DUALCH_CA_Y, fa, pres[0]); drew = 1;
    }
    if (pres[1]) fpga_freq_format_val(fb, s, sizeof s); else snprintf(s, sizeof s, "--");
    if (first || dchg(c_fb, sizeof c_fb, s)) {
        dualch_freq(DUALCH_CB_Y, fb, pres[1]); drew = 1;
    }

    /* RF uroven — spolecna (jeden AD8307), bar v obou kartach. */
    /* F-0165: jediny prevod + politika „nevim". Drive se pri NEPLATNEM senzoru
     * dosadilo `mv = 0`, takze se zobrazil samotny intercept (-84 dBm), jako by
     * byl zmereny — stejna trida jako tise dosazena strmost. Ted NaN -> „--".
     * 🔴 2026-10-02: AD8307 na teto desce neni (RF_LEVEL_HW_PRESENT, calib.h) —
     * karta trvale ukazuje „--", protoze AIN1 je VBUS, ne AD8307 vystup. */
    float dbm = NAN;
    if (RF_LEVEL_HW_PRESENT && g_sensors[SENS_ADS1].valid)
        (void)mp_ad8307_dbm(g_sensors[SENS_ADS1].last, g_calib.ad8307_slope_mv_db,
                            g_calib.ad8307_intercept_dbm, &dbm);
    /* ⚠️ Zdrojovy buffer MUSI byt >= cache: `dchg` dela `strncpy(cache, now, n-1)`,
     * takze z `now` smi cist az `sizeof(cache)-1` B. Vazba pres `sizeof c_rf`
     * drzi invariant sama (nalezeno auditem 2026-08-30, GCC -fanalyzer). */
    char rf[sizeof c_rf];
    fmt_fixed(rf, sizeof rf, dbm, 1);
    if (first || dchg(c_rf, sizeof c_rf, rf)) {
        dualch_bar(DUALCH_CA_Y + 102, dbm);
        dualch_bar(DUALCH_CB_Y + 102, dbm);
        drew = 1;
    }

    /* Sloupec doplnujicich udaju vpravo od kmitoctu + "hlavni cislo" v hlavicce (2026-11-06). */
    fpga_v3_info_t vi;
    fpga_freq_v3_info(&vi);
    const double relres = card_relres();
    for (int ch = 0; ch < 2; ch++) {
        const int16_t cy = (ch == 0) ? DUALCH_CA_Y : DUALCH_CB_Y;
        const int ok = pres[ch];
        /* ⚠️ Zdrojove buffery MUSI byt >= cache (`dchg` cte az sizeof(cache)-1 B, audit 2026-08-30). */
        char ln[3][32], key[sizeof c_in[0]];      /* 3 x 31 + 2 < 100: klic se neorizne */
        dualch_info_text(ln, sizeof ln[0], &m, ch, ok, &vi);
        snprintf(key, sizeof key, "%s|%s|%s", ln[0], ln[1], ln[2]);
        if (first || dchg(c_in[ch], sizeof c_in[ch], key)) {
            prim_fill_rect((prim_rect_t){DUALCH_IX, (int16_t)(cy + 33), DUALCH_IW, 60},
                           UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
            for (int i = 0; i < 3; i++)
                prim_draw_text((prim_point_t){DUALCH_IX, (int16_t)(cy + 50 + 19 * i)}, ln[i], &ui_font_mono_16,
                               (i == 0) ? UI_COLOR_INK_2 : UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
            drew = 1;
        }
        /* Hlavicka vpravo: kanal v PRIMARNIM slotu ramce zene hlavni cislo, statistiku i datalog; jen pro nej
         * plati podlaha rozliseni `card_relres` (regrese/dvoubodova z primarniho okna). Druhy kanal: prazdno. */
        char h[sizeof c_hd[0]] = "";
        if (seen && fpga_freq_link_ok() && ((ch != 0) == (fpga_meas_chb_primary(&m) != 0))) {
            char rb[20] = "";
            if (ok && relres > 0.0) fmt_sci_ppb(relres, rb, sizeof rb);
            if (rb[0]) snprintf(h, sizeof h, "hlavní číslo, rozlišení %s", rb);
            else       snprintf(h, sizeof h, "hlavní číslo");
        }
        if (first || dchg(c_hd[ch], sizeof c_hd[ch], h)) {
            prim_fill_rect((prim_rect_t){DUALCH_DX, (int16_t)(cy + 6), DUALCH_DW, 26},
                           UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
            prim_draw_text((prim_point_t){(int16_t)(DUALCH_DX + DUALCH_DW), (int16_t)(cy + 25)}, h,
                           &ui_font_sans_16, UI_COLOR_ACC, PRIM_ALIGN_RIGHT);
            drew = 1;
        }
    }

    /* Stavovy radek kazdeho kanalu zvlast (CH A i CH B maji vlastni chybovy bit). */
    for (int ch = 0; ch < 2; ch++) {
        char *cache = (ch == 0) ? c_sa : c_sb;
        /* ⚠️ `dchg` cte ze zdroje az sizeof(cache)-1 B: zdroj je retezcovy literal kratsi -> kopie do bufferu. */
        char sb[sizeof c_sa];
        snprintf(sb, sizeof sb, "%s", st[ch]);
        if (!first && !dchg(cache, sizeof c_sa, sb)) continue;
        if (first) dchg(cache, sizeof c_sa, sb);
        int16_t cy = (ch == 0) ? DUALCH_CA_Y : DUALCH_CB_Y;
        /* ⚠️ Jen LEVA cast radku — prava patri rozdilu A-B (vlastni zmenovy klic,
         * takze se clear obdelniky NESMI prekryvat, jinak si navzajem mazou text). */
        prim_fill_rect((prim_rect_t){DUALCH_CX, (int16_t)(cy + 142), DUALCH_ST_W, 28},
                       UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        prim_draw_text((prim_point_t){DUALCH_CX, (int16_t)(cy + 162)}, sb, &ui_font_mono_18,
                       pres[ch] ? UI_COLOR_OK : UI_COLOR_BAD, PRIM_ALIGN_LEFT);
        drew = 1;
    }

    /* Vysledek zvolene operace (vlastni zmenovy klic — retezec nese i NAZEV
     * operace, takze prepnuti tlacitka prekresleni vyvola samo). */
    /* Jen kdyz meri OBA kanaly — s jednim bez signalu by A-B ukazalo cely kmitocet druheho. */
    { char d[sizeof c_dl];
      const int both = pres[0] && pres[1];
      dualch_result_text(d, sizeof d, (int64_t)fa, (int64_t)fb, both);
      if (first || dchg(c_dl, sizeof c_dl, d)) {
          dualch_result((int64_t)fa, (int64_t)fb, both);
          drew = 1;
      } }
    if (drew) present_now();
}

/* ── Odchylka xN (s_view=47): merac kmitoctove odchylky s nasobenim chyby ─────
 * Zpusob ADRET 4110: df = f - f0, zobraz df*N (N volitelne x1..x1e6), aby byla
 * ppb-uroven citelna v Hz. Vedle toho df v ppb a ppm. NUL nastavi f0 = aktualni f
 * (nulovani jako u Adretu). Cista SW funkce nad screen_main_freq_hz(). */
static double s_dm_nom  = 0.0;        /* referencni f0 [Hz] */
static int    s_dm_mul_i = 3;         /* index do DM_MUL */
static const double DM_MUL[7] = { 1, 10, 100, 1e3, 1e4, 1e5, 1e6 };
static const char  *DM_MUL_L[7] = { "x1", "x10", "x100", "x1k", "x10k", "x100k", "x1M" };
static const prim_rect_t DM_MUL_RECT = { 18, 417, 200, 61 };   /* cyklus nasobku */
static const prim_rect_t DM_NUL_RECT = { 236, 417, 160, 61 };  /* f0 := aktualni f */
static const prim_rect_t DM_ADRET_RECT = { 408, 417, 200, 61 };  /* -> ADRET: faze normalu (s_view=54) */

/* ── Zero-center pas odchylky (okno ODCHYLKA xN) ────────────────────────────
 * 🔴 Styl analogoveho meridla ADRET 4110, kvuli kteremu okno vzniklo: cislo rekne
 * KOLIK, rucka rekne KTERYM SMEREM a JAK BLIZKO nule — a to je pri dolazovani
 * oscilatoru to, na co se clovek diva.
 *
 * ⚠️ **Stupnice je POPSANA** (`FS +/- ...` vpravo). Nepopsana stupnice na meridle
 * je horsi nez zadna — nedalo by se poznat, jestli vychylka o pul dilku znamena
 * mHz nebo kHz. Rozsah je dekadicky (nejblizsi vyssi mocnina 10), takze se meni
 * skokem a da se cist.
 * ⚠️ Rozsah se pocita SMYCKOU nasobeni, ne `log10` — projekt se float knihovne
 * vyhyba a mocnina 10 se stejne musi trefit presne. */
static const char *DM_FS_L[10] = { "1", "10", "100", "1k", "10k", "100k",
                                   "1M", "10M", "100M", "1G" };
#define DM_BAR_Y   204
static const prim_rect_t DM_BAR_CLR = { DG_LLBL, 200, 740, 22 };
static const prim_rect_t DM_BAR_TR  = { DG_LLBL, DM_BAR_Y, 560, 14 };

static void dm_zero_bar(double dm)
{
    prim_fill_rect(DM_BAR_CLR, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_fill_rect_rounded(DM_BAR_TR, 3, UI_COLOR_INK_5, PRIM_BLEND_OVER);

    double a = (dm < 0.0) ? -dm : dm;
    int e = 0;
    double fs = 1.0;
    while (fs < a && e < 9) { fs *= 10.0; e++; }

    int16_t cx = (int16_t)(DM_BAR_TR.x + DM_BAR_TR.w / 2);
    /* Stred + ctvrtinove dilky (jen orientacni, hodnotu nese `FS`). */
    for (int i = -2; i <= 2; i++) {
        int16_t x = (int16_t)(cx + i * (DM_BAR_TR.w / 4));
        int16_t h = (i == 0) ? (int16_t)(DM_BAR_TR.h + 6) : (int16_t)(DM_BAR_TR.h + 2);
        prim_fill_rect((prim_rect_t){(int16_t)(x - 1), (int16_t)(DM_BAR_TR.y - (h - DM_BAR_TR.h) / 2),
                                     2, h},
                       (i == 0) ? UI_COLOR_INK_3 : UI_COLOR_INK_5, PRIM_BLEND_OVER);
    }
    /* Rucka. Nula = zelena (na miste), jinak barva podle znamenka — shodne
     * s barvou velkeho cisla nad tim, aby se to cetlo jako jedna informace. */
    double p = (fs > 0.0) ? (dm / fs) : 0.0;
    if (p < -1.0) p = -1.0;
    if (p >  1.0) p =  1.0;
    int16_t nx = (int16_t)(cx + (int16_t)(p * (double)(DM_BAR_TR.w / 2 - 3)));
    prim_color_t nc = (dm == 0.0) ? UI_COLOR_OK : (dm > 0.0 ? UI_COLOR_ACC : UI_COLOR_VIOLET);
    prim_fill_rect((prim_rect_t){(int16_t)(nx - 2), (int16_t)(DM_BAR_TR.y - 3), 5,
                                 (int16_t)(DM_BAR_TR.h + 6)}, nc, PRIM_BLEND_OVER);

    char t[24];
    snprintf(t, sizeof t, "FS +/-%s Hz", DM_FS_L[e]);
    prim_draw_text((prim_point_t){768, (int16_t)(DM_BAR_Y + 13)}, t,
                   &ui_font_mono_16, UI_COLOR_INK_3, PRIM_ALIGN_RIGHT);
}

static void app_gpsdo_render_devmult(void)
{
    int first = window_first(47);
    static char c_big[40], c_raw[40], c_ppb[40], c_ppm[40], c_nom[40], c_mul[8];
    if (first) {
        view_set(47);
        if (s_dm_nom <= 0.0) {
            double n = screen_main_freq_nominal();
            s_dm_nom = (n > 0.0) ? n : screen_main_freq_hz();
        }
        window_chrome("ODCHYLKA  x N", WIN_TITLE_Y);
        ui_card_t c = {.rect = DG_CARD_FULL_B, .header_label = "Kmitočtová odchylka s násobením chyby (ADRET 4110)"};
        ui_card_render_chrome(&c);
        /* ⚠️ Radky posunuty na 236/272/308/344 (bylo 250..358): `kv_row_live` cisti
         * box `baseline-22 .. +8`, takze radek na 358 sahal na 366 = 4 px ZA dolni
         * hranu karty (DG_CARD_FULL_B konci na 362) a premaloval jeji ramecek.
         * U04 (revize UI 2026-11-26): popisky kresli jen kv_row_live nize; drivejsi dlabel() je kreslil podruhe
         * jinym fontem na jine x -> dve prekryte kresby ("df(Hłz):"). */
        ui_button_t mb = {.rect = DM_MUL_RECT, .variant = UI_BUTTON_NORMAL, .label = DM_MUL_L[s_dm_mul_i]};
        ui_button_t nb = {.rect = DM_NUL_RECT, .variant = UI_BUTTON_NORMAL, .label = "NUL f0"};
        ui_button_t ab = {.rect = DM_ADRET_RECT, .variant = UI_BUTTON_NORMAL, .label = "FÁZE >"};
        ui_button_render(&mb);
        ui_button_render(&nb);
        ui_button_render(&ab);
        c_big[0]=c_raw[0]=c_ppb[0]=c_ppm[0]=c_nom[0]=c_mul[0]='\0';
    }
    double f  = screen_main_freq_hz();
    double f0 = (s_dm_nom > 0.0) ? s_dm_nom : f;
    double df = f - f0;
    double dm = df * DM_MUL[s_dm_mul_i];
    int drew = 0;
    char b[40];

    /* Velke cislo: df * N se znamenkem, jednotka zvlast — TATAZ typografie jako
     * hlavni obrazovka (`card_freq_draw`).
     * ⚠️ Font: `mono_30` (charset `0123456789,.+-`), NE `mono_52` — ten je
     * subsetovany na same cislice (fade_font headline), takze znamenko, tecka
     * ani "Hz" by se NEVYKRESLILY. "Hz" nema ani mono_30 -> mensi `sans_18`.
     * ⚠️ Nasobenim N se rozliseni zvetsuje SE STEJNYM cinitelem — proto se
     * `res` pocita pro `df*N`, ne pro `df`. Bez toho by pri x1M vypadalo
     * duveryhodne cislo, ktere je cele pod rozlisenim hradla. */
    fmt_sdec(b, sizeof b, dm, 3);
    if (first || dchg(c_big, sizeof c_big, b)) {
        prim_fill_rect((prim_rect_t){DG_LLBL, 120, 720, 80}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        prim_color_t bc = (df == 0.0) ? UI_COLOR_INK_3 : (df > 0.0 ? UI_COLOR_ACC : UI_COLOR_VIOLET);
        int unc = card_uncert_digits(f * DM_MUL[s_dm_mul_i], 3);
        card_freq_draw(DG_LLBL, 180, b, unc, bc, "Hz");
        dm_zero_bar(dm);
        drew = 1;
    }
    fmt_sdec(b, sizeof b, df, 5);
    if (first || dchg(c_raw, sizeof c_raw, b)) { kv_row_live(244, "df (Hz):", b, UI_COLOR_INK_2, first); drew = 1; }
    fmt_sdec(b, sizeof b, (f0 > 0.0) ? df / f0 * 1e9 : 0.0, 1);   /* ppb jen na desetiny */
    if (first || dchg(c_ppb, sizeof c_ppb, b)) { kv_row_live(280, "ppb:", b, UI_COLOR_INK_2, first); drew = 1; }
    { double ppm = (f0 > 0.0) ? df / f0 * 1e6 : 0.0;               /* ppm az od 1 ppm, pod tim jen ppb vyse */
      if (ppm < 1.0 && ppm > -1.0) snprintf(b, sizeof b, "pod 1 ppm - viz ppb");
      else fmt_sdec(b, sizeof b, ppm, 3); }
    if (first || dchg(c_ppm, sizeof c_ppm, b)) { kv_row_live(316, "ppm:", b, UI_COLOR_INK_2, first); drew = 1; }
    { char nb[sizeof c_nom]; fmt_hz(f0, nb, sizeof nb);   /* >= cache, viz dchg */
      if (first || dchg(c_nom, sizeof c_nom, nb)) { kv_row_live(352, "f0 (Hz):", nb, UI_COLOR_INK_3, first); drew = 1; } }
    if (first || dchg(c_mul, sizeof c_mul, DM_MUL_L[s_dm_mul_i])) {
        prim_fill_rect(DM_MUL_RECT, UI_COLOR_BG_0, PRIM_BLEND_REPLACE);
        ui_button_t mb = {.rect = DM_MUL_RECT, .variant = UI_BUTTON_NORMAL, .label = DM_MUL_L[s_dm_mul_i]};
        ui_button_render(&mb);
        drew = 1;
    }
    if (drew) present_now();
}

/* ── UDALOSTI (s_view=55, v0.45.23): jednorazove deje z hran casovanych ve FPGA (protokol v3) ──────────────────────────────
 * Tri rezimy (tlacitko rezim): INTERVAL A-B (start = hrana A, stop = prvni hrana B po ni), SIRKA PULZU A (B = pin A
 * invertovany; kanal B mezitim neměri svuj vstup), KALIBRACE ZPOZDENI (B = pin A, ZPOZDENI B-A tychz hran).
 * Odecet zpozdeni (viz fpga_freq.h): sirka pulzu = ulozene zpozdeni B-A z kalibrace (stejne cesty), interval A-B = nula
 * nastavena pri tomtez signalu na obou vstupech (rozbocovac) -- kalibrace B = pin A pro dva ruzne piny NEPLATI.
 * Okno drzi parovani FPGA jen dokud je otevrene; po odchodu se vrati podle funkce hlavni obrazovky (app_gpsdo_tick).
 * ⚠️ Statistika je od posledniho vynulovani (VYNUL. / zmena rezimu), ne okno poslednich 64 jako na hlavni obrazovce. */
static uint8_t s_ev_mode;            /* 0 INTERVAL A-B, 1 SIRKA PULZU A, 2 KALIBRACE ZPOZDENI */
static uint8_t s_ev_win;             /* 1 = okno drzi parovani FPGA */
static const prim_rect_t EV_MODE_RECT = {  18, 417, 190, 61 };
static const prim_rect_t EV_RST_RECT  = { 218, 417, 140, 61 };
static const prim_rect_t EV_ACT_RECT  = { 368, 417, 270, 61 };
static const char *const EV_MODE_L[3] = { "INTERVAL A-B", "ŠÍŘKA PULZU", "KAL. ZPOŽDĚNÍ" };
static const uint8_t EV_PAIR[3] = { FPGA_EVP_AB, FPGA_EVP_PW, FPGA_EVP_SKEW };

/* Parovani, ktere ma bezet podle funkce hlavni obrazovky (po odchodu z okna). */
static uint8_t ev_pair_for_fx(void)
{
    const int fx = screen_main_mode();
    if (fx == SM_FX_TI || fx == SM_FX_PHASE) return FPGA_EVP_AB;
    if (fx == SM_FX_PW || fx == SM_FX_DUTY)  return FPGA_EVP_PW;
    return FPGA_EVP_OFF;
}

/* cas [ps] -> "+39.067 ns" (jednotka podle velikosti, pevny pocet desetin; bez %f) */
static void ev_time_str(char *b, size_t n, double ps)
{
    const double a = (ps < 0.0) ? -ps : ps;
    double sc = 1.0; const char *u = "ps"; int dec = 1;
    if      (a >= 1e12) { sc = 1e12; u = "s";  dec = 5; }
    else if (a >= 1e9)  { sc = 1e9;  u = "ms"; dec = 4; }
    else if (a >= 1e6)  { sc = 1e6;  u = "us"; dec = 3; }
    else if (a >= 1e3)  { sc = 1e3;  u = "ns"; dec = 3; }
    char t[24];
    fmt_sdec(t, sizeof t, ps / sc, dec);
    snprintf(b, n, "%s %s", t, u);
}

/* Totez pro smerodatnou odchylku: bez znamenka (U13 revize UI 2026-11-26: "sigma jednoho: +1.938 ns"). */
static void ev_sd_str(char *b, size_t n, double ps)
{
    const double a = (ps < 0.0) ? -ps : ps;
    double sc = 1.0; const char *u = "ps"; int dec = 1;
    if      (a >= 1e12) { sc = 1e12; u = "s";  dec = 5; }
    else if (a >= 1e9)  { sc = 1e9;  u = "ms"; dec = 4; }
    else if (a >= 1e6)  { sc = 1e6;  u = "us"; dec = 3; }
    else if (a >= 1e3)  { sc = 1e3;  u = "ns"; dec = 3; }
    char t[24];
    fmt_dec_u(t, sizeof t, a / sc, dec);
    snprintf(b, n, "%s %s", t, u);
}

/* velke cislo: hodnota s jednotkou casu, desetin tolik, aby posledni platna cislice byla nad nejistotou a za ni nejvys dve
 * nejiste (jako hlavni cislo); @return pocet nejistych cislic pro card_freq_draw */
static int ev_big_str(char *num, size_t n, const char **unit, double ps, double u_ps)
{
    const double a = (ps < 0.0) ? -ps : ps;
    double sc = 1.0; const char *u = "ps";
    if      (a >= 1e12) { sc = 1e12; u = "s";  }
    else if (a >= 1e9)  { sc = 1e9;  u = "ms"; }
    else if (a >= 1e6)  { sc = 1e6;  u = "us"; }
    else if (a >= 1e3)  { sc = 1e3;  u = "ns"; }
    const double res = u_ps / sc;
    int dec = 0;
    if (res > 0.0) { for (double pv = 1.0; pv > res / 10.0 && dec < 5; pv *= 0.1) dec++; } else dec = 3;
    fmt_sdec(num, n, ps / sc, dec);
    *unit = u;
    return (dec >= 2) ? 2 : dec;
}

static void app_gpsdo_render_events(void)
{
    int first = window_first(55);
    static char c_big[64], c_inf[64], c_sd[64], c_n[64], c_mm[64], c_cor[64], c_mode[20], c_act[20];
    if (first) {
        view_set(55);
        if (!s_ev_win) { s_ev_win = 1u; fpga_freq_ev_pair_req(EV_PAIR[s_ev_mode]); }
        window_chrome("UDÁLOSTI", WIN_TITLE_Y);
        ui_card_t c = {.rect = DG_CARD_FULL_B, .header_label = "Jednorázové deje: hrany časované ve FPGA (protokol v3)"};
        ui_card_render_chrome(&c);
        c_big[0] = c_inf[0] = c_sd[0] = c_n[0] = c_mm[0] = c_cor[0] = c_mode[0] = c_act[0] = '\0';
        ui_button_t rb = {.rect = EV_RST_RECT, .variant = UI_BUTTON_NORMAL, .label = "VYNUL."};
        ui_button_render(&rb);
    }
    fpga_ev_info_t ei;
    fpga_freq_ev_info(&ei);
    const int m = s_ev_mode;
    const int rc = fpga_freq_ev_pair_rc();
    const uint8_t pr = fpga_freq_proto();
    double mean, sd, mn, mx; uint32_t n;
    if (m == 2) { n = ei.sk_n; mean = ei.sk_mean; sd = ei.sk_sd; mn = ei.sk_min; mx = ei.sk_max; }
    else        { n = ei.ab_n; mean = ei.ab_mean; sd = ei.ab_sd; mn = ei.ab_min; mx = ei.ab_max; }
    double corr = 0.0, csd = 0.0; uint32_t cn = 0u;
    int cok = 0;
    if (m == 1)      cok = fpga_freq_pw_skew(&corr, &csd, &cn);
    else if (m == 0) cok = fpga_freq_ti_offset(&corr);
    else             cok = fpga_freq_pw_skew(&corr, &csd, &cn);

    char b[64], info[64];
    const char *why = NULL;
    if (pr != 3u && pr != 0u)  why = "jen protokol v3 (FPGA FW 0x05xx)";
    else if (rc == 127)        why = "čeká na nastavení FPGA";
    else if (rc == -2)         why = "jen protokol v3 (FPGA FW 0x05xx)";
    else if (rc == -1)         why = "FPGA FW bez párování (CAPS bit20)";
    else if (rc == 0)          why = "SET_CONFIG do FPGA selhal";
    else if (n == 0u)          why = (m == 1) ? "žádný pulz na A" : (m == 2 ? "žádný signál na A (kalibrace B = pin A)" : "žádný par A->B (signál A i B?)");
    if (why) snprintf(info, sizeof info, "%s", why);
    else snprintf(info, sizeof info, "%s%s", ei.sim ? "EMULATOR  " : "", (m == 2) ? "zpoždění B-A stejné hrany" : (m == 1 ? "šířka pulzu = stop (B inv.) - start (A)" : "interval start A -> stop B"));
    int drew = 0;

    /* velke cislo */
    if (n > 0u && !why) {
        const double u = ((n > 1u) ? sd / sqrt((double)n) : sd);
        const double fl = screen_main_tdc_ps() * 1.41421356 / sqrt((double)n);
        const char *unit; char num[40];
        const int unc = ev_big_str(num, sizeof num, &unit, mean - (m == 2 ? 0.0 : corr), (u > fl) ? u : fl);
        snprintf(b, sizeof b, "%s %s %d", num, unit, unc);
        if (first || dchg(c_big, sizeof c_big, b)) {
            prim_fill_rect((prim_rect_t){DG_LLBL, 120, 720, 80}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
            card_freq_draw(DG_LLBL, 180, num, unc, UI_COLOR_ACC, unit);
            drew = 1;
        }
    } else if (first || dchg(c_big, sizeof c_big, "--")) {
        prim_fill_rect((prim_rect_t){DG_LLBL, 120, 720, 80}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        /* F-0300: mono_25 (velka pismena a mezera); mono_30 ma jen 0-9 , . + - a text by byl neviditelny (FONTY +7) */
        prim_draw_text((prim_point_t){DG_LLBL, 180}, "BEZ DAT", &ui_font_mono_25, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
        drew = 1;
    }
    if (first || dchg(c_inf, sizeof c_inf, info)) {
        prim_fill_rect((prim_rect_t){DG_LLBL, 198, 740, 22}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        prim_draw_text((prim_point_t){DG_LLBL, 214}, info, &ui_font_sans_16, why ? UI_COLOR_WARN : UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        drew = 1;
    }
    if (n > 0u) ev_sd_str(b, sizeof b, sd); else snprintf(b, sizeof b, "--");
    if (first || dchg(c_sd, sizeof c_sd, b)) { kv_row_live(244, "sigma jednoho:", b, UI_COLOR_INK_2, first); drew = 1; }
    snprintf(b, sizeof b, "%lu / %lu", (unsigned long)n, (unsigned long)ei.ab_lost);
    if (first || dchg(c_n, sizeof c_n, b)) { kv_row_live(280, "n / zahozeno startu:", b, UI_COLOR_INK_2, first); drew = 1; }
    if (n > 0u) {
        const double k = (m == 2) ? 0.0 : corr;
        char a1[28], a2[28];
        ev_time_str(a1, sizeof a1, mn - k); ev_time_str(a2, sizeof a2, mx - k);
        snprintf(b, sizeof b, "%s / %s", a1, a2);
    } else snprintf(b, sizeof b, "--");
    if (first || dchg(c_mm, sizeof c_mm, b)) { kv_row_live(316, "min / max:", b, UI_COLOR_INK_2, first); drew = 1; }
    prim_color_t ccol = cok ? UI_COLOR_OK : UI_COLOR_INK_3;
    {
        char t[28];
        if (m == 0) {
            if (cok) { ev_time_str(t, sizeof t, corr); snprintf(b, sizeof b, "nula %s odečtena", t); }
            else {
                /* F-0297: co by NULA A-B nastavila (nejblizsi hrana B, fpga_freq_ti_zero_eval) nebo proc ne. Text <= 34 znaku
                 * (kv_row_live, F-0301); sigma bez '+' (ev_time_str ho vynucuje). */
                double zm, zsd; uint32_t zn; char t2[28];
                const int z = fpga_freq_ti_zero_eval(&zm, &zsd, &zn);
                ev_time_str(t2, sizeof t2, zsd);
                if (z == 1) {
                    ev_time_str(t, sizeof t, zm);
                    snprintf(b, sizeof b, "kand. %s, sd %s", t, t2 + (t2[0] == '+'));
                    ccol = UI_COLOR_INK_2;
                } else if (z < 0) {
                    ev_time_str(t, sizeof t, FPGA_TI_ZERO_MAX_SD_PS);
                    snprintf(b, sizeof b, "nelze: sd %s > %s", t2 + (t2[0] == '+'), t + (t[0] == '+'));
                    ccol = UI_COLOR_WARN;
                } else snprintf(b, sizeof b, "žádná (NULA A-B, společný signál)");   /* F-0301: <= 34 znaku (kv_row_live) */
            }
        } else if (m == 1) {
            if (cok) { ev_time_str(t, sizeof t, corr); snprintf(b, sizeof b, "zpoždění B-A %s odečteno", t); }
            else snprintf(b, sizeof b, "BEZ KALIBRACE (KALIBROVAT >)");
        } else {
            if (cok) { ev_time_str(t, sizeof t, corr); snprintf(b, sizeof b, "uloženo %s (%lu vz.)", t, (unsigned long)cn); }
            else snprintf(b, sizeof b, "uloží se po 50 vzorcích");
        }
    }
    if (first || dchg(c_cor, sizeof c_cor, b)) { kv_row_live(352, "korekce:", b, ccol, first); drew = 1; }

    /* tlacitka: popisky podle rezimu a stavu korekce */
    if (first || dchg(c_mode, sizeof c_mode, EV_MODE_L[m])) {
        prim_fill_rect(EV_MODE_RECT, UI_COLOR_BG_0, PRIM_BLEND_REPLACE);
        ui_button_t mb = {.rect = EV_MODE_RECT, .variant = UI_BUTTON_NORMAL, .label = EV_MODE_L[m]};
        ui_button_render(&mb);
        drew = 1;
    }
    const char *al = (m == 0) ? (cok ? "NULA ZRUŠIT" : "NULA A-B") : (m == 1 ? "KALIBROVAT >" : "ZRUŠIT KAL.");
    if (first || dchg(c_act, sizeof c_act, al)) {
        prim_fill_rect(EV_ACT_RECT, UI_COLOR_BG_0, PRIM_BLEND_REPLACE);
        ui_button_t ab = {.rect = EV_ACT_RECT, .variant = UI_BUTTON_NORMAL, .label = al};
        ui_button_render(&ab);
        drew = 1;
    }
    if (drew) present_now();
}

/* ── SPOJITE MERENI (s_view=56, v0.45.23): totalizace bez mrtve doby a stav spojiteho prijmu ──────────────────────────
 * FPGA meri nepretrzite po segmentech 25 ms a kazdy zaznam nese ABSOLUTNI index hran; mezera v prijmu SPI hrany neztraci
 * (rozdil indexu je obsahuje) a STM ji jen spocita. Okno ukazuje totalizaci kanalu A od vynulovani, hrany za sekundu,
 * stav prijmu zaznamu a SDRAM log surovych mereni (~18 h, web /api/raw). */
static const prim_rect_t CT_NUL_RECT = { 18, 417, 200, 61 };
static void ev_u64(char *b, size_t n, uint64_t v)
{
    if (v >= 1000000000ull) snprintf(b, n, "%lu%09lu", (unsigned long)(v / 1000000000ull), (unsigned long)(v % 1000000000ull));
    else                    snprintf(b, n, "%lu", (unsigned long)v);
}

/* U19 (revize UI 2026-11-26): velke cele cislo s teckou po tisicich ("431.196.468.438"), stejne jako kmitocet
 * na hlavni obrazovce; holy retezec 12 cislic se cetl spatne. mono_30 ma tecku v sade znaku. */
static void ev_u64_grp(char *b, size_t n, uint64_t v)
{
    char d[24];
    ev_u64(d, sizeof d, v);
    const int L = (int)strlen(d);
    size_t o = 0;
    for (int i = 0; i < L && o + 1 < n; i++) {
        if (i > 0 && ((L - i) % 3) == 0 && o + 2 < n) b[o++] = '.';
        b[o++] = d[i];
    }
    b[o] = '\0';
}

static void app_gpsdo_render_contin(void)
{
    int first = window_first(56);
    static char c_tot[48], c_rate[48], c_rec[64], c_gap[64], c_log[64], c_inf[48];
    static uint64_t p_n; static uint32_t p_ms; static double s_rate; static uint8_t s_rate_ok;
    if (first) {
        view_set(56);
        window_chrome("SPOJITÉ MĚŘENÍ", WIN_TITLE_Y);
        ui_card_t c = {.rect = DG_CARD_FULL_B, .header_label = "Totalizace a příjem bez mrtvé doby (absolutní index hran)"};
        ui_card_render_chrome(&c);
        c_tot[0] = c_rate[0] = c_rec[0] = c_gap[0] = c_log[0] = c_inf[0] = '\0';
        p_ms = 0u; s_rate_ok = 0u;
        ui_button_t nb = {.rect = CT_NUL_RECT, .variant = UI_BUTTON_NORMAL, .label = "NUL totaliz."};
        ui_button_render(&nb);
    }
    static fpga_v3_info_t vi;
    fpga_freq_v3_info(&vi);
    uint64_t tn = 0u; uint32_t rs = 0u;
    const int tok = fpga_freq_v3_total(&tn, &rs);
    const uint8_t pr = fpga_freq_proto();
    char b[64];
    int drew = 0;
    const uint32_t now = HAL_GetTick();
    if (tok) {
        /* U19: okno 2 s (drive 400 ms). Totalizace pribyva po zaznamech (~250 ms), takze v okne 400 ms bylo 1 nebo 2
         * zaznamy navic a odhad kolisal o procenta (134,43 MHz pri 137,12 MHz). */
        if (p_ms != 0u && (uint32_t)(now - p_ms) >= 2000u && tn >= p_n) {
            s_rate = (double)(tn - p_n) * 1000.0 / (double)(now - p_ms); s_rate_ok = 1u;
            p_n = tn; p_ms = now;
        } else if (p_ms == 0u || tn < p_n) { p_n = tn; p_ms = now; s_rate_ok = 0u; }
    } else { p_ms = 0u; s_rate_ok = 0u; }
    /* velke cislo: hrany A od vynulovani (cele cislo) */
    if (tok) ev_u64_grp(b, sizeof b, tn); else snprintf(b, sizeof b, "--");
    if (first || dchg(c_tot, sizeof c_tot, b)) {
        prim_fill_rect((prim_rect_t){DG_LLBL, 120, 720, 80}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        card_freq_draw(DG_LLBL, 180, b, 0, tok ? UI_COLOR_ACC : UI_COLOR_INK_4, tok ? "hran A" : "");
        drew = 1;
    }
    const char *inf = (pr != 3u && pr != 0u) ? "jen protokol v3 (FPGA FW 0x05xx)"
                    : !tok ? "čeká na hrany A od vynulování"
                    : (rs ? "přerušení totalizace (restart FPGA / změna predelicky), navázáno" : "bez přerušení, mezery v příjmu hrany neztrácí");
    if (first || dchg(c_inf, sizeof c_inf, inf)) {
        prim_fill_rect((prim_rect_t){DG_LLBL, 198, 740, 22}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        prim_draw_text((prim_point_t){DG_LLBL, 214}, inf, &ui_font_sans_16, (rs || !tok) ? UI_COLOR_WARN : UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        drew = 1;
    }
    if (s_rate_ok) fmt_hz(s_rate, b, sizeof b); else snprintf(b, sizeof b, "--");
    if (first || dchg(c_rate, sizeof c_rate, b)) { kv_row_live(244, "hran A/s (2 s):", b, UI_COLOR_INK_2, first); drew = 1; }
    /* F-0301: hodnota kv_row_live smi mit nejvys 34 znaku (mazaci box 380 px, mono_18 = 11 px/znak); drive jeden radek
     * "zaznamy / mezery (zmeskano), preruseni" prerostl box od 10 000 zaznamu (~2 min) a jeho konec se nemazal. */
    snprintf(b, sizeof b, "%lu", (unsigned long)vi.recs);
    if (first || dchg(c_rec, sizeof c_rec, b)) { kv_row_live(280, "záznamy:", b, UI_COLOR_INK_2, first); drew = 1; }
    snprintf(b, sizeof b, "%lu (zmeškáno %lu) / %lu", (unsigned long)vi.gaps, (unsigned long)vi.gap_recs, (unsigned long)rs);
    if (first || dchg(c_gap, sizeof c_gap, b)) { kv_row_live(316, "mezery / přerušení:", b, (vi.gaps || rs) ? UI_COLOR_WARN : UI_COLOR_INK_2, first); drew = 1; }
    {
        sdram_log_stat_t ls;
        sdram_log_stat(&ls);
        if (ls.ready) snprintf(b, sizeof b, "%lu / %lu záznamů%s", (unsigned long)ls.count, (unsigned long)ls.capacity,
                               ls.wrapped ? " (kruh)" : "");
        else          snprintf(b, sizeof b, "VYPNUT %.26s", ls.fail);
    }
    if (first || dchg(c_log, sizeof c_log, b)) { kv_row_live(352, "log SDRAM:", b, UI_COLOR_INK_2, first); drew = 1; }
    if (drew) present_now();
}

/* ── AUTOKALIBRACE (s_view=57, v0.45.26): co pristroj overi a zkalibruje sam, na jednom miste ───────────────────────────────
 * Zadani uzivatele 2026-11-17 („extra okno, kde autokalibraci udelam z menu"). Dosud byl AUTO-CAL jen tlacitko v Nastaveni >
 * KALIBRACE s jednoradkovym souhrnem a kalibrace TDC jen UART `tdc cal`.
 *  - samokontrola VREF+, +3V3, +5V, VBAT (autocal_eval): zive 2x/s, hodnota + verdikt; g_autocal se tu nemeni (F-0126);
 *  - SPUSTIT: AUTO-CAL (souhrn pro okno KALIBRACE i UART `autocal`) + kalibrace TDC obou kanalu z ring oscilatoru
 *    (fpga_freq_tdc_cal_req -> FpgaTask, totez co UART `tdc cal`; mereni stoji ~1 s);
 *  - zpozdeni B-A a nula A-B NEJSOU automaticke (signal na A, resp. tentyz signal na A i B): okno ukazuje ulozene hodnoty
 *    a tlacitka otevrou okno UDALOSTI v prislusnem rezimu (ZPET se vrati sem).
 * Radky kv_row_live: hodnota <= 34 znaku (F-0301); prvni radek az na y 116, aby mazaci box nezasahl hlavicku karty. */
static const prim_rect_t AK_RUN_RECT  = {  18, 417, 200, 61 };
static const prim_rect_t AK_DK_RECT   = { 458, 417, 180, 61 };   /* DENIK > (s_view=66) */
static const prim_rect_t AK_WZ_RECT   = { 228, 417, 220, 61 };   /* PRUVODCE > (v0.45.27 nahradil ZPOZDENI > a NULA A-B >) */
static uint8_t  s_ak_req;            /* 1 = SPUSTIT ceka na vysledek kalibrace TDC */
static uint8_t  s_ak_res;            /* posledni SPUSTIT: 0 zadny, 1 hotovo, 2 selhala, 3 bez odezvy, 4 nelze spustit */
static uint32_t s_ak_t0, s_ak_runs0, s_ak_fails0;

static const char *ak_verdict(ac_result_t r)
{
    return (r == AC_PASS) ? "OK" : (r == AC_WARN) ? "WARN" : (r == AC_FAIL) ? "FAIL" : "--";
}
/* index barvy radku: 0 OK, 1 WARN, 2 chyba, 3 nezmereno / neutralni (cast klice dchg -> zmena barvy prekresli radek) */
static uint8_t ak_ci(ac_result_t r)
{
    return (r == AC_PASS) ? 0u : (r == AC_WARN) ? 1u : (r == AC_FAIL) ? 2u : 3u;
}
/* napeti senzoru [mV] -> "2.515 V  OK" (bez %f) */
static void ak_volt(char *b, size_t n, const sensor_stat_t *s, ac_result_t r)
{
    if (!s->samples) { snprintf(b, n, "--"); return; }
    char v[16];
    fmt_fixed(v, sizeof v, s->last / 1000.0f, 3);
    snprintf(b, n, "%s V  %s", v, ak_verdict(r));
}

/* Stav kalibrace TDC pro radek okna (AUTOKALIBRACE i PRUVODCE): z posledniho ramce (bity v2 i pro protokol v3) + prubeh posledniho
 * SPUSTIT / START. Hotovo = pribyl beh STM kalibrace (FW >= 0x0427), nebo po 3 s FPGA nekalibruje a ma obe tabulky; bez odezvy po
 * 15 s. Meni s_ak_req / s_ak_res (vola jen UiTask). b <= 34 znaku (kv_row_live), ci: 0 OK, 1 bezi, 2 chyba, 3 neutralni. */
static void ak_tdc_state(char *b, size_t n, uint8_t *ci)
{
    fpga_meas_t fr;
    const int have = fpga_freq_get_frame(&fr) && fpga_freq_link_ok();
    const uint8_t st = have ? fr.tdc_status : 0u;
    const uint8_t both = (uint8_t)(FPGA_TDC_CAL_A | FPGA_TDC_CAL_B);
    fpga_tdccal_info_t ti;
    fpga_freq_tdccal_info(&ti);
    const uint32_t el = HAL_GetTick() - s_ak_t0;
    const int rc = fpga_freq_tdc_cal_rc();
    if (s_ak_req) {
        if (rc == 0)                               { s_ak_req = 0u; s_ak_res = 4u; }
        else if (rc < 0)                           { s_ak_req = 0u; s_ak_res = 3u; }   /* F-0305: zadost vyprsela v ovladaci */
        else if (rc == 1 && ti.fails != s_ak_fails0) { s_ak_req = 0u; s_ak_res = 2u; }
        else if (rc == 1 && (ti.runs != s_ak_runs0 ||
                             (el > 3000u && !(st & FPGA_TDC_CAL_BUSY) && (st & both) == both))) { s_ak_req = 0u; s_ak_res = 1u; }
        else if (el > 15000u)                      { s_ak_req = 0u; s_ak_res = 3u; }
    }
    if (s_ak_req)               { snprintf(b, n, "%s", (rc == 127) ? "čeká na FPGA" : "BĚŽÍ (měření stojí ~1 s)"); *ci = 1u; }
    else if (s_ak_res == 4u)    { snprintf(b, n, "nelze spustit (emulator?)"); *ci = 2u; }
    else if (s_ak_res == 3u)    { snprintf(b, n, "bez odezvy FPGA"); *ci = 2u; }
    else if (s_ak_res == 2u)    { snprintf(b, n, "SELHALA (chyba %u)", (unsigned)ti.last_err); *ci = 2u; }
    else if (!have)             { snprintf(b, n, "bez spojení s FPGA"); *ci = 3u; }
    else if (st & FPGA_TDC_CAL_BUSY) { snprintf(b, n, "BĚŽÍ"); *ci = 1u; }
    else {
        snprintf(b, n, "%s / %s%s%s", (st & FPGA_TDC_CAL_A) ? "OK" : "NE", (st & FPGA_TDC_CAL_B) ? "OK" : "NE",
                 (st & FPGA_TDC_CAL_FAIL) ? "  SELHALA" : "", (s_ak_res == 1u) ? "  hotovo" : "");
        *ci = ((st & both) == both && !(st & FPGA_TDC_CAL_FAIL)) ? 0u : 2u;
    }
}
/* Spusti kalibraci TDC (zadost pro FpgaTask) a nastavi sledovani prubehu; spolecne pro SPUSTIT i START pruvodce. */
static void ak_tdc_start(void)
{
    fpga_tdccal_info_t ti;
    fpga_freq_tdccal_info(&ti);
    s_ak_runs0 = ti.runs; s_ak_fails0 = ti.fails; s_ak_t0 = HAL_GetTick();
    s_ak_req = 1u; s_ak_res = 0u;
    fpga_freq_tdc_cal_req();
}

static void app_gpsdo_render_autocal(void)
{
    int first = window_first(57);
    static char c_row[8][48];
    if (first) {
        view_set(57);
        window_chrome("AUTOKALIBRACE", WIN_TITLE_Y);
        ui_card_t cd = {.rect = DG_CARD_FULL_B, .header_label = "Co přístroj overi a zkalibruje sam"};
        ui_card_render_chrome(&cd);
        for (int i = 0; i < 8; i++) c_row[i][0] = '\0';
        ui_button_t b1 = {.rect = AK_RUN_RECT,  .variant = UI_BUTTON_NORMAL, .label = "SPUSTIT"};
        ui_button_t b2 = {.rect = AK_WZ_RECT,   .variant = UI_BUTTON_NORMAL, .label = "PRŮVODCE >"};
        ui_button_t b3 = {.rect = AK_DK_RECT,   .variant = UI_BUTTON_NORMAL, .label = "DENÍK >"};
        ui_button_render(&b1);
        ui_button_render(&b2);
        ui_button_render(&b3);
    }
    static const char *const LBL[8] = { "VREF+ (2,5 V):", "+3V3:", "+5V:", "VBAT (baterie RTC):",
                                         "TDC kalibrace A / B:", "koncový bin A / B:", "zpoždění B-A:", "nula intervalu A-B:" };
    char v[8][44];
    uint8_t ci[8];

    /* samokontrola (vlastni kopie, g_autocal beze zmeny) */
    autocal_t ac;
    autocal_eval(&ac);
    ak_volt(v[0], sizeof v[0], &g_sensors[SENS_VDDA], ac.vref);   ci[0] = ak_ci(ac.vref);
    ak_volt(v[1], sizeof v[1], &g_sensors[SENS_ADS2], ac.rail12); ci[1] = ak_ci(ac.rail12);
    ak_volt(v[2], sizeof v[2], &g_sensors[SENS_ADS3], ac.rail5);  ci[2] = ak_ci(ac.rail5);
    if (vbat_missing(&g_sensors[SENS_VBAT])) snprintf(v[3], sizeof v[3], "chybí  %s", ak_verdict(ac.vbat));
    else ak_volt(v[3], sizeof v[3], &g_sensors[SENS_VBAT], ac.vbat);
    ci[3] = ak_ci(ac.vbat);

    ak_tdc_state(v[4], sizeof v[4], &ci[4]);
    fpga_tdccal_info_t ti;
    fpga_freq_tdccal_info(&ti);
    const uint32_t now = HAL_GetTick();
    {
        fpga_tdc_rez_t rz;
        if (fpga_tdc_rez_get(&rz)) {
            /* v0.45.48: sirka koncoveho binu (hrany za koncem retezu) urcuje uroven; rezerva v tapech je jen v `status` */
            if (ti.last_tick) snprintf(v[5], sizeof v[5], "%lu / %lu ps, před %lu s",
                                       (unsigned long)(rz.end_ps10[0] / 10u), (unsigned long)(rz.end_ps10[1] / 10u),
                                       (unsigned long)((now - ti.last_tick) / 1000u));
            else              snprintf(v[5], sizeof v[5], "%lu / %lu ps",
                                       (unsigned long)(rz.end_ps10[0] / 10u), (unsigned long)(rz.end_ps10[1] / 10u));
            const uint8_t lv = (rz.lvl[0] > rz.lvl[1]) ? rz.lvl[0] : rz.lvl[1];
            ci[5] = (lv == FPGA_TDC_REZ_OK) ? 0u : (lv == FPGA_TDC_REZ_POZOR) ? 1u : 2u;
        } else { snprintf(v[5], sizeof v[5], "--"); ci[5] = 3u; }
    }
    {
        double ps, sd; uint32_t n; char t[28];
        if (fpga_freq_pw_skew(&ps, &sd, &n)) { ev_time_str(t, sizeof t, ps); snprintf(v[6], sizeof v[6], "%s (%lu vz.)", t, (unsigned long)n); ci[6] = 0u; }
        else { snprintf(v[6], sizeof v[6], "nezměřeno (PRŮVODCE >)"); ci[6] = 3u; }
        if (fpga_freq_ti_offset(&ps)) { ev_time_str(t, sizeof t, ps); snprintf(v[7], sizeof v[7], "%s", t); ci[7] = 0u; }
        else { snprintf(v[7], sizeof v[7], "nenastavena (PRŮVODCE >)"); ci[7] = 3u; }
    }

    int drew = 0;
    for (int i = 0; i < 8; i++) {
        char key[48];
        snprintf(key, sizeof key, "%c%.43s", (char)('0' + ci[i]), v[i]);   /* %.43s: radek v[] ma 44 B (prekladac to sam nevi) */
        if (first || dchg(c_row[i], sizeof c_row[i], key)) {
            const prim_color_t col = (ci[i] == 0u) ? UI_COLOR_OK : (ci[i] == 1u) ? UI_COLOR_WARN
                                   : (ci[i] == 2u) ? UI_COLOR_BAD : UI_COLOR_INK_3;
            kv_row_live((int16_t)(116 + 34 * i), LBL[i], v[i], col, first);
            drew = 1;
        }
    }
    if (drew) present_now();
}

/* ── PRUVODCE KALIBRACE (s_view=58, v0.45.27): TDC -> zpozdeni B-A -> nula A-B -> shrnuti ─────────────────────────────────────
 * Zadani uzivatele 2026-11-17 („pruvodce pro kalibraci TDC, nuly casu apod."). Vstup: AUTOKALIBRACE > PRUVODCE, ZPET vede zpet.
 * Kazdy krok rika, CO zapojit, START zahaji mereni, a krok se sam vyhodnoti:
 *  1) TDC: kalibrace tabulky obou kanalu z ring oscilatoru (jako `tdc cal`), bez signalu; stav i rezerva retezu;
 *  2) zpozdeni B-A: signal na A, B se privede z pinu A (parovani SKEW); po WZ_SKEW_N vzorcich je zpozdeni ulozene
 *     (fpga_freq_pw_skew) a odecita se u sirky pulzu a stridy;
 *  3) nula A-B: tentyz signal rozbocovacem na A i B (parovani AB); po WZ_NULL_N startech se nula (znamenkova vzdalenost
 *     nejblizsi hrany B, F-0297) ulozi jen pri sigma <= 1 ns (fpga_freq_ti_zero_eval), jinak se ODMITNE s duvodem;
 *  4) shrnuti ulozenych hodnot.
 * Parovani FPGA drzi okno jen dokud je otevrene (app_gpsdo_tick ho po odchodu vrati podle funkce hlavni obrazovky). Hodnoty
 * plati do restartu (nepersistuji se, jako v oknech UDALOSTI). Hodnoty radku <= 34 znaku (kv_row_live, F-0301). */
static const prim_rect_t WZ_START_RECT = {  18, 417, 200, 61 };
static const prim_rect_t WZ_NEXT_RECT  = { 228, 417, 200, 61 };
static const prim_rect_t WZ_PREV_RECT  = { 438, 417, 200, 61 };
#define WZ_SKEW_N   200u         /* vzorku zpozdeni B-A (FPGA vyda ~40/s) */
#define WZ_NULL_N   400u         /* startu pro nulu A-B (FPGA_TI_ZERO_MIN_N = 100 je dolni mez pouziti) */
#define WZ_TMO_MS   25000u       /* bez vzorku do tohoto casu = selhani kroku */
static uint8_t  s_wz_step;       /* 0 TDC, 1 zpozdeni B-A, 2 nula A-B, 3 shrnuti */
static uint8_t  s_wz_run;        /* kroky: 0 ceka na START, 1 bezi, 2 hotovo, 3 selhalo (krok 0 se odvozuje z s_ak_req / s_ak_res) */
static uint8_t  s_wz_pair;       /* 1 = pruvodce drzi parovani FPGA */
static uint32_t s_wz_t0;
static char     s_wz_why[40];    /* duvod selhani kroku 2 / 3 */

static void wz_btn(prim_rect_t r, const char *label, char *cache, int first, int *drew)
{
    char lb[24];
    snprintf(lb, sizeof lb, "%s", label);
    if (first || dchg(cache, 24, lb)) {                   /* cache ma 24 B jako lb (invariant dchg) */
        if (lb[0]) {
            prim_fill_rect(r, UI_COLOR_BG_0, PRIM_BLEND_REPLACE);
            ui_button_t b = {.rect = r, .variant = UI_BUTTON_NORMAL, .label = lb};
            ui_button_render(&b);
        } else {   /* skryte tlacitko: vrat pozadi okna (plna BG_0 vypadla na gradientu jako cerny obdelnik) */
            prim_blit(r, screen_main_bg() + (int32_t)r.y * UI_DIM_SCREEN_W + r.x, UI_DIM_SCREEN_W * (int16_t)sizeof(prim_pixel_t));
        }
        *drew = 1;
    }
}
static prim_color_t wz_col(uint8_t ci)
{
    return (ci == 0u) ? UI_COLOR_OK : (ci == 1u) ? UI_COLOR_WARN : (ci == 2u) ? UI_COLOR_BAD : UI_COLOR_INK_3;
}
/* "+56.0 ps" -> "56.0 ps" (sigma bez vynuceneho '+') */
static void wz_sd(char *b, size_t n, double ps)
{
    char t[28];
    ev_time_str(t, sizeof t, ps);
    snprintf(b, n, "%s", t + (t[0] == '+'));
}

static void app_gpsdo_render_calwiz(void)
{
    int first = window_first(58);
    static char c_a[48], c_b[48], c_c[48], c_s[24], c_n[24], c_p[24];
    static const char *const TIT[4] = { "Krok 1 / 4: kalibrace TDC", "Krok 2 / 4: zpoždění kanálu B-A",
                                         "Krok 3 / 4: nula intervalu A-B", "Krok 4 / 4: shrnutí" };
    static const char *const TXT[4][4] = {
        { "Kalibrace tabulky TDC obou kanálu z ring oscilatoru (jako `tdc cal`).",
          "Nepotřebuje žádný signál na vstupech.",
          "Měření se na ~1 s zastaví. Opakuj po zahřátí přístroje a po",
          "výrazně změně teploty." },
        { "Připoj signál (napr. 10 MHz, kabel jako při měření) na vstup A.",
          "Vstup B nech volný: FPGA ho pro toto měření přivede z pinu A.",
          "START změří zpoždění B-A (~200 vzorků) a uloží ho.",
          "Odečítá se u funkci ŠÍŘKA PULZU a STŘÍDA." },
        { "Rozdel TENTÝŽ signál rozbočovačem (stejné kabely) na A i B.",
          "START změří vzdálenost nejbližší hrany B od hrany A.",
          "Nula se uloží jen při rozptylu do 1 ns (jinak není na A a B",
          "tentýž signál) a odečítá se od intervalu a fáze A-B." },
        { "Hotovo. Hodnoty se odečítají hned a platí do restartu",
          "(neukládají se do flash).",
          "Odpoj rozbočovač. ZPĚT (vpravo dole) vrátí do okna",
          "AUTOKALIBRACE." } };
    if (first) {
        view_set(58);
        window_chrome("PRŮVODCE KALIBRACE", WIN_TITLE_Y);
        ui_card_t cd = {.rect = DG_CARD_FULL_B, .header_label = TIT[s_wz_step]};
        ui_card_render_chrome(&cd);
        for (int i = 0; i < 4; i++)
            prim_draw_text((prim_point_t){DG_LLBL, (int16_t)(124 + 28 * i)}, TXT[s_wz_step][i], &ui_font_sans_18,
                           UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
        c_a[0] = c_b[0] = c_c[0] = c_s[0] = c_n[0] = c_p[0] = '\0';
    }
    char va[44] = "", vb[44] = "--", vc[44] = "";
    uint8_t ca = 3u, cb = 3u, cc = 3u;
    const char *la = "stav:", *lb = "výsledek:", *lc = "";
    const uint32_t now = HAL_GetTick();
    const int rc = fpga_freq_ev_pair_rc();
    /* 1,5 s od START: pri OPAKOVAT FpgaTask statistiku vynuluje az pri dalsim zaznamu, drive by se vyhodnotila stara */
    const int settled = ((uint32_t)(now - s_wz_t0) > 1500u);

    if (s_wz_step == 0u) {
        ak_tdc_state(va, sizeof va, &ca);
        s_wz_run = s_ak_req ? 1u : (s_ak_res == 1u) ? 2u : (s_ak_res >= 2u) ? 3u : 0u;
        la = "stav TDC (A / B):"; lb = "koncový bin A / B:";
        fpga_tdc_rez_t rz;
        if (fpga_tdc_rez_get(&rz)) {
            snprintf(vb, sizeof vb, "%lu / %lu ps", (unsigned long)(rz.end_ps10[0] / 10u), (unsigned long)(rz.end_ps10[1] / 10u));
            const uint8_t lv = (rz.lvl[0] > rz.lvl[1]) ? rz.lvl[0] : rz.lvl[1];
            cb = (lv == FPGA_TDC_REZ_OK) ? 0u : (lv == FPGA_TDC_REZ_POZOR) ? 1u : 2u;
        }
    } else if (s_wz_step == 1u) {
        fpga_ev_info_t ei;
        fpga_freq_ev_info(&ei);
        double ps = 0.0, sd = 0.0;
        const int ok = fpga_freq_pw_skew(&ps, &sd, NULL);
        if (s_wz_run == 1u) {
            if (rc == -2)      { s_wz_run = 3u; snprintf(s_wz_why, sizeof s_wz_why, "jen protokol v3 (FW 0x05xx)"); }
            else if (rc == -1) { s_wz_run = 3u; snprintf(s_wz_why, sizeof s_wz_why, "FPGA FW bez párování"); }
            else if (rc == 0)  { s_wz_run = 3u; snprintf(s_wz_why, sizeof s_wz_why, "SET_CONFIG do FPGA selhal"); }
            /* F-0306: pocet z BEZICI statistiky (po START znovu od nuly), ne z ulozene hodnoty -- ta drzi do prvnich
             * SKEW_MIN_N novych vzorku drivejsi kalibraci, takze nezdareny pokus o ni neprijde */
            else if (rc != 127 && settled && ok && ei.sk_n >= WZ_SKEW_N) s_wz_run = 2u;
            else if ((uint32_t)(now - s_wz_t0) > WZ_TMO_MS) { s_wz_run = 3u; snprintf(s_wz_why, sizeof s_wz_why, "málo vzorků: signál na A?"); }
        }
        if (s_wz_run == 0u)      { snprintf(va, sizeof va, "čeká na START (signál na A)"); }
        else if (s_wz_run == 1u) { snprintf(va, sizeof va, "běží: vzorků %lu / %u", (unsigned long)ei.sk_n, (unsigned)WZ_SKEW_N); ca = 1u; }
        else if (s_wz_run == 2u) {
            char t[28], d[28];
            snprintf(va, sizeof va, "HOTOVO, uloženo"); ca = 0u;
            ev_time_str(t, sizeof t, ps); wz_sd(d, sizeof d, sd);
            snprintf(vb, sizeof vb, "B-A %.12s, sd %.10s", t, d); cb = 0u;
        } else { snprintf(va, sizeof va, "%s", s_wz_why); ca = 2u; }
    } else if (s_wz_step == 2u) {
        double zm = 0.0, zsd = 0.0; uint32_t zn = 0u;
        const int z = fpga_freq_ti_zero_eval(&zm, &zsd, &zn);
        if (s_wz_run == 1u) {
            if (rc == -2)      { s_wz_run = 3u; snprintf(s_wz_why, sizeof s_wz_why, "jen protokol v3 (FW 0x05xx)"); }
            else if (rc == -1) { s_wz_run = 3u; snprintf(s_wz_why, sizeof s_wz_why, "FPGA FW bez párování"); }
            else if (rc == 0)  { s_wz_run = 3u; snprintf(s_wz_why, sizeof s_wz_why, "SET_CONFIG do FPGA selhal"); }
            else if (rc != 127 && settled && zn >= WZ_NULL_N && z == 1) { fpga_freq_ti_offset_set(zm, 1); s_wz_run = 2u; }
            else if (rc != 127 && settled && zn >= WZ_NULL_N && z < 0)  { s_wz_run = 3u; snprintf(s_wz_why, sizeof s_wz_why, "sd > 1 ns: různé signály A a B"); }
            else if ((uint32_t)(now - s_wz_t0) > WZ_TMO_MS)  { s_wz_run = 3u; snprintf(s_wz_why, sizeof s_wz_why, "žádný par A->B: signál na A, B?"); }
        }
        if (s_wz_run == 0u)      { snprintf(va, sizeof va, "čeká na START (stejný signál A+B)"); }
        else if (s_wz_run == 1u) { snprintf(va, sizeof va, "běží: startu %lu / %u", (unsigned long)zn, (unsigned)WZ_NULL_N); ca = 1u; }
        else if (s_wz_run == 2u) {
            double off = 0.0; char t[28], d[28];
            (void)fpga_freq_ti_offset(&off);
            snprintf(va, sizeof va, "HOTOVO, uloženo"); ca = 0u;
            ev_time_str(t, sizeof t, off); wz_sd(d, sizeof d, zsd);
            snprintf(vb, sizeof vb, "nula %.12s, sd %.10s", t, d); cb = 0u;
        } else { snprintf(va, sizeof va, "%s", s_wz_why); ca = 2u; }
    } else {                                              /* shrnuti */
        double ps = 0.0, sd = 0.0, off = 0.0; uint32_t n = 0u; char t[28];
        ak_tdc_state(va, sizeof va, &ca);
        la = "TDC kalibrace:"; lb = "zpoždění B-A:"; lc = "nula intervalu A-B:";
        if (fpga_freq_pw_skew(&ps, &sd, &n)) { ev_time_str(t, sizeof t, ps); snprintf(vb, sizeof vb, "%s (%lu vz.)", t, (unsigned long)n); cb = 0u; }
        else snprintf(vb, sizeof vb, "nezměřeno");
        if (fpga_freq_ti_offset(&off)) { ev_time_str(t, sizeof t, off); snprintf(vc, sizeof vc, "%s", t); cc = 0u; }
        else snprintf(vc, sizeof vc, "nenastavena");
    }

    int drew = 0;
    char key[48];
    snprintf(key, sizeof key, "%c%.43s", (char)('0' + ca), va);
    if (first || dchg(c_a, sizeof c_a, key)) { kv_row_live(262, la, va, wz_col(ca), first); drew = 1; }
    snprintf(key, sizeof key, "%c%.43s", (char)('0' + cb), vb);
    if (first || dchg(c_b, sizeof c_b, key)) { kv_row_live(298, lb, vb, wz_col(cb), first); drew = 1; }
    if (lc[0]) {
        snprintf(key, sizeof key, "%c%.43s", (char)('0' + cc), vc);
        if (first || dchg(c_c, sizeof c_c, key)) { kv_row_live(334, lc, vc, wz_col(cc), first); drew = 1; }
    }
    wz_btn(WZ_START_RECT, (s_wz_step < 3u) ? ((s_wz_run == 0u) ? "START" : "OPAKOVAT") : "", c_s, first, &drew);
    wz_btn(WZ_NEXT_RECT,  (s_wz_step < 3u) ? ((s_wz_run == 2u) ? "DALŠÍ >" : "PŘESKOČIT >") : "", c_n, first, &drew);
    wz_btn(WZ_PREV_RECT,  (s_wz_step > 0u) ? "< PREDCH." : "", c_p, first, &drew);
    if (drew) present_now();
}

/* START / OPAKOVAT aktualniho kroku (krok 0: kalibrace TDC, kroky 1 a 2: zahajeni parovani FPGA). */
static void wz_start(void)
{
    s_wz_why[0] = '\0';
    if (s_wz_step == 0u) { ak_tdc_start(); return; }
    s_wz_t0 = HAL_GetTick();
    s_wz_run = 1u;
    s_wz_pair = 1u;
    /* F-0306: drivejsi zpozdeni B-A ani nula A-B se pri START NEMAZOU. Novou hodnotu ulozi az uspech (zpozdeni: FpgaTask
     * z nove statistiky od SKEW_MIN_N vzorku, nula: fpga_freq_ti_offset_set vyse); nula intervalu se do statistiky
     * s3e_pr.ab.nr nepromita (odecitaji ji jen zobrazeni), takze ji mereni mazat nepotrebuje. */
    fpga_freq_ev_pair_req((s_wz_step == 1u) ? FPGA_EVP_SKEW : FPGA_EVP_AB);
}

/* Prechod na krok `step` (0..3) s plnym prekreslenim; krok 0 a shrnuti vraci parovani FPGA podle funkce hlavni obrazovky. */
static void wz_goto(uint8_t step)
{
    s_wz_step = (step > 3u) ? 3u : step;
    s_wz_run = 0u; s_wz_why[0] = '\0';
    if (s_wz_step == 0u) { s_ak_req = 0u; s_ak_res = 0u; }
    if ((s_wz_step == 0u || s_wz_step == 3u) && s_wz_pair) { s_wz_pair = 0u; fpga_freq_ev_pair_req(ev_pair_for_fx()); }
    s_view = 0xFF;                                        /* vynuti plny render (window_first) */
    app_gpsdo_render_calwiz();
}

/* ── ADRET FAZE (s_view=54): fazove porovnani normalu — Δf normalu podle zadani UI ────────────────────────────────────
 * Vstup z okna „Odchylka x N" (tlacitko FAZE >). Fazovy graf (ne frekvencni), pod nim Δf/f s nejistotou, posuv faze za okno,
 * rozchod za 24 h a absolutni kmitocet. Reference f0 = tentyz NUL jako v okne Odchylka x N (`s_dm_nom`). Faze se zatim INTEGRUJE z 1s
 * vzorku kmitoctu (screen_main_adret) — prima razitka z FPGA jsou az s protokolem v3; popisek to rika. Okno τ: 10 s … 1 h. */
static const prim_rect_t AD_CARD_G   = { 18,  58, 764, 196 };
static const prim_rect_t AD_CARD_N   = { 18, 262, 764, 148 };
static const prim_rect_t AD_PLOT     = { 96,  92, 664, 136 };   /* plocha grafu (uvnitr AD_CARD_G; vlevo mista na popisky osy) */
static const prim_rect_t AD_TAU_RECT = { 18, 417, 200,  61 };   /* cyklus okna τ */
static const prim_rect_t AD_NUL_RECT = {236, 417, 160,  61 };   /* f0 := aktualni f (stejny NUL jako u Odchylky x N) */
static const uint32_t AD_TAU_S[4]  = { 10u, 100u, 1000u, 3600u };
static const char *const AD_TAU_L[4] = { "tau 10 s", "tau 100 s", "tau 1000 s", "tau 1 h" };
static uint8_t s_ad_tau_i = 1;
static uint8_t s_ad_gen;           /* ++ pri NUL: zmena f0 musi prekreslit okno i bez noveho vzorku */
static float   s_ad_x[330];          /* body fazoveho grafu (stride ve screen_main_adret) */

/* ns -> "+214 ps" / "+12,3 ns" / "+1,23 us" (znamenko, jednotka dle velikosti). */
static void ad_fmt_time(char *out, size_t n, double ns)
{
    double a = (ns < 0.0) ? -ns : ns;
    char t[24];
    if (a < 1.0)         { fmt_sdec(t, sizeof t, ns * 1e3, 0); snprintf(out, n, "%s ps", t); }
    else if (a < 1000.0) { fmt_sdec(t, sizeof t, ns, 1);        snprintf(out, n, "%s ns", t); }
    else                 { fmt_sdec(t, sizeof t, ns * 1e-3, 2); snprintf(out, n, "%s us", t); }
}

static void ad_btns(void)
{
    prim_fill_rect(AD_TAU_RECT, UI_COLOR_BG_0, PRIM_BLEND_REPLACE);
    ui_button_t tb = {.rect = AD_TAU_RECT, .variant = UI_BUTTON_NORMAL, .label = AD_TAU_L[s_ad_tau_i]};
    ui_button_render(&tb);
}

static void app_gpsdo_render_adret(void)
{
    static uint32_t s_key;
    static char c_df[48], c_ph[40], c_pr[40], c_f[40];
    int first = window_first(54);
    if (first) {
        view_set(54);
        if (s_dm_nom <= 0.0) {
            double nn = screen_main_freq_nominal();
            s_dm_nom = (nn > 0.0) ? nn : screen_main_freq_hz();
        }
        window_chrome("ADRET: FÁZE NORMÁLU", WIN_TITLE_Y);
        ui_card_t cg = {.rect = AD_CARD_G, .header_label = "Fáze f - f0 (integrovaná z 1 s vzorků)"};
        ui_card_render_chrome(&cg);
        ui_card_t cn = {.rect = AD_CARD_N};
        ui_card_render_chrome(&cn);
        ui_button_t nb = {.rect = AD_NUL_RECT, .variant = UI_BUTTON_NORMAL, .label = "NUL f0"};
        ui_button_render(&nb);
        ad_btns();
        c_df[0] = c_ph[0] = c_pr[0] = c_f[0] = '\0';
        s_key = 0xFFFFFFFFu;
    }
    uint32_t key = screen_main_stats_version() ^ ((uint32_t)s_ad_tau_i << 28) ^ ((uint32_t)s_ad_gen << 20);
    if (!first && key == s_key) return;               /* nic nového: ani 1 s vzorek, ani zmena okna/NUL */
    s_key = key;

    const double f  = screen_main_freq_hz();
    const double f0 = (s_dm_nom > 0.0) ? s_dm_nom : f;
    screen_main_adret_t a;
    const int ok = screen_main_adret(AD_TAU_S[s_ad_tau_i], f0, s_ad_x, (int)(sizeof s_ad_x / sizeof s_ad_x[0]), &a);

    /* ── graf: vycistit plochu + osy, zero cara, polyline faze ── */
    prim_fill_rect((prim_rect_t){24, 88, 740, 160}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);   /* plocha + popisky (karta zustava) */
    if (!ok) {
        prim_draw_text((prim_point_t){(int16_t)(AD_PLOT.x + AD_PLOT.w / 2), (int16_t)(AD_PLOT.y + AD_PLOT.h / 2)},
                       "Čekám na data (>= 4 vzorky)...", &ui_font_sans_18, UI_COLOR_INK_4, PRIM_ALIGN_CENTER);
    } else {
        double lo = a.x_min_ns, hi = a.x_max_ns;
        double span = hi - lo;
        if (span < 1.0) { double c = 0.5 * (hi + lo); lo = c - 0.5; hi = c + 0.5; span = 1.0; }   /* nulova faze: min. rozsah 1 ns */
        lo -= 0.06 * span; hi += 0.06 * span; span = hi - lo;
        const int np = a.npts;
        #define AD_Y(v)  ((int16_t)(AD_PLOT.y + AD_PLOT.h - (int16_t)(((v) - lo) / span * (double)AD_PLOT.h)))
        if (lo < 0.0 && hi > 0.0)        /* nulova faze (zacatek okna) */
            prim_draw_line((prim_point_t){AD_PLOT.x, AD_Y(0.0)}, (prim_point_t){(int16_t)(AD_PLOT.x + AD_PLOT.w), AD_Y(0.0)}, 1, UI_COLOR_LINE);
        prim_draw_line((prim_point_t){AD_PLOT.x, (int16_t)(AD_PLOT.y + AD_PLOT.h)},
                       (prim_point_t){(int16_t)(AD_PLOT.x + AD_PLOT.w), (int16_t)(AD_PLOT.y + AD_PLOT.h)}, 1, UI_COLOR_LINE);
        prim_color_t lc = (a.mean >= 0.0) ? UI_COLOR_ACC : UI_COLOR_VIOLET;
        for (int i = 1; i < np; i++) {
            int16_t x0 = (int16_t)(AD_PLOT.x + (int32_t)(i - 1) * AD_PLOT.w / (np - 1));
            int16_t x1 = (int16_t)(AD_PLOT.x + (int32_t)i * AD_PLOT.w / (np - 1));
            prim_draw_line((prim_point_t){x0, AD_Y((double)s_ad_x[i - 1])}, (prim_point_t){x1, AD_Y((double)s_ad_x[i])}, 2, lc);
        }
        char lb[28];
        ad_fmt_time(lb, sizeof lb, hi);
        prim_draw_text((prim_point_t){(int16_t)(AD_PLOT.x - 6), (int16_t)(AD_PLOT.y + 12)}, lb, &ui_font_mono_14, UI_COLOR_INK_4, PRIM_ALIGN_RIGHT);
        ad_fmt_time(lb, sizeof lb, lo);
        prim_draw_text((prim_point_t){(int16_t)(AD_PLOT.x - 6), (int16_t)(AD_PLOT.y + AD_PLOT.h)}, lb, &ui_font_mono_14, UI_COLOR_INK_4, PRIM_ALIGN_RIGHT);
        char xl[24];
        snprintf(xl, sizeof xl, "-%lu s", (unsigned long)a.n);
        prim_draw_text((prim_point_t){AD_PLOT.x, (int16_t)(AD_PLOT.y + AD_PLOT.h + 16)}, xl, &ui_font_mono_14, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){(int16_t)(AD_PLOT.x + AD_PLOT.w), (int16_t)(AD_PLOT.y + AD_PLOT.h + 16)}, "ted", &ui_font_mono_14, UI_COLOR_INK_4, PRIM_ALIGN_RIGHT);
        #undef AD_Y
    }

    /* ── cisla ── */
    char b[96], t1[24], t2[24];
    if (ok) {
        const double u = a.sd / sqrt(a.neff);                 /* k=1; efektivni pocet nezavislych vzorku z autokorelace */
        screen_main_fmt_frac(t1, sizeof t1, (float)a.mean, 1);
        screen_main_fmt_frac(t2, sizeof t2, (float)u, 0);
        snprintf(b, sizeof b, "%s  +-%s (k=1)", t1, t2);
    } else snprintf(b, sizeof b, "--");
    if (first || dchg(c_df, sizeof c_df, b)) { kv_row_live(298, "Df/f vs f0:", b, UI_COLOR_ACC, first); }
    if (ok) { ad_fmt_time(t1, sizeof t1, a.x_end_ns); snprintf(b, sizeof b, "%s za %lu s", t1, (unsigned long)a.n); }
    else snprintf(b, sizeof b, "--");
    if (first || dchg(c_ph, sizeof c_ph, b)) { kv_row_live(330, "Posuv fáze:", b, UI_COLOR_INK, first); }
    if (ok) { ad_fmt_time(t1, sizeof t1, a.mean * 86400.0 * 1e9); snprintf(b, sizeof b, "%s / 24 h", t1); }
    else snprintf(b, sizeof b, "--");
    if (first || dchg(c_pr, sizeof c_pr, b)) { kv_row_live(362, "Rozchod:", b, UI_COLOR_INK_2, first); }
    { char nb[sizeof c_f]; fmt_hz(f, nb, sizeof nb);          /* >= cache, viz dchg */
      if (first || dchg(c_f, sizeof c_f, nb)) kv_row_live(394, "A (Hz):", nb, UI_COLOR_INK_3, first); }
    present_now();
}

static bool adret_touch(int16_t x, int16_t y)
{
    if (in_rect(x, y, AD_TAU_RECT)) {
        s_ad_tau_i = (uint8_t)((s_ad_tau_i + 1u) % 4u);
        prim_set_target(&s_fb); prim_reset_clip();
        ad_btns();
        app_gpsdo_render_adret();
        return true;
    }
    if (in_rect(x, y, AD_NUL_RECT)) {
        s_dm_nom = screen_main_freq_hz();                 /* f0 := aktualni f (sdilene s oknem Odchylka x N) */
        s_ad_gen++;
        app_gpsdo_render_adret();
        return true;
    }
    return false;
}

/* ── Potvrzeni restartu (s_view=13): modalni box "Opravdu restartovat?" Ano/Ne. ── */
static const prim_rect_t CONFIRM_NO  = {230, 250, 150, 64};
static const prim_rect_t CONFIRM_YES = {420, 250, 150, 64};
static void app_gpsdo_render_confirm_restart(void)
{
    window_prep();
    view_set(13);
    /* Modalni dialog NAD menu. Menu si prekreslime sami: pri triple bufferingu
     * neni zarucene, co prave ziskany back buffer obsahuje, a alfa michani by
     * pak ztmavilo neznamy podklad. Teprve pres nej jde polopruhledna cerna.
     * (Driv tu byl REPLACE fill plnou cernou => menu zmizelo uplne, prestoze
     * komentar sliboval "ztlumene pozadi (ponech menu)".)
     * Pozn.: alfa < 0xFF vyrazuje DMA2D fast-path ve prim_fill_rect -> ztmaveni
     * je CPU pres 384k px. Bezi JEDNOU pri otevreni dialogu, ne v ticku. */
    menu_draw_body();
    prim_fill_rect((prim_rect_t){0, 0, UI_DIM_SCREEN_W, UI_DIM_SCREEN_H},
                   PRIM_RGBA(0, 0, 0, 170), PRIM_BLEND_OVER);
    prim_fill_rect_rounded((prim_rect_t){190, 150, 420, 200}, UI_DIM_CARD_RADIUS,
                           UI_COLOR_BG_CARD, PRIM_BLEND_OVER);
    prim_stroke_rect_rounded((prim_rect_t){190, 150, 420, 200}, UI_DIM_CARD_RADIUS, 1, UI_COLOR_WARN);
    prim_draw_text((prim_point_t){400, 210}, "Opravdu restartovat?",
                   &ui_font_mono_25, UI_COLOR_INK, PRIM_ALIGN_CENTER);
    /* ⚠️ Zvyrazneny (ACTIVE) je NE, tedy BEZPECNA volba — u destruktivniho
     * potvrzeni ma byt vizualnim defaultem. Driv bylo ACTIVE na ANO, coz je
     * presne naopak; navic tenhle dialog uz jednou stal za bugem "bootuje do
     * trendu" (prst drzeny na ANO pres reset, viz s_touch_primed v UiTask). */
    ui_button_t no  = {.rect = CONFIRM_NO,  .variant = UI_BUTTON_ACTIVE, .label = "NE"};
    ui_button_t yes = {.rect = CONFIRM_YES, .variant = UI_BUTTON_NORMAL, .label = "ANO"};
    ui_button_render(&no);
    ui_button_render(&yes);
    present_now();
}

/* ── Reference (s_view=14): stav Si5356 + konfigurace referencnich hodin FPGA 100 MHz. ── */
/* VYNULOVAT sticky (footer, pred BACK_RECT x=650). ⚠️ Zapis na I2C1 dela
 * VYHRADNE SensorsTask — tady se jen nastavi zadost. */
static const prim_rect_t REF_CLR_RECT = {18, 417, 200, 61};

static void app_gpsdo_render_reference(void)
{
    int first = window_first(14);
    static char c_lock[24], c_stk[40];
    if (first) {
        view_set(14);
        window_chrome("REFERENCE  Si5356", WIN_TITLE_Y);
        ui_card_t c = {.rect = DG_CARD_FULL_B, .header_label = "Referenční hodiny FPGA"};
        ui_card_render_chrome(&c);
        prim_draw_text((prim_point_t){DG_LLBL, 112}, "Vstup:",  &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){(int16_t)(DG_LLBL+150), 112}, "10 MHz -> VCO 2,2 GHz (N=220) /22"   /* U06: /17,6 zbylo z pokusu 125 MHz (FW 0x0421/22) */, &ui_font_mono_18, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){DG_LLBL, 148}, "Výstup:", &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){(int16_t)(DG_LLBL+150), 148}, "CLK0/1 = 100 MHz (bez fázi)", &ui_font_mono_18, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){DG_LLBL, 184}, "Použití:",&ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){(int16_t)(DG_LLBL+150), 184}, "hodiny FPGA (carry-chain TDC)", &ui_font_mono_18, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){DG_LLBL, 240}, "Stav (reg 218):", &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        /* 🔴 Sticky radek: registr 218 je ZIVY, takze kratky vypadek reference
         * mezi dvema ctenimi (2x/s) by zmizel beze stopy — a mereni porizena
         * mezitim jsou pritom neplatna. Reg 247 ho podrzi. */
        prim_draw_text((prim_point_t){DG_LLBL, 276}, "Od vynulování (247):", &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){DG_LLBL, 330}, "Přesnost = ppm vstupních 10 MHz (Si5356).", &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        ui_button_t cb = {.rect = REF_CLR_RECT, .variant = UI_BUTTON_NORMAL, .label = "VYNULOVAT"};
        ui_button_render(&cb);
        c_lock[0] = c_stk[0] = '\0';
    }
    /* zivy lock status (LOS_CLKIN bit3 = ztrata reference = cervena; LOS_XTAL
     * bit2 ignorovan — bez krystalu trvale 1, viz SI5356_* definice) */
    const char *st; prim_color_t sc;
    if      (!g_si5356_ok)                        { st = "N/A (I2C)";   sc = UI_COLOR_INK_3; }
    else if (g_si5356_status & SI5356_LOS_CLKIN)  { st = "LOS CLKIN!";  sc = UI_COLOR_BAD; }
    else if (g_si5356_status & SI5356_PLL_LOL)    { st = "PLL UNLOCK!"; sc = UI_COLOR_BAD; }
    else if (g_si5356_status & SI5356_SYS_CAL)    { st = "CALIB...";    sc = UI_COLOR_VIOLET; }
    else                                          { st = "LOCK OK";     sc = UI_COLOR_OK; }
    int drew = 0;
    if (first || dchg(c_lock, sizeof c_lock, st))
        { dtext((int16_t)(DG_LLBL + 200), 240, 300, st, sc, &ui_font_mono_18); drew = 1; }

    /* Sticky: co se stalo OD POSLEDNIHO VYNULOVANI. ⚠️ Amber, ne cervena —
     * cervena je vyhrazena stavu, ktery trva TED (zivy reg 218). Tohle je
     * "stalo se to a mereni z te doby je podezrele". */
    { char sb[sizeof c_stk];
      uint8_t k = g_si5356_sticky;
      if (!k) snprintf(sb, sizeof sb, "bez vypadku");
      else {
          sb[0] = '\0';
          if (k & SI5356_LOS_CLKIN) strncat(sb, "LOS CLKIN ", sizeof sb - strlen(sb) - 1);
          if (k & SI5356_PLL_LOL)   strncat(sb, "PLL LOL ",   sizeof sb - strlen(sb) - 1);
          if (k & SI5356_SYS_CAL)   strncat(sb, "CALIB ",     sizeof sb - strlen(sb) - 1);
      }
      if (first || dchg(c_stk, sizeof c_stk, sb)) {
          dtext((int16_t)(DG_LLBL + 240), 276, 260, sb,
                k ? UI_COLOR_WARN : UI_COLOR_OK, &ui_font_mono_18);
          drew = 1;
      } }
    if (drew) present_now();
}

/* ── GENERATOR (s_view=52): volne nastavitelne vystupy Si5356 ──────────────────
 * Tri radky = dvojice CLK2/3, CLK4/5, CLK6/7 (vystupy na konektorech). CLK0/1 je
 * 100 MHz reference FPGA a menit se nesmi (neni tu). Radek: kmitocet, -/+ o zvoleny
 * KROK, volba kroku (1 Hz .. 10 MHz), ZAPNOUT/VYPNOUT (label = AKCE). Kmitocet i
 * stav (zapisuji / OK / chyba I2C) jsou ZIVE; zapis do cipu dela SensorsTask
 * (vlastnik I2C1), tady se jen posila zadost `si5356_gen_request`.
 * Dve ovladaci cesty: tlacitka se registruji do fokusu (encoder) a stejne tak
 * jdou ovladat dotykem; presny kmitocet jde zadat UART prikazem `gen`. */
#define GEN_CARD_X     18
#define GEN_CARD_W     764
#define GEN_CARD_H     104
#define GEN_ROW_Y(i)   ((int16_t)(66 + 112 * (i)))          /* 66, 178, 290 (konci 394) */
#define GEN_VAL_X      30
#define GEN_STAT_X     30
#define GEN_BTN_Y(i)   ((int16_t)(GEN_ROW_Y(i) + 34))
static prim_rect_t gen_minus_rect(int i) { return (prim_rect_t){392, GEN_BTN_Y(i), 64, 64}; }
static prim_rect_t gen_plus_rect(int i)  { return (prim_rect_t){464, GEN_BTN_Y(i), 64, 64}; }
static prim_rect_t gen_step_rect(int i)  { return (prim_rect_t){538, GEN_BTN_Y(i), 120, 64}; }
static prim_rect_t gen_onoff_rect(int i) { return (prim_rect_t){666, GEN_BTN_Y(i), 110, 64}; }

static const uint32_t GEN_STEP_HZ[8] = { 1u, 10u, 100u, 1000u, 10000u, 100000u, 1000000u, 10000000u };
static const char *const GEN_STEP_LBL[8] = { "1 Hz", "10 Hz", "100 Hz", "1 kHz",
                                             "10 kHz", "100 kHz", "1 MHz", "10 MHz" };
static uint8_t s_gen_step[SI5356_GEN_N] = { 6, 6, 6 };       /* vychozi krok 1 MHz */

/* 200000000 -> "200.000.000 Hz" (tecky po tisicich, jako velke cislo kmitoctu); se zlomkem
 * (`gen` z UART, mHz) "10.000.000,040 Hz" -- mono_25 carku ma. */
static void gen_fmt_hz(char *out, size_t n, uint32_t hz, uint16_t mhz)
{
    char d[12]; int nd = 0;
    do { d[nd++] = (char)('0' + (hz % 10u)); hz /= 10u; } while (hz != 0u);
    size_t o = 0;
    for (int i = nd - 1; i >= 0 && o + 2 < n; i--) {
        out[o++] = d[i];
        if (i > 0 && (i % 3) == 0 && o + 2 < n) out[o++] = '.';
    }
    if (mhz != 0u) snprintf(out + o, n - o, ",%03u Hz", (unsigned)mhz);
    else           snprintf(out + o, n - o, " Hz");
}

static void gen_draw_btns(int i)
{
    const uint8_t on = g_si_gen[i].on;
    prim_rect_t clr = {392, (int16_t)(GEN_BTN_Y(i) - 2), 386, 68};
    prim_fill_rect(clr, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    ui_button_t bm = {.rect = gen_minus_rect(i), .variant = UI_BUTTON_NORMAL, .label = "-"};
    ui_button_t bp = {.rect = gen_plus_rect(i),  .variant = UI_BUTTON_NORMAL, .label = "+"};
    ui_button_t bs = {.rect = gen_step_rect(i),  .variant = UI_BUTTON_NORMAL,
                      .label = GEN_STEP_LBL[s_gen_step[i]]};
    ui_button_t bo = {.rect = gen_onoff_rect(i), .variant = on ? UI_BUTTON_STOP : UI_BUTTON_RUN,
                      .label = on ? "VYPNOUT" : "ZAPNOUT"};      /* label = AKCE (F-0141) */
    ui_button_render(&bm);
    ui_button_render(&bp);
    ui_button_render(&bs);
    ui_button_render(&bo);
}

/* Prekresli kmitocet + stav radku, kdyz se zmenily. Vrati 1, kdyz neco kreslilo. */
static int gen_draw_vals(int i, int force)
{
    static char c_val[SI5356_GEN_N][24], c_st[SI5356_GEN_N][24];
    const uint8_t on = g_si_gen[i].on, st = g_si_gen[i].state, pend = g_si_gen[i].pend;
    char val[24], sx[24];
    gen_fmt_hz(val, sizeof val, g_si_gen[i].freq_hz, g_si_gen[i].mhz);
    if (!on) strncat(val, "  VYP", sizeof val - strlen(val) - 1);
    const char *stx = pend ? "zapisují..." :
                      st == SI5356_GEN_OK ? "zapsáno do čipu" :
                      st == SI5356_GEN_ERR_I2C ? "CHYBA I2C!" : "MIMO ROZSAH!";
    prim_color_t sc = pend ? UI_COLOR_INK_3 : st == SI5356_GEN_OK ? UI_COLOR_OK : UI_COLOR_BAD;
    snprintf(sx, sizeof sx, "%s", stx);
    int drew = 0;
    if (force) { c_val[i][0] = c_st[i][0] = '\0'; }
    if (dchg(c_val[i], sizeof c_val[i], val)) {
        dtext_tall(GEN_VAL_X, (int16_t)(GEN_ROW_Y(i) + 66), 340, val,
                   on ? UI_COLOR_INK : UI_COLOR_INK_4, &ui_font_mono_25);
        drew = 1;
    }
    if (dchg(c_st[i], sizeof c_st[i], sx)) {
        dtext(GEN_STAT_X, (int16_t)(GEN_ROW_Y(i) + 94), 340, sx, sc, &ui_font_sans_16);
        drew = 1;
    }
    return drew;
}

static void app_gpsdo_render_generator(void)
{
    window_prep();
    view_set(52);
    window_chrome("GENERÁTOR", WIN_TITLE_Y);
    for (int i = 0; i < (int)SI5356_GEN_N; i++) {
        char hd[24];
        snprintf(hd, sizeof hd, "CLK%d/%d", 2 + 2 * i, 3 + 2 * i);
        ui_card_t c = {.rect = {GEN_CARD_X, GEN_ROW_Y(i), GEN_CARD_W, GEN_CARD_H},
                       .header_label = hd};
        ui_card_render_chrome(&c);
        prim_draw_text((prim_point_t){598, (int16_t)(GEN_ROW_Y(i) + 25)}, "krok",
                       &ui_font_sans_16, UI_COLOR_INK_3, PRIM_ALIGN_CENTER);
        gen_draw_btns(i);
        (void)gen_draw_vals(i, 1);
    }
    prim_draw_text((prim_point_t){30, 447}, "CLK0/1 = 100 MHz reference FPGA (pevně)",
                   &ui_font_sans_16, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    present_now();
}

static void gen_tick(void)
{
    window_prep();
    int drew = 0;
    for (int i = 0; i < (int)SI5356_GEN_N; i++) drew |= gen_draw_vals(i, 0);
    if (drew) present_now();
}

/* Dotek v okne GENERATOR. Vraci true, kdyz se trefil do ovladace. */
static bool gen_touch(int16_t x, int16_t y)
{
    for (int i = 0; i < (int)SI5356_GEN_N; i++) {
        uint32_t f   = g_si_gen[i].freq_hz;
        uint16_t mhz = g_si_gen[i].mhz;      /* zlomek z UART `gen`: -/+ ho zahodi, ZAP/VYP ponecha */
        uint8_t  on  = g_si_gen[i].on;
        const uint32_t step = GEN_STEP_HZ[s_gen_step[i]];
        int changed = 0, redraw_btns = 0;
        if (in_rect(x, y, gen_minus_rect(i))) {
            f = (f < SI5356_GEN_F_MIN_HZ + step) ? SI5356_GEN_F_MIN_HZ : f - step;
            mhz = 0u;
            changed = 1;
        } else if (in_rect(x, y, gen_plus_rect(i))) {
            f = ((uint64_t)f + step > SI5356_GEN_F_MAX_HZ) ? SI5356_GEN_F_MAX_HZ : f + step;
            mhz = 0u;
            changed = 1;
        } else if (in_rect(x, y, gen_step_rect(i))) {
            s_gen_step[i] = (uint8_t)((s_gen_step[i] + 1u) % 8u);
            redraw_btns = 1;
        } else if (in_rect(x, y, gen_onoff_rect(i))) {
            on = on ? 0u : 1u;
            changed = 1; redraw_btns = 1;
        } else {
            continue;
        }
        if (changed) si5356_gen_request_frac((unsigned)i, f, mhz, on != 0u);
        prim_set_target(&s_fb); prim_reset_clip();
        if (redraw_btns) gen_draw_btns(i);
        (void)gen_draw_vals(i, 1);
        present_now();
        return true;
    }
    return false;
}

/* ── NASTAVENI GPS (s_view=53): antenni koax -> zpozdeni pulzu 1PPS ───────────
 * Delka kabelu k anteně a jeho rychlostni faktor. Zpozdeni t = L / (c·VF) se posila do prijimace
 * (UBX-CFG-TP5 `antCableDelay`, viz gps_config_timepulse) a modul pulz o tuto dobu POSUNE DOPREDU, aby vystup
 * odpovidal anteně, ne konci kabelu. Persist v syscfg (vycpavka, magic se nezvedal). Dve ovladaci cesty:
 * tlacitka -/+ i preset jsou v registru fokusu (encoder) a stejne tak jdou ovladat dotykem.
 * ⚠️ Smycka GPSDO je RELATIVNI (gpsdo.h) — zpozdeni meni skutecnou polohu pulzu proti UTC, ne to, co smycka drzi. */
#define GPSCFG_ROW1_Y  104                       /* horni hrana tlacitek radku 1 (delka) */
#define GPSCFG_ROW2_Y  178                       /* radek 2 (rychlostni faktor) */
static const prim_rect_t GPSCFG_CARD = {18, 62, 764, 236};
static const prim_rect_t GPSCFG_NOTE = {18, 306, 764, 100};
static const prim_rect_t GPSCFG_L_MINUS = {392, GPSCFG_ROW1_Y, 64, 64};
static const prim_rect_t GPSCFG_L_PLUS  = {464, GPSCFG_ROW1_Y, 64, 64};
static const prim_rect_t GPSCFG_L_STEP  = {538, GPSCFG_ROW1_Y, 130, 64};
static const prim_rect_t GPSCFG_V_MINUS = {392, GPSCFG_ROW2_Y, 64, 64};
static const prim_rect_t GPSCFG_V_PLUS  = {464, GPSCFG_ROW2_Y, 64, 64};
static const prim_rect_t GPSCFG_V_PRESET= {538, GPSCFG_ROW2_Y, 230, 64};
/* Orientacni rychlostni faktory beznych koaxu (plne PE ≈ 66 %, penove ≈ 78-85 %); presny udaj je v katalogu kabelu. */
static const struct { uint8_t vf; const char *name; } GPSCFG_PRESETS[] = {
    { 66, "RG-58 / RG-213" }, { 78, "RG-8X / RG-6" }, { 84, "LMR-240" }, { 85, "LMR-400" }, { 88, "HELIAX" },
};
#define GPSCFG_PRESET_N (sizeof GPSCFG_PRESETS / sizeof GPSCFG_PRESETS[0])
static const uint16_t GPSCFG_STEP_DM[3] = { 1u, 10u, 100u };           /* 0,1 m / 1 m / 10 m */
static const char *const GPSCFG_STEP_LBL[3] = { "KROK 0,1 m", "KROK 1 m", "KROK 10 m" };
static uint8_t s_gpscfg_step = 1;                                      /* vychozi krok 1 m */

static uint8_t gpscfg_vf(void) { uint8_t v = g_gps_cable_vf; return (v >= 30u && v <= 100u) ? v : GPS_CABLE_VF_DEF; }

static void gpscfg_draw_btns(void)
{
    prim_fill_rect((prim_rect_t){392, (int16_t)(GPSCFG_ROW1_Y - 2), 386, 68}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_fill_rect((prim_rect_t){392, (int16_t)(GPSCFG_ROW2_Y - 2), 386, 68}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    const char *pn = "VLASTNÍ";
    for (unsigned i = 0; i < GPSCFG_PRESET_N; i++) if (GPSCFG_PRESETS[i].vf == gpscfg_vf()) pn = GPSCFG_PRESETS[i].name;
    ui_button_t b[6] = {
        {.rect = GPSCFG_L_MINUS,  .variant = UI_BUTTON_NORMAL, .label = "-"},
        {.rect = GPSCFG_L_PLUS,   .variant = UI_BUTTON_NORMAL, .label = "+"},
        {.rect = GPSCFG_L_STEP,   .variant = UI_BUTTON_NORMAL, .label = GPSCFG_STEP_LBL[s_gpscfg_step]},
        {.rect = GPSCFG_V_MINUS,  .variant = UI_BUTTON_NORMAL, .label = "-"},
        {.rect = GPSCFG_V_PLUS,   .variant = UI_BUTTON_NORMAL, .label = "+"},
        {.rect = GPSCFG_V_PRESET, .variant = UI_BUTTON_NORMAL, .label = pn},
    };
    for (unsigned i = 0; i < 6; i++) ui_button_render(&b[i]);
}

/* Hodnoty (delka, faktor, zpozdeni) — prekresli jen to, co se zmenilo. Vrati 1, kdyz neco kreslilo. */
static int gpscfg_draw_vals(int force)
{
    static char c_l[16], c_v[12], c_d[24], c_s[40];
    char l[16], v[12], d[24], s[40];
    uint16_t dm = g_gps_cable_dm;
    snprintf(l, sizeof l, "%u,%u m", (unsigned)(dm / 10u), (unsigned)(dm % 10u));
    snprintf(v, sizeof v, "%u", (unsigned)gpscfg_vf());   /* BEZ znaku %: mono_25 je subset (nema '%'), jednotka je v popisku radku */
    int16_t ns = gps_cable_delay_ns();
    snprintf(d, sizeof d, "%d ns", (int)ns);
    snprintf(s, sizeof s, "%s", dm ? "posíláno do přijímače" : "bez kompenzace (0 ns)");
    if (force) { c_l[0] = c_v[0] = c_d[0] = c_s[0] = '\0'; }
    int drew = 0;
    if (dchg(c_l, sizeof c_l, l)) { dtext_tall(250, (int16_t)(GPSCFG_ROW1_Y + 42), 130, l, UI_COLOR_ACC, &ui_font_mono_25); drew = 1; }
    if (dchg(c_v, sizeof c_v, v)) { dtext_tall(250, (int16_t)(GPSCFG_ROW2_Y + 42), 130, v, UI_COLOR_ACC, &ui_font_mono_25); drew = 1; }
    if (dchg(c_d, sizeof c_d, d)) { dtext_tall(250, 280, 130, d, UI_COLOR_INK, &ui_font_mono_25); drew = 1; }
    if (dchg(c_s, sizeof c_s, s)) { dtext(392, 276, 372, s, dm ? UI_COLOR_OK : UI_COLOR_INK_3, &ui_font_sans_16); drew = 1; }
    return drew;
}

/* ── ZPOZDENI RAZITEK (s_view=61): rucni opravy casu udalosti v UTC (fpga_freq.h, g_ts_*). ─────────────── */
#define TSD_ROW_Y(i)   (int16_t)(96 + 68 * (i))
#define TSD_MINUS(i)   (prim_rect_t){470, TSD_ROW_Y(i), 72, 60}
#define TSD_PLUS(i)    (prim_rect_t){556, TSD_ROW_Y(i), 72, 60}
#define TSD_STEP       (prim_rect_t){644, TSD_ROW_Y(0), 130, 60}
#define GPSCFG_TS_BTN  (prim_rect_t){18, 418, 260, 60}
static uint8_t s_tsd_step = 1;
static const int32_t TSD_STEP_NS[3] = { 1, 10, 100 };
static const char *const TSD_STEP_LBL[3] = { "1 ns", "10 ns", "100 ns" };

static void tsd_draw(void)
{
    const int32_t v[3] = { g_ts_ant_ns, g_ts_in_ns[0], g_ts_in_ns[1] };
    for (int i = 0; i < 3; i++) {
        char s[24];
        snprintf(s, sizeof s, "%ld ns", (long)v[i]);
        dtext_tall(300, (int16_t)(TSD_ROW_Y(i) + 40), 160, s, UI_COLOR_ACC, &ui_font_mono_25);
        ui_button_t m = {.rect = TSD_MINUS(i), .variant = UI_BUTTON_NORMAL, .label = "-"};
        ui_button_t p = {.rect = TSD_PLUS(i),  .variant = UI_BUTTON_NORMAL, .label = "+"};
        ui_button_render(&m); ui_button_render(&p);
    }
    prim_fill_rect(TSD_STEP, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    ui_button_t st = {.rect = TSD_STEP, .variant = UI_BUTTON_NORMAL, .label = TSD_STEP_LBL[s_tsd_step]};
    ui_button_render(&st);
}

static void app_gpsdo_render_tsdelay(void)
{
    window_prep();
    view_set(61);
    window_chrome("ZPOŽDĚNÍ RAZÍTEK", WIN_TITLE_Y);
    ui_card_t c = {.rect = {18, 62, 764, 240}, .header_label = "Opravy času událostí v UTC"};
    ui_card_render_chrome(&c);
    ui_card_t n = {.rect = {18, 310, 764, 96}};
    ui_card_render_chrome(&n);
    dlabel(30, (int16_t)(TSD_ROW_Y(0) + 38), "Anténa + 1PPS (přičte)");
    dlabel(30, (int16_t)(TSD_ROW_Y(1) + 38), "Vstup A (odečte)");
    dlabel(30, (int16_t)(TSD_ROW_Y(2) + 38), "Vstup B (odečte)");
    static const char *const NOTE[3] = {
        "Koax k anténě kompenzuje GPS modul (okno NASTAVENÍ GPS), sem nepatří.",
        "Anténa + 1PPS: zpoždění antény, zesilovače a cesty pulzu. Vstup: od svorky po čítač.",
        "Hodnoty přístroj neměří; bez nich razítka nejsou kalibrovaná.",
    };
    for (int i = 0; i < 3; i++)
        prim_draw_text((prim_point_t){30, (int16_t)(338 + 26 * i)}, NOTE[i], &ui_font_sans_16,
                       i == 2 ? UI_COLOR_INK_3 : UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
    tsd_draw();
    present_now();
}

static bool tsdelay_touch(int16_t x, int16_t y)
{
    int32_t *const v[3] = { &g_ts_ant_ns, &g_ts_in_ns[0], &g_ts_in_ns[1] };
    if (in_rect(x, y, TSD_STEP)) s_tsd_step = (uint8_t)((s_tsd_step + 1u) % 3u);
    else {
        int hit = 0;
        for (int i = 0; i < 3; i++) {
            const int32_t mx = i ? FPGA_TS_IN_MAX_NS : FPGA_TS_ANT_MAX_NS;
            int32_t n = *v[i];
            if (in_rect(x, y, TSD_MINUS(i)))     n -= TSD_STEP_NS[s_tsd_step];
            else if (in_rect(x, y, TSD_PLUS(i))) n += TSD_STEP_NS[s_tsd_step];
            else continue;
            *v[i] = (n > mx) ? mx : ((n < -mx) ? -mx : n);
            hit = 1;
        }
        if (!hit) return false;
    }
    prim_set_target(&s_fb); prim_reset_clip();
    tsd_draw();
    present_now();
    return true;
}

static void app_gpsdo_render_gpscfg(void)
{
    window_prep();
    view_set(53);
    window_chrome("NASTAVENÍ GPS", WIN_TITLE_Y);
    ui_card_t c = {.rect = GPSCFG_CARD, .header_label = "Anténní koax (zpoždění pulzu 1PPS)"};
    ui_card_render_chrome(&c);
    ui_card_t n = {.rect = GPSCFG_NOTE};
    ui_card_render_chrome(&n);
    dlabel(30, (int16_t)(GPSCFG_ROW1_Y + 40), "Délka kabelu");
    dlabel(30, (int16_t)(GPSCFG_ROW2_Y + 40), "Rychl. faktor [%]");
    dlabel(30, 278, "Zpoždění");
    static const char *const NOTE[3] = {
        "Zpoždění = délka / (c * faktor), c = 0,2998 m/ns. Posílá se do přijímače (UBX-CFG-TP5",
        "antCableDelay): modul posune pulz 1PPS dopředu, aby odpovídal anténě, ne konci kabelu.",
        "Smyčka GPSDO je relativní: zpoždění mění polohu pulzu proti UTC, ne její stabilitu.",
    };
    for (int i = 0; i < 3; i++)
        prim_draw_text((prim_point_t){30, (int16_t)(GPSCFG_NOTE.y + 28 + 26 * i)}, NOTE[i],
                       &ui_font_sans_16, i == 2 ? UI_COLOR_INK_3 : UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
    gpscfg_draw_btns();
    { ui_button_t tb = {.rect = GPSCFG_TS_BTN, .variant = UI_BUTTON_NORMAL, .label = "RAZÍTKA UTC >"}; ui_button_render(&tb); }
    (void)gpscfg_draw_vals(1);
    present_now();
}

/* Dotek v okne NASTAVENI GPS. Vraci true, kdyz se trefil do ovladace. */
static bool gpscfg_touch(int16_t x, int16_t y)
{
    int changed = 0, redraw_btns = 0;
    int32_t dm = g_gps_cable_dm, vf = gpscfg_vf();
    const int32_t st = (int32_t)GPSCFG_STEP_DM[s_gpscfg_step];
    if (in_rect(x, y, GPSCFG_L_MINUS))      { dm -= st; changed = 1; }
    else if (in_rect(x, y, GPSCFG_L_PLUS))  { dm += st; changed = 1; }
    else if (in_rect(x, y, GPSCFG_L_STEP))  { s_gpscfg_step = (uint8_t)((s_gpscfg_step + 1u) % 3u); redraw_btns = 1; }
    else if (in_rect(x, y, GPSCFG_V_MINUS)) { vf -= 1; changed = 1; redraw_btns = 1; }
    else if (in_rect(x, y, GPSCFG_V_PLUS))  { vf += 1; changed = 1; redraw_btns = 1; }
    else if (in_rect(x, y, GPSCFG_V_PRESET)) {
        unsigned nx = 0;                                   /* dalsi preset za aktualnim; mimo tabulku -> prvni */
        for (unsigned i = 0; i < GPSCFG_PRESET_N; i++) if (GPSCFG_PRESETS[i].vf == (uint8_t)vf) nx = (i + 1u) % GPSCFG_PRESET_N;
        vf = GPSCFG_PRESETS[nx].vf; changed = 1; redraw_btns = 1;
    } else return false;
    if (changed) {
        if (dm < 0) dm = 0;
        if (dm > (int32_t)GPS_CABLE_DM_MAX) dm = (int32_t)GPS_CABLE_DM_MAX;
        if (vf < 50) vf = 50;
        if (vf > 99) vf = 99;
        g_gps_cable_dm = (uint16_t)dm;
        g_gps_cable_vf = (uint8_t)vf;
        gps_cable_changed();
    }
    prim_set_target(&s_fb); prim_reset_clip();
    if (redraw_btns) gpscfg_draw_btns();
    (void)gpscfg_draw_vals(1);
    present_now();
    return true;
}

/* ── Kalibrace (s_view=15): editovatelne konstanty AD8307 + ADS delice. ──────
 * Tap na -/+ meni g_calib HNED (zive - promita se do RF dBm / 12V-5V napeti
 * uz na dalsim vzorku), tlacitko ULOZIT persistuje do W25Q CALIB store
 * (calib_save, blokujici erase+write). ADC3 VREF + TDC krok zustavaji
 * read-only (HW konstanty, nejde je kalibrovat timto mechanismem). */

/* TODO #11(1b) HOTOVO 2026-07-19: radky 104/144/184/224 (roztec 40) -> 110/176/
 * 242/308 (roztec 66), tlacitka 50x34 -> 60x60 (7,0 mm, na hranici doporuceneho
 * minima). Vetsi roztec uvolnila 2 readonly radky (VREF/TDC) + status na
 * spodek karty — viz app_gpsdo_render_kalib. */
static const struct { volatile float *val; float step, lo, hi; int decimals;
                      const char *label, *unit; int16_t y; } KALIB_ROWS[5] = {
    /* 2026-10-11: AD8307 na teto desce NENI osazen (RF_LEVEL_HW_PRESENT 0), jeho dva radky byly k nicemu. Misto nich
     * jsou delice OCXO Vc (AIN0) a VBUS (AIN1), ktere dosud nesly kalibrovat. Hodnoty AD8307 zustavaji v g_calib/blobu. */
#if RF_LEVEL_HW_PRESENT
    { &g_calib.ad8307_slope_mv_db,     0.5f,  10.0f,   40.0f, 1, "AD8307 slope",     "mV/dB", 110 },
    { &g_calib.ad8307_intercept_dbm,   0.5f, -100.0f, -60.0f, 1, "AD8307 intercept", "dBm",   176 },
#else
    { &g_calib.gain_vc,                0.001f, 0.200f,  4.000f, 3, "AIN0 OCXO Vc gain", "x",   110 },
    { &g_calib.gain_vbus,              0.005f, 5.000f, 40.000f, 3, "AIN1 VBUS gain",    "x",   176 },
#endif
    /* 🔴 2026-10-02: rozsahy preskalovany na skutecne delice AIN2(+3V3)/AIN3(+5V)
     * z netlistu FPGA_Module_2_1 (viz calib.c) - default gain_12v~2,0, gain_5v~1,4545,
     * puvodni rozsahy (4,000-5,500 / 1,500-2,500) byly pro neexistujici delice. */
    { &g_calib.gain_12v,               0.001f, 1.000f, 3.000f, 3, "AIN2 +3V3 gain",    "x",   242 },
    { &g_calib.gain_5v,                0.001f, 1.500f, 2.500f, 3, "AIN3 5V gain",      "x",   308 },
    /* STATUS #322: korekce VBAT na napeti baterie (dioda D3 + chyba ADC). Zmena se projevi pri dalsim prevodu VBAT (1 s, dokud je okno otevrene). */
    { &g_calib.vbat_corr_mv,           0.1f, -200.0f, 400.0f, 1, "VBAT korekce",         "mV",  374 },
};
#define KALIB_ROW_N 5
#define KALIB_BTN_W 60
#define KALIB_BTN_H 60
#define KALIB_MINUS_X 588
#define KALIB_PLUS_X  656
static prim_rect_t kalib_minus_rect(int16_t y) { return (prim_rect_t){KALIB_MINUS_X, (int16_t)(y - 30), KALIB_BTN_W, KALIB_BTN_H}; }
static prim_rect_t kalib_plus_rect(int16_t y)  { return (prim_rect_t){KALIB_PLUS_X,  (int16_t)(y - 30), KALIB_BTN_W, KALIB_BTN_H}; }

/* ── Hit-slop tlacitek -/+ ──────────────────────────────────────────────────
 * I po zvetseni na 60x60 (7,0 mm) pridavame drobny hit-slop do volneho mista:
 *   - vodorovne: MINUS az k boxu hodnoty (ten konci na x=572), PLUS az k
 *     vnitrnimu okraji karty (DG_LX+764-14 = 768); mezeru mezi tlacitky
 *     delime na pul (hranice 652), aby si nekradla doteky,
 *   - svisle +-3 px = na pul mezery mezi radky (roztec radku 66, tlacitko 60). */
#define KALIB_HIT_SY   3
#define KALIB_HIT_MID  652                       /* delici cara mezi -/+ */
static prim_rect_t kalib_minus_hit(int16_t y)
{
    return (prim_rect_t){576, (int16_t)(y - 30 - KALIB_HIT_SY),
                         KALIB_HIT_MID - 576, KALIB_BTN_H + 2 * KALIB_HIT_SY};
}
static prim_rect_t kalib_plus_hit(int16_t y)
{
    return (prim_rect_t){KALIB_HIT_MID, (int16_t)(y - 30 - KALIB_HIT_SY),
                         768 - KALIB_HIT_MID, KALIB_BTN_H + 2 * KALIB_HIT_SY};
}
static const prim_rect_t KALIB_SAVE_RECT = {18, 417, 220, 61};
static const prim_rect_t KALIB_AUTOCAL_RECT = {260, 417, 210, 61};   /* AUTO-CAL self-check */
static const prim_rect_t KALIB_WIZ_RECT = {482, 417, 158, 61};       /* -> pruvodce (s_view=40) */
static uint32_t s_kalib_spin_frame = 0;   /* pro spinner ikonu pri ULOZIT (item 6) */

static void kalib_row_redraw(int i)
{
    char vb[16], full[24];
    fmt_fixed(vb, sizeof vb, *KALIB_ROWS[i].val, KALIB_ROWS[i].decimals);
    snprintf(full, sizeof full, "%s %s", vb, KALIB_ROWS[i].unit);
    /* boxw=312: box konci na x=572, 16 px pred KALIB_MINUS_X(588) — siriji by
     * kazdy redraw hodnoty prekryl/smazal levy okraj tlacitka MINUS. */
    dtext((int16_t)(DG_LLBL + 230), KALIB_ROWS[i].y, 312, full, UI_COLOR_ACC, &ui_font_mono_18);
}

/* ── Akcelerace kroku pri DRZENI -/+ (Kalibrace, Pruvodce) ───────────────────────
 * Jednotlivy krok je nejmensi (1 mV v pruvodci, 0,001 u gainu); cim dele se -/+ drzi, tim vetsi nasobek:
 * <2 s x1, <5 s x10, <8 s x100, dele x1000. Drzeni se pozna podle toho, ze se volani opakuje s odstupem
 * <= 400 ms (auto-repeat UiTasku jede po 70-350 ms); pauza nebo jednotlive klepnuti nasobek vrati na x1. */
static uint32_t s_pm_last_ms, s_pm_start_ms;
static float pm_hold_mult(void)
{
    const uint32_t now = HAL_GetTick();
    if ((uint32_t)(now - s_pm_last_ms) > 400u) s_pm_start_ms = now;
    s_pm_last_ms = now;
    const uint32_t held = now - s_pm_start_ms;
    if (held >= 8000u) return 1000.0f;
    if (held >= 5000u) return 100.0f;
    if (held >= 2000u) return 10.0f;
    return 1.0f;
}

/* Status/napoveda radek: prazdne/vychozi = staticka napoveda (bylo samostatnym
 * radkem "Zmena se projevi..." — sloucen sem, uvolnil misto pro vetsi tlacitka).
 * Po editaci WARN "Zmeneno...", po ULOZIT OK/BAD vysledek zapisu. */
static void kalib_status_redraw(const char *msg, prim_color_t col)
{
    if (!msg || !msg[0]) { msg = "Změna se projeví ihned; ULOŽIT zapíše do W25Q (přežije reset)."; col = UI_COLOR_INK_4; }
    dtext(DG_LLBL, 402, 550, msg, col, &ui_font_sans_16);   /* 550 px: konci pred tlacitky -/+ 5. radku (x 588) */
}

/* Krok jedne polozky o step (smer +1/-1), clamp <lo,hi>, prekresli jen tu
 * hodnotu + status radek (bez ulozeni - to az tlacitko ULOZIT). */
static void kalib_step(int i, int dir)
{
    float v = *KALIB_ROWS[i].val + (float)dir * KALIB_ROWS[i].step * pm_hold_mult();
    if (v < KALIB_ROWS[i].lo) v = KALIB_ROWS[i].lo;
    if (v > KALIB_ROWS[i].hi) v = KALIB_ROWS[i].hi;
    *KALIB_ROWS[i].val = v;
    prim_set_target(&s_fb);
    prim_reset_clip();
    kalib_row_redraw(i);
    kalib_status_redraw("Změněno (neuloženo): ULOŽIT pro trvalý zápis.", UI_COLOR_WARN);
    present_now();
}

static void app_gpsdo_render_kalib(void)
{
    window_prep();
    view_set(15);
    window_chrome("KALIBRACE", WIN_TITLE_Y);
    ui_button_t save = {.rect = KALIB_SAVE_RECT, .variant = UI_BUTTON_ACTIVE, .label = "ULOŽIT"};
    ui_button_render(&save);
    ui_button_t acb = {.rect = KALIB_AUTOCAL_RECT, .variant = UI_BUTTON_NORMAL, .label = "AUTO-CAL"};
    ui_button_render(&acb);
    ui_button_t wzb = {.rect = KALIB_WIZ_RECT, .variant = UI_BUTTON_NORMAL, .label = "PRŮVODCE >"};
    ui_button_render(&wzb);
    /* Karta 348 px (bylo 320) — 4 radky s 60px tlacitky (roztec66, radek1..4
     * konci 308+30=338) + 2 readonly radky (346/374) + status (402) uz presahly
     * puvodnich 320; 348 je konci presne pred paticnkou (62+348=410, footer 417). */
    ui_card_t c = {.rect = {DG_LX, 62, 764, 348}, .header_label = "Kalibrační konstanty"};
    ui_card_render_chrome(&c);

    for (int i = 0; i < KALIB_ROW_N; i++) {
        int16_t yy = KALIB_ROWS[i].y;
        prim_draw_text((prim_point_t){DG_LLBL, yy}, KALIB_ROWS[i].label, &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        ui_button_t mb = {.rect = kalib_minus_rect(yy), .variant = UI_BUTTON_NORMAL, .label = "-"};
        ui_button_render(&mb);
        ui_button_t pb = {.rect = kalib_plus_rect(yy), .variant = UI_BUTTON_NORMAL, .label = "+"};
        ui_button_render(&pb);
        kalib_row_redraw(i);
    }
    /* Dva read-only radky (ADC3 VREF, "TDC jemny krok 2,5 ns") ustoupily 5. radku VBAT; druhy z nich byl navic zastaraly
     * (TDC je od FW 0x0400 carry chain ~105 ps, ne 4fazovy vernier 2,5 ns). VREF: UART `adcraw`, TDC: UART `tdc`. */

    kalib_status_redraw(NULL, UI_COLOR_INK_4);   /* NULL -> vychozi napoveda */
    present_now();
}

/* Maly radek "label: hodnota" v kartach novych oken. */
static void kv_row(int16_t y, const char *k, const char *v, prim_color_t vc)
{
    prim_draw_text((prim_point_t){DG_LLBL, y}, k, &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    prim_draw_text((prim_point_t){(int16_t)(DG_LLBL + 250), y}, v, &ui_font_mono_18, vc, PRIM_ALIGN_LEFT);
}

/* Totez, ale pro ZIVE prekreslovane radky: nejdriv vycisti box hodnoty. Bez toho
 * by kratsi nova hodnota nechala ocas te predchozi ("1234 / 20" pres "1234 / 2043136")
 * a diky dirty-rect copy-forwardu by tam ten ocas i zustal. Label se nemeni ->
 * prekresluje se jen hodnota. Sirka 380 = po pravy vnitrni okraj karty
 * DG_CARD_FULL_B (DG_LX+764-14 minus DG_LLBL+250), vyska kryje ascent+descent
 * mono_18 (glyf zacina ~y-18, descender ~y+4). */
/* ── Mini prouzek v PRAVE MARŽI KV radku (sdileny) ──────────────────────────
 * 🔴 Vyuziva pruh **x 662..768**, ktery `kv_row_live` NECISTI (jeho box konci na
 * 660) — na kazdem radku je tedy 108 px volne sirky, kam se vejde prouzek plus
 * cislo, aniz by se hnulo rozlozeni. Proto si ho ale MUSI vycistit sam.
 *
 * `pct < 0` = "hodnota nedava smysl" -> prazdna stopa + `label` sede. Zamerne se
 * NEkresli 0 %: prazdno a nula znamenaji u merici veliciny neco jineho. */
#define KVBAR_X   662
#define KVBAR_W   62

static void kv_margin_bar(int16_t base_y, int pct, prim_color_t c, const char *label)
{
    prim_fill_rect((prim_rect_t){KVBAR_X, (int16_t)(base_y - 14), 106, 18},
                   UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_rect_t tr = {KVBAR_X, (int16_t)(base_y - 12), KVBAR_W, 12};
    prim_fill_rect_rounded(tr, 3, UI_COLOR_INK_5, PRIM_BLEND_OVER);
    if (pct >= 0) {
        if (pct > 100) pct = 100;
        int16_t w = (int16_t)(((int32_t)pct * (KVBAR_W - 2)) / 100);
        if (w > 0)
            prim_fill_rect_rounded((prim_rect_t){(int16_t)(tr.x + 1), (int16_t)(tr.y + 1),
                                                 w, (int16_t)(tr.h - 2)}, 2, c, PRIM_BLEND_OVER);
    }
    if (label && label[0])
        prim_draw_text((prim_point_t){768, base_y}, label, &ui_font_mono_16,
                       (pct >= 0) ? c : UI_COLOR_INK_4, PRIM_ALIGN_RIGHT);
}

static void kv_row_live(int16_t y, const char *k, const char *v, prim_color_t vc, int first)
{
    prim_fill_rect((prim_rect_t){(int16_t)(DG_LLBL + 250), (int16_t)(y - 22), 380, 30},
                   UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    if (first)
        prim_draw_text((prim_point_t){DG_LLBL, y}, k, &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    prim_draw_text((prim_point_t){(int16_t)(DG_LLBL + 250), y}, v, &ui_font_mono_18, vc, PRIM_ALIGN_LEFT);
}

/* Zive prekresleni JEN hodnoty s UZKYM clear boxem (210 px) — nezasahne do prvku
 * vpravo (OCXO budik v Holdoveru je od x=506; sirsi kv_row_live/380 by ho mazal).
 * Label kresli volajici jednou pres kv_row (na first) — tady se NEprekresluje,
 * aby se AA hrany labelu nescitaly. */
static void kv_row_narrow(int16_t y, const char *v, prim_color_t vc)
{
    prim_fill_rect((prim_rect_t){(int16_t)(DG_LLBL + 250), (int16_t)(y - 22), 210, 30},
                   UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_draw_text((prim_point_t){(int16_t)(DG_LLBL + 250), y}, v, &ui_font_mono_18, vc, PRIM_ALIGN_LEFT);
}

/* ── Holdover (s_view=16): stav disciplinace GPSDO (WARMUP/LOCK/HOLDOVER) z GPS
 * fixu + FPGA linku + timepulse. Zive (uptime tik). Zdroj OCXO teploty = 0x49. ── */
/* ── OCXO analogovy budik ladiciho napeti (Vc = AIN0, efekt FX_OCXO_GAUGE) ────
 * Pulkruhovy budik na PRAVE strane karty Holdover. Rozsah 0..OCXO_VC_FS_MV,
 * barevne zony (zelena stred = OK, amber, cervena u railu = OCXO dojizdi z
 * rozsahu EFC). Rychlejsi cteni "jsem u railu?" nez z holeho cisla. Uhly:
 * 180°=levy=min, 0°=pravy=max (ring_sector konvence: 0°=vychod, CCW). ⚠️ Arc i
 * rucicka jdou pres prim_internal_blend_px (mimo mark_dirty) -> spolehaji na
 * predchozi clear (fill REPLACE) kvuli copy-forwardu pres 3 buffery. */
#define OCXO_VC_FS_MV  5000        /* plny rozsah budiku [mV] (~0..5 V EFC) */
#define OCXO_G_CX      606
#define OCXO_G_CY      262
#define OCXO_G_R       94

/* Barevny obloukovy pas jako thick polyline — LEVNE. prim_draw_arc (ring_sector)
 * dela atan2f PER PIXEL pres cely bbox oblouku (~35k px/oblouk x 5 = desitky ms
 * na prekresleni budiku!); tady jen ~pocet segmentu thick line. r = stredni
 * polomer (tloustka th centrovana). Uhly: 0°=vpravo, CCW (jako ring_sector). */
static void gauge_arc(prim_point_t ctr, int16_t r, int16_t th, int a0, int a1, prim_color_t col)
{
    int steps = (a1 - a0) / 5; if (steps < 1) steps = 1;   /* ~5° na segment */
    prim_point_t prev = {0, 0}; int have = 0;
    for (int s = 0; s <= steps; s++) {
        float ang = (a0 + (float)(a1 - a0) * (float)s / (float)steps) * 0.01745329f;
        prim_point_t p = {(int16_t)(ctr.x + cosf(ang) * (float)r),
                          (int16_t)(ctr.y - sinf(ang) * (float)r)};
        if (have) prim_draw_line(prev, p, th, col);
        prev = p; have = 1;
    }
}

static void ocxo_gauge_draw(void)
{
    const sensor_stat_t *vc = &g_sensors[SENS_ADS0];
    float mv = vc->last; if (mv < 0.0f) mv = 0.0f;
    float v = mv / (float)OCXO_VC_FS_MV; if (v < 0.0f) v = 0.0f; else if (v > 1.0f) v = 1.0f;
    prim_point_t ctr = {OCXO_G_CX, OCXO_G_CY};

    /* Clear cele plochy budiku (arc + label + hodnota) — nese je copy-forward. */
    prim_fill_rect((prim_rect_t){OCXO_G_CX - OCXO_G_R - 6, OCXO_G_CY - OCXO_G_R - 26,
                                 2 * OCXO_G_R + 12, OCXO_G_R + 62},
                   UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_draw_text((prim_point_t){OCXO_G_CX, OCXO_G_CY - OCXO_G_R - 8}, "OCXO Vc",
                   &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_CENTER);
    /* Zonove oblouky (uhel klesa s hodnotou: min vlevo 180°, max vpravo 0°). */
    int16_t th = 12;
    int16_t ar = (int16_t)(OCXO_G_R - th / 2);                 /* stredni polomer pasu (r_out 94, r_in 82) */
    gauge_arc(ctr, ar, th, 162, 180, UI_COLOR_BAD);            /* dolni rail (cervena) */
    gauge_arc(ctr, ar, th, 135, 162, UI_COLOR_WARN);           /* amber */
    gauge_arc(ctr, ar, th,  45, 135, UI_COLOR_OK);             /* stred (zelena) */
    gauge_arc(ctr, ar, th,  18,  45, UI_COLOR_WARN);           /* amber */
    gauge_arc(ctr, ar, th,   0,  18, UI_COLOR_BAD);            /* horni rail (cervena) */
    /* Rucicka. */
    float theta = (1.0f - v) * 180.0f * 0.01745329f;          /* rad */
    prim_draw_line(ctr, (prim_point_t){(int16_t)(OCXO_G_CX + cosf(theta) * (OCXO_G_R - 14)),
                                       (int16_t)(OCXO_G_CY - sinf(theta) * (OCXO_G_R - 14))},
                   3, UI_COLOR_ACC);
    prim_fill_circle(ctr, 6, UI_COLOR_INK_2);                 /* hub */
    /* Hodnota. */
    char vb[24];
    int mvv = (int)(mv + 0.5f);
    if (vc->valid) snprintf(vb, sizeof vb, "%d,%03d V", mvv / 1000, mvv % 1000);
    else           snprintf(vb, sizeof vb, "-- (stále)");
    prim_draw_text((prim_point_t){OCXO_G_CX, OCXO_G_CY + 30}, vb, &ui_font_mono_25,
                   vc->valid ? UI_COLOR_ACC : UI_COLOR_INK_4, PRIM_ALIGN_CENTER);
}

/* ── Holdover drift-prediction kuzel (efekt FX_HOLD_CONE) ─────────────────────
 * Predpoved rozsahu frekvencni odchylky OCXO dopredu v case. Sirka obalky (a barva)
 * dle STAVU: LOCK = uzka zelena (GNSS disciplinuje), HOLDOVER = amber, roste s dobou
 * v holdoveru (nejistota), WARMUP = fialova, NO LOCK = siroka cervena. Ilustrativni
 * model — headline je simulace; realna data by dosadila zmereny drift + OCXO tempco.
 * ⚠️ Vypln/hrany jdou pres prim_internal_blend_px -> spolehaji na uvodni clear. */
#define CONE_X  30
#define CONE_Y  292
#define CONE_W  445
#define CONE_H  56
static void holdover_cone_draw(int state, uint32_t t_in_state_s)
{
    prim_fill_rect((prim_rect_t){CONE_X, CONE_Y, CONE_W, CONE_H}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    int16_t yc = (int16_t)(CONE_Y + CONE_H / 2);
    int16_t x0 = (int16_t)(CONE_X + 66);           /* "ted" (za popiskem) */
    int16_t x1 = (int16_t)(CONE_X + CONE_W - 4);   /* horizont */
    prim_draw_text((prim_point_t){CONE_X + 2, (int16_t)(yc - 7)}, "drift", &ui_font_sans_14, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    prim_draw_text((prim_point_t){CONE_X + 2, (int16_t)(yc + 11)}, "OCXO",  &ui_font_sans_14, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    prim_draw_line((prim_point_t){x0, yc}, (prim_point_t){x1, yc}, 1, UI_COLOR_LINE);   /* osa */

    float wf; prim_color_t cc;                     /* pulsirka obalky (0..1) + barva dle stavu */
    switch (state) {
    case 1:  wf = 0.12f; cc = UI_COLOR_OK; break;                                        /* LOCK */
    case 2:  wf = 0.30f + (float)t_in_state_s / 600.0f * 0.20f; if (wf > 0.92f) wf = 0.92f;
             cc = UI_COLOR_WARN; break;                                                  /* HOLDOVER (roste) */
    case 0:  wf = 0.45f; cc = UI_COLOR_VIOLET; break;                                    /* WARMUP */
    case 4:  wf = 0.30f; cc = UI_COLOR_ACC; break;                                       /* FLL (ladeni, U05) */
    default: wf = 0.92f; cc = UI_COLOR_BAD; break;                                       /* NO LOCK */
    }
    int16_t half = (int16_t)(wf * (float)(CONE_H / 2 - 2));
    int16_t cols = (int16_t)(x1 - x0); if (cols < 1) cols = 1;
    for (int16_t c = 0; c <= cols; c++) {          /* vypln kuzele (lin. rozevreni) */
        int16_t hx = (int16_t)((int32_t)half * c / cols);
        prim_fill_rect((prim_rect_t){(int16_t)(x0 + c), (int16_t)(yc - hx), 1, (int16_t)(2 * hx + 1)},
                       PRIM_ALPHA(cc, 0x22), PRIM_BLEND_OVER);
    }
    prim_draw_line((prim_point_t){x0, yc}, (prim_point_t){x1, (int16_t)(yc - half)}, 2, cc);   /* hrany */
    prim_draw_line((prim_point_t){x0, yc}, (prim_point_t){x1, (int16_t)(yc + half)}, 2, cc);
    prim_draw_text((prim_point_t){x1, (int16_t)(CONE_Y + 13)}, "+1 h", &ui_font_sans_14, UI_COLOR_INK_4, PRIM_ALIGN_RIGHT);
}

/* ── Warm-up / stabilizace OCXO ──────────────────────────────────────────────
 * OCXO se po zapnuti ustaluje (Bliley 6891: +-0,03 ppm za 5 min, +-0,01 ppm za 15 min). "Hotovo" znamena
 * vsechno naraz:
 *   1) teplota plaste OCXO (0x49) je platna,
 *   2) pec topi: dT = T(0x49) - T(deska 0x48) >= MON_OCXO_DT_MIN_C (jako monitor "pec netopi"); bez teploty
 *      desky se dT nehodnoti,
 *   3) uptime >= WARMUP_MIN_S_POR (900 s) po zapnuti napajeni (POR/BOR v g_reset_rsr), jinak
 *      WARMUP_MIN_S_RST (300 s): po resetu STM OCXO bezi dal, uptime neni jeho stari,
 *   4) sklon plaste |dT/dt| < WARMUP_SLOPE (0,3 C/min, okno 120 s z RAM historie sensor_hist).
 * Sklon meri dohrivani plaste a desky, ne regulaci pece: frekvence byla v +-10 ppb uz od ~160 s, kdy sklon
 * byl +4,8 C/min (docs/MERENI_A_KALIBRACE.md, "Kriterium teplota neustalena"). Prah 0,3 C/min = <= 1 ppb za
 * 10 min pri teplotni vazbe 3x vetsi nez datasheet (0,09 ppb/C). Sklon [°C/min] vraci ve *slope (smi byt NULL). */
#define WARMUP_MIN_S_POR 900u     /* min. uptime po zapnuti napajeni (Bliley 6891: +-0,01 ppm za 15 min) [s] */
#define WARMUP_MIN_S_RST 300u     /* po resetu pri zapnutem napajeni: OCXO bezi dal (+-0,03 ppm za 5 min) [s] */
#define WARMUP_SLOPE     0.3f     /* prah ustaleni plaste [°C/min]: <= 1 ppb / 10 min pri 3x vetsi vazbe nez datasheet */
static int warmup_ready(float *slope_c_min)
{
    float buf[16], mn, mx; int32_t span = 0;
    int n = sensor_hist_series(SENS_T49, 120, buf, 16, &mn, &mx, NULL, &span);
    float slope = (n >= 2 && span > 0) ? (buf[n - 1] - buf[0]) / (float)span * 60.0f : 0.0f;
    if (slope_c_min) *slope_c_min = slope;
    float a = slope < 0 ? -slope : slope;
    /* Bez platne teploty plaste nelze tvrdit "ustaleno"; pec musi topit (dT plast-deska, jako monitor
     * `g_mon_ocxo_dt_bad`): mrtva pec s ustalenou teplotou by jinak mela sklon 0 a hlaska by zmizela.
     * Deska (0x48, I2C4) muze chybet -> bez dT se jen nehodnoti, ne zakazuje. */
    float dt;
    if (!g_sensors[SENS_T49].valid) return 0;
    if (mon_ocxo_dt(&dt) && dt < MON_OCXO_DT_MIN_C) return 0;
    const uint32_t min_s = (g_reset_rsr & (RCC_RSR_PORRSTF | RCC_RSR_BORRSTF)) ? WARMUP_MIN_S_POR : WARMUP_MIN_S_RST;
    return (g_uptime_s >= min_s) && (a < WARMUP_SLOPE);
}

static void app_gpsdo_render_holdover(void)
{
    int first = window_first(16);
    static char c_st[16], c_gps[24], c_tp[16], c_ocxo[16], c_since[20];
    static int32_t s_last_vc = -99999;   /* posl. vykreslene Vc [mV] pro OCXO budik */
    if (first) {
        view_set(16);
        window_chrome("HOLDOVER", WIN_TITLE_Y);
        ui_card_t c = {.rect = DG_CARD_FULL_TALL, .header_label = "Stav disciplinace GPSDO"};
        ui_card_render_chrome(&c);
        prim_draw_text((prim_point_t){DG_LLBL, 122}, "Režim:", &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        /* ⚠️ baseline 344 -> 352 (HW pruchod 2026-08-15): sans_18 ma ascent 18,
         * takze text zacinal na 326 a lezel UVNITR drift-kuzele (CONE_Y 286..338).
         * Kuzel zaroven posunut na 282..328 -> text 334..357, karta konci 362. */
        prim_draw_text((prim_point_t){DG_LLBL, 384},
                       "FLL=ladění  LOCK=PLL na 1PPS  HOLDOVER=bez 1PPS, drží DAC  WARMUP=náběh OCXO",
                       &ui_font_sans_16, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        c_st[0] = c_gps[0] = c_tp[0] = c_ocxo[0] = c_since[0] = '\0';
    }
    gps_data_t g; gps_get(&g);
    /* U05 (revize UI 2026-11-26): rezim a doba v nem ze SMYCKY GPSDO (gpsdo_get), jako okno GPSDO TIE.
     * Do te doby si okno odvozovalo vlastni stav z GPS fixu a dobu pocitalo od sveho otevreni (ukazalo
     * 2 s, smycka byla v LOCK 342 s) -- a z te doby kreslilo i kuzel holdoveru. */
    float wslope; int warm = warmup_ready(&wslope);
    gpsdo_status_t gs; gpsdo_get(&gs);
    int st; const char *sl; prim_color_t sc;
    if      (gs.state == GPSDO_LOCK) { st = 1; sl = "LOCK";     sc = UI_COLOR_OK; }
    else if (gs.state == GPSDO_HOLD) { st = 2; sl = "HOLDOVER"; sc = UI_COLOR_WARN; }
    else if (gs.state == GPSDO_FLL)  { st = 4; sl = "FLL";      sc = UI_COLOR_ACC; }
    else if (!warm)                  { st = 0; sl = "WARMUP";   sc = UI_COLOR_VIOLET; }
    else                             { st = 3; sl = "NO LOCK";  sc = UI_COLOR_BAD; }
    const uint32_t st_s = gs.state_s;

    if (first || dchg(c_st, sizeof c_st, sl)) {
        prim_fill_rect((prim_rect_t){(int16_t)(DG_LLBL + 120), 98, 260, 34}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        prim_draw_text((prim_point_t){(int16_t)(DG_LLBL + 120), 124}, sl, &ui_font_mono_25, sc, PRIM_ALIGN_LEFT);
    }
    char b[48];
    snprintf(b, sizeof b, "%s", g.valid ? (g.fix_mode == 3 ? "3D fix" : "2D fix") : (g.fixes > 0 ? "ztracen" : "žádný"));
    { prim_color_t vc = g.valid ? UI_COLOR_OK : UI_COLOR_INK_2; int chg = dchg(c_gps, sizeof c_gps, b);
      if (first) kv_row(160, "GPS lock:", b, vc); else if (chg) kv_row_narrow(160, b, vc); }
    snprintf(b, sizeof b, "%s", g.fix_quality ? "1PPS (FPGA)" : "10 Hz bez fixu");
    { prim_color_t vc = g.fix_quality ? UI_COLOR_OK : UI_COLOR_WARN; int chg = dchg(c_tp, sizeof c_tp, b);
      if (first) kv_row(196, "Timepulse:", b, vc); else if (chg) kv_row_narrow(196, b, vc); }
    /* fmt_temp (stejne jako Diagnostika) — driv se tu formatovalo inline
     * a rozchazelo se to se zbytkem UI ve DVOU vecech:
     *   1) desetinna CARKA misto tecky (jedine takove misto v celem UI),
     *   2) u ZAPORNYCH hodnot to davalo nesmysl: (long)(-5.3) = -5, zbytek
     *      (-5.3 - -5)*10 = -3 => "-5,-3 C"; pro -0.5 dokonce "0,-5 C" (ztrata
     *      znamenka). OCXO sice zaporne nebude, ale byla to tikajici mina. */
    /* OCXO teplota + tepelny sklon (warm-up indikator): "45.2 C +0.03/m". */
    { const sensor_stat_t *o = &g_sensors[SENS_T49];
      if (o->valid) { char t[20]; fmt_temp(t, sizeof t, o->last);
                      float a = wslope < 0 ? -wslope : wslope; int ai = (int)a;
                      int af = (int)((a - (float)ai) * 100.0f + 0.5f);
                      snprintf(b, sizeof b, "%s %c%d.%02d/m", t, wslope < 0 ? '-' : '+', ai, af); }
      else          snprintf(b, sizeof b, "--");
      prim_color_t oc = warm ? UI_COLOR_INK_2 : UI_COLOR_VIOLET;   /* fialova dokud nabiha */
      int chg = dchg(c_ocxo, sizeof c_ocxo, b);
      if (first) kv_row(232, "OCXO tepl.:", b, oc); else if (chg) kv_row_narrow(232, b, oc); }
    screen_main_fmt_dur(b, (int)sizeof b, (int32_t)st_s);   /* U05: doba ve stavu smycky (s / min / h / d) */
    int since_chg = dchg(c_since, sizeof c_since, b);
    if (first) kv_row(268, "V režimu:", b, UI_COLOR_INK_2); else if (since_chg) kv_row_narrow(268, b, UI_COLOR_INK_2);
    if ((g_fx_enabled & FX_HOLD_CONE) && (first || since_chg))   /* drift-prediction kuzel (efekt) */
        holdover_cone_draw(st, st_s);
    if (g_fx_enabled & FX_OCXO_GAUGE) {          /* analogovy budik OCXO Vc (efekt) */
        int32_t mv = (int32_t)(g_sensors[SENS_ADS0].last + 0.5f);
        int32_t d = mv - s_last_vc; if (d < 0) d = -d;
        if (first || d >= 15) { s_last_vc = mv; ocxo_gauge_draw(); }   /* prah 15 mV -> mene per-pixel arc redraw */
    }
    present_now();
}

/* ── Self-survey (s_view=32): firmwarove prumerovani polohy (Welford) ─────────
 * Prumeruje lat/lon/alt z platnych fixu. START posle i UBX-CFG-TMODE2 (survey-in,
 * best-effort — timing RX). Akumulace bezi na pozadi (app_gpsdo_tick) i mimo okno.
 * 🔴 `spread_m` je smerodatna odchylka JEDNOTLIVYCH fixu (F-0162), NE chyba
 * prumeru: s N neklesa, konverguje k rozptylu fixu daneho mista. Do 2026-09-26
 * se tu tvrdilo „konvergence (klesa s N)" a okno ji barvilo zelene pod 2 m,
 * takze barva zavisela na miste, ne na delce pruzkumu. Chyba prumeru by byla
 * sigma/sqrt(N_eff), jenze fixy GPS jsou autokorelovane v minutach az hodinach
 * a N_eff z poctu fixu poctive odhadnout nejde — proto se nezobrazuje vubec.
 * `SURVEY_ACC_MM` je mez pro UBX `svinAccLimit` (ta se tyka prumeru), ne prah
 * pro tuto hodnotu. */
#define SURVEY_MIN_DUR_S   3600u    /* UBX svinMinDur */
#define SURVEY_ACC_MM      2500u    /* UBX svinAccLimit (2,5 m) */
static struct {
    uint8_t  active;
    uint32_t n;
    uint32_t t_start_s;
    uint32_t last_fixes;           /* posl. videny g.fixes -> pocitej jen NOVE fixy */
    double   mlat, mlon, malt;      /* running mean (deg / m) */
    double   m2lat, m2lon;          /* Welford M2 (horizontalni rozptyl) */
    float    spread_m;              /* horiz. sigma jednotlivych fixu [m] (NE chyba prumeru) */
} s_survey;

static void survey_accumulate(void)
{
    if (!s_survey.active) return;
    gps_data_t g; gps_get(&g);
    if (!g.valid || g.fixes == s_survey.last_fixes) return;   /* jen NOVY fix (ne 2x tyz) */
    s_survey.last_fixes = g.fixes;
    /* 🔑 Tohle je duvod cele zmeny na e7 (F-0070): Welford tu akumuluje v `double`,
     * ale kvantizace byla uz ve VSTUPU, takze rozptyl nesel pod ~0,42 m. */
    double lat = (double)g.lat_e7 * 1e-7, lon = (double)g.lon_e7 * 1e-7, alt = g.alt_m;
    s_survey.n++;
    double dlat = lat - s_survey.mlat; s_survey.mlat += dlat / (double)s_survey.n;
    s_survey.m2lat += dlat * (lat - s_survey.mlat);
    double dlon = lon - s_survey.mlon; s_survey.mlon += dlon / (double)s_survey.n;
    s_survey.m2lon += dlon * (lon - s_survey.mlon);
    double dalt = alt - s_survey.malt; s_survey.malt += dalt / (double)s_survey.n;
    if (s_survey.n >= 2) {                       /* std [deg]->[m]: lat 111320, lon *cos(lat) */
        double slat = sqrt(s_survey.m2lat / (double)s_survey.n) * 111320.0;
        double clat = cos(s_survey.mlat * 0.0174532925);
        double slon = sqrt(s_survey.m2lon / (double)s_survey.n) * 111320.0 * clat;
        s_survey.spread_m = (float)sqrt(slat * slat + slon * slon);
    }
}
static void survey_start(void)
{
    memset(&s_survey, 0, sizeof s_survey);
    s_survey.active = 1;
    s_survey.t_start_s = g_uptime_s;
    gps_survey_in_cmd(SURVEY_MIN_DUR_S, SURVEY_ACC_MM);   /* best-effort (timing RX) */
}
static void survey_stop(void)
{
    s_survey.active = 0;
    gps_survey_disable_cmd();
    if (s_survey.n >= 2) {   /* persist vysledek do syscfg flash (prezije power-cycle) */
        /* ⚠️ S2: g_survey_lat/lon jsou double (8 B = 2 STR). defaultTask (Normal, syscfg
         * flash save) muze preemptnout tenhle UiTask (BelowNormal) uprostred zapisu ->
         * trhany double -> nesmyslna souradnice do flashe. Kriticka sekce udela CELY
         * publish atomicky. Ctenar (syscfg) chranit netreba: UiTask (nizsi prio) ho
         * nemuze preemptnout, takze jeho cteni je vuci nam atomicke. valid nakonec. */
        taskENTER_CRITICAL();
        g_survey_n      = s_survey.n;
        g_survey_lat    = s_survey.mlat;
        g_survey_lon    = s_survey.mlon;
        g_survey_alt    = (float)s_survey.malt;
        g_survey_spread = s_survey.spread_m;
        g_survey_valid  = 1;
        taskEXIT_CRITICAL();
    }
}

static const prim_rect_t SURVEY_BTN = {18, 417, 220, 61};   /* START/STOP */

static void app_gpsdo_render_survey(void)
{
    int first = window_first(32);
    static char c_st[16], c_n[28], c_sp[20], c_pos[44];
    if (first) {
        view_set(32);
        window_chrome("SELF-SURVEY", WIN_TITLE_Y);
        ui_card_t c = {.rect = DG_CARD_FULL_B, .header_label = "Průměrování polohy"};
        ui_card_render_chrome(&c);
        prim_draw_text((prim_point_t){DG_LLBL, 344},
                       "Rozptyl = sigma jednotlivých fixu (s N neklesá). TMODE2 = best-effort (timing RX).",
                       &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        c_st[0] = c_n[0] = c_sp[0] = c_pos[0] = '\0';
        /* Neni-li zivy survey a mame ulozeny vysledek (syscfg), zobraz ho (HOTOVO). */
        if (!s_survey.active && s_survey.n == 0 && g_survey_valid) {
            s_survey.n = g_survey_n; s_survey.mlat = g_survey_lat; s_survey.mlon = g_survey_lon;
            s_survey.malt = g_survey_alt; s_survey.spread_m = g_survey_spread;
        }
    }
    ui_button_t tg = {.rect = SURVEY_BTN,
                      .variant = s_survey.active ? UI_BUTTON_STOP : UI_BUTTON_RUN,
                      .label = s_survey.active ? "STOP" : "SPUSTIT"};   /* label=AKCE (F-0141) */
    if (first) ui_button_render(&tg);
    char b[44];
    snprintf(b, sizeof b, "%s", s_survey.active ? "BĚŽÍ" : (s_survey.n ? "HOTOVO" : "nečinný"));
    if (first || dchg(c_st, sizeof c_st, b))
        kv_row_live(116, "Stav:", b, s_survey.active ? UI_COLOR_OK : (s_survey.n ? UI_COLOR_ACC : UI_COLOR_INK_3), first);
    snprintf(b, sizeof b, "%lu  (%lu s)", (unsigned long)s_survey.n,
             (unsigned long)(s_survey.active ? (g_uptime_s - s_survey.t_start_s) : 0u));
    if (first || dchg(c_n, sizeof c_n, b)) kv_row_live(152, "Vzorků:", b, UI_COLOR_INK_2, first);
    if (s_survey.n >= 2) { int mm = (int)(s_survey.spread_m * 1000.0f + 0.5f);
                           snprintf(b, sizeof b, "%d.%03d m", mm / 1000, mm % 1000); }
    else                 snprintf(b, sizeof b, "--");
    if (first || dchg(c_sp, sizeof c_sp, b))
        kv_row_live(188, "Rozptyl fixu:", b, UI_COLOR_INK_2, first);   /* neutralne: neni to verdikt (F-0162) */
    if (s_survey.n) { char la[16], lo[16];
                      fmt_ll((float)s_survey.mlat, 'N', 'S', la, sizeof la);
                      fmt_ll((float)s_survey.mlon, 'E', 'W', lo, sizeof lo);
                      snprintf(b, sizeof b, "%s %s %dm", la, lo, (int)(s_survey.malt + 0.5)); }
    else            snprintf(b, sizeof b, "--");
    if (first || dchg(c_pos, sizeof c_pos, b)) kv_row_live(224, "Poloha:", b, UI_COLOR_INK_2, first);
    present_now();
}

/* ── Okno SESTAVY (s_view=33): uloz/nacti profil nastaveni (setup.c, W25Q) ─────
 * Vyber slotu 1..N (-/+), footer ULOZIT/NACIST/SMAZAT. Staticke (prekresli se na
 * tap). NACIST aplikuje i tema/jas (jako prepinac schematu). */
static int s_setup_slot = 0;   /* 0-based, UI 1-based */
static int s_setup_msg  = 0;   /* 0=nic 1=ulozeno 2=nacteno 3=smazano 4=chyba zapisu 5=prazdny slot */

/* Dvoji potvrzeni SMAZANI — stejny vzor jako DATALOG/SD FORMAT
 * (DL_ERASE_RECT/s_dl_erase_stage). 0=idle, 1=1. potvrzeni, 2=2. potvrzeni ->
 * dalsi stisk provede. Auto-zrus po timeoutu (kontroluje se pri kazdem
 * dalsim tapu — okno je "staticke", netika) nebo jinym tapem v okne.
 * F-0141: driv mazalo OKAMZITE na jediny tap — jedina destruktivni akce
 * v cele appce bez potvrzeni (LOG/DATALOG/SD FORMAT ho maji vsechny). */
#define SETUP_ERASE_TIMEOUT_S 6u
static uint8_t  s_setup_erase_stage = 0;
static uint32_t s_setup_erase_arm_s = 0;

/* Prekresli dynamicky obsah (cislo slotu + stav + prehled obsazenych + hlaska akce). */
static void setups_render_dynamic(void)
{
    uint8_t mask = setup_used_mask();
    int used = (mask >> s_setup_slot) & 1;
    /* Cislo slotu (mezi -/+). */
    prim_fill_rect((prim_rect_t){112, 120, 96, 56}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    /* sn[12] (ne [8]): slot je vzdy 1..8, ale GCC to z `int` nedokaze dovodit a hlasi
     * -Wformat-truncation. Sirsi buffer je levnejsi nez cast/klamny %.1d. */
    char sn[12]; snprintf(sn, sizeof sn, "%d", s_setup_slot + 1);
    prim_draw_text((prim_point_t){160, 162}, sn, &ui_font_mono_52, UI_COLOR_INK, PRIM_ALIGN_CENTER);
    /* Stav slotu. */
    prim_fill_rect((prim_rect_t){300, 120, 470, 34}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_draw_text((prim_point_t){300, 150}, used ? "obsazen" : "prázdný", &ui_font_mono_25,
                   used ? UI_COLOR_OK : UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
    /* Prehled vsech slotu (1..N; obsazene cislem, prazdne teckou). */
    char ov[40]; int p = 0;
    for (int i = 0; i < SETUP_N && p < (int)sizeof ov - 3; i++) {
        ov[p++] = ((mask >> i) & 1) ? (char)('1' + i) : '.';
        ov[p++] = ' ';
    }
    ov[p] = '\0';
    prim_fill_rect((prim_rect_t){300, 210, 470, 30}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_draw_text((prim_point_t){300, 234}, ov, &ui_font_mono_25, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
    /* Hlaska posledni akce (uloz/nacti/smaz) — vc. chyby zapisu do flash. */
    prim_fill_rect((prim_rect_t){40, 278, 730, 30}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    if (s_setup_msg) {
        const char *m; prim_color_t col;
        switch (s_setup_msg) {
        case 1:  m = "Uloženo.";                col = UI_COLOR_OK;    break;
        case 2:  m = "Načteno (aplikováno).";   col = UI_COLOR_OK;    break;
        case 3:  m = "Smazáno.";                col = UI_COLOR_INK_2; break;
        case 5:  m = "Slot je prázdný.";        col = UI_COLOR_WARN;  break;
        default: m = "Chyba zápisu do flash!";  col = UI_COLOR_BAD;   break;
        }
        prim_draw_text((prim_point_t){40, 300}, m, &ui_font_sans_18, col, PRIM_ALIGN_LEFT);
    }

    /* SMAZAT + dvoji potvrzeni (viz komentar u s_setup_erase_stage). Auto-zrus
     * po timeoutu — okno netika, takze se to kontroluje az pri PRISTIM tapu
     * (stejny princip jako "jiny tap zrusi armovani" u DATALOG/SD FORMAT). */
    if (s_setup_erase_stage && (g_uptime_s - s_setup_erase_arm_s) >= SETUP_ERASE_TIMEOUT_S)
        s_setup_erase_stage = 0;
    ui_button_t ber = {.rect = SETUP_ERASE_RECT,
                       .variant = s_setup_erase_stage ? UI_BUTTON_STOP : UI_BUTTON_NORMAL,
                       .label = (s_setup_erase_stage == 2) ? "SMAZAT! 2/2"
                              : (s_setup_erase_stage == 1) ? "POTVRDIT 1/2" : "SMAZAT"};
    prim_fill_rect(SETUP_ERASE_RECT, UI_COLOR_BG_0, PRIM_BLEND_REPLACE);
    ui_button_render(&ber);
    /* Varovny radek MEZI kartou (konci na 362) a patkou (zacina na 417) —
     * presne geometrie jako DATALOG (y=366/386), stejna karta DG_CARD_FULL_B. */
    bg_restore((prim_rect_t){DG_LLBL, 366, 620, 28});   /* U12 */
    if (s_setup_erase_stage)
        prim_draw_text((prim_point_t){DG_LLBL, 386},
                       (s_setup_erase_stage == 2)
                           ? "!!! DALŠÍ STISK NEVRATNÉ SMAŽE TENTO SLOT !!!"
                           : "Smaže celý slot. Potvrd 2x (jinak se po 6 s zruší).",
                       &ui_font_sans_18, UI_COLOR_BAD, PRIM_ALIGN_LEFT);
}

static void app_gpsdo_render_setups(void)
{
    int first = window_first(33);
    if (first) {
        view_set(33);
        window_chrome("SESTAVY", WIN_TITLE_Y);
        s_setup_erase_stage = 0;           /* pri vstupu do okna vzdy neaktivni */
        ui_card_t c = {.rect = DG_CARD_FULL_B, .header_label = "Uložené profily nastavení (slot 1-8)"};
        ui_card_render_chrome(&c);
        ui_button_t sm = {.rect = SET_SLOT_MINUS, .variant = UI_BUTTON_NORMAL, .label = "-"};
        ui_button_t sp = {.rect = SET_SLOT_PLUS,  .variant = UI_BUTTON_NORMAL, .label = "+"};
        ui_button_render(&sm); ui_button_render(&sp);
        prim_draw_text((prim_point_t){40, 236}, "Slot:", &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        ui_button_t bsv = {.rect = SETUP_SAVE_RECT,  .variant = UI_BUTTON_NORMAL, .label = "ULOŽIT"};
        ui_button_t bld = {.rect = SETUP_LOAD_RECT,  .variant = UI_BUTTON_NORMAL, .label = "NAČÍST"};
        ui_button_render(&bsv); ui_button_render(&bld);
        /* SETUP_ERASE_RECT kresli setups_render_dynamic() (2x potvrzeni, F-0141). */
        prim_draw_text((prim_point_t){40, 344},
                       "Profil = jas/téma/jazyk/zvuk/zóna/efekty/Math+limity. Uloženo ve W25Q.",
                       &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    }
    setups_render_dynamic();
    present_now();
}

/* ── Datalog (s_view=17): stav logovani do W25Q DATA regionu. Zatim neaktivni
 * (roadmap [[w25q-flash]]) — okno je vstupni bod, ukazuje kapacitu + JEDEC. ── */
/* Footer okna Datalog: ZAPNOUT/VYPNOUT logovani (vlevo), SMAZAT LOG (vedle),
 * ZPET vpravo (window_chrome). ⚠️ Puvodni "EXPORT NA SD" tlacitko na tomhle
 * miste (`DLOG_EXPORT_RECT`, stejny rect jako DL_TOGGLE_RECT) bylo mrtve —
 * nemelo touch handler A navic ho ZAPNOUT/VYPNOUT prekreslovalo pres sebe
 * (identicky rect), takze nebylo ani videt. Nalezeno 2026-08-17, odstraneno;
 * misto se vyuzilo pro skutecne funkcni SMAZAT LOG. Export na SD uz existuje
 * plnohodnotne v oknu SD KARTA (`SD_EXPORT_RECT`, s_view=37). */
/* ── Ovladani ulozistě a cetnosti (2026-09-07) ──────────────────────────────
 * Lezi UVNITR karty (posledni volny radek y=292..354; karta konci na 362), ne
 * ve footeru — tam uz jsou VYPNOUT/SMAZAT/ZPET a ctvrte tlacitko by se neveslo.
 * Vyska 62 px = 7,3 mm, tedy nad projektovym minimem dotykoveho cile (60 px).
 * ⚠️ Registr zameritelnych tlacitek se plni sam pres `ui_button_render`, takze
 * tyhle ovladace jsou automaticky dostupne i encoderem (pravidlo dvou cest). */
static const prim_rect_t DL_STORE_RECT  = {28, 292, 236, 62};
static const prim_rect_t DL_INT_DN_RECT = {420, 292, 66, 62};
static const prim_rect_t DL_INT_UP_RECT = {686, 292, 66, 62};

/* 🔑 Presety jsou ZAMERNE jen mocniny deseti. Rekonstrukce Allanovy pyramidy
 * z logu je exaktni prave tehdy (stage ma tau = 10^s, viz `datalog_adev_stage`),
 * takze z UI nejde vyrobit nastaveni, ktere ji tise vypne. Jina hodnota jde
 * porad zadat pres UART `datalog interval <s>` — tam se rovnou vypise varovani. */
static const uint16_t DL_INT_PRESETS[] = { 1u, 10u, 100u, 1000u };
#define DL_INT_N ((int)(sizeof DL_INT_PRESETS / sizeof DL_INT_PRESETS[0]))

static int dl_int_idx(void)
{
    uint16_t cur = datalog_period_s();
    int best = 1, bd = 0x7FFFFFFF;
    for (int i = 0; i < DL_INT_N; i++) {
        int d = (int)cur - (int)DL_INT_PRESETS[i];
        if (d < 0) d = -d;
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

static const prim_rect_t DL_TOGGLE_RECT = {18, 417, 220, 61};
static const prim_rect_t DL_ERASE_RECT  = {250, 417, 220, 61};
/* Dvoji potvrzeni SMAZANI (destruktivni, az minuty erase) — stejny vzor jako
 * SD FORMAT (SD_FORMAT_RECT/s_sd_fmt_stage). 0=idle,1=1.potvrzeni,2=2.potvrzeni
 * -> dalsi stisk posle pozadavek. Auto-zrus po timeoutu nebo jinym tapem. */
#define DL_ERASE_TIMEOUT_S 6u
static uint8_t  s_dl_erase_stage = 0;
static uint32_t s_dl_erase_arm_s = 0;

static void app_gpsdo_render_datalog(void)
{
    int first = window_first(17);
    static char c_stav[24], c_rec[40], c_seq[16], c_err[16];
    static char c_dlctl[32];   /* uloziste+interval -> prekresli jen pri zmene */
    static uint8_t c_erase = 0xFF;
    if (first) {
        view_set(17);
        window_chrome("DATALOG", WIN_TITLE_Y);
        ui_card_t c = {.rect = DG_CARD_FULL_B,
                       .header_label = "Záznam: f, teploty, Vc, DAC, GPS (32 B, kruhový log)"};   /* U12 */
        ui_card_render_chrome(&c);
        c_stav[0] = c_rec[0] = c_seq[0] = c_err[0] = '\0';
        c_erase = 0xFF;
        s_dl_erase_stage = 0;             /* pri vstupu do okna vzdy neaktivni */
    }

    datalog_status_t st;
    datalog_get_status(&st);
    char b[40];

    /* Auto-zrus armovani smazani po timeoutu (stejna bezpecnost jako SD FORMAT). */
    if (s_dl_erase_stage && (g_uptime_s - s_dl_erase_arm_s) >= DL_ERASE_TIMEOUT_S) s_dl_erase_stage = 0;

    /* Tlacitko nabizi AKCI (stejny princip jako footer RUN/STOP na hlavni
     * obrazovce): kdyz log bezi, nabizi VYPNOUT (cervene). */
    /* ── Uloziste + cetnost ────────────────────────────────────────────────
     * Prekresluje se JEN pri zmene (dchg), jinak by kazdy 2Hz tik prepisoval
     * tri tlacitka a blikalo by to. */
    {
        char ctl[32];
        snprintf(ctl, sizeof ctl, "%s|%u", datalog_store_name(datalog_get_store()),
                 (unsigned)datalog_period_s());
        if (first || dchg(c_dlctl, sizeof c_dlctl, ctl)) {
            char sb[24];
            snprintf(sb, sizeof sb, "ULOZ: %s", datalog_store_name(datalog_get_store()));
            prim_fill_rect(DL_STORE_RECT, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
            ui_button_t stb = {.rect = DL_STORE_RECT, .variant = UI_BUTTON_NORMAL, .label = sb};
            ui_button_render(&stb);

            ui_button_t dn = {.rect = DL_INT_DN_RECT, .variant = UI_BUTTON_NORMAL, .label = "-"};
            ui_button_t up = {.rect = DL_INT_UP_RECT, .variant = UI_BUTTON_NORMAL, .label = "+"};
            ui_button_render(&dn);
            ui_button_render(&up);

            /* Hodnota mezi -/+. ⚠️ Clear MUSI predchazet, jinak po zkraceni
             * textu (1000 -> 1) zustane ocas te delsi hodnoty. */
            char ib[24];
            snprintf(ib, sizeof ib, "%u s", (unsigned)datalog_period_s());
            prim_fill_rect((prim_rect_t){496, 292, 182, 62}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
            prim_draw_text((prim_point_t){587, 332}, ib, &ui_font_mono_25,
                           UI_COLOR_ACC, PRIM_ALIGN_CENTER);
            prim_draw_text((prim_point_t){587, 306}, "interval", &ui_font_sans_14,
                           UI_COLOR_INK_3, PRIM_ALIGN_CENTER);
        }
    }

    ui_button_t tg = {.rect = DL_TOGGLE_RECT,
                      .variant = st.enabled ? UI_BUTTON_STOP : UI_BUTTON_RUN,
                      .label = st.enabled ? "VYPNOUT" : "ZAPNOUT"};
    if (first) ui_button_render(&tg);

    /* SMAZAT LOG + dvoji potvrzeni. Prekresli se pri zmene stupne (i timeout). */
    if (first || s_dl_erase_stage != c_erase) {
        c_erase = s_dl_erase_stage;
        ui_button_t eb = {.rect = DL_ERASE_RECT,
                          .variant = s_dl_erase_stage ? UI_BUTTON_STOP : UI_BUTTON_NORMAL,
                          .label = (s_dl_erase_stage == 2) ? "SMAZAT! 2/2"
                                 : (s_dl_erase_stage == 1) ? "POTVRDIT 1/2" : "SMAZAT LOG"};
        prim_fill_rect(DL_ERASE_RECT, UI_COLOR_BG_0, PRIM_BLEND_REPLACE);
        ui_button_render(&eb);
        /* Varovny radek nad tlacitky, jen kdyz je armovano (stejny vzor jako
         * SD FORMAT — clear box NAD baseline, jinak zustanou duchy pri zmene
         * stupne, viz komentar tam). */
        bg_restore((prim_rect_t){DG_LLBL, 366, 620, 28});   /* U12 */
        if (s_dl_erase_stage)
            prim_draw_text((prim_point_t){DG_LLBL, 386},
                           (s_dl_erase_stage == 2)
                               ? "!!! DALŠÍ STISK SMAŽE CELÝ LOG (nevratné) !!!"
                               : "Smaže VŠECHNY záznamy. Potvrd 2x (jinak se po 6 s zruší).",
                           &ui_font_sans_18, UI_COLOR_BAD, PRIM_ALIGN_LEFT);
    }

    /* Behem mazani (az minuty, blokujici v UartTasku) to musi byt videt — jinak
     * pristroj vypada zaseknute a uzivatel zkousi mackat dal. */
    /* ⚠️ Pozadavek obsluhuje az UartTask, takze mezi stiskem a ucinkem je
     * prodleva. Bez teto hlasky vypada tlacitko mrtve — a prave to byl puvodni
     * symptom, kvuli kteremu se ta prace z UiTasku stehovala pryc. */
    if (g_qspi_req_busy || g_datalog_store_req != 0xFFu || g_datalog_period_req)
        snprintf(b, sizeof b, "PRACUJÍ... (čekej)");
    else if (g_datalog_erase_busy) snprintf(b, sizeof b, "MAŽU LOG... (čekej)");
    else snprintf(b, sizeof b, "%s (%s)", st.ready ? (st.enabled ? "BĚŽÍ" : "ZASTAVEN") : "NEDOSTUPNÉ",
                  st.backend);
    if (first || dchg(c_stav, sizeof c_stav, b))
        kv_row_live(116, "Stav:", b,
                    g_datalog_erase_busy ? UI_COLOR_WARN
                                         : (!st.ready ? UI_COLOR_BAD
                                                      : (st.enabled ? UI_COLOR_OK : UI_COLOR_WARN)), first);

    /* Zaznamy + kolik dni to pri 10 s/zaznam vydrzi nez se zacne prepisovat. */
    snprintf(b, sizeof b, "%lu / %lu%s", (unsigned long)st.records,
             (unsigned long)st.capacity_rec, st.wrapped ? " (přepis)" : "");
    if (first || dchg(c_rec, sizeof c_rec, b)) {
        kv_row_live(152, "Záznamů:", b, UI_COLOR_INK_2, first);
        /* Zaplnenost kruhoveho logu. 🔴 Po pretoceni je log TRVALE 100 % plny a
         * cislo „zaznamu" uz neroste — bez prouzku to vypada, ze se zastavil.
         * Amber prave po wrapu: od te chvile se nejstarsi data prepisuji. */
        int pct = st.capacity_rec ? (int)(((uint64_t)st.records * 100u) / st.capacity_rec) : -1;
        char pb[8];
        if (pct >= 0) snprintf(pb, sizeof pb, "%d%%", pct > 100 ? 100 : pct);
        else          snprintf(pb, sizeof pb, "--");
        kv_margin_bar(152, pct, st.wrapped ? UI_COLOR_WARN : UI_COLOR_ACC, pb);
    }

    if (first) {
        unsigned long dni = (unsigned long)((uint64_t)st.capacity_rec * datalog_period_s() / 86400u);
        /* U24 (revize UI 2026-11-26): log zabira jen ~1/3 regionu DATA (W25Q_DATALOG_SIZE), drive se ukazoval
         * cely region (63 MB), jako by log zaplnil celou flash. */
        snprintf(b, sizeof b, "%lu dní (%lu z %lu MB)", dni,
                 (unsigned long)(((uint64_t)st.capacity_rec * 32u) / (1024u * 1024u)),
                 (unsigned long)(W25Q_DATA_SIZE / (1024u * 1024u)));
        kv_row(188, "Kapacita:", b, UI_COLOR_INK_2);
    }

    snprintf(b, sizeof b, "%lu", (unsigned long)st.last_seq);
    if (first || dchg(c_seq, sizeof c_seq, b)) kv_row_live(224, "Poslední seq:", b, UI_COLOR_INK_2, first);

    snprintf(b, sizeof b, "%lu", (unsigned long)st.write_errors);
    if (first || dchg(c_err, sizeof c_err, b))
        kv_row_live(260, "Chyb zápisu:", b, st.write_errors ? UI_COLOR_WARN : UI_COLOR_INK_2, first);

    /* U12 (revize UI 2026-11-26): radek "f + teploty + Vc + GPS lock; SD karta pripravena" na baseline 344 lezel
     * v radku ovladacu (292..354) a tlacitko "-" ho prekryvalo. Obsah zaznamu je ted v hlavicce karty, zminka
     * o SD karte byla zastarala (export ma vlastni okno SD KARTA). */
    present_now();
}

/* ── Alarmy (s_view=18): monitor alarmovych udalosti (co je hlidano + pocitadla).
 * Doplnuje Nastaveni (jen globalni mute) o PREHLED co spousti alarm + historii. ── */
/* ── Pruvodce kalibraci napeti (s_view=40) ───────────────────────────────────
 * Vstup tlacitkem PRUVODCE v okne Kalibrace. Resi praktickou otazku, kterou
 * rucni krokovani gainu neresi: "pristroj ukazuje 4,827 V — je to skutecne
 * napeti, nebo je vedle delic?" Uzivatel zmeri vetev multimetrem, navoli tu
 * hodnotu a firmware dopocita gain sam.
 *
 * Matematika: `sensor_update` uklada uz PRENASOBENOU hodnotu
 * (`mv_zobrazene = mv_ads * gain`), takze syrovou hodnotu ADS znat nepotrebujeme:
 *     novy_gain = stary_gain * (skutecne / zobrazene)
 * Diky tomu je prevod nezavisly na tom, jaky gain je zrovna nastaveny. */
#define WIZ_BRANCH_N 4
static const struct {
    uint8_t sens; volatile float *gain; float nom_mv, lo_gain, hi_gain; const char *name;
} WIZ_BR[WIZ_BRANCH_N] = {
    /* 🔴 2026-10-02: AIN2 preskalovano z "12V"(gain~4,8) na "+3V3"(gain~2,0),
     * AIN3 rozsah gainu posunut na skutecnych ~1,4545 (viz calib.c). */
    { SENS_ADS2, &g_calib.gain_12v,  3300.0f, 1.500f, 2.500f, "AIN2 +3V3" },
    { SENS_ADS3, &g_calib.gain_5v,   5000.0f, 1.500f, 2.500f, "AIN3 5V"   },
    /* 2026-10-11: ladici napeti OCXO (AIN0) a VBUS (AIN1). Nominaly jen pro vychozi cil, kdyz se zatim nic nemeri. */
    { SENS_ADS0, &g_calib.gain_vc,   1900.0f, 0.200f, 4.000f, "AIN0 OCXO Vc" },
    { SENS_ADS1, &g_calib.gain_vbus, 5000.0f, 5.000f, 40.000f, "AIN1 VBUS" },
};
static int   s_wiz_br     = 0;      /* vybrana vetev */
static float s_wiz_target = 0.0f;   /* co ukazuje multimetr [mV] */

/* ⚠️ Vyska 64 px (7,5 mm) — projektove minimum dotykoveho cile je 7 mm. */
static const prim_rect_t WIZ_BRANCH_RECT = { 32,  96, 200, 64};
static const prim_rect_t WIZ_MINUS       = {560, 232,  96, 64};
static const prim_rect_t WIZ_PLUS        = {664, 232,  96, 64};
static const prim_rect_t WIZ_APPLY_RECT  = { 18, 417, 200, 61};
static const prim_rect_t WIZ_SAVE_RECT   = {230, 417, 200, 61};

/* Zobrazena hodnota vetve [mV]; 0 = zatim nezmereno. */
static float wiz_measured_mv(void)
{
    const sensor_stat_t *s = &g_sensors[WIZ_BR[s_wiz_br].sens];
    return (s->samples && s->valid) ? s->last : 0.0f;
}

/* Cil = to, co ukazuje multimetr. Pri vstupu/prepnuti vetve se nastavi na
 * aktualne merenou hodnotu, aby uzivatel jen "dojel" na spravne cislo. */
static void wiz_reset_target(void)
{
    float m = wiz_measured_mv();
    s_wiz_target = (m > 0.0f) ? m : WIZ_BR[s_wiz_br].nom_mv;
}

/* Gain, ktery by vysel z aktualniho cile. 0 = nelze spocitat. */
static float wiz_new_gain(void)
{
    float m = wiz_measured_mv();
    if (m < 100.0f) return 0.0f;                     /* nic nemerime -> nedelit */
    float g = *WIZ_BR[s_wiz_br].gain * (s_wiz_target / m);
    if (g < WIZ_BR[s_wiz_br].lo_gain || g > WIZ_BR[s_wiz_br].hi_gain) return 0.0f;
    return g;
}

static void app_gpsdo_render_wizard(void)
{
    int first = window_first(40);
    static char c_meas[24], c_tgt[24], c_gain[48];   /* stejne velke jako zdroje (viz TODO #13) */
    static int  c_br = -1;
    if (first) {
        view_set(40);
        window_chrome("PRŮVODCE KALIBRACÍ", WIN_TITLE_Y);
        ui_card_t c = {.rect = {DG_LX, 62, 764, 300},
                       .header_label = "Kalibrace děliče podle multimetru"};
        ui_card_render_chrome(&c);
        prim_draw_text((prim_point_t){260, 136}, "1. zmer větev multimetrem",
                       &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){ 32, 204}, "Přístroj měření:", &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){ 32, 272}, "2. navol, co ukazuje multimetr:", &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){ 32, 340}, "Nový gain:", &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        ui_button_t mb = {.rect = WIZ_MINUS, .variant = UI_BUTTON_NORMAL, .label = "-"};
        ui_button_t pb = {.rect = WIZ_PLUS,  .variant = UI_BUTTON_NORMAL, .label = "+"};
        ui_button_t ab = {.rect = WIZ_APPLY_RECT, .variant = UI_BUTTON_NORMAL, .label = "POUŽÍT"};
        ui_button_t sb = {.rect = WIZ_SAVE_RECT,  .variant = UI_BUTTON_NORMAL, .label = "ULOŽIT"};
        ui_button_render(&mb); ui_button_render(&pb);
        ui_button_render(&ab); ui_button_render(&sb);
        prim_draw_text((prim_point_t){DG_LLBL, 388},
                       "POUŽÍT změní gain hned (zkontroluj řádek Přístroj); ULOŽIT ho zapíše do W25Q.",
                       &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        wiz_reset_target();
        c_meas[0] = c_tgt[0] = c_gain[0] = '\0'; c_br = -1;
    }

    if (first || c_br != s_wiz_br) {
        c_br = s_wiz_br;
        ui_button_t br = {.rect = WIZ_BRANCH_RECT, .variant = UI_BUTTON_ACTIVE,
                          .label = WIZ_BR[s_wiz_br].name};
        prim_fill_rect(WIZ_BRANCH_RECT, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);   /* meni label */
        ui_button_render(&br);
    }

    char b[24], num[16];
    /* Zive merena hodnota. */
    float m = wiz_measured_mv();
    if (m > 0.0f) { fmt_fixed(num, sizeof num, m / 1000.0f, 3); snprintf(b, sizeof b, "%s V", num); }
    else          snprintf(b, sizeof b, "--");
    if (first || dchg(c_meas, sizeof c_meas, b)) {
        prim_fill_rect((prim_rect_t){300, 182, 240, 30}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        prim_draw_text((prim_point_t){300, 204}, b, &ui_font_mono_22, UI_COLOR_INK, PRIM_ALIGN_LEFT);
    }
    /* Cilova (namerena multimetrem) hodnota. */
    fmt_fixed(num, sizeof num, s_wiz_target / 1000.0f, 3);
    snprintf(b, sizeof b, "%s V", num);
    if (first || dchg(c_tgt, sizeof c_tgt, b)) {
        prim_fill_rect((prim_rect_t){300, 250, 240, 30}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        prim_draw_text((prim_point_t){300, 272}, b, &ui_font_mono_22, UI_COLOR_ACC, PRIM_ALIGN_LEFT);
    }
    /* Dopocitany gain (nebo duvod, proc to nejde). ⚠️ Vlastni buffer, NE sdilene
     * `b`: skladaji se dve `fmt_fixed` hodnoty (kazda az 15 B worst-case) a
     * pouzit `b` zaroven jako mezivysledek i cil znamenalo utnuti. `c_gain` ma
     * stejnou velikost jako zdroj — jinak by dve ruzne hodnoty se shodnym
     * prefixem vypadaly jako "beze zmeny" (viz TODO #13 o dchg cache). */
    float g = wiz_new_gain();
    char gainb[48];
    if (g > 0.0f) { char gn[16], go[16];
                    fmt_fixed(gn, sizeof gn, g, 3);
                    fmt_fixed(go, sizeof go, *WIZ_BR[s_wiz_br].gain, 3);
                    snprintf(gainb, sizeof gainb, "%s  (ted %s)", gn, go); }
    else if (m < 100.0f) snprintf(gainb, sizeof gainb, "-- (nic se neměří)");
    else                 snprintf(gainb, sizeof gainb, "-- (mimo rozsah)");
    if (first || dchg(c_gain, sizeof c_gain, gainb)) {
        prim_fill_rect((prim_rect_t){300, 318, 420, 30}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        prim_draw_text((prim_point_t){300, 340}, gainb, &ui_font_mono_18,
                       (g > 0.0f) ? UI_COLOR_OK : UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    }
    present_now();
}

/* ── Okno ANALYZA (s_view=41) ────────────────────────────────────────────────
 * Kam se to veslo: NIKAM. Footer okna MERENI je plny (MODE/JEDNOTKA/RESET/
 * CITAC/ZPET) a jeho karta ma 9 radku az k y=402. Misto natlaceni dalsich radku
 * je ANALYZA TRETI SOUROZENEC v uz existujici rotaci: dvojice CITAC <-> MERENI
 * se meni na CYKLUS CITAC -> MERENI -> ANALYZA -> CITAC. Stavajici footer
 * tlacitko jen meni popisek, takze to nestoji ANI JEDEN novy pixel.
 *
 * Obsah (vse nad daty, ktera uz sbirame — bez FPGA):
 *   ROZPOCET NEJISTOTY (#2/#51) + ROZLISENI HRADLA (#7): rozklad na prispevky
 *     (rozliseni / stabilita / reference), rozsirena U (k=2) a pocet smysluplnych
 *     cifer. To je presne to, cim se tovarni citac lisi od amaterskeho — nerekne
 *     jen cislo, ale i jak moc mu verit.
 *   DRIFT / AGING (#3): linearni proklad OCXO Vc v case z datalogu.
 *   TEMPCO (#4): proklad Vc vuci teplote OCXO. ⚠️ Funguje UZ DNES, bez FPGA —
 *     obe veliciny se loguji od zacatku.
 *
 * ⚠️ U prokladu se vedle smernice VZDY ukazuje korelace r. Bez ni nepoznas,
 * jestli spoctena smernice neco znamena, nebo je to proklad sumu; neprukazny
 * proklad (t-test korelace na 5 %, `mp_fit_significant` — prah zavisi na poctu
 * bodu) vypis oznaci misto aby tiskl vabive cislo. */
static const prim_rect_t ANA_MEAS_BTN = {452, 417, 190, 61};   /* ANALYZA -> CITAC */

/* Relativni hodnota -> citelna jednotka. Prispevky nejistoty se pohybuji pres
 * cely rozsah 1e-13..1e-6, takze pevna jednotka by byla bud samé nuly, nebo
 * nesmyslne velke cislo — meritko se proto voli podle velikosti.
 * ⚠️ Bez `%f`/`%e` (nano.specs): integer extrakce jako jinde v projektu. */
static void fmt_sci_ppb(double rel, char *b, size_t n)
{
    if (rel <= 0.0) { snprintf(b, n, "--"); return; }
    const char *u; double v;
    if      (rel >= 1e-6) { v = rel * 1e6;  u = "ppm"; }
    else if (rel >= 1e-9) { v = rel * 1e9;  u = "ppb"; }
    else                  { v = rel * 1e12; u = "ppt"; }
    char num[16];
    /* ppm (>= 1 ppm) 2 desetiny pod 10, jinak 1; ppb a ppt VZDY jen na desetiny (zadani 2026-10-18) */
    fmt_fixed(num, sizeof num, (float)v, (rel >= 1e-6 && v < 10.0) ? 2 : 1);
    snprintf(b, n, "%s %s", num, u);
}

/* Vysledky prokladu — pocitaji se jen pri vstupu do okna (blokujici QSPI). */
static mp_fit_t  s_ana_drift, s_ana_tempco;
static int       s_ana_drift_ok, s_ana_tempco_ok;
static uint32_t  s_ana_span_s;

/* Nacte z datalogu vzorky pro oba proklady. Jeden pruchod, obe osy zaroven —
 * kazdy zaznam je blokujici QSPI cteni, takze druhy pruchod by byl zbytecne
 * drahy. Omezeno na ANA_MAX_REC nejnovejsich zaznamu (~1 den pri 10 s). */
#define ANA_MAX_REC 8640u
static void ana_recompute(void)
{
    mp_fit_reset(&s_ana_drift);
    mp_fit_reset(&s_ana_tempco);
    s_ana_drift_ok = s_ana_tempco_ok = 0;
    s_ana_span_s = 0;

    datalog_status_t st; datalog_get_status(&st);
    if (!st.ready || st.records < 4u) return;
    uint32_t n = (st.records < ANA_MAX_REC) ? st.records : ANA_MAX_REC;
    /* Decimace: nemusime cist kazdy zaznam, proklad z ~200 bodu je stejne dobry
     * a 200 QSPI cteni je ~0,2 s misto ~9 s u 8640. */
    uint32_t stride = (n > 200u) ? (n / 200u) : 1u;

    uint32_t t_new = 0, t_old = 0; int have_t = 0;
    for (uint32_t i = 0; i < n; i += stride) {
        datalog_rec_t r;
        if (!datalog_read_back(i, &r)) continue;
        if (r.ocxo_vc_mv == DATALOG_INVALID16) continue;
        double vc = (double)r.ocxo_vc_mv;
        /* Drift: X = cas [h] od nejnovejsiho zaznamu (zaporny do minulosti). */
        if (r.t_unix) {
            if (!have_t) { t_new = r.t_unix; have_t = 1; }
            t_old = r.t_unix;
            mp_fit_add(&s_ana_drift, -((double)(t_new - r.t_unix)) / 3600.0, vc);
        }
        /* Tempco: X = teplota OCXO [°C]. */
        if (r.t_ocxo_c100 != DATALOG_INVALID16)
            mp_fit_add(&s_ana_tempco, (double)r.t_ocxo_c100 * 0.01, vc);
    }
    if (have_t && t_new > t_old) s_ana_span_s = t_new - t_old;
    s_ana_drift_ok  = mp_fit_solve(&s_ana_drift);
    s_ana_tempco_ok = mp_fit_solve(&s_ana_tempco);
}

/* "smernice jednotka (r=0.87)" nebo priznani, ze to neni prukazne. */
static void ana_fit_text(const mp_fit_t *f, int ok, const char *unit, char *b, size_t n)
{
    if (!ok) { snprintf(b, n, "-- (málo dat)"); return; }
    char sb[16], rb[16];
    fmt_fixed(sb, sizeof sb, (float)f->b, 3);
    fmt_fixed(rb, sizeof rb, (float)f->r, 2);
    /* ⚠️ Slaba korelace = smernice je proklad sumu. Rict to rovnou je poctivejsi
     * nez vytisknout vabive cislo a nechat uzivatele, at si domysli.
     * 🔴 F-0169: o prukaznosti rozhoduje t-test (`mp_fit_significant`), ne pevny
     * prah |r| < 0,5. Ten nezavisel na poctu bodu: pri ~200 bodech (decimace
     * v `ana_recompute`) je r = 0,3 prukazne na p < 1e-4 a hlasilo se
     * „neprukazne", pri 4 bodech neni prukazne ani r = 0,9.
     * 🔴 F-0173: ... ale jen u NEZAVISLYCH reziduí. Vc a teplota z logu putuji
     * pomalu, takze test pocita s efektivnim poctem bodu z autokorelace reziduí
     * (`mp_fit_t.rho`); bez toho hlasil falesny drift v 63–91 % pripadu. */
    snprintf(b, n, "%s %s  (r=%s%s)", sb, unit, rb,
             mp_fit_significant(f) ? "" : ", neprůkazné");
}

/* ── Podil slozky na celkove nejistote (okno ANALYZA) ───────────────────────
 * 🔴 PROC: rozpocet nejistoty existuje kvuli JEDNE otazce — „co mi nejistotu
 * zene?". Tri cisla pod sebou (rozliseni / stabilita / reference) na ni
 * neodpovidaji: v exponencialnim zapisu (`1,4e-10` vs `9,2e-11`) clovek podil
 * z hlavy neudela. Prouzek + procento to rekne na prvni pohled.
 *
 * ⚠️ Podil je **(u_i/u_tot)²**, ne u_i/u_tot: slozky se sciti KVADRATICKY, takze
 * jen kvadraty davaji dohromady 100 %. Linearni podil by souctem presahl 100 %
 * a nejsilnejsi slozku podcenil.
 *
 * ⚠️ Kresli se do pruhu x 662..768, ktery `kv_row_live` NECISTI (jeho box konci
 * na 660) — proto si tenhle prouzek MUSI vycistit vlastni obdelnik.
 * ⚠️ `valid == 0` (nezname hradlo) -> prazdna stopa a „--", ne 0 %: `mp_budget`
 * pri neznamem hradle tise dosadi 1 s a podil by vypadal jako zmereny. */
static void ana_share_bar(int16_t base_y, double u_i, double u_tot, prim_color_t c, int valid)
{
    if (!valid || u_tot <= 0.0) { kv_margin_bar(base_y, -1, c, "--"); return; }
    double r = u_i / u_tot;
    int pct = (int)(r * r * 100.0 + 0.5);
    if (pct < 0) pct = 0;
    char b[8];
    snprintf(b, sizeof b, "%d%%", pct > 100 ? 100 : pct);
    kv_margin_bar(base_y, pct, c, b);
}

static void app_gpsdo_render_analyza(void)
{
    int first = window_first(41);
    static char c_u[48], c_res[56], c_sta[40], c_ref[56], c_dig[24],
                c_dr[48], c_tc[48], c_span[32], c_pn[40];
    if (first) {
        view_set(41);
        window_chrome("ANALÝZA", WIN_TITLE_Y);
        ui_card_t c = {.rect = DG_CARD_FULL_C,
                       .header_label = "Rozpočet nejistoty / drift / tempco"};
        ui_card_render_chrome(&c);
        ui_button_t bc = {.rect = ANA_MEAS_BTN, .variant = UI_BUTTON_NORMAL, .label = "< ČÍTAČ"};
        ui_button_render(&bc);
        c_u[0]=c_res[0]=c_sta[0]=c_ref[0]=c_dig[0]=c_dr[0]=c_tc[0]=c_span[0]=c_pn[0]='\0';
        prim_draw_text((prim_point_t){768, 104}, "podíl", &ui_font_sans_14,
                       UI_COLOR_INK_4, PRIM_ALIGN_RIGHT);
        ana_recompute();     /* blokujici QSPI — jen pri vstupu, ne v tiku */
    }

    double hz    = screen_main_freq_hz();
    /* 🔴 SKUTECNE hradlo z ramce, NE nastaveni z UI (audit STATUS #83): nastavena
     * brana se do FPGA vubec nedostane, takze pri 100 s hlasilo tohle okno 400x
     * lepsi nejistotu, nez jaka byla. Kdyz mereni nebezi (SIM / bez linku), neni
     * z ceho rozliseni pocitat -> `gate = 0` a `mp_budget` vrati `bd.valid = 0`.
     * 🔴 F-0159: do 2026-09-26 tu stalo „a rozpocet to prizna" — priznal to ale
     * jen radek rozliseni; „Nejistota U" a „Platnych cifer" se dal pocitaly
     * z hradla 1 s, ktere si `mp_budget` tise dosadil. Ted se VSECHNY tri radky
     * ridi JEDNIM priznakem `bd.valid`, ne kazdy vlastni podminkou. */
    double gate  = screen_main_gate_actual_s();
    double sigma = screen_main_adev_1s();
    mp_budget_t bd;
    /* Krok TDC ze sdileneho zdroje (drive literal 2500.0 = treti kopie konstanty).
     * Reference: GPSDO disciplinovany na GNSS -> radove 1 ppb systematicky. */
    /* ⚠️ `MP_REF_PPB`, ne literal 1.0 — tutéž hodnotu servíruje web v `/api/state`
     * pro svuj rozpocet nejistoty, takze musi mit JEDEN zdroj (viz meas_present.h). */
    gpsdo_status_t gref;
    gpsdo_get(&gref);
    uint8_t ref_meas = 0;
    mp_budget(hz, gate, screen_main_tdc_ps(), (double)sigma,
              gpsdo_ref_ppb(&ref_meas), &bd);   /* reference podle stavu smycky, ze ZMERENYCH hodnot kde to jde */

    int drew = first;
    char b[64], v[24];

    /* U14 (revize UI 2026-11-26): prvni ctyri radky 114/146/178/210 (drive 104/140/174/208) -- box kv_row_live
     * (y-22..y+8) radku 104 mazal nadpis karty ("tempco" useknute); krok 32 = boxy se neprekryvaji. */
    /* Rozsirena nejistota U (k=2). ⚠️ `k` MUSI byt u cisla uvedene, jinak je
     * udaj nejednoznacny (u vs U se lisi dvojnasobne). */
    /* ⚠️ `fmt_dec_u`, NE `fmt_fixed(,5)` — ten tiskne jen celou cast, takze
     * sub-hertzova nejistota se zobrazovala jako „+-0 Hz" (viz fmt_dec_u). */
    if (bd.valid) {
        fmt_dec_u(v, sizeof v, bd.u_tot_hz * 2.0, 5);
        char rel[20]; fmt_sci_ppb(bd.u_tot_rel * 2.0, rel, sizeof rel);
        snprintf(b, sizeof b, "+-%s Hz  (%s, k=2)", v, rel);
    } else {
        snprintf(b, sizeof b, "-- (bez měření)");
    }
    if (first || dchg(c_u, sizeof c_u, b)) { kv_row_live(114, "Nejistota U:", b, UI_COLOR_ACC, first); drew = 1; }

    /* Rozklad na prispevky — bez nej neni poznat, CO nejistotu zeneka. */
    /* ⚠️ Rozliseni MUSI rict, z JAKE brany se pocita — `mp_budget` pri neznamem
     * hradle tise dosadi 1 s a cislo by pak vypadalo stejne duveryhodne jako
     * zmerene. Kdyz mereni nebezi, radek to prizna. */
    if (bd.valid) {
        char gb[16];
        fmt_fixed(gb, sizeof gb, (float)gate, 3);
        char rb[32];
        fmt_sci_ppb(bd.u_res_rel, rb, sizeof rb);
        snprintf(b, sizeof b, "%s  (hradlo %s s)", rb, gb);
    } else {
        snprintf(b, sizeof b, "-- (bez měření)");
    }
    if (first || dchg(c_res, sizeof c_res, b)) {
        kv_row_live(146, "  rozlišení:", b, UI_COLOR_INK_2, first);
        ana_share_bar(146, bd.u_res_rel, bd.u_tot_rel, UI_COLOR_ACC, bd.valid);
        drew = 1;
    }
    fmt_sci_ppb(bd.u_sta_rel, b, sizeof b);
    if (first || dchg(c_sta, sizeof c_sta, b)) {
        kv_row_live(178, "  stabilita:", b, UI_COLOR_INK_2, first);
        ana_share_bar(178, bd.u_sta_rel, bd.u_tot_rel, UI_COLOR_VIOLET, bd.valid);
        drew = 1;
    }
    { char rq[32]; fmt_sci_ppb(bd.u_ref_rel, rq, sizeof rq);
      snprintf(b, sizeof b, "%s  (%s, %s)", rq, gpsdo_state_name(gref.state), ref_meas ? "změřeno" : "odhad"); }
    if (first || dchg(c_ref, sizeof c_ref, b)) {
        kv_row_live(210, "  reference:", b, UI_COLOR_INK_2, first);
        ana_share_bar(210, bd.u_ref_rel, bd.u_tot_rel, UI_COLOR_WARN, bd.valid);
        drew = 1;
    }

    /* ⚠️ ZADNE `%f` — projekt linkuje nano.specs bez float formatovani (tise by
     * to vytisklo nesmysl).
     * 🔴 F-0159: hradlo se formatuje na 3 desetiny STEJNE jako radek rozliseni.
     * Drive tu byla 1 desetina s komentarem „hradlo je z pevne sady
     * 0,1/1/10/100 s" — to platilo, dokud se bralo nastaveni z UI; od #83 jde
     * o SKUTECNE hradlo z ramce (~0,25 s), takze v jednom okne stalo jednou
     * „0,250 s" a jednou „0,3 s". A bez hradla se cifry nezobrazuji vubec. */
    if (bd.valid) {
        char gs[16]; fmt_fixed(gs, sizeof gs, (float)gate, 3);
        snprintf(b, sizeof b, "%d  (hradlo %s s)", bd.digits, gs);
    } else {
        snprintf(b, sizeof b, "-- (bez měření)");
    }
    if (first || dchg(c_dig, sizeof c_dig, b)) { kv_row_live(242, "Platných cifer:", b, UI_COLOR_OK, first); drew = 1; }

    /* Drift + tempco (z datalogu, prepocitane pri vstupu). */
    ana_fit_text(&s_ana_drift, s_ana_drift_ok, "mV/h", b, sizeof b);
    if (first || dchg(c_dr, sizeof c_dr, b)) { kv_row_live(288, "Drift Vc:", b, UI_COLOR_INK, first); drew = 1; }
    ana_fit_text(&s_ana_tempco, s_ana_tempco_ok, "mV/C", b, sizeof b);
    if (first || dchg(c_tc, sizeof c_tc, b)) { kv_row_live(322, "Tempco Vc:", b, UI_COLOR_INK, first); drew = 1; }

    if (s_ana_span_s) { char d[16]; screen_main_fmt_dur(d, sizeof d, (int32_t)s_ana_span_s);
                        snprintf(b, sizeof b, "%s zpětně z datalogu", d); }
    else              snprintf(b, sizeof b, "-- (datalog zatím prázdný)");
    if (first || dchg(c_span, sizeof c_span, b)) { kv_row_live(356, "Okno prokladu:", b, UI_COLOR_INK_3, first); drew = 1; }

    /* #45: nizko-offsetovy fazovy sum L(f) z FFT ringu frakcnich fluktuaci
     * (phase_noise.c). fs≈1 Hz -> jen offset f ≈ 0,016..0,5 Hz; vyssi offsety az
     * s gap-free timestampingem (#62). ⚠️ Dnes ze SIMULACE headline (#2) — stejna
     * vyhrada jako ADEV/drift; mechanika spravna, cislo verohodne az s realnymi daty. */
    { double lf, ff;
      if (screen_main_phase_noise(0.1, &ff, &lf)) {
          char lb[16], fb[12];
          /* F-0175: na CELE dB — i Welchuv prumer 2 segmentu ma rozptyl
           * odhadu jednotky dB, desetina by predstirala presnost. */
          fmt_fixed(lb, sizeof lb, (float)lf, 0);
          fmt_fixed(fb, sizeof fb, (float)ff, 2);
          snprintf(b, sizeof b, "%s dBc/Hz @ %s Hz", lb, fb);
      } else snprintf(b, sizeof b, "-- (potřebuje ~64 s dat)");
    }
    if (first || dchg(c_pn, sizeof c_pn, b)) { kv_row_live(390, "L(f) šum:", b, UI_COLOR_INK, first); drew = 1; }

    if (drew) present_now();
}

/* ── Okno KVALITA GPS (s_view=38): historie prijmu z datalogu ────────────────
 * Vstup tlacitkem KVALITA v okne GPS. Odpovida na otazku, kterou zivy pohled na
 * druzice zodpovedet neumi: "je moje antena dobre umistena?" — tedy jak vypadal
 * prijem za posledni hodiny/dny, ne jak vypada TED.
 *
 * Zdroj = datalog (`sats`, `hdop10`, `flags`), tj. REALNA data; na teto desce uz
 * je jich ~5,5 dne. Kmitocet v logu je zatim 0 (⬅ #2), ale GPS pole jsou plna
 * od zacatku, takze tohle okno je uzitecne HNED.
 *
 * ⚠️ Renderuje se JEN pri vstupu a pri zmene presetu — jeden render dela stovky
 * blokujicich `datalog_read_back` (QSPI) a periodicke obnovovani by v UiTasku
 * porusilo pravidlo "zadny spin > 10 ms". Historie hodin az dnu je stejne
 * minuty stara, takze na tom nic neni videt. Stejny vzor jako okno GRAFY. */
static const struct { int32_t secs; const char *name; } GPSQ_PRESETS[] = {
    {   3600, "1 h"   },
    {  21600, "6 h"   },
    {  86400, "1 den" },
    { 604800, "7 dní" },
};
#define GPSQ_PRESET_N ((int)(sizeof(GPSQ_PRESETS)/sizeof(GPSQ_PRESETS[0])))
static int s_gpsq_idx = 1;   /* default 6 h */

static const prim_rect_t GPSQ_MINUS   = { 18, 417,  90, 61};
static const prim_rect_t GPSQ_PLUS    = {214, 417,  90, 61};
static const prim_rect_t GPSQ_PLOT_S  = { 26,  96, 748, 104};   /* pocet druzic */
static const prim_rect_t GPSQ_PLOT_H  = { 26, 264, 748, 104};   /* HDOP          */

/* Souhrn za zvolene okno (plni `gpsq_series`). */
typedef struct {
    int   n;              /* pocet vzoku v grafu */
    int   fix3d_pct;      /* % zaznamu s 3D fixem */
    float sat_min, sat_max, sat_avg;
    float hdop_min, hdop_max, hdop_avg;
    int32_t span_s;       /* skutecne pokryty cas */
} gpsq_sum_t;

/* Nacte serii (field 0 = pocet druzic, 1 = HDOP) do s_gbuf + naplni souhrn.
 * Souhrn se pocita ve STEJNEM pruchodu jako serie druzic (field 0), aby se
 * datalog necetl dvakrat — kazdy pruchod je stovky blokujicich QSPI cteni. */
static int gpsq_series(int field, int32_t win_s, float *mn, float *mx, gpsq_sum_t *sum)
{
    datalog_status_t st; datalog_get_status(&st);
    if (!st.ready || st.records < 2) return 0;
    int32_t nrec_win = win_s / (int32_t)datalog_period_s(); if (nrec_win < 2) nrec_win = 2;
    int32_t nrec = (nrec_win < (int32_t)st.records) ? nrec_win : (int32_t)st.records;
    int npts = (int)nrec; if (npts > GRAPH_MAXPTS) npts = GRAPH_MAXPTS; if (npts < 2) return 0;
    int32_t stride = nrec / npts; if (stride < 1) stride = 1;

    float mnv = 1e30f, mxv = -1e30f, acc = 0; int nacc = 0, nfix = 0;
    for (int i = 0; i < npts; i++) {
        uint32_t fn = (uint32_t)((npts - 1 - i) * stride);   /* oldest -> newest */
        datalog_rec_t r; float v = -1.0f;
        if (datalog_read_back(fn, &r)) {
            /* U18 (revize UI 2026-11-26): zaznam bez platneho GPS (typicky prvni minuty po startu pristroje)
             * je NEPLATNY, ne "0 druzic" -- drive kreslil propady k nule, ktere vypadaly jako vypadky anteny. */
            if (field == 0) { v = (r.flags & DATALOG_F_GPS_VALID) ? (float)r.sats : -1.0f; }
            /* hdop10 == 255 je sentinel "neplatne" (viz datalog.c sample) —
             * nesmi se dostat do statistiky jako HDOP 25,5. */
            else            { v = (r.hdop10 == 255u || !(r.flags & DATALOG_F_GPS_VALID)) ? -1.0f : (float)r.hdop10 * 0.1f; }
            if (sum && (r.flags & DATALOG_F_FIX_3D)) nfix++;
        }
        if (v >= 0.0f) { acc += v; nacc++; if (v < mnv) mnv = v; if (v > mxv) mxv = v; }
        s_gbuf[i] = v;                       /* -1 = neplatne, doplni se nize */
    }
    /* U18: neplatne body se kresli jako posledni platna hodnota (pred prvni platnou: prvni platna) -- graf nema
     * mezery, ale ani falesne propady; souhrn je pocita jen z platnych. */
    { float last = -1.0f;
      for (int i = 0; i < npts; i++) { if (s_gbuf[i] >= 0.0f) { last = s_gbuf[i]; break; } }
      if (last < 0.0f) last = 0.0f;
      for (int i = 0; i < npts; i++) { if (s_gbuf[i] < 0.0f) s_gbuf[i] = last; else last = s_gbuf[i]; } }
    if (nacc == 0) { mnv = 0; mxv = 1; }
    if (mn) *mn = mnv;
    if (mx) *mx = mxv;
    if (sum) {
        sum->n         = npts;
        sum->span_s    = (int32_t)(npts - 1) * stride * (int32_t)datalog_period_s();
        sum->fix3d_pct = (npts > 0) ? (nfix * 100 / npts) : 0;
        if (field == 0) { sum->sat_min = mnv; sum->sat_max = mxv;
                          sum->sat_avg = nacc ? acc / (float)nacc : 0.0f; }
        else            { sum->hdop_min = mnv; sum->hdop_max = mxv;
                          sum->hdop_avg = nacc ? acc / (float)nacc : 0.0f; }
    }
    return npts;
}

static void app_gpsdo_render_gpsq(void)
{
    int first = window_first(38);
    static int c_idx = -1;
    if (first) {
        view_set(38);
        window_chrome("KVALITA GPS", WIN_TITLE_Y);
        ui_card_t cs = {.rect = {18,  58, 764, 160}, .header_label = "Počet družic (z datalogu)"};
        ui_card_t ch = {.rect = {18, 226, 764, 160}, .header_label = "HDOP (nižší = lepší)"};
        ui_card_render_chrome(&cs);
        ui_card_render_chrome(&ch);
        ui_button_t mb = {.rect = GPSQ_MINUS, .variant = UI_BUTTON_NORMAL, .label = "-"};
        ui_button_t pb = {.rect = GPSQ_PLUS,  .variant = UI_BUTTON_NORMAL, .label = "+"};
        ui_button_render(&mb); ui_button_render(&pb);
        c_idx = -1;
    }
    if (!first && c_idx == s_gpsq_idx) { present_now(); return; }   /* zadna zmena -> zadne QSPI cteni */
    c_idx = s_gpsq_idx;

    int32_t win = GPSQ_PRESETS[s_gpsq_idx].secs;
    gpsq_sum_t sum; memset(&sum, 0, sizeof sum);

    /* Druzice — osa 0..max (aspon 12, at se pocet nezvetsuje opticky pri malo druzicich). */
    float mn = 0, mx = 0;
    int n = gpsq_series(0, win, &mn, &mx, &sum);
    graph_grid(GPSQ_PLOT_S);
    if (n >= 2) {
        float top = (mx > 12.0f) ? mx : 12.0f;
        graph_plot(GPSQ_PLOT_S, n, 0.0f, top, UI_COLOR_OK);
        /* U18: rozsah osy nad grafem vpravo (drive v grafu vlevo nahore, pres krivku). */
        char lb[24]; snprintf(lb, sizeof lb, "osa 0 - %d", (int)(top + 0.5f));
        prim_fill_rect((prim_rect_t){(int16_t)(GPSQ_PLOT_S.x + GPSQ_PLOT_S.w - 160), (int16_t)(GPSQ_PLOT_S.y - 24), 160, 20},
                       UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        prim_draw_text((prim_point_t){(int16_t)(GPSQ_PLOT_S.x + GPSQ_PLOT_S.w - 4), (int16_t)(GPSQ_PLOT_S.y - 8)},
                       lb, &ui_font_sans_14, UI_COLOR_INK_4, PRIM_ALIGN_RIGHT);
    }

    /* HDOP — mensi je lepsi, takze osa 0..max (aspon 3). */
    float hmn = 0, hmx = 0;
    int nh = gpsq_series(1, win, &hmn, &hmx, &sum);
    graph_grid(GPSQ_PLOT_H);
    if (nh >= 2) {
        float top = (hmx > 3.0f) ? hmx : 3.0f;
        graph_plot(GPSQ_PLOT_H, nh, 0.0f, top, UI_COLOR_ACC);
        char lb[24]; fmt_fixed(lb, sizeof lb, top, 1);
        char l2[40]; snprintf(l2, sizeof l2, "osa 0 - %s", lb);
        prim_fill_rect((prim_rect_t){(int16_t)(GPSQ_PLOT_H.x + GPSQ_PLOT_H.w - 160), (int16_t)(GPSQ_PLOT_H.y - 24), 160, 20},
                       UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        prim_draw_text((prim_point_t){(int16_t)(GPSQ_PLOT_H.x + GPSQ_PLOT_H.w - 4), (int16_t)(GPSQ_PLOT_H.y - 8)},
                       l2, &ui_font_sans_14, UI_COLOR_INK_4, PRIM_ALIGN_RIGHT);
    }

    /* Souhrnny radek + preset. Vlastni clear (meni se pri kazde zmene okna). */
    /* Vyska 24 (ne 26): 392+26=418 by o 1 px zaslo do radku footeru (y=417). */
    bg_restore((prim_rect_t){18, 392, 764, 24});   /* U12 */
    /* 144 B: GCC pocita worst case podle VELIKOSTI zdrojovych bufferu (dur[16],
     * sa/ha/hx[12] a `%d` az 11 znaku), coz da ~127 B — realny text ma ~81 a na
     * sans_14 se do 764 px vejde (~109 znaku). Radeji buffer nez kratsi hlaseni. */
    char info[144];
    if (n >= 2) {
        char sa[12], ha[12], hx[12], dur[16];
        fmt_fixed(sa, sizeof sa, sum.sat_avg,  1);
        fmt_fixed(ha, sizeof ha, sum.hdop_avg, 1);
        fmt_fixed(hx, sizeof hx, sum.hdop_max, 1);
        screen_main_fmt_dur(dur, sizeof dur, sum.span_s);
        /* ⚠️ Drzet KRATKE: `info[96]` a sans_14 na 764 px unese ~109 znaku, ale
         * GCC pocita worst-case delky vsech %s -> delsi formulace uz hlasila
         * -Wformat-truncation. Tahle varianta ma worst case ~81 B. */
        snprintf(info, sizeof info,
                 "okno %s  |  3D fix %d %%  |  družic %s (min %d)  |  HDOP %s (max %s)",
                 dur, sum.fix3d_pct, sa, (int)(sum.sat_min + 0.5f), ha, hx);
    } else {
        snprintf(info, sizeof info, "V datalogu zatím není dost záznamů pro toto okno.");
    }
    prim_draw_text((prim_point_t){DG_LLBL, 410}, info, &ui_font_sans_14,
                   UI_COLOR_INK_3, PRIM_ALIGN_LEFT);

    /* Popisek presetu mezi -/+ (fixni clear, kratsi text by nechal ocas). */
    prim_fill_rect((prim_rect_t){112, 425, 96, 46}, UI_COLOR_BG_0, PRIM_BLEND_REPLACE);
    prim_draw_text((prim_point_t){160, 456}, GPSQ_PRESETS[s_gpsq_idx].name,
                   &ui_font_mono_22, UI_COLOR_INK, PRIM_ALIGN_CENTER);
    present_now();
}

/* ── Okno PRAHY (s_view=39): meze prahoveho monitoru ─────────────────────────
 * Vstup tlacitkem PRAHY v okne Alarmy. Samostatne okno proto, ze okno Alarmy je
 * uz plne (3 hlidane stavy + zvuk + 2 pocitadla + MUTE + footer) a tohle
 * potrebuje 3 prepinace + 4 hodnoty s -/+.
 *
 * Layout: 4 radky, kazdy [ZAP/VYP] [popis] [hodnota] [-] [+].
 * Hodnoty se meni ZIVE (g_mon_cfg), persist resi `syscfg_flash_tick` sam pres
 * shadow-diff celeho blobu — zadny dirty priznak netreba (stejne jako datalog_en). */
/* ⚠️ Vyska 64 px (7,5 mm), NE 56 (6,6 mm) — projektove minimum dotykoveho cile
 * je 7 mm (UI_SIZES.md). Roztec radku 66 = stejna jako v okne Kalibrace, takze
 * 4. radek konci na 294+64=358, tesne uvnitr karty (62..362). */
static const prim_rect_t THR_ROW_EN[4] = {   /* ZAP/VYP prepinac radku */
    {  32,  96, 120, 64}, {  32, 162, 120, 64}, {  32, 228, 120, 64}, {  32, 294, 120, 64},
};
static const prim_rect_t THR_ROW_MINUS[4] = {
    { 590,  96,  84, 64}, { 590, 162,  84, 64}, { 590, 228,  84, 64}, { 590, 294,  84, 64},
};
static const prim_rect_t THR_ROW_PLUS[4] = {
    { 682,  96,  84, 64}, { 682, 162,  84, 64}, { 682, 228,  84, 64}, { 682, 294,  84, 64},
};
/* Radky: 0 = VBAT dolni mez, 1 = OCXO dolni, 2 = OCXO horni, 3 = ADEV max.
 * ⚠️ Radky 1 a 2 sdili JEDEN prepinac (`ocxo_en`) — pasmo se nezapina po pulkach. */
#define THR_ROWS 4

/* Kolik ubere/pridá jeden stisk na danem radku. */
static void thr_step(int row, int dir)
{
    switch (row) {
    case 0:  /* VBAT [mV], krok 50 mV, rozumny rozsah 2,0–3,3 V */
        g_mon_cfg.vbat_lo_mv += (float)dir * 50.0f;
        if (g_mon_cfg.vbat_lo_mv < 2000.0f) g_mon_cfg.vbat_lo_mv = 2000.0f;
        if (g_mon_cfg.vbat_lo_mv > 3300.0f) g_mon_cfg.vbat_lo_mv = 3300.0f;
        break;
    case 1:  /* OCXO dolni [°C], krok 1; nesmi prelezt horni (min. 2 °C pasmo) */
        g_mon_cfg.ocxo_lo_c += (float)dir;
        if (g_mon_cfg.ocxo_lo_c < 0.0f) g_mon_cfg.ocxo_lo_c = 0.0f;
        if (g_mon_cfg.ocxo_lo_c > g_mon_cfg.ocxo_hi_c - 2.0f)
            g_mon_cfg.ocxo_lo_c = g_mon_cfg.ocxo_hi_c - 2.0f;
        break;
    case 2:  /* OCXO horni [°C] */
        g_mon_cfg.ocxo_hi_c += (float)dir;
        if (g_mon_cfg.ocxo_hi_c > 90.0f) g_mon_cfg.ocxo_hi_c = 90.0f;
        if (g_mon_cfg.ocxo_hi_c < g_mon_cfg.ocxo_lo_c + 2.0f)
            g_mon_cfg.ocxo_hi_c = g_mon_cfg.ocxo_lo_c + 2.0f;
        break;
    default: /* ADEV max — DEKADOVY krok (1e-12 .. 1e-6), linearni by byl k nicemu */
        if (dir > 0) g_mon_cfg.adev_max *= 10.0f;
        else         g_mon_cfg.adev_max /= 10.0f;
        if (g_mon_cfg.adev_max < 1e-12f) g_mon_cfg.adev_max = 1e-12f;
        if (g_mon_cfg.adev_max > 1e-6f)  g_mon_cfg.adev_max = 1e-6f;
        break;
    }
}

/* Text hodnoty radku. ADEV bez %f — dekadovy exponent se slozi rucne. */
static void thr_fmt_val(int row, char *b, size_t n)
{
    switch (row) {
    case 0:  fmt_fixed(b, n, g_mon_cfg.vbat_lo_mv / 1000.0f, 2);
             { size_t l = strlen(b); snprintf(b + l, n - l, " V"); } break;
    case 1:  fmt_fixed(b, n, g_mon_cfg.ocxo_lo_c, 0);
             { size_t l = strlen(b); snprintf(b + l, n - l, " C"); } break;
    case 2:  fmt_fixed(b, n, g_mon_cfg.ocxo_hi_c, 0);
             { size_t l = strlen(b); snprintf(b + l, n - l, " C"); } break;
    default: {   /* 1e-12 .. 1e-6 -> "1e-11" (dekadovy krok => vzdy mocnina 10) */
        int e = 0; float v = g_mon_cfg.adev_max;
        while (v < 0.5f && e > -20) { v *= 10.0f; e--; }
        snprintf(b, n, "1e%d", e);
        break; }
    }
}

static void thr_row_enabled(int row, uint8_t *en_out)
{
    *en_out = (row == 0) ? g_mon_cfg.vbat_en
            : (row == 3) ? g_mon_cfg.adev_en
                         : g_mon_cfg.ocxo_en;   /* radky 1+2 sdili ocxo_en */
}

/* Popisek radku + AKTUALNI hodnota veliciny. Bez ni by uzivatel nastavoval mez
 * naslepo ("je 2,60 V moc, nebo malo?"). σy@1s se zamerne neukazuje — je to dnes
 * simulace a psat k ni konkretni cislo by budilo zdani realneho mereni. */
static void thr_label(int row, char *b, size_t n)
{
    static const char *BASE[THR_ROWS] = {
        "VBAT pod", "OCXO pod", "OCXO nad", "sigma@1s nad",
    };
    const sensor_stat_t *s = (row == 0) ? &g_sensors[SENS_VBAT] : &g_sensors[SENS_T49];
    char cur[16];
    if (row == 3 || !s->samples) { snprintf(b, n, "%s", BASE[row]); return; }
    if (row == 0 && vbat_missing(s)) { snprintf(b, n, "%s  (baterie chybí)", BASE[row]); return; }   /* STATUS #386 */
    if (row == 0) fmt_fixed(cur, sizeof cur, s->last / 1000.0f, 2);
    else          fmt_fixed(cur, sizeof cur, s->last, 1);
    snprintf(b, n, "%s  (ted %s%s)", BASE[row], cur, (row == 0) ? " V" : " C");
}

/* Stav podminky -> barva popisku: zelena OK, cervena mimo mez, ztlumena vypnuto. */
static prim_color_t thr_state_col(int row, uint8_t en)
{
    if (!en) return UI_COLOR_INK_3;
    uint8_t bad = (row == 0) ? g_mon_vbat_bad
                : (row == 3) ? g_mon_adev_bad
                             : g_mon_ocxo_bad;
    return bad ? UI_COLOR_BAD : UI_COLOR_OK;
}

static void app_gpsdo_render_prahy(void)
{
    int first = window_first(39);
    static char c_val[THR_ROWS][16], c_lbl[THR_ROWS][40];
    static uint8_t c_en[THR_ROWS], c_bad[THR_ROWS];
    if (first) {
        view_set(39);
        window_chrome("PRÁHY", WIN_TITLE_Y);
        ui_card_t c = {.rect = {DG_LX, 62, 764, 300},
                       .header_label = "Meze hlídaných veličin (alarm + SYS pilulka)"};
        ui_card_render_chrome(&c);
        for (int i = 0; i < THR_ROWS; i++) { c_val[i][0] = '\0'; c_lbl[i][0] = '\0';
                                             c_en[i] = 0xFF; c_bad[i] = 0xFF; }
        prim_draw_text((prim_point_t){DG_LLBL, 388},
                       "sigma@1s z měření FPGA (bez signálu se nepočítá); výchozí vypnuto.",   /* U09 */
                       &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    }

    for (int i = 0; i < THR_ROWS; i++) {
        uint8_t en; thr_row_enabled(i, &en);
        if (first || en != c_en[i]) {
            c_en[i] = en;
            ui_button_t eb = {.rect = THR_ROW_EN[i],
                              .variant = en ? UI_BUTTON_STOP : UI_BUTTON_RUN,   /* barva=AKCE, viz RUN/STOP */
                              .label = en ? "VYPNOUT" : "ZAPNOUT"};   /* label=AKCE (F-0141) */
            prim_fill_rect(THR_ROW_EN[i], UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);  /* meni barvu i label */
            ui_button_render(&eb);
        }
        if (first) {
            ui_button_t mb = {.rect = THR_ROW_MINUS[i], .variant = UI_BUTTON_NORMAL, .label = "-"};
            ui_button_t pb = {.rect = THR_ROW_PLUS[i],  .variant = UI_BUTTON_NORMAL, .label = "+"};
            ui_button_render(&mb); ui_button_render(&pb);
        }
        /* Popisek + aktualni hodnota; barva = stav podminky. Prekresluje se i pri
         * pouhe zmene stavu (bad), proto je `bad` soucasti zmenoveho klice. */
        char lb[40]; thr_label(i, lb, sizeof lb);
        uint8_t bad = (thr_state_col(i, en) == UI_COLOR_BAD) ? 1u : 0u;
        if (first || bad != c_bad[i] || dchg(c_lbl[i], sizeof c_lbl[i], lb)) {
            c_bad[i] = bad;
            /* ⚠️ Clear box MUSI lezet NAD baseline: prim_draw_text kresli od
             * baseline nahoru o `ascent` (sans_18: 18 nahoru, 5 dolu). */
            prim_fill_rect((prim_rect_t){170, (int16_t)(THR_ROW_EN[i].y + 16), 250, 32},
                           UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
            prim_draw_text((prim_point_t){170, (int16_t)(THR_ROW_EN[i].y + 38)}, lb,
                           &ui_font_sans_18, thr_state_col(i, en), PRIM_ALIGN_LEFT);
        }
        char v[16]; thr_fmt_val(i, v, sizeof v);
        if (first || dchg(c_val[i], sizeof c_val[i], v)) {
            /* Vlastni clear boxu hodnoty (kratsi text by jinak nechal ocas). */
            prim_fill_rect((prim_rect_t){430, (int16_t)(THR_ROW_EN[i].y + 10), 150, 42},
                           UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
            prim_draw_text((prim_point_t){570, (int16_t)(THR_ROW_EN[i].y + 38)}, v,
                           &ui_font_mono_22, en ? UI_COLOR_INK : UI_COLOR_INK_3,
                           PRIM_ALIGN_RIGHT);
        }
    }
    present_now();
}

/* Footer: vynuluje Allan/Histogram/Trend akumulaci (screen_main.c) + pocitadla
 * alarmu (g_alarm_*). Volano primo z UiTasku (touch handler bezi tady), takze
 * `screen_main_stats_reset()` jde volat naprimo — request-flag (`g_stats_reset_req`)
 * je jen pro UART cestu (jina task, viz komentar u definice).
 * ⚠️ Sirka 200 (ne 300 jako u SENS_RESET_RECT): `MUTE_RECT` (Zvuk zap/vyp,
 * v teto obrazovce) je {230,354,148,64} a jeho spodni hrana (354+64=418) sahá
 * o 1 px do radku footeru (y=417) — sirsi tlacitko by se s nim vodorovne prekrylo. */
static const prim_rect_t ALARM_RESET_RECT = {18, 417, 200, 61};
static const prim_rect_t ALARM_THR_RECT   = {230, 417, 180, 61};   /* -> okno PRAHY (39) */

static void app_gpsdo_render_alarms(void)
{
    int first = window_first(18);
    static char c_mute[12], c_f[12], c_g[12];
    if (first) {
        view_set(18);
        window_chrome("ALARMY", WIN_TITLE_Y);
        ui_card_t c = {.rect = DG_CARD_FULL_B, .header_label = "Zvukové alarmy (beeper): co je hlídáno"};   /* U23: bez U+2014 */
        ui_card_render_chrome(&c);
        ui_button_t rb = {.rect = ALARM_RESET_RECT, .variant = UI_BUTTON_NORMAL,
                          .label = "RESET ALARMU"};
        ui_button_render(&rb);
        ui_button_t tb = {.rect = ALARM_THR_RECT, .variant = UI_BUTTON_NORMAL,
                          .label = "PRÁHY >"};
        ui_button_render(&tb);
        kv_row(116, "FPGA SIGNAL_LOST:", "hlídáno (3x pip)", UI_COLOR_INK_2);
        kv_row(152, "Ztráta GPS locku:", "hlídáno (2x pip)", UI_COLOR_INK_2);
        kv_row(188, "Frekv. limit:",     "hlídáno (4x pip)", UI_COLOR_INK_2);   /* #44 hotovo: PASS->FAIL = 4x pip */
        prim_draw_text((prim_point_t){DG_LLBL, 260}, "Události od startu:", &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        /* Ovladac zvuku (2026-08-13 presunut z Nastaveni — patri k tomu, co umlcuje).
         * Mute plati globalne, tedy i na testovaci pipnuti a boot melodii. */
        /* U11: poznamka uvnitr karty (karta konci 362, sans_16 baseline 352); drive sans_18 na 340 lezel na ramecku. */
        prim_draw_text((prim_point_t){DG_LLBL, 352},
                       "Mute platí globálně: alarmy, testovací pípnutí i startovní melodie.",
                       &ui_font_sans_16, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
        settings_upd_mute();
        c_mute[0] = c_f[0] = c_g[0] = '\0';
    }
    char b[12];
    snprintf(b, sizeof b, "%s", g_sound_muted ? "MUTE" : "zapnut");
    if (first || dchg(c_mute, sizeof c_mute, b)) {
        kv_row_live(224, "Zvuk:", b, g_sound_muted ? UI_COLOR_BAD : UI_COLOR_OK, first);
        settings_upd_mute();   /* U11: box kv_row_live (x 280..660) zasahuje do tlacitka -> prekreslit po nem */
    }
    snprintf(b, sizeof b, "%u", g_alarm_fpga_lost);
    if (first || dchg(c_f, sizeof c_f, b)) kv_row_live(292, "  FPGA ztrat:", b, g_alarm_fpga_lost ? UI_COLOR_WARN : UI_COLOR_INK_2, first);
    snprintf(b, sizeof b, "%u", g_alarm_gps_lost);
    if (first || dchg(c_g, sizeof c_g, b)) kv_row_live(320, "  GPS ztrat:", b, g_alarm_gps_lost ? UI_COLOR_WARN : UI_COLOR_INK_2, first);
    present_now();
}

/* Pasmo RF bargrafu (dBm) — sdileno oknem Animace/demo (anim_target_pct nize)
 * i realnym RF tickem (app_gpsdo_tick_signal, dal v souboru). Definovano tady,
 * protoze anim_target_pct je pouziva jako prvni. */
#define RF_DBM_MIN            (-80)      /* spodek bargrafu */
#define RF_DBM_MAX            (10)       /* vrch bargrafu (AD8307 zvlada az ~+17) */

/* ── Animace / demo (s_view=24): ukazka `anim` helperu (ease-out dojezd k cili)
 * na RF bargrafu. CIL skace (realny RF, nebo — bez signalu — demo sekvence
 * urovni), AKTUALNI ho plynule dojizdi. Plynula animace bezi z app_gpsdo_tick_anim
 * (~20 Hz z UiTask), NE z 2 Hz app_gpsdo_tick — proto je pohyb hladky. Prekresluje
 * se JEN zmeneny kus (ui_bargraph_update = jen zmenene segmenty + dtext s clearem),
 * takze animace je dirty-rect friendly a CPU dopad je zanedbatelny. ── */
static const prim_rect_t ANIM_BAR_RECT    = {40, 168, 704, 34};   /* label/value radek + stopa */
/* Globalni ZAP/VYP animaci. U14 (revize UI 2026-11-26): y 78 -> 98, drive tlacitko lezelo pres nadpis karty
 * (baseline 87). 98 + 50 = 148, radek RF baru zacina na 168. Footer "PRIKLADY ANIMACI >" odstranen (U26). */
static const prim_rect_t ANIM_TOGGLE_RECT = {DG_LLBL, 98, 260, 50};
static const prim_rect_t ANIM_FX_RECT   = {330, 417, 300, 61}; /* footer: -> prepinace efektu (s_view=27) */
static anim_t   s_anim_bar;              /* eased pct 0..100 */
static uint32_t s_anim_frame;            /* citac tiku (demo sekvence) */
static int16_t  s_anim_last_pct = -1;    /* posl. vykreslene lit pct (incremental) */
static char     s_anim_c_tgt[12], s_anim_c_cur[12];   /* dchg cache cil/aktualni */

/* Cilova hodnota bargrafu v %: realny RF pokud je vzorek, jinak demo sekvence
 * (skoky drzene ~2 s -> viditelny ease-out nabeh na kazdou uroven). */
static int16_t anim_target_pct(int *is_demo)
{
    const sensor_stat_t *rf = &g_sensors[SENS_ADS1];
    float mv = rf->last; if (mv < 0.0f) mv = 0.0f;
    float dbm;
    /* F-0165: jediny prevod; neplatna strmost -> ukaz demo sekvenci jako bez
     * vzorku (drive tu pojistka chybela uplne -> deleni nulou). */
    if (rf->samples != 0 && mp_ad8307_dbm(mv, g_calib.ad8307_slope_mv_db,
                                          g_calib.ad8307_intercept_dbm, &dbm)) {
        *is_demo = 0;
        int16_t p = (int16_t)((dbm - (float)RF_DBM_MIN) * 100.0f / (float)(RF_DBM_MAX - RF_DBM_MIN));
        if (p < 0) p = 0; else if (p > 100) p = 100;
        return p;
    }
    *is_demo = 1;
    static const int16_t LV[] = {5, 90, 35, 100, 20, 70};
    uint32_t idx = (s_anim_frame / 40u) % (uint32_t)(sizeof(LV) / sizeof(LV[0]));  /* 40 tiku ~2 s */
    return LV[idx];
}

/* Globalni prepinac animaci (g_anim_enabled) — VYP zpusobi, ze VSECHNY anim_t
 * (na kterekoli obrazovce) skoci okamzite na cil (viz anim_step). Tlacitko zde
 * v Animaci, ne v Nastaveni (na prani — animace jsou "hraci", ne systemove). */
static void anim_toggle_redraw(void)
{
    ui_button_t tb = {.rect = ANIM_TOGGLE_RECT, .variant = UI_BUTTON_NORMAL,
                      .label = g_anim_enabled ? "ANIMACE: VYPNOUT" : "ANIMACE: ZAPNOUT"};   /* label=AKCE (F-0141) */
    ui_button_render(&tb);
}

static void app_gpsdo_render_anim(void)
{
    int first = window_first(24);
    if (first) {
        view_set(24);
        window_chrome("ANIMACE / DEMO", WIN_TITLE_Y);
        ui_card_t c = {.rect = DG_CARD_FULL_B, .header_label = "anim helper: ease-out dojezd k cili"};
        ui_card_render_chrome(&c);
        anim_toggle_redraw();
        /* Footer: prepinace grafickych efektu. (Priklady animaci jsou od U26 v Nastrojich.) */
        ui_button_t fx_btn = {.rect = ANIM_FX_RECT, .variant = UI_BUTTON_NORMAL,
                              .label = "EFEKTY >"};
        ui_button_render(&fx_btn);

        s_anim_frame = 0;                        /* demo sekvence zacne od zacatku */
        int demo = 0;
        int16_t tgt = anim_target_pct(&demo);
        anim_reset(&s_anim_bar, 0.0f);           /* nabehne z 0 na cil (uvodni animace) */
        s_anim_last_pct = -1;                    /* vynutit plny prvni render segmentu */
        s_anim_c_tgt[0] = s_anim_c_cur[0] = '\0';  /* pri re-entry vynutit prekresleni cislic */

        /* Bargraf (plny render vcetne stopy) — dal se aktualizuje jen incrementalne. */
        ui_bargraph_t bg = {.rect = ANIM_BAR_RECT, .value_pct = 0,
                            .color = UI_COLOR_ACC, .label = "RF úroveň (ease-out)",
                            .value_text = "0 %"};
        ui_bargraph_render(&bg);

        dlabel(DG_LLBL, 250, "Cil (skáče):");
        dlabel(DG_LLBL, 286, "Aktuální (eased):");
        prim_draw_text((prim_point_t){DG_LLBL, 344},
                       demo ? "Bez RF signálu -> demo sekvence úrovni. Cil skočí, bar plynule dojede."
                            : "Cil = reálný RF (AD8307). Bar plynule sleduje měřenou úroveň.",
                       &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        (void)tgt;
    }
    /* Prvni vykresleni hodnot zaridi tick (nize) — tady jen chrome. */
    present_now();
}

/* ── Subokno "PRIKLADY ANIMACI" (s_view=25) ──────────────────────────────────
 * Sest dlazdic, kazda demonstruje jeden typ animace pouzity v UI, vse bezi
 * NEPRETRZITE ve smycce z app_gpsdo_tick_anim (~20 Hz). Ucel: overit, ze kazda
 * animace renderuje spravne, bez nutnosti trefit se do ~150ms flashe na realnem
 * tlacitku / rozeznat ji v jitrujicim mereni. ⚠️ Zamerne NEZAVISI na
 * g_anim_enabled — je to ukazka, ma se hybat i kdyz jsou animace v UI vypnute
 * (proto vlastni raw ease `ad_ease`, ne `anim_step`). Kazdy tik prekresli vnitrek
 * kazde dlazdice (clear BG_CARD -> obsah); obsah lezi cely uvnitr toho clearu
 * (REPLACE fill = mark_dirty) -> copy-forward pres 3 buffery v poradku. ── */
#define AD_TILE_W 375
#define AD_TILE_H 104
static const prim_rect_t AD_TILE[6] = {
    { 18,  68, AD_TILE_W, AD_TILE_H}, {407,  68, AD_TILE_W, AD_TILE_H},
    { 18, 182, AD_TILE_W, AD_TILE_H}, {407, 182, AD_TILE_W, AD_TILE_H},
    { 18, 296, AD_TILE_W, AD_TILE_H}, {407, 296, AD_TILE_W, AD_TILE_H},
};
static const char *const AD_HDR[6] = {
    "1. Ease-out bar",       "2. Pulsující LED",
    "3. Flash tlačítka",     "4. Eased číslo",
    "5. Zvýraznění číslice", "6. Prolínání (fade)",
};

/* Vnitrni obsahovy obdelnik dlazdice (pod hlavickou karty). */
static prim_rect_t ad_content(int i)
{
    prim_rect_t t = AD_TILE[i];
    return (prim_rect_t){(int16_t)(t.x + 12), (int16_t)(t.y + 40),
                         (int16_t)(t.w - 24), (int16_t)(t.h - 52)};
}

static uint32_t s_ad_frame;    /* citac tiku smycky */
static anim_t   s_ad_bar;      /* dlazdice 1: eased 0..100 */
static anim_t   s_ad_num;      /* dlazdice 4: eased cislo */
static int      s_ad_digit;    /* dlazdice 5: posledni cislice 0..9 */

/* Raw ease-out (ignoruje g_anim_enabled — demo se ma hybat vzdy). */
static float ad_ease(anim_t *a, float k)
{
    float d = a->target - a->cur;
    if (d < 0.5f && d > -0.5f) a->cur = a->target;
    else                       a->cur += d * k;
    return a->cur;
}

static void app_gpsdo_render_animdemo(void)
{
    window_prep();
    view_set(25);
    window_chrome("PŘÍKLADY ANIMACÍ", WIN_TITLE_Y);
    for (int i = 0; i < 6; i++) {
        ui_card_t c = {.rect = AD_TILE[i], .header_label = AD_HDR[i]};
        ui_card_render_chrome(&c);
    }
    /* Reset stavu -> smycka od zacatku (obsah dokresli tick_animdemo ~20 Hz). */
    s_ad_frame = 0;
    anim_reset(&s_ad_bar, 0.0f);
    anim_reset(&s_ad_num, 0.0f);
    s_ad_digit = 0;
    present_now();
}

/* ── Citac (s_view=19): syrovy detail mereni FPGA — kanaly A a B (struktura rámce je z doby deliciho /4 a /16),
 * pocet hran, gate, SEQ a dekodovane chybove priznaky. Zive (~2x/s). Hlavni pouziti = bring-up
 * SPI linky a mereni (bohatsi nez jednoradkovy stav v Diagnostice). Od 2026-10-18 BEZ fazoveho statusu (present/fine)
 * a bez popisu pinu 27/28 -- na nove desce se fazovy vernier nepouziva (carry-chain TDC) a piny uz nejsou /4 a /16. ── */

/* Hodnota okna Citac: dtext s pevnym x a sirkou po pravy okraj karty. */
#define CNT_VX  (DG_LLBL + 150)                        /* 180: value x */
#define CNT_VW  (DG_LX + 764 - 14 - CNT_VX)            /* po pravy vnitrni okraj */

/* ── Okno MERENI (s_view=34) — prezentace mereni (#67) ────────────────────────
 * Perioda / odchylka v jednotkach (Hz/ppm/ppb/ppt) / auto-nominal / offset /
 * statistika N vzorku (mean/σ/p-p) / TFOM. Jadro = meas_present.c/h (pure-logic,
 * kryto selftestem). Sesterske k Citaci (footer "< CITAC" / "MERENI >", bez nav_push -> BACK
 * z obou vede do Menu). Vzorky statistiky pridava app_gpsdo_tick_stats_sample
 * (1/s, jen RUN). ⚠️ Nad screen_main_freq_hz() = DNES SIMULACE -> plny smysl po #2. */
static uint8_t    s_meas_mode = 0;             /* 0 = FREKV, 1 = PERIODA */
static mp_unit_t  s_meas_unit = MP_UNIT_PPB;
static mp_stats_t s_meas_stats;                /* akumulace v tick_stats_sample [Hz] */
/* 🔑 #109: perioda ma VLASTNI akumulator [s], neprepocitava se z `s_meas_stats`.
 * Duvody dva a oba podstatne:
 *  1) prumer period NENI prevraceny prumer kmitoctu (Jensen) a σ_T != σ_f/f² —
 *     prevod statistiky z Hz by tedy dal jina cisla nez skutecna statistika period
 *     (kryje `mp_selftest`: f = 1 a 3 Hz -> 1/mean(f) = 0,5 vs mean(T) = 0,667);
 *  2) reciprocni citac meri periodu PRIMO jako Δt/N, takze vzorek z dvojice
 *     `gate_time_ns`/`edge_count` nese vic platnych cislic nez `1/f` pocitane
 *     z uz zaokrouhleneho `frequency_x100000` (5 desetin).
 * ⚠️ Allan ZUSTAVA frekvencni — σy(τ) je definovana na frakcni frekvenci a
 * prevadet ji do periody by bylo zavadejici (viz STATUS #109). */
static mp_stats_t s_meas_pstats;               /* statistika periody [s] */
static uint32_t   s_meas_pmin_t = 0, s_meas_pmax_t = 0;  /* uptime [s] pri min/max periody */
static const prim_rect_t CNT_MEAS_BTN  = {18,  417, 200, 61};   /* Citac -> MERENI */
static const prim_rect_t MEAS_MODE_BTN = {18,  417, 140, 61};
static const prim_rect_t MEAS_UNIT_BTN = {166, 417, 140, 61};
static const prim_rect_t MEAS_RST_BTN  = {314, 417, 130, 61};
static const prim_rect_t MEAS_CNT_BTN  = {452, 417, 190, 61};   /* MERENI -> Citac */

/* ── Rucni nominal (#67) ─────────────────────────────────────────────────────
 * Footer okna je plny (MODE/JEDNOTKA/RESET/CITAC/ZPET) a karta nema volny radek,
 * takze se nominal prepina TAPEM NA JEHO RADEK — zavedeny idiom teto codebase
 * (karta Druzice bar/sky, Allan, trend). Index 0 = AUTO (nejblizsi kulata
 * reference), dal pevne hodnoty, ktere realne pouzijes jako etalon. */
static const struct { const char *lab; double hz; } MEAS_NOM[] = {
    { "auto",     0.0        },
    { "1 MHz",    1000000.0  },
    { "5 MHz",    5000000.0  },
    { "10 MHz",   10000000.0 },
    { "100 MHz",  100000000.0},
};
#define MEAS_NOM_N ((int)(sizeof(MEAS_NOM)/sizeof(MEAS_NOM[0])))
static uint8_t s_meas_nom_idx = 0;
/* Radek "Nominal:" (y=138) a "Peak-peak:" (y=384) jsou tapovaci — rect kryje
 * label i hodnotu, vyska = rozteci radku. */
/* 🔴 ROZLOZENI PREPRACOVANO 2026-09-01. Do te doby melo okno, ktere se jmenuje
 * „prezentace", DEVET naprosto stejnych radku `kv_row_live` v mono_18 — primarni
 * odecet byl k nerozeznani od „Vzorku (N)". Okno, jehoz ucelem je hodnotu
 * PREZENTOVAT, nemelo zadnou vizualni hierarchii.
 * Nove: headline v typografii hlavni obrazovky (`card_freq_draw`) + pas rozptylu
 * + osm radku tabulky. Svisly rozpocet karty `DG_CARD_FULL_C` (y 62..402):
 *   62..94   hlavicka karty (chrome, baseline 87)
 *   96..134  headline (mono_30, baseline `MEAS_HEAD_Y`)
 *   132..402 devet radku po 30 px (`MEAS_ROW0` + i*`MEAS_ROW_DY`), posledni
 *            baseline 394 -> clear 372..402 = presne na dolni hranu karty.
 * ⚠️ `kv_row_live` cisti `baseline-22 .. +8`, takze krok 30 znamena, ze se boxy
 * PRESNE dotykaji — mensi krok by ukrajoval podtahy predchoziho radku. */
#define MEAS_HEAD_Y  128
#define MEAS_ROW0    154
#define MEAS_ROW_DY  30
#define MEAS_ROW(i)  ((int16_t)(MEAS_ROW0 + (i) * MEAS_ROW_DY))

static const prim_rect_t MEAS_NOM_RECT = {DG_LLBL, (int16_t)(MEAS_ROW0 + MEAS_ROW_DY - 20), 620, 30};
static const prim_rect_t MEAS_PP_RECT  = {DG_LLBL, (int16_t)(MEAS_ROW0 + 8 * MEAS_ROW_DY - 20), 620, 30};
/* Peak-peak radek prepina p2p <-> min/max s casem (kdy nastaly). */
static uint8_t  s_meas_pp_minmax = 0;
static uint32_t s_meas_min_t = 0, s_meas_max_t = 0;   /* uptime [s] pri poslednim min/max */

/* ── Filtr merení (#5) ───────────────────────────────────────────────────────
 * Tap na radek "Primarni:" cykluje VYP -> PRUMER 8 -> MEDIAN 9 -> VYP.
 * ⚠️ Filtruje se POUZE zobrazovana hodnota. Do Allan/histogram/datalogu jdou dal
 * SYROVA mereni — filtrovana data by sigma_y(tau) umele vylepsila a to je presne
 * ten druh cisla, kteremu by se pak nedalo verit. */
/* ⚠️ Tap na headline prepina filtr (VYP/PRUMER/MEDIAN) — zona je vysoka 40 px.
 * Porad pod projektovym minimem dotykoveho cile (60 px), stejne jako ostatni
 * radkove tapy v tomhle okne; je to sekundarni prepinac, ne hlavni ovladani. */
static const prim_rect_t MEAS_PRI_RECT = {DG_LLBL, (int16_t)(MEAS_HEAD_Y - 32), 620, 40};

/* Headline = primarni odecet v typografii hlavni obrazovky. `tag` (napr. popisek
 * zapnuteho filtru) se kresli VEDLE nej mensim `sans_18` — do headline patrit
 * nemuze, `mono_30` je subsetovany na `0123456789,.+-` a pismena by se TISE
 * preskocila. */
static void meas_headline_draw(const char *num, const char *unit, int unc, const char *tag)
{
    prim_fill_rect((prim_rect_t){DG_LLBL, (int16_t)(MEAS_HEAD_Y - 32), 700, 38},
                   UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    int16_t w = card_freq_draw(DG_LLBL, MEAS_HEAD_Y, num, unc, UI_COLOR_INK, unit);
    if (tag && tag[0])
        prim_draw_text((prim_point_t){(int16_t)(DG_LLBL + w + 18), MEAS_HEAD_Y},
                       tag, &ui_font_sans_18, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
}

/* Pas rozptylu: kde lezi AKTUALNI hodnota v rozsahu [min..max], ktery okno uz
 * videlo, a kde je prumer. 🔴 Proc prave tohle: okno uz min/max/prumer/p2p pocita
 * (Welford), ale jako ctyri cisla — z nich clovek nepozna, jestli prave ujizdi
 * k okraji. Pas to rekne na prvni pohled a nikde jinde v pristroji neni.
 * ⚠️ Zamerne se NEKRESLI vypln „od kraje po hodnotu": neni to magnituda, ale
 * POLOHA — plna vypln by svadela cist ji jako sloupcovy graf. */
static void meas_spread_bar(double cur, const mp_stats_t *st)
{
    prim_fill_rect((prim_rect_t){(int16_t)(DG_LLBL + 250), (int16_t)(MEAS_ROW0 - 22), 380, 30},
                   UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_rect_t tr = {(int16_t)(DG_LLBL + 250), (int16_t)(MEAS_ROW0 - 17), 370, 14};
    prim_fill_rect_rounded(tr, 3, UI_COLOR_INK_5, PRIM_BLEND_OVER);
    prim_stroke_rect_rounded(tr, 3, 1, UI_COLOR_LINE);
    if (st->n < 2 || st->max <= st->min) {      /* jeden vzorek -> neni co ukazovat */
        prim_draw_text((prim_point_t){(int16_t)(tr.x + 10), (int16_t)(MEAS_ROW0 - 2)},
                       "sbírám vzorky", &ui_font_sans_14, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
        return;
    }
    double span = st->max - st->min;
    int16_t usable = (int16_t)(tr.w - 6);
    /* Prumer (zelene) a aktualni hodnota (accent, sirsi) jako znacky PRES stopu. */
    double pm = (st->mean - st->min) / span;  if (pm < 0) pm = 0; if (pm > 1) pm = 1;
    double pc = (cur      - st->min) / span;  if (pc < 0) pc = 0; if (pc > 1) pc = 1;
    prim_fill_rect((prim_rect_t){(int16_t)(tr.x + 2 + (int16_t)(pm * usable)),
                                 (int16_t)(tr.y + 2), 3, (int16_t)(tr.h - 4)},
                   UI_COLOR_OK, PRIM_BLEND_OVER);
    prim_fill_rect((prim_rect_t){(int16_t)(tr.x + 1 + (int16_t)(pc * usable)),
                                 tr.y, 5, tr.h},
                   UI_COLOR_ACC, PRIM_BLEND_OVER);
}
static mp_filt_state_t   s_meas_filt;
static uint8_t           s_meas_filt_idx = 0;   /* 0=VYP, 1=PRUM8, 2=MED9 */

static void meas_filt_apply_idx(void)
{
    switch (s_meas_filt_idx) {
    case 1:  mp_filt_reset(&s_meas_filt, MP_FILT_AVG, 8); break;
    case 2:  mp_filt_reset(&s_meas_filt, MP_FILT_MED, 9); break;   /* liche = ostry median */
    default: mp_filt_reset(&s_meas_filt, MP_FILT_OFF, 1); break;
    }
}

/* Persist nastaveni okna MERENI — viz app_gpsdo.h. `s_meas_pp_minmax` se
 * ZAMERNE nepersistuje: je to okamzity pohled na tentyz udaj, ne nastaveni. */
uint8_t app_gpsdo_meas_ui_get(void)
{
    /* bit0 rezim | bity1:3 jednotka | bity4:6 nominal | bit7 filtr(0/1)
     * ⚠️ Na filtr zbyl JEN JEDEN bit, takze se uklada "zapnuty/vypnuty" a typ
     * (prumer vs median) se pri obnove vrati na PRUMER. Radeji nez rozsirovat
     * blob o dalsi bajt kvuli jedne trojhodnote — uzivatel si typ prepne jednim
     * tapem a rozdil je viditelny primo v radku. */
    return (uint8_t)((s_meas_mode & 1u)
                     | (((uint8_t)s_meas_unit & 7u) << 1)
                     | ((s_meas_nom_idx & 7u) << 4)
                     | ((s_meas_filt_idx ? 1u : 0u) << 7));
}

void app_gpsdo_meas_ui_set(uint8_t p)
{
    s_meas_mode = (uint8_t)(p & 1u);
    uint8_t u = (uint8_t)((p >> 1) & 7u);
    /* Sanitizace: cyklus tlacitka jde jen po MP_UNIT_REL, vetsi hodnota by
     * `mp_unit_label` poslala mimo tabulku. */
    s_meas_unit = (mp_unit_t)((u < (uint8_t)MP_UNIT_REL) ? u : (uint8_t)MP_UNIT_PPB);
    uint8_t n = (uint8_t)((p >> 4) & 7u);
    s_meas_nom_idx = (uint8_t)((n < MEAS_NOM_N) ? n : 0u);
    s_meas_filt_idx = (p & 0x80u) ? 1u : 0u;      /* zapnuty -> PRUMER (viz vyse) */
    meas_filt_apply_idx();
}

/* Cas [s] -> citelny retezec ve vhodne jednotce ("123.4567 ns", "1.2345 ms").
 * ⚠️ Bez `%f` (nano.specs nema float formatovani, viz CLAUDE.md) — hodnota se
 * napred preskaluje do zvolene jednotky a tiskne pres `fmt_sdec`. */
static void meas_fmt_time(char *b, size_t n, double sec, int dec)
{
    double sc = 1.0;
    const char *u = mp_time_unit(sec, &sc);
    char v[32];
    fmt_dec_u(v, sizeof v, sec / sc, dec);
    snprintf(b, n, "%s %s", v, u);
}

static void app_gpsdo_render_meas(void)
{
    int first = window_first(34);
    /* ⚠️ `dchg` invariant: zdrojovy buffer (`b`) musi byt >= cache, protoze
     * `strncpy(cache, src, n-1)` cte az n-1 B. V rezimu PERIODA jsou retezce
     * delsi ("123.4567 ns@12345s / ..."), proto c_sd/c_pp vetsi nez driv.
     * ⚠️ `c_pri` MUSI pojmout cely zmenovy klic "<b> <unit> <unc> <tag>"
     * (`key` je deklarovany jako `char key[sizeof c_pri]`): b(63) + unit(2)
     * + unc(11) + tag(23) + 3 mezery + NUL = 103 B. Pri 96 to GCC hlasil jako
     * `-Wformat-truncation` — utnuty klic by dvema RUZNYM hodnotam dal stejny
     * prefix, `dchg` by je vyhodnotil jako "beze zmeny" a radek by ZAMRZL. */
    static char c_pri[128], c_nom[48], c_dev[48], c_off[48], c_tf[24],
                c_n[24], c_mean[48], c_sd[48], c_pp[64], c_spread[48];
    if (first) {
        view_set(34);
        window_chrome("MĚŘENÍ  prezentace", WIN_TITLE_Y);
        ui_card_t c = {.rect = DG_CARD_FULL_C, .header_label = "Perioda / odchylka / statistika / TFOM"};
        ui_card_render_chrome(&c);
        ui_button_t bm = {.rect = MEAS_MODE_BTN, .variant = UI_BUTTON_NORMAL,
                          .label = s_meas_mode ? "PERIODA" : "FREKV."};
        ui_button_render(&bm);
        ui_button_t bu = {.rect = MEAS_UNIT_BTN, .variant = UI_BUTTON_NORMAL,
                          .label = mp_unit_label(s_meas_unit)};
        ui_button_render(&bu);
        ui_button_t br = {.rect = MEAS_RST_BTN, .variant = UI_BUTTON_NORMAL, .label = "RST STAT."};
        ui_button_render(&br);
        ui_button_t bc = {.rect = MEAS_CNT_BTN, .variant = UI_BUTTON_NORMAL, .label = "ANALÝZA >"};
        ui_button_render(&bc);
        c_pri[0]=c_nom[0]=c_dev[0]=c_off[0]=c_tf[0]=c_n[0]=c_mean[0]=c_sd[0]=c_pp[0]=c_spread[0]='\0';
    }
    double hz  = screen_main_freq_hz();
    /* Index 0 = AUTO (dopocitat z mereni), jinak pevne zvolena reference.
     * U02 (revize UI 2026-11-26): kulata hodnota jen do 1 % od mereni; jinak nominal signalu (cele Hz pri jeho
     * zmene, screen_main_freq_nominal) -- odchylka pak ukazuje drift od zacatku mereni, ne 371 234 ppm. */
    int nom_sig = 0;
    double nom = MEAS_NOM[s_meas_nom_idx].hz;
    if (s_meas_nom_idx == 0) {
        nom = mp_nominal_auto_tol(hz, 0.01);
        if (!(nom > 0.0)) { nom = screen_main_freq_nominal(); nom_sig = 1; if (!(nom > 0.0)) nom = hz; }
    }
    int drew = first;
    char b[64], db[32];

    /* #109: v rezimu PERIODA jde CELA karta do casu — nominal, offset i
     * statistika. Statistika ma VLASTNI akumulator (`s_meas_pstats`), neni to
     * prepocet z Hz: prumer period neni prevraceny prumer kmitoctu a σ_T neni
     * σ_f/f² (viz komentar u deklarace + `mp_selftest`). */
    const int per = (s_meas_mode != 0);
    const mp_stats_t *sst = per ? &s_meas_pstats : &s_meas_stats;
    const double nom_t = mp_period_s(nom);        /* nominalni perioda [s] */

    /* Primarni readout: FREKV (fpga_freq_format_val) nebo PERIODA v case.
     * Filtr (#5) se aplikuje JEN tady — statistika nize a vse ostatni pracuje se
     * syrovym `hz` (viz komentar u MEAS_PRI_RECT). */
    double shown = mp_filt_add(&s_meas_filt, hz);
    { const char *unit; int unc;
      if (per) {                                  /* PERIODA — jednotka dle velikosti */
          /* ⚠️ Drive natvrdo ns: pri nizkem kmitoctu (1 Hz = 1e9 ns) to bylo
           * necitelne. `mp_time_unit` vybere s/ms/us/ns/ps. */
          double t = mp_period_s(shown), sc = 1.0;
          unit = mp_time_unit(t, &sc);
          double v = t / sc;
          fmt_dec_u(b, sizeof b, v, 4);      /* ⚠️ NE fmt_fixed — viz jeho komentar */
          unc = card_uncert_digits_m(v, 4);
      } else {                                    /* FREKVENCE [Hz] */
          /* ⚠️ `fpga_freq_format_val`, NE `fmt_hz`: dava tisice teckou a desetinnou
           * CARKU stejne jako headline hlavni obrazovky a Dvojkanal. `fmt_hz` sazi
           * `10000000.00000` (bez oddelovacu, desetinna TECKA) — v okne, ktere se
           * jmenuje „prezentace", by to byl treti zapis tehoz cisla v pristroji. */
          fpga_freq_format_val((uint64_t)(shown * 100000.0 + 0.5), b, sizeof b);
          size_t L = strlen(b);
          if (L > 2 && b[L-2] == 'H' && b[L-1] == 'z') b[L-2] = '\0';
          unit = "Hz"; unc = card_uncert_digits_m(shown, 5);
      }
      char tag[24]; tag[0] = '\0';
      if (s_meas_filt_idx) snprintf(tag, sizeof tag, "[%s]", mp_filt_label(s_meas_filt.mode));
      /* ⚠️ `key` musi byt >= `c_pri`: `dchg` dela `strncpy(cache, key, n-1)`,
       * takze z `key` smi cist az `sizeof(c_pri)-1` B. Vazba pres `sizeof c_pri`
       * drzi invariant sama (tentyz idiom jako u `c_rf` v Dvojkanalu). */
      char key[sizeof c_pri];
      snprintf(key, sizeof key, "%s %s %d %s", b, unit, unc, tag);
      if (first || dchg(c_pri, sizeof c_pri, key)) { meas_headline_draw(b, unit, unc, tag); drew = 1; } }

    /* Pas rozptylu — vlastni zmenovy klic: poloha se hybe i kdyz se text nemeni.
     * ⚠️ Klic se zaokrouhluje `lround`, takze hodnota MUSI byt v jednotce, kde
     * ma cele cislo smysl. Perioda v sekundach je ~1e-7 -> vsechny tri hodnoty
     * by zaokrouhlily na 0 a pas by NIKDY neprekreslil. Skalujeme proto do
     * jednotky aktualni hodnoty (stejna hrubost jako u Hz). */
    { char sk[48];
      double cur_v = per ? mp_period_s(shown) : shown;
      double ks = 1.0;
      if (per) { double sc = 1.0; (void)mp_time_unit(cur_v, &sc); ks = 1.0 / sc; }
      snprintf(sk, sizeof sk, "%ld/%ld/%ld/%lu", lround_f((float)(cur_v * ks)),
               lround_f((float)(sst->min * ks)), lround_f((float)(sst->max * ks)),
               (unsigned long)sst->n);
      if (first || dchg(c_spread, sizeof c_spread, sk)) {
          if (first) prim_draw_text((prim_point_t){DG_LLBL, MEAS_ROW0}, "Rozptyl:",
                                    &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
          meas_spread_bar(cur_v, sst); drew = 1;
      } }

    /* Nominal — AUTO (nejblizsi kulata reference) nebo rucne zvoleny. Zdroj je
     * v zavorce, aby bylo poznat, jestli se cislo dopocitava z mereni. */
    { char nb[32];
      if (per) meas_fmt_time(nb, sizeof nb, nom_t, 4);
      else     fmt_hz(nom, nb, sizeof nb);
      snprintf(b, sizeof b, "%s  (%s)", nb, nom_sig ? "auto: signál" : MEAS_NOM[s_meas_nom_idx].lab); }
    if (first || dchg(c_nom, sizeof c_nom, b)) { kv_row_live(MEAS_ROW(1), "Nominál:", b, UI_COLOR_INK_2, first); drew = 1; }

    /* Odchylka ve zvolene jednotce. V rezimu PERIODA se pocita Z PERIOD
     * (T vs T_nom), ne z kmitoctu: relativni odchylka periody ma OPACNE
     * znamenko nez frekvencni, takze prevzit frekvencni cislo by rovnou lhalo.
     * ⚠️ MP_UNIT_HZ je absolutni rozdil — ten v case NENI v Hz, tiskne se casem. */
    if (per) {
        if (s_meas_unit == MP_UNIT_HZ) meas_fmt_time(b, sizeof b, mp_period_s(hz) - nom_t, 4);
        else fmt_rel_unit(b, sizeof b, mp_deviation(mp_period_s(hz), nom_t, MP_UNIT_REL), s_meas_unit, 0);
    } else if (s_meas_unit == MP_UNIT_HZ) {
        fmt_dec_u(db, sizeof db, mp_deviation(hz, nom, MP_UNIT_HZ), 4);
        snprintf(b, sizeof b, "%s Hz", db);
    } else {
        fmt_rel_unit(b, sizeof b, mp_deviation(hz, nom, MP_UNIT_REL), s_meas_unit, 0);
    }
    if (first || dchg(c_dev, sizeof c_dev, b)) { kv_row_live(MEAS_ROW(2), "Odchylka:", b, UI_COLOR_ACC, first); drew = 1; }

    /* Offset od nominalu — [Hz], v rezimu PERIODA v case. */
    if (per) meas_fmt_time(b, sizeof b, mp_period_s(hz) - nom_t, 4);
    else     fmt_hz(hz - nom, b, sizeof b);
    if (first || dchg(c_off, sizeof c_off, b)) { kv_row_live(MEAS_ROW(3), "Offset:", b, UI_COLOR_INK_2, first); drew = 1; }

    /* TFOM (odhad z kvality GPS + holdover/warmup). */
    { gps_data_t g; gps_get(&g);
      int holdover = (!g.valid && g.fixes > 0);
      int warmup   = !warmup_ready(NULL);   /* NULL = nezajima nas sklon, jen bool */
      mp_tfom_t tf = mp_tfom(g.valid, g.fix_mode, g.num_sat, g.hdop, holdover, warmup);
      snprintf(b, sizeof b, "%u  %s", (unsigned)tf.level, tf.label);
      if (first || dchg(c_tf, sizeof c_tf, b)) {
          prim_color_t tc = (tf.level <= 2) ? UI_COLOR_OK : (tf.level <= 6) ? UI_COLOR_WARN : UI_COLOR_BAD;
          kv_row_live(MEAS_ROW(4), "TFOM:", b, tc, first); drew = 1;
      }
    }

    /* Statistika N vzorku (Welford; akumuluje tick_stats_sample 1/s jen RUN, RESET nuluje).
     * `sst` je podle rezimu Hz nebo sekundovy akumulator — viz `s_meas_pstats`. */
    snprintf(b, sizeof b, "%lu", (unsigned long)sst->n);
    if (first || dchg(c_n, sizeof c_n, b)) { kv_row_live(MEAS_ROW(5), "Vzorků (N):", b, UI_COLOR_INK_2, first); drew = 1; }

    if (per) meas_fmt_time(b, sizeof b, sst->mean, 4);
    else     fmt_hz(sst->mean, b, sizeof b);
    if (first || dchg(c_mean, sizeof c_mean, b)) { kv_row_live(MEAS_ROW(6), "Průměr:", b, UI_COLOR_INK, first); drew = 1; }

    if (per) meas_fmt_time(b, sizeof b, mp_stats_sd(sst), 4);
    else {
        /* 🔴 Drive `fmt_fixed(...,5)` = tise jen cela cast -> σ hlasila vzdy
         * „0 Hz" (σ dobreho OCXO je hluboko pod 1 Hz). Viz fmt_dec_u. */
        fmt_dec_u(db, sizeof db, mp_stats_sd(sst), 5);
        snprintf(b, sizeof b, "%s Hz", db);
    }
    if (first || dchg(c_sd, sizeof c_sd, b)) { kv_row_live(MEAS_ROW(7), "σ (n-1):", b, UI_COLOR_VIOLET, first); drew = 1; }

    /* Peak-peak NEBO min/max s casem, kdy nastaly (tap na radek prepina).
     * Casova znacka je to, co u dlouheho mereni zajima — "kdy to ujelo". */
    if (s_meas_pp_minmax && sst->n) {
        char lo[24], hi[24];
        if (per) {
            /* Odchylka od NOMINALNI periody + kdy nastala (vlastni casove znacky
             * periodoveho akumulatoru — min periody nastane pri max kmitoctu,
             * takze frekvencni znacky by ukazovaly na jiny okamzik). */
            meas_fmt_time(lo, sizeof lo, sst->min - nom_t, 3);
            meas_fmt_time(hi, sizeof hi, sst->max - nom_t, 3);
            snprintf(b, sizeof b, "%s@%lus / %s@%lus", lo, (unsigned long)s_meas_pmin_t,
                     hi, (unsigned long)s_meas_pmax_t);
        } else {
            fmt_fixed(lo, sizeof lo, (float)(sst->min - nom), 3);
            fmt_fixed(hi, sizeof hi, (float)(sst->max - nom), 3);
            snprintf(b, sizeof b, "%s@%lus / %s@%lus", lo, (unsigned long)s_meas_min_t,
                     hi, (unsigned long)s_meas_max_t);
        }
    } else if (per) {
        meas_fmt_time(b, sizeof b, mp_stats_p2p(sst), 4);
    } else {
        fmt_dec_u(db, sizeof db, mp_stats_p2p(sst), 5);
        snprintf(b, sizeof b, "%s Hz", db);
    }
    if (first || dchg(c_pp, sizeof c_pp, b)) {
        kv_row_live(MEAS_ROW(8), s_meas_pp_minmax ? "Min/max:" : "Peak-peak:", b, UI_COLOR_INK_2, first);
        drew = 1;
    }

    if (drew) present_now();
}

static void app_gpsdo_render_counter(void)
{
    int first = window_first(19);
    static char c_link[64], c_f4[48], c_f16[48], c_edge[24], c_gate[24], c_seq[16], c_err[24];
    if (first) {
        view_set(19);
        window_chrome("ČÍTAČ  detail měření", WIN_TITLE_Y);
        ui_card_t c = {.rect = DG_CARD_FULL_C, .header_label = "FPGA reciproké měření (SPI2)"};
        ui_card_render_chrome(&c);
        /* U14 (revize UI 2026-11-26): radky o 12 px niz (prvni 104 -> 116) -- 104 se dotykal nadpisu karty (baseline 87). */
        dlabel(DG_LLBL, 116, "SPI link");
        dlabel(DG_LLBL, 150, "f kanál A");
        dlabel(DG_LLBL, 184, "f kanál B");
        dlabel(DG_LLBL, 218, "Hrany");      /* edge_count = pocet period v okne */
        dlabel(DG_LLBL, 252, "Gate");
        dlabel(DG_LLBL, 286, "SEQ");
        dlabel(DG_LLBL, 320, "Chyby");
        ui_button_t bmeas = {.rect = CNT_MEAS_BTN, .variant = UI_BUTTON_NORMAL, .label = "MĚŘENÍ >"};
        ui_button_render(&bmeas);   /* -> sesterske okno MERENI (#67, bez nav_push) */
        c_link[0] = c_f4[0] = c_f16[0] = c_edge[0] = c_gate[0] = c_seq[0] = c_err[0] = '\0';
    }

    fpga_meas_t m;
    int seen = fpga_freq_get_last(&m) ? 1 : 0;
    int drew = first;
    char b[48];

    /* SPI status (stejny text jako Diagnostika, barva dle linky) — bez mezikopie,
     * status muze mit az 63 znaku (b je jen 48 B). Box CNT_VW=588 je (na rozdil
     * od uzsiho DG_COLW-24 v Diagnostice) dost velky i pro realny NOLINK radek
     * pri mono_18 (overeno tabulkou fontu — proto TADY bump, v Diagnostice ne). */
    if (first || dchg(c_link, sizeof c_link, (const char *)g_spi_text))
        { dtext(CNT_VX, 116, CNT_VW, (const char *)g_spi_text,
                g_spi_ok ? UI_COLOR_OK : UI_COLOR_BAD, &ui_font_mono_18); drew = 1; }

    /* Kmitocty ABSOLUTNICH kanalu A a B (U07 revize UI 2026-11-26): tytez funkce jako Dvojkanal
     * (fpga_meas_freq_ch + dualch_status). Do te doby kanal B cetl `freq16_x100000` = pole protokolu v2, ktere
     * je u v3 nulove -> "0,00000Hz", zatimco Dvojkanal ukazoval 150 MHz. Kanal bez signalu: "--" a duvod. */
    for (int ch = 0; ch < 2; ch++) {
        int pres = 0;
        const char *sts = dualch_status(seen, &m, ch, 0, &pres);
        if (pres) fpga_freq_format_val(fpga_meas_freq_ch(&m, ch), b, sizeof b);
        else      snprintf(b, sizeof b, "--  (%s)", sts);
        char *cache = ch ? c_f16 : c_f4;
        _Static_assert(sizeof c_f16 == sizeof c_f4, "cache kanalu A a B musi mit stejnou velikost");
        if (first || dchg(cache, sizeof c_f4, b)) {
            prim_color_t fc = !pres ? UI_COLOR_INK_3
                            : fpga_meas_err_ch(&m, ch) ? UI_COLOR_BAD
                            : (g_freq_stale ? UI_COLOR_INK_3 : UI_COLOR_INK);
            dtext(CNT_VX, (int16_t)(ch ? 184 : 150), CNT_VW, b, fc, &ui_font_mono_18); drew = 1;
        }
    }

    /* Hrany (pocet period v okne; < 2^32 pri gate ~21 s a pinu <= 100 MHz) */
    if (seen) snprintf(b, sizeof b, "%lu period", (unsigned long)m.edge_count);
    else      snprintf(b, sizeof b, "--");
    if (first || dchg(c_edge, sizeof c_edge, b))
        { dtext(CNT_VX, 218, CNT_VW, b, UI_COLOR_INK_2, &ui_font_mono_18); drew = 1; }

    /* Gate v ms (~250, kolisa — reciproke okno ceka na hrany) */
    if (seen) snprintf(b, sizeof b, "%lu.%03lu ms", (unsigned long)(m.gate_time_ns / 1000000ULL),
                       (unsigned long)((m.gate_time_ns % 1000000ULL) / 1000ULL));
    else      snprintf(b, sizeof b, "--");
    if (first || dchg(c_gate, sizeof c_gate, b))
        { dtext(CNT_VX, 252, CNT_VW, b, UI_COLOR_INK_2, &ui_font_mono_18); drew = 1; }

    if (seen) snprintf(b, sizeof b, "%lu", (unsigned long)m.sequence);
    else      snprintf(b, sizeof b, "--");
    if (first || dchg(c_seq, sizeof c_seq, b))
        { dtext(CNT_VX, 286, CNT_VW, b, UI_COLOR_INK_2, &ui_font_mono_18); drew = 1; }

    /* Dekodovane chybove priznaky (error_flags + status2) */
    if (!seen) snprintf(b, sizeof b, "--");
    else {
        b[0] = '\0';
        if (m.error_flags & FPGA_ERR_SIGNAL_LOST) strncat(b, "LOST ", sizeof b - strlen(b) - 1);
        if (m.error_flags & FPGA_ERR_OVERFLOW)    strncat(b, "OVF ",  sizeof b - strlen(b) - 1);
        if (m.error_flags & FPGA_ERR_MEAS)        strncat(b, "E-A ",  sizeof b - strlen(b) - 1);   /* F-0261: kanal A, ne /4 */
        if (m.status2     & FPGA_ST2_DIV16_ERR)   strncat(b, "E-B",   sizeof b - strlen(b) - 1);   /* kanal B, ne /16 */
        if (b[0] == '\0') snprintf(b, sizeof b, "žádné");
    }
    if (first || dchg(c_err, sizeof c_err, b)) {
        int ok = seen && strcmp(b, "zadne") == 0;
        dtext(CNT_VX, 320, CNT_VW, b, !seen ? UI_COLOR_INK_3 : (ok ? UI_COLOR_OK : UI_COLOR_BAD),
              &ui_font_mono_18); drew = 1;
    }

    if (drew) present_now();
}

/* ── Selftest (s_view=20): per-test vysledky pure-logic unit testu + tlacitko
 * SPUSTIT (run_selftests bezi v UiTasku — zadny HW, ~ms).
 * ⚠️ Sdileny stav TAM JE (nekolik testu drzi velke buffery jako `static`, aby
 * nepretekly stack) — hlida ho zamek uvnitr `run_selftests()`; soubeh s
 * defaultTaskem/UartTaskem vrati posledni znamy vysledek misto spusteni.
 * Plny redraw pri kazdem volani (staticke okno, neni v ticku). ── */
static const prim_rect_t ST_RUN_RECT = {18, 417, 180, 61};
/* Pocitadlo behu selftestu + uptime posledniho — viditelna zpetna vazba tlacitka
 * SPUSTIT (vysledek 15/15 je porad stejny, viz komentar v render_selftest). */
static uint16_t s_selftest_runs   = 0;
static uint32_t s_selftest_last_s = 0;
static void app_gpsdo_render_selftest(void)
{
    window_prep();
    view_set(20);
    window_chrome("SELFTEST", WIN_TITLE_Y);
    ui_button_t run = {.rect = ST_RUN_RECT, .variant = UI_BUTTON_ACTIVE, .label = "SPUSTIT"};
    ui_button_render(&run);
    ui_card_t c = {.rect = DG_CARD_FULL_TALL, .header_label = "Pure-logic unit testy (běží i při bootu)"};
    ui_card_render_chrome(&c);
    /* Poradi MUSI sedet s run_selftests / g_selftest_detail (freertos_shared.h).
     * ⚠️ ST_N se ODVOZUJE ze SELFTEST_N, uz NENI vlastni cislo: drive tu bylo
     * natvrdo 13, zatimco testu bylo 14 -> okno tise vynechavalo POSLEDNI test
     * (benchmark pameti), pritom UART hlasil 15/15. `_Static_assert` nize hlida,
     * ze pribyl i popisek — pri dalsim testu uz to spadne pri prekladu. */
    #define ST_N SELFTEST_N
    static const char *NAMES[ST_N] = {
        "CRC16 (SPI protokol)",     /* crc16("123456789") == 0x29B1 */
        "FPGA rámec + regrese",     /* fpga_freq_select_selftest: ramec 0x0426, xm/ym, regrese (F-0261: drive „Hystereze /4 <-> /16") */
        "GPS parser (NMEA)",
        "Format + histogram",       /* fmt_frac + hist_h vektory (screen_main) */
        "Maidenhead lokátor",
        "Kalendář + DST (zóna)",    /* rtc_apply_tz prehoupnuti + EU CET/CEST hranice */
        "Datalog záznam + CRC",     /* pack/unpack 32B zaznamu + kalendar->unix */
        "Math + limity",            /* meas_math: Mx+B, NULL, pass/fail (#43/#44) */
        "Sestava (sanitizace)",     /* setup: clamp jas/dim/zona/M (#54) */
        "Auto-cal (verdikt)",       /* autocal: PASS/WARN/FAIL pasma (#68) */
        "Prezentace měření",        /* meas_present: perioda/nominal/jednotky/stat/TFOM (#67) */
        "SCPI parser",              /* scpi_selftest: case/kratka-dlouha forma/hierarchie (#25) */
        "IPC seqlock + ring",       /* ipc_selftest: seqlock parita + cmd/resp ring (#19/#20) */
        "Vzory benchmarku",         /* membench_selftest: generatory vzoru + pocitani chybnych bitu */
        "Fázový sum (FFT)",         /* pn_selftest: FFT korektnost + PSD normalizace + L(f) prevod (#45) */
        "Datová cache (index)",     /* sdram_log_selftest: indexovani ringu pred i po pretoceni */
    };
    _Static_assert(sizeof(NAMES) / sizeof(NAMES[0]) == SELFTEST_N,
                   "okno Selftest nema popisek pro kazdy test z run_selftests");
    /* ⚠️ LAYOUT PREPSAN 2026-08-15 (HW pruchod): puvodni JEDEN sloupec s rozteci
     * 18 px se PREKRYVAL — `ui_font_mono_18` ma `line_height` 23 (ascent 18 +
     * descent 5), takze roztec 18 nechala nula mezeru a descent zasahoval do
     * dalsiho radku. Ted DVA SLOUPCE (ST_SPLIT + zbytek, dnes 8+8) s rozteci 26 px: text se
     * neprekryva a karta je vyuzita po sirce (drive prazdna prava polovina).
     * Sirka labelu: nejdelsi je "Datalog zaznam + CRC" = 20 znaku x 11 px
     * (mono_18 advance) = 220 px -> vysledek na +240 se bezpecne vejde. */
    #define ST_ROW_DY  26
    #define ST_COL_A   DG_LLBL              /* levy sloupec: label */
    #define ST_COL_B   (DG_LX + 392)        /* pravy sloupec: label */
    #define ST_RES_DX  240                  /* offset vysledku od labelu */
    /* ⚠️ ST_SPLIT drz na polovine ST_N (zaokrouhlene nahoru). Delsi sloupec smi mit
     * nejvyse 8 radku: 9. radek by padl na y=320, kde uz je souhrn "Celkem" /
     * "beh #" — pri 16 testech a ST_SPLIT 7 by se prave prekryly. */
    #define ST_SPLIT   ((ST_N + 1) / 2)     /* prvni polovina vlevo, zbytek vpravo */
    _Static_assert(ST_N - ST_SPLIT <= 8, "pravy sloupec Selftestu by narazil na souhrn na y=320");
    int pass = 0;
    for (int i = 0; i < ST_N; i++) {
        int16_t col = (i < ST_SPLIT) ? (int16_t)ST_COL_A : (int16_t)ST_COL_B;
        int16_t yy  = (int16_t)(112 + (i < ST_SPLIT ? i : i - ST_SPLIT) * ST_ROW_DY);
        dlabel(col, yy, NAMES[i]);
        uint8_t r = g_selftest_detail[i];
        const char *rs = (r == 1) ? "PASS" : (r == 2) ? "FAIL" : "---";
        prim_draw_text((prim_point_t){(int16_t)(col + ST_RES_DX), yy}, rs, &ui_font_mono_18,
                       (r == 1) ? UI_COLOR_OK : (r == 2) ? UI_COLOR_BAD : UI_COLOR_INK_4,
                       PRIM_ALIGN_LEFT);
        if (r == 1) pass++;
    }
    char b[24];
    if (g_selftest_res == 0) snprintf(b, sizeof b, "nespuštěn");
    else                     snprintf(b, sizeof b, "%d/%d %s", pass, ST_N, pass == ST_N ? "PASS" : "FAIL");
    /* Souhrn na y=320 (ne 312): pravy sloupec ma nove 8 radku (15 testu) a konci
     * na y=294 -> 312 by se prekryvalo (jen 18 px < roztec 26). 320 = 294 + 26. */
    dlabel(ST_COL_A, 320, "Celkem");
    prim_draw_text((prim_point_t){(int16_t)(ST_COL_A + ST_RES_DX), 320}, b, &ui_font_mono_18,
                   g_selftest_res == 0 ? UI_COLOR_INK_4 : (pass == ST_N ? UI_COLOR_OK : UI_COLOR_BAD),
                   PRIM_ALIGN_LEFT);
    /* ⚠️ Indikace BEHU: vysledek je pokazde stejny (napr. 15/15), takze bez tohohle
     * nebylo poznat, jestli SPUSTIT vubec neco udelalo — pusobilo to jako "znovu
     * se nespusti" (HW pruchod 2026-08-15). Cislo behu + uptime se meni vzdy. */
    if (s_selftest_runs) {
        char rb[40];
        snprintf(rb, sizeof rb, "běh #%u v %lu s", (unsigned)s_selftest_runs,
                 (unsigned long)s_selftest_last_s);
        prim_draw_text((prim_point_t){(int16_t)ST_COL_B, 320}, rb, &ui_font_mono_18,
                       UI_COLOR_ACC, PRIM_ALIGN_LEFT);
    }
    #undef ST_N
    #undef ST_ROW_DY
    #undef ST_COL_A
    #undef ST_COL_B
    #undef ST_RES_DX
    #undef ST_SPLIT
    prim_draw_text((prim_point_t){DG_LLBL, 356},
                   "Destruktivní HW testy zvlášť: UART qspitest / storetest.",
                   &ui_font_sans_16, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    present_now();
}

/* ── Cas / zona (s_view=22, vlastni dlazdice v Menu) ────────────────────────
 * RTC bezi VZDY v UTC (GPS sync); tady se voli ZOBRAZOVACI zona: AUTO CET/CEST
 * (EU pravidlo letniho casu, rtc_cest_active) nebo rucni posun -12..+14 h.
 * Zive UTC + lokalni cas (~2x/s v app_gpsdo_tick) = okamzity nahled volby. */

/* Efektivni zona jako text ("CEST"/"CET" v AUTO — pocitano zive z UTC data,
 * ne z g_tz_label ktery muze byt az 1 s pozadu; "UTC+2" v rucnim rezimu). */
static void cas_zone_value(char *out, size_t n)
{
    if (g_tz_auto) {
        char rt[24];
        strncpy(rt, (const char *)g_rtc_text, sizeof rt - 1); rt[sizeof rt - 1] = '\0';
        if (rt[0] >= '0' && rt[0] <= '9') {
            uint16_t y = (uint16_t)((rt[0]-'0')*1000 + (rt[1]-'0')*100 + (rt[2]-'0')*10 + (rt[3]-'0'));
            uint8_t mo = (uint8_t)((rt[5]-'0')*10 + (rt[6]-'0'));
            uint8_t dd = (uint8_t)((rt[8]-'0')*10 + (rt[9]-'0'));
            uint8_t hh = (uint8_t)((rt[11]-'0')*10 + (rt[12]-'0'));
            snprintf(out, n, "%s", rtc_cest_active(y, mo, dd, hh) ? "CEST" : "CET");
        } else {
            snprintf(out, n, "CET/CEST");   /* RTC jeste nebezi (pred prvnim tickem) */
        }
    } else {
        int tz = (int)g_tz_offset_h;
        if (tz == 0) snprintf(out, n, "UTC");
        else         snprintf(out, n, "UTC%+d", tz);
    }
}

/* Partial update rezimu: AUTO/RUCNI tlacitko + velka hodnota zony mezi -/+. */
/* Hodnota zony centrovana na stred TZ_MINUS/PLUS (y=310,h=64 -> stred342;
 * drive h=56 -> stred338). Posunuto +4 px se zvetsenim tlacitek. */
static void cas_upd_mode(void)
{
    /* ⚠️ Klíčové: REPLACE clear PŘED ui_button_render (bylo bez něj — bug,
     * viz níže). Tohle je JEDINÝ přepínač v appce, ktery meni VARIANTU (a tedy
     * barvu) tlačítka při partial redrawu bez předchozího blit_bg_region —
     * footer tlačítka (RUN/STOP…) mají blit_bg_region v screen_main_redraw_button,
     * ostatní partial-redraw tlačítka v appce (MUTE/AUTODIM/LANG) drží stále
     * stejnou variantu (NORMAL), takže i bez clearu vypadají OK.
     * Root cause: prim_fill_rect_rounded kreslí rohy přes aa_corner ->
     * prim_internal_blend_px, ktery pise PRIMO do framebufferu a OBCHAZI
     * mark_dirty (ten se vola jen z DMA2D d2d_fill/d2d_blit_ex). Rohy tlacitka
     * se tedy NIKDY nezaznamenaji jako "dirty" -> pri triple bufferingu
     * (copy-forward jen oznacenych oblasti) se do noveho back bufferu
     * nezkopiruji a zustane tam "duch" ze 2 snimku zpet — po zmene varianty
     * (jina barva) je to videt jako čtverečky v rozich tlačítka. REPLACE
     * clear pres CELY obdelnik pred kreslenim jde DMA2D rychlou cestou (viz
     * fill.c: blend==REPLACE), ktera mark_dirty VOLA — takze nasledny AA
     * blend rohu uz spada do JIZ oznacene (a tedy spravne kopirovane) oblasti,
     * presne jako to dela dtext_a pro text (viz komentar v prim_stm32_hal.c). */
    prim_fill_rect(TZ_AUTO_RECT, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    ui_button_t ab = {.rect = TZ_AUTO_RECT,
                      .variant = g_tz_auto ? UI_BUTTON_ACTIVE : UI_BUTTON_NORMAL,
                      .label = g_tz_auto ? "AUTO CET/CEST" : "RUČNÍ POSUN"};
    ui_button_render(&ab);
    char b[12];
    cas_zone_value(b, sizeof b);
    prim_fill_rect((prim_rect_t){106, 318, 140, 48}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_draw_text((prim_point_t){176, 350}, b, &ui_font_mono_25, UI_COLOR_ACC, PRIM_ALIGN_CENTER);
}

/* ── Okno SIT (s_view=35) — konfigurace Ethernetu ────────────────────────────
 * Vstup: Nastaveni -> "SIT >". Drzi DHCP vs statickou adresu; hodnoty persistuji
 * v syscfg blobu (W25Q).
 *
 * ⚠️ POCTIVE K UZIVATELI: dnes to NIC nekonfiguruje. HODINY UZ JSOU SPRAVNE
 * (HSE 10->25 MHz, v0.6.0, PHY dostava 25 MHz na CLKIN — overeno scope), ale PHY
 * zatim NEODPOVIDA na MDIO (REF_CLK=0 = vnitrni PLL PHY se nezamkla). Resi se HW:
 * uroven/tvar 25 MHz (TCXO clipped-sine vs CMOS), nRST net, nINTSEL strap.
 * Diagnostika `eth`/`eth clk`, detaily STATUS #24 + ETH_BRINGUP_CHECKLIST.md §2.
 * Okno to rovnou rika, misto aby predstiralo funkcni sit.
 *
 * Az PHY ozije a prijde lwIP (etapa F5), pouzije se tato konfigurace beze zmeny:
 * `g_net_dhcp` -> `dhcp_start()`, jinak `netif_set_addr()`.
 * DHCP klienta NEBUDEME psat — lwIP ho ma (`LWIP_DHCP`), viz F5. */
/* ⚠️ y POSUNUTO 268 -> 284 (HW pruchod 2026-08-15): header_label karty se kresli
 * na baseline `rect.y + UI_DIM_CARD_PAD_Y(9) + 16` = rect.y+25, takze u karty
 * zacinajici na 248 sahal text do ~278 a PREKRYVAL tlacitka na 268. */
static const prim_rect_t NET_DHCP_RECT  = { 40, 284, 190, 64};   /* DHCP ZAP/VYP */
static const prim_rect_t NET_FIELD_RECT = {246, 284, 176, 64};   /* IP / MASKA / BRANA */
static const prim_rect_t NET_OCT_RECT   = {438, 284, 130, 64};   /* vyber oktetu 1..4 */
/* Okno PRISTUP (s_view=42, WEB_UI_PLAN W0) — tlacitko v okne SIT + jeho vlastni ovladace. */
static const prim_rect_t NET_ACCESS_RECT = {18, 417, 200, 56};   /* SIT -> PRISTUP */
static const prim_rect_t NET_SVC_RECT    = {226, 417, 200, 56};  /* SIT -> SITOVE SLUZBY (v0.45.56) */
static const prim_rect_t NET_DIAG_RECT   = {434, 417, 206, 56};  /* SIT -> DIAGNOSTIKA (v1.5.0, s_view 60) */
static const prim_rect_t ND_TDR_RECT     = {18, 417, 260, 56};   /* DIAGNOSTIKA: TEST KABELU (TDR) */
/* Okno SITOVE SLUZBY (s_view=59): vyber sluzby, zap/vyp, cil (IP, port, perioda) / korekce NTP. Bez klavesnice: hodnoty se meni
 * tlacitky -/+ s volitelnym krokem (stejny princip jako staticka IP v okne SIT). Jmeno a heslo MQTT jde jen pres UART (`net mqtt user|pass`). */
/* (pozice prvku okna SITOVE SLUZBY jsou pohyblive: viz ns_row_y() a spol. u funkce ns_draw_full) */
static const prim_rect_t ACC_TOGGLE_RECT = {430, 120, 300, 64};  /* ovladani ZAP/VYP */
static const prim_rect_t ACC_NEWPASS_RECT= {430, 300, 300, 64};  /* nove heslo */
static const prim_rect_t ACC_NOPASS_RECT = {430, 212, 300, 64};  /* heslo POZADOVAT / BEZ HESLA */

static const prim_rect_t NET_MINUS_RECT = {584, 284,  90, 64};
static const prim_rect_t NET_PLUS_RECT  = {684, 284,  98, 64};
static uint8_t s_net_field = 0;   /* 0=IP 1=maska 2=brana */
static uint8_t s_net_oct   = 0;   /* 0..3 (zleva) */

static volatile uint32_t *net_field_ptr(void)
{
    return (s_net_field == 0) ? &g_net_ip : (s_net_field == 1) ? &g_net_mask : &g_net_gw;
}
static void net_fmt(char *b, size_t n, uint32_t a)
{
    snprintf(b, n, "%lu.%lu.%lu.%lu", (unsigned long)((a >> 24) & 0xFFu),
             (unsigned long)((a >> 16) & 0xFFu), (unsigned long)((a >> 8) & 0xFFu),
             (unsigned long)(a & 0xFFu));
}
/* Prekresli radek hodnoty + popisky tlacitek (volano pri kazde zmene). */
static void net_upd_values(void)
{
    static const char *const FLD[3] = { "IP", "MASKA", "BRÁNA" };
    char b[24];
    ui_button_t db = {.rect = NET_DHCP_RECT,
                      .variant = g_net_dhcp ? UI_BUTTON_STOP : UI_BUTTON_RUN,   /* barva=AKCE, viz RUN/STOP */
                      .label = g_net_dhcp ? "DHCP: VYPNOUT" : "DHCP: ZAPNOUT"};   /* label=AKCE (F-0141) */
    ui_button_render(&db);
    ui_button_t fb = {.rect = NET_FIELD_RECT, .variant = UI_BUTTON_NORMAL, .label = FLD[s_net_field]};
    ui_button_render(&fb);
    snprintf(b, sizeof b, "OKTET %u", (unsigned)(s_net_oct + 1u));
    ui_button_t ob = {.rect = NET_OCT_RECT, .variant = UI_BUTTON_NORMAL, .label = b};
    ui_button_render(&ob);

    /* Pri DHCP jsou staticke hodnoty jen informativni -> ztlumene. */
    net_fmt(b, sizeof b, *net_field_ptr());
    prim_fill_rect((prim_rect_t){40, 354, 500, 42}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_draw_text((prim_point_t){40, 386}, b, &ui_font_mono_25,
                   g_net_dhcp ? UI_COLOR_INK_3 : UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
}

/* ── Okno DISPLEJ (s_view=36) ────────────────────────────────────────────────
 * Jas + auto-dim, presunute z Nastaveni 2026-08-13 (Nastaveni je od te doby
 * cisty rozcestnik). Geometrie ovladacu (BR_*, ADEN_*, DIM_*) zustala beze
 * zmeny — lezela v leve polovine okna, coz tady sedi stejne dobre. */
static void app_gpsdo_render_display(void)
{
    window_prep();
    view_set(36);
    window_chrome("DISPLEJ", WIN_TITLE_Y_TIGHT);
    anim_reset(&s_settings_br, (float)g_brightness);   /* bez nabehu pri otevreni */

    /* ⚠️ LAYOUT PREPSAN 2026-08-15 (HW pruchod): karty posunuty NAHORU (nad nimi
     * bylo ~96 px prazdna) a poznamka je nove DOLE PRES CELOU SIRKU — driv sedela
     * vpravo dole ve ctvrtine a text v ni byl natesno. Ovladace (BR_*, ADEN_*,
     * DIM_*, THEME_RECT) posunuty o -76 px; pouzivaji se VYHRADNE v tomto okne. */
    ui_card_t c1 = {.rect = {DG_LX, 76, DG_COLW, 108}, .header_label = "Jas displeje"};
    ui_card_render_chrome(&c1);
    ui_button_t bmin  = {.rect = BR_MINUS, .variant = UI_BUTTON_NORMAL, .label = "-"};
    ui_button_t bplus = {.rect = BR_PLUS,  .variant = UI_BUTTON_NORMAL, .label = "+"};
    ui_button_render(&bmin);
    ui_button_render(&bplus);
    settings_upd_jas();

    ui_card_t c2 = {.rect = {DG_LX, 194, DG_COLW, 110},
                    .header_label = "Auto-dim (hodiny po nečinnosti)"};
    ui_card_render_chrome(&c2);
    ui_button_t dmin  = {.rect = DIM_MINUS, .variant = UI_BUTTON_NORMAL, .label = "-"};
    ui_button_t dplus = {.rect = DIM_PLUS,  .variant = UI_BUTTON_NORMAL, .label = "+"};
    ui_button_render(&dmin);
    ui_button_render(&dplus);
    settings_upd_dim();

    /* Vzhled (barevne schema) — presunuto sem z Nastaveni 2026-08-13. */
    ui_card_t c3 = {.rect = {DG_RX, 76, DG_COLW, 110}, .header_label = "Vzhled"};
    ui_card_render_chrome(&c3);
    settings_upd_theme();

    /* Rozlozeni hlavni obrazovky (vraceno 2026-08-23) — symetricky pod Vzhledem,
     * stejne y jako Auto-dim vlevo. Patri sem ze stejneho duvodu jako Vzhled:
     * je to vlastnost displeje, ne mereni. */
    ui_card_t c5 = {.rect = {DG_RX, 194, DG_COLW, 110},
                    .header_label = "Rozložení hlavní obrazovky"};
    ui_card_render_chrome(&c5);
    settings_upd_layout();

    /* Spodni rada (2026-09-27): vlevo hustota Allanova grafu, vpravo poznamka.
     * Poznamka byla do te doby pres celou sirku; zkracene radky sans_16 maji
     * zmerene 323 a 268 px pri dostupnych 348 (376 - 2x14). Header label karty
     * ma baseline rect.y+25 (=339), text az od 368; karta konci 410, footer 417. */
    ui_card_t c6 = {.rect = {DG_LX, 314, DG_COLW, 96}, .header_label = "Allan: bodů na dekadu"};
    ui_card_render_chrome(&c6);
    settings_upd_allan();
    ui_card_t c4 = {.rect = {DG_RX, 314, DG_COLW, 96}, .header_label = "Pozn."};
    ui_card_render_chrome(&c4);
    prim_draw_text((prim_point_t){(int16_t)(DG_RX + 14), 368},
                   "Auto-dim ztlumí podsvícení, ukáže hodiny.",
                   &ui_font_sans_16, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    prim_draw_text((prim_point_t){(int16_t)(DG_RX + 14), 394},
                   "První dotek jen probudí (bez akce).",
                   &ui_font_sans_16, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    present_now();
}

/* ── Okno SD KARTA (s_view=37) ───────────────────────────────────────────────
 * Vstup: dlazdice „SD KARTA >" v Nastaveni.
 * ⚠️ VSECHNY akce jsou jen POZADAVKY (`g_sd_req`) — skutecnou praci dela
 * UartTask v `sd_export_service()`. Mount trva stovky ms, test a export
 * sekundy; kdyby to bezelo tady, UiTask by prestal krmit watchdog a IWDG by
 * desku shodil. Stejny vzor jako `g_screen_req` pro kresleni.
 * Kapacitu/volne misto taky pocita UartTask (`f_getfree` umi u FAT16 projit
 * celou FAT) — UI cte hotovy snapshot `sd_export_ui_info()`. */
static const prim_rect_t SD_MOUNT_RECT  = { 18, 417, 148, 61};
static const prim_rect_t SD_TEST_RECT   = {174, 417, 118, 61};
static const prim_rect_t SD_EXPORT_RECT = {300, 417, 158, 61};
static const prim_rect_t SD_FORMAT_RECT = {466, 417, 172, 61};
/* Dvoji potvrzeni FORMATU (destruktivni). 0=idle, 1=1. potvrzeni, 2=2. potvrzeni
 * -> az dalsi stisk skutecne formatuje. Auto-zrus po SD_FMT_TIMEOUT_S bez stisku
 * nebo pri stisku jineho tlacitka. */
#define SD_FMT_TIMEOUT_S 6u
static uint8_t  s_sd_fmt_stage = 0;
static uint32_t s_sd_fmt_arm_s = 0;

static void app_gpsdo_render_sd(void)
{
    int first = window_first(37);
    static char c_karta[24], c_stav[36], c_kap[40], c_fs[16], c_msg[40], c_spd[40];   /* c_stav: "exportuji 696960 / 696960" = 25 zn. */
    static uint8_t c_mount_lbl = 0xFF;   /* 0 = "PRIPOJIT", 1 = "ODPOJIT" */
    static uint8_t c_fmt = 0xFF;         /* posledni vykresleny stupen potvrzeni formatu */
    if (first) {
        view_set(37);
        window_chrome("SD KARTA", WIN_TITLE_Y);
        ui_card_t c = {.rect = DG_CARD_FULL_B,
                       .header_label = "Exportní medium (autoritativní log zůstává ve W25Q)"};
        ui_card_render_chrome(&c);
        c_karta[0] = c_stav[0] = c_kap[0] = c_fs[0] = c_msg[0] = c_spd[0] = '\0';
        c_mount_lbl = 0xFF;
        c_fmt = 0xFF;
        s_sd_fmt_stage = 0;              /* pri vstupu do okna format vzdy neaktivni */
    }

    const sd_ui_info_t *si = sd_export_ui_info();
    char b[44];   /* radek "Rychlost:" muze byt az ~41 B */

    /* Auto-zrus armovani formatu po timeoutu (bezpecnost — nenech desku "napulceste"). */
    if (s_sd_fmt_stage && (g_uptime_s - s_sd_fmt_arm_s) >= SD_FMT_TIMEOUT_S) s_sd_fmt_stage = 0;

    /* Tlacitko nabizi AKCI, ne stav (stejne jako footer RUN/STOP). */
    uint8_t want_unmount = (si->state == SD_EXP_MOUNTED) ? 1u : 0u;
    if (first || want_unmount != c_mount_lbl) {
        c_mount_lbl = want_unmount;
        ui_button_t mb = {.rect = SD_MOUNT_RECT, .variant = UI_BUTTON_NORMAL,
                          .label = want_unmount ? "ODPOJIT" : "PŘIPOJIT"};
        prim_fill_rect(SD_MOUNT_RECT, UI_COLOR_BG_0, PRIM_BLEND_REPLACE);  /* zmena labelu */
        ui_button_render(&mb);
    }
    if (first) {
        ui_button_t tb = {.rect = SD_TEST_RECT,   .variant = UI_BUTTON_NORMAL, .label = "TEST"};
        ui_button_t eb = {.rect = SD_EXPORT_RECT, .variant = UI_BUTTON_NORMAL, .label = "EXPORT CSV"};
        ui_button_render(&tb); ui_button_render(&eb);
    }

    /* Tlacitko FORMAT + dvoji potvrzeni. Prekresli se pri zmene stupne (i timeout). */
    if (first || s_sd_fmt_stage != c_fmt) {
        c_fmt = s_sd_fmt_stage;
        ui_button_t fb = {.rect = SD_FORMAT_RECT,
                          .variant = s_sd_fmt_stage ? UI_BUTTON_STOP : UI_BUTTON_NORMAL,
                          .label = (s_sd_fmt_stage == 2) ? "SMAZAT! 2/2"
                                 : (s_sd_fmt_stage == 1) ? "POTVRDIT 1/2" : "FORMAT"};
        prim_fill_rect(SD_FORMAT_RECT, UI_COLOR_BG_0, PRIM_BLEND_REPLACE);   /* zmena labelu/barvy */
        ui_button_render(&fb);
        /* Varovny radek nad tlacitky — jen kdyz je format armovany.
         * ⚠️ Clear box MUSI lezet NAD baseline: `prim_draw_text` kresli od
         * baseline NAHORU o `ascent` (sans_18: 18 nahoru, 5 dolu), takze text
         * na baseline 386 zabira 368..391. Puvodni box {386, v:24} = 386..410
         * cistil POD textem a stary napis zustaval -> pri prepnuti stupne se
         * varovani prekreslovalo pres sebe (HW pruchod 2026-08-15). */
        bg_restore((prim_rect_t){DG_LLBL, 366, 620, 28});   /* U12 */
        if (s_sd_fmt_stage)
            prim_draw_text((prim_point_t){DG_LLBL, 386},
                           (s_sd_fmt_stage == 2)
                               ? "!!! DALŠÍ STISK SMAŽE VŠECHNA DATA NA KARTĚ !!!"
                               : "FORMAT smaže VŠE na kartě. Potvrd 2x (jinak se po 6 s zruší).",
                           &ui_font_sans_18, UI_COLOR_BAD, PRIM_ALIGN_LEFT);
    }

    snprintf(b, sizeof b, "%s", si->present ? "VLOŽENÁ" : "chybí ve slotu");
    if (first || dchg(c_karta, sizeof c_karta, b))
        kv_row_live(116, "Karta:", b, si->present ? UI_COLOR_OK : UI_COLOR_INK_3, first);

    /* Pri exportu ukaz PRUBEH (kolik zaznamu uz je hotovo) — bez toho to pri
     * stovkach tisic zaznamu vypada, ze se pristroj zasekl. UartTask cislo
     * prubezne prepisuje, tenhle tik ho cte 2x/s. */
    if (si->busy && si->prog_total)
        snprintf(b, sizeof b, "exportuji %lu / %lu",
                 (unsigned long)si->prog_done, (unsigned long)si->prog_total);
    else
        snprintf(b, sizeof b, "%s%s", sd_export_state_str(), si->busy ? "  (pracují...)" : "");
    if (first || dchg(c_stav, sizeof c_stav, b))
        kv_row_live(152, "Stav:", b,
                    (si->state == SD_EXP_ERROR)   ? UI_COLOR_BAD :
                    (si->state == SD_EXP_MOUNTED) ? UI_COLOR_OK  : UI_COLOR_INK_2, first);

    snprintf(b, sizeof b, "%s", si->fs[0] ? si->fs : "--");
    if (first || dchg(c_fs, sizeof c_fs, b))
        kv_row_live(188, "Soubor. system:", b, UI_COLOR_INK_2, first);

    if (si->total_mb) snprintf(b, sizeof b, "%lu / %lu MB volno",
                               (unsigned long)si->free_mb, (unsigned long)si->total_mb);
    else              snprintf(b, sizeof b, "--");
    if (first || dchg(c_kap, sizeof c_kap, b))
        kv_row_live(224, "Místo:", b, UI_COLOR_INK_2, first);

    snprintf(b, sizeof b, "%s", si->msg[0] ? si->msg : "--");
    if (first || dchg(c_msg, sizeof c_msg, b))
        kv_row_live(260, "Poslední akce:", b, UI_COLOR_INK_2, first);

    /* Rychlost z posledniho TESTu (KB/s -> MB/s se 2 desetin, bez float). */
    if (si->test_w_kbs) snprintf(b, sizeof b, "zápis %lu.%02lu / čtení %lu.%02lu MB/s",
                                 (unsigned long)(si->test_w_kbs / 1024u),
                                 (unsigned long)((si->test_w_kbs % 1024u) * 100u / 1024u),
                                 (unsigned long)(si->test_r_kbs / 1024u),
                                 (unsigned long)((si->test_r_kbs % 1024u) * 100u / 1024u));
    else                snprintf(b, sizeof b, "-- (spust TEST)");
    if (first || dchg(c_spd, sizeof c_spd, b))
        kv_row_live(296, "Rychlost:", b, UI_COLOR_INK_2, first);

    if (first) {
        /* U21 (revize UI 2026-11-26): sans_16 na 328/350 -- druhy radek sans_18 na 358 lezel na spodnim ramecku karty (362). */
        prim_draw_text((prim_point_t){DG_LLBL, 328},
                       "TEST overi integritu + změří rychlost zápisu/čtení.",
                       &ui_font_sans_16, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){DG_LLBL, 350},
                       "EXPORT zapíše datalog z W25Q do GPSDOnnn.CSV. Před vyjmutím ODPOJIT.",
                       &ui_font_sans_16, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    }
    present_now();
}

/* ── DENIK KALIBRACI (s_view=66, #505): co, kdy a o kolik se zmenilo + zaloha na SD (#506) ───────────────────────────────────
 * Vstup: AUTOKALIBRACE > DENIK. Radky se ctou z W25Q jen pri zmene (novy zaznam, stranka), ne periodicky. ZALOHA a OBNOVA jsou
 * jen pozadavky pro UartTask (`g_sd_req`); OBNOVA prepise nastaveni a restartuje, proto dvoji potvrzeni jako FORMAT karty. */
static const prim_rect_t DK_SAVE_RECT = {  18, 417, 140, 61 };
static const prim_rect_t DK_REST_RECT = { 166, 417, 190, 61 };
static const prim_rect_t DK_OLD_RECT  = { 364, 417, 150, 61 };
#define DK_ROWS 8u
static uint32_t s_dk_page;
static uint8_t  s_dk_stage;
static uint32_t s_dk_arm_s;

static void app_gpsdo_render_denik(void)
{
    static uint32_t c_ver, c_page; static uint8_t c_stage; static char c_stat[96];
    const int first = window_first(66);
    if (first) {
        view_set(66);
        window_chrome("DENÍK KALIBRACÍ", WIN_TITLE_Y);
        s_dk_page = 0u; s_dk_stage = 0u;
        ui_button_t b1 = {.rect = DK_SAVE_RECT, .variant = UI_BUTTON_NORMAL, .label = "ZÁLOHA"};
        ui_button_t b2 = {.rect = DK_OLD_RECT,  .variant = UI_BUTTON_NORMAL, .label = "STARŠÍ >"};
        ui_button_render(&b1); ui_button_render(&b2);
    }
    if (s_dk_stage && g_uptime_s - s_dk_arm_s >= SD_FMT_TIMEOUT_S) s_dk_stage = 0u;
    int drew = first;
    if (first || c_stage != s_dk_stage) {
        c_stage = s_dk_stage; c_stat[0] = '\0'; drew = 1;
        ui_button_t b = {.rect = DK_REST_RECT, .variant = s_dk_stage ? UI_BUTTON_STOP : UI_BUTTON_NORMAL,
                         .label = (s_dk_stage == 2u) ? "OBNOVIT! 2/2" : (s_dk_stage == 1u) ? "POTVRDIT 1/2" : "OBNOVA"};
        prim_fill_rect(DK_REST_RECT, UI_COLOR_BG_0, PRIM_BLEND_REPLACE);
        ui_button_render(&b);
    }
    const uint32_t ver = denik_version(), cnt = denik_count();
    if (s_dk_page * DK_ROWS >= cnt) s_dk_page = 0u;                       /* za nejstarsim zpet na nejnovejsi */
    if (first || ver != c_ver || s_dk_page != c_page) {
        c_ver = ver; c_page = s_dk_page; drew = 1;
        char h[64];
        snprintf(h, sizeof h, "Změny kalibrace: %lu záznamů, čas UTC", (unsigned long)cnt);
        prim_fill_rect(DG_CARD_FULL_B, UI_COLOR_BG_0, PRIM_BLEND_REPLACE);
        ui_card_t cd = {.rect = DG_CARD_FULL_B, .header_label = h};
        ui_card_render_chrome(&cd);
        if (cnt == 0u)
            prim_draw_text((prim_point_t){DG_LLBL, EL_ROW0 + 40}, denik_ready() ? "Zatím žádný záznam." : "Úložiště deníku není připravené.",
                           &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        for (uint32_t i = 0; i < DK_ROWS; i++) {
            denik_rec_t r;
            if (!denik_get(s_dk_page * DK_ROWS + i, &r)) continue;
            const int16_t y = (int16_t)(118 + 31 * (int)i);
            char t[20], x[72];
            denik_time(r.t_unix, t, sizeof t); denik_text(&r, x, sizeof x);
            prim_draw_text((prim_point_t){DG_LLBL, y}, t, &ui_font_mono_16, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
            prim_draw_text((prim_point_t){DG_LLBL + 158, y}, denik_item(r.kind)->name, &ui_font_sans_16, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
            prim_draw_text((prim_point_t){DG_LLBL + 372, y}, x, &ui_font_mono_16,
                           (r.flags & DN_F_START) ? UI_COLOR_WARN : (r.flags & DN_F_INIT) ? UI_COLOR_INK_3 : UI_COLOR_INK, PRIM_ALIGN_LEFT);
        }
    }
    char st[96];
    if (s_dk_stage) snprintf(st, sizeof st, "OBNOVA přepíše kalibraci a nastavení ze zálohy a přístroj restartuje.");
    else {
        const zal_info_t *z = zal_info();
        char t[20];
        denik_time(z->t_unix, t, sizeof t);
        if (z->known && z->foreign) snprintf(st, sizeof st, "Na SD je záloha z jiné desky (%s): OBNOVA, nebo ZÁLOHA ji nahradí", t);
        else if (z->known) snprintf(st, sizeof st, "Záloha na SD: %s, %lu kB%s", t, (unsigned long)((z->bytes + 512u) / 1024u), z->pending ? ", čeká nová" : "");
        else if (!z->looked) snprintf(st, sizeof st, "Záloha na SD: karta se ještě nečetla");
        else          snprintf(st, sizeof st, "Záloha na SD: žádná%s%.40s", z->msg[0] ? ", " : z->pending ? " (čeká na kartu)" : "", z->msg);
    }
    if (dchg(c_stat, sizeof c_stat, st)) {
        bg_restore((prim_rect_t){DG_LLBL, 366, 740, 28});
        prim_draw_text((prim_point_t){DG_LLBL, 386}, st, &ui_font_sans_18, s_dk_stage ? UI_COLOR_BAD : UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
        drew = 1;
    }
    if (drew) present_now();
}

static bool denik_touch(int16_t x, int16_t y)
{
    if (in_rect(x, y, DK_REST_RECT)) {
        if (s_dk_stage < 2u) { s_dk_stage++; s_dk_arm_s = g_uptime_s; }
        else { if (g_sd_req == SD_REQ_NONE) g_sd_req = SD_REQ_RESTORE; s_dk_stage = 0u; }
    }
    else if (in_rect(x, y, DK_SAVE_RECT)) { s_dk_stage = 0u; if (g_sd_req == SD_REQ_NONE) g_sd_req = SD_REQ_BACKUP; }
    else if (in_rect(x, y, DK_OLD_RECT))  { s_dk_stage = 0u; s_dk_page++; }
    else return false;
    app_gpsdo_render_denik();
    return true;
}

/* ── Okno PAMETI (s_view=43) — benchmark RAM/FLASH ───────────────────────────
 * Tabulka jeden radek = jedna pamet: nazev | velikost | zapis | cteni | vysledek.
 * ⚠️ Tlacitko BENCHMARK jen NASTAVI `g_membench_req`; samotny beh (jednotky
 * sekund) dela UartTask — v UiTasku by to shodilo watchdog (viz membench.h,
 * stejny vzor jako SD TEST/EXPORT). Behem behu se okno prekresluje z ticku,
 * takze je videt, na kterem cili to prave je. */
static const prim_rect_t MEMB_RUN_RECT = {18, 417, 220, 61};

/* ⚠️ SVISLA OSA — pozor na VLASTNI hlavicku karty. `ui_card_render_chrome` kresli
 * `header_label` na baseline `rect.y + UI_DIM_CARD_PAD_Y + 16` = **rect.y + 25**,
 * a to pres celou sirku karty. Prvni verze mela zahlavi sloupcu na baseline 86
 * pri karte od y=62 (hlavicka tedy na 87) -> popisek karty lezel PRESNE pres
 * "pamet / velikost / zapis" a text se prepisoval (nahlaseno pri HW testu
 * 2026-08-23). Vsechno se proto posunulo dolu a karta je vyssi (FULL_A).
 * Rozpocet: karta 58..404 | hlavicka karty 83 | zahlavi sloupcu 116 |
 * 7 radku 146..326 | stavovy radek 356 | poznamka 384 (jeste uvnitr karty). */
#define MEMB_ROW0    146       /* baseline prvniho radku tabulky */
#define MEMB_ROWH     30
#define MEMB_HDR_Y   116       /* baseline zahlavi sloupcu (pod hlavickou karty) */
#define MEMB_STAT_Y  356       /* baseline stavoveho radku */
/* Vodorovny rozpocet (karta uvnitr 24..776). Sloupec „testovano" je siroky kvuli
 * tvaru „32 kB/64 MB" (max 11 znaku @ mono_16 = 110 px). */
#define MEMB_X_NAME  (DG_LLBL)          /* w 128 -> 30..158  */
#define MEMB_X_SIZE  (DG_LLBL + 132)    /* w 134 -> 162..296 */
#define MEMB_X_WR    (DG_LLBL + 272)    /* w 110 -> 302..412 */
#define MEMB_X_RD    (DG_LLBL + 388)    /* w 110 -> 418..528 */
#define MEMB_X_RES   (DG_LLBL + 504)    /* w 226 -> 534..760 */

/* Velikost v bajtech -> "4 MB" / "256 kB" (MB jen kdyz to vyjde bez zbytku). */
static void memb_fmt_one(char *out, size_t n, uint32_t b, int with_unit)
{
    const uint32_t MB = 1024u * 1024u;
    if (b >= MB && (b % MB) == 0u)
        snprintf(out, n, "%lu%s", (unsigned long)(b / MB), with_unit ? " MB" : "");
    else
        snprintf(out, n, "%lu%s", (unsigned long)(b / 1024u), with_unit ? " kB" : "");
}

/* „testovano/celkem". Jednotka se u prvniho cisla vynecha, jen kdyz je stejna
 * jako u druheho ("64/128 kB"); jinak ji nese kazde zvlast ("32 kB/64 MB") —
 * jinak by 64 MB muselo vyjit jako "65536 kB". */
static void memb_fmt_size(char *out, size_t n, uint32_t tested, uint32_t total)
{
    const uint32_t MB = 1024u * 1024u;
    int t_mb = (tested >= MB && (tested % MB) == 0u);
    int c_mb = (total  >= MB && (total  % MB) == 0u);
    char a[16], b[16];
    memb_fmt_one(a, sizeof a, tested, t_mb != c_mb);
    memb_fmt_one(b, sizeof b, total, 1);
    snprintf(out, n, "%s/%s", a, b);
}

/* kB/s -> "12,3 MB/s" (bez %f — nano.specs). Pod 1 MB/s zustava kB/s, jinak by
 * QSPI (~1500 kB/s) vyslo jako "1,4" a rozdil mezi behy by zmizel. */
static void memb_fmt_speed(char *out, size_t n, uint32_t kbs)
{
    if (kbs == 0u)          snprintf(out, n, "-");
    else if (kbs < 1024u)   snprintf(out, n, "%lu kB/s", (unsigned long)kbs);
    else                    snprintf(out, n, "%lu,%lu MB/s", (unsigned long)(kbs / 1024u),
                                     (unsigned long)((kbs % 1024u) * 10u / 1024u));
}

static void memb_upd_values(int first)
{
    const membench_state_t *m = membench_state();
    /* Klic musi pojmout nazev(14) + velikost(10) + dve rychlosti(2x16) + msg(26)
     * + oddelovace => 96 B s rezervou (pri 64 B hlasil GCC -Wformat-truncation). */
    static char c_row[MEMBENCH_TARGETS][96];
    static char c_stat[48];
    char b[96], sp1[16], sp2[16];

    for (unsigned i = 0; i < m->n; i++) {
        const membench_result_t *r = &m->r[i];
        memb_fmt_speed(sp1, sizeof sp1, r->writable ? r->write_kbs : 0u);
        memb_fmt_speed(sp2, sizeof sp2, r->read_kbs);
        /* Zmenovy klic = cely obsah radku; bez nej by se 2x/s prekresloval
         * celou tabulku i kdyz se nic nedeje (blikani + zbytecne CPU). */
        /* Precizni delky ze stejneho duvodu jako u `phase` nize — `name`/`msg` plni
         * UartTask soubezne s ctenim z UiTasku. */
        snprintf(b, sizeof b, "%.13s|%lu/%lu|%s|%s|%.25s", r->name,
                 (unsigned long)r->size_b, (unsigned long)r->total_b,
                 sp1, sp2, r->tested || r->skipped ? r->msg : "");
        if (!first && !dchg(c_row[i], sizeof c_row[i], b)) continue;
        if (first) dchg(c_row[i], sizeof c_row[i], b);

        /* Ohranicene kopie (viz duvod u zmenoveho klice vyse) — kreslici funkce
         * jinak ctou az k terminatoru, ktery muze byt v tu chvili prepsany. */
        char nm[MEMBENCH_NAME_N], ms[MEMBENCH_MSG_N];
        snprintf(nm, sizeof nm, "%.13s", r->name);
        snprintf(ms, sizeof ms, "%.25s", r->msg);

        int16_t y = (int16_t)(MEMB_ROW0 + i * MEMB_ROWH);
        dtext(MEMB_X_NAME, y, 128, nm, UI_COLOR_INK, &ui_font_mono_16);
        memb_fmt_size(b, sizeof b, r->size_b, r->total_b);
        dtext(MEMB_X_SIZE, y, 134, b, UI_COLOR_INK_3, &ui_font_mono_16);
        dtext(MEMB_X_WR, y, 110, sp1, UI_COLOR_INK_2, &ui_font_mono_16);
        dtext(MEMB_X_RD, y, 110, sp2, UI_COLOR_INK_2, &ui_font_mono_16);

        /* Barva verdiktu: chyba = cervena, preskoceno = amber, jinak zelena. */
        prim_color_t col = UI_COLOR_INK_3;
        const char *res = "čekám";
        if (r->skipped)          { col = UI_COLOR_WARN; res = ms; }
        /* `unstable` (jen interni FLASH) je taky vada, jen se nemeri v bitech —
         * driv ji nesl sentinel `bit_errors = 1` (audit F-0120). Bez teto vetve by
         * po jeho zruseni zustal radek ZELENY s hlaskou „CTENI NESTABILNI!". */
        else if (r->bit_errors || r->unstable) { col = UI_COLOR_BAD;  res = ms; }
        else if (r->tested)      { col = UI_COLOR_OK;   res = ms; }
        dtext(MEMB_X_RES, y, 226, res, col, &ui_font_mono_16);
    }

    /* Stavovy radek: prubeh nebo souhrn. */
    /* ⚠️ `%.27s` (= sizeof phase - 1), ne holé `%s`: `phase` prepisuje UartTask,
     * zatimco ho UiTask cte. Kdyby cteni trefilo okamzik, kdy je stary terminator
     * uz prepsany a novy jeste nezapsany, holé `%s` by cetlo za konec pole do
     * `r[]`. Precizni delka to ohranici — stejny duvod jako strncpy u g_rtc_text. */
    if (m->running)        snprintf(b, sizeof b, "%.27s  (%lu %%)", m->phase, (unsigned long)m->prog_pct);
    else if (m->done_once) snprintf(b, sizeof b, "%.27s", m->phase);
    else                   snprintf(b, sizeof b, "Stiskni BENCHMARK (běží ~5 s).");
    if (first || dchg(c_stat, sizeof c_stat, b))
        /* dtext_tall, ne dtext: mono_18 ma ascent 18, ale `dtext_a` cisti/orezava
         * jen od baseline-16 -> horni 2 px glyfu by se orizly (viz dtext_tall). */
        dtext_tall(DG_LLBL, MEMB_STAT_Y, 600, b,
                   (!m->running && m->total_bit_errors) ? UI_COLOR_BAD : UI_COLOR_INK_2,
                   &ui_font_mono_18);
}

static void app_gpsdo_render_membench(void)
{
    int first = window_first(43);
    if (first) {
        view_set(43);
        window_chrome("BENCHMARK PAMĚTI", WIN_TITLE_Y);
        /* FULL_A (58..404), ne FULL_B — tabulka 7 radku + zahlavi + stavovy radek
         * se do 300 px vysky nevejde, viz rozpocet u MEMB_ROW0. */
        ui_card_t c = {.rect = DG_CARD_FULL_A,
                       .header_label = "Rychlost zápisu/čtení + hledání chybných bitů"};
        ui_card_render_chrome(&c);
        /* Zahlavi sloupcu — MUSI byt pod hlavickou karty (baseline 83), jinak se
         * prekryji (viz komentar u MEMB_ROW0). */
        dlabel(MEMB_X_NAME, MEMB_HDR_Y, "paměť");
        /* „testovano", ne „velikost" — hodnota je testovany blok / kapacita cipu;
         * jako „velikost" to cetl uzivatel jako kapacitu (SDRAM 512 kB misto 32 MB). */
        dlabel(MEMB_X_SIZE, MEMB_HDR_Y, "testováno");
        dlabel(MEMB_X_WR,   MEMB_HDR_Y, "zápis");
        dlabel(MEMB_X_RD,   MEMB_HDR_Y, "čtení");
        dlabel(MEMB_X_RES,  MEMB_HDR_Y, "výsledek");
        ui_button_t rb = {.rect = MEMB_RUN_RECT, .variant = UI_BUTTON_RUN, .label = "SPUSTIT"};
        ui_button_render(&rb);
        prim_draw_text((prim_point_t){DG_LLBL, 384},
                       "Testuje jen VYHRAZENÉ oblasti; data přístroje se nemění. Interní FLASH se jen čte.",
                       &ui_font_sans_16, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    }
    memb_upd_values(first);
    present_now();
}

/* Prekresli menici se hodnoty okna PRISTUP (prepinac + jmeno + heslo). */
static void acc_upd_values(void)
{
    ui_button_t tb = {.rect = ACC_TOGGLE_RECT,
                      .variant = g_web_ctrl_en ? UI_BUTTON_STOP : UI_BUTTON_RUN,   /* barva=AKCE, viz RUN/STOP */
                      .label = g_web_ctrl_en ? "ZAKÁZAT" : "POVOLIT"};   /* label=AKCE (F-0141) */
    /* Varianta se meni -> vycisti podklad, jinak by v rozich zustali "duchove"
     * (viz CLAUDE.md, past u cas_upd_mode). */
    prim_fill_rect(ACC_TOGGLE_RECT, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    ui_button_render(&tb);
    /* U22 (revize UI 2026-11-26): STAV ovladani jako text u popisku "Ovladani" -- tlacitko nese AKCI (F-0141),
     * takze bez tohoto radku nebylo poznat, jestli je zapis povolen. Box 196 px (do x 426), tlacitka od x 430. */
    dtext_tall(230, 120, 196, (g_web_ctrl_en == 2u) ? "bez hesla" : g_web_ctrl_en ? "s heslem" : "zakázáno",
               (g_web_ctrl_en == 2u) ? UI_COLOR_WARN : g_web_ctrl_en ? UI_COLOR_OK : UI_COLOR_INK_3, &ui_font_mono_22);
    /* dtext_tall (ne dtext) -> mono_20/25 maji ascent > 16, napevny box v dtext_a
     * by orizl horni cast pismen (viz komentar u dtext_tall). Baseline uzivatele
     * je 204, ne 200: box mono_20 sahá 20 px nad baseline, pri 200 by zasahoval
     * 4 px do ACC_TOGGLE_RECT nad nim (bottom=184).
     * v0.45.31 (vedle F-0334): font je od 2026-08-29 mono_22 s vyssim ascentem, box 380 px (do x 610) proto mazal spodni
     * okraj tlacitka POVOLIT v x 430-610 (snimek pres UART). Box 196 px (do x 426) = jako heslo (F-0331): jmeno ma nejvys
     * 15 znaku (g_web_user[16]) x ~13 px = 195 px, a tlacitka zacinaji na x 430. */
    dtext_tall(230, 204, 196, (const char *)g_web_user, UI_COLOR_INK, &ui_font_mono_22);
    /* g_web_ctrl_en == 2: zapis povolen BEZ hesla (volba uzivatele, viz F-0315). */
    const char *pw = (g_web_ctrl_en == 2u) ? "BEZ HESLA"
                   : (g_web_pass[0] ? (const char *)g_web_pass : "(zatím žádné)");
    /* F-0331: box 196 px (do x=426, tlacitko zacina na 430) -- "(zatim zadne)" = 13 znaku x 15 px; pri 190 orizl ')' */
    dtext_tall(230, 250, 196, pw,
              (g_web_ctrl_en == 2u || !g_web_pass[0]) ? UI_COLOR_WARN : UI_COLOR_ACC, &ui_font_mono_25);
    /* F-0330: pri zakazanem ovladani tlacitko nic nedela (heslo se prepina jen spolu s povolenim, web_ctrl_en 1 <-> 2),
     * proto neutralni barva misto cervene "destruktivni" akce. */
    ui_button_t pb = {.rect = ACC_NOPASS_RECT,
                      .variant = !g_web_ctrl_en ? UI_BUTTON_NORMAL : (g_web_ctrl_en == 2u) ? UI_BUTTON_RUN : UI_BUTTON_STOP,
                      .label = (g_web_ctrl_en == 2u) ? "POŽADOVAT HESLO" : "BEZ HESLA"};   /* label=AKCE */
    prim_fill_rect(ACC_NOPASS_RECT, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    ui_button_render(&pb);
}

/* ── Generator hesla (W0) ────────────────────────────────────────────────────
 * Pristroj nema klavesnici, takze heslo se NEZADAVA — vygeneruje se a jen ZOBRAZI
 * (uzivatel ho opise do prohlizece). Je to i bezpecnejsi vychozi stav nez nejake
 * "admin/admin".
 * Zdroj nahody (od F-0309, 2026-11-21): HW RNG pres `sys_rng_u32` (freertos.c, primo
 * registry, HAL RNG neni zapnuty) -> 10 znaku z 32 = 50 bitu. Zalozni xorshift32
 * (uptime, sum senzoru, predchozi heslo) jen kdyz RNG neodpovi; je slabsi a zatim
 * se nijak nehlasi (F-0332). Do F-0309 byl xorshift jedinym zdrojem a heslo melo 8 znaku.
 * ⚠️ Audit 2026-08-23: delka VZDY byla pevna — co vypadalo jako "ruzne dlouhe heslo"
 * byl ve skutecnosti bug ve vykreslovani (dtext_a orizl horni cast vysokych fontu,
 * viz dtext_tall vyse). Jen cislice/VELKA pismena (na uzivatelovo prani, at se to snaz
 * opisuje) — abeceda bez 0/O/1/I, at se opsane heslo neplete se zamenitelnymi znaky;
 * ma presne 32 znaku, takze `w & 31` je bez zkresleni. */
static void web_gen_password(void)
{
    static const char AB[] = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";
    /* Stav zalozniho generatoru: app vrstva nesaha na HAL/CMSIS (zadny DWT), takze se
     * micha to, co je po ruce: uptime v okamziku STISKU, sum poslednich bitu analogovych
     * senzoru a predchozi heslo. HW RNG je za funkci v Core (`sys_rng_u32`). */
    static uint32_t st = 0x12345678u;
    st ^= (uint32_t)g_uptime_s * 2654435761u;
    for (unsigned i = 0; i < SENS_COUNT; i++)
        st ^= ((uint32_t)g_sensors[i].last) << (i * 3u + 1u);
    for (unsigned i = 0; g_web_pass[i] && i < 8u; i++)
        st = st * 31u + (uint8_t)g_web_pass[i];
    /* F-0309: 10 znaku z 32 = 50 bitu; kazdy znak z HW RNG (32 | 2^32, bez zkresleni).
     * Zalozni xorshift32 jen kdyz RNG neodpovi (pak slabsi, ale heslo vzniknout musi). */
    for (int i = 0; i < 10; i++) {
        uint32_t w;
        if (sys_rng_u32(&w)) {
            g_web_pass[i] = AB[w & 31u];
        } else {
            st ^= st << 13; st ^= st >> 17; st ^= st << 5;      /* xorshift32 */
            g_web_pass[i] = AB[st % (sizeof AB - 1)];
        }
    }
    g_web_pass[10] = '\0';
    g_sys_cfg_dirty = 1;                                    /* debounced zapis do W25Q */
}

static void app_gpsdo_render_access(void)
{
    int first = window_first(42);
    if (first) {
        view_set(42);
        window_chrome("PŘÍSTUP  vzdálené ovládání", WIN_TITLE_Y);
        ui_card_t c = {.rect = {18, 58, 764, 330},
                       .header_label = "Přihlášení pro SCPI/TCP a web"};
        ui_card_render_chrome(&c);
        dlabel(40, 120, "Ovládání");
        dlabel(40, 204, "Uživatel");   /* baseline 204, ne 200 -> viz dtext_tall vyse */
        dlabel(40, 250, "Heslo");
        /* F-0334 (v0.45.31): napoveda jen VLEVO od tlacitek (x < 430, ACC_NEWPASS_RECT y 300-364). Driv 3 radky po 50-56
         * znacich sahaly za x 430 a tlacitko NOVE HESLO prekryvalo 2. a 3. radek (od c802108). 4 radky po <= 36 znacich
         * (sans_16 ~9 px/znak -> do x ~370), rozestup 22 px, posledni baseline 366 < spodek karty 388. */
        static const char *const ACC_HINT[4] = {
            "Heslo generuje přístroj - opis ho do",
            "prohlížeče. Čtení je vždy povolené;",
            "přepínač řídí jen ZÁPIS (RUN/STOP,",
            "brána, kanál) - může zkazit měření.",
        };
        for (int i = 0; i < 4; i++)
            prim_draw_text((prim_point_t){40, (int16_t)(300 + 22 * i)}, ACC_HINT[i],
                           &ui_font_sans_16, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        ui_button_t nb = {.rect = ACC_NEWPASS_RECT, .variant = UI_BUTTON_NORMAL, .label = "NOVÉ HESLO"};
        ui_button_render(&nb);
        acc_upd_values();
    }
    present_now();
}


/* ── Okno SITOVE SLUZBY (s_view=59, v0.45.56) ─────────────────────────────────
 * Nastaveni sluzeb CM4 (telnet, NTP, InfluxDB, syslog, MQTT/Home Assistant). Hodnoty zije `g_netsvc` (netsvc.h), persist syscfg
 * (debounced diff), CM4 je dostane pres IPC (`netcfg`, 2 Hz). */
enum { NS_TELNET, NS_NTP, NS_INFLUX, NS_SYSLOG, NS_MQTT, NS_N };
enum { NF_IP, NF_PORT, NF_PERIOD, NF_OFFSET };
static const char *const NS_NAME[NS_N] = { "TELNET", "NTP", "INFLUXDB", "SYSLOG", "MQTT" };
static const uint8_t NS_FLAG[NS_N] = { IPC_NET_FL_TELNET, IPC_NET_FL_NTP, IPC_NET_FL_INFLUX, IPC_NET_FL_SYSLOG, IPC_NET_FL_MQTT };
static const uint8_t NS_NFLD[NS_N] = { 0u, 1u, 3u, 2u, 3u };
static const uint8_t NS_FLDS[NS_N][3] = { {0,0,0}, {NF_OFFSET,0,0}, {NF_IP,NF_PORT,NF_PERIOD}, {NF_IP,NF_PORT,0}, {NF_IP,NF_PORT,NF_PERIOD} };
#define NS_NONE 0xFFu                   /* zadna sluzba neni rozbalena */
static uint8_t s_ns_sel = NS_NTP, s_ns_fld = 0, s_ns_step = 0;
static char c_ns_row[NS_N][40];         /* posledni vykreslený stav kazdeho radku (zmenovy klic) */

static ipc_target_t *ns_target(void)
{
    return (s_ns_sel == NS_INFLUX) ? &g_netsvc.influx : (s_ns_sel == NS_SYSLOG) ? &g_netsvc.syslog
         : (s_ns_sel == NS_MQTT)   ? &g_netsvc.mqtt   : NULL;
}
static uint8_t ns_kind(void)
{
    if (s_ns_sel >= NS_N) return 0xFFu;      /* nic rozbaleneho */
    return (s_ns_fld < NS_NFLD[s_ns_sel]) ? NS_FLDS[s_ns_sel][s_ns_fld] : 0xFFu;
}
static unsigned ns_nsteps(void) { const uint8_t k = ns_kind(); return (k == NF_IP) ? 4u : (k == NF_PORT) ? 4u : (k == NF_OFFSET) ? 3u : (k == NF_PERIOD) ? 2u : 1u; }
static unsigned ns_stepval(void) { static const unsigned P[4] = { 1u, 10u, 100u, 1000u }; return P[s_ns_step & 3u]; }

/* ── Rozlozeni (v1.5.7): 5 radku [NAZEV][ZAPNOUT/VYPNOUT][zivy stav]; pod rozbalenym radkem jeho menu (pole, krok, -/+, hodnota).
 * Radky pod rozbalenym se posunou o NS_CTL_H + 4. Vse se pocita z `s_ns_sel`, takze kresleni a dotyk sdili tytez funkce. */
#define NS_Y0     62
#define NS_ROW_H  52
#define NS_PITCH  56
#define NS_CTL_H  56
static int16_t ns_row_y(unsigned i)
{
    return (int16_t)(NS_Y0 + (int)i * NS_PITCH + ((s_ns_sel != NS_NONE && i > s_ns_sel) ? (NS_CTL_H + 4) : 0));
}
static int16_t ns_ctl_y(void) { return (int16_t)(ns_row_y(s_ns_sel) + NS_PITCH); }
static prim_rect_t ns_name_rect(unsigned i) { return (prim_rect_t){ 32, ns_row_y(i), 170, NS_ROW_H}; }
static prim_rect_t ns_tog_rect(unsigned i)  { return (prim_rect_t){210, ns_row_y(i), 130, NS_ROW_H}; }
static prim_rect_t ns_fld_rect(void)        { return (prim_rect_t){ 48, ns_ctl_y(), 150, NS_ROW_H}; }
static prim_rect_t ns_step_rect(void)       { return (prim_rect_t){206, ns_ctl_y(), 140, NS_ROW_H}; }
static prim_rect_t ns_minus_rect(void)      { return (prim_rect_t){354, ns_ctl_y(),  76, NS_ROW_H}; }
static prim_rect_t ns_plus_rect(void)       { return (prim_rect_t){438, ns_ctl_y(),  76, NS_ROW_H}; }

/* Zivy stav sluzby i (z `g_ipc.netst`) jako text + barva. */
static void ns_state_str(unsigned i, char *b, size_t n, prim_color_t *col)
{
    const volatile ipc_netst_t *nn = &g_ipc.netst;
    const int on = (g_netsvc.flags & NS_FLAG[i]) != 0u;
    *col = UI_COLOR_INK_2;
    switch (i) {
    case NS_TELNET:
        snprintf(b, n, "%s", on ? (nn->telnet_on ? "relace přihlášena" : "čeká na klienta") : "vypnuto");
        if (on && nn->telnet_on) *col = UI_COLOR_OK;
        break;
    case NS_NTP:
        if (on) snprintf(b, n, "odpovědí %lu", (unsigned long)nn->ntp_ok); else snprintf(b, n, "vypnuto");
        break;
    case NS_INFLUX:
        if (on) snprintf(b, n, "odesláno %lu, chyb %lu", (unsigned long)nn->influx_ok, (unsigned long)nn->influx_err);
        else snprintf(b, n, "vypnuto");
        break;
    case NS_SYSLOG:
        if (on) snprintf(b, n, "odesláno %lu", (unsigned long)nn->syslog_ok); else snprintf(b, n, "vypnuto");
        break;
    default: {
        static const char *const MS[4] = { "vypnuto", "připojuje...", "PŘIPOJENO", "chyba spojení" };
        snprintf(b, n, "%s", MS[nn->mqtt_state & 3u]);
        *col = (nn->mqtt_state == 2u) ? UI_COLOR_OK : (nn->mqtt_state == 3u) ? UI_COLOR_BAD : UI_COLOR_INK_2;
        break; }
    }
}

/* Prekresli stav radku i; vraci 1, kdyz se zmenil (nebo force). */
static int ns_row_state(unsigned i, int force)
{
    char b[40]; prim_color_t col;
    ns_state_str(i, b, sizeof b, &col);
    if (force || dchg(c_ns_row[i], sizeof c_ns_row[i], b)) {
        dtext(356, (int16_t)(ns_row_y(i) + 33), 410, b, col, &ui_font_mono_18);
        return 1;
    }
    return 0;
}

/* Cely radek sluzby: tlacitko (rozbalit/sbalit), ZAPNOUT/VYPNOUT (label = AKCE) a stav. */
static void ns_row_draw(unsigned i)
{
    const int on = (g_netsvc.flags & NS_FLAG[i]) != 0u;
    prim_fill_rect((prim_rect_t){22, (int16_t)(ns_row_y(i) - 2), 756, NS_ROW_H + 4}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    ui_button_t nb = {.rect = ns_name_rect(i), .variant = (i == s_ns_sel) ? UI_BUTTON_ACTIVE : UI_BUTTON_NORMAL, .label = NS_NAME[i]};
    ui_button_render(&nb);
    ui_button_t tb = {.rect = ns_tog_rect(i), .variant = on ? UI_BUTTON_STOP : UI_BUTTON_RUN, .label = on ? "VYPNOUT" : "ZAPNOUT"};
    ui_button_render(&tb);
    c_ns_row[i][0] = '\0';
    (void)ns_row_state(i, 1);
}

/* Menu rozbalene sluzby: [POLE][KROK][-][+] + hodnota; telnet nema co nastavovat. */
static void ns_ctl_draw(void)
{
    if (s_ns_sel >= NS_N) return;
    const int16_t y = ns_ctl_y();
    char b[48];
    const int on = (g_netsvc.flags & NS_FLAG[s_ns_sel]) != 0u;
    prim_fill_rect((prim_rect_t){22, (int16_t)(y - 2), 756, NS_CTL_H + 4}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    const uint8_t kind = ns_kind();
    if (kind == 0xFFu) {
        prim_draw_text((prim_point_t){48, (int16_t)(y + 34)}, "TCP port 23, relace bez šifrování", &ui_font_sans_18, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
        return;
    }
    static const char *const KN[4] = { "IP", "PORT", "PERIODA", "KOREKCE" };
    ui_button_t fb = {.rect = ns_fld_rect(), .variant = UI_BUTTON_NORMAL, .label = KN[kind]};
    ui_button_render(&fb);
    if (kind == NF_IP) snprintf(b, sizeof b, "OKTET %u", (unsigned)(s_ns_step + 1u));
    else               snprintf(b, sizeof b, "KROK %u", ns_stepval());
    ui_button_t stb = {.rect = ns_step_rect(), .variant = UI_BUTTON_NORMAL, .label = b};
    ui_button_render(&stb);
    ui_button_t mb = {.rect = ns_minus_rect(), .variant = UI_BUTTON_NORMAL, .label = "-"};
    ui_button_t pb = {.rect = ns_plus_rect(),  .variant = UI_BUTTON_NORMAL, .label = "+"};
    ui_button_render(&mb); ui_button_render(&pb);
    const ipc_target_t *t = ns_target();
    if (t) {
        snprintf(b, sizeof b, "%u.%u.%u.%u:%u", t->ip[0], t->ip[1], t->ip[2], t->ip[3], (unsigned)t->port);
        prim_draw_text((prim_point_t){530, (int16_t)(y + 24)}, b, &ui_font_mono_18, on ? UI_COLOR_ACC : UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        if (s_ns_sel != NS_SYSLOG) {
            snprintf(b, sizeof b, "perioda %u s", (unsigned)t->period_s);
            prim_draw_text((prim_point_t){530, (int16_t)(y + 46)}, b, &ui_font_sans_16, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
        }
    } else {
        snprintf(b, sizeof b, "korekce %d ms", (int)g_netsvc.ntp_offset_ms);
        prim_draw_text((prim_point_t){530, (int16_t)(y + 34)}, b, &ui_font_mono_18, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
    }
}

/* Cely obsah okna (pri vstupu a po rozbaleni/sbaleni; window_chrome vynuluje i registr tlacitek pro encoder). */
static void ns_draw_full(void)
{
    window_chrome("SÍŤOVÉ SLUŽBY", WIN_TITLE_Y);
    ui_card_t c = {.rect = {18, 58, 764, 344}, .header_label = NULL};
    ui_card_render_chrome(&c);
    for (unsigned i = 0; i < NS_N; i++) ns_row_draw(i);
    ns_ctl_draw();
    const char *h1, *h2 = "Změny se ukládají samy a CM4 je přebírá do ~0,5 s. Podrobnosti: UART `net`.";
    if (s_ns_sel == NS_MQTT)        h1 = "MQTT: jméno a heslo zadej přes UART (net mqtt user / net mqtt pass).";
    else if (s_ns_sel == NS_TELNET) h1 = "Telnet je nešifrovaný a vyžaduje povolené ovládání (Síť > PŘÍSTUP).";
    else                            h1 = "Klepnutím na název se rozbalí nastavení, ZAPNOUT / VYPNOUT službu spustí.";
    prim_draw_text((prim_point_t){18, 436}, h1, &ui_font_sans_16, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    prim_draw_text((prim_point_t){18, 458}, h2, &ui_font_sans_16, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
}

static void app_gpsdo_render_netsvc(void)
{
    int first = window_first(59);
    if (first) {
        view_set(59);
        ns_draw_full();
    }
    int drew = first;
    for (unsigned i = 0; i < NS_N; i++)
        if (ns_row_state(i, 0)) drew = 1;
    if (drew) present_now();
}

static char c_net_link[40], c_net_ip[24], c_net_phy[28], c_net_cab[48];

static void app_gpsdo_render_net(void)
{
    int first = window_first(35);
    if (first) {
        view_set(35);
        window_chrome("SÍŤ  Ethernet", WIN_TITLE_Y);

        ui_card_t c1 = {.rect = {18, 58, 764, 182},
                        .header_label = "Stav linky (živý, z lwIP na CM4)"};
        ui_card_render_chrome(&c1);
        dlabel(40, 112, "Link");
        dlabel(40, 148, "IP adresa");
        dlabel(40, 184, "PHY");
        dlabel(40, 220, "Kabel");
        c_net_link[0] = c_net_ip[0] = c_net_phy[0] = c_net_cab[0] = '\0';

        ui_card_t c2 = {.rect = {18, 248, 764, 158},
                        .header_label = "Konfigurace (DHCP nebo statická adresa)"};
        ui_card_render_chrome(&c2);
        ui_button_t mb = {.rect = NET_MINUS_RECT, .variant = UI_BUTTON_NORMAL, .label = "-"};
        ui_button_t pb = {.rect = NET_PLUS_RECT,  .variant = UI_BUTTON_NORMAL, .label = "+"};
        ui_button_render(&mb);
        ui_button_render(&pb);
        net_upd_values();
        ui_button_t ab = {.rect = NET_ACCESS_RECT, .variant = UI_BUTTON_NORMAL,
                          .label = "PŘÍSTUP >"};
        ui_button_render(&ab);
        ui_button_t sbtn = {.rect = NET_SVC_RECT, .variant = UI_BUTTON_NORMAL, .label = "SLUŽBY >"};
        ui_button_render(&sbtn);
        ui_button_t dbtn = {.rect = NET_DIAG_RECT, .variant = UI_BUTTON_NORMAL, .label = "DIAGNOSTIKA >"};
        ui_button_render(&dbtn);
    }

    /* ── Zivy stav z lwIP na CM4 (F5). Publikuje ho `lwip_app_process()` pres IPC,
     * CM7 ho jen cte — na siti sam nedela nic. ⚠️ `net_ip` nese oktety a.b.c.d
     * v poradi bajtu, takze staci rozebrat po bajtech (zadny ntohl). */
    int drew = first;
    char b[40];
    uint8_t sp = 0, dx = 0; uint32_t ip = 0;
    int up = g_cm4_alive ? ipc_cm4_net(&sp, &dx, &ip) : 0;

    if (g_cm4_absent)            snprintf(b, sizeof b, "CM4 nenaběhla");
    else if (!g_cm4_eth_ok)      snprintf(b, sizeof b, "ETH init selhal (REF_CLK?)");
    else if (up)                 snprintf(b, sizeof b, "UP  %u Mbit %s", (unsigned)sp, dx ? "full" : "half");
    else                         snprintf(b, sizeof b, "DOWN  (kabel?)");
    if (first || dchg(c_net_link, sizeof c_net_link, b))
        { dtext(230, 112, 540, b, up ? UI_COLOR_OK : UI_COLOR_WARN, &ui_font_mono_22); drew = 1; }

    /* Bez linky nema smysl ukazovat starou adresu; s linkou a bez IP se jeste ceka na DHCP. */
    if (!up)        snprintf(b, sizeof b, "--");
    else if (!ip)   snprintf(b, sizeof b, "čeká na DHCP...");
    else            snprintf(b, sizeof b, "%u.%u.%u.%u", (unsigned)(ip & 0xFFu),
                             (unsigned)((ip >> 8) & 0xFFu), (unsigned)((ip >> 16) & 0xFFu),
                             (unsigned)((ip >> 24) & 0xFFu));
    if (first || dchg(c_net_ip, sizeof c_net_ip, b))
        { dtext(230, 148, 540, b, (up && ip) ? UI_COLOR_ACC : UI_COLOR_INK_3, &ui_font_mono_22); drew = 1; }

    if (g_cm4_phy_id == 0x0007C131UL) snprintf(b, sizeof b, "LAN8742A");
    else if (g_cm4_phy_id)            snprintf(b, sizeof b, "ID 0x%08lX", (unsigned long)g_cm4_phy_id);
    else                              snprintf(b, sizeof b, "nepřečteno");
    if (first || dchg(c_net_phy, sizeof c_net_phy, b))
        { dtext(230, 184, 540, b, g_cm4_phy_id ? UI_COLOR_INK_2 : UI_COLOR_INK_3, &ui_font_mono_18); drew = 1; }

    /* v37: delka kabelu za behu (z utlumu pri 100 Mbit), bez linky vysledek automatickeho TDR (zkrat / preruseni + vzdalenost). */
    {
        char cb[48];
        const int lev = ipc_eth_cable_text(cb, sizeof cb, up, sp);
        if (first || dchg(c_net_cab, sizeof c_net_cab, cb))
            { dtext(230, 220, 540, cb, lev == 2 ? UI_COLOR_BAD : lev == 1 ? UI_COLOR_WARN : lev == 0 ? UI_COLOR_INK_2 : UI_COLOR_INK_3,
                    &ui_font_mono_18); drew = 1; }
    }

    if (drew) present_now();
}

/* ═══ Okno SIT > DIAGNOSTIKA (s_view 60, v1.5.0; v1.5.5 + citace MAC, ANER, strap PHY, ENERGYON) ═════════════════════════════
 * Zive udaje z PHY a lwIP na CM4 (blok IPC `eth`, v38) a z citacu MAC (MMC, cte CM7 primo jako UART `status`). Chyby prijmu jsou
 * celkem od startu a za poslednich 10 s (cerveně, kdyz pribyvaji). TEST KABELU = TDR (`tdr_req`), linka pri nem ~3 s spadne. */
#define ND_N  12
#define ND_Y0 108                    /* prvni radek; v1.5.5 rozteč 26 px (bylo 30, radku je 12 misto 10) */
#define ND_DY 26
static char c_nd[ND_N][64];
static uint8_t s_nd_tdr_req, s_nd_tdr_busy, s_nd_tdr_have, s_nd_tdr_tmo;
static uint32_t s_nd_tdr_t0;
static uint32_t s_nd_t10, s_nd_sym10, s_nd_crc10, s_nd_good10, s_nd_fifo10, s_nd_oth10;   /* snimek na zacatku 10s okna */
static uint32_t s_nd_dsym, s_nd_dcrc, s_nd_dgood, s_nd_dfifo, s_nd_doth;                  /* prirustky za posledni uplne okno */
static uint8_t s_nd_have10;

static void nd_dur(char *b, size_t n, uint32_t s)
{
    if (s < 120u)        snprintf(b, n, "%lu s", (unsigned long)s);
    else if (s < 7200u)  snprintf(b, n, "%lu min", (unsigned long)(s / 60u));
    else if (s < 172800u) snprintf(b, n, "%lu h %lu min", (unsigned long)(s / 3600u), (unsigned long)((s / 60u) % 60u));
    else                 snprintf(b, n, "%lu d %lu h", (unsigned long)(s / 86400u), (unsigned long)((s / 3600u) % 24u));
}

static void nd_ip(char *b, size_t n, uint32_t ip)
{
    snprintf(b, n, "%u.%u.%u.%u", (unsigned)(ip & 0xFFu), (unsigned)((ip >> 8) & 0xFFu),
             (unsigned)((ip >> 16) & 0xFFu), (unsigned)((ip >> 24) & 0xFFu));
}

static void nd_tdr_btn(void)
{
    ui_button_t tb = {.rect = ND_TDR_RECT, .variant = s_nd_tdr_busy ? UI_BUTTON_ACTIVE : UI_BUTTON_NORMAL,
                      .label = s_nd_tdr_busy ? "MĚŘÍM..." : "TEST KABELU"};
    prim_fill_rect(ND_TDR_RECT, UI_COLOR_BG_0, PRIM_BLEND_REPLACE);
    ui_button_render(&tb);
}

static void app_gpsdo_render_netdiag(void)
{
    static const char *const LBL[ND_N] = { "Linka", "Výpadky", "Chyb. symboly", "MAC CRC/zarov.", "MAC ostatní", "Protějšek",
                                           "Polarita RX", "Brána / ping", "DHCP", "Kabel", "Test kabelu", "Strap PHY" };
    int first = window_first(60);
    if (first) {
        view_set(60);
        window_chrome("SÍŤ  diagnostika", WIN_TITLE_Y);
        ui_card_t c = {.rect = {18, 58, 764, 352}, .header_label = "PHY LAN8742A a lwIP na CM4 (živě)"};
        ui_card_render_chrome(&c);
        for (int i = 0; i < ND_N; i++) { dlabel(40, (int16_t)(ND_Y0 + ND_DY * i), LBL[i]); c_nd[i][0] = '\0'; }
        nd_tdr_btn();
    }
    int drew = first;
    const volatile ipc_ethdiag_t *e = &g_ipc.eth;
    uint8_t sp = 0, dx = 0; uint32_t ip = 0;
    const int up = g_cm4_alive ? ipc_cm4_net(&sp, &dx, &ip) : 0;
    const int val = e->valid != 0u;
    char b[64], t[24];
    prim_color_t col[ND_N];
    for (int i = 0; i < ND_N; i++) col[i] = UI_COLOR_INK_2;

    /* 10s okno chyb prijmu (chybne symboly z CM4, CRC/zarovnani a dobre ramce z MMC MAC, v1.5.5 i FIFO a ostatni chyby MAC). */
    const volatile uint32_t *mmc = (const volatile uint32_t *)(ETH_BASE + 0x794u);
    const uint32_t crc = mmc[0] + mmc[1], good = *(const volatile uint32_t *)(ETH_BASE + 0x7C4u), sym = e->symerr_total;
    ipc_eth_mac_t mac; ipc_eth_mac_read(&mac);
    const uint32_t fifo = mac.rx_fifo, oth = ipc_eth_mac_other(&mac);
    const uint32_t now = HAL_GetTick();
    if (first || s_nd_t10 == 0u) { s_nd_t10 = now ? now : 1u; s_nd_sym10 = sym; s_nd_crc10 = crc; s_nd_good10 = good; s_nd_fifo10 = fifo; s_nd_oth10 = oth; }
    else if ((now - s_nd_t10) >= 10000u) {
        s_nd_dsym = sym - s_nd_sym10; s_nd_dcrc = crc - s_nd_crc10; s_nd_dgood = good - s_nd_good10;
        s_nd_dfifo = fifo - s_nd_fifo10; s_nd_doth = oth - s_nd_oth10; s_nd_have10 = 1u;
        s_nd_t10 = now ? now : 1u; s_nd_sym10 = sym; s_nd_crc10 = crc; s_nd_good10 = good; s_nd_fifo10 = fifo; s_nd_oth10 = oth;
    }

    char r[ND_N][64];
    /* 0 Linka (bez linky navic ENERGYON z registru 17: je na kabelu signal protejsku?) */
    if (!val)     { snprintf(r[0], sizeof r[0], "CM4 neposílá diagnostiku PHY"); col[0] = UI_COLOR_INK_3; }
    else if (up)  { nd_dur(t, sizeof t, e->up_s); snprintf(r[0], sizeof r[0], "UP %u Mbit %s, drží %s", (unsigned)sp, dx ? "full" : "half", t); col[0] = UI_COLOR_OK; }
    else          { snprintf(r[0], sizeof r[0], (e->mcsr & 0x0002u) ? "DOWN, na kabelu je signál protějšku" : "DOWN, na kabelu žádný signál");
                    col[0] = UI_COLOR_WARN; }
    /* 1 Vypadky */
    if (e->since_drop_s == 0xFFFFFFFFu) snprintf(r[1], sizeof r[1], "0 od startu");
    else { nd_dur(t, sizeof t, e->since_drop_s); snprintf(r[1], sizeof r[1], "%u od startu, poslední před %s", (unsigned)e->link_drops, t);
           if (e->since_drop_s < 600u) col[1] = UI_COLOR_WARN; }
    /* 2 Chybne symboly, 3 MAC CRC */
    if (s_nd_have10) {
        snprintf(r[2], sizeof r[2], "%lu celkem, %lu za 10 s", (unsigned long)sym, (unsigned long)s_nd_dsym);
        snprintf(r[3], sizeof r[3], "%lu celkem, %lu za 10 s (dobrých %lu)", (unsigned long)crc, (unsigned long)s_nd_dcrc, (unsigned long)s_nd_dgood);
        if (s_nd_dsym) col[2] = UI_COLOR_BAD;
        if (s_nd_dcrc) col[3] = UI_COLOR_BAD;
    } else {
        snprintf(r[2], sizeof r[2], "%lu celkem (10 s okno se plní)", (unsigned long)sym);
        snprintf(r[3], sizeof r[3], "%lu celkem (dobrých %lu)", (unsigned long)crc, (unsigned long)good);
    }
    /* 4 MAC ostatni: FIFO (DMA nestihl odebirat = firmware pomaly), jine chyby (runt, jabber, delka, watchdog, RX_ER, TX podteceni), pauzy */
    if (s_nd_have10) {
        snprintf(r[4], sizeof r[4], "FIFO %lu (+%lu), jiné %lu (+%lu), pauzy %lu", (unsigned long)fifo, (unsigned long)s_nd_dfifo,
                 (unsigned long)oth, (unsigned long)s_nd_doth, (unsigned long)mac.rx_pause);
        if (s_nd_dfifo || s_nd_doth) col[4] = UI_COLOR_BAD;
        else if (fifo || oth)        col[4] = UI_COLOR_WARN;
    } else {
        snprintf(r[4], sizeof r[4], "FIFO %lu, jiné %lu, pauzy %lu", (unsigned long)fifo, (unsigned long)oth, (unsigned long)mac.rx_pause);
    }
    /* 5 Protejsek (registr 5 + registr 6 ANER) */
    {
        const unsigned a = e->anlpar;
        const unsigned an = e->phy_misc & 0x1Fu;
        const int an_ok = (e->phy_misc & 0x2000u) != 0u;
        if (!up || !(a & 0x01E0u)) {
            if (!up)                       snprintf(r[5], sizeof r[5], "--");
            else if (an_ok && !(an & 1u))  snprintf(r[5], sizeof r[5], "bez autonegociace (paralelní detekce)");
            else                           snprintf(r[5], sizeof r[5], "neohlásil schopnosti");
        } else {
            snprintf(r[5], sizeof r[5], "%s%s%s%s%s%s", (a & 0x0100u) ? "100FD " : "", (a & 0x0080u) ? "100HD " : "",
                     (a & 0x0040u) ? "10FD " : "", (a & 0x0020u) ? "10HD " : "", (a & 0x0C00u) ? "pause " : "",
                     (a & 0x2000u) ? "REMOTE FAULT" : "");
        }
        if (up && an_ok && (an & 0x10u) && strlen(r[5]) + 8u < sizeof r[5]) { strcat(r[5], " PDF!"); col[5] = UI_COLOR_WARN; }   /* chyba paralelni detekce */
        if (a & 0x2000u) col[5] = UI_COLOR_BAD;
    }
    /* 6 Polarita (jen 10BASE-T) */
    if (!up)            snprintf(r[6], sizeof r[6], "--");
    else if (sp != 10u) snprintf(r[6], sizeof r[6], "PHY ji hlásí jen při 10 Mbit");
    else if (e->r27 & 0x0010u) { snprintf(r[6], sizeof r[6], "OTOČENÁ (PHY ji opravil, prohozené vodiče)"); col[6] = UI_COLOR_WARN; }
    else                snprintf(r[6], sizeof r[6], "normální");
    /* 7 Brana + ping */
    if (!up || !e->gw) snprintf(r[7], sizeof r[7], "--");
    else {
        char g[18]; nd_ip(g, sizeof g, e->gw);
        const unsigned lost = (unsigned)(uint16_t)(e->ping_sent - e->ping_ok);
        if (e->ping_sent == 0u)              snprintf(r[7], sizeof r[7], "%s, ping čeká", g);
        else if (e->ping_rtt_ms == 0xFFFFu)  { snprintf(r[7], sizeof r[7], "%s NEODPOVÍDÁ, ztráty %u/%u", g, lost, (unsigned)e->ping_sent); col[7] = UI_COLOR_BAD; }
        else { snprintf(r[7], sizeof r[7], "%s, %u ms, ztráty %u/%u", g, (unsigned)e->ping_rtt_ms, lost, (unsigned)e->ping_sent);
               col[7] = lost ? UI_COLOR_WARN : UI_COLOR_OK; }
    }
    /* 8 DHCP */
    if (!up || !ip)        snprintf(r[8], sizeof r[8], "--");
    else if (!e->lease_s)  snprintf(r[8], sizeof r[8], "adresa bez pronájmu DHCP");
    else { nd_dur(t, sizeof t, e->lease_s); snprintf(r[8], sizeof r[8], "pronájem ještě %s", t); }
    /* 9 Kabel (jako karta SIT) */
    { const int lev = ipc_eth_cable_text(r[9], sizeof r[9], up, sp);
      col[9] = lev == 2 ? UI_COLOR_BAD : lev == 1 ? UI_COLOR_WARN : lev == 0 ? UI_COLOR_INK_2 : UI_COLOR_INK_3; }
    /* 10 Test kabelu (TDR na vyzadani) */
    if (s_nd_tdr_busy && e->tdr_done == s_nd_tdr_req) { s_nd_tdr_busy = 0u; s_nd_tdr_have = 1u; s_nd_tdr_tmo = 0u; nd_tdr_btn(); drew = 1; }
    else if (s_nd_tdr_busy && (now - s_nd_tdr_t0) > 6000u) { s_nd_tdr_busy = 0u; s_nd_tdr_have = 1u; s_nd_tdr_tmo = 1u; nd_tdr_btn(); drew = 1; }
    if (s_nd_tdr_busy)       { snprintf(r[10], sizeof r[10], "probíhá, linka na ~3 s spadne..."); col[10] = UI_COLOR_WARN; }
    else if (!s_nd_tdr_have) snprintf(r[10], sizeof r[10], "nespuštěn (tlačítko vlevo dole)");
    else if (s_nd_tdr_tmo)   { snprintf(r[10], sizeof r[10], "CM4 neodpověděla do 6 s"); col[10] = UI_COLOR_BAD; }
    else if (e->tdr_err)     { snprintf(r[10], sizeof r[10], "selhal (chyba %u)", (unsigned)e->tdr_err); col[10] = UI_COLOR_BAD; }
    else {
        ipc_eth_tdr_pairs_text(r[10], sizeof r[10]);
        if (strstr(r[10], "ZKRAT")) col[10] = UI_COLOR_BAD;
    }
    /* 11 Strap PHY (registr 18 Special Modes: MODE 7:5 + PHYAD 4:0, nastaveno vyvody pri resetu) */
    if (!(e->phy_misc & 0x2000u)) snprintf(r[11], sizeof r[11], "nepřečteno");
    else {
        static const char *const MODE[8] = { "10HD bez AN", "10FD bez AN", "100HD bez AN", "100FD bez AN", "100HD s AN", "repeater", "power-down", "vše s AN" };
        const unsigned m18 = (e->phy_misc >> 5) & 0xFFu;
        snprintf(r[11], sizeof r[11], "adresa PHY %u, režim %u = %s", m18 & 0x1Fu, m18 >> 5, MODE[(m18 >> 5) & 7u]);
        if ((m18 >> 5) != 7u) col[11] = UI_COLOR_WARN;
    }

    for (int i = 0; i < ND_N; i++) {
        str_copy(b, sizeof b, r[i]);
        if (first || dchg(c_nd[i], sizeof c_nd[i], b)) { dtext(230, (int16_t)(ND_Y0 + ND_DY * i), 540, b, col[i], &ui_font_mono_18); drew = 1; }
    }
    if (drew) present_now();
}

static void app_gpsdo_render_cas(void)
{
    int first = window_first(22);
    static char c_utc[26], c_loc[34], c_sync[8];
    if (first) {
        view_set(22);
        window_chrome("ČAS  zobrazovačí zóna", WIN_TITLE_Y);
        ui_card_t c = {.rect = DG_CARD_FULL_C,
                       .header_label = "Časová zóna (RTC běží v UTC z GPS)"};
        ui_card_render_chrome(&c);
        dlabel(DG_LLBL, 122, "UTC");
        dlabel(DG_LLBL, 156, "Lokální");
        dlabel(DG_LLBL, 190, "GPS sync");
        ui_button_t mb = {.rect = TZ_MINUS, .variant = UI_BUTTON_NORMAL, .label = "-"};
        ui_button_t pb = {.rect = TZ_PLUS, .variant = UI_BUTTON_NORMAL, .label = "+"};
        ui_button_render(&mb);
        ui_button_render(&pb);
        cas_upd_mode();
        prim_draw_text((prim_point_t){DG_LLBL, 392},
                       "AUTO = EU letní čas (CET/CEST). -/+ přepne na ruční posun.",
                       &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        c_utc[0] = c_loc[0] = c_sync[0] = '\0';
    }
    int drew = first;
    char b[34];
    snprintf(b, sizeof b, "%.19s", (const char *)g_rtc_text);
    if (first || dchg(c_utc, sizeof c_utc, b))
        { dtext(200, 122, 400, b, UI_COLOR_INK_2, &ui_font_mono_18); drew = 1; }
    snprintf(b, sizeof b, "%.19s %s", (const char *)g_rtc_text_local, (const char *)g_tz_label);
    if (first || dchg(c_loc, sizeof c_loc, b))
        { dtext(200, 156, 480, b, UI_COLOR_INK, &ui_font_mono_18); drew = 1; }
    snprintf(b, sizeof b, "%s", g_rtc_synced ? "ANO" : "NE");
    if (first || dchg(c_sync, sizeof c_sync, b))
        { dtext(200, 190, 120, b, g_rtc_synced ? UI_COLOR_OK : UI_COLOR_WARN, &ui_font_mono_18); drew = 1; }
    if (drew) present_now();
}

/* ── Komunikace: blokove schema (s_view=21) ────────────────────────────────
 * Otevira se tlacitkem DIAGRAM v Diagnostice (ne z Menu). Uzly = staticke
 * ramecky (GPS/Senzory/STM32/Si5356/FPGA), spoje = barevne pravouhle (elbow)
 * trasy podle ziveho stavu + jeden popisek na kazde trase. Vsechny texty jsou
 * OREZANE do vlastniho boxu (prim_set_clip) -> nikdy nepretecou mimo okno.
 * Cely diagram se prekresli najednou pri zmene stavoveho klice (jednodussi
 * a bezpecnejsi nez mazat jen jednotlive cary).
 *
 * ⚠️ Sirka uzlu = text (mono_16, 10 px/znak monospace) + ~18 px padding na
 * kazdou stranu — puvodni uzly mely az 90-130 px prazdne rezervy navic (napr.
 * "SENZORY" 70 px textu v 160 px bloku). STM32/FPGA jsou o neco sirsi (150/160)
 * kvuli 2 vstupnim bodum (STM) a nejdelsimu textu (FPGA GW1NR-9, 120 px). ── */
static const prim_rect_t CD_GPS   = {30,  104, 140, 46};  /* x:30-170   stred 100, y 104-150 */
static const prim_rect_t CD_SENS  = {640, 104, 110, 46};  /* x:640-750  stred 695 */
static const prim_rect_t CD_STM   = {325, 196, 150, 54};  /* x:325-475  stred 400, y 196-250 */
static const prim_rect_t CD_GROUP = {158, 292, 524, 84};  /* carkovana skupina "FPGA deska" */
static const prim_rect_t CD_SI    = {170, 316, 120, 52};  /* x:170-290  stred 230, y 316-368 */
static const prim_rect_t CD_FPGA  = {510, 316, 160, 52};  /* x:510-670  stred 590 */

/* Cache 5 uzlu (rect + aktualni stavova barva) pro cd_pulse_tick (item 5) —
 * naplni cd_redraw_all po kazdem prekresleni, cte 20Hz pulse tik. */
static const prim_rect_t *const CD_NODE_RECT[5] = { &CD_GPS, &CD_SENS, &CD_STM, &CD_SI, &CD_FPGA };
/* Popisky uzlu (index = CD_NODE_RECT) — sdileno cd_redraw_all i cd_pulse_tick
 * (pulz obnovuje popisek v LED boxu u sirokych uzlu). */
static const char *const CD_LABEL[5] = {
    "GPS NEO-7M", "SENZORY", "STM32H757", "Si5356A", "FPGA GW1NR-9",
};
static prim_color_t s_cd_color[5];
static uint32_t     s_cd_pulse_frame = 0;

/* Uzel: zaobleny ramecek (vypln BG_0), OBRYS 2 px v barve stavu + stavova
 * "LED" tecka vpravo nahore -> stav uzlu je citelny i bez cteni popisku spoje.
 * Text mono_18 (TODO #11(2b), bylo mono_16) vystredeny, orezany do vnitrku.
 * ⚠️ Sirku i vysku box tb overit podle SKUTECNYCH glyfu (oy/h z font tabulky),
 * NE podle nominalniho ascent/descent fontu (ten je worst-case pro CELOU
 * znakovou sadu vc. diakritiky, realne pouzite znaky — velka pismena/cislice
 * — maji nizsi oy). Pro mono_18 velka pismena/cislice: oy=14 (skutecny vrsek
 * glyfu baseline-14), box top = baseline-18 -> 4 px rezerva; box bottom =
 * baseline+6, nejnizsi pouzity glyf konci baseline+1 -> 5 px rezerva. */
static void cd_node(prim_rect_t r, const char *label, prim_color_t status)
{
    prim_fill_rect_rounded(r, 10, UI_COLOR_BG_0, PRIM_BLEND_OVER);
    prim_stroke_rect_rounded(r, 10, 2, status);
    prim_fill_circle((prim_point_t){(int16_t)(r.x + r.w - 13), (int16_t)(r.y + 13)}, 4, status);
    prim_rect_t tb = {(int16_t)(r.x + 6), (int16_t)(r.y + r.h / 2 - 12), (int16_t)(r.w - 12), 24};
    prim_set_clip(tb);
    prim_draw_text((prim_point_t){(int16_t)(r.x + r.w / 2), (int16_t)(r.y + r.h / 2 + 6)},
                   label, &ui_font_mono_18, UI_COLOR_INK, PRIM_ALIGN_CENTER);
    prim_reset_clip();
}

/* Ramecek skupiny (carkovany) + popisek, ktery ramecek "prerusi" (fieldset styl)
 * — vizualne oddeluje komponenty na FPGA desce od zbytku systemu. */
static void cd_group(prim_rect_t r, const char *label)
{
    prim_point_t tl = {r.x, r.y}, tr = {(int16_t)(r.x + r.w), r.y};
    prim_point_t bl = {r.x, (int16_t)(r.y + r.h)}, br = {(int16_t)(r.x + r.w), (int16_t)(r.y + r.h)};
    prim_draw_line_dashed(tl, tr, 1, UI_COLOR_LINE, 6, 5);
    prim_draw_line_dashed(bl, br, 1, UI_COLOR_LINE, 6, 5);
    prim_draw_line_dashed(tl, bl, 1, UI_COLOR_LINE, 6, 5);
    prim_draw_line_dashed(tr, br, 1, UI_COLOR_LINE, 6, 5);
    int16_t tw = prim_text_width(label, &ui_font_sans_14);
    prim_fill_rect((prim_rect_t){(int16_t)(r.x + 12), (int16_t)(r.y - 8),
                                 (int16_t)(tw + 12), 16}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_draw_text((prim_point_t){(int16_t)(r.x + 18), (int16_t)(r.y + 4)}, label,
                   &ui_font_sans_14, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
}

/* Sipka u cile 'to' (dve kratke usecky) — smer dle vektoru from->to. */
static void cd_arrowhead(prim_point_t from, prim_point_t to, prim_color_t col)
{
    float dx = (float)(to.x - from.x), dy = (float)(to.y - from.y);
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 1.0f) return;
    float ux = dx / len, uy = dy / len, px = -uy, py = ux;
    prim_point_t a = {(int16_t)(to.x - ux * 12 + px * 6), (int16_t)(to.y - uy * 12 + py * 6)};
    prim_point_t b = {(int16_t)(to.x - ux * 12 - px * 6), (int16_t)(to.y - uy * 12 - py * 6)};
    prim_draw_line(to, a, 2, col);
    prim_draw_line(to, b, 2, col);
}

/* Pravouhla (elbow) trasa pres pts[0..n-1] (2-4 body, vzdy vodorovne/svisle
 * usecky) + sipka na poslednim segmentu. Manhattan routing misto primky —
 * cistsi schema, snadno se vyhne uzlum/popiskum. */
static void cd_path(const prim_point_t *pts, int n, prim_color_t col)
{
    for (int i = 0; i + 1 < n; i++) prim_draw_line(pts[i], pts[i + 1], 2, col);
    if (n >= 2) cd_arrowhead(pts[n - 2], pts[n - 1], col);
}

/* Popisek spoje na "pilulce" (chip): sirka se PRIZPUSOBI textu (zadny prazdny
 * blok navic), vypln BG_0 prekryje caru pod textem -> popisek sedi primo NA
 * spoji a zustava citelny. Nahradilo drivejsi pevne siroke boxy. */
static void cd_label_chip(int16_t cx, int16_t cy, const char *text, prim_color_t col)
{
    int16_t tw = prim_text_width(text, &ui_font_mono_14);
    prim_rect_t chip = {(int16_t)(cx - tw / 2 - 9), (int16_t)(cy - 15), (int16_t)(tw + 18), 21};
    prim_fill_rect_rounded(chip, 8, UI_COLOR_BG_0, PRIM_BLEND_OVER);
    prim_set_clip(chip);
    prim_draw_text((prim_point_t){cx, cy}, text, &ui_font_mono_14, col, PRIM_ALIGN_CENTER);
    prim_reset_clip();
}

/* Levy/pravy zarovnany popisek (bocni "external source" bloky OCXO/RF) —
 * stejny orez, jen jine zarovnani a ukotveni na x. Box (y-16, h=22) overen
 * proti SKUTECNYM glyfum OCXO/RF popisku (sans_18: velka pismena/cislice
 * oy=14 -> 2 px rezerva nahore; 'p' nejnizsi pouzity descender h-oy=4 ->
 * 2 px rezerva dole) — viz volajici cd_redraw_all, TODO #11(2b). */
static void cd_label_x(int16_t x, int16_t y, int16_t boxw, const char *text,
                       prim_color_t col, prim_align_t align, const prim_font_t *font)
{
    int16_t bx = (align == PRIM_ALIGN_RIGHT) ? (int16_t)(x - boxw) : x;
    prim_rect_t box = {bx, (int16_t)(y - 16), boxw, 22};
    prim_set_clip(box);
    prim_draw_text((prim_point_t){x, y}, text, font, col, align);
    prim_reset_clip();
}

static void cd_redraw_all(void)
{
    /* y zacina az pod hlavickou karty (card.y+PAD_Y+HEADER_H = 62+9+26=97), aby
     * kazdy redraw diagramu neorizl sestupne znaky popisku "Zive spoje..." */
    prim_fill_rect((prim_rect_t){DG_LX + 4, 98, 764 - 8, 282}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);

    gps_data_t g; gps_get(&g);
    uint16_t s1, s4; uint32_t t1, t4;
    static const sensor_id_t i2c1_ids[5] = { SENS_T49, SENS_ADS0, SENS_ADS1, SENS_ADS2, SENS_ADS3 };
    static const sensor_id_t i2c4_ids[1] = { SENS_T48 };
    i2c_health(i2c1_ids, 5, &s1, &t1);
    i2c_health(i2c4_ids, 1, &s4, &t4);
    char buf[32];

    /* ── Stavy vsech uzlu/spoju NAJEDNOU (barvi ramecek uzlu i jeho spoj) ── */
    prim_color_t c_gps  = g.valid ? UI_COLOR_OK : (g.sentences ? UI_COLOR_WARN : UI_COLOR_BAD);
    prim_color_t c_sens = (s1 || s4) ? UI_COLOR_BAD : UI_COLOR_OK;
    prim_color_t c_spi  = g_spi_ok ? UI_COLOR_OK : UI_COLOR_BAD;
    prim_color_t c_fpga = !g_spi_ok ? UI_COLOR_BAD : (g_freq_stale ? UI_COLOR_WARN : UI_COLOR_OK);
    /* Si5356: LOS_CLKIN (bit3) = skutecna ztrata 10 MHz (LOL se pri fyzicke
     * ztrate vstupu neasertuje). LOS_XTAL (bit2) ignorovan — bez krystalu. */
    prim_color_t c_si; const char *si_st;
    if      (!g_si5356_ok)                       { c_si = UI_COLOR_INK_3;  si_st = "N/A";    }
    else if (g_si5356_status & SI5356_LOS_CLKIN) { c_si = UI_COLOR_BAD;    si_st = "NO REF"; }
    else if (g_si5356_status & SI5356_PLL_LOL)   { c_si = UI_COLOR_BAD;    si_st = "UNLOCK"; }
    else if (g_si5356_status & SI5356_SYS_CAL)   { c_si = UI_COLOR_VIOLET; si_st = "CALIB";  }
    else                                         { c_si = UI_COLOR_OK;     si_st = "LOCK";   }
    prim_color_t c_clk; const char *clk_st;   /* OCXO -> CLKIN (tyz bit jako Si) */
    if      (!g_si5356_ok)                       { c_clk = UI_COLOR_INK_3; clk_st = "N/A"; }
    else if (g_si5356_status & SI5356_LOS_CLKIN) { c_clk = UI_COLOR_BAD;   clk_st = "LOS";  }
    else                                         { c_clk = UI_COLOR_OK;    clk_st = "OK";   }
    prim_color_t c_rf; const char *rf_st;
    if      (!g_spi_ok)   { c_rf = UI_COLOR_INK_3; rf_st = "?";      }
    else if (g_freq_stale){ c_rf = UI_COLOR_BAD;   rf_st = "NO SIG"; }
    else                  { c_rf = UI_COLOR_OK;    rf_st = "OK";     }

    /* ── Kresleni v poradi: skupina -> uzly -> spoje -> popisky (chip navrch,
     * aby prekryl caru pod sebou a zustal citelny). ── */
    cd_group(CD_GROUP, "FPGA deska");
    cd_node(CD_GPS,  CD_LABEL[0], c_gps);
    cd_node(CD_SENS, CD_LABEL[1], c_sens);
    cd_node(CD_STM,  CD_LABEL[2], UI_COLOR_ACC);   /* "my" uzel — akcentni, ne stavovy */
    cd_node(CD_SI,   CD_LABEL[3], c_si);
    cd_node(CD_FPGA, CD_LABEL[4], c_fpga);

    /* Externi zdroje (mimo desku) — jen popisek + stav, sipka vede dovnitr skupiny. */
    /* box 116->124 (TODO #11(2b)): "OCXO 10MHz" pri sans_18 potrebuje 115 px
     * (overeno tabulkou fontu) — v 116 by mel jen 1 px rezervy, 124 dava 9 px. */
    cd_label_x(28, 334, 124, "OCXO 10MHz", UI_COLOR_INK_3, PRIM_ALIGN_LEFT, &ui_font_sans_18);
    cd_label_x(28, 356, 116, clk_st, c_clk, PRIM_ALIGN_LEFT, &ui_font_mono_14);
    cd_label_x(772, 334, 86, "RF vstup", UI_COLOR_INK_3, PRIM_ALIGN_RIGHT, &ui_font_sans_18);
    cd_label_x(772, 356, 86, rf_st, c_rf, PRIM_ALIGN_RIGHT, &ui_font_mono_14);

    /* Spoje (pravouhle trasy; sbernice y=166 nad STM32, SPI2 elbow y=270). */
    { prim_point_t p[4] = {{100, 150}, {100, 166}, {345, 166}, {345, 196}}; cd_path(p, 4, c_gps);  }
    { prim_point_t p[4] = {{695, 150}, {695, 166}, {455, 166}, {455, 196}}; cd_path(p, 4, c_sens); }
    { prim_point_t p[4] = {{400, 250}, {400, 270}, {590, 270}, {590, 316}}; cd_path(p, 4, c_spi);  }
    { prim_point_t p[2] = {{148, 342}, {170, 342}};                          cd_path(p, 2, c_clk);  }
    { prim_point_t p[2] = {{290, 342}, {510, 342}};                          cd_path(p, 2, c_si);   }
    { prim_point_t p[2] = {{692, 342}, {670, 342}};                          cd_path(p, 2, c_rf);   }

    /* Popisky spoju — chip sedi PRIMO na care (prekryje ji), sirka dle textu. */
    /* Jen UART (NMEA): 1PPS vede z GPS na FPGA PIN33, do STM32 ne. */
    snprintf(buf, sizeof buf, "UART: %s",
             g.valid ? "FIX" : (g.sentences ? "NO FIX" : "--"));
    cd_label_chip(222, 171, buf, c_gps);
    snprintf(buf, sizeof buf, "I2C1/I2C4: %s", (s1 || s4) ? "CHYBA" : "OK");
    cd_label_chip(575, 171, buf, c_sens);
    snprintf(buf, sizeof buf, "SPI2: %s", g_spi_ok ? "LINK OK" : "NO LINK");
    cd_label_chip(495, 275, buf, c_spi);
    snprintf(buf, sizeof buf, "100MHz: %s", si_st);
    cd_label_chip(400, 347, buf, c_si);

    s_cd_color[0] = c_gps; s_cd_color[1] = c_sens; s_cd_color[2] = UI_COLOR_ACC;
    s_cd_color[3] = c_si;  s_cd_color[4] = c_fpga;   /* pro cd_pulse_tick (item 5) */
}

/* ── Pulsujici stavova LED (item 5) ───────────────────────────────────────────
 * cd_redraw_all() prekresluje CELY diagram jen pri zmene cd_state_key() (2 Hz
 * gate) — LED tecka by tak byla staticka. Uzly v poruchovem stavu (BAD/WARN)
 * navic ~20 Hz "dychaji" (trojuhelnikova vlna radiusu 4..6..4 px, perioda
 * ~2,4 s) — priblizi pozornost k tomu, co potrebuje reseni; OK/ACC uzly
 * zustavaji staticke (nerozptyluji). Kazdy tik nejdriv vycisti male okoli
 * tecky (UI_COLOR_BG_0 = vypln uzlu, viz cd_node) — kruh meni polomer (ne jen
 * barvu jako digit-highlight), takze potrebuje skutecny clear, ne jen
 * prekresleni identickeho tvaru. */
static int cd_is_alarm_color(prim_color_t c) { return c == UI_COLOR_BAD || c == UI_COLOR_WARN; }

static int cd_pulse_tick(void)
{
    if (!g_anim_enabled) return 0;      /* VYP -> staticka tecka z posledniho cd_redraw_all */
    s_cd_pulse_frame++;
    int phase = (int)(s_cd_pulse_frame % 24u);          /* 0..23, perioda ~1,2 s @ 20 Hz */
    int tri   = (phase < 12) ? phase : (24 - phase);    /* trojuhelnik 0..12..0 */
    int16_t radius = (int16_t)(4 + (tri * 2) / 12);     /* 4..6..4 px */

    int drew = 0;
    for (int i = 0; i < 5; i++) {
        if (!cd_is_alarm_color(s_cd_color[i])) continue;
        prim_rect_t r = *CD_NODE_RECT[i];
        prim_point_t c = {(int16_t)(r.x + r.w - 13), (int16_t)(r.y + 13)};
        /* ⚠️ Clear box MUSI pokryt MAX polomer (6) + AA okraj (~1 px) SYMETRICKY:
         * ±8 od stredu = 16x16. Puvodni 12x12 (jen do c.x+5/c.y+5) nechal on-axis
         * pixel kruhu na c.x+6/c.y+6 i AA ramp na ±7 NEsmazane -> pri zmensovani
         * polomeru zustavaly jako "duchove carky" vpravo/dole od LED. Box je cely
         * v interieru uzlu (netka se ani borderu, ani vstupnich spoju). */
        prim_rect_t box = {(int16_t)(c.x - 8), (int16_t)(c.y - 8), 16, 16};
        prim_fill_rect(box, UI_COLOR_BG_0, PRIM_BLEND_REPLACE);
        prim_fill_circle(c, radius, s_cd_color[i]);
        /* U sirokych uzlu (FPGA GW1NR-9) zasahuje popisek az do LED rohu -> clear
         * ukrojil horni pixely poslednich znaku. Obnovit je: clip na box + text
         * ve stejne pozici/poradi jako cd_node (kruh nejdriv, text nahoru). */
        prim_set_clip(box);
        prim_draw_text((prim_point_t){(int16_t)(r.x + r.w / 2), (int16_t)(r.y + r.h / 2 + 6)},
                       CD_LABEL[i], &ui_font_mono_18, UI_COLOR_INK, PRIM_ALIGN_CENTER);
        prim_reset_clip();
        drew = 1;
    }
    return drew;
}

/* Stavovy klic (1 znak/stav) — pri zmene se cely diagram prekresli. */
static uint32_t cd_state_key(void)
{
    gps_data_t g; gps_get(&g);
    uint16_t s1, s4; uint32_t t1, t4;
    static const sensor_id_t i2c1_ids[5] = { SENS_T49, SENS_ADS0, SENS_ADS1, SENS_ADS2, SENS_ADS3 };
    static const sensor_id_t i2c4_ids[1] = { SENS_T48 };
    i2c_health(i2c1_ids, 5, &s1, &t1);
    i2c_health(i2c4_ids, 1, &s4, &t4);
    uint32_t k = 0;
    k = k * 4u + (g.valid ? 2u : (g.sentences ? 1u : 0u));
    k = k * 2u + ((s1 || s4) ? 1u : 0u);
    k = k * 2u + (g_spi_ok ? 1u : 0u);
    k = k * 8u + (g_si5356_ok ? (g_si5356_status & 0x1Fu) : 0x1Fu);
    k = k * 2u + (g_freq_stale ? 1u : 0u);
    return k;
}

static void app_gpsdo_render_commdiag(void)
{
    int first = window_first(21);
    static uint32_t c_key = 0xFFFFFFFFu;
    if (first) {
        view_set(21);
        window_chrome("KOMUNIKACE  blokové schémá", WIN_TITLE_Y);
        ui_card_t c = {.rect = {DG_LX, 62, 764, 320}, .header_label = "Živé spoje (barva = stav)"};
        ui_card_render_chrome(&c);
        c_key = 0xFFFFFFFFu;   /* vynuti prvni redraw */
    }
    uint32_t k = cd_state_key();
    if (first || k != c_key) {
        c_key = k;
        cd_redraw_all();
        present_now();
    }
}

/* ── Vodopad / spektrogram odchylky kmitoctu (s_view=26, efekt FX_WATERFALL) ──
 * Vyhrazene okno: barevny pruh, X=cas, 1 sloupec = 1 vzorek statistiky (1 s), barva = frakcni odchylka y od
 * prumeru okna (heat mapa modra->cervena, stred = prumer, okraje = ±3σ). Wrap styl -- sloupec vzorku n lezi na
 * x = n mod WF_W, hlava se posouva a pretaci, takze novy vzorek = jediny sloupec.
 * 🔴 HISTORII drzi `screen_main` (ring 720 vzorku, plni se i kdyz je okno zavrene): okno ji pri otevreni jen
 * PREKRESLI. Drive se kreslilo primo do framebufferu jen za otevreneho okna, takze po otevreni bylo prazdne a
 * naplnovalo se od nuly. Skala se meni se signalem (±3σ okna), proto pri zmene o > 30 % cele prekresleni.
 * ⚠️ Sloupce = opaque fill (DMA2D + mark_dirty). */
#define WF_X   40
#define WF_Y   102
#define WF_W   720
#define WF_H   278
static uint32_t s_wf_drawn;        /* absolutni pocet vzorku, ktere uz jsou namalovane */
static float    s_wf_mean;         /* stred skaly pouzity pri malovani (relativni hodnota z ringu) */
static float    s_wf_sc;           /* rozsah skaly (3σ) pouzity pri malovani; 0 = nic nenamalovano */

static prim_color_t wf_heat(float v)   /* 0..1 -> modra->azurova->zelena->zluta->cervena */
{
    if (v < 0.0f) v = 0.0f; else if (v > 1.0f) v = 1.0f;
    float r, g, bl;
    if      (v < 0.25f) { float t = v / 0.25f;           r = 0; g = t;     bl = 1; }
    else if (v < 0.50f) { float t = (v - 0.25f) / 0.25f; r = 0; g = 1;     bl = 1 - t; }
    else if (v < 0.75f) { float t = (v - 0.50f) / 0.25f; r = t; g = 1;     bl = 0; }
    else                { float t = (v - 0.75f) / 0.25f; r = 1; g = 1 - t; bl = 0; }
    return PRIM_RGB((uint8_t)(r * 255.0f), (uint8_t)(g * 255.0f), (uint8_t)(bl * 255.0f));
}

/* Stred (prumer) a rozsah (3σ, min. 1e-14) barevne skaly z historie v ringu; 0 = zatim malo vzorku. */
static int wf_scale(float *mean, float *sc)
{
    uint32_t n = screen_main_wf_count();
    uint32_t i0 = (n > (uint32_t)WF_W) ? n - (uint32_t)WF_W : 0u;
    double s = 0.0, q = 0.0;
    uint32_t k = 0u;
    float y;
    for (uint32_t i = i0; i < n; i++) if (screen_main_wf_get(i, &y)) { s += (double)y; k++; }
    if (k < 2u) return 0;
    double m = s / (double)k;
    for (uint32_t i = i0; i < n; i++) if (screen_main_wf_get(i, &y)) { double d = (double)y - m; q += d * d; }
    double sd = sqrt(q / (double)(k - 1u));
    if (sd < 1e-14) sd = 1e-14;
    *mean = (float)m; *sc = (float)(3.0 * sd);
    return 1;
}

/* Jeden sloupec vzorku `idx` (0..: absolutni index od resetu) podle aktualni skaly. */
static void wf_col(uint32_t idx)
{
    float y;
    if (!screen_main_wf_get(idx, &y) || s_wf_sc <= 0.0f) return;
    float v = 0.5f + 0.5f * (y - s_wf_mean) / s_wf_sc;
    prim_fill_rect((prim_rect_t){(int16_t)(WF_X + (int16_t)(idx % (uint32_t)WF_W)), WF_Y, 1, WF_H},
                   wf_heat(v), PRIM_BLEND_REPLACE);
}

/* Kurzor "ted": 3 sloupce za hlavou (zakryji nejstarsi, ktere se stejne za chvili prepisou). */
static void wf_cursor(uint32_t n)
{
    int16_t h = (int16_t)(n % (uint32_t)WF_W);
    int16_t cw = 3; if (h + cw > WF_W) cw = (int16_t)(WF_W - h);
    if (cw > 0) prim_fill_rect((prim_rect_t){(int16_t)(WF_X + h), WF_Y, cw, WF_H}, UI_COLOR_INK_4, PRIM_BLEND_REPLACE);
}

/* Popisek pod pasem: kolik historie a jaka je skala (±3σ), u simulace to rekne. */
static void wf_legend(void)
{
    prim_fill_rect((prim_rect_t){WF_X, (int16_t)(WF_Y + WF_H + 6), WF_W, 22}, UI_COLOR_BG_0, PRIM_BLEND_REPLACE);
    char sc[24], tx[128];
    if (s_wf_sc > 0.0f) screen_main_fmt_frac(sc, sizeof sc, s_wf_sc, 0); else snprintf(sc, sizeof sc, "--");
    snprintf(tx, sizeof tx, "1 sloupec = 1 s (%d min) | modrá = pod průměrem, červená = nad | rozsah ±%s%s",
             WF_W / 60, sc, (screen_main_gate_actual_s() > 0.0) ? "" : " | SIMULACE");
    prim_draw_text((prim_point_t){WF_X, (int16_t)(WF_Y + WF_H + 20)}, tx,
                   &ui_font_sans_14, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
}

/* Cele prekresleni z historie (otevreni okna, reset statistiky, zmena skaly). */
static void wf_repaint(void)
{
    prim_fill_rect((prim_rect_t){WF_X, WF_Y, WF_W, WF_H}, UI_COLOR_BG_0, PRIM_BLEND_REPLACE);
    uint32_t n = screen_main_wf_count();
    s_wf_sc = 0.0f;
    if (wf_scale(&s_wf_mean, &s_wf_sc)) {
        uint32_t i0 = (n > (uint32_t)WF_W) ? n - (uint32_t)WF_W : 0u;
        for (uint32_t i = i0; i < n; i++) wf_col(i);
        wf_cursor(n);
    } else {
        prim_draw_text((prim_point_t){(int16_t)(WF_X + WF_W / 2), (int16_t)(WF_Y + WF_H / 2)},
                       "Čeká na vzorky statistiky...", &ui_font_sans_18, UI_COLOR_INK_4, PRIM_ALIGN_CENTER);
    }
    s_wf_drawn = n;
    wf_legend();
}

static void app_gpsdo_render_waterfall(void)
{
    window_prep();
    view_set(26);
    window_chrome("SPEKTROGRAM Δf", WIN_TITLE_Y);
    prim_stroke_rect_rounded((prim_rect_t){(int16_t)(WF_X - 2), (int16_t)(WF_Y - 2),
                             (int16_t)(WF_W + 4), (int16_t)(WF_H + 4)}, 2, 1, UI_COLOR_LINE);
    if (g_fx_enabled & FX_WATERFALL) {
        for (int16_t i = 0; i < WF_H; i++)   /* svisla barevna legenda vlevo */
            prim_fill_rect((prim_rect_t){(int16_t)(WF_X - 22), (int16_t)(WF_Y + i), 12, 1},
                           wf_heat(1.0f - (float)i / (float)(WF_H - 1)), PRIM_BLEND_OVER);
        wf_repaint();
    } else {
        prim_fill_rect((prim_rect_t){WF_X, WF_Y, WF_W, WF_H}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        prim_draw_text((prim_point_t){(int16_t)(WF_X + WF_W / 2), (int16_t)(WF_Y + WF_H / 2)},
                       "Efekt vypnut (Animace -> EFEKTY)", &ui_font_sans_18, UI_COLOR_INK_4, PRIM_ALIGN_CENTER);
    }
    view_tabs_render(2);   /* zalozky ALLAN/HIST/SPEKTR (aktivni = SPEKTR) */
    present_now();
}

static void waterfall_tick(void)
{
    if (!(g_fx_enabled & FX_WATERFALL)) return;
    uint32_t n = screen_main_wf_count();
    if (n == s_wf_drawn) return;                       /* zadny novy vzorek statistiky (STOP, nebo mezi sekundami) */
    prim_set_target(&s_fb); prim_reset_clip();
    float mean = 0.0f, sc = 0.0f;
    if (n < s_wf_drawn || !wf_scale(&mean, &sc) || s_wf_sc <= 0.0f
        || fabsf(sc - s_wf_sc) > 0.3f * s_wf_sc || fabsf(mean - s_wf_mean) > 0.5f * s_wf_sc) {
        wf_repaint();                                  /* reset statistiky / zmena skaly: cele z historie */
    } else {
        uint32_t i0 = (n - s_wf_drawn > (uint32_t)WF_W) ? n - (uint32_t)WF_W : s_wf_drawn;
        for (uint32_t i = i0; i < n; i++) wf_col(i);
        wf_cursor(n);
        s_wf_drawn = n;
    }
    present_now();
}

/* ── Prepinace grafickych efektu (s_view=27, otevira se z okna Animace) ───────
 * 6 tlacitek, kazde = jeden efekt: zelene (RUN) = zapnuto, cervene (STOP) =
 * vypnuto. Tap prepne bit g_fx_enabled (persist syscfg flash pres
 * syscfg_flash_tick). Efekt se projevi pri pristi navsteve sveho okna.
 * (Headline glow odstranen 2026-07-26 -> ciste 3x2 mrizka.) */
static const struct { prim_rect_t rect; uint16_t bit; const char *label; } FX_ITEMS[6] = {
    { {40, 100, 356, 64}, FX_WATERFALL,  "Spektrogram" },
    { {404,100, 356, 64}, FX_ALLAN_CONF, "Allan pas" },
    { {40, 172, 356, 64}, FX_HOLD_CONE,  "Holdover kužel" },
    { {404,172, 356, 64}, FX_OCXO_GAUGE, "OCXO budík" },
    { {40, 244, 356, 64}, FX_SPARK_FILL, "Trend vypln" },
    { {404,244, 356, 64}, FX_SYS_XFADE,  "SYS prolínání" },
};
static void fx_btn_render(int i)
{
    int on = (g_fx_enabled & FX_ITEMS[i].bit) != 0;
    ui_button_t b = {.rect = FX_ITEMS[i].rect, .variant = on ? UI_BUTTON_RUN : UI_BUTTON_STOP,
                     .label = FX_ITEMS[i].label};
    ui_button_render(&b);
}
/* Status ribbon demo (s_view=28) je od U26 (revize UI 2026-11-26) v Nastrojich, ne ve footeru EFEKTY. */
static void app_gpsdo_render_efekty(void)
{
    window_prep();
    view_set(27);
    window_chrome("EFEKTY", WIN_TITLE_Y);
    prim_draw_text((prim_point_t){40, 84}, "Zelený = zapnuto, červený = vypnuto (persist přes power-cycle).",
                   &ui_font_sans_14, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    for (int i = 0; i < 6; i++) fx_btn_render(i);
    present_now();
}

/* ── Status ribbon demo (s_view=28) ──────────────────────────────────────────
 * Ukazka trvale stavove listy: LED vsech podsystemu (GPS/FPGA/REF/SENS) na jeden
 * pohled. Zamysleno jako pruh na KAZDE obrazovce (zde jen demo v extra okne).
 * Zive z app_gpsdo_tick (change-key). */
static prim_color_t ribbon_led(int st) { return (st == 0) ? UI_COLOR_OK : (st == 1) ? UI_COLOR_WARN : UI_COLOR_BAD; }
static void ribbon_chip(int16_t x, int16_t y, const char *label, int st)
{
    prim_rect_t r = {x, y, 172, 54};
    prim_fill_rect_rounded(r, 12, UI_COLOR_BG_CARD, PRIM_BLEND_OVER);
    prim_stroke_rect_rounded(r, 12, 1, UI_COLOR_LINE);
    prim_fill_circle((prim_point_t){(int16_t)(x + 24), (int16_t)(y + 27)}, 8, ribbon_led(st));
    prim_draw_text((prim_point_t){(int16_t)(x + 44), (int16_t)(y + 33)}, label,
                   &ui_font_mono_18, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
}
static void ribbon_states(int *gps, int *fpga, int *ref, int *sens)
{
    gps_data_t g; gps_get(&g);
    *gps  = g.valid ? 0 : (g.fix_quality > 0 ? 1 : 2);
    *fpga = g_spi_ok ? (g_freq_stale ? 1 : 0) : 2;
    *ref  = g_si5356_ok ? (((g_si5356_status & 0x18u) != 0) ? 2 : 0) : 1;   /* 0x08 LOS_CLKIN | 0x10 PLL_LOL */
    int se = 0;
    for (int i = 0; i < SENS_COUNT; i++)
        if (i != (int)SENS_T4A && g_sensors[i].err_streak > 0) { se = 1; break; }
    *sens = se;
}
static void app_gpsdo_render_ribbon(void)
{
    static uint32_t s_key = 0xFFFFFFFFu;
    int gps, fpga, ref, sens;
    ribbon_states(&gps, &fpga, &ref, &sens);
    uint32_t key = (uint32_t)(gps | (fpga << 2) | (ref << 4) | (sens << 6));
    int first = window_first(28);
    if (first) {
        view_set(28);
        window_chrome("STATUS RIBBON", WIN_TITLE_Y);
        prim_draw_text((prim_point_t){40, 96}, "Ukázka trvale stavové listy: LED všech podsystému na jeden pohled.",
                       &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){40, 302}, "Zamýšleno jako pruh na KAŽDÉ obrazovce (zde demo). Zelená=OK, amber=degradace, červená=chyba.",
                       &ui_font_sans_14, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
    }
    if (first || key != s_key) {
        s_key = key;
        prim_fill_rect((prim_rect_t){30, 150, 740, 74}, UI_COLOR_BG_0, PRIM_BLEND_REPLACE);
        ribbon_chip(44,  160, "GPS",  gps);
        ribbon_chip(228, 160, "FPGA", fpga);
        ribbon_chip(412, 160, "REF",  ref);
        ribbon_chip(596, 160, "SENS", sens);
        present_now();
    }
}

/* ── Stroj casu (s_view=62, STATUS #473): udalosti a prubeh odchylky kmitoctu A/B, lupa faze ───────────
 * Data: `tmach.h` (body po 2 s, udalosti) a kruh segmentu po 25 ms (lupa). Kazdy kanal je vztazeny ke svemu kmitoctu
 * na zacatku behu, takze grafy ukazuji ZMENY, ne absolutni kmitocet. */
#define TMS_OLDER   ((prim_rect_t){18, 417, 128, 61})
#define TMS_NEWER   ((prim_rect_t){152, 417, 128, 61})
#define TMS_ZOOM    ((prim_rect_t){286, 417, 110, 61})
#define TMS_SPAN    ((prim_rect_t){402, 417, 110, 61})
#define TMS_VIKL    ((prim_rect_t){518, 417, 126, 61})
#define TMS_INFO    ((prim_rect_t){24, 88, 752, 56})
#define TMS_AREA    ((prim_rect_t){24, 148, 752, 252})

static const uint16_t TMS_SPAN_BINS[4] = {60u, 300u, 900u, 3300u};
static const char *const TMS_SPAN_TXT[4] = {"2 min", "10 min", "30 min", "VŠE"};
static uint32_t s_tms_no;              /* cislo vybrane udalosti (0 = prvni od startu) */
static uint8_t  s_tms_follow = 1u;     /* 1 = vybrana je vzdy nejnovejsi */
static uint8_t  s_tms_zoom, s_tms_span = 1u;
static uint32_t s_tms_key;
static SRAM1_BSS float s_tms_x[2][840];

/* Vybrana udalost; *back = kolikata od nejnovejsi. 0 = zadna. */
static int tms_selected(tm_event_t *e, uint32_t *back, uint32_t *total)
{
    const uint32_t n = tmach_event_total();
    *total = n; *back = 0u;
    if (n == 0u) { s_tms_follow = 1u; return 0; }
    if (s_tms_follow || s_tms_no >= n) s_tms_no = n - 1u;
    uint32_t b = n - 1u - s_tms_no;
    const uint32_t have = (n < TM_EVENTS) ? n : TM_EVENTS;
    if (b >= have) { b = have - 1u; s_tms_no = n - 1u - b; }
    *back = b;
    return tmach_event(b, e);
}

static const char *tms_kind(const tm_event_t *e)
{
    switch (e->kind) {
    case TM_EV_STEP:   return "skok fáze";
    case TM_EV_CYCLE:  return (e->extra >= 0) ? "ztracené hrany" : "přidané hrany";
    case TM_EV_GLITCH: return "kmit fáze";
    case TM_EV_FSTEP:  return "skok kmitočtu";
    case TM_EV_DROP:   return "výpadek";
    default:           return "?";
    }
}

static prim_color_t tms_color(const tm_event_t *e)
{
    switch (e->kind) {
    case TM_EV_CYCLE:
    case TM_EV_DROP:   return UI_COLOR_BAD;
    case TM_EV_STEP:   return UI_COLOR_WARN;
    case TM_EV_GLITCH: return UI_COLOR_VIOLET;
    default:           return UI_COLOR_OK;
    }
}

/* Mistni cas "14:32:07" pred `age_s` sekundami; "" bez casu z GPS. */
static void tms_clock(uint32_t age_s, char *b, size_t n)
{
    b[0] = '\0';
    if (!g_rtc_synced) return;
    char t[24];
    for (size_t i = 0; i < sizeof t; i++) t[i] = g_rtc_text_local[i];
    t[sizeof t - 1u] = '\0';
    if (strlen(t) < 19u) return;                                    /* "YYYY-MM-DD HH:MM:SS" */
    const long now = ((t[11] - '0') * 10 + (t[12] - '0')) * 3600L + ((t[14] - '0') * 10 + (t[15] - '0')) * 60L
                     + (t[17] - '0') * 10 + (t[18] - '0');
    const long s = (now - (long)(age_s % 86400u) + 86400L) % 86400L;
    snprintf(b, n, "%02ld:%02ld:%02ld", s / 3600L, (s / 60L) % 60L, s % 60L);
}

static void tms_draw_info(const tm_event_t *e, uint32_t back, uint32_t total)
{
    prim_fill_rect(TMS_INFO, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    const int16_t lx = (int16_t)(TMS_INFO.x + 8), rx = (int16_t)(TMS_INFO.x + TMS_INFO.w - 8);
    char a[200], size[40], age[16], clk[16];
    seg_log_stat_t sg;
    seg_log_stat(&sg);
    if (!sg.ready) {
        prim_draw_text((prim_point_t){lx, 110}, "Stroj času potřebuje druhý čip RAM (U3).", &ui_font_sans_18,
                       UI_COLOR_WARN, PRIM_ALIGN_LEFT);
        return;
    }
    if (e == NULL) {
        const uint32_t since = tmach_since_s();
        tm_fmt_age(since, age, sizeof age);
        if (since) snprintf(a, sizeof a, "zatím žádná událost, sleduje se %s", age);
        else       snprintf(a, sizeof a, "sledování začne 30 s po zapnutí");
        prim_draw_text((prim_point_t){lx, 110}, a, &ui_font_mono_18, UI_COLOR_INK, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){lx, 134}, "Hlídá se skok fáze, ztracené hrany, kmit, skok kmitočtu a výpadek na A i B.",
                       &ui_font_sans_16, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        return;
    }
    const uint32_t age_s = (HAL_GetTick() - e->t_ms) / 1000u;
    tm_fmt_age(age_s, age, sizeof age);
    tms_clock(age_s, clk, sizeof clk);
    if (e->kind == TM_EV_FSTEP && fabsf(e->size) > 1e-3f) snprintf(size, sizeof size, "nový signál");
    else tm_fmt_size(e, size, sizeof size);
    const uint32_t have = (total < TM_EVENTS) ? total : TM_EVENTS;
    snprintf(a, sizeof a, "%lu/%lu  %c  %s  %s", (unsigned long)(have - back), (unsigned long)have,
             e->ch ? 'B' : 'A', tms_kind(e), size);
    prim_draw_text((prim_point_t){lx, 110}, a, &ui_font_mono_18, tms_color(e), PRIM_ALIGN_LEFT);
    if (clk[0]) snprintf(a, sizeof a, "%s  (před %s)", clk, age);
    else        snprintf(a, sizeof a, "před %s", age);
    prim_draw_text((prim_point_t){rx, 110}, a, &ui_font_mono_16, UI_COLOR_INK_2, PRIM_ALIGN_RIGHT);
    snprintf(a, sizeof a, "%s%s%s%s%s",
             e->blame ? "A i B naráz: reference nebo společný zdroj"
                      : (e->note & TM_NOTE_OTHER) ? "Při výpadku druhého vstupu (přeslech)" : "Jen na tomto vstupu",
             (e->note & TM_NOTE_ACTION) ? ", po zásahu" : "",
             (e->note & TM_NOTE_LOOP) ? ", skok smyčky" : "",
             (e->note & TM_NOTE_PPS) ? ", skok 1PPS" : "",
             (e->note & TM_NOTE_CAL) ? ", rekalibrace TDC" : "");
    prim_draw_text((prim_point_t){lx, 134}, a, &ui_font_sans_16, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
}

/* Svisla osa: popisky s jednotkou pro hodnoty v [lo, hi] (zakladni jednotka), vrati meze a nasobek jednotky. */
static void tms_yaxis(prim_rect_t in, double lo, double hi, const char *unit, double mul, double *alo, double *ahi)
{
    double st;
    gp_nice(lo * mul, hi * mul, alo, ahi, &st);
    const int dec = (st >= 1.0) ? 0 : (st >= 0.1) ? 1 : (st >= 0.01) ? 2 : 3;
    const double rng = (*ahi - *alo > 0.0) ? *ahi - *alo : 1.0;
    for (double v = *alo; v <= *ahi + st * 0.001; v += st) {
        const int16_t y = (int16_t)((double)in.y + (double)in.h - (v - *alo) * (double)in.h / rng + 0.5);
        const int zero = (v > -st * 0.001 && v < st * 0.001);
        prim_draw_line((prim_point_t){in.x, y}, (prim_point_t){(int16_t)(in.x + in.w), y}, 1,
                       zero ? UI_COLOR_INK_4 : screen_main_plot_grid_color());
        char lb[24];
        gp_fmt(lb, sizeof lb, v, dec);
        prim_draw_text((prim_point_t){(int16_t)(in.x - 6), (int16_t)(y + 5)}, lb, &ui_font_mono_14, UI_COLOR_INK_3,
                       PRIM_ALIGN_RIGHT);
    }
    prim_draw_text((prim_point_t){(int16_t)(in.x + 4), (int16_t)(in.y + 12)}, unit, &ui_font_mono_14,
                   UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
}

static void tms_legend(prim_rect_t in)
{
    prim_draw_text((prim_point_t){(int16_t)(in.x + in.w - 34), (int16_t)(in.y + in.h - 6)}, "A", &ui_font_mono_16,
                   UI_COLOR_ACC, PRIM_ALIGN_RIGHT);
    prim_draw_text((prim_point_t){(int16_t)(in.x + in.w - 6), (int16_t)(in.y + in.h - 6)}, "B", &ui_font_mono_16,
                   UI_COLOR_INK, PRIM_ALIGN_RIGHT);
}

/* Prehled: odchylka kmitoctu po 2 s (svisle min..max na sloupec pixelu) a znacky udalosti. */
static void tms_plot_over(const tm_event_t *sel, uint32_t total)
{
    prim_fill_rect(TMS_AREA, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    const prim_rect_t in = {(int16_t)(TMS_AREA.x + 62), (int16_t)(TMS_AREA.y + 4), (int16_t)(TMS_AREA.w - 70),
                            (int16_t)(TMS_AREA.h - 26)};
    const uint32_t nb = TMS_SPAN_BINS[s_tms_span];
    const uint32_t now = HAL_GetTick();
    uint32_t end = 1u;                                   /* nejnovejsi zobrazeny bod */
    if (sel != NULL && !s_tms_follow) {
        const uint32_t ago = (now - sel->t_ms) / TM_BIN_MS;
        if (ago >= nb - nb / 8u && ago > nb / 4u) end = ago - nb / 4u;    /* starsi udalost: do prave ctvrtiny */
    }
    float lo = 0.0f, hi = 0.0f;
    int have = 0;
    for (uint32_t k = end; k < end + nb; k++) {
        tm_bin_t b;
        if (!tmach_bin(k, &b)) continue;
        const float v[2] = {b.ya, b.yb};
        for (int c = 0; c < 2; c++) {
            if (isnan(v[c])) continue;
            if (!have) { lo = hi = v[c]; have = 1; }
            else { if (v[c] < lo) lo = v[c]; if (v[c] > hi) hi = v[c]; }
        }
    }
    if (!have) {
        prim_draw_text((prim_point_t){(int16_t)(in.x + in.w / 2), (int16_t)(in.y + in.h / 2)}, "čeká na data...",
                       &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_CENTER);
        return;
    }
    const double am = fmax(fabs((double)lo), fabs((double)hi));
    const double mul = (am >= 1e-6) ? 1e6 : (am >= 1e-9) ? 1e9 : 1e12;
    const char *unit = (am >= 1e-6) ? "ppm" : (am >= 1e-9) ? "ppb" : "ppt";
    double alo, ahi;
    tms_yaxis(in, lo, hi, unit, mul, &alo, &ahi);
    const double rng = (ahi - alo > 0.0) ? ahi - alo : 1.0;
    for (int k = 0; k <= 4; k++) {                        /* cas: vlevo nejstarsi */
        const int16_t x = (int16_t)(in.x + k * (in.w - 1) / 4);
        if (k > 0 && k < 4) prim_draw_line((prim_point_t){x, in.y}, (prim_point_t){x, (int16_t)(in.y + in.h)}, 1,
                                           screen_main_plot_grid_color());
        const uint32_t ago_s = (end - 1u + nb * (uint32_t)(4 - k) / 4u) * TM_BIN_MS / 1000u;
        char tl[16], lab[20];
        if (ago_s == 0u) snprintf(lab, sizeof lab, "teď");
        else { tm_fmt_age(ago_s, tl, sizeof tl); snprintf(lab, sizeof lab, "-%s", tl); }
        prim_draw_text((prim_point_t){x, (int16_t)(in.y + in.h + 17)}, lab, &ui_font_mono_14, UI_COLOR_INK_3,
                       (k == 0) ? PRIM_ALIGN_LEFT : (k == 4) ? PRIM_ALIGN_RIGHT : PRIM_ALIGN_CENTER);
    }
    for (int c = 0; c < 2; c++) {
        const prim_color_t col = c ? UI_COLOR_INK : UI_COLOR_ACC;
        int cx = -1, cmin = 0, cmax = 0, clast = 0, px = -1, py = 0;
        for (uint32_t i = 0; i <= nb; i++) {
            float v = NAN;
            int x = -2;
            if (i < nb) {
                tm_bin_t b;
                if (tmach_bin(end + nb - 1u - i, &b)) v = c ? b.yb : b.ya;
                x = in.x + (int)(i * (uint32_t)(in.w - 1) / (nb - 1u));
            }
            if (cx >= 0 && (x != cx || isnan(v))) {       /* uzavrit sloupec */
                if (cmax > cmin) prim_draw_line((prim_point_t){(int16_t)cx, (int16_t)cmin},
                                                (prim_point_t){(int16_t)cx, (int16_t)cmax}, 1, col);
                px = cx; py = clast; cx = -1;
            }
            if (isnan(v)) { px = -1; continue; }
            int y = (int)((double)in.y + (double)in.h - ((double)v * mul - alo) * (double)in.h / rng + 0.5);
            if (y < in.y) y = in.y;
            if (y > in.y + in.h) y = in.y + in.h;
            if (cx < 0) {
                if (px >= 0) prim_draw_line((prim_point_t){(int16_t)px, (int16_t)py},
                                            (prim_point_t){(int16_t)x, (int16_t)y}, (nb <= 300u) ? 2 : 1, col);
                cx = x; cmin = cmax = y;
            } else {
                if (y < cmin) cmin = y;
                if (y > cmax) cmax = y;
            }
            clast = y;
        }
    }
    const uint32_t ne = (total < TM_EVENTS) ? total : TM_EVENTS;
    for (uint32_t pass = 0; pass < 2u; pass++) {          /* vybrana udalost se kresli naposled */
        for (uint32_t b = 0; b < ne; b++) {
            const int is_sel = (total - 1u - b) == s_tms_no;
            if ((pass == 1u) != (is_sel != 0)) continue;
            tm_event_t e;
            if (!tmach_event(b, &e)) break;
            const double k = (double)(now - e.t_ms) / (double)TM_BIN_MS;
            if (k < (double)end - 1.5 || k > (double)(end + nb - 1u)) continue;
            double pos = (double)(end + nb - 1u) - k;
            if (pos > (double)(nb - 1u)) pos = (double)(nb - 1u);
            const int16_t x = (int16_t)(in.x + (int)(pos * (double)(in.w - 1) / (double)(nb - 1u) + 0.5));
            const prim_color_t col = tms_color(&e);
            prim_draw_line((prim_point_t){x, in.y}, (prim_point_t){x, (int16_t)(in.y + (is_sel ? in.h : 14))},
                           is_sel ? 3 : 2, col);
            if (is_sel)
                prim_draw_text((prim_point_t){(int16_t)(x + ((x > in.x + in.w - 20) ? -6 : 6)), (int16_t)(in.y + 28)},
                               e.ch ? "B" : "A", &ui_font_mono_16, col,
                               (x > in.x + in.w - 20) ? PRIM_ALIGN_RIGHT : PRIM_ALIGN_LEFT);
        }
    }
    tms_legend(in);
}

/* Lupa: faze A a B po 25 ms +-5 s kolem udalosti, vztazena ke kmitoctu pred udalosti (+ = signal opozden). */
static void tms_plot_zoom(const tm_event_t *e)
{
    prim_fill_rect(TMS_AREA, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    const prim_rect_t in = {(int16_t)(TMS_AREA.x + 62), (int16_t)(TMS_AREA.y + 4), (int16_t)(TMS_AREA.w - 70),
                            (int16_t)(TMS_AREA.h - 26)};
    if (e == NULL) {
        prim_draw_text((prim_point_t){(int16_t)(in.x + in.w / 2), (int16_t)(in.y + in.h / 2)}, "lupa potřebuje událost",
                       &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_CENTER);
        return;
    }
    const uint32_t s0 = (e->seq > 400u) ? e->seq - 400u : 0u;
    const double unit = fpga_v3_unit_ps(100u) * 1e-12;
    uint16_t org[2] = {0u, 0u};
    uint32_t n[2];
    for (uint8_t c = 0; c < 2u; c++)
        n[c] = tm_detail(seg_log_get_abs, s0, e->seq + 400u, c, unit, 400u, s_tms_x[c], 840u, &org[c]);
    float lo = 0.0f, hi = 0.0f;
    int have = 0;
    for (int c = 0; c < 2; c++) {
        for (uint32_t i = 0; i < n[c]; i++) {
            const int dseg = (int)(int16_t)((uint16_t)(org[c] + i) - e->seg_idx);
            const float v = s_tms_x[c][i];
            if (dseg < -200 || dseg > 200 || isnan(v)) continue;
            if (!have) { lo = hi = v; have = 1; }
            else { if (v < lo) lo = v; if (v > hi) hi = v; }
        }
    }
    if (!have) {
        prim_draw_text((prim_point_t){(int16_t)(in.x + in.w / 2), (int16_t)(in.y + in.h / 2)},
                       "záznam kolem události už není v paměti", &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_CENTER);
        return;
    }
    const double am = fmax(fabs((double)lo), fabs((double)hi));
    const double mul = (am >= 1e-6) ? 1e6 : (am >= 1e-8) ? 1e9 : 1e12;
    const char *unit_txt = (am >= 1e-6) ? "us" : (am >= 1e-8) ? "ns" : "ps";
    double alo, ahi;
    tms_yaxis(in, lo, hi, unit_txt, mul, &alo, &ahi);
    const double rng = (ahi - alo > 0.0) ? ahi - alo : 1.0;
    static const char *const tt[5] = {"-5 s", "-2,5 s", "0", "+2,5 s", "+5 s"};
    for (int k = 0; k <= 4; k++) {
        const int16_t x = (int16_t)(in.x + k * (in.w - 1) / 4);
        prim_draw_line((prim_point_t){x, in.y}, (prim_point_t){x, (int16_t)(in.y + in.h)}, (k == 2) ? 2 : 1,
                       (k == 2) ? tms_color(e) : screen_main_plot_grid_color());
        prim_draw_text((prim_point_t){x, (int16_t)(in.y + in.h + 17)}, tt[k], &ui_font_mono_14, UI_COLOR_INK_3,
                       (k == 0) ? PRIM_ALIGN_LEFT : (k == 4) ? PRIM_ALIGN_RIGHT : PRIM_ALIGN_CENTER);
    }
    for (int c = 0; c < 2; c++) {
        const prim_color_t col = c ? UI_COLOR_INK : UI_COLOR_ACC;
        int px = -1, py = 0;
        for (uint32_t i = 0; i < n[c]; i++) {
            const int dseg = (int)(int16_t)((uint16_t)(org[c] + i) - e->seg_idx);
            const float v = s_tms_x[c][i];
            if (dseg < -200 || dseg > 200) continue;
            if (isnan(v)) { px = -1; continue; }
            const int x = in.x + (dseg + 200) * (in.w - 1) / 400;
            int y = (int)((double)in.y + (double)in.h - ((double)v * mul - alo) * (double)in.h / rng + 0.5);
            if (y < in.y) y = in.y;
            if (y > in.y + in.h) y = in.y + in.h;
            if (px >= 0) prim_draw_line((prim_point_t){(int16_t)px, (int16_t)py},
                                        (prim_point_t){(int16_t)x, (int16_t)y}, 2, col);
            px = x; py = y;
        }
    }
    prim_draw_text((prim_point_t){(int16_t)(in.x + 40), (int16_t)(in.y + 12)}, "fáze, + = signál opožděn",
                   &ui_font_sans_14, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    tms_legend(in);
}

static void tms_buttons(void)
{
    ui_button_t b[4] = {
        {.rect = TMS_OLDER, .variant = UI_BUTTON_NORMAL, .label = "< STARŠÍ"},
        {.rect = TMS_NEWER, .variant = UI_BUTTON_NORMAL, .label = "NOVĚJŠÍ >"},
        {.rect = TMS_ZOOM,  .variant = s_tms_zoom ? UI_BUTTON_ACTIVE : UI_BUTTON_NORMAL,
         .label = s_tms_zoom ? "PŘEHLED" : "LUPA"},
        {.rect = TMS_SPAN,  .variant = UI_BUTTON_NORMAL, .label = TMS_SPAN_TXT[s_tms_span]},
    };
    for (int i = 0; i < 4; i++) {
        prim_blit(b[i].rect, screen_main_bg() + (int)b[i].rect.y * UI_DIM_SCREEN_W + b[i].rect.x,
                  UI_DIM_SCREEN_W * (int16_t)sizeof(prim_pixel_t));
        ui_button_render(&b[i]);
    }
    ui_button_t vk = {.rect = TMS_VIKL, .variant = UI_BUTTON_NORMAL, .label = "VIKLOTEST"};
    ui_button_render(&vk);
}

static void app_gpsdo_render_stroj(void)
{
    const int first = window_first(62);
    if (first) {
        view_set(62);
        s_tms_follow = 1u; s_tms_zoom = 0u;
        window_chrome("STROJ ČASU", WIN_TITLE_Y);
        ui_card_t c = {.rect = DG_CARD_FULL_A, .header_label = "Události a odchylka kmitočtu A/B"};
        ui_card_render_chrome(&c);
        tms_buttons();
    }
    tm_event_t e;
    uint32_t back = 0u, total = 0u;
    const int have = tms_selected(&e, &back, &total);
    tms_draw_info(have ? &e : NULL, back, total);
    /* graf: prehled se meni s kazdym bodem (2 s) a udalosti, lupa jen dokud se za udalosti jeste nabira */
    uint32_t key = total * 8u + s_tms_no * 8u * 1024u + s_tms_zoom * 4u + s_tms_span;
    if (!s_tms_zoom) key += (HAL_GetTick() / TM_BIN_MS) << 20;
    else if (have && HAL_GetTick() - e.t_ms < 7000u) key += (HAL_GetTick() / 500u) << 20;
    if (first || key != s_tms_key) {
        s_tms_key = key;
        if (s_tms_zoom) tms_plot_zoom(have ? &e : NULL);
        else tms_plot_over(have ? &e : NULL, total);
    }
    present_now();
}

static bool stroj_touch(int16_t x, int16_t y)
{
    const uint32_t n = tmach_event_total();
    const uint32_t have = (n < TM_EVENTS) ? n : TM_EVENTS;
    if (in_rect(x, y, TMS_OLDER)) {
        if (n) {
            if (s_tms_follow) { s_tms_follow = 0u; s_tms_no = n - 1u; }
            if (s_tms_no > n - have) s_tms_no--;
        }
    } else if (in_rect(x, y, TMS_NEWER)) {
        if (n && !s_tms_follow) {
            if (s_tms_no + 1u < n) s_tms_no++;
            if (s_tms_no + 1u >= n) s_tms_follow = 1u;
        }
    } else if (in_rect(x, y, TMS_ZOOM)) {
        s_tms_zoom ^= 1u;
    } else if (in_rect(x, y, TMS_SPAN)) {
        s_tms_span = (uint8_t)((s_tms_span + 1u) % 4u);
        s_tms_zoom = 0u;
    } else if (in_rect(x, y, TMS_VIKL)) {
        nav_push(62);
        app_gpsdo_render_viklo();
        return true;
    } else {
        return false;
    }
    prim_set_target(&s_fb); prim_reset_clip();
    tms_buttons();
    s_tms_key = 0u;
    app_gpsdo_render_stroj();
    return true;
}

/* ── Viklotest (s_view=63, STATUS #474): hybejte kabely, kazda porucha signalu hned pipne ──────────────
 * Stejny detektor jako stroj casu; pipa jen dokud je okno otevrene (`tmach_wiggle_keepalive`). */
#define VIK_RESET   ((prim_rect_t){18, 417, 200, 61})
#define VIK_AREA    ((prim_rect_t){24, 88, 752, 312})

static uint32_t s_vik_cnt[2][6], s_vik_lost[2];    /* stav pocitadel pri nulovani */
static uint32_t s_vik_ms;                          /* kdy se nulovalo */
static uint32_t s_vik_key;

static void vik_zero(void)
{
    uint8_t st[2];
    tmach_counts(s_vik_cnt, s_vik_lost, st);
    s_vik_ms = HAL_GetTick();
    s_vik_key = 0u;
}

static void vik_draw(void)
{
    uint32_t cnt[2][6], lost[2];
    uint8_t st[2];
    tmach_counts(cnt, lost, st);
    const uint32_t now = HAL_GetTick();
    tm_event_t e;
    const int have = tmach_event(0u, &e) && (int32_t)(e.t_ms - s_vik_ms) >= 0;
    const uint32_t age_s = have ? (now - e.t_ms) / 1000u : 0u;
    const int fresh = have && now - e.t_ms < 1500u;
    uint32_t key = (now - s_vik_ms) / 1000u * 131u + st[0] * 3u + st[1] * 11u + (uint32_t)fresh * 29u;
    for (int c = 0; c < 2; c++) for (int k = 1; k < 6; k++) key = key * 31u + cnt[c][k];
    key = key * 31u + lost[0] + lost[1] * 7u + tmach_event_total();
    if (key == s_vik_key) return;
    s_vik_key = key;

    prim_fill_rect(VIK_AREA, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    char a[120], size[40], age[16];
    seg_log_stat_t sg;
    seg_log_stat(&sg);
    if (!sg.ready) {
        prim_draw_text((prim_point_t){400, 200}, "Viklotest potřebuje druhý čip RAM (U3).", &ui_font_sans_18,
                       UI_COLOR_WARN, PRIM_ALIGN_CENTER);
        s_dirty = 1;
        return;
    }
    /* posledni udalost: velkym, cerstva na barevnem podkladu */
    if (fresh) prim_fill_rect_rounded((prim_rect_t){32, 94, 736, 44}, 6, tms_color(&e), PRIM_BLEND_REPLACE);
    if (have) {
        if (e.kind == TM_EV_FSTEP && fabsf(e.size) > 1e-3f) snprintf(size, sizeof size, "nový signál");
        else tm_fmt_size(&e, size, sizeof size);
        tm_fmt_age(age_s, age, sizeof age);
        snprintf(a, sizeof a, "%c  %s  %s   (před %s)", e.ch ? 'B' : 'A', tms_kind(&e), size, age);
    } else {
        snprintf(a, sizeof a, "zatím žádná porucha");
    }
    prim_draw_text((prim_point_t){400, 124}, a, &ui_font_mono_22,
                   fresh ? UI_COLOR_BG_0 : have ? tms_color(&e) : UI_COLOR_OK, PRIM_ALIGN_CENTER);

    static const char *const row[5] = {"výpadky", "ztracené hrany", "skoky fáze", "kmity fáze", "skoky kmitočtu"};
    static const uint8_t rk[5] = {TM_EV_DROP, TM_EV_CYCLE, TM_EV_STEP, TM_EV_GLITCH, TM_EV_FSTEP};
    for (int c = 0; c < 2; c++) {
        const int16_t x = (int16_t)(c ? 420 : 40);
        const char *stx = (st[c] == 0u) ? "neměří se" : (st[c] == 1u) ? "signál" : "BEZ SIGNÁLU";
        const prim_color_t scol = (st[c] == 0u) ? UI_COLOR_INK_3 : (st[c] == 1u) ? UI_COLOR_OK : UI_COLOR_BAD;
        snprintf(a, sizeof a, "%c  %s", c ? 'B' : 'A', stx);
        prim_draw_text((prim_point_t){x, 176}, a, &ui_font_mono_22, scol, PRIM_ALIGN_LEFT);
        for (int i = 0; i < 5; i++) {
            const uint32_t v = (rk[i] == TM_EV_DROP) ? lost[c] - s_vik_lost[c] : cnt[c][rk[i]] - s_vik_cnt[c][rk[i]];
            const int16_t y = (int16_t)(212 + i * 30);
            prim_draw_text((prim_point_t){x, y}, row[i], &ui_font_sans_18, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
            snprintf(a, sizeof a, "%lu", (unsigned long)v);
            prim_draw_text((prim_point_t){(int16_t)(x + 320), y}, a, &ui_font_mono_22,
                           v ? UI_COLOR_WARN : UI_COLOR_INK_3, PRIM_ALIGN_RIGHT);
        }
    }
    tm_fmt_age((now - s_vik_ms) / 1000u, age, sizeof age);
    snprintf(a, sizeof a, "počítá se %s od vynulování, pípání %s", age,
             g_sound_muted ? "je VYPNUTÉ (Nastavení)" : "zapnuté");
    prim_draw_text((prim_point_t){40, 386}, a, &ui_font_sans_16, g_sound_muted ? UI_COLOR_WARN : UI_COLOR_INK_3,
                   PRIM_ALIGN_LEFT);
    s_dirty = 1;
}

static void app_gpsdo_render_viklo(void)
{
    const int first = window_first(63);
    tmach_wiggle_keepalive();
    if (first) {
        view_set(63);
        window_chrome("VIKLOTEST", WIN_TITLE_Y);
        ui_card_t c = {.rect = DG_CARD_FULL_A, .header_label = "Hýbejte kabely a konektory: porucha signálu pípne"};
        ui_card_render_chrome(&c);
        ui_button_t rb = {.rect = VIK_RESET, .variant = UI_BUTTON_NORMAL, .label = "NULOVAT"};
        ui_button_render(&rb);
        vik_zero();
    }
    vik_draw();
    present_now();
}

static void viklo_tick(void)
{
    tmach_wiggle_keepalive();
    prim_set_target(&s_fb);
    prim_reset_clip();
    vik_draw();
}

static bool viklo_touch(int16_t x, int16_t y)
{
    if (!in_rect(x, y, VIK_RESET)) return false;
    vik_zero();
    prim_set_target(&s_fb); prim_reset_clip();
    vik_draw();
    present_now();
    return true;
}

/* ── LABORATOR (s_view=65) ── */
static void app_gpsdo_render_lab(void)
{
    window_prep();
    view_set(65);
    window_chrome("LABORATOŘ", WIN_TITLE_Y);
    list_draw(&LAB_LIST);
    present_now();
}

/* ── Vysetrovatel vlivu (s_view=64, STATUS #475) ── */
#define VLW_SEL     ((prim_rect_t){18, 417, 190, 61})
#define VLW_LEN     ((prim_rect_t){216, 417, 190, 61})
#define VLW_GO      ((prim_rect_t){414, 417, 220, 61})
#define VLW_AREA    ((prim_rect_t){24, 88, 752, 312})
#define VLW_ROW_Y(i) ((int16_t)(142 + (i) * 36))

static uint8_t     s_vlw_sel;                  /* vybrany vliv */
static uint8_t     s_vlw_nb = 32u;             /* pocet bloku: 16 / 32 / 64 */
static const char *s_vlw_msg;                  /* proc se pokus nespustil */
static uint32_t    s_vlw_key;
static uint8_t     s_vlw_running;              /* kvuli popisku START/STOP */

/* "+12,4 ± 1,8 ps" (od 10 ns v ns); bez %f. */
static void vlw_fmt(float mean, float ci, char *b, size_t n)
{
    const int ns = fabsf(mean) >= 10e-9f || ci >= 10e-9f;
    const float k = ns ? 1e11f : 1e13f;                 /* na desetiny ps, resp. setiny ns */
    const long m = lroundf(mean * k);
    const long c = lroundf(ci * k);
    const long am = (m < 0) ? -m : m;
    if (ns) snprintf(b, n, "%c%ld,%02ld ± %ld,%02ld ns", m < 0 ? '-' : '+', am / 100, am % 100, c / 100, c % 100);
    else    snprintf(b, n, "%c%ld,%ld ± %ld,%ld ps", m < 0 ? '-' : '+', am / 10, am % 10, c / 10, c % 10);
}

static void vlw_footer(void)
{
    const ui_button_t b[3] = {
        {.rect = VLW_SEL, .variant = UI_BUTTON_NORMAL, .label = "VLIV >"},
        {.rect = VLW_LEN, .variant = UI_BUTTON_NORMAL,
         .label = (s_vlw_nb == 16u) ? "43 s" : (s_vlw_nb == 64u) ? "163 s" : "83 s"},
        {.rect = VLW_GO, .variant = s_vlw_running ? UI_BUTTON_STOP : UI_BUTTON_RUN,
         .label = s_vlw_running ? "STOP" : "START"},
    };
    for (int i = 0; i < 3; i++) {
        prim_blit(b[i].rect, screen_main_bg() + (int)b[i].rect.y * UI_DIM_SCREEN_W + b[i].rect.x,
                  UI_DIM_SCREEN_W * (int16_t)sizeof(prim_pixel_t));
        ui_button_render(&b[i]);
    }
}

static void vlw_draw(void)
{
    vliv_stat_t st;
    vliv_get(&st);
    if (st.running != s_vlw_running) { s_vlw_running = st.running; vlw_footer(); s_dirty = 1; }
    vliv_res_t res[VL_FACTORS];
    uint32_t key = st.running + st.k * 3u + st.left_s * 101u + st.state * 7u + s_vlw_sel * 977u + s_vlw_nb * 13u
                   + (uint32_t)(uintptr_t)s_vlw_msg;
    for (uint8_t f = 0u; f < VL_FACTORS; f++) { vliv_result(f, &res[f]); key = key * 31u + res[f].t_ms; }
    if (key == s_vlw_key) return;
    s_vlw_key = key;

    prim_fill_rect(VLW_AREA, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_draw_text((prim_point_t){40, 110}, "vliv", &ui_font_sans_16, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    prim_draw_text((prim_point_t){522, 110}, "posun na vstupu A", &ui_font_sans_16, UI_COLOR_INK_3, PRIM_ALIGN_RIGHT);
    prim_draw_text((prim_point_t){764, 110}, "posun na vstupu B", &ui_font_sans_16, UI_COLOR_INK_3, PRIM_ALIGN_RIGHT);
    char a[96];
    for (uint8_t f = 0u; f < VL_FACTORS; f++) {
        const int16_t y = VLW_ROW_Y(f);
        if (f == s_vlw_sel)
            prim_fill_rect_rounded((prim_rect_t){30, (int16_t)(y - 24), 740, 34}, 6, UI_COLOR_BG_1, PRIM_BLEND_REPLACE);
        const uint8_t dir = (st.running && st.factor == f) ? vliv_dir_now(f) : res[f].done ? res[f].dir : vliv_dir_now(f);
        prim_draw_text((prim_point_t){40, y}, vliv_name(f, dir), &ui_font_sans_18,
                       f == s_vlw_sel ? UI_COLOR_ACC : UI_COLOR_INK, PRIM_ALIGN_LEFT);
        for (int c = 0; c < 2; c++) {
            const int16_t x = (int16_t)(c ? 764 : 522);
            prim_color_t col = UI_COLOR_INK_3;
            if (res[f].done == 0u) snprintf(a, sizeof a, "-");
            else if (res[f].done == 2u) snprintf(a, sizeof a, "bez signálu");
            else if (res[f].n[c] == 0u) snprintf(a, sizeof a, "neměřeno");
            else {
                vlw_fmt(res[f].mean[c], res[f].ci[c], a, sizeof a);
                col = (fabsf(res[f].mean[c]) > res[f].ci[c]) ? UI_COLOR_WARN : UI_COLOR_INK_2;
            }
            prim_draw_text((prim_point_t){x, y}, a, &ui_font_mono_16, col, PRIM_ALIGN_RIGHT);
        }
    }
    prim_color_t col = UI_COLOR_INK_2;
    if (st.running) {
        const char *nm = vliv_name(st.factor, vliv_dir_now(st.factor));
        if (st.k == 0xFFu) snprintf(a, sizeof a, "%s: příprava, zbývá %lu s", nm,
                                    (unsigned long)st.left_s);
        else snprintf(a, sizeof a, "%s: blok %u/%u (%s), zbývá %lu s", nm, (unsigned)st.k + 1u,
                      (unsigned)st.nb, st.state ? "s vlivem" : "bez vlivu", (unsigned long)st.left_s);
        col = UI_COLOR_ACC;
    } else if (s_vlw_msg != NULL) {
        snprintf(a, sizeof a, "%s", s_vlw_msg);
        col = UI_COLOR_WARN;
    } else {
        snprintf(a, sizeof a, "%s", "Vyberte vliv a dejte START. Během pokusu nesahejte na signály.");
    }
    prim_draw_text((prim_point_t){40, 334}, a, &ui_font_sans_18, col, PRIM_ALIGN_LEFT);
    prim_draw_text((prim_point_t){40, 362}, "Posun = o kolik se po uvedené změně opozdí signál proti referenci "
                   "(zdroj, kabel i přístroj).", &ui_font_sans_14, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    prim_draw_text((prim_point_t){40, 384}, "± je 95% interval z bloků; oranžově jen posun větší než interval.",
                   &ui_font_sans_14, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    s_dirty = 1;
}

static void app_gpsdo_render_vliv(void)
{
    const int first = window_first(64);
    if (first) {
        view_set(64);
        window_chrome("VYŠETŘOVATEL VLIVŮ", WIN_TITLE_Y);
        ui_card_t c = {.rect = DG_CARD_FULL_A, .header_label = "Stejný signál s vlivem a bez něj: posun fáze"};
        ui_card_render_chrome(&c);
        vliv_stat_t st;
        vliv_get(&st);
        s_vlw_running = st.running;
        s_vlw_msg = NULL;
        s_vlw_key = 0u;
        vlw_footer();
    }
    vlw_draw();
    present_now();
}

static bool vliv_touch(int16_t x, int16_t y)
{
    int hit = 1;
    if (in_rect(x, y, VLW_SEL)) {
        s_vlw_sel = (uint8_t)((s_vlw_sel + 1u) % VL_FACTORS);
        s_vlw_msg = NULL;
    } else if (in_rect(x, y, VLW_LEN)) {
        s_vlw_nb = (s_vlw_nb == 16u) ? 32u : (s_vlw_nb == 32u) ? 64u : 16u;
        vlw_footer();
    } else if (in_rect(x, y, VLW_GO)) {
        if (vliv_running()) {
            vliv_stop();
        } else {
            const int rc = vliv_start(s_vlw_sel, s_vlw_nb);
            s_vlw_msg = (rc == 0) ? NULL : (rc == 2) ? "Pokus potřebuje druhý čip RAM (U3)."
                        : (rc == 3) ? "Zvuk je vypnutý: pípák nelze zkoumat (Nastavení)." : "Pokus už běží.";
        }
    } else {
        hit = 0;
        for (uint8_t f = 0u; f < VL_FACTORS; f++) {
            const prim_rect_t r = {30, (int16_t)(VLW_ROW_Y(f) - 24), 740, 34};
            if (in_rect(x, y, r)) { s_vlw_sel = f; s_vlw_msg = NULL; hit = 1; }
        }
    }
    if (!hit) return false;
    prim_set_target(&s_fb);
    prim_reset_clip();
    vlw_draw();
    present_now();
    return true;
}

/* ── Jednotny dispatch s_view -> render fn ─────────────────────────────────────
 * Pouziva ho nav_back (navrat k oknu, ze ktereho bylo aktualni otevreno) i navrat
 * ze screensaveru (obnova okna, na kterem uzivatel usnul). Drive dva rozjete
 * switche — screensaverovy neznal nova okna (Benchmark/SD/Reference/Analyza/...)
 * a probuzeni v nich hodilo uzivatele na hlavni obrazovku. Fwd decl u nav_back.
 * s_view 0/8(saver)/11(splash)/13(modal) + nezname -> hlavni obrazovka (koren). */
static void render_view(uint8_t v)
{
    switch (v) {
    case 1:  app_gpsdo_render_diag();      break;
    case 2:  app_gpsdo_render_gps();       break;
    case 3:  app_gpsdo_render_health();    break;
    case 5:  app_gpsdo_render_mem();       break;
    case 6:  app_gpsdo_render_histogram(); break;
    case 7:  app_gpsdo_render_settings();  break;
    case 9:  app_gpsdo_render_trend();     break;
    case 10: app_gpsdo_render_about();     break;
    case 12: app_gpsdo_render_menu();      break;
    case 14: app_gpsdo_render_reference(); break;
    case 15: app_gpsdo_render_kalib();     break;
    case 16: app_gpsdo_render_holdover();  break;
    case 17: app_gpsdo_render_datalog();   break;
    case 18: app_gpsdo_render_alarms();    break;
    case 19: app_gpsdo_render_counter();   break;
    case 20: app_gpsdo_render_selftest();  break;
    case 21: app_gpsdo_render_commdiag();  break;
    case 22: app_gpsdo_render_cas();       break;
    case 23: app_gpsdo_render_allan();     break;
    case 24: app_gpsdo_render_anim();      break;
    case 25: app_gpsdo_render_animdemo();  break;
    case 26: app_gpsdo_render_waterfall(); break;
    case 27: app_gpsdo_render_efekty();    break;
    case 28: app_gpsdo_render_ribbon();    break;
    case 29: app_gpsdo_render_graphs();    break;
    case 30: app_gpsdo_render_hbars();     break;
    case 31: app_gpsdo_render_math();      break;
    case 32: app_gpsdo_render_survey();    break;
    case 33: app_gpsdo_render_setups();    break;
    case 34: app_gpsdo_render_meas();      break;
    case 35: app_gpsdo_render_net();       break;
    case 36: app_gpsdo_render_display();   break;
    case 37: app_gpsdo_render_sd();        break;
    case 38: app_gpsdo_render_gpsq();      break;
    case 39: app_gpsdo_render_prahy();     break;
    case 40: app_gpsdo_render_wizard();    break;
    case 41: app_gpsdo_render_analyza();   break;
    case 42: app_gpsdo_render_access();    break;
    case 59: app_gpsdo_render_netsvc();    break;
    case 60: app_gpsdo_render_netdiag();   break;
    case 43: app_gpsdo_render_membench();  break;
    case 44: app_gpsdo_render_meas_menu(); break;
    case 45: app_gpsdo_render_ti();        break;
    case 46: app_gpsdo_render_dualch();    break;
    case 47: app_gpsdo_render_devmult();   break;
    case 48: app_gpsdo_render_tools();     break;
    case 49: app_gpsdo_render_func();      break;
    case 50: app_gpsdo_render_help();      break;
    case 51: app_gpsdo_render_errlog();    break;
    case 52: app_gpsdo_render_generator(); break;
    case 53: app_gpsdo_render_gpscfg();    break;
    case 61: app_gpsdo_render_tsdelay();   break;
    case 62: app_gpsdo_render_stroj();     break;
    case 63: app_gpsdo_render_viklo();     break;
    case 64: app_gpsdo_render_vliv();      break;
    case 65: app_gpsdo_render_lab();       break;
    case 66: app_gpsdo_render_denik();     break;
    case 54: app_gpsdo_render_adret();     break;
    case 55: app_gpsdo_render_events();    break;
    case 56: app_gpsdo_render_contin();    break;
    case 57: app_gpsdo_render_autocal();   break;
    case 58: app_gpsdo_render_calwiz();    break;
    /* Modal potvrzeni restartu se po obnove ZAMERNE NEOBNOVUJE: potvrzeni
     * destruktivni akce se nema samo vynorit po udalosti, kterou uzivatel
     * nevyvolal. Vraci se tam, kam vede i tlacitko NE (`CONFIRM_NO`), takze
     * obe cesty zruseni dialogu konci stejne. */
    case 13: app_gpsdo_render_menu();      break;
    /* ⚠️ 8 (screensaver) a 11 (splash) tu chybi ZAMERNE: prvni ma vlastni cestu
     * obnovy (`app_gpsdo_touch_dead`), druhy bezi jen pri bootu. Kdo pridava
     * okno, at si overi `scripts/check_lessons.sh` — hlasi view_set() cile
     * bez `case` (audit F-0049/F-0050). */
    default: app_gpsdo_render_main();      break;
    }
}

/* Verejny obal nad `render_view()` (jinak static) — pro export vsech oken
 * (UART `screenshot all`, obsluha `g_shot_view_req` ve `freertos_task_ui.c`).
 * Nedela nic navic: `render_view` uz sam vola `window_prep()`/`present_now()`. */
int app_gpsdo_render_view_for_shot(int v)
{
    render_view((v >= 0 && v <= 255) ? (uint8_t)v : 0u);   /* F-0303: zadne tiche oriznuti na uint8_t */
    return s_view;
}

/* ── Banner „DOTYK NEDOSTUPNY" pri trvale mrtve I2C4 ──────────────────────────
 * 🔴 Kdyz na I2C4 prestanou odpovidat slave cipy, firmware s tim NEMA CO DELAT:
 * ATTINY — a pres nej napajeni LCD, podsviceni i reset dotyku a bridge — se
 * ovlada VYHRADNE po teze sbernici (`WS_REG_PORTC`), a primy GPIO reset ze
 * STM32 na panel v zapojeni NENI (overeno v gpio.c i main.h). Jedina naprava je
 * odpojeni napajeni desky i panelu.
 * ⚠️ Bez teto hlasky to pusobi, ze „displej zamrzl" — pritom kresli dal a
 * UiTask normalne bezi (overeno sondou: uptime rostl), jen na pristroj nejde
 * sahnout. Banner prekryva PATKU, protoze tlacitka jsou pri mrtvem dotyku
 * stejne k nicemu -> nic pouzitelneho neskryva.
 * Kresli VYHRADNE UiTask (jako vse ostatni v teto vrstve). */
/* ── Kratka hlaska pres patku hlavni obrazovky ───────────────────────────────
 * PROC: dlouhy stisk encoderu byl na hlavni obrazovce NO-OP. Uzivatel drzi tlacitko
 * 1 s a nestane se nic — to pusobi jako porucha encoderu, ne jako „tahle funkce
 * jeste neni". Zadani UI §5 pro nej pocita s AUTO-TRIGGEREM, jenze prah a hystereze
 * potrebuji vstupni modul (STATUS #78), takze jedine poctive chovani je to RICT.
 * ⚠️ Prekryva patku, tedy RUN/GATE/CHAN — proto jen na ~2,5 s a jen po VEDOMEM
 * dlouhem stisku. Uklid dela `app_gpsdo_tick_clock` prekreslenim okna.
 * ⚠️ AMBER (`UI_COLOR_WARN`), ne cervena: neni to porucha, jen nedostupna funkce. */
static uint32_t s_toast_until;      /* HAL_GetTick, do kdy hlaska visi; 0 = nic */

static void main_toast(const char *l1, const char *l2)
{
    prim_set_target(&s_fb);
    prim_reset_clip();
    prim_rect_t r = {0, 410, UI_DIM_SCREEN_W, (int16_t)(UI_DIM_SCREEN_H - 410)};
    prim_fill_rect(r, UI_COLOR_WARN, PRIM_BLEND_REPLACE);
    prim_draw_text((prim_point_t){UI_DIM_SCREEN_W / 2, 442}, l1,
                   &ui_font_mono_22, UI_COLOR_BG_0, PRIM_ALIGN_CENTER);
    if (l2)
        prim_draw_text((prim_point_t){UI_DIM_SCREEN_W / 2, 468}, l2,
                       &ui_font_sans_18, UI_COLOR_BG_0, PRIM_ALIGN_CENTER);
    s_toast_until = HAL_GetTick() + 2500u;
    present_now();
}

void app_gpsdo_touch_dead(int dead)
{
    static int s_banner = 0;
    prim_set_target(&s_fb);
    prim_reset_clip();
    if (dead) {
        prim_rect_t r = {0, 410, UI_DIM_SCREEN_W, (int16_t)(UI_DIM_SCREEN_H - 410)};
        prim_fill_rect(r, UI_COLOR_BAD, PRIM_BLEND_REPLACE);
        prim_draw_text((prim_point_t){UI_DIM_SCREEN_W / 2, 442},
                       "DOTYK NEDOSTUPNÝ  (I2C4 neodpovídá)",
                       &ui_font_mono_22, UI_COLOR_BG_0, PRIM_ALIGN_CENTER);
        prim_draw_text((prim_point_t){UI_DIM_SCREEN_W / 2, 468},
                       "pomůže jen odpojení napájení desky i panelu",
                       &ui_font_sans_18, UI_COLOR_BG_0, PRIM_ALIGN_CENTER);
        s_banner = 1;
        present_now();
        return;
    }
    if (!s_banner) return;
    s_banner = 0;                      /* sbernice ozila -> uklid po banneru */
    if (s_view == 8) {                 /* ve sporici: cerne pozadi + hodiny znovu */
        prim_fill_rect((prim_rect_t){0, 0, UI_DIM_SCREEN_W, UI_DIM_SCREEN_H},
                       PRIM_RGB(0, 0, 0), PRIM_BLEND_REPLACE);
        s_saver_hms[0] = '\0';
        s_saver_rect = (prim_rect_t){0, 0, 0, 0};
        saver_draw();
        present_now();
    } else {
        render_view(s_view);
    }
}

void app_gpsdo_clear(void)
{
    window_prep();
    view_set(0);
    prim_fill_rect((prim_rect_t){0, 0, UI_DIM_SCREEN_W, UI_DIM_SCREEN_H},
                   UI_COLOR_BG_0, PRIM_BLEND_REPLACE);
    present_now();
}



/* ════════════════════════════════════════════════════════════════════════
 * FUNKCE MERENI (zadani UI §7) — s_view=49
 *
 * 🔴 ARCHITEKTURA: zadani §4 chce JEDNU hlavni obrazovku PARAMETRIZOVANOU
 * zvolenou funkci, ne okno na funkci. Menu FUNKCE tedy jen prepne, co se meri,
 * a vrati se na hlavni obrazovku. Duvod, proc ne okno na funkci: 13 kopii
 * layoutu se pri prvni zmene rozejde — projekt to zazil u KLASICKEHO rozlozeni,
 * ktere je dnes zamrzla vetev bez easingu.
 *
 * ⚠️ Funkce BEZ zdroje dat se ukazuji SEDE a s duvodem, ne skryte a ne s
 * prazdnou hodnotou: u merici pristroje je prazdna hodnota k nerozeznani od
 * poruchy mereni. Seznam tim zaroven slouzi jako zivy prehled zavislosti.
 *
 * ⚠️ FREKVENCE/PERIODA = `st.mode` (jeden bit v `g_ui_cfg`, cte ho i SCPI/IPC). Rozsirene funkce (v0.44.5, SM_FX_TI..)
 * se ukladaji zvlast v syscfg (`gen_valid` bity 4:2, screen_main_restore_fx); `st.mode` je pro ne 0, takze SCPI
 * `SENS:FUNC?` hlasi FREQ. */
typedef struct { const char *name; int8_t mode; int8_t chan; const char *why; } meas_func_t;

/* `mode` >= 0 -> dostupna: (mode 0 FREKVENCE / 1 PERIODA, chan 0 A / 1 B) jde do `screen_main_set_func`, tedy do
 * `st.mode` + `st.chan` a `g_ui_cfg` (kazde po jednom bitu -- zadne rozsireni persistence netreba).
 * `mode` < 0  -> zatim nedostupna, `why` rekne PROC (max. ~44 znaku, vejde se do radku 368 px).
 * Od 2026-10-18 jsou odemcene Frekvence B / Perioda B: FPGA FW >= 0x0400 meri oba kanaly (dva TDC) a vyber kanalu
 * existuje (CHAN v patce, `fpga_freq_cfg_sync`), takze "B" je presne FREQ/PERIOD + CHAN B. Limity -> docs/FUNKCE.md. */
/* v0.44.5: odemcene Interval A-B, Faze A-B, Pomer A/B, Totalizace A, Sirka pulzu A, Strida A (SM_FX_*, screen_main.h);
 * `chan` -1 = kanal se nemeni. Sirka pulzu a strida B: FPGA umi na vstup B privest jen INVERTOVANY pin A (SET_CONFIG 0x09),
 * obracene ne. ⚠️ Sirka pulzu A / Strida A prepnou vstup B na invertovany A -- kanal B mezitim svuj signal nemeri. */
#define FUNC_N 12
static const meas_func_t FUNC_ITEMS[FUNC_N] = {
    { "Frekvence A",         SM_FX_FREQ,  0, NULL },
    { "Perioda A",           SM_FX_PER,   0, NULL },
    { "Frekvence B",         SM_FX_FREQ,  1, NULL },
    { "Perioda B",           SM_FX_PER,   1, NULL },
    { "Časový interval A-B", SM_FX_TI,   -1, NULL },
    { "Fáze A-B",            SM_FX_PHASE,-1, NULL },
    { "Poměr A/B",           SM_FX_RATIO,-1, NULL },
    { "Totalizace A",        SM_FX_TOTAL,-1, NULL },
    { "Šířka pulzu A",       SM_FX_PW,   -1, NULL },
    { "Šířka pulzu B",      -1, 0, "FPGA invertuje jen pin A na vstup B" },
    { "Střída A",            SM_FX_DUTY, -1, NULL },
    { "Střída B",           -1, 0, "FPGA invertuje jen pin A na vstup B" },
};
/* 2 sloupce x 6 radku, 56 px. ⚠️ 56 px je POD dotykovym minimem 60 px (7 mm) —
 * jenze 12 polozek jinak nejde zobrazit bez rolovani, a rolovani jsme zamitli
 * (dotyk sam nema drag ani fling). Az funkce ubudou/pribudou, prepocitat. */
#define FUNC_ROW_H 56
static prim_rect_t func_rect(int i)
{
    int col = i / 6, row = i % 6;
    return (prim_rect_t){ (int16_t)(18 + col * 386), (int16_t)(62 + row * (FUNC_ROW_H + 4)),
                          368, FUNC_ROW_H };
}

static void func_item_draw(int i, int focused)
{
    const meas_func_t *f = &FUNC_ITEMS[i];
    int avail = (f->mode >= 0);
    int cur   = avail && (screen_main_mode() == f->mode) && (f->chan < 0 || screen_main_chan() == f->chan);
    prim_rect_t r = func_rect(i);
    prim_fill_rect_rounded(r, UI_DIM_BUTTON_RADIUS,
                           focused ? UI_COLOR_BG_1 : UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_stroke_rect_rounded(r, UI_DIM_BUTTON_RADIUS, focused ? 3 : 1,
                             focused ? UI_COLOR_ACC : UI_COLOR_LINE);
    prim_color_t ink = !avail ? UI_COLOR_INK_4 : (cur ? UI_COLOR_ACC : UI_COLOR_INK);
    prim_draw_text((prim_point_t){(int16_t)(r.x + 16), (int16_t)(r.y + 24)},
                   f->name, &ui_font_sans_18, ink, PRIM_ALIGN_LEFT);
    if (!avail) {
        char b[48];
        snprintf(b, sizeof b, "<- %s", f->why);
        prim_draw_text((prim_point_t){(int16_t)(r.x + 16), (int16_t)(r.y + 46)},
                       b, &ui_font_sans_14, UI_COLOR_INK_5, PRIM_ALIGN_LEFT);
    } else if (cur) {
        prim_draw_text((prim_point_t){(int16_t)(r.x + r.w - 16), (int16_t)(r.y + 24)},
                       "AKTIVNÍ", &ui_font_sans_14, UI_COLOR_ACC, PRIM_ALIGN_RIGHT);
    }
}

void app_gpsdo_render_func(void)
{
    window_prep();
    view_set(49);
    window_chrome("FUNKCE MĚŘENÍ", WIN_TITLE_Y);
    int show = encoder_seen();
    for (int i = 0; i < FUNC_N; i++) func_item_draw(i, show && i == s_focus);
    prim_draw_text((prim_point_t){18, 462},
                   "Šedé položky čekají na hardware nebo protokol; viz důvod u každé.",
                   &ui_font_sans_14, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
    present_now();
}

/* Vybere funkci. Nedostupna se ignoruje (polozka je seda, ale tap ji trefi). */
static bool func_select(int i)
{
    if (i < 0 || i >= FUNC_N || FUNC_ITEMS[i].mode < 0) return false;
    screen_main_set_func(FUNC_ITEMS[i].mode, FUNC_ITEMS[i].chan);
    app_gpsdo_render_main();      /* zadani §4: funkce se meri na HLAVNI obrazovce */
    return true;
}


/* ════════════════════════════════════════════════════════════════════════
 * KONTEXTOVA NAPOVEDA (zadani UI §13) — s_view=50
 *
 * Zadani: „U tohoto pristroje je to dulezitejsi nez u bezneho merace, protoze
 * nekolik nastaveni ma NEINTUITIVNI dopad." Texty jsou prevzate ze §13.
 *
 * 🔴 RESI ROZPOR V ZADANI: §5 rika „dlouhy stisk = zpet vsude krome hlavni
 * obrazovky", §13 rika „dlouhy stisk na polozce menu = napoveda". V menu by tedy
 * znamenal oboji. Reseno polozkou/tlacitkem `? NAPOVEDA`, takze dlouhy stisk
 * zustava jednoznacne „zpet" — a zaroven je napoveda dostupna i SAMOTNYM
 * dotykem (pozadavek na dve uplne ovladaci cesty).
 *
 * ⚠️ Radky jsou zalomene RUCNE. Runtime zalamovac by musel merit sirku textu
 * pri kazdem vykresleni; tady je text staticky, takze se to nevyplati.
 * ⚠️ `sans_16` ma PLNY charset (diakritika) — nehrozi tise preskoceny glyf. */
typedef struct { const char *title; const char *line[5]; } help_topic_t;

#define HELP_N 7
static const help_topic_t HELP_ITEMS[HELP_N] = {
  { "Cesta ÷10", {
      "Nad 200 MHz nutná.",
      "TI a fáze v tomto režimu NEFUNGUJÍ - vidíš jen",
      "každou desátou hranu.",
      "Práh ztrácí význam.", NULL } },
  { "Hystereze", {
      "Potlačuje šum na hraně.",
      "Pro měření časového intervalu drž na MINIMU -",
      "posouvá trigger point o polovinu své hodnoty.", NULL, NULL } },
  { "Regrese", {
      "Počítá JEDNU hodnotu z mnoha časových známek",
      "metodou nejmenších čtverců. Přidá 3 a víc číslic",
      "rozlišení. Běží ve FPGA, gap-free.",
      "NENÍ totéž jako statistika: ta počítá průměr",
      "a rozptyl z mnoha HOTOVÝCH výsledků." } },
  { "Reference TDC", {
      "100 MHz má o 20 dB nižší násobení fázového šumu",
      "než 10 MHz.",
      "Vždy jen JEDNA aktivní - jsou koherentní a jejich",
      "současný provoz by vyrobil chybu, která se",
      "neprůměruje." } },
  { "Kalibrace binů", {
      "Zpoždění hradel roste s teplotou o 20–30 %.",
      "Kalibrace proto musí být PRŮBĚŽNÁ, ne jednorázová.",
      "Kompenzuje se podle TMP117.", NULL, NULL } },
  { "Offset A↔B", {
      "Rozdíl zpoždění kanálů. Kalibruje se přes vnitřní",
      "relé, které pustí do obou vstupů společný signál.",
      "Za studená naměřený offset po zahřátí NEPLATÍ -",
      "proto je průvodce zamčený, dokud se teplota",
      "neustálí pod 0,1 °C/min." } },
  { "Podlaha přístroje", {
      "Hranice, pod kterou měříš vlastní čítač, ne",
      "oscilátor. Změřená kalibračním relé (stejný signál",
      "do obou kanálů).",
      "Bez ní nevíš, jestli v ADEV vidíš oscilátor,",
      "nebo sám sebe." } },
};

static int8_t s_help_topic = -1;    /* -1 = seznam temat, jinak index tematu */

static prim_rect_t help_rect(int i)
{
    int col = i / 4, row = i % 4;
    return (prim_rect_t){ (int16_t)(18 + col * 386), (int16_t)(70 + row * 84), 368, 74 };
}

static void help_item_draw(int i, int focused)
{
    prim_rect_t r = help_rect(i);
    prim_fill_rect_rounded(r, UI_DIM_BUTTON_RADIUS,
                           focused ? UI_COLOR_BG_1 : UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_stroke_rect_rounded(r, UI_DIM_BUTTON_RADIUS, focused ? 3 : 1,
                             focused ? UI_COLOR_ACC : UI_COLOR_LINE);
    prim_draw_text((prim_point_t){(int16_t)(r.x + 18), (int16_t)(r.y + 46)},
                   HELP_ITEMS[i].title, &ui_font_sans_18,
                   focused ? UI_COLOR_ACC : UI_COLOR_INK, PRIM_ALIGN_LEFT);
}

void app_gpsdo_render_help(void)
{
    window_prep();
    view_set(50);
    if (s_help_topic < 0) {
        window_chrome("NÁPOVĚDA", WIN_TITLE_Y);
        int show = encoder_seen();
        for (int i = 0; i < HELP_N; i++) help_item_draw(i, show && i == s_focus);
        prim_draw_text((prim_point_t){18, 462},
                       "Výběr témá. Zpět dlouhým stiskem encoderu nebo tlačítkem ZPĚT.",
                       &ui_font_sans_14, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
    } else {
        const help_topic_t *t = &HELP_ITEMS[s_help_topic];
        window_chrome(t->title, WIN_TITLE_Y);
        prim_rect_t card = {18, 70, 764, 300};
        prim_fill_rect_rounded(card, UI_DIM_CARD_RADIUS, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        int16_t y = 116;
        for (int i = 0; i < 5 && t->line[i]; i++) {
            prim_draw_text((prim_point_t){44, y}, t->line[i], &ui_font_sans_18,
                           UI_COLOR_INK, PRIM_ALIGN_LEFT);
            y = (int16_t)(y + 34);
        }
    }
    present_now();
}

/* ════════════════════════════════════════════════════════════════════════
 * VAROVNE PREKRYVY (zadani UI §12)
 *
 * Pruh pres celou sirku pod hlavickou, nad JAKOUKOLI obrazovkou. Ukazuje
 * NEJVYSSI aktivni varovani + pocet dalsich; barva dle zavaznosti.
 *
 * ⚠️ Zarazena jsou JEN varovani, ktera maji dnes REALNY ZDROJ DAT. Zbytek ze
 * zadani (`RAIL -5 V`, `KALIBRACE NEPLATI`, `FIFO PRETEKA`, `PRAH BEZ VYZNAMU`)
 * potrebuje vstupni modul, hash bitstreamu nebo protokol v3 — kreslit je s
 * vymyslenym zdrojem by bylo horsi nez je nekreslit vubec.
 *
 * ⚠️ GEOMETRIE JE NA DORAZ: zona odectu je 110 px a `mono_75` ma 75 px, takze
 * po 30px pruhu zbyva 80 px (5 px rezerva). Pruh proto NESMI byt vyssi.
 *
 * ⚠️ Pruh se kresli KAZDY tik (levne: fill + text), aby ho neprekryl zivy
 * redraw okna pod nim. Kdyz varovani zmizi, obrazovka se prekresli cela —
 * jinak by pod pruhem zustala dira. */
/* 🔴 POZICE: pruh lezi v PASU NEJISTOTY pod velkym cislem, NE pod hlavickou.
 * Puvodne byl na `UI_DIM_HEADER_H` (56) — jenze tam ma hlavni obrazovka TITULNI
 * RADEK (`SCR_MAIN_TITLE_Y`, clear 58..86) a pruh ho prekryval; navic se ty dve
 * vrstvy prebijely, protoze titulek/cislo se kresli 20x/s a pruh jen 2x/s.
 * Pas nejistoty je naopak JEDINY vlastnik svych pixelu -> zadna kolize. */
#define WARN_BAR_Y   SCR_MAIN_WARN_Y
#define WARN_BAR_H   SCR_MAIN_WARN_H

typedef struct { uint8_t prio; const char *text; } warn_t;

/* Aktualni RF uroven v dBm (jeden AD8307; 0 dBm = strop pouzitelneho vstupu).
 * 🔴 2026-10-02: AD8307 na teto desce neni (RF_LEVEL_HW_PRESENT, calib.h) —
 * funkce trvale vraci sentinel „nevim" (AIN1 je VBUS, ne AD8307 vystup). */
static float warn_rf_dbm(void)
{
    if (!RF_LEVEL_HW_PRESENT || !g_sensors[SENS_ADS1].valid) return -99.0f;
    float dbm;
    /* F-0165: jediny prevod; „nevim" = -99 stejne jako neplatny senzor (zadne
     * varovani o pretizeni), ne tise dosazenych 25 mV/dB. */
    return mp_ad8307_dbm(g_sensors[SENS_ADS1].last, g_calib.ad8307_slope_mv_db,
                         g_calib.ad8307_intercept_dbm, &dbm) ? dbm : -99.0f;
}

/* Napajeci vetve mimo +-10 % (+3V3 na AIN2, +5V na AIN3 — obe uz prepoctene).
 * 🔴 2026-10-02: AIN2 meze PRESKALOVANY z 12V na +3V3 (10800-13200 -> 2970-3630
 * mV) - overeno netlistem FPGA_Module_2_1, AIN2 je R55=10k/R56=10k delic
 * +3V3 vetve, ne 12V delic (ten komentar byl zastaraly, viz calib.c). Promenna
 * `v12` je ponechana jako historicky nazev (viz calib.h), fyzicky meri +3V3. */
static int warn_rail_bad(void)
{
    const sensor_stat_t *v12 = &g_sensors[SENS_ADS2], *v5 = &g_sensors[SENS_ADS3];
    if (v12->valid && (v12->last < 2970.0f || v12->last > 3630.0f)) return 1;
    if (v5->valid  && (v5->last  <  4500.0f || v5->last  >  5500.0f)) return 1;
    return 0;
}

/* Nejvyssi aktivni varovani (nizsi `prio` = zavaznejsi). Vraci 0 = zadne. */
static uint8_t warn_eval(const char **txt, int *count)
{
    static const char *T_RAIL = "NAPÁJENÍ MIMO ROZSAH  - odečet neplatný";
    static const char *T_REF  = "ZTRÁTA REFERENCE  - měření neplatné";
    static const char *T_ST   = "SELFTEST FAIL  - viz Nástroje > Selftest";
    static const char *T_SIG  = "BEZ SIGNÁLU  - odečet je sum";
    static const char *T_OVL  = "PŘETÍŽENÍ VSTUPU  - zvyš útlum";
    static const char *T_OCXO = "OCXO MIMO TEPLOTNÍ PÁSMO";
    static const char *T_WARM = "TEPLOTA NEUSTÁLENÁ  - OCXO se zahřívá, přesnost snížena";
    static const char *T_BAT  = "ZÁLOŽNÍ BATERIE SLABÁ  - hrozi ztráta času a nastavení";
    /* v0.45.47 (STATUS #406): signal ~0,15-8 Hz od n x 10 MHz / 10 MHz/n -> chyba okna 130-220 ps misto ~20 (#403) */
    static const char *T_BEAT = "ZÁZNĚJ S REFERENCÍ 10 MHz  - přesnost okna snížena";
    /* v0.45.48 (STATUS #409): koncovy bin TDC >= 200 ps (hrany za koncem retezu) = sirsi nez nejsirsi bezny bin. Drive
     * nesel pruh zavest: uroven podle rezervy tapu by u modulu Tang Nano II svitila trvale (L-0328). */
    static const char *T_TDC  = "ŘETĚZEC TDC KRÁTKÝ  - přesnost okna snížena";

    /* ⚠️ Kapacita MUSI pokryt kazde `if` nize. Do 2026-09-06 tu bylo `w[8]` pri
     * osmi podminkach, tedy PRESNE na doraz — devate `if` by tise pretekalo
     * pole na stacku a nic by na to neupozornilo (podminky se scitaji az za
     * behu, takze `_Static_assert` to neuhlida). Rezerva je levnejsi nez pravidlo,
     * na ktere si nekdo vzpomene. */
    #define WARN_MAX 12
    warn_t w[WARN_MAX];
    int n = 0;
    #define WARN_ADD(p, t) do { if (n < WARN_MAX) { w[n].prio = (p); w[n].text = (t); n++; } } while (0)
    /* 1-2 = kriticke (mereni neplatne), 3+ = informativni. */
    if (warn_rail_bad())                     WARN_ADD(1, T_RAIL);
    if (g_si5356_ok && (g_si5356_status & (SI5356_LOS_CLKIN | SI5356_PLL_LOL)))
                                             WARN_ADD(2, T_REF);
    if (g_selftest_res == 2)                 WARN_ADD(3, T_ST);
    if (g_freq_stale)                        WARN_ADD(4, T_SIG);
    if (warn_rf_dbm() > 0.0f)                WARN_ADD(5, T_OVL);
    if (g_mon_ocxo_bad)                      WARN_ADD(6, T_OCXO);
    { float sl; if (!warmup_ready(&sl))      WARN_ADD(7, T_WARM); }
    if (g_mon_vbat_bad)                      WARN_ADD(8, T_BAT);
    { double f[2], b[2]; int32_t r[2]; if (!g_freq_stale && fpga_freq_beat(f, b, r)) WARN_ADD(9, T_BEAT); }
    { fpga_tdc_rez_t rz;
      if (fpga_tdc_rez_get(&rz) && (rz.lvl[0] >= FPGA_TDC_REZ_KRIT || rz.lvl[1] >= FPGA_TDC_REZ_KRIT)) WARN_ADD(10, T_TDC); }

    #undef WARN_ADD
    #undef WARN_MAX

    if (n == 0) { *txt = NULL; *count = 0; return 0; }
    int best = 0;
    for (int i = 1; i < n; i++) if (w[i].prio < w[best].prio) best = i;
    *txt = w[best].text; *count = n;
    return w[best].prio;
}

/* Vodorovny presah pruhu pres text — „mirny", aby to byla pilulka kolem textu,
 * ne pas pres celou obrazovku. */
#define WARN_PAD_X 18

static void warn_draw(uint8_t prio, const char *txt, int count)
{
    char b[80];
    if (count > 1) snprintf(b, sizeof b, "%s   (+%d další)", txt, count - 1);
    else           snprintf(b, sizeof b, "%s", txt);

    /* 🔴 ZADNY clear pozadim. Pruh lezi PRES grafiku (horni okraj mrizky), takze
     * blit pozadi by pod pilulkou vyriznul diru do Allanovy karty. Kresli se jako
     * posledni pred flipem (`app_gpsdo_flush`), takze prekryje, co je pod nim.
     * ⚠️ Vypln pilulky je REPLACE fill = DMA2D cesta, takze `mark_dirty` udela ona
     * a copy-forward pres tri buffery je pokryty; AA rohy lezi uvnitr ni.
     * ⚠️ Zmena textu/zavaznosti meni SIRKU -> `app_gpsdo_tick_warn` pak nejdriv
     * prekresli cele okno, jinak by zbyly okraje sirsi predchozi pilulky. */
    int16_t tw = prim_text_width(b, &ui_font_sans_18);
    int16_t w  = (int16_t)(tw + 2 * WARN_PAD_X);
    if (w > UI_DIM_SCREEN_W - 8) w = (int16_t)(UI_DIM_SCREEN_W - 8);
    prim_rect_t bar = { (int16_t)((UI_DIM_SCREEN_W - w) / 2), (int16_t)(WARN_BAR_Y + 1),
                        w, (int16_t)(WARN_BAR_H - 2) };
    prim_fill_rect_rounded(bar, UI_DIM_PILL_RADIUS,
                           (prio <= 2) ? UI_COLOR_BAD : UI_COLOR_WARN, PRIM_BLEND_REPLACE);
    prim_draw_text((prim_point_t){(int16_t)(UI_DIM_SCREEN_W / 2), (int16_t)(WARN_BAR_Y + 22)},
                   b, &ui_font_sans_18, UI_COLOR_BG_0, PRIM_ALIGN_CENTER);
}

/* Aktivni varovani pro UART `status` — aby se logika dala overit BEZ pohledu
 * na displej (a bez sondy, ktera by zabila I2C4). */
uint8_t app_gpsdo_warn_active(const char **txt, int *count)
{
    const char *t; int c;
    uint8_t p = warn_eval(&t, &c);
    if (txt)   *txt   = t;
    if (count) *count = c;
    return p;
}

/* Volat ~2x/s z `app_gpsdo_tick`. Vraci 1 = neco se prekreslilo. */
int app_gpsdo_tick_warn(void)
{
    static uint8_t s_prev_prio;
    static const char *s_prev_txt;
    static int s_prev_cnt;

    /* Prekryv zije JEN na hlavni obrazovce (viz `app_gpsdo_flush`). Jinde se
     * nekresli, takze neni ani co obnovovat. */
    if (s_view != 0) { s_prev_prio = 0; return 0; }

    const char *txt; int cnt;
    uint8_t p = warn_eval(&txt, &cnt);

    if (p == 0) {
        if (s_prev_prio == 0) return 0;
        /* Varovani zmizelo -> obnovit, co bylo pod pruhem. Cely re-render okna je
         * hruby, ale spolehlivy a stava se vzacne. */
        s_prev_prio = 0; s_prev_txt = NULL; s_prev_cnt = 0;
        render_view((uint8_t)s_view);
        return 1;
    }
    /* ⚠️ Samotne kresleni dela `app_gpsdo_flush()` TESNE PRED FLIPEM — jinak by
     * pruh prekreslil cokoli, co se kresli castěji (velke cislo 20x/s). */
    int changed = (p != s_prev_prio || txt != s_prev_txt || cnt != s_prev_cnt);
    s_prev_prio = p; s_prev_txt = txt; s_prev_cnt = cnt;
    /* ⚠️ Jina sirka pilulky -> nejdriv obnovit grafiku pod ni (pruh uz necisti). */
    if (changed) render_view((uint8_t)s_view);
    return 1;
}

void app_gpsdo_tick(void)
{
    survey_accumulate();   /* self-survey (#53) bezi na pozadi i mimo okno */
    g_vbat_fast = (s_view == 15 || s_view == 40) ? 1u : 0u;   /* VBAT 1x/s jen dokud je otevrena Kalibrace/pruvodce (STATUS #322) */
    {   /* v0.45.20 (STATUS #382, t390): oba kanaly jen kdyz je UI potrebuje (okno DVOJKANAL, funkce A-B);
         * jinak FPGA s CAPS bit25 nemereny kanal vypne -- jeho retez TDC jinak zvysuje sum znacek mereneho kanalu. */
        const int fx = screen_main_mode();
        const int vl = vliv_dual_override();   /* pokus vysetrovatele ma prednost */
        fpga_freq_dual_req(vl >= 0 ? (uint8_t)vl : (uint8_t)(s_view == 46 || s_view == 55 || s_view == 58 || g_dual_web || fx == SM_FX_TI || fx == SM_FX_PHASE || fx == SM_FX_RATIO ||
                                     fx == SM_FX_PW || fx == SM_FX_DUTY || xcov_app_enabled()));   /* #460: krizova kovariance */
        /* v0.45.23: okno UDALOSTI drzi parovani FPGA jen dokud je otevrene; po odchodu se vrati podle funkce hlavni obrazovky */
        if (s_ev_win && s_view != 55) { s_ev_win = 0u; fpga_freq_ev_pair_req(ev_pair_for_fx()); }
        /* v0.45.27: PRUVODCE KALIBRACE drzi parovani FPGA jen dokud je otevreny */
        if (s_wz_pair && s_view != 58) { s_wz_pair = 0u; fpga_freq_ev_pair_req(ev_pair_for_fx()); }
    }
    if (s_view == 1) app_gpsdo_render_diag();     /* live refresh of diagnostics */
    else if (s_view == 2) app_gpsdo_render_gps();     /* live refresh of GPS/GNSS okna */
    else if (s_view == 3) app_gpsdo_render_health();  /* live refresh of system health */
    else if (s_view == 5) app_gpsdo_render_mem();     /* live refresh (RTOS heap) okna PAMET */
    else if (s_view == 6) app_gpsdo_render_histogram(); /* live/snapshot histogram mereni */
    else if (s_view == 23) app_gpsdo_render_allan();  /* fullscreen Allan graf (zivy) */
    else if (s_view == 45) app_gpsdo_render_ti();     /* GPSDO TIE + stav smycky (zivy) */
    else if (s_view == 64) app_gpsdo_render_vliv();
    else if (s_view == 62) app_gpsdo_render_stroj();  /* Stroj casu (zivy) */
    else if (s_view == 8) saver_draw();               /* screensaver hodiny (1x/s dle RTC) */
    else if (s_view == 9) app_gpsdo_render_trend();   /* fullscreen trend (zivy) */
    else if (s_view == 10) app_gpsdo_render_about();  /* O pristroji (uptime tick) */
    else if (s_view == 14) app_gpsdo_render_reference(); /* Reference (zivy Si5356 lock) */
    else if (s_view == 16) app_gpsdo_render_holdover();  /* Holdover (zivy stav) */
    else if (s_view == 17) app_gpsdo_render_datalog();   /* Datalog (zivy pocet zaznamu) */
    else if (s_view == 18) app_gpsdo_render_alarms();    /* Alarmy (zivy mute + pocitadla) */
    else if (s_view == 39) app_gpsdo_render_prahy();     /* Prahy (zive hodnoty + stav podminek) */
    else if (s_view == 40) app_gpsdo_render_wizard();    /* Pruvodce kalibraci (zive merena hodnota) */
    else if (s_view == 41) app_gpsdo_render_analyza();   /* Analyza (zivy rozpocet nejistoty) */
    else if (s_view == 19) app_gpsdo_render_counter();   /* Citac (zivy detail mereni FPGA) */
    else if (s_view == 35) app_gpsdo_render_net();       /* Sit (zivy link + IP z DHCP, F5) */
    else if (s_view == 59) app_gpsdo_render_netsvc();    /* Sitove sluzby (zivy stav) */
    else if (s_view == 60) app_gpsdo_render_netdiag();   /* Sit diagnostika (zive PHY/lwIP, v1.5.0) */
    else if (s_view == 21) app_gpsdo_render_commdiag();  /* Komunikace: blokove schema (zive) */
    else if (s_view == 22) app_gpsdo_render_cas();       /* Cas / zona (zivy UTC + lokalni) */
    else if (s_view == 26) waterfall_tick();             /* Spektrogram Δf (novy sloupec) */
    else if (s_view == 28) app_gpsdo_render_ribbon();    /* Status ribbon demo (zive LED) */
    else if (s_view == 29) app_gpsdo_render_graphs();    /* Grafy: casovy prubeh senzoru (#31) */
    else if (s_view == 30) app_gpsdo_render_hbars();     /* Prehled kanalu: horizontalni bargrafy */
    else if (s_view == 31) app_gpsdo_render_math();      /* Math/limity (zive X/Y/verdikt) */
    else if (s_view == 32) app_gpsdo_render_survey();    /* Self-survey (zive prumerovani polohy) */
    else if (s_view == 37) app_gpsdo_render_sd();        /* SD karta (zivy stav + vysledek akce) */
    else if (s_view == 34) app_gpsdo_render_meas();      /* MERENI: perioda/jednotky/statistika/TFOM (#67) */
    else if (s_view == 43) app_gpsdo_render_membench();  /* PAMETI: prubeh a vysledky benchmarku */
    else if (s_view == 46) app_gpsdo_render_dualch();    /* Dvojkanal A + B + RF (zive) */
    else if (s_view == 47) app_gpsdo_render_devmult();   /* Odchylka x N (zive df) */
    else if (s_view == 54) app_gpsdo_render_adret();     /* ADRET: faze normalu (zive, 1 vzorek/s) */
    else if (s_view == 55) app_gpsdo_render_events();    /* UDALOSTI: interval A-B / sirka pulzu / zpozdeni (zive) */
    else if (s_view == 56) app_gpsdo_render_contin();    /* SPOJITE: totalizace + prijem bez mrtve doby (zive) */
    else if (s_view == 57) app_gpsdo_render_autocal();   /* AUTOKALIBRACE: samokontrola zive, prubeh kalibrace TDC */
    else if (s_view == 58) app_gpsdo_render_calwiz();    /* PRUVODCE KALIBRACE: prubeh kroku (zive) */
    else if (s_view == 66) app_gpsdo_render_denik();     /* DENIK KALIBRACI: novy zaznam, stav zalohy */
    else if (s_view == 52) gen_tick();                   /* Generator: stav zapisu do Si5356 */
    /* ⚠️ Varovny pruh AZ NA KONCI ticku, aby lezel NAD tim, co prave
     * prekreslila okna vyse — pri plnem re-renderu by ho jinak chrome smazal. */
    if (app_gpsdo_tick_warn()) s_dirty = 1;
}

/* Hodinovy tik (~kazdych 100 ms): na hlavni obrazovce prekresli cas/datum z GPS
 * a (pri zmene sat/fix) horni listu (GNSS lock + pocet druzic). */
void app_gpsdo_tick_clock(uint32_t ms_since_boot)
{
    /* Uklid kratke hlasky z `main_toast` (dlouhy stisk encoderu). Prekresli okno,
     * takze se vrati i patka, kterou hlaska prekryvala. */
    if (s_toast_until != 0u && (int32_t)(ms_since_boot - s_toast_until) >= 0) {
        s_toast_until = 0u;
        render_view(s_view);
    }

    /* ⚠️ Dalkovy SET (SCPI `SENS:FREQ:GATE/CHAN`, `INIT`/`ABOR`) se aplikuje TADY,
     * protoze stav mereni vlastni UiTask (SCPI bezi v UartTasku a smi zapsat jen
     * pozadavek). Musi to byt PRED `s_view` guardem: prikaz smi prijit i kdyz je
     * uzivatel v jinem okne — jinak by se ztratil. Footer se prekresli jen kdyz
     * jsme na hlavni obrazovce, jinak si zmenu vezme az plny render pri navratu. */
    if (screen_main_apply_cfg_req() && s_view == 0) {
        prim_set_target(&s_fb);
        prim_reset_clip();
        for (int b = 0; b < 4; b++) screen_main_redraw_button(b);   /* RUN/GATE/CHAN/mode */
        screen_main_redraw_freq_tint();     /* RUN/STOP meni podbarveni zony cisla (uzsi DMA2D burst, F-0140) */
        s_dirty = 1;
    }
    if (s_view != 0) return;
    prim_set_target(&s_fb);
    prim_reset_clip();
    if (screen_main_redraw_time(ms_since_boot)) s_dirty = 1;   /* flip odlozen na flush */
    if (screen_main_redraw_cpu(0)) s_dirty = 1;                /* CM7/CM4 CPU % (change-detect) */

    /* Horni lista (GNSS lock + druzice + HDOP) jen pri ZMENE GPS stavu — sat/fix/HDOP
     * se meni pomalu (~1 Hz z GGA), takze redraw headeru bezi vzacne (ne kazdy tik). */
    static int last_sat = -1, last_fixq = -1, last_hdop10 = -1, last_sd = -1;
    static uint32_t last_hk = 0xFFFFFFFFu;
    gps_data_t g;
    gps_get(&g);
    int hdop10 = (int)(g.hdop * 10.0f + 0.5f);   /* HDOP na 1 des. misto -> change-detect */
    int sd_now = (int)sd_export_ui_info()->present;   /* mikro-ikona SD v headeru */
    const uint32_t hk = screen_main_hdr_key();   /* U01/U28: stav smycky GPSDO, minuty v HOLD, kalibrace TDC */
    if ((int)g.num_sat != last_sat || (int)g.fix_quality != last_fixq || hdop10 != last_hdop10
        || sd_now != last_sd || hk != last_hk
        || screen_main_sys_poll()) {   /* + zmena agregovaneho SYS zdravi -> prebarvi pilulku */
        last_sat = (int)g.num_sat;
        last_fixq = (int)g.fix_quality;
        last_hdop10 = hdop10;
        last_sd = sd_now;
        last_hk = hk;
        if (screen_main_redraw_header()) s_dirty = 1;
    }
}

/* RF vstupni vykon z AD8307 log-detektoru: ADS1115 AIN1 (SensorsTask fast-path
 * ~10 Hz -> g_sensors[SENS_ADS1], mV). Volat 10x/s z UiTasku, jen na hlavni
 * obrazovce. Flip jen pri zmene. AD8307: Vout ~ log(Pin), slope ~25 mV/dB,
 * intercept ~-84 dBm -> dBm = mV/slope + intercept. Bargraf mapuje pasmo
 * RF_DBM_MIN..MAX. Slope/intercept jsou editovatelna kalibrace (`g_calib`,
 * okno Kalibrace) — vychozi jsou datasheet hodnoty AD8307.
 * ⚠️ RF_DBM_MIN/MAX jsou definovane vyse (pred oknem Animace/demo, ktere je
 * pouziva jako prvni — anim_target_pct). */
void app_gpsdo_tick_signal(void)
{
    if (s_view != 0) return;             /* RF level je zivy HW udaj (bez RUN gate) */
    /* 🔴 2026-10-02: AD8307 na teto desce neni (RF_LEVEL_HW_PRESENT, calib.h) —
     * AIN1 je VBUS, ne vystup log-detektoru. Bar se vubec nekresli, misto
     * zobrazeni cisla spocitaneho ze spatneho vstupu (oblast zustane prazdna,
     * jak ji nechal posledni plny render). */
    if (!RF_LEVEL_HW_PRESENT) return;
    const sensor_stat_t *rf = &g_sensors[SENS_ADS1];
    if (rf->samples == 0) return;        /* jeste zadne mereni */
    float mv = rf->last; if (mv < 0.0f) mv = 0.0f;
    float dbm;
    /* F-0165: jediny prevod; neplatna strmost = „nevim" -> nekreslit, stejne
     * jako bez vzorku (drive tu pojistka chybela -> deleni nulou a `lround`
     * z Inf/NaN). */
    if (!mp_ad8307_dbm(mv, g_calib.ad8307_slope_mv_db,
                       g_calib.ad8307_intercept_dbm, &dbm)) return;
    int32_t dbm10 = (int32_t)lround_f(dbm * 10.0f);
    int16_t pct = (int16_t)((dbm - (float)RF_DBM_MIN) * 100.0f / (float)(RF_DBM_MAX - RF_DBM_MIN));
    if (pct < 0) pct = 0; else if (pct > 100) pct = 100;

    prim_set_target(&s_fb);
    prim_reset_clip();
    if (screen_main_redraw_signal(pct, dbm10)) s_dirty = 1;   /* flip odlozen na flush */
}

/* Okno Animace/demo (s_view=24): krok ease-out helperu + incrementalni
 * prekresleni JEN zmenenych segmentu bargrafu a dvou cislic (dtext si cisti
 * box -> mark_dirty -> copy-forward pres 3 buffery v poradku). Bez signalu
 * bezi demo sekvence urovni. */
static void tick_anim_demo(void)
{
    s_anim_frame++;

    int demo = 0;
    int16_t tgt = anim_target_pct(&demo);
    anim_set(&s_anim_bar, (float)tgt);
    int moved = anim_step(&s_anim_bar, 0.175f, 0.4f);   /* k=0.175 dojezd (@30 Hz), snap 0.4 % */

    int16_t cur_pct = (int16_t)(s_anim_bar.cur + 0.5f);
    if (cur_pct < 0) cur_pct = 0; else if (cur_pct > 100) cur_pct = 100;

    prim_set_target(&s_fb);
    prim_reset_clip();

    int drew = 0;

    /* Bargraf: jen segmenty zmenene proti posledne vykreslenemu pct. */
    int16_t prev = (s_anim_last_pct < 0) ? 0 : s_anim_last_pct;
    if (s_anim_last_pct < 0 || cur_pct != prev) {
        if (ui_bargraph_update(&ANIM_BAR_RECT, prev, cur_pct) > 0 || s_anim_last_pct < 0) {
            char vt[12]; snprintf(vt, sizeof vt, "%d %%", cur_pct);
            /* Clear boxu value textu PRED prekreslenim (jinak kratsi hodnota nechá
             * ocas delší a AA hrany se scitaji) — stejny pattern jako redraw_signal. */
            prim_fill_rect((prim_rect_t){(int16_t)(ANIM_BAR_RECT.x + ANIM_BAR_RECT.w - 120),
                                         (int16_t)(ANIM_BAR_RECT.y - 2), 122, 20},
                           UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
            ui_bargraph_value(&ANIM_BAR_RECT, vt, UI_COLOR_ACC);
            drew = 1;
        }
        s_anim_last_pct = cur_pct;
    }

    /* Cislice cil/aktualni (dchg -> jen pri zmene; dtext si cisti box). */
    char b[12];
    snprintf(b, sizeof b, "%d %%", tgt);
    if (dchg(s_anim_c_tgt, sizeof s_anim_c_tgt, b)) {
        dtext((int16_t)(DG_LLBL + 230), 250, 120, b, UI_COLOR_INK_2, &ui_font_mono_18); drew = 1; }
    snprintf(b, sizeof b, "%d %%", cur_pct);
    if (dchg(s_anim_c_cur, sizeof s_anim_c_cur, b)) {
        dtext((int16_t)(DG_LLBL + 230), 286, 120, b, UI_COLOR_ACC, &ui_font_mono_18); drew = 1; }

    if (drew || moved) s_dirty = 1;   /* flip odlozen na flush */
}

/* Subokno "PRIKLADY ANIMACI" (s_view=25): jeden tik smycky — prekresli vnitrek
 * kazde ze 6 dlazdic. Vzdy neco kresli -> vzdy s_dirty. */
static void tick_animdemo(void)
{
    prim_set_target(&s_fb);
    prim_reset_clip();
    uint32_t f = ++s_ad_frame;
    char buf[16];

    /* 1. Ease-out bar: cil skace kazde ~2 s, aktualni plynule dojizdi. */
    {
        static const int16_t LV[6] = {10, 85, 40, 95, 25, 65};
        anim_set(&s_ad_bar, (float)LV[(f / 40u) % 6u]);
        float v = ad_ease(&s_ad_bar, 0.25f);
        prim_rect_t cr = ad_content(0);
        prim_fill_rect(cr, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        /* ⚠️ Value text baseline MUSI byt UVNITR cr (ne na cr.y = horni hrana),
         * jinak glyf ascentuje NAD clear oblast -> pri kazdem tiku se neprepise
         * a cisla se navrstvi do necitelneho chumlu. Baseline cr.y+15 = glyf cely
         * v cr; stopa posunuta niz (cr.y+28), aby se nekryly. */
        snprintf(buf, sizeof buf, "%d %%", (int)(v + 0.5f));
        prim_draw_text((prim_point_t){(int16_t)(cr.x + cr.w), (int16_t)(cr.y + 15)}, buf,
                       &ui_font_mono_18, UI_COLOR_INK_2, PRIM_ALIGN_RIGHT);
        prim_rect_t track = {cr.x, (int16_t)(cr.y + 28), cr.w, 18};
        prim_fill_rect_rounded(track, 6, UI_COLOR_BG_0, PRIM_BLEND_OVER);
        int16_t fw = (int16_t)(cr.w * v / 100.0f);
        if (fw > 4) prim_fill_rect_rounded((prim_rect_t){track.x, track.y, fw, track.h},
                                           6, UI_COLOR_ACC, PRIM_BLEND_OVER);
    }

    /* 2. Pulsujici LED: radius 6..12..6 (trojuhelnik), barva cykluje OK/WARN/BAD. */
    {
        prim_rect_t cr = ad_content(1);
        prim_fill_rect(cr, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        int phase = (int)(f % 48u);
        int tri = (phase < 24) ? phase : (48 - phase);   /* 0..24..0 */
        int16_t radius = (int16_t)(6 + (tri * 6) / 24);  /* 6..12..6 px */
        prim_color_t col; const char *nm;
        switch ((f / 60u) % 3u) {
            case 0:  col = UI_COLOR_OK;   nm = "stav: OK";    break;
            case 1:  col = UI_COLOR_WARN; nm = "stav: WARN";  break;
            default: col = UI_COLOR_BAD;  nm = "stav: CHYBA"; break;
        }
        prim_point_t c = {(int16_t)(cr.x + 24), (int16_t)(cr.y + cr.h / 2)};
        prim_fill_circle(c, radius, col);
        prim_draw_text((prim_point_t){(int16_t)(cr.x + 54), (int16_t)(cr.y + cr.h / 2 - 2)},
                       nm, &ui_font_mono_18, col, PRIM_ALIGN_LEFT);
    }

    /* 3. Flash tlacitka: staticke tlacitko, kazde ~1,5 s na 5 tiku accent obrys. */
    {
        prim_rect_t cr = ad_content(2);
        prim_fill_rect(cr, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        prim_rect_t btn = {(int16_t)(cr.x + 40), (int16_t)(cr.y + 4),
                           (int16_t)(cr.w - 80), (int16_t)(cr.h - 12)};
        prim_fill_rect_rounded(btn, 10, UI_COLOR_BG_0, PRIM_BLEND_OVER);
        prim_stroke_rect_rounded(btn, 10, 1, UI_COLOR_LINE);
        prim_draw_text((prim_point_t){(int16_t)(btn.x + btn.w / 2), (int16_t)(btn.y + btn.h / 2 - 2)},
                       "STISK", &ui_font_mono_18, UI_COLOR_INK_2, PRIM_ALIGN_CENTER);
        if ((f % 30u) < 5u)   /* flash okno: 5 z 30 tiku (~250 ms z 1,5 s) */
            prim_stroke_rect_rounded(btn, 10, 2, UI_COLOR_ACC);
    }

    /* 4. Eased cislo: skoci na novy cil kazde ~1,7 s, plynule dojede. */
    {
        prim_rect_t cr = ad_content(3);
        if (f % 34u == 1u)   /* novy cil (pseudonahodny, deterministicky) */
            anim_set(&s_ad_num, (float)((int)((f * 2654435761u) % 2000u) - 1000));
        float v = ad_ease(&s_ad_num, 0.2f);
        prim_fill_rect(cr, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        snprintf(buf, sizeof buf, "%+ld", lround_f(v));
        /* F-0200: NE mono_25 — jeho sada ma '-', ale ne '+' (vynucene znamenko
         * u kladnych hodnot se tise ztraci, `text.c` chybejici glyf preskoci).
         * mono_22 ma plny charset (viz precedent u ODCHYLKA xN / mono_30). */
        prim_draw_text((prim_point_t){(int16_t)(cr.x + cr.w / 2), (int16_t)(cr.y + cr.h / 2 + 6)},
                       buf, &ui_font_mono_22, UI_COLOR_ACC, PRIM_ALIGN_CENTER);
    }

    /* 5. Zvyrazneni cislice: posledni cislice se meni a na 5 tiku problikne accent. */
    {
        prim_rect_t cr = ad_content(4);
        prim_fill_rect(cr, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        uint32_t chg = f % 25u;
        if (chg == 1u) s_ad_digit = (s_ad_digit + 1) % 10;
        const char *pref = "10 000 00";
        char last[2] = {(char)('0' + s_ad_digit), '\0'};
        int16_t pw = prim_text_width(pref, &ui_font_mono_25);
        int16_t lw = prim_text_width("0", &ui_font_mono_25);
        int16_t x0 = (int16_t)(cr.x + cr.w / 2 - (pw + lw) / 2);
        int16_t by = (int16_t)(cr.y + cr.h / 2 + 6);
        prim_draw_text((prim_point_t){x0, by}, pref, &ui_font_mono_25, UI_COLOR_INK_2, PRIM_ALIGN_LEFT);
        prim_color_t dc = (chg < 5u) ? UI_COLOR_ACC : UI_COLOR_INK_2;
        prim_draw_text((prim_point_t){(int16_t)(x0 + pw), by}, last, &ui_font_mono_25, dc, PRIM_ALIGN_LEFT);
    }

    /* 6. Prolinani (fade): text plynule prechazi cerna->accent->cerna. */
    {
        prim_rect_t cr = ad_content(5);
        prim_fill_rect(cr, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        int phase = (int)(f % 60u);
        int tri = (phase < 30) ? phase : (60 - phase);   /* 0..30..0 */
        float t = (float)tri / 30.0f;
        prim_draw_text((prim_point_t){(int16_t)(cr.x + cr.w / 2), (int16_t)(cr.y + cr.h / 2 + 6)},
                       "FADE", &ui_font_mono_25, fade_color(UI_COLOR_ACC, t), PRIM_ALIGN_CENTER);
    }

    s_dirty = 1;   /* neco se vzdy zmenilo -> flip pri flush */
}

/* Hlavni obrazovka (s_view=0): micro-flash tlacitka (item 3) + (dal se sem
 * pripoji eased statistiky/trend/digit-highlight). */
/* ── Merici body pro hledani PROBLIKAVANI ────────────────────────────────────
 * Kdyz displej problikava, tyhle citace reknou KDO kresli a jak casto. Cist
 * pres UART `status` dvakrat po sobe a odecist — zadna sonda, zadny halt cile. */
static uint32_t s_c_flip, s_c_flash, s_c_stats, s_c_trend, s_c_xfade, s_c_freq;

void app_gpsdo_ui_counters(uint32_t *o)
{
    o[0] = s_c_flip;  o[1] = s_c_flash; o[2] = s_c_stats;
    o[3] = s_c_trend; o[4] = s_c_xfade; o[5] = s_c_freq;
    o[6] = s_enc_draws;
}

static void tick_anim_main(void)
{
    prim_set_target(&s_fb);
    prim_reset_clip();
    if (screen_main_button_flash_tick()) { s_dirty = 1; s_c_flash++; }
    if (screen_main_tick_stats_anim())   { s_dirty = 1; s_c_stats++; }
    if (screen_main_tick_trend_anim())   { s_dirty = 1; s_c_trend++; }
    if (screen_main_tick_sys_xfade())    { s_dirty = 1; s_c_xfade++; }
}

/* Rychly tik animaci (~20 Hz z UiTask): dispatch dle otevreneho okna. Kazda
 * vetev je no-op mimo sve okno -> zanedbatelny dopad, kdyz zadne z nich neni
 * otevrene (typicky beh na hlavni obrazovce). */
void app_gpsdo_tick_anim(void)
{
    if      (s_view == 0)  tick_anim_main();
    else if (s_view == 24) tick_anim_demo();
    else if (s_view == 25) tick_animdemo();
    else if (s_view == 36) settings_tick_jas();   /* eased jas bar (okno Displej) */
    else if (s_view == 63) viklo_tick();          /* Viklotest: hned po udalosti */
    else if (s_view == 21) {
        prim_set_target(&s_fb);
        prim_reset_clip();
        if (cd_pulse_tick()) s_dirty = 1;
    }
}

/* Simulace kmitoctu (~20x/s, jen hlavni obrazovka): per-segment dirty redraw. */
void app_gpsdo_tick_freq(void)
{
    if (!screen_main_is_running()) return;    /* STOP -> cislo i statistika zamrznou */
    if (s_view != 0) {
        /* Mimo hlavni obrazovku (okno/screensaver): simulace bezi dal (jinak by
         * ADEV pyramida nikdy nedosahla dlouhych tau — vzorkuje se z s_freq_n),
         * jen se nekresli. */
        screen_main_freq_sim_step();
        return;
    }
    prim_set_target(&s_fb);
    prim_reset_clip();
    if (screen_main_redraw_freq()) { s_dirty = 1; s_c_freq++; };   /* flip odlozen na flush */
}

/* ── Rekonstrukce ADEV pyramidy z datalogu po bootu (STATUS.md G) ────────────
 * Kazdy restart dosud vynuloval statistiku, takze dlouha tau se nabirala znovu
 * od nuly. Log ale drzi kmitocet po 10 s klidne dny dozadu.
 *
 * 🔴 DOKUD REKONSTRUKCE BEZI, ZIVE VZORKOVANI STOJI (`app_gpsdo_tick_stats_sample`
 * na ni ceka), takze doba jejiho behu NENI detail, ale funkcni parametr.
 * Do 2026-09-11 se cetl KAZDY zaznam zvlast (`datalog_read_back`) — presne to,
 * pred cim `datalog.h` u te funkce varuje: rezie QSPI prikazu je **~173 us na
 * zaznam**, zatimco prenos 32 B je **~7 us** (25x vic rezie nez dat). Komentar
 * k tomu sliboval „~20 Hz, tedy ~400/s, 48k zaznamu za ~2 min", jenze skutecny
 * volajici (`freertos_task_ui.c`) bezi **1 Hz** -> realne **20 zaznamu/s**, a pri
 * 128 719 zaznamech to delalo **1 h 47 min mrtve statistiky po KAZDEM bootu**
 * (audit F-0039).
 *
 * Ted se cte `datalog_read_bulk` — DAVKA po `DATALOG_BULK_MAX` zaznamech je
 * JEDEN QSPI prikaz pod JEDNIM mutexem, takze se rezie rozlozi:
 *   davka 64 zaznamu ~ 173 us + 64 x 7 us ~ 620 us
 *   ADEV_SEED_BATCHES (8) davek za tik ~ 5 ms  -> 512 zaznamu/s
 *   128 719 zaznamu -> ~4 min misto 1 h 47 min
 * ⚠️ Kadence zustava 1 Hz ZAMERNE. Zrychlit tik na 20 Hz by bylo blize puvodnimu
 * komentari, ale strka blokujici QSPI do cesty, ktera kresli velke cislo a krmi
 * heartbeat. 5 ms je polovina meze „zadny spin > ~10 ms" v hlidanem tasku.
 * ⚠️ Zaznamy s freq == 0 (doba bez FPGA linku) i s priznakem SIM se PRESKAKUJI:
 * nula neni mereni a emulovana data nepatri do statistiky stability. */
#define ADEV_SEED_BATCHES 8u   /* davek za tik; strop davky bere z DATALOG_BULK_MAX */
static uint32_t s_seed_left  = 0;     /* kolik zaznamu jeste zbyva (0 = hotovo/nezacato) */
static uint32_t s_seed_total = 0;     /* kolik jich bylo na zacatku (postup v `status`) */
static uint32_t s_seed_done  = 0;     /* kolik uz vlozeno (diagnostika) */
static uint8_t  s_seed_state = 0;     /* 0=nezacato 1=bezi 2=hotovo 3=ceka na sondu
                                        6=preskocit (po zapnuti napajeni, F-0189) */
/* 🔴 F-0189: rekonstrukce smi do pyramidy dat jen POSLEDNI SOUVISLY usek logu
 * TEHOZ signalu. Do 2026-09-27 se zaznamy sypaly jeden za druhym bez ohledu na
 * cas a signal: mezery (vypnuty pristroj, vypadek signalu, vypnuty log) i data
 * jineho zdroje se slepila, jako by sla po sobe, a dlouha τ nesla nabehy OCXO
 * predchozich sezeni — verohodne vypadajici „drift“. Zaroven ziva cesta pri
 * vypadku signalu pyramidu NULUJE, takze rekonstrukce se chovala jinak.
 * Rez (= pyramida se vynuluje a pokracuje se od dalsiho zaznamu) nastane pri:
 *  - zaznamu, ktery neni pouzitelny (bez prumeru, SIM, bez casu, jiny signal),
 *  - mezere v case > perioda logu + SEED_GAP_EXTRA_S (kratky restart projde). */
#define SEED_GAP_EXTRA_S 120u
static uint32_t s_seed_last_t   = 0;   /* t_unix posledniho vlozeneho zaznamu */
static uint32_t s_seed_last_seq = 0;   /* seq posledniho PRECTENEHO (zdvojeni) */
static uint8_t  s_seed_brk      = 0;   /* pred dalsim pouzitelnym zaznamem rez */
static uint32_t s_seed_cuts     = 0;   /* kolikrat se rezalo (diagnostika) */
static uint8_t  s_seed_skip_por = 0;   /* 1 = preskocena po zapnuti napajeni (status) */
/* ⚠️ `static`, NE na stack: 64 x 32 B = 2 kB, zatimco UiTask ma volneho stacku
 * ~5 kB. Stejne pravidlo jako u selftestu (CLAUDE.md: pole > ~200 B = static).
 * Bezpecne, protoze rekonstrukci vola VYHRADNE UiTask. */
static datalog_rec_t s_seed_buf[DATALOG_BULK_MAX];

void app_gpsdo_stats_seed_start(void)
{
    datalog_status_t st; datalog_get_status(&st);
    if (!st.ready || st.records < 4u) { s_seed_state = 2; return; }
    /* 🔴 F-0189: po ZAPNUTI NAPAJENI (POR/BOR) se nerekonstruuje — mezera od
     * posledniho zaznamu je neznama a OCXO nabiha, takze historie na zivou radu
     * nenavazuje. Po teplem resetu (flash, NRST, watchdog) trva mezera sekundy
     * a OCXO zustal teply. (Cas „ted“ z RTC tu nejde — cte ho jen defaultTask.) */
    if (g_reset_rsr & (RCC_RSR_PORRSTF | RCC_RSR_BORRSTF)) { s_seed_state = 6; return; }
    /* Strop drzi dobu rekonstrukce v jednotkach minut. Vznikl jako ADEV_RING x 10^4
     * (pri ringu 24 uz vic vzorku nemelo co pridat); od 2026-09-27 je ring 60,
     * takze nejvyssi stage z logu uz neni plna — zaplni se zive. Strop se zamerne
     * nezvedal: 2,5x delsi rekonstrukce za par bodu na nejdelsich τ nestoji. */
    uint32_t cap = 24u * 10000u;
    s_seed_left  = (st.records < cap) ? st.records : cap;
    s_seed_total = s_seed_left;
    s_seed_done  = 0;
    s_seed_last_t = 0; s_seed_last_seq = 0; s_seed_brk = 0; s_seed_cuts = 0;
    s_seed_skip_por = 0;
    /* ⚠️ Sonda (a tedy prvni QSPI cteni) az v tiku, ne tady — `app_gpsdo_init()`
     * drzi prvni render obrazovky a blokujici cteni sem nepatri. */
    s_seed_state = 3;
}

/* Ma rekonstrukce vubec co delat?
 * 🔴 Dokud nenabehl SPI link (STATUS #2), jsou VSECHNY zaznamy `freq == 0` nebo
 * SIM — pristroj by tedy cetl 128 tisic zaznamu, aby do pyramidy vlozil NIC, a
 * po celou tu dobu by stalo zive vzorkovani. Sonda precte jednu davku
 * NEJNOVEJSICH zaznamu: kdyz v ni neni ani jedno pouzitelne mereni, ve starsich
 * uz tim spis nebude (log je chronologicky a mereni se bud dari, nebo ne).
 * ⚠️ Je to heuristika, ne dukaz — zato stoji jeden QSPI prikaz misto statisic. */
/* Patri zaznam do rekonstrukce? F-0189: navic cas a TYZ signal (prah 1e-4 proti
 * referenci, tentyz jako nulovani statistiky pri zmene signalu). */
static int seed_rec_usable(const datalog_rec_t *r)
{
    return r->freq_x100000 != 0u && r->freq_avg && r->freq_pi && !(r->flags & DATALOG_F_SIM)
        && r->t_unix != 0u && screen_main_signal_match(r->freq_hz);
}
static int seed_worth_it(void)
{
    uint32_t got = datalog_read_bulk(0, s_seed_buf, DATALOG_BULK_MAX, NULL);
    for (uint32_t i = 0; i < got; i++)
        if (seed_rec_usable(&s_seed_buf[i]))
            return 1;
    return 0;
}

/* V1 (audit A2, F-0242): Allan pyramida bere vzorky jen pri USTALENE referenci. Nabeh OCXO (+-0,1 ppm za 2,5 min) a kroky FLL
 * by se v souctech A2 drzely navzdy. Ustaleno = OCXO dohrato (`warmup_ready`) a smycka GPSDO v OFF / WAIT / HOLD nebo
 * LOCK se zamcenim; FLL ne. Plochy ring (karta, histogram) a trend bezi dal. Bez realneho mereni (SIM fallback,
 * `fpgasim`) brana zustava otevrena. Vypnuti: UART `meas gate off`. */
volatile uint8_t g_stats_refgate_en = 1u;
#define STATS_GATE_CLOSE_S 10u
static void stats_ref_gate_update(void)
{
    int open = 1;
    if (g_stats_refgate_en && g_freq_valid && !fpga_sim_active()) {
        gpsdo_status_t gs;
        gpsdo_get(&gs);
        int loop_ok = (gs.state == GPSDO_OFF) || (gs.state == GPSDO_WAIT) || (gs.state == GPSDO_HOLD) ||
                      (gs.state == GPSDO_LOCK && gs.locked);
        open = warmup_ready(NULL) && loop_ok;
    }
    /* F-0248: brana se ZAVIRA az po STATS_GATE_CLOSE_S neustalych tikach za sebou (priznak `locked` nema hysterezi; kazde preklopeni
     * je zlom a zahodi rozpracovane bloky decimace). Otevira se hned. */
    static uint8_t s_unst, s_first = 1u;
    if (s_first) {                           /* po startu hned (nabeh OCXO se do pyramidy nesmi dostat ani prvnich 10 s) */
        s_first = 0u;
        if (!open) s_unst = STATS_GATE_CLOSE_S;
        screen_main_adev_gate(open);
        return;
    }
    if (open) s_unst = 0u; else if (s_unst < 255u) s_unst++;
    if (!open && s_unst < STATS_GATE_CLOSE_S && screen_main_adev_gate_open()) return;
    screen_main_adev_gate(open);
}

/* Vrati 1, dokud rekonstrukce bezi (volajici pak nemusi delat nic jineho). */
static int stats_seed_tick(void)
{
    if (s_seed_state == 6) {
        s_seed_state = 2;
        s_seed_skip_por = 1;                 /* `status` to rekne i pozdeji */
        printf("ADEV: rekonstrukce preskocena — po zapnuti napajeni (mezera neznama, OCXO nabiha)\n");
        return 0;
    }
    if (s_seed_state == 3) {                 /* sonda: vyplati se to vubec? */
        /* F-0189: az po prvnim realnem mereni — do te doby neni reference
         * signalu a nelze poznat, ktere zaznamy k nemu patri. Mezitim se nic
         * nerekonstruuje; zive vzorkovani (i SIM fallback) bezi dal, protoze
         * tahle vetev vraci 0. Bez FPGA muze cekani trvat libovolne dlouho. */
        if (screen_main_signal_ref_hz() <= 0.0) return 0;
        if (!seed_worth_it()) {
            s_seed_state = 2;
            printf("ADEV: rekonstrukce preskocena — log nema platne mereni (SPI link?)\n");
            return 0;                        /* zive vzorkovani muze hned bezet */
        }
        s_seed_state = 1;
    }
    if (s_seed_state != 1) return 0;

    for (uint32_t b = 0; b < ADEV_SEED_BATCHES && s_seed_left; b++) {
        uint32_t n = (s_seed_left < DATALOG_BULK_MAX) ? s_seed_left : DATALOG_BULK_MAX;
        uint32_t consumed = 0;
        /* Jdeme od NEJSTARSIHO k nejnovejsimu, takze davka pokryva pozice
         * [s_seed_left-n .. s_seed_left-1] (0 = nejnovejsi zaznam v logu). */
        uint32_t got = datalog_read_bulk(s_seed_left - n, s_seed_buf, n, &consumed);
        /* ⚠️ Bez tohohle by chyba cteni (consumed == 0) zacyklila tik navzdy —
         * a protoze rekonstrukce blokuje zive vzorkovani, bylo by to trvale. */
        if (consumed == 0u) consumed = n;
        s_seed_left -= (consumed < s_seed_left) ? consumed : s_seed_left;
        /* `out[0]` je NEJNOVEJSI davky -> zpetne, at pyramida dostane vzorky
         * chronologicky (starsi driv). */
        uint32_t gmax = (uint32_t)datalog_period_s() + SEED_GAP_EXTRA_S;
        for (uint32_t i = got; i-- > 0; ) {
            const datalog_rec_t *r = &s_seed_buf[i];
            /* F-0189: za behu rekonstrukce (minuty) pribyvaji zaznamy a index „od
             * nejnovejsiho“ se posouva k starsim — kazdy novy zaznam zpusobi, ze se
             * JEDEN preskoci (jednovzorkova mezera, pod prahem rezu; zato se dojde az
             * k nejnovejsimu a rekonstrukce navaze na ziva data). Kdyby se cteni
             * posouvalo opacne, zdvojeny zaznam zahodi tahle pojistka podle `seq`. */
            if (s_seed_last_seq != 0u && r->seq <= s_seed_last_seq) continue;
            s_seed_last_seq = r->seq;
            /* Nepouzitelny zaznam (bez FPGA linku, SIM, bez casu, jiny signal) je
             * DIRA v rade -> rez. 🔴 F-0172: jen PRUMER za periodu sedi na stage
             * pyramidy; okamzity vzorek 0,25 s (stare zaznamy, perioda bez mereni)
             * by dal σy ~3x vys nez zive vzorky. */
            if (!seed_rec_usable(r)) { s_seed_brk = 1; continue; }
            if (s_seed_last_t != 0u && r->t_unix - s_seed_last_t > gmax) s_seed_brk = 1;
            if (s_seed_brk) {                                /* novy souvisly usek */
                if (s_seed_done) { screen_main_stats_reset(); s_seed_cuts++; }
                s_seed_done = 0; s_seed_brk = 0;
            }
            s_seed_last_t = r->t_unix;
            /* ⚠️ Vzorec `(hz - f0) / f0` se tu driv pocital RUCNE — a ziva cesta
             * (`stats_sample`) mela svuj vlastni, ktery se s nim rozesel (F-0037).
             * Obe pritom plni TUTEZ ADEV pyramidu. Ted jde obojí pres jeden
             * zdroj pravdy; `screen_main_frac_dev` vraci 0, dokud nominal nezname. */
            if (screen_main_freq_nominal() <= 0.0) continue; /* nominal jeste nezname */
            /* F-0180: `freq_hz` = plna presnost u novych zaznamu (x1e5 u starych). */
            screen_main_adev_seed_10s(screen_main_frac_dev(r->freq_hz));
            s_seed_done++;
        }
    }
    if (s_seed_left == 0) {
        s_seed_state = 2;
        screen_main_adev_break();             /* V2: mezi poslednim zaznamem logu a zivymi daty je (maly) neznamy cas */
        printf("ADEV: rekonstrukce z datalogu hotova, %lu vzorku posledniho souvisleho "
               "useku (tau0=10 s, %lu rezu)\n",
               (unsigned long)s_seed_done, (unsigned long)s_seed_cuts);
    }
    return 1;
}

/* Postup rekonstrukce pro UART `status`. 🔑 Bez nej byla doba jejiho behu
 * NEVIDITELNA — a prave proto se 1 h 47 min blokovane statistiky nikdo nevsiml
 * (audit F-0039). Prace, ktera blokuje jinou praci, musi hlasit, jak dlouho
 * jeste potrva. @return `SEED_PROG_*`.
 * 🔴 Stav 3 se dřív hlásil jako BĚH — to platilo, dokud to byla kratka sonda.
 * Od F-0189 v nem rekonstrukce CEKA na prvni realne mereni (bez FPGA libovolne
 * dlouho) a `status` pak tvrdil „zive vzorkovani zatim stoji", prestoze bezelo
 * (zjisteno na HW 2026-09-27, bez FPGA desky). */
int app_gpsdo_stats_seed_progress(uint32_t *done, uint32_t *left, uint32_t *total)
{
    if (done)  *done  = s_seed_done;
    if (left)  *left  = s_seed_left;
    if (total) *total = s_seed_total;
    if (s_seed_state == 1) return SEED_PROG_RUN;
    if (s_seed_state == 3) return SEED_PROG_WAIT;
    if (s_seed_skip_por)   return SEED_PROG_SKIP_POR;
    return SEED_PROG_IDLE;
}

/* GPSDO statistika (jen hlavni obrazovka, jen RUN): vzorkovani frakcni odchylky (~1x/s). */
void app_gpsdo_tick_stats_sample(void)
{
    /* v20: statistika stability -> web (`/api/stab`). Publikuje se pri ZMENE dat
     * (novy vzorek nebo nulovani), tedy ~1x/s; data jsou z predchoziho tiku. */
    {   static uint32_t s_stab_ver = 0xFFFFFFFFu;
        uint32_t v = screen_main_stats_version();
        if (v != s_stab_ver) {
            static ipc_stab_pt_t pt[IPC_STAB_PTS];      /* static: 1,2 kB, jen UiTask */
            uint32_t ns = 0u, ol = 0u, on = 0u; float t0 = 0.0f, dr = 0.0f, of = 0.0f; uint8_t md = 0u;
            int np = screen_main_stab_export(pt, IPC_STAB_PTS, &ns, &t0, &dr, &of, &ol, &on, &md);
            ipc_stab_publish(pt, np, screen_main_gate_actual_s() > 0.0, ns, t0,
                             screen_main_adev_1s(), dr, of, ol, on, md);
            s_stab_ver = v;
        }
    }
    /* Vzorkuje se VZDY kdyz mereni bezi — nezavisle na zobrazenem okne (drive
     * jen na main -> Allan/histogram se zastavily pri screensaveru/oknech a
     * nikdy nedosahly dlouhych tau). Kresleni je gatovane zvlast (draw ticky). */
    /* Rekonstrukce z datalogu ma prednost pred zivym vzorkovanim: dokud bezi,
     * plni pyramidu historii (po davkach, ~2 min na pozadi). Zive vzorky by se
     * do ni mezitim michaly ve spatnem poradi (novejsi pred starsimi). */
    /* 🔴 F-0171: vzorek realneho mereni = PRUMER VSECH mereni jeho okna, ne
     * posledni jednotlive mereni. FPGA dava ~4 mereni/s po 0,25 s; brat jen
     * posledni znamenalo mrtvou dobu 75 % a σy 2x (bily FM) az 23x (bily PM)
     * vysoko. Fronta se ODEBIRA VZDY, i pri STOP a behem rekonstrukce — jinak by
     * se po RUN zpracovaly vzorky z pauzy.
     * ⚠️ Pri mereni pomalejsim nez 1/s je vzorek jedno mereni delsi nez 1 s; osa τ
     * s tim nepocita (varuje okno ALLAN, bod 6). */
    /* #27: vzorky skladá FpgaTask PODLE POCTU mereni (`fpga_stat_pop`), ne tenhle
     * casovy tik — ten se opozduje o latenci smycky a obcas by pobral mereni
     * navic. Tady se jen odeberou vsechny hotove (0, 1, vyjimecne 2); pri STOP,
     * rekonstrukci nebo SIM se odeberou a zahodi. */
    stats_ref_gate_update();                 /* V1 */
    int seeding = stats_seed_tick();
    int take = !seeding && screen_main_is_running() && g_freq_valid;
    int got = 0;
    fpga_stat_t smp;
    while (fpga_stat_pop(&smp)) {
        /* F-0188: vzorek jineho signalu (slozeny pred nulovanim nebo pres jeho
         * hranici) se zahodi — tentyz prah jako detekce zmeny signalu. */
        if (take && smp.hz > 0.0 && screen_main_signal_match(smp.hz)) {
            screen_main_stats_sample_hz(smp.hz, smp.hz_pi, smp.hz_lam, smp.tau_s); got++;
        }
    }
    if (seeding) return;
    if (!screen_main_is_running()) return;   /* STOP -> trend/Allan zamrznou */
    if (g_freq_valid) {
        /* Zadny hotovy vzorek -> nic nepridavat (drzena hodnota zapocitana
         * vickrat by σy umele snizila). */
        if (got == 0) return;
    } else {
        screen_main_stats_sample();          /* SIM fallback: kazdy tik (τ0 = 1 s) */
    }
    /* Statistika okna MERENI (#67, RESET nuluje). Casovou znacku min/max si
     * hlida app vrstva — `mp_stats_add` je ciste-logicke jadro bez pojmu casu,
     * takze se jen porovna, jestli se hranice prave posunula. */
    double hz_now = screen_main_freq_hz();
    /* U03 (revize UI 2026-11-26): jiny signal (zmena > 1e-4, kanal, SIM <-> REAL) -> statistika okna MERENI
     * se nuluje spolu s pyramidou. Do te doby ji nulovalo jen tlacitko RST STAT., takze po prechodu
     * 10 MHz -> 137 MHz ukazovala prumer 46 MHz a sigma 57 MHz. */
    { static uint32_t s_meas_epoch = 0u;
      const uint32_t ep = screen_main_signal_epoch();
      if (ep != s_meas_epoch) {
          s_meas_epoch = ep;
          mp_stats_reset(&s_meas_stats);
          mp_stats_reset(&s_meas_pstats);
          s_meas_min_t = s_meas_max_t = g_uptime_s;
          s_meas_pmin_t = s_meas_pmax_t = g_uptime_s;
      } }
    { double pmin = s_meas_stats.min, pmax = s_meas_stats.max;
      uint32_t pn = s_meas_stats.n;
      mp_stats_add(&s_meas_stats, hz_now);
      if (pn == 0 || s_meas_stats.min != pmin) s_meas_min_t = g_uptime_s;
      if (pn == 0 || s_meas_stats.max != pmax) s_meas_max_t = g_uptime_s; }
    /* #109: vzorek PERIODY. Prednostne PRIMO z reciproke dvojice Δt/N (vic
     * platnych cislic nez 1/f); jen kdyz bezi realne/emulovane mereni, protoze
     * v SIM fallbacku je posledni ramec stary nebo zadny. Nasobitel urcuje
     * VYHRADNE `fpga_freq_hires_mul` (jediny zdroj pravdy, viz fpga_freq.h). */
    { double t_s;
      fpga_meas_t fm;
      if (g_freq_valid && fpga_freq_get_last(&fm)) {
          uint32_t mul = fpga_freq_hires_mul(fm.frequency_x100000,
                                             fm.edge_count, fm.gate_ps);
          t_s = mp_period_sample_s(fm.edge_count,
                                   fm.gate_ps,   /* presne okno [ps] (F-0186, TDC) */
                                   mul, hz_now);
      } else {
          t_s = mp_period_s(hz_now);
      }
      if (t_s > 0.0) {
          double qmin = s_meas_pstats.min, qmax = s_meas_pstats.max;
          uint32_t qn = s_meas_pstats.n;
          mp_stats_add(&s_meas_pstats, t_s);
          if (qn == 0 || s_meas_pstats.min != qmin) s_meas_pmin_t = g_uptime_s;
          if (qn == 0 || s_meas_pstats.max != qmax) s_meas_pmax_t = g_uptime_s;
      } }
    /* σy@1s -> Core globál pro prahovy monitor v alarm.c. ⚠️ Stejny most jako
     * `g_meas_verdict`: Core vrstva nesmi volat do `app/screens/`, takze se
     * hodnota publikuje pres globál. */
    g_adev_1s = screen_main_adev_1s_live();   /* A2: monitor ma byt rychly -> okno, ne historie od resetu */
    g_adev_1s_cum = screen_main_adev_1s();    /* V4: snapshot / UART / web = tatez hodnota jako karta a tabulka */
    /* Warm-up OCXO -> Core globál pro snapshot (audit F-0088). Web si ho dosud
     * odvozoval sam z `uptime_s < 300`, takze po studenem startu hlasil LOCK,
     * zatimco displej jeste WARMUP. Kriterium je `warmup_ready()` a od teto
     * zmeny existuje na JEDNOM miste. Levne: 16 vzorku z RAM historie. */
    g_warmup = (uint8_t)(warmup_ready(NULL) ? 0 : 1);
    /* #44: prubezne vyhodnoceni limitu (nezavisle na oknu -> alarm hlida i mimo
     * okno MATH). Verdikt cte alarm.c (edge PASS->FAIL). Levne (1x/s). */
    g_meas_verdict = (uint8_t)meas_limit_eval(&g_meas_cfg,
                        meas_math_apply(&g_meas_cfg, screen_main_freq_hz()));
}

/* GPSDO statistika: zive prekresleni trend + offset/sigma (~1x/s, jen RUN). */
void app_gpsdo_tick_stats_draw(void)
{
    if (s_view != 0 || !screen_main_is_running()) return;
    prim_set_target(&s_fb);
    prim_reset_clip();
    if (screen_main_redraw_uncert(0)) s_dirty = 1;   /* σ + N pod odectem (Zasada 2) */
    if (screen_main_redraw_stats()) s_dirty = 1;   /* flip odlozen na flush */
}

/* GPSDO statistika: zive prekresleni Allan grafu (~1x/s, tezsi render, jen RUN). */
void app_gpsdo_tick_allan_draw(void)
{
    if (s_view != 0 || !screen_main_is_running()) return;
    prim_set_target(&s_fb);
    prim_reset_clip();
    if (screen_main_redraw_allan()) s_dirty = 1;
}

/* Present coalescing: jeden flip pro vsechny nahromadene zmeny (clock/signal/freq).
 * Vola UiTask na ~30Hz gate. Vrati 1 pokud flipnul. */
int app_gpsdo_flush(void)
{
    if (!s_dirty) return 0;
    /* 🔴 Varovny pruh se kresli JAKO POSLEDNI, tesne pred flipem — tim je zaruceno,
     * ze ho nic neprekresli, at uz ve stejnem snimku kreslil kdokoli a jakkoli casto.
     * Zaroven se tim dostane do KAZDEHO bufferu (kresli se pred kazdym flipem),
     * takze neproblikava. */
    const char *wt; int wc;
    uint8_t wp = warn_eval(&wt, &wc);
    /* 🔴 Varovani JEN na hlavni obrazovce (okno aktualniho mereni). V Nastaveni,
     * Kalibraci ani jinde se nekresli: tam uzivatel neodecita hodnotu, takze by
     * pruh jen prekryval obsah okna — a hlavne by musel resit, kdo vlastni ty
     * pixely v kazdem ze ~45 oken. Stav je i tak videt na SYS pilulce a v `status`. */
    if (wp && s_view == 0) {
        warn_draw(wp, wt, wc);
        /* Zadani §12: priority 1-2 = odecet neplatny -> preskrtnout. */
        if (wp <= 2 && s_view == 0) screen_main_strike_reading();
    }
    present_now();
    s_c_flip++;
    return 1;
}

/* ════════════════════════════════════════════════════════════════════════
 * OBSLUHA ENCODERU — Faze A (UI_ENCODER_NAVRH.md §2)
 *
 * Gesta dle zadani UI §5:
 *   otaceni      -> pohyb fokusu (seznam, jinak tlacitka okna)
 *   kratky stisk -> vstup / aktivace zamereneho prvku
 *   dlouhy stisk -> ZPET o uroven (hl. obrazovka: AUTO-TRIGGER, ⬅ vstupni modul)
 *   dvojklik     -> vstup do MENU (z hlavni obrazovky)
 *
 * ⚠️ `short_press` prichazi SPOLU s `double_click` (viz encoder.h) — dvojklik
 * na hlavni obrazovce proto nejdriv aktivuje zamerene tlacitko a pak otevre menu.
 * ⚠️ Vola VYHRADNE UiTask (kresli). Vraci 1 = neco se prekreslilo.
 * ════════════════════════════════════════════════════════════════════════ */

#define FOCUS_RING_W 4   /* sirka accent ramecku kolem zamereneho tlacitka */

/* Znacka fokusu u tlacitka: accent prstenec TESNE VEDLE nej (inflate o 4 px),
 * ne pres nej — samotne tlacitko se tim nemusi prekreslovat (neznam jeho variantu
 * ani popisek, mam jen obdelnik z registru).
 * ⚠️ Mazani = blit pozadi okna do teze oblasti. Proto MUSI byt prstenec mimo
 * tlacitko: kdyby lezel na nem, blit pozadi by ho vygumoval. */
static prim_rect_t focus_ring_rect(prim_rect_t r)
{
    return (prim_rect_t){ (int16_t)(r.x - FOCUS_RING_W), (int16_t)(r.y - FOCUS_RING_W),
                          (int16_t)(r.w + 2 * FOCUS_RING_W), (int16_t)(r.h + 2 * FOCUS_RING_W) };
}

/* Ctyri pruhy tvorici ramecek KOLEM tlacitka (uvnitr se nic nemeni). Sdili je
 * kresleni i mazani, takze se nemuzou rozejit; oriznuti na obrazovku je tu taky
 * jen jednou. @return kolik pruhu je viditelnych. */
static int focus_ring_bands(prim_rect_t r, prim_rect_t *out)
{
    prim_rect_t o = focus_ring_rect(r);
    const int16_t W = FOCUS_RING_W;
    const prim_rect_t band[4] = {
        { o.x, o.y, o.w, W },                                   /* nad   */
        { o.x, (int16_t)(o.y + o.h - W), o.w, W },              /* pod   */
        { o.x, o.y, W, o.h },                                   /* vlevo */
        { (int16_t)(o.x + o.w - W), o.y, W, o.h },              /* vpravo*/
    };
    int n = 0;
    for (int i = 0; i < 4; i++) {
        prim_rect_t b = band[i];
        /* ⚠️ ORIZNOUT na obrazovku, NEPRESKAKOVAT: prstenec u tlacitka ZPET
         * ({650,417,133,61}) konci po zvetseni na y=482 > 480, takze by se
         * spodni pruh nikdy nesmazal a zustala by tam accent cara. */
        if (b.x < 0) { b.w = (int16_t)(b.w + b.x); b.x = 0; }
        if (b.y < 0) { b.h = (int16_t)(b.h + b.y); b.y = 0; }
        if (b.x + b.w > UI_DIM_SCREEN_W) b.w = (int16_t)(UI_DIM_SCREEN_W - b.x);
        if (b.y + b.h > UI_DIM_SCREEN_H) b.h = (int16_t)(UI_DIM_SCREEN_H - b.y);
        if (b.w > 0 && b.h > 0) out[n++] = b;
    }
    return n;
}

/* 🔴 Prstenec se kresli VYPLNENYMI pruhy (`prim_fill_rect`), NE tahem
 * `prim_stroke_rect_rounded`. Duvod je zasadni: zaobleny tah jde pres
 * `prim_internal_blend_px` (AA), ktery **obchazi `mark_dirty`** — obsah by
 * zustal jen v tom framebufferu, do ktereho se zrovna kreslilo, copy-forward by
 * ho nepreneslo a prstenec by se objevoval v kazdem tretim snimku = PROBLIKAVANI.
 * (Presne tim jsem to 2026-08-31 rozbil, ac to `UI_ENCODER_NAVRH.md` §2 zakazuje.)
 * Vypln jde pres DMA2D cestu, ktera dirty rect zaznamena. */
static void focus_ring_draw(prim_rect_t r)
{
    prim_rect_t b[4];
    int n = focus_ring_bands(r, b);
    for (int i = 0; i < n; i++) prim_fill_rect(b[i], UI_COLOR_ACC, PRIM_BLEND_REPLACE);
}

/* Smaze prstenec navratem pozadi okna. `prim_blit` je take DMA2D cesta, takze
 * dirty rect zaznamena a obe operace jsou symetricke. */
static void focus_ring_clear(prim_rect_t r)
{
    prim_rect_t b[4];
    int n = focus_ring_bands(r, b);
    const prim_pixel_t *bg = screen_main_bg();
    for (int i = 0; i < n; i++)
        prim_blit(b[i], bg + (int)b[i].y * UI_DIM_SCREEN_W + b[i].x,
                  UI_DIM_SCREEN_W * (int16_t)sizeof(prim_pixel_t));
}

/* ── JEDEN PROSTOR FOKUSU: polozky okna + registrovana tlacitka ─────────────
 * 🔴 Do 2026-09-01 se to vylucovalo: kdyz melo okno SEZNAM (MENU/MERENI/NASTROJE)
 * nebo vlastni mrizku (FUNKCE/NAPOVEDA), `n` bylo jen `L->n` a **tlacitka se do
 * fokusu vubec nedostala** — v MENU tak sly zamerit 4 dlazdice, ale ne RESTART,
 * ? NAPOVEDA ani ZPET. Naopak okna bez seznamu videla jen tlacitka.
 * Nove je poradi: NEJDRIV polozky okna, POTOM tlacitka z registru.
 *
 * ⚠️ Registr (`s_btnreg`) plni `ui_button_render` A `ui_segmented_render` sami,
 * takze se nemuze rozejit s tim, co je na obrazovce — vcetne segmentovych
 * prepinacu, ktere driv chybely uplne (okno ALLAN).
 * ⚠️ `s_focus` je index do TOHOTO spojeneho prostoru. */
static int  enc_items_n(const menu_list_t *L)
{
    if (s_view == 49) return FUNC_N;
    if (s_view == 50) return (s_help_topic < 0) ? HELP_N : 0;   /* detail: polozky nejsou */
    return L ? L->n : 0;
}

/* Vykresli/zhasne zamereni polozky `idx` ve spojenem prostoru. */
static void enc_paint(const menu_list_t *L, int idx, int on)
{
    int ln = enc_items_n(L);
    if (idx < 0) return;
    if (idx < ln) {
        if (s_view == 49)      func_item_draw(idx, on);
        else if (s_view == 50) help_item_draw(idx, on);
        else if (L)            list_item_draw(L, idx, on);
        return;
    }
    idx -= ln;
    if (idx >= (int)s_btnreg_n) return;
    if (on) focus_ring_draw(s_btnreg[idx]);
    else    focus_ring_clear(s_btnreg[idx]);
}

int app_gpsdo_handle_encoder(const encoder_ev_t *evp)
{
    if (evp == NULL) return 0;
    const encoder_ev_t ev = *evp;
    if (!ev.steps && !ev.short_press && !ev.long_press && !ev.double_click) return 0;
    /* 🔴 Kdyz tahle funkce neco nakresli, MUSI oznacit snimek za spinavy —
     * `app_gpsdo_flush()` jinak neflipne a fokus by se na statickem okne
     * nakreslil do zadniho bufferu a NIKDY se neukazal (encoder by pusobil
     * mrtve). Nastavuje se na konci pres `drew`. */

    const menu_list_t *L = cur_list();   /* NULL = okno bez seznamu */
    const int ln = enc_items_n(L);
    const int n  = ln + (int)s_btnreg_n;      /* spojeny prostor fokusu */
    int drew = 0;

    /* Prvni dotek encoderu musi fokus ZOBRAZIT, i kdyz se index nezmeni.
     * ⚠️ `focus_load()` uz se tu NEVOLA — nacetlo ho `view_set()` pri vstupu do
     * okna, tedy i kdyz uzivatel prisel prstem (audit F-0051). Tady uz jen
     * oriznem index na skutecny pocet polozek a znacku vykreslime. */
    if (encoder_seen() && s_focus_shown != (uint8_t)s_view) {
        s_focus_shown = (uint8_t)s_view;
        if (s_focus >= n) s_focus = (int8_t)(n > 0 ? n - 1 : 0);
        if (s_focus < 0)  s_focus = 0;
        /* Polozky okna prekreslit hromadne (znaji svuj fokus z `s_focus`),
         * tlacitkovy prstenec dokreslit zvlast. */
        if (s_view == 49)      app_gpsdo_render_func();
        else if (s_view == 50) app_gpsdo_render_help();
        else if (L)            list_draw(L);
        if (n > 0 && s_focus >= ln) enc_paint(L, s_focus, 1);
        drew = 1;
    }

    if (ev.long_press) {
        if (s_view == 0) {
            /* Driv tady bylo prazdne `return` — uzivatel drzel tlacitko a NIC se
             * nestalo, coz pusobi jako vadny encoder. Zadani UI §5 tu chce
             * AUTO-TRIGGER, ale prah a hystereze potrebuji vstupni modul
             * (STATUS #78), takze to aspon REKNEME. */
            main_toast("AUTO-TRIGGER zatím nejde",
                       "práh a hystereze vyžadují vstupní modul");
            if (drew) { s_dirty = 1; s_enc_draws++; }
            return 1;
        }
        /* V detailu napovedy vede „zpet" nejdriv na seznam temat, teprve pak z okna. */
        if (s_view == 50 && s_help_topic >= 0) { s_help_topic = -1; app_gpsdo_render_help(); return 1; }
        focus_store((uint8_t)s_view);
        nav_back();
        s_focus_shown = 0xFF;
        return 1;
    }
    if (ev.double_click && s_view == 0) {
        focus_store(0); nav_push(0); app_gpsdo_render_menu();
        s_focus_shown = 0xFF;
        return 1;
    }

    if (n <= 0) { if (drew) { s_dirty = 1; s_enc_draws++; } return drew; }

    /* 🔴 ROZHODNUTO 2026-09-20 (uzivatel, po vyzkouseni na desce): rotace na
     * hlavni obrazovce VZDY jen LISTUJE fokus mezi tlacitky patky — GATE a
     * CHAN v tom nejsou vyjimka. Zmena HODNOTY otacenim patri jen dovnitr
     * konkretnich ciselnych poli (IP oktety, jas, casova zona apod.), ne na
     * tlacitka hlavniho panelu. Puvodni zamer („otaceni na GATE/CHAN meni
     * hodnotu primo") z tohoto duvodu odstranen — kratky stisk (nize) ho
     * aktivuje uplne stejne jako kterekoli jine tlacitko patky, pres
     * `app_gpsdo_handle_touch()`, ktera uz redraw i flash resi sama. */

    if (ev.steps) {
        /* Zacyklene, ne zarazene na kraji (2026-09-20, uzivatelske hlaseni
         * „v hlavni nabidce jde blbe encoder"). `n` je uz overene > 0 vyse.
         * Predtim se na poslednim/prvnim prvku otaceni proste zastavilo —
         * u kratkeho seznamu (MENU ma 4 dlazdice + 3 tlacitka patky) to
         * pusobi jako mrtvy smer, ktery se musi dohanet zpet. Modulo
         * pokryje i vicenasobny skok (rychle otoceni o vic zapadek). */
        int old = s_focus, nf = (s_focus + ev.steps) % n;
        if (nf < 0) nf += n;
        if (nf != old) {
            enc_paint(L, old, 0);
            s_focus = (int8_t)nf;
            enc_paint(L, s_focus, 1);
            drew = 1;
        }
    }

    if (ev.short_press && s_focus >= 0 && s_focus < n) {
        focus_store((uint8_t)s_view);
        if (s_focus >= ln) {
            /* ⚠️ Aktivace pres DOTYKOVOU cestu na stred obdelniku — obe ovladaci
             * cesty tim sdileji tutez logiku a nemuzou se rozejit. Plati i pro
             * segmenty prepinacu: `ui_segmented_hit` mapuje x na segment, takze
             * stred SEGMENTU (ne celeho tracku) vybere spravnou polozku. */
            prim_rect_t r = s_btnreg[s_focus - ln];
            s_focus_shown = 0xFF;
            app_gpsdo_handle_touch((int16_t)(r.x + r.w / 2), (int16_t)(r.y + r.h / 2));
        } else if (s_view == 50) {                /* NAPOVEDA: seznam -> detail */
            s_help_topic = (int8_t)s_focus;
            app_gpsdo_render_help();
        } else if (s_view == 49) {
            s_focus_shown = 0xFF;
            if (!func_select(s_focus)) app_gpsdo_render_func();   /* seda -> jen prekresli */
        } else if (L) {
            int8_t f = s_focus;
            nav_push(s_view);
            s_focus_shown = 0xFF;
            L->items[f].fn();
        }
        return 1;
    }
    if (drew) { s_dirty = 1; s_enc_draws++; }   /* viz komentar nahore — bez tohohle se fokus neflipne */
    return drew;
}

/* Tap na tlacitko z registru: srovna FOKUS s tim, kam uzivatel sahl prstem.
 * ⚠️ Bez tohohle by se obe ovladaci cesty rozesly — po tapu by encoder
 * pokracoval tam, kde byl pred nim, ne tam, co uzivatel prave zmackl.
 * 🔴 `s_focus` je index do SPOJENEHO prostoru "polozky okna + tlacitka", takze
 * tlacitka zacinaji az na `ln` (viz `enc_paint`, ktere dela `idx -= ln`, a
 * aktivace `s_btnreg[s_focus - ln]`). Do 2026-09-11 se tu ukladal SUROVY index
 * do registru, tedy o `ln` min — v peti oknech se seznamem (MENU 4, MERENI 12,
 * NASTROJE 7, FUNKCE 12, NAPOVEDA) tim fokus ukazoval na uplne jiny prvek a
 * `focus_store()` tu chybnou hodnotu jeste TRVALE ulozil (audit F-0046).
 * Funkce, ktera ma obe cesty drzet spolu, je tim rozchazela. */
static void btnreg_sync_focus(int16_t x, int16_t y)
{
    const int ln = enc_items_n(cur_list());
    for (int i = 0; i < s_btnreg_n; i++) {
        prim_rect_t r = s_btnreg[i];
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) {
            s_focus = (int8_t)(ln + i);
            focus_store((uint8_t)s_view);
            return;
        }
    }
}

/* #90 — dotykova parita s encoderem: rika, jestli (x,y) v AKTUALNIM okne trefuje
 * opakovatelny „−/+" ovladac. UiTask podle toho zapne auto-repeat s akceleraci
 * (protejsek adaptivniho kroku encoderu). ⚠️ Keyed podle `s_view`, aby se stejna
 * geometrie v jinem okne nevzala jako +/- -> RUN/STOP/MENU se NIKDY neopakuji.
 * Konzultuje se az PO tom, co `handle_touch` vratil true, takze i pripadny
 * nesoulad view↔rect je neskodny (bez akce = bez armovani). */
static uint8_t touch_pm_control(int16_t x, int16_t y)
{
    switch (s_view) {
        case 36: return (uint8_t)(in_rect(x, y, BR_MINUS)  || in_rect(x, y, BR_PLUS) ||
                                  in_rect(x, y, DIM_MINUS) || in_rect(x, y, DIM_PLUS));
        case 22: return (uint8_t)(in_rect(x, y, TZ_MINUS)   || in_rect(x, y, TZ_PLUS));
        case 9:  return (uint8_t)(in_rect(x, y, TREND_MINUS)|| in_rect(x, y, TREND_PLUS));
        case 29:
        case 30: return (uint8_t)(in_rect(x, y, GRAPH_MINUS)|| in_rect(x, y, GRAPH_PLUS));
        case 33: return (uint8_t)(in_rect(x, y, SET_SLOT_MINUS) || in_rect(x, y, SET_SLOT_PLUS));
        case 38: return (uint8_t)(in_rect(x, y, GPSQ_MINUS)|| in_rect(x, y, GPSQ_PLUS));
        case 40: return (uint8_t)(in_rect(x, y, WIZ_MINUS) || in_rect(x, y, WIZ_PLUS));
        case 15: {
            for (int i = 0; i < KALIB_ROW_N; i++)
                if (in_rect(x, y, kalib_minus_hit(KALIB_ROWS[i].y)) || in_rect(x, y, kalib_plus_hit(KALIB_ROWS[i].y))) return 1u;
            return 0u;
        }
        case 35: return (uint8_t)(in_rect(x, y, NET_MINUS_RECT) || in_rect(x, y, NET_PLUS_RECT));
        case 39: {
            for (int i = 0; i < THR_ROWS; i++)
                if (in_rect(x, y, THR_ROW_MINUS[i]) || in_rect(x, y, THR_ROW_PLUS[i])) return 1u;
            return 0u;
        }
        default: return 0u;
    }
}

static uint8_t s_touch_rep;   /* posledni handle_touch trefil opakovatelny +/- ovladac */

bool app_gpsdo_touch_repeat_armed(void) { return s_touch_rep != 0u; }

/* #90 — protejsek dlouheho stisku encoderu (AUTO-TRIGGER / napoveda). Dnes no-op:
 * cyklus prahu A/B, hystereze a hradlo potrebuji vstupni modul (#78) — stejne jako
 * dlouhy stisk encoderu na hlavni obrazovce. Hook existuje kvuli dotykove parite
 * (dve uplne ovladaci cesty), az #78 dorazi, napoji se sem cyklus parametru. */
bool app_gpsdo_handle_touch_long(int16_t x, int16_t y)
{
    (void)x; (void)y;
    return false;
}

bool app_gpsdo_handle_touch(int16_t x, int16_t y)
{
    btnreg_sync_focus(x, y);
    s_touch_rep = touch_pm_control(x, y);

    if (s_view == 0) {
        if (screen_main_hit_gnss(x, y)) { nav_push(0); app_gpsdo_render_gps(); return true; }   /* GNSS pill */
        if (screen_main_hit_sys(x, y))  { nav_push(0); app_gpsdo_render_health(); return true; }  /* SYS pill */
        if (screen_main_hit_allan(x, y)) { nav_push(0); app_gpsdo_render_allan(); return true; }  /* Allan nahled -> ALLAN okno */
        if (screen_main_hit_trend(x, y)) { nav_push(0); app_gpsdo_render_trend(); return true; }      /* trend -> fullscreen */
        int b = screen_main_hit_button(x, y);
        if (b == 4) { nav_push(0); app_gpsdo_render_menu(); return true; }   /* MENU -> rozcestnik */
        if (b >= 0) {                                /* PERIOD/FREQ (slot 0), RUN/GATE/CHAN */
            screen_main_button_action(b);
            /* F-0140: RUN/STOP dela nejtezsi jednorazovy DMA2D burst na hlavni
             * obrazovce (cele podbarveni + cislice) a JE JEDINA cesta, ktera
             * vola present_now() synchronne primo ze smycky, ktera dotek
             * detekuje (pevny ~10 ms takt UiTasku) — na rozdil od SCPI/dalkoveho
             * RUN/STOP, kde flip ceka na nahodne casovany ~30Hz koalescujici
             * gate (`app_gpsdo_flush`). Zmereno na desce 2026-09-21/22: SCPI
             * simulace stejneho prepnuti davala radove nizsi podteceni FIFO
             * LTDC (`status`) nez skutecny fyzicky dotek — nejpravdepodobnejsi
             * vysvetleni je, ze dotek dopada OPAKOVANE do stejne (nahodou
             * nevyhodne) faze snimku, kdezto async prichod SCPI je vuci fazi
             * rozhazeny. `prim_stm32_wait_vblank()` da burstu VZDY tu
             * nejlepsi moznou fazi (start zatemneni) misto nahodne — viz
             * komentar u definice (vyjimka z "zadny spin > 10 ms", zduvodnena
             * tim, ze bezi jen jednou za dotek, ne v pravidelnem tiku). */
            if (b == 1) prim_stm32_wait_vblank(20);
            prim_set_target(&s_fb);
            prim_reset_clip();
            screen_main_redraw_button(b);            /* only the pressed button */
            screen_main_button_flash_start(b);        /* micro-flash (item 3); no-op kdyz g_anim_enabled=0 */
            /* RUN/STOP nemeni titulek, zato meni PODBARVENI kmitoctu (STOP =
             * lehce cervene). Pri STOP uz 20Hz tick_freq nebezi, takze podklad
             * musime prekreslit tady — jinak by zustal ve stare barve. */
            if (b == 1) screen_main_redraw_freq_tint();   /* F-0140: uzsi DMA2D burst, geometrie se nemeni */
            else        screen_main_redraw_title();
            if (b == 0) screen_main_redraw_freq();   /* FREQ<->PERIOD: hned prepocitej velke cislo */
            present_now();
            return true;
        }
    } else {
        /* Diagnostika footer -> NASTROJE (mrizka 6 nastroju, s_view=48). */
        if (s_view == 1 && in_rect(x, y, DIAG_TOOLS_BTN_RECT)) {
            nav_push(1); app_gpsdo_render_tools();
            return true;
        }
        /* MERENI rozcestnik (s_view=44) + NASTROJE (s_view=48) — mrizky dlazdic. */
        /* ⚠️ Tap nastavi i fokus, aby encoder po dotyku pokracoval TAM, kde
         * uzivatel skoncil — dve cesty ovladani se nesmi rozejit. */
        if (s_view == 44) {
            int i = list_hit(&MEAS_LIST, x, y);
            if (i >= 0) { s_focus = (int8_t)i; nav_push(44); MEAS_ITEMS[i].fn(); return true; }
            if (in_rect(x, y, MEAS_LAB_RECT)) { nav_push(44); app_gpsdo_render_lab(); return true; }
        }
        if (s_view == 65) {                     /* LABORATOR */
            int i = list_hit(&LAB_LIST, x, y);
            if (i >= 0) { s_focus = (int8_t)i; nav_push(65); LAB_ITEMS[i].fn(); return true; }
        }
        if (s_view == 64 && vliv_touch(x, y)) return true;     /* okno VYSETROVATEL VLIVU */
        if (s_view == 50) {                     /* NAPOVEDA */
            if (s_help_topic >= 0) { s_help_topic = -1; app_gpsdo_render_help(); return true; }
            for (int i = 0; i < HELP_N; i++) {
                prim_rect_t r = help_rect(i);
                if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) {
                    s_help_topic = (int8_t)i; app_gpsdo_render_help(); return true;
                }
            }
        }
        if (s_view == 49) {                     /* FUNKCE MERENI */
            for (int i = 0; i < FUNC_N; i++) {
                prim_rect_t r = func_rect(i);
                if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) {
                    s_focus = (int8_t)i;
                    if (!func_select(i)) app_gpsdo_render_func();   /* seda -> jen prekresli */
                    return true;
                }
            }
        }
        if (s_view == 48) {
            int i = list_hit(&TOOLS_LIST, x, y);
            if (i >= 0) { s_focus = (int8_t)i; nav_push(48); TOOLS_ITEMS[i].fn(); return true; }
        }
        /* Odchylka xN (s_view=47): cyklus nasobku + NUL (f0 := aktualni f). */
        /* Dvojkanal: volba kanalove operace A+B / A-B / A/B. */
        if (s_view == 46) {
            for (int i = 0; i < DC_OP_N; i++) {
                if (!in_rect(x, y, DC_OP_RECT[i])) continue;
                s_dc_op = (uint8_t)i;
                tap_flash(DC_OP_RECT[i]);
                dualch_ops_draw();          /* zmena varianty -> prekreslit vsechna tri */
                app_gpsdo_render_dualch();  /* dopocita a prekresli radek vysledku */
                return true;
            }
        }
        if (s_view == 14 && in_rect(x, y, REF_CLR_RECT)) {   /* Reference: vynuluj sticky */
            g_si5356_clr_req = 1;
            tap_flash(REF_CLR_RECT);
            return true;
        }
        if (s_view == 47 && in_rect(x, y, DM_MUL_RECT)) {
            s_dm_mul_i = (s_dm_mul_i + 1) % (int)(sizeof DM_MUL / sizeof DM_MUL[0]);
            app_gpsdo_render_devmult();
            return true;
        }
        if (s_view == 47 && in_rect(x, y, DM_NUL_RECT)) {
            s_dm_nom = screen_main_freq_hz();
            app_gpsdo_render_devmult();
            return true;
        }
        if (s_view == 47 && in_rect(x, y, DM_ADRET_RECT)) {   /* -> ADRET: faze normalu */
            nav_push(47); app_gpsdo_render_adret(); return true;
        }
        if (s_view == 54 && adret_touch(x, y)) return true;
        /* UDALOSTI (s_view=55): rezim / vynulovani / akce (nula intervalu, kalibrace zpozdeni). SPOJITE (s_view=56): NUL totalizace. */
        if (s_view == 55) {
            if (in_rect(x, y, EV_MODE_RECT)) {
                s_ev_mode = (uint8_t)((s_ev_mode + 1u) % 3u);
                s_ev_win = 1u; fpga_freq_ev_pair_req(EV_PAIR[s_ev_mode]);
                app_gpsdo_render_events();
                return true;
            }
            if (in_rect(x, y, EV_RST_RECT)) {              /* novy start parovani = vynulovana statistika */
                /* F-0304: bez tap_flash -- obrys jde mimo dirty-rect a tlacitko se po akci neprekresluje (zustal by v jednom ze
                 * tri bufferu); odezvou je vynulovana statistika v okne */
                fpga_freq_ev_pair_req(EV_PAIR[s_ev_mode]);
                return true;
            }
            if (in_rect(x, y, EV_ACT_RECT)) {
                if (s_ev_mode == 0u) {
                    /* F-0297: nula = znamenkova vzdalenost k nejblizsi hrane B (fpga_freq_ti_zero_eval, totez co UART
                     * `fpga ab zero`), jen kdyz plati (n, sigma); drive prumer intervalu, dvojznacny o periodu. Kdyz neplati,
                     * duvod ukazuje radek "korekce". */
                    double zm;
                    if (fpga_freq_ti_offset(NULL)) fpga_freq_ti_offset_set(0.0, 0);
                    else if (fpga_freq_ti_zero_eval(&zm, NULL, NULL) == 1) fpga_freq_ti_offset_set(zm, 1);
                } else if (s_ev_mode == 1u) {
                    s_ev_mode = 2u; s_ev_win = 1u; fpga_freq_ev_pair_req(FPGA_EVP_SKEW);   /* zmerit zpozdeni B-A (B = pin A) */
                } else {
                    /* ZRUSIT KAL. (F-0299): zpozdeni zrusit a kalibraci ukoncit -> zpet na SIRKU PULZU (bez korekce). Ulozeni
                     * z jeste bezici statistiky SKEW blokuje fpga_freq_pw_skew_clear, takze zadny zavod s FpgaTaskem. */
                    fpga_freq_pw_skew_clear();
                    s_ev_mode = 1u; s_ev_win = 1u; fpga_freq_ev_pair_req(FPGA_EVP_PW);
                }
                app_gpsdo_render_events();
                return true;
            }
        }
        if (s_view == 56 && in_rect(x, y, CT_NUL_RECT)) {
            fpga_freq_v3_total_reset();                    /* F-0304: bez tap_flash (viz VYNUL. v okne UDALOSTI) */
            return true;
        }
        /* AUTOKALIBRACE (s_view=57): SPUSTIT = AUTO-CAL + kalibrace TDC (pozadavek pro FpgaTask); ZPOZDENI > a NULA A-B >
         * otevrou okno UDALOSTI v rezimu kalibrace zpozdeni / intervalu A-B (ZPET se vrati sem, nav_push). Bez tap_flash
         * (F-0304): odezvou je radek "TDC kalibrace" (ceka / BEZI / hotovo). */
        if (s_view == 57) {
            if (in_rect(x, y, AK_RUN_RECT)) {
                autocal_run();                             /* souhrn i pro okno KALIBRACE a UART `autocal` */
                ak_tdc_start();
                app_gpsdo_render_autocal();
                return true;
            }
            if (in_rect(x, y, AK_DK_RECT)) { nav_push(57); app_gpsdo_render_denik(); return true; }
            if (in_rect(x, y, AK_WZ_RECT)) {               /* PRUVODCE: TDC -> zpozdeni B-A -> nula A-B -> shrnuti */
                nav_push(57);
                wz_goto(0u);
                return true;
            }
        }
        /* PRUVODCE KALIBRACE (s_view=58): START / OPAKOVAT zahaji mereni kroku, DALSI > / PRESKOCIT > a < PREDCH. meni krok. */
        if (s_view == 58) {
            if (s_wz_step < 3u && in_rect(x, y, WZ_START_RECT)) { wz_start(); app_gpsdo_render_calwiz(); return true; }
            if (s_wz_step < 3u && in_rect(x, y, WZ_NEXT_RECT))  { wz_goto((uint8_t)(s_wz_step + 1u)); return true; }
            if (s_wz_step > 0u && in_rect(x, y, WZ_PREV_RECT))  { wz_goto((uint8_t)(s_wz_step - 1u)); return true; }
        }
        /* System Health footer -> "GRAFY" (Diagnostika + Nastaveni jsou
         * dlazdice v Menu, 2026-08-29). */
        if (s_view == 3 && in_rect(x, y, HEALTH_GRAPH_BTN_RECT)) {   /* Health -> Grafy (#31) */
            nav_push(3); app_gpsdo_render_graphs();
            return true;
        }
        if (s_view == 29) {                                 /* okno Grafy: presety -/+ */
            if (in_rect(x, y, GRAPH_MINUS) && s_graph_idx > 0) {
                s_graph_idx--; s_view = 0xFF;   /* vynut full render (novy footer/okno) */
                app_gpsdo_render_graphs();
                return true;
            }
            if (in_rect(x, y, GRAPH_PLUS) && s_graph_idx < GRAPH_PRESET_N - 1) {
                s_graph_idx++; s_view = 0xFF;
                app_gpsdo_render_graphs();
                return true;
            }
            if (in_rect(x, y, GRAPH_BARS_BTN)) {   /* -> sesterske PREHLED KANALU (bez nav_push) */
                app_gpsdo_render_hbars();
                return true;
            }
            /* Tap na dolni kartu prepne serii OCXO Vc <-> VBAT. Meni se i titulek
             * karty -> vynut PLNY render (stejny vzor jako preset -/+ vyse). */
            if (in_rect(x, y, GRAPH_CARD_V)) {
                s_graph_lo = (uint8_t)((s_graph_lo + 1u) % (GRAPH_PRESETS[s_graph_idx].dlog ? 3u : 2u)); s_view = 0xFF;
                app_gpsdo_render_graphs();
                return true;
            }
        }
        if (s_view == 30 && in_rect(x, y, HBARS_GRAF_BTN)) {   /* PREHLED -> GRAFY (bez nav_push) */
            app_gpsdo_render_graphs();
            return true;
        }
        if (s_view == 41 && in_rect(x, y, ANA_MEAS_BTN)) {     /* ANALYZA -> CITAC (uzavre rotaci) */
            app_gpsdo_render_counter();
            return true;
        }
        if (s_view == 19 && in_rect(x, y, CNT_MEAS_BTN)) {     /* CITAC -> MERENI (sesterske, bez nav_push) */
            app_gpsdo_render_meas();
            return true;
        }
        if (s_view == 1 && in_rect(x, y, DIAG_SENS_RESET_RECT)) {   /* Diagnostika: RESET MIN/MAX */
            sensor_stat_reset_all();
            app_gpsdo_render_diag();
            return true;
        }
        if (s_view == 34) {                                    /* okno MERENI: ovladace */
            if (in_rect(x, y, MEAS_MODE_BTN)) {                /* FREKV <-> PERIODA (meni label -> full render) */
                s_meas_mode ^= 1; s_view = 0xFF; app_gpsdo_render_meas(); return true;
            }
            if (in_rect(x, y, MEAS_UNIT_BTN)) {                /* cyklus jednotky (meni label -> full render) */
                /* Jen Hz/ppm/ppb/ppt (% MP_UNIT_REL=4) — REL je syrovy zlomek
                 * (~1e-9), takze i na 4-5 desetin vyjde vzdy 0; pouzivatel zada
                 * tyto 4. (Puvodni zduvodneni odkazovalo na `fmt_fixed(,4)`,
                 * ktery navic tiskl jen celou cast — viz `fmt_dec_u`.) */
                s_meas_unit = (mp_unit_t)((s_meas_unit + 1) % MP_UNIT_REL);
                s_view = 0xFF; app_gpsdo_render_meas(); return true;
            }
            if (in_rect(x, y, MEAS_RST_BTN)) {                 /* reset statistiky */
                /* Nuluj OBA akumulatory (Hz i periodu) — jinak by prepnuti
                 * rezimu po RESETu ukazalo starou statistiku te druhe veliciny. */
                mp_stats_reset(&s_meas_stats);
                mp_stats_reset(&s_meas_pstats);
                s_meas_min_t = s_meas_max_t = g_uptime_s;
                s_meas_pmin_t = s_meas_pmax_t = g_uptime_s;
                app_gpsdo_render_meas(); return true;
            }
            if (in_rect(x, y, MEAS_PRI_RECT)) {                /* tap: filtr VYP/PRUM/MED */
                s_meas_filt_idx = (uint8_t)((s_meas_filt_idx + 1) % 3);
                meas_filt_apply_idx();
                g_sys_cfg_dirty = 1;                           /* persist v syscfg */
                s_view = 0xFF; app_gpsdo_render_meas(); return true;
            }
            if (in_rect(x, y, MEAS_NOM_RECT)) {                /* tap: nominal auto <-> presety */
                s_meas_nom_idx = (uint8_t)((s_meas_nom_idx + 1) % MEAS_NOM_N);
                g_sys_cfg_dirty = 1;                           /* persist (syscfg shadow-diff) */
                s_view = 0xFF; app_gpsdo_render_meas(); return true;
            }
            if (in_rect(x, y, MEAS_PP_RECT)) {                 /* tap: p2p <-> min/max s casem */
                s_meas_pp_minmax ^= 1u;
                s_view = 0xFF; app_gpsdo_render_meas(); return true;
            }
            if (in_rect(x, y, MEAS_CNT_BTN)) {                 /* MERENI -> ANALYZA (rotace) */
                app_gpsdo_render_analyza(); return true;
            }
        }
        if (s_view == 31) {                                 /* okno MATH / LIMITY: ovladace */
            /* Vsechny zmeny nad LOKALNI kopii `c`; do g_meas_cfg se commitne
             * atomicky az na konci (F-0052). Bez toho preempce mezi zapisy dvou
             * poli (lo/hi, null_ref/null_en) vyda nekonzistentni dvojici cteci
             * uloze (SCPI v UartTasku, IPC/syscfg v defaultTasku). Vzor je shodny
             * se scpi.c a ipc.c; drahe vypocty (meas_math_apply, screen_main_freq_hz)
             * bezi na `c` MIMO kritickou sekci. */
            int hit = 1;
            meas_cfg_t c;
            taskENTER_CRITICAL(); c = g_meas_cfg; taskEXIT_CRITICAL();
            if (in_rect(x, y, MATH_BTN_MATH)) {
                c.math_en = c.math_en ? 0 : 1;
                if (c.limit_en) math_recenter_limits(&c);
            } else if (in_rect(x, y, MATH_BTN_M)) {
                s_math_m_idx = (s_math_m_idx + 1) % MATH_M_N;
                c.m = MATH_M_PRESETS[s_math_m_idx];
                if (c.limit_en) math_recenter_limits(&c);
            } else if (in_rect(x, y, MATH_BTN_BM)) {
                c.b -= MATH_B_STEP;
                if (c.limit_en) math_recenter_limits(&c);
            } else if (in_rect(x, y, MATH_BTN_BP)) {
                c.b += MATH_B_STEP;
                if (c.limit_en) math_recenter_limits(&c);
            } else if (in_rect(x, y, MATH_BTN_NULL)) {
                if (c.null_en) c.null_en = 0;
                else           meas_math_capture_null(&c, screen_main_freq_hz());
                if (c.limit_en) math_recenter_limits(&c);
            } else if (in_rect(x, y, MATH_BTN_LIM)) {
                c.limit_en = c.limit_en ? 0 : 1;
                if (c.limit_en) math_recenter_limits(&c);
            } else if (in_rect(x, y, MATH_BTN_BANDM)) {
                if (s_math_band_idx > 0) s_math_band_idx--;
                math_recenter_limits(&c);
            } else if (in_rect(x, y, MATH_BTN_BANDP)) {
                if (s_math_band_idx < MATH_BAND_N - 1) s_math_band_idx++;
                math_recenter_limits(&c);
            } else if (in_rect(x, y, MATH_BTN_ALRM)) {
                c.alarm_en = c.alarm_en ? 0 : 1;
            } else {
                hit = 0;
            }
            if (hit) {
                taskENTER_CRITICAL(); g_meas_cfg = c; taskEXIT_CRITICAL();
                prim_set_target(&s_fb); prim_reset_clip();
                math_render_controls();
                math_render_live(1);
                present_now();
                return true;
            }
        }
        if (s_view == 7) {                                  /* okno Nastaveni: ovladace */
            /* Partial updaty (latence): prekresli se JEN dotceny ovladac + flip.
             * Cele okno se kresli jen pri vstupu a pri zmene schematu. */
            #define SETTINGS_UPD(fn) do { prim_set_target(&s_fb); prim_reset_clip(); \
                                          fn(); present_now(); } while (0)
            if (in_rect(x, y, DISPNAV_RECT)) { nav_push(7); app_gpsdo_render_display(); return true; }
            if (in_rect(x, y, LANG_RECT)) {                 /* CZ <-> EN (texty postupne) */
                g_lang_en = g_lang_en ? 0 : 1;
                g_sys_cfg_dirty = 1;
                SETTINGS_UPD(settings_upd_lang);
                return true;
            }
            if (in_rect(x, y, ABOUT_RECT)) { nav_push(7); app_gpsdo_render_about(); return true; }
            if (in_rect(x, y, SETUP_ENTER_RECT)) { nav_push(7); app_gpsdo_render_setups(); return true; }
            if (in_rect(x, y, NET_RECT))     { nav_push(7); app_gpsdo_render_net();      return true; }
            if (in_rect(x, y, CASNAV_RECT))  { nav_push(7); app_gpsdo_render_cas();      return true; }
            if (in_rect(x, y, ALRMNAV_RECT)) { nav_push(7); app_gpsdo_render_alarms();   return true; }
            if (in_rect(x, y, KALIBNAV_RECT)){ nav_push(7); app_gpsdo_render_kalib();    return true; }
            if (in_rect(x, y, ANIMNAV_RECT)) { nav_push(7); app_gpsdo_render_anim();     return true; }
            if (in_rect(x, y, GENNAV_RECT))  { nav_push(7); app_gpsdo_render_generator(); return true; }
            if (in_rect(x, y, GPSNAV_RECT))  { nav_push(7); app_gpsdo_render_gpscfg();    return true; }
            #undef SETTINGS_UPD
        }
        if (s_view == 52 && gen_touch(x, y)) return true;   /* okno GENERATOR */
        if (s_view == 53 && in_rect(x, y, GPSCFG_TS_BTN)) { nav_push(53); app_gpsdo_render_tsdelay(); return true; }
        if (s_view == 53 && gpscfg_touch(x, y)) return true;   /* okno NASTAVENI GPS */
        if (s_view == 61 && tsdelay_touch(x, y)) return true;  /* okno ZPOZDENI RAZITEK */
        if (s_view == 62 && stroj_touch(x, y)) return true;    /* okno STROJ CASU */
        if (s_view == 63 && viklo_touch(x, y)) return true;    /* okno VIKLOTEST */
        if (s_view == 66 && denik_touch(x, y)) return true;    /* okno DENIK KALIBRACI */
        if (s_view == 9 && in_rect(x, y, TREND_TMACH_RECT)) { nav_push(9); app_gpsdo_render_stroj(); return true; }
        if (s_view == 43) {                                 /* okno PAMETI */
            /* ⚠️ Jen POZADAVEK — benchmark bezi jednotky sekund a UiTask je hlidany
             * watchdogem (viz membench.h). Behem behu se dalsi stisk ignoruje. */
            if (in_rect(x, y, MEMB_RUN_RECT)) {
                if (!membench_state()->running && g_membench_req == MEMBENCH_REQ_NONE)
                    g_membench_req = MEMBENCH_REQ_RUN;
                tap_flash(MEMB_RUN_RECT);
                return true;
            }
        }
        if (s_view == 37) {                                 /* okno SD KARTA */
            /* FORMAT = DVOJI potvrzeni: 1. stisk armuje, 2. potvrdi, 3. spusti.
             * Kazdy stisk posune stupen; teprve ze stupne 2 se posle pozadavek. */
            if (in_rect(x, y, SD_FORMAT_RECT)) {
                if      (s_sd_fmt_stage == 0) { s_sd_fmt_stage = 1; s_sd_fmt_arm_s = g_uptime_s; }
                else if (s_sd_fmt_stage == 1) { s_sd_fmt_stage = 2; s_sd_fmt_arm_s = g_uptime_s; }
                else { if (g_sd_req == SD_REQ_NONE) g_sd_req = SD_REQ_FORMAT; s_sd_fmt_stage = 0; }
                app_gpsdo_render_sd();                       /* okamzita zmena labelu + varovani */
                return true;
            }
            /* ⚠️ Jen POZADAVEK — blokujici praci dela UartTask (`sd_export_service`).
             * `g_sd_req` se prepise jen kdyz je volny, aby rychly dvojtap
             * nezahodil uz cekajici akci. */
            uint8_t req = 0;
            if      (in_rect(x, y, SD_MOUNT_RECT))
                req = (sd_export_ui_info()->state == SD_EXP_MOUNTED) ? SD_REQ_UNMOUNT : SD_REQ_MOUNT;
            else if (in_rect(x, y, SD_TEST_RECT))   req = SD_REQ_TEST;
            else if (in_rect(x, y, SD_EXPORT_RECT)) req = SD_REQ_EXPORT;
            if (req) {
                if (s_sd_fmt_stage) { s_sd_fmt_stage = 0; app_gpsdo_render_sd(); }  /* jiny tap zrusi armovani formatu */
                if (g_sd_req == SD_REQ_NONE) g_sd_req = req;
                return true;
            }
        }
        if (s_view == 33) {                                 /* okno SESTAVY: slot -/+, uloz/nacti/smaz */
            int redraw = 0, reload = 0;
            if (in_rect(x, y, SET_SLOT_MINUS) && s_setup_slot > 0)
                { s_setup_slot--; s_setup_msg = 0; s_setup_erase_stage = 0; redraw = 1; }
            else if (in_rect(x, y, SET_SLOT_PLUS) && s_setup_slot < SETUP_N-1)
                { s_setup_slot++; s_setup_msg = 0; s_setup_erase_stage = 0; redraw = 1; }
            else if (in_rect(x, y, SETUP_SAVE_RECT))
                { s_setup_msg = setup_save(s_setup_slot) ? 1 : 4; s_setup_erase_stage = 0; redraw = 1; }
            else if (in_rect(x, y, SETUP_ERASE_RECT)) {
                /* SMAZAT = DVOJI potvrzeni (F-0141), stejny vzor jako SD FORMAT:
                 * kazdy stisk posune stupen, teprve ze stupne 2 se opravdu smaze. */
                if      (s_setup_erase_stage == 0) { s_setup_erase_stage = 1; s_setup_erase_arm_s = g_uptime_s; }
                else if (s_setup_erase_stage == 1) { s_setup_erase_stage = 2; s_setup_erase_arm_s = g_uptime_s; }
                else { s_setup_msg = setup_erase(s_setup_slot) ? 3 : 4; s_setup_erase_stage = 0; }
                redraw = 1;
            }
            else if (in_rect(x, y, SETUP_LOAD_RECT))  { reload = setup_load(s_setup_slot) ? 1 : 0;
                                                        s_setup_msg = reload ? 2 : 5;
                                                        s_setup_erase_stage = 0; redraw = 1; }
            if (reload) {   /* nactena sestava muze zmenit tema/jas -> plny refresh jako prepinac schematu */
                ui_theme_select(g_theme_idx);
                screen_main_invalidate();
                screen_main_init();
                s_view = 0xFF;                              /* vynut full render okna v novem tematu */
                app_gpsdo_render_setups();
                return true;
            }
            if (redraw) {
                prim_set_target(&s_fb); prim_reset_clip();
                setups_render_dynamic();
                present_now();
                return true;
            }
        }
        if (s_view == 2 && in_rect(x, y, GPS_SURVEY_BTN)) {   /* GPS -> okno Self-survey */
            nav_push(2); app_gpsdo_render_survey();
            return true;
        }
        /* ⚠️ MUSI byt PRED testem GPS_SAT_RECT nize: karta Druzice zabira
         * x 18..520, karta Prijimac 532..782 — neprekryvaji se, ale poradi
         * drzime kvuli citelnosti (uzsi cil driv). */
        if (s_view == 2 && in_rect(x, y, GPS_QUAL_RECT)) {    /* tap Prijimac -> KVALITA GPS */
            nav_push(2); app_gpsdo_render_gpsq();
            return true;
        }
        if (s_view == 38) {                                   /* KVALITA GPS: preset -/+ */
            if (in_rect(x, y, GPSQ_MINUS)) {
                if (s_gpsq_idx > 0) { s_gpsq_idx--; app_gpsdo_render_gpsq(); }
                return true;
            }
            if (in_rect(x, y, GPSQ_PLUS)) {
                if (s_gpsq_idx < GPSQ_PRESET_N - 1) { s_gpsq_idx++; app_gpsdo_render_gpsq(); }
                return true;
            }
        }
        if (s_view == 2 && in_rect(x, y, GPS_SAT_RECT)) {  /* GPS: prepni bargraf <-> sky plot */
            s_gps_polar = !s_gps_polar;
            app_gpsdo_render_gps();                        /* change-key prekresli kartu Druzice */
            return true;
        }
        if (s_view == 32 && in_rect(x, y, SURVEY_BTN)) {   /* Self-survey: START/STOP */
            if (s_survey.active) survey_stop(); else survey_start();
            prim_set_target(&s_fb); prim_reset_clip();
            ui_button_t tg = {.rect = SURVEY_BTN,
                              .variant = s_survey.active ? UI_BUTTON_STOP : UI_BUTTON_RUN,
                              .label = s_survey.active ? "STOP" : "SPUSTIT"};   /* label=AKCE (F-0141) */
            ui_button_render(&tg);
            present_now();
            return true;
        }
        if (s_view == 24 && in_rect(x, y, ANIM_TOGGLE_RECT)) {   /* Animace: globalni ZAP/VYP */
            /* ⚠️ tap_flash az PO precteni stavu by nesvitilo pri VYP->ZAP prechodu
             * (gate g_anim_enabled=0). Flashni PRED zmenou stavu podle STAREHO. */
            tap_flash(ANIM_TOGGLE_RECT);
            g_anim_enabled = g_anim_enabled ? 0 : 1;
            g_sys_cfg_dirty = 1;
            prim_set_target(&s_fb);
            prim_reset_clip();
            anim_toggle_redraw();
            present_now();
            return true;
        }
        if (s_view == 24 && in_rect(x, y, ANIM_FX_RECT)) {     /* -> prepinace grafickych efektu */
            nav_push(24);
            app_gpsdo_render_efekty();
            return true;
        }
        if (s_view == 27) {                                    /* EFEKTY: prepni bit efektu */
            for (int i = 0; i < 6; i++)
                if (in_rect(x, y, FX_ITEMS[i].rect)) {
                    g_fx_enabled ^= FX_ITEMS[i].bit;           /* persist syscfg flash (debounced) */
                    prim_set_target(&s_fb); prim_reset_clip();
                    fx_btn_render(i);
                    present_now();
                    return true;
                }
        }
        if (s_view == 12) {                                /* Menu rozcestnik: dlazdice + Restart */
            if (in_rect(x, y, MENU_HELP_RECT)) {
                s_help_topic = -1; s_focus = 0;
                nav_push(12); app_gpsdo_render_help(); return true;
            }
            if (in_rect(x, y, MENU_RESTART_RECT)) {
                app_gpsdo_render_confirm_restart();        /* potvrzeni (bez nav_push) */
                return true;
            }
            int i = list_hit(&MENU_LIST, x, y);
            if (i >= 0) { s_focus = (int8_t)i; nav_push(12); MENU_ITEMS[i].fn(); return true; }
        }
        if (s_view == 13) {                                /* potvrzeni restartu = MODAL */
            if (in_rect(x, y, CONFIRM_YES)) { g_reboot_req = 1; return true; }   /* Ano -> defaultTask reset */
            if (in_rect(x, y, CONFIRM_NO))  { app_gpsdo_render_menu(); return true; }  /* Ne -> zpet do Menu */
            /* ⚠️ Modal: vsechny ostatni tapy polykame. Bez tohohle returnu se
             * propadly az na spolecny BACK_RECT nize — a ten je v tomhle okne
             * NEVIDITELNY (dialog nekresli window_chrome), takze vpravo dole byl
             * slepy hotspot, ktery dialog zrusil. Zavrit ho jde jen pres NE. */
            return false;
        }
        if (s_view == 9 && in_rect(x, y, TREND_RESET_RECT)) {   /* RESET TRENDU: dvoji stisk */
            if (!s_trend_rst_armed) {
                s_trend_rst_armed = 1u; s_trend_rst_t = g_uptime_s;   /* prvni stisk jen armuje */
            } else {
                s_trend_rst_armed = 0u;
                screen_main_stats_reset();                            /* UiTask vlastni statistiku -> primo */
                xcov_app_reset();
            }
            prim_set_target(&s_fb); prim_reset_clip();
            render_trend_scale_btns();                                /* prekresli tlacitko */
            screen_main_render_trend_big((prim_rect_t){(int16_t)(DG_LX + 8), 96, (int16_t)(764 - 16), 300});
            present_now();
            return true;
        }
        if (s_view == 9) {                                 /* trend: relativni +/- casove okno */
            int step = 0;
            if (in_rect(x, y, TREND_MINUS)) step = -1;
            else if (in_rect(x, y, TREND_PLUS)) step = +1;
            if (step) {
                tap_flash(step < 0 ? TREND_MINUS : TREND_PLUS); /* render_trend_scale_btns nize prekresli tlacitka -> bez ducha */
                trend_secs_step(step);
                prim_set_target(&s_fb); prim_reset_clip();
                render_trend_scale_btns();                 /* prekresli hodnotu okna */
                screen_main_render_trend_big((prim_rect_t){(int16_t)(DG_LX + 8), 96,
                                                           (int16_t)(764 - 16), 300});
                present_now();
                return true;
            }
        }
        if (s_view == 6 && in_rect(x, y, LOGY_RECT)) {     /* histogram: prepni lin/log Y */
            screen_main_hist_toggle_logy();
            app_gpsdo_render_histogram();   /* zmena osy zmeni change-key -> prekresli */
            return true;
        }
        if (s_view == 6 && in_rect(x, y, DETREND_RECT)) {  /* histogram: odecet trendu <-> surova rada */
            screen_main_hist_toggle_detrend();
            app_gpsdo_render_histogram();
            return true;
        }
        /* Sdilene zalozky ALLAN/HIST/SPEKTR (bez nav_push — BACK z libovolneho
         * vede tam, odkud byla trojice otevrena, ne k sobe navzajem). */
        if ((s_view == 23 || s_view == 6 || s_view == 26) && in_rect(x, y, VIEW_TABS_RECT)) {
            int active = (s_view == 23) ? 0 : (s_view == 6) ? 1 : 2;
            ui_segmented_t tb = {.rect = VIEW_TABS_RECT, .labels = VIEW_TAB_LABELS,
                                 .n = 3, .selected = (uint8_t)active};
            int seg = ui_segmented_hit(&tb, x, y);
            if (seg >= 0 && seg != active) {
                if (seg == 0)      app_gpsdo_render_allan();
                else if (seg == 1) app_gpsdo_render_histogram();
                else               app_gpsdo_render_waterfall();
            }
            return true;
        }
        if (s_view == 45 && in_rect(x, y, GP_SEG_RECT)) {         /* GPSDO: prepinac TIE / y / KOD */
            ui_segmented_t sg = {.rect = GP_SEG_RECT, .labels = GP_SEG_LBL, .n = 3, .selected = s_gp_mode};
            int seg = ui_segmented_hit(&sg, x, y);
            if (seg >= 0 && seg != s_gp_mode) { s_gp_mode = (uint8_t)seg; app_gpsdo_render_ti(); }
            return true;
        }
        if (s_view == 23 && in_rect(x, y, ALLAN_RESET_RECT)) {    /* RESET ALLAN: dvoji stisk */
            if (!s_allan_rst_armed) {
                s_allan_rst_armed = 1u; s_allan_rst_t = g_uptime_s;   /* prvni stisk jen armuje */
            } else {
                s_allan_rst_armed = 0u;
                screen_main_stats_reset();                        /* UiTask vlastni statistiku -> primo */
                xcov_app_reset();                                 /* #460: i krizova kovariance */
            }
            app_gpsdo_render_allan();                             /* prekresli tlacitko (a graf po resetu) */
            return true;
        }
        if (s_view == 23 && in_rect(x, y, ALLAN_WIN_RECT)) {      /* V3: prepinac pohledu VSE / OKNO */
            /* VSE -> OKNO -> RAW -> A×B -> VSE; prvni vstup do A×B zapne sber (bezi dal i po prepnuti) */
            if (s_allan_x) { s_allan_x = 0u; screen_main_set_allan_win(0); }
            else if (screen_main_allan_win() == 2) { s_allan_x = 1u; screen_main_set_allan_win(0); xcov_app_enable(1u); }
            else screen_main_set_allan_win(screen_main_allan_win() + 1);
            app_gpsdo_render_allan();
            return true;
        }
        if (s_view == 23 && in_rect(x, y, ALLAN_METRIC_RECT)) {   /* prepinac ADEV/TDEV/MTIE */
            ui_segmented_t sc = {.rect = ALLAN_METRIC_RECT, .labels = ALLAN_METRIC_SEG,
                                 .n = 5, .selected = (uint8_t)screen_main_allan_metric()};
            int seg = ui_segmented_hit(&sc, x, y);
            if (seg >= 0 && (seg != screen_main_allan_metric() || s_allan_x)) {
                s_allan_x = 0u;                                 /* volba metriky opousti pohled A×B */
                screen_main_set_allan_metric(seg);
                prim_set_target(&s_fb); prim_reset_clip();
                allan_metric_render();                          /* prekresli prepinac */
                screen_main_render_allan_big(HIST_PLOT_RECT);   /* graf pro novou metriku */
                screen_main_render_stats_table(HIST_TABLE_RECT);
                allan_reset_btn_render();
                present_now();
            }
            return true;
        }
        if (s_view == 20 && in_rect(x, y, ST_RUN_RECT)) {  /* Selftest: spustit znovu */
            run_selftests();                /* pure-logic (~ms), bezpecne z UiTasku */
            s_selftest_runs++;              /* viditelna zpetna vazba (vysledek se nemeni) */
            s_selftest_last_s = g_uptime_s;
            app_gpsdo_render_selftest();    /* prekresli per-test vysledky */
            return true;
        }
        if (s_view == 36) {                                /* Displej: jas + auto-dim */
            #define DISP_UPD(fn) do { prim_set_target(&s_fb); prim_reset_clip();                                       fn(); present_now(); } while (0)
            /* Jas se meni OKAMZITE (HW backlight); bar jen dostane novy cil a
             * plynule ho dojede (settings_tick_jas @20 Hz). Prvni krok hned tady,
             * aby stisk mel viditelnou odezvu. */
            if (in_rect(x, y, BR_MINUS)) { brightness_step(-26); DISP_UPD(settings_tick_jas); return true; }
            if (in_rect(x, y, BR_PLUS))  { brightness_step(+26); DISP_UPD(settings_tick_jas); return true; }
            if (in_rect(x, y, ADEN_RECT)) {
                g_autodim_en = g_autodim_en ? 0 : 1; g_sys_cfg_dirty = 1;
                DISP_UPD(settings_upd_dim); return true;
            }
            if (in_rect(x, y, DIM_MINUS)) { autodim_step(-1); DISP_UPD(settings_upd_dim); return true; }
            if (in_rect(x, y, DIM_PLUS))  { autodim_step(+1); DISP_UPD(settings_upd_dim); return true; }
            if (in_rect(x, y, THEME_RECT)) {                /* cyklus schemat: tmave->svetle->stredni->obrys->kontrast */
                g_theme_idx = (uint8_t)((g_theme_idx + 1u) % UI_THEME_COUNT);
                g_sys_cfg_dirty = 1;
                ui_theme_select(g_theme_idx);
                /* ⚠️ `bg_cache` je predrenderovane ve STARYCH barvach — bez tohohle
                 * by nove schema platilo jen na cerstve kreslene prvky. */
                screen_main_invalidate();
                screen_main_init();
                app_gpsdo_render_display();                 /* prekreslit v novych barvach */
                return true;
            }
            if (in_rect(x, y, LAYOUT_RECT)) {               /* HYBRIDNI <-> KLASICKE */
                screen_main_set_layout_classic(!screen_main_layout_is_classic());
                g_sys_cfg_dirty = 1;                        /* persist do W25Q (debounced) */
                /* ⚠️ Meni se cela geometrie mrizky, takze pri navratu na hlavni
                 * obrazovku MUSI probehnout plny render — partial redraw by nechal
                 * na obrazovce kusy predchoziho rozlozeni. `screen_main_render`
                 * zavola `app_gpsdo_render_main` pri nav_back sam; tady staci
                 * zneplatnit cache, aby se prekreslilo i pozadi karet. */
                screen_main_invalidate();
                screen_main_init();
                tap_flash(LAYOUT_RECT);
                DISP_UPD(settings_upd_layout);
                return true;
            }
            if (in_rect(x, y, ALLAN_DENS_RECT)) {           /* 3 -> 5 -> 9 bodu na dekadu */
                screen_main_set_allan_density((screen_main_allan_density() + 1) % 3);
                g_sys_cfg_dirty = 1;                        /* persist do W25Q (debounced) */
                /* Graf se prekresli sam: hlavni obrazovka pri navratu plnym renderem,
                 * okno ALLAN pri otevreni. */
                DISP_UPD(settings_upd_allan);
                return true;
            }
            #undef DISP_UPD
        }
        if (s_view == 18 && in_rect(x, y, MUTE_RECT)) {    /* Alarmy: zvuk zap/vyp */
            g_sound_muted = g_sound_muted ? 0 : 1;
            g_sys_cfg_dirty = 1;
            prim_set_target(&s_fb); prim_reset_clip();
            settings_upd_mute(); present_now();
            return true;
        }
        if (s_view == 35) {                                /* Sit: DHCP + staticka adresa */
            int hit = 0;
            if (in_rect(x, y, NET_DHCP_RECT))       { g_net_dhcp = g_net_dhcp ? 0u : 1u; hit = 1; }
            else if (in_rect(x, y, NET_FIELD_RECT)) { s_net_field = (uint8_t)((s_net_field + 1u) % 3u); hit = 1; }
            else if (in_rect(x, y, NET_OCT_RECT))   { s_net_oct   = (uint8_t)((s_net_oct + 1u) % 4u);  hit = 1; }
            else if (in_rect(x, y, NET_MINUS_RECT) || in_rect(x, y, NET_PLUS_RECT)) {
                /* Krok po jednotkach vybraneho oktetu, wrap 0..255 (bez preteceni
                 * do sousedniho oktetu — uzivatel meni prave jeden bajt). */
                volatile uint32_t *f = net_field_ptr();
                unsigned sh = (unsigned)(24 - 8 * s_net_oct);
                uint32_t cur = (*f >> sh) & 0xFFu;
                cur = in_rect(x, y, NET_PLUS_RECT) ? ((cur + 1u) & 0xFFu)
                                                   : ((cur + 255u) & 0xFFu);
                *f = (*f & ~(0xFFu << sh)) | (cur << sh);
                hit = 1;
            }
            if (hit) {
                g_sys_cfg_dirty = 1;   /* debounced zapis do W25Q (syscfg_flash_tick) */
                prim_set_target(&s_fb); prim_reset_clip();
                net_upd_values(); present_now();
                return true;
            }
        }
        if (s_view == 35 && in_rect(x, y, NET_ACCESS_RECT)) {   /* Sit -> Pristup */
            nav_push(35); app_gpsdo_render_access(); return true;
        }
        if (s_view == 35 && in_rect(x, y, NET_SVC_RECT)) {      /* Sit -> Sitove sluzby */
            nav_push(35); app_gpsdo_render_netsvc(); return true;
        }
        if (s_view == 35 && in_rect(x, y, NET_DIAG_RECT)) {     /* Sit -> Diagnostika (v1.5.0) */
            nav_push(35); app_gpsdo_render_netdiag(); return true;
        }
        if (s_view == 60 && in_rect(x, y, ND_TDR_RECT)) {       /* Diagnostika: TEST KABELU */
            if (!s_nd_tdr_busy && g_ipc.eth.valid) {
                s_nd_tdr_req = (uint8_t)(g_ipc.eth.tdr_done + 1u);
                g_ipc.eth.tdr_req = s_nd_tdr_req;
                s_nd_tdr_busy = 1u;
                s_nd_tdr_t0 = HAL_GetTick();
                nd_tdr_btn(); present_now();
            }
            return true;
        }
        if (s_view == 59) {                                /* Sitove sluzby: rozbalovaci seznam (v1.5.7) */
            int hit = 0, full = 0, row = -1, ctl = 0;
            for (unsigned i = 0; i < NS_N && !hit; i++) {
                if (in_rect(x, y, ns_name_rect(i))) {          /* rozbalit / sbalit */
                    s_ns_sel = (s_ns_sel == i) ? (uint8_t)NS_NONE : (uint8_t)i; s_ns_fld = 0u; s_ns_step = 0u;
                    hit = 1; full = 1;
                } else if (in_rect(x, y, ns_tog_rect(i))) {    /* ZAPNOUT / VYPNOUT teto sluzby */
                    g_netsvc.flags ^= NS_FLAG[i]; g_sys_cfg_dirty = 1; hit = 1; row = (int)i;
                }
            }
            if (!hit && ns_kind() != 0xFFu) {
                if (in_rect(x, y, ns_fld_rect()))       { s_ns_fld = (uint8_t)((s_ns_fld + 1u) % NS_NFLD[s_ns_sel]); s_ns_step = 0u; hit = 1; ctl = 1; }
                else if (in_rect(x, y, ns_step_rect())) { s_ns_step = (uint8_t)((s_ns_step + 1u) % ns_nsteps()); hit = 1; ctl = 1; }
                else if (in_rect(x, y, ns_minus_rect()) || in_rect(x, y, ns_plus_rect())) {
                    const int up = in_rect(x, y, ns_plus_rect());
                    ipc_target_t *t = ns_target(); const uint8_t kind = ns_kind();
                    if (kind == NF_OFFSET) {
                        int v = (int)g_netsvc.ntp_offset_ms + (up ? 1 : -1) * (int)ns_stepval();
                        g_netsvc.ntp_offset_ms = (int16_t)(v < -2000 ? -2000 : v > 2000 ? 2000 : v);
                    } else if (t && kind == NF_IP) {
                        t->ip[s_ns_step & 3u] = (uint8_t)(up ? t->ip[s_ns_step & 3u] + 1u : t->ip[s_ns_step & 3u] - 1u);   /* wrap 0..255 jednoho oktetu */
                    } else if (t && kind == NF_PORT) {
                        int v = (int)t->port + (up ? 1 : -1) * (int)ns_stepval();
                        t->port = (uint16_t)(v < 1 ? 1 : v > 65535 ? 65535 : v);
                    } else if (t && kind == NF_PERIOD) {
                        int v = (int)t->period_s + (up ? 1 : -1) * (int)(s_ns_step ? 10u : 1u);
                        t->period_s = (uint16_t)(v < 1 ? 1 : v > 3600 ? 3600 : v);
                    }
                    g_sys_cfg_dirty = 1; hit = 1; ctl = 1;
                }
            }
            if (hit) {
                prim_set_target(&s_fb); prim_reset_clip();
                if (full)          ns_draw_full();
                else if (row >= 0) ns_row_draw((unsigned)row);
                else if (ctl)      ns_ctl_draw();
                present_now();
                return true;
            }
        }
        if (s_view == 42) {                                /* Pristup: prepinac + nove heslo */
            if (in_rect(x, y, ACC_TOGGLE_RECT)) {
                tap_flash(ACC_TOGGLE_RECT);
                g_web_ctrl_en = g_web_ctrl_en ? 0u : 1u;
                g_sys_cfg_dirty = 1;
                /* Prvni povoleni bez hesla by nechalo pristroj otevreny — vygeneruj ho. */
                if (g_web_ctrl_en && !g_web_pass[0]) web_gen_password();
                prim_set_target(&s_fb); prim_reset_clip();
                acc_upd_values(); present_now();
                return true;
            }
            if (in_rect(x, y, ACC_NOPASS_RECT)) {              /* F-0315: heslo vyp/zap (jen pri povolenem ovladani) */
                tap_flash(ACC_NOPASS_RECT);
                if (g_web_ctrl_en) {
                    g_web_ctrl_en = (g_web_ctrl_en == 2u) ? 1u : 2u;
                    if (g_web_ctrl_en == 1u && !g_web_pass[0]) web_gen_password();
                    g_sys_cfg_dirty = 1;
                }
                prim_set_target(&s_fb); prim_reset_clip();
                acc_upd_values(); present_now();
                return true;
            }
            if (in_rect(x, y, ACC_NEWPASS_RECT)) {
                tap_flash(ACC_NEWPASS_RECT);
                web_gen_password();
                prim_set_target(&s_fb); prim_reset_clip();
                acc_upd_values(); present_now();
                return true;
            }
        }
        if (s_view == 22) {                                /* Cas: AUTO/RUCNI + posun -/+ */
            #define CAS_UPD() do { prim_set_target(&s_fb); prim_reset_clip(); \
                                   cas_upd_mode(); present_now(); } while (0)
            if (in_rect(x, y, TZ_AUTO_RECT)) {
                tap_flash(TZ_AUTO_RECT); /* cas_upd_mode nize prekresli tlacitko -> bez ducha */
                g_tz_auto = g_tz_auto ? 0 : 1;
                g_sys_cfg_dirty = 1;
                CAS_UPD();
                return true;
            }
            if (in_rect(x, y, TZ_MINUS)) { tz_step(-1); CAS_UPD(); return true; }
            if (in_rect(x, y, TZ_PLUS))  { tz_step(+1); CAS_UPD(); return true; }
            #undef CAS_UPD
        }
        if (s_view == 51 && in_rect(x, y, EL_ERASE_RECT)) {    /* CHYBY: SMAZAT, dvoji potvrzeni */
            /* Auto-zruseni armovani po timeoutu resi az dalsi tap/render —
             * kontroluje se tady, aby po 6 s klidu zacinalo znovu od 1/2. */
            if (s_el_erase_stage && (g_uptime_s - s_el_erase_arm_s) >= DL_ERASE_TIMEOUT_S)
                s_el_erase_stage = 0;
            s_el_erase_arm_s = g_uptime_s;
            if (s_el_erase_stage < 2u) {
                s_el_erase_stage++;
            } else {
                /* ⚠️ 64 sektoru = az nekolik sekund. UiTask ma watchdog heartbeat,
                 * ale `w25q wait_ready` ustupuje scheduleru (od 2026-07-20), takze
                 * to neni spin — heartbeat bezi dal. */
                /* ⚠️ NE primo: 64 sektoru = jednotky sekund a UiTask ma
                 * watchdog heartbeat. Praci udela UartTask. */
                g_errlog_erase_req = 1;
                s_el_erase_stage = 0;
            }
            prim_set_target(&s_fb); prim_reset_clip();
            app_gpsdo_render_errlog();
            present_now();
            return true;
        }
        if (s_view == 17 && in_rect(x, y, DL_STORE_RECT)) {    /* Datalog: cyklus uloziste */
            if (s_dl_erase_stage) s_dl_erase_stage = 0;
            tap_flash(DL_STORE_RECT);
            /* ⚠️ `datalog_set_store` dela RE-INIT (najde hlavu na novem mediu),
             * takze to chvili trva — proto hned potom plny redraw okna. */
            /* ⚠️ NE primo: `datalog_set_store` dela re-init se skenem hlavy
             * pres desetitisice zaznamu — v UiTasku to vypadalo jako mrtve
             * tlacitko. Praci udela UartTask (`qspi_req_service`). */
            g_datalog_store_req = (uint8_t)((datalog_get_store() + 1u) % 3u);
            prim_set_target(&s_fb); prim_reset_clip();
            app_gpsdo_render_datalog();
            present_now();
            return true;
        }
        if (s_view == 17 && (in_rect(x, y, DL_INT_DN_RECT) || in_rect(x, y, DL_INT_UP_RECT))) {
            int up = in_rect(x, y, DL_INT_UP_RECT);
            if (s_dl_erase_stage) s_dl_erase_stage = 0;
            tap_flash(up ? DL_INT_UP_RECT : DL_INT_DN_RECT);
            int i = dl_int_idx() + (up ? 1 : -1);
            if (i < 0) i = 0;
            if (i >= DL_INT_N) i = DL_INT_N - 1;
            g_datalog_period_req = DL_INT_PRESETS[i];   /* provede UartTask */
            prim_set_target(&s_fb); prim_reset_clip();
            app_gpsdo_render_datalog();   /* prepocita i radek Kapacita (dni) */
            present_now();
            return true;
        }
        if (s_view == 17 && in_rect(x, y, DL_TOGGLE_RECT)) {   /* Datalog: ZAPNOUT/VYPNOUT */
            if (s_dl_erase_stage) s_dl_erase_stage = 0;   /* jiny tap zrusi armovani smazani */
            datalog_set_enabled(!datalog_enabled());
            /* Persist resi syscfg_flash_tick sam: jeho shadow-diff porovnava CELY
             * blob (vcetne datalog_en), takze zmenu zachyti bez explicitniho
             * dirty priznaku. BKP (DR2/DR6) datalog_en nenese — je jen ve flash. */
            /* Meni se i tlacitko + popisky -> vynut PLNY render okna. window_first()
             * pozna "prvni vstup" podle zmeny s_view, takze ho docasne zneplatnime. */
            s_view = -1;
            app_gpsdo_render_datalog();
            return true;
        }
        if (s_view == 17 && in_rect(x, y, DL_ERASE_RECT)) {    /* Datalog: SMAZAT LOG, dvoji potvrzeni */
            if      (s_dl_erase_stage == 0) { s_dl_erase_stage = 1; s_dl_erase_arm_s = g_uptime_s; }
            else if (s_dl_erase_stage == 1) { s_dl_erase_stage = 2; s_dl_erase_arm_s = g_uptime_s; }
            else {
                /* Jen pozadavek — blokujici erase (az minuty) dela UartTask,
                 * viz datalog_erase_service(). Nepretez uz cekajici pozadavek. */
                if (!g_datalog_erase_req) g_datalog_erase_req = 1;
                s_dl_erase_stage = 0;
            }
            app_gpsdo_render_datalog();                        /* okamzita zmena labelu + varovani */
            return true;
        }
        if (s_view == 18 && in_rect(x, y, ALARM_RESET_RECT)) {  /* Alarmy: RESET STATISTIK */
            screen_main_stats_reset();   /* Allan/Histogram/Trend — bezi primo, jsme v UiTasku */
            xcov_app_reset();
            alarm_reset_counters();
            app_gpsdo_render_alarms();
            return true;
        }
        if (s_view == 18 && in_rect(x, y, ALARM_THR_RECT)) {    /* Alarmy -> okno PRAHY */
            nav_push(18); app_gpsdo_render_prahy();
            return true;
        }
        if (s_view == 15 && in_rect(x, y, KALIB_WIZ_RECT)) {    /* Kalibrace -> PRUVODCE */
            nav_push(15); app_gpsdo_render_wizard();
            return true;
        }
        if (s_view == 40) {                                     /* PRUVODCE KALIBRACI */
            if (in_rect(x, y, WIZ_BRANCH_RECT)) {               /* prepni 12V <-> 5V */
                s_wiz_br = (s_wiz_br + 1) % WIZ_BRANCH_N;
                wiz_reset_target();                             /* cil vzdy od aktualne merene */
                app_gpsdo_render_wizard(); return true;
            }
            if (in_rect(x, y, WIZ_MINUS) || in_rect(x, y, WIZ_PLUS)) {
                float dir = in_rect(x, y, WIZ_PLUS) ? 1.0f : -1.0f;
                s_wiz_target += dir * 1.0f * pm_hold_mult();   /* 1 mV, pri drzeni x10/x100/x1000 */
                /* Rozsah cile: 1 mV .. 30 V. Dopocteny gain se stejne kontroluje proti lo/hi vetve
                 * (wiz_new_gain), takze nesmyslny cil jen zobrazi „mimo rozsah". Drive +-20 % kolem
                 * jmenovite hodnoty — to nestacilo na Vc (75 mV proti 315 mV) ani VBUS (12 V proti 5 V). */
                if (s_wiz_target < 1.0f)     s_wiz_target = 1.0f;
                if (s_wiz_target > 30000.0f) s_wiz_target = 30000.0f;
                app_gpsdo_render_wizard(); return true;
            }
            if (in_rect(x, y, WIZ_APPLY_RECT)) {                /* dopocitany gain -> g_calib */
                float g = wiz_new_gain();
                if (g > 0.0f) *WIZ_BR[s_wiz_br].gain = g;       /* projevi se hned v SensorsTask */
                app_gpsdo_render_wizard(); return true;
            }
            if (in_rect(x, y, WIZ_SAVE_RECT)) {                 /* persist do W25Q CALIB */
                /* calib_save() blokuje ~stovky ms a UiTask po tu dobu nekresli —
                 * stejny duvod jako u ULOZIT v Kalibraci: nejdriv napis + flip. */
                prim_set_target(&s_fb);
                prim_reset_clip();
                bg_restore((prim_rect_t){DG_LLBL, 366, 620, 28});   /* U12 */
                prim_draw_text((prim_point_t){DG_LLBL, 388}, "Ukládám do W25Q...",
                               &ui_font_sans_18, UI_COLOR_WARN, PRIM_ALIGN_LEFT);
                present_now();
                bool ok = calib_save();
                bg_restore((prim_rect_t){DG_LLBL, 366, 620, 28});   /* U12 */
                prim_draw_text((prim_point_t){DG_LLBL, 388},
                               ok ? "Uloženo do W25Q." : "ULOŽENÍ SELHALO: viz konzole.",
                               &ui_font_sans_18, ok ? UI_COLOR_OK : UI_COLOR_BAD, PRIM_ALIGN_LEFT);
                present_now();
                return true;
            }
        }
        if (s_view == 39) {                                     /* okno PRAHY: ZAP/VYP + -/+ */
            for (int i = 0; i < THR_ROWS; i++) {
                if (in_rect(x, y, THR_ROW_EN[i])) {
                    /* Radky 1+2 (OCXO dolni/horni) sdili jeden prepinac — pasmo
                     * se nezapina po pulkach. */
                    if      (i == 0) g_mon_cfg.vbat_en = !g_mon_cfg.vbat_en;
                    else if (i == 3) g_mon_cfg.adev_en = !g_mon_cfg.adev_en;
                    else             g_mon_cfg.ocxo_en = !g_mon_cfg.ocxo_en;
                    app_gpsdo_render_prahy(); return true;
                }
                if (in_rect(x, y, THR_ROW_MINUS[i])) { thr_step(i, -1); app_gpsdo_render_prahy(); return true; }
                if (in_rect(x, y, THR_ROW_PLUS[i]))  { thr_step(i, +1); app_gpsdo_render_prahy(); return true; }
            }
        }
        if (s_view == 15) {                                /* Kalibrace: -/+ na 5 radcich + ULOZIT */
            for (int i = 0; i < KALIB_ROW_N; i++) {
                int16_t yy = KALIB_ROWS[i].y;
                /* _hit (ne _rect): vizual zustava 50x34, dotykovy cil je vetsi. */
                if (in_rect(x, y, kalib_minus_hit(yy))) { kalib_step(i, -1); return true; }
                if (in_rect(x, y, kalib_plus_hit(yy)))  { kalib_step(i, +1); return true; }
            }
            if (in_rect(x, y, KALIB_SAVE_RECT)) {
                /* calib_save() = erase+zapis sektoru W25Q, blokuje ~stovky ms
                 * a po tu dobu UiTask nekresli. Bez odezvy to vypada jako
                 * "tlacitko nereaguje" a uzivatel tapne znovu -> proto NEJDRIV
                 * vykreslit "Ukladam..." a FLIPNOUT, teprve pak zapisovat. */
                prim_set_target(&s_fb);
                prim_reset_clip();
                kalib_status_redraw("Ukládám do W25Q...", UI_COLOR_WARN);
                /* ⚠️ item 6 (spinner): calib_save() nize je JEDNO blokujici
                 * volani (w25q_store_write = erase+payload+hlavicka, viz
                 * w25q_store.c) bez zadneho yield bodu, ktery by šel odsud
                 * vyuzit — UiTask je pak jednovlaknove zaseknuty uvnitr
                 * calib_save() az do navratu, takze SKUTECNY vicesnimkovy
                 * spin behem zapisu neni mozny bez zasahu do sdileneho (a
                 * power-safety kriticky serazeneho) w25q_store. Misto
                 * predstirane animace je tu aspon staticka ikona (otoceni
                 * se meni mezi jednotlivymi stisky ULOZIT, ne behem jednoho). */
                int16_t tw = prim_text_width("Ukládám do W25Q...", &ui_font_sans_16);
                s_kalib_spin_frame++;
                int16_t ang = (int16_t)((s_kalib_spin_frame * 47u) % 360u);
                prim_draw_arc((prim_point_t){(int16_t)(DG_LLBL + tw + 20), 396}, 8, 3,
                             UI_COLOR_WARN, ang, 270);
                present_now();
                bool ok = calib_save();
                /* dtext uvnitr kalib_status_redraw si oblast nejdriv vyplni
                 * (fill_rect) -> mark_dirty sedi a copy-forward pres 3 buffery
                 * je v poradku i pro tenhle druhy, castecny redraw (smaze i
                 * spinner ikonu, ktera lezi uvnitr stejneho clear boxu). */
                kalib_status_redraw(ok ? "Uloženo do W25Q." : "Chyba zápisu do flash!",
                                    ok ? UI_COLOR_OK : UI_COLOR_BAD);
                present_now();
                return true;
            }
            if (in_rect(x, y, KALIB_AUTOCAL_RECT)) {   /* self-check referenci/napajeni */
                autocal_run();
                prim_set_target(&s_fb); prim_reset_clip();
                ac_result_t w = AC_PASS;
                ac_result_t ch[4] = { g_autocal.vref, g_autocal.rail12, g_autocal.rail5, g_autocal.vbat };
                for (int i = 0; i < 4; i++) if (ch[i] > w && ch[i] != AC_NA) w = ch[i];
                prim_color_t col = (w == AC_FAIL) ? UI_COLOR_BAD : (w == AC_WARN) ? UI_COLOR_WARN : UI_COLOR_OK;
                kalib_status_redraw(autocal_summary(), col);
                present_now();
                return true;
            }
        }
        if (in_rect(x, y, BACK_RECT)) { nav_back(); return true; }   /* zpet k tomu, odkud otevreno */
    }
    return false;
}
