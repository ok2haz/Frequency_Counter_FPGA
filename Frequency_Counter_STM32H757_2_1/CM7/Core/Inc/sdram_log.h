#ifndef INC_SDRAM_LOG_H_
#define INC_SDRAM_LOG_H_

/**
 * @file    sdram_log.h
 * @brief   Datova cache mereni v SDRAM — dlouha PRESNA historie pro analyzu.
 *
 * PROC: dnesni statistika drzi jen decimacni pyramidu v RAM (`s_tr[]`/ADEV
 * stages) — ta je uzasne levna, ale je to ZTRATOVA komprese. Na Allanovu
 * odchylku pri dlouhych tau, spektrogram nebo proklad je potreba SUROVA rada
 * vzorku. Region ma **8 MB** (linker `SDRAM_LOG`), zaznam 32 B -> kapacita je
 * `SDRAM_LOG_CAP`, dnes **262 144 zaznamu** = pri ~4 mereních/s zhruba **18 h**.
 * ⚠️ Cislo tady je jen orientace — ZDROJ PRAVDY je `SDRAM_LOG_CAP` v .c; do
 * 2026-09-18 tu stalo „16 MB / 1 048 576 zaznamu po 16 B", tedy 4x vic, nez
 * region unese (audit F-0119, zbytek po F-0010).
 *
 * CO SE UKLADA: kmitocet v **µHz**, dopocteny z reciproke dvojice
 * `edges`/`gate_ns` (hi-res, ~7 platnych desetin — vic, nez nese zaokrouhlene
 * `x100000`). 1 µHz je hluboko pod rozlisenim TDC (~0,1 Hz), takze ulozeni
 * nic neztrati.
 *
 * ⚠️ PROC NE SUROVA DVOJICE `edges`/`gate_ns`: `edge_count` muze byt pocet
 * period DELENE vetve (/4) nebo neděleného signalu (emulator) — sam o sobe je
 * tedy DVOJZNACNY a ctenar by si musel nasobitel hadat. Presne to uz jednou
 * zpusobilo, ze `fpgasim on 10000000` ukazoval 40 MHz (commit a6c0128) a pri
 * psani teto cache se to zopakovalo. Nasobitel proto overuje
 * `fpga_freq_hires_mul()` PRI ZAPISU a do logu jde uz jednoznacne cislo.
 *
 * ⚠️ EPOCHA: `gate_ns` a priznak SIM jsou vlastnosti KONFIGURACE, ne vzorku —
 * drzi je `sdram_log_stat_t`, ne kazdy zaznam (usetri to 8 B/zaznam = dvojnasobna
 * historie). Zmena brany nebo prechod REAL<->SIM ring VYNULUJE, takze log nikdy
 * nemicha nesouměřitelné vzorky. Je to tataz politika, kterou uz ma web SPA
 * („buffer se zahodí při změně brány") i Allan/trend pyramida v screen_main.
 *
 * ⚠️ VLAKNA: jeden producent (FpgaTask, `sdram_log_put`) a libovolne mnoho
 * ctenaru (`sdram_log_get`/`_snapshot`). Ring je bezzamkovy — `head` se zvedne
 * AZ PO zapisu zaznamu (`__DMB()` mezi tim), takze ctenar nikdy neuvidi
 * rozepsany zaznam. Pri pretoceni muze byt nejstarsi zaznam prepsan pod rukama;
 * `sdram_log_get` to hlasi navratovou hodnotou 0.
 *
 * ⚠️ CACHE: region je MPU 3 = Normal WBWA (cacheable). Dokud plni CPU, je to
 * koherentni. **Az se log bude plnit SPI pres DMA (protokol v2, STATUS #62),
 * MUSI konzument pred ctenim volat `sdram_log_invalidate()`** — DMA obchazi
 * D-cache uplne stejne jako DMA2D u framebufferu.
 *
 * ⚠️ PAMET: `sdram_log_init()` region SAM OVERI (vzory + adresni aliasing).
 * Duvod: `membench` testuje aliasing jen do 2 MB, ale tenhle region zacina
 * na 0xC1000000 — tedy DALEKO nad overenym rozsahem. Kdyby se adresy opakovaly
 * (otevrene podezreni na pajku `FMC_A9`/`PF15`, viz CLAUDE.md), log by se tise
 * prepisoval a analyza by pocitala nesmysly. Pri selhani se log NEZAPNE.
 */

