#pragma once
/**
 * @file    meas_present.h
 * @brief   Prezentace měření (SW cluster, STATUS.md #67): perioda, odchylka od
 *          nominálu ve volitelných jednotkách (Hz/ppm/ppb/ppt/rel), automatický
 *          nominál, statistika N vzorků (mean/σ/min/max/p-p) a TFOM.
 *
 * Čistě logická vrstva — žádný HW, žádný sdílený stav uvnitř funkcí. Idiom
 * projektu: testuje se na targetu přes `selftest` (`mp_selftest`, 11. test).
 * Zdrojem kmitočtu je `screen_main_freq_hz()` (dnes SIMULACE headline — plný
 * smysl po reálném SPI linku #2, stejně jako Math/limity #43/#44).
 *
 * Zobrazuje okno MĚŘENÍ (s_view=34) — viz app_gpsdo.c. TFOM lze ukázat i v Holdoveru.
 */
#include <stdint.h>
#include <stddef.h>
#include "gpsdo.h"      /* GPSDO_* stavy smycky -- mp_ref_ppb() (jen konstanty a enumy, vidi to i CM4) */

#ifdef __cplusplus
extern "C" {
#endif

/* Jednotky odchylky od nominálu. */
typedef enum {
    MP_UNIT_HZ = 0, MP_UNIT_PPM, MP_UNIT_PPB, MP_UNIT_PPT, MP_UNIT_REL, MP_UNIT_N
} mp_unit_t;

/* Running statistika (Welford pro mean/variance + min/max). Bez pole vzorků. */
typedef struct {
    uint32_t n;
    double   mean;    /* running průměr */
    double   m2;      /* Σ(x-mean)² akumulace (Welford) */
    double   min, max;
} mp_stats_t;

void   mp_stats_reset(mp_stats_t *s);
void   mp_stats_add(mp_stats_t *s, double x);
double mp_stats_sd(const mp_stats_t *s);    /* výběrová směr. odchylka (n-1); 0 pro n<2 */
double mp_stats_p2p(const mp_stats_t *s);   /* peak-to-peak = max-min; 0 pro n==0 */

/* Perioda [s] z kmitočtu [Hz] (0 pro f<=0). */
double mp_period_s(double hz);

/* Perioda [s] PŘÍMO z reciproké dvojice. Reciproční čítač měří `T = Δt/N`, takže
 * podíl `gate_ns / (edges·mul)` je to, co přístroj SKUTEČNĚ naměřil — kdežto
 * `1/f` se počítá z kmitočtu, který už byl zaokrouhlen na 5 desetin
 * (`frequency_x100000`), a ten převod tedy zbytečně ztrácí platné číslice.
 * ⚠️ `mul` MUSÍ pocházet z `fpga_freq_hires_mul()` — `edge_count` může být počet
 * period dělené větve i neděleného signálu a kdo si násobitel odvozuje sám,
 * zopakuje chybu „×4" (viz fpga_freq.h). `mul==0` = žádný nesedí.
 * Když dvojice není použitelná, degraduje na `1/hz_fallback`.
 * @return perioda v sekundách; 0 když ji nelze určit. */
double mp_period_sample_s(uint64_t edges, uint64_t dt_ps, uint32_t mul,   /* dt_ps: F-0186 */
                          double hz_fallback);

/* Čitelná časová jednotka pro |sec|: vrací "s"/"ms"/"us"/"ns"/"ps" a do *scale
 * uloží převod, takže `hodnota_v_jednotce = sec / *scale`. `scale` smí být NULL.
 * Pro sec == 0 vrací "s". Používá okno MĚŘENÍ pro statistiku periody, aby se
 * průměr i σ zobrazily každý ve své vlastní smysluplné dekádě. */
const char *mp_time_unit(double sec, double *scale);

/* Nejbližší „kulatý" nominál k f (mantisa snap na 1/2/2.5/5/10 × 10^n); 0 pro f<=0. */
double mp_nominal_auto(double hz);
/* Totéž, ale jen když f leží do rel_tol od kulaté hodnoty; jinak 0 (= žádný kulatý nominál, U02 revize UI
 * 2026-11-26: 137,12 MHz se přichytilo ke 100 MHz a odchylka vyšla 371 234 ppm). */
double mp_nominal_auto_tol(double hz, double rel_tol);

/* Odchylka f od nominálu v dané jednotce. rel = (f-nom)/nom; HZ = f-nom.
 * Guard: nominal==0 → vrací 0 pro relativní jednotky (HZ vrací f-0=f). */
double      mp_deviation(double hz, double nominal, mp_unit_t unit);
const char *mp_unit_label(mp_unit_t u);     /* "Hz"/"ppm"/"ppb"/"ppt"/"rel" */

/* TFOM (Time Figure of Merit) 0..9, nižší = lepší (konvence GPSDO/NMEA).
 * ⚠️ ODHAD z kvality GPS + holdover/warmup — skutečná časová chyba až po 1PPS TIC
 * (#36). Vstup: gps_valid, fix_mode (0/2/3), sats, hdop, holdover(1=bez GPS po locku),
 * warmup(1=OCXO ještě nestabilní). */
typedef struct { uint8_t level; const char *label; } mp_tfom_t;
mp_tfom_t mp_tfom(int gps_valid, int fix_mode, int sats, float hdop,
                  int holdover, int warmup);

/* ══════════════ Filtr měření (potlačení výstřelků) ══════════════════════════
 * Standardní výbava továrních čítačů: zobrazovaná hodnota se filtruje přes
 * posledních N měření. Dvě různé role:
 *   PRŮMĚR  — sníží šum o √N, ale JEDINÝ výstřelek se rozprostře do všech N
 *             následujících hodnot,
 *   MEDIÁN  — výstřelek zahodí úplně (robustní statistika), ale šum nesníží.
 * Proto obojí, ne jen jedno: na šum průměr, na rušení medián.
 * ⚠️ Filtr mění POUZE zobrazovanou hodnotu. Do statistiky (Allan/histogram/
 * datalog) jdou dál SYROVÁ měření — filtrovaná data by σy(τ) uměle vylepšila
 * a to je přesně ten druh čísla, kterému by se pak nedalo věřit. */
typedef enum { MP_FILT_OFF = 0, MP_FILT_AVG, MP_FILT_MED, MP_FILT_N } mp_filt_t;

#define MP_FILT_MAX   16          /* strop okna (RAM i doba doběhu) */

typedef struct {
    double   buf[MP_FILT_MAX];
    uint8_t  n;                   /* kolik je zaplněno */
    uint8_t  head;
    uint8_t  win;                 /* šířka okna 1..MP_FILT_MAX */
    mp_filt_t mode;
} mp_filt_state_t;

void        mp_filt_reset(mp_filt_state_t *f, mp_filt_t mode, uint8_t win);
/** Přidá vzorek a vrátí filtrovanou hodnotu (při MP_FILT_OFF vrací vstup). */
double      mp_filt_add(mp_filt_state_t *f, double x);
const char *mp_filt_label(mp_filt_t m);   /* "VYP" / "PRUM" / "MED" */

/* ══════════════ Rozpočet nejistoty (#51/#2) + rozlišení hradla (#7) ═════════
 * Tovární čítač u výsledku vždycky řekne, JAK MOC MU VĚŘIT. Skládá se ze tří
 * nezávislých příspěvků, které se sčítají kvadraticky (nekorelované zdroje):
 *   1) ROZLIŠENÍ hradla — reciproční čítač s TDC krokem `tdc_ps` a hradlem
 *      `gate_s` má kvantizační chybu ~ tdc/gate (relativně). Sečteny obě hrany,
 *      proto √2.
 *   2) STABILITA reference — σy(τ) při τ = délka hradla (z Allanovy pyramidy).
 *   3) PŘESNOST reference — systematický ppb offset GPSDO vůči UTC.
 * ⚠️ Vrací STANDARDNÍ nejistotu (k=1); UI z ní dělá rozšířenou U = k·u (k=2,
 * ~95 %) — a MUSÍ u čísla uvést které k, jinak je údaj nejednoznačný. */
typedef struct {
    double u_res_rel;    /* rozlišení hradla [relativně] */
    double u_sta_rel;    /* stabilita reference (σy@τ) [relativně] */
    double u_ref_rel;    /* přesnost reference [relativně] */
    double u_tot_rel;    /* kvadratický součet [relativně] */
    double u_tot_hz;     /* totéž v Hz při daném kmitočtu */
    int    digits;       /* kolik číslic výsledku je smysluplných */
    /* 🔴 F-0159: 0 = hradlo neznámé (`gate_s <= 0`, měření neběží). Pak jsou
     * `u_res_rel`, `u_tot_*` i `digits` spočtené z NÁHRADNÍHO hradla 1 s jen
     * kvůli numerické bezpečnosti a volající je NESMÍ zobrazit jako výsledek.
     * Do 2026-09-26 příznak neexistoval a okno ANALÝZA ukazovalo „Nejistotu U"
     * i „Platných cifer" z tohoto vymyšleného hradla. Příznak cestuje S VÝSLEDKEM,
     * aby na něj volající nemohl zapomenout tak, jako zapomněl dva ze tří řádků. */
    int    valid;
} mp_budget_t;

/** Spočítá rozpočet nejistoty. `sigma_y` = σy(τ) pro τ ≈ `gate_s` (0 = neznámá,
 *  příspěvek se vynechá), `ref_ppb` = systematická nejistota reference.
 *  Při `gate_s <= 0` nastaví `valid = 0` — viz `mp_budget_t.valid`. */
void mp_budget(double hz, double gate_s, double tdc_ps, double sigma_y,
               double ref_ppb, mp_budget_t *out);

/* 🔴 JEDINÝ ZDROJ obou konstant rozpočtu nejistoty. Dřív byl krok TDC na TŘECH
 * místech (`FREQ_TDC_PS`, literál v okně ANALÝZA, testovací vektory) — přesně
 * případ pravidla „duplicitní fakta = riziko rozjetí" (SKILL.md §5).
 * ⚠️ Bydlí v `Core/Inc`, protože je vidí **i CM4** (`-I../../CM7/Core/Inc`) a
 * web je servíruje v `/api/state` — jinak by vznikla čtvrtá kopie v `httpd_min.c`.
 * ⚠️ Nová deska má carry chain ~50 ps bin (~22 ps single-shot), tedy o dva řády
 * jinde — při přechodu změnit TADY a nikde jinde. */
#define MP_TDC_PS      105.0    /* σ JEDNÉ časové značky [ps] (dvoubodový odhad okna), ZMĚŘENO 2026-10-08 (docs/TDC_MATEMATIKA.md kap. 10).
                                 * Do 2026-10-08 57 ps = krok tapu ze STA (hypotéza). Význam je σ (√2·σ/hradlo = rozlišení okna);
                                 * podlaha Allanova grafu z ní dělá ekvivalentní krok kvantizace σ·√12. S regresí (FW >= 0x041A)
                                 * je skutečný šum okna ~13× menší — hodnota je proto konzervativní (méně „důvěryhodných“ číslic). */
#define MP_REF_PPB     1.0      /* NÁHRADNÍ systematická nejistota reference (neznámý stav / externí reference) — viz mp_ref_ppb() */
#define MP_REGR_FLOOR_REL 2.9e-11   /* PODLAHA jednoho okna 0,25 s S REGRESÍ, ZMĚŘENO 2026-10-18 (MERENI_A_KALIBRACE.md: CH_A = vlastní
                                     * reference, ADEV 2,85·10⁻¹¹ @ 0,25 s, 120 min). Dvoubodový model dává 5,9·10⁻¹⁰, tedy 20× hůř. */

