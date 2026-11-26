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
| Detektory A, B: AD8307 místo LT5537 (návrh) | ⬜ čeká na PDF LT5537 | LT5537 datasheet se nepodařilo stáhnout; AD8307 ověřen ve v5, 92 dB |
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
| SY89871U zatím **ne** | návrh | ušetřil by EP11 a 2× EP33, ale datasheet nejde ověřit (web Microchip blokuje stažení); NB6L239 je ukončený |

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
