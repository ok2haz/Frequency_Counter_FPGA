#pragma once
/**
 * @file screen_main.h
 * @brief GPSDO main screen (libui composition). Static iteration-1 data.
 *
 * App layer: composes ui_* components into the v9 layout. Only prim_blit /
 * prim_draw_text / prim_set_target / prim_get_target / prim_text_width /
 * prim_fb_init are used from libprim directly (cache management); everything
 * visual goes through libui.
 */

#include <prim/types.h>
#include <ui/dimensions.h>   /* UI_DIM_* used in the layout macros below */
#include <ui/digit_group.h>

/* ── Screen-specific layout constants (beyond UI_DIM_*). ─────── */
/* 2026-07-19: obvod hlavicky vyuzit az na doraz (byl 5 px vlevo, 12 px vpravo
 * u hodin — cisty nevyuzity okraj obrazovky, nikdo tam nic nekresli).
 * ⚠️ Rozpoctem rady pilulek NENI levy okraj TEXTU hodin, ale levy okraj CLEAR
 * ZON sekundoveho redrawu casu/data (x=648/644, viz screen_main_redraw_time)
 * -> rada je omezena HDR_PILL_LIMIT + fit-checkem v render_header a mezery
 * pilulek zustavaji kompaktni 4/5 (viz dimensions.h; docasny navrat na 5/6
 * revize tehoz dne vratila — s 5/6 by uz TYPICKA rada zasahla do clear zony). */
#define SCR_MAIN_HEADER_X          2       /* pill row near the left edge (bylo 5) */
#define SCR_MAIN_CLOCK_MARGIN      6       /* hodiny/zona od praveho okraje (bylo 12 pres UI_DIM_PADDING_X/2) */
#define SCR_MAIN_TITLE_Y           (UI_DIM_BODY_Y + 20)
/* Number + everything below position (tuned). */
#define SCR_MAIN_NUMBER_Y_BASELINE (UI_DIM_BODY_Y + 94)
/* 🔴 VRACENO na 110 (2026-09-01, na zadost uzivatele: „neposouvej nic pod ni").
 * Mezitim tu byl vyhrazeny 34px pas NEJISTOTY, ktery mrizku posunul na 144 a
 * Allan tim srazil z 242 na 208 px. Zadani UI Zasada 2 („odecet bez σ a poctu
 * vzorku svadi k nezaslouzene duvere") plati dal — σ+N se ale prestehovalo do
 * PRAVE casti titulniho radku, kde do te doby stalo napevno zadratovane
 * „N 312 · Ω regrese", tedy VYMYSLENY pocet vzorku. Zasada je tim splnena
 * a nestoji to ani pixel layoutu. */
#define SCR_MAIN_GRID_Y            (UI_DIM_BODY_Y + 110)
/* Prekryv varovani (`app_gpsdo.c warn_draw`) — kresli se PRES grafiku jako
 * posledni pred flipem, NIC pod nim se neposouva. Lezi na hornim okraji mrizky. */
#define SCR_MAIN_WARN_Y            (UI_DIM_BODY_Y + 112)
#define SCR_MAIN_WARN_H            34
/* Box σ+N v prave casti titulniho radku (partial redraw ~1x/s). Zacina daleko
 * za nejdelsim titulkem („FREKVENCE A · GATE 100 s" ~350 px). */
#define SCR_MAIN_UNC_X             430
#define SCR_MAIN_UNC_W             (UI_DIM_SCREEN_W - SCR_MAIN_UNC_X - UI_DIM_PADDING_X)
#define SCR_MAIN_GRID_GAP          14
/* Vnejsi okraj mrizky vlevo i vpravo. 12 -> 4 (2026-07-20): 12 px po obou
 * stranach byl cisty nevyuzity pruh — Allan zleva i pravy sloupec (trend/drift)
 * zprava do nej jen "koukaly". 4 px staci, aby se zaobleny roh karty
 * (UI_DIM_CARD_RADIUS 16) neslepil s hranou panelu. Zisk 16 px sirky se dle
 * SCR_MAIN_GRID_LEFT_RATIO deli mezi Allan (+8) a pravy sloupec (+8). */
#define SCR_MAIN_GRID_MARGIN       4
/* 47 % (372 px pri okraji 4) Allan vlevo | 406 px pravy sloupec (2026-07-19;
 * bylo 53 % — zuzeno, aby karty statistik (1/3 z praveho sloupce) unesly hodnoty
 * mono_18: nejhorsi "+9,9×10⁻¹⁰" = 100 px). Pri okraji 4 je vnitrek stat karty
 * 1/3 z 406 = 128 px (bylo 125) -> rezerva na mono_18 se JESTE zvetsila. */