/* RELATIVNÍ podlaha přesnosti JEDNOHO okna (k = 1) pro počet důvěryhodných číslic (hlavní číslo i karty). JEDINÝ zdroj (2026-10-21).
 *  - bez regrese: dvoubodový odhad √2·σ_značky/hradlo;
 *  - s regresí:   max(naměřená podlaha škálovaná KONZERVATIVNĚ v obou směrech — hradlo kratší než 0,25 s jako (0,25/G)^1,5 =
 *                 bílý šum značek, delší jako (0,25/G)^0,5 = průměr nezávislých oken; teoretický bílý šum σ·√(2/n)/(0,75·G) pro
 *                 n = f·G/8 značek v segmentu, takže při nízkém kmitočtu rozhoduje teorie), nikdy horší než dvoubodový.
 *  ⚠️ Naměřená podlaha pochází ze signálu synchronního s referencí (stojící fáze, deterministická kvantizace se vykrátí) --
 *  nesoudělný signál ji může mít horší; proto volající bere navíc max s naměřenou σy (viz screen_main.c meas_u_rel). */
/* `tdc_ps` = σ znacky [ps]: od v0.44.5 zmerena za behu (fpga_freq_tdc_sigma_ps), jinak MP_TDC_PS (STATUS #350). */
static inline double mp_res_floor_rel(double gate_s, double f_hz, int regr, double tdc_ps)
{
    if (gate_s <= 0.0) return 0.0;
    if (!(tdc_ps > 0.0)) tdc_ps = MP_TDC_PS;
    double two = 1.41421356 * (tdc_ps * 1e-12) / gate_s;
    if (!regr || f_hz <= 0.0) return two;
    double r = gate_s / 0.25, sr = __builtin_sqrt(r);
    double meas = MP_REGR_FLOOR_REL * ((r < 1.0) ? 1.0 / (r * sr) : 1.0 / sr);
    double n = f_hz * gate_s / 8.0;
    double white = (n >= 2.0) ? (tdc_ps * 1e-12) * __builtin_sqrt(2.0 / n) / (0.75 * gate_s) : two;
    double fl = (meas > white) ? meas : white;
    return (fl < two) ? fl : two;
}

