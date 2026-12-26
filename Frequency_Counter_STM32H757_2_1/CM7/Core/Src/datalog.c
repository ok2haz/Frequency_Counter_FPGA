/**
 * @file    datalog.c
 * @brief   Append-only kruhovy log stability mereni. Viz datalog.h.
 *
 * ── Rozvrzeni na ulozisti ──────────────────────────────────────────────────
 * Region = pole zaznamu po 32 B. Erase blok (W25Q sektor 4096 B) pojme presne
 * 128 zaznamu. Zapisuje se cistě dopredu; na hranici bloku se blok NEJDRIV smaze
 * (u NOR; u SD backendu erase_size==0 a krok odpada) a tim se zahodi 128
 * nejstarsich zaznamu -> kruh. Zadna metadata mimo zaznamy: pozice zapisu se po
 * bootu ODVODI ze seq cisel (viz find_head), takze log prezije reset i vypadek
 * napajeni bez zvlastni hlavicky.
 *
 * `seq` je monotonni pres cely region a zaroven slouzi jako priznak obsazenosti:
 * smazana flash = 0xFF -> seq == DATALOG_SEQ_EMPTY == volny slot.
 */
#include "datalog.h"
#include "w25q.h"
#include "w25q_map.h"
#include "freertos_shared.h"   /* g_sensors, g_rtc_text, g_spi_ok, qspiMutexHandle */
#include "fpga_freq.h"
#include "gpsdo.h"       /* g_gpsdo_drive/_code_q16 - kod DAC do zaznamu (STATUS #311) */
#include "ad5693.h"      /* g_dac */
#include "gps.h"
#include "calib.h"      /* g_calib.vbat_corr_mv: log drzi SUROVE napeti na pinu VBAT, korekce na baterii se pricita pri cteni (STATUS #322) */
#include "si5356.h"   /* SI5356_LOS_CLKIN/PLL_LOL — priznak neplatne reference */
#include "errlog.h"    /* udalosti: chyba zapisu, zmena nastaveni */
#include "sram1.h"     /* SRAM1_BSS: g_dl_uart_buf */
#include "w25q_store.h"
#include "kronika.h"
#include <math.h>
#include "quadspi.h"   /* hqspi.Init.ClockPrescaler (datalog verify) */
#include "cmsis_os2.h"
#include "stm32h7xx_hal.h"
#include <stdio.h>
#include <string.h>

/* Timeouty QSPI mutexu: tick bezi v defaultTask (krmi watchdog) -> pri obsazene
 * sbernici zapis radeji vynecha a zkusi za DATALOG_PERIOD_S znovu. Cteni/erase
 * z UI/UART smi cekat dele (erase sektoru az ~400 ms). */
#define DL_LOCK_TICK_MS   10u
#define DL_LOCK_READ_MS   500u
#define DL_LOCK_ERASE_MS  2000u

#define RECS_PER_BLOCK(b) ((b)->erase_size ? (b)->erase_size / DATALOG_REC_SIZE : 0u)

static const datalog_backend_t *s_be;
static bool     s_ready;
static bool     s_enabled = true;      /* prepisuje syscfg_load pres datalog_set_enabled */
static uint32_t s_head;                /* offset dalsiho zapisu [B] */
static uint32_t s_seq;                 /* seq posledniho zapsaneho (0 = zadny) */
static uint32_t s_count;               /* pocet platnych zaznamu (strop = capacity_rec) */
/* Pevna pozice zapisu [zaznamy]: jen roste, o 1 s kazdym posunem hlavy. Smazani logu a prepnuti uloziste ji posune o DL_POS_JUMP
 * (vic nez kapacita), takze stara pozice nikdy neukaze na jina data. Meni se pod QSPI mutexem. */
static uint32_t s_wpos;
#define DL_POS_JUMP (1ul << 24)
_Static_assert(W25Q_DATALOG_SIZE / DATALOG_REC_SIZE < DL_POS_JUMP, "DL_POS_JUMP musi byt vic nez kapacita logu");
datalog_rec_t g_dl_uart_buf[DATALOG_BULK_MAX] SRAM1_BSS;
static uint32_t s_errors;
/* Odebrany, ale jeste nezapsany zaznam (flash byla obsazena). Jen defaultTask. */
static datalog_rec_t s_pend;
static bool     s_pend_valid;
/* Sken hlavy pri bootu (find_head): bloky zachranene opakovanim, necitelne, s vadnym CRC (ne 0xFF). */
static uint32_t s_boot_retry_ok, s_boot_rdfail, s_boot_badcrc;
/* Prvnich par vadnych cteni pri bootu (blok, cas, 8 B) -- `datalog scan` je porovna se ctenim za behu. */
#define DL_BOOT_BAD_N 6u
static uint32_t s_boot_bad_blk[DL_BOOT_BAD_N], s_boot_bad_ms[DL_BOOT_BAD_N];
static uint8_t  s_boot_bad_b[DL_BOOT_BAD_N][DATALOG_REC_SIZE];
static uint32_t s_boot_bad_buf;   /* adresa bufferu `b` (stack defaultTasku) */
static uint32_t s_boot_bad_n, s_boot_scan_ms0, s_boot_scan_ms1;
static bool     s_wrapped;
static uint32_t s_next_ms;             /* HAL_GetTick kdy vzorkovat priste */
/* Kolikrat se plan musel posunout od teda, protoze tik nebezel vic nez periodu
 * (audit F-0102). Nenulove = log ma diru; tise dohnane duplikaty by byly horsi. */
static uint32_t s_skipped;
static uint16_t s_period_s = DATALOG_PERIOD_S;   /* runtime perioda vzorkovani */
static uint8_t  s_store_pref = DATALOG_STORE_AUTO;
static uint8_t  s_inited;              /* 1 = `datalog_init` uz probehl (viz set_store) */
static uint8_t  s_cfg_quiet;           /* 1 = obnova ulozeneho nastaveni, ne zasah uzivatele */

void datalog_cfg_quiet(bool on) { s_cfg_quiet = on ? 1u : 0u; }

uint16_t datalog_period_s(void) { return s_period_s ? s_period_s : DATALOG_PERIOD_S; }

void datalog_set_period_s(uint16_t sec)
{
    if (sec < 1u) sec = 1u;
    if (sec > 3600u) sec = 3600u;
    if (sec == s_period_s) return;
    uint16_t old_p = s_period_s;
    s_period_s = sec;
    /* Pri obnove z syscfg se NEloguje — neni to zasah uzivatele (F-0093). */
    if (!s_cfg_quiet) (void)errlog_put(ERRLOG_K_CFG, ERRLOG_CFG_LOGPER, sec, old_p, "logT");
    /* Prepocitat AZ TED, aby zmena platila od pristiho vzorku a ne az za starou
     * periodou (pri 600 s by uzivatel cekal 10 minut, nez se to projevi). */
    s_next_ms = HAL_GetTick() + (uint32_t)sec * 1000u;
}

uint8_t datalog_get_store(void) { return s_store_pref; }

/* Prepne uloziste za behu. ⚠️ Musi znovu najit hlavu, protoze kazde medium ma
 * vlastni `seq` i pocet zaznamu — bez re-initu by se zapisovalo na pozici
 * platnou pro to druhe. Historie na opustenem mediu ZUSTAVA (jen ji `dump`
 * neuvidi), coz je zamer: prepnuti nesmi nic smazat. */
void datalog_set_store(uint8_t store)
{
    if (store > DATALOG_STORE_SD) store = DATALOG_STORE_AUTO;
    if (store == s_store_pref) return;
    uint8_t old_st = s_store_pref;
    s_store_pref = store;
    /* Pri obnove z syscfg se NEloguje — neni to zasah uzivatele (F-0093). */
    if (!s_cfg_quiet) (void)errlog_put(ERRLOG_K_CFG, ERRLOG_CFG_LOGSTORE, store, old_st, "logKam");

    /* 🔴 RE-INIT JEN KDYZ UZ INIT PROBEHL. `syscfg_load` (UiTask) tuhle funkci
     * vola pri STUDENEM startu — tehdy je autoritativni flash blob — a to je
     * DRIV, nez defaultTask stihne `datalog_init()`. Bez teto podminky by init
     * bezel ve DVOU uloha naraz nad sdilenymi staticky (`s_be`, `s_head`,
     * `s_seq`), coz je zavod.
     * ⚠️ Presne timhle jsem 2026-09-07 porusil invariant, ktery je zapsany
     * v `freertos.c` u volani `datalog_init()`: „Na poradi vuci syscfg_load
     * NEZALEZI". Ted zase plati — pri startu se jen zapamatuje volba a
     * defaultTask si ji pri svem `datalog_init()` prevezme.
     * ⚠️ Chyba se projevila JEN po power-cyklu, protoze po flashi (warm reset)
     * ma prednost BKP a flash blob se neaplikuje. */
    if (s_inited) datalog_init();
}

const char *datalog_store_name(uint8_t store)
{
    switch (store) {
    case DATALOG_STORE_FLASH: return "FLASH";
    case DATALOG_STORE_SD:    return "SD";
    default:                  return "AUTO";
    }
}

int datalog_adev_stage(void)
{
    /* tau stage s = 10^s s. Exaktne sedi jen mocnina deseti. */
    uint32_t p = datalog_period_s();
    int stage = 0;
    while (p >= 10u) {
        if (p % 10u) return -1;
        p /= 10u; stage++;
    }
    return (p == 1u) ? stage : -1;
}

/* ── Serializace zaznamu (LE, bez zavislosti na paddingu struktury) ────────── */

static uint16_t crc16(const uint8_t *d, uint32_t n)
{
    uint16_t c = 0xFFFF;                       /* CRC-16/CCITT-FALSE (jako w25q_store/FPGA) */
    for (uint32_t i = 0; i < n; i++) {
        c ^= (uint16_t)d[i] << 8;
        for (int b = 0; b < 8; b++)
            c = (c & 0x8000) ? (uint16_t)((c << 1) ^ 0x1021) : (uint16_t)(c << 1);
    }
    return c;
}

/* ⚠️ Sdilena i mimo datalog (`errlog` pouziva TENTYZ zaznamovy vzor vcetne CRC) —
 * ctvrta kopie tehoz polynomu v projektu by se driv nebo pozdeji rozesla (SKILL 5). */
uint16_t datalog_crc16(const uint8_t *d, uint32_t n) { return crc16(d, n); }

static void put_u16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;         p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static void put_u64(uint8_t *p, uint64_t v) { put_u32(p, (uint32_t)v); put_u32(p + 4, (uint32_t)(v >> 32)); }
static uint16_t get_u16(const uint8_t *p) { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }
static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t get_u64(const uint8_t *p) { return (uint64_t)get_u32(p) | ((uint64_t)get_u32(p + 4) << 32); }

/* Rozvrzeni 32B zaznamu: 0 seq, 4 t_unix, 8 freq, 16 t_ocxo, 18 t_board,
 * 20 vc_mv, 22 rf_mv, 24 flags, 25 sats + gp_state (bity 5..7), 26 hdop10, 27 vbat (8 mV krok,
 * 0 = nezaznamenano), 28 CRC16 (bajty 0..27), 30 dac_code (u16, MIMO CRC, 0 = nezaznamenano).
 * ⚠️ Bajt 27 byl do 2026-08-17 `spare` (vzdy 0) a je UVNITR CRC. Diky tomu, ze
 * je 0 vyhrazena jako "nezaznamenano", se stare zaznamy ctou dal spravne a
 * format zustava 32 B — zadna migrace ani verze zaznamu netreba. */
static uint8_t vbat_encode(int16_t mv)
{
    if (mv == DATALOG_INVALID16) return DATALOG_VBAT_NONE;
    int32_t code = ((int32_t)mv - DATALOG_VBAT_BASE_MV) / DATALOG_VBAT_STEP_MV;
    if (code < 1)   code = 1;     /* pod 2008 mV je CR2032 stejne mrtva; 0 = sentinel */
    if (code > 255) code = 255;
    return (uint8_t)code;
}

