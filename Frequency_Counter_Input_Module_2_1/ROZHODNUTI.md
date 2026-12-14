# Deník rozhodnutí: vstupní modul

Nejnovější nahoře. „Uživatel“ = rozhodl OK2HAZ, „návrh“ = rozhodnuto v návrhu, stačí říct, pokud jinak.

## 26. 11. 2026 odpoledne (revize v6 → v7, `REVIZE_2026-11-26.md`)

| Rozhodnutí | Kdo | Proč, důsledek |
|---|---|---|
| Architektura **2 + 1** (A, B + samostatný vstup C) | uživatel (menu) | GHz jen přes C bez relé; 2 kanály GHz by potřebovaly RF relé na BNC (+25–60 USD, dostupnost) |
| Komparátor **LMH7322 ve všech kanálech** (2 pouzdra: A + C, B) | uživatel (menu) | datasheet přečten: 700 ps, rozptyl 75 ps (20–100 mV) / 5 ps (> 100 mV), 3,9 Gb/s, hystereze odporem RHYS–RHREF (bez −6 V), ~11 USD/pouzdro |
| Buffer 1 MΩ **BUF802 + OPA140 ponechat** | uživatel (menu) | integrovaná ochrana, pA svody, µV ofset |
| Dělení **V5**: A, B ÷1 (sklon ↑/↓), C ÷1 / ÷16 přepínatelně **na pin A i na pin B** | uživatel (menu) | C je plný třetí kanál (události ≤ 200 MHz, GHz ÷16) spárovatelný s A i B (interval A→C, poměr A/C); rozbočovač C 1:2 (MC100EP11) do obou MC100EP57; C jen sklon ↑ |
| Detektory **LT5537 na A, B + ADL5513 na C** | uživatel (menu) | A, B téměř od DC do 1 GHz, 83 dB ±1 dB; C 1 MHz – 4 GHz, 80 dB; potřeba ~44 dB (rezerva ~20 dB) |
| Rozpočet v7 ~280 USD kusově | odhad | `REVIZE_2026-11-26.md` kap. 7.3; součástky `[V]` ověřit v PDF |
| **Relé monostabilní Omron G6K-2F-Y 5 VDC** (ne bistabilní), klidová poloha = bezpečná (1 MΩ, ÷10, DC, bez K_CAL) | uživatel | „G6KK“ (2 cívky) neexistuje, G6KU má 1 cívku (H-můstek) `[D]`. Monostabilní: bezpečný stav při vypnutí/resetu bez firmwaru, 1 linka na relé, cívka 237 Ω z +5V4 bez odporu (sepne od 4 V, max 7,5 V `[D]`), 1× TBD62083 pro 8 relé, odpadá TPL7407, pulzní C 220 µF a sekvence pulzů; cena 0,1 W na sepnuté relé (typ. 0,2–0,4 W) → teplotní ustálení, korekce z TMP117 |
| **VCCO komparátorů 3,6 V** (vlastní LDO) | návrh | MC100EP57 při 3,3 V chce horní stranu dif. vstupu 2,0–3,3 V `[D]`; LMH7322 VOH = VCCO − 1,1 V typ. `[D]` → při 3,3 V jen 0,2 V rezervy, při 3,6 V 0,5 V; zakončení Y: uzel 1,6 V, 2× 49,9 Ω + 56 Ω |
| Hystereze LMH7322: odpor RHYS–RHREF přepínaný TMUX6112 (A: 10 k / 2,7 k / přímo, B totéž, C vyp/10 k); TMUX VDD +5V4, VSS −5 V kanálu | návrh | obr. 16 `[D]`: 10 kΩ ≈ 11 mV, 2,7 kΩ ≈ 31 mV, 0 Ω ≈ 58 mV, rozpojeno ≈ 0; VDD − VSS ≥ 10 V (±5 V by bylo 9,98 V) |
| **Citlivost: nejmenší hystereze 3,5 mV** (odpory 22,1 k / 6,81 k / 0 Ω → 0 / 3,5 / 16 / 21 / 55 mV) | uživatel („rád bych měřil slabší signály“) | citlivost A, B ~7–8 mV š-š (≈ −38 dBm) místo 15 mV `[O]`, zdarma |
| **Filtr pro nízké kmitočty** v A a B: relé K105/K205 připíná 33 nF za 49,9 Ω → 97 kHz | uživatel | pomalé slabé signály ~3–4 mV š-š `[O]`; relé, ne spínač (Ron by filtr znehodnotil); +2 relé, 2× 2N7002, ~10 USD; s filtrem jen kmitočet/perioda |
| Detektory A, B: **LT5537** (PDF dodal uživatel, přečteno) | uživatel + ověření | ±1 dB 83 dB (100–200 MHz), odezva 110 ns, napájení 3,3 V (max. 5,25 V), níz. kmitočty C 47 nF / 2,2 µF → 2,8 kHz `[D]`; AD8307 náhrada |
| Hystereze zůstává odpory (ne DAC) | funkční revize | LMH7322 neudává napětí ani proudový zákon pinů RHYS/RHREF; DAC by stál na nedokumentovaném chování (`REVIZE` 8.1) |
| Filtr 97 kHz (standard „100 kHz LPF“ čítačů) | funkční revize | odůvodnění `REVIZE` 8.2; jiná mez = jen hodnota C108 |
| **Vstup C dělí vždy ÷16** (bez přepínání ÷1) | uživatel | C jen pro kmitočet; odpadají 2× MC100EP11 (~10 USD); D3 multiplexerů volný |
| **Funkce v7 ponechat, levněji nakoupit přes LCSC** (odhad −25–35 % → ~190–220 USD) | uživatel (menu) | vstup C, detektory, K_CAL i filtr zůstávají; dostupnost relé a ECL na LCSC ověřit; kandidát na další úsporu: levnější ekvivalent relé (např. Hongfa HFD4 5 V, ~1 USD) — jen po ověření v PDF |
| Druhý MCP23017 (0x21) | návrh | linek ~20 (relé 8, hystereze 7, výběr multiplexerů 4, reset ÷16 1) > 16 |

