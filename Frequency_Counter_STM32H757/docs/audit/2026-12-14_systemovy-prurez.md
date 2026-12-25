# Audit: systémový průřez celým firmwarem  (2026-12-14)

- **Commit:** `5c3354c` (v0.45.53; CM7 v0.45.53, CM4 obraz v0.45.30 — viz F-0337), FPGA FW 0x050D CAPS 0x7E32
- **Jádro / doména:** CM7 (všechny úlohy FreeRTOS) + hranice CM7↔CM4 (IPC, SCPI)
- **Zadání:** `/audit-modul` bez jména modulu; uživatel upřesnil „celkově SW od počátku věku" a zvolil
  **systémový průřez** = třídy vad, které nežijí v jednom modulu.
- **Projité sekce checklistu:** C (DMA buffery × cache × umístění), D (souběh, priority IRQ, watchdog),
  E (čekací smyčky, ošetření chyb, záznam poruch), B (konzistence CM7/CM4 na úrovni verzí a IPC)
- **Neprojité (a proč):** A (hodiny/napájení — samostatný audit 2026-09-09, beze změny), F (Flash/option byty),
  G jednotlivě po periferiích (pokryto modulovými audity), H (errata — beze změny revize křemíku)
- **Metoda:** statické čtení cílených míst + **měření na běžící desce přes UART** (`version`, `status`, `stats`,
  `datalog scan`, `flightrec`, `errlog`, `fbdiff`, `selftest`, `scpi *IDN?`) a přes LAN (`*IDN?` na 5025).
  Žádný halt sondou. Jediný zásah do stavu přístroje: `screen main` (přepnutí na hlavní obrazovku kvůli měření LTDC).

## Souhrn

Osm průřezových tříd (nekonečná čekání v hlídaných úlohách, 64bit sdílené globály, priority IRQ, neohraničené
smyčky, DMA × cache, blokující práce v bootu, konzistence bank, dokumentace) — **šest z nich je v pořádku**,
mnohé díky dřívějším opravám (seqlock měření, kritické sekce survey, neblokující CDC konzole, ohraničené čekání SD).
Nálezy jsou čtyři, žádný S1/S2: **F-0335 [S3]** zotavený stall watchdogu nezanechá jméno úlohy ani čas — a na desce
jich je **5 za 33 min** běhu v0.45.53 s nezjištěnou příčinou; **F-0336 [S3]** nové opakované čtení v bootovacím skenu
datalogu (v0.45.53) nemá strop a běží před první obnovou IWDG; **F-0337 [S4]** přístroj se přes USB a přes LAN
identifikuje dvěma různými verzemi; **F-0338 [S4]** autoritativní dokumenty popisují na šesti místech jiný stav než kód.
Statická analýza: `tools/audit.py` 103 OK / 0 / 2 (baseline).
**Verdikt: funkční** (nic z nálezů dnes měření nekazí); F-0335 a F-0336 jsou latentní cesty k resetu.

---

### F-0335 [S3] Zotavený stall watchdogu nezanechá jméno úlohy ani čas — 5 téměř-resetů za 33 min je nedohledatelných

- **Místo:** `CM7/Core/Src/watchdog.c:145-152` (`watchdog_supervise()`, větev zotavení), komentář `:142-144`
- **Popis:** Když heartbeat UiTask nebo FpgaTask přestárne nad 2,5 s, `stall_blackbox()` zapíše jméno do BKP; když se
  úloha do vypršení IWDG vzpamatuje, záznam se správně zneplatní (F-0105, L-0056) a zvýší se jen čítač
  `s_stall_recovered`. **Jméno úlohy, okamžik ani délka stallu se nikam neuloží** — ani do RAM pro `status`,
  ani do `errlog`. Komentář na ř. 142-144 zápis do `errlog` odkládá „protože závisí na F-0092"; F-0092 byl ale
  opraven v `28f801d` (2026-09-17), takže důvod odkladu přes dva měsíce neplatí.
- **Důkaz:**
  - deska, uptime 1 999 s po SW resetu (v0.45.53): `status` → `zotavenych stallu: 5 (detekovan, ale nezpusobil reset)`;
  - `errlog` téhož běhu: jen 7× `BOOT SW reset`, 1× `FPGA`, `REF`, `ULOZ` — **žádný záznam o stallu**
    (`ERRLOG_K_CRASH` se sub = 3 existuje, `errlog.h:39`, ale pro zotavený stall se nepoužije);
  - `flightrec`: jediný dump „stall" v uptime 17 s, CPU 100 % v sekundách 16–17 — nese jen min. zásobník
    (`I2C4`), ne zaseknutou úlohu, a je jeden na všechny stally;
  - F-0092 opraven: `git log --grep=F-0092` → `28f801d fix(errlog,flightrec): ... (F-0091, F-0092, ...)`.