static int16_t vbat_decode(uint8_t code)
{
    if (code == DATALOG_VBAT_NONE) return DATALOG_INVALID16;
    return (int16_t)(DATALOG_VBAT_BASE_MV + (int32_t)code * DATALOG_VBAT_STEP_MV);
}

static void pack_rec(uint8_t *b, const datalog_rec_t *r)
{
    memset(b, 0, DATALOG_REC_SIZE);
    put_u32(b + 0, r->seq);
    put_u32(b + 4, r->t_unix);
    {   /* F-0180: presny kmitocet jako double (format viz DATALOG_FREQ_EXP_MASK).
         * Bez presne hodnoty (0) se zapise x1e5 ve STAREM formatu — nic se nepredstira. */
        uint64_t fq = 0u;
        if (r->freq_hz > 1e-6 && r->freq_hz < 1e10) memcpy(&fq, &r->freq_hz, sizeof fq);
        else if (r->freq_x100000 < (1ull << 52))    fq = r->freq_x100000;   /* jen x1e5 -> stary format */
        put_u64(b + 8, (fq & ~DATALOG_FREQ_AVG_BIT)
                       | (r->freq_avg ? DATALOG_FREQ_AVG_BIT : 0u)); }
    put_u16(b + 16, (uint16_t)r->t_ocxo_c100);
    put_u16(b + 18, (uint16_t)r->t_board_c100);
    put_u16(b + 20, (uint16_t)r->ocxo_vc_mv);
    put_u16(b + 22, (uint16_t)r->rf_mv);
    b[24] = r->flags;
    b[25] = (uint8_t)((r->sats > DATALOG_SATS_MASK ? DATALOG_SATS_MASK : r->sats)
                      | (uint8_t)(r->freq_pi ? DATALOG_PI_BIT : 0u)
                      | (uint8_t)(r->gp_state << DATALOG_GPST_SHIFT));
    b[26] = r->hdop10;
    b[27] = vbat_encode(r->vbat_mv);
    put_u16(b + 28, crc16(b, 28));
    put_u16(b + 30, r->dac_code);      /* mimo CRC (viz datalog.h) */
}

static bool unpack_rec(const uint8_t *b, datalog_rec_t *r)
{
    uint32_t seq = get_u32(b + 0);
    if (seq == DATALOG_SEQ_EMPTY || seq == 0) return false;    /* prazdny slot */
    if (crc16(b, 28) != get_u16(b + 28)) return false;         /* poskozeny zaznam */
    r->seq           = seq;
    r->t_unix        = get_u32(b + 4);
    {   uint64_t fq = get_u64(b + 8);
        r->freq_avg     = (fq & DATALOG_FREQ_AVG_BIT) ? 1u : 0u;
        fq &= ~DATALOG_FREQ_AVG_BIT;
        if (fq & DATALOG_FREQ_EXP_MASK) {         /* novy zaznam: double [Hz] */
            memcpy(&r->freq_hz, &fq, sizeof fq);
            r->freq_exact   = 1u;
            r->freq_x100000 = (r->freq_hz > 0.0 && r->freq_hz < 1e10)
                              ? (uint64_t)(r->freq_hz * 1e5 + 0.5) : 0u;
        } else {                                  /* stary zaznam: x1e5 */
            r->freq_x100000 = fq;
            r->freq_hz      = (double)fq / 1e5;
            r->freq_exact   = 0u;
        }
    }
    r->t_ocxo_c100   = (int16_t)get_u16(b + 16);
    r->t_board_c100  = (int16_t)get_u16(b + 18);
    r->ocxo_vc_mv    = (int16_t)get_u16(b + 20);
    r->rf_mv      = (int16_t)get_u16(b + 22);
    r->flags         = b[24];
    r->sats          = (uint8_t)(b[25] & DATALOG_SATS_MASK);
    r->freq_pi       = (b[25] & DATALOG_PI_BIT) ? 1u : 0u;      /* stare zaznamy: 0 */
    r->gp_state      = (uint8_t)(b[25] >> DATALOG_GPST_SHIFT);   /* stare zaznamy: 0 */
    r->hdop10        = b[26];
    r->vbat_mv       = vbat_decode(b[27]);   /* stare zaznamy: 0 -> DATALOG_INVALID16 */
    {   uint16_t d = get_u16(b + 30);        /* stare zaznamy: 0; smazany/poskozeny 0xFFFF -> nezaznamenano */
        r->dac_code = (d == 0xFFFFu) ? (uint16_t)DATALOG_DAC_NONE : d; }
    return true;
}

/* ── Cas: "YYYY-MM-DD HH:MM:SS" (g_rtc_text, UTC) -> unix ──────────────────
 * RTC pise defaultTask, datalog_tick bezi ve stejnem tasku -> retezec je
 * konzistentni bez zamku. Ciste kalendarni (dny od epochy), bez time.h. */
static uint32_t days_from_civil(int y, int m, int d)
{
    y -= (m <= 2);                                   /* rok zacina brezenem */
    int era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (unsigned)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (uint32_t)((int32_t)era * 146097 + (int32_t)doe - 719468);   /* 1970-01-01 = 0 */
}

/* Rucni parser misto sscanf (mensi kod, zadna libc scanf zavislost) — cte pevne
 * "YYYY-MM-DD HH:MM:SS" a hlida ze na pozicich cislic OPRAVDU jsou cislice. */
static bool rd_num(const char *s, int n, int *out)
{
    int v = 0;
    for (int i = 0; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') return false;
        v = v * 10 + (s[i] - '0');
    }
    *out = v;
    return true;
}

static uint32_t datalog_text_to_unix(const char *s)
{
    int Y, M, D, h, mi, sec;
    if (s == NULL || strlen(s) < 19) return 0;
    if (s[4] != '-' || s[7] != '-' || s[13] != ':' || s[16] != ':') return 0;
    if (!rd_num(s, 4, &Y) || !rd_num(s + 5, 2, &M) || !rd_num(s + 8, 2, &D)) return 0;
    if (!rd_num(s + 11, 2, &h) || !rd_num(s + 14, 2, &mi) || !rd_num(s + 17, 2, &sec)) return 0;
    if (Y < 1970 || Y > 2199 || M < 1 || M > 12 || D < 1 || D > 31) return 0;
    if (h > 23 || mi > 59 || sec > 60) return 0;
    return days_from_civil(Y, M, D) * 86400u + (uint32_t)(h * 3600 + mi * 60 + sec);
}

/* Verejny prevod aktualniho RTC (UTC) na unix — stejne pravidlo jako v zaznamu
 * (0 = RTC nesynchronizovano z GPS). Cte `g_rtc_text`/`g_rtc_synced`, ktere pise
 * defaultTask; volat VYHRADNE z defaultTasku (ipc_publish), jinak retez neni
 * konzistentni. Slouzi hlavne k naplneni `rtc_unix` v IPC snapshotu (web/SCPI). */
uint32_t datalog_now_unix(void)
{
    return g_rtc_synced ? datalog_text_to_unix((const char *)g_rtc_text) : 0u;
}

/* UTC kalendar -> unix [s] (pro kotvu casu NTP v rtc.c; stejny vzorec jako `datalog_text_to_unix`). */
uint32_t datalog_unix_from_ymdhms(int y, int mo, int d, int h, int mi, int s)
{
    return days_from_civil(y, mo, d) * 86400u + (uint32_t)(h * 3600 + mi * 60 + s);
}

/* ── W25Q backend ─────────────────────────────────────────────────────────── */

/* Probe = plny w25q_init(), NE jen JEDEC: bez initu neni zapnute 4-byte
 * adresovani (EN4B) a `w25q_read` nad 16 MB by cetl uplne jinam. Volani je
 * idempotentni — syscfg_load ho uz mozna udelal, opakovani jen znovu srovna cip
 * (bezi pod qspiMutexHandle, takze do toho nikdo jiny nesahne). */
static bool w25q_be_probe(void) { return w25q_init(); }
static bool w25q_be_read(uint32_t off, uint8_t *buf, uint32_t len)
{
    return w25q_read(W25Q_DATA_BASE + off, buf, len);
}
static bool w25q_be_write(uint32_t off, const uint8_t *buf, uint32_t len)
{
    return w25q_write(W25Q_DATA_BASE + off, buf, len);
}
static bool w25q_be_erase(uint32_t off)
{
    return w25q_erase_sector(W25Q_DATA_BASE + off);
}

const datalog_backend_t datalog_backend_w25q = {
    .name = "W25Q", .probe = w25q_be_probe, .read = w25q_be_read,
    .write = w25q_be_write, .erase = w25q_be_erase,
    .erase_size = W25Q_SECTOR_SIZE, .capacity = W25Q_DATALOG_SIZE,  /* jen 1/3 DATA regionu, viz w25q_map.h */
};

/* ── Robustni cteni jednoho zaznamu (2026-12-14, v0.45.53) ────────────────────
 * 🔴 MERENO: v okne ~2 ms kolem 1,3 s po startu cte linka QSPI IO1 (PD12) obcas 1
 * misto 0 (bit 1 nebo 5 bajtu = oba nese IO1 v quad rezimu; `datalog scan` porovnal
 * 6 vadnych bootovych cteni s dnesnim ctenim: vzdy jediny bit 0->1). Sken hlavy to
 * bral jako konec dat -> hlava doprostred platneho bloku -> dalsi zapisy programovaly
 * PRES nesmazanou flash (AND staryho a noveho zaznamu) = ~4700 trvale vadnych zaznamu
 * v blocich 1852-2147. Proto: opakovat s odstupem (okno ruseni je kratke) a 0xFF
 * (smazano) odlisit od vadneho zaznamu.
 * Vraci 1 = platny, 0 = smazany (vse 0xFF), -1 = vadny (ne 0xFF, CRC nesedi ani po
 * opakovani), -2 = cteni selhalo. Ocekava drzeny QSPI mutex. */
static uint32_t s_rd_retry_ok, s_rd_bad, s_rd_fail, s_nonblank_skip;

static bool rec_erased(const uint8_t *b)
{
    for (unsigned k = 0; k < DATALOG_REC_SIZE; k++) if (b[k] != 0xFFu) return false;
    return true;
}

static int read_rec_robust(uint32_t off, uint8_t *b, datalog_rec_t *r)
{
    bool any_rd = false;
    for (int t = 0; t < 5; t++) {
        if (t) osDelay(2);                       /* preckat kratke okno ruseni */
        if (!s_be->read(off, b, DATALOG_REC_SIZE)) continue;
        any_rd = true;
        if (unpack_rec(b, r)) { if (t) s_rd_retry_ok++; return 1; }
        if (rec_erased(b)) return 0;             /* 0->1 bitflip z 0xFF nic neudela */
    }
    if (!any_rd) { s_rd_fail++; return -2; }
    s_rd_bad++;
    return -1;
}

/* ── Hledani pozice zapisu po bootu ───────────────────────────────────────────
 * Blok, ktery ma v PRVNIM zaznamu nejvyssi seq, je nejnovejsi (seq roste
 * monotonne pres cely region). V nem se pak linearne najde prvni volny slot.
 * Cte CELY 32B zaznam na blok a overuje jeho CRC (2026-08-16; drive jen 4 B se
 * seq, coz propustilo garbage — viz komentar ve skenu). Pri 5445 blocich
 * (1/3 DATA regionu) je to ~174 kB, ~38 ms @ 4,6 MB/s. Zbytecne to neroste:
 * QSPI cteni je stropovane pollingem FIFO, ne velikosti bloku.
 * ⚠️ Pro SD backend (erase_size == 0) je "blok" cely region a vnitrni scan by
 * byl linearni pres miliony zaznamu -> az bude SD ziva, nahradit BINARNIM
 * hledanim hranice seq (log je monotonni, takze binarni scan je primocary). */