/* 🔴 Nejistota REFERENCE podle STAVU smyčky GPSDO (2026-10-18; dřív konstanta 1 ppb pořád). Konstantní 1 ppb byla zároveň příliš
 * pesimistická za zamčené smyčky a příliš optimistická bez ní: OCXO před prvním zamčením bylo o −0,84 ppm vedle (deník měření), a
 * hlavní číslo přesto ukazovalo „důvěryhodné“ číslice až na 1 ppb. Od v0.30.0 se ZMĚŘENÉ hodnoty berou ze smyčky, tabulka konstant
 * je jen NÁHRADA, když měření chybí (bez historie, těsně po startu). Vstup vyplňuje `gpsdo_ref_ppb()` na CM7 (freertos_task_fpga.c),
 * hotové číslo jde na web přes IPC (`ref_ppb_x100`), takže logika žije na JEDNOM místě. Výstup [ppb] relativně k UTC:
 *  - LOCK:          změřená ADEV fáze OCXO–GPS při τ ≤ 1000 s z historie smyčky (`lock_u_ppb`, od 5 min souvislého LOCK) a k ní PŘEBYTEK
 *                   střední odchylky kmitočtu (`lock_yoff_ppb` = |sklon fáze| za posledních ≤ τ smyčky) nad MP_REF_YOFF_K × ADEV:
 *                   u = √(ADEV² + sklon² − (K·ADEV)²). 🔴 ADEV z druhých diferencí konstantní odchylku NEVIDÍ (F-0291): smyčka vstupuje
 *                   do LOCK s odchylkou až 0,5 ppb a dosedá několik τ. Sklon pod K × ADEV je tentýž šum, který ADEV už obsahuje
 *                   (noc 2026-10-24: sklon nad 2 × ADEV ve 2,3 % času), proto se nepřičítá celý.
 *                   Bez změřené ADEV (prvních 5 min úseku): nejistota platná těsně PŘED vstupem do LOCK (`entry_ppb`: z FLL = |y|
 *                   posledního okna ⊕ šum okna, z HOLD = údaj holdoveru); neznámá → MP_REF_PPB_LOCK_ENTRY
 *  - LOCK nedoladěno (`locked` = 0): nejméně 0,1 (odhad)
 *  - FLL:           ZMĚŘENO: |y| posledního okna FLL (odchylka OCXO proti GPS před krokem DAC) ⊕ šum okna √2·2,9 ns/okno; bez dokončeného okna 1000
 *  - HOLD:          u = √(u0² + rw²·t + (drift·t)²), t v hodinách (strop 24 h):
 *                   u0 = nejistota platná těsně před vstupem (`entry_ppb`; z LOCK tedy ADEV + přebytek sklonu),
 *                   rw = náhodná procházka kódu DAC [ppb/√h] (`hold_rw_ppb_sqrth` = změna kódu za 1800 s v posledních ≤ 2 h LOCK,
 *                        přepočtená na 1 h, × K) × MP_REF_HOLD_RW_K,
 *                   drift = sklon kódu DAC za posledních ≤ 2 h LOCK × K [ppb/h].
 *                   🔴 F-0292: bez členu rw byl údaj 2–9× pod skutečnou změnou kódu (dvě noci LOCK) i pod změřenými holdovery
 *                   (0,03–0,08 ppb po ~1 h). Kód potřebný k držení kmitočtu se chová jako náhodná procházka: za 1 h se změní
 *                   o 1,4–2,0 LSB rms (0,047–0,068 ppb). Okamžitý kód je přitom nejlepší předpověď (průměr i přímka přes
 *                   poslední 1–2 h vycházejí hůř), proto se POVEL v holdoveru nemění, jen model nejistoty.
 *                   Náhrady: u0 0,05, rw 0,07 ppb/√h, drift 0,03 ppb/h; teplotu NEzahrnuje
 *  - OFF / WAIT:    1000 (volný chod OCXO, naměřeno −0,84 ppm); WAIT + externí reference (`GPSDO_WHY_REFEXT`): MP_REF_PPB (kvalita cizí reference neznámá) */
