# FUNKCE.md — co přístroj umí a co je implementované

> **Účel:** jeden přehled schopností hardwaru a firmwaru a jejich *stavu*. Není to návod ani popis kódu — hloubku drží
> `CLAUDE.md` (jak to funguje), `docs/HW_REFERENCE.md` (tabulky), `../STATUS.md` (úkoly), `docs/MERENI_A_KALIBRACE.md` (měření).
> **Udržovat:** při každé nové funkci nebo změně stavu upravit řádek zde (spolu s commitem, který ji mění).
> Stav k **2026-10-18, firmware v0.29.0 (na desce běží zatím v0.27.2), IPC v28, FPGA FW 0x0424**.

## Legenda stavu

| Značka | Význam |
|---|---|
| ✅ | implementováno a **ověřeno na desce** (po power-cyklu, bez ladicí sondy) |
| 🟡 | kód hotový a přeložený, **neověřeno na HW** (nebo ověřeno jen krátce) |
| 🧪 | ověřeno jen simulací / na hostu |
| ⬜ | plán, nic neimplementováno |
| ➖ | záměrně nezapnuto, odstraněno nebo mimo rozsah |

---

## 1. Hardware

| Díl | Co dělá | Stav |
|---|---|---|
| **STM32H757BIT6** (CM7 480 MHz + CM4 240 MHz) | CM7: logika, měření, UI, úložiště; CM4: Ethernet, lwIP, SCPI, web | ✅ |
| **FPGA GW1NR-9** (Tang Nano, deska FPGA modulu 2.1) | reciproké měření, carry-chain TDC, záchyt 1PPS, SPI slave k STM32 | ✅ (bitstream 0x0424) |
| **Si5356A** | 4× 100 MHz z 10 MHz reference (hodiny FPGA); CLK2–7 volně nastavitelné (okno GENERÁTOR); UART `gen` i se zlomkem Hz v mHz pro test TDC s ujíždějící fází (v0.42.13, ⬜ neověřeno na HW, zlomek se neukládá) | ✅ |
| **OCXO Bliley 6891 / NVG47A1282** (10 MHz, EFC 0–4 V) | interní reference, řízená DAC | ✅ |
| **DAC AD5693R** (0x4C) | ladění OCXO (76,3 µV/LSB, K ≈ 3,4·10⁻¹¹/LSB), RC 220 ms + buffer OPA365 | ✅ |
| **ADS1115** (0x48) | Vc OCXO, 12 V/VBUS, +5 V větev (AD8307 RF na desce není osazen) | ✅ |
| **TMP117** ×3 (0x48 deska STM, 0x49 OCXO, 0x4A FPGA/modul) | teploty; 0x4A čeká na vstupní modul | ✅ (0x4A ➖ neosazen) |
| **ADC3 (MCU)** | teplota jádra, VREF+ (VREFBUF 2,5 V), VBAT | ✅ |
| **GPS u-blox NEO-7M** | NMEA + UBX-TIM-TP (sawtooth), 1PPS do FPGA PIN33 | ✅ |
| **Displej 4,3" 800×480** (DSI → TC358762) + dotyk FT5x06 + ATTINY (napájení/podsvícení) | hlavní UI | ✅ |
| **Rotační encoder + tlačítko** (TIM1, PC13) | plnohodnotné ovládání vedle dotyku | ✅ |
| **Beeper** (PH9) | alarmy, boot melodie, POST diagnostika | ✅ |
| **SDRAM 32 MB**, **W25Q512JV 64 MB** (QSPI), **SD karta** (SDMMC1, 4 bit) | framebuffery a cache / trvalé nastavení a datalog / export | ✅ |
| **USB-C FUSB302 U11 + spínač VBUS U13** (rev. 2.1) | role podle CC (PC → zařízení, flash/klávesnice → zdroj VBUS), orientace, /FLT; `usbc` | 🟡 v1.2.0 (⬜ HW); host USB ⬜ etapa 3 |
| **Druhý čip SDRAM U3** (32 MB, SDNE1/SDCKE1 = PB6/PB5, 0xD0000000; rev. 2.1) | detekce při startu, při osazení MPU oblast 4 + úložiště podle `sdram_map.h` (v1.1.0) | ✅ (rev. 2.1; port rev. 2.0 🟡) |
| **Ethernet LAN8742A** (CM4) | web, SCPI TCP 5025, DHCP, mDNS | ✅ |
| **USB CDC** | konzole (příkazy, SCPI), screenshot | ✅ |
| **Vstupní modul** (relé, MCP4728 práh, ÷10, 200 MHz/1,1 GHz) | dvoukanálový vstup DC–200 MHz | ⬜ (schéma/zadání, nic neběží) |

## 2. Měření kmitočtu a času (FPGA + STM32)