static void find_head(void)
{
    uint32_t nblk = s_be->erase_size ? s_be->capacity / s_be->erase_size : 1u;
    uint32_t rpb  = RECS_PER_BLOCK(s_be);
    if (rpb == 0) rpb = s_be->capacity / DATALOG_REC_SIZE;   /* SD: jeden "blok" = cely region */

    s_boot_retry_ok = 0u; s_boot_rdfail = 0u; s_boot_badcrc = 0u; s_boot_bad_n = 0u;
    s_boot_scan_ms0 = HAL_GetTick();
    uint32_t best_blk = 0, best_seq = 0;
    uint32_t blk_with_data = 0;         /* kolik bloku ma platny prvni zaznam (viz wrap nize) */
    bool found = false;
    for (uint32_t i = 0; i < nblk; i++) {
        /* ⚠️ Cte se CELY 32B zaznam a overuje se CRC (`unpack_rec`), ne jen 4 bajty
         * seq jako driv. Bez te kontroly prosel jako platny i GARBAGE z flash —
         * a protoze se bere blok s NEJVYSSIM seq, staci jediny poskozeny bajt,
         * aby si datalog myslel, ze hlava je uplne jinde. Presne to nastalo po
         * zmene kapacity regionu 2026-08-15: `seq` vyslo 3823341906 (~1,2 mld let
         * pri 10 s/zaznam) a stav logu byl cely mimo. */
        uint8_t b[DATALOG_REC_SIZE];
        datalog_rec_t probe;
        /* 🔴 2026-12-14 (v0.45.53): sken pri bootu obcas nepocital ~100 bloku, ktere `datalog scan` za behu cte
         * bez chyby (5036 bloku s daty, boot jich nasel ~4933) -> `s_count` o 13 184 mensi nez `seq` a nejstarsi
         * historie byla po restartu neviditelna. Prechodne selhani cteni / CRC se proto zkusi znovu (3x) a pocita. */
        const uint32_t rr0 = s_rd_retry_ok;
        int rr = read_rec_robust(i * s_be->erase_size, b, &probe);
        if (rr != 1 && s_boot_bad_n < DL_BOOT_BAD_N && rr != 0) {
            s_boot_bad_blk[s_boot_bad_n] = i; s_boot_bad_ms[s_boot_bad_n] = HAL_GetTick();
            memcpy(s_boot_bad_b[s_boot_bad_n], b, DATALOG_REC_SIZE); s_boot_bad_n++; s_boot_bad_buf = (uint32_t)(uintptr_t)b;
        }
        if (rr == 1 && s_rd_retry_ok != rr0) s_boot_retry_ok++;
        if (rr == -2) s_boot_rdfail++;
        if (rr == -1) s_boot_badcrc++;
        if (rr != 1) continue;                   /* prazdny NEBO poskozeny -> preskoc */
        uint32_t seq = probe.seq;
        blk_with_data++;
        if (!found || seq > best_seq) { found = true; best_seq = seq; best_blk = i; }
        /* ⚠️ Sken je 16352 QSPI transakci (cely DATA region po 4 KB blocich) a
         * `w25q_read` uvnitr POLLUJE FIFO bez yieldu. Bez tohoto ustoupeni by
         * defaultTask drzel CPU v kuse — a protoze prave defaultTask obnovuje
         * IWDG (watchdog_supervise), byl by dost dlouhy sken WATCHDOG RESET
         * (boot grace je jen 8 s). Yield po kazdych 512 blocich pusti ke slovu
         * UiTask/FpgaTask (heartbeaty) i zbytek smycky defaultTask. */
        if ((i & 511u) == 511u) osDelay(1);
    }

    s_boot_scan_ms1 = HAL_GetTick();
    if (!found) {                       /* prazdne uloziste */
        s_head = 0; s_seq = 0; s_count = 0; s_wrapped = false;
        return;
    }

    /* Prvni volny slot v nejnovejsim bloku.
     * ⚠️ Stejna CRC kontrola jako vyse (unpack_rec), NE jen syrovy `seq` — bez ni
     * tenhle vnitrni scan verí garbage stejne, jako to do 2026-08-16 delal vnejsi
     * (viz komentar u nej). Overeno na HW pres sondu 2026-08-17 PO fixu vnejsiho
     * scanu: `s_count` uz vyslo spravne (47043), ale `s_seq` byl 3823345955 —
     * temer identicka hodnota jako historicka garbage 3823341906 zminovana vyse
     * (stary obsah flash zpred zmenseni regionu 2026-08-15, ktery neni cisty 0xFF,
     * ale ani platny zaznam). Poskozeny/neplatny slot se ted bere jako HRANICE
     * hlavy stejne jako prazdny — dalsi realny zapis ho proste prepise spravnymi
     * daty (samo-opravne), takze zadne zvlastni osetreni netreba. */
    /* 🔴 2026-12-14 (v0.45.53): hlava = PRVNI SMAZANY slot (vse 0xFF), ne prvni slot, ktery neprosel CRC.
     * Drive vadny (nebo jen spatne prectenty -- viz read_rec_robust) zaznam ukoncil sken, hlava skoncila
     * uprostred dat a zapisy sly pres nesmazanou flash. Vadny slot se ted preskoci (zustava v logu jako
     * dira, ctenari ho odmitnou CRC) a `seq` je MAXIMUM platnych, aby rada nikdy necouvla. */
    uint32_t base = best_blk * s_be->erase_size;
    uint32_t used = rpb;                /* default: blok je plny */
    uint32_t last = best_seq;
    for (uint32_t k = 0; k < rpb; k++) {
        uint8_t b[DATALOG_REC_SIZE];
        datalog_rec_t probe;
        int rr = read_rec_robust(base + k * DATALOG_REC_SIZE, b, &probe);
        if (rr == 0) { used = k; break; }        /* prvni smazany slot = hlava */
        if (rr == 1 && probe.seq > last) last = probe.seq;
        /* rr -1/-2: slot NENI volny (neni prokazatelne 0xFF) -> pokracovat */
    }
    s_seq  = last;
    s_head = base + used * DATALOG_REC_SIZE;
    if (s_head >= s_be->capacity) s_head = 0;

    /* ⚠️ Kolik zaznamu v logu JE, se pozna ze STAVU FLASH — ne z absolutni hodnoty
     * `seq`. Driv tu stalo `s_wrapped = (s_seq > cap_rec)`, coz mlcky predpoklada,
     * ze log zacal na seq=1 a od te doby se nezmenila kapacita ani se nic nesmazalo.
     * Po zmensení regionu na 1/3 (2026-08-15) to hlasilo PLNY log (696960 zaznamu),
     * zatimco realne jich bylo 42989 — export pak zbytecne prosel 653k prazdnych
     * slotu. `seq` navic po dostatecne dlouhem behu pretece, takze na nem pocet
     * zaznamu stavet nelze vubec.
     *
     * Pocitame z toho, kolik BLOKU ma platna data: bloky se plni sekvencne, takze
     * (pocet plnych bloku - 1) * rpb + zaznamy v bloku s hlavou. Kruh povazujeme
     * za obehnuty, kdyz maji data uz vsechny bloky krome jednoho — pri wrapu se
     * totiz nejstarsi blok prave smazal, takze prazdny zustava. */
    uint32_t cap_rec = s_be->capacity / DATALOG_REC_SIZE;
    s_wrapped = (nblk > 1u) && (blk_with_data >= nblk - 1u);
    if (s_wrapped) {
        s_count = cap_rec;
    } else {
        uint32_t c = (blk_with_data ? (blk_with_data - 1u) * rpb : 0u) + used;
        s_count = (c > cap_rec) ? cap_rec : c;
    }
}

void datalog_init(void)
{
    if (osMutexAcquire(qspiMutexHandle, DL_LOCK_READ_MS) != osOK) return;
    /* 🔴 PORADI: NEJDRIV `s_ready`, teprve pak `s_be` (audit F-0090).
     * Komentar tu drive tvrdil, ze „nulovat az pod mutexem" chrani soubezneho
     * ctenare — NECHRANI: ctenari (`datalog_get_status`, `_read_back`,
     * `_read_bulk`, `_format_status`) QSPI mutex NEBEROU vubec, testuji jen
     * `s_ready` a pak dereferencuji `s_be`. Pri opacnem poradi je mezi temi
     * dvema prikazy okno, ve kterem plati `s_ready == 1 && s_be == NULL`,
     * tedy dereference NULL -> HardFault. Okno je uzke (dve instrukce), ale
     * dosazitelne: re-init pousti UartTask (`qspi_req_service` -> prepnuti
     * uloziste) a `datalog_get_status` vola prave okno Datalog z UiTasku
     * v kazdem tiku — obe ulohy tedy bezi soucasne kvuli temuz stisku.
     * `__DMB()` je i barierou pro prekladac („memory" clobber), takze se ty
     * dva zapisy nesmi prohodit ani pri optimalizaci. */
    s_ready = false;
    __DMB();
    s_be = NULL;
    /* Volba ulozistě. AUTO = puvodni chovani (SD ma prednost — je vetsi a
     * vyjimatelna); FLASH/SD jsou vynucene. ⚠️ Pri vynucenem SD bez karty se
     * ZAMERNE nespadne na flash: kdo si rekl o SD, nema dostat log potichu
     * jinam, nez ceka — tise presmerovany log je horsi nez zadny. */
    if (s_store_pref == DATALOG_STORE_FLASH) {
        if (datalog_backend_w25q.probe()) s_be = &datalog_backend_w25q;
    } else if (s_store_pref == DATALOG_STORE_SD) {
        if (datalog_backend_sd.probe && datalog_backend_sd.probe()) s_be = &datalog_backend_sd;
    } else {
        if (datalog_backend_sd.probe && datalog_backend_sd.probe()) s_be = &datalog_backend_sd;
        else if (datalog_backend_w25q.probe())                      s_be = &datalog_backend_w25q;
    }
    /* Kapacita 0 by v write_rec/read_back znamenala deleni nulou -> backend s
     * nesmyslnou kapacitou radeji odmitnout (napr. nedokoncena SD implementace). */
    if (s_be != NULL && s_be->capacity < DATALOG_REC_SIZE) s_be = NULL;
    /* Opacne poradi nez pri nulovani vyse: `s_be` (a hlava) MUSI byt hotove
     * driv, nez `s_ready` pusti ctenare dovnitr. */
    if (s_be != NULL) { find_head(); s_wpos += DL_POS_JUMP; __DMB(); s_ready = true; }
    osMutexRelease(qspiMutexHandle);

    s_inited = 1;
    s_next_ms = HAL_GetTick() + (uint32_t)datalog_period_s() * 1000u;
    printf("datalog: %s %s (%lu zazn., seq %lu)\n",
           s_ready ? s_be->name : "--", s_ready ? "ready" : "NEDOSTUPNE",
           (unsigned long)s_count, (unsigned long)s_seq);
}

/* ── Sber jednoho vzorku ze zivych globalu ─────────────────────────────────── */

static int16_t sens_c100(sensor_id_t id)
{
    const sensor_stat_t *s = &g_sensors[id];
    if (!s->valid || s->samples == 0) return DATALOG_INVALID16;
    float v = s->last * 100.0f;
    if (v > 32000.0f || v < -32000.0f) return DATALOG_INVALID16;
    return (int16_t)(v < 0 ? v - 0.5f : v + 0.5f);
}

/* Zaznam drzi SUROVE napeti na pinu VBAT; pri CTENI se pricte AKTUALNI korekce na baterii (dioda D3 + chyba ADC, calib.h), takze
 * zmena kalibrace opravi i stare zaznamy. Nezaznamenano (INVALID16) zustava. Vola VSECHNY cteci cesty (read_back i bulk). */
static void vbat_pin_to_batt(datalog_rec_t *r)
{
    if (r->vbat_mv == DATALOG_INVALID16) return;
    int32_t v = (int32_t)r->vbat_mv + (int32_t)(g_calib.vbat_corr_mv + (g_calib.vbat_corr_mv >= 0.0f ? 0.5f : -0.5f));
    r->vbat_mv = (int16_t)(v > 32000 ? 32000 : (v < 0 ? 0 : v));
}

