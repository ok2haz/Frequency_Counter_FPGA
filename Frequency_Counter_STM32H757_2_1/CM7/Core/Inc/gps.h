/*
 * gps.h — u-blox NEO-7M GPS na USART1 (9600 8N1), NMEA parser.
 *
 * USART1 je vyhrazen pro GPS (konzole je na USB CDC). RX bajty jdou z ISR
 * (HAL_UART_RxCpltCallback v usart.c) do GpsRxQueue; vybira je drain
 * v defaultTasku (freertos.c, vlastni GpsTask neexistuje) a krmi
 * gps_feed_char(), ktery sklada NMEA vety a parsuje $xxRMC/GGA/GSA/GSV.
 *
 * Bez float v printf: souradnice se drzi celociselne ve stupnich x 1e7
 * (lat_e7/lon_e7, audit F-0070) a formatuji se pres integer extrakci
 * (newlib-nano nelinkuje %f).
 *
 * STM -> GPS: UBX-CFG-TP5 (TIMEPULSE: s fixem 1PPS na FPGA PIN33, bez fixu 10 Hz;
 * 1PPS do STM32 nevede), na vyzadani UBX-CFG-TMODE2 (SURVEY) a UBX-CFG-GNSS
 * (UART `gps glonass`). Navazujici: viz [[gps-todo]].
 */
#ifndef INC_GPS_H_
#define INC_GPS_H_

#include <stdint.h>
#include <stdbool.h>

#define GPS_MAX_SATS 24   /* max druzic v poli sats[] (GSV, multi-souhvezdi); vic ignorujeme */

/* Souhvezdi (index do GSV akumulatoru + barveni sky plotu). Odvozeno z 2-znak
 * NMEA talkeru: GP=GPS, GL=GLONASS, GA=Galileo, GB/BD=BeiDou. */
typedef enum {
  GPS_CONSTEL_GPS = 0,
  GPS_CONSTEL_GLONASS,
  GPS_CONSTEL_GALILEO,
  GPS_CONSTEL_BEIDOU,
  GPS_CONSTEL_N          /* pocet podporovanych souhvezdi */
} gps_constel_t;

/* Jedna druzice z GSV: PRN, elevace, sila signalu C/N0. */
typedef struct {
  uint8_t  prn;      /* cislo druzice */
  uint8_t  elev;     /* elevace [°] (0..90) */
  uint8_t  snr;      /* C/N0 [dB-Hz], 0 = netrackovana (prazdne pole v GSV) */
  uint8_t  constel;  /* gps_constel_t — souhvezdi (per-talker, sky plot) */
  uint16_t azim;     /* azimut [°] (0..359, 0 = sever) — sky plot v GPS okne */
} gps_sat_t;

typedef struct {
  uint8_t  valid;       /* 1 = posledni veta dava platny fix (RMC status 'A') */
  uint8_t  fix_quality; /* GGA: 0 = no fix, 1 = GPS, 2 = DGPS */
  uint8_t  num_sat;     /* GGA: pocet pouzitych druzic */
  uint8_t  hour, minute, second;   /* UTC cas */
  uint8_t  day, month;
  uint16_t year;        /* 4-mistny (2000+) */
  /* 🔴 CELOCISELNE v 1e-7 stupne, NE float (audit F-0070). `float` ma pro
   * hodnotu ~50 stupnu ULP 2^-18 = 3,81e-6 stupne, tedy **kvantizacni krok
   * 0,42 m** — a self-survey (#53) z techto hodnot pocita horizontalni rozptyl,
   * ktery ma byt meritkem konvergence. Pod tu mez se tedy nedostal, at bezel jak
   * chtel dlouho, a vypadalo to jako vlastnost anteny.
   * 1e-7 stupne = ~1,1 cm, tedy pod rozlisenim NMEA i pod tim, co GPS umi.
   * ⚠️ Skutecny zisk limituje POCET DESETIN MINUT, ktere prijimac posila:
   * `ddmm.mmmm` (4) = 1,85 m, `ddmm.mmmmm` (5) = 18,5 cm. Typ uz tedy prestal
   * byt uzkym hrdlem, ale rozliseni zaznamu ano. */
  int32_t  lat_e7;      /* stupne x 1e7, + sever / - jih */
  int32_t  lon_e7;      /* stupne x 1e7, + vychod / - zapad */
  float    alt_m;       /* nadmorska vyska [m] (GGA) */
  float    speed_kn;    /* rychlost nad zemi [uzly] (RMC) */
  uint8_t  fix_mode;    /* GSA: 1 = no fix, 2 = 2D, 3 = 3D */
  uint8_t  sats_in_view;/* GSV: pocet viditelnych druzic */
  float    hdop;        /* GGA/GSA horizontalni DOP */
  float    pdop;        /* GSA pozicni DOP */
  uint32_t sentences;   /* pocet naparsovanych vet RMC/GGA/GSA/GSV (CRC ok) — diag */
  uint32_t fixes;       /* pocet platnych fixu — diag */
  gps_sat_t sats[GPS_MAX_SATS];  /* druzice v dosahu (PRN + C/N0), z GSV */
  uint8_t   sat_count;           /* pocet platnych polozek v sats[] */
  uint8_t   geoid_ok;            /* 1 = geoid_m prisel (GGA pole 11 neprazdne pri fixu) */
  float     geoid_m;             /* GGA: vyska geoidu nad elipsoidem [m]; elipsoidicka vyska = alt_m + geoid_m */
} gps_data_t;