| Funkce | Stav | Poznámka / kde |
|---|---|---|
| Reciproké čítání, dva kanály A/B | ✅ | FPGA `tdc.v`, parser v `fpga_freq.c` |
| Carry-chain TDC (jednotka T/16384 ≈ 0,61 ps) + regrese | ✅ | `docs/TDC_MATEMATIKA.md` |
| Hradlo 0,05 / 0,1 / **0,25** / 0,5 / 1 s | ✅ | footer GATE, `SENS:FREQ:GATE` |
| Hi-res kmitočet z dvojice hrany/hradlo (až 15 číslic) | ✅ | velké číslo, SCPI `MEAS:FREQ?` |
| FREQ ↔ PERIOD přepínač (s … ps) | ✅ | footer |
| Okno **FUNKCE MĚŘENÍ**: Frekvence A/B, Perioda A/B; od v0.45.0 i Interval A–B, Fáze A–B, Poměr A/B, Totalizace A, Šířka pulzu A, Střída A | 🟡 | B = FREQ/PERIOD + CHAN B (v0.28.0); rozšířené funkce ⬜ neověřeno na HW, limity v kap. 12.1 |
| Detekce ztráty signálu, auto‑restart, kontrola oken (samokontrola FPGA) | ✅ | `status` → FPGA SAMOKONTROLA |
| Kalibrace TDC (code density) po startu, po teplotě, po výpadku hodin | ✅ | UART `tdc`, `tdc cal` |
| Kalibrace TDC ze vstupního pinu (krok 1 STATUS #347): histogram ze signálu na vstupu místo ring oscilátoru, kontrola rovnoměrnosti fáze před sběrem i po něm | 🟡 v0.43.0 | UART `tdc cal [pin] [a\|b] [gen]`; potřebuje FPGA FW 0x0509 (CAPS bit24), ⬜ neověřeno na HW |
| Chyba časování jednoho kanálu proti koherentnímu generátoru Si5356 (přímka v indexu hran): surové události `fpga ev raw [od]` (v0.45.6), měření tabulky e(φ) 64 dílů `fpga lin cal [s]` / `fpga lin tab`, korekce `fpga lin on\|off` (v0.45.7, sama se nezapíná – obecně neplatí, STATUS #366) | 🟡 v0.45.7 | ověřeno na HW bez power-cyklu (t374–t376); `tdc cal pin ... mez <N>` v0.45.5 (L-0268) |
| Rozsah vstupu | ✅ | dnes do ~30 MHz bez děliče; 200 MHz/1,1 GHz ⬜ (vstupní modul) |
| Math Mx+B, NULL (relativní měření), limity PASS/FAIL + alarm | 🟡 | okno MATH/LIMITY |
| Odchylka ×N (jako ADRET 4110) | 🟡 | okno „Odchylka ×N" |
| ADRET: fáze normálu (graf fáze, Δf/f ± u, posuv fáze, rozchod za 24 h; okno τ 10 s … 1 h) | ⬜ v0.29.0 | okno „ADRET: FÁZE" (tlačítko FÁZE > v Odchylce ×N); fáze se **integruje z 1 s vzorků kmitočtu**, přímá razítka z FPGA (protokol v3, dělič N) ještě ne |
| Dvojkanál (A a B nad sebou) | 🟡 | okno „Dvojkanál" |
| Emulátor FPGA (`fpgasim`) vč. injektorů poruch | ✅ | UART `fpgasim` |

## 3. Statistika stability

| Funkce | Stav | Poznámka |
|---|---|---|
| Offset, σ(n−1), drift, trend až 60 dní | 🟡 | hlavní obrazovka + okna |
| Histogram: ring 3 600 vzorků (1 h), rozsah medián ± 4σ (σ z MAD), počítadlo „mimo“, odečet lineárního trendu (tlačítko DETREND/SUROVÝ) | ⬜ v0.29.0 | okno HISTOGRAM; displej, web má vlastní |
| Nejistota reference podle stavu smyčky (LOCK 0,01 ppb … volný chod 1 ppm) v hlavním čísle, okně ANALÝZA a na webu | ⬜ v0.29.0 | `mp_ref_ppb`; konstanty jsou odhad (kap. 12.8) |
| Spektrogram Δf — barevný pás odchylky v čase (displej: ring 720 s, plní se i za zavřeného okna; web: karta + detail) | 🟡 | v0.28.0; není to FFT spektrogram (kap. 12) |
| **Allan ADEV / MDEV / HDEV / TDEV** (overlapping), konfidenční pás z EDF, typ šumu | 🟡 | okno ALLAN, web |
| MTIE | ➖ jen odhad | potřebuje uloženou fázi |
| Podlaha čítače (kvantizace TDC, model σ znacky 105 ps) v grafu — přes celou časovou osu, kde opouští osu dole, značka | 🟡 | v0.28.0 (do v0.27.2 končila kolem 18 s, mez 1e-11) |
| **Akumulátory členů od resetu** (7 stage, τ do 9·10⁶ s, 63 bodů) | 🟡 | v0.23.0–v0.24.0 (`adev_acc_update`) |
| Brána podle ustálení reference, zlom na mezeře | 🟡 | `meas gate on|off` |
| Pohledy **VSE / OKNO (~600 členů) / RAW** | 🟡 | tlačítko v okně ALLAN |
| **Filtr izolovaných odlehlých vzorků** (Hampel 31, 7 MAD) + surová pyramida, počet vyřazených | 🟡 | v0.27.0, `meas outlier on|off`, `status full` |
| Rekonstrukce dlouhých τ z datalogu po resetu | 🟡 | poslední souvislý úsek, jen po warm resetu |
| `allan log`: overlapping s krokem 1 s nad `.measlog` (τ do 1000 s) | 🟡 | UART, ~0,3 s |
| Fázový šum ℒ(f) (Welch FFT, 0,016–0,5 Hz) | 🟡 | okno ANALÝZA |
| Rozpočet nejistoty (k = 2), počet platných číslic, tempco Vc↔T | 🟡 | okno ANALÝZA |
| Filtr zobrazené hodnoty (průměr 8 / medián 9) | 🟡 | jen zobrazení, ne statistika |

## 4. Smyčka GPSDO (disciplinace OCXO)

| Funkce | Stav | Poznámka |
|---|---|---|
| FPGA měří čas hrany 1PPS v taktech 100 MHz | ✅ | FW 0x0424, `pps_ts` |
| FLL (měří K z kroků nad šumem oken) → PLL 2. řádu (τ 1000 s) | ✅ | LOCK po ~290 s, `gpsdo` |
| Stavy OFF / WAIT / FLL / LOCK / HOLD s důvodem | ✅ | `status`, okno GPSDO TIE |
| Oprava sawtooth (UBX‑TIM‑TP, automatická volba znaménka) | ✅ | |
| Dither DAC 1. řádu, výchozí **100 Hz** (`DacTask`), 2–200 Hz | 🟡 | `dac dither`, krátce ověřeno v0.22.0 |
| Uložení kódu DAC a jeho obnova po startu | ✅ | |
| Doporučení τ smyčky (`tau min.` — dolní mez) | 🟡 | `gpsdo_tau_advise` |
| Pasivní fázový monitor ve stavu OFF | 🟡 | v0.22.0, STATUS #319 (zkontrolovat, zda ponechat) |
| Selftest smyčky (`gpsdo test`, 3 strmosti, špatné znaménko) | ✅ | PASS po v0.21.1 |
| Holdover s fyzikálním odhadem | ⬜ | zatím jen amber „H" a ilustrativní kužel (displej i web od v0.28.0, šířka podle stavu, ne změřená) |

## 5. GPS a čas

| Funkce | Stav |
|---|---|
| NMEA parser, multi‑konstelace (GPS/GLONASS/Galileo/BeiDou) v GSV, sky plot a bargraf C/N0 | ✅ |
| RTC z LSE 32,768 kHz, synchronizace z GPS (první fix + 10 min), disciplinace LSE podle GPS | ✅ |
| Časová zóna: ruční posun nebo AUTO CET/CEST | ✅ |
| Maidenhead lokátor, self‑survey (průměr polohy), okno KVALITA GPS (displej z datalogu; web z živého okna relace, karta + detail od v0.28.0) | 🟡 |
| UBX‑CFG‑GNSS / TMODE2 (GLONASS, survey‑in) | 🟡 best‑effort, NEO‑7M může odmítnout |
| Nastavení GPS: délka a rychlostní faktor antenního koaxu → zpoždění 1PPS (`UBX‑CFG‑TP5 antCableDelay`), okno NASTAVENÍ → GPS | ⬜ v0.29.0 |

## 6. Záznam dat a export

| Funkce | Stav | Poznámka |
|---|---|---|
| **Datalog** ve W25Q (32 B / 10 s, ~80 dní, přežije reset) vč. kódu DAC | ✅ | okno Datalog, `datalog` |
| **SDRAM log** `.measlog` (surová měření, ~18 h, epochy; s U3 16 MB ~36 h) | ✅ | `sdramlog`, web `/api/raw` |
| **Kruh segmentů v3** (každý záznam 25 ms, oba kanály, 16 MB v U3, ~1,8 h) | 🟡 v1.1.0 (emulátor ✅, FPGA ⬜) | `seglog [dump N]` |
| **Historie GPSDO po 1 s** (chyba periody, kód DAC, stav; 4 MB, ~3 dny; jen s U3) | 🟡 v1.1.0 (emulátor ✅, FPGA ⬜) | `shist [dump N]` |
| **Kopie hlubokého RAW** (až 699 050 značek, 4 MB; jen s U3) | 🟡 v1.1.0 (⬜ HW) | `fpga raw a\|b deep N`, `rawbuf [dump N]` |
| Export CSV na SD (`GPSDOnnn.CSV`, celý log ~3 s; průběžné zrcadlo `GPSDOLOG.CSV`, zápis 1× za hodinu kvůli životnosti karty, hned `datalog mirror sync` nebo ODPOJIT; rotace při změně formátu) | ✅ v1.5.33 | okno SD KARTA |
| **Kronika** (hodinové průměry na ~15 let: kód DAC, teploty, Vc, baterie, chyby; odhad stárnutí OCXO s nejistotou; po startu doplní mezery z datalogu) | 🟡 v1.5.34 | `kronika [n\|csv\|sd]`, GRAFY 30 dní / 1 rok / 10 let |
| **Deník kalibrací** (stará a nová hodnota, čas, teploty, firmware; zapisuje se sám) | 🟡 v1.5.34 | AUTOKALIBRACE > DENÍK, `denik [n\|csv\|sd]`, kalibrační list na webu |
| **Záloha na SD** (`ZALOHA.BIN`: kalibrace, nastavení bez hesel, sestavy, učení holdoveru, deník, kronika; sama po změně kalibrace a po 30 dnech) | 🟡 v1.5.34 | okno DENÍK, `zaloha [ted\|obnov ano]`, PC `tools/zaloha_info.py` |
| PC logger `tools/gpsdo_log.ps1` (CSV + stab.jsonl + události), `raw_fetch.py` | ✅ | `analyze_gpsdo_log.py`, `cov312.py` |
| Screenshot (BMP na SD / přes CDC) | ✅ | `screenshot sd` |
| Trvalé nastavení (CONFIG store + BKP, sestavy 8 slotů) | ✅ | |

## 7. Rozhraní

| Rozhraní | Co umí | Stav |
|---|---|---|
| **UART / USB CDC** | desítky příkazů (`status`, `stats`, `selftest`, `gpsdo`, `dac`, `tdc`, `membench`, `meas …`, `allan log` …), `help` | ✅ |
| **SCPI** (USB + TCP 5025) | `*IDN?`, `MEAS:`, `SENS:FREQ:GATE/CHAN`, `INIT/ABOR/READ?`, `CALC:` (Math, limity, `CALC:AVER:CLE`), `SYST:`, `STAT:` | ✅ (`INPut[n]:` jen `-241 Hardware missing`) |
| **Web** (HTTP 80, SPA, SSE push) | živé hodnoty, grafy (teploty, Vc/DAC, GPSDO TIE), Allan z firmwaru, GPS sky plot, historie z datalogu (až 30 dní, od v1.5.33 s úplnou obálkou min/max), ovládání (Basic Auth + `web_ctrl_en`) | ✅ |
| Web API | `/api/state`, `/api/stream`, `/api/stab`, `/api/log`, `/api/errlog`, `/api/sats`, `/api/fpga`, `/api/raw`, `POST /api/scpi` | ✅ |
| mDNS `gpsdo.local`, DHCP | ✅ (statická IP se ukládá, ale 🟡 neuplatňuje — vždy DHCP) |

## 8. Uživatelské rozhraní (displej)

| Funkce | Stav |
|---|---|
| Hlavní obrazovka (hybridní/klasické rozložení): velké číslo (až 15 číslic), Allan náhled, statistiky, mini trend, RF bargraf | ✅ |
| Pilulky hlavičky: **stav smyčky GPSDO** (LOCK / FLL / HOLD s dobou v režimu / WAIT, ze `gpsdo_get`) a **CAL = stav kalibrace TDC** (OK / běží, chybí nebo teplota FPGA posunutá o ≥ 3 °C / selhání / bez FPGA) — do v0.45.31 konstanta „HOLD 2h 14m“ a pevné CAL (revize UI U01, U28) | 🟡 v0.45.32 (ověřeno po flashi, ⬜ po power-cyklu) |
| ~50 oken: MENU, Měření, Nástroje, Nastavení, GPS, System Health, Senzory, Grafy, Přehled kanálů, Allan/Histogram/Spektr, Analýza, GPSDO TIE, Datalog, Kvalita GPS, SD karta, Paměť, Selftest, Chyby, Čas, Síť, Alarmy, Sestavy … (seznam `s_view` v `docs/HW_REFERENCE.md`) | ✅/🟡 |
| Dvě úplné ovládací cesty: **dotyk i encoder** (fokus, registr tlačítek) | ✅ |
| 5 barevných schémat, jas + auto‑dim, animace a grafické efekty (přepínatelné) | ✅ |
| Jazyk ČESKY/ENGLISH | ➖ jen infrastruktura (texty zatím česky) |
| Boot splash + selftest, banner „DOTYK NEDOSTUPNY" při mrtvé I2C4 | ✅ |

## 9. Spolehlivost a diagnostika

| Funkce | Stav |
|---|---|
| IWDG s heartbeaty UiTask/FpgaTask, příčina resetu + crash black‑box (`stall:UiTask` …) | ✅ |
| Flight recorder (60 s před poruchou → W25Q), trvalý errlog (W25Q) | ✅ |
| `selftest` (16 čistě logických testů vč. SCPI, IPC, FFT, Allan, smyčky), běží i při bootu | ✅ |
| `status` / `stats` / `sensors` / `scanner` / `membench` / `fbdiff` / `bgcheck` | ✅ |
| Prahový monitor (VBAT, teplota OCXO, σy@1 s) s hysterezí + alarmy (ztráta signálu/GPS, limit FAIL) | ✅ (σy@1 s 🟡 výchozí vypnuto) |
| Obnova I2C1 (sběrnice senzorů), ochrana GPIO sdílených mezi jádry (`GPIO HLIDAC`) | ✅ |
| Detekce nesouladu IPC bank (`cm4_ipc_version`) | ✅ |
| Kanárek v ITCM: zápisy přes nulový ukazatel (`ITCM KANAREK` ve `status`, errlog druh ITCM, `itcm test`; v0.45.54) | 🟡 ověřeno po flashi, ne po power‑cyklu |
| Sítové služby CM4: telnet konzole, NTP server, InfluxDB (UDP), syslog, MQTT + Home Assistant, statická IP, LXI/mDNS DNS-SD (`net ...`, v0.45.55) | 🟡 ověřeno po flashi (bez telnetu), ne po power‑cyklu |
| Okno SÍŤOVÉ SLUŽBY na displeji (Síť > SLUŽBY: rozbalovací seznam, u každé služby ZAP/VYP + živý stav, pod rozbalenou její menu IP/port/perioda/korekce NTP; v1.5.7, dřív v0.45.56) | ⬜ neověřeno na HW (přestavba okna) |
| Diagnostika kabelu a sítě (HW 2.1): UART `net tdr` (TDR obou párů, v1.3.0), karta SÍŤ řádek Kabel (délka z útlumu při 100 Mbit, bez linky automatický TDR, v1.4.0/v1.4.1), okno SÍŤ > DIAGNOSTIKA (chyby příjmu, výpadky, protějšek + ANER, polarita, brána + ping, DHCP, TEST KABELU; v1.5.0; od v1.5.5 i čítače MAC (přetečení RX FIFO, runt/jabber/délka, pauzy), strap PHY a ENERGYON) | 🟡 okno i TEST KABELU ověřeny na displeji (2026-12-20, v1.5.2; TDR na 3 m kabelu neprůkazný), ne po power‑cyklu |
| PHY se po resetu STM vrátí do autonegociace, i když předtím byl vynucený 10/100 Mbit (v1.5.2) | 🟡 ověřeno po resetu (ne power‑cyklus) |
| UART `sdram full` (plný test volných 12 MB U2: `0xC0C00000` 4 MB + `0xC1800000` 8 MB, vzory adresa/negace/hash/5A, výpis podtečení LTDC; v1.5.6) | ⬜ neověřeno na HW |
| UART `sdram banks` (test 4 bank U2 + 4 bank U3; obsazené oblasti uloží a vrátí, zápisy do U3 pozastaví; v1.5.1) | 🟡 ověřeno po flashi, ne po power‑cyklu |
| `datalog verify` rozlišuje starý vzor `qspispeed`; `qspispeed` píše jen do W25Q_BENCH (v1.3.1) | 🟡 ověřeno po flashi |
| Černá skříňka CM4 (2 kruhy po 192 vzorcích, přežije reset; web `/api/bb`, export CSV `/api/export.csv`) | 🟡 ověřeno po flashi, ne po power‑cyklu |
| Boot POST diagnostika (LED + pípání, ≥ 15 bliknutí = hodiny) | ✅ |
| Autokalibrace/self‑check napájení (verifikace, nic nezapisuje) | 🟡 |

## 10. Nástroje a build

| Nástroj | Účel |
|---|---|
| `./scripts/build.sh Release CM7|CM4|BOTH` | překlad bez IDE (kontroly modelu IDE a nesouladu IPC) |
| `python tools/audit.py` | statická analýza 92 souborů (GCC 14.3), baseline 92 OK / 0 / 2 |
| `python tools/spa/check.py --build` | povinný řetězec po editaci webu (extrakce, DOM, JSON kontrakt, JS testy, `nm`) |
| `tools/uartq.ps1`, `uartlog.ps1`, `i2c4watch.ps1`, `cold_start_log.ps1` | UART dotazy a logování |
| `tools/gpsdo_log.ps1`, `analyze_gpsdo_log.py`, `cov312.py`, `raw_fetch.py` | dlouhé běhy a analýza |
| FPGA modul: `fpga_release.py`, `fpga_load_test.py` | vydávání a ověření bitstreamu |

## 10b. Funkce z 2026-12-24 (⬜ po power-cyklu neověřeno; podrobně `SUPER_FUNKCE.md`)

| Funkce | Stav |
|---|---|
| Křížová kovariance A×B (ALLAN, `xcov`) | 🟡 na desce měří |
| Strážce GPS (`guard`, HOLD při nedůvěře) | 🟡 běží, proti rušení nezkoušen |
| Razítka událostí v UTC (`fpga ev utc`) | 🟡 na desce; opravy zpoždění se zadávají v okně, zatím nezměřené |
| Samoučící holdover (`holdover`) | 🟡 sbírá data, model po 48 h v LOCK |
| Kalibrační list (web) | 🟡 na desce zkoušen 40 s |
| Analyzátor modulace (`mod`, web) | 🟡 bez skutečného FM zdroje |
| Porovnání hodin (`tools/clock_compare.py`) | 🟡 jen umělá data |
| Doppler z nahrávky (`tools/doppler_wav.py`) | 🟡 jen umělá data |
| Stroj času (`stroj`, okno z trendu; skoky fáze a kmitočtu, výpadky, viník) | 🟡 na desce zkoušen s generátorem |
| Viklotest (okno ze Stroje času, pípnutí při poruše signálu) | 🟡 na desce zkoušen s generátorem, pípání poslechem ne |
| Vyšetřovatel vlivů (Měření → Laboratoř, `vliv`; posun fáze A/B vlivem jedné změny) | 🟡 na desce zkoušen (bez pípání) |

## 11. Co zatím NEUMÍ / otevřené

- **Vstupní modul** (relé, nastavitelný práh a hystereze, ÷10, rozsah DC–200 MHz / 1,1 GHz) — hardware se teprve staví, firmware vrací `-241`.
- **Fyzikální holdover** a odhad stárnutí OCXO (potřebuje dny provozu; STATUS #303, #311).
- **Absolutní fáze vůči UTC** — fáze smyčky je relativní; zpoždění antenního kabelu se od v0.29.0 posílá do přijímače (okno NASTAVENÍ GPS), ale smyčka sama ho nezná (drží libovolnou startovní fázi).
- **Statická IP** (ukládá se, neuplatňuje), **jazyk ENGLISH**, **protokol v2 + SPI DMA** (souvislý proud měření).
- **Allan pro τ > 1000 s s krokem 1 s** (jen pyramida), **MTIE přesně**.
- Ověření na HW čeká: dither 100 Hz dlouhodobě, A2/V1–V9 + filtr odlehlých (v0.23.0–v0.27.0), DTCM, fázový monitor v OFF.

## 12. Měřicí funkce a grafy — limity, vylepšení, optimalizace (2026-10-18, v0.28.0)

> Všechno níže vychází ze čtení zdrojů, ne z měření na desce (deska se při tomto průchodu nepoužívala). Co je číslo z kódu,
> má odkaz; co je odhad, je označeno **HYPOTÉZA**. Úkoly jsou ve `../STATUS.md` #323.

### 12.1 Okno FUNKCE MĚŘENÍ — co je odemčené a proč zbytek ne

| Funkce | Stav | Limit / co chybí | Vylepšení |
|---|---|---|---|
| Frekvence A, Perioda A | ✅ | hodnota na velkém čísle je vždy jeden kanál; perioda je 1/f (kap. 12.2) | přesnější perioda (12.2) |
| **Frekvence B, Perioda B** | 🟡 od v0.28.0 | je to totéž co FREQ/PERIOD + tlačítko CHAN B: FPGA vybraný kanál dá do primárního slotu, **jen A má regresní blok** (`rg_*`; u 10 MHz z GPSDO regrese stejně nic nepřidá, TDC_MATEMATIKA); přepnutí kanálu **nenuluje Allan** (kanály mají jinou podlahu, po přepnutí RESET ALLAN) | po přepnutí kanálu zlom pyramidy (jako při změně signálu), nebo oddělená pyramida B |
| Poměr A/B | 🟡 v0.45.0 (⬜ HW) | f_A/f_B z hi‑res dvojic obou kanálů jednoho rámce, až 12 desetin; nejistota = podlahy obou kanálů (`mp_res_floor_rel`, jedno okno) | průměr přes víc oken |
| Časový interval A–B, Fáze A–B | 🟡 v0.45.23 (⬜ HW) | párování hran A→B (FW 0x0501, `FPGA_EVP_AB`): první časovaná hrana A segmentu → první hrana B po ní, ~1 interval na segment 25 ms; zobrazen průměr intervalů jednoho hradla (nejvýš 64), nejistota σ/√n, nejméně √2·σ značky/√n. **v0.45.23: stop ze souhrnu B se dopočte z periody (interpolace, předělička P) — dřív se starty s P 16 zahazovaly všechny.** Fáze = interval · f_A · 360° (mod 360). **Zpoždění mezi kanály se neodečítá automaticky**: kalibrace B = pin A pro dva různé piny neplatí, slouží NULA A–B (`fpga ab zero`, tlačítko v okně UDÁLOSTI, oba vstupy na tentýž signál; od v0.45.25 = průměr znaménkové vzdálenosti k nejbližší hraně B, přijme se jen při σ ≤ 1 ns a n ≥ 100, F-0297). **v0.45.31 (#395, ✅ deska t395 po flashi, ⬜ po power-cyklu): stop = první hrana B po (start + NULA − 1 ns)** — souběh hran A a B dává spojitý výsledek kolem 0 (i záporný), NULA se zápornou hodnotou dává po odečtu 0, ne periodu; interval v (perioda − 1 ns, perioda) se ukáže jako (−1 ns, 0), zahazuje se až u této hrany okna | odečet kabelů při měření TI |
| Totalizace A | 🟡 v0.45.0 (⬜ HW) | hrany A od výběru funkce z absolutního indexu X0 záznamů segmentů × předdělička — mezery v příjmu hrany neztrácí; skok X0 (restart FPGA, změna předděličky) = navázání bez přičtení (`přerušení N`) | tlačítko nulování, totalizace B |
| Okna **UDÁLOSTI** a **SPOJITÉ** (MĚŘENÍ, s_view 55 / 56) | 🟡 v0.45.23 (⬜ HW) | UDÁLOSTI: interval A–B / šířka pulzu / kalibrace zpoždění, statistika od vynulování, korekce, tlačítka REŽIM · VYNUL. · NULA / KALIBROVAT; SPOJITÉ: totalizace A bez mrtvé doby (absolutní index hran), hran/s, záznamy a mezery příjmu, SDRAM log | totalizace B (FPGA vyžaduje změnu protokolu), RAW záznam hran |
| Okno **AUTOKALIBRACE** (MĚŘENÍ, s_view 57) | 🟡 v0.45.26 (⬜ HW) | na jednom místě: samokontrola VREF+ / +3V3 / +5V / VBAT živě s verdiktem (AUTO-CAL), SPUSTIT = AUTO-CAL + kalibrace TDC obou kanálů z ring oscilátoru (jako `tdc cal`, měření stojí ~1 s), stav TDC A/B, rezerva řetězu a stáří kalibrace, uložené zpoždění B–A a nula A–B; tlačítko PRŮVODCE > otevře **průvodce kalibrací** (s_view 58, v0.45.27): 1) TDC z ring oscilátoru, 2) zpoždění B–A (signál na A, ~200 vzorků), 3) nula A–B (tentýž signál na A i B, 400 startů, uloží se jen při σ ≤ 1 ns), 4) shrnutí; START / PŘESKOČIT / PŘEDCH., hodnoty platí do restartu | kalibrace TDC ze vstupního pinu s generátorem (`tdc cal pin gen`), napěťové kalibrace (Nastavení → KALIBRACE) |
| Šířka pulzu A, Střída A | 🟡 v0.45.23 (⬜ HW) | párování A → A invertované na vstupu B (`FPGA_EVP_PW`, SET_CONFIG 0x09 = 3): **kanál B mezitím neměří svůj vstup**; střída = šířka · f_A · 100 %. **v0.45.23: od šířky se odečítá uložené zpoždění B–A z kalibrace (`fpga pw cal` / okno UDÁLOSTI, ~−1,0 ns, σ 43–96 ps; stejné cesty, přežije přepnutí párování, platí do restartu)** | uložení kalibrace do flash |
| Šířka pulzu B, Střída B | ⬜ | FPGA umí na vstup B přivést jen invertovaný pin A, ne naopak | RTL (zdroj A = pin B) |

