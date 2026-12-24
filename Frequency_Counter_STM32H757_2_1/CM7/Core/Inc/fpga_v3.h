/* fpga_v3.h -- protokol SPI v3 (docs/PROTOKOL_V3.md): ramec 1024 B = 4 bloky x 256 B, zaznamy spojitych segmentu.
 *
 * CISTA LOGIKA BEZ HAL (preklada se i na hostu, tests/host/t_fpga_v3.c):
 *   - CRC bloku, skladani ramce MOSI (ACK, SET_CONFIG, LUT_WRITE po az 252 polozkach),
 *   - parser ramce MISO (hlavicka bloku 0, zaznamy z bloku 1-3 jen do prvniho vadneho bloku),
 *   - EMULATOR v3 (sklada ramce MISO tak, jak je bude skladat RTL: kruh zaznamu, REC_FIRST od posledniho ACK,
 *     CRC bloku, znacka bloku) -- aby se STM strana dala vyvijet a testovat bez noveho bitstreamu (L-0099),
 *   - vrstva SEGMENTY -> OKNO: z K po sobe jdoucich segmentu jednoho kanalu okno pro statistiku
 *     (dvoubodove mezi prvnimi znackami sousednich oken = teleskopuje; nejmensi ctverce pres teziste segmentu).
 *     Nizky kmitocet (perioda > L): prazdne segmenty okno prodlouzi az k pristi hrane (reciprocni citac);
 *     ztrata signalu = mezera bez hrany > 3 ocekavane periody, nejvys max_gap_ms (2,5 s jako v2).
 * 2026-10-22: do driveru (fpga_freq.c) NEZAPOJENO -- cesta v2 se nemeni.
 *
 * Jednotka casu v ramci = T_clk/16384 (100 MHz: 0,6103515625 ps), jako ve v2. */
#ifndef FPGA_V3_H
#define FPGA_V3_H

#include <stdint.h>
#include <stdbool.h>

#define FPGA_V3_LEN            1024u
#define FPGA_V3_BLK            256u
#define FPGA_V3_NBLK           4u
#define FPGA_V3_MAGIC          0xA5u
#define FPGA_V3_VER            0x03u
#define FPGA_V3_REC_LEN        31u
#define FPGA_V3_REC_PER_BLK    8u
#define FPGA_V3_REC_MAX        24u     /* 3 bloky x 8 */
#define FPGA_V3_LUTW_PER_BLK   84u     /* polozek LUT_WRITE / stranky na blok (3 B) */
#define FPGA_V3_LUTW_MAX       252u
#define FPGA_V3_P_MAX          242u    /* parametry prikazu v bloku 0: bajty 12..253 */

/* TYPE -- cislovani z FW 0x0427 (rozhodnuti uzivatele 2026-10-22) */
#define FPGA_V3_T_SETCFG       0x01u
#define FPGA_V3_T_ACK          0x06u
#define FPGA_V3_T_START        0x08u
#define FPGA_V3_T_STOP         0x09u
#define FPGA_V3_T_LUTW         0x0Au
#define FPGA_V3_T_RAW          0x0Bu
#define FPGA_V3_T_DATA         0x80u
#define FPGA_V3_T_PAGE         0xA0u
/* SET_CONFIG id (p0) */
#define FPGA_V3_CFG_CAL        0x02u
#define FPGA_V3_CFG_REF        0x04u
#define FPGA_V3_CFG_DIAG       0x05u
#define FPGA_V3_CFG_LUT        0x06u   /* 0 = zacatek zapisu, 1 = potvrzeni = prepnuti banky */
#define FPGA_V3_CFG_PRESC      0x07u
#define FPGA_V3_CFG_SEGLEN     0x08u
#define FPGA_V3_CFG_BSRC       0x09u   /* FW 0x0501: zdroj kanalu B -- bit0 = pin A misto pinu B, bit1 = invertovat */
#define FPGA_V3_CAP_BSRC       (1u << 20)   /* CAPS: SET_CONFIG 0x09 (echo bajt 66 bit3..4) */
#define FPGA_V3_CAP_AINV       (1u << 26)   /* CAPS: FW 0x050D, SET_CONFIG 0x09 bit2 = kanal A invertovany (hrana A), echo bajt 66 bit5 */
/* v0.37.0 (FW 0x0502, etapa E4): 1PPS s jemnym casem pres IDES8 (krok 1,25 ns, PROTOKOL_V3 kap. 3.1 bajty 50, 68..95) */
#define FPGA_V3_CAP_PPS_IDES   (1u << 17)   /* CAPS: PTS 1PPS je jemny cas (PFLAGS bit1) */
/* v0.38.0 (FW 0x0503, etapa E5): predelicka vstupu P = 2^p (p 0..4), SET_CONFIG 0x07 p1 = kanal, p2 = p; plati od
 * hranice segmentu, 2 segmenty kolem zmeny neplatne. log2 P segmentu v bajtu CH zaznamu (bity 6:4), X pocita DELENE hrany. */
#define FPGA_V3_CAP_PRESC      (1u << 18)   /* CAPS: predelicka pin_cnt3 */
/* v0.39.0 (FW 0x0505): hluboky RAW zaznam do vestavene PSRAM. T_RAW p0: bit0 kanal, bity 2:1 rezim (0 = 512 do BSRAM,
 * 1 = hluboky N znacek, 2 = nacist okno w do BSRAM); p1..p3 = N (u24) / w (u16). Okno se cte strankami druhu 3. */
#define FPGA_V3_CAP_PSRAM      (1u << 21)
/* v0.40.0 (FW 0x0507): UZKA HLAVICKA (PROTOKOL_V3 kap. 3.1b) -- usetri CLS ve FPGA, STM dopocita sam:
 * SEQ (4..5), REC_HEAD (32..33, pocet zapsanych zaznamu, NE posledni), REC_FIRST (36..37) a PSEQ (68..69) jen 16 b
 * (horni bajty 0), predchozi 1PPS (84..95), TS10M, RING_FILL, RX_LAST a BUB/OVL (112..115) = 0. Rozbali
 * fpga_v3_unwrap (stav mezi ramci); BUB/OVL = priznaky z FLAGS zaznamu ramce (0/1, ne pocty). STM posila REC_ACK
 * dal 32 b, FPGA bere dolnich 16 b. */
#define FPGA_V3_CAP_NARROW     (1u << 22)
#define FPGA_V3_CAP_CSDIAG     (1u << 23)   /* CAPS (FW 0x0508, L-0242): filtr CS v PHY + citace zahozenych pulzu na CS v bajtech 132..137 */
/* v0.43.0 (FW 0x0509, STATUS #347 krok 1): kalibrace TDC hustotou kodu ze VSTUPNIHO PINU misto ring oscilatoru
 * (SET_CONFIG 0x02 p1 bit3). Signal na vstupu musi byt nesoudelny se 100 MHz (faze hran rozlozena v taktu rovnomerne,
 * napr. generator 11 603 104 Hz); zdroj posledni nebo bezici kalibrace kanalu hlasi bajt 51 bit2 (A) a bit3 (B). */
#define FPGA_V3_CAP_CALPIN     (1u << 24)
/* v0.45.20 (FW 0x050B, STATUS #382, t390): SET_CONFIG 0x07 hodnota 7 = kanal VYPNUT (retez TDC bez hran, sonda bezi dal).
 * Spinani retezu nemereneho kanalu zpozduje znacky mereneho o ~260 ps rms i pri P 16. Starsi FPGA 7 orizne na P 16. */