#define MP_REF_PPB_LOCK_ENTRY 0.5   /* náhrada, když nejistota před vstupem do LOCK není známa = mez vstupu FLL → LOCK (GPSDO_FLL_LOCK_Y;
                                       shodu hlídá gpsdo_selftest) */
#define MP_REF_YOFF_K       2.0     /* sklon fáze se započte jen nad tolikanásobek ADEV (model dosedání nad změřeným šumem:
                                       podhodnocení nejvýš 1,2×, v ustáleném stavu zvednuto ve 2,3 % vyhodnocení, nejvýš 1,8×) */
#define MP_REF_PPB_LOCKING  0.1
#define MP_REF_PPB_HOLD0    0.05
#define MP_REF_PPB_HOLD_H   0.03    /* náhrada driftu za hodinu holdoveru */
#define MP_REF_PPB_HOLD_RW  0.07    /* náhrada náhodné procházky [ppb/√h]: změna kódu za 1 h v LOCK 0,047 a 0,068 ppb rms (noci 2026-11-13 a 10-24) */
#define MP_REF_HOLD_RW_K    1.4     /* odhad procházky z 2 h historie vychází proti skutečné změně kódu 1,2–1,5× nízko (krátké okno) */
#define MP_REF_PPB_FREE     1000.0
#define MP_PPS_PM_NS        2.9     /* šum jednoho odečtu fáze po opravě sawtooth [ns]: σx = 10 ns/√12 (10h běh 2026-10-17/18) */
typedef struct {
    uint8_t  state, why, locked;
    uint32_t state_s;           /* sekund v aktuálním stavu */
    double   y_abs_ppb;         /* FLL: |y| posledního dokončeného okna [ppb]; 0 = žádné okno ještě neskončilo */
    uint32_t fll_win_s;         /* FLL: délka okna [s] */
    double   lock_u_ppb;        /* LOCK: změřená ADEV fáze @ ~1000 s [ppb]; 0 = nezměřeno */
    double   lock_yoff_ppb;     /* LOCK: |střední odchylka kmitočtu| ze sklonu fáze za posledních ≤ τ smyčky [ppb]; platí jen s lock_yoff_ok */
    uint8_t  lock_yoff_ok;      /* 1 = lock_yoff_ppb je změřena */
    uint8_t  entry_meas;        /* 1 = entry_ppb vychází ze změřených hodnot */
    double   entry_ppb;         /* LOCK / HOLD: nejistota platná těsně před vstupem do stavu [ppb]; 0 = neznámá */
    double   hold_drift_ppb_h;  /* HOLD: změřený drift z kódu DAC [ppb/h]; 0 = nezměřeno */
    double   hold_rw_ppb_sqrth; /* HOLD: změřená náhodná procházka kódu DAC [ppb/√h]; 0 = nezměřeno */
    double   pm_ns;             /* audit 2026-10-20: změřený šum odečtu fáze 1PPS [ns] (gpsdo_pm_ns); 0 = MP_PPS_PM_NS */
} mp_ref_in_t;
/* @param meas nepovinné: 1 = výsledek je ZMĚŘENÝ, 0 = z náhradní tabulky */
static inline double mp_ref_ppb(const mp_ref_in_t *r, uint8_t *meas)
{
    uint8_t m = 0;
    double v;
    switch (r->state) {
    case GPSDO_LOCK:
        if (r->lock_u_ppb > 0.0) {
            const double kf = MP_REF_YOFF_K * r->lock_u_ppb;
            v = r->lock_u_ppb; m = 1;
            if (r->lock_yoff_ok && r->lock_yoff_ppb > kf)                           /* F-0291: jen přebytek nad šumem, který ADEV už nese */
                v = __builtin_sqrt(v * v + r->lock_yoff_ppb * r->lock_yoff_ppb - kf * kf);
        } else {
            v = (r->entry_ppb > 0.0) ? r->entry_ppb : MP_REF_PPB_LOCK_ENTRY;        /* úsek kratší než 5 min: platí údaj před vstupem */
            if (r->lock_yoff_ok && r->lock_yoff_ppb > v) v = r->lock_yoff_ppb;      /* F-0294: dosedání je vidět už po 2 min jako sklon fáze */
        }
        if (!r->locked && v < MP_REF_PPB_LOCKING) { v = MP_REF_PPB_LOCKING; m = 0; }
        break;
    case GPSDO_HOLD: {
        double h = (double)r->state_s / 3600.0; if (h > 24.0) h = 24.0;
        double u0 = (r->entry_ppb > 0.0) ? r->entry_ppb : MP_REF_PPB_HOLD0;
        double dr = (r->hold_drift_ppb_h > 0.0) ? r->hold_drift_ppb_h : MP_REF_PPB_HOLD_H;
        double rw = (r->hold_rw_ppb_sqrth > 0.0) ? MP_REF_HOLD_RW_K * r->hold_rw_ppb_sqrth : MP_REF_PPB_HOLD_RW;
        m = (r->entry_ppb > 0.0 && r->entry_meas && r->hold_drift_ppb_h > 0.0 && r->hold_rw_ppb_sqrth > 0.0) ? 1 : 0;
        v = __builtin_sqrt(u0 * u0 + rw * rw * h + dr * h * dr * h);
        break; }
    case GPSDO_FLL:
        if (r->y_abs_ppb > 0.0 && r->fll_win_s > 0u) {
            double pm = (r->pm_ns > 0.0) ? r->pm_ns : MP_PPS_PM_NS;                 /* audit 2026-10-20: změřený šum */
            double sg = 1.4142135623730951 * pm / (double)r->fll_win_s;            /* ns/s = ppb */
            v = __builtin_sqrt(r->y_abs_ppb * r->y_abs_ppb + sg * sg); m = 1;
        } else v = MP_REF_PPB_FREE;                                                 /* okno zatím neskončilo: OCXO může být ppm mimo */
        break;
    case GPSDO_WAIT:
        v = (r->why == GPSDO_WHY_REFEXT) ? MP_REF_PPB : MP_REF_PPB_FREE;
        break;
    default:
        v = MP_REF_PPB_FREE;                                                        /* OFF */
        break;
    }
    if (meas) *meas = m;
    return v;
}