/* Inicializace: prepne USART1 na 9600 8N1 (regen-safe, nezavisle na .ioc),
 * nahodi RX v IT rezimu a posle UBX-CFG-TP5 (TIMEPULSE 1PPS s fixem / 10 Hz bez).
 * Vola se na zacatku draineru v defaultTask. */
void gps_init(void);

/* UBX-CFG-TP5: TIMEPULSE = s fixem 1PPS (pulz 100 ms, nabezna hrana na zacatku
 * UTC sekundy; jde na FPGA PIN33 pres GPS_CLK_Buff — do STM nevede), bez fixu
 * 10 Hz se stridou 50 % (frekvence = indikator fixu).
 * Vyzaduje STM PB14 (USART1 TX) -> GPS RX. Vola gps_init a gps_tick (1x/min).
 * TX bezi v preruseni; volat jen z tasku pri bezicim scheduleru. */
void gps_config_timepulse(void);

/* Periodicka obnova TP5 (1x/min, audit F-0219) — konfigurace zije jen v RAM
 * modulu a ACK se necte. Volat VYHRADNE z defaultTasku (vedle drainu GPS). */
void gps_tick(void);

/* Anteni koax (okno NASTAVENI GPS, s_view=53): delka v desetinach metru (0 = nekompenzovat) a rychlostni
 * faktor v procentech (0 = vychozi GPS_CABLE_VF_DEF). Persistuje syscfg. Zpozdeni = L / (c·VF) jde do
 * UBX-CFG-TP5 `antCableDelay` (modul posune pulz 1PPS o tuto dobu dopredu, aby vystup odpovidal anteně,
 * ne konci kabelu). ⚠️ Fazova smycka GPSDO je RELATIVNI (viz gpsdo.h) — zpozdeni meni jen SKUTECNOU polohu
 * pulzu proti UTC, ne to, co smycka drzi. Zapisuje UiTask, cte defaultTask (gps_tick) — 16/8bit zapis je atomicky. */
#define GPS_CABLE_VF_DEF   66u        /* RG-58 / RG-213 s plnym PE; viz tabulka v okne */
#define GPS_CABLE_DM_MAX   3000u      /* 300,0 m: zpozdeni 2 us se jeste vejde do int16 antCableDelay */
extern volatile uint16_t g_gps_cable_dm;
extern volatile uint8_t  g_gps_cable_vf;
/* Zpozdeni kabelu [ns] (zaokrouhleno, 0 pri nulove delce); to, co se posila do modulu. */
int16_t gps_cable_delay_ns(void);
/* Po zmene delky/faktoru: pozadat o okamzite poslani TP5 (jinak by se nova hodnota uplatnila az za <= 1 min). */
void gps_cable_changed(void);
/* Diagnostika 1PPS (UART `gps tp`): len_us > 0 = delka pulzu s fixem, 0 = TIMEPULSE vypnout, < 0 = vychozi. */
void gps_tp_override(int32_t len_us);
void gps_tp_get(uint32_t *len_us, uint8_t *active);
/* Posun 1PPS (UBX-CFG-TP5 userConfigDelay) v ns; jen s vypnutou smyckou GPSDO. */
void gps_tp_delay(int32_t ns);
int32_t gps_tp_delay_get(void);