#define FPGA_V3_CAP_CHOFF      (1u << 25)
#define FPGA_V3_PRESC_OFF      7u           /* log2 P 7 = kanal vypnut (jen s CAPS bit25) */
#define FPGA_V3_CAL_START      0x01u        /* SET_CONFIG 0x02 p1 bit0: start sberu histogramu (bity 2:1 = maska kanalu) */
#define FPGA_V3_CAL_PIN        0x08u        /* SET_CONFIG 0x02 p1 bit3: zdroj = vstupni pin (CAPS bit24) */
#define FPGA_V3_CALW_PIN(ch)   ((uint8_t)(0x04u << ((ch) & 1u)))   /* bajt 51: kalibrace kanalu je / byla ze vstupniho pinu */
#define FPGA_V3_DEEP_MAX       699050u      /* 4 MB / 6 B */
#define FPGA_V3_DS_RDY         0x01u        /* DEEP_ST (bajt 128): PSRAM pripravena (kalibrace zapisu prosla) */
#define FPGA_V3_DS_BAD         0x02u        /* zadna latence zapisu nesedela */
#define FPGA_V3_DS_RUN         0x04u        /* hluboky zaznam bezi */
#define FPGA_V3_DS_OVF         0x08u        /* FIFO preteklo (znacky zahozeny) */
#define FPGA_V3_DS_WLOAD       0x10u        /* nacita se okno */
#define FPGA_V3_DS_WDONE       0x20u        /* okno nacteno */
#define FPGA_V3_DS_GAP         0x40u        /* audit F-0270: v zaznamu jsou mezery (kanal neznackoval: hold, maska pri CS) */
#define FPGA_V3_DS_WERR        0x80u        /* audit F-0268: okno s chybou cteni (0 znacek) */
#define FPGA_V3_DACK_N(a)      ((uint8_t)((a) & 0x0Fu))   /* bajt 127: prijate prikazy T_RAW (Gray, mod 16) */
#define FPGA_V3_DACK_CH        0x80u        /* bajt 127 bit7: kanal posledniho prijateho zaznamu */
#define FPGA_V3_PS_W0          4u           /* bajt 129 bity 4:0 = latence zapisu PSRAM - W0 [bajty]; bit5 faze cteni */
#define FPGA_V3_REC_PLOG2(r)   ((uint8_t)(((r)->ch >> 4) & 7u))   /* log2 P segmentu zaznamu */
#define FPGA_V3_PRESC_PEND     0x80u        /* PRESC A/B (bajty 64/65): zmena ceka na hranici segmentu */
#define FPGA_V3_PROBE_HZ(p)    ((double)(p) * 16000.0)   /* PROBE A/B: hrany /16 za 1 ms -> kmitocet [Hz] */
/* automaticky rozsah (navrh v3/fpga_range.c, E5): cil f/P <= 30 MHz (TDC ~20 Mznacek/s, prime pocitani ~40 MHz),
 * hystereze: nahoru kdyz f/P > 33 MHz, dolu kdyz f/(P/2) < 27 MHz; strop /16 */
#define FPGA_V3_RANGE_UP_HZ    33.0e6
#define FPGA_V3_RANGE_DOWN_HZ  27.0e6
#define FPGA_V3_RANGE_MAXLOG2  4u
#define FPGA_V3_PF_VALID       0x01u        /* PFLAGS: hrana platna */
#define FPGA_V3_PF_FINE        0x02u        /* PFLAGS: PTS z IDES8 (jinak hruby cas x 16384) */
#define FPGA_V3_PPS_ST_LOCK    0x01u        /* PPS_STATUS: PCLK bezi (rPLL zamcena a uvolnena) */
#define FPGA_V3_PPS_ST_NOFINE  0x04u        /* PPS_STATUS: posledni hrana pri zamcene PLL bez jemneho casu */
#define FPGA_V3_PPS_EPOCH(st)  ((uint8_t)((uint8_t)(st) >> 4))   /* uvolneni PCLK mod 16: zmena = jina osa jemneho casu */
/* FLAGS ramce (blok 0, bajt 3) */
#define FPGA_V3_F_NEWREC       (1u << 0)
#define FPGA_V3_F_RINGOVF      (1u << 1)
#define FPGA_V3_F_CAL          (1u << 2)
#define FPGA_V3_F_FAST         (1u << 3)
#define FPGA_V3_F_RXERR        (1u << 4)
#define FPGA_V3_F_CMDDONE      (1u << 5)
/* FLAGS zaznamu */
#define FPGA_V3_R_INVALID      (1u << 0)
#define FPGA_V3_R_PRESC        (1u << 1)
#define FPGA_V3_R_BUBBLE       (1u << 2)
#define FPGA_V3_R_CS           (1u << 3)
#define FPGA_V3_R_CCD          (1u << 4)
#define FPGA_V3_R_SAT          (1u << 5)
#define FPGA_V3_R_FAST         (1u << 6)

/* sirky poli zaznamu (rozbaluji se modularne, fpga_v3_grp_feed) */
#define FPGA_V3_X0_BITS        40u
#define FPGA_V3_T0_BITS        48u

/* navratove kody parseru */
#define FPGA_V3_OK             0
#define FPGA_V3_E_MAGIC        (-1)
#define FPGA_V3_E_VER          (-2)
#define FPGA_V3_E_CRC0         (-3)
#define FPGA_V3_E_LEN          (-4)

typedef struct {
    uint32_t pseq;               /* poradi hrany 1PPS */
    uint64_t pts;                /* cas hrany [T/16384], u48 */
    uint8_t  pflags;
    int8_t   d;                  /* FW 0x0502: jemny - hruby cas [takty] (diagnostika osy a poradi bitu IDES8) */
} fpga_v3_pps_t;

/* hlavicka (blok 0) ramce MISO -- offsety viz PROTOKOL_V3.md kap. 3.1 */
typedef struct {
    uint8_t  type, flags;
    uint32_t seq;
    uint16_t frame_len;
    uint8_t  nblk;
    uint8_t  blk_ok;             /* bit k = CRC bloku k sedi (spocita parser) */
    uint32_t build_time, build_git;
    uint16_t fw_version;
    uint8_t  clk_mhz, seg_len_ms;
    uint32_t caps;
    uint8_t  narrow;             /* v0.40.0: CAPS bit22 -- 16b pole (seq, rec_head, rec_first, pps[0].pseq) jsou SUROVA,
                                  * rec_head = pocet zaznamu; plnou podobu jako FW <= 0x0506 da az fpga_v3_unwrap */
    uint32_t rec_head, rec_first;
    uint8_t  nrec;
    uint16_t ring_fill;
    uint8_t  clk_status, clk_loss, coh_st, coh_cnt;
    uint8_t  tdc_status[2], pps_status, cal_wait;
    uint16_t rx_crc_err, rx_len_err;
    uint16_t lut_cnt, lut_sum;
    uint16_t lut_cnt_b;          /* polozky s bitem kanalu B (bajty 122..123) */
    uint8_t  presc[2], cfg_echo;
    fpga_v3_pps_t pps[2];        /* [0] posledni, [1] predchozi */
    uint32_t pps_coarse[2];
    uint16_t probe[2];
    uint8_t  bub[2], ovl[2];
    uint8_t  cs_gl[5];           /* v0.40.8 (CAPS bit23): zahozene pulzy na CS: aktivni 1-2, 3-4, 5-8, 9+ taktu 100 MHz, v klidu (saturuji na 255; bajty 132..136) */
    uint8_t  cs_filt;            /* v0.40.8: delka filtru CS [takty 100 MHz] (bajt 137); 0 = FPGA bez citacu */
    uint32_t deep_n;             /* v0.39.0: znacek v PSRAM (bajty 124..126) */
    uint8_t  deep_st, deep_wsel; /* bajt 128 (FPGA_V3_DS_*), 129 latence zapisu PSRAM (W0 + n) a faze cteni (bit5) */
    uint8_t  deep_ack;           /* audit F-0272: bajt 127 (FPGA_V3_DACK_*) */
    uint16_t deep_win;           /* bajty 130..131: posledni (nacitane) okno */
} fpga_v3_hdr_t;