static int16_t sens_mv(sensor_id_t id)
{
    const sensor_stat_t *s = &g_sensors[id];
    if (!s->valid || s->samples == 0) return DATALOG_INVALID16;
    float v = s->last;
    if (v > 32000.0f || v < -32000.0f) return DATALOG_INVALID16;
    return (int16_t)(v + 0.5f);
}

/* Kod DAC pro zaznam (STATUS #311). Ve smycce GPSDO (FLL/LOCK/HOLD) je to zaokrouhleny POVEL `g_gpsdo_code_q16`: skutecny
 * zapsany kod dithruje mezi k a k+1 s periodou 0,5 s, a vzorek po 10 s by s tim aliasoval (cas vzorku je nasobek periody),
 * povel je deterministicky. Mimo smycku (vypnuta, WAIT, rucni `dac`) je to posledni kod zapsany do cipu. Emulace (`fpgasim`)
 * ridi jen VIRTUALNI DAC, takze se nezaznamenava nic (L-0160). 0 = nezaznamenano. */
static uint16_t dac_code_now(void)
{
    if (fpga_sim_active()) return DATALOG_DAC_NONE;
    if (g_gpsdo_drive) {
        uint32_t c = ((uint32_t)g_gpsdo_code_q16 + 0x8000u) >> 16;
        return (c > 0xFFFEu) ? (uint16_t)0xFFFEu : (uint16_t)c;
    }
    if (g_dac.present && g_dac.code_valid) return g_dac.code;
    return DATALOG_DAC_NONE;
}

static void sample(datalog_rec_t *r)
{
    memset(r, 0, sizeof *r);

    fpga_meas_t m;
    int use16 = 0;
    if (fpga_freq_get_last(&m)) {
        /* fpga_freq_select() ma vnitrni stav a smi ji volat JEN FpgaTask ->
         * tady jen precteme, ktera odbocka ma platna data (bez hystereze). */
        /* FW >= 0x041E: freq16 je DRUHY KANAL, ne odbocka /16 -> zadny prechod na nej (FPGA_CAP_CHAN). */
        use16 = !(m.caps & FPGA_CAP_CHAN) && (m.error_flags & FPGA_ERR_MEAS) && !(m.status2 & FPGA_ST2_DIV16_ERR);
        r->freq_x100000 = use16 ? m.freq16_x100000 : m.frequency_x100000;
        /* F-0180: presne jen z overene dvojice /4; jinak 0 -> ulozi se x1e5. */
        if (!use16) r->freq_hz = fpga_freq_hires_hz(m.frequency_x100000,
                                                    m.edge_count, m.gate_ps);
    }
    /* 🔴 F-0172: kmitocet za periodu = PRUMER vsech mereni od minuleho zaznamu
     * (`fpga_acc_take`), ne posledni jednotlive mereni 0,25 s. Kdyz v periode
     * zadne nove mereni nebylo (ztrata signalu), zustava okamzity vzorek vyse
     * a zaznam se oznaci `freq_avg = 0` — rekonstrukce ho pak nepouzije. */
    {   double hz = 0.0;
        if (fpga_acc_take(FPGA_ACC_DATALOG, &hz, NULL) != 0u && hz > 0.0) {
            r->freq_x100000 = (uint64_t)(hz * 1e5 + 0.5);
            r->freq_hz      = hz;               /* F-0180: na flash v plne presnosti */
            r->freq_avg     = 1u;
            r->freq_pi      = 1u;        /* #471: akumulator scita dvoubodove casy */
        }
    }

    r->t_unix       = g_rtc_synced ? datalog_text_to_unix((const char *)g_rtc_text) : 0u;
    r->t_ocxo_c100  = sens_c100(SENS_T49);    /* OCXO */
    r->t_board_c100 = sens_c100(SENS_T48);    /* STM deska */
    r->ocxo_vc_mv   = sens_mv(SENS_ADS0);     /* ladici napeti */
    /* RF: ADS AIN1 je mV z AD8307; prevod na dBm dela UI (kalibrace g_calib).
     * Do logu jde SYROVE mV — kalibrace se muze zmenit, syrova hodnota ne. */
    r->rf_mv     = sens_mv(SENS_ADS1);
    r->vbat_mv      = sens_mv(SENS_VBAT);     /* zalozni CR2032 — trend stárnutí */
    if (r->vbat_mv != DATALOG_INVALID16) {   /* SENS_VBAT = baterie (pin + korekce); do logu SUROVY pin, kalibrace se muze zmenit (jako rf_mv) */
        int32_t pin = (int32_t)r->vbat_mv - (int32_t)(g_calib.vbat_corr_mv + (g_calib.vbat_corr_mv >= 0.0f ? 0.5f : -0.5f));
        r->vbat_mv = (int16_t)(pin < 0 ? 0 : pin);
    }
    r->dac_code     = dac_code_now();         /* STATUS #311: drift OCXO z kodu DAC */
    {   static gpsdo_status_t gs;             /* mimo zasobnik defaultTasku; jediny volajici */
        gpsdo_get(&gs);
        r->gp_state = (uint8_t)(gs.state + 1u); }   /* starnuti OCXO se vyhodnocuje jen z useku LOCK */

    gps_data_t g;
    gps_get(&g);
    uint8_t f = 0;
    if (g.valid)                                f |= DATALOG_F_GPS_VALID;
    if (g.fix_mode >= 3)                        f |= DATALOG_F_FIX_3D;
    if (g_spi_ok)                               f |= DATALOG_F_FPGA_LINK;
    if (g_freq_stale)                           f |= DATALOG_F_SIGNAL_LOST;
    if (use16)                                  f |= DATALOG_F_DIV16;
    if (!g.valid && g.fixes > 0)                f |= DATALOG_F_HOLDOVER;
    if (fpga_sim_active())                      f |= DATALOG_F_SIM;   /* emulovany kmitocet */
    /* 🔑 Reference vypadla behem tohohle vzorku -> mereni NEPLATI. Cte se ze
     * STICKY registru 247, takze se chyti i glitch kratsi nez perioda logu.
     * ⚠️ `LOS_XTAL` (bit2) se neuvazuje — krystal XA/XB neni osazen (trvale 1). */
    if (g_si5356_sticky & (SI5356_LOS_CLKIN | SI5356_PLL_LOL))
                                                f |= DATALOG_F_REF_LOSS;
    r->flags  = f;
    r->sats   = g.num_sat;
    r->hdop10 = (g.hdop > 0.0f && g.hdop < 25.0f) ? (uint8_t)(g.hdop * 10.0f + 0.5f) : 255u;
}

/* Zapise zaznam na s_head (vc. erase na hranici bloku). Ocekava drzeny mutex. */
static bool write_rec(const datalog_rec_t *r)
{
    if (s_be->erase_size && (s_head % s_be->erase_size) == 0) {
        /* Novy blok -> smazat (zahodi 128 nejstarsich zaznamu = kruh). */
        if (s_be->erase == NULL || !s_be->erase(s_head)) return false;
        if (s_head == 0 && s_seq != 0) s_wrapped = true;   /* obeh dokola */
    }
    /* 🔴 2026-12-14 (v0.45.53): NIKDY neprogramovat pres nesmazany slot (NOR umi jen 1->0, vysledek by byl
     * AND staryho a noveho zaznamu = dva znicene zaznamy). Mimo cerstve smazany zacatek bloku se slot
     * nejdriv precte; neni-li 0xFF, preskoci se (pocita `nonblank`) a zkusi se dalsi. */
    uint8_t b[DATALOG_REC_SIZE];
    for (uint32_t guard = 0; s_be->erase_size && (s_head % s_be->erase_size) != 0u; guard++) {
        datalog_rec_t tmp;
        if (guard >= RECS_PER_BLOCK(s_be)) return false;
        int rr = read_rec_robust(s_head, b, &tmp);
        if (rr == 0) break;                      /* volny -> zapsat sem */
        if (rr == -2) return false;              /* cteni selhalo -> zkusit priste */
        s_nonblank_skip++;
        s_head = (s_head + DATALOG_REC_SIZE) % s_be->capacity;
        s_wpos++;
        if (rr == 1 && tmp.seq > s_seq) s_seq = tmp.seq;
        if ((s_head % s_be->erase_size) == 0u) {     /* dojeli jsme na novy blok -> smazat jako obvykle */
            if (s_be->erase == NULL || !s_be->erase(s_head)) return false;
            if (s_head == 0 && s_seq != 0) s_wrapped = true;
            break;
        }
    }
    datalog_rec_t w = *r;
    if (w.seq <= s_seq) w.seq = s_seq + 1u;      /* preskok mohl najit vyssi seq -> rada nesmi couvnout */
    pack_rec(b, &w);
    if (!s_be->write(s_head, b, DATALOG_REC_SIZE)) return false;

    s_head = (s_head + DATALOG_REC_SIZE) % s_be->capacity;
    s_wpos++;
    s_seq  = w.seq;
    uint32_t cap_rec = s_be->capacity / DATALOG_REC_SIZE;
    if (s_count < cap_rec) s_count++;
    return true;
}

/* Zapise cekajici zaznam, pokud se podari ziskat flash; jinak ho necha cekat na
 * dalsi tik. `seq` se prideluje az tady, aby rada zustala souvisla. */
static void pend_write(uint32_t lock_ms)
{
    if (osMutexAcquire(qspiMutexHandle, lock_ms) != osOK) return;
    s_pend.seq = s_seq + 1u;
    bool ok = write_rec(&s_pend);
    osMutexRelease(qspiMutexHandle);
    s_pend_valid = false;
    if (!ok) {
        s_errors++;
        (void)errlog_put(ERRLOG_K_STORAGE, 2u, s_errors, s_seq, "zapis");
    }
}

void datalog_tick(void)
{
    /* F-0172: vypnuty log svuj akumulator mereni prubezne VYPRAZDNUJE — jinak by
     * prvni zaznam po zapnuti zprumeroval celou dobu vypnuti. */
    if (!s_ready || !s_enabled) {
        s_pend_valid = false;
        (void)fpga_acc_take(FPGA_ACC_DATALOG, NULL, NULL);
        return;
    }
    /* Opakovany pokus bez cekani — smycka defaultTasku se sem vrati za ~10 ms. */
    if (s_pend_valid) pend_write(0u);
    if ((int32_t)(HAL_GetTick() - s_next_ms) < 0) return;
    /* >> PLAN SE PRI VELKEM ZPOZDENI RESETUJE, NEDOHANI SE (audit F-0102).
     * `s_next_ms += perioda` je spravne pro male zpozdeni — drzi to kadenci bez
     * driftu. Kdyz ale tik nebezel dlouho (blokujici operace z UartTasku: `membench`,
     * `sd_export`, erase QSPI), zustane `s_next_ms` daleko v minulosti a nasledujici
     * tiky by zapsaly nekolik zaznamu HNED ZA SEBOU — a to se STEJNYM obsahem
     * i `t_unix`, protoze `sample()` cte ZIVE globaly, ne historii. Vznikly by tedy
     * duplikaty predstirajici mereni v case, kdy se nemerilo, a Allan rekonstruovany
     * z logu by je vzal jako plnohodnotne vzorky s tau0 = 10 s.
     * Proto: kdyz uz jsme vic nez jednu periodu pozadu, plan se posune od TEDA. */
    {
        const uint32_t per = (uint32_t)datalog_period_s() * 1000u;
        s_next_ms += per;
        if ((int32_t)(HAL_GetTick() - s_next_ms) >= 0) {
            s_next_ms = HAL_GetTick() + per;   /* zameskane vzorky se NEDOHANI */
            s_skipped++;
            /* F-0172: prumer by pokryl vic nez jednu periodu -> zahodit; zaznam
             * pak nese okamzity vzorek s `freq_avg = 0` a rekonstrukce ho vynecha. */
            (void)fpga_acc_take(FPGA_ACC_DATALOG, NULL, NULL);
        }
    }

    /* Pri obsazene flash (`membench` ji drzi sekundy, dale calib_save / syscfg /
     * qspitest) zaznam POCKA v `s_pend` a zapise se pozdeji; kratky timeout, aby
     * defaultTask nezdrzel watchdog. Ztraci se az tehdy, kdyz flash zustane
     * obsazena celou periodu a prijde dalsi vzorek. */
    if (s_pend_valid) {
        s_errors++;
        (void)errlog_put(ERRLOG_K_STORAGE, 1u, s_errors, 0u, "busy");
    }
    sample(&s_pend);
    s_pend_valid = true;
    pend_write(DL_LOCK_TICK_MS);
}