/* ══════════════ AD8307: mV → dBm — JEDINÝ zdroj převodu (F-0165) ═══════════
 * 🔴 Do 2026-09-26 byl vzorec `dBm = mV / slope + intercept` v projektu 8×
 * (5× app_gpsdo.c, 2× scpi.c, 1× httpd_min.c) a pro neplatnou strmost měly
 * kopie TŘI politiky: „nevím" (web, `MEAS:POW?`), tiše dosadit 25 mV/dB
 * (`MMEM:DATA?`, tři kopie v UI) a žádnou pojistku (dvě kopie) — plus dva různé
 * prahy (`> 1.0` vs `< 1e-3`). Export datalogu tak při rozbité kalibraci vyrobil
 * věrohodné dBm, zatímco `MEAS:POW?` poctivě řekl „nevím".
 * Politika je teď JEDNA: neplatná strmost → „nevím" (rozhodnutí uživatele).
 * ⚠️ `static inline` v hlavičce, NE funkce v `.c`: hlavičku vidí i CM4
 * (`-I../../CM7/Core/Inc`), kde se `meas_present.c` nepřekládá.
 * ⚠️ Forma `!(slope > MIN && slope < MAX)` chytí i NaN. */
#define MP_AD8307_SLOPE_MIN   1.0f      /* mV/dB — pod tím kalibrace neplatí */
#define MP_AD8307_SLOPE_MAX   1000.0f   /* typicky 25 mV/dB; nad tím nesmysl */