- **Dopad:** Každý z pěti stallů byl ~1,5 s od IWDG resetu (mez heartbeatu 2,5 s, IWDG 4 s). O příčině nelze rozhodnout
  — ani zpětně, ani při příštím výskytu. Pokud jde o vadu (ne o zátěž od práce jiné instance po flashi), projeví se
  jako „náhodný reset" až ve chvíli, kdy se jeden stall o 1,5 s protáhne.
- **Reprodukce:** příčina = `HYPOTÉZA`. Kontrolovaným pokusem **vyloučeno**: (a) klidový provoz — čítač 5 → 5 během
  ~4 min na hlavní obrazovce; (b) `selftest` — trval < 1 s, čítač 5 → 5. Staticky vyloučeno: `fpga lin cal` (sběr spí
  `osDelay(1000)`, `freertos_task_uart.c:447`), kalibrace TDC (20 ms podle `status`), rekonstrukce ADEV (≤ 5 ms za tik,
  `app_gpsdo.c:9931-9936`). Ověřit: po opravě nálezu číst záznamy stallů; do té doby po každém flashi zapsat, které
  UART příkazy se pouštěly, a sledovat čítač.
- **Návrh opravy:** při zotavení zapsat `errlog_put(ERRLOG_K_CRASH, 3, <jméno úlohy>, <délka stallu ms>, "stall")` a
  podržet v RAM poslední jméno + uptime + délku pro řádek `WATCHDOG:` ve `status`. Varianta (b) z F-0105, nic víc.
- **Riziko opravy:** nízké — `errlog_put` je neblokující zápis do kruhu (flash dělá `errlog_tick` později), běží
  v defaultTasku, kde už `flightrec_dump` píše. Nutno ověřit prodlevu opakující se události (L-0159), aby série
  stallů nevytlačila jiné druhy.