#define SCR_MAIN_GRID_LEFT_RATIO   47

#define SCR_MAIN_CARD_SECTION_GAP  11
/* (SCR_MAIN_SMALL_CARD_H odstranen 2026-07-19 — mrtva konstanta, vysku
 * stat karet urcuje render_body_grid lokalne.) */

#define SCR_MAIN_BG_CACHE_W        UI_DIM_SCREEN_W
#define SCR_MAIN_BG_CACHE_H        UI_DIM_SCREEN_H

/* ── Render API ─────────────────────────────────────────────── */
void screen_main_init(void);        /* pre-render static caches (once) */
void screen_main_render(void);      /* full render into current target */
void screen_main_invalidate(void);  /* force cache rebuild */
const prim_pixel_t *screen_main_bg(void);    /* shared background cache (RGB565) */
int  screen_main_hit_button(int16_t x, int16_t y);  /* footer button idx or -1 */
int  screen_main_button_center(int idx, int16_t *cx, int16_t *cy);  /* stred tlacitka patky; 0 = nezname */
/* ── Rozlozeni hlavni obrazovky (prepinac v okne DISPLEJ, persist v syscfg) ──
 * 0 = HYBRIDNI (vychozi, ladene pro 4,3": Allan 47 % pres celou vysku, cisla
 *     statistik mono_18, RF bargraf v.54),
 * 1 = KLASICKE (puvodni pred auditem: Allan 53 %, statistiky mono_16, RF v.43).
 * ⚠️ Po zmene je nutny plny re-render (`screen_main_render`) — meni se cela
 * geometrie mrizky, partial redraw by nechal na obrazovce kusy stareho. */
void screen_main_set_layout_classic(int on);
int  screen_main_layout_is_classic(void);
void screen_main_button_action(int idx);            /* apply toggle/cycle for button idx */
/* ── Dalkove ovladani (SCPI). Stav mereni vlastni UiTask — SCPI jen zapise
 * `g_ui_cfg_req` a UiTask ho aplikuje timhle. @return 1 = zmenilo se. */
int    screen_main_apply_cfg_req(void);
void screen_main_redraw_title(void);                /* redraw only the title row */
void screen_main_redraw_button(int idx);            /* redraw only one footer button */
void screen_main_button_flash_start(int idx);       /* micro-flash overlay pri stisku (item 3) */
int  screen_main_button_flash_tick(void);           /* ~20 Hz krok; 1 = prekreslil (odezni flash) */
int  screen_main_redraw_time(uint32_t ms_since_boot);  /* cas+datum z GPS; vrati 1 pokud prekreslil */
int  screen_main_redraw_header(void);                  /* horni lista: GNSS lock + pocet druzic + cas/datum z GPS */
int  screen_main_redraw_cpu(int force);                /* blok vytizeni CPU (CM7/CM4) v headeru; vrati 1 pokud kreslil */
int  screen_main_redraw_signal(int16_t pct, int32_t dbm10); /* RF vykon z AD8307 bargraf (pct + dBm×10); vrati 1 */
int  screen_main_redraw_freq(void);                    /* mereny kmitocet (per-segment dirty); vrati 1 */
void screen_main_redraw_freq_area(void);               /* cela zona kmitoctu vc. RUN/STOP podbarveni + SIM markeru — POUZE kdyz se meni format/magnituda (siri clear) */
void screen_main_redraw_freq_tint(void);               /* totez, ale UZSI zonou pro cisty RUN/STOP toggle (audit F-0140) — geometrie se NESMI menit */
void screen_main_freq_sim_step(void);                  /* krok ZDROJE (mereni/SIM) BEZ kresleni — mimo main obrazovku */
double screen_main_freq_hz(void);                      /* aktualni kmitocet [Hz] (Math/limity #43/#44) */
void screen_main_stats_sample(void);                   /* navzorkuj frakcni odchylku (~1x/s), SIM */
void screen_main_stats_sample_hz(double hz, double hz_pi, double hz_lam, double tau_s); /* vzorek statistiky (F-0171, #471) */
/* Skutecne τ0 vzorku statistiky (bod 6): prumer [s] a relativni kolisani;
 * @return pocet realnych vzorku v odhadu (0 = zadny). */
