/**
 * @file screen_main.c
 * @brief GPSDO main screen layout (libui composition).
 *
 * screen_main_init() pre-renders the static background (radial gradient + header
 * chrome) into a cache and is allowed direct libprim access for that boot-time
 * work. screen_main_render() composes ui_* components and renders the big number
 * directly over the background (no opaque cache block → no seam, no crop).
 *
 * All buffers are RGB565; libprim composites in ARGB and packs to RGB565.
 */

#include "screen_main.h"
#include "../anim.h"  /* anim_t/anim_reset/anim_set/anim_step — sdileno s app_gpsdo.c */
#include <ui/ui.h>
#include "sensor_stat.h"   /* g_sensors[] — agregace chyb do SYS pilulky */
#include "alarm.h"         /* g_mon_*_bad — prahovy monitor v SYS pilulce */
#include "syscfg.h"        /* syscfg_storage_ready_count — nepripravene uloziste v SYS pilulce (F-0098) */
#include "freertos_shared.h"  /* g_freq_x100000/seq/valid/stale — realny kmitocet z FpgaTasku (#1) */
#include "fx_flags.h"      /* g_fx_enabled + FX_* — graficke efekty (SYS xfade, glow, spark fill, allan conf) */
#include "phase_noise.h"   /* pn_compute — L(f) fazovy sum z ringu s_y[] (#45) */
#include "meas_present.h"  /* MP_TDC_PS — jediny zdroj kroku TDC (sdileny s CM4/webem) */
#include "gpsdo.h"         /* gpsdo_get — stav smycky pro nejistotu reference (mp_ref_ppb) */
#include "../hal/stm32/prim_stm32_hal.h"  /* prim_stm32_fb_count — guardy „nekresli, je to stejne" */
#include "fpga_freq.h"     /* fpga_freq_hires_mul — overeni nasobitele reciproke dvojice */
#include <prim/prim.h>
#include "gps.h"     /* gps_get() — zive GNSS lock / pocet druzic / cas+datum v headeru */
#include <stdio.h>   /* snprintf pro cas/datum */
#include <string.h>  /* strncpy */
#include <math.h>    /* sqrtf/log10f/fabsf/powf/ceilf/floorf — GPSDO statistika (cold path, 1/s) */
#include "datalog.h"
#include "dtcm.h"       /* DTCM_BSS: pyramidy statistiky v DTCM (STATUS #320, V9) */
#include "xcov.h"       /* krizova kovariance A x B (#460): jen pro graf a tabulku */
#include "pow10i.h"     /* rady tau 10^s bez powf() */
#include "main.h"       /* HAL_GetTick: delka selftestu (F-0252) */
#include "sd_export.h"  /* sd_export_ui_info()->present — mikro-ikona SD karty v headeru */
#include "errlog.h"     /* udalosti zmeny nastaveni (soumeritelnost mereni) */   /* datalog_adev_stage — perioda logu urcuje stage pyramidy */

/* RTC cas (defaultTask zapise pres rtc_app_tick) — hodiny v headeru z RTC, ne
 * GPS-direct: tikaji plynule i pri ztrate fixu (RTC bezi z LSE). */
extern volatile char    g_rtc_text[24];   /* "YYYY-MM-DD HH:MM:SS" */
extern volatile uint8_t g_sound_muted;    /* 1 = mute -> ikona v headeru */
/* Zdroje pro barvu SYS pilulky (agregace vsech chyb). */
extern volatile uint8_t  g_spi_ok;         /* FPGA link */
extern volatile uint8_t  g_freq_stale;     /* FPGA SIGNAL_LOST / mrtvy link */
extern volatile uint8_t  g_si5356_ok;      /* Si5356 status precten */
extern volatile uint8_t  g_si5356_status;  /* reg218: bit0 SYS_CAL, bit2 LOS_XTAL, bit3 LOS_CLKIN, bit4 PLL_LOL (AN565) */
extern volatile uint8_t  g_selftest_res;   /* 0=--- 1=PASS 2=FAIL */
extern volatile uint8_t  g_reset_bad;      /* 1 = posledni reset = watchdog/crash */
extern volatile uint8_t  g_cm4_absent;     /* 1 = CM4 (D2) nenabehl -> degradovane */
extern volatile uint8_t  g_cm4_alive;      /* 1 = CM4 heartbeat v IPC roste (bezi + mluvi) */
extern volatile uint8_t  g_cm4_cpu_pct;    /* CM4 vlastni zatez [%] z IPC heartbeatu -> "CM4:xx%" */
extern volatile uint32_t g_rtos_cpu_pct;   /* CM7 CPU vytizeni [%] (pocita UiTask) — header */
extern volatile uint8_t g_rtc_synced;     /* 1 = uz srovnano z GPS */
extern volatile uint8_t g_anim_enabled;   /* 1 = animace zapnute (okno Animace) */
extern volatile char    g_rtc_text_local[24];  /* cas v lokalni zone (rtc_app_tick) */
extern volatile char    g_tz_label[8];         /* "UTC" / "UTC+2" (label zony k datu) */

/* Ulozene UI nastaveni (persist v RTC BKP): nacte se jednou v screen_main_init,
 * pakuje se pri zmene tlacitka; defaultTask ho zapise do BKP. bit0 mode / bit1
 * chan / bity2:3 gate / bit4 running. */
extern volatile uint8_t g_ui_cfg;
extern volatile uint8_t g_ui_cfg_dirty;
/* Dalkovy SET (SCPI z UartTasku) -> aplikuje `screen_main_apply_cfg_req` v UiTasku.
 * Definice ve freertos.c, popis v freertos_shared.h (ten se sem zamerne neincluduje —
 * app vrstva si drzi jen tenhle uzky extern kontrakt, jako u ostatnich globalu). */
extern volatile uint8_t g_ui_cfg_req;
extern volatile uint8_t g_ui_cfg_req_pend;

/* Vytahne cas "HH:MM:SS" a datum "YYYY-MM-DD" z g_rtc_text_local (cas v
 * ZVOLENE casove zone z Nastaveni; UTC kdyz je zona 0 — label zony k tomu dava
 * g_tz_label). Dokud nebyl RTC srovnan z GPS, vraci placeholdery
 * "--:--:--" / "no GPS". time8/date10 = char[16]. */
/* ⚠️ `g_rtc_text_local` zapisuje defaultTask (`rtc_app_tick`, 1 Hz, `strncpy`,
 * BEZ zamku), cteme ho z UiTasku -> cteni muze zastihnout pulku stare a pulku
 * nove hodnoty. Nejhorsi realny dopad je jeden snimek s pomichanym casem, pres
 * pulnoc i s datem.
 * 🔴 PAROVE MISTO: `get_fattime()` v `CM7/FATFS/App/fatfs.c` cte TENTYZ retezec
 * a ochranu uz mel — tady chybela (audit F-0038, trida `L-0012`). Pouzit je
 * ZAMERNE tentyz vzor, at se ty dve kopie daji porovnat: precti dvakrat a
 * shodni se; pisar tika 1x za sekundu, takze dve cteni tesne za sebou prakticky
 * nemuzou padnout do dvou ruznych zapisu. Kdyz se lisi, bereme druhou kopii —
 * ta uz je za zapisem.
 * ⚠️ Sdilena funkce pro obe mista NENI mozna: `fatfs.c` je generovany a nema
 * USER CODE blok pro include, proto si tam `extern` deklaruje rucne. */
static void rtc_time_date(char *time8, char *date10)
{
    char rt[24], again[24];
    for (int attempt = 0; attempt < 3; attempt++) {
        strncpy(rt,    (const char *)g_rtc_text_local, sizeof rt - 1);    rt[sizeof rt - 1] = '\0';
        strncpy(again, (const char *)g_rtc_text_local, sizeof again - 1); again[sizeof again - 1] = '\0';
        if (strcmp(rt, again) == 0) break;   /* dve po sobe jdouci cteni shodna -> stabilni */
    }
    if (g_rtc_synced && strlen(rt) >= 19) {
        snprintf(time8,  16, "%.8s",  rt + 11);   /* "HH:MM:SS" */
        snprintf(date10, 16, "%.10s", rt);        /* "YYYY-MM-DD" */
    } else {
        snprintf(time8,  16, "--:--:--");
        snprintf(date10, 16, "no GPS");
    }
}

#ifndef SCR_SDRAM_SECTION
#  if defined(__GNUC__) && !defined(PRIM_HOST_BUILD)
#    define SCR_SDRAM_SECTION __attribute__((section(".sdram"), aligned(32)))
#  else
#    define SCR_SDRAM_SECTION
#  endif
#endif

static prim_pixel_t bg_cache[SCR_MAIN_BG_CACHE_W * SCR_MAIN_BG_CACHE_H] SCR_SDRAM_SECTION;
static bool cache_initialized = false;

/* Simulovany cas HH:MM:SS (aktualizuje screen_main_redraw_time z uptime). */
static char s_time_buf[16] = "14:32:07";

/* Footer button hit areas, set during footer render. Index: 0=PERIOD/FREQ
 * toggle, 1=RUN/STOP, 2=GATE, 3=CHAN, 4=MENU. */
#define SCR_BTN_COUNT 5
static prim_rect_t s_btn_rect[SCR_BTN_COUNT];

/* Interactive UI state (iteration-1: drives labels/title, no live measurement). */
/* ⚠️ Nazvy funkci cesky a ve tvaru, ktery zada zadani UI §4 (`FREKVENCE A`).
 * Kanal se pripojuje az v `render_body_title`, aby to byl JEDEN pojem, ne dva
 * oddelene udaje — uzivatel mysli „frekvence A", ne „frekvence, kanal A". */
static const char *MODE_NAME[2] = {"FREKVENCE", "PERIODA"};
static const char *CHAN_NAME[2] = {"A", "B"};
/* Hradlo: index = `IPC_UICFG_GATE` (0,05 / 0,1 / 0,25 / 1 / 10 / 100 s, vychozi 0,25 s = index 2). DO FPGA ho
 * posila FpgaTask (`fpga_freq_cfg_sync`) podle `g_ui_cfg`; vyber kanalu tak same. */
static const char *GATE_VAL[IPC_GATE_N] = {"0,05 s", "0,1 s", "0,25 s", "1 s", "10 s", "100 s"};
static struct { int8_t mode; int8_t chan; int8_t gate; bool running; }
    st = {0, 0, (int8_t)IPC_GATE_DEFAULT, true};    /* FREQUENCY, CH A, 0,25 s, RUNNING po bootu (tlacitko "STOP") */
/* v0.45.14 (audit): vzorek statistiky = max(1 s, hradlo) (`fpga_acc_add`: soucet hradel >= 1 s). Hradla do 1 s davaji vzorek
 * 1 s, hradla 10 a 100 s vzorek po cele delce. Zmena delky vzorku nesmi michat dve ruzna τ0 do JEDNE pyramidy (osa τ se skaluje
 * podle prumerneho τ0 -- `tau0_scale` -- a smes by ji zkreslila; zmereno: τ0 kolisalo az o 160 %). Prepinani 0,05..1 s (stejny
 * vzorek 1 s) se statistiky nedotyka. Vola UiTask na obou mistech, kde se hradlo meni. */
static void stats_on_gate_change(int8_t og, int8_t ng)
{
    const uint32_t a = fpga_gate_idx_ms((uint8_t)og), b = fpga_gate_idx_ms((uint8_t)ng);
    if ((a > 1000u ? a : 1000u) != (b > 1000u ? b : 1000u)) {
        screen_main_stats_reset();
        fpga_stat_flush();          /* i vzorky, ktere FpgaTask uz slozil nebo sklada (jina delka) */
    }
}
/* Zabaleni `st` do kodovani `g_ui_cfg` (format v2, viz ipc_shared.h). */
static uint8_t ui_cfg_pack(void)
{
    uint8_t c = (uint8_t)(IPC_UICFG_V2 | IPC_UICFG_GT | (st.mode & 1) | ((st.chan & 1) << 1) | ((st.running ? 1 : 0) << 4));
    return IPC_UICFG_SET_GATE(c, (unsigned)st.gate);
}
static uint8_t s_disp_recalc = 0;   /* 1 = prepnul se FREQ/PERIOD -> vynut rebuild formatu velkeho cisla */

const prim_pixel_t *screen_main_bg(void) { return bg_cache; }

/* ── v0.44.5: ROZSIRENE MERICI FUNKCE (okno FUNKCE MERENI, zadani UI §7) ─────────────────────────────────────────────
 * `s_fx` = zvolena funkce. 0/1 (FREKVENCE / PERIODA) jsou totez co `st.mode` (bit v `g_ui_cfg`, cte ho SCPI/IPC).
 * Funkce >= SM_FX_TI kresli velke cislo z JINE veliciny nez kmitocet (fx_eval); `st.mode` je pro ne 0, takze SCPI
 * `SENS:FUNC?` dal hlasi FREQ a statistika (Allan, trend, datalog) bezi dal nad kmitoctem vybraneho kanalu.
 * Zdroje dat (vse uz ve firmwaru, protokol v3):
 *   INTERVAL A-B, FAZE A-B   -- parovani hran A->B (FPGA_EVP_AB, FW 0x0501, `fpga ab`), kruh 64 intervalu;
 *   SIRKA PULZU A, STRIDA A  -- parovani A -> A invertovane na vstupu B (FPGA_EVP_PW, SET_CONFIG 0x09 = 3; kanal B pak
 *                               NEMERI svuj vstup);
 *   POMER A/B                -- kmitocty obou kanalu z ramce (hi-res dvojice);
 *   TOTALIZACE A             -- absolutni index hran X0 zaznamu segmentu (fpga_freq_v3_total).
 * Persistence: syscfg `gen_valid` bity 4:2 (screen_main_restore_fx). */
static int8_t s_fx = SM_FX_FREQ;
static const char *const FX_NAME[SM_FX_N] = {
    "FREKVENCE", "PERIODA", "INTERVAL A-B", "FÁZE A-B", "POMĚR A/B", "TOTALIZACE A", "ŠÍŘKA PULZU A", "STŘÍDA A" };

static uint8_t fx_pair_of(int fx)
{
    if (fx == SM_FX_TI || fx == SM_FX_PHASE) return FPGA_EVP_AB;
    if (fx == SM_FX_PW || fx == SM_FX_DUTY)  return FPGA_EVP_PW;
    return FPGA_EVP_OFF;
}

/* Vstup do funkce: parovani ve FPGA (provede FpgaTask), vynulovani totalizace. */
static void fx_enter(int fx_new, int fx_old)
{
    const uint8_t pn = fx_pair_of(fx_new), po = fx_pair_of(fx_old);
    if (pn != po || pn != FPGA_EVP_OFF) fpga_freq_ev_pair_req(pn);   /* i opakovany vyber = novy start parovani */
    if (fx_new == SM_FX_TOTAL) fpga_freq_v3_total_reset();
}

/* Aktualni merici funkce (SM_FX_*). Vystaveno pro okno FUNKCE (zadani UI §7), aby app vrstva nemusela sahat do `st`. */
int  screen_main_mode(void) { return s_fx; }

/* Aktualni kanal (0 = A, 1 = B) a nastaveni FUNKCE = (funkce, kanal) najednou -- okno FUNKCE MERENI (zadani UI §7).
 * Kanal i FREQ/PERIOD jsou ulozene v `g_ui_cfg` (po jednom bitu) a kanal do FPGA posila FpgaTask podle `g_ui_cfg`,
 * takze "Frekvence B" je presne totez, co FREQ + tlacitko CHAN v patce. `chan` < 0 = kanal nemenit. */
int  screen_main_chan(void) { return st.chan; }

void screen_main_set_func(int mode, int chan)
{
    if (chan < 0) chan = st.chan;
    if (mode < 0 || mode >= SM_FX_N || chan > 1) return;
    if (mode == s_fx && chan == st.chan) return;
    if (mode != s_fx) { s_disp_recalc = 1; fx_enter(mode, s_fx); }   /* jina velicina -> prepocet formatu */
    if (chan != st.chan)
        (void)errlog_put(ERRLOG_K_CFG, ERRLOG_CFG_CHAN, (uint32_t)chan, (uint32_t)st.chan, "kanal");
    s_fx = (int8_t)mode;
    st.mode = (int8_t)((mode == SM_FX_PER) ? 1 : 0);
    st.chan = (int8_t)chan;
    g_ui_cfg = ui_cfg_pack();
    g_ui_cfg_dirty = 1;
}

/* Obnova funkce ze syscfg (vola syscfg_load PRED screen_main_init; ten pak zapne parovani). 0/1 urcuje `g_ui_cfg`. */
void screen_main_restore_fx(int fx)
{
    if (fx >= SM_FX_TI && fx < SM_FX_N) s_fx = (int8_t)fx;
}

/* 🔴 SKUTECNE zmerene hradlo z posledniho ramce [s], 0 = nezname.
 * ⚠️ Zamerne NEEXISTUJE protejsek vracejici NASTAVENI z UI: to se do FPGA vubec
 * nedostane (audit STATUS #83) a okno ANALYZA z nej kdysi pocitalo rozliseni,
 * takze pri brane 100 s hlasilo 400x lepsi nejistotu, nez jaka je. Drivejsi
 * `screen_main_gate_seconds()` zbyla jen jako past — mela jediny obsah komentare
 * „tuhle nepouzivej" a zadneho volajiciho, takze byla 2026-09-01 odstranena.
 * Kdyz nominal opravdu potrebujes, vezmi si ho z popisku `GATE_VAL[st.gate]`.
 * Headline uz poctivou hodnotu pouzival (`freq_uncertain_frac` bere `gate_ns`
 * z ramce), takze se dve mista rozchazela. */
double screen_main_gate_actual_s(void)
{
    uint64_t g = g_freq_gate_ns;
    return g ? (double)g * 1e-9 : 0.0;
}


bool screen_main_is_running(void) { return st.running; }

/* ════════════════════════════════════════════════════════════════════════
 * DVA ROZLOZENI HLAVNI OBRAZOVKY (vraceno 2026-08-23 na prani uzivatele)
 *
 * HYBRIDNI (vychozi, `classic == false`) — ladene pro 4,3" panel: Allan zabira
 *   47 % sirky, ale CELOU vysku mrizky; vpravo tri karty statistiky s hodnotami
 *   v mono_18, pod nimi trend a dole RF bargraf (v.54). Cisla jsou vetsi a lip
 *   citelna z 30-35 cm.
 * KLASICKE (`classic == true`) — puvodni rozlozeni pred auditem pro 4,3": Allan
 *   53 % sirky, pravy sloupec je stohovany offset(v.54, mono_16) / trend /
 *   signal(v.43), vsechny mezery `SCR_MAIN_CARD_SECTION_GAP`. Vejde se vic
 *   grafu, ale cisla jsou mensi.
 *
 * ⚠️ Klasicke rozlozeni je ZAMRZLA vetev: nema easing statistik ani trendu
 * (tiky `screen_main_tick_stats_anim`/`_trend_anim` v nem hned vraci 0) a
 * zamerne se v nem uz nedelaji zmeny — kazda dalsi uprava hlavni obrazovky
 * miri do hybridniho. Historie: A/B vetev existovala uz 2026-07-19 (TODO #14),
 * 2026-08-22 byla odstranena ve prospech hybridniho a ted je vracena zpet jako
 * TRVALA volba uzivatele (prepinac v okne DISPLEJ, persist v syscfg).
 * Puvodne se prepinalo footer tlacitkem, ktere ale prekryvalo PERIOD/FREQ —
 * proto je prepinac ted v Nastaveni a footer si nechava svou funkci. */
static bool s_layout_classic = false;
void screen_main_set_layout_classic(int on)
{
    s_layout_classic = (on != 0);
}
int  screen_main_layout_is_classic(void) { return s_layout_classic ? 1 : 0; }

/* Hlavickove pilulky — rect zachyceny pri render_header; tap -> okno. */
static prim_rect_t s_gnss_pill_rect = {0, 0, 0, 0};  /* GNSS lock -> GPS okno */
static prim_rect_t s_sys_pill_rect  = {0, 0, 0, 0};  /* SYS ready -> System Health */

static bool pt_in(int16_t x, int16_t y, prim_rect_t r)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

/* ── Hit-slop pilulek ────────────────────────────────────────────────────────
 * Panel je 4,3" 800x480 => 8,54 px/mm (217 DPI). Pilulka je vizualne vysoka
 * UI_DIM_PILL_H = 46 px = 5,4 mm (2026-07-19: 30 -> 36 -> 42 -> 46) — porad pod
 * doporucenymi ~7 mm pro prst, a pritom je to JEDINA cesta z hlavni obrazovky
 * do GPS okna / System Health. Proto se navic rozsiruje TESTOVACI obdelnik:
 *   - svisle az k okrajum hlavicky (0..UI_DIM_HEADER_H) -> 46 px => ~52 px
 *     (6,1 mm, clampnuto pt_in_pill); vic nejde, nize uz zacina telo obrazovky
 *     a kradli bychom mu tapy,
 *   - vodorovne jen o POLOVINU mezery mezi pilulkami (UI_DIM_PILL_GAP/2), aby si
 *     sousedni pilulky (GNSS | SYS | SAT | HDOP jsou v jedne rade) nekradly doteky. */
#define PILL_SLOP_X  (UI_DIM_PILL_GAP / 2)
#define PILL_SLOP_Y  11

static bool pt_in_pill(int16_t x, int16_t y, prim_rect_t r)
{
    if (r.w == 0) return false;
    int16_t y0 = (int16_t)(r.y - PILL_SLOP_Y);
    int16_t y1 = (int16_t)(r.y + r.h + PILL_SLOP_Y);
    if (y0 < 2) y0 = 2;
    if (y1 > UI_DIM_HEADER_H - 2) y1 = UI_DIM_HEADER_H - 2;
    return x >= r.x - PILL_SLOP_X && x < r.x + r.w + PILL_SLOP_X
        && y >= y0 && y < y1;
}

bool screen_main_hit_gnss(int16_t x, int16_t y)
{
    return pt_in_pill(x, y, s_gnss_pill_rect);
}

bool screen_main_hit_sys(int16_t x, int16_t y)
{
    return pt_in_pill(x, y, s_sys_pill_rect);
}

/* Agregace zdravi systemu do SYS pilulky: 0=OK(zelena) 1=warn(amber) 2=chyba(cervena).
 * Cerpa ze VSECH chybovych zdroju. AMBER = degradace (funguje), RED = kriticke. */
/* Si5356 reg 218 — bitova mapa OVERENA z AN565 (drivejsi bit2=LOS_CLKIN byla
 * chyba; bit2 je LOS_XTAL = krystal, ktery na desce NENI osazen -> trvale 1,
 * benigni, IGNORUJE se). Skutecnou ztratu 10 MHz na CLKIN hlasi bit3 — a POZOR,
 * PLL_LOL se pri fyzicke ztrate vstupu NEasertuje (AN565: LOL = rozdil >5000 ppm
 * na PFD, ne odpojeny vstup) -> LOS_CLKIN je HLAVNI indikator ztraty reference. */
#define SI_SYS_CAL   0x01u
#define SI_LOS_XTAL  0x04u   /* bit2: bez krystalu trvale 1 — nehodnotit */
#define SI_LOS_CLKIN 0x08u   /* bit3: ztrata 10 MHz na CLKIN (pin 4) */
#define SI_PLL_LOL   0x10u
static int compute_sys_level(void)
{
    int lvl = 0;
    /* AMBER: degradovane, ale funguje */
    if (g_freq_stale || !g_spi_ok) lvl = 1;               /* FPGA SIGNAL_LOST / mrtvy link */
    if (!g_si5356_ok || (g_si5356_status & SI_SYS_CAL)) lvl = 1;  /* ref necteno / kalibruje */
    if (g_reset_bad) lvl = 1;                             /* watchdog/crash reset (zotaveno) */
    if (g_cm4_absent) lvl = 1;                            /* CM4 (D2) nenabehl -> degradovane */
    for (int i = 0; i < SENS_COUNT; i++)
        if (i != (int)SENS_T4A && g_sensors[i].err_streak > 0) { lvl = 1; break; }  /* 0x4A neosazen */
    /* Prahovy monitor (2026-08-17): VBAT na konci zivota, OCXO mimo teplotni
     * pasmo, σy@1s nad prahem. Vse AMBER = "neco se kazi, ale pristroj funguje" —
     * RED zustava vyhrazena ztrate reference a selftest FAILu, tedy stavum, kdy
     * pristroj bud nemeri, nebo mere spatne a nevi o tom. */
    if (g_mon_vbat_bad || g_mon_ocxo_bad || g_mon_adev_bad) lvl = 1;
    if (guard_level() != 0u) lvl = 1;                     /* #464: straz GPS (podezreni / neduvera) */
    /* Nepripravene ulozistě ve W25Q (audit F-0098). AMBER, protoze pristroj MERI
     * dal — jen si nic nepamatuje: nastaveni se neulozi, kalibrace zustane na
     * datasheetovych vychozich (tedy RF v dBm a vetve 12 V/5 V nekalibrovane)
     * a tlacitka v okne SESTAVY tise nedelaji nic.
     * 🔴 Bez tohohle byla ta vada UPLNE TICHA a uzivatel ji poznal teprve tim, ze
     * se mu po restartu ztratilo nastaveni — bez jakekoli stopy proc. Detail je
     * v okne PAMET (radek `uloziste`) a v UART `status` (radek `ULOZISTE:`).
     * ⚠️ Cislo se bere z `syscfg_storage_ready_count()`, tedy z tehoz zdroje jako
     * oba vypisy — zadne vlastni scitani tady (F-0100). */
    if (syscfg_storage_ready_count() != 5) lvl = 1;
    /* RED: kriticke (prebiji). LOS_CLKIN (bit3) = ztrata 10 MHz reference — LOL se
     * pri fyzicke ztrate vstupu NEasertuje (viz komentar u SI_* vyse), takze LOS je
     * tady nutny. SI_LOS_XTAL (bit2) se zamerne NEhodnoti (bez krystalu trvale 1). */
    if (g_si5356_ok && (g_si5356_status & (SI_LOS_CLKIN | SI_PLL_LOL))) lvl = 2;
    if (g_selftest_res == 2) lvl = 2;                     /* selftest FAIL */
    return lvl;
}

static int s_sys_level = -1;   /* posledni vykreslena uroven (pro poll zmeny) */
/* Efekt FX_SYS_XFADE: plynule prolinani barvy SYS pilulky pri zmene urovne.
 * s_sys_mix 0 = barva urovne s_sys_from_level, 1 = barva s_sys_level (usazeno). */
static int   s_sys_from_level = -1;
static float s_sys_mix        = 1.0f;
/* #88: do kolika bufferu uz dosla USAZENA podoba pilulky (viz gate_same). */
static int8_t s_sys_reps;
#define SYS_XFADE_STEP 0.093f  /* ~11 tiku @30 Hz -> ~0,35 s */

/* Vrati 1 pokud se uroven SYS zdravi zmenila od posledniho render_header -> volajici
 * (UiTask na hl. obrazovce) pak zavola screen_main_redraw_header. */
int screen_main_sys_poll(void)
{
    return compute_sys_level() != s_sys_level;
}

int screen_main_hit_button(int16_t x, int16_t y)
{
    for (int i = 0; i < SCR_BTN_COUNT; i++)
        if (pt_in(x, y, s_btn_rect[i])) return i;
    return -1;
}

/* Stred tlacitka patky — pro injektor doteku (`tap <idx>`, diagnostika F-0140)
 * a pro aktivaci encoderem. @return 0 = index mimo rozsah nebo jeste nezname
 * rozlozeni (patka se kresli az pri prvnim renderu). */
int screen_main_button_center(int idx, int16_t *cx, int16_t *cy)
{
    if (idx < 0 || idx >= SCR_BTN_COUNT) return 0;
    prim_rect_t r = s_btn_rect[idx];
    if (r.w <= 0 || r.h <= 0) return 0;
    if (cx) *cx = (int16_t)(r.x + r.w / 2);
    if (cy) *cy = (int16_t)(r.y + r.h / 2);
    return 1;
}

void screen_main_button_action(int idx)
{
    switch (idx) {
    case 0: if (s_fx >= SM_FX_TI) { fx_enter(SM_FX_FREQ, s_fx); st.mode = 0; }   /* rozsirena funkce -> zpet FREKVENCE */
            else st.mode = (int8_t)(st.mode ? 0 : 1);     /* FREQ <-> PERIOD */
            s_fx = st.mode;
            s_disp_recalc = 1; break;                     /* prepocitej velke cislo (perioda 1/f) */
    case 1: st.running = !st.running;            break;   /* RUN <-> STOP */
    case 2: {
        /* 🔑 Zmena brany meni tau0 mereni, takze starsi zaznamy uz nejsou
         * soumeritelne — a datalog `gate_time_ns` neuklada (nema volny bajt).
         * Bez teto udalosti vypada skok v sigma_y jako HW jev. */
        int8_t og = st.gate;
        st.gate = (int8_t)((st.gate + 1) % (int)IPC_GATE_N);
        (void)errlog_put(ERRLOG_K_CFG, ERRLOG_CFG_GATE, (uint32_t)st.gate, (uint32_t)og, "brana");
        stats_on_gate_change(og, st.gate);
        break;
    }
    case 3: {                                             /* CH A <-> CH B */
        int8_t oc = st.chan;
        st.chan = (int8_t)(st.chan ? 0 : 1);
        (void)errlog_put(ERRLOG_K_CFG, ERRLOG_CFG_CHAN, (uint32_t)st.chan, (uint32_t)oc, "kanal");
        break;
    }
    default: return;                                      /* 4 = MENU: nic k ulozeni */
    }
    /* Zapamatuj nastaveni -> defaultTask ho persistne do BKP (prezije warm reset). */
    g_ui_cfg = ui_cfg_pack();
    g_ui_cfg_dirty = 1;
}

/* ── Dalkove nastaveni stavu mereni (SCPI) ──────────────────────────────────
 * ⚠️ VLAKNA: `st` vlastni VYHRADNE UiTask. SCPI bezi v UartTasku, takze zapise
 * jen pozadavek (`g_ui_cfg_req`) a TAHLE funkce ho aplikuje — vola ji UiTask ze
 * sveho tiku. Vraci 1, kdyz se neco zmenilo (volajici pak prekresli footer).
 * Gettery nize ctou `st` bez zamku: jsou to jednotlive int8/bool (atomicke na
 * ARM) a SCPI je jen zobrazuje, takze pripadne zachyceni "pulky zmeny" nevadi. */
int screen_main_apply_cfg_req(void)
{
    if (!g_ui_cfg_req_pend) return 0;
    uint8_t c = g_ui_cfg_req;
    g_ui_cfg_req_pend = 0;

    int8_t mode = (int8_t)( c        & 1);
    int8_t chan = (int8_t)((c >> 1)  & 1);
    int8_t gate = (int8_t)IPC_UICFG_GATE(c);
    bool   run  = ((c >> 4) & 1) != 0;
    if (gate >= (int8_t)IPC_GATE_N) gate = (int8_t)IPC_GATE_DEFAULT;
    if (mode == st.mode && chan == st.chan && gate == st.gate && run == st.running)
        return 0;                                  /* nic noveho -> zadny redraw */
    if (mode != st.mode) {                          /* FREQ<->PERIOD -> prepocet velkeho cisla */
        s_disp_recalc = 1;
        if (s_fx >= SM_FX_TI) fx_enter(mode, s_fx); /* dalkove FREQ/PER ukonci rozsirenou funkci */
        s_fx = mode;
    }
    if (st.gate != gate) {
        (void)errlog_put(ERRLOG_K_CFG, ERRLOG_CFG_GATE, (uint32_t)gate, (uint32_t)st.gate, "brana");
        stats_on_gate_change(st.gate, gate);
    }
    if (st.chan != chan)
        (void)errlog_put(ERRLOG_K_CFG, ERRLOG_CFG_CHAN, (uint32_t)chan, (uint32_t)st.chan, "kanal");
    st.mode = mode; st.chan = chan; st.gate = gate; st.running = run;
    g_ui_cfg = ui_cfg_pack(); g_ui_cfg_dirty = 1;  /* persist do BKP (jako z UI), format v2 */
    return 1;
}

/* ── Background pre-render (boot) ───────────────────────────── */

static void render_background_to_cache(void)
{
    prim_fb_t cache_fb;
    prim_fb_init(&cache_fb, bg_cache, SCR_MAIN_BG_CACHE_W, SCR_MAIN_BG_CACHE_H,
                 SCR_MAIN_BG_CACHE_W * sizeof(prim_pixel_t));
    prim_fb_t *prev = prim_get_target();
    prim_set_target(&cache_fb);

    prim_fill_gradient_radial(
        (prim_rect_t){0, 0, UI_DIM_SCREEN_W, UI_DIM_SCREEN_H},
        (prim_point_t){UI_DIM_SCREEN_W / 2, UI_DIM_SCREEN_H / 2},
        0, 540, UI_COLOR_BG_1, UI_COLOR_BG_0);

    prim_fill_gradient_linear((prim_rect_t){0, 0, UI_DIM_SCREEN_W, UI_DIM_HEADER_H},
                              UI_COLOR_BG_HEADER_TOP, UI_COLOR_BG_HEADER_BOT,
                              PRIM_GRAD_VERTICAL);
    prim_draw_line((prim_point_t){0, UI_DIM_HEADER_H - 1},
                   (prim_point_t){UI_DIM_SCREEN_W, UI_DIM_HEADER_H - 1},
                   1, UI_COLOR_LINE);
    prim_draw_line((prim_point_t){0, UI_DIM_SCREEN_H - UI_DIM_FOOTER_H},
                   (prim_point_t){UI_DIM_SCREEN_W, UI_DIM_SCREEN_H - UI_DIM_FOOTER_H},
                   1, UI_COLOR_LINE);

    prim_set_target(prev);
}

/* ══ Guard „obsah je stejny -> nekresli" NAPRIC VSEMI BUFFERY (STATUS #88) ═════
 * 🔴 Guard je JEDEN stav, ale framebuffery jsou TRI. Kdyz se po zmene nakresli
 * jen jednou, ma novy obsah pouze ten buffer, do ktereho se zrovna kreslilo —
 * a jakmile se page-flip dostane na ostatni, ukazou starsi obsah. To je presne
 * to PROBLIKAVANI (#88). Copy-forward to nezachrani: kopiruje sjednoceni dirty
 * z poslednich DVOU snimku, takze kdyz se kvuli preskoceni prestane flipovat,
 * dirty rect toho jedineho kresleni z historie vypadne driv, nez ho ostatni
 * buffery dostanou.
 *
 * Pravidlo: preskocit se smi az kdyz tentyz obsah dostal KAZDY buffer.
 *
 * Pouziti — VZDY tesne pred kreslenim:
 *     int same = (…obsah se nezmenil…);
 *     if (gate_same(&reps, same)) return 0;      // uz to maji vsechny -> skip
 *     …kresli…                                   // pri !same jeste uloz novy obsah
 *
 * ⚠️ Guard NESMI byt schovany za dalsi podminkou, ktera po usazeni prestane
 * platit (typicky „animace se hybe"): pak by se doplnujici kresby do zbylych
 * bufferu nikdy neprovedly a chyba zustane. Volej ho na KAZDY tik.
 * ⚠️ Pole guardu (per segment/karta) = jedno `reps` na prvek, ne jedno spolecne. */
static int gate_same(int8_t *reps, int same)
{
    if (!same) { *reps = 1; return 0; }        /* novy obsah -> zatim v 1 bufferu */
    if (*reps >= (int8_t)prim_stm32_fb_count()) return 1;   /* maji ho vsechny */
    (*reps)++;                                 /* dokresli do dalsiho bufferu */
    return 0;
}

static void trend_drawn_invalidate(void);   /* fwd — definice u trend animace nize */

/* ⚠️ Krome bg_cache se zneplatnuje i guard trend grafu — po zmene tematu je
 * bg_cache i paleta jina, takze "stejne body" uz NEznamenaji stejnou kresbu. */
void screen_main_invalidate(void) { cache_initialized = false; trend_drawn_invalidate(); }

void screen_main_init(void)
{
    /* Jednou po bootu: aplikuj ulozene nastaveni (g_ui_cfg nacetl MX_RTC_Init z BKP
     * pred schedulerem). Guard je nezavisly na cache -> screen_main_invalidate
     * (reset cache) uz nastaveni znovu neprepise. */
    static bool s_cfg_loaded = false;
    if (!s_cfg_loaded) {
        s_cfg_loaded = true;
        uint8_t c   = ipc_uicfg_norm(g_ui_cfg);
        st.mode     = (int8_t)( c        & 1);
        st.chan     = (int8_t)((c >> 1)  & 1);
        st.gate     = (int8_t)IPC_UICFG_GATE(c);
        if (st.gate >= (int8_t)IPC_GATE_N) st.gate = (int8_t)IPC_GATE_DEFAULT;
        st.running  = ((c >> 4) & 1) != 0;
        /* v0.44.5: rozsirena funkce ze syscfg (screen_main_restore_fx) ma prednost; jinak plati bit FREQ/PERIOD */
        if (s_fx >= SM_FX_TI) { st.mode = 0; fx_enter(s_fx, SM_FX_FREQ); }
        else s_fx = st.mode;
        g_ui_cfg    = ui_cfg_pack();
    }
    if (cache_initialized) return;
    render_background_to_cache();
    cache_initialized = true;
}

/* ── Per-frame composition ──────────────────────────────────── */

static int16_t draw_word(int16_t x, int16_t y, const char *text,
                         const prim_font_t *font, prim_color_t color)
{
    prim_draw_text((prim_point_t){x, y}, text, font, color, PRIM_ALIGN_LEFT);
    return (int16_t)(x + prim_text_width(text, font));
}

/* Header: only the pills that fit (no overflow into the clock area).
 * HDR_PILL_LIMIT = zacatek "zony hodin": clear obdelnik sekundoveho redrawu
 * casu zacina na x=648 (time_x 794 - hodiny 120 - 26 na mute ikonu) a datovy
 * na x=644 (time_x-150) — a ten s pilulkami vysky 46 koliduje i SVISLE (pas
 * y 35..53 vs pilulky 5..51). Pilulka nesmi zasahnout ani do jedne zony,
 * jinak ji kazdy tik hodin/zmena data oreze. 640 = 644 - 4 px rezerva.
 * ⚠️ Fit-check byl komentarem vyse SLIBOVANY odjakziva, ale kod ho nedelal
 * (nalezeno revizi 2026-07-19): pri soubehu dlouhych stavu ("GNSS FIX" +
 * "SYS ERR") rada pretekala do clear zon. Pilulky jdou v poradi dulezitosti
 * -> pri pretlaku vypadne POSLEDNI (HOLD; v jedinem pretekajicim scenari
 * stejne nemuze byt holdover aktivni — "GNSS FIX" = zivy fix).
 * ⚠️ 2026-07-25 snizeno 640->590: mezi pilulky a hodiny pribyl dvouradkovy blok
 * vytizeni CPU (CM7/CM4, viz screen_main_redraw_cpu, x 592..640). Rezerva mensi
 * -> v nejhorsim souběhu dlouhych stavu vypadne CAL (staticky placeholder). */
#define HDR_PILL_LIMIT 580   /* 590 -> 580 (2026-08-15): CPU blok se rozsiril kvuli
                              * popiskum "CM7:"/"CM4:" misto "7:"/"4:" (56 px textu). */

/* Vykresli pilulku jen kdyz se CELA vejde pred HDR_PILL_LIMIT; pri vykresleni
 * posune x o sirku+GAP. Vraci 1 = vykresleno (volajici smi zachytit rect). */
static int hdr_pill_fit(ui_pill_t *p, int16_t *x)
{
    if ((int16_t)(*x + ui_pill_measure(p)) > HDR_PILL_LIMIT) return 0;
    p->x = *x;
    ui_pill_render(p);
    *x = (int16_t)(*x + p->computed_width + UI_DIM_PILL_GAP);
    return 1;
}

/* Linearni interpolace dvou RGB barev (t: 0=a, 1=b). Pro cross-fade SYS pilulky. */
static prim_color_t color_lerp(prim_color_t a, prim_color_t b, float t)
{
    if (t <= 0.0f) return a;
    if (t >= 1.0f) return b;
    int ra = PRIM_R(a), ga = PRIM_G(a), ba = PRIM_B(a);
    return PRIM_RGB((uint8_t)(ra + (PRIM_R(b) - ra) * t),
                    (uint8_t)(ga + (PRIM_G(b) - ga) * t),
                    (uint8_t)(ba + (PRIM_B(b) - ba) * t));
}

/* SYS pilulka: barva urovne. Pri behu cross-fade (s_sys_mix<1) se barvy prolnou
 * z urovne s_sys_from_level do s_sys_level; text uz je cilovy (usadi ho plny
 * render_header). x nastavi volajici (hdr_pill_fit / tick). */
static ui_pill_variant_t sys_variant(int level)
{
    return (level == 0) ? UI_PILL_OK : (level == 1) ? UI_PILL_WARN : UI_PILL_BAD;
}
static void sys_pill_setup(ui_pill_t *p, int16_t y)
{
    const char *sysl = (s_sys_level == 0) ? "SYS OK"
                     : (s_sys_level == 1) ? "SYS !" : "SYS ERR";
    prim_color_t bg0, bd0, vl0, bg1, bd1, vl1;
    ui_pill_variant_colors(sys_variant(s_sys_from_level), &bg0, &bd0, &vl0);
    ui_pill_variant_colors(sys_variant(s_sys_level),      &bg1, &bd1, &vl1);
    float t = s_sys_mix;
    *p = (ui_pill_t){.y = y, .value = sysl, .override_style = true,
                     .ovr_bg     = color_lerp(bg0, bg1, t),
                     .ovr_border = color_lerp(bd0, bd1, t),
                     .ovr_value  = color_lerp(vl0, vl1, t)};
}

/* U28 (revize UI 2026-11-26): pilulka CAL = stav kalibrace TDC (do te doby staticky placeholder).
 * 0 = tabulka platna a teplota FPGA od kalibrace < TDC_RECAL_DELTA_C, 1 = kalibrace bezi, tabulka A chybi
 * nebo teplota ujela o prah (rekalibrace ceka na odstup 30 s), 2 = kalibrace selhala (FPGA FAIL nebo chyba
 * zapisu tabulky ze STM), 3 = nevime (bez linky / FW bez TDC). */
static int hdr_cal_level(void)
{
    if (!fpga_freq_link_ok()) return 3;
    fpga_meas_t m;
    if (!fpga_freq_get_last(&m) || !(m.caps & FPGA_CAP_DT)) return 3;
    if (m.tdc_status & FPGA_TDC_CAL_FAIL) return 2;
    if (m.caps & FPGA_CAP_STMCAL) {
        fpga_tdccal_info_t ci;
        fpga_freq_tdccal_info(&ci);
        if (ci.last_err != 0u) return 2;
    }
    if ((m.tdc_status & FPGA_TDC_CAL_BUSY) || !(m.tdc_status & FPGA_TDC_CAL_A)) return 1;
    if (g_sensors[SENS_T4A].valid && g_tdc_cal_temp_c10 != 0) {
        float d = g_sensors[SENS_T4A].last - (float)g_tdc_cal_temp_c10 / 10.0f;
        if (d < 0.0f) d = -d;
        if (d >= TDC_RECAL_DELTA_C) return 1;
    }
    return 0;
}

/* U01 (revize UI 2026-11-26): pilulka smycky GPSDO. Do te doby nesla konstantu "HOLD 2h 14m" a barvu
 * podle GPS fixu, takze i pri zamcene smycce tvrdila holdover. Ted stav smycky (gpsdo_get): LOCK zelena,
 * FLL amber, WAIT/OFF sedá, HOLD amber s dobou v holdoveru. */
static void hdr_loop_pill(ui_pill_t *p, int16_t y, char *v, size_t n)
{
    gpsdo_status_t s;
    gpsdo_get(&s);
    ui_pill_variant_t var = UI_PILL_NORMAL;
    const char *lab = NULL;
    switch (s.state) {
    case GPSDO_LOCK: snprintf(v, n, "LOCK"); var = UI_PILL_OK;   break;
    case GPSDO_FLL:  snprintf(v, n, "FLL");  var = UI_PILL_WARN; break;
    case GPSDO_HOLD: {
        const unsigned long mn = (unsigned long)(s.state_s / 60u);
        lab = SCR_S_HOLD_L;
        if (mn < 60u) snprintf(v, n, "%lum", mn);
        else          snprintf(v, n, "%luh %02lum", mn / 60u, mn % 60u);
        var = UI_PILL_WARN;
    } break;
    case GPSDO_WAIT: snprintf(v, n, "WAIT"); break;
    default:         snprintf(v, n, "OFF");  break;
    }
    *p = (ui_pill_t){.y = y, .variant = var, .label = lab, .value = v};
}

/* Zmenovy klic pilulek smycky a kalibrace: stav smycky, minuty v HOLD, uroven CAL. */
uint32_t screen_main_hdr_key(void)
{
    gpsdo_status_t s;
    gpsdo_get(&s);
    const uint32_t hm = (s.state == GPSDO_HOLD) ? s.state_s / 60u : 0u;
    return (uint32_t)s.state | ((uint32_t)hdr_cal_level() << 4) | (hm << 8);
}

static void render_header(void)
{
    int16_t x = SCR_MAIN_HEADER_X;
    int16_t y = (UI_DIM_HEADER_H - UI_DIM_PILL_H) / 2;
    ui_pill_t p;

    /* Zive GPS: GNSS lock pill + pocet druzic (SAT pill) + datum z GPS. */
    gps_data_t g;
    gps_get(&g);
    char sat_v[8], date_v[16];
    const char *gnss_s; ui_pill_variant_t gnss_var;
    if      (g.valid && g.fix_mode == 3) { gnss_s = "GNSS 3D";  gnss_var = UI_PILL_OK; }
    else if (g.fix_quality > 0)          { gnss_s = "GNSS FIX"; gnss_var = UI_PILL_OK; }
    else if (g.sats_in_view > 0)         { gnss_s = "ACQUIRE";  gnss_var = UI_PILL_WARN; }
    else                                 { gnss_s = "NO GNSS";  gnss_var = UI_PILL_BAD; }
    snprintf(sat_v, sizeof sat_v, "%u", g.num_sat);
    /* GNSS/SAT pilulky zustavaji z GPS (odrazi fix); datum bere RTC (tika i bez fixu). */
    { char tdummy[16]; rtc_time_date(tdummy, date_v); }   /* header chce jen datum */

    p = (ui_pill_t){.y = y, .variant = gnss_var,
                    .value = gnss_s, .has_led = true};
    if (hdr_pill_fit(&p, &x))   /* vzdy se vejde (prvni), rect pro tap -> GPS okno */
        s_gnss_pill_rect = (prim_rect_t){p.x, p.y, p.computed_width, UI_DIM_PILL_H};
    else
        s_gnss_pill_rect = (prim_rect_t){0, 0, 0, 0};

    /* SYS pilulka barevne dle agregovaneho zdravi; pri zmene urovne se barva
     * PLYNULE prolne (efekt FX_SYS_XFADE) misto skoku — text/layout se usadi hned,
     * prolina se jen barva (dokresli screen_main_tick_sys_xfade @20 Hz). */
    int new_sys = compute_sys_level();
    if (new_sys != s_sys_level) {
        if (s_sys_level >= 0 && (g_fx_enabled & FX_SYS_XFADE)) {
            s_sys_from_level = s_sys_level;   /* rozjed prolinani ze stare barvy */
            s_sys_mix = 0.0f;
        } else {
            s_sys_from_level = new_sys;       /* prvni render / efekt VYP -> hned cilova */
            s_sys_mix = 1.0f;
        }
        s_sys_level = new_sys;
    }
    sys_pill_setup(&p, y);
    if (hdr_pill_fit(&p, &x))   /* rect pro tap -> System Health */
        s_sys_pill_rect = (prim_rect_t){p.x, p.y, p.computed_width, UI_DIM_PILL_H};
    else
        s_sys_pill_rect = (prim_rect_t){0, 0, 0, 0};

    p = (ui_pill_t){.y = y, .variant = UI_PILL_NORMAL, .value = sat_v,
                    .icon_render = ui_icon_sat_dish, .icon_size = 22,
                    .icon_color = UI_COLOR_OK_SOFT};
    hdr_pill_fit(&p, &x);

    /* HDOP pilulka ODSTRANENA z headeru (2026-09-23, na prani uzivatele) —
     * udelala misto pro SD ikonu nize. HDOP zustava dostupne v okne GPS/GNSS
     * (s_view=2, karta Poloha), tady jen prestalo byt kriticke pro prehled
     * na prvni pohled. `SCR_S_HDOP_L` je tim mrtvy string — ponechano v
     * screen_main_data.c pro pripad, ze by se HDOP pilulka nekdy vratila. */

    /* Pilulka smycky GPSDO (U01): stav smycky, v HOLD i doba. Je PRED CAL (dulezitejsi: nese
     * zivy stav reference) -> pri pretlaku vypadne az CAL, smycka se vzdy vejde. */
    char loop_v[16];
    hdr_loop_pill(&p, y, loop_v, sizeof loop_v);
    hdr_pill_fit(&p, &x);

    /* CAL: KOMPAKTNI "ribbon" chip (LED + "CAL", bez hodnoty), barva = stav kalibrace TDC (U28, hdr_cal_level).
     * ~67 px, takze se za pilulku smycky pred CPU blok vejde; v nejhorsim pretlaku ho fit-check vynecha. */
    { static const ui_pill_variant_t CV[4] = { UI_PILL_OK, UI_PILL_WARN, UI_PILL_BAD, UI_PILL_NORMAL };
      p = (ui_pill_t){.y = y, .variant = CV[hdr_cal_level() & 3], .value = "CAL", .has_led = true}; }
    hdr_pill_fit(&p, &x);

    /* SD karta: JEN ikona (bez labelu/hodnoty), nejnizsi priorita ze vsech —
     * za CAL, takze pri pretlaku vypadne jako prvni. Zobrazuje SUROVY
     * card-detect (PE3), ne stav mountu — kdyz karta neni vlozena, `hdr_pill_fit`
     * se proste nezavola a nezustane po ni zadna mezera (uzivatelsky pozadavek:
     * "pokud karta neni vlozena ikona se nezobrazi vubec"). */
    if (sd_export_ui_info()->present) {
        p = (ui_pill_t){.y = y, .variant = UI_PILL_NORMAL,
                        .icon_render = ui_icon_sdcard, .icon_size = 18,
                        .icon_color = UI_COLOR_ACC};
        hdr_pill_fit(&p, &x);
    }

    int16_t time_x = UI_DIM_SCREEN_W - SCR_MAIN_CLOCK_MARGIN;
    prim_draw_text((prim_point_t){time_x, 23}, s_time_buf, &ui_font_mono_25,
                   UI_COLOR_INK, PRIM_ALIGN_RIGHT);
    /* Label zony ("UTC"/"UTC+2") na radek DATA (vpravo dole) — mimo pilulky. */
    char dutc[24]; snprintf(dutc, sizeof dutc, "%s %s", date_v, (const char *)g_tz_label);
    prim_draw_text((prim_point_t){time_x, 46}, dutc, &ui_font_sans_14,
                   UI_COLOR_INK_3, PRIM_ALIGN_RIGHT);
    screen_main_redraw_cpu(1);   /* blok vytizeni CPU mezi pilulkami a hodinami */
}

static void uncert_draw(void);   /* σ+N vpravo v titulku (definice nize) */

static void render_body_title(void)
{
    int16_t x = UI_DIM_PADDING_X + 4;
    int16_t y = SCR_MAIN_TITLE_Y;
    /* „FREKVENCE A" jako JEDEN pojem (zadani UI §4), ne funkce a kanal zvlast. */
    /* 2026-10-27 (na prani uzivatele): nad kmitoctem se NEPISE „FREKVENCE“ ani „GATE x s“ (hradlo je na tlacitku GATE v patce,
     * rezim frekvence je zrejmy z jednotky Hz). 2026-10-28 (na prani uzivatele): nepise se ani oznaceni kanalu A/B (kanal je
     * na tlacitku CHAN v patce). V rezimu PERIODA se slovo „PERIODA“ ponechava, protoze jinak by se rezim poznal jen
     * z jednotky (ns/us/ms). */
    if (s_fx >= SM_FX_TI)                     /* v0.44.5: rozsirena funkce -- nazev vzdy (jednotka ji neprozradi) */
        x = draw_word(x, y, FX_NAME[s_fx], &ui_font_mono_22, UI_COLOR_ACC);
    else if (st.mode)
        x = draw_word(x, y, MODE_NAME[st.mode], &ui_font_mono_22, UI_COLOR_ACC);
    (void)x;
    /* Prava cast titulku = σ + pocet vzorku (zadani UI Zasada 2). Kresli se TADY,
     * aby mel plnou sirku titulniho radku JEDINEHO vlastnika: `screen_main_redraw_title`
     * cisti 0..800, takze kdyby σ+N kreslil nekdo jiny, po kazdem redrawu titulku
     * by zmizelo. Partial 1Hz update dela `screen_main_redraw_uncert` nad UZSIM boxem. */
    uncert_draw();
}

/* Velke cislo kmitoctu: hodnota je REALNE mereni z FPGA (nebo emulatoru), pri
 * chybejicim mereni simulace jako fallback — viz `freq_advance()`. Pocet mist
 * je dany magnitudou mereni (`num_layout`, zero-pad na sirku formatu).
 * Prekresleni je PER-SEGMENT DIRTY (screen_main_redraw_freq): prekresli jen
 * skupiny cislic, ktere se zmenily (resp. ocas od nich) -> stabilni cela cast se
 * neprekresluje. Drzime zive + predchozi cislice (shadow) + deskriptor. */
/* ⚠️ Kapacita 12 segmentu (drive 8): dynamicky format je deli jemneji — cela cast
 * az 4 skupiny + zlomek az 5 (trojice + osamocena posledni duveryhodna cislice
 * kvuli podtrzeni + 2 nejiste). Nejhorsi pripad 9; 12 je rezerva. */
#define NUM_SEG_MAX 12
static ui_digit_segment_t s_num_seg[NUM_SEG_MAX];
static char               s_num_buf[NUM_SEG_MAX][8];    /* aktualni cislice (zive) */
static char               s_num_prev[NUM_SEG_MAX][8];   /* cislice z minuleho snimku (per-segment dirty) */
static ui_big_number_t    s_num;
static int                s_num_ready = 0;
/* Cachovana geometrie cisla (monospace -> konstantni; spocte se v num_layout,
 * redraw_freq uz neprochazi prim_text_width kazdy snimek). ⚠️ Prepocitava se pri
 * KAZDE zmene formatu (jina magnituda mereni), ne jen jednou pri bootu. */
static int16_t            s_num_w, s_num_left, s_num_top;
static int16_t            s_seg_x[NUM_SEG_MAX];   /* x-pozice zacatku kazde skupiny cislic */
static uint8_t            s_seg_len[NUM_SEG_MAX]; /* delka textu kazde skupiny (cache misto strlen v hot-path) */

/* Stav kmitoctu (integer matematika, bez float). N = vsechny cislice jako jedno
 * cele cislo v LSB = 10^-`s_freq_frac` Hz; desetinna carka je az v zobrazeni. */
static uint64_t s_freq_n      = 0;   /* aktualni FREKVENCE v LSB = 10^-s_freq_frac Hz. VZDY frekvence
                                       (i v rezimu PERIODA) — cte ji statistika, SIM walk, freq_hz. */
static uint64_t s_freq_center = 0;   /* stred pasma FREKVENCE v LSB (rad mereni; NE fixne 10 MHz) */
/* Tentyz stred, ale v Hz — pro rekonstrukci z datalogu (ta pocita y z Hz, ne
 * z LSB). Drzime obe formy, at se nikde nedopocitava zpetne z `s_freq_center`
 * (pocet desetinnych mist je vlastnost formatovani, ne mereni). */
static double   s_freq_nominal_hz = 0.0;
static int      s_freq_frac   = 0;   /* desetinna mista FREKVENCE (LSB exponent pro s_freq_n) */
static int      s_freq_int    = 0;   /* cele cislice FREKVENCE (rebuild formatu jen pri zmene radu) */
/* ── ZOBRAZENI (footer PERIOD/FREQ toggle) ── `s_disp_n` je to, co se skutecne
 * kresli: v rezimu FREQUENCY = `s_freq_n`; v rezimu PERIOD = 1/f prepoctena do
 * ns/us/ms. Statistika/SIM/Math to NEvidi (pracuji dal s frekvenci). */
static uint64_t s_disp_n      = 0;   /* zobrazovane cislo (sirka = s_disp_total) */
static int      s_disp_total  = 0;   /* celkovy pocet cislic zobrazeneho formatu */
static int      s_disp_frac   = 0;   /* desetinna mista zobrazeneho formatu */
static int      s_disp_int    = 0;   /* cele cislice zobrazeneho formatu */
static uint8_t  s_disp_period = 0;   /* 1 = rezim PERIODA */
/* s_disp_recalc deklarovano vyse (u `st`) — pouziva ho i screen_main_button_action. */
static const char *s_disp_unit = "Hz";   /* "Hz" / "ns" / "us" / "ms" */
static double   s_disp_unit_s  = 1.0;    /* zobrazena jednotka -> sekundy (perioda: 1e-9/1e-6/1e-3) */
static uint8_t  s_layout_exact = 0u;     /* v0.44.5: num_layout -> vsechny cislice duveryhodne, bez podtrzeni (totalizace) */
static char     s_seps[NUM_SEG_MAX]; /* mutable separatory (num_layout: '.'/','/' '/SEP_NONE) */

/* ── #1: napojeni realnych/emulovanych dat FPGA na headline + statistiky ──────
 * s_freq_n (hinge, cte ho headline i vsechna statistika) je bud REALNY kmitocet
 * z FpgaTasku (g_freq_*), nebo — kdyz neni platne mereni — SIMULACE freq_step()
 * jako fallback (viditelne oznaceny). Format velkeho cisla se prizpusobuje
 * magnitude mereni (Hz..GHz). */
static uint32_t s_last_fpga_seq = 0;   /* posledni zpracovana SEQUENCE (kadence vzorku) */
static uint8_t  s_freq_is_sim   = 1;   /* 1 = headline zeny simulaci (fallback), 0 = realne mereni */
static uint8_t  s_freq_fmt_changed = 0;/* num_layout prestavel format -> nutny plny redraw zony */
static int      s_freq_unc_last = -1;  /* #1: posledni zapeceny pocet nejistych cislic (σy -> prestavba pri zmene) */

static void freq_fill_segments(void);   /* fwd (num_build_for naplni pocatecni hodnotu) */

static uint64_t pow10_u64(int e)
{
    uint64_t p = 1;
    while (e-- > 0) p *= 10u;
    return p;
}

/* Max sirka zony velkeho cisla [px] — rozpocet pro vyber poctu desetin.
 * Zona lezi SVISLE mezi hlavickou a mrizkou (`s_num_top` = baseline-72, vyska 88
 * konci presne na `SCR_MAIN_GRID_Y`), takze VODOROVNE je volna cela obrazovka a
 * omezuji jen jeji okraje: 800 - 2×10 px rezerva = 780.
 * Rozpocet (mono_75 monospace = 45 px/cislici, separatory ~15-18 px, "Hz" ~43):
 *   10 MHz  -> 8 celych + 5 desetin = 13 cislic ≈ 676 px -> vejde se PLNYCH 5 desetin
 *   1,4 GHz -> 10 celych + 4 desetiny = 14 cislic ≈ 736 px -> jedna desetina ustoupi
 * ⚠️ Drive 720 px zbytecne ubiralo desetinne misto uz kolem 1 GHz. */
#define FREQ_MAX_W  790

/* ⚠️ Delicka mezi `edge_count` a skutecnym kmitoctem se NEPREDPOKLADA — overuje se
 * proti `frequency_x100000` (viz `freq_frame_to_lsb`). Realna FPGA hlasi pocet
 * period vetve /4, emulator neděleneho signalu; pevna konstanta by jednu z nich
 * zobrazila 4x spatne. Pin27 (/16) svuj pocet period v ramci NEMA -> tam hi-res
 * dopocet nejde vubec (viz `g_freq_hires`). */
/* Kolik desetin ma smysl zobrazit: z reciproke dvojice (edges/gate) se da spocitat
 * libovolne mnoho, ze zaokrouhleneho `x100000` jen 5.
 * `FREQ_FRAC_SIM` = zakladni (SIM) format: o jedno desetinne misto VELKYM fontem
 * vic nez x1e5, takze pred dvema malymi nejistymi cislicemi jsou ctyri velke.
 * Fabrikace to neni — SIM hodnotu si stejne generuje `freq_step()` a cislo je
 * viditelne oznacene markerem "SIM". */
#define FREQ_FRAC_HIRES 7
#define FREQ_FRAC_X1E5  5
#define FREQ_FRAC_SIM   6

static uint8_t s_freq_hires = 0;   /* 1 = format postaveny pro hi-res dopocet (7 desetin) */

/* Prevod mereni z FPGA ramce na vnitrni LSB (= 10^-`s_freq_frac` Hz).
 *
 * HI-RES (`hires`): reciproky citac meri f = N / Δt, takze z `edge_count` (presny
 * pocet period vetve /4) a `gate_time_ns` (skutecna delka okna) se da podil spocitat
 * na VIC desetin, nez nese zaokrouhlene `frequency_x100000`. Ty cislice navic jsou
 * SKUTECNE (podil realne zmerenych velicin) — nejsou to vymyslene nuly; jen lezi pod
 * sumem (rozliseni TDC 2,5 ns / 0,25 s okno ~ 0,1 Hz pri 10 MHz), a prave proto je
 * posledni mista kresli ztlumene (SIGMA/FLOOR).
 * ⚠️ Pocita se DLOUHYM DELENIM (cela cast + cislice po jedne), NE `num × 10^frac / den`:
 * to by pri 7 desetinach pretekl uint64 uz kolem 10 MHz (2,5e22 >> 1,8e19).
 * ⚠️ `num = edges·mul · 4e8` (ticku/s) <= 1,6e18 — `edges·mul` <= 4e9 hlida
 * `fpga_freq_hires_mul`, pri prekroceni se degraduje na x1e5 misto tichého preteceni.
 * 🔴 F-0186: jmenovatel jsou PRESNE ticky okna (`fpga_freq_dt_ticks`), ne
 * `gate_time_ns` — to FPGA posila zaokrouhlene DOLU a hi-res byl o 0 az 2e-9 vys.
 *
 * FALLBACK (bez hi-res): 5 desetin z `x100000`. ⚠️ DELENIM `10^(5-frac)`, protoze
 * `x100000 × 10^frac / 1e5` by pri ~4 GHz pretekl (4e19 > 1,8e19). */
static uint64_t freq_frame_to_lsb(uint64_t x100000, uint64_t edges, uint64_t gate_ps, int hires)
{
    int frac = s_freq_frac;
    if (hires && gate_ps > 0u && edges > 0u) {
        /* ⚠️ NASOBITEL SE NEPREDPOKLADA, ALE OVERUJE — a to na JEDINEM miste
         * (`fpga_freq_hires_mul`, viz fpga_freq.h). `edge_count` muze byt pocet
         * period DELENE vetve (/4) NEBO neděleného signalu (emulator), takze
         * pevne „×4" davalo pri `fpgasim on 10000000` kmitocet 40 MHz. Autoritativni
         * je `frequency_x100000` z ramce; hi-res je jen JEMNEJSI ODECET TEHOZ,
         * ne druhy nezavisly vypocet. Kdyz nesedi zadny nasobitel, hi-res se
         * NEPOUZIJE — radeji 5 poctivych desetin nez 15 spatnych. */
        uint64_t mul = fpga_freq_hires_mul(x100000, edges, gate_ps);
        if (mul) {
            /* okno je PRESNE v ps (`gate_ps`); dlouhe deleni po cislicich je jen
             * v `fpga_freq_scaled` (jediny zdroj, bez 128bitoveho deleni) */
            return fpga_freq_scaled(edges * mul, gate_ps, frac);
        }
        /* zadny nasobitel nesedel -> spadni na x1e5 (nize) */
    }
    if (frac <= FREQ_FRAC_X1E5) return x100000 / pow10_u64(FREQ_FRAC_X1E5 - frac);
    return x100000 * pow10_u64(frac - FREQ_FRAC_X1E5);   /* format chce vic, data nemaji */
}

/* ── #1: dynamicky format velkeho cisla ──────────────────────────────────────
 * Poskladej segmenty (cela cast po skupinach 3 = tisicove '.', pak ',' a
 * `frac_digits` desetin) pro dany pocet celych cislic. Naplni s_num_seg/s_seps/
 * s_num + geometrii. Hodnoty cislic se doplni pozdeji freq_fill_segments().
 * @return skutecny pocet segmentu. */
static void num_geom_update(void);
static int num_layout(int int_digits, int frac_digits, int n_unc)
{
    if (int_digits < 1) int_digits = 1;
    if (int_digits > 12) int_digits = 12;
    if (frac_digits < 0) frac_digits = 0;
    /* v0.44.5: rozsirena funkce az 12 desetin (pomer dvou 10 MHz = 1 ± 1e-11) -- 13 cislic se vejde do d[20] i 12 segmentu */
    if (frac_digits > ((s_fx >= SM_FX_TI) ? 12 : FREQ_FRAC_HIRES)) frac_digits = (s_fx >= SM_FX_TI) ? 12 : FREQ_FRAC_HIRES;

    /* ── Skladba segmentu (delka / uroven / podtrzeni) + separator ZA kazdym ──
     * CELA cast: skupiny po 3 zprava, oddelene TECKOU (ceske tisice).
     * ZLOMEK: taky po trojicich, ale oddelene MEZEROU (SI styl) — po desetinne
     *   carce se uz zadna tecka nekresli, aby nebylo pochyb, co je desetinny
     *   oddelovac. `mono_25` ma prazdny glyf mezery (advance 15, zadny ink).
     * ⚠️ Uvnitr trojice se skupina jeste deli tam, kde se meni VZHLED (posledni
     *   duveryhodna cislice = modre podtrzeni, pak SIGMA a FLOOR mensim fontem);
     *   takove predely dostanou `UI_BIGNUM_SEP_NONE`, takze cislice zustanou
     *   slepene a trojice se opticky nerozpadne.
     * ⚠️ #51: kolik cislic je NEJISTYCH uz NENI natvrdo 2 — `n_unc` odvozuje
     *   volajici (`num_build_for` -> `freq_uncertain_frac`) z ROZLISENI hradla
     *   reciprocniho citace (√2·tdc/gate, deterministicke — NE simulace). SIM
     *   fallback dava 2 (nezmeneny vzhled).
     * 🔴 F-0177: `n_unc` = pocet NEJISTYCH cislic OD KONCE a smi zasahnout i do
     *   CELE casti. Do 2026-09-26 se sanitoval na [1, frac-1], tedy aspon jedna
     *   desetina byla vzdy „duveryhodna" a nesla modre podtrzeni — i kdyz
     *   rozliseni bylo horsi nez 0,1 Hz (nad ~7 MHz pri 0,25 s a TDC 2,5 ns;
     *   pri 100 MHz 1,4 Hz, pri 1,4 GHz ~20 Hz). Ted se sanituje na
     *   [1, celkem-1]: aspon 1 nejista (hi-res posledni misto lezi vzdy pod
     *   sumem) a aspon 1 duveryhodna (vedouci cislice). Podtrzeni tak skonci
     *   na posledni SKUTECNE duveryhodne cislici, klidne na desitkach Hz.
     *   Dokud je rozliseni pod 0,1 Hz, vychazi rozlozeni stejne jako drive.
     *   Pri 0/1 desetine zustava puvodni chovani (desetiny nejiste, bez podtrzeni). */
    int glen[NUM_SEG_MAX]; uint8_t glvl[NUM_SEG_MAX]; uint8_t gund[NUM_SEG_MAX];
    char gsep[NUM_SEG_MAX]; int gn = 0;

    int total = int_digits + frac_digits;
    int n_cert;                                    /* pocet duveryhodnych cislic ZLEVA */
    int no_und = 0;
    /* 2026-10-21: plati i pro 0/1 desetinu (driv „vse nejiste, bez podtrzeni") -- format se zkracuje na posledni platnou + jednu,
     * takze 1 desetina je bezny pripad (napr. 100 MHz pri 0,05 s bez regrese) a podtrzeni patri na jednotky Hz. */
    if (total < 2 || s_layout_exact) {       /* v0.44.5: s_layout_exact = cele cislo bez nejistoty (totalizace) */
        n_cert = total; no_und = 1;
    } else {
        if (n_unc < 1) n_unc = 1;
        if (n_unc > total - 1) n_unc = total - 1;
        n_cert = total - n_unc;
    }
    /* Vzhled cislice d (1 = nejlevejsi): duveryhodna / podtrzena / SIGMA / FLOOR. */
    #define DG_LVL(d) ((uint8_t)(((d) <= n_cert) ? UI_DIGIT_CERTAIN \
                      : (((d) == n_cert + 1) ? UI_DIGIT_SIGMA : UI_DIGIT_FLOOR)))
    #define DG_UND(d) ((uint8_t)((!no_und && (d) == n_cert) ? 1u : 0u))

    /* CELA cast: trojice zprava (konec trojice = (int_digits - q) % 3 == 0),
     * uvnitr trojice se deli jen pri zmene vzhledu (SEP_NONE = slepene). */
    int p = 1;
    while (p <= int_digits && gn < NUM_SEG_MAX) {
        uint8_t lvl = DG_LVL(p), und = DG_UND(p);
        int len = 1;
        while (p + len <= int_digits) {
            int q = p + len;
            if (((int_digits - (q - 1)) % 3) == 0) break;          /* q-1 uzavrela trojici */
            if (DG_LVL(q) != lvl || DG_UND(q) != und) break;       /* zmena vzhledu */
            len++;
        }
        int endpos = p + len - 1;
        glen[gn] = len; glvl[gn] = lvl; gund[gn] = und;
        if (endpos == int_digits)
            gsep[gn] = (frac_digits > 0) ? ',' : UI_BIGNUM_SEP_NONE;   /* desetinna carka */
        else
            gsep[gn] = (((int_digits - endpos) % 3) == 0) ? '.' : UI_BIGNUM_SEP_NONE;
        gn++; p += len;
    }

    /* ZLOMEK: trojice zleva oddelene mezerou, deleni pri zmene vzhledu. */
    p = 1;
    while (p <= frac_digits && gn < NUM_SEG_MAX) {
        int d = int_digits + p;
        uint8_t lvl = DG_LVL(d), und = DG_UND(d);
        int len = 0;
        while (p + len <= frac_digits) {                 /* rozsiruj, dokud se nic nemeni */
            int q = p + len;
            if (DG_LVL(int_digits + q) != lvl || DG_UND(int_digits + q) != und) break;
            if (len > 0 && ((q - 1) % 3) == 0) break;     /* hranice trojice */
            len++;
        }
        int endpos = p + len - 1;
        glen[gn] = len; glvl[gn] = lvl; gund[gn] = und;
        /* Mezera jen na skutecne hranici trojice, jinak segmenty slepit. */
        gsep[gn] = (endpos % 3 == 0 && endpos < frac_digits) ? ' ' : UI_BIGNUM_SEP_NONE;
        gn++; p += len;
    }
    gsep[gn - 1] = UI_BIGNUM_SEP_NONE;                    /* za poslednim segmentem nic */
    #undef DG_LVL
    #undef DG_UND

    for (int i = 0; i < gn - 1; i++) s_seps[i] = gsep[i];
    s_seps[(gn > 0) ? gn - 1 : 0] = '\0';

    s_disp_total = 0;
    for (int i = 0; i < gn; i++) {
        int L = glen[i];
        s_seg_len[i] = (uint8_t)L;
        memset(s_num_buf[i], '0', (size_t)L); s_num_buf[i][L] = '\0';
        s_num_seg[i].text           = s_num_buf[i];
        s_num_seg[i].level          = glvl[i];
        s_num_seg[i].with_underline = gund[i] ? true : false;
        s_disp_total += L;
    }
    s_disp_int  = int_digits;
    s_disp_frac = frac_digits;

    /* Nejiste cislice: MENSI font (`fade_font`) + tmavsi odstin (`ui_level_color`:
     * INK -> INK_4 -> INK_5). Posledni duveryhodna cislice ma modre podtrzeni
     * (UI_COLOR_ACC v `ui_big_number_render_tail`). */
    s_num = (ui_big_number_t){
        .x_center = UI_DIM_SCREEN_W / 2, .y_baseline = SCR_MAIN_NUMBER_Y_BASELINE,
        .main_font = &ui_font_mono_75, .fade_font = &ui_font_mono_52,
        .sep_font = &ui_font_mono_25, .decimal_font = &ui_font_mono_30,
        .unit_font = &ui_font_sans_32, .segments = s_num_seg, .segment_count = (int16_t)gn,
        .separators = s_seps, .sep_color = UI_COLOR_INK_3,
        .decimal_color = UI_COLOR_ACC, .unit = s_disp_unit, .unit_color = UI_COLOR_INK_2,
    };
    num_geom_update();
    return gn;
}

/* Cachovana geometrie cisla (sirka, levy okraj, x skupin) ze `s_num` -- VZDY z aktualniho `s_num.x_center`.
 * 🔴 v0.45.50 (L-0329): volat po KAZDE zmene `s_num.x_center`. Ukotveni carky (v0.45.13, num_build_for) posouvalo stred
 * az po num_layout a geometrie zustala z nevycentrovaneho stavu: u 9 999 999,x Hz (7 celych cislic, nominal 8) se cislo
 * kreslilo o pul cislice vpravo, dilci prekresleni (`s_seg_x`, `s_num_left`) ale mazalo na stare pozici -> pravy okraj
 * se nemazal a cislice se kreslily pres sebe; freq_area (RUN/STOP) taktez. */
static void num_geom_update(void)
{
    s_num_w    = ui_big_number_width(&s_num);
    s_num_left = (int16_t)(s_num.x_center - s_num_w / 2);
    s_num_top  = (int16_t)(SCR_MAIN_NUMBER_Y_BASELINE - 72);
    for (int i = 0; i < s_num.segment_count; i++) s_seg_x[i] = ui_big_number_seg_x(&s_num, (int16_t)i);
}

/* ── #51: kolik trailing cislic je NEJISTYCH (kresli se fade fontem) ───────────
 * (Od F-0177 se pocitaji i cislice CELE casti — viz telo a `num_layout`.)
 * Reciprocni citac s TDC krokem 2,5 ns a hradlem `gate_ns` ma kvantizacni
 * ROZLISENI ~√2·tdc/gate (relativne) = deterministicka fyzika, NEZAVISLA na
 * simulaci headline. Prepocet na Hz -> pocet duveryhodnych desetin = kolik
 * desetinnych mist ma mistni hodnotu jeste nad rozlisenim. Zbytek = nejiste.
 *   - SIM (gate_ns==0): vracime 2 -> nezmeneny vzhled simulace.
 *   - REAL/emulator (gate_ns z FPGA ramce, ~250e6 = 0,25 s): spocitane z hradla,
 *     takze delsi hradlo -> vic duveryhodnych cislic (spravne chovani citace).
 * ⚠️ ZADNY `log10` (nano.specs bez float printf je jina vec, ale libm log10 by
 *   zbytecne tahlo float — staci nasobeni 0,1 v celociselne smycce).
 * Vraci pocet nejistych desetin; volajici (`num_layout`) ho jeste sanituje. */
/* σ casove znacky TDC [ps]. Od v0.44.5 (STATUS #350) ZMERENA ZA BEHU z reziduí segmentu vybraneho kanalu
 * (fpga_freq_tdc_sigma_ps, protokol v3, ne pri koherentnim signalu); jinak nahrada `MP_TDC_PS` (meas_present.h, 105 ps
 * namerenych 2026-10-08 na architekture 0x041x). Jediny zdroj pro rozpocet nejistoty, podlahu presnosti i podlahu Allanu;
 * na web jde pres IPC (blok gpsdo, `tdc_ps_x10`). */
double screen_main_tdc_ps(void)
{
    const double s = fpga_freq_tdc_sigma_ps(-1, NULL, NULL);
    return (s > 0.0) ? s : MP_TDC_PS;
}

/* Nejistota reference [ppb] podle STAVU smycky GPSDO (viz mp_ref_ppb). Vola UiTask (gpsdo_get je pod kritickou sekci). */
double screen_main_ref_ppb(void)
{
    return gpsdo_ref_ppb(NULL);
}

/* RELATIVNI nejistota jednoho mereni (k=1) pro hlavni cislo: kvadraticky soucet max(σy@1s, rozliseni hradla) a nejistoty
 * reference podle stavu smycky. SPOLECNE pro frekvenci i periodu (relativne je u_T/T = u_f/f), aby se nemohly rozejit.
 * Vyzaduje znamy gate_ps (> 0). */
/* 2026-10-21: merila okna REGRESE? Hystereze (+1 za okno s regresi, -2 bez ni, 0..16; zapnout od 12, vypnout pod 4), aby jednotliva
 * zamitnuta okna (0,2-3 %) neprepinala podlahu a s ni pocet cislic. Plni freq_advance (UiTask), cte meas_u_rel. */
static uint8_t s_regr_cnt = 0, s_regr_act = 0;

/* Rezim poctu platnych cislic hlavniho cisla: 0 = podle signalu (max z σy, podlahy citace a reference; vychozi),
 * 1 = podle ROZLISENI CITACE (jen podlaha mp_res_floor_rel; zamerne bez σy zdroje a nejistoty reference, takze ukaze,
 * co by citac rozlisil u idealniho zdroje). Meni jen zobrazeni, ne statistiku. Persist v syscfg (vycpavka), UART `digits`. */
static uint8_t s_digits_res = 0;
void screen_main_set_digits_res(int on) { uint8_t n = on ? 1u : 0u; if (n != s_digits_res) { s_digits_res = n; s_disp_recalc = 1; } }
int  screen_main_digits_res(void)       { return s_digits_res; }
static void regr_track(uint8_t used)
{
    if (used) { if (s_regr_cnt < 16u) s_regr_cnt++; }
    else      { s_regr_cnt = (s_regr_cnt > 2u) ? (uint8_t)(s_regr_cnt - 2u) : 0u; }
    if (s_regr_cnt >= 12u) s_regr_act = 1u;
    else if (s_regr_cnt < 4u) s_regr_act = 0u;
}

/* RELATIVNI podlaha presnosti aktualniho okna (hlavni cislo i karty v oknech) -- jediny zdroj: mp_res_floor_rel. */
double screen_main_res_floor_rel(void)
{
    double gate = screen_main_gate_actual_s();
    return mp_res_floor_rel(gate, screen_main_freq_hz(), s_regr_act, screen_main_tdc_ps());
}

static double meas_u_rel(uint64_t gate_ps, double hz)
{
    /* #1 (2026-10-04): kdyz uz je NAMERENA σy@1s, pouzij ji — zahrnuje VSECHEN sum
     * (TDC kvantizaci + drift reference/generatoru za okno), ne jen teoretickou TDC
     * kvantizaci. Teoreticky vzorec totiz realnou nejistotu PODSTRELUJE (ignoruje
     * drift) -> display by tvrdil vic duveryhodnych cislic, nez mereni unese.
     * Fallback (jeste neni dost vzorku na σy): teoreticke rozliseni hradla. */
    if (s_digits_res)                               /* rezim „rozliseni citace“: jen podlaha citace, viz s_digits_res */
        return mp_res_floor_rel((double)gate_ps * 1e-12, hz, s_regr_act, screen_main_tdc_ps());
    double u_res = (double)screen_main_adev_1s();   /* relativni σy@1s; 0 = jeste neni */
    /* v0.40.4: σy pri tau = HRADLO z navazujicich oken (FpgaTask, win_adev_feed) -- to je rozptyl PRAVE zobrazeneho mereni;
     * σy@1s plati jen pro hradlo 1 s (pri 0,25 s byva vetsi, pri 10 s mensi). Do naplneni rady (16 oken) zustava σy@1s. */
    {   const float wa = g_win_adev;
        if (wa > 0.0f) u_res = (double)wa;
    }
    /* 🔴 2026-10-06: NAMERENY rozptyl smi nejistotu jen ZVETSIT, nikdy snizit pod
     * rozliseni hradla. Kdyz je signal synchronni s hodinami TDC (citac meri
     * vlastni referenci), lezi obe krajni hrany okna stale na STEJNEM kodu
     * retezu, kvantizacni chyba je konstantni, ne nahodna -- v rozptylu se
     * neprojevi a σy vyjde temer 0. Display pak tvrdil 10 000 000,000 0000 Hz
     * se vsemi cislicemi "duveryhodnymi", ackoli jedno okno 0,25 s nese pri
     * kroku TDC ~57 ps nanejvys ~3·10⁻¹⁰. Proto max(σy, √2·tdc/gate). */
    /* 🔴 2026-10-21: podlaha z regrese, kdyz ji okna pouzivaji (mp_res_floor_rel) -- dvoubodova (√2·105 ps/hradlo) byla s regresi
     * ~20x pesimisticka (namereno 2,9e-11 proti 5,9e-10 pri 0,25 s), displej tak skryval jednu az dve platne cislice. */
    {
        double gate_s = (double)gate_ps * 1e-12;
        double u_floor = mp_res_floor_rel(gate_s, hz, s_regr_act, screen_main_tdc_ps());
        if (!(u_res > u_floor)) u_res = u_floor;
    }
    /* 🔴 K tomu systematicka nejistota REFERENCE podle stavu smycky (kvadraticky): bez zamceni (volny chod OCXO, desitky
     * az stovky ppb az ppm) nesmi hlavni cislo tvrdit „duveryhodne“ cislice, ktere reference neunese. Za zamceni
     * (0,01 ppb) je to pod rozlisenim hradla a nic se nemeni. */
    {   double u_ref = screen_main_ref_ppb() * 1e-9;
        u_res = sqrt(u_res * u_res + u_ref * u_ref);
    }
    return u_res;
}

static int freq_uncertain_frac(uint64_t x100000, uint64_t gate_ps, int frac)
{
    /* 2026-10-21: bez zkratky „0/1 desetina -> vse nejiste" -- formát se nově zkracuje tak, aby za posledni platnou cislici zbyla
     * PRAVE JEDNA (num_build_for), takze 0 nebo 1 desetina je bezny pripad a podtrzeni musi skoncit na skutecne platne cislici. */
    if (gate_ps == 0u) return 2;       /* SIM -> nezmeneny vzhled (4 velke + 2 male) */
    double hz = (double)x100000 / 100000.0;
    if (hz <= 0.0) return 2;
    double res_hz   = meas_u_rel(gate_ps, hz) * hz;                  /* rozliseni v Hz */
    /* Nejista je kazda cislice OD KONCE, jejiz mistni hodnota je POD rozlisenim.
     * 🔴 F-0177: pocita se i do CELE casti (vysledek smi byt > frac) — driv se
     * tu vynucovala aspon jedna „duveryhodna" desetina, takze nad ~7 MHz
     * podtrzeni tvrdilo 0,1 Hz pri skutecnem rozliseni 1,4 Hz (100 MHz) ci
     * ~20 Hz (1,4 GHz). Mez [1, celkem-1] vynucuje `num_layout`. */
    double pv = 1.0;
    for (int i = 0; i < frac; i++) pv *= 0.1;           /* mistni hodnota posledni cislice */
    int n_unc = 0;
    while (pv < res_hz && n_unc < frac + 12) { n_unc++; pv *= 10.0; }
    return n_unc;
}

/* Totez pro PERIODU 1/f v jednotce `unit_s` (do 2026-10-18 tvrde 2 nejiste cislice bez ohledu na rozliseni: pri 10 MHz se tim
 * skryvaly 2 PLATNE desetiny, pri f < 100 Hz naopak mohlo zustat „platne" misto, ktere f v LSB 1e-7 Hz neunese).
 * Relativni nejistota = rozliseni mereni (`meas_u_rel`) ⊕ kvantizace f v LSB (10^-s_freq_frac Hz / f) -- perioda se pocita z f,
 * ne z gate/edges (TODO: T = gate_ps/edges, STATUS #323 a). */
static int period_uncertain_frac(uint64_t x100000, uint64_t gate_ps, int frac, double unit_s)
{
    if (gate_ps == 0u) return 2;                        /* SIM -> nezmeneny vzhled */
    double hz = (double)x100000 / 100000.0;
    if (hz <= 0.0 || unit_s <= 0.0) return 2;
    double lsb = 1.0;
    for (int i = 0; i < s_freq_frac; i++) lsb *= 0.1;   /* LSB frekvence [Hz] */
    double u_lsb = lsb / hz;
    double u_rel = meas_u_rel(gate_ps, hz);
    u_rel = sqrt(u_rel * u_rel + u_lsb * u_lsb);
    double res = u_rel * (1.0 / hz) / unit_s;           /* nejistota periody v zobrazene jednotce */
    double pv = 1.0;
    for (int i = 0; i < frac; i++) pv *= 0.1;
    int n_unc = 0;
    while (pv < res && n_unc < frac + 12) { n_unc++; pv *= 10.0; }
    return n_unc;
}

/* Poskladej format pro dane mereni: urci pocet celych cislic a zvol NEJVIC desetin,
 * ktere (a) `max_frac` povoluje (kolik jich zdroj unese) a (b) vejdou se do
 * FREQ_MAX_W. Naplni pocatecni hodnotu a shadow.
 * Volat pri INITu a pri zmene magnitudy/zdroje. */
static void disp_update(void);   /* fwd — prepocet s_disp_n z s_freq_n dle rezimu */

/* Jednotka a pocet CELYCH cislic pro periodu 1/f (SI predpona tak, aby mantisa
 * byla 1 <= m < 1000).
 *
 * 🔴 JEDEN ZDROJ PRAVDY pro dve mista, ktera se driv mohla rozejit:
 *   - `num_build_for` podle toho STAVI format,
 *   - `freq_advance` podle toho pozna, ze se format MUSI prestavet.
 * Driv se prestavba spoustela jen pri zmene dekady FREKVENCE (`idg != s_freq_int`),
 * jenze uvnitr jedne frekvencni dekady se perioda posune o dekadu take:
 *   f = 9 999 999 Hz -> 100,0 ns (3 cele cislice)
 *   f = 1 000 000 Hz ->   1,0 us (1 cela cislice)   <- tataz dekada f (7 cislic)!
 * Format se neprestavel a `freq_fill_segments` plni od LSB nahoru, takze pri
 * pretečeni **TISE ZAHODIL VEDOUCI CISLICI** (z 1000 ns bylo „000"). */
static void period_fmt_of(double hz, const char **unit, double *unit_s, int *int_digits)
{
    double t_ns = (hz > 0.0) ? 1e9 / hz : 0.0;
    double t_disp;
    if      (t_ns >= 1e9) { t_disp = t_ns / 1e9;  *unit = "s";  *unit_s = 1.0;   }
    else if (t_ns >= 1e6) { t_disp = t_ns / 1e6;  *unit = "ms"; *unit_s = 1e-3;  }
    else if (t_ns >= 1e3) { t_disp = t_ns / 1e3;  *unit = "us"; *unit_s = 1e-6;  }
    else if (t_ns >= 1.0) { t_disp = t_ns;        *unit = "ns"; *unit_s = 1e-9;  }
    else                  { t_disp = t_ns * 1e3;  *unit = "ps"; *unit_s = 1e-12; }
    uint64_t whole = (uint64_t)t_disp;
    int n = 1;
    for (uint64_t t = whole; t >= 10ull; t /= 10ull) n++;
    *int_digits = n;
}

/* ── v0.44.5: hodnota rozsirene funkce (s_fx >= SM_FX_TI) ─────────────────────────────────────────────────────────
 * fx_eval spocita velicinu, jeji nejistotu (k = 1, ve stejne jednotce) a kratky popis pro titulni radek (misto σy+N).
 * Bez platnych dat ok = 0 a popis rekne PROC -- velke cislo pak ukaze nuly se znackou BEZ DAT (prazdna hodnota je
 * u meridla k nerozeznani od poruchy). Vola UiTask (freq_advance, 20 Hz). */
typedef struct {
    double v, u;              /* hodnota a nejistota prumeru [jednotka unit_s]; v sekundach u casu, jinak primo */
    const char *unit;         /* NULL = bezrozmerne */
    double unit_s;            /* prevod zobrazene jednotky (cas: 1 / 1e-3 / ...; jinak 1) */
    uint8_t ok, exact, time;  /* exact = cele cislo bez nejistych cislic (totalizace); time = volit jednotku casu */
    char info[44];
} fx_val_t;
static fx_val_t    s_fxv;                                  /* posledni hodnota */
static int         s_fx_int = -1, s_fx_frac = -1;          /* format pri posledni stavbe */
static const char *s_fx_unit = NULL;
static double      s_fx_unit_s = 0.0;
static int8_t      s_fx_ok = -1;
static uint32_t    s_fx_build_ms = 0u;

/* kmitocet kanalu z ramce: hi-res z dvojice hrany/okno, jinak x1e5 */
static double fx_ch_hz(const fpga_meas_t *m, int ch)
{
    const int prim = ((ch != 0) == (fpga_meas_chb_primary(m) != 0));
    const uint64_t x = fpga_meas_freq_ch(m, ch);
    if (x == 0u) return 0.0;
    const uint64_t e  = prim ? m->edge_count : (uint64_t)m->edges_b;
    const uint64_t dt = prim ? m->gate_ps : m->dt_b_ps;
    const double h = (e && dt) ? fpga_freq_hires_hz(x, e, dt) : 0.0;
    return (h > 0.0) ? h : (double)x / 100000.0;
}

static void fx_time_unit(double t, const char **u, double *us)
{
    if      (t >= 1.0)   { *u = "s";  *us = 1.0;   }
    else if (t >= 1e-3)  { *u = "ms"; *us = 1e-3;  }
    else if (t >= 1e-6)  { *u = "us"; *us = 1e-6;  }
    else if (t >= 1e-9)  { *u = "ns"; *us = 1e-9;  }
    else                 { *u = "ps"; *us = 1e-12; }
}

static void fx_eval(fx_val_t *o)
{
    memset(o, 0, sizeof *o);
    o->unit_s = 1.0;
    fpga_meas_t m;
    const int seen = fpga_freq_get_last(&m) ? 1 : 0;
    const int live = seen && fpga_freq_link_ok() && !(m.error_flags & FPGA_ERR_SIGNAL_LOST);
    const double gate = (screen_main_gate_actual_s() > 0.0) ? screen_main_gate_actual_s() : 0.25;
    const uint32_t now = HAL_GetTick();
    switch (s_fx) {
    case SM_FX_TI: case SM_FX_PHASE: case SM_FX_PW: case SM_FX_DUTY: {
        const int rc = fpga_freq_ev_pair_rc();
        const uint8_t pr = fpga_freq_proto();
        if (pr != 3u && pr != 0u) { snprintf(o->info, sizeof o->info, "jen protokol v3 (FPGA FW 0x05xx)"); return; }
        if (rc == 127) { snprintf(o->info, sizeof o->info, "čeká na nastavení FPGA"); return; }
        if (rc == -2)  { snprintf(o->info, sizeof o->info, "jen protokol v3 (FPGA FW 0x05xx)"); return; }
        if (rc == -1)  { snprintf(o->info, sizeof o->info, "FPGA FW bez párování (CAPS bit20)"); return; }
        if (rc == 0)   { snprintf(o->info, sizeof o->info, "SET_CONFIG do FPGA selhal"); return; }
        /* prumer pres intervaly jednoho hradla: parovani dava ~1 interval na segment 25 ms (40/s), kruh drzi 64 */
        uint32_t nl = (uint32_t)(gate * 40.0 + 0.5);
        if (nl < 1u) nl = 1u;
        if (nl > 64u) nl = 64u;
        double mean = 0.0, sd = 0.0; uint32_t n = 0u, tot = 0u;
        static uint32_t s_tot = 0u, s_tot_ms = 0u;
        if (!fpga_freq_ab_stat(nl, &mean, &sd, &n, &tot)) {
            snprintf(o->info, sizeof o->info, (s_fx == SM_FX_PW || s_fx == SM_FX_DUTY) ? "žádný pulz na A" : "žádný par A->B (signál A i B?)");
            return;
        }
        if (tot != s_tot) { s_tot = tot; s_tot_ms = now; }
        else if ((uint32_t)(now - s_tot_ms) > 2000u) { snprintf(o->info, sizeof o->info, "žádný nový interval > 2 s"); return; }
        /* v0.45.23: odecet zpozdeni kanalu. Sirka pulzu / strida: ulozene zpozdeni B-A z kalibrace (stejne cesty); interval
         * a faze A-B: nula nastavena pri spolecnem signalu na obou vstupech (oba kanaly jdou pres predelicku, kalibrace
         * B = pin A tu neplati). Bez kalibrace se hodnota nekoriguje a popisek to rika. */
        const int is_pw = (s_fx == SM_FX_PW || s_fx == SM_FX_DUTY);
        double corr_ps = 0.0;
        const int corr_ok = is_pw ? fpga_freq_pw_skew(&corr_ps, NULL, NULL) : fpga_freq_ti_offset(&corr_ps);
        const double t = (mean - corr_ps) * 1e-12;
        double ut = ((n > 1u) ? sd / sqrt((double)n) : sd) * 1e-12;
        const double fl = screen_main_tdc_ps() * 1e-12 * 1.41421356 / sqrt((double)n);   /* dvojice znacek na interval */
        if (ut < fl) ut = fl;
        if (s_fx == SM_FX_TI || s_fx == SM_FX_PW) {
            o->v = t; o->u = ut; o->time = 1u;
            const unsigned long s10 = (sd < 9.9e6) ? (unsigned long)(sd * 10.0 + 0.5) : 99999990ul;   /* bez %f; strop 9,99 us */
            snprintf(o->info, sizeof o->info, "n=%lu  jedno %lu,%lu ps%s", (unsigned long)n, s10 / 10ul, s10 % 10ul,
                     corr_ok ? (is_pw ? "  kal" : "  nula") : (is_pw ? "  BEZ KAL" : ""));
        } else {
            const double fa = live ? fx_ch_hz(&m, 0) : 0.0;
            if (!(fa > 0.0)) { snprintf(o->info, sizeof o->info, "chybí kmitočet A"); return; }
            if (s_fx == SM_FX_PHASE) {
                double ph = fmod(t * fa * 360.0, 360.0);
                if (ph < 0.0) ph += 360.0;
                o->v = ph; o->u = ut * fa * 360.0; o->unit = "\xC2\xB0";
            } else {
                o->v = t * fa * 100.0; o->u = ut * fa * 100.0; o->unit = "%";
            }
            snprintf(o->info, sizeof o->info, "n=%lu  z intervalu a f_A", (unsigned long)n);
        }
        o->ok = 1u;
        return;
    }
    case SM_FX_RATIO: {
        const double fa = live ? fx_ch_hz(&m, 0) : 0.0, fb = live ? fx_ch_hz(&m, 1) : 0.0;
        if (!(fa > 0.0) || !(fb > 0.0)) {
            snprintf(o->info, sizeof o->info, !(fa > 0.0) ? "chybí signál A" : "chybí signál B");
            return;
        }
        const double tdc = screen_main_tdc_ps();
        const double ua = mp_res_floor_rel(gate, fa, s_regr_act, tdc), ub = mp_res_floor_rel(gate, fb, s_regr_act, tdc);
        o->v = fa / fb; o->u = o->v * sqrt(ua * ua + ub * ub);
        snprintf(o->info, sizeof o->info, "f_A / f_B, jedno okno");
        o->ok = 1u;
        return;
    }
    case SM_FX_TOTAL: {
        uint64_t n = 0u; uint32_t rs = 0u;
        if (!fpga_freq_v3_total(&n, &rs)) { snprintf(o->info, sizeof o->info, "čeká na hrany A (protokol v3)"); return; }
        o->v = (double)n; o->exact = 1u;
        if (rs) snprintf(o->info, sizeof o->info, "hran od výběru, přerušení %lu", (unsigned long)rs);
        else    snprintf(o->info, sizeof o->info, "hran od výběru funkce");
        o->ok = 1u;
        return;
    }
    default: return;
    }
}

/* cele cislice hodnoty v zobrazene jednotce (aspon 1) */
static int fx_int_digits(double vd)
{
    if (!(vd >= 1.0)) return 1;
    int n = 1;
    for (double p = 10.0; vd >= p && n < 12; p *= 10.0) n++;
    return n;
}

/* desetin tolik, aby posledni platna cislice byla nad nejistotou a za ni nejvys dve nejiste (jako hlavni cislo) */
static int fx_frac_for(double res)
{
    if (!(res > 0.0)) return 3;
    int f = 0;
    for (double pv = 1.0; pv > res / 10.0 && f < 12; pv *= 0.1) f++;
    return f;
}

static int fx_unc(double res, int frac)
{
    if (!(res > 0.0)) return 1;
    double pv = 1.0;
    for (int i = 0; i < frac; i++) pv *= 0.1;
    int n = 0;
    while (pv < res && n < frac + 12) { n++; pv *= 10.0; }
    return n;
}

/* jednotka a cele cislice aktualni hodnoty */
static void fx_fmt(const fx_val_t *o, const char **u, double *us, int *idg)
{
    *u = o->unit; *us = o->unit_s;
    if (o->time) fx_time_unit(o->ok ? o->v : 1e-9, u, us);
    *idg = fx_int_digits(o->ok ? o->v / *us : 0.0);
}

/* Stavba formatu velkeho cisla pro rozsirenou funkci (cast „zobrazeni" num_build_for). */
static void fx_layout(void)
{
    const char *u; double us; int idg;
    fx_fmt(&s_fxv, &u, &us, &idg);
    const double res = s_fxv.ok ? s_fxv.u / us : 0.0;
    s_disp_period = 0u;
    s_disp_unit = u; s_disp_unit_s = us;
    int fmax = s_fxv.exact ? 0 : fx_frac_for(res);
    if (!s_fxv.ok) fmax = 0;
    s_layout_exact = (uint8_t)(s_fxv.exact && s_fxv.ok);
    for (int frac = fmax; ; frac--) {
        num_layout(idg, frac, s_fxv.ok ? fx_unc(res, frac) : 99);
        if (s_num_w <= FREQ_MAX_W || frac == 0) break;
    }
    s_layout_exact = 0u;
    s_freq_unc_last = -1;                    /* prestavbu podle nejistoty kmitoctu vypnout; ridi ji fx_poll */
    s_fx_int = idg; s_fx_frac = s_fxv.exact ? 0 : fx_frac_for(res); s_fx_unit = u;   /* POZADOVANY pocet desetin (ne orezany sirkou) */ s_fx_unit_s = us; s_fx_ok = (int8_t)s_fxv.ok;
    s_fx_build_ms = HAL_GetTick();
}

static void num_build_for(uint64_t x100000, uint64_t edges, uint64_t gate_ps, int max_frac)
{
    uint64_t whole = x100000 / 100000ull;
    int int_digits = 1;
    for (uint64_t t = whole; t >= 10ull; t /= 10ull) int_digits++;

    /* ── 1) FREKVENCNI stav (drzi ho statistika / SIM walk / screen_main_freq_hz —
     *        VZDY, i v rezimu PERIODA). Frac = kolik nese zdroj (hi-res 7 / x1e5 5 / sim). ── */
    s_freq_int  = int_digits;
    s_freq_frac = (max_frac > FREQ_FRAC_HIRES) ? FREQ_FRAC_HIRES : max_frac;
    s_freq_n    = x100000 ? freq_frame_to_lsb(x100000, edges, gate_ps, s_freq_hires) : 0u;
    s_freq_nominal_hz = (double)whole;
    s_freq_center     = (whole > 0u) ? whole * pow10_u64(s_freq_frac) : s_freq_n;

    /* ── 2) ZOBRAZENI: FREQUENCY nebo PERIODA (footer toggle `st.mode`), od v0.44.5 i rozsirena funkce. ── */
    s_disp_period = (uint8_t)(st.mode & 1);
    if (s_fx >= SM_FX_TI) {
        fx_layout();
    } else if (!s_disp_period) {
        s_disp_unit = SCR_S_UNIT_HZ; s_disp_unit_s = 1.0;
        for (int frac = max_frac; ; frac--) {
            /* Za posledni platnou (podtrzenou) cislici: prvni nejista VELKYM fontem (SIGMA), dalsi malym (FLOOR) -- zobrazuji se
             * vsechny (zadani uzivatele 2026-10-21; kratka verze v0.31.3 je skryvala). */
            num_layout(int_digits, frac, freq_uncertain_frac(x100000, gate_ps, frac));
            if (s_num_w <= FREQ_MAX_W || frac == 0) break;
        }
        /* v0.45.13: UKOTVENI desetinne carky. Pri drobnem kolisani kolem mocniny 10 (10.000.000 Hz <-> 9.999.999) se menil
         * pocet celych cislic (8<->7) a centrovane cislo poskakovalo carkou o pul cislice -- neslo cist. Nominalni pocet
         * cislic bereme z hodnoty ZVYSENE o ~0,2 % (whole >> 9), takze hodnota tesne pod mocninou 10 ma stejny nominal jako
         * nad ni; x_center se posune o (nominal - aktualni)*sirka_cislice/2 a carka drzi misto, cela cast se meni jen vlevo. */
        {
            uint64_t wr = whole + (whole >> 9);
            int nom_int = 1;
            for (uint64_t t = wr; t >= 10ull; t /= 10ull) nom_int++;
            const int dw = prim_text_width("0", &ui_font_mono_75);          /* sirka cislice (monospace) */
            const int sw = prim_text_width(".", &ui_font_mono_25);          /* sirka tecky mezi trojicemi (sep_font) */
            const int dots = (nom_int - 1) / 3 - (s_disp_int - 1) / 3;      /* o kolik tecek ma nominalni format vic */
            s_num.x_center = (int16_t)(UI_DIM_SCREEN_W / 2 + ((nom_int - s_disp_int) * dw + dots * sw) / 2);
            num_geom_update();   /* L-0329: dilci prekresleni a freq_area musi mazat tam, kde se cislo opravdu kresli */
        }
        s_freq_unc_last = freq_uncertain_frac(x100000, gate_ps, s_disp_frac);  /* #1: zapamatuj pro trigger prestavby */
        /* 🔴 2026-10-21: kmitocet (`s_freq_n`, `s_freq_frac`) si NECHAVA plne rozliseni zdroje (max_frac) -- cte ho Math/limity, okno
         * Odchylka xN (nasobi az 1e6) i SIM; zobrazene cislo `s_disp_n` se na `s_disp_frac` desetin orizne v disp_update (stejne jako
         * v rezimu PERIODA). Driv `s_freq_frac = s_disp_frac`, coz pri zkraceni formatu zhrubilo i tyto veliciny. */
    } else {
        const char *u; double us; int p_int;
        period_fmt_of((double)x100000 / 100000.0, &u, &us, &p_int);
        s_disp_unit = u; s_disp_unit_s = us;
        for (int frac = FREQ_FRAC_HIRES; ; frac--) {
            num_layout(p_int, frac, period_uncertain_frac(x100000, gate_ps, frac, us));
            if (s_num_w <= FREQ_MAX_W || frac == 0) break;
        }
        s_freq_unc_last = period_uncertain_frac(x100000, gate_ps, s_disp_frac, us);   /* trigger prestavby jako u frekvence */
    }

    disp_update();   /* naplni s_disp_n (freq: = s_freq_n; period: 1/f -> jednotka) */
    freq_fill_segments();
    for (int i = 0; i < s_num.segment_count; i++) strcpy(s_num_prev[i], s_num_buf[i]);
    s_num_ready = 1;
}

/* Prepocet zobrazovaneho cisla `s_disp_n` z frekvence `s_freq_n` podle rezimu.
 * Vola se po KAZDE zmene s_freq_n bez rebuilu formatu (SIM krok, drzeny FPGA seq). */
static void disp_update(void)
{
    if (s_fx >= SM_FX_TI) {                  /* v0.44.5: rozsirena funkce -- hodnota z fx_eval v jednotce formatu */
        uint64_t lim = pow10_u64(s_disp_total);
        double d = s_fxv.ok ? (s_fxv.v / s_disp_unit_s) * (double)pow10_u64(s_disp_frac) + 0.5 : 0.0;
        if (!(d > 0.0)) d = 0.0;
        uint64_t n = (d >= 1.8e19) ? (lim - 1u) : (uint64_t)d;
        s_disp_n = (n >= lim) ? lim - 1u : n;   /* pretecen formatu resi fx_poll prestavbou; tady jen neprekrocit sirku */
        return;
    }
    if (!s_disp_period) {
        /* 2026-10-21: zobrazeni muze mit mene desetin nez kmitocet -> ORIZNOUT (ne zaokrouhlit: prenos by pridal vedouci cislici,
         * kterou format nema -- 9 999 999,9996 -> „0.000.000,000", viz period_fmt_of). Posledni kreslena cislice je nejista. */
        int drop = s_freq_frac - s_disp_frac;
        s_disp_n = (drop > 0) ? s_freq_n / pow10_u64(drop) : s_freq_n;
        return;
    }
    double f = (double)s_freq_n / (double)pow10_u64(s_freq_frac);   /* Hz */
    if (f <= 0.0) { s_disp_n = 0; return; }
    double t_disp = (1.0 / f) / s_disp_unit_s;                       /* v jednotce s_disp_unit */
    s_disp_n = (uint64_t)(t_disp * (double)pow10_u64(s_disp_frac) + 0.5);
}

/* Init: zakladni SIM format pro 10 MHz (bez hi-res dvojice), 6 desetin =
 * 4 velke + 2 male nejiste. */
static void num_build(void)
{
    num_build_for(10000000ull * 100000ull, 0u, 0u, FREQ_FRAC_SIM);   /* 10 MHz × 1e5 */
}

/* SIM fallback: mean-revert random walk kolem `s_freq_center` (posledni znamy rad).
 * Krok ~±0,05 Hz, navrat /32 -> pasmo ~±0,3 Hz: cela cast stabilni, desetinna mista
 * zivot.
 * ⚠️ Amplituda se POCITA Z `s_freq_frac`, ne pevne v LSB: LSB je 10^-frac Hz, takze
 * konstantni krok by pri jinem poctu desetin znamenal jinou FYZIKALNI amplitudu
 * (pri 5 desetinach by pevnych ±524288 LSB delalo ±5 Hz misto ±0,05 Hz a rozkmitalo
 * by i celou cast). Takhle zustava vzhled simulace stejny v kazdem formatu. */
static void freq_step(void)
{
    static uint32_t rng = 0xDEADBEEFu;
    rng = rng * 1664525u + 1013904223u;
    int64_t amp = (int64_t)pow10_u64(s_freq_frac) / 20;         /* ~0,05 Hz v LSB */
    if (amp < 1) amp = 1;                                       /* bez desetin: min. 1 LSB */
    int64_t r    = (int64_t)((rng >> 12) & 0xFFFFF) - 0x80000;  /* ±524288 */
    int64_t step = r * amp / 0x80000;                           /* -> ±amp */
    int64_t off  = (int64_t)s_freq_n - (int64_t)s_freq_center;
    off += step - (off / 32);                                   /* random walk + decay (/32) */
    int64_t v = (int64_t)s_freq_center + off;
    if (v < 0) v = 0;
    s_freq_n = (uint64_t)v;
    disp_update();   /* prepocitej zobrazovane cislo (period: 1/f) */
}

/* ── #1: aktualizace s_freq_n ze ZDROJE (real FPGA / emulator, jinak SIM fallback).
 * REAL (FpgaTask `g_freq_*`) ma prednost; bez platneho mereni -> `freq_step()`.
 * Pri zmene magnitudy prestavi format (num_build_for) a nahodi s_freq_fmt_changed
 * (redraw_freq pak udela plny redraw misto per-segment). Prechod REAL<->SIM resetuje
 * statistiku (nemichat nekompatibilni vzorky). Volat 1×/tik z redraw_freq (on-main)
 * NEBO screen_main_freq_sim_step (off-main) — nikdy obe zaroven (jinak dvojity krok).
 * ⚠️ Seqlock cteni: FpgaTask (Normal) muze preemptnout UiTask (BelowNormal) a jeho
 * zapis je atomicky (kriticka sekce) + `g_freq_seq` roste kazdou zmenou -> re-check
 * seq odhali soubezny commit bez nutnosti FreeRTOS kriticke sekce tady. */
/* F-0183: kmitocet pri poslednim prestaveni formatu v REALNEM rezimu (0 = jeste
 * zadne). Slouzi k poznani, ze se zmenil MERENY SIGNAL i v ramci teze dekady. */
static double s_freq_ref_hz = 0.0;

/* F-0188/F-0189: patri kmitocet k PRAVE merenemu signalu? Tentyz prah 1e-4 proti
 * tez referenci jako detekce zmeny signalu, takze vzorek, ktery by statistiku
 * vynuloval, se do ni nesmi dostat ani jinou cestou (fronta, rekonstrukce z logu).
 * Bez reference (SIM, start) = 1. */
int screen_main_signal_match(double hz)
{
    if (s_freq_ref_hz <= 0.0) return 1;
    return (hz > 0.0) && fabs(hz / s_freq_ref_hz - 1.0) <= 1e-4;
}
double screen_main_signal_ref_hz(void) { return s_freq_ref_hz; }
/* U03 (revize UI 2026-11-26): pocitadlo zmen mereneho signalu (zmena kmitoctu > 1e-4, kanalu, SIM <-> REAL).
 * Cte ho okno MERENI prezentace, aby nulovalo svou statistiku spolu s pyramidou (do te doby michalo signaly). */
static uint32_t s_sig_epoch = 0;
uint32_t screen_main_signal_epoch(void) { return s_sig_epoch; }

static void freq_advance(void)
{
    if (!s_num_ready) num_build();   /* format musi existovat (off-main cesta nema ready-guard) */

    uint32_t seq; uint64_t x100000, edges, gate_ps; uint8_t valid, hires, regr;
    do { seq = g_freq_seq; x100000 = g_freq_x100000; valid = g_freq_valid;
         edges = g_freq_edges; gate_ps = g_freq_gate_ps; hires = g_freq_hires; regr = g_freq_regr; }
    while (seq != g_freq_seq);

    /* v0.44.5: rozsirena funkce -- nova hodnota kazdy tik; jiny RAD / jednotka / platnost -> prestavba hned, jiny pocet
     * desetin (nejistota) nejvys 1x za 2 s (sum σ by jinak format prestavoval porad dokola a zona by blikala). */
    if (s_fx >= SM_FX_TI) {
        fx_eval(&s_fxv);
        const char *u; double us; int idg;
        fx_fmt(&s_fxv, &u, &us, &idg);
        const int fr = s_fxv.exact ? 0 : fx_frac_for(s_fxv.ok ? s_fxv.u / us : 0.0);
        if (idg != s_fx_int || us != s_fx_unit_s || u != s_fx_unit || (int8_t)s_fxv.ok != s_fx_ok)
            s_disp_recalc = 1;
        else if (s_fxv.ok && fr != s_fx_frac && (uint32_t)(HAL_GetTick() - s_fx_build_ms) >= 2000u)
            s_disp_recalc = 1;
        else
            disp_update();
    }

    /* Prepnul se FREQUENCY <-> PERIOD (footer toggle) -> vynut rebuild formatu
     * z posledni znamé FREKVENCE (na novém mereni / SIM kroku nezavisle). */
    if (s_disp_recalc) {
        s_disp_recalc = 0;
        double f_hz = (double)s_freq_n / (double)pow10_u64(s_freq_frac);
        uint64_t fx = (f_hz > 0.0) ? (uint64_t)(f_hz * 100000.0 + 0.5)
                                   : (10000000ull * 100000ull);
        double keep_nom = s_freq_nominal_hz;   /* F-0184: jen format, NE reference y */
        num_build_for(fx, 0u, 0u, s_freq_hires ? FREQ_FRAC_HIRES : FREQ_FRAC_SIM);
        if (keep_nom > 0.0) s_freq_nominal_hz = keep_nom;
        s_freq_fmt_changed = 1;
        s_last_fpga_seq    = seq - 1u;   /* dalsi realne mereni znovu vyhodnot */
    }

    if (valid && x100000 > 0) {
        if (s_freq_is_sim) { s_freq_is_sim = 0; screen_main_stats_reset(); s_sig_epoch++;
                             s_last_fpga_seq = seq - 1u; s_freq_fmt_changed = 1; }  /* SIM->REAL: sundej marker */
        if (seq != s_last_fpga_seq) {                 /* NOVE mereni */
            s_last_fpga_seq = seq;
            regr_track(regr);                         /* 2026-10-21: podlaha presnosti (regrese / dvoubodova) s hysterezi */
            uint64_t whole = x100000 / 100000ull;
            int idg = 1; for (uint64_t t = whole; t >= 10ull; t /= 10ull) idg++;
            if (idg > 12) idg = 12;
            /* Dve RUZNE veci, ktere se do 2026-09-27 sly jednou podminkou:
             *  fmt_need   = format uz neodpovida hodnote (jiny RAD, prepnuti /4<->/16,
             *               format periody) -> format se MUSI prestavet, jinak by
             *               `freq_fill_segments` zahodila vedouci cislici nebo
             *               dokreslovala nuly, ktere mereni nenese;
             *  sig_change = meri se JINY signal nebo zdroj -> navic vynulovat statistiku
             *               a nastavit novy nominal.
             * 🔴 F-0184: do te doby kazda zmena RADU nulovala statistiku a posunula
             * nominal. Jenze signal PRESNE kolem 10 MHz (hlavni pripad pouziti) kmita
             * mezi 9 999 999,x a 10 000 000,x — pri TDC 2,5 ns ma jedno mereni sum
             * ~0,14 Hz — takze se statistika nulovala porad dokola a Allan ani
             * histogram se nikdy nenasbiraly; nominal navic skakal o 1 Hz (y o 1e-7).
             * 🔴 F-0183: a naopak JINY signal v teze dekade (40 -> 60 Hz, 10 -> 12 MHz)
             * statistiku NEnuloval (rad stejny) — michala se y proti staremu nominalu
             * a pri nizkem kmitoctu i s jinym τ0 (vzorek = K hradel, #27).
             * Signal se pozna z RELATIVNI zmeny proti PRESNEMU kmitoctu pri poslednim
             * nulovani (`s_freq_ref_hz`), ne proti nominalu: nominal je cele Hz, takze
             * u 40,9 Hz je |y| = 2 % legitimne. Prah 1e-4 je o rady nad driftem
             * oscilatoru i nad sumem mereni a hluboko pod zmenou signalu. Overeno
             * prepisem v `docs/audit/sim/2026-09-26_f0183_detekce.js`. */
            int fmt_need   = (idg != s_freq_int || hires != s_freq_hires);
            int sig_change = (hires != s_freq_hires);
            /* 🔴 F-0192: kmitocet pro detekci z PRESNYCH ticku (hi-res), `x100000`
             * jen kdyz nasobitel nesedi. LSB `x100000` (1e-5 Hz) je pod ~0,1 Hz vetsi
             * nez prah 1e-4, takze by se nulovalo pri kazdem preklopeni zaokrouhleni
             * (dnes f_min ~0,19 Hz s rezervou 2x; nova deska meri bez predelicky). */
            double hz_now = hires ? fpga_freq_hires_hz(x100000, edges, gate_ps) : 0.0;
            if (!(hz_now > 0.0)) hz_now = (double)x100000 / 100000.0;
            if (s_freq_ref_hz <= 0.0) sig_change = 1;          /* prvni realne mereni */
            else if (fabs(hz_now / s_freq_ref_hz - 1.0) > 1e-4) sig_change = 1;
            /* Zmena KANALU (FW >= 0x041E): data A a B jsou ruzne mereni, i kdyz maji stejny kmitocet —
             * statistika (Allan, histogram, trend) se nesmi slepit. Prvni mereni po startu jen zapamatuje. */
            {   static int8_t s_chan_ref = -1;
                if (s_chan_ref != (int8_t)g_freq_chan) {
                    if (s_chan_ref >= 0) sig_change = 1;
                    s_chan_ref = (int8_t)g_freq_chan;
                } }
            /* 🔴 V rezimu PERIODA hlidej JESTE format periody: ta se posune o dekadu
             * i UVNITR jedne frekvencni dekady (9,99 MHz -> 100 ns / 1,00 MHz -> 1 us),
             * takze samotne `idg` to nechytne a `freq_fill_segments` by tise zahodila
             * vedouci cislici. Viz `period_fmt_of`. */
            if (!fmt_need && s_disp_period) {
                const char *u; double us; int p_int;
                period_fmt_of((double)x100000 / 100000.0, &u, &us, &p_int);
                if (p_int != s_disp_int || us != s_disp_unit_s) fmt_need = 1;
            }
            if (s_freq_unc_last >= 0 &&
                (s_disp_period ? period_uncertain_frac(x100000, gate_ps, s_disp_frac, s_disp_unit_s)
                               : freq_uncertain_frac(x100000, gate_ps, s_disp_frac)) != s_freq_unc_last)
                fmt_need = 1;   /* #1: σy dokonvergovala / zmenil se stav smycky (reference) -> jiny pocet nejistych cislic */
            if (fmt_need || sig_change) {
                double keep_nom = s_freq_nominal_hz;
                s_freq_hires = hires;
                num_build_for(x100000, edges, gate_ps,
                              hires ? FREQ_FRAC_HIRES : FREQ_FRAC_X1E5);
                s_freq_fmt_changed = 1;
                if (sig_change) {                     /* jiny signal/zdroj -> nemichat s pyramidou */
                    screen_main_stats_reset();
                    /* 🔴 F-0188: zahodit i vzorky, ktere FpgaTask uz slozil (fronta)
                     * nebo sklada (akumulator) — jsou ze starého nebo smiseneho
                     * signalu a prosly by do cerstve pyramidy (y ~ Δf/f, dozivani
                     * az tydny na dlouhych τ). Zbytek hlida `screen_main_signal_match`. */
                    fpga_stat_flush();
                    s_freq_ref_hz = hz_now;
                    s_sig_epoch++;                    /* U03: statistika okna MERENI se nuluje taky */
                } else {
                    s_freq_nominal_hz = keep_nom;     /* F-0184: jen format, reference y zustava */
                }
            } else {
                s_freq_n = freq_frame_to_lsb(x100000, edges, gate_ps, hires);
                disp_update();
            }
        }
        /* stejny seq -> hodnota drzi (FPGA ~4/s, displej 20 Hz) */
        return;
    }

    if (!s_freq_is_sim) { s_freq_is_sim = 1; screen_main_stats_reset(); s_freq_fmt_changed = 1;
                          s_freq_ref_hz = 0.0; }  /* REAL->SIM: ukaz marker; referenci signalu znovu zachytit */
    freq_step();
}

/* Rozlozi s_freq_n do segmentu (MSB first, zero-pad na pevnou sirku). */
static void freq_fill_segments(void)
{
    char d[20];
    memset(d, '0', sizeof d);   /* hardening: kdyby Σ s_seg_len > s_freq_total, cti '0' (ne smeti) */
    uint64_t v = s_disp_n;
    for (int i = s_disp_total - 1; i >= 0; i--) { d[i] = (char)('0' + (int)(v % 10u)); v /= 10u; }
    int p = 0, n = s_num.segment_count;
    for (int s = 0; s < n; s++) {
        int L = s_seg_len[s];                /* cachovana delka (num_layout) misto strlen */
        for (int k = 0; k < L; k++) s_num_buf[s][k] = d[p++];
        s_num_buf[s][L] = '\0';
    }
}

/* Obdelnik velkeho cisla (vc. jednotky) = clear/podbarvovaci zona. Shodny s
 * partial-redraw oblasti v screen_main_redraw_freq: vyska 88 konci presne nad
 * horni hranou karet mrizky (SCR_MAIN_GRID_Y), takze jim podbarveni nezasahuje
 * do okraju. Platny az po num_layout (cachovana geometrie; meni se s formatem). */
static prim_rect_t freq_area(void)
{
    return (prim_rect_t){(int16_t)(s_num_left - 2), s_num_top,
                         (int16_t)(s_num_w + 10), 88};
}

/* MAXIMALNI zona, kterou cislo muze zabrat = vycentrovanych `FREQ_MAX_W` + rezerva
 * na jednotku a podtrzeni. Pouziva ji `screen_main_redraw_freq_area` jako clear:
 * cislo je vycentrovane, takze pri zmene formatu se hybe i jeho levy okraj a
 * sledovat "predchozi" zonu je krehke (viz komentar tam).
 * ⚠️ Vodorovne je v tomto pasu volna cela obrazovka (lezi mezi hlavickou a
 * mrizkou), takze prekryv nehrozi. Svisle zona konci PRESNE na `SCR_MAIN_UNCERT_Y`
 * (s_num_top = baseline-72 = BODY_Y+22, +88 = BODY_Y+110) -> pas σ+N se necisti. */
static prim_rect_t freq_clear_area(void)
{
    int16_t w = (int16_t)(FREQ_MAX_W + 20);
    if (w > UI_DIM_SCREEN_W) w = UI_DIM_SCREEN_W;
    return (prim_rect_t){(int16_t)((UI_DIM_SCREEN_W - w) / 2), s_num_top, w, 88};
}

/* STOP -> lehke cervene podbarveni cele zony kmitoctu (mereni STOJI). Kresli se
 * jen kdyz je zastaveno; pri RUN zustava cisty gradient. */
static void freq_tint_if_stopped(void)
{
    if (st.running) return;
    prim_fill_rect(freq_area(), UI_COLOR_FREQ_STOP_BG, PRIM_BLEND_OVER);
}

/* Big number rendered directly over the gradient background. HW (DMA2D) glyph
 * blend zapnut JEN pro tohle velke cislo (mereny kmitocet) — ostatni text jede CPU. */
static void render_body_number(void)
{
    if (!s_num_ready) num_build();   /* jednou; jitterovany stav pak prezije full render */
    freq_tint_if_stopped();          /* az PO num_build — potrebuje cachovanou geometrii */
    prim_set_glyph_accel(1);
    ui_big_number_render(&s_num);
    prim_set_glyph_accel(0);
}

/* ── GPSDO statistika z MERENEHO kmitoctu ───────────────────────────────────
 * Frakcni odchylka y=(f-f0)/f0 (f0 = `s_freq_nominal_hz`, tj. rad mereni).
 * Zdroj je realne mereni z FPGA (nebo SIM fallback — viz `freq_advance`).
 * ⚠️ Vzorkuje se pri NOVEM mereni (`g_freq_seq`), v SIM rezimu 1x/s — kadenci ridi
 * `app_gpsdo_tick_stats_sample`. Pyramida ale porad predpoklada ~1 s rozestup
 * (τ0=1s); presny τ0 = skutecny rozestup az s MathTaskem (#27). Do (a) plocheho ring bufferu
 * (kratkodobe: trend 60s, offset, drift, σy@1s) a (b) decimacni pyramidy
 * (dlouhodoby Allan, tau 1..100000+ s, viz adev_feed). Prekresleni 1x/s.
 * 🔴 F-0179: ulozeni a mezisoucty v DOUBLE, ne float. Drive tu stalo „Float OK"
 * — jenze f0 je CELE Hz, takze |y| < 1/f, a float ma relativni krok 6e-8: pri
 * 10 kHz je kvantizace y ~7e-12 a dekadove soucty (acc ~1e-3) ~1e-11. Simulace
 * (`docs/audit/sim/2026-09-26_float_podlaha.js`, stabilni zdroj 1e-12): ADEV
 * 3,2x vys pri 1 MHz a tau 1000 s, 4,4x pri 100 kHz, a pri 10 kHz / 1 kHz
 * vysla NULA (sum zmizel v kvantizaci, body z grafu tise vypadly). */
/* Plochy ring = jen kratkodobe (trend 60s, offset, drift, σy@1s). DLOUHODOBY Allan
 * (tau az 100000 s / 100+ dni) resi decimacni pyramida nize. Vzorkuje se 1/s. */
#define STAT_N    120               /* 1/s -> 120 s (trend 60s + drift baseline) */
#define TREND_WIN 60                /* trend sparkline = posledni okno 60 s (1/s) */
static double s_y[STAT_N] DTCM_BSS;                 /* F-0179: double, viz vyse */
static int   s_y_head = 0, s_y_count = 0;
/* Historie pro SPEKTROGRAM (okno s_view=26): vzorky y po 1 s, plni se VZDY (i kdyz je okno zavrene), takze po otevreni
 * okna je videt cela historie a ne jen to, co bylo namalovano za otevreni. Ulozeno jako float RELATIVNE k prvnimu
 * vzorku od resetu (`s_wf_ref`): absolutni y muze byt radu 1e-7 (offset reference) a float by smazal sum 1e-11. */
#define WF_HIST 720                 /* 720 vzorku po 1 s = 12 min */
static float    s_wf[WF_HIST] DTCM_BSS;
/* Ring HISTOGRAMU: az HIST_N = 3600 vzorku po 1 s (1 h), float relativne k `s_wf_ref` (stejny vztazny bod a stejny pocitadlo
 * `s_wf_n` jako spektrogram -> reset statistik nuluje oba). 14,4 kB v DTCM. Scratch pro median/MAD (kvickselekt ho
 * permutuje) lezi v bezne RAM — DTCM_APP by s druhym polem pretekl (~52 + 14 kB > 64 kB). */
#define HIST_N 3600
static float    s_hy[HIST_N] DTCM_BSS;
static float    s_hscr[HIST_N];
static bool     s_hist_detrend = true;   /* odecet linearniho trendu pred binovanim (tlacitko v patce okna) */
static double   s_wf_ref = 0.0;
static uint32_t s_wf_n = 0u;        /* vzorku od resetu (absolutni index dalsiho vzorku) */
static void adev_feed(double v);    /* fwd — decimacni pyramida (dlouhodoby Allan) */
static void adev_break_all(void);   /* fwd — V2: mezera v rade */
static void adev_feed_filtered(double y, double y_lam, int lam_ok);   /* fwd — vstup do pyramid pres filtr odlehlych */
static double s_y_pi[STAT_N];       /* dvoubodove vzorky pro ADEV z plocheho okna */
static float adev_1s_cum(void);   /* fwd - definice az za pyramidou */
#define ADEV_GAP_S 30u                /* V2: mezera mezi vzorky pyramidy > tolik s = zlom (kratsi diry se ignoruji) */
static uint8_t  s_adev_gate_open = 1;   /* V1: 0 = reference neni ustalena, vzorky se do pyramidy nevkladaji */
static uint32_t s_adev_last_s;          /* g_uptime_s posledniho vzorku vlozeneho do pyramidy (0 = zatim zadny) */
static void trend_feed(double v);   /* fwd — decimacni pyramida (dlouhodoby trend) */

static uint32_t s_stats_ver = 0;          /* verze dat: roste s kazdym vzorkem (change-key oken) */
static uint32_t s_stats_nsamp = 0;        /* vzorku od posledniho nulovani (web `/api/stab`) */
static float    s_tau0_mean = 0.0f, s_tau0_dev = 0.0f;   /* bod 6: skutecne τ0 vzorku */
static uint32_t s_tau0_n = 0;

/* #27 cast 2: meritko osy τ = zmerene τ0 vzorku. Vzorky se od `d0a02e5` skladaji
 * podle POCTU mereni, takze jsou stejne dlouhe a stage s ma skutecne τ =
 * 10^s·m·τ0 — staci tedy osu a popisky vynasobit prumernym τ0 (pri nizkem
 * kmitoctu 1,02-1,05 s i vic; pod ~1 Hz > 1 s). Jen pri REALNEM mereni a od
 * 8 vzorku; jinak 1 s (SIM vzorkuje 1x/s, prvni vzorky jeste nejsou prumer). */
static float tau0_scale(void)
{
    if (s_tau0_n >= 8u && s_tau0_mean > 0.0f && screen_main_gate_actual_s() > 0.0)
        return s_tau0_mean;
    return 1.0f;
}

/* Popisek τ na 3 platne cislice ("1,05 s", "10,5 s", "105 s", "1,05 ks"). */
static void fmt_tau_lbl(char *b, size_t n, float tau)
{
    const char *u = "s";
    if (tau >= 1000.0f) { tau /= 1000.0f; u = "ks"; }
    /* Modulo omezuje cifry i pro kompilator (-Wformat-truncation): nejdelsi
     * vystup je "99999 ks" = 8 znaku. */
    if (!(tau >= 0.0f)) tau = 0.0f;
    if (tau < 10.0f) {
        unsigned c = (unsigned)(tau * 100.0f + 0.5f) % 1000u;
        snprintf(b, n, "%u,%02u %s", c / 100u, c % 100u, u);
    } else if (tau < 100.0f) {
        unsigned c = (unsigned)(tau * 10.0f + 0.5f) % 1000u;
        snprintf(b, n, "%u,%u %s", c / 10u, c % 10u, u);
    } else {
        snprintf(b, n, "%u %s", (unsigned)(tau + 0.5f) % 100000u, u);
    }
}

/* ── JEDINY ZDROJ PRAVDY pro frakcni odchylku y = (f − f0) / f0 ───────────────
 * f0 = `s_freq_nominal_hz` = rad prave merene veliciny; 0 = jeste nezname
 * (pred prvnim merenim, nebo kmitocet < 1 Hz) -> vraci 0.
 *
 * 🔴 PROC TO JE FUNKCE, A NE VZOREC NA MISTE (audit F-0037): tenhle vypocet
 * existoval DVAKRAT a obe kopie se rozesly. `stats_sample` pouzival pevne
 * meritko `off_n * 1e-14`, ktere plati JEN pro `s_freq_frac == 7` a `f0 == 10 MHz` —
 * jenze obojí je dynamicke (`frac` je 7 hi-res / 6 SIM / 5 pro vetev /16 a `f0`
 * je cokoli od 32 kHz po 1,4 GHz). V dnesnim vychozim stavu (SIM, frac = 6)
 * vychazela `y` **10x mensi**, pri vetvi /16 100x. Druha cesta
 * (`stats_seed_tick` v app_gpsdo.c, rekonstrukce z datalogu) pocitala SPRAVNE —
 * a obe konci ve STEJNE ADEV pyramide, takze se v ni michala dve meritka.
 * Zive na tom visi Offset, σy@1s, Drift, trend, histogram, σy(τ) tabulka,
 * Allanuv graf, ℒ(f) i prahovy monitor (`g_adev_1s`).
 * ⚠️ Kdo bude potrebovat `y` na tretim miste, VOLA TOHLE — nepise vzorec znovu.
 *
 * ⚠️ Presnost: pracuje se s ABSOLUTNIM kmitoctem, ne s odchylkou v LSB. Pri
 * 1,4 GHz a 7 desetinach je `s_freq_n` ~1,4e16, tedy nad presnym rozsahem
 * double (2^53 ≈ 9e15) — zaokrouhleni je ale ~2 LSB = 2e-7 Hz, zatimco
 * nejmensi odchylka, ktera nas zajima, je pri tom kmitoctu ~0,014 Hz
 * (rozliseni TDC). Relativni chyba ~2e-5 je proti sumu mereni zanedbatelna
 * a stoji za to mit JEDEN vzorec misto dvou. */
double screen_main_frac_dev(double hz)
{
    double f0 = s_freq_nominal_hz;
    if (f0 <= 0.0) return 0.0;
    return (hz - f0) / f0;       /* F-0179: double — float zde smazal sum pri nizkem f */
}

/* Jediné místo, kudy vzorek vstupuje do statistiky (ring, Allan, trend). */
/* `y` = zobrazeny odhad (Omega/Pi), `y_pi` = dvoubodovy prumer (ADEV/HDEV), `y_lam` = z prumernych fazi (MDEV/TDEV). */
static void stats_push(double y, double y_pi, double y_lam, int lam_ok)
{
    s_y_pi[s_y_head] = y_pi;
    s_y[s_y_head] = y;                    /* plochy ring (kratkodobe) */
    s_y_head = (s_y_head + 1) % STAT_N;
    if (s_y_count < STAT_N) s_y_count++;
    if (s_adev_gate_open) {               /* V1: neustalena reference (nabeh, FLL) do pyramidy nepatri */
        /* v0.45.14 (audit): vzorek prichazi jednou za delku hradla, takze pevnych 30 s zlomilo pyramidu pri KAZDEM vzorku hradla
         * 100 s (statistika by se nikdy nenashromazdila). Mez = max(30 s, 3x hradlo): do 10 s beze zmeny, 100 s -> 300 s. */
        const uint32_t g3 = 3u * (fpga_gate_idx_ms((uint8_t)st.gate) / 1000u);
        const uint32_t gap = (g3 > ADEV_GAP_S) ? g3 : ADEV_GAP_S;
        if (s_adev_last_s != 0u && (uint32_t)(g_uptime_s - s_adev_last_s) > gap) adev_break_all();   /* V2 */
        s_adev_last_s = g_uptime_s ? g_uptime_s : 1u;
        adev_feed_filtered(y_pi, y_lam, lam_ok);   /* decimacni pyramidy (ADEV z Pi, MDEV z fazi), pres filtr odlehlych */
    }
    trend_feed(y);                        /* decimacni pyramida (dlouhodoby trend, az ~60 dni) */
    if (s_wf_n == 0u) s_wf_ref = y;       /* spektrogram: vztazny bod = prvni vzorek od resetu */
    s_wf[s_wf_n % WF_HIST] = (float)(y - s_wf_ref);
    s_hy[s_wf_n % HIST_N]  = (float)(y - s_wf_ref);
    s_wf_n++;
    s_stats_ver++;                        /* histogram okno prekresli jen pri zmene */
    s_stats_nsamp++;
}

/* SIM fallback: vzorek = aktualni hodnota headline. */
static void stats_sample(void)
{
    /* `s_freq_n` je v LSB = 10^-`s_freq_frac` Hz -> na Hz a pak pres jediny
     * zdroj pravdy vyse. (Drive tu bylo pevne `off_n * 1e-14` — viz F-0037.) */
    double f = (double)s_freq_n / (double)pow10_u64(s_freq_frac);
    { const double ys = screen_main_frac_dev(f); stats_push(ys, ys, ys, 1); }   /* SIM: jeden prubeh */
}

/* Spektrogram: pocet vzorku od resetu a vzorek podle absolutniho indexu (0 = prvni po resetu). Vraci 0, kdyz vzorek
 * jeste neexistuje nebo uz byl prepsan (starsi nez WF_HIST). Vola jen UiTask (stejne jako `stats_push`). */
uint32_t screen_main_wf_count(void) { return s_wf_n; }
int screen_main_wf_get(uint32_t idx, float *y)
{
    if (idx >= s_wf_n || (s_wf_n - idx) > (uint32_t)WF_HIST) return 0;
    if (y) *y = s_wf[idx % WF_HIST];
    return 1;
}

/* ── ADRET: fazove porovnani normalu z historie kmitoctu (okno ADRET FAZE, s_view=54) ─────────────────────────────────────
 * Fazovy graf je to, co zadani UI (kap. „Δf normalu") chce misto frekvencniho: fáze je primarni, frekvence je jeji derivace a v grafu
 * by byla samy sum. Prima fazova razitka z FPGA (protokol v3, dělič N za TDC) zatim nejsou, proto se faze INTEGRUJE z 1s vzorku
 * kmitoctu (ring `s_hy`, 1 h): x_i = sum_{j<=i} (y_j − y0)·τ0, kde y0 = odchylka referencniho kmitoctu f0 (NUL), τ0 = 1 s.
 * ⚠️ Rozdil proti primemu razitku: sum vzorku y (σy@1 s ≈ 1,4e-10 u hradla 0,25 s) se sciti jako nahodna chuze (σx ~ σy·√N·1 s),
 * zatimco primo mereny fazovy rozdil by mel konstantni chybu ~105 ps. Prumerne Δf/f je ale presne to samé (sklon faze) a jeho
 * nejistota se pocita z rozptylu vzorku s korekci na autokorelaci (efektivni pocet vzorku), ne z kvantizace.
 * Vola jen UiTask (cte ring, ktery plni `stats_push` tamtez). Vraci 0, dokud neni dost dat. */
int screen_main_adret(uint32_t n_req, double f0_hz, float *xs, int xs_max, screen_main_adret_t *o)
{
    if (o == NULL || xs == NULL || xs_max < 2) return 0;
    memset(o, 0, sizeof *o);
    int n = (int)((s_wf_n < (uint32_t)HIST_N) ? s_wf_n : (uint32_t)HIST_N);
    if (n_req < (uint32_t)n) n = (int)n_req;
    if (n < 4) return 0;
    const uint32_t g0 = s_wf_n - (uint32_t)n;
    const double f_nom = s_freq_nominal_hz;
    const double u0 = ((f_nom > 0.0) ? (f0_hz - f_nom) / f_nom : 0.0) - s_wf_ref;   /* f0 v tychz relativnich jednotkach jako ring */

    double sum = 0.0;
    for (int i = 0; i < n; i++) sum += (double)s_hy[(g0 + (uint32_t)i) % HIST_N] - u0;
    const double mean = sum / (double)n;
    double c0 = 0.0, c1 = 0.0, prev = 0.0;
    for (int i = 0; i < n; i++) {
        double d = ((double)s_hy[(g0 + (uint32_t)i) % HIST_N] - u0) - mean;
        c0 += d * d;
        if (i > 0) c1 += d * prev;
        prev = d;
    }
    double rho = (c0 > 0.0) ? c1 / c0 : 0.0;
    if (rho < 0.0) rho = 0.0;
    if (rho > 0.99) rho = 0.99;
    double neff = (double)n * (1.0 - rho) / (1.0 + rho);
    if (neff < 2.0) neff = 2.0;

    /* Faze: kumulativni soucet po 1 s, do xs se uklada kazdy `stride`-ty bod + posledni (graf je sirsi nez 1 px na vzorek az pri malem n). */
    const int stride = (n + xs_max - 2) / (xs_max - 1);
    double x = 0.0, xmin = 0.0, xmax = 0.0;
    int np = 0;
    xs[np++] = 0.0f;
    for (int i = 0; i < n; i++) {
        x += ((double)s_hy[(g0 + (uint32_t)i) % HIST_N] - u0) * 1e9;     /* ns (τ0 = 1 s) */
        if (x < xmin) xmin = x;
        if (x > xmax) xmax = x;
        if ((i + 1) % stride == 0 || i == n - 1) { if (np < xs_max) xs[np++] = (float)x; }
    }
    o->n = (uint32_t)n;
    o->mean = mean;
    o->sd = sqrt(c0 / (double)(n - 1));
    o->neff = neff;
    o->x_end_ns = x;
    o->x_min_ns = xmin;
    o->x_max_ns = xmax;
    o->npts = np;
    return 1;
}

/* Verze statistickych dat — histogram okno se prekresli jen kdyz se zmeni
 * (v okne se nevzorkuje -> obsah je konstantni, zadne 2x/s prazdne redraws). */
uint32_t screen_main_stats_version(void) { return s_stats_ver; }

/* σy@τ=1s pro prahovy monitor (alarm.c). Vraci 0, dokud neni aspon 2 bloky
 * vzorku — volajici to MUSI odlisit od "vynikajici stability", jinak by prazdna
 * statistika vypadala jako nula. `stats_adev` je definovana az nize, proto fwd. */
static float stats_adev(int m);
static float stats_adev_win(int m);
/* sigma_y(1 s) pro snapshot / web / UART: VZDY filtrovana pyramida od resetu (nezavisle na zvolenem pohledu karty). */
float screen_main_adev_1s(void)
{
    return adev_1s_cum();
}
/* A2: zive okno (poslednich <= 120 s) pro prahovy monitor v alarm.c - rychle reaguje na zhorseni; zobrazeni jede z akumulatoru. */
float screen_main_adev_1s_live(void) { return stats_adev_win(1); }

static double stat_at(int age)  /* age 0 = nejnovejsi */
{
    int idx = (s_y_head - 1 - age + 2 * STAT_N) % STAT_N;
    return s_y[idx];
}

static float stats_mean(int n)
{
    if (n > s_y_count) n = s_y_count;
    if (n <= 0) return 0.0f;
    double s = 0; for (int i = 0; i < n; i++) s += stat_at(i);
    return (float)(s / (double)n);
}

static float stats_pp(int n)
{
    if (n > s_y_count) n = s_y_count;
    if (n <= 0) return 0.0f;
    double mn = stat_at(0), mx = mn;
    for (int i = 1; i < n; i++) { double v = stat_at(i); if (v < mn) mn = v; if (v > mx) mx = v; }
    return (float)(mx - mn);
}

/* Non-overlapping ADEV plocheho ringu pro tau = m vzorku (tau0=1 s, 1/s). Pouziva
 * se pro σy@1s (m=1). Dlouhodoby Allan dela pyramida (adev_stage). >=2 bloky. */
static float stats_adev_win(int m)
{
    int blocks = s_y_count / m;
    if (blocks < 2) return 0.0f;
    double prev = 0; int have = 0; double acc = 0; int nd = 0;
    for (int b = 0; b < blocks; b++) {
        double bs = 0;
        for (int j = 0; j < m; j++) bs += s_y_pi[(s_y_head - 1 - (b * m + j) + 2 * STAT_N) % STAT_N];
        bs /= (double)m;
        if (have) { double d = bs - prev; acc += d * d; nd++; }
        prev = bs; have = 1;
    }
    return (nd > 0) ? sqrtf((float)(0.5 * acc / (double)nd)) : 0.0f;
}

/* Drift (df/dt) = linearni trend frakcni odchylky pres okno [1/s]. Metoda dvou
 * pulek: (prumer novejsi pulky - prumer starsi pulky) / odstup centroidu. */
static float stats_drift(void)
{
    int h = s_y_count / 2;
    if (h < 1) return 0.0f;
    double nm = 0, om = 0;
    for (int i = 0; i < h; i++) { nm += stat_at(i); om += stat_at(s_y_count - 1 - i); }
    nm /= (double)h; om /= (double)h;
    double dt = (double)h;                /* odstup centroidu pulek [s] (vzorky × 1 s) */
    return (dt > 0.0) ? (float)((nm - om) / dt) : 0.0f;
}

/* ── Decimacni pyramida pro DLOUHODOBY Allan (tau 1..100000 s, ohranicena pamet) ──
 * Vzorek y (1/s) jde do stage 0; po 10 vzorcich se jejich prumer posune do dalsi
 * stage (tau ×10). Stage s drzi prumery na tau=10^s s. Pokryje 100+ dni v ~2,9 kB
 * (plochy buffer by chtel desitky MB). */
#define ADEV_STAGES 7                 /* tau = 1, 10, 100, 1k, 10k, 100k, 1M s (V6: sedma stage, 1M s = 11,6 dne) */
/* Prumeru na stage. 60 (drive 24) kvuli hustsimu Allanovu grafu (2026-09-27):
 * body τ = m·10^s s s mantisou m az 9 (viz `DENS_M`) potrebuji pro MDEV/HDEV
 * M >= 3m+1 = 28 prumeru, a s 24 by se nespocitaly vubec. Pri m = 9 zbyva ADEV
 * 43 clenu, MDEV 35 a HDEV 34. Vedlejsi efekt i u vychozich 1-2-5: vic clenu
 * (uzsi pas nejistoty), za cenu delsi pameti stage (60·10^s s misto 24·10^s s). */
#define ADEV_RING   60
/* 🔴 F-0187: stage nese vedle prumeru kmitoctu Ybar i FAZI uvnitr bloku:
 *   E = (prumer faze bloku - faze na jeho zacatku) / delka bloku   (τ0 = 1).
 * Bez ni je stage jen faze PODVZORKOVANA po 10^s τ0 — ADEV a HDEV tomu staci
 * (potrebuji jen prumery kmitoctu pres τ), ale MDEV ne: prumeroval by m bodu
 * faze misto n = m·10^s a u bileho PM vychazel 3,2x (stage 1) az 10x (stage 2)
 * vysoko a bily PM se hlasil jako blikavy (sim/2026-09-27_mdev_pyramida.js).
 * S E je MDEV nad stage PRESNE standardni MDEV (τ0 = 1), jen se starty po 10^s.
 * Decimace x10: Ybar = Σ Ybar_j / 10,  E = Σ (C_j + E_j) / 100,
 * C_j = Σ Ybar predchozich podbloku. Stage 0 (blok = 1 vzorek) ma E = 0.
 * `e_n` = kolik NEJNOVEJSICH polozek ma E platne: rekonstrukce z datalogu
 * (10s prumery) fazi uvnitr bloku nezna, takze MDEV se nad ni nepocita. */
#define ADEV_KIND_ADEV  0
#define ADEV_KIND_MDEV  1
#define ADEV_KIND_HDEV  2
#define ADEV_MMAX       9            /* nejvetsi mantisa m (DENS_M) */
#define ADEV_WIN_ITEMS  600          /* V3: pamet okna ~600 clenu kazde stage (tau = 1 s: 10 min, 10 s: 100 min, 100 s: 17 h) */
#define ADEV_FORGET     (1.0 - 1.0 / (double)ADEV_WIN_ITEMS)
static uint8_t s_allan_win;          /* V3: 0 = od resetu (vsechny cleny), 1 = okno ~600 clenu (rychla odezva) */
typedef struct {
    double  ring[ADEV_RING];      /* prumery kmitoctu Ybar */
    double  eph[ADEV_RING];       /* E (viz vyse) */
    int16_t head, count;
    int16_t e_n;                  /* pocet nejnovejsich polozek s platnym E */
    double  acc;                  /* decimace: Σ Ybar podbloku (= C_j pro dalsi) */
    double  acc_e;                /* decimace: Σ (C_j + E_j) */
    int16_t acc_n;
    uint8_t acc_e_ok;             /* vsechny podbloky mely platne E */
    /* A2 (STATUS #321): prubezne soucty clenu overlapping estimatoru od resetu, ne jen z okna ringu.
     * qs = soucet ctvercu clenu, qn = jejich pocet, [typ ADEV_KIND_*][m-1]; tot = polozek vlozeno od resetu. */
    double   qs[3][ADEV_MMAX];
    uint32_t qn[3][ADEV_MMAX];
    /* V3: druha sada se zapominanim (okno ~ADEV_WIN_ITEMS clenu): fs = lambda*fs + c^2, fn = lambda*fn + 1. */
    double   fs[3][ADEV_MMAX];
    double   fn[3][ADEV_MMAX];
    uint32_t tot;
    uint32_t since;               /* V2: polozek od posledni mezery (clen nesmi presahnout mezeru) */
} adev_stage_t;
static adev_stage_t s_adev[ADEV_STAGES] DTCM_BSS;   /* V9: DTCM, nulovano v main() */
static adev_stage_t s_adev_raw[ADEV_STAGES] DTCM_BSS;   /* SUROVA pyramida: tytez vzorky BEZ filtru odlehlych (porovnani, pohled RAW) */
static adev_stage_t s_adev_mod[ADEV_STAGES];         /* #471: kmitocty mezi prumernymi fazemi vzorku -> MDEV/TDEV */
static double  s_mod_pend; static uint8_t s_mod_pend_ok;   /* ceka spolu se vzorkem ve filtru odlehlych */
static uint8_t s_allan_raw;                          /* 1 = zobrazeni cte s_adev_raw (pohled RAW) */
static float adev_acc_kind_w(const adev_stage_t *sg, int m, int kind, int pb, int win);   /* fwd */
static void adev_acc_update(adev_stage_t *sg, int pb);   /* fwd - A2 */

/* Vlozi vzorek od zvolene stage vys (stage s ma tau = 10^s s). Bezny zivy vzorek
 * jde od stage 0 (tau0 = 1 s); rekonstrukce z datalogu od stage 1, protoze log
 * ma kadenci PRESNE 10 s = tau stage 1. */
/* `e`/`e_ok` = faze uvnitr bloku vkladaneho vzorku (F-0187); nad pyramidou `pyr`
 * s `nst` stagemi (selftest si stavi vlastni, zivou nesmi menit). */
static void adev_feed_into(adev_stage_t *pyr, int nst, int s0, double v, double e, int e_ok)
{
    for (int s = s0; s < nst; s++) {
        adev_stage_t *sg = &pyr[s];       /* 'sg'/'pyr', ne 'st' — nekolidovat s globalnim UI stavem */
        sg->ring[sg->head] = v;
        sg->eph[sg->head]  = e;
        sg->head = (int16_t)((sg->head + 1) % ADEV_RING);
        if (sg->count < ADEV_RING) sg->count++;
        sg->e_n = e_ok ? (int16_t)((sg->e_n < ADEV_RING) ? sg->e_n + 1 : ADEV_RING) : 0;
        sg->tot++; sg->since++;
        adev_acc_update(sg, s > 0);
        if (sg->acc_n == 0) sg->acc_e_ok = 1u;
        sg->acc_e += sg->acc + e;                 /* C_j + E_j, C_j = Σ Ybar predchozich */
        sg->acc   += v;
        if (!e_ok) sg->acc_e_ok = 0u;
        if (++sg->acc_n < 10) return;             /* dalsi stage jeste nema co krmit */
        v    = sg->acc / 10.0;                    /* dekadovy prumer -> dal */
        e    = sg->acc_e / 100.0;
        e_ok = sg->acc_e_ok;
        sg->acc = 0.0; sg->acc_e = 0.0; sg->acc_n = 0;
    }
}

static void adev_feed(double v) { adev_feed_into(s_adev, ADEV_STAGES, 0, v, 0.0, 1); }

/* ── Filtr IZOLOVANYCH odlehlych vzorku pred Allan pyramidou (audit "odlehla hodnota", STATUS #321) ─────────────────
 * Metrologie (NIST SP1065, IEEE 1139): odlehlou hodnotu lze z Allanovy statistiky vyradit JEN je-li to chyba mereni (ne skutecna
 * udalost zdroje), kriterium musi byt popsane a pocet vyrazenych ukazan. Proto:
 *   - posuzuje se vzorek P (1 s prumer kmitoctu) vuci MEDIANU a MAD okna 31 predchozich vzorku (7 MAD, MAD*1,4826 = sigma pri normalnim
 *     rozdeleni); P je vyrazen JEN kdyz je IZOLOVANY: predchozi i nasledujici vzorek jsou "v norme" (|x - med| < 3,5 MAD = 0,5 prahu). Skok kmitoctu
 *     (trvale jina uroven) nebo kratky shluk dvou a vice vzorku se NEVYRAZUJE - je to udalost, ma byt v Allanu videt;
 *   - vyrazeny vzorek je diru (jako spike okno), ne nahrazena hodnota; ostatni stage a trend/histogram se nemeni;
 *   - vedle filtrovane pyramidy bezi SUROVA (`s_adev_raw`, stejne vzorky bez filtru) -> pohled RAW a porovnani v `status full`;
 *   - vypnuti: UART `meas outlier off`; pocet vyrazenych / posuzenych je v tabulce ALLAN, `status full` a na webu.
 * Posouzeni ma zpozdeni 1 vzorek (musi se znat nasledujici). Okno se pred 15 vzorky nepouziva (filtr vypnut). */
#define HAMP_N    31
#define HAMP_MIN  15
#define HAMP_K    7.0     /* B (audit F-0255): 5 MAD oznacilo na realnych datech 0,04-0,17 % vzorku, 7 MAD 0,02-0,05 % pri stejne citlivosti na izolovane spicky */
typedef struct { double w[HAMP_N]; uint8_t n, h, have; double p; uint32_t seen, out; } hamp_t;
static hamp_t s_hamp;
volatile uint8_t g_adev_hampel_en = 1u;

static double hamp_median(const double *a, int n)
{
    double t[HAMP_N];
    for (int i = 0; i < n; i++) {
        double v = a[i]; int j = i;
        while (j > 0 && t[j - 1] > v) { t[j] = t[j - 1]; j--; }
        t[j] = v;
    }
    return (n & 1) ? t[n / 2] : 0.5 * (t[n / 2 - 1] + t[n / 2]);
}

/* 1 = P je izolovany odlehly vzorek vuci oknu w[0..n-1]: |P-med| > 7 MAD a predchozi (prev) i nasledujici (nx) vzorek je v norme. */
static int hamp_is_outlier(const double *w, int n, double prev, double P, double nx)
{
    if (n < HAMP_MIN) return 0;
    double med = hamp_median(w, n);
    double d[HAMP_N];
    for (int i = 0; i < n; i++) d[i] = fabs(w[i] - med);
    double mad = 1.4826 * hamp_median(d, n);
    if (!(mad > 0.0)) return 0;                              /* zadny rozptyl (kvantizovana/konstantni data) -> nelze posoudit */
    double T = HAMP_K * mad;
    return (fabs(P - med) > T) && (fabs(prev - med) < 0.5 * T) && (fabs(nx - med) < 0.5 * T);
}

static void hamp_reset(hamp_t *h) { h->n = 0u; h->h = 0u; h->have = 0u; }

/* Vlozi vzorek y; predchozi (cekajici) vzorek se posoudi a bud vlozi do pyramidy `pyr`, nebo vyradi. */
static int hamp_push(hamp_t *h, adev_stage_t *pyr, int nst, double y)   /* nst = pocet stage POLE pyr (F-0254); 1 = vlozen */
{
    if (!h->have) { h->p = y; h->have = 1u; return 0; }
    int fed = 0;
    double P = h->p;
    double prev = h->n ? h->w[(uint8_t)((h->h + HAMP_N - 1u) % HAMP_N)] : P;
    h->seen++;
    if (hamp_is_outlier(h->w, h->n, prev, P, y)) h->out++;
    else { adev_feed_into(pyr, nst, 0, P, 0.0, 1); fed = 1; }
    h->w[h->h] = P; h->h = (uint8_t)((h->h + 1u) % HAMP_N);
    if (h->n < HAMP_N) h->n++;
    h->p = y;
    return fed;
}

/* Pusti cekajici vzorek do pyramidy bez posouzeni (vypnuti filtru za behu), v puvodnim poradi. */
static void hamp_flush(hamp_t *h, adev_stage_t *pyr, int nst)
{
    if (h->have) { adev_feed_into(pyr, nst, 0, h->p, 0.0, 1); h->have = 0u; }
}

/* MDEV/TDEV: cumsum(y_lam)·τ = prumerna faze vzorku; chybejici vzorek prerusi retez (zadny clen pres mezeru). */
static void mod_feed(double y_lam, int ok)
{
    if (ok) { adev_feed_into(s_adev_mod, ADEV_STAGES, 0, y_lam, 0.0, 1); return; }
    for (int s = 0; s < ADEV_STAGES; s++) {
        s_adev_mod[s].since = 0u; s_adev_mod[s].acc_n = 0; s_adev_mod[s].acc = 0.0; s_adev_mod[s].acc_e = 0.0;
    }
}

static void adev_feed_filtered(double y, double y_lam, int lam_ok)
{
    const int had = s_hamp.have;
    adev_feed_into(s_adev_raw, ADEV_STAGES, 0, y, 0.0, 1);     /* surova pyramida: vzdy a hned */
    if (!g_adev_hampel_en) {
        hamp_flush(&s_hamp, s_adev, ADEV_STAGES);   /* uvolnit cekajici vzorek, ať neni v rade diru */
        if (had) mod_feed(s_mod_pend, s_mod_pend_ok);
        adev_feed(y);
        mod_feed(y_lam, lam_ok);
        return;
    }
    if (hamp_push(&s_hamp, s_adev, ADEV_STAGES, y) && had) mod_feed(s_mod_pend, s_mod_pend_ok);
    s_mod_pend = y_lam; s_mod_pend_ok = (uint8_t)(lam_ok ? 1 : 0);
}

void screen_main_outlier_info(uint32_t *seen, uint32_t *out)
{
    uint32_t pm = __get_PRIMASK();       /* F-0256: cte UartTask, zapisuje UiTask -> bez preruseni/prepnuti ulohy */
    __disable_irq();
    uint32_t a = s_hamp.seen, b = s_hamp.out;
    __set_PRIMASK(pm);
    if (seen) *seen = a;
    if (out)  *out  = b;
}
/* Porovnani filtrovane a surove pyramidy: sigma_y(m = 1) ve stage `st`. @return 1 = obe znamy. */
int screen_main_adev_compare(int stg, float *filt, float *raw)   /* 'stg', ne 'st' (globalni UI stav) */
{
    if (stg < 0 || stg >= ADEV_STAGES) return 0;
    uint32_t pm = __get_PRIMASK();       /* F-0256: dvojice double soucet/pocet se nesmi roztrhnout zapisem UiTasku */
    __disable_irq();
    float a = adev_acc_kind_w(&s_adev[stg], 1, ADEV_KIND_ADEV, 0, 0), b = adev_acc_kind_w(&s_adev_raw[stg], 1, ADEV_KIND_ADEV, 0, 0);
    __set_PRIMASK(pm);
    if (filt) *filt = a;
    if (raw)  *raw  = b;
    return (a > 0.0f && b > 0.0f);
}

/* ── Rekonstrukce dlouhych tau z datalogu (STATUS.md G) ──────────────────────
 * Kazdy reboot dosud vynuloval celou ADEV pyramidu, takze dlouha tau (1k, 10k s)
 * se musela nabirat znovu od nuly — po restartu jsi o hodiny mereni prisel.
 * Datalog ale drzi kmitocet po 10 s klidne dny dozadu.
 *
 * ⚠️ KLICOVE: vzorek z logu se vklada od STAGE 1, ne od stage 0. Stage 1 ma
 * tau = 10 s, coz je PRESNE kadence datalogu, takze prevod je exaktni — zadne
 * prevzorkovani, zadna zmena tau0. 🔴 Ale JEN pro zaznamy s `freq_avg = 1`
 * (prumer vsech mereni za periodu, F-0172): do 2026-09-26 datalog ukladal
 * okamzity vzorek jednoho hradla 0,25 s, ktery 10s prumer NENI — rozestup
 * sedel, okno prumerovani ne, a σy z historie vychazela ~3x nad zivymi
 * vzorky. Filtr je u volajiciho (`stats_seed_tick`). Kdyby se log sypal do stage 0 (tau0 = 1 s),
 * vysla by sigma_y(tau) systematicky SPATNE o cely rad a pritom by vypadala
 * verohodne. Stage 0 zustava prazdna, dokud ji nenaplni zive vzorky — a to je
 * spravne: log zadna 1s data nema.
 *
 * ⚠️ Trend pyramida se ZAMERNE nerekonstruuje: decimuje po 4 (1/4/16 s), takze
 * 10s kadence loguje na zadnou jeji stage nesedne a musela by se prevzorkovat —
 * tim by se zkreslila casova osa. Dlouha okna trendu maji misto toho cist
 * datalog primo, stejnym vzorem jako okno GRAFY. */
/* 🔴 Stage se NEODVOZUJE od jmena funkce, ale od SKUTECNE periody logu.
 * Do 2026-09-07 byla perioda pevnych 10 s a stage 1 sedela; od chvile, kdy je
 * perioda nastavitelna, by natvrdo zapsana 1 znamenala sigma_y(tau) mimo
 * o cely rad — a VEROHODNE, tedy nejhorsi druh chyby. `datalog_adev_stage()`
 * vraci -1, kdyz perioda neni mocnina deseti; pak se vzorek ZAHODI, protoze
 * nesedne na zadnou stage exaktne. */
void screen_main_adev_seed_10s(double y)
{
    /* 'stg', ne 'st' — globalni UI stav se jmenuje `st` (viz komentar
     * v `adev_feed_from`); -Wshadow to jinak hlasi. */
    int stg = datalog_adev_stage();
    if (stg < 0 || stg >= ADEV_STAGES) return;
    /* F-0187: 10s prumer z logu fazi uvnitr bloku nenese -> E neplatne (MDEV nad
     * rekonstrukci se nepocita); jen stage 0 (blok = 1 vzorek) ho ma trivialne 0. */
    adev_feed_into(s_adev, ADEV_STAGES, stg, y, 0.0, stg == 0);
    adev_feed_into(s_adev_raw, ADEV_STAGES, stg, y, 0.0, stg == 0);   /* surova pyramida dostane totez (log je uz prumer) */
}

/* Nominal [Hz], proti kteremu se pocita frakcni odchylka y = (f - f0)/f0.
 * Je to tentyz stred, jaky pouziva `stats_sample` (jen v Hz misto v LSB), takze
 * rekonstrukce z logu a zive vzorky mluvi o TEMZE — jinak by se v jedne pyramide
 * michaly dve ruzne reference. 0 = velke cislo jeste nebylo inicializovano. */
double screen_main_freq_nominal(void)
{
    return s_num_ready ? s_freq_nominal_hz : 0.0;
}

/* ── #45: L(f) fazoveho sumu z ringu frakcnich fluktuaci `s_y[]` ──────────────
 * Spocita spektrum (phase_noise.c) z poslednich PN_NFFT vzorku (1/s) a vrati
 * L(f) na binu nejblizsim `target_hz`. Cold path — vola se jen pri renderu okna
 * ANALYZA (ne v tiku). Buffery `static` (nezatezovat stack UiTasku).
 * @return 1 = spocteno (>=PN_NFFT vzorku, ~64 s behu); 0 = zatim malo dat. */
int screen_main_phase_noise(double target_hz, double *f_used, double *l_dbc)
{
    if (s_y_count < PN_NFFT) return 0;
    static float      chron[STAT_N];        /* chronologicky (nejstarsi first) */
    static pn_point_t pts[PN_NBINS];
    int n = s_y_count;
    /* F-0179: `pn_compute` bere float — absolutni y by kvantizace pri nizkem f
     * smazala, proto se prumer odecte uz tady v double (pn_compute ho odecita
     * znovu per segment, coz je pak neskodne). */
    double ym = 0.0;
    for (int i = 0; i < n; i++) ym += stat_at(i);
    ym /= (double)n;
    for (int i = 0; i < n; i++) chron[i] = (float)(stat_at(n - 1 - i) - ym);
    double f0 = (s_freq_nominal_hz > 0.0) ? s_freq_nominal_hz : 1e7;
    int np = pn_compute(chron, n, f0, 1.0, pts, PN_NBINS);
    if (np <= 0) return 0;
    int best = 0; double bd = 1e30;
    for (int i = 0; i < np; i++) {
        double d = pts[i].f_hz - target_hz; if (d < 0) d = -d;
        if (d < bd) { bd = d; best = i; }
    }
    if (f_used) *f_used = pts[best].f_hz;
    if (l_dbc)  *l_dbc  = pts[best].l_dbc;
    return 1;
}

/* Index nejstarsiho prvku ringu — pocita se JEDNOU na estimator. Drive se modulo
 * delalo v nejvnitrnejsi smycce (az dvakrat na clen); s ringem 60 a m az 9
 * (hustsi Allan) by to stalo radove vic nez samotna aritmetika. Soucet se
 * sklada ze TYCHZ clenu ve STEJNEM poradi, vysledek je tedy bit za bit stejny. */
static int adev_base_n(const adev_stage_t *sg, int n)  /* index nejstarsi z n nejnovejsich */
{
    return (sg->head - n + ADEV_RING) % ADEV_RING;
}
static int adev_base(const adev_stage_t *sg) { return adev_base_n(sg, sg->count); }
static double adev_e_at(const adev_stage_t *sg, int base, int i)   /* E i-teho (F-0187) */
{
    int k = base + i;
    if (k >= ADEV_RING) k -= ADEV_RING;
    return sg->eph[k];
}
static double adev_at(const adev_stage_t *sg, int base, int i)   /* i-ty nejstarsi */
{
    int k = base + i;                   /* base < RING, i < RING -> k < 2·RING */
    if (k >= ADEV_RING) k -= ADEV_RING;
    return sg->ring[k];
}

/* ── A2 (STATUS #321): akumulatory clenu overlapping ADEV / MDEV / HDEV ────────────────────────
 * Dosavadni estimator (`adev_ring_kind`) prepocital odhad nad OKNEM poslednich ADEV_RING (60) polozek stage, takze
 * na kazdem tau bylo navzdy <= 59 clenu (tau = 1 s: jen z poslednich ~minuty) a nejistota se s casem nezlepsovala.
 * Nove se pri vlozeni KAZDE polozky do stage spocte jediny novy clen (ten, ktery konci nejnovejsi polozkou) a jeho
 * ctverec se pricte do souctu: odhad je overlapping pres celou historii od resetu, n roste (po 10 h ~36 000 clenu pri
 * tau = 1 s). Ring 60 staci (clen potrebuje nejvyse 3m polozek, m <= 9). Cena: ~2 kB, ~500 operaci na vlozenou polozku.
 * Ctyri vzorce jsou TYTEZ jako v `adev_ring_kind` (SP1065), jen jeden clen misto vsech; dokud se ring neprelil, dava
 * akumulator stejny vysledek (hlida `screen_main_selftest`). Porucha (skok, vypadek) zustane v souctu az do resetu
 * (RESET ALLAN, zmena signalu/hradla/REAL<->SIM nuluji vse).
 * MDEV nad stage >= 1 (`pb`) pouziva jen polozky s platnou fazi E (`e_n`), jako okenni estimator. */
#define ADEV_ADD(K, C2) do { double c2_ = (C2); \
    sg->qs[K][m - 1] += c2_; sg->qn[K][m - 1]++; \
    sg->fs[K][m - 1] = sg->fs[K][m - 1] * ADEV_FORGET + c2_; \
    sg->fn[K][m - 1] = sg->fn[K][m - 1] * ADEV_FORGET + 1.0; } while (0)
static void adev_acc_update(adev_stage_t *sg, int pb)
{
    const int M = (sg->since < (uint32_t)sg->count) ? (int)sg->since : sg->count;   /* V2: jen polozky za poslednim zlomem */
    for (int m = 1; m <= ADEV_MMAX; m++) {
        if (M >= 2 * m) {                                       /* ADEV: clen j = M-2m */
            int b = adev_base_n(sg, 2 * m);
            double inner = 0.0;
            for (int i = 0; i < m; i++) inner += adev_at(sg, b, i + m) - adev_at(sg, b, i);
            ADEV_ADD(ADEV_KIND_ADEV, inner * inner);
        }
        if (M >= 3 * m) {                                       /* HDEV: clen j = M-3m */
            int b = adev_base_n(sg, 3 * m);
            double inner = 0.0;
            for (int i = 0; i < m; i++)
                inner += adev_at(sg, b, i + 2 * m) - 2.0 * adev_at(sg, b, i + m) + adev_at(sg, b, i);
            ADEV_ADD(ADEV_KIND_HDEV, inner * inner);
        }
        int need = pb ? 3 * m : 3 * m - 1;                      /* MDEV: nejnovejsich `need` polozek */
        int Mm   = pb ? ((sg->e_n < M) ? sg->e_n : M) : M;
        if (Mm >= need) {
            int b = adev_base_n(sg, need);
            double inner = 0.0;
            for (int i = 0; i < m; i++)
                for (int k = i; k < i + m; k++) inner += adev_at(sg, b, k + m) - adev_at(sg, b, k);
            if (pb)
                for (int l = 0; l < m; l++)
                    inner += adev_e_at(sg, b, l + 2 * m) - 2.0 * adev_e_at(sg, b, l + m) + adev_e_at(sg, b, l);
            ADEV_ADD(ADEV_KIND_MDEV, inner * inner);
        }
    }
}

/* Odhad z akumulatoru; 0 = zatim malo clenu (stejne prahy jako `adev_ring_kind`: 2 cleny, MDEV na stage 0 3).
 * `win` = V3: odhad z exponencialne vazenych souctu (okno ~ADEV_WIN_ITEMS clenu) misto souctu od resetu. */
static float adev_acc_kind_w(const adev_stage_t *sg, int m, int kind, int pb, int win)
{
    if (m < 1 || m > ADEV_MMAX) return 0.0f;
    uint32_t n = sg->qn[kind][m - 1];
    uint32_t nmin = (kind == ADEV_KIND_MDEV && !pb) ? 3u : 2u;
    if (n < nmin) return 0.0f;
    double mm = (double)m;
    double c = (kind == ADEV_KIND_ADEV) ? 2.0 * mm * mm
             : ((kind == ADEV_KIND_HDEV) ? 6.0 * mm * mm : 2.0 * mm * mm * mm * mm);
    if (win) {
        double fn = sg->fn[kind][m - 1];
        if (!(fn > 0.0)) return 0.0f;
        return sqrtf((float)(sg->fs[kind][m - 1] / (c * fn)));
    }
    return sqrtf((float)(sg->qs[kind][m - 1] / (c * (double)n)));
}
static float adev_acc_kind(const adev_stage_t *sg, int m, int kind, int pb)
{ return adev_acc_kind_w(sg, m, kind, pb, s_allan_win); }

/* Ekvivalentni pocet polozek M odhadu (pro EDF a "paru"): n = M-2m+1 (ADEV), M-3m+1 (HDEV), M-3m+2 / M-3m+1 (MDEV). */
static int32_t adev_acc_M(const adev_stage_t *sg, int m, int kind, int pb)
{
    if (m < 1 || m > ADEV_MMAX) return 0;
    uint32_t n = sg->qn[kind][m - 1];
    if (n == 0u) return 0;
    int32_t add = (kind == ADEV_KIND_ADEV) ? 2 * m - 1 : ((kind == ADEV_KIND_HDEV || pb) ? 3 * m - 1 : 3 * m - 2);
    if (s_allan_win && n > 2u * ADEV_WIN_ITEMS) n = 2u * ADEV_WIN_ITEMS;   /* V3: n_eff vazeni = (1+l)/(1-l) = 2L */
    uint64_t me = (uint64_t)n + (uint64_t)add;
    return (me > 2000000000u) ? 2000000000 : (int32_t)me;
}

/* V2: mezera v rade vzorku (STOP/RUN, ztrata signalu, napojeni rekonstrukce, brana): zadny clen nesmi presahnout
 * zlom. Soucty zustavaji; rozpracovany blok decimace se zahodi (obsahoval by cas pres mezeru). */
static void adev_break_all(void)
{
    for (int s = 0; s < ADEV_STAGES; s++) {
        s_adev[s].since = 0u; s_adev[s].acc_n = 0; s_adev[s].acc = 0.0; s_adev[s].acc_e = 0.0;
        s_adev_raw[s].since = 0u; s_adev_raw[s].acc_n = 0; s_adev_raw[s].acc = 0.0; s_adev_raw[s].acc_e = 0.0;
        s_adev_mod[s].since = 0u; s_adev_mod[s].acc_n = 0; s_adev_mod[s].acc = 0.0; s_adev_mod[s].acc_e = 0.0;
    }
    hamp_reset(&s_hamp);               /* okno a cekajici vzorek patri k predchozimu useku */
}
void screen_main_adev_break(void) { adev_break_all(); }
/* V1: brana pyramidy. open = 0 -> vzorky se do ni nevkladaji (plochy ring, histogram a trend bezi dal); zmena stavu = zlom. */
void screen_main_adev_gate(int open)
{
    uint8_t o = open ? 1u : 0u;
    if (o != s_adev_gate_open) { adev_break_all(); s_adev_gate_open = o; }
}
int screen_main_adev_gate_open(void) { return s_adev_gate_open; }
/* V3: pohled statistiky: 0 = od resetu, 1 = okno ~600 clenu kazde stage. Meni zobrazeni (graf, tabulka, karta, web), ne data. */
/* Pohled 0 = od resetu (filtrovana), 1 = okno ~600 clenu (filtrovana), 2 = RAW (od resetu, BEZ filtru odlehlych). */
void screen_main_set_allan_win(int w)
{
    uint8_t m = (w < 0 || w > 2) ? 0u : (uint8_t)w;
    uint8_t win = (m == 1u) ? 1u : 0u, raw = (m == 2u) ? 1u : 0u;
    if (win != s_allan_win || raw != s_allan_raw) { s_allan_win = win; s_allan_raw = raw; s_stats_ver++; }
}
int  screen_main_allan_win(void) { return s_allan_raw ? 2 : (s_allan_win ? 1 : 0); }

/* ── Decimacni pyramida pro DLOUHODOBY TREND (okno az ~60 dni) ────────────────
 * Plochy ring s_y[] pokryje jen 120 s; okno 30 dni by v nem chtelo 2,6 M vzorku
 * (~10 MB). Stejny princip jako ADEV pyramida vyse, ale JEMNEJSI decimace (×4
 * misto ×10) a delsi ringy -> hladsi krivka i u dlouhych oken. Stage s ma
 * rozliseni 4^s sekund a rozsah TR_RING*4^s:
 *   s=0: krok 1 s  rozsah 128 s      s=5: krok 1024 s  rozsah 1,5 dne
 *   s=1: krok 4 s  rozsah 8,5 min    s=6: krok 4096 s  rozsah 6,1 dne
 *   s=2: krok 16 s rozsah 34 min     s=7: krok 16384 s rozsah 24 dni
 *   s=3: krok 64 s rozsah 2,3 h      s=8: krok 65536 s rozsah 97 dni
 *   s=4: krok 256 s rozsah 9,1 h
 * Pamet ~4,7 kB (9 x 128 float) v RAM_D1 (512 kB) — zanedbatelne. */
#define TR_STAGES 9
#define TR_RING   128
#define TR_DECIM  4
typedef struct { double ring[TR_RING]; int16_t head, count; double acc; int16_t acc_n; } tr_stage_t;
static tr_stage_t s_tr[TR_STAGES] DTCM_BSS;

static void trend_feed(double v)
{
    for (int s = 0; s < TR_STAGES; s++) {
        tr_stage_t *sg = &s_tr[s];
        sg->ring[sg->head] = v;
        sg->head = (int16_t)((sg->head + 1) % TR_RING);
        if (sg->count < TR_RING) sg->count++;
        sg->acc += v;
        if (++sg->acc_n < TR_DECIM) return;            /* vyssi stage jeste nema co krmit */
        v = sg->acc / (double)TR_DECIM; sg->acc = 0; sg->acc_n = 0;
    }
}

static int32_t tr_res(int s)            /* rozliseni stage [s/vzorek] = 4^s */
{
    int32_t r = 1; for (int i = 0; i < s; i++) r *= TR_DECIM; return r;
}

/* Nejnizsi (= nejjemnejsi) stage, jehoz rozsah pokryje pozadovane okno [s]. */
static int tr_pick(int32_t win_s)
{
    for (int s = 0; s < TR_STAGES; s++)
        if ((int64_t)TR_RING * tr_res(s) >= (int64_t)win_s) return s;
    return TR_STAGES - 1;
}

static double tr_at(int s, int age)     /* age 0 = nejnovejsi */
{
    const tr_stage_t *sg = &s_tr[s];
    int idx = (sg->head - 1 - age + 2 * TR_RING) % TR_RING;
    return sg->ring[idx];
}

/* Vynuluje veskerou akumulovanou statistiku "namerenych hodnot citacem":
 * plochy ring (trend 60s/offset/sigma@1s/drift), ADEV pyramidu (dlouhodoby
 * Allan) i trend pyramidu (dlouhodoby trend az ~60 dni). Nezasahuje `s_meas_stats`
 * (okno MERENI ma vlastni RESET tlacitko/mp_stats_reset — jina akumulace).
 * `s_stats_ver++` je NUTNE (ne jen memset) — histogram/Allan okna prekreslujou
 * jen pri zmene verze, bez inkrementu by po resetu zustal na displeji stary obsah
 * az do dalsiho realneho vzorku. Volitelne z UART "meas reset" (UartTask) i
 * tlacitka v okne Alarmy (UiTask) — cisty RAM zapis, zadny mutex netreba.
 * ⚠️ Nutny je i resync eased hodnot (Offset/σ/Drift + trend sparkline, jen v2
 * layout): `anim_step` dojizdi k CILI, takze bez resyncu by se po resetu cisla
 * ~1-2 s PLYNULE snasela k nule misto okamziteho skoku — vypadalo by to, jako
 * ze reset "chvili trva". Stejny duvod, proc je volaji plne rendery (radek
 * ~1490). Pri STARÉM layoutu jsou obe no-op. */
static void stats_anim_resync(void);   /* fwd — definice az u eased statistik */
static void trend_anim_resync(void);   /* fwd */

void screen_main_stats_reset(void)
{
    memset(s_y, 0, sizeof s_y);
    s_y_head = 0; s_y_count = 0;
    s_wf_n = 0u;                          /* spektrogram: nova historie (ring nemusi byt nulovany, drzi ho pocet) */
    memset(s_adev, 0, sizeof s_adev);
    memset(s_adev_raw, 0, sizeof s_adev_raw);
    memset(s_adev_mod, 0, sizeof s_adev_mod);
    memset(&s_hamp, 0, sizeof s_hamp);
    s_adev_last_s = 0u;
    memset(s_tr, 0, sizeof s_tr);
    s_tau0_mean = s_tau0_dev = 0.0f; s_tau0_n = 0;   /* bod 6 */
    s_stats_ver++;
    s_stats_nsamp = 0u;
    stats_anim_resync();
    trend_anim_resync();
}

/* Doba [s] -> kompaktni text ("45 s" / "10 min" / "6 h" / "30 d"). */
static void fmt_dur(char *b, int n, int32_t s)
{
    /* U10 (revize UI 2026-11-26): hodiny a dny s jednou desetinou, kdyz nejsou cele (do 10 h / 10 d) --
     * osa GPSDO TIE mela dilky "-2 h, -1 h, -1 h" (1,5 h se oriznulo na 1 h). Desetinna carka jako jinde v UI. */
    if      (s >= 31536000) snprintf(b, n, (s < 63072000) ? "%ld rok" : "%ld let", (long)(s / 31536000));
    else if (s < 60)    snprintf(b, n, "%ld s",   (long)s);
    else if (s < 3600)  snprintf(b, n, "%ld min", (long)(s / 60));
    else if (s < 86400) {
        const long t = ((long)s * 10L + 1800L) / 3600L;          /* desetiny hodiny, zaokrouhlene */
        if (t < 100L && (t % 10L) != 0L) snprintf(b, n, "%ld,%ld h", t / 10L, t % 10L);
        else                             snprintf(b, n, "%ld h",     (long)(s / 3600));
    } else {
        const long t = ((long)s * 10L + 43200L) / 86400L;        /* desetiny dne */
        if (t < 100L && (t % 10L) != 0L) snprintf(b, n, "%ld,%ld d", t / 10L, t % 10L);
        else                             snprintf(b, n, "%ld d",     (long)(s / 86400));
    }
}
void screen_main_fmt_dur(char *b, int n, int32_t s) { fmt_dur(b, n, s); }

/* Non-overlapping ADEV stage s pri decimaci m (tau = m*10^s s). */
/* ── Estimatory stability nad ringem jedne stage (τ0 = 10^s s) ───────────────
 * Ring drzi M kmitoctovych vzorku y_0..y_{M-1} (nejstarsi prvni, `adev_at`).
 * Vsechny tri jsou OVERLAPPING (Riley, NIST SP1065) — z TYCHZ dat davaji vyrazne
 * lepsi konfidenci nez non-overlapping varianta, ktera tu byla do 2026-08-18:
 * ta pri tau = m·τ0 zahodila vetsinu moznych dvojic (pouzila jen M/m bloku misto
 * M-2m+1 prekryvajicich se). Na dlouhych tau, kde je vzorku nejmene, to byl
 * rozdil mezi "nekolik paru" a "radove vic".
 *
 *   ADEV  σ²  = 1/(2m²(M-2m+1))   Σ_j [ Σ_i (y_{i+m} - y_i) ]²
 *   HDEV  H²  = 1/(6m²(M-3m+1))   Σ_j [ Σ_i (y_{i+2m} - 2y_{i+m} + y_i) ]²
 *   MDEV  M²  = 1/(2m⁴(M-3m+2))   Σ_j [ Σ_i Σ_k (y_{k+m} - y_k) ]²
 *
 * K cemu to je (proc tri, a ne jen ADEV):
 *   MDEV rozlisi BILY a BLIKAVY fazovy sum, ktere maji v ADEV stejny sklon —
 *        ADEV je od sebe neodlisi, MDEV ano (jiny sklon).
 *   HDEV je imunni vuci LINEARNIMU DRIFTU (druhe diference), takze u OCXO se
 *        stárnutím ukaze skutecny sum misto driftove rampy.
 * Slozitost O(M·m²) pri M<=60 a m<=9 -> nejhure ~5 tisic scitani na bod (MDEV),
 * bez modula v nejvnitrnejsi smycce (`adev_at`), bezi 1x/s.
 *
 * ⚠️ F-0166 (2026-09-26): meze smycek odpovidaji poctum clenu ve vzorcich vyse
 * (0-indexovano posledni platne j = M-2m / M-3m / M-3m+1). Do te doby vsechny
 * tri smycky koncily o jedna driv a zahazovaly posledni platny clen — odhady
 * byly nezkreslene (deli se skutecnym `n`), ale na dlouhych tau prisly o 7-10 %
 * clenu, tedy prave tam, kde je dat nejmene. Vstupni meze (M >= 2m+1 / 3m+1)
 * zustaly, aby se pri rozbehu neobjevil novy bod z jedineho clenu. */

/* `pb` = stage s bloky delsimi nez 1 vzorek (s >= 1): MDEV pak pouzije fazi E. */
static float adev_ring_kind(const adev_stage_t *sg, int m, int kind, int pb)
{
    int M = sg->count;
    int b = adev_base(sg);
    if (m < 1) m = 1;

    double acc = 0.0;
    int n = 0;

    if (kind == ADEV_KIND_HDEV) {
        if (M < 3 * m + 1) return 0.0f;
        for (int j = 0; j <= M - 3 * m; j++) {            /* M-3m+1 clenu (SP1065) */
            double inner = 0.0;
            for (int i = j; i < j + m; i++)
                inner += (double)adev_at(sg, b, i + 2 * m)
                       - 2.0 * (double)adev_at(sg, b, i + m)
                       + (double)adev_at(sg, b, i);
            acc += inner * inner; n++;
        }
        if (n == 0) return 0.0f;
        return sqrtf((float)(acc / (6.0 * (double)m * (double)m * (double)n)));
    }

    if (kind == ADEV_KIND_MDEV) {
        /* 🔴 F-0187: nad stage >= 1 jen NEJNOVEJSI polozky s platnou fazi E, clen
         * Σ(E[l+2m] - 2E[l+m] + E[l]) doplni prumer faze uvnitr bloku, a posledni
         * start j = M-3m (faze za poslednim blokem neni). Na stage 0 je E = 0
         * a posledni start M-3m+1 (faze na konci posledniho vzorku znama). */
        int Mm = pb ? sg->e_n : M;
        if (Mm < 3 * m + 1) return 0.0f;
        int bm   = pb ? adev_base_n(sg, Mm) : b;
        int last = pb ? Mm - 3 * m : Mm - 3 * m + 1;
        for (int j = 0; j <= last; j++) {                 /* M-3m+2 / M-3m+1 clenu */
            double inner = 0.0;
            for (int i = j; i < j + m; i++)
                for (int k = i; k < i + m; k++)
                    inner += (double)adev_at(sg, bm, k + m) - (double)adev_at(sg, bm, k);
            if (pb)
                for (int l = j; l < j + m; l++)
                    inner += adev_e_at(sg, bm, l + 2 * m) - 2.0 * adev_e_at(sg, bm, l + m)
                           + adev_e_at(sg, bm, l);
            acc += inner * inner; n++;
        }
        if (n == 0) return 0.0f;
        double m4 = (double)m * (double)m * (double)m * (double)m;
        return sqrtf((float)(acc / (2.0 * m4 * (double)n)));
    }

    /* ADEV (overlapping) */
    if (M < 2 * m + 1) return 0.0f;
    for (int j = 0; j <= M - 2 * m; j++) {                /* M-2m+1 clenu (SP1065) */
        double inner = 0.0;
        for (int i = j; i < j + m; i++)
            inner += (double)adev_at(sg, b, i + m) - (double)adev_at(sg, b, i);
        acc += inner * inner; n++;
    }
    if (n == 0) return 0.0f;
    return sqrtf((float)(acc / (2.0 * (double)m * (double)m * (double)n)));
}

static float adev_1s_cum(void)
{
    float a = adev_acc_kind_w(&s_adev[0], 1, ADEV_KIND_ADEV, 0, 0);
    return (a > 0.0f) ? a : stats_adev_win(1);
}
static adev_stage_t *adev_view(void) { return s_allan_raw ? s_adev_raw : s_adev; }   /* pyramida, kterou cte zobrazeni */
static const adev_stage_t *adev_src(int s, int kind) { return (kind == ADEV_KIND_MDEV) ? &s_adev_mod[s] : &adev_view()[s]; }
static float adev_stage_kind(int s, int m, int kind) { return adev_acc_kind(adev_src(s, kind), m, kind, s > 0); }
static int32_t adev_stage_M(int s, int m, int kind) { return adev_acc_M(adev_src(s, kind), m, kind, s > 0); }
/* sigma_y(1 s): od A2 z akumulatoru stage 0 (cele historie od resetu), dokud nema 2 cleny, z okna 120 s. */
static float stats_adev(int m)
{
    if (m == 1) { float a = adev_acc_kind(&adev_view()[0], 1, ADEV_KIND_ADEV, 0); if (a > 0.0f) return a; }
    return stats_adev_win(m);
}
static float adev_stage(int s, int m) { return adev_stage_kind(s, m, ADEV_KIND_ADEV); }

/* Format frakcni hodnoty jako "<sign>M,m×10⁻E" s HORNIM INDEXEM exponentu
 * (mono_14/16 maji plny charset vc. ⁰..⁹⁻⁺). with_sign: + pro kladne. */
static void fmt_frac(char *buf, int len, float v, int with_sign)
{
    static const char *const SUP[10] = {"⁰","¹","²","³","⁴","⁵","⁶","⁷","⁸","⁹"};
    float a = fabsf(v);
    /* 🔴 F-0164: +Inf by horni normalizacni smycku NIKDY neukoncil
     * (`Inf / 10 = Inf`) — UiTask by se zasekl uprostred kresleni a watchdog by
     * desku resetoval (`stall:UiTask`). NaN by smycky preskocil a skoncil
     * `(int)NaN` = UB. Forma `!(a < FLT_MAX)` chyti obe. Dnes je `y` vzdy
     * konecne (`screen_main_frac_dev` hlida f0 > 0), takze jde o pojistku
     * proti budoucimu zdroji vzorku, ne o zivou vadu. */
    if (!(a < 3.0e38f)) { snprintf(buf, len, "--"); return; }
    if (a < 1e-15f) { snprintf(buf, len, "0"); return; }
    int e = 0;
    while (a < 1.0f && e < 30) { a *= 10.0f; e++; }   /* hodnoty <1 -> e>0 (10⁻e) */
    while (a >= 10.0f && e > -40) { a /= 10.0f; e--; } /* mez jako dolni smycka (L-0030) */
    int M = (int)a;
    int m = (int)((a - (float)M) * 10.0f + 0.5f);
    if (m >= 10) { m = 0; M++; }
    if (M >= 10) { M = 1; m = 0; e--; }   /* 9,96 -> zaokrouhleni pres dekadu: 10,0×10⁻⁹ -> 1,0×10⁻⁸ */
    int ae = (e < 0) ? -e : e;
    char es[12]; es[0] = '\0';
    if (ae >= 10) strcat(es, SUP[(ae / 10) % 10]);
    strcat(es, SUP[ae % 10]);
    const char *sign    = (v < 0) ? "-" : (with_sign ? "+" : "");
    const char *expsign = (e < 0) ? "⁺" : "⁻";
    /* %10u: M je 1..9 a m 0..9 vzdy — modulo to rekne i kompilatoru (zadny
     * teoreticky -Wformat-truncation na 11mistny int) */
    snprintf(buf, len, "%s%u,%u×10%s%s", sign, (unsigned)M % 10u, (unsigned)m % 10u,
             expsign, es);
}

void screen_main_fmt_frac(char *buf, int len, float v, int with_sign) { fmt_frac(buf, len, v, with_sign); }

/* Selftest cistych UI helperu: fmt_frac vektory (vc. zaokrouhleni pres dekadu)
 * + hist_h invarianty (peak=plna vyska, log zveda slabe biny). Zadny sdileny
 * stav -> bezpecne z UartTasku za behu. Soucast UART "selftest". */
static int16_t hist_h(float count, int peak, int16_t H, bool logy);   /* fwd */
static float hist_median(float *a, int n);                              /* fwd — kvickselekt histogramu */
static int   nz_alpha(float mu, float mu_m, int have_m);                  /* fwd — typ sumu (bod 4) */
static float adev_edf_alpha(int alpha, int M, int m);                  /* fwd — EDF podle typu sumu */
static float adev_ring_kind(const adev_stage_t *sg, int m, int kind, int pb);  /* fwd — estimator stage */
/* Nezavisla reference pro selftest: vzorce SP1065 primo nad chronologickym polem
 * (index pres puvodni modulo `(head - count + i + 2R) % R`, ne pres `adev_at`),
 * takze kontroluje i pretoceni ringu. */
static double adev_ref(const double *y, int M, int m, int kind)
{
    double acc = 0.0; int n = 0;
    int last = (kind == ADEV_KIND_ADEV) ? M - 2 * m : (kind == ADEV_KIND_HDEV ? M - 3 * m : M - 3 * m + 1);
    for (int j = 0; j <= last; j++) {
        double in = 0.0;
        if (kind == ADEV_KIND_MDEV) {
            for (int i = j; i < j + m; i++) for (int k = i; k < i + m; k++) in += y[k + m] - y[k];
        } else {
            for (int i = j; i < j + m; i++)
                in += (kind == ADEV_KIND_HDEV) ? y[i + 2 * m] - 2.0 * y[i + m] + y[i] : y[i + m] - y[i];
        }
        acc += in * in; n++;
    }
    double mm = (double)m;
    double den = (kind == ADEV_KIND_MDEV) ? 2.0 * mm * mm * mm * mm
               : (kind == ADEV_KIND_HDEV ? 6.0 * mm * mm : 2.0 * mm * mm);
    return sqrt(acc / (den * (double)n));
}
bool screen_main_selftest(void)
{
    const uint32_t t_start_ms = HAL_GetTick();   /* F-0252: delka selftestu se vypisuje (A2/V3 pridaly ~4 000 vlozeni do pyramid) */
    char b[24]; int ok = 1;
    fmt_frac(b, sizeof b, 1.23e-8f, 0);   ok &= (strcmp(b, "1,2×10⁻⁸") == 0);
    fmt_frac(b, sizeof b, -4.56e-11f, 0); ok &= (strcmp(b, "-4,6×10⁻¹¹") == 0);
    fmt_frac(b, sizeof b, 9.96e-9f, 0);   ok &= (strcmp(b, "1,0×10⁻⁸") == 0);   /* pres dekadu */
    fmt_frac(b, sizeof b, 0.0f, 0);       ok &= (strcmp(b, "0") == 0);
    fmt_frac(b, sizeof b, 2.5e-9f, 1);    ok &= (strcmp(b, "+2,5×10⁻⁹") == 0);
    ok &= (hist_h(0.0f, 10, 100, false) == 0);
    ok &= (hist_h(10.0f, 10, 100, false) == 100);
    ok &= (hist_h(10.0f, 10, 100, true) == 100);
    ok &= (hist_h(1.0f, 10, 100, true) > hist_h(1.0f, 10, 100, false));
    /* median kvickselektem: lichy/sudy pocet, duplicity, serazena a opacne serazena rada (nejhorsi pripad naivniho pivotu) */
    {   float a1[5] = {5.0f, 1.0f, 4.0f, 2.0f, 3.0f};
        float a2[4] = {4.0f, 1.0f, 3.0f, 2.0f};
        float a3[6] = {2.0f, 2.0f, 2.0f, 2.0f, 2.0f, 2.0f};
        float a4[9] = {9.0f, 8.0f, 7.0f, 6.0f, 5.0f, 4.0f, 3.0f, 2.0f, 1.0f};
        float a5[8] = {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f};
        ok &= (hist_median(a1, 5) == 3.0f);
        ok &= (hist_median(a2, 4) == 2.5f);
        ok &= (hist_median(a3, 6) == 2.0f);
        ok &= (hist_median(a4, 9) == 5.0f);
        ok &= (hist_median(a5, 8) == 4.5f);
    }

    /* ── gate_same (#88) ──────────────────────────────────────────────────────
     * Po ZMENE obsahu se musi kreslit presne `fb_count`-krat (jednou do kazdeho
     * bufferu) a teprve pak smi guard preskakovat. Prave tenhle vzor drzi
     * problikavani pod kontrolou, takze si zaslouzi test, ne jen komentar. */
    {   int nfb = prim_stm32_fb_count();
        int8_t reps = 0, draws = 0;
        /* zmena -> pak uz porad "stejne" */
        if (!gate_same(&reps, 0)) draws++;                 /* 1. vykresleni */
        for (int i = 0; i < 10; i++) if (!gate_same(&reps, 1)) draws++;
        ok &= (draws == nfb);            /* dohromady prave fb_count kreseb */
        /* dalsi zmena musi ucetnictvi zacit znovu */
        draws = 0;
        if (!gate_same(&reps, 0)) draws++;
        for (int i = 0; i < 10; i++) if (!gate_same(&reps, 1)) draws++;
        ok &= (draws == nfb);
        /* trvale se menici obsah = kresli se pokazde, nikdy se nepreskoci */
        draws = 0;
        for (int i = 0; i < 6; i++) if (!gate_same(&reps, 0)) draws++;
        ok &= (draws == 6);
        ok &= (nfb >= 2);                /* sanity: triple/double buffering */
    }

    /* Bod 4: typ sumu (prahy jako web noiseName) a EDF podle typu (hodnoty
     * spocitane ze vzorcu SP1065, overenych Monte Carlem). */
    ok &= (nz_alpha(-1.0f, -1.5f, 1) == 2);          /* bily PM */
    ok &= (nz_alpha(-1.0f, -1.0f, 1) == 1);          /* blikavy PM */
    ok &= (nz_alpha(-0.9f,  0.0f, 0) == 2);          /* PM bez MDEV -> bily */
    ok &= (nz_alpha(-0.5f,  0.0f, 0) == 0);          /* bily FM */
    ok &= (nz_alpha( 0.05f, 0.0f, 0) == -1);         /* blikavy FM */
    ok &= (nz_alpha( 0.5f,  0.0f, 0) == -2);         /* RW FM */
    ok &= (nz_alpha( 1.0f,  0.0f, 0) == -2);         /* drift -> RW FM pro EDF */
    {   static const struct { int al, M, m; float e; } EV[] = {
            { 2, 24, 1, 12.4583f}, { 1, 24, 1, 14.585f}, { 0, 24, 1, 15.182f},
            {-1, 24, 1, 20.114f},  {-2, 24, 1, 24.140f}, { 0, 24, 5, 5.105f} };
        for (unsigned i = 0; i < sizeof EV / sizeof EV[0]; i++) {
            float e = adev_edf_alpha(EV[i].al, EV[i].M, EV[i].m);
            ok &= (fabsf(e / EV[i].e - 1.0f) < 2e-3f);
        }
    }
    /* Hustsi Allan (2026-09-27): estimator s indexem `adev_at` (bez modula) nad
     * PRETOCENYM ringem = reference nad chronologickym polem, pro m az 9 a vsechny
     * tri estimatory. `static` — pole > 200 B nepatri na zasobnik (CLAUDE.md). */
    {   static adev_stage_t tst;
        static double chron[ADEV_RING];
        uint32_t r = 12345u;
        memset(&tst, 0, sizeof tst);
        tst.head = 17; tst.count = ADEV_RING;          /* plny ring, nejstarsi na 17 */
        for (int i = 0; i < ADEV_RING; i++) {
            r = r * 1103515245u + 12345u;
            tst.ring[i] = 1e-4 + 1e-9 * ((double)(r >> 8) / 16777216.0 - 0.5);  /* offset + sum */
        }
        for (int i = 0; i < ADEV_RING; i++)
            chron[i] = tst.ring[(tst.head - tst.count + i + 2 * ADEV_RING) % ADEV_RING];
        static const int KM[3] = {1, 5, 9};
        for (int kind = 0; kind < 3; kind++)
            for (int t = 0; t < 3; t++) {
                double ref = adev_ref(chron, ADEV_RING, KM[t], kind);
                float  got = adev_ring_kind(&tst, KM[t], kind, 0);
                ok &= (ref > 0.0) && (fabs((double)got / ref - 1.0) < 1e-5);
            }
        tst.count = 20;                                  /* M < 3·9+1 -> m=9 MDEV/HDEV nejde */
        ok &= (adev_ring_kind(&tst, 9, ADEV_KIND_MDEV, 0) == 0.0f);
        ok &= (adev_ring_kind(&tst, 9, ADEV_KIND_ADEV, 0) > 0.0f);   /* M >= 2·9+1 */
    }
    /* F-0187: MDEV ze stage 1 FAZOVE pyramidy = PRIMA definice nad temiz daty
     * (prumery faze po blocich 10 vzorku, starty zarovnane na blok), m = 1/3/9;
     * pak vzorek bez faze (rekonstrukce z logu) MDEV nad stage 1 vypne, ADEV ne. */
    {   static adev_stage_t tp[2];
        static double xb[40];                            /* prumery faze bloku */
        memset(tp, 0, sizeof tp);
        uint32_t r = 777u; double x = 0.0, sx = 0.0; int nb = 0;
        for (int i = 0; i < 400; i++) {
            r = r * 1103515245u + 12345u;
            double y = 3e-5 + 1e-9 * ((double)(r >> 8) / 16777216.0 - 0.5);  /* offset + sum */
            if (i % 10 == 0) sx = 0.0;
            sx += x;                                     /* faze na ZACATKU vzorku i */
            x  += y;                                     /* τ0 = 1 */
            if (i % 10 == 9) xb[nb++] = sx / 10.0;
            adev_feed_into(tp, 2, 0, y, 0.0, 1);
        }
        static const int PM[3] = {1, 3, 9};
        for (int t = 0; t < 3; t++) {
            int m = PM[t]; double a2 = 0.0; int n2 = 0;
            for (int k = 0; k + 3 * m <= nb; k++) {
                double a = 0.0;
                for (int l = k; l < k + m; l++) a += xb[l + 2 * m] - 2.0 * xb[l + m] + xb[l];
                a /= (double)m; a2 += a * a; n2++;
            }
            double ref = sqrt(a2 / (2.0 * (10.0 * m) * (10.0 * m) * (double)n2));
            float  got = adev_ring_kind(&tp[1], m, ADEV_KIND_MDEV, 1);
            ok &= (ref > 0.0) && (fabs((double)got / ref - 1.0) < 1e-5);
        }
        adev_feed_into(tp, 2, 1, 3e-5, 0.0, 0);         /* vzorek z logu: bez faze */
        ok &= (adev_ring_kind(&tp[1], 1, ADEV_KIND_MDEV, 1) == 0.0f);
        ok &= (adev_ring_kind(&tp[1], 1, ADEV_KIND_ADEV, 1) > 0.0f);
    }
    /* A2: akumulatory = totez co okenni estimator, dokud se ring neprelil (tot <= ADEV_RING); pak n roste dal. */
    {   static adev_stage_t ta[2];
        uint32_t r = 4242u;
        memset(ta, 0, sizeof ta);
        for (int i = 0; i < 59; i++) {                   /* stage 0: 59 polozek, ring neprelit */
            r = r * 1103515245u + 12345u;
            adev_feed_into(ta, 2, 0, 3e-5 + 1e-9 * ((double)(r >> 8) / 16777216.0 - 0.5), 0.0, 1);
        }
        for (int kind = 0; kind < 3; kind++)
            for (int m = 1; m <= ADEV_MMAX; m++) {
                float w = adev_ring_kind(&ta[0], m, kind, 0), a = adev_acc_kind(&ta[0], m, kind, 0);
                ok &= (w > 0.0f) ? (fabs((double)a / (double)w - 1.0) < 1e-5) : (a == 0.0f);
            }
        for (int i = 59; i < 590; i++) {                 /* stage 0 pretece, stage 1 ma 59 polozek (s fazi E) */
            r = r * 1103515245u + 12345u;
            adev_feed_into(ta, 2, 0, 3e-5 + 1e-9 * ((double)(r >> 8) / 16777216.0 - 0.5), 0.0, 1);
        }
        for (int kind = 0; kind < 3; kind++)
            for (int m = 1; m <= ADEV_MMAX; m++) {
                float w = adev_ring_kind(&ta[1], m, kind, 1), a = adev_acc_kind(&ta[1], m, kind, 1);
                ok &= (w > 0.0f) ? (fabs((double)a / (double)w - 1.0) < 1e-5) : (a == 0.0f);
            }
        ok &= (ta[0].tot == 590u) && (ta[0].qn[ADEV_KIND_ADEV][0] == 589u) && (ta[0].qn[ADEV_KIND_ADEV][8] == 573u);
        ok &= (adev_acc_M(&ta[0], 1, ADEV_KIND_ADEV, 0) == 590) && (adev_acc_M(&ta[0], 9, ADEV_KIND_HDEV, 0) == 590);
        ok &= (adev_acc_kind(&ta[0], 1, ADEV_KIND_ADEV, 0) > 0.0f);
        /* V2: po zlomu (since = 0) se prvni polozka ani druha-jen-s-m=1 nepocita jako clen pres mezeru:
         * m = 1 potrebuje 2 polozky za zlomem, m = 2 ctyri, m = 9 osmnact. */
        uint32_t n1 = ta[0].qn[ADEV_KIND_ADEV][0], n2 = ta[0].qn[ADEV_KIND_ADEV][1];
        ta[0].since = 0u;
        adev_feed_into(ta, 1, 0, 3e-5, 0.0, 1);
        ok &= (ta[0].qn[ADEV_KIND_ADEV][0] == n1) && (ta[0].qn[ADEV_KIND_ADEV][1] == n2);        /* 1 polozka za zlomem: zadny clen */
        adev_feed_into(ta, 1, 0, 3e-5, 0.0, 1);
        ok &= (ta[0].qn[ADEV_KIND_ADEV][0] == n1 + 1u) && (ta[0].qn[ADEV_KIND_ADEV][1] == n2);   /* 2 polozky: m = 1 ano, m = 2 ne */
    }
    /* V3: pohled "okno" se rychle prizpusobi zmene sumu, pohled "od resetu" je zprumerovany pres celou historii. */
    {   static adev_stage_t tw;
        uint32_t r = 99u;
        memset(&tw, 0, sizeof tw);
        for (int i = 0; i < 3600; i++) {
            r = r * 1103515245u + 12345u;
            double g = ((double)(r >> 8) / 16777216.0 - 0.5) * 3.4641016;      /* rozptyl 1 (rovnomerne rozdeleni) */
            adev_feed_into(&tw, 1, 0, (i < 1800 ? 1e-9 : 1e-8) * g, 0.0, 1);  /* 1800 sigma 1e-9, pak 1800 sigma 1e-8 (skok sumu) */
        }
        float cum = adev_acc_kind_w(&tw, 1, ADEV_KIND_ADEV, 0, 0), win = adev_acc_kind_w(&tw, 1, ADEV_KIND_ADEV, 0, 1);
        /* od resetu ~7,1e-9 (sqrt((1e-18+1e-16)/2)); okno sleduje skok: ~1,0e-8 (hostovy model: 9,7-10,1e-9 pro 3 semena) */
        ok &= (cum > 6e-9f) && (cum < 8e-9f) && (win > 0.85e-8f) && (win < 1.15e-8f) && (win > cum * 1.25f);
    }
    /* Filtr izolovanych odlehlych vzorku: 3 izolovane outliery vyradi, shluk dvou po sobe NE (udalost), surova pyramida je vyssi.
     * F-0254: testovaci pyramidy jsou JEDNA stage -> `nst` = 1; za polem je kanarek (0xA5), ktery se nesmi zmenit
     * (zapis za konec objektu = stejna trida chyby jako v0.27.0). */
    {   static hamp_t th;
        static struct { adev_stage_t a, b; } gp;
        static adev_stage_t tw2;
        adev_stage_t *tf = &gp.a;
        uint32_t r = 2024u;
        memset(&th, 0, sizeof th); memset(&gp, 0, sizeof gp); memset(&tw2, 0, sizeof tw2);
        memset(&gp.b, 0xA5, sizeof gp.b);
        for (int i = 0; i < 600; i++) {
            r = r * 1103515245u + 12345u;
            double y = 1e-9 * ((double)(r >> 8) / 16777216.0 - 0.5) * 3.4641016;       /* sigma 1e-9 (rovnomerne, |y| < 1,74e-9) */
            if (i == 200 || i == 350 || i == 500) y = 2e-8;                            /* izolovane outliery (20 sigma) */
            hamp_push(&th, tf, 1, y);
            adev_feed_into(&tw2, 1, 0, y, 0.0, 1);
        }
        float flt = adev_acc_kind_w(tf, 1, ADEV_KIND_ADEV, 0, 0), raw = adev_acc_kind_w(&tw2, 1, ADEV_KIND_ADEV, 0, 0);
        ok &= (th.out == 3u) && (th.seen == 599u);
        ok &= (flt > 0.85e-9f) && (flt < 1.25e-9f) && (raw > 1.5f * flt);
        memset(&th, 0, sizeof th); memset(tf, 0, sizeof *tf);
        for (int i = 0; i < 600; i++) {                                                // shluk dvou po sobe jdoucich = udalost, zustane
            r = r * 1103515245u + 12345u;
            double y = 1e-9 * ((double)(r >> 8) / 16777216.0 - 0.5) * 3.4641016;
            if (i == 300 || i == 301) y = 3e-8;
            hamp_push(&th, tf, 1, y);
        }
        ok &= (th.out == 0u);
        /* F-0257: vypnuti filtru za behu = cekajici vzorek se uvolni v poradi a dalsi zase ceka. */
        memset(&th, 0, sizeof th); memset(tf, 0, sizeof *tf);
        hamp_push(&th, tf, 1, 1e-9); hamp_push(&th, tf, 1, 2e-9); hamp_push(&th, tf, 1, 3e-9);
        ok &= (tf->tot == 2u) && th.have;                                              // 1. a 2. vlozeny, 3. ceka
        hamp_flush(&th, tf, 1);
        ok &= (tf->tot == 3u) && !th.have;                                             // 3. uvolnen
        hamp_push(&th, tf, 1, 4e-9);
        ok &= (tf->tot == 3u) && th.have;                                              // 4. zase ceka
        ok &= !hamp_is_outlier(NULL, 0, 0.0, 1.0, 0.0);                                  /* prazdne okno: nelze posoudit */
        static const double Z[HAMP_MIN] = {0};
        ok &= !hamp_is_outlier(Z, HAMP_MIN, 0.0, 1.0, 0.0);                              /* MAD = 0: nelze posoudit */
        const uint8_t *cb = (const uint8_t *)&gp.b;                                      /* kanarek za polem se nesmel zmenit */
        for (unsigned q = 0; q < sizeof gp.b; q++) ok &= (cb[q] == 0xA5u);
    }
    printf("ui: fmt_frac+hist_h+gate_same selftest %s (%lu ms)\n", ok ? "OK" : "FAIL", (unsigned long)(HAL_GetTick() - t_start_ms));
    return ok != 0;
}

/* Rect karet pro zive prekresleni (zachyceno pri full renderu). */
static prim_rect_t s_allan_rect = {0,0,0,0};
static prim_rect_t s_trend_rect = {0,0,0,0};
static prim_rect_t s_small_rect = {0,0,0,0};

/* Tap do Allan karty (hlavni obrazovka) -> otevre histogram okno (analyza mereni). */
bool screen_main_hit_allan(int16_t x, int16_t y)
{
    return s_allan_rect.w != 0 && pt_in(x, y, s_allan_rect);
}

/* Tap do trend karty -> fullscreen trend (cela historie ringu, ne jen 60 s). */
int screen_main_focus_rects(prim_rect_t *out, int max)
{
    /* 🔴 Ctyri vstupy z hlavni obrazovky NEJSOU tlacitka (pilulky a karty), takze
     * je registr fokusu v app_gpsdo NEVIDI — `ui_button_render` jimi neprochazi.
     * Bez tohohle jsou GPS okno a fullscreen trend ENCODEREM NEDOSTUPNE, coz porusuje
     * pozadavek „encoder sam musi stacit" (UI_ENCODER_NAVRH.md §2.1).
     * Poradi = poradi encoderu; rect s w==0 znamena „prvek se prave nekresli"
     * (pilulka vypadla z rady kvuli HDR_PILL_LIMIT) a preskakuje se. */
    const prim_rect_t r[4] = { s_gnss_pill_rect, s_sys_pill_rect, s_allan_rect, s_trend_rect };
    int n = 0;
    for (int i = 0; i < 4 && n < max; i++)
        if (r[i].w > 0 && r[i].h > 0) out[n++] = r[i];
    return n;
}

bool screen_main_hit_trend(int16_t x, int16_t y)
{
    return s_trend_rect.w != 0 && pt_in(x, y, s_trend_rect);
}

/* ADEV body z decimacni pyramidy: per stage tau = m×10^s s, mantisy m podle
 * zvolene HUSTOTY (`DENS_M`, vychozi 1,2,5 -> 1,2,5,10,20,50,...). Delsi tau
 * nabihaji jak roste historie -> osa se prodluzuje
 * az k 100000+ s (100 dni), pamet ohranicena. Sdili NAHLED na hlavni obrazovce
 * i velky graf (screen_main_render_allan_big). Vraci pocet bodu (<=max). */
/* edf (nepovinne, NULL-safe): EKVIVALENTNI POCET STUPNU VOLNOSTI na kazdy tau
 * bod — slouzi ke konfidencnimu pasu (rel. 1σ nejistota ~ 1/sqrt(2·edf)).
 *
 * 🔴 F-0167 (2026-09-26): driv se sem posilal POCET CLENU sumy, spocitany
 * ZNOVU vlastnim vzorcem vedle estimatoru (L-0018) — u HDEV uz nesedel (+1).
 * A hlavne: u OVERLAPPING odhadu jsou cleny KORELOVANE, takze jejich pocet neni
 * pocet nezavislych vzorku. Pas pak vysel na dlouhych tau ~1,5x uzsi, nez
 * odpovida datum (M=24, m=5: 0,21 misto 0,31). Tvrzeni „pas je proto uzsi,
 * a to opravnene" bylo pravda jen napul.
 * Od 2026-09-26 (bod 4) EDF PODLE TYPU SUMU v danem bode (dosud vzdy bily FM).
 * Jednoduche aproximace Howe-Allan-Barnes (NIST SP1065) pro overlapping ADEV,
 * N = M+1 fazovych bodu:
 *   bily PM    (α= 2)  (N+1)(N-2m) / (2(N-m))
 *   blikavy PM (α= 1)  exp( √( ln((N-1)/(2m)) · ln((2m+1)(N-1)/4) ) )
 *   bily FM    (α= 0)  [3(N-1)/(2m) - 2(N-2)/N] · 4m²/(4m²+5)
 *   blikavy FM (α=-1)  m=1: 2(N-2)²/(2,3N-4,9);  m>=2: 5N²/(4m(N+3m))
 *   RW FM      (α=-2)  (N-2)/m · ((N-1)² - 3m(N-1) + 4m²) / (N-3)²
 * Overeno Monte Carlem (`docs/audit/sim/2026-09-26_edf_typ_sumu.js`): shoda
 * s empirickou EDF do ~12 % pro M = 24 i 120 a m = 1, 2, 5. 🔑 Simulace chytila
 * chybu v prvnim zapisu vzorce pro blikavy FM (chybel ctverec (N-2)² -> EDF 0,9
 * misto ~19) — vzorec z pameti se bez overeni neprebira (L-0088).
 * ⚠️ Pro MDEV/HDEV/TDEV se pouzivaji tytez (ADEV) vzorce jako aproximace. */
static float adev_edf_alpha(int alpha, int M, int m)
{
    double N = (double)M + 1.0, mm = (double)m, e;
    switch (alpha) {
    case 2:  e = (N + 1.0) * (N - 2.0 * mm) / (2.0 * (N - mm)); break;
    case 1:  e = exp(sqrt(log((N - 1.0) / (2.0 * mm)) * log((2.0 * mm + 1.0) * (N - 1.0) / 4.0)));
             break;
    case -1: e = (m == 1) ? 2.0 * (N - 2.0) * (N - 2.0) / (2.3 * N - 4.9)
                          : 5.0 * N * N / (4.0 * mm * (N + 3.0 * mm));
             break;
    case -2: e = (N - 2.0) / mm * ((N - 1.0) * (N - 1.0) - 3.0 * mm * (N - 1.0) + 4.0 * mm * mm)
               / ((N - 3.0) * (N - 3.0));
             break;
    default: e = (3.0 * (N - 1.0) / (2.0 * mm) - 2.0 * (N - 2.0) / N)
               * 4.0 * mm * mm / (4.0 * mm * mm + 5.0);
    }
    return (e >= 1.0) ? (float)e : 1.0f;     /* i NaN (blikavy PM mimo platnost) -> 1 */
}

/* Typ sumu α ze sklonu μ log-log ADEV; u fazoveho sumu bily/blikavy ze sklonu
 * MDEV — TYTEZ prahy jako web `noiseName` (nejblizsi z μ = -1, -1/2, 0, +1/2,
 * +1; PM: sklon MDEV < -1,25 -> bily). Drift (μ = +1) se pro EDF bere jako
 * RW FM. Bez sklonu MDEV zustava PM bily (web v tom pripade rika jen „PM"). */
static int nz_alpha(float mu, float mu_m, int have_m)
{
    static const float MU[5] = {-1.0f, -0.5f, 0.0f, 0.5f, 1.0f};
    int b = 0;
    for (int i = 1; i < 5; i++) if (fabsf(mu - MU[i]) < fabsf(mu - MU[b])) b = i;
    switch (b) {
    case 0:  return (have_m && !(mu_m < -1.25f)) ? 1 : 2;   /* PM */
    case 1:  return 0;
    case 2:  return -1;
    default: return -2;                                       /* RW FM a drift */
    }
}

static int allan_metric_kind(void);   /* fwd — definice u prepinace metriky nize */
/* ── Podlaha citace v grafu stability (bod 3, 2026-09-26) ─────────────────────
 * Kvantizace casovych znacek TDC je BILY FAZOVY SUM: kazda znacka ma chybu
 * rovnomerne v kroku `tdc`, tedy σx = tdc/√12, a sousedni vzorky sdileji
 * hranicni znacku (navazujici okna, F-0171). Pro tentyz ESTIMATOR, jakym se
 * pocita krivka, z toho plyne jeho podlaha (dosazeno do vzorcu SP1065):
 *   ADEV  σ² = 6σx²/(2τ²)         -> σ = √3·σx/τ      = tdc/(2τ)
 *   HDEV  H² = 20σx²/(6τ²)        -> H = √(10/3)·σx/τ = 0,527·tdc/τ
 *   MDEV  M² = 6σx²/(2·n·τ²)      -> M = tdc/(2τ·√n), n = τ/τ0 (pocet bodu faze
 *         v prumeru). Do F-0187 tu stalo m = nasobek TE stage, protoze pyramida
 *         pocitala MDEV nad podvzorkovanou fazi — nestandardne; s fazi E v kazde
 *         stage je MDEV standardni a podlaha tedy s n = m·10^s.
 * TDEV a MTIE se z podlahy odvodi tymz `allan_metric_value` jako krivka.
 * Pod touto carou krivka neukazuje oscilator, ale citac. ⚠️ Plati pro signal
 * ASYNCHRONNI k referenci citace; merite-li samotnou referenci (koherentni
 * vzorkovani), kvantizacni chyba neni nahodna a krivka muze byt i pod ni. */
static float adev_floor_base(int kind, float tau, int m)
{
    double tdc = screen_main_tdc_ps() * 1e-12 * 3.46410162;  /* σ znacky -> ekvivalentni krok kvantizace q = σ·√12 [s] */
    double t   = (double)tau;
    switch (kind) {
    case ADEV_KIND_HDEV: return (float)(0.52704628 * tdc / t);            /* √(10/3)/√12 */
    case ADEV_KIND_MDEV: (void)m; return 0.0f;   /* #471: MDEV bere prumernou fazi vsech znacek vzorku, mez citace je hluboko nize */
    default:             return (float)(tdc / (2.0 * t));
    }
}

/* ── Hustota bodu Allanova grafu (2026-09-27, na prani uzivatele) ─────────────
 * Body na dekadu τ: 0 = 3 (1-2-5, vychozi), 1 = 5 (1-2-3-5-7), 2 = 9 (1..9).
 * Vsechny body jedne dekady se pocitaji z TEZE stage pyramidy (τ = m·10^s),
 * tedy ze stejnych dat — hustsi graf NEPRINASI novou informaci (sousedni body
 * jsou silne korelovane) a pas nejistoty v bode se nemeni; dava hladsi krivku
 * a presnejsi sklon. Nastavuje se v okne DISPLEJ, persist v syscfg.
 * ⚠️ Klasifikace typu sumu (`noise_desc`) hustotu ZAMERNE nesleduje — je to
 * vlastnost dat, ne zobrazeni, a nesmi se menit s volbou v Nastaveni. */
#define ALLAN_DENS_N 3
#define ALLAN_DENS_MAXK 9
static const uint8_t DENS_M[ALLAN_DENS_N][ALLAN_DENS_MAXK] = {
    {1, 2, 5}, {1, 2, 3, 5, 7}, {1, 2, 3, 4, 5, 6, 7, 8, 9} };
static const uint8_t DENS_K[ALLAN_DENS_N] = {3, 5, 9};
_Static_assert(ADEV_RING >= 3 * ALLAN_DENS_MAXK + 1,
               "ring stage nestaci na MDEV/HDEV pri nejvetsi mantise");
#define ADEV_PTS_MAX (ADEV_STAGES * ALLAN_DENS_MAXK)
_Static_assert(IPC_STAB_PTS >= ADEV_STAGES * 9, "IPC_STAB_PTS nestaci na vsechny body pyramidy");
static int s_allan_dens = 0;
void screen_main_set_allan_density(int d) { s_allan_dens = (d < 0 || d >= ALLAN_DENS_N) ? 0 : d; }
int  screen_main_allan_density(void)      { return s_allan_dens; }

/* ⚠️ Pole bodu jsou `static` (az 54 bodu x 6 poli = ~1,3 kB) — volaji to
 * VYHRADNE UiTask pri kresleni (`allan_plot`), zasobnik UiTasku ma volnych ~5 kB. */
static int adev_points(float *taus, float *adevs, float *edf, float *flr, int max)
{
    const uint8_t *SM = DENS_M[s_allan_dens];
    int nk = DENS_K[s_allan_dens];
    int kind = allan_metric_kind();   /* krivka sleduje zvolenou metriku (fwd nize) */
    int np = 0;
    if (max > ADEV_PTS_MAX) max = ADEV_PTS_MAX;
    static int32_t pM[ADEV_PTS_MAX]; static int8_t pm[ADEV_PTS_MAX];  /* M a m bodu (EDF) */
    static float   ad[ADEV_PTS_MAX], md[ADEV_PTS_MAX];  /* ADEV a MDEV v bode (typ sumu) */
    for (int s = 0; s < ADEV_STAGES; s++) {
        float dec = (float)pow10i(s);          /* 1,10,100,1k,10k,100k */
        for (int mi = 0; mi < nk; mi++) {
            if (np >= max) return np;
            int m = SM[mi];
            float a;
            /* A2: M pro EDF = polozek, ze kterych je odhad (od resetu), ne okno 60. sigma_y(1 s) je tez z akumulatoru. */
            int32_t m_edf = adev_stage_M(s, m, kind);
            a = adev_stage_kind(s, m, kind);
            if (a <= 0.0f) continue;
            taus[np] = dec * (float)m * tau0_scale(); adevs[np] = a;   /* #27: skutecne τ */
            pM[np] = m_edf; pm[np] = (int8_t)m;
            /* Typ sumu se urcuje VZDY z ADEV (+MDEV), ne ze zobrazene metriky —
             * stejne jako web: sklony TDEV/MTIE jsou posunute o τ. */
            ad[np] = (kind == ADEV_KIND_ADEV) ? a
                   : ((s == 0 && m == 1) ? stats_adev(1) : adev_stage_kind(s, m, ADEV_KIND_ADEV));
            md[np] = (kind == ADEV_KIND_MDEV) ? a : adev_stage_kind(s, m, ADEV_KIND_MDEV);
            if (flr) {                              /* F-0187: MDEV podlaha s n = τ/τ0 */
                int nfl = m;
                for (int q = 0; q < s; q++) nfl *= 10;
                flr[np] = adev_floor_base(kind, taus[np], nfl);
            }
            np++;
        }
    }
    /* Sirka konfidencniho pasu z EDF (ne z poctu clenu — overlapping cleny jsou
     * korelovane, F-0167), EDF podle LOKALNIHO typu sumu: sklon z obou sousedu
     * (na okrajich jednostranne). Soused = nejblizsi bod aspon 0,29 dekady
     * daleko: pri 1-2-5 jsou to presne sousedni body (log 2 = 0,301), takze
     * vychozi chovani je beze zmeny; pri 9/dek by sklon ze sousedu 0,05 dekady
     * daleko byl jen sum a typ sumu (tedy EDF) by skakal bod od bodu. */
    if (edf) {
        for (int i = 0; i < np; i++) {
            int i0 = i, i1 = i;
            while (i0 > 0 && log10f(taus[i] / taus[i0]) < 0.29f) i0--;
            while (i1 < np - 1 && log10f(taus[i1] / taus[i]) < 0.29f) i1++;
            float mu = -0.5f, mum = 0.0f; int hm = 0;
            float lt = (i1 > i0) ? log10f(taus[i1] / taus[i0]) : 0.0f;
            if (lt > 0.0f && ad[i0] > 0.0f && ad[i1] > 0.0f) mu = log10f(ad[i1] / ad[i0]) / lt;
            if (lt > 0.0f && md[i0] > 0.0f && md[i1] > 0.0f) { mum = log10f(md[i1] / md[i0]) / lt; hm = 1; }
            edf[i] = adev_edf_alpha(nz_alpha(mu, mum, hm), pM[i], pm[i]);
        }
    }
    return np;
}

/* v20 (2026-10-06): export statistiky stability pro web (`ipc_stab_t`). Body na
 * NEJHUSTSI mrizce 1..9 x 10^s (web si hustotu vybere sam), vsechny tri
 * estimatory ze STEJNE pyramidy jako graf na displeji: σy(1 s) z plocheho ringu
 * (F-0178), MDEV nad stage >= 1 jen z polozek s fazi (F-0187). VOLA VYHRADNE
 * UiTask. @return pocet bodu. */
int screen_main_stab_export(ipc_stab_pt_t *pt, int max, uint32_t *nsamp, float *tau0,
                            float *drift, float *offset, uint32_t *outl, uint32_t *outn, uint8_t *mode)
{
    int np = 0;
    float ts = tau0_scale();
    for (int s = 0; s < ADEV_STAGES; s++) {
        float dec = (float)pow10i(s);
        for (int m = 1; m <= 9; m++) {
            if (np >= max) break;
            float a = (s == 0 && m == 1) ? stats_adev(1) : adev_stage_kind(s, m, ADEV_KIND_ADEV);
            float md = adev_stage_kind(s, m, ADEV_KIND_MDEV);
            float hd = adev_stage_kind(s, m, ADEV_KIND_HDEV);
            if (!(a > 0.0f) && !(md > 0.0f) && !(hd > 0.0f)) continue;
            pt[np].tau = dec * (float)m * ts;
            pt[np].adev = (a > 0.0f) ? a : 0.0f;
            pt[np].mdev = (md > 0.0f) ? md : 0.0f;
            pt[np].hdev = (hd > 0.0f) ? hd : 0.0f;
            pt[np].nterm = (uint32_t)adev_stage_M(s, m, ADEV_KIND_ADEV);   /* A2: clenu od resetu, ne okno 60 */
            pt[np].m = (uint8_t)m;
            pt[np]._pad[0] = pt[np]._pad[1] = pt[np]._pad[2] = 0u;
            np++;
        }
    }
    if (nsamp)  *nsamp  = s_stats_nsamp;
    if (tau0)   *tau0   = ts;
    if (drift)  *drift  = stats_drift();
    if (offset) *offset = stats_mean(s_y_count);
    if (outl)   *outl   = s_hamp.out;
    if (outn)   *outn   = s_hamp.seen;
    if (mode)   *mode   = (uint8_t)((uint8_t)screen_main_allan_win() | (g_adev_hampel_en ? 4u : 0u));   /* bity 1:0 pohled, bit 2 = filtr zapnut */
    return np;
}

/* Sklon log-log nejmensimi ctverci — zrcadlo webove `logSlope`. */
static int nz_slope(const float *t, const float *v, int n, float *out)
{
    double sx = 0, sy = 0, sxx = 0, sxy = 0; int k = 0;
    for (int i = 0; i < n; i++) {
        if (!(v[i] > 0.0f) || !(t[i] > 0.0f)) continue;
        double X = log10((double)t[i]), Y = log10((double)v[i]);
        sx += X; sy += Y; sxx += X * X; sxy += X * Y; k++;
    }
    if (k < 2) return 0;
    double d = k * sxx - sx * sx;
    if (!(fabs(d) > 1e-15)) return 0;
    *out = (float)((k * sxy - sx * sy) / d);
    return 1;
}

/* Prevladajici typ sumu pro okno ALLAN (bod 4) — jako web `noiseDesc`: sklon
 * pres VSECHNY body ADEV, fazovy sum rozlisi sklon MDEV. Nezavisle na zobrazene
 * metrice. @return 1 = popis vyplnen (aspon 3 body), 0 = malo dat. */
static int noise_desc(char *name, size_t nn, char *slope, size_t ns)
{
    static const int SM[] = {1, 2, 5};
    float t[20], ad[20], md[20]; int n = 0;
    for (int s = 0; s < ADEV_STAGES && n < 20; s++)
        for (int mi = 0; mi < 3 && n < 20; mi++) {
            int m = SM[mi];
            float a = (s == 0 && m == 1) ? stats_adev(1) : adev_stage_kind(s, m, ADEV_KIND_ADEV);
            if (!(a > 0.0f)) continue;
            t[n] = (float)pow10i(s) * (float)m; ad[n] = a;
            md[n] = adev_stage_kind(s, m, ADEV_KIND_MDEV);
            n++;
        }
    float mu = 0.0f, mum = 0.0f;
    if (n < 3 || !nz_slope(t, ad, n, &mu)) return 0;
    int hm = nz_slope(t, md, n, &mum);
    static const char *const NM[5] = {"RW FM / drift", "blikavý FM", "bílý FM", "blikavý PM", "bílý PM"};
    int al = nz_alpha(mu, mum, hm);
    snprintf(name, nn, "%s", NM[al + 2]);
    int c = (int)(mu * 100.0f + (mu >= 0.0f ? 0.5f : -0.5f));
    int ac = (c < 0) ? -c : c;
    snprintf(slope, ns, "τ^%c%d,%02d", (c < 0) ? '-' : '+', ac / 100, ac % 100);
    return 1;
}

/* Spolecne log-log mapovani ADEV krivky do 'inner' (+ markery). Y pevne dekady
 * dle `allan_metric_yrange` (auto-range), X dynamicky [tau_min..tau_max].
 * Sdili nahled (marker_r=2) i velky graf (marker_r=3). */

/* ── Metrika Allan okna (segmented v okne ALLAN) ─────────────────────────────
 *   0 = ADEV  σy(τ)         — overlapping
 *   1 = MDEV  Mod σy(τ)     — rozlisi bily vs blikavy fazovy sum (ADEV ne)
 *   2 = HDEV  Hσy(τ)        — imunni vuci linearnimu driftu (druhe diference)
 *   3 = TDEV  σx(τ)         — od 2026-08-18 EXAKTNI: TDEV = τ·MDEV/√3 je DEFINICE.
 *                             Driv se pocital z ADEV, coz plati jen pri MDEV≈ADEV
 *                             (tedy ne u fazoveho sumu, kde se prave lisi).
 *   4 = MTIE                — porad jen ODHAD (√3·τ·ADEV): presny MTIE potrebuje
 *                             ULOZENOU FAZI (time error), kterou bez 1PPS TIC
 *                             (#36) nemame. Popisek to priznava.
 * Metrika meni jen KRIVKU + Y osu; σy(τ) tabulka zustava ADEV referenci. */
#define ALLAN_METRIC_N 5
static int s_allan_metric = 0;
void screen_main_set_allan_metric(int m)
{ s_allan_metric = (m < 0) ? 0 : (m >= ALLAN_METRIC_N ? ALLAN_METRIC_N - 1 : m); }
int  screen_main_allan_metric(void)      { return s_allan_metric; }

/* Ktery estimator se ma pro aktualni metriku pocitat nad ringem stage. */
static int allan_metric_kind(void)
{
    switch (s_allan_metric) {
    case 1:  return ADEV_KIND_MDEV;
    case 2:  return ADEV_KIND_HDEV;
    case 3:  return ADEV_KIND_MDEV;   /* TDEV se odvozuje z MDEV (definice) */
    default: return ADEV_KIND_ADEV;   /* 0 = ADEV, 4 = MTIE (odhad z ADEV) */
    }
}

/* Hodnota zobrazene metriky ze spocteneho estimatoru a tau. */
static float allan_metric_value(float tau, float base)
{
    switch (s_allan_metric) {
    case 3:  return tau * base * 0.5773503f;   /* TDEV = τ·MDEV/√3 (exaktni) */
    case 4:  return tau * base * 1.7320508f;   /* MTIE ~ √3·τ·ADEV (ODHAD) */
    default: return base;                      /* ADEV / MDEV / HDEV primo */
    }
}

/* Y rozsah [10^ymin .. 10^(ymin+dec)] — AUTO-RANGE pro VSECHNY metriky.
 * 🔴 2026-10-06: ADEV mel pevny rozsah 10⁻¹⁰..10⁻⁶ a bod pod 10⁻¹⁰ se
 * PRILEPIL ke spodni hrane (`allan_y` orezava) -> graf "nekreslil" nic pod
 * 10⁻¹⁰, prestoze citac s carry-chain TDC (~3·10⁻¹⁰ pri 0,25 s) a OCXO jde
 * na dlouhych τ k 10⁻¹² a niz. Rozsah se ted bere z hodnot krivky A z podlahy
 * (jen krivka -- podlaha citace osu neovlivnuje), s rezervou: kdyz bod lezi < 0,15 dekady od hrany,
 * prida se dekada. Pocet dekad 3..8 (mene by na kartu byla jedna dve cary).
 * Hystereze `yr`: rozsireni hned, ZUZENI az kdyz uzsi rozsah plati 10 vykresleni
 * za sebou -- jinak by osa poskakovala, kdyz krivka sedi u hranice dekady. */
typedef struct { int ymin, dec, metric, shrink_n; } allan_yr_t;

static void allan_metric_yrange(const float *vals, const float *flr, int np,
                                allan_yr_t *yr, int *ymin, int *dec)
{
    /* 2026-10-18 (zadani uzivatele „podlaha jen do 10 s“): osa se nove natahne i k podlaze citace, ale JEN do 7,5 dekady pod
     * nejvyssi bod krivky -- tim se splni prani z 2026-10-07 (u dlouhych tau podlaha klesa k 1e-16 a nesmi stahnout cely graf).
     * Podlaha je jen u bodu krivky (stejne τ), takze dosahne nejvyse k poslednimu τ krivky. */
    float lo = 1e30f, hi = -1e30f, flo = 1e30f;
    for (int i = 0; i < np; i++) {
        float v = vals[i];
        if (!(v > 0.0f)) continue;
        float l = log10f(v);
        if (l < lo) lo = l;
        if (l > hi) hi = l;
        if (flr && flr[i] > 0.0f) { float lf = log10f(flr[i]); if (lf < flo) flo = lf; }
    }
    if (lo <= hi && flo < lo) lo = fmaxf(flo, hi - 7.5f);
    int y0, y1;
    if (lo > hi) { y0 = -12; y1 = -8; }                  /* zadna platna data */
    else {
        y0 = (int)floorf(lo); if (lo - (float)y0 < 0.15f) y0--;
        y1 = (int)ceilf(hi);  if ((float)y1 - hi < 0.15f) y1++;
        while (y1 - y0 < 3) { if (((y1 - y0) & 1) == 0) y1++; else y0--; }
        if (y1 - y0 > 8) y0 = y1 - 8;                      /* krivka je dulezitejsi nez podlaha dole */
    }
    if (yr->dec <= 0 || yr->metric != s_allan_metric) {  /* prvni kresleni / jina metrika */
        yr->ymin = y0; yr->dec = y1 - y0; yr->metric = s_allan_metric; yr->shrink_n = 0;
    } else {
        int c0 = yr->ymin, c1 = yr->ymin + yr->dec;
        if (y0 < c0 || y1 > c1) {                         /* rozsirit hned */
            if (y0 < c0) c0 = y0;
            if (y1 > c1) c1 = y1;
            if (c1 - c0 > 8) { c0 = y0; c1 = y1; }
            yr->ymin = c0; yr->dec = c1 - c0; yr->shrink_n = 0;
        } else if (y0 != c0 || y1 != c1) {               /* uzsi -> az po 10 shodach */
            if (++yr->shrink_n >= 10) { yr->ymin = y0; yr->dec = y1 - y0; yr->shrink_n = 0; }
        } else yr->shrink_n = 0;
    }
    *ymin = yr->ymin; *dec = yr->dec;
}

/* Popisek dekady "10⁻N" (horni index). Nahrazuje pevne SCR_ALLAN_Y_TICKS —
 * pro ADEV vraci identicke retezce, pro TDEV/MTIE dekady jineho rozsahu. */
static void allan_ylabel(char *buf, size_t n, int exp)
{
    static const char *const SUP[10] = {"⁰","¹","²","³","⁴","⁵","⁶","⁷","⁸","⁹"};
    int ae = exp < 0 ? -exp : exp;
    /* ⚠️ Kazdy horni index je v UTF-8 TRI bajty, ne jeden. Exponent ma nejvyse
     * dve cifry (osa jde ~10⁻⁶..10⁻¹⁶), takze `es` potrebuje 2×3 + NUL = 7 B.
     * Drive tu bylo `es[12]`: vejit se to vzdy veslo, ale kompilator to dokazat
     * nemohl a pri -Os hlasil -Wformat-truncation (2 + 3 znamenko + az 11 z `es`).
     * Presna velikost z toho dela kontrolovatelny fakt misto predpokladu.
     * Cely popisek: "10" + znamenko(3) + es(6) + NUL = 12 = `ylb[12]` u volajiciho. */
    char es[7]; es[0] = '\0';
    if (ae >= 10) strcat(es, SUP[(ae / 10) % 10]);
    strcat(es, SUP[ae % 10]);
    snprintf(buf, n, "10%s%s", exp < 0 ? "⁻" : "⁺", es);
}

/* Log-hodnota metriky -> pixel y v 'inner' (Y rozsah [ymin..ymin+dec] dekad). */
static int16_t allan_y(prim_rect_t inner, float log_val, int ymin, int dec)
{
    float ly = (log_val - (float)ymin) / (float)dec;
    if (ly < 0.0f) ly = 0.0f; else if (ly > 1.0f) ly = 1.0f;
    return (int16_t)(inner.y + (1.0f - ly) * inner.h);
}

/* Konfidencni pas (efekt FX_ALLAN_CONF): meke accent podbarveni mezi horni
 * (yup) a dolni (ylo) mezi ADEV odhadu. Per-sloupec svisla vypln mezi
 * interpolovanymi mezemi (cena ~ sirka grafu v px, ne pocet bodu). Kresli se POD krivku. */
static void allan_band_fill(const prim_point_t *pts, const int16_t *yup,
                            const int16_t *ylo, int np)
{
    /* 🔴 F-0191: KAZDY SLOUPEC JEN JEDNOU. Vypln je poloprusvitna (OVER), takze
     * druhy pruchod tymz sloupcem ho ztmavi. Drive kazdy usek kreslil sloupce
     * x0..x1 vcetne obou kraju -> koncovy sloupec useku i byl zaroven pocatecni
     * useku i+1 a bod na stejnem pixelu dal navic sloupec x0+1. Pri 54 bodech
     * (hustota 9/dek) byl v karte kazdy treti sloupec pasu tmavsi. `x` je
     * neklesajici (tau roste), takze staci pamatovat posledni vyplneny sloupec. */
    int16_t xd = INT16_MIN;
    for (int i = 1; i < np; i++) {
        int16_t x0 = pts[i - 1].x, x1 = pts[i].x;
        int16_t cols = (int16_t)(x1 - x0);
        for (int16_t c = 0; c <= cols; c++) {
            int16_t cx = (int16_t)(x0 + c);
            if (cx <= xd) continue;
            int16_t yu = cols ? (int16_t)(yup[i - 1] + (int32_t)(yup[i] - yup[i - 1]) * c / cols)
                              : yup[i - 1];
            int16_t yl = cols ? (int16_t)(ylo[i - 1] + (int32_t)(ylo[i] - ylo[i - 1]) * c / cols)
                              : ylo[i - 1];
            if (yl < yu) { int16_t t = yu; yu = yl; yl = t; }
            prim_fill_rect((prim_rect_t){cx, yu, 1, (int16_t)(yl - yu + 1)},
                           PRIM_ALPHA(UI_COLOR_ACC, 0x22), PRIM_BLEND_OVER);
            xd = cx;
        }
    }
}

/* Barva POMOCNYCH OS (mrizky grafu). `UI_COLOR_LINE` je navrzena pro RAMECKY karet a v tmavych tematech
 * (#152030 na kartu #0C1420) je ve grafu skoro nevidet (2026-10-16, pripominka uzivatele). Mrizka bere
 * 50 % mix LINE a INK_4 -> viditelna, ale porad pod krivkou a popisky; funguje ve vsech 5 tematech
 * (mix se pocita z aktualni palety, ne z literalu). Pro rameky, oddelovace a baseline se NEPOUZIVA. */
static prim_color_t plot_grid_color(void)
{
    prim_color_t a = UI_COLOR_LINE, b = UI_COLOR_INK_4;
    uint32_t r = ((uint32_t)PRIM_R(a) + PRIM_R(b)) / 2u;
    uint32_t g = ((uint32_t)PRIM_G(a) + PRIM_G(b)) / 2u;
    uint32_t bl = ((uint32_t)PRIM_B(a) + PRIM_B(b)) / 2u;
    return PRIM_RGB(r, g, bl);
}

prim_color_t screen_main_plot_grid_color(void) { return plot_grid_color(); }

static void allan_plot_curve(prim_rect_t inner, const float *taus,
                             const float *vals, const float *edf,
                             const float *flr, int np,
                             int16_t marker_r, int ymin, int dec)
{
    float lmin = log10f(taus[0]);                   /* nejkratsi tau = levy okraj */
    float lmax = log10f(taus[np - 1]);              /* nejdelsi tau = pravy okraj */
    float xspan = lmax - lmin;
    if (xspan < 1e-6f) xspan = 1.0f;
    static prim_point_t pts[ADEV_PTS_MAX];          /* static: jen UiTask, viz adev_points */
    static int16_t yup[ADEV_PTS_MAX], ylo[ADEV_PTS_MAX];
    if (np > ADEV_PTS_MAX) np = ADEV_PTS_MAX;
    for (int i = 0; i < np; i++) {
        float fx = (log10f(taus[i]) - lmin) / xspan;            /* 0..1 pres sirku */
        pts[i].x = (int16_t)(inner.x + fx * inner.w);
        pts[i].y = allan_y(inner, log10f(vals[i]), ymin, dec);
        /* Konfidencni mez: rel. 1σ ~ 1/sqrt(2·edf) (1. rad; EDF podle typu sumu
         * v bode, viz `adev_edf_alpha`). Pro TDEV/MTIE stejna relativni nejistota (jsou
         * τ·ADEV nasobky). ⚠️ Drive tu stalo „0,8/sqrt(paru)" a o par radku vys
         * „1/sqrt(2*ns)" — dva ruzne vzorce pro totez; plati tenhle (F-0167). */
        float f = 0.0f;
        if (edf) { float e = edf[i] < 1.0f ? 1.0f : edf[i]; f = 1.0f / sqrtf(2.0f * e); if (f > 0.9f) f = 0.9f; }
        yup[i] = allan_y(inner, log10f(vals[i] * (1.0f + f)), ymin, dec);
        ylo[i] = allan_y(inner, log10f(vals[i] * (1.0f - f)), ymin, dec);
    }
    if (edf && (g_fx_enabled & FX_ALLAN_CONF))       /* pas POD krivku */
        allan_band_fill(pts, yup, ylo, np);
    /* Podlaha citace (viz `adev_floor_base`) — cerkovane, POD krivku. Usek, ktery
     * cely lezi pod rozsahem osy, se vynecha; castecny se orizne na spodni hranu
     * (jinak by `allan_y` podlahu prilepil ke dnu a vypadala by jako data). */
    if (flr) {
        /* spodni mez kresleni podlahy = osa (rozsah osy ridi jen krivka). Dokud tu byla mez 1e-11, koncila podlaha
         * ADEV kolem 18 s; ted jde az k dolni hrane a kde ji opousti, ukaze to znacka (viz nize). */
        const float lim = (float)ymin;
        int16_t x_exit = INT16_MIN;                 /* x, kde podlaha opousti osu dole */
        for (int i = 1; i < np; i++) {
            float l0 = log10f(flr[i - 1]), l1 = log10f(flr[i]);
            if (!(l0 >= lim) && !(l1 >= lim)) continue;
            if (!(l1 >= lim) && l0 >= lim) {        /* pravy konec pod mezi: bod opusteni */
                float tx = (l0 - lim) / (l0 - l1);
                x_exit = (int16_t)(pts[i - 1].x + tx * (float)(pts[i].x - pts[i - 1].x));
            }
            prim_point_t a = {pts[i - 1].x, allan_y(inner, l0, ymin, dec)};
            prim_point_t b = {pts[i].x,     allan_y(inner, l1, ymin, dec)};
            if (!(l1 >= lim)) {                         /* pravy konec pod mezi */
                float t = (l0 - lim) / (l0 - l1);
                b.x = (int16_t)(a.x + t * (float)(b.x - a.x));
                b.y = allan_y(inner, lim, ymin, dec);
            } else if (!(l0 >= lim)) {                  /* levy konec pod mezi */
                float t = (lim - l0) / (l1 - l0);
                a.x = (int16_t)(a.x + t * (float)(b.x - a.x));
                a.y = allan_y(inner, lim, ymin, dec);
            }
            prim_draw_line_dashed(a, b, 1, UI_COLOR_INK_3, 5, 4);
        }
        /* Podlaha pod osou: maly trojuhelnik (hrot dolu) na dolni hrane v miste opusteni. Dal jde pod osu, ktera
         * se ridi krivkou -- vic ji ukazat nejde, aniz by se osa stahla k podlaze (pozadavek 2026-10-07). */
        if (x_exit != INT16_MIN) {
            int16_t yb = (int16_t)(inner.y + inner.h);
            prim_point_t t0 = {(int16_t)(x_exit - 4), (int16_t)(yb - 7)};
            prim_point_t t1 = {(int16_t)(x_exit + 4), (int16_t)(yb - 7)};
            prim_point_t t2 = {x_exit, (int16_t)(yb - 1)};
            prim_draw_line(t0, t1, 1, UI_COLOR_INK_3);
            prim_draw_line(t0, t2, 1, UI_COLOR_INK_3);
            prim_draw_line(t1, t2, 1, UI_COLOR_INK_3);
        }
    }
    for (int i = 1; i < np; i++)
        prim_draw_line(pts[i - 1], pts[i], 2, UI_COLOR_ACC);
    for (int i = 0; i < np; i++)                     /* marker v kazdem tau bode */
        prim_fill_circle(pts[i], marker_r, UI_COLOR_ACC);
}

/* Kompletni log-log ADEV graf do 'area' (Y+X mrizka, dekadove popisky, krivka).
 * Sdili KARTA na hlavni obrazovce a fullscreen okno ALLAN. Popisky mono_16 v
 * OBOU (2026-07-19: karta byla mono_14, sjednoceno kvuli citelnosti — soucast
 * TODO #11(2b), aplikovano cileně na Allan). Rezervy (resl/resb) jsou
 * napocitane na sirku "10⁻¹⁰" pri mono_16 (advance 10+10+7+10+10=47 px + 6 px
 * mezera k ose = min. 53 px; pouzito 58 (par px navic rezervy). 'big' dal
 * rozlisuje jen odsazeni (okno ma vic mista nez karta v hlavni mrizce).
 * Rezervy na popisky si funkce bere z 'area' sama. */
static void allan_plot(prim_rect_t area, int big)
{
    const prim_font_t *lf = &ui_font_mono_16;
    prim_color_t lc  = UI_COLOR_INK_3;
    int16_t resl = 58;                    /* leva rezerva na "10⁻¹⁰" (mono_16, viz komentar vyse) */
    int16_t resb = big ? 34 : 26;          /* dolni pruh na dekadove popisky τ */
    int16_t rest = big ? 12 : 0;          /* horni odsazeni (okno) */
    prim_rect_t in = {(int16_t)(area.x + resl), (int16_t)(area.y + rest),
                      (int16_t)(area.w - resl - 10), (int16_t)(area.h - rest - resb)};

    static float taus[ADEV_PTS_MAX], adevs[ADEV_PTS_MAX];   /* static: jen UiTask */
    static float edf[ADEV_PTS_MAX], flr[ADEV_PTS_MAX];
    int np = adev_points(taus, adevs, edf, flr, ADEV_PTS_MAX);
    /* Podlaha citace jen pri REALNEM mereni — SIM krivku citac nemeril. */
    int show_floor = (screen_main_gate_actual_s() > 0.0);
    if (np < 2) {                                   /* jeste neni dost vzorku -> hlaska */
        prim_draw_text((prim_point_t){(int16_t)(in.x + in.w / 2),
                                      (int16_t)(in.y + in.h / 2 + 5)},
                       s_adev_gate_open ? "Waiting for data..." : "Reference se ustaluje...", &ui_font_sans_16,   /* F-0250: V1 brana */
                       UI_COLOR_INK_4, PRIM_ALIGN_CENTER);
        return;
    }

    /* Transformuj na zvolenou metriku (ADEV/TDEV/MTIE) + urci Y rozsah (TDEV/MTIE
     * auto-range dle hodnot). Y mrizka + dekadove popisky (allan_ylabel). */
    static float vals[ADEV_PTS_MAX];
    for (int i = 0; i < np; i++) vals[i] = allan_metric_value(taus[i], adevs[i]);
    for (int i = 0; i < np; i++) flr[i]  = allan_metric_value(taus[i], flr[i]);
    static allan_yr_t s_yr[2];                      /* hystereze osy: [0] karta, [1] okno */
    int ymin, dec;
    allan_metric_yrange(vals, show_floor ? flr : NULL, np, &s_yr[big ? 1 : 0], &ymin, &dec);
    for (int j = 0; j <= dec; j++) {
        int16_t y = (int16_t)(in.y + (int32_t)j * in.h / dec);
        prim_draw_line((prim_point_t){in.x, y},
                       (prim_point_t){(int16_t)(in.x + in.w), y}, 1, plot_grid_color());
        char ylb[12]; allan_ylabel(ylb, sizeof ylb, ymin + dec - j);
        prim_draw_text((prim_point_t){(int16_t)(in.x - 6), (int16_t)(y + 5)},
                       ylb, lf, lc, PRIM_ALIGN_RIGHT);
    }

    /* X mrizka + popisky v MOCNINACH 10 — jen dekady v [tau_min..tau_max]. */
    float lmin = log10f(taus[0]);                   /* nejkratsi tau = levy okraj */
    float lmax = log10f(taus[np - 1]);              /* nejdelsi tau = pravy okraj */
    float xspan = lmax - lmin;
    if (xspan < 1e-6f) xspan = 1.0f;
    for (int e = (int)ceilf(lmin); e <= (int)floorf(lmax); e++) {
        float fx = ((float)e - lmin) / xspan;
        int16_t x = (int16_t)(in.x + fx * in.w);
        prim_draw_line((prim_point_t){x, in.y},
                       (prim_point_t){x, (int16_t)(in.y + in.h)}, 1, plot_grid_color());
        char dl[8];                                 /* tau_min >= 1 s -> e >= 0 (10^e) */
        long v = 1;
        for (int j = 0; j < e; j++) v *= 10;
        snprintf(dl, sizeof(dl), "%ld", v);
        prim_draw_text((prim_point_t){x, (int16_t)(in.y + in.h + (big ? 18 : 16))},
                       dl, lf, lc, PRIM_ALIGN_CENTER);
    }

    /* Marker mensi s hustotou: pri 9 bodech na dekadu jsou body v karte ~3 px
     * od sebe a markery r=3 by slily v tlustou caru. */
    int16_t mr = (s_allan_dens == 0) ? 3 : (s_allan_dens == 1 ? 2 : 1);
    allan_plot_curve(in, taus, vals, edf, show_floor ? flr : NULL, np, mr, ymin, dec);
    /* Bod 6 / #27: skutecne τ0 vzorku (Σ hradel). Od #27 casti 2 je osa τ
     * prepoctena (`tau0_scale`), takze pri stabilnim τ0 staci INFORMACE; VAROVANI
     * zustava pro kolisani nad 5 % (nestejne dlouhe vzorky — to prepocet nespravi).
     * Aspon 8 vzorku, at nevaruje prvni sekunda po startu. */
    {   float t0m, t0s;
        if (big && show_floor && screen_main_tau0(&t0m, &t0s) >= 8u
            && (fabsf(t0m - 1.0f) > 0.005f || t0s > 0.05f)) {
            int c = (int)(t0m * 100.0f + 0.5f), pc = (int)(t0s * 100.0f + 0.5f);
            char wb[96];
            if (t0s > 0.05f)
                snprintf(wb, sizeof wb, "! τ0 %d,%02d s kolisa %d %% - osa τ není přesná",
                         c / 100, c % 100, pc);
            else
                snprintf(wb, sizeof wb, "τ0 = %d,%02d s (osa τ přepočtená)", c / 100, c % 100);
            prim_draw_text((prim_point_t){(int16_t)(in.x + 4), (int16_t)(in.y + 14)}, wb,
                           &ui_font_sans_14, (t0s > 0.05f) ? UI_COLOR_WARN : UI_COLOR_INK_3,
                           PRIM_ALIGN_LEFT);
        }
    }
    if (show_floor && big)                           /* legenda jen ve velkem okne */
        prim_draw_text((prim_point_t){(int16_t)(in.x + in.w - 4), (int16_t)(in.y + 14)},
                       "- - podlaha čítače (TDC)", &ui_font_sans_14, UI_COLOR_INK_3,
                       PRIM_ALIGN_RIGHT);
}

/* Allan karta na hlavni obrazovce: vlevo pres vysku statistik+trendu (364×176,
 * finalni tvar 2026-07-19 — vyssi nez docasny nahled 100 px, ale ne pres celou
 * mrizku jako puvodne 242). MA plne osy (mono_14); jeste vetsi graf + σy(τ)
 * tabulku ma fullscreen okno ALLAN po tapu ('↗' v headeru). Header nese zivou
 * σy@1s. */
static void render_card_allan(prim_rect_t rect)
{
    s_allan_rect = rect;                          /* pro zive prekresleni */
    char hdr[40];
    char sig[24]; fmt_frac(sig, sizeof(sig), stats_adev(1), 0);  /* σy@1s (τ=1s, vzorky 1/s) */
    snprintf(hdr, sizeof(hdr), "@1s %s", sig);
    ui_card_t card = {.rect = rect, .header_label = "Allan σy(τ)",
                      .header_right = hdr,
                      .header_right_accent = UI_COLOR_ACC};
    ui_card_render_chrome(&card);
    /* Ztlumene '↗' hned za titulkem = naznak ze karta je klikaci (tap -> ALLAN okno). */
    int16_t hx = (int16_t)(rect.x + UI_DIM_CARD_PAD_X
                           + prim_text_width("Allan σy(τ)", &ui_font_sans_18) + 6);
    prim_draw_text((prim_point_t){hx, (int16_t)(rect.y + UI_DIM_CARD_PAD_Y + 16)},
                   "↗", &ui_font_sans_18, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
    /* Karta na hlavni obrazovce = VZDY ADEV (σy(τ)) preview — header je pevny
     * "Allan σy(τ)". TDEV/MTIE se prepina jen v okne ALLAN (s_allan_metric je
     * globalni, tak ho na dobu renderu karty docasne srovnam na ADEV). */
    int save = s_allan_metric; s_allan_metric = 0;
    allan_plot(ui_card_inner_rect(&card), 0);
    s_allan_metric = save;
}

/* Jedna mala karta: header label + hodnota. Hodnota mono_18 (2026-07-19, bylo
 * mono_16 — karty se roztahly na 1/3 sirky, takze je misto; mono_18 MA horni
 * indexy ⁰..⁹⁻ pro fmt_frac). Baseline in.y+15: glyf 18px zacina AZ POD
 * descenty headeru (sans_18 konci ~y_karty+30, glyf top = +32). */
/* Obdelniky tri statistickych karet — plni je `draw_offset_sigma`; deklarovano
 * TADY, protoze na nem stoji `stat_inner()` nize (jediny zdroj geometrie). */
static prim_rect_t s_stat_card_rect[3];

/* 🔴 JEDEN ZDROJ PRAVDY pro popisky i vnitrni geometrii tri statistickych karet.
 * Kresli je DVE cesty: `draw_stat_card` (plny redraw ~1x/s) a `draw_stat_card_value`
 * (jen hodnota, 20x/s eased dojezd) — a do 2026-09-01 si kazda pocitala vnitrni
 * obdelnik sama. Rozesly se: partial cesta stavela `ui_card_t` BEZ `header_label`,
 * jenze `ui_card_inner_rect()` pricita `UI_CARD_HEADER_H` (26 px) POUZE kdyz je
 * hlavicka nastavena. Partial redraw tedy mel `in.y` o 26 px vys, cistil pruh
 * PRESNE pres popisek a hodnotu kreslil do hlavickoveho radku.
 * Projev: „tri pole nad trendem neukazuji popis" (a hodnota sedela nahore).
 * ⚠️ Komentar u partial cesty pritom tvrdil „Geometrie/baseline shodne s
 * draw_stat_card" — nebyla. Proto obe cesty berou popisek i rect ODSUD.
 *
 * Popisky: vsechny tri veliciny jsou FRAKCNI (bezrozmerne y), takze se ctou jako
 * rada y -> σy -> dy/dt. Drivejsi „Offset / σy 1s / Drift/s" neriklo, ceho offset
 * ani v cem drift. ⚠️ sans_18 ma plny charset vc. reckeho rozsahu (σ = U+03C3),
 * takze se tise nepreskoci — u subsetovanych fontu by to neplatilo. */
static const char *const STAT_L[3] = { "Offset y", "σy(1 s)", "Drift y/s" };

/* Vnitrni obdelnik karty `idx` — POVINNE pres tuhle funkci, at se cesty nerozejdou. */
static prim_rect_t stat_inner(int idx)
{
    ui_card_t c = {.rect = s_stat_card_rect[idx], .header_label = STAT_L[idx]};
    return ui_card_inner_rect(&c);
}

static void draw_stat_card(int idx, const char *val, prim_color_t c)
{
    ui_card_t card = {.rect = s_stat_card_rect[idx], .header_label = STAT_L[idx]};
    ui_card_render_chrome(&card);
    prim_rect_t in = stat_inner(idx);
    /* Klasicke rozlozeni ma uzsi karty -> mensi font a jina baseline (viz
     * komentar u `screen_main_set_layout_classic`). */
    if (s_layout_classic)
        prim_draw_text((prim_point_t){in.x, (int16_t)(in.y + 11)}, val,
                       &ui_font_mono_16, c, PRIM_ALIGN_LEFT);
    else
        prim_draw_text((prim_point_t){in.x, (int16_t)(in.y + 15)}, val,
                       &ui_font_mono_18, c, PRIM_ALIGN_LEFT);
}

/* ── Eased Offset/σ/Drift (item 2) ───────────────────────────────────────────
 * Karty se plne prekresluji 1x/s (screen_main_redraw_stats). Misto okamziteho
 * skoku na novou hodnotu drzi 3 anim_t (raw float, PRED formatovanim fmt_frac)
 * — 20Hz tik (screen_main_tick_stats_anim) je plynule dojede a mezitim
 * prekresluje JEN hodnotu (box clear + text), ne cely chrome karty.
 * `stats_anim_resync()` se vola PRED plnym screen renderem (render_body_grid)
 * -> pri navratu na hlavni obrazovku po case v podnabidce se cislo NEukaze
 * zastarale (nedojete od doby, kdy tik nebezel), ale rovnou spravne. */
static anim_t     s_anim_off, s_anim_sig, s_anim_drift;
static char        s_stat_cache[3][24];   /* cache = velikost zdroje (off/s1/dr[24]), viz STATUS.md #13 */
/* #88: kolikrat uz PRAVE TATO hodnota dosla do framebufferu. Jedno cislo na
 * kartu — spolecne by dokreslovani jedne karty umlcelo zbyle dve. */
static int8_t      s_stat_reps[3];

static void stats_anim_resync(void)
{
    anim_reset(&s_anim_off,   stats_mean(8));
    anim_reset(&s_anim_sig,   stats_adev(1));
    anim_reset(&s_anim_drift, stats_drift());
}

/* TRI uzke karty ze statistiky: Offset (klouzavy prumer y), σy@1s (ADEV tau=1s),
 * Drift (df/dt — rychlost ujizdeni kmitoctu). Hodnoty jsou EASED (s_anim_*.cur,
 * anim_set tady jen nastavi novy cil — krok dela 20Hz tik). */
static void draw_offset_sigma(prim_rect_t rect)
{
    s_small_rect = rect;                          /* pro zive prekresleni */
    int16_t gap = SCR_MAIN_CARD_SECTION_GAP;
    int16_t w   = (int16_t)((rect.w - 2 * gap) / 3);
    s_stat_card_rect[0] = (prim_rect_t){rect.x, rect.y, w, rect.h};
    s_stat_card_rect[1] = (prim_rect_t){(int16_t)(rect.x + w + gap), rect.y, w, rect.h};
    s_stat_card_rect[2] = (prim_rect_t){(int16_t)(rect.x + 2 * (w + gap)), rect.y, w, rect.h};

    char off[24], s1[24], dr[24];
    if (s_layout_classic) {
        /* Zamrzla vetev: presny puvodni RAW vypocet, bez easingu (a tedy i bez
         * `s_stat_cache`, ktery plni jen 20Hz tik hybridniho rozlozeni). */
        fmt_frac(off, sizeof(off), stats_mean(8), 1);
        fmt_frac(s1,  sizeof(s1),  stats_adev(1), 0);   /* σy@1s (τ=1s, 1/s) */
        fmt_frac(dr,  sizeof(dr),  stats_drift(), 1);   /* df/dt [1/s] */
    } else {
        anim_set(&s_anim_off,   stats_mean(8));
        anim_set(&s_anim_sig,   stats_adev(1));
        anim_set(&s_anim_drift, stats_drift());
        fmt_frac(off, sizeof(off), s_anim_off.cur,   1);
        fmt_frac(s1,  sizeof(s1),  s_anim_sig.cur,   0);   /* σy@1s (τ=1s, 1/s) */
        fmt_frac(dr,  sizeof(dr),  s_anim_drift.cur, 1);   /* df/dt [1/s] */
        strcpy(s_stat_cache[0], off); strcpy(s_stat_cache[1], s1); strcpy(s_stat_cache[2], dr);
        /* #88: tenhle render je JEDNO vykresleni -> obsah zatim ma jen jeden
         * buffer. `reps = 1` (ne 0 a ne fb_count) drzi ucetnictvi presne:
         * 20Hz tik pak hodnotu dokresli do zbylych dvou a teprve pak preskoci. */
        s_stat_reps[0] = s_stat_reps[1] = s_stat_reps[2] = 1;
    }
    draw_stat_card(0, off, UI_COLOR_OK);
    draw_stat_card(1, s1,  UI_COLOR_VIOLET);
    draw_stat_card(2, dr,  UI_COLOR_ACC);
}

/* Hodnota jedne stat karty bez chrome (jen box clear + text) — pro 20Hz partial
 * update mezi 1Hz plnymi redrawy vyse.
 * ⚠️ Vnitrni obdelnik MUSI prijit z `stat_inner()`, ne z lokalne slozene `ui_card_t`:
 * `ui_card_inner_rect` pricita vysku hlavicky jen kdyz je `header_label` nastaveny,
 * takze karta bez popisku dava obdelnik o 26 px vys — a clear pak smaze popisek
 * (nalezeno 2026-09-01, viz komentar u `STAT_L`). */
static void draw_stat_card_value(int idx, const char *val, prim_color_t c)
{
    prim_rect_t in = stat_inner(idx);
    int16_t base = (int16_t)(in.y + 15);            /* v2 only (viz tick nize) */
    prim_fill_rect((prim_rect_t){in.x, (int16_t)(base - 16), in.w, 22},
                   UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_draw_text((prim_point_t){in.x, base}, val, &ui_font_mono_18, c, PRIM_ALIGN_LEFT);
}

/* ~20 Hz z app_gpsdo tick_anim (s_view=0): eased dojezd Offset/σ/Drift. Jen v2
 * layout a jen kdyz karty uz byly aspon jednou vykresleny (rect.w>0) a mereni
 * bezi (STOP zamrzne stats jako jinde). Vraci 1 pokud neco prekreslil. */
int screen_main_tick_stats_anim(void)
{
    if (s_layout_classic) return 0;   /* zamrzla vetev — bez easingu (viz set_layout_classic) */
    if (!screen_main_is_running()) return 0;
    if (s_stat_card_rect[0].w == 0) return 0;

    /* Krok animace se musi provest VZDY (posouva easing), ale na rozhodnuti
     * „kreslit?" se uz NEPOUZIVA — viz nize. */
    anim_step(&s_anim_off,   0.103f, 1e-13f);
    anim_step(&s_anim_sig,   0.103f, 1e-13f);
    anim_step(&s_anim_drift, 0.103f, 1e-13f);

    /* 🔴 #88: drive tu bylo `if (m0) { if (strcmp(...)) {kresli;} }`. Obe podminky
     * dohromady zpusobily, ze se nova hodnota nakreslila PRESNE JEDNOU — do toho
     * bufferu, ktery byl zrovna back. Jakmile easing dojel, `m0` uz nikdy nebylo
     * 1, takze doplnujici kresby do zbylych dvou bufferu se NEPROVEDLY a ty
     * v nich drzely starou hodnotu natrvalo -> pri kazdem flipu problikla.
     * Ted se hodnota formatuje kazdy tik a o kresleni rozhoduje `gate_same`,
     * ktery dokresli do vsech bufferu a teprve pak zacne preskakovat.
     * (`fmt_frac` + `strcmp` 3x za tik je proti blitu karty zanedbatelne.) */
    int drew = 0;
    char buf[24];

    fmt_frac(buf, sizeof buf, s_anim_off.cur, 1);
    if (!gate_same(&s_stat_reps[0], strcmp(buf, s_stat_cache[0]) == 0)) {
        strcpy(s_stat_cache[0], buf); draw_stat_card_value(0, buf, UI_COLOR_OK); drew = 1; }

    fmt_frac(buf, sizeof buf, s_anim_sig.cur, 0);
    if (!gate_same(&s_stat_reps[1], strcmp(buf, s_stat_cache[1]) == 0)) {
        strcpy(s_stat_cache[1], buf); draw_stat_card_value(1, buf, UI_COLOR_VIOLET); drew = 1; }

    fmt_frac(buf, sizeof buf, s_anim_drift.cur, 1);
    if (!gate_same(&s_stat_reps[2], strcmp(buf, s_stat_cache[2]) == 0)) {
        strcpy(s_stat_cache[2], buf); draw_stat_card_value(2, buf, UI_COLOR_ACC); drew = 1; }

    return drew;
}

/* fwd — definovano nize (partial-redraw clear z bg_cache); potrebuje ho uz
 * screen_main_tick_trend_anim (item 4, eased sparkline). */
static void blit_bg_region(prim_rect_t r);

#define SPARK_N 21
static int16_t s_spark[SPARK_N];

/* ── Eased trend sparkline (item 4) ──────────────────────────────────────────
 * Misto okamziteho skoku krivky na novou sadu bodu kazdou sekundu (screen_main
 * _redraw_stats) drzime `s_spark_prev` (naposledy VYKRESLENA sada) a plynule
 * (20Hz tik) interpolujeme k nove `s_spark` (cil) pres TREND_ANIM_STEPS kroku
 * (~1s). Sigma band + header p-p NEjsou eased (tise se prebarvi az pri
 * dalsim 1Hz redrawu — subtilni podbarveni, na rozdil od krivky nerusi).
 * `trend_anim_resync()` (volano PRED render_card_trend z render_body_grid,
 * stejny vzor jako stats_anim_resync) zajisti, ze FULL render (otevreni okna /
 * navrat z podnabidky) ukaze cil OKAMZITE, ne zastarale nedojete misto. */
#define TREND_ANIM_STEPS 30
static int16_t     s_spark_prev[SPARK_N];
static prim_rect_t s_trend_inner;
static int         s_trend_n         = 0;
static int16_t     s_trend_sig_lo, s_trend_sig_hi;
static int         s_trend_phase     = TREND_ANIM_STEPS;   /* STEPS = "dojeto", tik je no-op */
static int         s_trend_resync_pending = 0;

/* ── Guard "kresba by byla BIT-IDENTICKA" (optimalizace 2026-08-30) ────────────
 * `screen_main_tick_trend_anim` bezel 20x/s a POKAZDE delal `blit_bg_region`
 * cele plochy grafu (398x100 = 80 kB pres DMA2D) + `trend_plot_draw` (sigma pas,
 * polyline s CPU antialiasingem, area vypln). Pritom interpolace mezi dvema
 * temer shodnymi sadami bodu se casto zaokrouhli na TYZ pixelovy prubeh —
 * kresba je pak bit za bitem stejna a je to cista prace navic. Pri stabilnim
 * GPSDO (coz je bezny stav) to plati pro vetsinu z 20 kroku dojezdu.
 * ⚠️ Klic MUSI obsahovat VSE, co kresbu ovlivnuje: body, meze sigma pasu
 * i priznak area vyplne — jinak by se preskocila zmena, ktera je videt.
 * (Ostatni 20Hz tiky uz svuj guard maly: stats pres `strcmp` formatovaneho
 * textu, headline pres per-segment `strcmp`, sys xfade pres `s_sys_mix`.) */
static int16_t     s_trend_drawn[SPARK_N];
static int         s_trend_drawn_n = -1;            /* -1 = neplatne -> kresli vzdy */
static int16_t     s_trend_drawn_lo, s_trend_drawn_hi;
static uint8_t     s_trend_drawn_fx;
/* Kolikrat uz se PRAVE TENTO obsah nakreslil. Preskakovat se smi az od
 * `prim_stm32_fb_count()` — do te doby ho nemaji vsechny buffery. */
static int8_t      s_trend_reps;

static uint8_t trend_fx_key(void) { return (uint8_t)((g_fx_enabled & FX_SPARK_FILL) != 0); }

static int trend_drawn_same(const int16_t *arr, int n, int16_t lo, int16_t hi)
{
    return s_trend_drawn_n == n && s_trend_drawn_lo == lo && s_trend_drawn_hi == hi
        && s_trend_drawn_fx == trend_fx_key()
        && memcmp(s_trend_drawn, arr, sizeof(int16_t) * (size_t)n) == 0;
}

static void trend_drawn_store(const int16_t *arr, int n, int16_t lo, int16_t hi)
{
    if (n > SPARK_N) n = SPARK_N;
    memcpy(s_trend_drawn, arr, sizeof(int16_t) * (size_t)n);
    s_trend_drawn_n  = n;
    s_trend_drawn_lo = lo;
    s_trend_drawn_hi = hi;
    s_trend_drawn_fx = trend_fx_key();
}

/* Zneplatni guard — po zmene tematu/palety (bg_cache i barvy jsou jine) nebo
 * kdykoli plocha grafu prestane platit. */
static void trend_drawn_invalidate(void) { s_trend_drawn_n = -1; s_trend_reps = 0; }

static void trend_anim_resync(void) { s_trend_resync_pending = 1; }

/* Sdileny obsah plochy grafu: sigma band + polyline + koncovy bod + regresni
 * cara. Pouziva jak plny render (nize), tak 20Hz eased tik (interpolovane
 * hodnoty). Regresni cara je LSQ fit arr[k] vs k — mapovani 1:1 se sparkline. */
static void trend_plot_draw(prim_rect_t inner, const int16_t *arr, int n,
                           int16_t sig_lo, int16_t sig_hi)
{
    ui_sparkline_t sp = {.inner = inner, .y_values = arr, .count = (int16_t)n,
        .show_sigma_band = true, .sigma_min = sig_lo, .sigma_max = sig_hi,
        .show_endpoint_marker = true,
        .fill_below = (g_fx_enabled & FX_SPARK_FILL) != 0,   /* area chart vypln (efekt) */
        .stroke_color = UI_COLOR_ACC};
    ui_sparkline_render(&sp);

    float si = 0, sv = 0, sii = 0, siv = 0;
    for (int k = 0; k < n; k++) {
        si += (float)k; sv += (float)arr[k];
        sii += (float)k * (float)k; siv += (float)k * (float)arr[k];
    }
    float denom = (float)n * sii - si * si;
    if (denom > 1e-3f || denom < -1e-3f) {
        float slope = ((float)n * siv - si * sv) / denom;
        float inter = (sv - slope * si) / (float)n;
        float v0 = inter, v1 = inter + slope * (float)(n - 1);
        if (v0 < 0) v0 = 0;
        if (v0 > 255) v0 = 255;
        if (v1 < 0) v1 = 0;
        if (v1 > 255) v1 = 255;
        int16_t y0 = (int16_t)(inner.y + inner.h - 1 - (int)(v0 * (inner.h - 1) / 255.0f));
        int16_t y1 = (int16_t)(inner.y + inner.h - 1 - (int)(v1 * (inner.h - 1) / 255.0f));
        prim_draw_line((prim_point_t){inner.x, y0},
                       (prim_point_t){(int16_t)(inner.x + inner.w - 1), y1},
                       1, UI_COLOR_OK);
    }
}

/* ~20 Hz z app_gpsdo tick_anim (s_view=0): eased dojezd sparkline krivky.
 * Prekresluje JEN plochu grafu (blit_bg_region + trend_plot_draw), ne cely
 * chrome karty. Konci sam (vraci 0), kdyz uz je fazi na cili. */
int screen_main_tick_trend_anim(void)
{
    if (s_layout_classic) return 0;   /* zamrzla vetev — bez easingu (viz set_layout_classic) */
    if (!screen_main_is_running()) return 0;
    if (s_trend_n == 0 || s_trend_phase >= TREND_ANIM_STEPS) return 0;

    s_trend_phase++;
    float t = (float)s_trend_phase / (float)TREND_ANIM_STEPS;
    int16_t disp[SPARK_N];
    for (int i = 0; i < s_trend_n; i++)
        disp[i] = (int16_t)(s_spark_prev[i] + (s_spark[i] - s_spark_prev[i]) * t + 0.5f);

    /* ⚠️ Ucetnictvi fáze se MUSI dokoncit i kdyz se nekresli (early return nize),
     * jinak by dalsi cyklus interpoloval od spatneho vychoziho bodu. */
    if (s_trend_phase >= TREND_ANIM_STEPS)             /* dojeto -> dalsi cyklus interpoluje ODSUD */
        memcpy(s_spark_prev, s_spark, sizeof(int16_t) * (size_t)s_trend_n);

    /* Interpolace se zaokrouhlila na TYZ pixelovy prubeh -> kresba by byla
     * bit-identicka. Preskoc ji (usetri blit 398x100 + CPU AA polyline) a
     * NEhlas zmenu, aby se kvuli tomu ani neflipoval snimek.
     *
     * 🔴 ALE AZ TEHDY, KDYZ UZ OBSAH MA KAZDY FRAMEBUFFER (`s_trend_reps`).
     * Jinak zustane jen v tom jednom, do ktereho se zrovna kreslilo, a jakmile
     * se cyklus dostane na ostatni, ukazou starsi krivku = PROBLIKAVANI.
     * ⚠️ Copy-forward to nezachrani: kopiruje sjednoceni dirty z poslednich
     * DVOU snimku, jenze kdyz se kvuli preskoceni neflipuje, dirty rect toho
     * jedineho kresleni z te historie vypadne driv, nez ho ostatni buffery
     * dostanou. (Prave tim jsem 2026-08-30 zpusobil problikavani trendu.) */
    int same = trend_drawn_same(disp, s_trend_n, s_trend_sig_lo, s_trend_sig_hi);
    if (gate_same(&s_trend_reps, same)) return 0;   /* uz to maji vsechny buffery */

    blit_bg_region(s_trend_inner);
    trend_plot_draw(s_trend_inner, disp, s_trend_n, s_trend_sig_lo, s_trend_sig_hi);
    if (!same) trend_drawn_store(disp, s_trend_n, s_trend_sig_lo, s_trend_sig_hi);
    return 1;
}

static void render_card_trend(prim_rect_t rect)
{
    s_trend_rect = rect;                          /* pro zive prekresleni */

    /* Sparkline: SPARK_N bodu pres POSLEDNICH 60 s (TREND_WIN), vlevo=nejstarsi.
     * (Buffer je delsi kvuli Allan, ale trend zustava 60s okno.) PEVNE meritko ±FS
     * -> stred 128 (neposkakuje pri sliding window). */
    const float FS = 4e-8f;                       /* full-scale frakcni odchylky */
    int win = (s_y_count < TREND_WIN) ? s_y_count : TREND_WIN;   /* posledni 60s okno */
    int n = (win < SPARK_N) ? win : SPARK_N;
    if (n < 2) n = 2;
    float sum = 0;
    for (int k = 0; k < n; k++) {
        int age = (n - 1 - k) * ((win > 1 ? win - 1 : 1)) / (n - 1);
        float v = stat_at(age);
        sum += v;
        float u = (v / FS + 1.0f) * 0.5f;         /* -FS..+FS -> 0..1 */
        if (u < 0.0f) u = 0.0f;
        if (u > 1.0f) u = 1.0f;
        s_spark[k] = (int16_t)(40.0f + u * 175.0f);
    }
    float mean = sum / (float)n, sd = stats_adev(1);   /* σy@1s pro sigma band */
    float ulo = ((mean - sd) / FS + 1.0f) * 0.5f;
    float uhi = ((mean + sd) / FS + 1.0f) * 0.5f;
    if (ulo < 0.0f) ulo = 0.0f;
    if (uhi > 1.0f) uhi = 1.0f;
    int16_t sig_lo = (int16_t)(40.0f + ulo * 175.0f);
    int16_t sig_hi = (int16_t)(40.0f + uhi * 175.0f);

    /* Header vpravo: p-p celeho 60s okna. */
    static char tr[48];
    char pp[24]; fmt_frac(pp, sizeof(pp), stats_pp(win), 0);
    snprintf(tr, sizeof(tr), "● %s p-p", pp);

    ui_card_t card = {.rect = rect, .header_label = SCR_S_TREND_L,
                      .header_right = tr, .header_right_accent = UI_COLOR_OK};
    ui_card_render_chrome(&card);
    /* Ztlumene '↗' za titulkem = naznak klikatelnosti (tap -> fullscreen trend). */
    int16_t hx = (int16_t)(rect.x + UI_DIM_CARD_PAD_X
                           + prim_text_width(SCR_S_TREND_L, &ui_font_sans_18) + 6);
    prim_draw_text((prim_point_t){hx, (int16_t)(rect.y + UI_DIM_CARD_PAD_Y + 16)},
                   "↗", &ui_font_sans_18, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
    prim_rect_t inner = ui_card_inner_rect(&card);

    if (s_layout_classic) {          /* zamrzla vetev — beze zmeny, bez easingu */
        trend_plot_draw(inner, s_spark, n, sig_lo, sig_hi);
        return;
    }

    s_trend_inner = inner; s_trend_sig_lo = sig_lo; s_trend_sig_hi = sig_hi;
    /* Zmena poctu bodu (n) by interpolaci mezi ruzne dlouhymi poli rozbila —
     * stejne jako resync/vypnute animace jen skoc rovnou na cil. */
    if (s_trend_resync_pending || !g_anim_enabled || n != s_trend_n) {
        s_trend_n = n;
        memcpy(s_spark_prev, s_spark, sizeof(int16_t) * (size_t)n);
        s_trend_resync_pending = 0;
        s_trend_phase = TREND_ANIM_STEPS;           /* uz na cili */
    } else {
        s_trend_phase = 0;                          /* novy cil -> rozjed dojezd od s_spark_prev */
    }
    trend_plot_draw(inner, s_spark_prev, s_trend_n, sig_lo, sig_hi);
    /* Guard 20Hz tiku musi vedet, CO je ted na obrazovce — jinak by prvni tik
     * po plnem renderu prekreslil totez znovu (nebo, hur, preskocil zmenu). */
    trend_drawn_store(s_spark_prev, s_trend_n, sig_lo, sig_hi);
}

/* Signal bargraf — myslen jako RF vykon z AD8307 log-detektoru (ADS1115 AIN1).
 * 🔴 2026-10-02: AD8307 na teto desce FYZICKY NENI (RF_LEVEL_HW_PRESENT,
 * calib.h) — AIN1 je VBUS. `app_gpsdo_tick_signal()` se proto NEVOLA a `s_signal_pct`
 * zustava 0 / `s_signal_dbm10` zustava na sentinelu -100000 ("--- dBm"), takze
 * karta trvale ukazuje "nedostupne" misto cisla ze spatneho vstupu. Drzime
 * rect + hodnotu pro partial redraw, kdyby se RF HW nekdy doplnilo. */
static prim_rect_t s_signal_rect = {0, 0, 0, 0};
static int16_t     s_signal_pct  = 0;
static int32_t     s_signal_dbm10 = -100000;  /* posl. zobrazene dBm×10 (<-99999 = jeste nic) */

/* Naformatuje dBm×10 do "-45.5 dBm" (bez %f); pro sentinel "--- dBm". */
static void fmt_dbm(char *buf, int n, int32_t dbm10)
{
    if (dbm10 <= -100000) { snprintf(buf, n, "--- dBm"); return; }
    long a = dbm10 < 0 ? -dbm10 : dbm10;
    snprintf(buf, n, "%s%ld.%ld dBm", dbm10 < 0 ? "-" : "", a / 10, a % 10);
}

/* Plne vykresleni signal karty (chrome + label + bar) — pro full render. */
static void draw_signal_card(prim_rect_t rect, int16_t pct)
{
    static char val[24];
    ui_card_t card = {.rect = rect};
    ui_card_render_chrome(&card);
    prim_rect_t inner = ui_card_inner_rect(&card);
    fmt_dbm(val, sizeof val, s_signal_dbm10);
    ui_bargraph_t bar = {.rect = inner, .value_pct = pct,
                         .color = UI_COLOR_OK, .label = SCR_S_SIGNAL_L,
                         .value_text = val};
    ui_bargraph_render(&bar);
}

static void render_card_signal(prim_rect_t rect)
{
    s_signal_rect = rect;                 /* zapamatuj pro partial redraw */
    draw_signal_card(rect, s_signal_pct);
}

/* Mrizka = HYBRID (layout pro 4,3" panel, finalni tvar 2026-07-19):
 *   vlevo  Allan graf pres CELOU vysku mrizky (364×242 — plne osy s popisky;
 *          predtim koncil nad signal radkem, ted se roztahl az dolu, protoze
 *          signal bargraf uz nejede pres levou cast),
 *   vpravo statistiky Offset/σ@1s/Drift (3× 125×64, hodnoty mono_18),
 *          POD nimi mini trend (398×100, tap -> fullscreen okno),
 *          a UPLNE DOLE RF signal bargraf (398×54) — bargraf je JEN v prave
 *          casti (drive pres celou sirku 776 px; zuzeno na pozadavek
 *          "bargraf jen v prave casti").
 * Pozn.: horni hrana mrizky MUSI zustat na SCR_MAIN_GRID_Y (166) — clear
 * oblast velkeho cisla (redraw_freq, s_num_top+88) konci presne na ni. */
/* ── KLASICKE rozlozeni (rekonstrukce puvodniho stavu pred auditem pro 4,3") ──
 * Allan 53 % sirky, pravy sloupec stohovany offset(v.54, mono_16) / trend /
 * signal(v.43), vsechny mezery `SCR_MAIN_CARD_SECTION_GAP`.
 * ⚠️ Pomer 53 je HARDCODED literal (ne makro — `SCR_MAIN_GRID_LEFT_RATIO` uz
 * slouzi hybridnimu rozlozeni s hodnotou 47). */
static void render_right_column_classic(prim_rect_t rect)
{
    int16_t gap = SCR_MAIN_CARD_SECTION_GAP;
    int16_t small_h = 54;
    int16_t signal_h = 43;
    int16_t trend_h = (int16_t)(rect.h - small_h - signal_h - 2 * gap);
    int16_t y = rect.y;
    draw_offset_sigma((prim_rect_t){rect.x, y, rect.w, small_h});
    y = (int16_t)(y + small_h + gap);
    render_card_trend((prim_rect_t){rect.x, y, rect.w, trend_h});
    y = (int16_t)(y + trend_h + gap);
    render_card_signal((prim_rect_t){rect.x, y, rect.w, signal_h});
}

static void render_body_grid_classic(void)
{
    int16_t right_margin = SCR_MAIN_GRID_MARGIN;
    int16_t allan_left = right_margin;
    int16_t grid_y = SCR_MAIN_GRID_Y;
    int16_t grid_h = (int16_t)(UI_DIM_BODY_H - (SCR_MAIN_GRID_Y - UI_DIM_BODY_Y) - 8);
    int16_t grid_w = (int16_t)(UI_DIM_SCREEN_W - right_margin - allan_left);
    int16_t left_w = (int16_t)((grid_w * 53) / 100);            /* puvodni pomer, pred zuzenim na 47 */
    int16_t right_w = (int16_t)(grid_w - left_w - SCR_MAIN_GRID_GAP);
    int16_t left_x = allan_left;
    int16_t right_x = (int16_t)(left_x + left_w + SCR_MAIN_GRID_GAP);
    render_card_allan((prim_rect_t){left_x, grid_y, left_w, grid_h});
    render_right_column_classic((prim_rect_t){right_x, grid_y, right_w, grid_h});
}

static void render_body_grid_hybrid(void)
{
    int16_t m       = SCR_MAIN_GRID_MARGIN;   /* vnejsi okraj (obe strany) */
    int16_t gap     = 12;                     /* svisla mezera */
    int16_t grid_y  = SCR_MAIN_GRID_Y;
    int16_t grid_h  = (int16_t)(UI_DIM_BODY_H - (SCR_MAIN_GRID_Y - UI_DIM_BODY_Y) - 8);  /* 242 */
    int16_t grid_w  = (int16_t)(UI_DIM_SCREEN_W - 2 * m);                                /* 792 */
    int16_t signal_h = 54;
    int16_t stats_h  = 64;
    int16_t trend_h  = (int16_t)(grid_h - stats_h - signal_h - 2 * gap);                 /* 100 */
    int16_t allan_w  = (int16_t)((grid_w * SCR_MAIN_GRID_LEFT_RATIO) / 100);             /* 372 */
    int16_t right_x  = (int16_t)(m + allan_w + SCR_MAIN_GRID_GAP);                       /* 390 */
    int16_t right_w  = (int16_t)(grid_w - allan_w - SCR_MAIN_GRID_GAP);                  /* 406 */

    render_card_allan((prim_rect_t){m, grid_y, allan_w, grid_h});
    /* Resync PRED draw_offset_sigma: tohle je FULL render (window open / navrat
     * z podnabidky) -> ukaz cil OKAMZITE (zadny "dojezd od stare hodnoty" pri
     * prvnim zobrazeni). Periodicky 1Hz redraw (screen_main_redraw_stats) volne
     * draw_offset_sigma BEZ resyncu -> tam uz se hodnota eased dojizdi. */
    stats_anim_resync();
    trend_anim_resync();
    draw_offset_sigma((prim_rect_t){right_x, grid_y, right_w, stats_h});
    render_card_trend((prim_rect_t){right_x, (int16_t)(grid_y + stats_h + gap),
                                    right_w, trend_h});
    render_card_signal((prim_rect_t){right_x,
                                     (int16_t)(grid_y + stats_h + gap + trend_h + gap),
                                     right_w, signal_h});
}

/* Vyber rozlozeni — viz `screen_main_set_layout_classic`. */
static void render_body_grid(void)
{
    screen_main_redraw_uncert(1);   /* pas σ + N nad mrizkou (Zasada 2) */
    if (s_layout_classic) render_body_grid_classic();
    else                  render_body_grid_hybrid();
}

/* Label/value/variant of footer button i, derived from the UI state. */
static void footer_button_def(int i, const char **label, const char **value,
                              ui_button_variant_t *var)
{
    *value = 0;
    switch (i) {
    /* Slot 0 = PERIOD/FREQ toggle. Label = AKCE (co se stiskem zapne), ne stav:
     * v rezimu FREQUENCY nabizi "PERIOD" a naopak (MODE_NAME[st.mode ? 0 : 1]). */
    case 0: *label = (s_fx >= SM_FX_TI) ? MODE_NAME[0] : MODE_NAME[st.mode ? 0 : 1];   /* rozsirena funkce -> nabidne FREKVENCE */
            *var = UI_BUTTON_NORMAL; break;
    /* Label = AKCE, ne stav (2026-07-20): bezi-li mereni, tlacitko nabizi "STOP"
     * (cervene), pri zastavenem nabizi "RUN" (zelene). Drive to bylo obracene
     * (label = stav) — matouci, protoze zelene "RUN" svitilo prave kdyz uz bezi.
     * Stav mereni nese navic PODBARVENI velkeho kmitoctu (freq_tint_if_stopped). */
    case 1: *label = st.running ? "STOP" : SCR_S_BTN_RUN;
            *var = st.running ? UI_BUTTON_STOP : UI_BUTTON_RUN; break;
    case 2: *label = SCR_S_BTN_GATE_L; *value = GATE_VAL[st.gate];  *var = UI_BUTTON_NORMAL; break;
    case 3: *label = SCR_S_BTN_CHAN_L; *value = CHAN_NAME[st.chan]; *var = UI_BUTTON_NORMAL; break;
    default: *label = SCR_S_BTN_MENU;  *var = UI_BUTTON_NORMAL; break;
    }
}

/* Footer: PERIOD/FREQ toggle, RUN/STOP, GATE, CHAN, MENU. RUN is 1.5x wide. */
static void render_footer(void)
{
    int16_t fy = UI_DIM_SCREEN_H - UI_DIM_FOOTER_H;
    int16_t pad = 12;
    int16_t total_w = (int16_t)(UI_DIM_SCREEN_W - 2 * pad - 4 * UI_DIM_BUTTON_GAP);
    int16_t unit = (int16_t)(total_w * 10 / 55);            /* 5 slots, RUN = 1.5 */
    int16_t btn_h = (int16_t)(UI_DIM_FOOTER_H * 96 / 100);  /* >95 % of the row */
    int16_t btn_y = (int16_t)(fy + (UI_DIM_FOOTER_H - btn_h) / 2);
    int16_t x = pad;

    for (int i = 0; i < SCR_BTN_COUNT; i++) {
        int16_t w = (i == 1) ? (int16_t)(unit * 15 / 10) : unit;
        const char *l, *v; ui_button_variant_t var;
        footer_button_def(i, &l, &v, &var);
        ui_button_t b = {.rect = {x, btn_y, w, btn_h}, .variant = var,
                         .label = l, .value = v};
        ui_button_render(&b);
        s_btn_rect[i] = b.rect;
        x = (int16_t)(x + w + UI_DIM_BUTTON_GAP);
    }
}

/* Restore a rectangle from the static background cache (partial-redraw clear). */
/* ── Pas nejistoty pod odectem (zadani UI Zasada 2) ──────────────────────────
 * „Odecet bez σ a poctu vzorku je v tomto pristroji NEPOUZITELNY, protoze
 * rozliseni 12 cislic svadi k nezaslouzene duvere."
 *
 * ⚠️ Ukazuje σy (frakcni odchylka) @1s, ne σ v Hz jako maketa zadani — zadani
 * samo rika, ze maketa je „rozvrzeni informaci, ne graficky navrh", a frakcni
 * σy je u GPSDO standardni zapis, ktery uz pouziva i karta statistik.
 * ⚠️ Zacina CLEAREM (blit pozadi) — pravidlo partial redrawu. */
/* Preskrtne zonu velkeho cisla — zadani UI §12: pri prioritach 1-2 se mereni
 * zastavi a „odecet zobraz preskrtnuty nebo sede".
 * ⚠️ Kresli se AZ ZA cislem (prekryv), takze se vola z varovneho ticku po tom,
 * co `tick_freq` cislo prekreslil. Cara jde pres `prim_fill_rect` (DMA2D cesta),
 * takze `mark_dirty` NEobchazi — na rozdil od `prim_draw_line`, ktera by sla
 * pres `prim_internal_blend_px` a v jednom ze tri bufferu by chybela. */
void screen_main_strike_reading(void)
{
    prim_rect_t z = freq_area();
    int16_t y = (int16_t)(z.y + z.h / 2);
    prim_fill_rect((prim_rect_t){z.x, y, z.w, 4}, UI_COLOR_BAD, PRIM_BLEND_REPLACE);
}

/* Jeden zdroj textu σ+N (pouziva ho plny render titulku i partial 1Hz update). */
static void uncert_text(char *out, size_t n)
{
    if (s_fx >= SM_FX_TI) { snprintf(out, n, "%s", s_fxv.info); return; }   /* v0.44.5: popis / duvod rozsirene funkce */
    char sb[24];
    float sy = stats_adev(1);
    if (sy > 0.0f) fmt_frac(sb, sizeof sb, sy, 0);
    else           snprintf(sb, sizeof sb, "--");
    snprintf(out, n, "σy %s @1s  N=%lu", sb, (unsigned long)screen_main_stats_version());
}

/* Vykresli σ+N vpravo v titulnim radku. NEcisti — volajici uz clear udelal. */
static void uncert_draw(void)
{
    char b[48];
    uncert_text(b, sizeof b);
    prim_draw_text((prim_point_t){UI_DIM_SCREEN_W - UI_DIM_PADDING_X, SCR_MAIN_TITLE_Y},
                   b, &ui_font_mono_18, UI_COLOR_INK_2, PRIM_ALIGN_RIGHT);
}

int screen_main_redraw_uncert(int force)
{
    static char s_prev[48];
    char b[48];
    uncert_text(b, sizeof b);
    if (!force && strncmp(s_prev, b, sizeof s_prev) == 0) return 0;
    strncpy(s_prev, b, sizeof s_prev - 1); s_prev[sizeof s_prev - 1] = '\0';

    /* ⚠️ Cisti se JEN pravy box, ne cely titulni radek — vlevo lezi titulek
     * („FREKVENCE A · GATE …"), ktery tahle cesta nekresli. */
    blit_bg_region((prim_rect_t){SCR_MAIN_UNC_X, (int16_t)(SCR_MAIN_TITLE_Y - 18),
                                 SCR_MAIN_UNC_W, 28});
    uncert_draw();
    return 1;
}

static void blit_bg_region(prim_rect_t r)
{
    const prim_pixel_t *src = bg_cache + (int)r.y * SCR_MAIN_BG_CACHE_W + r.x;
    prim_blit(r, src, SCR_MAIN_BG_CACHE_W * (int16_t)sizeof(prim_pixel_t));
}

/* Redraw only the title row (clears it from the bg cache first). */
void screen_main_redraw_title(void)
{
    blit_bg_region((prim_rect_t){0, (int16_t)(SCR_MAIN_TITLE_Y - 18),
                                 UI_DIM_SCREEN_W, 28});
    render_body_title();
}

/* Cas + datum z RTC (LSE, disciplinovany GPS UTC). Tika plynule 1×/s i pri
 * ztrate fixu; pred prvnim GPS syncem "--:--:--" / "no GPS". Prekresli JEN oblast
 * casu a JEN kdyz se zmeni sekunda nebo datum (zadny zbytecny redraw -> zadny "px sum"). */
int screen_main_redraw_time(uint32_t ms_since_boot)
{
    (void)ms_since_boot;
    static char     last_time[16] = "";
    static char     last_date[26] = "";   /* "YYYY-MM-DD UTC+14" (datum + label zony) */
    static uint8_t  last_icons = 0xFF;

    /* Cas + datum z RTC (LSE, disciplinovany GPS) -> tika plynule i pri ztrate
     * fixu. Dokud nebyl srovnan z GPS, ukazuje "--:--:--" / "no GPS". */
    char tb[16], db[16];
    rtc_time_date(tb, db);

    /* Mikro-ikona mute (preskrtnuty reproduktor) primo vlevo od casu. Holdover
     * ukazuje AMBER "HOLD" pilulka (render_header), UTC je na radku data -> zadna
     * kolize s pilulkami (drivejsi "UTC"/"H" u casu do HOLD pilulky narazely). */
    uint8_t icons = (uint8_t)(g_sound_muted ? 1u : 0u);

    /* Radek data nese i label zony ("UTC+2") -> klic je SLOZENY retezec, aby se
     * prekreslil i pri zmene zony v Nastaveni beze zmeny samotneho data. */
    char dl[26]; snprintf(dl, sizeof dl, "%s %s", db, (const char *)g_tz_label);
    int tchg = (strcmp(tb, last_time) != 0);
    int dchg = (strcmp(dl, last_date) != 0);
    int ichg = (icons != last_icons);
    if (!tchg && !dchg && !ichg) return 0;
    strncpy(last_time, tb, sizeof last_time - 1); last_time[sizeof last_time - 1] = '\0';
    strncpy(last_date, dl, sizeof last_date - 1); last_date[sizeof last_date - 1] = '\0';
    last_icons = icons;
    strncpy(s_time_buf, tb, sizeof s_time_buf - 1); s_time_buf[sizeof s_time_buf - 1] = '\0';

    int16_t time_x = UI_DIM_SCREEN_W - SCR_MAIN_CLOCK_MARGIN;
    if (tchg || ichg) {   /* cas: baseline 23, glyf y 1..34 (datum @46 se nedotkne) */
        int16_t tw = prim_text_width(s_time_buf, &ui_font_mono_25);
        blit_bg_region((prim_rect_t){(int16_t)(time_x - tw - 26), 1, (int16_t)(tw + 32), 33});
        prim_draw_text((prim_point_t){time_x, 23}, s_time_buf, &ui_font_mono_25,
                       UI_COLOR_INK, PRIM_ALIGN_RIGHT);
        if (icons & 1u)   /* mute: preskrtnuty reproduktor tesne vlevo od casu */
            ui_icon_speaker_muted((prim_point_t){(int16_t)(time_x - tw - 22), 4}, 18, UI_COLOR_BAD);
    }
    if (dchg) {   /* datum + label zony (baseline 46, vpravo dole — mimo pilulky).
                   * Clear FIXNI sirkou (150 px > nejdelsi "YYYY-MM-DD UTC+14"):
                   * pri zkraceni labelu (UTC+14 -> UTC) by clear dle nove sirky
                   * nechal zbytky stareho delsiho textu. */
        blit_bg_region((prim_rect_t){(int16_t)(time_x - 150), 35, 156, 18});
        prim_draw_text((prim_point_t){time_x, 46}, dl, &ui_font_sans_14,
                       UI_COLOR_INK_3, PRIM_ALIGN_RIGHT);
    }
    return 1;
}

/* Dvouradkovy blok vytizeni CPU v headeru (mezi CAL pilulkou a hodinami, x 592..642):
 * CM7 (real, g_rtos_cpu_pct) NAHORE, CM4 DOLE — oboji nejmensim fontem (mono_14).
 * CM4 % (od 2026-08-14): CM4 meri VLASTNI idle-based zatez pres DWT (main.c),
 * publikuje ji v IPC heartbeatu (cm4_cpu_pct), CM7 ji cte (g_cm4_cpu_pct) ->
 * "CM4:xx%" kdyz zive / "CM4:--" (D2 ready, IPC ticho) / "CM4:off" (nenabehl). CM4 dnes
 * dela skoro nic -> typicky "4:0%"; s ETH/SCPI naskoci realna zatez sama.
 * ⚠️ CM4 mereni se projevi az po FLASHI bank2 aktualnim CM4 buildem. Zive z
 * tick_clock (change-detect na CM7 % i CM4 %). force=1 = plny render. */
#define CPU_HDR_R 642      /* pravy okraj bloku = tesne pred zonou hodin (datum od x=644) */
static uint32_t s_cpu_shown = 999;
static uint8_t  s_cm4_shown = 255;
static uint8_t  s_cm4_pct_shown = 255;   /* posledni vykreslene CM4 % (change-detect) */
static int8_t   s_cpu_reps;              /* #88: do kolika bufferu uz tenhle udaj dosel */
/* Stav CM4 pro spodni radek: 0 = D2 ready ale IPC ticho ("CM4:--"), 1 = heartbeat
 * roste, CM4 mluvi pres IPC ("CM4:xx%"), 2 = nenabehl ("CM4:off"). */
static uint8_t cm4_state(void)
{
    if (g_cm4_absent) return 2;
    return g_cm4_alive ? 1u : 0u;
}
int screen_main_redraw_cpu(int force)
{
    uint32_t c7 = g_rtos_cpu_pct; if (c7 > 99) c7 = 99;
    uint8_t  c4st = cm4_state();
    uint32_t c4p = g_cm4_cpu_pct; if (c4p > 99) c4p = 99;
    /* #88: pouhe „hodnota se nezmenila -> return 0" by novy udaj nechalo jen
     * v tom bufferu, do ktereho se prave kreslilo. `force` (plny render) je
     * take jedno vykresleni, takze i tam se pocitadlo nastavi na 1. */
    int same = (c7 == s_cpu_shown && c4st == s_cm4_shown && (uint8_t)c4p == s_cm4_pct_shown);
    if (!force && gate_same(&s_cpu_reps, same)) return 0;
    if (force) s_cpu_reps = 1;                 /* plny render = jedno vykresleni */
    s_cpu_shown = c7; s_cm4_shown = c4st; s_cm4_pct_shown = (uint8_t)c4p;
    blit_bg_region((prim_rect_t){582, 1, 61, 53});      /* podklad headeru pod blokem (konci na 643 < 644) */
    char l[12];
    prim_color_t col = (c7 < 70) ? UI_COLOR_OK : (c7 < 90) ? UI_COLOR_WARN : UI_COLOR_BAD;
    snprintf(l, sizeof l, "CM7:%lu%%", (unsigned long)c7);
    prim_draw_text((prim_point_t){CPU_HDR_R, 22}, l, &ui_font_mono_14, col, PRIM_ALIGN_RIGHT);
    /* CM4: "CM4:xx%" (barevne dle zateze, kdyz IPC ziva) / "CM4:--" (sede, D2 ready ale ticho)
     * / "CM4:off" (cervene, nenabehl). CM4 dnes dela skoro nic -> typicky "4:0%". */
    char l4[12]; prim_color_t col4;
    if (c4st == 1) {
        snprintf(l4, sizeof l4, "CM4:%lu%%", (unsigned long)c4p);
        col4 = (c4p < 70) ? UI_COLOR_OK : (c4p < 90) ? UI_COLOR_WARN : UI_COLOR_BAD;
    } else {
        snprintf(l4, sizeof l4, "%s", (c4st == 2) ? "CM4:off" : "CM4:--");
        col4 = (c4st == 2) ? UI_COLOR_BAD : UI_COLOR_INK_4;
    }
    prim_draw_text((prim_point_t){CPU_HDR_R, 45}, l4, &ui_font_mono_14, col4, PRIM_ALIGN_RIGHT);
    return 1;
}

/* Partial redraw horni listy z GPS: blitne header strip z bg cache a prekresli
 * pilulky (GNSS lock + pocet druzic) + cas/datum. Volat jen pri zmene GPS stavu
 * (sat/fix) — render_header cte gps_get() sam. */
int screen_main_redraw_header(void)
{
    blit_bg_region((prim_rect_t){0, 0, UI_DIM_SCREEN_W, UI_DIM_HEADER_H});
    render_header();
    return 1;
}

/* Efekt FX_SYS_XFADE: po zmene urovne SYS pilulky (render_header nastavil
 * s_sys_mix=0) plynule prolne jeji barvu behem ~7 tiku. Prekresluje JEN pilulku
 * na miste — rect je uz usazeny plnym render_header, sirka se nemeni (stejny
 * text), takze sousedni pilulky se netykaji. ~20 Hz z tick_anim_main. Vrati 1
 * pokud kreslil (flip odlozen na flush). */
int screen_main_tick_sys_xfade(void)
{
    if (s_sys_pill_rect.w == 0) { s_sys_mix = 1.0f; return 0; }  /* pilulka pretekla (neviditelna) */
    /* 🔴 #88: drive `if (s_sys_mix >= 1.0f) return 0;` HNED tady — posledni
     * snimek prolnuti (mix == 1,0) se tim nakreslil PRESNE JEDNOU a ve zbylych
     * dvou bufferech zustala mezilehla barva pilulky natrvalo -> pri kazdem
     * flipu probliknuti. Usazeny stav se ted jeste dokresli do vsech bufferu
     * a teprve pak se zacne preskakovat. */
    int settled = (s_sys_mix >= 1.0f);
    if (gate_same(&s_sys_reps, settled)) return 0;
    if (!settled) {
        s_sys_mix += SYS_XFADE_STEP;
        if (s_sys_mix > 1.0f) s_sys_mix = 1.0f;
    }
    blit_bg_region(s_sys_pill_rect);               /* podklad headeru pod pilulkou */
    ui_pill_t p; sys_pill_setup(&p, s_sys_pill_rect.y);
    p.x = s_sys_pill_rect.x;
    ui_pill_render(&p);
    return 1;
}

/* Incremental prekresleni signal bargrafu (animace ~10x/s, dBm krok 1): chrome/
 * pozadi/label/stopa jsou staticke z render_main; prekresli jen segmenty zmenene
 * od minula + value text (dBm s 1 des. mistem). Misto ~20 fillu jen rozdil. Vrati 1. */
int screen_main_redraw_signal(int16_t pct, int32_t dbm10)
{
    if (s_signal_rect.w == 0) return 0;
    int16_t old = s_signal_pct;       /* hodnota aktualne na obrazovce */
    s_signal_pct = pct;
    ui_card_t card = {.rect = s_signal_rect};
    prim_rect_t inner = ui_card_inner_rect(&card);
    int drew = 0;

    /* Value text (dBm z AD8307): prekresli jen pri zmene o >=0.1 dB (sum ADS
     * necha text v klidu; bar ma vlastni 1% granularitu). */
    if (s_signal_dbm10 <= -100000 || dbm10 != s_signal_dbm10) {
        s_signal_dbm10 = dbm10;
        char val[24];
        fmt_dbm(val, sizeof val, dbm10);
        /* siroky clear box (122 px) — pokryva i nejdelsi variantu textu */
        prim_fill_rect((prim_rect_t){(int16_t)(inner.x + inner.w - 120), (int16_t)(inner.y - 2),
                                     122, 20}, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
        ui_bargraph_value(&inner, val, UI_COLOR_OK);
        drew = 1;
    }

    /* Segmenty: jen rozdil old -> pct (rozsvit/zhasni). */
    if (ui_bargraph_update(&inner, old, pct) > 0) drew = 1;
    return drew;
}

/* Krok zdroje BEZ kresleni — voláno mimo hlavni obrazovku (jine okno /
 * screensaver), aby statistika (ring + ADEV pyramida) rostla 24/7 a Allan
 * dosahl dlouhych tau. Aktualizuje s_freq_n z realneho mereni (nebo SIM fallback).
 * Kresli se az zase na main. */
void screen_main_freq_sim_step(void)
{
    freq_advance();
}

/* Aktualni zobrazovany kmitocet v Hz (double). s_freq_n je v LSB = 10^-frac Hz
 * -> Hz = s_freq_n / 10^frac. Zdroj pro Math/limity (#43/#44), Allan, drift.
 * Realny FPGA kmitocet (nebo emulator), pri fallbacku simulace (viz freq_advance). */
double screen_main_freq_hz(void)
{
    if (!s_num_ready) return 0.0;
    return (double)s_freq_n / (double)pow10_u64(s_freq_frac);
}

/* Vezme aktualni hodnotu ze zdroje (`freq_advance`: realne mereni / SIM fallback),
 * prepise cislice a prekresli cislo — PER-SEGMENT DIRTY: meni se hlavne nizke
 * cislice, takze staci prekreslit OCAS od prvni zmenene skupiny doprava; stabilni
 * vyssi cislice (cela cast) se neprekresluji. Obraz je pixel-identicky s full
 * redrawem, ale za zlomek zateze (typicky 2-4 mono_75 glyfy misto vsech).
 * Volat ~20x/s z hlavni obrazovky. @return 1 = kreslilo se (volajici flipne). */
int screen_main_redraw_freq(void)
{
    if (!s_num_ready) return 0;
    freq_advance();

    /* Zmena formatu (jina magnituda) NEBO prepnuti REAL<->SIM (marker) -> per-segment
     * dirty cesta nestaci, nutny PLNY redraw zony.
     * ⚠️ Cislice i shadow se MUSI naplnit i tady: pri prepnuti REAL<->SIM se format
     * nemeni (num_build_for se nevola), takze bez toho by se vykreslila jeste STARA
     * hodnota a spravna by naskocila az o snimek pozdeji. */
    if (s_freq_fmt_changed) {
        s_freq_fmt_changed = 0;
        freq_fill_segments();
        for (int i = 0; i < s_num.segment_count; i++) strcpy(s_num_prev[i], s_num_buf[i]);
        screen_main_redraw_freq_area();
        return 1;
    }

    freq_fill_segments();

    int from = -1;                                  /* prvni zmenena skupina cislic */
    for (int i = 0; i < s_num.segment_count; i++)
        if (strcmp(s_num_buf[i], s_num_prev[i]) != 0) { from = i; break; }
    if (from < 0) return 0;                          /* nic se nezmenilo -> neflipovat */
    /* Podtrzeni posledni duveryhodne cislice je glow cara sirsi nez cislice (sahá o ~6 px na obe strany) a jde
     * pres prim_internal_blend_px, tedy mimo dirty rect. Clear zacina na x0-2, takze by useknul zari predchoziho
     * segmentu a pri zmene podtrzene cislice by se zare vlevo pricitala snimek po snimku. Proto se vzdy
     * prekresli i predchozi segment (jedna cislice navic na snimek). */
    if (from > 0) from--;

    int16_t x0 = s_seg_x[from];                      /* cachovana geometrie (num_build) */
    /* Obnov pozadi od x0 doprava (po pravy okraj cisla vc. jednotky) a prekresli
     * jen ocas. x0-2 zasahne max okraj predchoziho separatoru, jehoz inkoust je
     * uprostred advance -> bez rezidua. */
    /* vyska 88 (ne 92): konci nad horni hranou pravych karet (offset/σ) -> jejich
     * okraj uz neproblikava pri 20Hz prekreslovani kmitoctu. */
    blit_bg_region((prim_rect_t){ (int16_t)(x0 - 2), s_num_top,
                                  (int16_t)(s_num_left + s_num_w - x0 + 8), 88 });
    prim_set_glyph_accel(1);                 /* HW glyfy jen pro mereny kmitocet */
    ui_big_number_render_tail(&s_num, (int16_t)from);
    prim_set_glyph_accel(0);
    for (int i = from; i < s_num.segment_count; i++) strcpy(s_num_prev[i], s_num_buf[i]);
    return 1;
}

/* Spolecne jadro plneho prekresleni zony kmitoctu: cisti PODANOU oblast,
 * kresli podbarveni STOP, pak cislo (HW glyfy jen kdyz `glyph_accel`).
 * `area` musi pokryt VESKERY aktualne zobrazovany obsah (stary i novy) —
 * volajici za to odpovida (viz komentare u obou volajicich nize). */
static void redraw_freq_area_ex(prim_rect_t area, int glyph_accel)
{
    if (!s_num_ready) return;
    blit_bg_region(area);
    freq_tint_if_stopped();
    if (glyph_accel) prim_set_glyph_accel(1);
    ui_big_number_render(&s_num);
    if (glyph_accel) prim_set_glyph_accel(0);
    /* #1: SIM marker — headline žene simulace (žádné platné měření z FPGA/emulátoru).
     * Emulovaná data (fpgasim) jdou reálnou cestou (g_freq_valid=1) -> BEZ markeru. */
    if (s_freq_is_sim) {
        prim_rect_t fa = freq_area();
        prim_draw_text((prim_point_t){(int16_t)(fa.x + 2), (int16_t)(fa.y + 14)},
                       "SIM", &ui_font_mono_16, UI_COLOR_WARN, PRIM_ALIGN_LEFT);
    }
    /* v0.40.9: rezim cislic „podle rozliseni citace“ (UART `digits counter`) -> maly popisek „RES“ vlevo nahore, aby bylo videt,
     * ze ztlumene cislice nepocita σy zdroje ani reference. Kresli se spolu s plnym prekreslenim zony (jako SIM); prepnuti rezimu
     * ho vynuti (`s_disp_recalc`). Pod SIM markerem, aby se nikdy neprekryly. */
    if (s_digits_res) {
        prim_rect_t fa = freq_area();
        prim_draw_text((prim_point_t){(int16_t)(fa.x + 2), (int16_t)(fa.y + 34)},
                       "RES", &ui_font_mono_16, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    }
    /* v0.44.5: rozsirena funkce bez platnych dat -- nuly nesmi vypadat jako zmerena hodnota (duvod je v titulnim radku).
     * Zmena platnosti vynuti prestavbu (fx_poll), takze se znacka kresli i maze plnym prekreslenim zony. */
    if (s_fx >= SM_FX_TI && !s_fxv.ok) {
        /* bez dat je cislo jedina nula uprostred -> popisek VLEVO od nej (uvnitr freq_clear_area, smaze ho plny redraw) */
        prim_rect_t fa = freq_area();
        prim_draw_text((prim_point_t){(int16_t)(fa.x - 12), (int16_t)(fa.y + 54)},
                       "BEZ DAT", &ui_font_mono_16, UI_COLOR_WARN, PRIM_ALIGN_RIGHT);
    }
}

/* Plne prekresleni zony kmitoctu vcetne podbarveni stavu (RUN = cisty gradient,
 * STOP = lehce cervene). Vola se PRI ZMENE FORMATU/MAGNITUDY (FREQ<->PERIOD,
 * jina magnituda, /4<->/16) — tam se meni podklad i sirka cisla. */
void screen_main_redraw_freq_area(void)
{
    /* 🔴 Cisti se CELA MOZNA zona cisla (`freq_clear_area`), ne jen aktualni
     * `freq_area()` a ne sjednoceni s "predchozi" zonou.
     *
     * PROC: cislo je VYCENTROVANE, takze pri zmene formatu (FREQ<->PERIOD, jina
     * magnituda, /4<->/16) se meni i jeho LEVY okraj — stara sirsi hodnota po
     * stranach precniva a partial redraw uz do te oblasti nikdy nesahne.
     *
     * ⚠️ Driv se to resilo sjednocenim s `static prim_rect_t s_prev_area`, jenze
     * ten se aktualizoval VYHRADNE tady. Cislo ale kresli i PLNY render
     * (`render_body_number` ze `screen_main_render`, tj. pri kazdem navratu na
     * hlavni obrazovku, zmene tematu, rozlozeni...) a ten svou geometrii nikam
     * nezapsal. Po bootu byl `s_prev_area` dokonce nulovy -> vetev `else`
     * vycistila jen NOVOU (uzsi) zonu a po stranach zustaly duchove stare.
     * Projev: „pri prepnuti FREQ/PERIODA nekde neco zbyde" — vzdy pri PRVNIM
     * prepnuti po plnem renderu, pak uz ne (od druheho prepnuti sjednoceni
     * nahodou vyslo). Nalezeno 2026-09-01.
     *
     * Sledovani „kdo naposled kreslil cislo" je zbytecne krehke: staci pevna
     * zona sirsi nez nejsirsi mozne cislo. Stoji jeden blit ~68 kB, ale bezi jen
     * pri ZMENE formatu / RUN-STOP, ne ve 20Hz smycce. */
    redraw_freq_area_ex(freq_clear_area(), 1);
}

/* Uzsi varianta pro CISTY RUN/STOP toggle (audit F-0140, 2026-09-21): geometrie
 * cisla se NEMENI (zadna zmena formatu/magnitudy, jen podbarveni), takze staci
 * PRESNA aktualni zona `freq_area()` misto "maximalni mozne" `freq_clear_area()`
 * — nehrozi "duchove" po stranach, protoze se sirka mezi starym a novym stavem
 * nemeni. DMA2D burst navic bezi bez HW glyph akcelerace (CPU rasterizace se
 * na sbernici rozprostre do vic mensich transakci misto jednoho velkeho
 * prenosu) — obe zmeny spolu meritelne snizuji podteceni FIFO LTDC pri
 * opakovanem RUN/STOP (zmereno: 52/1000 -> viz F-0140 pro presna cisla).
 * ⚠️ NIKDY nepouzivat tam, kde se muze zmenit sirka cisla — pak plati jen
 * `screen_main_redraw_freq_area()` s `freq_clear_area()`. */
void screen_main_redraw_freq_tint(void)
{
    redraw_freq_area_ex(freq_area(), 0);
}

/* FX_HEAD_GLOW (bloom za kmitoctem pri cerstvem mereni) ODSTRANEN 2026-07-26 na
 * prani uzivatele — vcetne ovladaciho tlacitka v okne EFEKTY. K dohledani v git
 * historii (screen_main_tick_head_glow / head_glow_render). */

/* Navzorkuje aktualni frakcni odchylku do statistiky (plochy ring + pyramida, ~1x/s). */
void screen_main_stats_sample(void)
{
    stats_sample();
}

/* ── τ0 ze skutecne delky oken (bod 6, 2026-09-26) ─────────────────────────────
 * Pyramida i vsechny popisky τ predpokladaji τ0 = 1 s. Vzorek je ale soucet oken
 * mereni za tik (F-0171) a jeho delka se da ZMERIT (Σ hradel). Normalne 4 × 0,25 s
 * = 1,000 s. Odchylky: (a) pod ~100 Hz se okno kazdeho mereni protahuje az o
 * periodu signalu, pod ~1 Hz je delsi nez 1 s; (b) 1Hz tik se opozduje o latenci
 * smycky UiTasku, takze obcas pobere o mereni vic (1,25 s). Tady se to jen MERI
 * a hlasi (okno ALLAN, UART `status full`) — osa τ se neprepocitava; poctivy
 * prepocet by chtel vzorkovat po POCTU mereni, ne po case (TODO #27).
 * Prumer a relativni kolisani = EMA (α = 1/16) delky a |odchylky| vzorku. */
/* (s_tau0_* jsou definovane u s_stats_ver — potrebuje je i reset) */

uint32_t screen_main_tau0(float *mean_s, float *spread)
{
    if (mean_s) *mean_s = s_tau0_mean;
    if (spread) *spread = s_tau0_dev;
    return s_tau0_n;
}

/* F-0171: realne mereni — vzorek je PRUMER vsech mereni za posledni tik
 * (`fpga_acc_take`), ne jedno 0,25s mereni. `tau_s` = soucet jejich oken. */
void screen_main_stats_sample_hz(double hz, double hz_pi, double hz_lam, double tau_s)
{
    stats_push(screen_main_frac_dev(hz), screen_main_frac_dev(hz_pi),
               (hz_lam > 0.0) ? screen_main_frac_dev(hz_lam) : 0.0, hz_lam > 0.0);
    if (tau_s > 0.0) {
        float t = (float)tau_s;
        if (s_tau0_n == 0u) { s_tau0_mean = t; s_tau0_dev = 0.0f; }
        else {
            s_tau0_mean += (t - s_tau0_mean) / 16.0f;
            s_tau0_dev  += (fabsf(t - s_tau0_mean) / s_tau0_mean - s_tau0_dev) / 16.0f;
        }
        s_tau0_n++;
    }
}

/* Zive prekresleni trend + offset/sigma (lehke; volat ~1x/s). Vrati 1. */
int screen_main_redraw_stats(void)
{
    if (s_trend_rect.w == 0) return 0;            /* jeste nebyl full render */
    blit_bg_region(s_trend_rect); render_card_trend(s_trend_rect);
    blit_bg_region(s_small_rect); draw_offset_sigma(s_small_rect);
    return 1;
}

/* Zive prekresleni Allan grafu (tezsi: grid + krivka; volat ~1x/s). Vrati 1. */
int screen_main_redraw_allan(void)
{
    if (s_allan_rect.w == 0) return 0;
    blit_bg_region(s_allan_rect); render_card_allan(s_allan_rect);
    return 1;
}

/* Prepinac lin/log Y osy histogramu (log zviditelni slabe biny/chvosty). */
static bool s_hist_logy = false;
bool screen_main_hist_logy(void)        { return s_hist_logy; }
bool screen_main_hist_detrend(void)     { return s_hist_detrend; }
void screen_main_hist_toggle_detrend(void) { s_hist_detrend = !s_hist_detrend; }
void screen_main_hist_toggle_logy(void) { s_hist_logy = !s_hist_logy; }

/* Vyska sloupce/krivky v px: linearni (count/peak) nebo log (log10(1+count)/log10(1+peak)). */
static int16_t hist_h(float count, int peak, int16_t H, bool logy)
{
    if (count <= 0.0f) return 0;
    float frac = logy ? (log10f(1.0f + count) / log10f(1.0f + (float)peak))
                      : (count / (float)peak);
    if (frac > 1.0f) frac = 1.0f;
    int16_t h = (int16_t)(frac * (float)H);
    return (h < 1) ? 1 : h;
}

/* k-ty nejmensi prvek (0-based) kvickselektem (Hoare); pole se PERMUTUJE. O(n) misto trideni — histogram ma az
 * HIST_N = 3600 vzorku a insertion sort by byl ~3 M presunu (desitky ms v UiTasku, ktery hlida watchdog). */
static float hist_qselect(float *a, int n, int k)
{
    int lo = 0, hi = n - 1;
    while (lo < hi) {
        float p = a[(lo + hi) / 2];
        int i = lo, j = hi;
        while (i <= j) {
            while (a[i] < p) i++;
            while (a[j] > p) j--;
            if (i <= j) { float t = a[i]; a[i] = a[j]; a[j] = t; i++; j--; }
        }
        if (k <= j) hi = j;
        else if (k >= i) lo = i;
        else break;
    }
    return a[k];
}
static float hist_median(float *a, int n)
{
    float hi_m = hist_qselect(a, n, n / 2);
    if (n & 1) return hi_m;
    return 0.5f * (hi_m + hist_qselect(a, n / 2, n / 2 - 1));   /* mensi polovina je po prvnim vyberu pod indexem n/2 */
}

/* Histogram distribuce frakcni odchylky y (poslednich <= HIST_N = 3600 vzorku po 1 s = az 1 h, vlastni ring
 * `s_hy`, ne 120s ring statistik). Rozsah = median ± 4σ (σ ROBUSTNI z MAD, aby ho jediny odlehly vzorek
 * nenafoukl); vzorky mimo rozsah se POCITAJI (overlay `mimo`), ne cpou do krajnich binu. Volitelne (tlacitko v patce
 * okna) se pred binovanim ODECTE LINEARNI TREND (sklon z nejmensich ctvercu; uroven zustava), takze sirka histogramu
 * je sum, ne drift; odecteny sklon se vypise (drift za hodinu). Mean (zelena) + median (amber) cara, Gaussova
 * referencni krivka (median, σ_MAD) a overlay N/mean/σ/median. Lin/log Y (screen_main_hist_toggle_logy).
 * Kresli do 'rect' a sam si ho vycisti -> lze volat pri kazdem novem vzorku (~1x/s, change-key v app_gpsdo). */
void screen_main_render_histogram(prim_rect_t rect)
{
    prim_fill_rect(rect, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);   /* clear + dirty-rect */

    int n = (int)((s_wf_n < (uint32_t)HIST_N) ? s_wf_n : (uint32_t)HIST_N);
    if (n < 4) {
        prim_draw_text((prim_point_t){(int16_t)(rect.x + rect.w / 2),
                                      (int16_t)(rect.y + rect.h / 2)},
                       "Waiting for data...", &ui_font_sans_18, UI_COLOR_INK_4, PRIM_ALIGN_CENTER);
        return;
    }
    const uint32_t g0 = s_wf_n - (uint32_t)n;          /* absolutni index nejstarsiho vzorku v ringu */

    /* Sklon (LS) a prumer. Hodnoty uz jsou RELATIVNI k prvnimu vzorku od resetu (`s_wf_ref`), takze float staci. */
    double sum = 0.0;
    for (int i = 0; i < n; i++) sum += (double)s_hy[(g0 + (uint32_t)i) % HIST_N];
    const double mean0 = sum / (double)n;
    double sxy = 0.0, sxx = 0.0;
    const double tc = 0.5 * (double)(n - 1);
    for (int i = 0; i < n; i++) {
        double t = (double)i - tc;
        sxy += t * ((double)s_hy[(g0 + (uint32_t)i) % HIST_N] - mean0);
        sxx += t * t;
    }
    const double slope = (sxx > 0.0) ? sxy / sxx : 0.0;            /* [y / vzorek] = y za sekundu */
    const double bdt = s_hist_detrend ? slope : 0.0;

    /* Odecteny trend -> scratch (kvickselekt ho permutuje). Pak median a MAD. */
    for (int i = 0; i < n; i++)
        s_hscr[i] = (float)((double)s_hy[(g0 + (uint32_t)i) % HIST_N] - bdt * ((double)i - tc));
    float median = hist_median(s_hscr, n);
    for (int i = 0; i < n; i++) {
        float d = (float)((double)s_hy[(g0 + (uint32_t)i) % HIST_N] - bdt * ((double)i - tc)) - median;
        s_hscr[i] = (d < 0.0f) ? -d : d;
    }
    float sd_r = 1.4826f * hist_median(s_hscr, n);                  /* robustni sigma z MAD */

    /* Klasicka vyberova sigma (n-1) a prumer odecteneho radu — to, co ukazuje overlay. */
    double s1 = 0.0;
    for (int i = 0; i < n; i++) s1 += (double)s_hy[(g0 + (uint32_t)i) % HIST_N] - bdt * ((double)i - tc);
    const double mean = s1 / (double)n;
    double var = 0.0;
    for (int i = 0; i < n; i++) {
        double d = ((double)s_hy[(g0 + (uint32_t)i) % HIST_N] - bdt * ((double)i - tc)) - mean;
        var += d * d;
    }
    const float sd = (n > 1) ? (float)sqrt(var / (double)(n - 1)) : 0.0f;   /* vyberova smerodatna odchylka (n-1) */
    float half = 4.0f * ((sd_r > 1e-18f) ? sd_r : sd);                     /* rozsah ±4σ okolo medianu */
    if (half < 1e-18f) half = 1e-18f;                                       /* degenerace (konstantni rada) -> vyhni se /0 */
    const float lo = median - half, span = 2.0f * half;

    #define HIST_BINS 40
    int bins[HIST_BINS] = {0};
    int out_lo = 0, out_hi = 0;
    for (int i = 0; i < n; i++) {
        float v = (float)((double)s_hy[(g0 + (uint32_t)i) % HIST_N] - bdt * ((double)i - tc));
        if (v < lo) { out_lo++; continue; }
        if (v >= lo + span) { out_hi++; continue; }
        int b = (int)((v - lo) / span * (float)HIST_BINS);
        if (b < 0) b = 0; else if (b >= HIST_BINS) b = HIST_BINS - 1;
        bins[b]++;
    }
    int peak = 1;
    for (int b = 0; b < HIST_BINS; b++) if (bins[b] > peak) peak = bins[b];
    bool logy = s_hist_logy;

    /* plot area: leva rezerva na peak-count, dolni na y-popisky.
     * U21 (revize UI 2026-11-26): horni rezerva 26 -> 62 px, aby tri radky prekryvu (N/x/s, med, mimo/trend na
     * rect.y + 16/36/54) lezely NAD sloupci -- drive vysoke sloupce prekryvaly text "mimo 3/0". */
    prim_rect_t in = {(int16_t)(rect.x + 34), (int16_t)(rect.y + 62),
                      (int16_t)(rect.w - 42), (int16_t)(rect.h - 84)};

    prim_draw_line((prim_point_t){in.x, (int16_t)(in.y + in.h)},          /* baseline */
                   (prim_point_t){(int16_t)(in.x + in.w), (int16_t)(in.y + in.h)}, 1, UI_COLOR_LINE);
    char cb[16]; snprintf(cb, sizeof cb, "%d%s", peak, logy ? " log" : "");
    prim_draw_text((prim_point_t){(int16_t)(in.x - 6), (int16_t)(in.y + 6)}, cb,
                   &ui_font_mono_14, UI_COLOR_INK_4, PRIM_ALIGN_RIGHT);

    int16_t bw = (int16_t)(in.w / HIST_BINS); if (bw < 2) bw = 2;
    for (int b = 0; b < HIST_BINS; b++) {
        if (bins[b] == 0) continue;
        int16_t h = hist_h((float)bins[b], peak, in.h, logy);
        int16_t bx = (int16_t)(in.x + b * bw);
        prim_fill_rect((prim_rect_t){bx, (int16_t)(in.y + in.h - h),
                                     (int16_t)(bw - 1), h}, UI_COLOR_ACC, PRIM_BLEND_OVER);
    }
    const int16_t plot_w = (int16_t)(bw * HIST_BINS);                      /* sirka skutecne nakreslenych binu */

    /* Gaussova referencni krivka: ocekavane cetnosti N*binW*pdf(v) pri normalnim rozdeleni (median, σ_MAD) ->
     * porovnani tvaru jadra (pretazeni / tezke chvosty vidi sloupce mimo krivku a citac `mimo`). */
    const float sg = (sd_r > 1e-18f) ? sd_r : sd;
    if (sg > 1e-18f) {
        const float binW = span / (float)HIST_BINS;
        const float kk = (float)n * binW / (sg * 2.5066283f);     /* N*binW/(σ*sqrt(2π)) */
        int16_t py_prev = 0, have_prev = 0;
        for (int px = 0; px <= plot_w; px += 3) {
            float v = lo + (float)px / (float)plot_w * span;
            float z = (v - median) / sg;
            int16_t hy = hist_h(kk * expf(-0.5f * z * z), peak, in.h, logy);
            int16_t py = (int16_t)(in.y + in.h - hy);
            int16_t cx = (int16_t)(in.x + px);
            if (have_prev)
                prim_draw_line((prim_point_t){(int16_t)(cx - 3), py_prev},
                               (prim_point_t){cx, py}, 1, UI_COLOR_INK_2);
            py_prev = py; have_prev = 1;
        }
    }

    /* mean (zelena) + median (amber) svisle cary — jen kdyz lezi v rozsahu */
    float mean_f = (float)mean;
    if (mean_f >= lo && mean_f <= lo + span) {
        int16_t mpx = (int16_t)(in.x + (int16_t)((mean_f - lo) / span * (float)plot_w));
        prim_draw_line((prim_point_t){mpx, in.y}, (prim_point_t){mpx, (int16_t)(in.y + in.h)}, 1, UI_COLOR_OK);
    }
    int16_t dpx = (int16_t)(in.x + (int16_t)((median - lo) / span * (float)plot_w));
    prim_draw_line((prim_point_t){dpx, in.y}, (prim_point_t){dpx, (int16_t)(in.y + in.h)}, 1, UI_COLOR_WARN);

    /* X popisky: meze rozsahu (median ± 4σ) v ABSOLUTNI frac notaci (`s_wf_ref` se pricte zpet) */
    char lb[24], rb[24];
    fmt_frac(lb, sizeof lb, (float)((double)lo + s_wf_ref), 1);
    fmt_frac(rb, sizeof rb, (float)((double)(lo + span) + s_wf_ref), 1);
    prim_draw_text((prim_point_t){in.x, (int16_t)(in.y + in.h + 16)}, lb,
                   &ui_font_mono_14, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
    prim_draw_text((prim_point_t){(int16_t)(in.x + in.w), (int16_t)(in.y + in.h + 16)}, rb,
                   &ui_font_mono_14, UI_COLOR_INK_4, PRIM_ALIGN_RIGHT);

    /* overlay: N/mean/sigma (radek 1) + median (radek 2, amber) + mimo/trend (radek 3) */
    char ov[80], mb[24], sb[24];
    fmt_frac(mb, sizeof mb, (float)(mean + s_wf_ref), 1);
    fmt_frac(sb, sizeof sb, sd, 0);
    snprintf(ov, sizeof ov, "N=%d  x=%s  s=%s", n, mb, sb);
    prim_draw_text((prim_point_t){(int16_t)(rect.x + rect.w), (int16_t)(rect.y + 16)}, ov,
                   &ui_font_mono_18, UI_COLOR_INK_2, PRIM_ALIGN_RIGHT);
    char db[28]; fmt_frac(mb, sizeof mb, (float)((double)median + s_wf_ref), 1);
    snprintf(db, sizeof db, "med=%s", mb);
    prim_draw_text((prim_point_t){(int16_t)(rect.x + rect.w), (int16_t)(rect.y + 36)}, db,
                   &ui_font_mono_14, UI_COLOR_WARN, PRIM_ALIGN_RIGHT);
    char tb[24]; fmt_frac(tb, sizeof tb, (float)(slope * 3600.0), 1);       /* sklon za hodinu */
    char tr[96];
    snprintf(tr, sizeof tr, "mimo %d/%d  trend %s/h%s", out_lo, out_hi, tb, s_hist_detrend ? " odečten" : "");
    prim_draw_text((prim_point_t){(int16_t)(rect.x + rect.w), (int16_t)(rect.y + 54)}, tr,
                   &ui_font_mono_14, UI_COLOR_INK_3, PRIM_ALIGN_RIGHT);
    #undef HIST_BINS
}

/* σy(τ) tabulka: Allanova deviace pro dekadova τ (1..10k s). τ=1s z kratkeho ringu
 * (stats_adev), delsi z decimacni pyramidy (adev_stage). "--" dokud neni dost dat.
 * Kresli do 'rect' + sam vycisti -> volatelne 2x/s vedle histogramu. */
void screen_main_render_stats_table(prim_rect_t rect)
{
    prim_fill_rect(rect, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    /* Baseline uvnitr cisteneho rectu — jinak by AA hrany nad rectem pri 2x/s
     * refreshi postupne tuhly (kresli se mimo clear oblast). sans_18 (TODO
     * #11(2b), bylo sans_16): skutecny oy velkych pismen je 14 (ne nominalni
     * ascent 18), takze pri baseline=rect.y+18 zustava 4 px rezervy nahore. */
    prim_draw_text((prim_point_t){rect.x, (int16_t)(rect.y + 18)},
                   s_allan_raw ? "σy(τ)  RAW" : (s_allan_win ? "σy(τ)  okno" : "σy(τ)  Allan"),
                   &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    {   /* pocet vyrazenych izolovanych odlehlych vzorku (filtr 7 MAD), viz blok HAMP vyse */
        char ob[16];
        if (!g_adev_hampel_en) snprintf(ob, sizeof ob, "filtr VYP");
        else if (s_hamp.out > 999u) snprintf(ob, sizeof ob, "vyr.>999");
        else snprintf(ob, sizeof ob, "vyr. %u", (unsigned)s_hamp.out);
        prim_draw_text((prim_point_t){(int16_t)(rect.x + rect.w), (int16_t)(rect.y + 18)}, ob, &ui_font_mono_14,
                       (g_adev_hampel_en && s_hamp.out) ? UI_COLOR_WARN : UI_COLOR_INK_4, PRIM_ALIGN_RIGHT);
    }
    static const char *TL[5] = {"1 s", "10 s", "100 s", "1 ks", "10 ks"};
    int16_t ry = (int16_t)(rect.y + 46);
    for (int i = 0; i < 5; i++) {
        float a = (i == 0) ? stats_adev(1) : adev_stage(i, 1);
        char vb[24];
        if (a > 0.0f) fmt_frac(vb, sizeof vb, a, 0);
        else { vb[0] = vb[1] = '-'; vb[2] = '\0'; }
        int16_t ty = (int16_t)(ry + i * 30);
        /* #27: pri τ0 != 1 s popisek se skutecnym τ = 10^i·τ0 (hodnota je z tehoz
         * radku pyramidy, jen popisek ji rika pravdive). */
        char tl[16];
        float t0 = tau0_scale();
        if (fabsf(t0 - 1.0f) > 0.005f) fmt_tau_lbl(tl, sizeof tl, t0 * (float)pow10i(i));
        else snprintf(tl, sizeof tl, "%s", TL[i]);
        prim_draw_text((prim_point_t){rect.x, ty}, tl,
                       &ui_font_mono_14, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){(int16_t)(rect.x + rect.w), ty}, vb,
                       &ui_font_mono_14, (a > 0.0f) ? UI_COLOR_INK_2 : UI_COLOR_INK_4,
                       PRIM_ALIGN_RIGHT);
    }
    /* Bod 4: prevladajici typ sumu (tytez prahy jako web). Jen kdyz se vejde
     * do vysky rectu (tabulka ma 5 radku po 30 px od rect.y + 46). */
    int16_t ny = (int16_t)(ry + 5 * 30 + 4);
    char nb[20], sb[16];
    if (ny + 26 <= rect.y + rect.h && noise_desc(nb, sizeof nb, sb, sizeof sb)) {
        prim_draw_text((prim_point_t){rect.x, ny}, "sum", &ui_font_mono_14, UI_COLOR_INK_3,
                       PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){(int16_t)(rect.x + rect.w), ny}, nb, &ui_font_mono_14,
                       UI_COLOR_INK_2, PRIM_ALIGN_RIGHT);
        prim_draw_text((prim_point_t){(int16_t)(rect.x + rect.w), (int16_t)(ny + 22)}, sb,
                       &ui_font_mono_14, UI_COLOR_INK_4, PRIM_ALIGN_RIGHT);
    }
}

/* ── Mereni pod vlastni podlahou (pohled A×B okna ALLAN, STATUS #460) ──────────
 * Graf log-log: ADEV A (carkovane) a krizova odchylka A×B z `xcov_app_point` (plna, svislice = 1 sigma);
 * trojuhelnik = jen horni mez (kovariance neprukazna). Tabulka: tau, A×B a zisk proti ADEV A. */
void screen_main_render_xcov_big(prim_rect_t rect)
{
    prim_fill_rect(rect, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    static xcov_point_t p[XCOV_LEVELS];             /* static: jen UiTask */
    int np = 0;
    for (uint32_t k = 0; k < XCOV_LEVELS; k++) if (xcov_app_point(k, &p[np])) np++;
    prim_rect_t in = {(int16_t)(rect.x + 58), (int16_t)(rect.y + 12), (int16_t)(rect.w - 68), (int16_t)(rect.h - 46)};
    uint32_t w, g, gl, rs, df; double f0, gs;
    xcov_app_info(&w, &g, &gl, &rs, &df, &f0, &gs);
    if (np < 2) {
        const char *msg = (w < 16u && df > 8u) ? "A a B nemají stejný signál" : "Sbírá se... (stejný signál do A i B)";
        prim_draw_text((prim_point_t){(int16_t)(in.x + in.w / 2), (int16_t)(in.y + in.h / 2 + 5)},
                       msg, &ui_font_sans_16, UI_COLOR_INK_4, PRIM_ALIGN_CENTER);
        return;
    }
    float vmin = 1e30f, vmax = 1e-30f;
    for (int i = 0; i < np; i++) {
        const float a = (float)p[i].adev_a, x = (float)p[i].xdev;
        if (a > vmax) vmax = a;
        if (x > vmax) vmax = x;
        if (x > 0.0f && x < vmin) vmin = x;
        if (a > 0.0f && a < vmin) vmin = a;
    }
    const int ymin = (int)floorf(log10f(vmin));
    int dec = (int)ceilf(log10f(vmax)) - ymin;
    if (dec < 2) dec = 2;
    if (dec > 6) dec = 6;
    for (int j = 0; j <= dec; j++) {
        const int16_t y = (int16_t)(in.y + (int32_t)j * in.h / dec);
        prim_draw_line((prim_point_t){in.x, y}, (prim_point_t){(int16_t)(in.x + in.w), y}, 1, plot_grid_color());
        char ylb[12]; allan_ylabel(ylb, sizeof ylb, ymin + dec - j);
        prim_draw_text((prim_point_t){(int16_t)(in.x - 6), (int16_t)(y + 5)}, ylb, &ui_font_mono_16, UI_COLOR_INK_3, PRIM_ALIGN_RIGHT);
    }
    const float lmin = log10f((float)p[0].tau_s), lmax = log10f((float)p[np - 1].tau_s);
    const float xsp = (lmax - lmin > 1e-6f) ? (lmax - lmin) : 1.0f;
    for (int e = (int)ceilf(lmin); e <= (int)floorf(lmax); e++) {
        const int16_t x = (int16_t)(in.x + ((float)e - lmin) / xsp * in.w);
        prim_draw_line((prim_point_t){x, in.y}, (prim_point_t){x, (int16_t)(in.y + in.h)}, 1, plot_grid_color());
        char dl[12]; long v = 1;
        for (int j = 0; j < (e < 0 ? -e : e); j++) v *= 10;
        if (e < 0) snprintf(dl, sizeof dl, "0,%s1", e == -2 ? "0" : "");
        else snprintf(dl, sizeof dl, "%ld", v);
        prim_draw_text((prim_point_t){x, (int16_t)(in.y + in.h + 18)}, dl, &ui_font_mono_16, UI_COLOR_INK_3, PRIM_ALIGN_CENTER);
    }
    prim_point_t pa0 = {0, 0}, px0 = {0, 0};
    int have_x = 0;
    for (int i = 0; i < np; i++) {
        const int16_t x = (int16_t)(in.x + (log10f((float)p[i].tau_s) - lmin) / xsp * in.w);
        const prim_point_t pa = {x, allan_y(in, log10f((float)p[i].adev_a), ymin, dec)};
        const prim_point_t px = {x, allan_y(in, log10f((float)p[i].xdev), ymin, dec)};
        if (i) prim_draw_line_dashed(pa0, pa, 1, UI_COLOR_INK_3, 5, 4);
        if (!p[i].upper) {
            const float lo = (float)(p[i].xdev - p[i].err), hi = (float)(p[i].xdev + p[i].err);
            prim_draw_line((prim_point_t){x, allan_y(in, log10f(lo > 0.0f ? lo : (float)p[i].xdev * 0.5f), ymin, dec)},
                           (prim_point_t){x, allan_y(in, log10f(hi), ymin, dec)}, 2, UI_COLOR_ACC_SOFT);
            if (have_x) prim_draw_line(px0, px, 2, UI_COLOR_ACC);
            prim_fill_circle(px, 3, UI_COLOR_ACC);
            px0 = px; have_x = 1;
        } else {                                       /* horni mez: trojuhelnik hrotem dolu */
            const prim_color_t c = p[i].negative ? UI_COLOR_WARN : UI_COLOR_ACC;
            prim_draw_line((prim_point_t){(int16_t)(x - 5), (int16_t)(px.y - 7)}, (prim_point_t){(int16_t)(x + 5), (int16_t)(px.y - 7)}, 1, c);
            prim_draw_line((prim_point_t){(int16_t)(x - 5), (int16_t)(px.y - 7)}, px, 1, c);
            prim_draw_line((prim_point_t){(int16_t)(x + 5), (int16_t)(px.y - 7)}, px, 1, c);
            have_x = 0;                                /* pres mez se cara nevede */
        }
        pa0 = pa;
    }
    prim_draw_text((prim_point_t){(int16_t)(in.x + in.w - 4), (int16_t)(in.y + 14)},
                   "- - ADEV A    ● A×B    trojúhelník = jen mez", &ui_font_sans_14, UI_COLOR_INK_3, PRIM_ALIGN_RIGHT);
}

void screen_main_render_xcov_table(prim_rect_t rect)
{
    prim_fill_rect(rect, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);
    prim_draw_text((prim_point_t){rect.x, (int16_t)(rect.y + 18)}, "A×B  σ(τ)", &ui_font_sans_18, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
    prim_draw_text((prim_point_t){(int16_t)(rect.x + rect.w), (int16_t)(rect.y + 18)}, "zisk",
                   &ui_font_mono_14, UI_COLOR_INK_4, PRIM_ALIGN_RIGHT);
    int16_t ry = (int16_t)(rect.y + 46);
    for (uint32_t k = 0; k < 16u; k += 2u, ry = (int16_t)(ry + 22)) {   /* 0,25 s; 1; 4; 16; 64; 256; 1024; 4096 s */
        xcov_point_t p;
        char tl[16], v[16], vb[20], gb[12];
        if (!xcov_app_point(k, &p)) continue;
        fmt_tau_lbl(tl, sizeof tl, (float)p.tau_s);
        xcov_fmt(v, sizeof v, p.xdev);
        snprintf(vb, sizeof vb, "%s%s", p.upper ? (p.negative ? "!<" : "<") : "", v);
        const unsigned g = p.xdev > 0.0 ? (unsigned)(p.adev_a / p.xdev + 0.5) : 0u;
        snprintf(gb, sizeof gb, "%ux", g > 999u ? 999u : g);
        prim_draw_text((prim_point_t){rect.x, ry}, tl, &ui_font_mono_14, UI_COLOR_INK_3, PRIM_ALIGN_LEFT);
        prim_draw_text((prim_point_t){(int16_t)(rect.x + 140), ry}, vb, &ui_font_mono_14,
                       p.negative ? UI_COLOR_WARN : (p.upper ? UI_COLOR_INK_3 : UI_COLOR_INK_2), PRIM_ALIGN_RIGHT);
        prim_draw_text((prim_point_t){(int16_t)(rect.x + rect.w), ry}, gb, &ui_font_mono_14, UI_COLOR_INK_4, PRIM_ALIGN_RIGHT);
    }
}

/* Fullscreen Allan graf (okno ALLAN, s_view=23): stejny renderer jako karta na
 * hlavni obrazovce (allan_plot), ale big=1 -> popisky mono_16 (na 4,3" citelne)
 * a vetsi rezervy. Sam si vycisti rect (REPLACE + dirty-rect) -> volatelne 2x/s;
 * osu "τ [s]" vysvetluje header karty v app_gpsdo (tady jen dekadova cisla). */
void screen_main_render_allan_big(prim_rect_t rect)
{
    prim_fill_rect(rect, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);   /* clear + dirty-rect */
    allan_plot(rect, 1);
}

/* Casove okno fullscreen trendu [s]. Prepinatelne tlacitky (presety 1 min..60 dni;
 * dlouha okna se kresli z decimacni pyramidy s_tr[], viz trend_feed). */
static int32_t s_trend_secs = 120;
void screen_main_trend_set_secs(int s) { if (s > 0) s_trend_secs = (int32_t)s; }
int  screen_main_trend_secs(void)      { return (int)s_trend_secs; }

/* Fullscreen trend: posledních s_trend_secs z decimacni pyramidy — vybere se
 * nejjemnejsi stage, ktery okno pokryje (tr_pick). Kdyz jeste nema dost dat
 * (vyssi stage se plni pomalu — napr. stage 8 az po 18 h behu), spadne se na
 * nejvyssi stage s aspon 2 vzorky, aby bylo VZDY videt neco misto "waiting".
 * Auto-scale s min/max popisky (fmt_frac), mrizka, overlay okno/krok/drift. */
void screen_main_render_trend_big(prim_rect_t rect)
{
    prim_fill_rect(rect, UI_COLOR_BG_CARD, PRIM_BLEND_REPLACE);

    /* 'ts', ne 'st' — 'st' je globalni UI stav (stejny duvod jako 'sg' u ADEV). */
    int ts = tr_pick(s_trend_secs);
    while (ts > 0 && s_tr[ts].count < 2) ts--;   /* fallback na to, co uz mame */
    int32_t res = tr_res(ts);
    int32_t want = s_trend_secs / res;           /* kolik vzorku okno potrebuje */
    if (want > TR_RING) want = TR_RING;
    int n = s_tr[ts].count;
    if ((int32_t)n > want) n = (int)want;

    if (n < 2) {
        prim_draw_text((prim_point_t){(int16_t)(rect.x + rect.w / 2),
                                      (int16_t)(rect.y + rect.h / 2)},
                       "Waiting for data...", &ui_font_sans_18, UI_COLOR_INK_4, PRIM_ALIGN_CENTER);
        return;
    }
    /* F-0179: krivka RELATIVNE k nejnovejsimu bodu (double), popisky pricitaji
     * `tref` zpet — absolutni y ve float by pri nizkem f splynulo. */
    double tref = tr_at(ts, 0);
    /* U17 (revize UI 2026-11-26): meze osy ROBUSTNE -- body dal nez 8 x (1,4826·MAD) od medianu se do mezi
     * nepocitaji a kresli se na okraji. Jediny vzorek hned po nulovani (y ~ 0 proti ustalenym 2·10⁻¹⁰) jinak
     * roztahl osu tak, ze cela krivka lezela u horni hrany a vlevo byla svisla cara. Bez rozptylu (MAD 0)
     * se nic nevyrazuje. */
    static float s_tv[TR_RING];
    for (int i = 0; i < n; i++) s_tv[i] = (float)(tr_at(ts, i) - tref);
    float lim_lo = -1e30f, lim_hi = 1e30f;
    if (n >= 8) {
        static float s_ts[TR_RING];
        for (int i = 0; i < n; i++) s_ts[i] = s_tv[i];
        for (int i = 1; i < n; i++) { float k = s_ts[i]; int j = i - 1; while (j >= 0 && s_ts[j] > k) { s_ts[j + 1] = s_ts[j]; j--; } s_ts[j + 1] = k; }
        const float med = s_ts[n / 2];
        for (int i = 0; i < n; i++) s_ts[i] = fabsf(s_tv[i] - med);
        for (int i = 1; i < n; i++) { float k = s_ts[i]; int j = i - 1; while (j >= 0 && s_ts[j] > k) { s_ts[j + 1] = s_ts[j]; j--; } s_ts[j + 1] = k; }
        const float mad = s_ts[n / 2] * 1.4826f;
        if (mad > 0.0f) { lim_lo = med - 8.0f * mad; lim_hi = med + 8.0f * mad; }
    }
    float mn = 1e30f, mx = -1e30f;
    int n_out = 0;
    for (int i = 0; i < n; i++) {
        const float v = s_tv[i];
        if (v < lim_lo || v > lim_hi) { n_out++; continue; }
        if (v < mn) mn = v;
        if (v > mx) mx = v;
    }
    if (mn > mx) { mn = 0.0f; mx = 0.0f; }
    float span = mx - mn;
    if (span < 1e-18f) span = 1e-18f;

    prim_rect_t in = {(int16_t)(rect.x + 8), (int16_t)(rect.y + 26),
                      (int16_t)(rect.w - 16), (int16_t)(rect.h - 52)};
    /* mrizka: 3 horizontaly (min/stred/max) */
    for (int j = 0; j <= 2; j++) {
        int16_t yy = (int16_t)(in.y + (int32_t)j * in.h / 2);
        prim_draw_line((prim_point_t){in.x, yy}, (prim_point_t){(int16_t)(in.x + in.w), yy},
                       1, plot_grid_color());
    }
    /* krivka: nejstarsi vlevo -> nejnovejsi vpravo */
    int16_t px_prev = 0, py_prev = 0;
    for (int i = 0; i < n; i++) {
        float v = s_tv[n - 1 - i];
        if (v < mn) v = mn;                          /* U17: vyrazene body na okraj */
        if (v > mx) v = mx;
        int16_t px = (int16_t)(in.x + (int32_t)i * in.w / (n - 1));
        int16_t py = (int16_t)(in.y + in.h - (int16_t)((v - mn) / span * (float)in.h));
        if (i) prim_draw_line((prim_point_t){px_prev, py_prev}, (prim_point_t){px, py},
                              2, UI_COLOR_ACC);
        px_prev = px; py_prev = py;
    }
    /* posledni bod zvyrazneny */
    prim_fill_circle((prim_point_t){px_prev, py_prev}, 4, UI_COLOR_ACC_SOFT);

    /* Y popisky: max nahore / min dole (frac notace) */
    char lb[24];
    fmt_frac(lb, sizeof lb, (float)((double)mx + tref), 1);
    prim_draw_text((prim_point_t){in.x, (int16_t)(in.y - 6)}, lb,
                   &ui_font_mono_14, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
    fmt_frac(lb, sizeof lb, (float)((double)mn + tref), 1);
    prim_draw_text((prim_point_t){in.x, (int16_t)(in.y + in.h + 16)}, lb,
                   &ui_font_mono_14, UI_COLOR_INK_4, PRIM_ALIGN_LEFT);
    /* overlay: okno + skutecne pokryty cas + krok decimace (vpravo nahore).
     * "pokryto" = n*res muze byt MENE nez okno, dokud stage nenasbira data. */
    char ov[96], fb2[24], dw[16], dr[16], dc[16];
    fmt_dur(dw, sizeof dw, s_trend_secs);
    fmt_dur(dr, sizeof dr, res);
    fmt_dur(dc, sizeof dc, (int32_t)n * res);
    if ((int32_t)n * res < s_trend_secs - res)      /* jeste se sbira -> ukaz oboji */
        snprintf(ov, sizeof ov, "okno %s · zatím %s · krok %s", dw, dc, dr);
    else
        snprintf(ov, sizeof ov, "okno %s · krok %s · N=%d", dw, dr, n);
    prim_draw_text((prim_point_t){(int16_t)(rect.x + rect.w - 6), (int16_t)(in.y - 6)}, ov,
                   &ui_font_mono_18, UI_COLOR_INK_2, PRIM_ALIGN_RIGHT);
    fmt_frac(fb2, sizeof fb2, stats_drift(), 1);
    if (n_out > 0) snprintf(ov, sizeof ov, "mimo osu %d  |  drift %s/min", n_out, fb2);   /* U17 */
    else           snprintf(ov, sizeof ov, "drift %s/min", fb2);
    prim_draw_text((prim_point_t){(int16_t)(rect.x + rect.w - 6), (int16_t)(in.y + in.h + 16)}, ov,
                   &ui_font_mono_14, UI_COLOR_INK_3, PRIM_ALIGN_RIGHT);
}

/* Redraw only one footer button (clears just its rect from the bg cache). */
void screen_main_redraw_button(int idx)
{
    if (idx < 0 || idx >= SCR_BTN_COUNT) return;
    prim_rect_t r = s_btn_rect[idx];
    blit_bg_region(r);
    const char *l, *v; ui_button_variant_t var;
    footer_button_def(idx, &l, &v, &var);
    ui_button_t b = {.rect = r, .variant = var, .label = l, .value = v};
    ui_button_render(&b);
}

/* ── Micro-flash tlacitka pri stisku (item 3) ────────────────────────────────
 * Kratky zvyrazneny obrys pres tlacitko (2-3 tiky ~20 Hz = ~120 ms), pak se
 * flash odstrani prekreslenim tlacitka (screen_main_redraw_button, ktery uz
 * dela blit_bg_region -> mark_dirty). Obrys je INSET (o 3 px mensi nez
 * tlacitko), takze lezi cely uvnitr dirty rectu, ktery uz zavolal volajici
 * (screen_main_redraw_button hned po zmacknuti) — zadny dalsi clear netreba
 * (viz CLAUDE.md: AA/stroke obsah musi byt uvnitr predchoziho REPLACE clearu). */
#define BTN_FLASH_FRAMES 3   /* 3 -> 2 (2026-08-15): pусobilo dlouze */
static int s_flash_idx    = -1;
static int s_flash_frames = 0;

void screen_main_button_flash_start(int idx)
{
    if (!g_anim_enabled) return;             /* globalni vypinac (okno Animace) -> zadny flash */
    if (idx < 0 || idx >= SCR_BTN_COUNT) return;
    prim_rect_t r = s_btn_rect[idx];
    prim_rect_t in = {(int16_t)(r.x + 3), (int16_t)(r.y + 3),
                      (int16_t)(r.w - 6), (int16_t)(r.h - 6)};
    prim_stroke_rect_rounded(in, 12, 2, UI_COLOR_ACC);
    s_flash_idx    = idx;
    s_flash_frames = BTN_FLASH_FRAMES;
}

int screen_main_button_flash_tick(void)
{
    if (s_flash_idx < 0) return 0;
    if (--s_flash_frames > 0) return 0;
    int idx = s_flash_idx;
    s_flash_idx = -1;
    screen_main_redraw_button(idx);   /* prekresleni tlacitka smaze flash obrys */
    return 1;
}

void screen_main_render(void)
{
    if (!cache_initialized) screen_main_init();
    prim_blit((prim_rect_t){0, 0, UI_DIM_SCREEN_W, UI_DIM_SCREEN_H},
              bg_cache, UI_DIM_SCREEN_W * sizeof(prim_pixel_t));
    render_header();
    render_body_title();
    render_body_number();
    render_body_grid();
    render_footer();
}
