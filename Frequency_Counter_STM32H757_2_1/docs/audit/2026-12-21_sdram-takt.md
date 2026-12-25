# SDRAM: zvyseni taktu SDCLK (50 -> 66,7 -> 100 MHz) - mereni, rozbor, postup

Stav 2026-12-22: **100 MHz provedeno (v1.5.22), zmereno, overeno po power-cyklu a proslo nocnim testem 23:17-06:00 (PASS, 0 podteceni, 0 vad). Rozhodnuti o ponechani 100 MHz: viz STATUS #442.** Navazuje na `2026-12-21_plan-ltdc-podteceni.md` (krok 4) a STATUS #435, #440, #441.
Surova data: `docs/audit/data/2026-12-21_baseline_sdram_50MHz_*` (50 MHz) a `docs/audit/data/2026-12-21_66MHz_*` (66,7 MHz).

## 1. Co se zmenilo (v1.5.21, commit `7131443`)

| Misto | Pred | Po |
|---|---|---|
| PLL2R (`main.c` `PeriphCommonClock_Config`, `.ioc` `RCC.DIVR2`) | 2 -> FMC jadro 100 MHz | **1 -> 200 MHz** |
| `SDClockPeriod` (`fmc.c`, `.ioc` `FMC.SDClockPeriod1`) | `PERIOD_2` | **`PERIOD_3`** -> SDCLK = 200/3 = **66,7 MHz** |
| `REFRESH_COUNT_EXPECTED` (`fmc.h`) | 371 | **495** (`FMC_SDCLK_MHZ` 66, `FMC_SDCLK_KHZ` 66667; `sdrtr` pocita periodu z `FMC_SDCLK_KHZ`) |
| Casovani radice (TMRD/TXSR/TRAS/TRC/TWR/TRP/TRCD) | 2/7/4/7/3/2/2 | **beze zmeny** (viz kap. 4) |

PLL2R napaji jen FMC: SPI2 jede z PLL2P (200 MHz), ADC a LTDC z PLL3 - zmena je neovlivnila. `.ioc` je srovnany s kodem
(`RCC.DIVR2=1`, `RCC.DIVR2Freq_Value`/`RCC.FMCFreq_Value` 200000000, `FMC.SDClockPeriod1`), takze "Generate Code" zmenu neprepise.
Zaloha puvodniho `.ioc` neni v repu (je v gitu: `git show 5ea7417:Frequency_Counter_STM32H757_2_1/H757_21.ioc`).
⚠️ Neoverene v samotnem CubeMX (otevreni a regenerace): `.ioc` jsem upravil rucne podle klicu, ktere CubeMX pro tyto veci pouziva.
Po otevreni `.ioc` v CubeMX zkontrolovat v zalozce Clock, ze PLL2R = 1 (200 MHz) a FMC = 200 MHz, a pred "Generate Code" udelat `git diff`.

## 2. Namerene (pred -> po)

| Mereni | 50 MHz (v1.5.20) | 66,7 MHz (v1.5.21) |
|---|---|---|
| `membench` SDRAM zapis | 36 691 kB/s | 80 678 kB/s (dalsi behy 80 365 / 74 257) |
| `membench` SDRAM cteni | 23 470 kB/s | 53 673 kB/s (dalsi behy 47 417 / 47 796) |
| retence po 1 s / chybne bity | 0 / 0 | 0 / 0 |
| `sdram full` U2 (12 MB, 4 vzory) | PASS, 0 chyb | PASS, 0 chyb (rpipe 0, 1 i 2) |
| `sdram banks` U3 (4 banky) | 0 chyb | 0 chyb |
| `bgcheck` | BEZE ZMENY | BEZE ZMENY |
| **podteceni LTDC `membench` (40 s)** | **54 (117,6 / 1000 flipu)** | **0** |
| **podteceni LTDC `screenshot sd` (40 s)** | **19 (32,7 / 1000)** | **0** |
| podteceni LTDC ostatni faze (klid, tap, bgcheck, scanner, sd test) | 0 | 0 |
| verdikt `ltdc_bisect` | VADY: 2 (membench, screenshot sd) | **VADY: 0** |