uint32_t screen_main_tau0(float *mean_s, float *spread);
int  screen_main_redraw_stats(void);                   /* zivy trend + offset/sigma (~1x/s); vrati 1 */
int  screen_main_tick_stats_anim(void);                /* ~20 Hz: eased dojezd Offset/σ/Drift (item 2, jen v2) */
int  screen_main_tick_trend_anim(void);                /* ~20 Hz: eased dojezd trend sparkline (item 4, jen v2) */
int  screen_main_tick_sys_xfade(void);                 /* ~20 Hz: prolinani barvy SYS pilulky (FX_SYS_XFADE) */
int  screen_main_redraw_allan(void);                   /* zivy Allan graf (~1x/s); vrati 1 */
/** Merici funkce hlavni obrazovky (v0.44.5; 0/1 = `st.mode`, ostatni viz screen_main.c u `s_fx`). */
#define SM_FX_FREQ   0
#define SM_FX_PER    1
#define SM_FX_TI     2    /* casovy interval A -> B */
#define SM_FX_PHASE  3    /* faze A-B [°] */
#define SM_FX_RATIO  4    /* pomer f_A / f_B */
#define SM_FX_TOTAL  5    /* totalizace A */
#define SM_FX_PW     6    /* sirka pulzu A */
#define SM_FX_DUTY   7    /* strida A [%] */
#define SM_FX_N      8
/** Aktualni merici funkce (SM_FX_*) — okno FUNKCE. */
int  screen_main_mode(void);
/** Vybrany kanal (0 = A, 1 = B). */
int  screen_main_chan(void);
/** Nastavi funkci = (SM_FX_*, kanal 0 A / 1 B, -1 = nemenit) najednou; mimo rozsah nebo beze zmeny = no-op. */
void screen_main_set_func(int mode, int chan);
/** Obnova funkce >= SM_FX_TI ze syscfg (pred screen_main_init). */
void screen_main_restore_fx(int fx);
/** Historie spektrogramu: pocet vzorku (po 1 s) od resetu a vzorek podle absolutniho indexu (relativni k prvnimu
 *  vzorku od resetu); vraci 0, kdyz vzorek neexistuje nebo byl prepsan. Jen UiTask. */
uint32_t screen_main_wf_count(void);
int  screen_main_wf_get(uint32_t idx, float *y);
/** Format frakcni hodnoty "M,m×10⁻E" (s horni indexem exponentu); with_sign: + pro kladne. */
void screen_main_fmt_frac(char *buf, int len, float v, int with_sign);

/** SKUTECNE zmerene hradlo z posledniho FPGA ramce [s]; 0 = nezname (SIM / bez linku).
 *  ⚠️ Protejsek vracejici NASTAVENI z UI zamerne NEEXISTUJE — nastaveni se do FPGA
 *  nedostane (STATUS #83), takze pro rozpocet nejistoty je tohle JEDINA spravna
 *  cesta. (`screen_main_gate_seconds()` odstranena 2026-09-01 jako mrtva past.) */
double screen_main_gate_actual_s(void);

/** Krok TDC [ps] — jediny zdroj pravdy (drive konstanta na trech mistech). */
double screen_main_tdc_ps(void);

/** RELATIVNI podlaha presnosti aktualniho okna (s regresi, kdyz ji okna pouzivaji; jinak dvoubodova) — mp_res_floor_rel.
 *  0 = hradlo nezname. Pro pocet duveryhodnych cislic VSUDE (hlavni cislo, karty v oknech), 2026-10-21. */
double screen_main_res_floor_rel(void);

/** Prekresli pas nejistoty (σ + N) pod velkym cislem. @return 1 = kreslilo se. */
int screen_main_redraw_uncert(int force);

/** Preskrtne zonu velkeho cisla (varovani priority 1-2 = odecet neplatny). */
void screen_main_strike_reading(void);
bool screen_main_is_running(void);                     /* RUN/STOP: bezi mereni? */
bool screen_main_hit_gnss(int16_t x, int16_t y);       /* tap do GNSS pill v hlavicce? */
bool screen_main_hit_sys(int16_t x, int16_t y);        /* tap do SYS pill v hlavicce? */
int  screen_main_sys_poll(void);                       /* 1 = zmena SYS zdravi -> prekresli header */
bool screen_main_hit_allan(int16_t x, int16_t y);      /* tap do Allan nahledu -> ALLAN okno? */
bool screen_main_hit_trend(int16_t x, int16_t y);

/** Tap-cile hlavni obrazovky, ktere NEJSOU tlacitka (GNSS pilulka, SYS pilulka,
 *  Allan nahled, trend karta) — pro registr fokusu encoderu.
 *  ⚠️ Bez nich jsou GPS okno a fullscreen trend encoderem NEDOSTUPNE.
 *  @return kolik rectu se zapsalo (prvky, ktere se prave nekresli, se vynechaji). */