#include <stdint.h>

/* Priznaky v zaznamu (`flags`). */
#define SDRAM_LOG_F_A_VALID  (1u << 0)   /* kanal A nese platne mereni */
#define SDRAM_LOG_F_B_VALID  (1u << 1)   /* kanal B nese platne mereni */
#define SDRAM_LOG_F_STALE    (1u << 2)   /* SIGNAL_LOST / mrtvy link v okamziku vzorku */
#define SDRAM_LOG_F_SPIKE    (1u << 3)   /* okno TDC-poskozene (obri bin) -> konzument ho bere jako MEZERU v case, ne platny vzorek (jinak by stlacil Allan radu) */

/* Jeden vzorek = OBA kanaly. 32 B -> 262 144 zaznamu na 8 MB.
 * ⚠️ Velikost MUSI zustat mocnina 2 — index se pak maskuje, ne deli.
 * ⚠️ PROC oba kanaly v JEDNOM zaznamu (a ne dva ringy): mnou se ve stejnem
 * hradle, takze spolecny zaznam **zarucuje parovani** — bez nej by se rady pri
 * vypadku jednoho kanalu rozesly a fazi, pomer ani krizovou korelaci uz z toho
 * nespocitas. Dva samostatne ringy by mely tutez kapacitu a slabsi zaruku.
 * ⚠️ Do prechodu na dvoukanalovou desku plni jen kanal A; `flags` rekne, ktery
 * kanal je platny, takze stara i nova data jdou cist stejnym kodem. */
typedef struct {
    uint32_t seq;       /* SEQUENCE z FPGA ramce — z mezer v rade poznas vypadek */
    uint32_t t_ms;      /* HAL_GetTick() pri prijeti — hruba casova osa */
    uint64_t fa_uhz;    /* kanal A [µHz] s OVERENYM nasobitelem (viz hlavicka) */
    uint64_t fb_uhz;    /* kanal B [µHz]; 0 dokud neni dvoukanalova deska */
    uint32_t flags;     /* SDRAM_LOG_F_* */
    uint32_t reserved;  /* 0 — dorovnani na 32 B, misto pro budouci pole */
} sdram_log_rec_t;

/** Stav logu pro diagnostiku (UART `sdramlog`). */
typedef struct {
    uint8_t  ready;      /* 1 = pamet overena a log bezi */
    uint8_t  wrapped;    /* 1 = ring se uz pretocil (nejstarsi data prepsana) */
    uint8_t  sim;        /* 1 = obsah pochazi z emulatoru `fpgasim`, ne z FPGA */
    uint64_t gate_ns;    /* delka hradla teto epochy = tau0 pro Allanovu odchylku */
    uint32_t capacity;   /* kolik zaznamu se vejde */
    uint32_t count;      /* kolik jich je ulozenych (<= capacity) */
    uint32_t total;      /* kolik jich CELKEM proslo (roste i po pretoceni) */
    uint32_t dropped;    /* kolik se zahodilo, protoze log nebyl ready */
    char     fail[48];   /* proc se log nezapnul (prazdne = OK) */
} sdram_log_stat_t;

/** Overi pamet regionu a zapne log. Volat JEDNOU pred spustenim FpgaTasku.
 *  @return 1 = pamet OK a log bezi, 0 = region vadny -> log VYPNUTY (viz `fail`). */
int  sdram_log_init(void);

