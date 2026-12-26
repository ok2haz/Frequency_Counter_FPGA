/**
 * @file    sdram_log.c
 * @brief   Datova cache mereni v SDRAM (viz sdram_log.h pro zduvodneni a smlouvu).
 */

#include "sdram_log.h"
#include "main.h"          /* SCB_InvalidateDCache_by_Addr, __DMB */
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "cmsis_os.h"      /* osDelay v `sdram_log_allan_report` (UartTask) */
#include "FreeRTOS.h"
#include "task.h"          /* taskENTER_CRITICAL: kopie udalosti a bodu stroje casu */
#include "fmc.h"           /* g_sdram2_state: je osazen druhy cip U3? */
#include "sdram_map.h"     /* rozdeleni SDRAM podle osazeni U3 */
#include "fpga_v3.h"       /* fpga_v3_rec_t, pack/unpack pro kruh segmentu */
#include "sram1.h"         /* SRAM1_BSS: stav stroje casu */
#include "si5356.h"        /* g_si_gen_epoch: zasah do generatoru */
#include "freertos_shared.h"   /* g_ui_cfg: zasah do nastaveni */
#include "fpga_freq.h"     /* fpga_freq_tdccal_info: rekalibrace TDC v case udalosti */
#include "alarm.h"         /* alarm_wiggle: viklotest; alarm_hum: vysetrovatel */
#include "vliv.h"          /* vypocty vysetrovatele vlivu */
#include "pow10i.h"

/* Hranice regionu z linkeru (sekce `.measlog` v STM32H757BITX_FLASH.ld). Adresa
 * se ZAMERNE nepise natvrdo — kdyz se region v linkeru posune nebo zmensi, kod
 * se prizpusobi a linker hlida preteceni.
 * ⚠️ Sekce NESMI zacinat na `.sdram` — sekce `.sdram` v linkeru ma wildcard
 * `*(.sdram*)`, ktery by ji spolkl driv a 16MB pole by skoncilo v 8MB regionu. */
extern uint32_t _smeaslog;
extern uint32_t _emeaslog;

/* Vlastni uloziste v te sekci. Velikost = cely region minus zarovnani.
 * ⚠️ Pole je deklarovane pres sekci, ne pres pevnou adresu — jinak by linker
 * o obsazenosti regionu nevedel. */
#define SDRAM_LOG_BYTES   (8u * 1024u * 1024u)                           /* U2 `.measlog` (bez U3) */
#define SDRAM_LOG_CAP     (SDRAM_LOG_BYTES / sizeof(sdram_log_rec_t))   /* 262 144 */

static sdram_log_rec_t s_buf_u2[SDRAM_LOG_CAP]
    __attribute__((section(".measlog"), aligned(32)));

/* Skutecne uloziste logu (sdram_map.h): bez U3 `s_buf_u2` (8 MB), s U3 16 MB na SDRAM_MAP_LOG_U3 a `.measlog` U2 se
 * deli na historii GPSDO a kopii RAW. Voli `place()` podle detekce z `MX_FMC_Init` (pred schedulerem), takze kazde
 * volani vybere totez a `s_cap` se za behu nemeni. Kapacita je vzdy mocnina 2 (index se maskuje). */
static sdram_log_rec_t *s_buf   = s_buf_u2;
static uint32_t         s_cap   = SDRAM_LOG_CAP;
static uint32_t         s_bytes = SDRAM_LOG_BYTES;
static void place(void)
{
    if (g_sdram2_state == SDRAM2_PRESENT) {
        s_buf = (sdram_log_rec_t *)SDRAM_MAP_LOG_U3; s_bytes = SDRAM_MAP_LOG_U3_BYTES;
    } else {
        s_buf = s_buf_u2; s_bytes = SDRAM_LOG_BYTES;
    }
    s_cap = s_bytes / (uint32_t)sizeof(sdram_log_rec_t);
}
_Static_assert(((SDRAM_MAP_LOG_U3_BYTES / 32u) & (SDRAM_MAP_LOG_U3_BYTES / 32u - 1u)) == 0u, "kapacita U3 neni mocnina 2");

/* ⚠️ Kapacita MUSI byt mocnina 2 — index se pak maskuje, ne deli. Delenim by
 * kazdy zapis stal ~20 cyklu navic a `put` bezi v FpgaTasku. */
_Static_assert((SDRAM_LOG_CAP & (SDRAM_LOG_CAP - 1u)) == 0u,
               "SDRAM_LOG_CAP musi byt mocnina 2 (index se maskuje)");
_Static_assert(sizeof(sdram_log_rec_t) == 32u, "zaznam musi zustat 32 B (oba kanaly)");

static volatile uint32_t s_head;      /* kolik zaznamu CELKEM proslo (nikdy neklesa) */
static volatile uint32_t s_dropped;   /* zahozeno, protoze log nebyl ready */
/* Cislo epochy pro cteni od kurzoru (`sdram_log_read_abs`): roste s kazdym vynulovanim `s_head`.
 * Zapisuje ho ten, kdo nuluje `s_head` (producent; vyjimka `sdram_log_reset_force`, viz .h). */
static volatile uint32_t s_epoch;
/* Pozadavek na vynulovani z CIZI ulohy. Zapisuje ho kdokoli, konzumuje VYHRADNE
 * producent v `sdram_log_put` — tim zustane `s_head` v rukach jedine ulohy
 * (audit F-0118, vzor `g_membench_req`). */
static volatile uint8_t  s_reset_req;
static uint8_t  s_ready;
static uint8_t  s_sim;       /* 1 = obsah je z emulatoru `fpgasim` (viz sdram_log_put) */
static uint64_t s_gate_ns;   /* brana teto epochy = tau0; zmena vynuluje ring */
static char     s_fail[48];

/* ── Zapis do U3 jen mimo beh DMA2D (STATUS #429, L-0335) ──────────────────────
 * Zmereno 2026-12-20 na rev. 2.1: pristup CPU do U3 (SDNE1) v dobe, kdy DMA2D
 * kopiruje v U2 (copy-forward) a LTDC soucasne cte snimek z U2, podtece FIFO LTDC.
 * Kruh segmentu (40 zaznamu/s) dal ~22 podteceni na 1000 flipu, po zablokovani
 * zapisu do U3 0; samotne zapnuti banky 2 i obnova obou cipu podteceni nezpusobi.
 * Proto se zaznam do U3 pri bezicim DMA2D jen zaradi do fronty v interni RAM
 * a zapise se, az DMA2D skonci. Producent je FpgaTask (Normal) a DMA2D spousti
 * UiTask (BelowNormal), takze behem zapisu novy prenos nezacne.
 * ⚠️ U3 je WBWA cacheovatelny: zapsany radek se hned zapise zpet (`clean`), jinak
 * by se do U3 zapsal az pri vyhozeni z cache — v nahodnou chvili, i behem DMA2D. */
static uint32_t s_u3_deferred;   /* zaznamu odlozenych kvuli DMA2D */
static uint32_t s_u3_forced;     /* zapsano i behem DMA2D (plna fronta) */

/* Pozastaveni zapisu do U3 (UART `sdram banks`, v1.5.1): zapisy jdou do fronty jako pri DMA2D, test tak muze obsah
 * oblasti ulozit, prepsat vzorem a vratit, aniz by mu do ni FpgaTask zapsal. */
static volatile uint8_t s_u3_hold;
void sdram_log_u3_hold(int on) { s_u3_hold = on ? 1u : 0u; __DMB(); }

/* F-0344: po dobu pozastaveni muze byt v U3 testovaci vzor, cteni proto nevrati nic (ctenar se zepta znovu). Testuje se
 * pred kopii i po ni, protoze pozastaveni muze prijit behem ni. */
static int u3_unreadable(void) { return s_u3_hold != 0u; }
static int log_unreadable(void) { return s_buf != s_buf_u2 && u3_unreadable(); }

static int u3_busy(void) { return s_u3_hold || (DMA2D->CR & DMA2D_CR_START) != 0u; }

/* Zaznam 32 B zarovnany na 32 B = jeden radek cache. */
static void u3_line_done(volatile void *p)
{
    SCB_CleanDCache_by_Addr((uint32_t *)(uintptr_t)p, 32);
}

void sdram_log_u3_stat(uint32_t *deferred, uint32_t *forced)
{
    if (deferred) *deferred = s_u3_deferred;
    if (forced)   *forced   = s_u3_forced;
}

/* ── Overeni pameti regionu ───────────────────────────────────────────────────
 * `membench` testuje adresni aliasing jen do 2 MB, ale tenhle region zacina az
 * na 0xC1000000. Kdyby se adresy opakovaly (otevrene podezreni na pajku
 * `FMC_A9`/`PF15`), log by se tise prepisoval a analyza by pocitala nesmysly —
 * coz je HORSI nez log nemit. Proto se pri initu region overi a pri selhani
 * se log NEZAPNE.
 *
 * Testuje se:
 *   1) ADRESNI ALIASING pres CELY region — do ruznych mocnin 2 se zapise ruzna
 *      hodnota a pak se VSECHNY zkontroluji. Kdyby dve adresy byly tataz bunka,
 *      pozdejsi zapis prepise drivejsi a kontrola to chytne.
 *   2) DATOVE LINKY na nekolika mistech (0x00/0xFF/0x55AA/adresa-v-adrese).
 * ⚠️ Cte se `volatile` + s cache maintenance, jinak by verify mohl cist z cache
 * misto z SDRAM a vadu by NIKDY neodhalil (stejna past jako u membenche). */