void datalog_set_enabled(bool en) { s_enabled = en; }
bool datalog_enabled(void)         { return s_enabled; }

/* ⚠️ Ctenari nize NEBEROU QSPI mutex (vola je UiTask 2x/s, UartTask i defaultTask
 * a mutex drzi i minuty trvajici `datalog_erase_all`). Proto si `s_be` prectou
 * JEDNOU do lokalu a testuji ho vedle `s_ready` — re-init z jine ulohy uprostred
 * funkce pak nemuze zpusobit dereferenci NULL (audit F-0090). Zastaraly ukazatel
 * je bezpecny: oba backendy jsou objekty se statickou dobou zivota. */
void datalog_get_status(datalog_status_t *out)
{
    if (out == NULL) return;
    const datalog_backend_t *be = s_be;
    bool rdy = s_ready && (be != NULL);
    out->backend      = rdy ? be->name : "--";
    out->ready        = rdy;
    out->enabled      = s_enabled;
    out->records      = s_count;
    out->capacity_rec = rdy ? be->capacity / DATALOG_REC_SIZE : 0u;
    out->last_seq     = s_seq;
    out->write_errors = s_errors;
    out->wrapped      = s_wrapped;
}

/* 1 = precteno, 0 = zaznam neni / poskozeny, -1 = flash obsazena (nic necteno). */
static int read_back_lock(uint32_t from_newest, datalog_rec_t *out, uint32_t lock_ms)
{
    const datalog_backend_t *be = s_be;
    if (!s_ready || be == NULL || out == NULL || from_newest >= s_count) return 0;
    uint8_t b[DATALOG_REC_SIZE];
    if (osMutexAcquire(qspiMutexHandle, lock_ms) != osOK) return -1;
    /* s_head ukazuje ZA posledni zapsany -> zpet o (from_newest+1) zaznamu. Az POD zamkem: cekani na nej muze hlavu posunout. */
    uint32_t back = (from_newest + 1u) * DATALOG_REC_SIZE;
    uint32_t off  = (s_head + be->capacity - (back % be->capacity)) % be->capacity;
    bool ok = be->read(off, b, DATALOG_REC_SIZE);
    osMutexRelease(qspiMutexHandle);
    if (!(ok && unpack_rec(b, out))) return 0;
    vbat_pin_to_batt(out);
    return 1;
}

bool datalog_read_back(uint32_t from_newest, datalog_rec_t *out)
{
    return read_back_lock(from_newest, out, DL_LOCK_READ_MS) > 0;
}

int datalog_read_back_try(uint32_t from_newest, datalog_rec_t *out)
{
    return read_back_lock(from_newest, out, 0u);
}

/* ── Bulk cteni (STATUS #142) ─────────────────────────────────────────────────
 * `datalog_read_back` plati na KAZDY 32B zaznam vlastni mutex i vlastni QSPI
 * prikaz (instrukce + 4B adresa + 8 dummy). Zmereno: ~173 us/zaznam, zatimco
 * samotnych 32 B je pri 4,6 MB/s jen ~7 us -> **rezie je 25x vetsi nez prenos**,
 * takze pruchod desitkami tisic zaznamu (okna GRAFY / KVALITA GPS / ANALYZA,
 * `datalog csv`, rekonstrukce Allanovy pyramidy) trval jednotky az desitky sekund.
 *
 * 🔑 Zaznamy davky lezi v ringu SOUVISLE: `from_newest+1` je o 32 B NIZ nez
 * `from_newest`, takze n zaznamu = jeden blok `n*32 B`. Staci ho precist najednou
 * (pripadne ve dvou kusech, kdyz prelezl pres konec ringu) a rozbalit pozpatku.
 *
 * ⚠️ Scratch je `static` — 2 kB na stack malych tasku nepatri (viz CLAUDE.md).
 * Proto je funkce chranena TIMTEZ mutexem jako cely prenos: dva soubezni ctenari
 * by si scratch prepsali.
 * 🔴 A plati to VCETNE ROZBALENI (STATUS #492): do 2026-12-26 se mutex poustel hned
 * po precteni a rozbalovalo se az potom -- jina uloha (`datalog verify`, `dump`)
 * mohla mezitim `s_bulk` prepsat. CRC by to nepoznal: zaznamy by byly platne, jen
 * z jineho mista logu. */
static uint8_t s_bulk[DATALOG_BULK_MAX * DATALOG_REC_SIZE];

/* Precte `n` po sobe jdoucich zaznamu do `s_bulk` (nejstarsi prvni). Ocekava DRZENY QSPI mutex (hlava se pod nim nehne). */
static bool bulk_read_locked(const datalog_backend_t *be, uint32_t from_newest, uint32_t n)
{
    const uint32_t cap = be->capacity;
    const uint32_t len = n * DATALOG_REC_SIZE;
    /* Zacatek bloku = pozice NEJSTARSIHO zaznamu davky (`from_newest + n - 1`),
     * tedy o (from_newest + n) zaznamu zpet od hlavy. */
    const uint32_t back  = (from_newest + n) * DATALOG_REC_SIZE;
    const uint32_t start = (s_head + cap - (back % cap)) % cap;

    if (start + len <= cap) return be->read(start, s_bulk, len);        /* jeden kus */
    const uint32_t first = cap - start;                                 /* preteklo pres konec ringu */
    return be->read(start, s_bulk, first)
        && be->read(0u, s_bulk + first, len - first);
}

/* 1 = v poradku a QSPI mutex ZUSTAVA DRZENY (volajici rozbali a pusti ho),
 * 0 = cteni selhalo, -1 = flash obsazena; v obou pripadech mutex nedrzime. */
static int bulk_fetch(const datalog_backend_t *be, uint32_t from_newest, uint32_t n, uint32_t lock_ms)
{
    if (osMutexAcquire(qspiMutexHandle, lock_ms) != osOK) return -1;
    if (bulk_read_locked(be, from_newest, n)) return 1;
    osMutexRelease(qspiMutexHandle);
    return 0;
}

uint32_t datalog_pos(void) { return s_wpos; }

int datalog_read_fwd(uint32_t *pos, datalog_rec_t *out, uint32_t max_n)
{
    const datalog_backend_t *be = s_be;
    if (!s_ready || be == NULL || pos == NULL || out == NULL || max_n == 0u) return -1;
    if (osMutexAcquire(qspiMutexHandle, DL_LOCK_READ_MS) != osOK) return -1;

    /* Od ted se hlava nehne. Pozice starsi nez nejstarsi zaznam (prepsany, smazany log) se posune na zacatek logu. */
    if (s_wpos - *pos > s_count) *pos = s_wpos - s_count;
    uint32_t n = s_wpos - *pos;                                 /* kolik jich je od `pos` do konce */
    const uint32_t behind = n;
    if (n > max_n)            n = max_n;
    if (n > DATALOG_BULK_MAX) n = DATALOG_BULK_MAX;

    int got = 0;
    if (n != 0u) {
        if (bulk_read_locked(be, behind - n, n)) {
            for (uint32_t i = 0; i < n; i++)                    /* `s_bulk` je od nejstarsiho */
                if (unpack_rec(&s_bulk[i * DATALOG_REC_SIZE], &out[got])) { vbat_pin_to_batt(&out[got]); got++; }
            *pos += n;
        } else {
            got = -1;
        }
    }
    osMutexRelease(qspiMutexHandle);
    return got;
}

int datalog_visit_try(uint32_t from_newest, uint32_t n, datalog_visit_fn fn, void *ctx)
{
    const datalog_backend_t *be = s_be;
    if (!s_ready || be == NULL || fn == NULL || n == 0u || from_newest >= s_count) return 0;
    if (n > s_count - from_newest) n = s_count - from_newest;
    if (n > DATALOG_BULK_MAX)      n = DATALOG_BULK_MAX;

    const int rr = bulk_fetch(be, from_newest, n, 0u);
    if (rr < 0) return -1;
    if (rr > 0) {
        for (uint32_t i = 0; i < n; i++) {                      /* od nejnovejsiho */
            datalog_rec_t r;
            if (unpack_rec(&s_bulk[(n - 1u - i) * DATALOG_REC_SIZE], &r)) { vbat_pin_to_batt(&r); fn(ctx, &r); }
        }
        osMutexRelease(qspiMutexHandle);
    }
    return (int)n;
}

uint32_t datalog_read_bulk(uint32_t from_newest, datalog_rec_t *out,
                           uint32_t max_n, uint32_t *consumed)
{
    if (consumed) *consumed = 0;
    const datalog_backend_t *be = s_be;
    if (!s_ready || be == NULL || out == NULL || max_n == 0u || from_newest >= s_count) return 0;

    uint32_t n = max_n;
    if (n > s_count - from_newest) n = s_count - from_newest;   /* nekoukat za nejstarsi */
    if (n > DATALOG_BULK_MAX)      n = DATALOG_BULK_MAX;
    if (n == 0u) return 0;

    if (bulk_fetch(be, from_newest, n, DL_LOCK_READ_MS) <= 0) return 0;

    /* V bufferu je nejstarsi zaznam PRVNI, volajici ceka nejnovejsi prvni. Mutex se drzi az do konce rozbaleni. */
    uint32_t got = 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *p = &s_bulk[(n - 1u - i) * DATALOG_REC_SIZE];
        if (unpack_rec(p, &out[got])) { vbat_pin_to_batt(&out[got]); got++; }   /* poskozeny/prazdny -> preskoc (jako `continue`) */
    }
    osMutexRelease(qspiMutexHandle);
    if (consumed) *consumed = n;               /* pokryte POZICE, vc. preskocenych */
    return got;
}

void datalog_format_status(char *buf, int buflen)
{
    if (buf == NULL || buflen <= 0) return;
    const datalog_backend_t *be = s_be;
    if (!s_ready || be == NULL) { snprintf(buf, (size_t)buflen, "DATALOG NEDOSTUPNE (uloziste)"); return; }
    /* `skip:` = kolikrat se plan posunul od teda, protoze tik nebezel vic nez
     * periodu (audit F-0102). Nenulove znamena DIRU v logu — a je to zamer:
     * tise dohnane duplikaty se stejnym `t_unix` by byly horsi, protoze Allan
     * rekonstruovany z logu by je vzal jako plnohodnotne vzorky. Tise prehlednuty
     * posun by ale byl taky spatne (L-0017), proto je tady. */
    snprintf(buf, (size_t)buflen, "DATALOG %s %s %lu/%lu rec seq:%lu err:%lu skip:%lu%s",
             be->name, s_enabled ? "ON" : "OFF",
             (unsigned long)s_count, (unsigned long)(be->capacity / DATALOG_REC_SIZE),
             (unsigned long)s_seq, (unsigned long)s_errors, (unsigned long)s_skipped,
             s_wrapped ? " WRAP" : "");
}

/* Diagnostika poctu zaznamu po bootu (2026-12-14): `find_head` pocita jen bloky,
 * jejichz PRVNI zaznam projde CRC. Tady se kazdy blok rozdeli podle prvniho
 * a druheho zaznamu a ohlasi se skoky seq mezi sousednimi bloky (cekano +rpb).
 * Jen cteni; vola UartTask (neni pod watchdogem), mutex se pousti po kazdem bloku. */