int screen_main_focus_rects(prim_rect_t *out, int max);      /* tap do trend karty -> fullscreen trend? */
void screen_main_render_xcov_big(prim_rect_t rect);    /* #460: pohled A×B okna ALLAN -- graf */
void screen_main_render_xcov_table(prim_rect_t rect);  /* #460: pohled A×B -- tabulka */
void screen_main_render_allan_big(prim_rect_t rect);   /* fullscreen Allan log-log graf (okno) */
void screen_main_set_allan_metric(int m);              /* 0=ADEV,1=TDEV,2=MTIE (prepinac v okne ALLAN) */
int  screen_main_allan_metric(void);                   /* aktualni metrika 0/1/2 */
/* Hustota bodu Allanova grafu: 0 = 3 na dekadu (1-2-5, vychozi), 1 = 5 (1-2-3-5-7),
 * 2 = 9 (1..9). Nastavuje okno DISPLEJ, persist syscfg; mimo rozsah -> 0. */
void screen_main_set_allan_density(int d);
/* Reference mereneho signalu (F-0183, presny kmitocet pri poslednim nulovani
 * statistiky; 0 = neni, SIM/start) a test, zda kmitocet patri k nemu (1e-4). */
double screen_main_signal_ref_hz(void);
int    screen_main_signal_match(double hz);
uint32_t screen_main_signal_epoch(void);   /* U03: roste pri kazde zmene mereneho signalu (nulovani statistiky) */
uint32_t screen_main_hdr_key(void);        /* U01/U28: zmenovy klic pilulek smycky GPSDO a kalibrace TDC */
int  screen_main_allan_density(void);
/* Rezim poctu platnych cislic hlavniho cisla: 0 = podle signalu (vychozi), 1 = podle rozliseni citace
 * (jen podlaha citace). Persist v syscfg, UART `digits [sig|counter]`. */
void screen_main_set_digits_res(int on);
int  screen_main_digits_res(void);
void screen_main_render_trend_big(prim_rect_t rect);   /* fullscreen trend (okno s_trend_secs) do rect */
void screen_main_trend_set_secs(int s);                /* nastav casove okno trendu [s] */
int  screen_main_trend_secs(void);                     /* aktualni okno trendu [s] */
/* Doba [s] -> kompaktni text ("45 s" / "10 min" / "6 h" / "30 d"). Sdileno s app
 * vrstvou, aby popisek tlacitka a overlay trendu formatovaly stejne. */
void screen_main_fmt_dur(char *buf, int len, int32_t secs);
/* Barva pomocnych os (mrizky) grafu -- 50 % mix LINE a INK_4, funguje ve vsech 5 tematech. */
prim_color_t screen_main_plot_grid_color(void);
void screen_main_render_histogram(prim_rect_t rect);   /* histogram distribuce y do rect (okno) */
void screen_main_render_stats_table(prim_rect_t rect);  /* σy(τ) Allan tabulka do rect (okno) */
bool screen_main_hist_logy(void);                       /* stav lin/log Y osy histogramu */
void screen_main_hist_toggle_logy(void);
/* ADRET (okno s_view=54): faze normalu integrovana z 1s vzorku (viz screen_main.c). */
typedef struct {
    uint32_t n;            /* pouzitych 1s vzorku (okno tau) */
    double   mean;         /* Df/f vuci f0 (relativne) */
    double   sd;           /* smerodatna odchylka 1s vzorku */
    double   neff;         /* efektivni pocet nezavislych vzorku (lag-1 autokorelace) */
    double   x_end_ns;     /* faze na konci okna [ns], 0 na jeho zacatku */
    double   x_min_ns, x_max_ns;
    int      npts;         /* bodu v poli xs */
} screen_main_adret_t;
int screen_main_adret(uint32_t n_req, double f0_hz, float *xs, int xs_max, screen_main_adret_t *o);
double screen_main_ref_ppb(void);             /* nejistota reference [ppb] podle stavu smycky GPSDO */
bool screen_main_hist_detrend(void);          /* histogram: odecet linearniho trendu zapnut */
void screen_main_hist_toggle_detrend(void);                /* prepni lin<->log Y osu histogramu */
uint32_t screen_main_stats_version(void);               /* verze dat (change-key histogram okna) */
void screen_main_stats_reset(void);                     /* vynuluj Allan/Histogram/Trend akumulaci (UART "meas reset" + UI) */
float screen_main_adev_1s(void);
float screen_main_adev_1s_live(void);
void screen_main_adev_break(void);      /* V2: mezera v rade (napr. napojeni rekonstrukce z datalogu) */
void screen_main_adev_gate(int open);   /* V1: 0 = reference neustalena, Allan pyramida nebere vzorky */
int  screen_main_adev_gate_open(void);
void screen_main_set_allan_win(int w);   /* V3: 0 = od resetu, 1 = okno ~600 clenu kazde stage */
int  screen_main_allan_win(void);          /* 0 = od resetu, 1 = okno ~600, 2 = RAW (bez filtru odlehlych) */
extern volatile uint8_t g_adev_hampel_en;   /* filtr izolovanych odlehlych vzorku pred Allan pyramidou (UART `meas outlier`) */
void screen_main_outlier_info(uint32_t *seen, uint32_t *out);   /* posuzenych / vyrazenych vzorku */
int  screen_main_adev_compare(int st, float *filt, float *raw);  /* sigma_y(m=1) stage st: filtrovana vs surova */   /* A2: okno <= 120 s pro prahovy monitor (screen_main_adev_1s je od resetu) */
#include "ipc_shared.h"   /* ipc_stab_pt_t (v20) */
int  screen_main_stab_export(ipc_stab_pt_t *pt, int max, uint32_t *nsamp, float *tau0,
                             float *drift, float *offset,
                            uint32_t *outl, uint32_t *outn, uint8_t *mode);   /* statistika stability pro web; jen UiTask */                        /* σy@τ=1s (0 = jeste neni dost vzorku) — prahovy monitor */