### 12.2 Perioda — jak se počítá a proč by šla přesněji

> **Od v0.29.0:** počet nejistých číslic periody se odvozuje z rozlišení (`period_uncertain_frac`: rozlišení mapy `meas_u_rel` ⊕ kvantizace kmitočtu v LSB), ne z pevných 2 — při 10 MHz už nejsou 2 platné desetiny schované, při f < 100 Hz číslice drží hranici LSB kmitočtu. `T = gate_ps/edges` (vyšší přesnost pod 100 Hz) zůstává TODO.

- **Dnes:** `disp_update()` (screen_main.c) vezme hi-res kmitočet `s_freq_n` (LSB = 10⁻⁷ Hz, 7 desetin), udělá z něj `double` a `T = 1/f`, zaokrouhlí na **nejvýš 7 desetin zvolené jednotky** (s … ps) a poslední **2 číslice vždy vyšedí** (pevně, `num_layout(…, 2)`; u kmitočtu se jejich počet odvozuje z rozlišení hradla).
- **Limit 1 — nízké kmitočty.** Rozlišení je dané LSB kmitočtu: relativně `10⁻⁷ Hz / f`. Při 1 Hz je to 10⁻⁷, zatímco měření samo (σ značky 105 ps, okno ≥ 1 s) dává `√2·105 ps / 1 s ≈ 1,5·10⁻¹⁰` — perioda ztrácí **zhruba tři řády** (7 místo ~10 platných číslic). Od ~100 Hz výš se to schová do šumu (u 10 MHz a hradla 0,25 s je rozlišení 5,9·10⁻¹⁰ a perioda 100,0000000 ns má 10 číslic).
- **Limit 2 — pevný strop 7 desetin** jednotky: u 1 s je to 100 ns, ač měření nese ~150 ps.
- **Vylepšení:** počítat `T = gate_ps / edges` přímo (celočíselné dělení ve fixním bodu, stejně jako `fpga_freq_scaled`), počet desetin odvodit z `u_res` (jako `freq_uncertain_frac`) a ne z pevných 7; počet nejistých číslic taky z `u_res`. **Riziko:** zasahuje formátovač velkého čísla (`num_build_for`, `num_layout`, `NUM_SEG_MAX`); bez desky ověřit nejde → nedělat naslepo.