void datalog_scan_report(void)
{
    const datalog_backend_t *be = s_be;
    if (!s_ready || be == NULL || be->erase_size == 0u) { printf("DATALOG scan: nedostupne\n"); return; }
    const uint32_t nblk = be->capacity / be->erase_size;
    const uint32_t rpb  = RECS_PER_BLOCK(be);
    uint32_t ok1 = 0, bad1_ok2 = 0, empty = 0, rdfail = 0, jumps = 0, shown = 0;
    uint32_t prev_seq = 0; bool have_prev = false;
    for (uint32_t i = 0; i < nblk; i++) {
        uint8_t b[2u * DATALOG_REC_SIZE];
        datalog_rec_t r0, r1;
        if (osMutexAcquire(qspiMutexHandle, DL_LOCK_READ_MS) != osOK) { rdfail++; continue; }
        bool rd = be->read(i * be->erase_size, b, sizeof b);
        osMutexRelease(qspiMutexHandle);
        if (!rd) { rdfail++; continue; }
        bool v0 = unpack_rec(b, &r0), v1 = unpack_rec(b + DATALOG_REC_SIZE, &r1);
        if (v0) ok1++;
        else if (v1) {
            bad1_ok2++;
            if (shown < 12u) { printf("  blok %lu: 1. zaznam vadny, 2. seq %lu\n", (unsigned long)i, (unsigned long)r1.seq); shown++; }
        } else {
            bool erased = true;
            for (unsigned k = 0; k < DATALOG_REC_SIZE; k++) if (b[k] != 0xFFu) { erased = false; break; }
            if (erased) empty++;
            else if (shown < 12u) { printf("  blok %lu: 1. i 2. zaznam vadny (ne 0xFF)\n", (unsigned long)i); shown++; }
        }
        uint32_t s = v0 ? r0.seq : (v1 ? r1.seq - 1u : 0u);
        if (s != 0u) {
            if (have_prev && s != prev_seq + rpb && jumps < 12u)
                printf("  skok seq u bloku %lu: %lu -> %lu (cekano +%lu)\n", (unsigned long)i,
                       (unsigned long)prev_seq, (unsigned long)s, (unsigned long)rpb);
            if (have_prev && s != prev_seq + rpb) jumps++;
            prev_seq = s; have_prev = true;
        }
        if ((i & 63u) == 63u) osDelay(1);
    }
    printf("DATALOG scan: bloku %lu | 1. zaznam OK %lu | 1. vadny, 2. OK %lu | prazdne %lu | cteni selhalo %lu | skoku seq %lu\n",
           (unsigned long)nblk, (unsigned long)ok1, (unsigned long)bad1_ok2, (unsigned long)empty,
           (unsigned long)rdfail, (unsigned long)jumps);
    printf("DATALOG scan: sken pri bootu %lu..%lu ms od startu | robustni cteni: zachraneno %lu, vadnych %lu, selhalo %lu | preskoceno nesmazanych slotu %lu\n",
           (unsigned long)s_boot_scan_ms0, (unsigned long)s_boot_scan_ms1, (unsigned long)s_rd_retry_ok,
           (unsigned long)s_rd_bad, (unsigned long)s_rd_fail, (unsigned long)s_nonblank_skip);
    for (uint32_t k = 0; k < s_boot_bad_n; k++) {
        uint8_t now[DATALOG_REC_SIZE] = {0};
        bool rd = false;
        if (osMutexAcquire(qspiMutexHandle, DL_LOCK_READ_MS) == osOK) {
            rd = s_be->read(s_boot_bad_blk[k] * s_be->erase_size, now, DATALOG_REC_SIZE);
            osMutexRelease(qspiMutexHandle);
        }
        const uint8_t *q = s_boot_bad_b[k];
        printf("  boot vadny blok %lu @%lu ms (buf 0x%08lX)%s, lisi se:", (unsigned long)s_boot_bad_blk[k],
               (unsigned long)s_boot_bad_ms[k], (unsigned long)s_boot_bad_buf, rd ? "" : " [cteni ted selhalo]");
        unsigned nd = 0;
        for (unsigned j = 0; j < DATALOG_REC_SIZE; j++)
            if (q[j] != now[j]) { printf(" [%u]%02X/%02X", j, q[j], now[j]); nd++; }
        printf(nd ? "  (boot/ted)\n" : " nic -- stejna data, jiny verdikt\n");
    }
    printf("DATALOG scan: s_count %lu, s_seq %lu, rozdil %ld | sken pri bootu: zachraneno opakovanim %lu, necitelne %lu, vadne CRC %lu\n",
           (unsigned long)s_count, (unsigned long)s_seq, (long)(s_seq - s_count),
           (unsigned long)s_boot_retry_ok, (unsigned long)s_boot_rdfail, (unsigned long)s_boot_badcrc);
}

/* UART `datalog verify`: precte CELY log po blocich (jen cteni) a spocita zaznamy s vadnym CRC, ktere nejsou
 * prazdne 0xFF. Meri chybovost cteni QSPI (2026-12-14: `datalog scan` nasel nahodne vadne prvni zaznamy, ktere
 * pri dalsim cteni byly v poradku). Pouziva `s_bulk` pod QSPI mutexem jako `datalog_read_bulk`. */
void datalog_verify_report(void)
{
    const datalog_backend_t *be = s_be;
    if (!s_ready || be == NULL || be->erase_size == 0u) { printf("DATALOG verify: nedostupne\n"); return; }
    const uint32_t nblk = be->capacity / be->erase_size;
    const uint32_t chunk = sizeof s_bulk;
    uint32_t ok = 0, bad = 0, empty = 0, rdfail = 0, shown = 0, pat = 0;
    const uint32_t t0 = HAL_GetTick();
    for (uint32_t i = 0; i < nblk; i++) {
        for (uint32_t off = 0; off < be->erase_size; off += chunk) {
            if (osMutexAcquire(qspiMutexHandle, DL_LOCK_READ_MS) != osOK) { rdfail++; continue; }
            bool rd = be->read(i * be->erase_size + off, s_bulk, chunk);
            uint32_t nb = 0, ne = 0, no = 0, np = 0;
            if (rd) {
                for (uint32_t k = 0; k + DATALOG_REC_SIZE <= chunk; k += DATALOG_REC_SIZE) {
                    datalog_rec_t r;
                    if (unpack_rec(&s_bulk[k], &r)) { no++; continue; }
                    bool ff = true;
                    for (unsigned j = 0; j < DATALOG_REC_SIZE; j++) if (s_bulk[k + j] != 0xFFu) { ff = false; break; }
                    if (ff) { ne++; continue; }
                    /* Vzor stareho `qspispeed` (bajt = adresa & 0xFF), ktery do 2026-12-20 psal do
                     * zacatku logu: neni to chyba cteni, pocita se zvlast. */
                    const uint32_t a0 = i * be->erase_size + off + k;
                    bool qp = true;
                    for (unsigned j = 0; j < DATALOG_REC_SIZE; j++) if (s_bulk[k + j] != (uint8_t)((a0 + j) & 0xFFu)) { qp = false; break; }
                    if (qp) np++; else nb++;
                }
            }
            osMutexRelease(qspiMutexHandle);
            if (!rd) { rdfail++; continue; }
            ok += no; empty += ne; bad += nb; pat += np;
            if (nb && shown < 8u) { printf("  blok %lu +%lu: vadnych %lu\n", (unsigned long)i, (unsigned long)off, (unsigned long)nb); shown++; }
        }
        /* Ustupit hned po kazdem bloku. Drive se ustupovalo az po 32 blocich (~18 ms v kuse), a protoze
         * UartTask (Normal) predbiha UiTask (BelowNormal), UiTask nestihl cist dotyk: 2 ze 3 behu
         * `datalog verify` skoncily `touch: I2C4 nereaguje (8 chyb) -> recovery` (STATUS #443). */
        osDelay(1);
    }
    printf("DATALOG verify: zaznamu OK %lu, vadne CRC %lu, prazdne %lu, vzor qspispeed %lu, cteni selhalo %lu | %lu ms, QSPI presc %lu\n",
           (unsigned long)ok, (unsigned long)bad, (unsigned long)empty, (unsigned long)pat, (unsigned long)rdfail,
           (unsigned long)(HAL_GetTick() - t0), (unsigned long)hqspi.Init.ClockPrescaler);
}

bool datalog_erase_all(void)
{
    if (!s_ready) return false;
    if (osMutexAcquire(qspiMutexHandle, DL_LOCK_ERASE_MS) != osOK) return false;
    bool ok = true;
    if (s_be->erase_size && s_be->erase) {
        for (uint32_t off = 0; off < s_be->capacity; off += s_be->erase_size) {
            if (!s_be->erase(off)) { ok = false; break; }
        }
    }
    if (ok) { s_head = 0; s_seq = 0; s_count = 0; s_wrapped = false; s_errors = 0; s_pend_valid = false; s_wpos += DL_POS_JUMP; }
    osMutexRelease(qspiMutexHandle);
    return ok;
}

volatile uint8_t g_datalog_erase_req  = 0;
volatile uint8_t g_datalog_erase_busy = 0;

void datalog_erase_service(void)
{
    if (!g_datalog_erase_req) return;
    /* ⚠️ `g_datalog_erase_req` se NULUJE AZ PO dokonceni (ne pred zacatkem).
     * Erase celeho regionu trva az minuty a UI po tu dobu vidi priznak porad
     * nastaveny -> jeho `if (!g_datalog_erase_req)` guard funguje jako dedup a
     * druhe projiti potvrzovaci sekvenci uz dalsi (zbytecny) erase nezaradi.
     * Kdyby se priznak shodil hned, slo by behem jednoho mazani zaradit dalsi. */
    g_datalog_erase_busy = 1;    /* UI to ukaze v radku Stav — jinak vypada zaseknute */
    printf("DATALOG: mazu cely log (z UI), cekej...\n");
    printf("DATALOG: erase %s\n", datalog_erase_all() ? "OK" : "FAIL");
    g_datalog_erase_busy = 0;
    g_datalog_erase_req  = 0;
}