## 26. 11. 2026 (verze 6, zjednodušení kvůli ceně, ⬜ návrh, součástky ověřit v PDF)

| Rozhodnutí | Kdo | Proč, důsledek |
|---|---|---|
| **GHz signál na samostatný vstup C** (SMA, jen 50 Ω, DC vazba, proměnný práh, ÷16, bez relé) | uživatel (menu) | 12 relé ARJ22A03 by stálo ~25–90 tis. Kč (~86–350 USD/ks, bez skladu). A a B jdou jednou cestou přes BUF802 (jako osciloskop): zakončení 50 Ω relé, AC/DC, ÷10; vše do 200 MHz (strop pinu FPGA), levná bistabilní relé. Odpadá K102, K103, K105, YAT-20A+, EP11 |
| K_CAL **ponechat** | uživatel (menu) | nula A–B a kalibrace TDC bez přepojování kabelů |
| Log detektory: **hledat levnější** | uživatel (menu) | kandidát AD8317 (1 MHz – 10 GHz, 55 dB) pro všechny tři vstupy, A a B pod 1 MHz prahovým sweepem; rozsah odbočky přepočítat |
| Komparátor: **levnější, ≥ 1,5 GHz, dostupný** | uživatel (menu) | kandidát MAX9601 (2 v pouzdře, 500 ps, 4 Gb/s, disperze 30 ps, HYS proudem, VCCO 2,4 V – VCC → výstup LVPECL 3,3 V, ±5 V, ~19 USD za pouzdro): pouzdro 1 = A + C (multiplexované, nikdy současně), pouzdro 2 = B. TLV3607 zamítnut: LVDS a disperze 350 ps |

## 24. 11. 2026