### 12.3 Histogram — z kolika vzorků a je to dobře?

> **Od v0.29.0 je vylepšení z tohoto oddílu provedeno** (ring 3 600 vzorků, rozsah medián ± 4σ_MAD, počítadlo mimo rozsah, odečet trendu, kvickselekt místo třídění; 40 binů). Popis „dnes“ níže platí pro v0.28.0 a dřív. Web má dál vlastní histogram nad `H.f`.

- **Dnes:** z plochého kruhu `s_y[]` = **posledních 120 vzorků po 1 s (2 minuty)**, kdykoli `STAT_N` = 120 (sdílí ho trend 60 s, offset, drift, σy@1 s). 24 binů v rozsahu min…max, tedy ~5 vzorků na bin; **střední hodnota, medián i směrodatná odchylka jsou spočtené správně** (od v0.28.0 s n−1; do v0.27.2 s n).
- **Co je slabé:** 2 minuty je krátké na ocasy (nad 2σ čekáš ~5 vzorků, nad 3σ pod jedním) a rozsah min…max ho táhne jediný odlehlý vzorek (zbytek se slije do pár binů); Gaussova křivka se proto dá „dobře“ nakreslit i na data, která Gaussova nejsou. Histogram také **nezná filtr odlehlých** ani **bránu reference** (plní se z `stats_push` stejně jako vše).
- **Vylepšení:** samostatný ring 1 800 – 3 600 vzorků (30–60 min) jako `float` relativně k referenci (7–14 kB, DTCM ještě zbývá ~26 kB); počet binů ≈ √n nebo Freedman–Diaconis; rozsah ±4σ s počítadly „pod/nad“; odečíst lineární trend okna (drift OCXO jinak rozšíří rozdělení); ukázat N a šířku binu. Web má vlastní okno (`win`) a vlastní histogram nad `H.f`.