/* ── Selftest (pure logic, bez HW — soucast UART "selftest") ───────────────── */
bool datalog_selftest(void)
{
    /* 1) round-trip serializace vcetne zapornych teplot a plneho u64 kmitoctu */
    datalog_rec_t a = {
        .seq = 0x01020304u, .t_unix = 1782000000u,
        .freq_x100000 = 1000000012345ull,
        .t_ocxo_c100 = -1234, .t_board_c100 = 4567,
        .ocxo_vc_mv = 2500, .rf_mv = -455,
        .flags = DATALOG_F_GPS_VALID | DATALOG_F_DIV16, .sats = 9, .hdop10 = 12,
        .gp_state = GPSDO_LOCK + 1,
        .vbat_mv = 2920, .dac_code = 24899,
    };
    uint8_t b[DATALOG_REC_SIZE];
    datalog_rec_t r;
    pack_rec(b, &a);
    if (!unpack_rec(b, &r)) return false;
    if (r.seq != a.seq || r.t_unix != a.t_unix || r.freq_x100000 != a.freq_x100000) return false;
    if (r.t_ocxo_c100 != a.t_ocxo_c100 || r.t_board_c100 != a.t_board_c100) return false;
    if (r.ocxo_vc_mv != a.ocxo_vc_mv || r.rf_mv != a.rf_mv) return false;
    if (r.flags != a.flags || r.sats != a.sats || r.hdop10 != a.hdop10) return false;
    if (r.gp_state != a.gp_state) return false;
    if (r.dac_code != a.dac_code) return false;        /* STATUS #311 */
    /* VBAT je kvantovany na 8 mV, takze round-trip NENI presny — 2920 sedne
     * na 2920 (2920-2000=920, 920/8=115 -> 2000+115*8), ale obecne se testuje
     * jen to, ze se hodnota vejde do kroku. */
    if (r.vbat_mv < a.vbat_mv - DATALOG_VBAT_STEP_MV ||
        r.vbat_mv > a.vbat_mv + DATALOG_VBAT_STEP_MV) return false;
    /* ⚠️ Zpetna kompatibilita: STARY zaznam ma bajt 27 = 0 a MUSI se precist jako
     * "nezaznamenano", ne jako mrtva baterie 2,00 V. Sestavime takovy zaznam
     * rucne (vcetne prepocteneho CRC) a overime. */
    {   uint8_t old[DATALOG_REC_SIZE];
        datalog_rec_t o;
        pack_rec(old, &a);
        old[27] = 0u;                       /* jako by ho zapsal firmware pred 2026-08-17 */
        put_u16(old + 28, crc16(old, 28));  /* CRC bajt 27 pokryva -> prepocitat */
        if (!unpack_rec(old, &o)) return false;
        if (o.vbat_mv != DATALOG_INVALID16) return false;
    }
    /* F-0172: priznak prumeru jde tam i zpet v bitu 63 a NEMENI kmitocet;
     * stary zaznam (bit 63 = 0) se cte jako okamzity vzorek. */
    {   datalog_rec_t v = a; v.freq_avg = 1u;
        uint8_t vb[DATALOG_REC_SIZE]; datalog_rec_t vr;
        pack_rec(vb, &v);
        if (!unpack_rec(vb, &vr) || vr.freq_avg != 1u
            || vr.freq_x100000 != a.freq_x100000) return false;
        if (r.freq_avg != 0u) return false;     /* `a` byl bez priznaku */
    }
    /* F-0180: presny kmitocet jde tam i zpet BIT PRO BIT (double), `freq_x100000`
     * se z nej dopocita, priznak prumeru v bitu 63 se nemicha s exponentem. */
    {   datalog_rec_t v = a; v.freq_hz = 10000000.012345678; v.freq_avg = 1u;
        uint8_t vb[DATALOG_REC_SIZE]; datalog_rec_t vr;
        pack_rec(vb, &v);
        if (!unpack_rec(vb, &vr) || !vr.freq_exact || vr.freq_avg != 1u) return false;
        if (memcmp(&vr.freq_hz, &v.freq_hz, sizeof v.freq_hz) != 0) return false;
        if (vr.freq_x100000 != 1000000001235ull) return false;
        v.freq_hz = 10.0000000000123;           /* nizky kmitocet: nHz by tu nestacily */
        pack_rec(vb, &v);
        if (!unpack_rec(vb, &vr) || memcmp(&vr.freq_hz, &v.freq_hz, sizeof v.freq_hz) != 0) return false;
        v.freq_hz = 0.0;                        /* jen x1e5 -> stary format, nepresny */
        pack_rec(vb, &v);
        if (!unpack_rec(vb, &vr) || vr.freq_exact || vr.freq_x100000 != a.freq_x100000) return false;
        v.freq_x100000 = 0u;                    /* bez kmitoctu vubec -> 0 */
        pack_rec(vb, &v);
        if (!unpack_rec(vb, &vr) || vr.freq_exact || vr.freq_x100000 != 0u || vr.freq_hz != 0.0) return false;
    }
    /* Stary zaznam (x1e5, exponent 0) se cte jako drive a oznaci se jako nepresny. */
    {   uint8_t old[DATALOG_REC_SIZE]; datalog_rec_t o;
        pack_rec(old, &a);
        put_u64(old + 8, a.freq_x100000 | DATALOG_FREQ_AVG_BIT);
        put_u16(old + 28, crc16(old, 28));
        if (!unpack_rec(old, &o) || o.freq_exact || o.freq_avg != 1u
            || o.freq_x100000 != a.freq_x100000 || o.freq_hz != (double)a.freq_x100000 / 1e5) return false;
    }
    /* Neplatne cteni senzoru se ulozi jako "nezaznamenano". */
    {   datalog_rec_t n = a; n.vbat_mv = DATALOG_INVALID16;
        uint8_t nb[DATALOG_REC_SIZE]; datalog_rec_t nr;
        pack_rec(nb, &n);
        if (nb[27] != DATALOG_VBAT_NONE) return false;
        if (!unpack_rec(nb, &nr) || nr.vbat_mv != DATALOG_INVALID16) return false;
    }

    /* STATUS #311: `dac_code` lezi v bajtech 30..31 MIMO CRC. Stary zaznam (nuly) a smazany/poskozeny (0xFFFF) = "nezaznamenano";
     * poskozeni tohoto pole zaznam NEzneplatni (CRC ho nekryje) - je to zamer, ne chyba (viz datalog.h). */
    {   uint8_t db[DATALOG_REC_SIZE]; datalog_rec_t dr;
        pack_rec(db, &a);
        if (db[30] != (uint8_t)(24899u & 0xFFu) || db[31] != (uint8_t)(24899u >> 8)) return false;
        db[30] = 0u; db[31] = 0u;                                   /* zaznam z doby pred polem */
        if (!unpack_rec(db, &dr) || dr.dac_code != DATALOG_DAC_NONE) return false;
        db[30] = 0xFFu; db[31] = 0xFFu;
        if (!unpack_rec(db, &dr) || dr.dac_code != DATALOG_DAC_NONE) return false;
        db[30] = 0x34u; db[31] = 0x12u;
        if (!unpack_rec(db, &dr) || dr.dac_code != 0x1234u) return false;
        datalog_rec_t z = a; z.dac_code = DATALOG_DAC_NONE;
        pack_rec(db, &z);
        if (db[30] != 0u || db[31] != 0u) return false;
    }

    /* 2) poskozeny bajt musi CRC odhalit */
    b[10] ^= 0xFFu;
    if (unpack_rec(b, &r)) return false;

    /* 3) prazdny (smazana flash) slot neni zaznam */
    memset(b, 0xFF, sizeof b);
    if (unpack_rec(b, &r)) return false;

    /* 4) kalendar -> unix (vektory: epocha, prestupny rok, znamy datum) */
    if (datalog_text_to_unix("1970-01-01 00:00:00") != 0u) return false;
    if (datalog_text_to_unix("2000-03-01 00:00:00") != 951868800u) return false;
    if (datalog_text_to_unix("2026-07-20 12:34:56") != 1784550896u) return false;
    if (datalog_text_to_unix("nesmysl") != 0u) return false;

    /* 5) SD backend: 512B read-modify-write layer (SD zatím neaktivní, jen logika) */
    if (!datalog_sd_selftest()) return false;
    return true;
}

/* ── KRONIKA (#504, vypocty v `kronika.h`) ───────────────────────────────────────────────────────────────────────────────────
 * Zive: defaultTask po 10 s prida vzorek a na konci hodiny zapise jeden zaznam. Po startu UartTask doplni z datalogu useky, ktere
 * v kronice chybi (posledni necela hodina pred vypnutim; pri prvnim startu cela historie datalogu) -- zivy zapis na to pocka,
 * aby zaznamy zustaly serazene podle casu. */
static w25q_ring_t        s_kr;
static kron_acc_t         s_kr_acc;                      /* jen defaultTask */
static uint8_t            s_kr_pend[KRON_REC], s_kr_have;
static volatile uint32_t  s_kr_t0;                       /* cas prvniho ziveho vzorku (0 = zatim neni) */
static volatile uint32_t  s_kr_now;                      /* cas posledniho vzorku, pravy okraj grafu */
static volatile uint8_t   s_kr_filled;
static uint32_t           s_kr_lost;
volatile uint8_t          g_kron_cal;

void kron_init(void)
{
    if (osMutexAcquire(qspiMutexHandle, 500u) != osOK) return;
    (void)w25q_ring_init(&s_kr, W25Q_KRONIKA_BASE, W25Q_KRONIKA_SECTORS, KRON_REC);
    osMutexRelease(qspiMutexHandle);
}

uint32_t kron_count(void)   { return s_kr.count; }
uint32_t kron_lost(void)    { return s_kr_lost; }
int      kron_ready(void)   { return s_kr.ready ? (s_kr_filled ? 2 : 1) : 0; }

uint32_t kron_read_raw(uint32_t idx, uint8_t *buf, uint32_t n)
{
    if (osMutexAcquire(qspiMutexHandle, DL_LOCK_READ_MS) != osOK) return 0u;
    const uint32_t got = w25q_ring_read(&s_kr, idx, buf, n);
    osMutexRelease(qspiMutexHandle);
    return got;
}
int kron_get(const uint8_t *b, kron_rec_t *r)
{
    if (!w25q_ring_ok(&s_kr, b)) return 0;
    kron_unpack(b, r);
    return 1;
}

static int kron_store(const uint8_t rec[KRON_REC], uint32_t lock_ms)
{
    uint8_t b[KRON_REC];
    memcpy(b, rec, sizeof b);
    if (osMutexAcquire(qspiMutexHandle, lock_ms) != osOK) return 0;
    const bool ok = w25q_ring_append(&s_kr, b);
    osMutexRelease(qspiMutexHandle);
    return ok ? 1 : 0;
}

static float kron_sens(sensor_id_t id)
{
    return (g_sensors[id].valid && g_sensors[id].samples) ? g_sensors[id].last : NAN;
}

void kron_tick(void)
{
    static uint32_t s_next, s_rej, s_err;
    static uint8_t  s_boot = KRON_F_BOOT, s_first = 1u;
    if (!s_kr.ready) return;
    if (s_kr_have && s_kr_filled && kron_store(s_kr_pend, DL_LOCK_TICK_MS)) s_kr_have = 0u;
    const uint32_t now = HAL_GetTick();
    if (!s_first && (int32_t)(now - s_next) < 0) return;
    s_next = now + 10000u;

    static gpsdo_status_t gs;                            /* mimo zasobnik; jediny volajici */
    gpsdo_get(&gs);
    const uint32_t nerr = errlog_faults();
    if (s_first) {
        s_first = 0u; s_rej = gs.pps_rej; s_err = nerr;
        if (g_reset_rsr & (RCC_RSR_PORRSTF | RCC_RSR_BORRSTF)) s_boot |= KRON_F_POR;
    }
    kron_samp_t p;
    memset(&p, 0, sizeof p);
    p.t_unix = datalog_now_unix();
    if (p.t_unix == 0u) return;                          /* bez casu nema hodinovy zaznam smysl */
    gps_data_t g;
    gps_get(&g);
    p.dt_s = 10u;
    p.lock = (gs.state == GPSDO_LOCK) ? 1 : 0;
    p.flags = s_boot; s_boot = 0u;
    if (gs.state == GPSDO_HOLD)        p.flags |= KRON_F_HOLD;
    if (gs.why == GPSDO_WHY_REFEXT)    p.flags |= KRON_F_EXTREF;
    if (g_si5356_ok && (g_si5356_status & (SI5356_LOS_CLKIN | SI5356_PLL_LOL))) p.flags |= KRON_F_REFERR;
    if (g_kron_cal) { g_kron_cal = 0u; p.flags |= KRON_F_CAL; }
    p.rej = (uint16_t)(gs.pps_rej - s_rej); s_rej = gs.pps_rej;
    p.err = (uint16_t)(nerr - s_err);       s_err = nerr;
    const uint16_t dc = dac_code_now();
    p.dac = (dc == DATALOG_DAC_NONE) ? -1.0 : (g_gpsdo_drive ? (double)g_gpsdo_code_q16 / 65536.0 : (double)dc);
    p.t_ocxo = kron_sens(SENS_T49); p.t_board = kron_sens(SENS_T48);
    p.t_core = kron_sens(SENS_CORE_T); p.t_fpga = kron_sens(SENS_T4A);
    p.vc_mv = kron_sens(SENS_ADS0); p.vbat_mv = kron_sens(SENS_VBAT);
    p.tie_ns = (float)gs.x_ns; p.pm_ns = (float)gs.pm_ns;
    p.sats = g.valid ? (float)g.num_sat : 0.0f;
    p.hdop = (g.valid && g.hdop > 0.0f && g.hdop < 25.0f) ? g.hdop : NAN;
    kron_rec_t r;
    if (kron_add(&s_kr_acc, &p, &r)) {
        if (s_kr_have) s_kr_lost++;                      /* flash nedostupna pres hodinu */
        kron_pack(&r, s_kr_pend); s_kr_have = 1u;
    }
    if (s_kr_t0 == 0u) s_kr_t0 = p.t_unix;
    s_kr_now = p.t_unix;
}

