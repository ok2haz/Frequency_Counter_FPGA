#pragma once
/**
 * @file ipc_shared.h
 * @brief Sdilena pamet + protokol CM7 <-> CM4 (SRAM4 / domena D3, 0x38000000).
 *
 * ZDROJ PRAVDY pro OBA jadra. Bez OpenAMP — jednoduchy auditovatelny protokol
 * (styl FPGA ramce). Ctyri kanaly:
 *   - ipc_snapshot_t  (CM7 -> CM4)  mereni+stav, SEQLOCK (lock-free cteni)
 *   - cmd ring        (CM4 -> CM7)  SCPI/web SETy (GATE, RUN/STOP, CHAN, log)
 *   - resp ring       (CM7 -> CM4)  odpovedi + async eventy
 *   - cm4 status      (CM4 -> CM7)  heartbeat (liveness) + vlastni CPU %
 *
 * ⚠️ UMISTENI: pevna adresa `IPC_BASE` (= zacatek SRAM4). Oba cory sahaji pres
 * makro `g_ipc` -> SHODNA adresa nezavisle na linkeru. Region je NON-CACHEABLE
 * (MPU region 2, `main.c` `MPU_Config`) + vyhrazeny linkerem (sekce `.ipc_shared`
 * @RAM_D3). Bez non-cacheable by cteni videlo stara data z D-cache a IPC by
 * "skoro fungovalo" a padalo nahodne.
 *
 * ⚠️ LAYOUT struktury MUSI byt identicky na obou jadrech — stejny header + ARM
 * EABI zarovnani to zaruci. Pri ZMENE layoutu zvednout `IPC_VERSION` (CM4 overi
 * `magic`+`version`+`size` po bootu; nesouhlas -> IPC vypnout, jet degradovane).
 *
 * ✅ STAV (2026-08-14): OBE strany bezi na HW — CM7 publikuje, CM4 cte a posila
 * heartbeat zpet. Header sdili CM4 pres RELATIVNI include
 * (`../../../CM7/Core/Inc/ipc_shared.h`) — regen-safe, bez zasahu do include path.
 *
 * Migrace: krok M4 zebriku (STATUS.md) je timto splneny.
 */
#include <stdint.h>
#include <stddef.h>   /* offsetof — hlida, ze recyklovana vycpavka nezvetsila strukturu */
#include "alarm_push.h"   /* APUSH_PATH_MAX -- blok `push` (v30, webhook alarmu) */

#define IPC_BASE     0x38000000u   /* SRAM4 / D3 — viz linker sekce .ipc_shared + MPU region 2 */
#define IPC_MAGIC    0x31435049u   /* "IPC1" (LE) */
/* ── g_ui_cfg / `ipc_snapshot_t.ui_cfg` — FORMAT v2 (2026-10-09) ──────────────
 * bit0 mode (0 FREKVENCE / 1 PERIODA), bit1 KANAL (0 = A / 1 = B), bity3:2 + bit5 = INDEX BRANY
 * 0..5 (bit5 je bit 2 indexu, 3 bity -> 0..7), bit4 RUN, bit7 = priznak formatu v2. Index -> sekundy:
 * 0 = 0,05 s, 1 = 0,1 s, 2 = 0,25 s (VYCHOZI), 3 = 1 s, 4 = 10 s, 5 = 100 s (`scpi_gate_s`). Format v1
 * (4 presety 0,1/1/10/100 s, bez bitu 7) se pri nacteni z BKP/flash prevede `ipc_uicfg_norm`: ponecha mode a RUN,
 * kanal vrati na A a hradlo na vychozi (stary index by znamenal jinou delku).
 * IPC_VERSION 21: stejny layout, ale JINY VYZNAM bajtu `ui_cfg` -> CM4 musi byt ze stejne verze. */
#define IPC_UICFG_V2             0x80u
/* v0.45.14: bit 6 = hradlo v NOVE tabulce (0,05/0,1/0,25/1/10/100 s). Bajt se uklada do BKP DR1, syscfg a profilu SETUP;
 * bez znacky by se starsi ulozeny index 3 (0,5 s) a 4 (1 s) po zmene tabulky v0.45.12 tise cetl jako 1 s a 10 s. Kazdy,
 * kdo bajt SKLADA OD NULY (`ui_cfg_pack`, vychozi `g_ui_cfg`), musi bit nastavit; SET_GATE ho zachovava. */
#define IPC_UICFG_GT             0x40u
#define IPC_GATE_N               6u
#define IPC_GATE_DEFAULT         2u
#define IPC_UICFG_GATE(c)        ((uint8_t)((((c) >> 2) & 3u) | (((c) >> 3) & 4u)))
#define IPC_UICFG_SET_GATE(c, g) ((uint8_t)(((c) & ~0x2Cu) | (((g) & 3u) << 2) | ((((g) >> 2) & 1u) << 5)))
static inline uint8_t ipc_uicfg_norm(uint8_t c)
{
    if (!(c & IPC_UICFG_V2))              /* v1: 4 stare presety 0,1/1/10/100 s -> vychozi hradlo */
        return (uint8_t)(IPC_UICFG_V2 | IPC_UICFG_GT | (c & 0x11u) | (uint8_t)(IPC_GATE_DEFAULT << 2));
    if (!(c & IPC_UICFG_GT)) {            /* v2 se starou tabulkou 0,05/0,1/0,25/0,5/1 s: 0..2 platne dal, 0,5 a 1 s -> 1 s */
        const uint8_t g = IPC_UICFG_GATE(c);
        c = (uint8_t)(IPC_UICFG_SET_GATE(c, (g >= 3u) ? 3u : g) | IPC_UICFG_GT);
    }
    return c;
}