static inline int mp_ad8307_slope_ok(float slope)
{
    return (slope > MP_AD8307_SLOPE_MIN && slope < MP_AD8307_SLOPE_MAX) ? 1 : 0;
}

/** Převod syrového napětí AD8307 [mV] na úroveň [dBm].
 *  @return 1 = platné (`*dbm` zapsáno), 0 = strmost neplatná → volající MUSÍ
 *          zobrazit „nevím" (`--` / `null` / SCPI `9.91E37`), ne náhradní číslo. */
static inline int mp_ad8307_dbm(float mv, float slope, float intercept, float *dbm)
{
    if (!mp_ad8307_slope_ok(slope)) return 0;
    if (dbm) *dbm = mv / slope + intercept;
    return 1;
}

/* ══════════════ Lineární proklad (drift / aging / tempco) ═══════════════════
 * Jeden estimátor pro dvě různé úlohy (#3 drift v čase, #4 tempco vůči teplotě)
 * — je to táž matematika, jen jiná osa X. Obyčejná least-squares přímka
 * y = a + b·x + Pearsonův korelační koeficient r.
 * ⚠️ `r` je tu důležitější než `b`: bez něj nepoznáš, jestli spočtená směrnice
 * něco znamená, nebo je to proklad šumu. O průkaznosti rozhoduje
 * `mp_fit_significant` (t-test) — NE pevný práh na |r|, protože stejné r je při
 * 200 bodech vysoce průkazné a při 4 bodech vůbec (F-0169).
 * ⚠️ Akumulátory jsou CENTROVANÉ na první bod (x0, y0). Bez toho je vzorec
 * `n·Σxx − (Σx)²` numericky nestabilní: pro drift kmitočtu (x = unix čas
 * ~1,76e9 s, y ≈ 1e7 Hz) se rozptyl y odečtením dvou obřích čísel propadl na
 * ≤ 0 a dokonalá přímka vyšla jako r = 0 „neprůkazné" (F-0169, ověřeno na hostu). */