/* Vlozi vzorek z DATALOGU (kadence 10 s) do ADEV pyramidy od stage 1.
 * ⚠️ NE od stage 0: stage 1 ma tau = 10 s = presne kadenci logu, takze prevod je
 * exaktni. Sypat log do stage 0 (tau0 = 1 s) by dalo sigma_y(tau) spatne o rad
 * a pritom verohodne vypadajici. Detaily u implementace. */
void  screen_main_adev_seed_10s(double y);
/** Nominal [Hz], proti kteremu se pocita frakcni odchylka (0 = jeste neinicializovano). */
double screen_main_freq_nominal(void);

/** Frakcni odchylka y = (hz − f0) / f0 proti `screen_main_freq_nominal()`.
 *  0 = nominal jeste nezname.
 *  🔴 JEDINY ZDROJ PRAVDY — tenhle vypocet existoval dvakrat a obe kopie se
 *  rozesly (audit F-0037): ziva cesta pouzivala pevne meritko platne jen pro
 *  10 MHz a 7 desetin, rekonstrukce z datalogu pocitala spravne, a obe plnily
 *  TUTEZ ADEV pyramidu. Kdo potrebuje `y`, vola tohle — nepise vzorec znovu. */
double screen_main_frac_dev(double hz);
/** #45: L(f) [dBc/Hz] fazoveho sumu z ringu fluktuaci pro offset nejblizsi
 *  `target_hz`. Vyplni `f_used`/`l_dbc`. @return 1=spocteno (>=64 s dat), 0=malo dat. */
int screen_main_phase_noise(double target_hz, double *f_used, double *l_dbc);
bool screen_main_selftest(void);                        /* fmt_frac+hist_h vektory (UART "selftest") */

/* ── Static data (defined in screen_main_data.c) ────────────── */
/* GNSS lock / pocet druzic / cas / datum jsou ZIVE z GPS (ne staticke). */
extern const char *SCR_S_HDOP_L;   /* HDOP hodnota je ZIVE z GPS (render_header), ne staticka */
extern const char *SCR_S_HOLD_L;   /* popisek pilulky smycky v HOLD (hodnota zive, U01) */
/* ⚠️ `SCR_MAIN_DIGITS`/`_DIGIT_COUNT`/`SCR_MAIN_SEPS` odstraneny (#1) — format
 * velkeho cisla se stavi za behu dle magnitudy mereni (`num_layout` v .c). */
extern const char *SCR_S_UNIT_HZ;
/* Offset/sigma/trend hodnoty jsou POCITANE ze statistiky (screen_main.c), jen labely zde. */
extern const char *SCR_S_TREND_L;
extern const char *SCR_S_SIGNAL_L;   /* signal bargraph label (hodnota+% simulovane) */
extern const char *SCR_S_BTN_RUN, *SCR_S_BTN_GATE_L,
                  *SCR_S_BTN_CHAN_L, *SCR_S_BTN_MENU;