/* zaznam segmentu (31 B v ramci) */
typedef struct {
    uint16_t seg_idx;            /* dolnich 16 b cisla segmentu */
    uint8_t  ch;                 /* 0 = A, 1 = B */
    uint8_t  flags;              /* FPGA_V3_R_* */
    uint32_t n;                  /* casovane hrany (u24) */
    uint64_t x0;                 /* absolutni index prvni hrany (u40) */
    uint64_t t0;                 /* absolutni znacka prvni hrany [T/16384] (u48) */
    uint64_t sx;                 /* sum(x - x0) (u48) */
    uint64_t st;                 /* sum(t - t0) [T/16384] (u56) */
} fpga_v3_rec_t;

/* ---- ramec ---- */
uint16_t fpga_v3_blk_crc(const uint8_t *blk);                  /* CRC-16/CCITT-FALSE bajtu 0..253 bloku */
void     fpga_v3_blk_seal(uint8_t *blk);                       /* zapise CRC na 254..255 (LE) */
/* 1PPS hrany i (0 posledni, 1 predchozi) v taktech + zlomek [1/16384]: jemny cas (vraci 1), kdyz FPGA ma CAPS bit17,
 * PCLK bezi a hrana ma PFLAGS bit1; jinak hruby citac z bajtu 100.. (zlomek 0, vraci 0). */
int      fpga_v3_pps_fine(const fpga_v3_hdr_t *h, int i, uint32_t *ticks, uint16_t *frac);
/* v0.38.0: log2 P pro odhad kmitoctu f_hz (<= 0 = beze zmeny) s hysterezi proti aktualnimu cur_log2p */
uint8_t  fpga_v3_range_select(uint8_t cur_log2p, double f_hz);
/* audit F-0273: log2 P ze sondy PROBE (hrany /16 za 1 ms); PROBE = 0 (f < 16 kHz nebo bez signalu) -> 0 */
uint8_t  fpga_v3_range_probe(uint8_t cur_log2p, uint16_t probe);
uint8_t  fpga_v3_blk_ok(const uint8_t *frame);                 /* bit k = CRC bloku k sedi */
void     fpga_v3_rec_pack(uint8_t *dst, const fpga_v3_rec_t *r);    /* 31 B */
void     fpga_v3_rec_unpack(fpga_v3_rec_t *r, const uint8_t *src);

/* MOSI: hlavicka + parametry p[0..np-1] od bajtu 12, CRC vsech bloku. np <= FPGA_V3_P_MAX. */
void     fpga_v3_build(uint8_t *f, uint8_t type, uint32_t seq, const uint8_t *p, uint32_t np);
void     fpga_v3_build_ack(uint8_t *f, uint32_t seq, uint32_t rec_ack);
void     fpga_v3_build_cfg(uint8_t *f, uint32_t seq, uint8_t id, uint8_t v1, uint8_t v2);
/* LUT_WRITE: polozky v blocich 1-3 (kodovani z FW 0x0427); vraci pocet zabalenych (<= 252) a pricte je do *sum
 * stejnym vzorcem, jaky vraci FPGA v LUT_SUM (fpga_tdccal_chk). */
uint32_t fpga_v3_build_lutw(uint8_t *f, uint32_t seq, const uint8_t *ch, const uint16_t *addr, const uint16_t *neg,
                            uint32_t n, uint16_t *sum);

/* MISO: rozebere hlavicku (vyzaduje platny blok 0) a u TYPE DATA zaznamy. *n_ok = pocet SOUVISLE platnych zaznamu
 * od REC_FIRST (konci na prvnim vadnem bloku nebo nesedici znacce bloku) -> o tolik se smi posunout ACK. */
int      fpga_v3_parse(const uint8_t *f, fpga_v3_hdr_t *h, fpga_v3_rec_t *rec, uint32_t *n_ok);

/* v0.40.0 (FW 0x0507, CAPS bit22): rozbaleni uzke hlavicky. Volat na KAZDY prijaty ramec hned po fpga_v3_parse
 * (u siroke hlavicky jen zapise historii 1PPS a vrati). Po navratu ma *h stejny vyznam jako u FW <= 0x0506:
 * seq, rec_head (posledni zaznam), rec_first a pps[0].pseq 32 b, pps[1] = predchozi hrana z historie STM (PFLAGS 0,
 * kdyz STM predchozi hranu nevidel), ring_fill = pocet zaznamu v kruhu. 16b hodnota se rozbali k nejblizsi 32b
 * hodnote kolem predchozi (posun -32768..+32767): staci, kdyz STM cte ramec aspon jednou za ~13 min (512 zaznamu
 * kruhu se stejne prepise driv). Restart FPGA (SEQ ramce se nezvysil o 0..FPGA_V3_WRAP_SEQ_MAX) = novy zacatek:
 * horni bity 0, historie 1PPS pryc -> fpga_v3_link_take ho pozna jako resynchronizaci jako dosud. Restart, po kterem
 * SEQ nahodou padne do okna (~25 %), se rozbali jako skok dopredu = mezera (okna se preruseji, data zustanou spravna). */
#define FPGA_V3_WRAP_SEQ_MAX   16384u  /* FPGA sklada ramec po kazdem segmentu (~40/s) i bez cteni -> ~6,8 min pauzy STM */
typedef struct {
    uint8_t  have;               /* predchozi hodnoty platne */
    uint32_t seq, head, first, pseq;   /* posledni rozbalene (head = pocet zaznamu) */
    uint8_t  pps_have;
    fpga_v3_pps_t pps_last, pps_prev;  /* historie 1PPS (nahrazuje bajty 84..95) */
    uint32_t restarts;           /* rozpoznanych restartu FPGA (diagnostika) */
} fpga_v3_wrap_t;
void     fpga_v3_wrap_init(fpga_v3_wrap_t *w);
void     fpga_v3_unwrap(fpga_v3_wrap_t *w, fpga_v3_hdr_t *h);

/* ---- emulator FPGA v3 ---- */
#define FPGA_V3_EMU_RING       128u    /* zaznamu (64 segmentu = 1,6 s pri 25 ms); FPGA ma 512 */
typedef struct {
    double   f_hz[2];            /* kmitocet kanalu A/B; <= 0 = bez signalu (zaznamy N = 0) */
    double   sigma_ps;           /* bily sum znacky */
    uint32_t seg_ms;             /* L */
    uint32_t clk_mhz;
    uint32_t seg_idx;            /* pristi segment */
    uint32_t rec_head;           /* pocet vytvorenych zaznamu (= poradi pristiho) */
    uint32_t rec_ack;            /* posledni potvrzeny (STM: REC_ACK) */
    uint32_t seq;
    uint8_t  ovf;
    uint64_t rng;
    double   t_next[2];          /* cas pristi hrany od zacatku aktualniho segmentu [s] */
    uint64_t x_next[2];          /* absolutni index pristi hrany */
    uint8_t  p_log2[2], p_req[2], p_inv[2];   /* v0.38.0: predelicka jako RTL (SET_CONFIG 0x07, 2 neplatne segmenty) */
    uint8_t  narrow;             /* v0.40.0: skladat uzkou hlavicku jako FW 0x0507 (CAPS bit22, ACK jen dolnich 16 b) */
    double   par_ps[2];          /* v0.44.4: vsechny znacky segmentu posunute o +par (sudy SEG_IDX) / -par (lichy) [ps],
                                  * model stridave slozky z noc19 (STATUS #360); vychozi 0 */
    /* v0.45.39: chyba znacky podle faze taktu e(phi) = sum_k ph_a*cos + ph_b*sin (2 pi k phi / 10 ns) [ps], k = 1..3;
     * vychozi 0. Soucet pres znacky segmentu presne (geometricka rada), nezavisle na korekci fpga_v3_segc_corr. */
    double   ph_a[2][3], ph_b[2][3];
    /* v0.45.41: podil znacek vynechanych v souvislem useku segmentu (od N/3; model masky znacek pri CS, F-0270), vychozi 0.
     * Teziste segmentu pak NELEZI na hrane (SX/N neceloclselne) -- past v0.45.40 (faze teziste z casu mod takt). */
    double   gap_frac;
    fpga_v3_rec_t ring[FPGA_V3_EMU_RING];
} fpga_v3_emu_t;