| Rozhodnutí | Kdo | Proč, důsledek |
|---|---|---|
| Strop vstupního pinu FPGA počítat **200 MHz** | uživatel | pracovní předpoklad do změření; B měří do 200 MHz, A přepíná na ÷16 nad 190 MHz a zpět pod 180 MHz |
| Výměna R19, R20 na desce FPGA (120 Ω → 1 kΩ) **do TODO, vyřešit později** | uživatel | modul funguje i se 120 Ω: na pinu ≈ 2,33 V (VIH 2,0 V), 19 mA; `TODO.md`, `STATUS.md` #396 |
| Dokumentaci vstupní desky vést v samostatných souborech `.md` | uživatel | tato složka; `STATUS.md` #394 jen odkazuje |
| Dělička ÷16 **jen v kanálu A** | uživatel (menu) | jednorázové události měří oba kanály vždy v ÷1; B o 3 obvody ECL a ≈ 0,6 W méně |
| Kanál B se **stejnými vstupy** jako A | uživatel (menu) | 50 Ω, 1 MΩ, AC/DC, ×1/×10 v obou kanálech (symetrie pro interval A→B a šířku pulzu) |
| Hystereze **4 stupně** (0/12/31/52 mV) | uživatel (menu) | jeden TMUX6112 pro oba kanály, dva odpory na kanál |
| Volba sklonu **v modulu** | uživatel (menu) | MC100EP57 prohodí pár, bez rozdílu zpoždění |
| Ochrana 50 Ω **firmwarem a výchozím útlumem** | uživatel (menu) | ×1 až po změření amplitudy; detektor hlídá úroveň i potom (ALERT na STM) |
| Měření úrovně **log detektorem i prahovým sweepem** | uživatel (menu) | detektor: dBm hned i u burstů, hlídání přetížení; sweep: přesné min, max a střed |
| Detektor: **širokopásmový na A (ADL5513), AD8307 na B** | uživatel (menu) | ADL5513 1 MHz – 4 GHz; AD8307 DC – 500 MHz stačí pro B |
| **K_CAL přidat** | uživatel (menu) | Si5356 CLK_2 → J105 → dělič → K106, K206: nula A–B, matice zpoždění, kalibrace TDC (#347) |
| Napájení a připojení **z konektoru desky STM** jako deska FPGA | uživatel | J601 ↔ J4 „Board 2“: VBUS 12–24 V, vlastní I2C2, 5 linek GPIO, SPI3 a USART2 v rezervě |
| Souhrn parametrů verze 5 | uživatel (menu) | `PARAMETRY.md` |
| Zakončení LVPECL **Y** místo regulátoru VTT | návrh | stejný uzel 1,30 V bez TPS51200, stejný výkon |
| Napájení 2× LMR33630 + **2× LM27762** (±5 V pro každý kanál) + TPS7A30 | návrh | odpadá invertující zdroj, TPS7A4700, TPS7A33; vstup 12–24 V; oddělené napájení kanálů |
| BUF802 v **režimu nízkého proudu** (R_Bias 35,7 kΩ) | návrh | zkreslení čítači nevadí; −0,3 W, pásmo 2,6 GHz |
| **OPA277U** pro každý kanál zvlášť | návrh | oddělené napájení kanálů; odstraňuje dvojí označení U104 z verze 4 |
| **TMP117** (0x49) místo MCP9808 | návrh | firmware TMP117 už umí; vlastní sběrnice, žádná kolize adres |
| **TPL7407L** pro cívky K_CAL | návrh | TBD62083A má jen 8 kanálů; COM na VBUS (≥ 8,5 V) |
| K_CAL se vrací linkou **RST** svého kanálu | návrh | jedna společná linka KCAL stačí, expandér má 16 z 16 linek |
| Bez oddělovače **TCA9517** | návrh | I2C2 je jen pro modul, krátký kabel, pull-upy na modulu |
| SY89871U **ano (28. 11. 2026, uživatel)** | uživatel + ověření PDF `datasheets/sy89871u.pdf` | dělení ÷16 jedním obvodem místo 2× MC100EP33 na kanál C a D (4 EP33 → 2 SY89871U), fMAX > 2,5 GHz, LVPECL; VT 49,9 Ω + 10 nF, /RESET aktivní L (polarita RST_C16/D16 obrácena). Dřívější zamítnutí (v6) platilo, dokud PDF nebylo k dispozici; NB6L239 je ukončený |
| **SY89874U místo SY89871U (29. 11. 2026, uživatel)** | uživatel + ověření PDF `datasheets/sy89874u.pdf` (DS20006108B) | SY89871U měl jediný nalezený zdroj (17 týdnů, 19,5 USD); SY89874UMG je skladem (Mouser ≈ 4 960, DigiKey ≈ 2 650 ks, ≈ 10 USD), vstup do 3,2 GHz při dělení. Plošky a zapojení shodné: liší se jen vývody 5, 6 (S2, NC proti QA, ~QA), u nás volné, S2 = 1 vnitřním pull-upem → ÷2/4/8/16 jako dřív. Zamítnuty: NB6L239 (ukončen), 2× SY100EP33V (pevné ÷16, 4 čipy), 8S73034I (bez ÷16) |
| **Ochrana vstupů C/D: MADL-011021 + BAT15 (29. 11. 2026, uživatel)** | uživatel + DS MACOM Rev. V2, Infineon BAT15 v1.0 | srovnání s Pendulum CNT-90 (vstup C snese 12 V ef. = +34,6 dBm): samotný BAT15 snese ≈ +15 až +20 dBm, samotný MADL-011021 propustí +18 dBm (pro ADCMP582 moc), dvoustupňově +33 dBm a uzel ±1,6 V. Zvažováno: MADL-011023 + 011021 (+37 dBm, slabá dostupnost), koaxiální VLM-33W-2W-S+ (68–81 USD/ks, jen do 3 GHz), Microchip GC4212/GC4701 (pro verzi do 15 GHz). Automatický práh a hystereze: firmware; digitální filtr a burst: verze se silnějším FPGA |
| **Komparátor C/D zůstává LMH7322 (29. 11. 2026 večer, uživatel)** | uživatel | zváženy ADCMP582 (3,2 GHz, slabé signály až od stovek MHz kvůli strmosti ≥ 50 V/µs, +49 / +37 USD, +0,4 W), TI TLV3801 (≈ 3 GHz, ±2,5 V, +12 / +7 USD), ADI HMC674LP3E (9,3 GHz, +90 / +65 USD, nejistá dostupnost), ADI ADCMP567 (dvojitý, ≈ 2,5 GHz, ±5 V, min. strmost 5 V/µs, rozdíl vstupů ±5 V, ≈ 5–13 USD za oba kanály; VEE min. −4,96 V proti našim −4,99 V, sklad nepotvrzen) a limitační zesilovače ADN2891/MAX3747 (≈ 1,6 GHz, bez prahu); C/D tedy do ≈ 2 GHz, bez dalších nákladů; podklad `ANALYZA_KANALY_2026-11-29.md` |
| **Vstupy A/B: na desce jen ×1 / ÷10, vyšší napětí sondou 10:1 nebo 100:1 (29. 11. 2026, uživatel)** | uživatel | ÷100 na desce zamítnut (hystereze 350 mV a krok 25 mV na konektoru, relé G6K 60 V DC, kompenzace ÷100 na 300 MHz obtížná); 350 V přímo na 1 MΩ zamítnuto (relé, odpory, C101 100 V, izolační vzdálenosti). Firmware počítá s faktorem sondy 1 / 10 / 100. Otevřené: vstupní kapacita ≈ 8 pF `[O]` je pod rozsahem kompenzace běžných sond (10–25 pF) a liší se mezi ×1 a ÷10 — změřit na prototypu |

## 23. 11. 2026 (verze 4)

| Rozhodnutí | Kdo | Proč |
|---|---|---|
| ADCMP582 se zakončením 50 Ω na čipu (VTP na GND, práh na VTN) | návrh | cesta 50 Ω bez dalších součástek, 8 GHz |
| BUF802 v kompozitní smyčce s OPA140 podle obr. 8-1 | návrh | DC přesnost 1 MΩ, vstup oddělený 330 pF |
| Relé ARJ22A03 bistabilní, cívky přes odpor v lince | návrh | bez trvalého ohřevu; proud určuje odpor, ne Ron budiče |
| LMK00804B jako převodník LVPECL → LVCMOS | návrh | zaručené úrovně, 350 MHz, 0,04 ps (EPT23 nezaručoval VIH dalšího obvodu) |
| Práh omezený na ±0,512 V | návrh | rozdíl vstupů komparátoru ±2 V s klampem 1,3 V |

## 22. 11. 2026 (zadání)

| Rozhodnutí | Kdo |
|---|---|
| Vstup od DC do nejméně 1,5 GHz s děličkou, co nejlepší parametry | uživatel |
| Proměnná úroveň triggeru zůstává (potvrzeno znovu 24. 11.) | uživatel |

## Průchod zjednodušení (26. 11. 2026 večer, odpovědi uživatele) → podklad pro v9

| Blok | Rozhodnutí | Důsledek pro zapojení |
|---|---|---|
| Vstup C | C se připojí ke kanálu B: buď B, nebo C (SEL kanálu B). A/B musí zůstat symetrické a kalibrovatelné | komparátor C = druhá polovina U203 (pouzdro B), ÷16 (2× EP33) → D2 EP57 kanálu B; kanál A stejný řetěz, D2 nevyužit. **Odpadá EP11 a vedení C do kanálu A.** U103 část B = rezerva |
| Detektor C | **AD8317** místo ADL5513 | `[?]` ověřit v PDF (rozsah, napájení, odbočka) |
| Impedance A, B | **50 Ω + 1 MΩ zůstává** (BUF802 + OPA140, ÷10, AC/DC) | beze změny |
| Cesta do FPGA | ECL (LMH7322 → EP57 → LMK00804B) zůstává; FPGA Tang Nano 9K 3,3 V, výhledově Tang Primer 20K, zpětná kompatibilita | **VDDO LMK00804B volitelné odpory 0 Ω** (3,3 V / 2,5 V z malého LDO) |
| Detektory A, B | **AD8307ARZ místo LT5537** (28. 11. 2026, uživatel) | DC – 500 MHz, 92 dB, dostupný (LT5537 ≈ 55 ks); napájení +5V3, C1 = C2 = 100 nF, výstup 25 mV/dB, bez nastavení OFS, INT |
| Hystereze | 4 spínače, footprint TSSOP-16 pro **TMUX6112 / DG412 / ADG412** (stejné vývody, tři výrobci), 5 stupňů + footprint pevného odporu | beze změny topologie |
| Filtr | 97 kHz zůstává | beze změny |
| K_CAL | zůstává | beze změny |
| Napájení | vlastní zdroj z VBUS zůstává | beze změny |
| Relé | 5 na kanál zůstává | beze změny |
| Rozsah A, B | **DC–350 MHz přímo** (bez ÷4 na D3) | LMK00804B na mezi 350 MHz `[D]`; **FPGA musí projít časováním na 350 MHz** (dnes SDC 300 MHz, 400 MHz nevyšlo) → úkol FPGA; G6K a vstup FPGA při 350 MHz `[?]` změřit |
| Vstup C | ~10 MHz–1,5 GHz zaručeně, typ. ~1,9 GHz, ÷16 | beze změny |
| Práh, max. napětí | ±0,512 V po 0,25 mV (×1), ±5,12 V (÷10); 1 MΩ ±50 V ss; 50 Ω 5 V ef.; C +15 dBm | beze změny |
| Drobnosti | **TMP117, EEPROM, monitor U.FL zůstávají** | beze změny |
| Cena | cíl **do 200 USD** (součástky, bez DPS) | odhad v9 přes LCSC ~180–200 USD, přepočítat |

### Oprava rozhodnutí „A a B DC–350 MHz přímo“ (audit v9, 26. 11. 2026)

Rozhodnuto „přímo do 350 MHz“ se **neobhájilo**: `timing_v3.sdc` (komentář 2026-11-14) uvádí, že předdělička FPGA je taktovaná přímo
vstupními piny; **změřeno do 200 MHz** (více generátor nedává), statická analýza zaručuje jen **142 MHz (pin B) / 175 MHz (pin A)**,
vstupní buffer LVCMOS33 je 150/300 MHz. LMK00804B je na 350 MHz přesně na své zaručené mezi. → **U109/U209 MC100EP33 ÷4 na D3 EP57 se osazují**
(ne jako záloha): nad ~200 MHz firmware zvolí D3, na pinu FPGA je ≤ 88 MHz. +~10 USD (LCSC ~195–225 USD celkem). Událostní režimy a interval A–B zůstávají
do 200 MHz (÷1). Pro Tang Primer 20K zjistit mez vstupu v datasheetu.
Report: artefakt „Vstupní modul v9“ (parametry, blokové schéma, audit, cena, úplné schéma). Simulace: `sim/` (LTspice, výstup do FPGA, 50 Ω, vstup C, K_CAL, práh).

### Otevřené body v9 (27. 11. 2026, odpovědi uživatele)

- **R19/R20 desky FPGA 2.1 = 1 kΩ** (místo 120 Ω, stejný footprint) → výstup LMK na modulu viz „Výstupy LMK00804B“ níže (27. 11.: 3× 110 Ω paralelně). Hodnotu v KiCadu desky FPGA změní uživatel (soubory KiCad needitovat).
- **Zjednodušení:** žádný další blok se nevypouští (vstup C, detektory, AC vazba i filtr zůstávají).
- **AD8317:** uživatel vloží PDF do `datasheets/`, pak ověřit a doplnit list 7.
- **Cena** ~190–225 USD přes LCSC **vyhovuje**.
- **Nízké kmitočty (dotaz):** vazba DC měří i 0,5 Hz (celá cesta DC, reciproké měření, hradlo ≥ perioda); u pomalých hran filtr 97 kHz a hystereze 16–55 mV. AC v 1 MΩ do 0,16 Hz (při 0,5 Hz fáze ~18°, jen kmitočet), AC v 50 Ω od 1,6 kHz. Úroveň pod 2,8 kHz jen prahovým sweepem.

- **÷4 (U109/U209) osadit** (27. 11., uživatel souhlasí s +10 USD): pojistka, dokud FPGA neprokáže 350 MHz přímo; pak lze v sérii neosadit. Samostatný 50Ω atenuátor se nepřidává (útlum ÷10 v 50 Ω už je; přizpůsobení řešit kapacitou uzlu ≤ 5 pF a L101/L201).

- **Oprava 27. 11.: dělení A/B = ÷1, C = ÷16** (zadání uživatele). ÷4 U109/U209 se NEOSAZUJE, zůstává jen footprint jako záloha pro případ, že FPGA nezvládne 350 MHz přímo. Cena zpět ~285 USD DigiKey / ~185–215 USD LCSC. Kmitočet, interval A–B i děje A/B jdou celé přes ÷1, rozsah 200–350 MHz podmíněn FPGA (dnes změřeno do 200 MHz) a LMK00804B (350 MHz na mezi).

- **÷4 na A/B jako osazovací varianta (27. 11.):** U109/U209 jsou paralelní odbočka z výstupu komparátoru do D3 EP57; cesta ÷1 (D0/D1) zůstává vždy. Neosazeno = D3 prázdný, žádný bypass není potřeba; osazeno = firmware nad ~200 MHz volí D3. Výchozí kusovník: neosazeno. U109 umístit hned u EP57 (krátký pahýl).
- **50Ω atenuátor: ne** (útlum ÷10 v 50 Ω už je; přizpůsobení řešit kapacitou uzlu ≤ 5 pF a L101/L201, doplnit až podle měření prototypu).

### Verze 10 (27. 11. 2026, rozhodnutí uživatele): bez MC100EP57

- **EP57 (U107/U207) vypuštěn** (~10,5–13 USD/ks, TSSOP-20 aktivní, QFN ukončený). Cesta: komparátor → relé K107/K207 → Y zakončení → LMK00804B → SMA.
- **Volba hrany ↑/↓ ve FPGA** (XOR v LUT před TDC, jako dnes `SET_CONFIG 0x09` pro kanál B; rozšířit na oba kanály). Rozdíl zpoždění ↑/↓ kalibrovat přes K_CAL.
- **Vstup C do kanálu B relé K207** (G6K-2F, DPDT, přepíná pár P/N: NC = komparátor B, NO = C÷16 z U304). V kanálu A **K107 stejné, bez cívky** (stejná cesta kvůli symetrii). Cívka K207 z U603 GPA0 přes U609 IN3. ⚠️ HF vlastnosti G6K do 350 MHz neudány → změřit na prototypu.
- **÷4 (U109/U209) a vstup D3 odpadají**; dělení A/B = ÷1, C = ÷16. 350 MHz přímo do FPGA (podmíněno FPGA a LMK00804B na mezi).
- **VCCO komparátorů A, B z +3V3_ECL** (VOH 2,2 V ≤ VDD − 0,85 V vstupu LMK00804B `[D]`, rezerva 0,25 V, stejná větev); s 3,57 V by bylo 2,47 V > 2,46 V. Polovina C (U203 B) dál +3V57_CO (budí EP33, VIHCMR ≥ 2,0 V). Y zakončení u LMK: 2× 49,9 Ω + **47 Ω** (uzel 1,3 V).
- **Výstupy LMK00804B Q0 + Q1 + Q2 paralelně přes 3× 110 Ω** (R172/R173/R177) do J102, **Q3 přes 43,2 Ω (R176) na U.FL J103 (měření)** (změna 27. 11., dřív 2× 68 Ω a Q2 na měření): zdroj 39–46 Ω, simulace 350 MHz, R19 1 kΩ, koax 1,5 ns, nejhorší Ro 28 Ω: H 2,54 V / L 0,62 V, bez podběhu (2× 68 Ω: 2,51 / 0,64; 1× 33 Ω: 2,36 / 0,76; 4× 150 Ω: 2,55 / 0,60, tedy čtvrtý výstup nic nepřináší a přišli bychom o měřicí bod). 200 MHz: H 2,95 V, L 0,08 V, přeběh do 3,38 V. Skew výstupů ≤ 35 ps (max) a aditivní jitter 0,04 ps RMS (125 MHz) `[D]`: datasheet na počtu zapojených výstupů nezávisí, skew je statický posuv a na frekvenci ani interval A–B nemá vliv (A a B mají každé svůj LMK). **U.FL měření: je-li neosazen, vypustit i R176** (datasheet kap. 10.6.2: nepoužitý výstup nechat bez trasy). R176 dát těsně k pinu 10. Odpory 110 Ω a 43,2 Ω 0402.
- Odpadá: 2× EP57, zakončení Y na vstupu EP57 (R141–R143, R241–R243, R247–R249), děliče SEL (R161–R164, R261–R264), U109/U209. Úspora ~15–20 USD (cena ~270–275 USD DigiKey, ~180–205 USD LCSC [O]) a ~0,1 A z +3V3.

### Funkční revize schématu v10 (28. 11. 2026, rozhodnutí uživatele)

- **+5V4 → +5V3 (5,31 V):** R802 22,7 kΩ → **23,2 kΩ** (R801 100 kΩ, obě 1 %). S VFB LMR33630 0,985–1,015 V `[D]` a 22,7 kΩ
  vycházelo nejhůř 5,58 V, nad doporučeným VIN max. 5,5 V LM27762 `[D]` (abs. 5,8 V). Nově nejhůř 5,15–5,48 V; LDO ±4,99 V má
  dropout 45 mV při 100 mA `[D]`, relé G6K (cívka 5 V) beze změny. **Nahrazuje R04** z revize 26. 11. (5,40 V s odpory 0,1 %),
  které se do schématu nedostalo. Hladina přejmenována na `+5V3` (název = napětí, `ZAPOJENI.md` list 8).

### Verze 11 (28. 11. 2026, zadání uživatele)

- **Druhý vstup do GHz:** kanál **C** se napojuje do **A** (relé K107 přepíná páry P/N komparátoru A a C÷16, komparátor = druhá polovina U103), dřívější vstup C do B je přejmenován na **D**
  (U203B, K207). Obě poloviny čipů LMH7322 jsou tak využité, polovina „rezerva U103B“ zaniká. Každý vstup má SMA 50 Ω, klamp, AD8317, 2× MC100EP33 s Y zakončením a vlastní prahový zesilovač.
- **Zdroje, které kanál D vyčerpal:** MCP4728 má 4 výstupy → **TH_C a TH_D sdílí jeden výstup DAC** (TH_CD_DAC), prahové zesilovače jsou dva; ADS1115 má 4 vstupy → **AIN3 = DET_D**,
  hlídání +5V3 zrušeno (PG měničů zůstává). Obojí potvrdil uživatel.
- **Napájení +3V57_CO** (TLV75901P, 1 A) nově napájí VCCO obou komparátorů C a D (oba dříve nezávislé části čipů): odběr ≈ 2 × 0,13 A, ztráta ≈ 0,4–0,5 W při 80 °C/W: přípustné, ověřit teplotu.
- **Struktura schématu:** soubory podle kanálu (`vstup_a/b/c/d`, `komparator_a/b`, `kalibrace`), ne list použitý víckrát. Důvod: napájení u součástky jen napájecím symbolem (symbol nejde měnit podle instance),
  globální návěští (vlajky s ohrádkou) jsou jedinečná, propojené vývody listů se jmenují stejně. Kořen je A3.
- **Kalibrace K_CAL** je samostatný list; `CAL_A`, `CAL_B` jsou globální návěští (jeden zdroj, dva listy).
- **Jména vývodů listů = jména sítí:** `OE` → `OE_OUT`, `HYS1` → `HYS_A1` (`HYS_B1`), `DET` → `DET_A`, `CMP` → `CMP_A` / `CMP_B`, `K_CAL` … `K_FLT` → `K106_D` … `K105_D`, `K_SEL` → `K107_D` / `K207_D`, `VREF` → `VREF1024`.
- **Nový výstup HYS_D** na U602 GPB7 (dosud volný); HYS_C = S4 komparátoru A, HYS_D = S4 komparátoru B. Pull-down síť RN606 (6. pack) pro REL_FLT_A/B a OE_OUT.

## Audit 29. 11. 2026 (`AUDIT_2026-11-29.md`)

| Bod | Rozhodnutí | Důvod |
|---|---|---|
| 1 | **BAV199** (D181, D281) z BIN k ±5V_X, osazené; R181 zůstává 33 Ω | BUF802 HBM ±1 kV; 100 Ω by s 4,4 pF dal pól 360 MHz |
| 2 | FB801, FB811 **BLM31KN601SN1L** (1206, 2,9 A), FB812 **BLM18KG601SN1D** (0603, 1,3 A) | proudová rezerva perel |
| 3 | VBUS **jen 12 V** (do 15 V), TVS **SMAJ18A** | Vc 29,2 V < C801 35 V < LMR33630 38 V; deska STM má 12 V |
| 5 | Sériové **22R1** za SY89874U, od 2. auditu za společným kontaktem K107/K207 (R148/149, R248/249) | VIH na LMK00804B 2,03 V místo 2,415 V; AC vazba nejde (Y zakončení bez předpětí) |
| 6 | Beze změny, FW drží práh ×1 uprostřed signálu | rozdíl vstupů 1,67 V ≪ abs. max. |
| 7 | Zesilovače prahu **100 k / 49,9 k / 33 nF** | zátěž VREF1024 25 kΩ, přeslech ≈ 0,02 mV |
| 8 | **+3V57_CO zrušeno**, VCCO C/D z +3V3_ECL | −6 dílů, ≈ −0,6 W |
| 9 | DET_A/B: R641/R642, C703/C713 zrušeny, C641/C642 10 nF | odezva 0,6 ms, menší chyba zisku |
| 10 | Pull-upy PG zůstávají | uživatel |
| 11 | AD8307 z **+3V3_D** | výstup < 3,6 V (ADS1115), oddělení od relé |
| 12 | WP 24LC256: R615 pull-up + **JP601**; nastavení ve flash desky STM | ochrana kalibrace |
| E96 | 909k / 113k (÷9,947, kalibrace), 806k, Rβ 20k0 | všechny hodnoty v E24/E96 |

## Druhý audit 29. 11. 2026 večer

| Bod | Rozhodnutí | Důvod |
|---|---|---|
| N1 | **−5V_A/B = −4,72 V** (R833/R843 287k), +4,99 V beze změny; **VDD TMUX6112 z VBUS** přes 4k7 + BZX84C10 | rozbor okna: rezerva pumpy LM27762 (≤ 4,72 V) proti rozkmitu BUF802 ke klampu (≥ 4,63 V); TMUX6112 VDD − VSS ≥ 10 V |
| N2 | FW: při C_SEL / D_SEL parkovat komparátor A / B | přeslech přes kapacitu kontaktů K107/K207 |
| N3 | Max. vstup C/D **+30 dBm** (abs. max. MADL +33 dBm); 1–10 MHz zkouška na prototypu | DS MADL jen 10 MHz–6 GHz |
| N4 | zrušeno | EXP_INT_J už chrání U610 USBLC6-2SC6 (nález byl chybný) |
| N5 | Vlastní symboly BAV199 (A1/K2/K1A2) a jednosměrné SMAJ18A (K/A) | čitelnost polarity |
| N6 | 22R1 přesunuty za společný kontakt K107/K207 | rezerva VIH i pro A/B, počet dílů beze změny |
| N7 | DS doplněny do `datasheets/`: MCP23017, 24LC256, TLV755P, AD8307, USBLC6-4, BLM31KN, BZX84C | ověření rozhraní |
| ESD J601 | **U608 USBLC6-4SC6 a U610 USBLC6-2SC6 zrušeny** (uživatel 29. 11.) | J601 je propojen kabelem uvnitř přístroje; sériové 1 kΩ R624–R626 zůstávají |
| N1 VDD TMUX | **zenerka BZX84C10 + 4k7 z VBUS** potvrzena (uživatel) | VBUS 12–15 V i impulz 29 V: Iz 0,4–3,9 mA, Pz ≤ 41 mW; VDD − VSS ≈ 14,7 V; ±5 V by bylo na mezi DS (10 V), s −4,72 V pod ní |