Mezi behy `membench` je rozptyl asi 10 % (zapis 74-81 MB/s) - `membench` bezi souhlasne s LTDC a dalsi zatezi, jeden beh neni presne cislo.
Pozn.: `sdram full` mel i na 50 MHz po v1.5.12 +0 podteceni, ale `ltdc_bisect` je pri 50 MHz s `membench` a `screenshot sd` videl.
Teplota a stabilita po delsim behu: sledovat `data/teplota_mcu.csv` (nasazeni chladice je zvlast, STATUS #439).

### Okno vzorkovani cteni (`rpipe`) pri 66,7 MHz
`rpipe 0`, `1` (vychozi) i `2` (takty HCLK zpozdeni vzorkovani cteni): vsechny tri `membench` + `sdram full` + `sdram banks` **bez chyby**.
Tj. cteci cesta ma pri 66,7 MHz sirokou rezervu (3 ze 3 nastaveni projdou). Toto je mereny **ukazatel rezervy**: kdyz pri dalsim zvyseni
projde jen jedno nastaveni, rezerva je nulova; kdyz zadne, takt je vyssi nez deska snese.
(`rpipe` se nastavuje za behu a po testu se vraci na 1.)

## 2b. Srovnani 50 / 66,7 / 100 MHz (vse stejne prikazy, stejny stroj, `rpipe` 1; v1.5.20 / v1.5.21 / v1.5.22)

| Mereni | 50 MHz | 66,7 MHz | **100 MHz** |
|---|---|---|---|
| `membench` SDRAM zapis [kB/s] | 36 691 | 80 678 (74-81 tis.) | **131 151** (127-134 tis. pri rpipe 0/1/2) |
| `membench` SDRAM cteni [kB/s] | 23 470 | 53 673 (46-54 tis.) | **92 319** (93-101 tis.) |
| zrychleni oproti 50 MHz (zapis / cteni) | 1,0 / 1,0 | 2,2 / 2,3 | **3,6 / 3,9** |
| zrychleni oproti 66,7 MHz (zapis / cteni) | - | 1,0 / 1,0 | **1,6 / 1,7** |
| chybne bity (`membench`, retence po 1 s) | 0 | 0 | 0 |
| `sdram full` U2 (12 MB, 4 vzory) | PASS, 0 chyb | PASS, 0 chyb | PASS, 0 chyb |
| `sdram banks` U3 (4 banky) / `bgcheck` | 0 chyb / beze zmeny | 0 chyb / beze zmeny | 0 chyb / beze zmeny |
| `rpipe` 0 / 1 / 2 (kolik projde) | neprohnano | 3 ze 3 | **3 ze 3** |
| podteceni LTDC `membench` (40 s) | 54 (117,6 / 1000) | 0 | **0** |
| podteceni LTDC `screenshot sd` (40 s) | 19 (32,7 / 1000) | 0 | **0** |
| `ltdc_bisect` verdikt | VADY: 2 | VADY: 0 | **VADY: 0** |
| `status` LTDC po behu | 0 / 4 507 | 0 / 1 039 | 0 / 10 820 |
| teplota jadra MCU (`temp_mcu_c`, klid) | ~50,5 C | ~50,1-50,5 C | ~51,1 C (okolni TMP117 31,0 C) |

Data: `docs/audit/data/2026-12-21_baseline_sdram_50MHz_*`, `..._66MHz_*`, `..._100MHz_*`.

## 3. Overeni domnenky "rychlost narostla, protoze se zrychlilo FMC jadro" - VYSLEDEK: NEPOTVRZENO, jen castecne

Puvodni domnenka: nacitani 2,2-2,3x rychlejsi nez cekanych +33 % vznikla tim, ze FMC jadro (kernel) jede na 200 MHz misto 100 MHz.
**Rozbor:** zmerene zrychleni je 2,19x (zapis) a 2,29x (cteni). Kdyby rychlost urcoval jen kernel, mohlo by byt nejvyse 2,0x.
Kdyby rychlost urcoval jen SDCLK (puvodne 50 -> 66,7), bylo by 1,33x. Zmereno je vic nez obe cisla, tedy **ani jedno vysvetleni
samo nestaci** a musi se uplatnit dalsi vliv. Znamy dalsi vliv: LTDC bere z teze SDRAM pevnych ~44 MB/s a CPU dostane zbytek
(`spicka - 44`): pri 100 MB/s spicce zbyva ~56, pri 133 MB/s ~89 MB/s (pomer 1,6x) a nelinearita pri soubehu muze zrychleni dale zvysit.
Merenou hodnotou ale nelze oddelit jednotlive prispevky, protoze se zmenily dve veci naraz (kernel a SDCLK) a LTDC je zapnute.

**ROZHODNUTO MERENIM PRI 100 MHZ (v1.5.22):** kernel zustal 200 MHz a SDCLK 66,7 -> 100 MHz (x1,5). CPU propustnost narostla **x1,6 (zapis) a x1,7 (cteni)**, tj. **zhruba umerne SDCLK**
(a o neco vic, protoze LTDC zere z pevne 44 MB/s mensi podil). Kdyby ji urcoval kernel, zustala by skoro stejna. **Domnenka "zrychleni je kvuli kernelu" je tedy VYVRACENA:**
propustnost urcuje SDCLK; zrychleni 50 -> 66,7 MHz o 2,2x vysvetluje jen castecne SDCLK (x1,33) a zbytek je pravdepodobne odlehceni od LTDC a od rezie obnovy/prepnuti radku
(presny podil neumime oddelit). Pro dalsi uvahy tedy plati: **vyssi SDCLK dava vic, kernel ne**.

(Puvodni uvaha pred merenim pri 100 MHz, ponechana pro historii:) **Co by to rozhodlo:** zadny dalsi stupen nema jiny kernel, takze dalsi krok
(kernel 200 MHz zustava, SDCLK 66,7 -> 100) je presne ten pokus, ktery oddeli vlivy:
- Kdyz se CPU propustnost (`membench`) pri 100 MHz zvysi ~1,5x, urcuje ji SDCLK (+ rezerva po odecteni LTDC).
- Kdyz zustane skoro stejna (~80 MB/s), urcuje ji kernel/latence radice a vyssi SDCLK zlepsi jen proudovy tok (LTDC, DMA), ne CPU.
Pro LTDC je podstatny proudovy tok (cteni radku po burstech), ne CPU `membench` - proto se vedle `membench` sleduje **podteceni LTDC**.

## 4. Casovani cipu (z datasheetu Micron MT48LC16M16A2, Table 19 a 20, rev. M 1/09)

Osazeny cip je `MT48LC16M16A2TG` (`A2` = `tWR` = "2 CLK"). **Trida rychlosti: -6A (potvrzeno uzivatelem 2026-12-21; predpoklad: U2 i U3).**
Tabulky nize uvadeji vsechny tri tridy; sloupec -75 je nejprisnejsi (puvodne pouzity, zbytecne konzervativni). Pro -6A viz kap. 4a.

| Parametr | -6A | -7E | **-75 (pouzito)** |
|---|---|---|---|
| tCK (CL3) min | 6 ns | 7 ns | 7,5 ns (133 MHz) |
| tAC(3) max | 5,4 ns | 5,4 ns | 5,4 ns |
| tOH (zatizeny vystup) min | 3 ns | 3 ns | 3 ns |
| tRAS min | 42 | 37 | **44** |
| tRC min (= tRFC) | 60 | 60 / 66 | **66** |
| tRCD min | 18 | 15 | **20** |
| tRP min | 18 | 15 | **20** |
| tXSR min | 67 | 67 | **75** |
| tWR | 12 ns nebo 1 CLK + 6 ns | 14 ns / 1 CLK + 7 ns | 15 ns / 1 CLK + 7,5 ns; **varianta `A2`: 2 CLK** |
| tMRD | 2 CLK | 2 CLK | 2 CLK |
| tREF (8192 radku) | 64 ms | 64 ms | 64 ms |
| tDS / tDH (vstup) | 1,5 / 0,8 | 1,5 / 0,8 | 1,5 / 0,8 |

### Potrebne takty FMC (zaokrouhleno nahoru) a co je nastaveno

| Parametr FMC | 50 MHz (20 ns) | **66,7 MHz (15 ns)** | **100 MHz (10 ns)** | 133 MHz (7,5 ns) | Nastaveno dnes |
|---|---|---|---|---|---|
| TMRD (tMRD) | 2 | 2 | 2 | 2 | 2 |
| TXSR (tXSR 75 ns) | 4 | 5 | **8** | 10 | 7 |
| TRAS (tRAS 44 ns) | 3 | 3 | 5 | 6 | 4 |
| TRC (tRC 66 ns) | 4 | 5 | 7 | 9 | 7 |
| TRP (tRP 20 ns) | 1 | 2 | 2 | 3 | 2 |
| TRCD (tRCD 20 ns) | 1 | 2 | 2 | 3 | 2 |
| TWR (FMC: >= TRAS - TRCD; cip 2 CLK) | 2 | 2 | **3** | 3 | 3 |
| REFRESH (64 ms, -20) | 371 | **495** | **761** | ~1 020 | 495 |

**Dusledek (pro nejprisnejsi tridu -75):** pri 66,7 MHz nastavene hodnoty vsechna minima splnuji (zadna zmena). **Pri 100 MHz by pro -75 bylo nutne TXSR 8**
(7 x 10 ns = 70 ns < 75 ns; pro osazenou tridu -6A staci 7, viz 4a) a TRAS na 5, TRC zustava 7, TRP a TRCD 2 jsou presne na minimu (20 ns, nulova rezerva), REFRESH 761.
Predchozi plan (TRC 6, TXSR 7) byl pro tridu -75 spatne a opraven.

### 4a. Cas pro -6A a 100 MHz (cipy -6A, takty 10 ns)

| Parametr | min -6A | potreba taktu | nastaveno dnes (66,7 MHz) | **pro 100 MHz** |
|---|---|---|---|---|
| TMRD | 2 CLK | 2 | 2 | 2 |
| TXSR | 67 ns | 7 | 7 | **7** (70 ns, rezerva 3 ns; zadna zmena) |
| TRAS | 42 ns | 5 | 4 | **5** |
| TRC / tRFC | 60 ns | 6 (presne 60 ns, nulova rezerva) | 7 | **7** (70 ns) |
| TRP | 18 ns | 2 | 2 | 2 (rezerva 2 ns) |
| TRCD | 18 ns | 2 | 2 | 2 (rezerva 2 ns) |
| TWR | 2 CLK (varianta A2), FMC >= TRAS - TRCD = 3 | 3 | 3 | 3 |
| REFRESH | 64 ms / 8192 radku | 761 | 495 | **761** |

Pro -6A se tedy oproti dnesku zmeni jen **TRAS 4 -> 5** a **REFRESH 761** (a `SDClockPeriod_2`); TXSR 8 platilo jen pro tridu -75 a pro -6A neni potreba.

### 4b. Limity STM32H757 (datasheet DS12931 Rev 5, leden 2026, kap. 6.3.20 FMC, tabulky 82 a 84, str. 178-180)

- **Max FMC_SDCLK: 110 MHz** pri 2,7 V < VDD < 3,6 V a 20 pF (100 MHz pri 1,8 V; 100 MHz pri 1,62-1,8 V a 15 pF). **100 MHz je tedy uvnitr limitu,
  133 MHz NE** (i kdyz cip -6A 133 MHz snese). Zatez 20 pF: U2 + U3 (kazdy 4-6 pF na DQ, 2,5-3,5 pF na CLK, Table 18 datasheetu cipu) + vedeni -
  presny soucet je neznamy, je blizko limitu 20 pF; vyssi zatez snizuje maximum.
- **Cteni (Table 82):** vstupni setup `tsu(SDCLKH_Data)` **3 ns**, hold `th(SDCLKH_Data)` **0 ns**.
- **Zapis (Table 84):** vystupy platne max 1 ns (data) / 1,5 ns (adresa, WE, CS) / 1 ns (RAS, CAS) po sestupne hrane SDCLK, drzi min 0 (data) / 0,5 ns.

**Zapis pri 100 MHz** (cip vzorkuje na vzestupne hrane, tj. T/2 = 5 ns po sestupne): setup na cipu = 5 - 1 = **4,0 ns (data)**, 5 - 1,5 = **3,5 ns
(adresa/WE/CS)**, 5 - 1 = 4 ns (RAS/CAS) proti pozadavku cipu 1,5 ns (tDS, tAS, tCMS) -> **rezerva >= 2,0 ns** pred zpozdenim desky. Zapis neni limit.

**Cteni pri dane frekvenci (model z datasheetu cipu a STM32, bez desky):** data cipu jsou platna od `tAC(max)` = 5,4 ns po hrane az do `tOH(min)` = 3 ns po dalsi
hrane. FMC je vzorkuje po `RPIPE` taktech HCLK (HCLK = 240 MHz, **4,17 ns na takt**). Aby vzorek padl do platneho okna, musi pro zpozdeni vzorkovani `d` platit
`8,4 ns - T + dobehova_zpozdeni_desky <= d <= 3 ns + dobehova_zpozdeni_desky`, tedy **sirka pripustneho rozsahu `d` je `T - 5,4 ns`** (nezavisi na desce):

| SDCLK | T | sirka rozsahu `d` | kolik hodnot RPIPE (krok 4,17 ns) se do ni vejde |
|---|---|---|---|
| 50 MHz | 20 ns | 14,6 ns | az 3 (0, 1, 2) |
| 66,7 MHz | 15 ns | 9,6 ns | 3 (**zmereno: 0, 1, 2 vsechny projdou**) |
| **100 MHz** | **10 ns** | **4,6 ns** | **nejvyse 2 sousedni (predpoved: projdou 1 az 2 ze 3)** |
| 110 MHz (limit ST) | 9,1 ns | 3,7 ns | nejvyse 1 |
| 133 MHz | 7,5 ns | 2,1 ns | nejvyse 1, a nad limitem ST |

Dusledek pro 100 MHz: cteci cesta **jeste funguje, ale rezerva se zmensi na pas ~4,6 ns**, takze po zmene je treba (a) zmerit, ktere `rpipe` hodnoty projdou,
a (b) v `fmc.c` nastavit prostredni z nich (dnes `FMC_SDRAM_RPIPE_DELAY_1`; pokud projde jen 0 a 1, zustane 1; pokud jen 1 a 2, taky 1; pokud jen jedna, nastavit ji).
Predpoved je modelova (nezahrnuje dobehove zpozdeni na desce a skew hodin); skutecny pocet projitych hodnot dostaneme merenim.

**ZMERENO pri 100 MHz (v1.5.22): projdou vsechny tri hodnoty `rpipe` (0, 1, 2) bez jedine chyby** (`membench`, `sdram full`, `sdram banks`, `bgcheck`). Model byl tedy
pesimisticky (predpoved 1-2 ze 3): skutecna rezerva cteci cesty je vetsi (dobehove zpozdeni desky/zpozdeni vstupu STM32 posouvaji okno, jak model pripoustel).
Dusledek: `rpipe` zustava 1 (prostredni, dnes v `fmc.c`), neni treba ho menit.

## 5. Postup pro dalsi zvyseni taktu (nejprve 100 MHz, pripadne dal)

0. **Predpoklady (SPLNENO 2026-12-21):** datasheet STM32H757 (DS12931 Rev 5) precten - max SDCLK 110 MHz, tsu 3 ns, th 0 (kap. 4b); trida cipu -6A (potvrzeno
   uzivatelem). Zbyva zmerit skutecnou rezervu na desce (rpipe, krok 3). Nad 100 MHz (110 MHz je limit ST, 133 MHz je nad nim) se NEJDE.
1. **Zmena (a vse najednou, aby se nerozjel `.ioc`):** `SDClockPeriod` (kernel 200 MHz: 3 = 66,7 MHz, 2 = 100 MHz), casovani z kap. 4a (pro -6A: TRAS 5, ostatni beze zmeny),
   `REFRESH_COUNT_EXPECTED`, `FMC_SDCLK_MHZ`, `FMC_SDCLK_KHZ`; `.ioc` v tomtez kroku. `REFRESH_COUNT_SPEC_MAX` v `fmc.h` hlida `_Static_assert`
   proti zapomenuti refreshe pri zvyseni (pri SNIZENI taktu build spadne).
2. **Studeny start:** po flashi POWER-CYKLUS (ne jen reset) - SDRAM nabiha s nahodnym obsahem, FMC inicializace jde po zapnuti napajeni.
3. **Sada mereni (kazde zopakovat 3x):** `membench`, `sdram full`, `sdram banks`, `bgcheck`; a **okno `rpipe`**: `rpipe 0`, `2`, `1` s `membench`
   a `sdram full` (zaznam: kolik ze 3 nastaveni projde). Pro jisteni: `sdrtr` ma ukazat novou hodnotu refreshe.
4. **LTDC:** `ltdc_bisect` se stejnou sadou fazi (`--only klid,membench,bgcheck,sd test,screenshot sd,http4,tap 3 (cyklus),scanner (I2C4)`, 40 s).
5. **Delka:** hodinovy `stress21 --no-heavy` a pul hodiny s tezkymi prikazy (`--web-threads 2 --sse-threads 1 --log-threads 1`), vse po power-cyklu.
6. **Teplota:** porovnat `data/teplota_mcu.csv` (rozdil `temp_mcu_c - temp_board_c`) pred/po; vyssi takt zvysuje prikon FMC/SDRAM.
7. **Zastavit a vratit predchozi takt, kdyz:** `membench`/`sdram full`/`bgcheck` maji i jen jednu chybu; z `rpipe 0/1/2` projde jen jedno nastaveni
   (nulova rezerva); `LTDC podteceni` se zhorsi; po studenem startu nenabehne displej nebo U3; `status` ukaze `FMC init` kroky != 0.
8. **Zapsat** do tabulky nize (jeden radek na krok) a do STATUS; casovani a okno z kap. 4 doplnit o namerene.

### Tabulka behu (doplnovat)
| SDCLK | kernel | datum | verze | `membench` zapis/cteni [kB/s] | chyby | `rpipe` 0/1/2 | podteceni `ltdc_bisect` (membench / screenshot sd) | poznamka |
|---|---|---|---|---|---|---|---|---|
| 50 MHz | 100 MHz | 2026-12-21 | v1.5.20 | 36 691 / 23 470 | 0 | (neprohnano) | 54 / 19 | vychozi |
| 66,7 MHz | 200 MHz | 2026-12-21 | v1.5.21 | 80 678 / 53 673 | 0 | 3 ze 3 | 0 / 0 | po flashi (reset) |
| 66,7 MHz | 200 MHz | 2026-12-21 | v1.5.21 | 71 586 / 46 015 | 0 | - | - | **po power-cyklu (studeny start): OK** - displej, U2, U3, CM4, FPGA, `sdram full`/`banks`/`bgcheck` bez chyby; data `docs/audit/data/2026-12-21_66MHz_studeny_start.txt` |
| 100 MHz | 200 MHz | 2026-12-21 | v1.5.22 | 131 151 / 92 319 | 0 | 3 ze 3 | 0 / 0 | po flashi (reset); `ltdc_bisect` VADY 0 |
| 100 MHz | 200 MHz | 2026-12-21 | v1.5.22 | 127 052 / 97 248 | 0 | 3 ze 3 (rpipe 0: 127 219 / 108 139; rpipe 2: 166 651 / 89 413) | - | **po power-cyklu (studeny start): OK** - displej, U2, U3, CM4, FPGA, `sdram full`/`banks`/`bgcheck` bez chyby; data `docs/audit/data/2026-12-21_100MHz_studeny_start*.txt`. Prvni pokus o spojeni hned po zapnuti selhal (USB konzole jeste nenaběhla), po ~20 s v poradku. |

## 6. Nocni test 100 MHz (2026-12-21 23:17 - 2026-12-22 06:00, v1.5.22, po power-cyklu)

Klienti: 2 HTTP + 1 SSE + 1 `/api/log` vlakno (4 klienti na 5 slotu). Data: `docs/audit/data/noc_2026-12-21_100MHz/`.

| | Faze A: 23:17-00:15 (`--no-heavy`) | Faze B: 00:15-06:00 (vse vcetne tezkych prikazu) |
|---|---|---|
| verdikt `stress21` | **PASS** | **PASS** |
| vady / resety desky | 0 / 0 | 0 / 0 |
| **podteceni LTDC (`status`)** | **0** | **0** (za 5 h 45 min vcetne tezkych prikazu) |
| UART prikazy / chyby | 1 855 / 0 | 10 762 / 0 |
| HTTP ok / chyby / 503 | 113 743 / 245 (0,2 %) / 738 | 667 341 / 1 406 (0,2 %) / 3 780 |
| SCPI ok / chyby | 119 936 / 80 (0,07 %) | 725 498 / 408 (0,06 %) |
| ping ztrata | 12 z 3 368 (0,4 %) | 38 z 20 220 (0,2 %) |
| SD test (zapis+cteni) / chybne | 12 / 0 | 69 / 0 |
| `sdram full` | - | 18 / 0 chyb |
| `sdram banks` (U3) | - | 12 / 0 chyb |
| `screenshot sd` | - | 23 / 0 chyb |
| `datalog verify` / vadne CRC | 1 / 0 | 6 / 0 |
| `seglog` / `shist`-kontroly | 2 / 0 | 12 / 0 |
| `net tdr` (spadnuti linky) | 1 / v poradku | 2 / v poradku |
| heap min / stack min | 19 312 / 924 B | 19 312 / 924 B (beze zmeny) |
| I2C chyby (TMP117 0x48) | 0 | 2 (03:18:14 a 05:18:14, vzdy ~5 s po hodinovem `datalog verify`; viz STATUS #443, na taktu SDRAM nezavisi) |
| PHY chybne symboly / ztrata linky | 1 / 1 | 3 / 3 |
| `ltdc` na konci | 0 | 0 |

Po cele noci beze zmeny: `Reset: power-on` (zadny reset), heap/stack bez poklesu, `u3_forced` 0, `mac_crc` 0.

### Teplota jadra MCU (`data/teplota_mcu.csv`, minutove hodnoty)
Rozdil `temp_mcu_c - temp_board_c` (TMP117 jako okolni reference), hodinove prumery: 50 MHz (20-21 h) 19,80 / 20,04; 66,7 MHz (22 h) 19,45; **100 MHz (23-05 h) 19,68 az 19,88**.
Jadro MCU 50,0-51,3 C po cele noc (prumer 50,8), deska 30,4-31,2 C. **Zmena SDCLK 50 -> 100 MHz nema na teplotu jadra mereny vliv** (v ramci +-0,3 C, tedy v ramci sumu nekalibrovaneho cidla).
Pozn.: MCU jede v klidu bez chladice na ~51 C, chladic zmenu teprve ukaze (STATUS #439).

### Zaver
100 MHz (SDCLK, kernel 200 MHz, -6A) je za 6,7 h zatezovaciho testu vcetne tezkych prikazu **bez jedine chyby pameti a bez jedineho podteceni LTDC**. Vsechna kriteria zastaveni z kap. 5 jsou splnena
(studeny start OK, `rpipe` 3 ze 3, `membench`/`sdram full`/`banks`/`bgcheck` bez chyby, LTDC 0, teplota beze zmeny). **Doporuceni: ponechat 100 MHz.**
Dale zvysovat se nema (limit STM32 110 MHz, 133 MHz je nad nim).