/* Sondy = mocniny 2 od 32 B po polovinu regionu (8 B slova: 2^3 .. 2^21 slova).
 * ⚠️ Pocet MUSI dosahnout az na konec regionu. Puvodni hodnota 12 pokryvala jen
 * 2^3..2^14 slov = 64 kB, takze test hlasil "bez aliasu", aniz by se vubec podival
 * do pasma, kde se alias PODEZIRA (2 MB, pajka FMC_A9/PF15) — dokonale falesne
 * uklidneni. `_Static_assert` nize to uz nedovoli. */
#define ALIAS_PROBES 24u

/* Vynuti pruchod do SDRAM pro JEDNO slovo. ⚠️ Zamerne se NEudrzuje cache nad
 * celym regionem — 16 MB je 524288 cache-line operaci a delalo by se to pri
 * kazdem vzoru zbytecne. Sonda se dotyka jen par slov, takze staci jejich
 * radky. Bez teto udrzby by verify cetl z D-cache misto z SDRAM a vadu by
 * NIKDY neodhalil (tataz past, pred kterou varuje membench). */
static void flush_word(volatile uint32_t *p)
{
    __DSB();
    SCB_CleanDCache_by_Addr((uint32_t *)(void *)p, 4);
    SCB_InvalidateDCache_by_Addr((uint32_t *)(void *)p, 4);
    __DSB();
}

/* 2^3 (32 B) az 2^20 slov (4 MB) = 18 sond pri 8MB regionu; 24 necha rezervu.
 * Podminka nize je odvozena od SDRAM_LOG_BYTES — pri zvetseni regionu ji zvys. */
_Static_assert((3u + ALIAS_PROBES) >= 21u,
               "ALIAS_PROBES nedosahne na konec regionu — alias by zustal neodhaleny");

/* ── Alias na FRAMEBUFFERY ────────────────────────────────────────────────────
 * Kontrola vyse hleda opakovani adres UVNITR regionu. Kdyby ale mel cip mensi
 * skutecnou kapacitu, nez predpokladame, mohla by se 0xC1000000 mapovat rovnou
 * na 0xC0000000 = FB0 a log by prepisoval OBRAZ (a obraz log). To je nejdrazsi
 * mozny nasledek, tak se testuje zvlast.
 * Sonda je REVERZIBILNI: puvodni slovo FB se vzdy vrati.
 * ⚠️ Bezi soubezne s kreslenim UiTasku, takze kdyby prave do toho slova zapsal,
 * vratime o snimek stary pixel v levem hornim rohu. Jeden pixel, jednou pri
 * bootu — a kdyby alias existoval, je obraz rozbity uz tak jako tak. */
/* ⚠️ Pohled na region po 32bitovych SLOVECH (test pameti + cache maintenance).
 * `may_alias` tu NENI kosmetika: `s_buf` je pole `sdram_log_rec_t`, takze pristup
 * pres `uint32_t*` je z pohledu normy poruseni strict-aliasing pravidel — hlasi to
 * `-Wstrict-aliasing=2` z auditniho receptu (CLAUDE.md „Staticky audit"). U testu
 * pameti je „syrova slova" prave ten zamer, takze se kompilatoru rekne pravda:
 * tenhle ukazatel smi alias cokoli. Bez toho smi GCC povazovat zapis pres slovo za
 * nesouvisejici se zaznamy — a prave na tom by test aliasu tise prestal fungovat. */
typedef uint32_t __attribute__((may_alias)) sdram_word_t;

/* ⚠️ NEJEN framebuffery (audit F-0117): `.sdram` (bg_cache, glyph atlas) lezi
 * od logu presne 8 MB, tedy JEDEN adresni bit (HADDR[23]) — a poskozeny
 * bg_cache se projevi jako problikavani cele plochy, protoze se zapisuje
 * jednou v `screen_main_init()` a pak uz jen cte. Presne ten symptom se
 * v tomhle projektu hledal tri kola ve vykreslovacim kodu (STATUS #138/#141),
 * takze vynechat ho z teto kontroly by bylo to nejdrazsi mozne opomenuti. */
static int aliases_reserved_sdram(void)
{
    static const struct { uint32_t addr; const char *name; } REG[] = {
        { 0xC0000000u, "FB0"    },
        { 0xC0100000u, "FB1"    },
        { 0xC0200000u, "FB2"    },
        { 0xC0300000u, "canvas" },
        { 0xC0800000u, ".sdram" },   /* bg_cache, glyph atlas, g_mask_a/b */
    };
    volatile sdram_word_t *log0 = (volatile sdram_word_t *)(void *)s_buf;
    for (unsigned i = 0; i < sizeof REG / sizeof REG[0]; i++) {
        volatile uint32_t *fb = (volatile uint32_t *)(uintptr_t)REG[i].addr;
        flush_word(fb);
        uint32_t save = *fb;
        *log0 = ~save;                      /* zarucene jina hodnota nez v cili */
        flush_word(log0);
        flush_word(fb);
        int hit = (*fb != save);
        *fb = save;                         /* vratit VZDY, i pri nalezu */
        flush_word(fb);
        if (hit) {
            snprintf(s_fail, sizeof s_fail, "ALIAS na %s (0x%08lX)!",
                     REG[i].name, (unsigned long)REG[i].addr);
            return 1;
        }
    }
    return 0;
}

static int region_selfcheck(void)
{
    volatile sdram_word_t *base = (volatile sdram_word_t *)(void *)s_buf;
    const uint32_t words = s_bytes / 4u;

    if (aliases_reserved_sdram()) return 0;

    /* 1) ADRESNI ALIASING pres cely region: na kazdou mocninu 2 jina hodnota,
     * pak se VSECHNY zkontroluji. Kdyby dve adresy byly tataz bunka, pozdejsi
     * zapis prepise drivejsi a kontrola to chytne. */
    uint32_t offs[ALIAS_PROBES];
    uint32_t n = 0;
    for (uint32_t off = 8u; off < words && n < ALIAS_PROBES; off <<= 1) offs[n++] = off;
    base[0] = 0xA5A5FFFFu;
    for (uint32_t i = 0; i < n; i++) base[offs[i]] = 0xA5A50000u + i;
    flush_word(&base[0]);
    for (uint32_t i = 0; i < n; i++) flush_word(&base[offs[i]]);
    if (base[0] != 0xA5A5FFFFu) {
        snprintf(s_fail, sizeof s_fail, "zapis/cteni selhalo @+0");
        return 0;
    }
    for (uint32_t i = 0; i < n; i++) {
        if (base[offs[i]] != 0xA5A50000u + i) {
            snprintf(s_fail, sizeof s_fail, "ADRESY SE OPAKUJI po %lu kB",
                     (unsigned long)(offs[i] * 4u / 1024u));
            return 0;
        }
    }

    /* 2) DATOVE LINKY — vzory na nekolika mistech regionu (stuck-at, zkraty). */
    static const uint32_t PAT[] = { 0x00000000u, 0xFFFFFFFFu, 0x55555555u, 0xAAAAAAAAu };
    const uint32_t spots[] = { 0u, words / 4u, words / 2u, words - 1u };
    for (unsigned p = 0; p < sizeof PAT / sizeof PAT[0]; p++) {
        for (unsigned k = 0; k < sizeof spots / sizeof spots[0]; k++) {
            base[spots[k]] = PAT[p];
            flush_word(&base[spots[k]]);
        }
        for (unsigned k = 0; k < sizeof spots / sizeof spots[0]; k++)
            if (base[spots[k]] != PAT[p]) {
                snprintf(s_fail, sizeof s_fail, "vzor 0x%08lX selhal @+%lu kB",
                         (unsigned long)PAT[p], (unsigned long)(spots[k] * 4u / 1024u));
                return 0;
            }
    }
    return 1;
}

static void ext_init(void);

int sdram_log_init(void)
{
    s_head = 0; s_dropped = 0; s_ready = 0; s_sim = 0; s_gate_ns = 0; s_fail[0] = '\0';

    place();
    /* Pojistka proti rozjeti linkeru a kodu (jen pro log v U2). */
    if (s_buf == s_buf_u2 &&
        (uint32_t)(uintptr_t)&_emeaslog - (uint32_t)(uintptr_t)&_smeaslog < SDRAM_LOG_BYTES) {
        snprintf(s_fail, sizeof s_fail, "linker region mensi nez buffer");
        return 0;
    }
    if (!region_selfcheck()) return 0;

    s_ready = 1;
    ext_init();   /* s U3: kruh segmentu, historie GPSDO po 1 s, kopie RAW (sdram_map.h) */
    return 1;
}

/* Zmenila se brana natolik, ze uz to neni tataz epocha? `gate_time_ns` z ramce
 * kolisa o ppm (250046966 vs 250048179), takze porovnavat na rovnost by ring
 * mazalo pri KAZDEM vzorku. Prah 10 % bezpecne oddeli presety brany
 * (0,1 / 1 / 10 / 100 s) od toho kolisani. */
static int gate_changed(uint64_t a, uint64_t b)
{
    if (a == 0u || b == 0u) return a != b;
    uint64_t d = (a > b) ? (a - b) : (b - a);
    return d * 10u > ((a < b) ? a : b);
}

static uint32_t epoch_step(uint32_t e);   /* nize u rec_still_valid (F-0238) */