typedef struct {
    uint32_t n;
    double   a, b;                 /* výsledek: y = a + b·x (platný po mp_fit_solve) */
    double   r;                    /* Pearson, -1..+1 */
    double   x0, y0;               /* střed akumulace = první bod (F-0169) */
    double   sx, sy, sxx, syy, sxy;/* akumulátory (x-x0, y-y0) — paměť O(1) */
    /* F-0173: lag-1 autokorelace reziduí, v POŘADÍ PŘIDÁVÁNÍ bodů (= čas).
     * Počítá se jedním průchodem ze součtů sousedních dvojic (reziduum je
     * lineární v X, Y, takže Σe_i·e_{i-1} jde rozepsat na tyto součty) —
     * ANALÝZA čte body z logu jen jednou (blokující QSPI). */
    double   px, py;               /* předchozí bod (centrovaný) */
    double   l_yy, l_xx, l_xy, l_yx;       /* ΣY_i·Y_{i-1}, ΣX_i·X_{i-1}, ΣX_i·Y_{i-1}, ΣY_i·X_{i-1} */
    double   l_ylead, l_ylag, l_xlead, l_xlag;  /* ΣY_i, ΣY_{i-1}, ΣX_i, ΣX_{i-1} (i >= 1) */
    double   rho;                  /* výsledek: lag-1 autokorelace reziduí (po mp_fit_solve) */
} mp_fit_t;