void     fpga_v3_emu_init(fpga_v3_emu_t *e, double fa_hz, double fb_hz, double sigma_ps, uint32_t seed);
void     fpga_v3_emu_segment(fpga_v3_emu_t *e);              /* jeden segment = zaznam A + zaznam B */
void     fpga_v3_emu_frame(fpga_v3_emu_t *e, uint8_t *miso);  /* DATA ramec od rec_ack (jako RTL) */
void     fpga_v3_emu_rx(fpga_v3_emu_t *e, const uint8_t *mosi);   /* prijme ramec STM (ACK posune rec_ack) */
/* faze kanalu ch: pristi hrana za t_s od zacatku aktualniho segmentu (napr. B = A + zpozdeni pri stejnem kmitoctu) */
void     fpga_v3_emu_set_phase(fpga_v3_emu_t *e, uint8_t ch, double t_s);

/* ---- prijem zaznamu na STM ----
 * FPGA sklada ramec PRED zpracovanim ACK z teze transakce (kap. 6.1), takze kazdy zaznam prijde normalne DVAKRAT
 * (REC_FIRST < ocekavany = prekryv, ne chyba). REC_FIRST > ocekavany = mezera (preteceni kruhu): okna prerusit.
 * REC_HEAD + 1 < ocekavany = FPGA zacala znovu od 0 (reset / nove nahrani): resynchronizace. */
typedef struct {
    uint32_t expect;             /* dalsi ocekavany zaznam = REC_ACK do dalsi transakce */
    uint8_t  have;               /* expect je platny (po prvnim ramci) */
    uint32_t frames, recs, dups, gaps, gap_recs, resync;
} fpga_v3_link_t;
void     fpga_v3_link_init(fpga_v3_link_t *L);
/* Ramec DATA (po fpga_v3_parse): vrati pocet NOVYCH zaznamu, prvni je rec[*i0]; *gap = 1 -> pred nimi je mezera
 * (nebo prvni ramec / resynchronizace) -> fpga_v3_grp_break obou kanalu. */
uint32_t fpga_v3_link_take(fpga_v3_link_t *L, const fpga_v3_hdr_t *h, uint32_t n_ok, uint32_t *i0, int *gap);

/* ---- jednorazove deje (STM): udalosti z hran zaznamu (docs/PROTOKOL_V3.md kap. 10.5) ----
 * Zaznam segmentu nese PRESNE cas prvni hrany (T0); pri N = 2 i druhe (T0 + ST, index X0 + SX); pri N >= 3 jen souhrn
 * (pocet, stredni perioda ST/SX). Casuji se jen hrany >= 50 ns od predchozi casovane; delsi sekvenci zachyti RAW_CAPTURE. */
#define FPGA_V3_EV_EDGE        1u      /* presny cas jedne hrany */
#define FPGA_V3_EV_BURST       2u      /* souhrn segmentu (N >= 3): presna prvni hrana, pocet, stredni perioda */
typedef struct {
    uint8_t  ch, kind;
    uint16_t seg;                /* SEG_IDX zaznamu */
    uint32_t n;                  /* hran (EDGE: 1; BURST: hran PINU = znacky x P) */
    uint64_t x;                  /* rozbaleny index (prvni) hrany */
    uint64_t t_u;                /* rozbaleny cas (prvni) hrany [T/16384] (osa FPGA, spolecna pro A, B i 1PPS) */
    double   per_u;              /* BURST: stredni perioda PINU [jednotky], jinak 0 */
    uint8_t  plog2;              /* v0.45.23: log2 P predelicky zaznamu (casovana je kazda P-ta hrana pinu) */
} fpga_v3_ev_t;
typedef struct {
    uint8_t  have;               /* cas: SPOLECNY pro oba kanaly (jedna osa FPGA) */
    uint64_t t_raw, t_un;
    uint32_t ms;
    uint8_t  xhave[2];           /* index hrany: po kanalech */
    uint64_t x_raw[2], x_un[2];
} fpga_v3_evu_t;
void     fpga_v3_evu_init(fpga_v3_evu_t *u);
/* Platny zaznam (FLAGS bit0 = 0, N >= 1) -> udalosti do out[0..1]: N = 1 -> EDGE, N = 2 -> 2x EDGE, N >= 3 -> BURST.
 * now_ms = cas STM pri prijmu: T0 (48 b) se rozbali i pres pauzu > 171,8 s (pocet preteceni z uplynuleho casu).
 * @return pocet udalosti (0 = zaznam bez hran / neplatny) */
uint32_t fpga_v3_ev_from_rec(fpga_v3_evu_t *u, const fpga_v3_rec_t *r, uint32_t clk_mhz, uint32_t now_ms, fpga_v3_ev_t out[2]);

/* Parovani start/stop (jako jednorazovy citac intervalu): start = prvni hrana A po predchozim stopu, stop = prvni hrana B
 * po bodu okna start + w_u (#395; w_u = 0: cas > start); start starsi nez max_u se zahodi. Udalosti JEDNE hranice segmentu (A i B) se predaji spolu
 * (fpga_v3_ab_feed je seradi v case). U souhrnu (BURST) se bere jen prvni, presna hrana. Sirka pulzu = totez s kanalem B
 * na pinu A invertovanem (SET_CONFIG 0x09 = 3): A nabezne, B sestupne hrany. */
#define FPGA_V3_AB_GUARD_U     500u    /* [jednotky T/16384] ~305 ps pri 100 MHz: hrana B blize startu = soucasna */
/* #395 (v0.45.31): OKNO stopu. Stop = prvni hrana B po (start + w_u), interval = stop - start (smi byt zaporny, >= w_u).
 * w_u = 0 = puvodni pravidlo (stop po startu). Ovladac v rezimu A->B nastavi w_u = NULA - FPGA_V3_AB_WIN_U: soubeh hran A a B
 * (t394: odstup -0,13 ns -> 88 % startu zahozeno, intervaly ~0 a ~perioda) i NULA se zapornou hodnotou (B rychlejsi nez A:
 * po odectu cela perioda misto 0) pak davaji spojity vysledek kolem nuly. Cena: skutecny interval v (perioda - 1 ns, perioda)
 * se ukaze jako (-1 ns, 0) -- tataz dvojice hran z druhe strany. */
#define FPGA_V3_AB_WIN_U       1638    /* [jednotky T/16384] ~1 ns pri 100 MHz: rezerva okna pred nulou (>> sum znacek, > GUARD) */
#define FPGA_V3_AB_TST         4u      /* v0.45.3: casu startu k prvnim vydanym intervalum jednoho volani */
/* Prubezna statistika intervalu [ps] (Welford: rozptyl i pri velke stredni hodnote, napr. intervaly sekund v ps) */
typedef struct { uint32_t n; double mean, m2, min, max; } fpga_v3_stat_t;
typedef struct {
    uint8_t  armed;              /* 1 = ceka na stop */
    uint64_t t_start;
    uint64_t max_u;
    uint32_t n, lost;            /* intervalu / zahozenych startu (bez stopu do max_u) */
    uint64_t t_st[FPGA_V3_AB_TST];   /* cas startu k dt_u[i] posledniho volani fpga_v3_ab_feed (i < FPGA_V3_AB_TST) */
    /* F-0297 (v0.45.25): ZNAMENKOVA vzdalenost NEJBLIZSI hrany pinu B od startu [jednotky T/16384] pro kazdy start reseny
     * proti souhrnu B (i ten, ktery interval zahodi) = podklad NULY A-B pri tomtez signalu na obou vstupech. Interval
     * "prvni hrana B po startu" je pro zpozdeni B-A kolem 0 nebo zaporne dvojznacny o periodu. */
    fpga_v3_stat_t nr;
    int64_t  w_u;                /* #395: posun okna stopu (viz FPGA_V3_AB_WIN_U); 0 po fpga_v3_ab_init */
    uint64_t lb_t;               /* #395: posledni jednotliva hrana B bez startu -- stop pro start, ktery prijde do -w_u po ni */
    uint8_t  lb_ok;
} fpga_v3_ab_t;
void     fpga_v3_ab_init(fpga_v3_ab_t *p, uint64_t max_u);
/* @return pocet intervalu zapsanych do dt_u[0..max_out-1] [jednotky] */
uint32_t fpga_v3_ab_feed(fpga_v3_ab_t *p, const fpga_v3_ev_t *ev, uint32_t n, int64_t *dt_u, uint32_t max_out);