### 12.4 Podlaha čítače v Allanu

- **Proč končila na ~10–18 s:** v `allan_plot_curve` (displej) i v `drawStab` (web) byla mez „podlaha nejde pod 1e‑11“ (commit `16e7a5e`, zavedeno proto, aby se osa neroztáhla dolů k podlaze). Model `ADEV = √12·σ_značky /(2τ) ≈ 1,8·10⁻¹⁰/τ` překročí 10⁻¹¹ při τ ≈ 18 s. Mez byla moje volba, ne fyzika.
- **Dnes (v0.28.0):** čára se kreslí **přes celou osu τ, dokud je v rozsahu osy**; osu dál řídí jen křivka (požadavek z 2026‑10‑07). Kde podlaha osu opustí dole, je na dolní hraně **trojúhelníková značka** (displej) / zpráva „od τ … leží pod osou“ (web). Víc ukázat nejde, aniž by se osa stáhla k podlaze: u τ = 10⁵ s je podlaha ~10⁻¹⁵ a křivka ~10⁻¹².
- **Limity modelu:** σ značky **105 ps** je jedna konstanta (`MP_TDC_PS`) pro oba kanály a pro signál asynchronní k referenci; u koherentního signálu (GPSDO 10 MHz vs. hodiny 100 MHz z téhož OCXO řetězce) kvantizace není náhodná a křivka může ležet i pod čarou. **HYPOTÉZA:** kanál B bez regrese má šum o něco vyšší.
- **Vylepšení — měřit místo modelovat:** oba kanály dostávají tentýž signál z externího GPSDO, každý přes vlastní budič 7404 → ADEV rozdílu `(f_A − f_B)/f` je přímo **podlaha dvou kanálů vč. budičů** (společný šum zdroje se odečte). Data jsou v rámci už dnes. Nová křivka „A−B“ do Allanu by podlahu ověřila a vyměnila odhad `105 ps` za změřenou hodnotu.