/** Ulozi jeden vzorek (vola VYHRADNE producent = FpgaTask). Levne: zapis 32 B.
 *
 *  Prevod ramce na `f_uhz` udela volajici pres `fpga_freq_hires_uhz()` — jediny
 *  zdroj pravdy o nasobiteli (viz fpga_freq.h).
 *
 *  `gate_ns` a `sim` jsou vlastnosti EPOCHY: pri jejich zmene se ring vynuluje,
 *  aby log nemichal nesouměřitelné vzorky. U `gate_ns` se ignoruje ppm kolisani
 *  (rozhoduje az zmena o >10 %, tedy skutecne prepnuti presetu brany). */
void sdram_log_put(uint32_t seq, uint64_t fa_uhz, uint64_t fb_uhz, uint32_t flags,
                   uint32_t t_ms, uint64_t gate_ns, uint8_t sim);

/** Precte `i`-ty NEJNOVEJSI zaznam (i=0 je posledni).
 *  @return 1 = platny, 0 = mimo rozsah nebo prepsan behem cteni. */
int  sdram_log_get(uint32_t i, sdram_log_rec_t *out);

/** Kopie souvisleho useku od `i`-teho nejnovejsiho smerem do minulosti.
 *  Rychlejsi nez `sdram_log_get` ve smycce (jedna kontrola konzistence).
 *  @return kolik zaznamu se skutecne zkopirovalo. */
uint32_t sdram_log_read_back(uint32_t i, sdram_log_rec_t *out, uint32_t n);

/** Aktualni stav (kapacita, pocet, chyby). */
void sdram_log_stat(sdram_log_stat_t *out);

/** Okno logu v ABSOLUTNICH indexech pro cteni „od kurzoru" (web `/api/raw`, STATUS #308 E).
 *  Absolutni index = poradi zaznamu od zacatku epochy (0, 1, 2, ...); na rozdil od „i-teho
 *  nejnovejsiho" se behem cteni NEPOSOUVA, takze klient muze navazat presne tam, kde skoncil.
 *  ⚠️ Kurzorem NENI `seq` z FPGA: ten se po resetu FPGA vrati na nulu a mezery v nem jsou legitimni
 *  (zmeskana mereni). `epoch` roste pri kazdem vynulovani ringu (zmena brany, REAL<->SIM, reset),
 *  absolutni indexy dvou epoch spolu nesouvisi. */
typedef struct {
    uint32_t epoch;      /* cislo epochy (>= 1 po prvnim zaznamu) */
    uint32_t head;       /* absolutni index za poslednim zaznamem (= pocet zaznamu epochy) */
    uint32_t oldest;     /* absolutni index nejstarsiho dostupneho (po pretoceni > 0) */
    uint64_t gate_ns;    /* brana epochy */
    uint8_t  sim;        /* 1 = emulator */
    uint8_t  ready;      /* 1 = log bezi */
} sdram_log_win_t;

/** Zkopiruje az `n` zaznamu CHRONOLOGICKY od absolutniho indexu `from` (vcetne); kdyz je `from`
 *  starsi nez nejstarsi dostupny, zacne nejstarsim (`*first` to ukaze). Jen cte, producenta neblokuje.
 *  @return pocet zkopirovanych (0 = nic noveho, nebo producent prepsal ctena data / zmenil epochu
 *          behem cteni — pak `w->epoch` nese aktualni hodnotu a klient se zepta znovu). */
uint32_t sdram_log_read_abs(uint32_t from, sdram_log_rec_t *out, uint32_t n,
                            uint32_t *first, sdram_log_win_t *w);

/** Pozada o zahozeni obsahu (index na nulu). Data se nemazou, jen prestanou byt
 *  viditelna. NEBLOKUJE a NENULUJE hned: pozadavek zkonzumuje AZ PRODUCENT
 *  (`sdram_log_put`) s pristim vzorkem — tim `head` zustava ve vlastnictvi jedine
 *  ulohy, jak tvrdi kontrakt VLAKNA vyse (audit F-0118).
 *  ⚠️ Kdyz producent nebezi (mrtvy SPI link, zastavene mereni), reset se NEPROVEDE
 *  nikdy — volajici to pozna pres `sdram_log_reset_done()`. */
void sdram_log_reset_request(void);

/** @return 1 = pozadavek na reset uz producent zkonzumoval (nebo zadny nebyl),
 *          0 = jeste ceka. Pro timeout u volajiciho. */