static void log_write(uint32_t seq, uint64_t fa_uhz, uint64_t fb_uhz, uint32_t flags,
                      uint32_t t_ms, uint64_t gate_ns, uint8_t sim)
{
    /* Pozadavek na reset z cizi ulohy — konzumuje ho VYHRADNE producent, aby
     * `s_head` nemel dva zapisovatele (audit F-0118). Musi to byt PRED `h = s_head`
     * nize, jinak by prave vznikl ten race, ktery to ma odstranit. */
    if (s_reset_req) { s_reset_req = 0u; s_head = 0; }
    /* Zmena epochy (REAL<->SIM nebo jina brana) zahodi obsah: nesouměřitelné
     * vzorky se nesmi michat — jinak by Allan pocital pres dve ruzna tau0 a
     * vysledek by vypadal duveryhodne a byl spatne. Tataz politika jako
     * u Allan/trend pyramidy v screen_main a u bufferu ve web SPA. */
    sim = sim ? 1u : 0u;
    if (sim != s_sim || gate_changed(gate_ns, s_gate_ns)) {
        s_sim = sim; s_gate_ns = gate_ns; s_head = 0;
    }
    if (s_head == 0u) {           /* prvni zaznam epochy (i po startu) -> ctenar od kurzoru pozna novou radu */
        uint32_t e = s_epoch;
        /* 🔴 F-0238: `s_epoch` je v .bss, takze by kazdy boot zacinal epochou 1 a klient navazujici kurzorem by po
         * restartu desky nepoznal, ze jde o jinou radu. Prvni epocha po startu se proto bere z cyklu CPU v okamziku
         * PRVNIHO mereni: FPGA meri nezavisle na bootu STM32, takze tento okamzik je nahodny v radu stovek ms
         * (~1e8 cyklu). DWT bezi od bootu (bootled/runtime stats); kdyby nebezel, vyjde 1 jako drive. */
        if (e == 0u) { e = DWT->CYCCNT * 2654435761u; e ^= e >> 15; }
        s_epoch = epoch_step(e);
    }
    uint32_t h = s_head;
    sdram_log_rec_t *r = &s_buf[h & (s_cap - 1u)];
    r->seq = seq; r->t_ms = t_ms;
    r->fa_uhz = fa_uhz; r->fb_uhz = fb_uhz;
    r->flags = flags;   r->reserved = 0;
    if (s_buf != s_buf_u2) u3_line_done(r);   /* v U3: radek hned zpet, viz u3_busy() */
    __DMB();                 /* zaznam viditelny PRED zvednutim head (viz .h) */
    s_head = h + 1u;
}

/* Fronta zaznamu, ktere prisly behem DMA2D (jen pri logu v U3, viz u3_busy()). */
typedef struct { uint32_t seq, flags, t_ms; uint64_t fa, fb, gate; uint8_t sim; } log_q_t;
#define LOG_Q 64u   /* v1.5.1: 4 zaznamy/s -> 16 s; pokryje i pozastaveni pri `sdram banks` */
static log_q_t  s_log_q[LOG_Q];
static uint32_t s_log_qr, s_log_qn;

static void log_drain(int force)
{
    while (s_log_qn != 0u && (force || !u3_busy())) {
        const log_q_t *q = &s_log_q[s_log_qr];
        log_write(q->seq, q->fa, q->fb, q->flags, q->t_ms, q->gate, q->sim);
        s_log_qr = (s_log_qr + 1u) % LOG_Q; s_log_qn--;
    }
}

void sdram_log_put(uint32_t seq, uint64_t fa_uhz, uint64_t fb_uhz, uint32_t flags,
                   uint32_t t_ms, uint64_t gate_ns, uint8_t sim)
{
    if (!s_ready) { s_dropped++; return; }
    if (s_buf != s_buf_u2) {                    /* log v U3: nezapisovat behem DMA2D */
        log_drain(0);
        if (s_log_qn != 0u || u3_busy()) {
            if (s_log_qn == LOG_Q) { log_drain(1); s_u3_forced++; }
            log_q_t *q = &s_log_q[(s_log_qr + s_log_qn) % LOG_Q];
            q->seq = seq; q->flags = flags; q->t_ms = t_ms;
            q->fa = fa_uhz; q->fb = fb_uhz; q->gate = gate_ns; q->sim = sim;
            s_log_qn++; s_u3_deferred++;
            return;
        }
    }
    log_write(seq, fa_uhz, fb_uhz, flags, t_ms, gate_ns, sim);
}

/* Je zkopirovany zaznam s absolutnim indexem `a` jeste platny, kdyz po kopii hlava ukazuje `head`?
 * 🔴 F-0237: slot zaznamu `a` prepisuje zapis indexu `a + CAP` a ten probiha, kdyz `s_head == a + CAP`
 * (hlava se zvedne az PO zapisu). Neplatne je proto uz `head - a >= CAP`, ne az `> CAP` — drive projel
 * rozepsany nejstarsi zaznam jako platny. Ciste, kryje selftest. */
static int rec_still_valid(uint32_t head, uint32_t a)
{
    return (head - a) < s_cap;
}

/* Dalsi cislo epochy: 1..2^30-1, nikdy 0 (0 = "klient nezna"). Strop 2^30: CM4 parsuje `epoch` z URL pres
 * `atol` (long = 32 b), takze cislo musi zustat kladne i po mnoha epochach. Ciste, kryje selftest. */
static uint32_t epoch_step(uint32_t e)
{
    e = (e + 1u) & 0x3FFFFFFFu;
    return e ? e : 1u;
}

/* Prevede "i-ty nejnovejsi" na absolutni index; 0 = mimo rozsah. */
static int idx_of(uint32_t head, uint32_t i, uint32_t *abs_out)
{
    uint32_t have = (head < s_cap) ? head : s_cap;
    if (i >= have) return 0;
    *abs_out = head - 1u - i;
    return 1;
}

int sdram_log_get(uint32_t i, sdram_log_rec_t *out)
{
    if (!s_ready || out == NULL || log_unreadable()) return 0;
    uint32_t h = s_head, abs;
    if (!idx_of(h, i, &abs)) return 0;
    *out = s_buf[abs & (s_cap - 1u)];
    __DMB();                 /* kopie dat PRED kontrolou hlavy (prekladac nesmi cteni s_buf presunout za ni) */
    /* Producent mohl mezitim prepsat prave tenhle (nejstarsi) zaznam. */
    if (!rec_still_valid(s_head, abs) || log_unreadable()) return 0;
    return 1;
}

uint32_t sdram_log_read_back(uint32_t i, sdram_log_rec_t *out, uint32_t n)
{
    if (!s_ready || out == NULL || n == 0u || log_unreadable()) return 0;
    uint32_t h = s_head, abs;
    if (!idx_of(h, i, &abs)) return 0;
    /* ⚠️ Dolni mez cteni: po pretoceni uz nejstarsi platny zaznam NENI index 0,
     * ale `h - CAP`. Bez teto meze by se cetlo pod nej (do dat, ktera producent
     * uz prepsal) a zaverecna kontrola by pak zahodila CELOU davku misto toho,
     * aby vratila platnou cast. */
    uint32_t oldest = (h > s_cap) ? (h - s_cap) : 0u;
    uint32_t got = 0;
    while (got < n) {
        uint32_t a = abs - got;
        out[got++] = s_buf[a & (s_cap - 1u)];
        if (a == oldest) break;                   /* dosli jsme na nejstarsi platny */
    }
    __DMB();                 /* kopie dat PRED kontrolou hlavy */
    /* Jedna kontrola na konci: prepsal producent behem cteni neco, co jsme vzali? */
    if (!rec_still_valid(s_head, abs - (got - 1u)) || log_unreadable()) return 0;
    return got;
}

/* Okno [oldest, head) v absolutnich indexech; ciste, kryje selftest. */
static void win_of(uint32_t head, uint32_t *oldest)
{
    *oldest = (head > s_cap) ? (head - s_cap) : 0u;
}

uint32_t sdram_log_read_abs(uint32_t from, sdram_log_rec_t *out, uint32_t n,
                            uint32_t *first, sdram_log_win_t *w)
{
    uint32_t ep = s_epoch;
    uint32_t h  = s_head;
    uint32_t lo;
    win_of(h, &lo);
    if (w != NULL) {
        w->epoch = ep; w->head = h; w->oldest = lo;
        w->gate_ns = s_gate_ns; w->sim = s_sim; w->ready = s_ready;
    }
    if (first != NULL) *first = (from < lo) ? lo : from;
    if (!s_ready || out == NULL || n == 0u || log_unreadable()) return 0;
    uint32_t a0 = (from < lo) ? lo : from;
    if (a0 >= h) return 0;                        /* nic noveho */
    uint32_t got = h - a0;
    if (got > n) got = n;
    for (uint32_t k = 0; k < got; k++) out[k] = s_buf[(a0 + k) & (s_cap - 1u)];
    __DMB();
    /* Behem kopie mohl producent (a) prepsat nejstarsi ctene zaznamy po pretoceni, nebo (b) zahajit
     * novou epochu (vynulovat `s_head`). V obou pripadech je kopie nedoveryhodna -> 0, klient se zepta znovu. */
    if (s_epoch != ep || s_head < h || !rec_still_valid(s_head, a0)) {
        if (w != NULL) w->epoch = s_epoch;
        return 0;
    }
    if (log_unreadable()) return 0;
    return got;
}