/* Doplneni z datalogu. Vola UartTask (blokuje: prvni start ~1 s, jinak zlomky sekundy). */
static uint32_t kron_block_t(uint32_t pos, int last)     /* cas prvniho (posledniho) zaznamu se znamym casem v bloku; 0 = zadny */
{
    const int got = datalog_read_fwd(&pos, g_dl_uart_buf, DATALOG_BULK_MAX);
    for (int i = 0; i < got; i++) {
        const uint32_t t = g_dl_uart_buf[last ? got - 1 - i : i].t_unix;
        if (t != 0u) return t;
    }
    return 0u;
}

void kron_service(void)
{
    if (s_kr_filled || !s_kr.ready || s_kr_t0 == 0u || g_uptime_s < 20u) return;
    datalog_status_t st;
    datalog_get_status(&st);
    uint32_t from = 0u;
    for (uint32_t i = s_kr.count; i-- > 0u && from == 0u; ) {       /* posledni citelny zaznam kroniky */
        uint8_t b[KRON_REC]; kron_rec_t r;
        if (kron_read_raw(i, b, 1u) == 1u && kron_get(b, &r)) from = r.t_unix;
    }
    uint32_t n = 0u;
    if (st.ready && st.records != 0u) {
        const uint32_t end = datalog_pos();
        uint32_t lo = end - st.records, left = st.records;
        while (from != 0u && left > 2u * DATALOG_BULK_MAX) {        /* puleni: prvni zaznam novejsi nez `from` */
            const uint32_t half = left / 2u, t = kron_block_t(lo + half, 0);
            if (t != 0u && t <= from) { lo += half; left -= half; } else left = half + DATALOG_BULK_MAX;
            if (left > end - lo) left = end - lo;
            if (half <= DATALOG_BULK_MAX) break;
        }
        static kron_acc_t a;
        kron_rec_t r; uint8_t b[KRON_REC];
        uint32_t tp = 0u, tries = 0u;
        kron_acc_reset(&a);
        while ((int32_t)(end - lo) > 0) {
            const int got = datalog_read_fwd(&lo, g_dl_uart_buf, end - lo);
            if (got < 0) { if (++tries > 40u) return; osDelay(50); continue; }    /* flash obsazena: zkusi se pri dalsim volani */
            for (int k = 0; k < got; k++) {
                const datalog_rec_t *d = &g_dl_uart_buf[k];
                if (d->t_unix <= from || d->t_unix >= s_kr_t0) continue;
                kron_samp_t p;
                memset(&p, 0, sizeof p);
                const uint32_t dt = d->t_unix - tp;
                p.t_unix = d->t_unix; tp = d->t_unix;
                p.dt_s = (dt != 0u && dt <= 300u) ? (uint16_t)dt : 10u;
                p.lock = (d->gp_state == 0u) ? -1 : (d->gp_state == GPSDO_LOCK + 1u);
                p.flags = KRON_F_DLOG;
                if (d->gp_state == GPSDO_HOLD + 1u) p.flags |= KRON_F_HOLD;
                if (d->flags & DATALOG_F_REF_LOSS)  p.flags |= KRON_F_REFERR;
                p.dac = (d->dac_code == DATALOG_DAC_NONE) ? -1.0 : (double)d->dac_code;
                p.t_ocxo  = (d->t_ocxo_c100  == DATALOG_INVALID16) ? NAN : (float)d->t_ocxo_c100 * 0.01f;
                p.t_board = (d->t_board_c100 == DATALOG_INVALID16) ? NAN : (float)d->t_board_c100 * 0.01f;
                p.vc_mv   = (d->ocxo_vc_mv   == DATALOG_INVALID16) ? NAN : (float)d->ocxo_vc_mv;
                p.vbat_mv = (d->vbat_mv      == DATALOG_INVALID16) ? NAN : (float)d->vbat_mv;
                p.t_core = p.t_fpga = p.tie_ns = p.pm_ns = NAN;
                p.sats = (d->flags & DATALOG_F_GPS_VALID) ? (float)d->sats : 0.0f;
                p.hdop = (d->hdop10 == 255u) ? NAN : (float)d->hdop10 * 0.1f;
                if (kron_add(&a, &p, &r)) { kron_pack(&r, b); if (!kron_store(b, 1000u)) return; n++; }
            }
        }
        if (a.cover_s >= KRON_MIN_COVER_S) { kron_acc_close(&a, &r); kron_pack(&r, b); if (!kron_store(b, 1000u)) return; n++; }
    }
    s_kr_filled = 1u;
    if (n) printf("KRONIKA: doplneno %lu hodinovych zaznamu z datalogu\n", (unsigned long)n);
}

/* Rady pro okno GRAFY (vola jen UiTask). Cte se po 4 kB s ustupem scheduleru; pri > KS_MAX zaznamech jen cast kazdeho bloku. */
#define KS_BLK  128u
#define KS_MAX  8192u
static float   s_ks[KRON_S_N][KRON_NP] SRAM1_BSS;
static uint8_t s_ks_buf[KS_BLK * KRON_REC] SRAM1_BSS;

uint32_t kron_series_load(uint32_t win_s)
{
    static uint8_t s_n[KRON_S_N][KRON_NP];               /* do 255 zaznamu na dilek se prumeruje, dalsi uz prumer nezmeni */
    memset(s_n, 0, sizeof s_n);
    for (uint32_t f = 0; f < KRON_S_N; f++) for (uint32_t i = 0; i < KRON_NP; i++) s_ks[f][i] = NAN;
    const uint32_t cnt = s_kr.count, tend = s_kr_now;
    if (cnt == 0u || tend == 0u) return 0u;
    const uint32_t want = win_s / 3600u + 48u;           /* hodinovych zaznamu nemuze byt v okne o moc vic (navic jen kratke useky) */
    const uint32_t n = (cnt < 2u * want) ? cnt : 2u * want;
    const uint32_t take = (n <= KS_MAX) ? KS_BLK : (KS_BLK * KS_MAX / n + 1u);
    uint32_t used = 0u;
    for (uint32_t i = cnt - n; i < cnt; i += KS_BLK) {
        const uint32_t got = kron_read_raw(i, s_ks_buf, (take < cnt - i) ? take : cnt - i);
        for (uint32_t k = 0; k < got; k++) {
            kron_rec_t r;
            if (!kron_get(&s_ks_buf[k * KRON_REC], &r)) continue;
            const int c = kron_bin(r.t_unix, tend, win_s, (int)KRON_NP);
            if (c < 0) continue;
            used++;
            const float v[KRON_S_N] = { r.t_ocxo, r.t_board, r.vc_mv, r.vbat_mv, (r.dac < 0.0) ? NAN : (float)r.dac, r.t_core, r.t_fpga };
            for (uint32_t f = 0; f < KRON_S_N; f++) {
                if (v[f] != v[f] || s_n[f][c] == 255u) continue;
                const uint32_t m = ++s_n[f][c];
                s_ks[f][c] = (m == 1u) ? v[f] : s_ks[f][c] + (v[f] - s_ks[f][c]) / (float)m;
            }
        }
        osDelay(1);
    }
    return used;
}
const float *kron_series(uint32_t field) { return (field < KRON_S_N) ? s_ks[field] : NULL; }

/* Prolozeni starnuti pres celou kroniku / poslednich `days` dni; jen UartTask. */
static uint8_t  s_ku_buf[KS_BLK * KRON_REC] SRAM1_BSS;
static uint32_t s_ku_at = 0xFFFFFFFFu, s_ku_n;
int kron_rd_uart(void *ctx, uint32_t i, kron_rec_t *r)
{
    (void)ctx;
    if (i < s_ku_at || i - s_ku_at >= s_ku_n) { s_ku_at = i; s_ku_n = kron_read_raw(i, s_ku_buf, KS_BLK); }
    return i - s_ku_at < s_ku_n && kron_get(&s_ku_buf[(i - s_ku_at) * KRON_REC], r);
}
void kron_rd_reset(void) { s_ku_at = 0xFFFFFFFFu; s_ku_n = 0u; }

/* CSV; neplatna hodnota = prazdna bunka. Bez %f (nano.specs). */
static int kr_cell(char *b, size_t n, double v, int dec)
{
    if (v != v) return snprintf(b, n, ";");
    int32_t p = 1; for (int i = 0; i < dec; i++) p *= 10;
    const int32_t q = (int32_t)(fabs(v) * p + 0.5);
    if (dec == 0) return snprintf(b, n, ";%s%ld", (v < 0.0 && q) ? "-" : "", (long)q);
    return snprintf(b, n, ";%s%ld.%0*ld", (v < 0.0 && q) ? "-" : "", (long)(q / p), dec, (long)(q % p));
}
int kron_csv_header(char *b, size_t n)
{
    return snprintf(b, n, "seq;unix_utc;min;dac;lock_pct;t_ocxo_C;t_deska_C;t_mcu_C;t_fpga_C;vc_mV;faze_ns;sum1pps_ns;druzic;hdop;vbat_mV;"
                          "odmitnuto_1pps;chyb;priznaky\r\n");
}
int kron_csv_row(char *b, size_t n, const kron_rec_t *r)
{
    int k = snprintf(b, n, "%lu;%lu;%u", (unsigned long)r->seq, (unsigned long)r->t_unix, (unsigned)r->min);
    const struct { double v; uint8_t dec; } c[] = {
        { (r->dac < 0.0) ? (double)NAN : r->dac, 2 }, { (r->lock_pct == KRON_LOCK_UNK) ? (double)NAN : r->lock_pct, 0 },
        { r->t_ocxo, 2 }, { r->t_board, 2 }, { r->t_core, 1 }, { r->t_fpga, 1 }, { r->vc_mv, 1 }, { r->tie_ns, 1 }, { r->pm_ns, 2 },
        { r->sats, 2 }, { r->hdop, 1 }, { r->vbat_mv, 0 } };
    for (unsigned i = 0; i < sizeof c / sizeof c[0] && k > 0 && (size_t)k < n; i++) k += kr_cell(b + k, n - (size_t)k, c[i].v, c[i].dec);
    if (k > 0 && (size_t)k < n) k += snprintf(b + k, n - (size_t)k, ";%u;%u;0x%02X\r\n", r->rej, r->err, r->flags);
    return k;
}

/* Obnova ze zalohy (UartTask): dosavadnich <= 128 zaznamu se odlozi, pred ne se vlozi starsi ze zalohy a pak se vrati. */
static uint32_t s_ki_n, s_ki_t;
bool kron_import_begin(void)
{
    if (s_kr_filled == 0u || s_kr.count > KS_BLK) return false;
    s_ki_n = 0u; s_ki_t = 0xFFFFFFFFu;
    kron_rd_reset();
    while (s_ki_n < s_kr.count) {
        const uint32_t got = kron_read_raw(s_ki_n, &s_ku_buf[s_ki_n * KRON_REC], s_kr.count - s_ki_n);
        if (got == 0u) return false;
        s_ki_n += got;
    }
    kron_rec_t r;
    for (uint32_t i = 0; i < s_ki_n; i++) if (kron_get(&s_ku_buf[i * KRON_REC], &r) && r.t_unix < s_ki_t) s_ki_t = r.t_unix;
    if (osMutexAcquire(qspiMutexHandle, 1000u) != osOK) return false;
    const bool ok = w25q_ring_clear(&s_kr);
    osMutexRelease(qspiMutexHandle);
    return ok;
}
bool kron_import(uint8_t *b, uint32_t n)
{
    kron_rec_t r;
    for (uint32_t i = 0; i < n; i++)
        if (kron_get(b + i * KRON_REC, &r) && r.t_unix < s_ki_t && !kron_store(b + i * KRON_REC, 1000u)) return false;
    return true;
}
bool kron_import_end(void)
{
    s_ki_t = 0xFFFFFFFFu;
    const bool ok = kron_import(s_ku_buf, s_ki_n);
    kron_rd_reset();
    return ok;
}

uint32_t rtc_unix_snapshot(void) { return s_kr_now; }     /* UTC s krokem 10 s; ctou ostatni ulohy */