- **Vztah k lekcím:** L-0056 („stav, který jsi zrušil, musí zůstat měřitelný" — splněno jen počtem), L-0016.
- **Stav:** otevřeno

---

### F-0336 [S3] Opakované čtení v bootovacím skenu datalogu (v0.45.53) nemá strop a běží před první obnovou IWDG

- **Místo:** `CM7/Core/Src/datalog.c:339-352` (`read_rec_robust()`), `:375-407` (`find_head()`, vnější sken),
  volání `CM7/Core/Src/freertos.c:757` (`datalog_init()`) před první `watchdog_supervise()` na `freertos.c:850`;
  IWDG startuje v `CM7/Core/Src/main.c:607`.
- **Popis:** v0.45.53 (#415) čte první záznam každého z 5 445 bloků až 5× s `osDelay(2)` mezi pokusy. Blok, jehož první
  záznam není 0xFF a nemá platné CRC, tak stojí 4 prodlevy (4–8 ms při ticku 1 kHz, `FreeRTOSConfig.h:68`) + 5 čtení
  — **vždy, bez celkového stropu**. Sken běží v defaultTasku **před** jeho smyčkou, tedy před první
  `watchdog_supervise()`. Grace okno 8 s (`watchdog.c:120-123`) tu nepomůže: obnovuje IWDG jen tehdy, když se
  `supervise` volá. Celá inicializace defaultTasku (USB, GPS, selftesty, datalog, flightrec, errlog) se tak musí vejít
  do 4 s od `watchdog_init()`.
- **Důkaz (měřeno na desce, `datalog scan`):** `sken pri bootu 1288..1592 ms od startu | robustni cteni: zachraneno 135`
  a `sken pri bootu: zachraneno opakovanim 133` — tento boot stál sken 304 ms, z toho ~270 ms opakování (bez nich by
  133 bloků vypadlo, což je důvod změny). Rezerva dnes ~10×.
  Trvale nečitelný první záznam bloku už v historii nastal: obsah regionu po zmenšení 2026-08-15 nebyl „ani čisté
  0xFF, ani platný záznam" (`datalog.c:377-381`, `:418-421`). Před v0.45.53 stál takový blok jedno čtení, teď ~5–9 ms.
- **Dopad:** dnes žádný. Při ~400–700 trvale nečitelných blocích (7–13 % regionu) přesáhne sken zbytek rozpočtu
  (~3,5 s) → **IWDG reset uprostřed bootu**, a protože příští boot skenuje tentýž obsah, **boot loop**. Cesty k tomu:
  trvalé zhoršení čtecí cesty QSPI IO1 (#415, příčina chyby okna ~1,3 s po startu neznámá) nebo nečitelná data
  v regionu (již jednou). Vazba na studený start: okno chyb IO1 bylo měřeno jen po SW resetu.
- **Reprodukce:** `HYPOTÉZA` (mez nebyla dosažena). Ověřit: `datalog scan` po **power-cyklu** (řádek „sken pri bootu
  … ms") — délka okna chyb IO1 za studena.
- **Návrh opravy:** časový rozpočet opakování v rámci jednoho skenu (např. po 1 000 ms opakovaní vypnout a číst jako
  před v0.45.53, jedním pokusem) + počítadlo „opakování vypnuto rozpočtem" do `datalog scan`. Nepřesouvat sken
  ani nevkládat obnovu IWDG do smyčky (obešla by logiku heartbeatů) — CLAUDE.md 4c, L-0084.
- **Riziko opravy:** nízké; mění jen nejhorší případ. Musí se ověřit, že běžný boot (dnes 133 zachráněných bloků) do
  rozpočtu vejde a nic neztratí.
- **Vztah k lekcím:** L-0159 (smazané ≠ neplatné — původ logiky), L-0084 (zdržení v bootu má vedlejší účinky),
  CLAUDE.md 4b (v0.45.53 zatím bez power-cyklu).
- **Stav:** otevřeno

---

### F-0337 [S4] Přístroj se přes USB a přes LAN identifikuje dvěma různými verzemi firmwaru

- **Místo:** `CM7/Core/Src/scpi.c:472-473` (`*IDN?` vrací `FW_VERSION_FULL` jádra, na kterém parser běží);
  sdílený `CM7/Core/Inc/version.h`, překládaný do obou obrazů.
- **Popis:** `*IDN?` obsluhuje USB (CM7) i TCP 5025 / web (CM4); každé jádro vrací řetězec verze zapečený do svého
  obrazu. CM4 se od v0.45.30 nepřeflashovala, takže odpovídá starou verzí. Detekce nesouladu bank hlídá jen
  `IPC_VERSION` (layout), ne verzi kódu.
- **Důkaz:** změřeno 2026-12-14: UART `scpi *IDN?` → `OK2HAZ,GPSDO-Counter,0,gpsdo-ui v0.45.53`; TCP 10.0.0.106:5025
  `*IDN?` → `...,gpsdo-ui v0.45.30`. `IPC_VERSION` = 32 v tagu `v0.45.30` i v HEAD → nesoulad se nehlásí.
  `git log v0.45.30..HEAD` nad soubory překládanými do CM4 (`CM4/`, `scpi.c`, `ipc_scpi.c`, `meas_math.c`,
  `ipc_shared.h`, `scpi.h`, `meas_math.h`) je **prázdný** → CM4 je funkčně aktuální, liší se jen řetězec.
- **Dopad:** dohledatelnost: CLAUDE.md požaduje, aby verze = git tag; klient VISA/LAN dostane jinou verzi než displej
  a UART. Při první změně kódu CM4 bez flashe banky 2 by se z „kosmetického" rozdílu stal skutečný a nic by ho neohlásilo.
- **Reprodukce:** deterministicky (viz důkaz).
- **Návrh opravy:** rozhodnutí (skupina B): (a) procesně — při každém vydání flashnout obě banky; (b) CM4 vrací verzi
  CM7 z IPC (CM7 ji publikuje do snapshotu; změna layoutu → bump `IPC_VERSION`), případně s příponou verze CM4;
  (c) `status`/`/api/state` hlásí verzi obou jader a jejich rozdíl.
- **Riziko opravy:** (a) žádné; (b) střední — změna IPC, nutnost flashnout obě banky.
- **Vztah k lekcím:** —
- **Stav:** otevřeno

---

### F-0338 [S4] Autoritativní dokumenty popisují na šesti místech jiný stav, než je v kódu

- **Místo a důkaz:**
  1. `CLAUDE.md` oddíly „Periferie", „UART TX", „UART RX": USART1 = konzole 115200, `printf` přes
     `HAL_UART_Transmit`. Ve skutečnosti je **USART1 GPS na 9600 Bd** (`gps.c:575-576`, fronta `GpsRxQueue`)
     a konzole je **USB CDC** (`usb_console.h:18` `USE_USB_CDC_CONSOLE 1`, `main.c:746-750` → `usb_console_tx`).
  2. `CLAUDE.md` (blok FW 0x0425, „SPI DMA … není v buildu (`FPGA_SPI_USE_DMA=0`)") a `version.h:90`: v kódu je
     `FPGA_SPI_USE_DMA 1` od 2026-10-22 (`fpga_freq.c:21-22`), DMA se zapíná za běhu `spi dma on`.
  3. `docs/ARCHITECTURE.md` §2 a §8: DTCM „nikdo, linker sem neumisťuje nic" — linker má `DTCM_APP` 64 kB
     a sekci `.dtcm_bss` (`STM32H757BITX_FLASH.ld:53`, `:201`), používá ji Allan pyramida (od v0.25.1).
  4. `docs/ARCHITECTURE.md` §7: halda 32 768 B (je **49 152 B**, `FreeRTOSConfig.h:73`), tabulka úloh bez **DacTask**
     (priorita 32, `freertos.c:617`, `:725`), zásobníky z 2026-09 (UartTask dnes 5 164 B volných, ne 1 024 B);
     §4: SDMMC_CK 16 MHz (je **32 MHz**, `sd_export.c:557`), I2C1 ~50 kHz (je **400 kHz**, `i2c.c:171`), I2C4 jedna
     rychlost (jsou tři podle zařízení); §6: chybí DMA1_Stream0/1 + SPI2 (priorita 6, `fpga_spi_dma.c:145-147`);
     §3: varování F-0008/F-0009 dávno opravená.
  5. `CLAUDE.md` (oddíl FPGA, `gate_time_ns` je FLOOR): „Vždy dělit přesnými ticky: `fpga_freq_dt_ticks(gate_ns)` …
     používá je hi-res, akumulátor vzorků statistiky a datalogu, velké číslo i perioda". `fpga_freq_dt_ticks` je
     v obrazu **mrtvá** (`tools/audit.py` 2026-12-14: „CM7 fpga_freq_dt_ticks (fpga_freq.o)" mezi funkcemi, které
     linker zahodil) — s FPGA v3 nese rámec `gate_ps` přímo. Pravidlo popisuje cestu, kterou dnes nic nepoužívá.
  Hlavička `docs/ARCHITECTURE.md` slibuje „jen doložená fakta" a slouží jako vstup F1 každého auditu.
- **Dopad:** audit nebo oprava postavená na premise z těchto míst dojde ke špatnému závěru (např. „DTCM je volná",
  „konzole blokuje na UART" při hledání zásahu do časování). Kód je v pořádku.
- **Návrh opravy:** jeden `docs:` commit (CLAUDE.md + ARCHITECTURE.md + `version.h:90`, jen komentář).
- **Riziko opravy:** žádné (jen dokumentace; `version.h` jen komentář — ověřit, že se nemění `FW_VERSION_FULL`).
- **Vztah k lekcím:** L-0028 (komentář popisuje stav, který kód nemá), L-0114.
- **Stav:** otevřeno

---

## Co bylo zkontrolováno a je v pořádku

| třída | výsledek | doklad |
|---|---|---|
| nekonečné čekání na mutex v hlídaných úlohách | OK — jen 3× `osWaitForever`: `_write` (`main.c:766`) je omezené, protože `usb_console_tx` neblokuje (`usb_console.c:159-211`); zbylé dvě v SensorsTasku a UartTasku (nehlídané) | grep přes CM7 |
| konečná čekání (`osMutexAcquire(.., ms)`) | OK — všech ~60 míst ošetřuje neúspěch návratem / počítadlem | grep přes CM7 |
| 64bit sdílené globály měření | OK — zápis FpgaTasku v kritické sekci (`freertos_task_fpga.c:147-170`), čtení UiTasku seqlock (`screen_main.c:1549-1552`); klíč `g_freq_seq` = `s3_wseq` roste o ≥ 1 za okno, jedno okno = jedno zveřejnění (`fpga_freq.c:1263-1278`) | kód |
| `g_survey_lat/lon` (double) | OK — kritické sekce na zápisu (`app_gpsdo.c:5994-6001`) i čtení (`gps.c:846-849`) | kód |
| `screen_main_gate_actual_s` čte `g_freq_gate_ns` bez seqlocku | neškodné — hodnota < 2³² ns (horní slovo se mění až nad 4,29 s okna) | `screen_main.c:223` |
| priority IRQ vs. RTOS | OK — všechny IRQ ≥ 5 (USART1, SDMMC1, OTG_FS 5; TIM7, DMA1_S0/S1, SPI2 6; TIM6 15) | `HAL_NVIC_SetPriority` grep |
| SPI DMA (zapínatelné za běhu) | OK — buffery v AXI SRAM `0x24019dc0`/`0x2401a1c0`, zarovnané na 32 B, délka na řádky cache, clean před TX, invalidate před i po RX, kontrola adresy za běhu | `nm` nad `Release/H757_LED_CM7.elf`, `fpga_spi_dma.c:13-103` |
| SD bounce buffer | OK — `0x24001fc0`, zarovnaný na 32 B | `nm` |
| neohraničené smyčky nad registry | OK kromě `main.c:648` `VOSRDY` (generovaný `SystemClock_Config` bez USER CODE — třída C, již zapsáno); SD čekání ohraničená s `osDelay(1)` (`datalog_sd.c:282`, `sd_export.c:577`, `:744`) | grep přes CM7/CM4/Common |
| `errlog_init` v bootu | OK — ohraničený (64 sektorů) | `flightrec.c:571` |
| rekonstrukce ADEV po resetu | OK — UiTask, ≤ 5 ms za tik, 1 Hz | `app_gpsdo.c:9929-9936`, `status` „hotova, vlozeno 50 z 240000" |
| TDC REZERVA „2 tapy = OK" | záměr, ne vada — od v0.45.48 úroveň podle šířky koncového binu (Tang Nano II má trvale 0–2 tapy) | `fpga_freq.h:500-510`, L-0016 |
| LTDC podtečení 456 / 13 315 (34 ‰) | zátěžový efekt z doby před auditem (rozklad: kreslení 135, copy-forward 321); **v klidu na hlavní obrazovce 0 podtečení za 631 flipů** | `status` ve dvou vzorcích, `fbdiff` |
| nesoulad framebufferů | přechodný — oblast se mezi 4 vzorky stěhuje, jeden vzorek má všechny tři shodné | `fbdiff` 5× |
| halda, zásobníky | OK — halda 19 312 B volná = min-ever (bez únik), nejmenší rezerva IDLE 428 B, DacTask 800 B, SensorsTask 956 B | `stats` |
| GPIOG souběh jader | 0 oprav hlídače | `status` |
| konzistence IPC | `IPC_VERSION` 32 na obou bankách, CM4 alive, SCPI/HTTP selftest CM4 PASS | `status`, F-0337 |

## Nezkontrolováno / omezení tohoto běhu

- **Příčina 5 zotavených stallů** (F-0335) — po flashi pracovala jiná instance a její příkazy nejsou známé.
- **NMI z jiného zdroje než CSS** (`stm32h7xx_it.c:102-151`): handler zaznamená jen CSS; ostatní NMI skončí tichým
  zamrznutím a holým IWDG resetem. Zda na H7 jde dvojitá chyba ECC flash do NMI (a tedy jestli je to dosažitelné),
  staticky nerozhoduji — `nelze rozhodnout staticky`, ověřit v RM0399 kap. Flash/ECC.
- **v0.45.53 bez power-cyklu** (CLAUDE.md 4b) — všechna měření jsou po SW resetu.
- Modulové audity jednotlivých periferií (G) se neopakovaly.

## Statická analýza (`tools/audit.py`, 2026-12-14, HEAD `5c3354c`)

gcc 14.3.1 — **přeloženo OK 103, selhalo 0, souborů s varováním 2** (= baseline z 2026-11-22, generovaný CubeMX kód).
Mrtvé globální funkce (0 B v obrazu, `--gc-sections`): CM7 `fpga_crc_stats`, `fpga_freq_dt_ticks` (→ F-0338 bod 5),
`fpga_freq_inl_count/_get/_reset` (vědomě, `FPGA_INL_ENABLE 0` od v0.45.36), `screen_main_redraw_signal`,
`syscfg_store_ready`; CM4 `iwdg2_config_ok` (IWDG2 záměrně vypnutý). Odkazy komentářů na neexistující funkce/soubory: 0.