void sdram_log_stat(sdram_log_stat_t *out)
{
    if (out == NULL) return;
    uint32_t h = s_head;
    out->ready    = s_ready;
    out->capacity = s_cap;
    out->total    = h;
    out->count    = (h < s_cap) ? h : s_cap;
    out->wrapped  = (h > s_cap) ? 1u : 0u;
    out->sim      = s_sim;
    out->gate_ns  = s_gate_ns;
    out->dropped  = s_dropped;
    snprintf(out->fail, sizeof out->fail, "%s", s_fail);
}

/* ── Reset obsahu: POZADAVEK, ne zapis (audit F-0118) ─────────────────────────
 * 🔴 Driv to byl holy `s_head = 0` volany z UartTasku — tedy DRUHY zapisovatel
 * `s_head`, presto ze kontrakt v hlavicce deklaruje JEDINEHO producenta a cela
 * bezzamkovost na tom stoji. Producent dela `h = s_head; … s_head = h + 1u;`,
 * tedy read-modify-write s bodem preempce uprostred: kdyby reset padl mezi ty
 * dva kroky, producent by hodnotu OBNOVIL a reset by se ticho ztratil.
 * Poskozeni dat to nezpusobovalo (zaznam mel platny slot a ctenari maji kontrolu
 * `s_head - abs > CAP`), ale deklarovany invariant neplatil — a pristi uprava se
 * o nej muze opret. Vzor je tentyz, jaky uz pouziva `membench` (`g_membench_req`).
 *
 * ⚠️ `s_head` tim zustava ve vlastnictvi JEDINE ulohy (FpgaTask). Cena je, ze
 * reset se projevi az s pristim vzorkem — pri mrtvem linku by tedy „nezabral",
 * proto ma volajici k dispozici `sdram_log_reset_done()` a jako posledni instanci
 * `sdram_log_reset_force()`. Rozhodovani o timeoutu patri volajicimu, ktery ma
 * pristup k RTOS; tenhle modul zustava bez zavislosti na scheduleru. */
void sdram_log_reset_request(void) { s_reset_req = 1u; }

int sdram_log_reset_done(void) { return s_reset_req ? 0 : 1; }

/* Fallback pro pripad, ze producent NEBEZI (mrtvy SPI link, zastavene mereni).
 * ⚠️ Tady se invariant „jeden zapisovatel" VEDOME porusuje — smi se to jen kdyz
 * je dolozeno, ze producent neprisel (viz timeout u volajiciho), a volajici to
 * MUSI uzivateli rict, aby „vynulovano" neznamenalo dvakrat neco jineho. */
void sdram_log_reset_force(void) { s_reset_req = 0u; s_head = 0; }

void sdram_log_invalidate(void)
{
    /* 🔴 CLEAN+INVALIDATE, ne samotna invalidace (audit F-0011). Oblast je MPU R3 =
     * WBWA a dnes ji plni CPU (FpgaTask), takze cerstve zaznamy mohou byt jeste
     * SPINAVE v D-cache. Samotna invalidace by je zahodila — konzument, ktery se
     * ridi doporucenim v hlavicce, by tim prisel prave o ta nejnovejsi data.
     * Clean navic nic nestoji, kdyz log plni DMA (zadne spinave radky nejsou). */
    SCB_CleanInvalidateDCache_by_Addr((sdram_word_t *)(void *)s_buf, (int32_t)s_bytes);
}

/* ── Selftest indexovani (ciste logicky, bez SDRAM) ───────────────────────────
 * Overuje prave to, co se snadno rozbije: prevod "i-ty nejnovejsi" na absolutni
 * index pred i po pretoceni ringu. */

/* ══════════════ Allan z .measlog: OVERLAPPING s krokem tau0' na CELE historii (STATUS #321, audit A2 V5) ═══════════════
 * Pyramida v screen_main.c ma na stage s jedinou hodnotu za 10^s s, takze n clenu na tau = 1000 s je po 10 h jen ~35.
 * Tady se z .measlog (surova mereni, ~18 h) pocita overlapping ADEV/MDEV/HDEV s krokem 1 s (tau0'), tedy u tau = 1000 s
 * ~34 000 clenu. Clenu je vic, ale jsou silne korelovane, takze spolehlivost roste mene (SP1065: EDF jen ~1,5-3x).
 *
 * Jednoprusuhovy proud: faze X_n a jeji soucet P_n (P_n = sum_{i<n} X_i) v kruhovych polich delky 3*MMAX+1; novy clen kazdeho
 * m konci nejnovejsim bodem n:   ADEV  d = X_n - 2X_{n-m} + X_{n-2m}          AVAR = sum d^2 / (2 m^2 t0^2 n)
 *                                HDEV  d = X_n - 3X_{n-m} + 3X_{n-2m} - X_{n-3m}   HVAR = sum d^2 / (6 m^2 t0^2 n)
 *                                MDEV  d = P_n - 3P_{n-m} + 3P_{n-2m} - P_{n-3m}   MVAR = sum d^2 / (2 m^4 t0^2 n)
 * Pamet 2 x 3001 double = 48 kB (.bss), cas ~0,3 s na 262 144 zaznamu. Beh jen v UartTasku (`allan log`), nesmi se prekryvat
 * se selftestem (priznak s_alg_busy). Mezera (seq != prev+1, zaznam bez platneho mereni, skok f_ref > 1e-4) zacne novy segment:
 * soucty zustanou, zadny clen nepresahne mezeru. */
#define ALG_MMAX  1000u
#define ALG_L     (3u * ALG_MMAX + 1u)
#define ALG_NM    16u
static const uint16_t ALG_M[ALG_NM] = {1, 2, 3, 5, 7, 10, 20, 30, 50, 70, 100, 200, 300, 500, 700, 1000};
typedef struct { double sa, sh, sm; uint32_t na, nh, nm; } alg_acc_t;
static double    s_alg_x[ALG_L], s_alg_p[ALG_L];
static alg_acc_t s_alg_acc[ALG_NM];
static uint32_t  s_alg_n;                    /* bodu faze v aktualnim segmentu */
static double    s_alg_cx, s_alg_cp;         /* X_{n-1}, P_{n-1} (po pushi: X_n, P_n) */
static volatile uint8_t s_alg_busy;

static void alg_clear(void) { memset(s_alg_acc, 0, sizeof s_alg_acc); s_alg_n = 0u; }
static void alg_segment(void) { s_alg_n = 0u; }

/* Prida dalsi bod faze (y = prumerna frakcni odchylka bloku, t0 = delka bloku [s]); prvni bod segmentu ma X = 0 (y se ignoruje). */
static void alg_push(double y, double t0)
{
    uint32_t n = s_alg_n;
    if (n == 0u) { s_alg_cx = 0.0; s_alg_cp = 0.0; }
    else         { s_alg_cp += s_alg_cx; s_alg_cx += y * t0; }
    s_alg_x[n % ALG_L] = s_alg_cx; s_alg_p[n % ALG_L] = s_alg_cp;
    for (uint32_t i = 0; i < ALG_NM; i++) {
        uint32_t m = ALG_M[i];
        alg_acc_t *a = &s_alg_acc[i];
        if (n >= 2u * m) {
            double d = s_alg_x[n % ALG_L] - 2.0 * s_alg_x[(n - m) % ALG_L] + s_alg_x[(n - 2u * m) % ALG_L];
            a->sa += d * d; a->na++;
        }
        if (n >= 3u * m) {
            double d3 = s_alg_x[n % ALG_L] - 3.0 * s_alg_x[(n - m) % ALG_L] + 3.0 * s_alg_x[(n - 2u * m) % ALG_L]
                      - s_alg_x[(n - 3u * m) % ALG_L];
            double dp = s_alg_p[n % ALG_L] - 3.0 * s_alg_p[(n - m) % ALG_L] + 3.0 * s_alg_p[(n - 2u * m) % ALG_L]
                      - s_alg_p[(n - 3u * m) % ALG_L];
            a->sh += d3 * d3; a->nh++;
            a->sm += dp * dp; a->nm++;
        }
    }
    s_alg_n = n + 1u;
}

static double alg_dev(const alg_acc_t *a, uint32_t m, double t0, int kind)   /* 0 ADEV, 1 MDEV, 2 HDEV; 0 = malo clenu */
{
    double mm = (double)m;
    if (kind == 0) return (a->na >= 2u) ? sqrt(a->sa / (2.0 * mm * mm * t0 * t0 * (double)a->na)) : 0.0;
    if (kind == 1) return (a->nm >= 2u) ? sqrt(a->sm / (2.0 * mm * mm * mm * mm * t0 * t0 * (double)a->nm)) : 0.0;
    return (a->nh >= 2u) ? sqrt(a->sh / (6.0 * mm * mm * t0 * t0 * (double)a->nh)) : 0.0;
}

static void alg_sci(char *b, size_t n, double v)
{
    if (!(v > 0.0)) { snprintf(b, n, "--"); return; }
    int e = (int)floor(log10(v));
    double mant = v / pow10i(e);
    int mi = (int)(mant * 100.0 + 0.5);
    if (mi >= 1000) { mi = 100; e++; }
    unsigned ae = (unsigned)((e < 0) ? -e : e) % 100u;       /* %-ovani: jen kvuli -Wformat-truncation (rozsah je tak jako tak < 1e+-40) */
    snprintf(b, n, "%u.%02uE%c%02u", ((unsigned)mi / 100u) % 10u, (unsigned)mi % 100u, (e < 0) ? '-' : '+', ae);
}