/* Self-survey (UBX-CFG-TMODE2): pozadá přijímač o survey-in (průměrování polohy
 * → time-only mód → lepší 1PPS). ⚠️ Účinné jen na timing-grade přijímačích
 * (LEA-6T/M8T…); NEO-7M příkaz nejspíš NAKne = neškodné. Firmwarové průměrování
 * polohy (app vrstva) běží nezávisle na tomto příkazu. TX v přerušení (ubx_send,
 * audit F-0226): volat jen z tasku, vrací se hned po startu přenosu. */
void gps_survey_in_cmd(uint32_t min_dur_s, uint32_t acc_limit_mm);
/* Vypne time-mód (timeMode=0). */
void gps_survey_disable_cmd(void);

/* UBX-CFG-GNSS (0x06 0x3E): zapne GPS+SBAS+GLONASS(+QZSS) souběžně → přijímač
 * začne vysílat GLGSV a per-talker GSV se skládá do sats[] napříč souhvezdími.
 * ⚠️ Best-effort a NEvolá se automaticky z gps_init: reconfig GNSS nejde bez HW
 * ověřit a špatný blok by mohl vypnout GPS → spouští se JEN explicitně (UART
 * "gps glonass") na HW, kde uživatel výsledek vidí. NEO-7M příkaz může NAKnout
 * (jednosouhvězdí firmware) = neškodné; parser je na GLGSV připraven tak jako tak.
 * @return true = přenos spuštěn (doručení modulu nedokazuje), false = neodesláno. */
bool gps_config_gnss(void);
/* Totez s volbou: glonass = true -> GPS+SBAS+QZSS+GLONASS (jako gps_config_gnss), false -> GLONASS explicitne vypnut
 * (GPS+SBAS+QZSS). Zmena souhvezdi muze zpusobit novou akvizici = preruseni 1PPS (v UART `gps gnss gps|multi`). */
bool gps_config_gnss_mode(bool glonass);
/* UBX-CFG-NAV5: dynModel stationary (true) / portable (false, vychozi). Meni se JEN dynModel
 * (mask=bit0), zbytek parametru necha prijimac beze zmeny. Zije jen v RAM modulu (bez periodickeho
 * obnoveni, na rozdil od TP5) — po resetu je treba poslat znovu. NEO-7M (na rozdil od CFG-TMODE2)
 * standardne podporuje (UART "gps nav5 stationary|auto", overit "gps ack"). */
void gps_config_nav5(bool stationary);
/* Odpovedi modulu (ACK/NAK) na CFG-TMODE2, CFG-GNSS, CFG-TP5, CFG-MSG: `TMODE2 a/n posledni | GNSS ...` (UART `gps ack`). */
void gps_ack_format(char *buf, int n);

/* Krmeni parseru jednim bajtem (vola GpsTask z GpsRxQueue). */
void gps_feed_char(char c);

/* Atomicky zkopiruje aktualni stav GPS. */
void gps_get(gps_data_t *out);

/* Jednoradkovy stav pro konzoli/displej, napr.:
 *   "FIX:1 SAT:07 2026-06-28 12:34:56 50.123456N 14.654321E" nebo "NO FIX (SAT:03)". */
void gps_format_status(char *buf, int n);

/* Diagnostika linky STM<->GPS: pocet syrovych bajtu, validnich vet a posledni
 * prijaty NMEA radek doslova (i pri vadnem checksumu). */
void gps_format_raw(char *buf, int n);

/* Selftest cistych parser helperu (souradnice/cisla/hex) — nemeni zadny sdileny
 * stav, bezpecne za behu. Soucast UART "selftest". @return true = OK. */
bool gps_selftest(void);

/* ── UBX-TIM-TP: kvantizacni chyba (sawtooth) PRISTI hrany 1PPS (STATUS #305, F3) ─────────────
 * NEO-7M generuje TIMEPULSE z vlastnich hodin, takze hrana je posunuta o cast jejich periody
 * (desitky ns, "pila"). TIM-TP prichazi PRED hranou, kterou popisuje, a nese tu chybu (`q_ps`).
 * Smycka GPSDO ji odecita; ZNAMENKO a spravnost prirazeni si overuje sama (rozptylem faze),
 * protoze ani jedno neni z dokumentace v repu doloženo (⬜ HYPOTEZA: NEO-7M TIM-TP podporuje).
 * Zapis VYHRADNE defaultTask (gps_feed_char), cteni pres gps_timtp_get (kriticka sekce). */