### 12.5 Spektrogram

- **Web:** karta měla v náhledu **prázdný pás**: `drawSpec` skládal `<rect … height=100/>` s nekvótovaným atributem, a `/` je v HTML parseru součást hodnoty (`height="100/"`) → obdélník nulové výšky (detail používal `setAttribute`, proto fungoval). Stejná chyba byla u sloupců histogramu. Opraveno ve v0.28.0 (`/>` s mezerou). **Jak poznat podobné chyby:** v `innerHTML` nikdy `…=hodnota/>` bez mezery. Vizuálně neověřeno (Chrome rozšíření nebylo připojeno).
- **Displej:** kreslil jen za otevřeného okna (sloupec 2×/s, pevná škála ±0,4 Hz — u GPSDO plochá modrá). Od v0.28.0 historii drží `screen_main` (720 vzorků po 1 s = 12 min, DTCM, plní se vždy) a okno ji při otevření **překreslí**; škála je ±3σ okna a ukázaná v popisku.
- **Limity:** je to **barevný pás odchylky v čase**, ne spektrogram (kmitočet × čas); 12 min je málo na teplotní cykly. **Vylepšení:** druhý ring po 10 s (2 h) nebo decimace; skutečný spektrogram = krátkodobé FFT (`phase_noise.c` už FFT umí) → osa y = offset kmitočet, což ukáže periodicity (klimatizace) zřetelněji.
- **Data máme?** Ano: každé 1 s (`stats_push`) je vzorek průměru 4 měření; displej i web mají vlastní řadu (web ~4/s z SSE).