/* Pure-logic kontrola proti primemu vypoctu (N bodu, m = 1, 3, 5): totez co SP1065 z fazi X (MDEV pres S_k = sum X_i). */
static int alg_selftest(void)
{
    if (s_alg_busy) return 1;                    /* bezi vypocet z UartTasku -> nesahat na sdilena pole */
    s_alg_busy = 1u;
    static double xd[130];
    uint32_t r = 31337u;
    alg_clear(); alg_segment();
    const uint32_t NP = 120u;
    for (uint32_t k = 0; k < NP; k++) {
        r = r * 1103515245u + 12345u;
        double y = 1e-9 * ((double)(r >> 8) / 16777216.0 - 0.5);
        alg_push(y, 1.0);
        xd[k] = s_alg_cx;
    }
    int ok = 1;
    static const uint16_t TM[3] = {1, 3, 5};
    for (int t = 0; t < 3; t++) {
        uint32_t m = TM[t], i = 0;
        while (ALG_M[i] != m) i++;
        double sa = 0.0, sh = 0.0, sm = 0.0; uint32_t na = 0, nh = 0, nm = 0;
        for (uint32_t k = 0; k + 2u * m < NP; k++) {
            double d = xd[k + 2u * m] - 2.0 * xd[k + m] + xd[k]; sa += d * d; na++;
        }
        for (uint32_t k = 0; k + 3u * m < NP; k++) {
            double d3 = xd[k + 3u * m] - 3.0 * xd[k + 2u * m] + 3.0 * xd[k + m] - xd[k]; sh += d3 * d3; nh++;
            double s0 = 0.0, s1 = 0.0, s2 = 0.0;
            for (uint32_t q = 0; q < m; q++) { s0 += xd[k + q]; s1 += xd[k + m + q]; s2 += xd[k + 2u * m + q]; }
            double dm = s2 - 2.0 * s1 + s0; sm += dm * dm; nm++;
        }
        const alg_acc_t *a = &s_alg_acc[i];
        ok &= (a->na == na) && (a->nh == nh) && (a->nm == nm);
        ok &= (fabs(a->sa / sa - 1.0) < 1e-9) && (fabs(a->sh / sh - 1.0) < 1e-9) && (fabs(a->sm / sm - 1.0) < 1e-6);
    }
    /* nova mezera: po zlomu prvni 2m bodu zadny clen (m = 1: ADEV az s tretim bodem) */
    uint32_t na0 = s_alg_acc[0].na;
    alg_segment(); alg_push(0.0, 1.0); alg_push(0.0, 1.0);
    ok &= (s_alg_acc[0].na == na0);
    alg_push(0.0, 1.0);
    ok &= (s_alg_acc[0].na == na0 + 1u);
    s_alg_busy = 0u;
    return ok;
}

int sdram_log_allan_report(void)
{
    if (s_alg_busy) { printf("ALLAN z logu: zaneprazdneno (bezi jiny vypocet)\n"); return 0; }
    static sdram_log_rec_t buf[128];
    sdram_log_win_t w;
    uint32_t first = 0;
    (void)sdram_log_read_abs(0u, NULL, 0u, &first, &w);
    if (!w.ready || w.head <= w.oldest + 10u) { printf("ALLAN z logu: log je prazdny nebo nebezi (`sdramlog`)\n"); return 0; }
    double gate_s = (double)w.gate_ns * 1e-9;
    if (!(gate_s > 0.0)) { printf("ALLAN z logu: neznama brana\n"); return 0; }
    uint32_t agg = (gate_s >= 1.0) ? 1u : (uint32_t)(1.0 / gate_s + 0.5);
    double t0 = (double)agg * gate_s;                       /* delka bloku = tau0' */

    s_alg_busy = 1u;
    /* pruchod 1: referencni kmitocet = prumer prvnich <= 2048 platnych zaznamu (aby X bylo male, ne ramp) */
    double fsum = 0.0; uint32_t fn = 0u, idx = w.oldest;
    for (uint32_t c = 0; c < 16u && idx < w.head; c++) {
        uint32_t got = sdram_log_read_abs(idx, buf, 128u, &first, &w);
        if (got == 0u) break;
        for (uint32_t k = 0; k < got; k++)
            if ((buf[k].flags & SDRAM_LOG_F_A_VALID) && !(buf[k].flags & (SDRAM_LOG_F_STALE | SDRAM_LOG_F_SPIKE)) && buf[k].fa_uhz != 0u) {
                fsum += (double)buf[k].fa_uhz * 1e-6; fn++;
            }
        idx += got;
    }
    if (fn == 0u) { s_alg_busy = 0u; printf("ALLAN z logu: v logu neni platne mereni kanalu A\n"); return 0; }
    double fref = fsum / (double)fn;

    alg_clear(); alg_segment();
    uint32_t epoch = w.epoch, segs = 1u, gaps = 0u, blocks = 0u, valid = 0u;
    uint32_t bc = 0u, prev_seq = 0u; int have_prev = 0; double bsum = 0.0; int in_seg = 0;
    idx = w.oldest;
    int aborted = 0;
    while (idx < w.head) {
        uint32_t got = sdram_log_read_abs(idx, buf, 128u, &first, &w);
        if (got == 0u || w.epoch != epoch) { aborted = 1; break; }     /* producent prepsal ctena data / nova epocha */
        if (first != idx) { have_prev = 0; bc = 0u; bsum = 0.0; in_seg = 0; alg_segment(); gaps++; }
        for (uint32_t k = 0; k < got; k++) {
            const sdram_log_rec_t *q = &buf[k];
            int ok_rec = (q->flags & SDRAM_LOG_F_A_VALID) && !(q->flags & (SDRAM_LOG_F_STALE | SDRAM_LOG_F_SPIKE)) && q->fa_uhz != 0u;
            int cont = have_prev && (q->seq == prev_seq + 1u);
            if (!ok_rec || (have_prev && !cont)) {                      /* mezera -> novy segment */
                if (in_seg || bc) { gaps++; segs++; }
                bc = 0u; bsum = 0.0; in_seg = 0; alg_segment();
            }
            have_prev = ok_rec; prev_seq = q->seq;
            if (!ok_rec) continue;
            valid++;
            bsum += (double)q->fa_uhz * 1e-6;
            if (++bc < agg) continue;
            double fav = bsum / (double)bc; bc = 0u; bsum = 0.0;
            double y = (fav - fref) / fref;
            if (fabs(y) > 1e-4) { fref = fav; y = 0.0; gaps++; segs++; alg_segment(); in_seg = 0; }   /* jiny signal */
            alg_push(y, t0); in_seg = 1; blocks++;
        }
        idx += got;
    }
    s_alg_busy = 0u;
    printf("ALLAN z .measlog%s: epocha %lu, brana %lu ms, %lu zaznamu (%lu platnych, %lu s), blok %lu zaznamu = tau0' %lu ms, "
           "%lu bloku, %lu mezer/segmentu %lu%s\n",
           w.sim ? " (EMULACE!)" : "", (unsigned long)w.epoch, (unsigned long)(w.gate_ns / 1000000u),
           (unsigned long)(w.head - w.oldest), (unsigned long)valid, (unsigned long)((double)valid * gate_s),
           (unsigned long)agg, (unsigned long)(t0 * 1000.0 + 0.5), (unsigned long)blocks, (unsigned long)gaps,
           (unsigned long)segs, aborted ? "  <== PRERUSENO (log se menil)" : "");
    printf("  tau [s]     n(ADEV)      ADEV        MDEV        HDEV\n");
    for (uint32_t i = 0; i < ALG_NM; i++) {
        const alg_acc_t *a = &s_alg_acc[i];
        if (a->na < 2u) continue;
        char sa[16], sm[16], sh[16];
        alg_sci(sa, sizeof sa, alg_dev(a, ALG_M[i], t0, 0));
        alg_sci(sm, sizeof sm, alg_dev(a, ALG_M[i], t0, 1));
        alg_sci(sh, sizeof sh, alg_dev(a, ALG_M[i], t0, 2));
        double tau = (double)ALG_M[i] * t0;
        printf("  %5lu.%03lu  %9lu   %-10s  %-10s  %-10s\n", (unsigned long)tau, (unsigned long)((tau - floor(tau)) * 1000.0 + 0.5),
               (unsigned long)a->na, sa, sm, sh);
        osDelay(1);
    }
    printf("  (overlapping s krokem tau0'; cleny jsou korelovane -> nejistota klesa pomaleji nez 1/sqrt(n); cf. `meas`/okno ALLAN = pyramida)\n");
    return 1;
}