void     fpga_v3_stat_init(fpga_v3_stat_t *s);
void     fpga_v3_stat_add(fpga_v3_stat_t *s, double v);
double   fpga_v3_stat_mean(const fpga_v3_stat_t *s);
double   fpga_v3_stat_sd(const fpga_v3_stat_t *s);
/* Kalibrace zpozdeni A/B (B = pin A neinvertovany, SET_CONFIG 0x09 = 1): prvni hrana B minus prvni hrana A teze hranice
 * segmentu, jen |d| < lim_u (stejna hrana). @return 1 = zapocteno */
int      fpga_v3_skew_add(fpga_v3_stat_t *s, const fpga_v3_ev_t *ea, const fpga_v3_ev_t *eb, int64_t lim_u, double unit_ps);

/* Parovani po zaznamech (ovladac, FW 0x0501): FPGA posila kazdy segment jako A, pak B. Udalosti A segmentu cekaji na
 * zaznam B tehoz segmentu a predaji se spolu (fpga_v3_ab_feed). Zaznam neplatny (FLAGS bit0) -> rozpracovany start pryc.
 * Zaznam se znackami pri CS (bit3; maskovani nechava hrany po dobu transakce necasovane) se od v0.45.2 paruje taky, ale
 * interval, na kterem se takovy zaznam podili (start, stop, nebo rozpracovany start z nej), plati jen kratsi nez
 * FPGA_V3_AB_CS_LIM_U: maska je jedno souvisle okno delsi nez tato mez a prvni znacky zaznamu jsou casovane, takze
 * necasovana hrana B mezi startem a stopem by vyzadovala celou masku uvnitr intervalu. Delsi se zahodi (lost_cs).
 * Po prepnuti zdroje B (fpga_v3_pr_switch) se paruje az za zaznamem B s drzenim (bit0; starsi zaznamy jsou z puvodniho
 * zdroje), nejvys 80 zaznamu B (2 s). Rezim skew = misto intervalu zpozdeni B - A prvnich hran teze hranice segmentu
 * do sk (|d| < 50 ns). Pocitadla: zaznamy A/B, z toho neplatne a se znackami pri CS, A bez zaznamu B tehoz segmentu. */
#define FPGA_V3_AB_CS_LIM_U    (20000ull * 16384ull)   /* 200 us pri 100 MHz < transakce 1024 B pri SCK 40 MHz (205 us) */
typedef struct {
    fpga_v3_ab_t   ab;
    fpga_v3_stat_t sk;           /* zpozdeni B - A [ps] (rezim skew) */
    fpga_v3_ev_t   pa[2];        /* udalosti A cekajici na zaznam B */
    uint32_t       pan, skip_n;
    uint32_t       rec_a, rec_b, inv_a, inv_b, cs_a, cs_b, lone_a, lost_cs, gaps;
    uint64_t       t_st[FPGA_V3_AB_TST];   /* v0.45.3: cas startu k dt_u[i] posledniho volani fpga_v3_pr_rec */
    uint16_t       pa_seg;
    uint8_t        pa_have, skip, pa_cs, arm_cs;   /* pa_cs: zaznam A s bit3; arm_cs: rozpracovany start muze byt z nej */
} fpga_v3_pr_t;
void     fpga_v3_pr_init(fpga_v3_pr_t *p, uint64_t max_u);
void     fpga_v3_pr_switch(fpga_v3_pr_t *p);             /* zdroj B prepnut */
void     fpga_v3_pr_gap(fpga_v3_pr_t *p);                /* mezera v prijmu zaznamu */
/* zaznam r a jeho udalosti e[0..ne-1] (fpga_v3_ev_from_rec) -> intervaly dt_u[0..max_out-1] [jednotky]
 * @return pocet intervalu */
uint32_t fpga_v3_pr_rec(fpga_v3_pr_t *p, const fpga_v3_rec_t *r, const fpga_v3_ev_t *e, uint32_t ne, int skew,
                        double unit_ps, int64_t *dt_u, uint32_t max_out);

/* ---- segmenty -> okno ---- */
typedef struct {
    uint8_t  ch;
    uint32_t seg_first;          /* cislo prvniho segmentu okna: dolnich 16 b z ramce (NErozbaleno, rozdily mod 2^16) */
    uint32_t nseg, n_marks;
    uint64_t edges;              /* period mezi prvnimi znackami tohoto a pristiho okna (dvoubodove, teleskopuje) */
    uint64_t gate_units;         /* odpovidajici cas [T/16384] */
    double   f_2pt_hz;           /* edges / gate */
    double   f_lsq_hz;           /* nejmensi ctverce pres teziste segmentu okna (vaha N) */
    uint8_t  lsq_ok;
    /* v0.44.4 (STATUS #360): LSQ s clenem parity segmentu t = a + b*x + c*p, p = +1 sudy / -1 lichy SEG_IDX. Znacky,
     * ktere se po segmentech stridaji o +-c (noc19: A ~0,26 ps), by pri sudem poctu segmentu posunuly sklon o -0,61*c
     * se znamenkem parity prvniho segmentu okna (stredni chyba A +0,13 / -0,19 ps podle posunu mrizky). */
    uint8_t  lsq_par;            /* 1 = sklon z LSQ s clenem parity (jinak bez nej: malo segmentu / jedna parita / vyp) */
    double   par_u;              /* odhad c [jednotky T/16384]: sude segmenty o c pozdeji, liche o c drive (diagnostika) */
    uint8_t  flags_or;           /* OR priznaku zaznamu okna */
    double   xc0, tc0;           /* teziste PRVNIHO segmentu okna (absolutni, pro fazovy zaznam) */
    double   cx_rel, ct_rel;     /* teziste VSECH znacek okna relativne k (x_first, t_first): periody, jednotky -- prumerna
                                  * faze okna pro MDEV (STATUS #471) */
    uint64_t x_first, t_first;   /* prvni znacka okna (rozbalene X, T) -- teziste relativne k oknu = xc0 - x_first */
    uint32_t n0;                 /* znacek prvniho segmentu okna */
    uint8_t  p_log2;             /* v0.38.0: log2 P okna; edges, xc0, x_first a kmitocty jsou uz v PERIODACH (x P) */
    uint8_t  seg_bad;            /* v0.42.5 (L-0247): teziste nektereho segmentu okna mimo primku > FPGA_V3_SEG_BAD_PS
                                  * (fpga_v3_seg_resid) nebo od v0.42.6 SX mimo presne meze (fpga_v3_seg_sx_ok) ->
                                  * soucty ST/SX okna nejsou duveryhodne, plati dvoubodove. Vadne X0 (64*k hran) opravuje
                                  * uz fpga_v3_grp_feed (v0.42.7), dvoubodove ho jinak obsahuje taky */
    double   seg_max_ps;         /* nejvetsi |odchylka teziste| segmentu okna [ps] (posledni segment se pocita az se
                                  * zaznamem, ktery okno uzavira) */
    uint32_t cell;               /* v0.42.12: bunka mrizky K segmentu, ve ktere okno zacalo (parovani A/B) */
} fpga_v3_win_t;
#define FPGA_V3_SEG_BAD_PS   800.0       /* v0.42.11: 2000 -> 800 (dobre segmenty A za 16 h nejvys 554 ps) */