typedef struct {
  uint32_t tow_ms;     /* cas hrany (GPS TOW, ms), ke ktere oprava patri */
  int32_t  q_ps;       /* kvantizacni chyba [ps] */
  uint32_t rx_ms;      /* HAL_GetTick prijeti zpravy */
  uint32_t n;          /* pocet prijatych TIM-TP od startu (zmena = nova zprava) */
} gps_timtp_t;
/* `last` = posledni, `prev` = predposledni zprava. @return false = zadna jeste neprisla. */
bool gps_timtp_get(gps_timtp_t *last, gps_timtp_t *prev);
/* UBX-CFG-MSG: zapne TIM-TP 1x za navigacni epochu (posila gps_init a gps_tick 1x/min spolu s TP5). */
void gps_config_timtp(void);

/* ── Casovaci prijimac (NEO-M8T / LEA-M8T / ZED-F9T), STATUS #351 ─────────────────────────────
 * Typ modulu se zjisti z UBX-MON-VER (dotaz pri startu a 1x/min, dokud odpoved neprijde). Casovaci firmware
 * = rozsireni "FWVER=TIM ..." (pravy M8T; preznaceny M8N tam ma SPG). Jen na nem se pouziva rezim PEVNE POLOHY
 * (UBX-CFG-TMODE2 timeMode 2, ECEF): poloha z ulozeneho self-survey (okno SURVEY, syscfg), elipsoidicka vyska =
 * GGA vyska + geoid. Posila se 1x/min (konfigurace zije v RAM modulu) a hned po novem survey; behem survey-in
 * v modulu (START v okne SURVEY / `gps survey on`) se neposila, aby ho neprerusila. NEO-7M: nic z toho se
 * neposila, chovani beze zmeny. Prubeh survey-in modulu = UBX-TIM-SVIN (dotaz 1x/min, dokud bezi). */
typedef struct {
  uint8_t  have;        /* 1 = MON-VER prisla */
  uint8_t  timing;      /* 1 = casovaci firmware (FWVER=TIM...) */
  char     sw[31];      /* swVersion */
  char     hw[11];      /* hwVersion (00070000 = u-blox 7, 00080000 = M8, 00190000 = F9) */
  char     fw[24];      /* rozsireni FWVER= (bez predpony) */
  char     mod[20];     /* rozsireni MOD= (bez predpony), u starsich modulu prazdne */
  char     prot[12];    /* rozsireni PROTVER= (bez predpony) */
} gps_rxinfo_t;
void gps_rxinfo_get(gps_rxinfo_t *out);

/* UBX-MON-HW (STATUS #464): indikator ruseni a zisk vstupu modulu; dotaz 1x/10 s z `gps_tick`. */
typedef struct {
  uint8_t  jam_ind;    /* CW indikator ruseni 0..255 */
  uint8_t  jam_state;  /* flags bity 3:2: 0 neznamy/vyp, 1 ok, 2 varovani, 3 kriticke */
  uint16_t agc;        /* agcCnt (0..8191) */
  uint16_t noise;      /* noisePerMS */
  uint32_t n;          /* pocet prijatych odpovedi */
} gps_monhw_t;
/* @return 1 = odpoved mladsi nez 30 s. */
int gps_monhw_get(gps_monhw_t *out);

/* Posledni platny cas z RMC jako unix sekundy a HAL_GetTick prijeti vety (STATUS #465). @return 1 = uz prisel. */
int gps_utc_get(uint32_t *unix_s, uint32_t *rx_ms);

/* Pevna poloha (jen casovaci prijimac): en = 1 povolit (vychozi), 0 = vypnout (posle timeMode 0). Nepersistuje se. */
void gps_fixed_enable(bool en);
/* Stav pevne polohy a survey-in modulu pro UART `gps fixed` / `gps ver`. */
void gps_fixed_format(char *buf, int n);

#endif /* INC_GPS_H_ */