int  sdram_log_reset_done(void);

/** Posledni instance: vynuluje index PRIMO z volajiciho.
 *  🔴 VEDOME porusuje invariant „jeden zapisovatel `head`", takze se smi pouzit
 *  jen kdyz je DOLOZENO, ze producent nedobehl (timeout po
 *  `sdram_log_reset_request`) — a volajici to MUSI ohlasit uzivateli, aby
 *  „vynulovano" neznamenalo dvakrat neco jineho. */
void sdram_log_reset_force(void);

/** Zneplatni D-cache nad celym logem. ⚠️ Nutne JEN kdyz log plni DMA
 *  (protokol v2) — pri plneni z CPU je to zbytecne. */
void sdram_log_invalidate(void);

/** V5 (audit A2): overlapping ADEV/MDEV/HDEV s krokem tau0' nad CELOU historii logu, vypise tabulku (UART `allan log`).
 *  Blokuje ~0,3 s -> VYHRADNE z UartTasku. @return 1 = vypsano. */
int  sdram_log_allan_report(void);

/** Pure-logic selftest indexovani ringu (bez SDRAM, bezi i bez HW) + proudoveho Allanu.
 *  @return 1 = PASS. */
int  sdram_log_selftest(void);

/* ── Uloziste jen s druhym cipem U3 (sdram_map.h). Bez U3 jsou vsechna volani bez ucinku a stat hlasi ready 0. ── */
#include "fpga_v3.h"

/** Kruh segmentu v3: kazdy zaznam z ramce (L = 25/10 ms, oba kanaly). Producent VYHRADNE FpgaTask. */
#define SEG_LOG_F_GAP  0x01u     /* pred timto zaznamem je mezera (ztrata souvislosti v prijmu) */
typedef struct { uint8_t raw[31]; uint8_t stm; } seg_log_rec_t;
typedef struct { uint8_t ready; uint32_t capacity, count, total, gaps; } seg_log_stat_t;
void seg_log_put(const fpga_v3_rec_t *r, int gap);
int  seg_log_get(uint32_t i, fpga_v3_rec_t *out, uint8_t *stm);   /* i = 0 nejnovejsi; 0 = neni / prepsano */
void seg_log_stat(seg_log_stat_t *s);
/** Zaznam podle absolutniho poradi (0 = prvni od startu; `total` ze stat je o jednu vic nez nejnovejsi). 0 = neni. */
int  seg_log_get_abs(uint32_t seq, fpga_v3_rec_t *out, uint8_t *stm);

/* ── Stroj casu (STATUS #473, `tmach.h`): udalosti a prehled nad kruhem segmentu. Zapisuje VYHRADNE `tmach_service`
 * (defaultTask); cteni kopiruje pod kritickou sekci. */
#include "tmach.h"
void     tmach_service(void);                  /* defaultTask ~100 Hz */
void     tmach_reset(void);                    /* zadost: vynuluje udalosti i prehled v pristim tiku */
uint32_t tmach_event_total(void);
uint32_t tmach_since_s(void);                  /* jak dlouho se sleduje [s]; 0 = jeste ne */
void     tmach_wiggle_keepalive(void);         /* okno VIKLOTEST je otevrene (platnost 1,5 s) -> pipat */
void     tmach_counts(uint32_t cnt[2][6], uint32_t lost[2], uint8_t state[2]);   /* od startu; stav viz tm_channel_state */

/* ── Vysetrovatel vlivu (STATUS #475, `vliv.h`): stridave prepina jeden vliv (poradi bloku Thue-Morse) a meri
 * posun faze A a B. Bezi v `vliv_service` (defaultTask); po dobu pokusu meri oba kanaly, neuklada se nastaveni,
 * nestmiva se displej a neprehravaji se zvukove alarmy. */