typedef struct {
    uint8_t  have_prev;          /* rozbaleni X0/T0 */
    uint64_t x_prev_raw, t_prev_raw, x_prev, t_prev;
    uint16_t seg_last;           /* posledni segment kanalu (kontrola souvislosti) */
    uint8_t  open;
    uint32_t k, n_tot;
    uint32_t seg_first;
    uint64_t x_first, t_first;
    double   sw, swx, swt, swxx, swxt;
    double   swp, swpx, swpt;    /* v0.44.4: soucty s paritou segmentu p = +-1 (sum w*p*p = sw) */
    double   xc0, tc0;
    uint32_t n0;
    uint8_t  flags_or;
    uint32_t empty;              /* prazdnych segmentu od posledni hrany v okne */
    double   per_u;              /* odhad periody [jednotky / hranu]; 0 = neznamy (pak plati max_gap_ms) */
    uint8_t  p_log2;             /* v0.38.0: log2 P rozpracovaneho okna (zmena P = okno zahodit) */
    fpga_v3_rec_t prev;          /* v0.42.5: predchozi zaznam kanalu (kontrola teziste fpga_v3_seg_resid) */
    uint8_t  prev_ok, seg_bad;
    double   seg_max_ps;
    /* v0.42.7 (L-0247): kontrola X0 proti predpovedi z T0 (fpga_v3_grp_feed) */
    double   per_ref;            /* perioda z posledni dvojice zaznamu s hranou [jednotky / hranu]; 0 = neznama */
    double   pst;                /* ST/SX posledniho zaznamu s hranou (N >= 2), 0 = neni */
    uint16_t seg_mk;             /* SEG_IDX posledniho zaznamu s hranou */
    uint8_t  pl_prev;            /* jeho log2 P */
    uint8_t  clean;              /* posledni kontrola X0 sedela do 0,1 hrany */
    /* v0.42.7: teziste segmentu ceka na kontrolu (az s dalsim zaznamem); vadny segment se do LSQ neprida */
    double   pw, pX, pT;
    double   pP;                 /* v0.44.4: parita cekajiciho segmentu (+1 sudy SEG_IDX, -1 lichy) */
    uint8_t  pend;
    uint32_t kl;                 /* segmentu v LSQ okna */
    int64_t  prev_dv;            /* v0.42.11: oprava X0 predchoziho zaznamu (X0 = surove - prev_dv), 0 = bez opravy */
    /* v0.42.12: okna na spolecne mrizce segmentu (bunka = K segmentu, cislo z fpga_v3_grp_t.seg_u) */
    uint32_t cell;               /* bunka, ve ktere zacalo rozpracovane okno */
    uint32_t clean_cell;         /* bunka, jejiz vsechny dosavadni segmenty prisly souvisle a bez hrany (okno zavrene) */
    uint8_t  clean_ok;
    /* v0.44.1 (STATUS #353): stejna oprava X0 v po sobe jdoucich zaznamech = skutecny skok indexu (napr. vystup
     * generatoru stal), ne vadne cteni -> po FPGA_V3_X0_STEP_N zaznamech prijmout surove X0 */
    int64_t  fix_dv;             /* posledni oprava X0 [hran] */
    uint8_t  fix_run;            /* kolik zaznamu po sobe melo tutez opravu */
} fpga_v3_grp_ch_t;
#define FPGA_V3_X0_STEP_N  4u    /* 4 zaznamy = 100 ms pri L 25 ms; vadne cteni FPGA (L-0247) je osamocene */

/* v0.42.9 (L-0247): zaznam odchylky X0 od predpovedi (|d| >= 0,5 hrany), diagnostika `fpga v3 x0` */
typedef struct {
    uint16_t seg;                /* SEG_IDX zaznamu */
    uint8_t  ch;
    uint8_t  st;                 /* bit0 opraveno, bit1 predchozi kontrola cista, bit2 perioda ST/SX znama */
    int32_t  d_m;                /* odchylka dx - dt/per_ref [1/1000 hrany], omezena na +-2e9 */
    int32_t  pd_m;               /* dt/pst - dt/per_ref [1/1000 hrany] (shoda dvou period), 0 bez pst */
    uint64_t dx, dt;             /* v0.42.10: surove X0 - X0 predchoziho, T0 - T0 predchoziho (pred opravou) */
    uint64_t x0;                 /* surove X0 zaznamu */
} fpga_v3_x0ev_t;
#define FPGA_V3_X0EV 16u

typedef struct {
    uint32_t k_target;           /* segmentu na okno (hradlo / L); okno konci na prvni hrane po K segmentech */
    uint32_t seg_ms;             /* L [ms]: vychozi 25, ovladac nastavi z hlavicky (seg_len_ms) */
    uint32_t max_gap_ms;         /* nejdelsi mezera bez hrany uvnitr okna: vychozi 2500 (ztrata signalu v2) */
    fpga_v3_grp_ch_t c[2];
    uint32_t x0_fix[2];          /* v0.42.7: opravenych X0 (odchylka presne 64*k hran) */
    uint32_t x0_odd[2];          /* v0.42.7: X0 mimo predpoved, neopraveno (jina odchylka nebo nejista predpoved) */
    int32_t  x0_dev[2];          /* posledni opravena odchylka [hran] */
    fpga_v3_x0ev_t x0ev[FPGA_V3_X0EV];   /* v0.42.9: poslednich 16 odchylek X0 (kruh, nx0ev = celkem) */
    uint32_t nx0ev;
    fpga_v3_x0ev_t x0big[FPGA_V3_X0EV];  /* totez jen pro |d| >= 8 hran (vzacne, jinak by je kruh vyse prepsal) */
    uint32_t nx0big;
    uint32_t sx_rep[2];          /* v0.42.11: segmentu s opravenym SX, ktere pak prosly kontrolou (zustaly v LSQ) */
    uint32_t sx_rep_x0[2];       /* z toho oprava podle opraveneho X0 (SX - (N-1)*D) */
    /* v0.42.12: rozbalene cislo segmentu (oba kanaly maji pro tyz segment totez -> okna A a B na stejne mrizce) */
    uint32_t seg_u;
    uint16_t seg_raw;
    uint8_t  seg_have;
    uint32_t x0_step[2];         /* v0.44.1: skutecnych skoku X0 (surove X0 prijato, rozpracovane okno zahozeno) */
    uint32_t seg_off;            /* v0.44.1 (STATUS #354): posun mrizky [segmenty, 0..K-1]: bunka = (seg_u + seg_off) / K */
    uint8_t  par_en;             /* v0.44.4 (STATUS #360): 1 = clen parity segmentu v LSQ okna (vychozi, grp_init) */
    /* v0.45.39 (STATUS #369, docs/audit/2026-12-01_sw-korekce-faze.md): korekce teziste segmentu tabulkou e(phi)
     * (fpga_v3_segc_corr). NULL = bez korekce; nastavuje volajici pred kazdym fpga_v3_grp_feed (grp_init ji nuluje). */
    const struct fpga_v3_segc_s *segc[2];
    uint32_t segc_n[2];          /* segmentu s korekci (diagnostika) */
} fpga_v3_grp_t;
#define FPGA_V3_PAR_MIN_SEG  4u  /* clen parity az od 4 segmentu v LSQ (3 parametry + aspon 1 stupen volnosti) */

void     fpga_v3_grp_init(fpga_v3_grp_t *g, uint32_t k_target);
void     fpga_v3_grp_break(fpga_v3_grp_t *g, uint8_t ch);   /* mezera / neplatny zaznam: okno zahodit */
/* v0.44.1: posun mrizky oken o off segmentu (mod K). Pri zmene se rozpracovana okna obou kanalu zahodi; dalsi okna
 * zacinaji na hranici nove bunky. @return 1 = mrizka se zmenila */