int sdram_log_selftest(void)
{
    uint32_t a;
    place();   /* stejna kapacita jako ostatni volani (vysledek detekce se za behu nemeni) */
    if (!alg_selftest()) return 0;   /* V5: proudovy overlapping Allan == primy vypocet */
    /* prazdny log */
    if (idx_of(0u, 0u, &a)) return 0;
    /* 3 zaznamy, jeste bez pretoceni */
    if (!idx_of(3u, 0u, &a) || a != 2u) return 0;   /* nejnovejsi */
    if (!idx_of(3u, 2u, &a) || a != 0u) return 0;   /* nejstarsi */
    if (idx_of(3u, 3u, &a))             return 0;   /* mimo rozsah */
    /* presne plny */
    if (!idx_of(s_cap, 0u, &a) || a != s_cap - 1u) return 0;
    if (!idx_of(s_cap, s_cap - 1u, &a) || a != 0u) return 0;
    if (idx_of(s_cap, s_cap, &a))                  return 0;
    /* po pretoceni: viditelnych je jen poslednich CAP */
    uint32_t h = s_cap + 5u;
    if (!idx_of(h, 0u, &a) || a != h - 1u)                    return 0;
    if (!idx_of(h, s_cap - 1u, &a) || a != h - s_cap) return 0;
    if (idx_of(h, s_cap, &a))                         return 0;
    /* maskovani indexu = mocnina 2 */
    if (((s_cap - 1u) & s_cap) != 0u) return 0;
    /* Okno pro cteni od kurzoru (`sdram_log_read_abs`): pred pretocenim zacina nulou, po nem
     * se posouva s hlavou o kapacitu (nejstarsi dostupny = head - CAP). */
    uint32_t lo;
    win_of(0u, &lo);                       if (lo != 0u) return 0;
    win_of(s_cap, &lo);            if (lo != 0u) return 0;
    win_of(s_cap + 7u, &lo);       if (lo != 7u) return 0;
    /* F-0237: hranice platnosti — zaznam `a` je neplatny uz pri hlave a+CAP (jeho slot se prave zapisuje). */
    if (!rec_still_valid(100u, 100u - 1u))                     return 0;   /* nejnovejsi */
    if (!rec_still_valid(s_cap + 6u, 7u))              return 0;   /* nejstarsi dostupny */
    if (rec_still_valid(s_cap + 7u, 7u))               return 0;   /* jeho slot se prave prepisuje */
    if (rec_still_valid(s_cap + 8u, 7u))               return 0;   /* uz prepsany */
    /* F-0238: cislo epochy nikdy 0 (= "klient nezna") a zustava pod 2^30 (CM4 ho cte pres atol). */
    if (epoch_step(0u) != 1u || epoch_step(41u) != 42u)        return 0;
    if (epoch_step(0x3FFFFFFFu) != 1u)                         return 0;   /* preteceni masky -> 1, ne 0 */
    if (epoch_step(0xFFFFFFFFu) != 1u)                         return 0;   /* semeno z CYCCNT mimo rozsah */
    if (epoch_step(0x9E3779B9u) >= 0x40000000u)                return 0;
    return 1;
}


/* ══════════════ Uloziste v SDRAM jen s druhym cipem U3 (sdram_map.h, rozhodnuto 2026-12-19) ══════════════
 * Tri kruhy se stejnym vzorem jako okenni log: jeden producent, hlava se zvedne az po zapisu (__DMB), ctenar
 * kopii overi proti hlave. Bez U3 se nezapnou (`ready` = 0) a vsechna volani jsou bez ucinku. */

/* Rychla kontrola zapisu a cteni na zacatku, uprostred a na konci oblasti (detekce U3 uz overila banky). */
static int ext_probe(uint32_t base, uint32_t bytes)
{
    const uint32_t spot[3] = { base, base + bytes / 2u, base + bytes - 4u };
    for (int p = 0; p < 2; p++)
        for (int k = 0; k < 3; k++) {
            volatile sdram_word_t *w = (volatile sdram_word_t *)(uintptr_t)spot[k];
            const uint32_t v = (p ? 0x5AA55AA5u : 0xA55AA55Au) ^ spot[k];
            *w = v; flush_word(w);
            if (*w != v) return 0;
        }
    return 1;
}

/* ── Kruh segmentu v3 (L = 25 nebo 10 ms, oba kanaly): 32 B = zaznam z ramce (31 B) + priznak STM ── */
static seg_log_rec_t    *const s_seg = (seg_log_rec_t *)SDRAM_MAP_SEG;
#define SEG_CAP          (SDRAM_MAP_SEG_BYTES / 32u)                   /* 524 288 = ~1,8 h pri L = 25 ms */
static volatile uint32_t s_seg_head, s_seg_gaps;
static uint8_t           s_seg_ready;
_Static_assert(sizeof(seg_log_rec_t) == 32u, "zaznam kruhu segmentu musi mit 32 B");
_Static_assert((SEG_CAP & (SEG_CAP - 1u)) == 0u, "SEG_CAP musi byt mocnina 2");

/* Zapis hotoveho zaznamu do U3. Sklada se v interni RAM, aby se do U3 nepsalo po bajtech. */
static void seg_write(const seg_log_rec_t *rec)
{
    const uint32_t h = s_seg_head;
    seg_log_rec_t *d = &s_seg[h & (SEG_CAP - 1u)];
    *d = *rec;
    u3_line_done(d);
    __DMB();
    s_seg_head = h + 1u;
}

/* Fronta pri bezicim DMA2D (viz u3_busy()): 40 zaznamu/s, kopie snimku trva jednotky ms. v1.5.1: 64 -> 256 (6,4 s),
 * aby pozastaveni zapisu pri `sdram banks` (jedna banka ~2 s) nevynutilo zapis (8 kB RAM). */
#define SEG_Q 256u
static seg_log_rec_t s_seg_q[SEG_Q];
static uint32_t      s_seg_qr, s_seg_qn;

static void seg_drain(int force)
{
    while (s_seg_qn != 0u && (force || !u3_busy())) {
        seg_write(&s_seg_q[s_seg_qr]);
        s_seg_qr = (s_seg_qr + 1u) % SEG_Q; s_seg_qn--;
    }
}

void seg_log_put(const fpga_v3_rec_t *r, int gap)
{
    if (!s_seg_ready || r == NULL) return;
    seg_log_rec_t rec;
    fpga_v3_rec_pack(rec.raw, r);
    rec.stm = gap ? SEG_LOG_F_GAP : 0u;
    if (gap) s_seg_gaps++;
    seg_drain(0);
    if (s_seg_qn != 0u || u3_busy()) {
        if (s_seg_qn == SEG_Q) { seg_drain(1); s_u3_forced++; }
        s_seg_q[(s_seg_qr + s_seg_qn) % SEG_Q] = rec;
        s_seg_qn++; s_u3_deferred++;
        return;
    }
    seg_write(&rec);
}

void sdram_log_u3_service(void)
{
    if (!u3_busy()) { seg_drain(0); log_drain(0); }
}

int seg_log_get(uint32_t i, fpga_v3_rec_t *out, uint8_t *stm)
{
    if (!s_seg_ready || out == NULL || u3_unreadable()) return 0;
    const uint32_t h = s_seg_head;
    const uint32_t have = (h < SEG_CAP) ? h : SEG_CAP;
    if (i >= have) return 0;
    const uint32_t a = h - 1u - i;
    seg_log_rec_t c = s_seg[a & (SEG_CAP - 1u)];
    __DMB();
    if ((uint32_t)(s_seg_head - a) >= SEG_CAP || u3_unreadable()) return 0;   /* mezitim prepsano */
    fpga_v3_rec_unpack(out, c.raw);
    if (stm) *stm = c.stm;
    return 1;
}

void seg_log_stat(seg_log_stat_t *s)
{
    if (s == NULL) return;
    const uint32_t h = s_seg_head;
    s->ready = s_seg_ready; s->capacity = SEG_CAP; s->total = h;
    s->count = (h < SEG_CAP) ? h : SEG_CAP; s->gaps = s_seg_gaps;
}

/* Cte primo podle poradi: `seg_log_get(back)` by si `head` precetl znovu a pri soubehu s producentem vratil jiny zaznam. */
int seg_log_get_abs(uint32_t seq, fpga_v3_rec_t *out, uint8_t *stm)
{
    if (!s_seg_ready || out == NULL || u3_unreadable()) return 0;
    const uint32_t back = s_seg_head - 1u - seq;
    if (back >= SEG_CAP - 1u) return 0;                           /* jeste nezapsan (zapor) nebo uz prepsan */
    seg_log_rec_t c = s_seg[seq & (SEG_CAP - 1u)];
    __DMB();
    if ((uint32_t)(s_seg_head - seq) >= SEG_CAP || u3_unreadable()) return 0;
    fpga_v3_rec_unpack(out, c.raw);
    if (stm) *stm = c.stm;
    return 1;
}

/* ── Stroj casu (STATUS #473): detektor udalosti (`tmach.h`) nad kruhem segmentu; spotrebitel = defaultTask ── */
static SRAM1_BSS tm_state_t s_tm;          /* ~57 kB; SRAM1 je jen pro CM7 a bez DMA */
static uint8_t           s_tm_ready;
static volatile uint8_t  s_tm_reset_req;
static uint32_t          s_tm_next;        /* absolutni poradi dalsiho nezpracovaneho zaznamu */
static uint32_t          s_tm_gen, s_tm_act_ms;
static uint8_t           s_tm_cfg, s_tm_act;
static volatile uint32_t s_wig_ms;         /* HAL_GetTick posledniho obnoveni okna VIKLOTEST (0 = nikdy) */
static uint32_t          s_tm_since;       /* HAL_GetTick zacatku sledovani (start / nulovani) */
#define TM_START_MS      30000u            /* prechodove deje po zapnuti (kalibrace, generator) se nesleduji */