void mp_fit_reset(mp_fit_t *f);
void mp_fit_add(mp_fit_t *f, double x, double y);
/** Dopočítá a/b/r z akumulátorů. @return 1 = použitelné (n>=3 a rozptyl X > 0). */
int  mp_fit_solve(mp_fit_t *f);
/** Je směrnice statisticky průkazná? Dvoustranný t-test korelace na hladině 5 %:
 *  t = |r|·√df/√(1−r²) proti kritické hodnotě pro df (tabulka do 30, nad tím
 *  konzervativně 2,042). Volat až po úspěšném `mp_fit_solve`.
 *  🔴 F-0173: df = ⌊n_eff⌋ − 2, kde n_eff = n·(1−ρ)/(1+ρ) pro ρ > 0 (lag-1
 *  autokorelace reziduí; Santer et al. 2000). S df = n − 2 test předpokládal
 *  NEZÁVISLÁ rezidua — Vc a teplota z datalogu ale putují pomalu, a simulace
 *  (`docs/audit/sim/2026-09-26_ttest_autokorelace.js`) ukázala při 200 bodech
 *  bez driftu falešný „průkazný drift" v 63 % (AR(1) ρ = 0,9) a 91 % (náhodná
 *  procházka); s n_eff 7 % a 28 %. ⚠️ Náhodnou procházku přímka principiálně
 *  od driftu neodliší — „průkazné" tedy znamená „neodpovídá bílému ani slabě
 *  korelovanému šumu", ne „prokázaný lineární drift".
 *  Webové dvojče `fitSig` (SPA) musí dávat totéž (`tools/spa/stat_test.js`).
 *  @return 1 = průkazná, 0 = neprůkazná (nebo málo bodů / NaN). */
int  mp_fit_significant(const mp_fit_t *f);

/* Pure-logic unit test (perioda/nominál/jednotky/statistika/TFOM/filtr/
 * rozpočet nejistoty/proklad) — 1 = PASS. */
int mp_selftest(void);

#ifdef __cplusplus
}
#endif