int      fpga_v3_grp_phase(fpga_v3_grp_t *g, uint32_t off);
/* v0.44.2: o kolik segmentu posunout mrizku, aby 1PPS (pos_us od zacatku okna) lezel co nejbliz cili tg_us; okno W_us,
 * segment L_us. Dosazitelne polohy jsou pos + n*L (mod W) -> vybere nejblizsi (pri shode tu s mensim |n|) a posune jen,
 * kdyz se tim chyba zmensi aspon o FPGA_V3_PPS_HYST_US. V klidu tedy plati |chyba| <= L/2 + HYST.
 * v0.44.1 mela hysterezi 3/4 L (vetsi nez L/2) -> 1PPS mohl zustat o 16,9 ms od cile, ackoli o 8,1 ms bylo dosazitelne
 * (deska 2026-11-05: 83,08 ms misto 108,08 ms pri cili 100 ms). @return n (kladne = 1PPS v okne o n*L pozdeji) */
#define FPGA_V3_PPS_HYST_US  500
int32_t  fpga_v3_pps_shift(int32_t pos_us, int32_t tg_us, int32_t W_us, int32_t L_us);
/* @return 1 = do *out prislo hotove okno (uzavrene prvnim zaznamem s hranou po K segmentech = zacatek dalsiho okna).
 * Zahodi rozpracovane okno: neplatny zaznam, nesouvisle SEG_IDX, mezera bez hrany nad limit (ztrata signalu). */
int      fpga_v3_grp_feed(fpga_v3_grp_t *g, const fpga_v3_rec_t *r, uint32_t clk_mhz, fpga_v3_win_t *out);

/* v0.42.12: parovani okna primarniho kanalu s oknem druheho kanalu TYCHZ segmentu (do v0.42.11 bral ovladac posledni
 * uzavrene okno B: B koncilo o ~0,68 okna driv nez A a sum zdroje prosakoval do A-B, noc 2026-10-28). Okno primarniho
 * kanalu ceka na okno druheho, ktere zacalo v teze bunce mrizky K segmentu (cell), dokud je takove okno otevrene.
 * Pomaly druhy kanal (okno pres vic bunek, perioda > hradlo): posledni uzavrene okno druheho jako do v0.42.11. */
typedef struct {
    fpga_v3_win_t a, b;          /* cekajici okno primarniho kanalu / posledni okno druheho */
    uint8_t  a_ok, b_ok;
} fpga_v3_pair_t;
typedef struct {
    fpga_v3_win_t a, b;          /* b plati jen s has_b */
    uint8_t  has_b;
} fpga_v3_pair_out_t;
void     fpga_v3_pair_init(fpga_v3_pair_t *p);
/* po kazdem zaznamu r (az po fpga_v3_grp_feed(g, r, ...)): w = okno, ktere r uzavrel (NULL = zadne), prim = primarni
 * kanal (0/1). @return pocet hotovych mereni v out[0..1] (v poradi) */
uint32_t fpga_v3_pair_feed(fpga_v3_pair_t *p, const fpga_v3_grp_t *g, uint8_t prim, const fpga_v3_rec_t *r,
                           const fpga_v3_win_t *w, fpga_v3_pair_out_t out[2]);
/* mezera v prijmu: cekajici okno primarniho kanalu ven bez druheho (out[0]), stav druheho kanalu zahodit.
 * @return 0 nebo 1 */
uint32_t fpga_v3_pair_flush(fpga_v3_pair_t *p, fpga_v3_pair_out_t out[1]);

/* jednotka casu [ps] pro clk_mhz (0 = 100 MHz) */
double   fpga_v3_unit_ps(uint32_t clk_mhz);

/* v0.42.4 (diagnostika L-0246): teziste segmentu a proti primce mezi prvni znackou a a prvni znackou NASLEDUJICIHO
 * segmentu b tehoz kanalu. Rovnomerne hrany: ST = per * SX, per = (T0b - T0a) / (X0b - X0a). *r_ps = odchylka
 * teziste (ST - per * SX) / N [ps], *sx_dev = SX - N(N-1)/2 (0 = casovana kazda hrana, jinak chybi vnitrni znacky,
 * napr. maskovani pri CS). @return 1 = spocteno; 0 = nelze (N < 2, neplatny zaznam, b neni hned dalsi segment). */
int      fpga_v3_seg_resid(const fpga_v3_rec_t *a, const fpga_v3_rec_t *b, uint32_t clk_mhz, double *r_ps,
                           int64_t *sx_dev);
/* v0.42.6 (L-0247): SX segmentu a v presnych mezich. Indexy znacek jsou ruzna cela cisla od 0 (x0) a mensi nez
 * dx = X0b - X0a (prvni znacka dalsiho segmentu) -> N(N-1)/2 <= SX <= (N-1)*dx - N(N-1)/2. Bez sumu: mimo meze = vadny
 * soucet (posun indexu, chybne horni bity), at je odchylka teziste jakkoli mala. Predpoklad jako fpga_v3_seg_resid.
 * @return 1 = v mezich nebo nelze posoudit (N < 2, saturovane N, dx >= 2^32), 0 = mimo meze */
int      fpga_v3_seg_sx_ok(const fpga_v3_rec_t *a, const fpga_v3_rec_t *b);

/* v0.43.0 (FW 0x0509, krok 1): kalibrace hustotou kodu ze VSTUPNIHO PINU plati, jen kdyz faze hran vuci taktu pokryla
 * takt za dobu sberu ROVNOMERNE. Signal soudelny se 100 MHz (10 MHz z GPSDO) da hrany jen v par kodech, faze, ktera
 * takt projde jednou a kus, nerovnomerny histogram -> tabulka by byla horsi nez z ring oscilatoru.
 * fpga_v3_calpin_cover: PRED sberem -- rovnomernost faze n hran signalu f_hz (posun faze na hranu = zlomek 100 MHz / f),
 *   @return nejvetsi odchylka obsazeni osminy taktu od 1/8 [promile] (dokonaly zdroj, bez sumu).
 * fpga_v3_calpin_check: PO sberu -- (1) neprazdnych kodu aspon 9/10 `nz_ref` (predchozi kalibrace; 0 = nezname -> 64);
 *   (2) obsazeni osmin taktu podle REFERENCNIHO histogramu `ref_h` (ten, ze ktereho je platna tabulka; bin kodu se deli
 *   mezi osminy umerne prekryvu) 1/8 +-10 % (ref_h = NULL: mez 2 se nehodnoti). *nz a *dev_permil se vyplni vzdy.
 *   @return 0 = pouzitelny, 1 = malo kodu, 2 = nerovnomerny, 3 = prazdny */
int16_t  fpga_v3_calpin_cover(double f_hz, uint32_t n);
int      fpga_v3_calpin_check(const uint32_t *hist, const uint32_t *ref_h, uint32_t nc, uint16_t nz_ref,
                              uint16_t *nz, int16_t *dev_permil);

/* ---- v0.45.7 (STATUS #366, t374): chyba casovani podle faze taktu proti generatoru koherentnimu s taktem FPGA ----
 * Generator Si5356 bezi ze stejneho VCO jako takt FPGA (CLK0 = VCO/22), takze skutecne hrany lezi PRESNE na primce
 * t_u = t0 + (x - x0) * tu (x = index hrany, tu = perioda signalu [T/16384] z deliciho pomeru MultiSynthu). Odchylka zmerene
 * znacky od primky podle faze taktu (t_u & 0x3FFF) = chyba casovani kanalu e(phi) (t374: spicka-spicka ~370-410 ps).
 * Linearni drift odchylky (teplotni putovani zpozdeni vystupu, nepresne tu) odstrani regrese odchylky na x. */