#define IPC_VERSION  40u          /* v40 (2026-12-24, STATUS #471): `freq_pi_hz` na konci snapshotu. v39 (2026-12-24, STATUS #460): blok `xcov` na KONCI (krizova kovariance A x B, web /api/xcov);
                                       v38 (2026-12-20): blok `eth` 32 -> 64 B (podokno SIT > DIAGNOSTIKA: protejsek, vypadky,
                                       brana + ping, DHCP pronajem, chybne symboly celkem);
                                       v37 (2026-12-20): v bloku `eth` vyuzita vycpavka (cbln_now = delka kabelu za behu,
                                       tdr_auto_n = automaticky TDR pri vypadku linky), velikost beze zmeny;
                                       v36 (2026-12-20, STATUS #426): blok `eth` +12 B (TDR diagnostika kabelu, `net tdr`);
                                       v35 (2026-12-19, STATUS #426): blok `eth` na konci (diagnostika PHY + vynuceny rezim 10/100);
                                       v2: plna sada senzoru+kalibrace; v3 (2026-08-09): Math/limit
                                       cfg mirror ve snapshotu + IPC_CMD_CFG_SET (config sync CM4<->CM7);
                                       v4 (2026-08-13): sens_valid (maska platnosti) + t_fpga_c100;
                                       v5 (2026-08-22, F1): stav ETH linky/IP v ipc_cm4_status_t;
                                       v6 (2026-08-22, F3): eth_phy_id + eth_init_ok (CM4 cte PHY pres HAL);
                                       v7 (2026-08-23, W2): scpi_selftest_ok — dukaz, ze scpi.c+ipc_scpi.c
                                       skutecne BEZI na CM4 (ne jen se prelozi), viz WEB_UI_PLAN.md;
                                       v8 (2026-08-23, W3): web_ctrl_en (byval `_pad_cfg` — velikost
                                       struktury beze zmeny, ale bumpnuto stejne kvuli detekci nesouladu
                                       bank, viz CLAUDE.md „Nesoulad bank byl do v6 prakticky neviditelny");
                                       v9 (2026-08-23, W4): httpd_selftest_ok (byval posledni `_eth_rsvd`
                                       bajt — opet velikost beze zmeny);
                                       v10 (2026-08-23, W5): web_user/web_pass (HTTP Basic Auth) — SKUTECNY
                                       rust snapshotu o 36 B, ne recyklovany padding;
                                       v11 (2026-08-23): ui_cfg (byval `_pad_s` -> velikost beze zmeny).
                                       ⚠️ OPRAVA CHYBY, ne nova funkce: snapshot nenesl NASTAVENI mereni
                                       (brana, kanal), takze `SENS:FREQ:GATE?`/`CHAN?` pres TCP/HTTP
                                       vracely porad 0,1 s / kanal 0 bez ohledu na skutecnost — SET se
                                       PROVEDL, jen nebyl videt. USB cesta byla spravne (dekoduje tytez
                                       bity z `g_ui_cfg`, scpi_src_load_cm7) => dve ruzne pravdy o tomtez
                                       pristroji, presne to, cemu ma `sens_valid`/`_Static_assert` branit;
                                       v12 (2026-08-24): rozsireni webu — #4 alarmy/prahy/selftest ve
                                       snapshotu, #5 GPS druzice (sky plot), #6 datalog transfer kanal
                                       (dlouha historie 24h/7d/30d + CSV export z W25Q).
                                       ⚠️⚠️ v12 MENI LAYOUT PRED `cm4` blokem (snapshot roste o alarmy+
                                       druzice) -> gracefull detekce nesouladu bank (cm4_ipc_version na
                                       znamem offsetu) TADY NEFUNGUJE. MUSI se preflashnout OBE banky;
                                       jinak si jadra prestanou rozumet uz v adrese cm4 bloku.
                                       v13 (2026-08-26): `IPC_F_SIM` (jen bit ve `flags` — snapshot NEroste,
                                       emulovana data uz nejdou zamenit za mereni na webu/SCPI) + min/max
                                       OBALKA kmitoctu v `ipc_log_rec_t` a davkovane cteni datalogu
                                       (`req_env`/`resp_scanned`/`resp_full_env`).
                                       ⚠️ Roste jen `log`, ktery je AZ ZA `cm4` blokem -> detekce nesouladu
                                       bank u v13 FUNGUJE (na rozdil od v12). Flashnout stejne obe banky.
                                       v15 (2026-09-12, audit F-0088): `warmup` (byval prvni bajt `_pad_h`
                                       -> velikost struktury BEZE ZMENY, bumpnuto kvuli detekci nesouladu
                                       bank, stejne jako v8/v9/v11). Web dosud odvozoval warm-up jen
                                       z `uptime_s < 300`, kdezto pristroj k tomu vyzaduje i ustalenou
                                       teplotu (`warmup_ready`: |dT/dt| < 0,08 °C/min) -> po studenem
                                       startu hlasil displej WARMUP a web uz LOCK. Kriterium je nove
                                       na JEDNOM miste a do snapshotu jde hotovy vysledek.
                                       v16 (2026-09-13): `cm4_flash_bytes`/`cm4_ram_bytes` — velikost
                                       OBRAZU CM4 z jeho vlastnich linker symbolu, razitkovano v kazdem
                                       heartbeatu (stejny duvod jako `cm4_ipc_version`: memset v ipc_init()
                                       by jednorazovy zapis smazal). Pro okno PAMET na CM7, ktere do ted
                                       ukazovalo jen CM7 - uzivatel se ptal, proc chybi CM4. SKUTECNY
                                       rust snapshotu o 8 B (novy blok na konci ipc_cm4_status_t, ne
                                       recyklovany padding), takze OBE banky se MUSI preflashnout.
                                       v17 (2026-09-13): novy kanal `errlog` — trvaly zaznamnik chyb
                                       (W25Q, viz errlog.h) na vyzadani pro web, stejny handshake jako
                                       `log` (req_gen/resp_gen). Okno CHYBY na displeji bylo do ted
                                       jedinou cestou, jak historii chyb videt; uzivatel se zeptal, jestli
                                       to jde i na webu. ⚠️ `errlog` je AZ ZA `log`, tedy na konci cele
                                       struktury -> detekce nesouladu bank (cm4_ipc_version) funguje
                                       stejne jako u v13. Flashnout obe banky.
                                       v18 (2026-09-19, audit F-0138): `eth_tx_ok`/`eth_tx_err` — pocitadla
                                       vyslani na CM4, ktera do ted NIKDO NECETL (byla citelna jen sondou,
                                       a ta za behu zabiji I2C4 do power-cyklu). Odlisi „nevysilame vubec"
                                       od „vysilame, ale nic se nevraci" — presne tu otazku, ktera stala za
                                       nejdelsim ladenim v projektu (TX adresa, 2026-09-08).
                                       ⚠️ VELIKOST STRUKTURY SE NEZMENILA: obe pole leží v byvalem
                                       `cm4_fault_rsvd[3]` (offsety 45..47 uvnitr `ipc_cm4_status_t`).
                                       Zmereno pred i po: sizeof(ipc_shared_t) = 11744 B,
                                       sizeof(ipc_cm4_status_t) = 56 B, offsetof(cm4_flash_bytes) = 48.
                                       Hlida to `_Static_assert` u te struktury, ne jen tento komentar.
                                       ⚠️ Bumpnuto PRESTO, stejne jako v8/v9/v11/v15 — recyklace vycpavky
                                       sice nemuze rozhodit adresy, ale bump je jediny zpusob, jak udelat
                                       nesoulad bank VIDITELNYM. Flashnout obe banky.
                                       v19 (2026-09-27, audit F-0180): `freq4_hz` — PRESNY kmitocet /4 [Hz]
                                       v double z dvojice hrany/hradlo (`fpga_freq_hires_hz`). Web a TCP
                                       SCPI dostavaly jen `freq4_x100000` (krok 10 µHz = 1e-8 relativne
                                       pri 1 kHz, vic nez podlaha citace), zatimco displej pocita z plne
                                       presnosti -> web a displej ukazovaly pro tatáz data ruzna σy.
                                       ⚠️ VELIKOST ANI OFFSETY SE NEZMENILY: double lezi presne v byvalych
                                       `offset`+`drift` (2× float na offsetu 144, zarovnanem na 8), ktere
                                       nikdo nepsal ani necetl. Zmereno pred i po: sizeof(ipc_snapshot_t)
                                       = 480 B, sizeof(ipc_shared_t) = 11744 B, gps_lat_e7 na 152.
                                       Hlida `_Static_assert` pod `ipc_snapshot_t`. Bumpnuto kvuli
                                       detekci nesouladu bank. Flashnout obe banky.
                                       v20 (2026-10-06): blok `stab` na KONCI struktury -- statistika
                                       stability (ADEV/MDEV/HDEV) Z FIRMWAROVE pyramidy pro web
                                       (`GET /api/stab`), aby web a displej ukazovaly TYTEZ hodnoty.
                                       Layout pred `cm4` beze zmeny (detekce nesouladu funguje).
                                       v21: jiny vyznam bajtu `ui_cfg` (viz vyse); v22: blok `fpgadiag`.
                                       v23 (2026-10-15): rezerva TDC retezu (`tdc_rez_a/b/st/n`) a pocet
                                       automatickych re-initu Si5356 (`si_reinit_n`) pro `/api/state`.
                                       ⚠️ VELIKOST ANI OFFSETY SE NEZMENILY: pole lezi v byvalych
                                       `_pad_gps`, `_pad_h` a `_pad_sk[3]` (hlida `_Static_assert` pod
                                       `ipc_snapshot_t`). Bumpnuto kvuli detekci nesouladu bank (CM4 se
                                       starou verzi by bajty cetla jako vycpavku). Flashnout obe banky.
                                       v24 (2026-10-16): DAC ladeni OCXO (`dac_code`, `dac_restore`,
                                       `dac_flags`) pro `/api/state` a web (STATUS #304). Pole lezi
                                       v koncove vycpavce `ipc_snapshot_t` (476..479) -> VELIKOST ANI
                                       OFFSETY SE NEZMENILY (hlida `_Static_assert`). Navic blok
                                       `gpsdo` (smycka GPSDO, #305) na KONCI `ipc_shared_t`. Bumpnuto
                                       kvuli detekci nesouladu bank. Flashnout obe banky.
                                       v25 (2026-10-16): `ipc_gpsdo_t.x_raw_ns` (surova fazova chyba pro graf TIE na webu);
                                       blok roste 36 -> 40 B, lezi na KONCI struktury -> nic pred nim se neposouva.
                                       v26 (2026-10-17): kanal `raw` (surova mereni ze sdram_log, web /api/raw)
                                       na KONCI struktury za `gpsdo`. Flashnout obe banky.
                                       v27 (2026-10-18, audit A2 V6/V7): `ipc_stab_pt_t` 20 -> 24 B (`nterm` uint16 -> uint32: po ~18 h
                                       by pocet clenu sasoval na 65 535) a `IPC_STAB_PTS` 60 -> 63 (sedma stage pyramidy, tau do 9·10^6 s).
                                       Blok `stab` lezi PRED `fpgadiag`/`gpsdo`/`raw`, ty se POSUNOU (za `cm4` -> detekce nesouladu bank
                                       funguje). ⚠️⚠️ Flashnout OBE banky.
                                       v28 (2026-10-18): hlavicka `ipc_stab_t` nese `mode` (pohled/filtr) a `outl`/`outn` (vyrazene / posouzene vzorky filtru
                                       izolovanych odlehlych, web `/api/stab` pole ro/rn/rm); `pt[]` se POSUNULO. ⚠️⚠️ Flashnout OBE banky.
                                       v29 (2026-10-18): `ipc_gpsdo_t` 40 -> 48 B (`ref_ppb_x100`, `ref_meas`): nejistota reference podle stavu smycky pro web;
                                       blok lezi ZA `cm4`, `raw` za nim se posouva. ⚠️⚠️ Flashnout OBE banky.
                                       v30 (2026-10-27, TODO #249): blok `push` (webhook alarmu: nastaveni CM7 -> CM4 a vysledky CM4 -> CM7) NA KONCI za `raw`;
                                       layout pred `cm4` beze zmeny.
                                       v31 (2026-11-08): presety brany 0..5 (0,05/0,1/0,25/1/10/100 s) misto 0..4 (0,05/0,1/0,25/0,5/1 s) --
                                       IPC_GATE_N 5 -> 6, `scpi_gate_s` tabulka; layout `ui_cfg` beze zmeny (3b index), meni se VYZNAM indexu 3..5 ->
                                       CM4 (validuje branu, web) musi byt ze stejne verze. ⚠️⚠️ Flashnout OBE banky.
                                       v32 (2026-11-22, STATUS #392): `ipc_gpsdo_t` 48 -> 56 B (`vc10_uv`, `vc10_n`: prumer Vc za 10 s
                                       po 1 uV pro web/logger); blok lezi ZA `cm4`, `raw` a `push` se posouvaji. ⚠️⚠️ Flashnout OBE banky.
                                       v33 (2026-12-15): blok `ext` (verze a zatizeni tasku, /api/sys, /metrics).
                                       v34 (2026-12-15): bloky `netcfg`, `netst`, `con`, `evt`, `tm` NA KONCI (sitove sluzby CM4:
                                       telnet konzole, NTP, InfluxDB, syslog, MQTT, staticka IP, export CSV); layout pred `cm4` beze zmeny.
                                       ⚠️⚠️ Flashnout OBE banky. */

/* ── Maska platnosti hodnot ve snapshotu (`sens_valid`) ──────────────────────
 * ⚠️ Bitove pozice jsou ZAMERNE SHODNE s `SCPI_V_*` (scpi.h), aby CM4 SCPI
 * backend mohl udelat proste `src->valid = snap.sens_valid;` a choval se
 * BIT ZA BIT stejne jako CM7 na USB. Shodu hlida `_Static_assert` v ipc.c —
 * ty dva hlavickove soubory se jinak nepotkaji v jedne translation unit.
 *
 * Duvod existence: do v3 se neplatna napeti publikovala jako 0 a neplatne
 * teploty dokonce jako POSLEDNI DOBRA hodnota (bez priznaku, ze je stara).
 * CM7 pritom na USB vraci `9.91E37`. `MEAS:VOLT?` by tedy pres USB rekl NaN
 * a pres TCP „0.00 V" — dve ruzne pravdy o tomtez pristroji. */
#define IPC_V_FREQ    (1u << 0)   /* platne mereni /4 (CRC+VALID+FRESH+nova SEQ) */
#define IPC_V_DIV16   (1u << 1)   /* platna /16 vetev */
#define IPC_V_FRAME   (1u << 2)   /* existuje posledni DATA ramec (gate/kanal) */
#define IPC_V_T_OCXO  (1u << 3)
#define IPC_V_T_BOARD (1u << 4)
#define IPC_V_T_MCU   (1u << 5)
#define IPC_V_T_FPGA  (1u << 6)
#define IPC_V_VC      (1u << 7)
#define IPC_V_RF      (1u << 8)
#define IPC_V_V12     (1u << 9)
#define IPC_V_V5      (1u << 10)
#define IPC_V_VREF    (1u << 11)
#define IPC_V_VBAT    (1u << 12)
#define IPC_V_GPS     (1u << 13)  /* GPS fix (cas/poloha platne) */

#define IPC_ADEV_PTS 12            /* ADEV bodu ve snapshotu (tau pyramida) */
#define IPC_RING_N   16            /* slotu v cmd/resp ringu — MUSI byt mocnina 2 */
/* Vynuceno prekladacem, ne komentarem (audit F-0015): indexace ringu je
 * `h & (IPC_RING_N - 1u)`, coz plati JEN pro mocninu dvou. Pri jine hodnote by
 * se zapis a cteni rozesly a data mezi jadry by se tise michala. */
_Static_assert((IPC_RING_N & (IPC_RING_N - 1u)) == 0u,
               "IPC_RING_N musi byt mocnina 2 — ring se indexuje maskou");
#define IPC_GPS_MAX_SATS 24        /* v12: druzice ve snapshotu (sky plot); == GPS_MAX_SATS (hlida _Static_assert v ipc.c) */

/* v23: `ipc_snapshot_t.tdc_rez_st` — uroven rezervy TDC (FPGA_TDC_REZ_*: 0 OK, 1 POZOR, 2 KRITICKE) a udalosti
 * za koncem retezu. Bez IPC_TDCREZ_VALID kalibrace jeste nebyla prectena a ostatni pole nic neznamenaji. */
#define IPC_TDCREZ_LVL_A(s)   ((uint8_t)((s) & 3u))
#define IPC_TDCREZ_LVL_B(s)   ((uint8_t)(((s) >> 2) & 3u))
#define IPC_TDCREZ_OVF_A      (1u << 4)   /* aspon jedna udalost kalibrace A za koncem retezu */
#define IPC_TDCREZ_OVF_B      (1u << 5)
#define IPC_TDCREZ_VALID      (1u << 7)
#define IPC_LOG_CHUNK    96        /* v12: datalog zaznamu na jeden transfer round-trip (dlouha historie webu) */

/* ── v12: kompaktni kopie gps_sat_t pro sky plot na webu. ipc_shared.h nesmi
 * tahnout gps.h (sdili se s CM4), takze layout se DRZI SHODNY s gps_sat_t rucne
 * a kontroluje se `_Static_assert`em v ipc.c (offsetof kazdeho pole). 6 B. */
typedef struct {
    uint8_t  prn;      /* cislo druzice */
    uint8_t  elev;     /* elevace [°] 0..90 */
    uint8_t  snr;      /* C/N0 [dB-Hz], 0 = netrackovana */
    uint8_t  constel;  /* gps_constel_t: 0=GPS 1=GLONASS 2=Galileo 3=BeiDou */
    uint16_t azim;     /* azimut [°] 0..359 */
} ipc_sat_t;

/* ── Snapshot mereni + stavu: CM7 -> CM4 (~0,3 kB). SEQLOCK: `seq` licha = zapis. */
typedef struct {
    uint32_t magic;                 /* IPC_MAGIC — CM4 overi po bootu */
    uint16_t version;               /* IPC_VERSION */
    uint16_t size;                  /* sizeof(ipc_snapshot_t) — sanity check */
    volatile uint32_t seq;          /* seqlock (lichy = probiha zapis) */

    /* Mereni (freq × 1e5, delicka /4 i /16 uz zahrnuta — jako FPGA protokol). */
    uint64_t freq_x100000;          /* zvoleny zdroj (/4 nebo /16) */
    uint64_t freq4_x100000;         /* pin28 /4 */
    uint64_t freq16_x100000;        /* pin27 /16 */
    uint32_t gate_ns;               /* ≈250e6, kolisa */
    uint32_t seq_meas;              /* SEQUENCE posledniho platneho DATA ramce */

    /* Statistika (float — CM4 jen zobrazuje/serviruje, POCITA CM7 (double FPU)). */
    float    sigma_tau[IPC_ADEV_PTS]; /* ADEV σy(τ) body */
    float    tau_s[IPC_ADEV_PTS];     /* odpovidajici τ [s] */
    /* v19 (F-0180): PRESNY kmitocet /4 [Hz] z dvojice hrany/hradlo (`fpga_freq_hires_hz`).
     * 0.0 = nasobitel neoveren -> plati `freq4_x100000` (5 desetin). Plati se stejnym
     * bitem `IPC_V_FREQ` a patri k temuz `seq_meas` (plni se v tetez publikaci).
     * ⚠️ Byvaly `offset`+`drift` (2× float, nikdy neplnene) -> velikost beze zmeny. */
    double   freq4_hz;

    /* GPS. */
    int32_t  gps_lat_e7;            /* stupne × 1e7 */
    int32_t  gps_lon_e7;
    int32_t  gps_alt_cm;
    uint32_t rtc_unix;             /* UTC cas (unix) */
    float    gps_hdop;
    uint8_t  gps_valid;
    uint8_t  gps_fix_mode;         /* 0 / 2 / 3 */
    uint8_t  gps_num_sat;
    /* v23: automaticke re-inicializace Si5356 od startu (`g_si5356_reinit_cnt`, STATUS #295), saturuje na 255.
     * Byval `_pad_gps` -> velikost beze zmeny. */
    uint8_t  si_reinit_n;

    /* Senzory — PLNA sada (v2), aby CM4 (SCPI/web) obslouzil dotazy BEZ pristupu ke
     * g_sensors/g_calib (na CM4 nejsou). Teploty × 100 °C, napeti mV, kalibrace RF. */
    float    ad8307_slope_mv_db;   /* AD8307 kalibrace (aby CM4 spocital MEAS:POWer? dBm) */
    float    ad8307_intercept_dbm;
    int16_t  t_ocxo_c100;          /* OCXO (TMP117 0x49) × 100 [°C] */
    int16_t  t_board_c100;         /* STM deska (TMP117 0x48) */
    int16_t  t_mcu_c100;           /* MCU jadro (ADC3) */
    int16_t  t_fpga_c100;          /* FPGA deska (TMP117 0x4A — dnes NEOSAZEN -> bit v sens_valid = 0).
                                    * Do v3 pole chybelo uplne, takze `SYST:TEMP? FPGA` na CM4
                                    * nesla vubec zodpovedet — dalsi rozdil proti USB. */
    uint16_t ocxo_vc_mv;           /* EFC ladici napeti (AIN0, uz po gain x2,5) */
    /* 🔴 2026-10-02: AD8307 na desce FYZICKY NENI (RF_LEVEL_HW_PRESENT, calib.h) —
     * AIN1 je VBUS. Pole zustava kvuli stabilite ABI, nese syrove napeti VBUS
     * (uz po gain ~x21,04), ne AD8307 mV. IPC_V_RF se NESTAVI -> konzument pozna
     * "nedostupne" z bitu, ne z hodnoty. Nazev pole ponechan (rename = samostatny
     * zasah do ABI napric vice soubory). */
    uint16_t rf_mv;                /* VBUS SYROVE mV (jmeno historicke, viz vyse) */
    uint16_t v_12v_mv;             /* 🔴 nazev historicky — AIN2 je dnes +3V3, uz po gain (viz calib.c) */
    uint16_t v_5v_mv;              /* 5V vetev (AIN3, uz po gain) */
    uint16_t vref_mv;              /* VREF+ ~2,5 V (ADC3) */
    uint16_t vbat_mv;              /* VBAT (ADC3) */
    uint8_t  channel_id;           /* aktivni kanal FPGA */
    uint8_t  si5356_status;        /* Si5356 reg 218 (reference lock: LOS_CLKIN/PLL_LOL) */
    uint8_t  si5356_ok;            /* 1 = status precten */
    /* v11: NASTAVENI mereni (`g_ui_cfg`) — bit0 mode, bit1 kanal, bity3:2 index brany,
     * bit4 RUN. ⚠️ Je to NASTAVENI, ne mereni: `channel_id`/`gate_ns` vyse hlasi, co
     * skutecne rekl FPGA ramec (a pri mrtvem linku jsou nulove), kdezto tohle je to,
     * co je na pristroji navolene. Bez tohohle bajtu nemel CM4 z ceho odpovedet na
     * `SENS:FREQ:GATE?`/`CHAN?` a vracel vychozi 0,1 s / 0. Byval to `_pad_s`. */
    uint8_t  ui_cfg;
    uint32_t sens_valid;           /* IPC_V_* — KTERE hodnoty vyse jsou platne (v4).
                                    * Hodnota bez nastaveneho bitu je NEPLATNA a nesmi se
                                    * servirovat jako mereni (SCPI -> 9.91E37). */

    /* Zdravi / stav. */
    uint32_t flags;                /* IPC_F_* */
    uint8_t  sys_level;            /* 0=OK 1=warn 2=err (agregace do SYS pilulky) */
    uint8_t  alarm_active;
    uint8_t  warmup;               /* 1 = OCXO se jeste zahriva (v15). Plni APP vrstva
                                    * pres `g_warmup` — je to `warmup_ready()` (app_gpsdo.c: teplota plaste platna,
                                    * pec topi, uptime >= 900 s po zapnuti napajeni / 300 s po resetu, sklon
                                    * < 0,3 °C/min), ne jen uptime. */
    uint8_t  tdc_rez_n;            /* v23: poradi vyhodnoceni rezervy TDC (`fpga_tdc_rez_t.n`, mod 256), viz `tdc_rez_st`.
                                    * Byval `_pad_h`. */
    uint32_t uptime_s;
    uint32_t cm7_cpu_pct;
    uint32_t reset_cause;          /* RCC->RSR (raw) */

    /* Math/limit konfigurace (g_meas_cfg mirror — CM4 pro CALC: readback + CALC:DATA?/LIM?).
     * ⚠️ Zapis z CM4 jde OPACNE pres cmd ring (IPC_CMD_CFG_SET -> CM7 aplikuje na g_meas_cfg),
     * projevi se pak tady. Snapshot je z pohledu CM4 READ-ONLY. Odpovida meas_cfg_t (meas_math.h). */
    double   math_m, math_b, null_ref, lim_lo, lim_hi;
    uint8_t  math_en, null_en, limit_en;
    /* v8 (2026-08-23, W3): hlavni vypinac vzdaleneho OVLADANI (okno PRISTUP na CM7).
     * ⚠️ Byval to `_pad_cfg` (nevyuzity padding) -> rozsireni je bezplatne, velikost
     * struktury se nemeni. Cteni je VZDY povolene (nezavisi na tomhle bitu); TCP SCPI
     * server na CM4 ho kontroluje PRED tim, nez prirad `src->set_cfg`, takze zakazane
     * ovladani znovu pouzije uz existujici NULL-callback ochranu parseru (zadna nova
     * chybova cesta). Viz WEB_UI_PLAN.md W3.
     * Hodnoty: 0 = zakazano, 1 = povoleno + heslo (HTTP), 2 = povoleno BEZ hesla (F-0315; starsi CM4 bere 2 jako 1 = bezpecne). */
    uint8_t  web_ctrl_en;
    /* v10 (2026-08-23, W5): prihlasovaci udaje pro HTTP Basic Auth (okno PRISTUP).
     * ⚠️ SKUTECNY rust struktury (ne recyklovany padding jako v8/v9) — porad se
     * vejde daleko pod limit SRAM4 (64 KB), viz _Static_assert na konci souboru.
     * Duvod, proc je to tady a ne jen `web_ctrl_en`: TCP 5025 (VISA raw socket)
     * nema koncept HTTP hlavicek, takze tam autentizace nedava smysl a spoleha
     * jen na `web_ctrl_en` (viz W3). Web je ale prohlizec — vic exponovany, jmeno
     * heslo si zada navic. `web_ctrl_en` zustava HLAVNI vypinac pro OBA transporty;
     * spravne jmeno+heslo je DALSI podminka navic, kterou HTTP transport pridava. */
    char     web_user[16];
    char     web_pass[20];

    /* ── v12 (2026-08-24): rozsireni webu. ────────────────────────────────────
     * #4 alarmy/prahy/selftest — dashboard karta STAV. Pocitadla nasycena na
     * 0xFFFF (pro zobrazeni bohate). `mon_*_bad` = aktualni stav prahoveho
     * monitoru (1 = mimo mez), `selftest_res` = g_selftest_res (0/1/2). */
    uint16_t alarm_fpga_lost, alarm_gps_lost, alarm_limit_fail;
    uint16_t alarm_vbat, alarm_ocxo, alarm_adev;
    uint8_t  mon_vbat_bad, mon_ocxo_bad, mon_adev_bad;
    uint8_t  selftest_res;

    /* #5 GPS druzice (sky plot na webu). `gps_sat_count` = pocet platnych. */
    uint8_t  gps_sat_count;
    /* v23 (2026-10-15): rezerva TDC retezu FPGA z posledni kalibrace (`fpga_tdc_rez_get`, fpga_freq.h) pro web
     * (`/api/state`), aby sla merit i bez USB konzole (STATUS #297/#298). Zbyvajici tapy A/B (oriznute na 255;
     * 0 pri udalostech za koncem) a `tdc_rez_st` = IPC_TDCREZ_*. Byvale `_pad_sk[3]` -> velikost beze zmeny. */
    uint8_t  tdc_rez_a;
    uint8_t  tdc_rez_b;
    uint8_t  tdc_rez_st;
    ipc_sat_t gps_sats[IPC_GPS_MAX_SATS];
    /* v24 (2026-10-16): DAC ladeni OCXO (AD5693R, `g_dac` v ad5693.h) pro web. Byvala koncova vycpavka
     * struktury (476..479) -> velikost beze zmeny. `dac_code` = posledni zapsany/prevzaty kod (plati jen
     * s IPC_DAC_F_VALID), `dac_restore` = AD5693_RESTORE_* (obnova kodu z flash po startu, #304). */
    uint16_t dac_code;
    uint8_t  dac_restore;
    uint8_t  dac_flags;            /* IPC_DAC_F_* */
    double   freq_pi_hz;           /* v40 (#471): dvoubodove cteni tehoz okna (statistika webu); 0 = neni */
} ipc_snapshot_t;
#define IPC_DAC_F_PRESENT  0x01u   /* cip odpovida na 0x4C */
#define IPC_DAC_F_CTRL     0x02u   /* control registr zapsan (int. reference, GAIN x2) */
#define IPC_DAC_F_VALID    0x04u   /* `dac_code` je znamy */
#define IPC_DAC_F_RSTDONE  0x08u   /* obnova po startu vyrizena */
_Static_assert(offsetof(ipc_snapshot_t, dac_code) == 476u,
               "dac_code mel lezet v koncove vycpavce snapshotu (476) -- layout se posunul");
/* v19: `freq4_hz` musel sednout PRESNE na byvale `offset`+`drift` — kdyby se double
   posunul (zarovnani), posunulo by se vse za nim a nesoulad bank by prestal byt
   detekovatelny (layout pred `cm4` blokem, viz v12). */
_Static_assert(offsetof(ipc_snapshot_t, freq4_hz) == 144u,
               "freq4_hz se posunul -- recyklace offset+drift nesedi");
_Static_assert(offsetof(ipc_snapshot_t, gps_lat_e7) == 152u && sizeof(ipc_snapshot_t) == 488u,
               "snapshot zmenil layout -- to vyzaduje vedome rozhodnuti (viz v12), ne vedlejsi efekt");

/* ── v12 #6: datalog transfer kanal (CM7 W25Q -> web) ───────────────────────
 * Zvlast od snapshotu (seqlock), protoze prenos je NA VYZADANI a bulk.
 * Handshake generaci: CM4 zapise pozadavek + zvedne `req_gen`; CM7 (defaultTask,
 * `ipc_datalog_service`) precte az IPC_LOG_CHUNK zaznamu z datalogu (s decimaci),
 * naplni `rec[]` a nastavi `resp_gen = req_gen`. CM4 pak sestavi JSON/CSV.
 * ⚠️ Datalog cte JEN CM7 (W25Q je na CM7); CM4 na nej nema pristup -> tudy. */
typedef struct {
    uint32_t t_unix;               /* UTC [s]; 0 = RTC nesynchronizovano */
    uint64_t freq_x100000;         /* kmitocet × 1e5 (zvoleny zdroj) — reprezentant bucketu */
    /* v13: MIN/MAX kmitoctu v ramci bucketu (obalka). Prosta decimace („ber kazdy
     * N-ty zaznam") vykyv MEZI vzorky NEUKAZE — u okna 24 h pripada na jeden bod
     * ~30 min, takze by se ztratilo skoro vse. 0 = nedostupne (obalka nevyzadana). */
    uint64_t freq_min_x100000, freq_max_x100000;
    int16_t  t_ocxo_c100;          /* OCXO [0,01 °C]; DATALOG_INVALID16 = neplatne */
    int16_t  t_board_c100;         /* STM deska [0,01 °C] */
    uint16_t ocxo_vc_mv;           /* ladici napeti [mV] */
    uint16_t rf_mv;                /* VBUS SYROVE mV (jmeno historicke — AD8307 na
                                       desce neni, viz RF_LEVEL_HW_PRESENT v calib.h) */
    uint16_t vbat_mv;              /* VBAT [mV]; 0 = nezaznamenano */
    uint8_t  flags;                /* DATALOG_F_* */
    uint8_t  sats;                 /* pocet druzic */
    uint8_t  hdop10;               /* HDOP × 10; 255 = n/a */
    uint8_t  _pad;
} ipc_log_rec_t;

/* ⚠️ Strop CTENI na JEDEN pozadavek (v13). Poctiva obalka by musela precist VSECHNY
 * zaznamy v okne (24 h = 8640, 7 dni = 60 480, 30 dni = 259 200). Nad timto stropem se
 * proto bucket VZORKUJE (min/max z casti zaznamu) a odpoved to PRIZNA pres
 * `resp_full_env` — obalka z podvzorku se nesmi vydavat za uplnou.
 * Od 2026-12-26 cte uplnou obalku davkove (`datalog_visit_try`, 64 zaznamu na prikaz), proto je
 * strop 65 000 = cele 30denni okno webu (klient ho sklada ze 4 pozadavku po 64 800 zaznamech). */
#define IPC_LOG_SCAN_MAX    65000u   /* max. prectenych zaznamu na pozadavek (~2 s, HTTP ceka 8 s) */
#define IPC_LOG_SCAN_BUDGET   512u   /* rozpocet na JEDNO volani service v zaznamech davky (viz "zadny spin >10 ms") */
#define IPC_LOG_SINGLE_COST     4u   /* cena jednotliveho cteni (vlastni prikaz + mutex) v tomtez rozpoctu */

typedef struct {
    volatile uint32_t req_gen;     /* CM4 zvedne pri NOVEM pozadavku (0 = zadny) */
    uint32_t req_from;             /* index nejnovejsiho zaznamu (0 = posledni zapsany) */
    uint16_t req_count;            /* kolik zaznamu (<= IPC_LOG_CHUNK) */
    uint16_t req_step;             /* decimace: ber kazdy `req_step`-ty (>=1) */
    uint8_t  req_env;              /* v13: 1 = spocitej min/max obalku kmitoctu v bucketu */
    uint8_t  _pad_rq[3];
    volatile uint32_t resp_gen;    /* CM7 nastavi = req_gen po naplneni `rec[]` */
    uint16_t resp_count;           /* kolik zaznamu SKUTECNE nacteno */
    uint16_t resp_total_lo;        /* kolik zaznamu v logu vubec je, spodnich 16 b (cti `ipc_log_total`) */
    uint32_t resp_scanned;         /* v13: kolik zaznamu se pro obalku opravdu precetlo */
    uint8_t  resp_full_env;        /* v13: 1 = obalka z KAZDEHO zaznamu, 0 = z podvzorku */
    uint8_t  resp_total_hi;        /* hornich 8 b poctu (byvaly `_pad_rs[0]`): log ma az 696 960 zaznamu, 16 b nestacilo (#493) */
    uint8_t  _pad_rs[2];
    ipc_log_rec_t rec[IPC_LOG_CHUNK];
} ipc_datalog_xfer_t;

static inline uint32_t ipc_log_total(const volatile ipc_datalog_xfer_t *x)
{
    return (uint32_t)x->resp_total_lo | ((uint32_t)x->resp_total_hi << 16);
}

/* ── v17: trvaly zaznamnik chyb (CM7 W25Q ERRLOG region -> web) ─────────────
 * Stejny handshake jako `ipc_datalog_xfer_t` (req_gen/resp_gen), ale JEDNODUSSI:
 * errlog nema decimaci ani obalku — jde jen o strankovani `errlog_read_batch`.
 * `text` je uz HOTOVA veta z `errlog_fmt_detail()` (viz errlog.h) — CM4/web
 * NEZNA vyznam `a`/`b`/`sub` pro jednotlive druhy udalosti, jen ho zobrazi;
 * jinak by musel duplikovat tutez znalost jako displej (a casem se rozejit). */
#define IPC_ERRLOG_TAG_LEN    6u    /* == ERRLOG_TAG_LEN (errlog.h), hlida _Static_assert v ipc.c */
#define IPC_ERRLOG_DETAIL_LEN 72u   /* == ERRLOG_DETAIL_LEN (errlog.h), hlida _Static_assert v ipc.c */
#define IPC_ERRLOG_DENIK      0x80000000u  /* bit v req_from: misto chyb denik kalibraci (#505); CM4 bez nej se chova jako drive */
#define IPC_ERRLOG_CHUNK      64u   /* zaznamu na jeden transfer round-trip */

typedef struct {
    uint32_t seq;
    uint32_t t_unix;               /* UTC [s]; 0 = RTC nesynchronizovano */
    uint32_t uptime_s;              /* uptime v okamziku udalosti */
    uint16_t repeat;                /* kolikrat se to od minuleho zapisu opakovalo */
    uint8_t  kind;                  /* ERRLOG_K_* (errlog.h) — web si k nemu domysli barvu */
    uint8_t  _pad;
    char     tag[IPC_ERRLOG_TAG_LEN];
    char     text[IPC_ERRLOG_DETAIL_LEN];  /* hotova veta z errlog_fmt_detail(), 0-terminovano */
} ipc_errlog_rec_t;

typedef struct {
    volatile uint32_t req_gen;     /* CM4 zvedne pri NOVEM pozadavku (0 = zadny) */
    uint32_t req_from;             /* index nejnovejsiho zaznamu (0 = posledni zapsany) */
    uint16_t req_count;            /* kolik zaznamu (<= IPC_ERRLOG_CHUNK) */
    uint8_t  _pad_rq[2];
    volatile uint32_t resp_gen;    /* CM7 nastavi = req_gen po naplneni `rec[]` */
    uint16_t resp_count;           /* kolik zaznamu SKUTECNE nacteno */
    uint16_t resp_total;           /* kolik zaznamu v logu vubec je (pro strankovani) */
    uint16_t resp_dropped;         /* errlog_dropped() — ring zahodil (byl plny) */
    uint8_t  _pad_rs[2];
    ipc_errlog_rec_t rec[IPC_ERRLOG_CHUNK];
} ipc_errlog_xfer_t;

/* ── Prikaz CM4 -> CM7 + odpoved CM7 -> CM4. */
typedef struct {
    uint8_t  type;                 /* IPC_CMD_* */
    uint8_t  key;                  /* pro IPC_CMD_CFG_SET: ktere pole (IPC_CFG_*) */
    uint16_t id;                   /* pro parovani s odpovedi */
    uint32_t arg;                  /* celociselny arg (GATE index / CHAN / bool 0|1) */
    double   argd;                 /* double arg (config: m/b/lo/hi) — cely rozsah kmitoctu */
} ipc_cmd_t;

typedef struct {
    uint16_t id;                   /* echo id prikazu */
    uint8_t  status;               /* 0=OK, jinak chybovy kod */
    uint8_t  _pad;
    uint32_t value;                /* navratova hodnota */
} ipc_resp_t;

/* SPSC ring (jeden producent, jeden konzument). head/tail = volne bezici citace. */
typedef struct { volatile uint32_t head, tail; ipc_cmd_t  slot[IPC_RING_N]; } ipc_cmd_ring_t;
typedef struct { volatile uint32_t head, tail; ipc_resp_t slot[IPC_RING_N]; } ipc_resp_ring_t;

/* ── CM4 -> CM7: heartbeat (liveness) + vlastni zatez (pro "CM4:xx%" v headeru). */
typedef struct {
    uint32_t magic;                /* IPC_MAGIC — potvrdi, ze CM4 opravdu zapisuje */
    volatile uint32_t heartbeat;   /* CM4 inkrementuje ~1/s; CM7 hlida stari (liveness) */
    uint32_t cm4_cpu_pct;          /* CM4 idle-based zatez [%] */
    uint32_t cm4_uptime_s;
    /* v5 (F1 ETH, 2026-08-22): stav ETH linky (CM4 -> CM7). Dnes CM4 hlasi natvrdo
     * down/0 (lwIP prijde az F5); zobrazovaci retez (System Health) se ladi uz tady. */
    uint32_t net_ip;               /* IPv4 jako oktety: bajt0=a .. bajt3=d (a.b.c.d); 0 = zadna IP */
    uint8_t  net_link;             /* 0 = down, 1 = up */
    uint8_t  net_speed_mbps;       /* 10 / 100 / 0 (neznamo) */
    uint8_t  net_duplex;           /* 0 = half, 1 = full */
    uint8_t  net_rsvd;             /* zarovnani na 4 */
    /* v6 (2026-08-22, F3): dukaz, ze ETH obsluhuje CM4 (ne CM7 bit-bang). */
    uint32_t eth_phy_id;           /* PHYID1<<16|PHYID2; LAN8742A = 0x0007C131, 0 = neprecteno */
    uint8_t  eth_init_ok;          /* 1 = HAL_ETH_Init na CM4 proslo (bezi RMII REF_CLK) */
    /* ⚠️ IPC_VERSION, se kterou byl PRELOZEN OBRAZ CM4 (razitkuje se v kazdem heartbeatu).
     * Duvod: nesoulad verzi byl do ted PRAKTICKY NEVIDITELNY. CM4 pri nesouladu jen
     * prestane prijimat snapshot (`s_ready=0`), ale heartbeat publikuje DAL a bez podminky
     * -> `ipc_cm4_alive()` (magic + rust heartbeatu) vraci 1 a v headeru svití "4:xx%",
     * jako by bylo vse v poradku. Jediny priznak byla LED_2 nereagujici na GPS fix.
     * Tenhle bajt to zviditelni: CM7 porovna s vlastni IPC_VERSION.
     * ⚠️ Stara CM4 (bez tohoto pole) ho nikdy nezapise -> zustane 0 po memsetu v ipc_init,
     * coz je taky spravna odpoved ("obraz je starsi, nehlasi verzi").
     * ⚠️ Detekce funguje jen dokud se nemeni layout PRED `cm4` blokem (snap/cmd/resp) —
     * pak si obe strany prestanou rozumet uz v adrese. Pro v5->v6 to plati (snap beze zmeny). */
    uint8_t  cm4_ipc_version;      /* IPC_VERSION obrazu CM4; 0 = nehlasi (stary obraz) */
    /* v7 (W2, 2026-08-23): dukaz, ze `scpi.c`+`ipc_scpi.c` na CM4 SKUTECNE BEZI (ne jen
     * se preloz) — CM4 spusti `scpi_selftest()` jednou pri bootu a vysledek publikuje.
     * 0 = jeste nedobehl / neni CM4, 1 = PASS, 2 = FAIL (viz scpi_selftest_fail_line). */
    uint8_t  scpi_selftest_ok;
    /* v9 (W4, 2026-08-23): dukaz, ze parser HTTP pozadavku na CM4 SKUTECNE BEZI —
     * stejny idiom jako `scpi_selftest_ok` (byval posledni volny `_eth_rsvd` bajt).
     * 0 = jeste nedobehl, 1 = PASS, 2 = FAIL. */
    uint8_t  httpd_selftest_ok;

    /* ── Crash black-box CM4 (v14, 2026-09-08) ─────────────────────────────
     * 🔴 PROC: `HardFault_Handler` na CM4 byl holy `while(1)` (2 B v obrazu)
     * a IWDG2 je ZAMERNE vypnuty, protoze jeho reset scope je system-wide.
     * CM4 tedy po faultu visel do power-cyklu a duvod se ztratil UPLNE —
     * CM7 videl jen `stall:CM4`. Na BKP registry CM4 nedosahne (nema povolene
     * hodiny RTC), takze jedina cesta ven je sdilena pamet.
     * ⚠️ Zapisuje se z FAULT KONTEXTU: zadny HAL, zadne zamky, jen primy zapis
     * do SRAM4 + `__DMB()`. Seqlock se zamerne nepouziva — v tu chvili uz na
     * konzistenci s heartbeatem nezalezi a zamrznuty seqlock by byl horsi.
     * ⚠️ `ipc_init()` na CM7 dela memset CELE struktury vcetne tohoto bloku
     * (viz varovani u `ipc_cm4_heartbeat`), takze fault DRIV nez CM7 dobehne
     * init by se ztratil. Prakticky nevadi: init je hotovy do par sekund. */
    uint32_t cm4_fault_pc;      /* stacknute PC = kde to spadlo (addr2line) */
    uint32_t cm4_fault_lr;      /* stacknute LR = odkud se skocilo */
    uint32_t cm4_fault_cfsr;    /* SCB->CFSR */
    uint8_t  cm4_fault_kind;    /* 0 = zadny, 1 = HardFault, 2 = Error_Handler */

    /* ── Pocitadla vyslani ETH (v18, 2026-09-19, audit F-0138) ────────────
     * 🔴 PROC: `g_eth_tx_ok`/`g_eth_tx_err` v `ethernetif.c` se inkrementovaly,
     * ale NIKDO je necetl — byly dosazitelne jen ladici sondou, a ta za behu
     * zabiji I2C4 do power-cyklu. Odlisit „nevysilame vubec" od „vysilame, ale
     * nic se nevraci" pritom byla ta nejdrazsi otazka celeho ladeni TX adresy
     * (2026-09-08), kde `NET: UP` i `ETH(CM4): init OK` tvrdily, ze je vse dobre.
     *
     * ⚠️ OBE POLE SE VESLA DO BYVALE VYCPAVKY `cm4_fault_rsvd[3]` (offsety 45..47),
     * takze struktura NEROSTE — hlida to `_Static_assert` pod definici.
     *
     * ⚠️ SATURUJI, nepretacaji se. Volne bezici citac by po pretoceni ukazal 0,
     * coz je presne ta hodnota, ktera znamena „nevyslal jsem nic" — tedy nejhorsi
     * mozna zamena. Saturace znamena „aspon tolik" a nulu drzi vyhradne pro
     * „nikdy". Publikuje se OPAKOVANE ze smycky CM4 (`ipc_cm4_set_eth_tx`), ne
     * jednorazove — jinak by to smazal `memset` v `ipc_init()` na CM7.
     *
     * ⚠️ Cteni na CM7: 0/0 znamena bud „CM4 nehlasi" (starsi obraz), nebo
     * „jeste nic neposlala". Rozlisi to `cm4_ipc_version`. */
    uint8_t  eth_tx_err;        /* zahozene TX pakety, saturuje na 255; 0 = zadny */
    uint16_t eth_tx_ok;         /* uspesne TX pakety, saturuje na 65535; 0 = zadny/nehlasi */

    /* ── Velikost obrazu CM4 (v16, 2026-09-13) ────────────────────────────
     * Z VLASTNICH linker symbolu CM4 (`_sidata`/`_edata`/`_sdata`/`_ebss`/
     * `_sbss`), stejny vzorec jako uz CM7 pouziva ve svem okne PAMET
     * (`app_gpsdo.c`). Konstantni po celou dobu behu (staticka velikost
     * obrazu), ale razitkuje se OPAKOVANE v kazdem heartbeatu — stejny
     * duvod jako `cm4_ipc_version`: `memset` v `ipc_init()` na CM7 by
     * jednorazovy zapis smazal. */
    uint32_t cm4_flash_bytes;  /* velikost obrazu ve FLASH bank2 (max 1024 KB) */
    uint32_t cm4_ram_bytes;    /* .data+.bss v RAM (SRAM2, max 128 KB) */
} ipc_cm4_status_t;

/* 🔴 Dukaz, ze v18 (`eth_tx_err`/`eth_tx_ok`) recyklovalo VYCPAVKU a strukturu
 * nezvetsilo: `cm4_fault_kind` + ta dve pole musi presne vyplnit 4 B, po kterych
 * zacina `cm4_flash_bytes`. Kdyby kdokoli pridal dalsi pole nebo zmenil jejich
 * typ, offset se posune a preklad SKONCI — misto aby snapshot tise narostl a
 * nesoulad bank se projevil az jako podivne chovani webu.
 * ⚠️ Zamerne se NEasertuje `sizeof(ipc_shared_t)` jako celek: ta smi legitimne
 * rust (v13, v16, v17 rostly). Invariant je lokalni — „tohle jsou recyklovane
 * bajty", ne „struktura nikdy neporoste". */
_Static_assert(offsetof(ipc_cm4_status_t, cm4_flash_bytes)
               == offsetof(ipc_cm4_status_t, cm4_fault_kind) + 4u,
               "v18: eth_tx_err/eth_tx_ok maji byt UVNITR byvale vycpavky cm4_fault_rsvd[3] "
               "-- posunuty offset znamena, ze snapshot nabehl navic, coz vyzaduje bump IPC_VERSION");

/* ── v20 (2026-10-06): statistika stability Z FIRMWARU pro web ─────────────
 * Do v19 si SPA pocitala ADEV/MDEV z VLASTNI rady mereni (surova okna 0,25 s,
 * vcetne oken, ktera firmware vyradi jako artefakt TDC nebo chybne napocitana)
 * -> web a displej ukazovaly dve ruzne krivky pro tentyz pristroj. Ted publikuje
 * UiTask (vlastnik pyramidy) body na mrizce 1..9 x 10^s (nejhustsi; web si
 * vybere 1-2-5 / 1-2-3-5-7 sam) ~1x/s, CM4 je jen servira.
 * Zapis: VYHRADNE CM7 UiTask, seqlock `seq` (liche = zapis). Cteni: CM4 s retry. */
#define IPC_STAB_PTS 63            /* 7 stage x mantisy 1..9 (v27; do v26 6 stage = 54, strop byl 60) */
typedef struct {
    float    tau;                  /* skutecne τ [s] (vc. prepoctu τ0) */
    float    adev, mdev, hdev;     /* 0 = v bode nespocteno */
    uint32_t nterm;                /* ekvivalentni pocet polozek stage od resetu (v27: 32 b; pro EDF / "paru") */
    uint8_t  m;                    /* mantisa 1..9 (τ = m·10^s·τ0) */
    uint8_t  _pad[3];
} ipc_stab_pt_t;
_Static_assert(sizeof(ipc_stab_pt_t) == 24, "ipc_stab_pt_t layout");

typedef struct {
    volatile uint32_t seq;         /* seqlock: liche = rozepsano */
    uint32_t gen;                  /* roste s kazdou publikaci (web pozna novou verzi) */
    uint16_t np;                   /* platnych bodu v pt[] */
    uint8_t  real;                 /* 1 = realne/emulovane mereni, 0 = SIM fallback */
    uint8_t  mode;                 /* v28: bity 1:0 pohled Allanu (0 od resetu, 1 okno, 2 RAW), bit 2 = filtr odlehlych zapnut */
    uint32_t nsamp;                /* vzorku od posledniho nulovani statistiky */
    float    tau0;                 /* prumerne τ0 vzorku [s] */
    float    sy1;                  /* σy@1 s (= g_adev_1s, tytez data jako displej) */
    float    drift;                /* df/dt [1/s] (karta Drift na displeji) */
    float    offset;               /* prumerna frakcni odchylka (karta Offset) */
    uint32_t outl;                 /* v28: vyrazenych izolovanych odlehlych vzorku (filtr 5 MAD) */
    uint32_t outn;                 /* v28: posouzenych vzorku */
    ipc_stab_pt_t pt[IPC_STAB_PTS];
} ipc_stab_t;

/* ── v22 (2026-10-10): diagnostika FPGA pro web (`GET /api/fpga`). Konzole bylo mlcela a SCPI/web nemely
 * jak ukazat, PROC se okna jednoho kanalu nezobrazuji (odmitnuta okna se do snapshotu nedostanou).
 * Slova plni `fpga_freq_diag_fill` (poradi viz tam), zapisuje CM7 defaultTask, bez seqlocku —
 * jde o diagnostiku, roztrzene cteni nevadi. */
#define IPC_FPGADIAG_N 40u
typedef struct {
    volatile uint32_t gen;         /* roste s kazdou publikaci */
    uint32_t w[IPC_FPGADIAG_N];
} ipc_fpgadiag_t;

/* ── v24 (2026-10-16): smycka GPSDO pro web (`/api/state` -> "gpsdo", STATUS #305). Zapisuje CM7 defaultTask
 * ~2 Hz (gpsdo_get), cte CM4 se SEQLOCKEM (`gen` liche = zapis): hodnoty spolu souvisi (stav + y + faze). */
typedef struct {
    volatile uint32_t gen;         /* seqlock */
    uint8_t  state, why, locked, saw;  /* GPSDO_*, GPSDO_WHY_*, 1 = zamceno, GPSDO_SAW_* (gpsdo.h) */
    int32_t  y_e12;                /* odhad relativni odchylky OCXO x 1e12 (ppt) */
    int32_t  x_ns;                 /* filtrovana fazova chyba [ns] */
    uint32_t code_q16;             /* povel DAC [LSB] v Q16.16 */
    uint32_t state_s;              /* sekund v aktualnim stavu */
    uint32_t pps_ok, pps_rej;      /* prijate / odmitnute intervaly 1PPS */
    uint16_t tau_s;                /* casova konstanta PLL [s] */
    uint16_t kdac_e13;             /* K (odhad z FLL) x 1e13 */
    int32_t  x_raw_ns;             /* v25: SUROVA fazova chyba (TIE) [ns], platna ve stavu LOCK (jinak 0) */
    uint32_t ref_ppb_x100;         /* v29: nejistota reference [0,01 ppb] podle stavu smycky (gpsdo_ref_ppb; web ji nema jak spocitat) */
    uint8_t  ref_meas;             /* v29: 1 = ZMERENA (FLL |y|, LOCK ADEV faze, HOLD ADEV + drift kodu), 0 = nahradni tabulka */
    /* v0.44.5 (STATUS #350, byvale `_pad_ref[3]`, velikost i IPC_VERSION beze zmeny): σ casove znacky TDC vybraneho kanalu
     * zmerena za behu (fpga_freq_tdc_sigma_ps). Stary obraz CM4 bajty necte; novy CM4 se starym CM7 vidi 0 = nahrada MP_TDC_PS. */
    uint8_t  tdc_meas;             /* 1 = zmerena za behu, 0 = neni (CM4 servíruje MP_TDC_PS) */
    uint16_t tdc_ps_x10;           /* σ [0,1 ps], 0 = neni */
    /* v32 (2026-11-22, STATUS #392): prumer Vc za 10 s s rozlisenim 1 uV (g_vc10_*). `vc_mv` ve snapshotu je po 1 mV,
     * coz je ~0,9 ppb kodu -- skoky kmitoctu OCXO ~0,5 ppb se z nej neodlisi od skoku v EFC ceste. */
    int32_t  vc10_uv;              /* prumer Vc [uV]; platny jen pri vc10_n > 0 */
    uint16_t vc10_n;               /* vzorku v okne; 0 = neni (zadne okno nebo starsi nez 3 okna) */
    uint16_t _pad_vc;
} ipc_gpsdo_t;
_Static_assert(sizeof(ipc_gpsdo_t) == 56u, "ipc_gpsdo_t zmenil velikost");

/* ── v26 (2026-10-17): SUROVA mereni ze `sdram_log` pro web (`GET /api/raw`, STATUS #308 E).
 * Duvod: logger na PC musel desku pollovat 10x/s, aby dostal kazde mereni (hradlo 0,25 s), a sam tim
 * pridaval provoz. Datova cache na CM7 drzi kazde mereni ~18 h; tenhle kanal ji vydava po davkach
 * od KURZORU (absolutni index v epose, viz `sdram_log_win_t`). Handshake req_gen/resp_gen jako `errlog`.
 * CM4 cist SDRAM primo NESMI: region je na CM7 cacheable (MPU 3, WBWA), CM4 by videla stara data. */
#define IPC_RAW_CHUNK 100u          /* zaznamu na jeden round-trip (rozpocet JSON hlida httpd_min.c) */
typedef struct {
    uint32_t seq;                   /* SEQUENCE z FPGA (mezera = zmeskane mereni) */
    uint32_t t_ms;                  /* HAL_GetTick CM7 pri prijeti */
    uint64_t fa_uhz;                /* kanal A [µHz] */
    uint32_t flags;                 /* SDRAM_LOG_F_* (sdram_log.h) */
    uint32_t _pad;
} ipc_raw_rec_t;
_Static_assert(sizeof(ipc_raw_rec_t) == 24u, "ipc_raw_rec_t layout");

#define IPC_RAW_F_READY   (1u << 0)   /* log bezi (pamet overena) */
#define IPC_RAW_F_SIM     (1u << 1)   /* epocha z emulatoru fpgasim */
#define IPC_RAW_F_TRUNC   (1u << 2)   /* pozadovany `from` uz byl prepsan -> zacina se nejstarsim */
#define IPC_RAW_F_NEWEP   (1u << 3)   /* klient znal jinou epochu -> zacina se nejstarsim nove epochy */
typedef struct {
    volatile uint32_t req_gen;      /* CM4 zvedne pri NOVEM pozadavku */
    uint32_t req_epoch;             /* epocha, ke ktere patri `req_from` (0 = klient nezna) */
    uint32_t req_from;              /* absolutni index prvniho chteneho zaznamu */
    uint16_t req_count;             /* <= IPC_RAW_CHUNK */
    uint8_t  _pad_rq[2];
    volatile uint32_t resp_gen;     /* CM7 nastavi = req_gen po naplneni rec[] */
    uint32_t resp_epoch;            /* epocha odpovedi */
    uint32_t resp_first;            /* absolutni index rec[0] */
    uint32_t resp_head;             /* absolutni index za poslednim zaznamem epochy */
    uint32_t resp_oldest;           /* nejstarsi dostupny absolutni index */
    uint32_t _pad_g;                /* zarovnani resp_gate_ns na 8 B (explicitne, ne implicitni vyplni) */
    uint64_t resp_gate_ns;          /* brana epochy (= tau0) */
    uint16_t resp_count;            /* platnych zaznamu v rec[] */
    uint8_t  resp_flags;            /* IPC_RAW_F_* */
    uint8_t  _pad_rs[5];
    ipc_raw_rec_t rec[IPC_RAW_CHUNK];
} ipc_raw_xfer_t;
_Static_assert(offsetof(ipc_raw_xfer_t, resp_gate_ns) == 40u && offsetof(ipc_raw_xfer_t, rec) == 56u,
               "ipc_raw_xfer_t layout");

/* ── v39 (STATUS #460): krizova kovariance A x B (`xcov.h`). CM7 plni ~1x/s (seqlock `seq`, liche = zapis), CM4 jen cte. */
#define IPC_XCOV_PTS 18u
typedef struct {
    float    tau, adev_a, adev_b, xdev, err;   /* err plati jen bez IPC_XCOV_F_UPPER */
    uint32_t n;                                /* clenu */
    uint32_t flags;                            /* IPC_XCOV_F_* */
} ipc_xcov_pt_t;
#define IPC_XCOV_F_UPPER 1u                    /* xdev je jen horni mez */
#define IPC_XCOV_F_NEG   2u                    /* kovariance prukazne zaporna */
typedef struct {
    volatile uint32_t seq;
    uint32_t windows, differ;                  /* prijata okna / okna s ruznymi signaly na A a B */
    uint32_t on, np;
    float    gate_s;
    ipc_xcov_pt_t pt[IPC_XCOV_PTS];
} ipc_xcov_t;
_Static_assert(sizeof(ipc_xcov_t) == 24u + IPC_XCOV_PTS * 28u, "ipc_xcov_t layout");

/* ── v39 (STATUS #464): strazce GPS. CM7 plni ~1x/s (seqlock `seq`), CM4 jen cte (web /api/guard). */
typedef struct {
    volatile uint32_t seq;
    uint8_t  en, level, mask, ref_src;         /* level GG_*, mask bity GG_I_*, ref_src 0 zadna / 1 zamereni / 2 naucena */
    uint8_t  jam_valid, jam_ind, jam_state, _pad;
    float    dist_m, cn0_top, cn0_std, cn0_base, drift_ns_s;
    uint32_t n_suspect, n_untrusted;
} ipc_guard_t;
_Static_assert(sizeof(ipc_guard_t) == 40u, "ipc_guard_t layout");

/* Samouci holdover (#463), plni se spolu se strazcem (tyz seqlock vzor). Chyby [ns] pro 1, 4, 8 h. */
typedef struct {
    volatile uint32_t seq;
    uint8_t  use_model, fit_ok, active, _pad;
    uint32_t points, part_s;
    uint32_t trials[3];
    float    hold_ns[3], model_ns[3];
    float    a_lsb_h, b_lsb_c, delta_lsb;
} ipc_hold_t;
_Static_assert(sizeof(ipc_hold_t) == 64u, "ipc_hold_t layout");

/* Analyzator modulace (#461). CM4 zapisuje jen `want_*` (web si rekne o kanal a rozliseni), CM7 pri zmene `want_gen`
 * spocita radu z kruhu segmentu a zverejni ji pod seqlockem `seq`. */
#define IPC_MOD_N  600u
typedef struct {
    volatile uint32_t seq;
    volatile uint32_t want_gen;          /* pise CM4 */
    volatile uint32_t want_ch, want_dec;
    uint32_t n, ch, dec;                 /* odpoved: bodu, kanal, segmentu na bod */
    float    step_s, sd, min, max;       /* odchylky [Hz] */
    uint32_t _pad;
    double   f0;                         /* prumer [Hz] */
    float    v[IPC_MOD_N];               /* odchylka od f0 [Hz], chronologicky */
} ipc_mod_t;
_Static_assert(sizeof(ipc_mod_t) == 56u + 4u * IPC_MOD_N, "ipc_mod_t layout");

/* ── v30 (2026-10-27, TODO #249): webhook alarmu pres sit. Nastaveni zapisuje CM7 (seqlock `gen`, liche = zapis), vysledky
 * odesilani CM4 (kazde pole ma JEDINEHO zapisovatele, mimo seqlock). CM4 pri zvyseni pocitadla `alarm_*` ve snapshotu posle
 * HTTP POST (alarm_push.h) na ip:port/path, jen kdyz `en`. `test_seq` zvysuje CM7 prikazem `alarmpush test`. */
typedef struct {
    volatile uint32_t gen;           /* seqlock nastaveni (CM7) */
    uint8_t  en;                     /* 1 = odesilat */
    uint8_t  ip[4];
    uint8_t  _pad0;
    uint16_t port;
    uint16_t test_seq;               /* zmena = odeslat testovaci udalost */
    char     path[APUSH_PATH_MAX];
    /* CM4 -> CM7 */
    volatile uint16_t sent;          /* uspesne odeslane udalosti (odpoved 2xx) */
    volatile uint16_t failed;        /* udalosti zahozene po vycerpani pokusu */
    volatile uint8_t  last;          /* APUSH_RES_*: vysledek posledniho pokusu */
    volatile uint8_t  _pad1;
    volatile uint16_t pending;       /* udalosti cekajici na odeslani (bitova maska APUSH_EV_*, 9 udalosti -> uint16) */
    volatile uint32_t last_ms;       /* HAL_GetTick CM4 posledniho pokusu */
} ipc_push_t;
_Static_assert(sizeof(ipc_push_t) == 76u && offsetof(ipc_push_t, path) == 14u && offsetof(ipc_push_t, sent) == 62u,
               "ipc_push_t zmenil layout");

/* ── v33 (2026-12-15, web faze 4): verze a zatizeni pro web (/api/sys, /metrics). Vsechna pole maji JEDINEHO zapisovatele
 * (CM7 vse krome `cm4_ver` a `cm4_stk_free_w`), bez seqlocku - texty jsou NUL-ukoncene a stary retezec po prepsani neskodi (cte se jen pro zobrazeni).
 * Blok je NA KONCI `ipc_shared_t`, takze layout pred `cm4` beze zmeny (detekce nesouladu bank `cm4_ipc_version` funguje). */
#define IPC_EXT_TASKS 8u
typedef struct {
    char     name[12];
    uint8_t  cpu_pct;                /* zatizeni za posledni okno ~1 s */
    uint8_t  _pad;
    uint16_t stack_free_w;           /* nejmensi volny zasobnik [slova] */
} ipc_ext_task_t;
typedef struct {
    char     cm7_ver[24];            /* FW_VERSION_FULL */
    char     fpga_build[40];         /* identita bitstreamu (cas + git) */
    uint16_t fpga_fw;                /* FW_VERSION z ramce FPGA, 0 = neznama */
    uint16_t fpga_caps;
    char     cm4_ver[24];            /* zapisuje CM4: cas prekladu obrazu */
    uint8_t  ntask;                  /* platnych polozek v `task` */
    uint8_t  _pad;
    uint16_t cm4_stk_free_w;         /* zapisuje CM4: nejmensi volny zasobnik od startu [slova] (byvaly `_pad[1..2]`, #494) */
    ipc_ext_task_t task[IPC_EXT_TASKS];
} ipc_ext_t;
_Static_assert(sizeof(ipc_ext_t) == 24u + 40u + 4u + 24u + 4u + 8u * 16u, "ipc_ext_t zmenil layout");

/* ── v34 (2026-12-15): sitove sluzby CM4 (telnet konzole, NTP, InfluxDB, syslog, MQTT), staticka IP, cas pro NTP, udalosti pro
 * syslog/MQTT a rozsireni exportu. Vsechny bloky jsou NA KONCI `ipc_shared_t` (layout pred `cm4` beze zmeny). Kazde pole ma
 * JEDINEHO zapisovatele; nastaveni (CM7 -> CM4) jde pres seqlock `gen`, vysledky (CM4 -> CM7) jsou jednotliva slova bez zamku. */

/* Cil odesilani (InfluxDB / syslog / MQTT): IPv4 v poradi bajtu site (bajt 0 = prvni oktet), port, perioda [s]. */
typedef struct {
    uint8_t  ip[4];
    uint16_t port;
    uint16_t period_s;              /* InfluxDB / MQTT: perioda stavu; syslog ji nepouziva */
} ipc_target_t;
_Static_assert(sizeof(ipc_target_t) == 8u, "ipc_target_t zmenil layout");

#define IPC_NET_FL_TELNET  0x01u    /* konzole na TCP 23 (jen s povolenym vzdalenym ovladanim, viz web_ctrl_en) */
#define IPC_NET_FL_NTP     0x02u    /* NTP server na UDP 123 */
#define IPC_NET_FL_INFLUX  0x04u    /* InfluxDB line protocol pres UDP */
#define IPC_NET_FL_SYSLOG  0x08u    /* syslog (RFC 3164) pres UDP */
#define IPC_NET_FL_MQTT    0x10u    /* MQTT publikace (Home Assistant autodiscovery) */

typedef struct {
    volatile uint32_t gen;           /* seqlock nastaveni (CM7), liche = zapis */
    uint8_t  dhcp;                   /* 1 = DHCP, 0 = staticka adresa nize */
    uint8_t  flags;                  /* IPC_NET_FL_* */
    int16_t  ntp_offset_ms;          /* korekce NTP casu [ms] (konstantni zpozdeni NMEA vuci sekunde UTC) */
    uint8_t  ip[4];                  /* staticka IP / maska / brana (poradi bajtu site) */
    uint8_t  mask[4];
    uint8_t  gw[4];
    ipc_target_t influx;
    ipc_target_t syslog;
    ipc_target_t mqtt;
    char     mqtt_user[16];
    char     mqtt_pass[16];
} ipc_netcfg_t;
_Static_assert(sizeof(ipc_netcfg_t) == 76u && offsetof(ipc_netcfg_t, influx) == 20u && offsetof(ipc_netcfg_t, mqtt_user) == 44u,
               "ipc_netcfg_t zmenil layout");

typedef struct {                     /* CM4 -> CM7: pocitadla a stav sluzeb (kazde pole jediny zapisovatel = CM4) */
    volatile uint32_t influx_ok, influx_err;
    volatile uint32_t syslog_ok, syslog_err;
    volatile uint32_t mqtt_pub, mqtt_conn, mqtt_err;
    volatile uint32_t ntp_req, ntp_ok;
    volatile uint32_t telnet_sess, telnet_authfail;
    volatile uint32_t evt_taken;
    volatile uint16_t bb_cur, bb_prev;      /* cerna skrinka: vzorku v aktualnim behu / z predchoziho behu */
    volatile uint8_t  mqtt_state;           /* 0 vypnuto, 1 pripojuje, 2 pripojeno, 3 chyba */
    volatile uint8_t  telnet_on;            /* 1 = je prihlasena relace */
    volatile uint8_t  static_ok;            /* 1 = staticka konfigurace uplatnena */
    volatile uint8_t  _pad;
} ipc_netst_t;
_Static_assert(sizeof(ipc_netst_t) == 56u, "ipc_netst_t zmenil layout");

/* Konzole pres sit: dva kruhove buffery (SPSC), delky mocniny 2. tx = vystup konzole CM7 -> klient, rx = radky klient -> CM7.
 * `attached` nastavuje CM4, kdyz je relace prihlasena; jen pak CM7 kopiruje vystup printf do `tx` (jinak by plnil ring zbytecne). */
#define IPC_CON_TX 8192u
#define IPC_CON_RX 256u
_Static_assert((IPC_CON_TX & (IPC_CON_TX - 1u)) == 0u && (IPC_CON_RX & (IPC_CON_RX - 1u)) == 0u,
               "IPC_CON_TX/RX musi byt mocnina 2 -- ring se indexuje maskou");
typedef struct {
    volatile uint32_t tx_head;       /* CM7 pise, CM4 cte (ukazatele rostou, index = x & (IPC_CON_TX - 1)) */
    volatile uint32_t tx_tail;
    volatile uint32_t rx_head;       /* CM4 pise, CM7 cte */
    volatile uint32_t rx_tail;
    volatile uint32_t tx_dropped;    /* CM7: zahozeno bajtu vystupu (plny ring) */
    volatile uint8_t  attached;      /* CM4 -> CM7 */
    volatile uint8_t  _pad[3];
    uint8_t  tx[IPC_CON_TX];
    uint8_t  rx[IPC_CON_RX];
} ipc_con_t;

/* Udalosti CM7 -> CM4 pro syslog a MQTT (hotova veta z `errlog_fmt_detail`, stejne jako web /api/errlog). Ring SPSC:
 * zapisuje defaultTask (`errlog_tick`), cte CM4. Plny ring zahazuje nove udalosti (pocita `dropped`). */
#define IPC_EVT_N   8u               /* mocnina 2 */
#define IPC_EVT_TXT 88u
typedef struct {
    uint32_t t_unix;                 /* 0 = RTC nesynchronizovano */
    uint8_t  kind;                   /* ERRLOG_K_* */
    uint8_t  sev;                    /* syslog zavaznost 0..7 */
    uint16_t _pad;
    char     text[IPC_EVT_TXT];
} ipc_evt_rec_t;
_Static_assert(sizeof(ipc_evt_rec_t) == 96u, "ipc_evt_rec_t zmenil layout");
typedef struct {
    volatile uint32_t head, tail;
    volatile uint32_t dropped;
    uint32_t _pad;
    ipc_evt_rec_t rec[IPC_EVT_N];
} ipc_evt_t;

/* Cas pro NTP a export: UTC okamzik (`unix_s` + `frac_us`) vazany na cislo volne bezeciho 32bitoveho citace TIM5 (1 MHz,
 * oba jadra ho ctou). CM4 pri dotazu precte `TIM5->CNT` a pricte uplynuly cas od kotvy; kotva se obnovuje 10x/s. */
typedef struct {
    volatile uint32_t gen;           /* seqlock (CM7) */
    uint32_t unix_s;                 /* UTC [s] v okamziku kotvy */
    uint32_t frac_us;                /* zlomek sekundy [us] 0..999999 */
    uint32_t tick_us;                /* TIM5->CNT v okamziku kotvy */
    uint8_t  valid;                  /* 1 = kotva plati (RTC srovnane z GPS) */
    uint8_t  tim_ok;                 /* 1 = TIM5 bezi (CM7 ho zapnul) */
    uint8_t  _pad[2];
    uint32_t log_records;            /* pocet zaznamu datalogu (CM4 z nej urci rozsah exportu CSV) */
    uint16_t log_period_s;           /* perioda zaznamu datalogu [s] */
    uint16_t _pad2;
} ipc_time_t;
_Static_assert(sizeof(ipc_time_t) == 28u, "ipc_time_t zmenil layout");

/* Diagnostika PHY LAN8742A (v35, STATUS #426). MDIO vlastni CM4, proto PHY cte jen CM4 (s kontrolou linky, 5x/s).
 * `phy_req` pise CM7 (UART `net phy`), CM4 ho uplatni a potvrdi v `phy_act`; nepersistuje se (po resetu auto). */
#define IPC_PHY_AUTO   0u           /* autonegociace */
#define IPC_PHY_10FD  10u           /* vynuceno 10 Mbit, plny duplex */
#define IPC_PHY_100FD 100u          /* vynuceno 100 Mbit, plny duplex */
typedef struct {
    volatile uint8_t  phy_req;       /* CM7 -> CM4: IPC_PHY_* */
    volatile uint8_t  phy_act;       /* CM4 -> CM7: uplatneny IPC_PHY_* */
    volatile uint8_t  valid;         /* CM4: 1 = registry niz jsou prectene */
    volatile uint8_t  tdr_auto_n;    /* v37, CM4: pocet automatickych TDR (pri vypadku linky > 5 s, nejvys 1x / 10 s) */
    volatile uint16_t bmcr, bmsr;    /* registry 0 a 1 */
    volatile uint16_t mcsr;          /* registr 17 (Mode Control/Status) */
    volatile uint16_t scsr;          /* registr 31 (Special Control/Status: skutecna rychlost a duplex) */
    volatile uint16_t symerr;        /* registr 26 (citac chybnych symbolu prijmu 100BASE-TX), surova hodnota */
    volatile uint16_t cbln_now;      /* v37, CM4: registr 28 za behu pri lince 100 Mbit (odhad delky kabelu), 0xFFFF = neplati */
    volatile uint32_t polls;         /* pocet cteni (zivost) */
    /* v36: TDR diagnostika kabelu (LAN8742A DS00001989A kap. 3.8.9, UART `net tdr`). CM7 zvysi `tdr_req`, CM4 provede
     * test obou paru, vyplni vysledky a nastavi `tdr_done = tdr_req`. Behem testu linka spadne (~1-3 s). */
    volatile uint8_t  tdr_req;       /* CM7 -> CM4: cislo pozadavku */
    volatile uint8_t  tdr_done;      /* CM4 -> CM7: cislo posledniho dokonceneho */
    volatile uint8_t  tdr_err;       /* CM4: 0 OK, 1 MDIO chyba, 2 TX par nedokoncen, 3 RX par nedokoncen */
    volatile uint8_t  tdr_link100;   /* CM4: 1 = pred testem byla linka 100 Mbit (pak plati `cbln`) */
    volatile uint16_t tdr_mdi;       /* registr 25 po testu v rezimu MDI = TX par PHY (TXP/TXN) */
    volatile uint16_t tdr_mdix;      /* registr 25 po testu v rezimu MDIX = RX par PHY (RXP/RXN) */
    volatile uint16_t cbln;          /* registr 28 pred testem (odhad delky kabelu, jen pri lince 100 Mbit) */
    /* v1.5.5 (bez zmeny layoutu i IPC_VERSION; `_pad3` -> `phy_misc`): bity 4:0 = registr 6 ANER (0 LP AN able, 1 prijata stranka,
     * 2 next page able, 3 LP next page able, 4 chyba paralelni detekce; bity 1 a 4 jsou v PHY latch-clear, CM4 je drzi do dalsiho
     * vypadku linky), bity 12:5 = registr 18 (Special Modes: bity 7:5 MODE, 4:0 PHYAD), bit 13 = obe cteni platna. */
    volatile uint16_t phy_misc;
    /* v38: podokno SIT > DIAGNOSTIKA (s_view 60). Vse plni CM4 (5x/s, ping 1x / 10 s). */
    volatile uint16_t anlpar;        /* registr 5: schopnosti protejsku z autonegociace (0 = neohlasil) */
    volatile uint16_t r27;           /* registr 27: bit4 XPOL = otocena polarita prijmu (plati jen 10BASE-T) */
    volatile uint16_t link_drops;    /* vypadky linky od startu CM4 */
    volatile uint16_t ping_rtt_ms;   /* posledni odezva brany [ms], 0xFFFF = zadna / vyprsel cas */
    volatile uint32_t up_s;          /* jak dlouho linka drzi [s], 0 = linka dole */
    volatile uint32_t since_drop_s;  /* od posledniho vypadku [s], 0xFFFFFFFF = zadny nebyl */
    volatile uint32_t gw;            /* brana, oktety a.b.c.d v poradi bajtu (jako `net_ip`), 0 = zadna */
    volatile uint32_t lease_s;       /* zbyvajici doba pronajmu DHCP [s], 0 = neplati (bez DHCP / bez adresy) */
    volatile uint32_t symerr_total;  /* chybne symboly PHY od startu CM4 (akumulace 16b registru 26) */
    volatile uint16_t ping_sent;     /* odeslane pingy na branu */
    volatile uint16_t ping_ok;       /* zodpovezene */
} ipc_ethdiag_t;
_Static_assert(sizeof(ipc_ethdiag_t) == 64u, "ipc_ethdiag_t zmenil layout");

/* ── Cela sdilena struktura (musi se vejit do 64 KB SRAM4). */
typedef struct {
    ipc_snapshot_t   snap;         /* CM7 -> CM4 */
    ipc_cmd_ring_t   cmd;          /* CM4 -> CM7 */
    ipc_resp_ring_t  resp;         /* CM7 -> CM4 */
    ipc_cm4_status_t cm4;          /* CM4 -> CM7 */
    ipc_datalog_xfer_t log;        /* CM4 <-> CM7 (v12, bulk historie na vyzadani) */
    ipc_errlog_xfer_t errlog;      /* CM4 <-> CM7 (v17, trvaly zaznamnik chyb na vyzadani) */
    ipc_stab_t       stab;         /* CM7 -> CM4 (v20, statistika stability z firmwaru) */
    ipc_fpgadiag_t   fpgadiag;     /* CM7 -> CM4 (v22, surovy stav ramce FPGA + pocitadla odmitnuti, web /api/fpga) */
    ipc_gpsdo_t      gpsdo;        /* CM7 -> CM4 (v24, smycka GPSDO, web /api/state) -- NA KONCI: layout pred `cm4` beze zmeny */
    ipc_raw_xfer_t   raw;          /* CM4 <-> CM7 (v26, surova mereni ze sdram_log, web /api/raw) -- za `gpsdo`, layout pred `cm4` beze zmeny */
    ipc_push_t       push;         /* CM7 <-> CM4 (v30, webhook alarmu, TODO #249) -- NA KONCI */
    ipc_ext_t        ext;          /* CM7 -> CM4 (+ cm4_ver CM4 -> CM7) (v33, verze a zatizeni tasku, web /api/sys) -- NA KONCI */
    ipc_netcfg_t     netcfg;       /* CM7 -> CM4 (v34, nastaveni sitovych sluzeb a staticke IP) -- NA KONCI */
    ipc_netst_t      netst;        /* CM4 -> CM7 (v34, vysledky a pocitadla sluzeb) */
    ipc_con_t        con;          /* CM7 <-> CM4 (v34, konzole pres sit: kruhove buffery) */
    ipc_evt_t        evt;          /* CM7 -> CM4 (v34, udalosti pro syslog a MQTT) */
    ipc_time_t       tm;           /* CM7 -> CM4 (v34, kotva UTC pro NTP + parametry datalogu pro export) */
    ipc_ethdiag_t    eth;          /* CM7 <-> CM4 (v35, diagnostika PHY a vynuceny rezim, STATUS #426) -- NA KONCI */
    ipc_xcov_t       xcov;         /* CM7 -> CM4 (v39, krizova kovariance A x B) -- NA KONCI */
    ipc_guard_t      guard;        /* CM7 -> CM4 (v39, strazce GPS) -- NA KONCI */
    ipc_hold_t       hold;         /* CM7 -> CM4 (v39, samouci holdover) -- NA KONCI */
    ipc_mod_t        mod;          /* oba smery (v39, analyzator modulace) -- NA KONCI */
} ipc_shared_t;

_Static_assert(sizeof(ipc_shared_t) <= 65536, "IPC struktura se nevejde do SRAM4 (64 KB)");

/* Pristup k pevne adrese (oba cory -> shodne). */
#define g_ipc (*(volatile ipc_shared_t *)IPC_BASE)

/* ── Bity `flags`. */
#define IPC_F_FPGA_LINK    (1u << 0)   /* SPI link ziva */
#define IPC_F_SIGNAL_LOST  (1u << 1)   /* FPGA SIGNAL_LOST */
#define IPC_F_DIV16_ACTIVE (1u << 2)   /* zobrazeny zdroj = /16 */
#define IPC_F_GPS_VALID    (1u << 3)
#define IPC_F_HOLDOVER     (1u << 4)
#define IPC_F_SI5356_LOS   (1u << 5)   /* ztrata 10 MHz reference (bit3 reg218) */
#define IPC_F_DATALOG_ON   (1u << 6)
#define IPC_F_RUNNING      (1u << 7)   /* mereni bezi (RUN) */
/* ⚠️ Kmitocet pochazi z EMULATORU ramcu (`fpgasim`), ne z FPGA. Bez tohoto bitu
 * servirovaly web i SCPI pres TCP/HTTP emulovana data jako mereni — displej,
 * UART `status` i datalog (`DATALOG_F_SIM`) je pritom oznacuji. Volny bit ve
 * `flags`, takze snapshot NEroste a `IPC_VERSION` se kvuli nemu nezvedá. */
#define IPC_F_SIM          (1u << 8)   /* data z emulatoru fpgasim (NE realne mereni) */
/* v0.45.23: web / SCPI pozadal o MERENI OBOU KANALU (`SENS:FREQ:DUAL 1`, klic IPC_CFG_DUAL) -- FPGA pak nemereny kanal
 * nevypina ani nezvysuje jeho predelicku (ochrana proti presluchu). Dalsi volny bit ve `flags`: snapshot NEroste. */
#define IPC_F_DUAL         (1u << 9)
#define IPC_F_EST_PI       (1u << 10)   /* #471: cteni a statistika jsou Pi (dvoubodove), jinak Omega (prolozeni) */

/* ── Typy prikazu (CM4 -> CM7). */
enum {
    IPC_CMD_NOP = 0,   /* zdravi ringu (test M5) — CM7 jen odpovi echo */
    IPC_CMD_GATE,      /* arg = index 0..3 (0,1 / 1 / 10 / 100 s) */
    IPC_CMD_RUNSTOP,   /* arg = 0 stop / 1 run */
    IPC_CMD_CHAN,      /* arg = kanal */
    IPC_CMD_LOG,       /* arg = 0 off / 1 on (datalog) */
    IPC_CMD_CFG_SET,   /* Math/limit config-set: key=IPC_CFG_*, hodnota v arg (bool) nebo argd (double) */
};

/* ── Klice pro IPC_CMD_CFG_SET (config sync Math/limity, CM4 SCPI/web -> g_meas_cfg na CM7).
 * CM7 aplikuje pres ipc_cfg_apply (mirror scpi.c CALC SET). Cteni zpet = snapshot cfg mirror. */
enum {
    IPC_CFG_MATH_EN = 0,  /* arg 0/1 */
    IPC_CFG_MATH_M,       /* argd */
    IPC_CFG_MATH_B,       /* argd */
    IPC_CFG_NULL_EN,      /* arg 0/1 */
    IPC_CFG_NULL_ACQ,     /* akce: zachyt aktualni kmitocet jako null_ref (potrebuje platne mereni) */
    IPC_CFG_LIM_EN,       /* arg 0/1 */
    IPC_CFG_LIM_LO,       /* argd */
    IPC_CFG_LIM_HI,       /* argd */
    /* Instrument SET (2026-08-15) — stav mereni, ne Math. ⚠️ Poradi 1:1 se `SCPI_CFG_*`.
     * Rozsireni VYCTU nemeni layout `ipc_cmd_t` (klic je uint8_t), takze `IPC_VERSION`
     * se NEZVYSUJE: stara CM4 nove klice neposila a nova CM7 jim rozumi. */
    IPC_CFG_GATE,         /* arg = index brany 0..5 (0,05 / 0,1 / 0,25 / 1 / 10 / 100 s) */
    IPC_CFG_CHAN,         /* arg = kanal 0/1 */
    IPC_CFG_RUN,          /* arg = 0 STOP / 1 RUN */
    IPC_CFG_STATS_CLR,    /* akce: vynulovat statistiku stability (Allan/histogram/trend) -> g_stats_reset_req (2026-10-16) */
    IPC_CFG_DUAL,         /* arg = 0/1: web / SCPI chce merit OBA kanaly (v0.45.23) -> g_dual_web, bit IPC_F_DUAL ve flags */
};

/* ── Pametova bariera (core-agnostic; funguje na CM7 i CM4, bez CMSIS zavislosti). */
#ifndef IPC_DMB
#define IPC_DMB() __asm volatile ("dmb 0xF" ::: "memory")
#endif

/* ── SEQLOCK jadro — pracuje nad DANYM snapshotem (ne jen g_ipc) → testovatelne
 * na lokalni kopii bez sdileneho stavu. Publikace JEN CM7, cteni JEN CM4. */
static inline void ipc_snap_wr_begin(volatile ipc_snapshot_t *s) { s->seq++; IPC_DMB(); }
static inline void ipc_snap_wr_end  (volatile ipc_snapshot_t *s) { IPC_DMB(); s->seq++; }
static inline uint32_t ipc_snap_rd_begin(volatile ipc_snapshot_t *s)             { uint32_t v = s->seq; IPC_DMB(); return v; }
static inline int      ipc_snap_rd_retry(volatile ipc_snapshot_t *s, uint32_t v) { IPC_DMB(); return (v & 1u) || (v != s->seq); }

/* ── SPSC ring jadro (nad danym ringem). Vraci 1 = uspech. */
static inline int ipc_ring_cmd_push(volatile ipc_cmd_ring_t *rg, const ipc_cmd_t *c) {
    uint32_t h = rg->head;
    if ((h - rg->tail) >= IPC_RING_N) return 0;            /* plno */
    rg->slot[h & (IPC_RING_N - 1u)] = *c;
    IPC_DMB(); rg->head = h + 1u;                          /* zverejni az PO zapisu slotu */
    return 1;
}
static inline int ipc_ring_cmd_pop(volatile ipc_cmd_ring_t *rg, ipc_cmd_t *c) {
    uint32_t t = rg->tail;
    if (rg->head == t) return 0;                           /* prazdno */
    IPC_DMB(); *c = rg->slot[t & (IPC_RING_N - 1u)];
    IPC_DMB(); rg->tail = t + 1u;
    return 1;
}
static inline int ipc_ring_resp_push(volatile ipc_resp_ring_t *rg, const ipc_resp_t *r) {
    uint32_t h = rg->head;
    if ((h - rg->tail) >= IPC_RING_N) return 0;
    rg->slot[h & (IPC_RING_N - 1u)] = *r;
    IPC_DMB(); rg->head = h + 1u;
    return 1;
}
static inline int ipc_ring_resp_pop(volatile ipc_resp_ring_t *rg, ipc_resp_t *r) {
    uint32_t t = rg->tail;
    if (rg->head == t) return 0;
    IPC_DMB(); *r = rg->slot[t & (IPC_RING_N - 1u)];
    IPC_DMB(); rg->tail = t + 1u;
    return 1;
}

/* ── g_ipc-vazane zkratky pro PRODUKCNI kod (call-sites beze zmeny).
 *   SEQLOCK PUBLIKACE (JEN CM7): ipc_snap_publish_begin(); ...zapis poli...; ipc_snap_publish_end();
 *   SEQLOCK CTENI (JEN CM4): do { s = ipc_snap_read_begin(); local = g_ipc.snap; } while (ipc_snap_read_retry(s));
 *   cmd ring: CM4 push / CM7 pop.  resp ring: CM7 push / CM4 pop. */
static inline void ipc_snap_publish_begin(void) { ipc_snap_wr_begin(&g_ipc.snap); }
static inline void ipc_snap_publish_end(void)   { ipc_snap_wr_end(&g_ipc.snap); }
static inline uint32_t ipc_snap_read_begin(void)       { return ipc_snap_rd_begin(&g_ipc.snap); }
static inline int      ipc_snap_read_retry(uint32_t s) { return ipc_snap_rd_retry(&g_ipc.snap, s); }
static inline int ipc_cmd_push(const ipc_cmd_t *c)   { return ipc_ring_cmd_push(&g_ipc.cmd, c); }
static inline int ipc_cmd_pop(ipc_cmd_t *c)          { return ipc_ring_cmd_pop(&g_ipc.cmd, c); }
static inline int ipc_resp_push(const ipc_resp_t *r) { return ipc_ring_resp_push(&g_ipc.resp, r); }
static inline int ipc_resp_pop(ipc_resp_t *r)        { return ipc_ring_resp_pop(&g_ipc.resp, r); }

/* ── CM7-strana IPC (ipc.c). CM4 si implementuje vlastni konzumenta; tyto
 * funkce bezi na CM7. Viz ipc.c. */
#ifdef __cplusplus
extern "C" {
#endif
void ipc_init(void);        /* orazitkuj snapshot + vynuluj ringy (1x pri bootu, pred publikaci) */
void ipc_publish(void);     /* CM7 -> CM4 snapshot pres seqlock (throttle ~2 Hz uvnitr) */
/* v20: publikuj statistiku stability (VOLA VYHRADNE UiTask -- vlastnik pyramidy). */
void ipc_stab_publish(const ipc_stab_pt_t *pt, int np, int real, uint32_t nsamp,
                      float tau0, float sy1, float drift, float offset,
                      uint32_t outl, uint32_t outn, uint8_t mode);
int  ipc_service(void);     /* zpracuj cmd ring -> resp ring; @return pocet prikazu */
void ipc_datalog_service(void); /* v12: obsluz datalog transfer (req_gen != resp_gen) -> naplni log.rec[]. VOLA defaultTask (blokujici W25Q cteni) */
void ipc_errlog_service(void); /* v17: obsluz errlog transfer (req_gen != resp_gen) -> naplni errlog.rec[]. VOLA defaultTask (blokujici W25Q cteni) */
void ipc_raw_service(void);    /* v26: obsluz raw transfer -> naplni raw.rec[] ze sdram_log. VOLA defaultTask (jen kopie z SDRAM, desitky µs) */
int  ipc_cm4_alive(void);   /* 1 = CM4 heartbeat ziva (< ~3 s); bez CM4 vraci 0 */
uint32_t ipc_cm4_cpu_pct(void); /* CM4 vlastni zatez [%] z heartbeatu (0..100); 0 bez CM4 */
uint32_t ipc_cm4_uptime_s(void); /* uptime CM4 [s] z jejiho HAL_GetTick (STATUS #436: overeni rychlosti ms tiku CM4); 0 bez CM4 */
/* Velikost obrazu CM4 (FLASH/RAM, v16). @return 1 = platne (CM4 zapsala magic),
 * 0 = bez CM4 (oba vystupy vynulovany). Pro okno PAMET (CM7), viz app_gpsdo.c. */
int ipc_cm4_mem(uint32_t *flash_bytes, uint32_t *ram_bytes);
/** Zasobnik CM4 [B]: `free_b` = nejmensi volne misto od startu (vybarvenim), `total_b` = kolik mu linker nechal. 0 = CM4 nehlasi. */
int ipc_cm4_stack(uint32_t *free_b, uint32_t *total_b);
int  ipc_cm4_net(uint8_t *speed_mbps, uint8_t *duplex, uint32_t *ip); /* 1=link UP, ETH stav z CM4 (v5,F1) */
/* ETH bring-up stav z CM4 (v6, F3). @return 1 = HAL_ETH_Init na CM4 proslo.
 * `phy_id` (nepovinne) = PHYID1<<16|PHYID2, 0 = neprecteno. Bez ziveho CM4 vraci 0. */
int  ipc_cm4_eth(uint32_t *phy_id);
/* Pocitadla vyslani ETH z CM4 (v18, audit F-0138). @return 1 = CM4 zapsala magic
 * (hodnoty maji smysl), 0 = bez CM4 (oba vystupy vynulovany).
 * ⚠️ `ok == 0` pri zive CM4 znamena „za celou dobu neodeslala ANI JEDEN paket" —
 * tedy presne ten stav, ktery pri ladeni TX adresy (2026-09-08) `NET: UP` zamlcelo.
 * ⚠️ Hodnoty SATURUJI (ok na 65535, err na 255), takze znamenaji „aspon tolik". */
int  ipc_cm4_eth_tx(uint16_t *ok, uint8_t *err);
/* IPC_VERSION, se kterou byl prelozen obraz CM4. 0 = CM4 nezapsala magic, nebo je to
 * starsi obraz, ktery verzi nehlasi. ⚠️ Kdyz != IPC_VERSION, CM4 IGNORUJE snapshot
 * (heartbeat ale bezi dal, takze "4:xx%" klame) -> je potreba preflashnout obe banky. */
uint8_t ipc_cm4_ipc_version(void);
/* Vysledek `scpi_selftest()` na CM4 (v7, W2). @return 0 = jeste nedobehl / neni CM4,
 * 1 = PASS, 2 = FAIL. Dukaz, ze scpi.c+ipc_scpi.c na CM4 skutecne BEZI, ne jen se prelozi. */
uint8_t ipc_cm4_scpi_selftest(void);
/* Vysledek `httpd_min_selftest()` na CM4 (v9, W4). Stejny vyznam navratove hodnoty
 * jako `ipc_cm4_scpi_selftest`. */
uint8_t ipc_cm4_httpd_selftest(void);

/* Crash black-box CM4 (v14). Vraci druh (0 = zadny, 1 = HardFault,
 * 2 = Error_Handler) a vyplni PC/LR/CFSR. ⚠️ CM4 se po faultu ZAMERNE
 * neresetuje — `NVIC_SystemReset()` z nej shodi cely pristroj. */
uint8_t ipc_cm4_fault(uint32_t *pc, uint32_t *lr, uint32_t *cfsr);
int  ipc_selftest(void);    /* pure-logic: seqlock parita + ring push/pop/wrap; 1 = PASS */
/* Vynuluje blok, ktery vlastni CM4 (audit F-0017). 🔴 Volat VYHRADNE kdyz je
 * DOLOZENE, ze CM4 publikovat nebude — tedy po vyprseni boot gate
 * (`g_cm4_absent`). Za normalniho behu si `cm4` nuluje CM4 sama v
 * `ipc_cm4_init()`; kdyby na nej sahl CM7, mohl by tise smazat jednorazovy
 * zapis (doloženo na HW 2026-08-30 u `scpi_selftest_ok`). */
void ipc_clear_cm4_block(void);

/* ── CM4 -> CM7: publikace stavu ETH linky (v5, F1). Vola CM4 (dnes natvrdo down,
 * po lwIP realne). speed_mbps=10/100/0, duplex 0=half/1=full, ip=oktety a.b.c.d. */
void ipc_cm4_set_net(uint8_t link_up, uint8_t speed_mbps, uint8_t duplex, uint32_t ip);

/* ── CM4 -> CM7: vysledek ETH bring-upu (v6, F3). Vola CM4 jednou po MX_ETH_Init. */
void ipc_cm4_set_eth(uint8_t init_ok, uint32_t phy_id);

/* ── CM4 -> CM7: pocitadla vyslani (v18, audit F-0138). Bere volne bezici uint32
 * citace z `ethernetif.c` a ulozi je SATUROVANE do snapshotu.
 * ⚠️ MUSI se volat OPAKOVANE ze smycky CM4 (jako `ipc_cm4_set_eth`), ne jednou —
 * `ipc_init()` na CM7 dela memset cele sdilene struktury, takze jednorazovy zapis
 * se muze tise ztratit a uz nikdy nevratit. */
void ipc_cm4_set_eth_tx(uint32_t tx_ok, uint32_t tx_err);

/* ── CM4 -> CM7: vysledek `scpi_selftest()` na CM4 (v7, W2). ok: 1=PASS, 0=FAIL. */
void ipc_cm4_set_scpi_selftest(uint8_t ok);

/* ── CM4 -> CM7: vysledek `httpd_min_selftest()` na CM4 (v9, W4). ok: 1=PASS, 0=FAIL. */
void ipc_cm4_set_httpd_selftest(uint8_t ok);

/* ── SCPI nad IPC snapshotem (priprava CM4 backendu, #25) ────────────────────
 * Naplni `scpi_src_t` VYHRADNE z IPC snapshotu — presne to, co bude delat CM4,
 * az na nem SCPI pojede pres TCP. Deklarace je `void *`, aby `ipc_shared.h`
 * nemusel tahnout `scpi.h` (a naopak) — implementace v `ipc_scpi.c` (linkuje se do OBOU jader).
 *
 * ⚠️ SMYSL: nejvetsi riziko TCP poloviny #25 neni socket, ale otazka "nese
 * snapshot vsechno, co SCPI potrebuje, a sedi bity platnosti?". Tohle se da
 * overit UZ TED na CM7 — `scpi ipc <cmd>` proti `scpi <cmd>` musi dat SHODNOU
 * odpoved. Staticke asserty hlidaji, ze SCPI_V_* == IPC_V_*, ale runtime dukaz
 * do ted neexistoval.
 *
 * @param snap  ukazatel na `ipc_snapshot_t` (typicky prectena kopie).
 * @return 1 = snapshot vypada platne (magic/verze), 0 = nepouzitelny. */
int ipc_scpi_src_from_snap(void *src_out, const void *snap);
#ifdef __cplusplus
}
#endif