/* K nove udalosti dohleda, co se v te dobe delo: zasah obsluhy, smycka GPSDO, 1PPS. */
static void tmach_annotate(uint32_t idx)
{
    tm_event_t *e = &s_tm.ev[idx % TM_EVENTS];
    uint8_t note = 0u;
    if (s_tm_act) {
        const int32_t d = (int32_t)(e->t_ms - s_tm_act_ms);
        if (d > -1500 && d < 4000) note |= TM_NOTE_ACTION;
    }
    const uint32_t t_s = e->t_ms / 1000u;
    uint32_t lo = 0xFFFFFFFFu, hi = 0u;
    int st0 = -1;
    for (uint32_t i = 0; i < 60u; i++) {                           /* od nejnovejsiho; udalost je nejvys par sekund stara */
        shist_rec_t h;
        if (!shist_get(i, &h)) break;
        if (h.t_s + 5u < t_s) break;
        if (h.t_s > t_s + 2u) continue;
        const uint32_t code = h.code_q8 & 0xFFFFFFu;
        const int st = (int)(h.code_q8 >> 24);
        if (code < lo) lo = code;
        if (code > hi) hi = code;
        if (st0 < 0) st0 = st; else if (st != st0) note |= TM_NOTE_LOOP;
        if (h.e_ps > 100000 || h.e_ps < -100000) note |= TM_NOTE_PPS;
    }
    if (st0 >= 0 && hi - lo >= 8u * 256u) note |= TM_NOTE_LOOP;    /* skok kodu >= 8 LSB (~3e-10) */
    fpga_tdccal_info_t ci;
    fpga_freq_tdccal_info(&ci);
    if (ci.last_tick != 0u && (uint32_t)(e->t_ms - ci.last_tick + 3000u) < 6000u) note |= TM_NOTE_CAL;
    e->note |= note;
}

void tmach_service(void)
{
    if (!s_seg_ready) return;
    if (!s_tm_ready && !s_tm_reset_req && HAL_GetTick() < TM_START_MS) return;
    if (!s_tm_ready || s_tm_reset_req) {
        s_tm_reset_req = 0u;
        tm_init(&s_tm);
        s_tm_next = s_seg_head;
        s_tm_gen = g_si_gen_epoch; s_tm_cfg = g_ui_cfg; s_tm_act = 0u;
        s_tm_since = HAL_GetTick();
        s_tm_ready = 1u;
        return;
    }
    const uint32_t now = HAL_GetTick();
    if (g_si_gen_epoch != s_tm_gen || g_ui_cfg != s_tm_cfg) {      /* zasah: generator, hradlo, kanal, RUN/STOP */
        s_tm_gen = g_si_gen_epoch; s_tm_cfg = g_ui_cfg;
        s_tm_act_ms = now; s_tm_act = 1u;
    }
    const int wig = s_wig_ms != 0u && (uint32_t)(HAL_GetTick() - s_wig_ms) < 1500u;   /* okno VIKLOTEST otevrene */
    const uint32_t lost0 = s_tm.n_lost[0] + s_tm.n_lost[1];
    const uint32_t ev0 = s_tm.ev_total;
    const uint32_t head = s_seg_head;
    uint32_t pend = head - s_tm_next;
    if (pend > SEG_CAP / 2u) { s_tm_next = head; return; }         /* dlouho nezpracovano: navazat od konce */
    if (pend > 200u) pend = 200u;
    const double unit = fpga_v3_unit_ps(100u) * 1e-12;
    while (pend--) {
        fpga_v3_rec_t r;
        uint8_t f = 0u;
        if (!seg_log_get_abs(s_tm_next, &r, &f)) break;            /* U3 pozastavena: pristi tik */
        const uint32_t age = (head - 1u - s_tm_next) * 25u / 2u;   /* oba kanaly po 25 ms */
        const uint32_t before = s_tm.ev_total;
        tm_push(&s_tm, &r, (f & SEG_LOG_F_GAP) != 0u, now - age, s_tm_next, unit);
        for (uint32_t i = before; i < s_tm.ev_total; i++) tmach_annotate(i);
        s_tm_next++;
    }
    if (!wig) return;
    if (s_tm.n_lost[0] + s_tm.n_lost[1] != lost0) alarm_wiggle(3u);
    for (uint32_t i = ev0; i < s_tm.ev_total; i++) {
        const uint8_t k = s_tm.ev[i % TM_EVENTS].kind;
        if (k == TM_EV_CYCLE) alarm_wiggle(2u);
        else if (k != TM_EV_DROP) alarm_wiggle(1u);
    }
}

void tmach_wiggle_keepalive(void) { s_wig_ms = HAL_GetTick() | 1u; }

void tmach_counts(uint32_t cnt[2][6], uint32_t lost[2], uint8_t state[2])
{
    memset(cnt, 0, sizeof(uint32_t) * 12u);
    lost[0] = lost[1] = 0u; state[0] = state[1] = 2u;
    if (!s_tm_ready) return;
    taskENTER_CRITICAL();
    memcpy(cnt, s_tm.cnt, sizeof s_tm.cnt);
    for (int c = 0; c < 2; c++) { lost[c] = s_tm.n_lost[c]; state[c] = tm_channel_state(&s_tm, (uint8_t)c); }
    taskEXIT_CRITICAL();
}

void     tmach_reset(void) { s_tm_reset_req = 1u; }
uint32_t tmach_event_total(void) { return s_tm_ready ? s_tm.ev_total : 0u; }
uint32_t tmach_since_s(void) { return s_tm_ready ? (HAL_GetTick() - s_tm_since) / 1000u : 0u; }

int tmach_event(uint32_t back, tm_event_t *out)
{
    if (!s_tm_ready || out == NULL) return 0;
    taskENTER_CRITICAL();
    const int ok = tm_event_get(&s_tm, back, out);
    taskEXIT_CRITICAL();
    return ok;
}

int tmach_bin(uint32_t back, tm_bin_t *out)
{
    if (!s_tm_ready || out == NULL) return 0;
    taskENTER_CRITICAL();
    const int ok = tm_bin_get(&s_tm, back, out);
    taskEXIT_CRITICAL();
    return ok;
}

/* ── Vysetrovatel vlivu (STATUS #475): pokus po blocich, faze z tezist segmentu (`vliv.h`) ── */
#define VL_BLOCK_MS   2500u
#define VL_SETTLE_MS  1500u     /* po zapnuti mereni obou kanalu */
#define VL_F0_MS      1500u     /* urceni f0 v beznem stavu */

static const char *const s_vl_name[VL_FACTORS][2] = {
    {"jas displeje na 255", "jas displeje na 25"}, {"zapnutí CLK6/7", "vypnutí CLK6/7"},
    {"zapnutí CLK4/5", "vypnutí CLK4/5"}, {"pípání", "pípání"}, {"měření 2. kanálu", "měření 2. kanálu"}};
enum { VL_P_SETTLE = 0, VL_P_F0, VL_P_BLOCK };
static struct {
    volatile uint8_t run, stop_req;
    uint8_t  factor, nb, k, state, orig_on, phase, dir;
    uint32_t t0, next, t_end;
    vl_ph_t  ph[2];
} s_vl;
static SRAM1_BSS double s_vl_v[2][VL_MAX_BLOCKS];
static vliv_res_t s_vl_res[VL_FACTORS];

const char *vliv_name(uint8_t f, uint8_t dir) { return (f < VL_FACTORS) ? s_vl_name[f][dir & 1u] : "?"; }
uint8_t vliv_dir_now(uint8_t f)
{
    if (f == VL_F_JAS) return (uint8_t)(g_brightness > 64u);
    if (f == VL_F_CLK67 || f == VL_F_CLK45) return (uint8_t)(g_si_gen[(f == VL_F_CLK67) ? 2 : 1].on != 0u);
    return 0u;
}
int  vliv_running(void) { return s_vl.run; }
int  vliv_quiet(void) { return s_vl.run || (s_vl.t_end != 0u && HAL_GetTick() - s_vl.t_end < 3000u); }
void vliv_stop(void) { if (s_vl.run) s_vl.stop_req = 1u; }

int vliv_dual_override(void)
{
    if (!s_vl.run) return -1;
    return (s_vl.factor == VL_F_DUAL) ? (int)s_vl.state : 1;
}

static void vl_apply(uint8_t alt)
{
    s_vl.state = alt;
    switch (s_vl.factor) {
    case VL_F_JAS:
        g_bl_override = alt ? (int16_t)(s_vl.dir ? 25 : 255) : (int16_t)-1;
        break;
    case VL_F_CLK67:
    case VL_F_CLK45: {
        const unsigned ch = (s_vl.factor == VL_F_CLK67) ? 2u : 1u;
        si5356_gen_request_frac(ch, g_si_gen[ch].freq_hz, g_si_gen[ch].mhz, alt ? !s_vl.orig_on : s_vl.orig_on != 0u);
        break;
    }
    case VL_F_PIPAK: alarm_hum(alt); break;
    case VL_F_DUAL:  fpga_freq_dual_req(alt); break;
    default: break;
    }
}

int vliv_start(uint8_t factor, uint8_t nb)
{
    if (s_vl.run) return 1;
    if (!s_seg_ready) return 2;
    if (factor >= VL_FACTORS) return 1;
    if (factor == VL_F_PIPAK && g_sound_muted) return 3;
    if (nb != 16u && nb != 64u) nb = 32u;
    s_vl.factor = factor; s_vl.nb = nb; s_vl.k = 0u; s_vl.state = 0u; s_vl.stop_req = 0u;
    s_vl.orig_on = g_si_gen[(factor == VL_F_CLK67) ? 2 : 1].on;
    s_vl.dir = vliv_dir_now(factor);
    memset(s_vl.ph, 0, sizeof s_vl.ph);
    for (int c = 0; c < 2; c++) for (uint32_t i = 0; i < VL_MAX_BLOCKS; i++) s_vl_v[c][i] = NAN;
    s_vl.phase = VL_P_SETTLE;
    s_vl.next = s_seg_head;
    s_vl.t0 = HAL_GetTick();
    __DMB();
    s_vl.run = 1u;
    fpga_freq_dual_req((uint8_t)(factor == VL_F_DUAL ? 0u : 1u));
    return 0;
}