#define FPGA_V3_LIN_NB         64u     /* dilu periody taktu (256 jednotek = 156 ps) */
#define FPGA_V3_LIN_JMP        4u      /* v0.45.44: zapamatovanych skoku odchylky (diagnostika sberu, #408) */
/* v0.45.46 (#408): dil s malo daty (pod nmin_req) se doplni interpolaci ze sousedu, nejvys FILL_MAX dilu a nejvys RUN_MAX
 * za sebou. Faze znacky je kvantovana kody TDC (~150 kodu na periodu = 2-3 na dil); bin kalibrace sirsi nez dil (156 ps)
 * necha dil prazdny -- casy v te fazi TDC nevydava (deska 2026-12-05: dil 20 kanalu A 0 znacek, sousede 140-340). */
#define FPGA_V3_LIN_FILL_MAX   4u
#define FPGA_V3_LIN_RUN_MAX    2u
#define FPGA_V3_LIN_JUMP_U     65536.0 /* v0.45.44: skok odchylky mezi sousednimi vzorky [jednotky] = 40 ns (sum ~85 ps) */
typedef struct {
    double   tu;                 /* perioda signalu [jednotky T/16384]; 0 = nepouzito */
    uint8_t  have;
    uint64_t t0, x0;             /* prvni znacka */
    uint32_t n[FPGA_V3_LIN_NB];
    double   s[FPGA_V3_LIN_NB], ss[FPGA_V3_LIN_NB], sd[FPGA_V3_LIN_NB];  /* soucty odchylky r, r^2 a d = (x-x0)*1e-9 */
    uint32_t N;
    double   S_d, S_dd, S_r, S_dr;   /* globalni regrese r na d (drift) */
    /* v0.45.44 (STATUS #408): diagnostika sberu -- skok odchylky mezi po sobe jdoucimi vzorky > FPGA_V3_LIN_JUMP_U (vadny
     * index nebo cas jednoho vzorku; tabulka B z udalosti 2026-12-05 sum 1,5e9 ps) a faze mimo rozsah (dil nelze urcit) */
    double   r_last;
    uint64_t x_last;
    uint32_t njump, nbadph;
    struct { uint32_t i; int64_t dx; double dr, r; } jmp[FPGA_V3_LIN_JMP];
} fpga_v3_lin_t;
typedef struct {
    uint32_t n, nmin;            /* znacek celkem, nejmene v dilu (v0.45.46: mezi dily, ktere se nedoplnovaly) */
    uint32_t nfill;              /* v0.45.46: dilu doplnenych interpolaci (malo dat, typicky mezera v kodech TDC) */
    double   rms_in;             /* rms odchylky uvnitr dilu (nahodna slozka) [jednotky] */
    double   pp, rms;            /* rozkmit a rms tabulky e(phi) [jednotky] */
    double   drift;              /* sklon odchylky [jednotek na 1e9 hran] */
} fpga_v3_lin_res_t;
/* ---- v0.45.47 (STATUS #406): zaznej mereneho signalu s referenci 10 MHz ----
 * Chyba okna vyskoci z ~20 na 130-220 ps, kdyz signal lezi ~0,2-5 Hz od nasobku 10 MHz nebo od 10 MHz/n (MERENI 2026-12-04,
 * #403: 5/10/20 MHz ano, 12,5 MHz ne; maximum ~1-3 Hz, nad ~10 Hz se v okne 0,25 s zprumeruje). Zaznej = |f - n*10 MHz|
 * (f >= 10 MHz/1,5) nebo |n*f - 10 MHz| (10 MHz/n, n = 2..FPGA_V3_BEAT_SUB_MAX). Pasmo nebezpeci LO..HI. Koherentni signal
 * (zaznej ~0, napr. generator z teze reference) je mimo pasmo -- chybu faze tam opravuje korekce #369. */
#define FPGA_V3_BEAT_REF_HZ   10.0e6
#define FPGA_V3_BEAT_SUB_MAX  10
#define FPGA_V3_BEAT_LO_HZ    0.15
#define FPGA_V3_BEAT_HI_HZ    8.0
/* @return zaznej [Hz] k nejblizsimu vztahu, -1 = zadny (f mimo rozsah); *rel = +n (n*10 MHz), -n (10 MHz/n), 0 = zadny */
double   fpga_v3_ref_beat(double f_hz, int32_t *rel);
/* perioda vystupu Si5356 v jednotkach T/16384 taktu FPGA z parametru MultiSynthu (si5356_ms_t), 0 = neplatne */
double   fpga_v3_lin_tu(uint32_t p1, uint32_t p2, uint32_t p3, uint8_t rexp);
void     fpga_v3_lin_init(fpga_v3_lin_t *L, double tu);
void     fpga_v3_lin_add(fpga_v3_lin_t *L, uint64_t x, uint64_t t_u);
/* v0.45.40 (STATUS #369): vzorek = TEZISTE SEGMENTU r (x_u, t_u = rozbaleny index a cas jeho prvni znacky). Segment
 * koherentniho generatoru ma ~10^5 znacek ve skoro stejne fazi -> sum teziste ~0,2 ps proti ~85 ps jedne udalosti, tabulka
 * za 2 min bez sumu dilu. Jen predelicka P 1 (x = nedelene hrany, tu = perioda generatoru). */
void     fpga_v3_lin_add_seg(fpga_v3_lin_t *L, uint64_t x_u, uint64_t t_u, const fpga_v3_rec_t *r);
/* tabulka e(phi) [jednotky, stredy dilu, prumer pres dily 0]. @return 0 = malo dat (nejmene v dilu < nmin_req) */
int      fpga_v3_lin_table(const fpga_v3_lin_t *L, uint32_t nmin_req, int16_t tab[FPGA_V3_LIN_NB], fpga_v3_lin_res_t *res);
/* chyba znacky s casem t_u z tabulky (linearni interpolace mezi stredy dilu, periodicky) [jednotky]; korekce = t_u - vysledek */
int32_t  fpga_v3_lin_corr(const int16_t tab[FPGA_V3_LIN_NB], uint64_t t_u);

/* ---- v0.45.39 (STATUS #369): tataz tabulka e(phi) na cestu KMITOCTU (teziste segmentu v LSQ okna) ----
 * Znacky segmentu maji casy t0 + j*dt (j = 0..n-1, dt = 2*ST/(n*(n-1)) = rozestup znacek), tedy faze phi_j = phi0 + j*d
 * (phi0 = T0 mod 16384, d = dt mod 16384). Oprava teziste = stredni e(phi_j) pres znacky:
 *   - vsechny znacky v rozsahu < 1 dilu tabulky (koherentni signal, 10 / 5 / 1 MHz proti 100 MHz): primo tabulka
 *     (fpga_v3_lin_corr) ve fazi teziste -- vcetne skoku na hranici periody;
 *   - jinak presny prumer pres Fourierovu radu tabulky (FPGA_V3_SEGC_K harmonickych, Dirichletovo jadro); u signalu
 *     nesoudelneho se 100 MHz klesne k ~0 (chyba se v segmentu sama zprumeruje). */
#define FPGA_V3_SEGC_K   16u
typedef struct fpga_v3_segc_s {
    int16_t tab[FPGA_V3_LIN_NB];
    double  ca[FPGA_V3_SEGC_K + 1u], cb[FPGA_V3_SEGC_K + 1u];   /* e(phi) ~ sum_k ca*cos + cb*sin (2 pi k phi / 16384) */
} fpga_v3_segc_t;
void   fpga_v3_segc_set(fpga_v3_segc_t *s, const int16_t tab[FPGA_V3_LIN_NB]);
/* stredni chyba znacek segmentu r [jednotky T/16384]; korigovane teziste = surove - vysledek */
double fpga_v3_segc_corr(const fpga_v3_segc_t *s, const fpga_v3_rec_t *r);

/* Selftest (na cili i hostu): CRC bloku, zaznam, MOSI/LUT_WRITE, emulator -> parser -> okno (kmitocet), vadny blok
 * (opakovani od ACK), preteceni kruhu, rozbaleni T0 pres 2^48. @return true = PASS */
bool     fpga_v3_selftest(void);
int      fpga_v3_selftest_fail_line(void);   /* radek prvni neuspesne kontroly (0 = PASS) */

#endif /* FPGA_V3_H */