### 12.6 Kvalita GPS a Holdover

- **Kvalita GPS na webu nešla zvětšit** — karta neměla `data-z`. Od v0.28.0 detail (družice vlevo, HDOP vpravo, každý se svou osou). **Limit:** web kreslí jen **živé okno relace**; `/api/log` pole `sats`/`hdop10` neposílá (bod = `[t, f, ocxo, deska, vc, vbat, flags, lo, hi]`). **Vylepšení:** přidat `sats`/`hdop` do bodu (`ipc_log_rec_t`, `HTTPD_LOG_PT_MAX` — `_Static_assert` rozpočtu to zastaví), pak by web měl totéž, co displej (dny).
- **Holdover na webu neměl kužel.** Od v0.28.0 ho má (zrcadlo `holdover_cone_draw`: šířka podle stavu, v holdoveru roste s dobou). **Je ilustrativní:** šířka není změřená. **Vylepšení (STATUS #303/#311):** kvantitativní kužel z `x(t) = x₀ + y₀·t + ½·D·t² ± σy(t)·t`, kde `D` je stárnutí z kódu DAC v čase a `σy` z pyramidy; údaj „±X ns za 1 h“.

### 12.8 Přesnost a poslední platná číslice (v0.29.0)

- **Co určuje počet platných číslic hlavního čísla:** relativní nejistota jednoho měření `u = √( max(σy@1 s, √2·σ_značky/hradlo)² + u_ref² )` (`meas_u_rel`), číslice s místní hodnotou pod `u·f` jsou nejisté. Stejný `u` platí pro periodu (relativně `u_T/T = u_f/f`) a pro okno ANALÝZA / web (kvadraticky `rozlišení ⊕ stabilita ⊕ reference`, rozšířená U při k=2).
- **Reference podle stavu smyčky** (`mp_ref_ppb`, `meas_present.h`; dřív konstanta 1 ppb pořád):

| Stav | u_ref [ppb] | Základ |
|---|---|---|
| LOCK, zamčeno | **změřeno** (ADEV fáze OCXO–GPS @ ≤ 1000 s z historie smyčky; v 10h běhu 0,011); náhrada 0,01 | 10h běh 2026‑10‑17/18: offset vůči nezávislému GPSDO 3·10⁻¹³ ± 2,3·10⁻¹² |
| LOCK, nedoladěno (< 60 s) | 0,1 | odhad |
| HOLD | **změřeno při vstupu**: u0 = ADEV fáze, drift = sklon kódu DAC za ≤ 2 h LOCK × K; u = √(u0² + (drift·t)²), max 24 h; náhrada 0,05 + 0,03/h | drift z DAC kódu (v 10h běhu 26 ppt/h, ale s tepelným dozvukem po power‑cyklu); **teplotu nezahrnuje**; skutečný holdover ověří test s odpojenou anténou proti externímu GPSDO (viz níže) |
| FLL | **změřeno**: √(y² + σ²okna), y = odchylka posledního dokončeného okna proti GPS (před krokem DAC), σ = √2·2,9 ns/okno; bez dokončeného okna 1000 | smyčka sama měří OCXO proti GPS; po kroku DAC je zbytek menší, takže je to horní mez |
| OFF / WAIT | 1000 | volný chod OCXO, změřeno −0,84 ppm (neměří se: bez smyčky chybí odhad y) |
| WAIT + externí reference | 1 | kvalita cizí reference neznámá |

- **Jak ověřit HOLD skutečným měřením:** odpojit GPS anténu na ~2 h (smyčka přejde do HOLD, kód DAC drží) a čítačem proti externímu GPSDO sledovat odchylku (ADEV externího zdroje je na 1000 s ≲ 5·10⁻¹¹, takže hodinové průměry rozliší 0,03 ppb/h); porovnat s předpovědí `ref_ppb` v okně ANALÝZA (model `√(u0² + (drift·t)²)`) — tím se HOLD z modelu změní na změřenou křivku (STATUS #303/#311).
- **Důsledek:** za zamčené smyčky se nic nemění (rozlišení hradla je řádově větší než 0,01 ppb), bez zamčení hlavní číslo správně zkrátí podtržení (volný chod: ~7 platných číslic místo dřívějších ~9–10).
- **Co se NEMĚNÍ a zůstává TODO:** model podlahy `105 ps` je dál odhad — změřená podlaha A−B (kap. 12.4) by ji nahradila; periodu počítat `T = gate_ps/edges` pod 100 Hz.

### 12.7 Optimalizace

- `wf_repaint()` (spektrogram) kreslí až 720 sloupců samostatně; při změně škály o > 30 % to stojí řádově milisekundy v UiTasku (limit 10 ms) — **HYPOTÉZA**, neměřeno. Úprava: kreslit po pásech, nebo držet barevný bitmap (720×1 px řádek) a jen blitovat.
- Pyramidy a nové kruhy jsou v DTCM (od v0.29.0 `s_hy` histogramu 14,1 kB; celkem **51,1 kB z 64 kB**, volných 12,9 kB). Tabulka všech funkcí a oblastí: `docs/PAMET_FUNKCI.md` (generuje `tools/mem_report.py`).
- Všechny nové věci jsou **neověřené na HW**.

Podrobný seznam úkolů a jejich stavu: `../STATUS.md`. Stav ověření po verzích: `docs/AUDIT_STATUS.md`.