void vliv_get(vliv_stat_t *s)
{
    s->running = s_vl.run; s->factor = s_vl.factor; s->state = s_vl.state; s->nb = s_vl.nb;
    s->k = (s_vl.phase == VL_P_BLOCK) ? s_vl.k : 0xFFu;
    const uint32_t all = (uint32_t)s_vl.nb * VL_BLOCK_MS + VL_SETTLE_MS + VL_F0_MS;
    uint32_t done = HAL_GetTick() - s_vl.t0;
    if (s_vl.phase == VL_P_F0) done += VL_SETTLE_MS;
    else if (s_vl.phase == VL_P_BLOCK) done += VL_SETTLE_MS + VL_F0_MS + (uint32_t)s_vl.k * VL_BLOCK_MS;
    s->left_s = (s_vl.run && done < all) ? (all - done + 999u) / 1000u : 0u;
}

void vliv_result(uint8_t factor, vliv_res_t *r)
{
    if (factor < VL_FACTORS) *r = s_vl_res[factor];
    else memset(r, 0, sizeof *r);
}

int vliv_block(uint8_t k, uint8_t *state, double *a_s, double *b_s)
{
    if (k >= s_vl.nb) return 0;
    *state = vl_state(k);
    *a_s = s_vl_v[0][k];
    *b_s = s_vl_v[1][k];
    return 1;
}

/* kind: 0 = zruseno, 1 = hotovo, 2 = zadny kanal nema signal */
static void vl_finish(int kind)
{
    if (s_vl.state) vl_apply(0u);
    s_vl.run = 0u;
    s_vl.t_end = HAL_GetTick() | 1u;
    if (kind == 0) return;
    vliv_res_t r;
    memset(&r, 0, sizeof r);
    r.done = (uint8_t)kind;
    r.dir = s_vl.dir;
    r.t_ms = HAL_GetTick();
    for (int c = 0; c < 2 && kind == 1; c++) {
        double m, ci;
        r.n[c] = (uint8_t)vl_result(s_vl_v[c], s_vl.nb, &m, &ci);
        r.mean[c] = (float)m; r.ci[c] = (float)ci;
    }
    s_vl_res[s_vl.factor] = r;
}

void vliv_service(void)
{
    if (!s_vl.run) return;
    if (s_vl.stop_req) { vl_finish(0); return; }
    const uint32_t el = HAL_GetTick() - s_vl.t0;
    /* po prepnuti se prvni cast bloku zahodi: odezva vlivu, zpozdeni zaznamu, generator a parovani dele */
    const uint32_t skip = (s_vl.factor == VL_F_JAS || s_vl.factor == VL_F_PIPAK) ? 600u : 1000u;
    const double unit = fpga_v3_unit_ps(100u) * 1e-12;
    if (s_seg_head - s_vl.next > SEG_CAP / 2u) s_vl.next = s_seg_head;
    for (uint32_t i = 0u; i < 200u && s_vl.next != s_seg_head; i++, s_vl.next++) {
        fpga_v3_rec_t r;
        uint8_t f = 0u;
        if (!seg_log_get_abs(s_vl.next, &r, &f)) break;
        if (s_vl.phase == VL_P_SETTLE) continue;
        vl_ph_t *p = &s_vl.ph[r.ch & 1u];
        double x;
        if (vl_phase(p, &r, unit, &x) && s_vl.phase == VL_P_BLOCK && el >= skip) vl_block_add(p, x);
    }
    if (s_vl.phase == VL_P_SETTLE) {
        if (el < VL_SETTLE_MS) return;
        memset(s_vl.ph, 0, sizeof s_vl.ph);
        s_vl.phase = VL_P_F0;
    } else if (s_vl.phase == VL_P_F0) {
        if (el < VL_F0_MS) return;
        const int a = vl_fix_f0(&s_vl.ph[0]), b = vl_fix_f0(&s_vl.ph[1]);
        if (!a && !b) { vl_finish(2); return; }
        s_vl.phase = VL_P_BLOCK;
        for (int c = 0; c < 2; c++) vl_block_start(&s_vl.ph[c]);
    } else {
        if (el < VL_BLOCK_MS) return;
        for (int c = 0; c < 2; c++) s_vl_v[c][s_vl.k] = vl_block_end(&s_vl.ph[c]);
        if ((uint32_t)s_vl.k + 1u >= s_vl.nb) { vl_finish(1); return; }
        s_vl.k++;
        for (int c = 0; c < 2; c++) vl_block_start(&s_vl.ph[c]);
    }
    if (s_vl.phase == VL_P_BLOCK && vl_state(s_vl.k) != s_vl.state) vl_apply(vl_state(s_vl.k));
    s_vl.t0 = HAL_GetTick();
}

/* ── Historie GPSDO po 1 s (kazdy prijaty interval 1PPS), 16 B, v U2 `.measlog` ── */
static shist_rec_t      *const s_sh = (shist_rec_t *)SDRAM_MAP_GPSDO;
#define SH_CAP           (SDRAM_MAP_GPSDO_BYTES / 16u)                 /* 262 144 = ~3 dny */
static volatile uint32_t s_sh_head;
static uint8_t           s_sh_ready;
_Static_assert(sizeof(shist_rec_t) == 16u, "zaznam historie GPSDO musi mit 16 B");
_Static_assert((SH_CAP & (SH_CAP - 1u)) == 0u, "SH_CAP musi byt mocnina 2");

void shist_put(const shist_rec_t *r)
{
    if (!s_sh_ready || r == NULL) return;
    const uint32_t h = s_sh_head;
    s_sh[h & (SH_CAP - 1u)] = *r;
    __DMB();
    s_sh_head = h + 1u;
}

int shist_get(uint32_t i, shist_rec_t *out)
{
    if (!s_sh_ready || out == NULL) return 0;
    const uint32_t h = s_sh_head;
    const uint32_t have = (h < SH_CAP) ? h : SH_CAP;
    if (i >= have) return 0;
    const uint32_t a = h - 1u - i;
    *out = s_sh[a & (SH_CAP - 1u)];
    __DMB();
    return ((uint32_t)(s_sh_head - a) < SH_CAP) ? 1 : 0;
}

uint32_t shist_count(uint32_t *capacity)
{
    const uint32_t h = s_sh_head;
    if (capacity) *capacity = s_sh_ready ? SH_CAP : 0u;
    return s_sh_ready ? ((h < SH_CAP) ? h : SH_CAP) : 0u;
}

/* ── Kopie hlubokeho RAW: znacky jako 48bitove ps relativne k prvni (6 B, do 281 s zaznamu) ── */
static uint8_t          *const s_raw = (uint8_t *)SDRAM_MAP_RAW;
#define RAW_CAP          (SDRAM_MAP_RAW_BYTES / 6u)                    /* 699 050 = FPGA_V3_DEEP_MAX */
static uint32_t          s_raw_n, s_raw_over;
static uint64_t          s_raw_first;
static uint8_t           s_raw_ready, s_raw_ch;
static uint32_t          s_raw_ms;

int raw_buf_begin(uint8_t ch, uint32_t t_ms)
{
    if (!s_raw_ready) return 0;
    s_raw_n = 0u; s_raw_over = 0u; s_raw_first = 0u; s_raw_ch = ch; s_raw_ms = t_ms;
    return 1;
}

void raw_buf_add(uint64_t mark_ps)
{
    if (!s_raw_ready) return;
    if (s_raw_n == 0u) s_raw_first = mark_ps;
    const uint64_t d = mark_ps - s_raw_first;
    if (s_raw_n >= RAW_CAP || d >= (1ull << 48)) { s_raw_over++; return; }
    uint8_t *q = &s_raw[s_raw_n * 6u];
    for (int k = 0; k < 6; k++) q[k] = (uint8_t)(d >> (8 * k));
    s_raw_n++;
}

int raw_buf_get(uint32_t i, uint64_t *mark_ps)
{
    if (!s_raw_ready || i >= s_raw_n || mark_ps == NULL) return 0;
    const uint8_t *q = &s_raw[i * 6u];
    uint64_t d = 0u;
    for (int k = 0; k < 6; k++) d |= (uint64_t)q[k] << (8 * k);
    *mark_ps = s_raw_first + d;
    return 1;
}

void raw_buf_stat(raw_buf_stat_t *s)
{
    if (s == NULL) return;
    s->ready = s_raw_ready; s->ch = s_raw_ch; s->n = s_raw_n; s->over = s_raw_over;
    s->capacity = s_raw_ready ? RAW_CAP : 0u; s->t_ms = s_raw_ms;
}

static void ext_init(void)
{
    if (g_sdram2_state != SDRAM2_PRESENT) return;
    s_seg_head = 0u; s_seg_gaps = 0u; s_sh_head = 0u; s_raw_n = 0u;
    s_seg_ready = (uint8_t)ext_probe(SDRAM_MAP_SEG, SDRAM_MAP_SEG_BYTES);
    s_sh_ready  = (uint8_t)ext_probe(SDRAM_MAP_GPSDO, SDRAM_MAP_GPSDO_BYTES);
    s_raw_ready = (uint8_t)ext_probe(SDRAM_MAP_RAW, SDRAM_MAP_RAW_BYTES);
}