enum { VL_F_JAS = 0, VL_F_CLK67, VL_F_CLK45, VL_F_PIPAK, VL_F_DUAL, VL_FACTORS };
typedef struct {
    uint8_t  dir;                 /* co se menilo (viz `vliv_dir_now`) */
    uint8_t  done, n[2];          /* 1 = vysledek, 2 = zadny kanal nema signal; platne bloky po kanalu (0 = bez) */
    float    mean[2], ci[2];      /* efekt [s] a polovina 95% intervalu [s] */
    uint32_t t_ms;                /* HAL_GetTick dokonceni */
} vliv_res_t;
typedef struct {
    uint8_t  running, factor, state, nb, k;    /* k = rozpracovany blok; 0xFF = priprava (ustaleni, f0) */
    uint32_t left_s;                             /* zbyva [s] */
} vliv_stat_t;
const char *vliv_name(uint8_t f, uint8_t dir);        /* popis zmeny, na kterou se vztahuje znamenko */
uint8_t vliv_dir_now(uint8_t f);                        /* jas: 1 = ztlumit; CLK: 1 = vypnout; jinak 0 */
int  vliv_start(uint8_t factor, uint8_t nb);          /* nb = 16/32/64 bloku; 0 ok, 1 bezi, 2 neni U3, 3 zvuk vyp */
void vliv_stop(void);
int  vliv_running(void);
int  vliv_quiet(void);                                  /* bezi nebo prave skoncil: zvukove alarmy mlci */
int  vliv_dual_override(void);                          /* -1 = neridi, 0/1 = merit jeden / oba kanaly */
void vliv_get(vliv_stat_t *s);
void vliv_result(uint8_t factor, vliv_res_t *r);
void vliv_service(void);                                /* defaultTask ~100 Hz */
int  vliv_block(uint8_t k, uint8_t *state, double *a_s, double *b_s);   /* hodnoty bloku posledniho pokusu; 0 = konec */
int      tmach_event(uint32_t back, tm_event_t *out);     /* 0 = nejnovejsi */
int      tmach_bin(uint32_t back, tm_bin_t *out);         /* 1 = posledni uzavreny bod (TM_BIN_MS) */

/** Zapisy do U3 se behem DMA2D odkladaji (podteceni LTDC, STATUS #429). `service` dopise
 *  frontu, kdyz DMA2D nebezi; vola ho VYHRADNE FpgaTask (producent). `stat` = pocitadla. */
void sdram_log_u3_service(void);
void sdram_log_u3_stat(uint32_t *deferred, uint32_t *forced);
/** Pozastavi (1) / uvolni (0) zapisy do U3; mezitim jdou do fronty (64 zaznamu logu, 256 segmentu = ~6,4 s) a cteni nevrati nic. Jen kratce. */
void sdram_log_u3_hold(int on);

/** Historie GPSDO po 1 s: jeden zaznam na prijaty interval 1PPS. Producent VYHRADNE defaultTask (gpsdo_tick). */
typedef struct {
    uint32_t t_s;        /* uptime [s] */
    int32_t  e_ps;       /* chyba periody intervalu po korekci sawtooth [ps] (kladna = OCXO rychly) */
    uint32_t code_q8;    /* bity 23:0 = kod DAC [LSB/256], bity 31:24 = stav smycky (GPSDO_*) */
    uint16_t n_s;        /* delka intervalu [s] (1 = bez mezery) */
    uint16_t flags;      /* bit0 = smycka zapnuta */
} shist_rec_t;
void     shist_put(const shist_rec_t *r);
int      shist_get(uint32_t i, shist_rec_t *out);   /* i = 0 nejnovejsi */
uint32_t shist_count(uint32_t *capacity);

/** Kopie hlubokeho RAW z FPGA (UartTask: `fpga raw a|b deep N`). */
typedef struct { uint8_t ready, ch; uint32_t n, over, capacity, t_ms; } raw_buf_stat_t;
int  raw_buf_begin(uint8_t ch, uint32_t t_ms);
void raw_buf_add(uint64_t mark_ps);
int  raw_buf_get(uint32_t i, uint64_t *mark_ps);
void raw_buf_stat(raw_buf_stat_t *s);


#endif /* INC_SDRAM_LOG_H_ */
