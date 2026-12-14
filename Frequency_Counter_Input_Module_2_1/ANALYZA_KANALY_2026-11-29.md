# Rozbor kanálů A, B, C, D: nejlepší parametry s ohledem na cenu (29. 11. 2026)

> **Konečné rozhodnutí 29. 11. večer (uživatel): C a D zůstávají s LMH7322** (strop ≈ 2 GHz, citlivost do stovek MHz ≈ −38 dBm, bez dalších nákladů). ADCMP582 níže je jen zvážená varianta. Zváženy také TI TLV3801 (≈ 3 GHz, ofset ±0,5 mV, 0,09 W, 2,9–5,2 USD, ale napájení jen 5,25 V celkem → ±2,5 V, vstup ≥ VEE + 1,5 V, rozdíl ±1,5 V, pevná hystereze 2 mV; modul ≈ 316 / 216 USD) a ADI HMC674LP3E (9,3 GHz, 85 ps, 32–48 USD, nejistá dostupnost, +3,3 V / −3 V; modul ≈ 395 / 275 USD). Jako nejvhodnější alternativa pro budoucí verzi vyšel ADI ADCMP567 (dvojitý, ≈ 2,5 GHz, 250 ps, ±5 V, min. strmost 5 V/µs, rozdíl vstupů ±5 V, ≈ 5–13 USD za C i D; ověřit VEE min. −4,96 V a sklad). Ochrana vstupů (MADL-011021 + BAT15, +33 dBm) platí i s LMH7322.

Podklad: datasheety v `datasheets/` (LMH7322, ADCMP580/581/582 Rev. B, SY89874U DS20006108B, HMC433 v04.0410, NB7V52M Rev. 5, LMK00804B, AD8317), schéma v11 a ceny z vyhledávání u distributorů 29. 11. 2026. Značky: `[D]` datasheet, `[O]` výpočet nebo odhad, `[?]` ověřit na prototypu.

## 1. Zadání a rozhodnutí uživatele

| Otázka | Rozhodnutí |
|---|---|
| Strop C/D | **3,2 GHz** (varianta do 8 GHz zvážena a zamítnuta, kap. 4) |
| C a D | **obě stejné, s nastavitelným prahem** (ADCMP582 → SY89874U) |
| Buffer | A/B ponechat BUF802; C/D bez bufferu a bez předzesilovače |
| Spodní mez C/D | stačí mez daná strmostí; firmware hlídá, pod mezí měří A/B |
| Signály na C/D | sinus, obdélník a hodiny, impulzy s malou střídou; pulsní RF až ve verzi se silnějším FPGA (`TODO.md`) |
| LMH7322 pro A/B | každý kanál ve vlastním pouzdře (oddělené napájení, bez přeslechu A↔B na čipu) |
| Práh C/D | **±0,25 V hardwarem** (zesilovač prahu ÷4) |
| Hystereze C/D | pevná ≈ 4 mV + jeden přepínaný stupeň ≈ 20 mV přes stávající spínač S4 (linky HYS_C, HYS_D) |
| Práh C a D | jeden společný výstup DAC (TH_CD_DAC) jako dnes |
| Max. vstup C/D | +15 dBm jako dnes; **doplněno 29. 11.: omezovač MADL-011021 před klampem → +33 dBm** (ve schématu) |
| Rozpočet | do ≈ 350 / 260 USD |
| Vypínání větví C/D | ne |

## 2. Co omezuje celý řetěz

* **Pin FPGA:** 200 MHz (pracovní předpoklad, změřit, `TODO.md`). Poměr dělení se proto řídí stropem vstupu: 3,2 GHz potřebuje ÷16.
* **Rozlišení reciprokého čítače na poměru dělení nezávisí.** Určuje ho TDC (5–35 ps `[M]`) a doba hradla. Velký poměr (÷32 až ÷128) má smysl jen pro vyšší vstupní kmitočet.
* **Jitter komparátoru je pod rozlišením TDC:** LMH7322 0,57 ps, ADCMP582 0,2 ps `[D]`. U A/B tedy rychlejší komparátor měření nezlepší.

## 3. Kanály A a B: beze změny zapojení

BUF802 + OPA140 (vstup 1 MΩ / 50 Ω, ÷10, AC/DC, filtr 97 kHz) → LMH7322 (každý kanál vlastní pouzdro) → K107 / K207 → LMK00804B → SMA do FPGA.

| Kandidát | Proč ne |
|---|---|
| ADCMP582 i pro A/B | +54 až +97 USD za 4 kusy. Požaduje strmost vstupu ≥ 50 V/µs `[D]`, ale A/B pracují od DC a mají filtr 97 kHz právě pro pomalé signály. Rychlost a jitter se kvůli pinu FPGA a TDC neprojeví. |
| A + B v jednom LMH7322 | −10 až −12 USD, ale A a B by sdílely čip i větev ±5 V. Přeslech mezi startem a stopem intervalu A→B. |

**Strmost a kmitání (LMH7322):** datasheet neudává nejmenší strmost. Varuje ale, že při pomalém průchodu prahem výstup přepíná na šumu a kmitá (kap. „Hysteresis & Oscillations“) a že hystereze tomu brání `[D]`. Pravidla pro firmware:

* Hystereze 0 jen tehdy, když je strmost π·f·Vpp ≥ 50 V/µs a filtr 97 kHz je vypnutý (stejné kritérium jako u ADCMP582, s rezervou).
* Jinak je hystereze vždy ≥ 3,5 mV; při zapnutém filtru ≥ 16 mV (filtr zpomalí hrany na ≈ 0,6 V/µs na 1 V).
* Nečinný kanál: hystereze ≥ 3,5 mV a práh mimo nulu, aby výstup nekmital na šumu.

## 4. Kanály C a D: porovnání variant

| Varianta | Strop | Citlivost | Práh, hystereze | Navíc za 2 kanály | Verdikt |
|---|---|---|---|---|---|
| Dnes: LMH7322 → SY89874U | ≈ 2 GHz `[D]` | ≈ −38 dBm do stovek MHz, ≈ −16 dBm při 2 GHz | ano | 0 | strop nestačí |
| **ADCMP582 → SY89874U** | **3,2 GHz** (dělička `[D]`) | −38 dBm od 2 GHz, níž podle strmosti (kap. 6) | ano | **+37 až +49 USD** | **zvoleno** |
| ADCMP582 → NB7V52M ×2 (÷4) → SY89874U | ≈ 6 GHz (toggle ADCMP582 12,5 Gb/s) | jako výše | ano | ≈ +130 USD | drahé; NB7V52M je klopný obvod D (2× na ÷4), 1,8/2,5 V |
| ADCMP582 → HMC433 → SY89874U | – | – | – | – | nefunguje: výstup ADCMP582 (≈ −4 dBm) je pod minimem HMC433 pro 6–8 GHz (−3 dBm `[D]`) |
| HMC433E (÷4) přímo na vstupu → SY89874U | 8 GHz, sinus od 0,2 GHz `[D]` | jen −12 dBm (1–6 GHz), −3 dBm (6–8 GHz) `[D]` | ne | ≈ +20 USD | strop 3,2 GHz uživateli stačí; bez prahu |
| MMIC +16 dB + HMC433E → SY89874U | 8 GHz | ≈ −28 dBm `[O]` | ne | ≈ +25 až +31 USD | jako výše; volba pro verzi do 8 GHz |
| HMC862A (÷1/2/4/8, 0,1–24 GHz) | dle komparátoru | – | – | ≈ +76 USD | jen nad 8 GHz (10,368 GHz) |

**Proč ADCMP582:** jediná varianta, která do 3,2 GHz zachová nastavitelný práh a hysterezi (impulzy s malou střídou). Napájí se z ±5 V jako dnes, má vnitřní zakončení 50 Ω (zde nevyužité), výstup PECL přímo do SY89874U a jitter 0,2 ps `[D]`. Cena: Mouser 24,72 USD (1 ks), 18,31 USD při větším odběru, DigiKey 30,18 USD; skladem ≈ 2 000 ks.

## 5. Zvolené zapojení C/D (návrh pro schéma)

| Část | Zapojení | Podklad |
|---|---|---|
| Komparátor | U{n}05 ADCMP582BCPZ (LFCSP-16 3×3, EP 1,3 mm, footprint `Package_CSP:LFCSP-16-1EP_3x3mm_P0.5mm_EP1.3x1.3mm`), EP nezapojen (DS: kovová ploška není spojena s obvodem) | DS str. 8, 15 |
| Napájení | VCCI (5, 16) ← +5V_A (C) / +5V_B (D), VEE (13) ← −5V_A / −5V_B, VCCO (9, 12) ← **+3V3_ECL** (DS: VCCO 2,5–5 V), GND (15); 3× 100 nF u vývodů | DS tab. 1, kap. „Power supply“ |
| Vstup | VP (2) ← uzel C (R301 59 Ω + klamp + odbočka AD8317 jako dnes), VTP (1) volný (vnitřní 50 Ω nevyužito, uzel 50 Ω drží R301 ∥ odbočka) | proud vstupu 15–30 µA × 50 Ω ≤ 1,5 mV |
| Práh | VN (3) ← TH_C přes 100 Ω, VTN (4) volný; zesilovač prahu **÷4**: R{n}61, R{n}63 = 4,99 kΩ místo 10 kΩ → TH = (DAC − 1,024 V)/4 = **±0,256 V, krok 0,125 mV** | rozdíl vstupů ≤ 1,3 V (klamp) + 0,26 V = 1,56 V < 2 V `[D]` |
| Hystereze | HYS (14) → 3,01 kΩ → VEE trvale (≈ 4 mV) a HYS → 1,21 kΩ → S4 TMUX6112 → VEE (s Ron 120–400 Ω celkem ≈ 1 kΩ, ≈ 20 mV); odpor přímo u vývodu HYS, spínač až za ním (kapacita na HYS zhoršuje jitter) | DS obr. 28, kap. „Comparator hysteresis“ |
| Latch vypnut (režim porovnávání) | VTT (8) → 75 Ω → GND + 100 nF; LE (7) ← 100 Ω ← +3V3_ECL; ~LE (6) ← 301 Ω ← +3V3_ECL → VTT 1,37 V (≈ VCCO − 2 V), LE 2,02 V, ~LE 1,65 V, rozdíl 0,37 V (DS: rozsah VCCO − 1,8 … VCCO − 0,8 V, rozdíl 0,2–0,5 V), 18 mA | DS tab. 1, kap. „Using/disabling the latch“ `[O]` |
| Výstup | Q (11) → IN (12), ~Q (10) → ~IN (9) SY89874U; zakončení vnitřní 50 Ω k VT, VT → R{n}44 49,9 Ω → GND + C{n}44 10 nF jako dnes | DS ADCMP582: 50 Ω k VCCO − 2 V |
| Nevyužitá polovina LMH7322 (U103B, U203B) | IN+ → GND, IN− → dělič 10 k / 1 k z +5V_X (≈ +0,45 V, rozdíl < 1,5 V, bez proudu do ochranných diod), LE/~LE odpory zůstanou, VCCO → +3V3_ECL, výstupy, RHYS a RHREF volné | DS LMH7322 str. 15 |
| Zrušit | **U805 TLV75901 s R851, R852, C851, C852, síť +3V57_CO a její testovací bod**; R{k}23 22k1 | VCCO ADCMP582 i nevyužité poloviny je 3,3 V |

Linky beze změny: HYS_C (U602 GPB3), HYS_D (U602 GPB7), DIV_x, RST_x16, C_SEL, D_SEL. Vstupní ochrana (klamp BAT15, R301 59 Ω) a detektor AD8317 zůstávají.

## 6. Rozsah úrovně, ve kterém C/D měří (sinus)

Spodní mez je větší z: (a) hystereze 4 mV + 2× chyba prahu po kalibraci + šum ≈ 8 mV š-š (−38 dBm), (b) strmost π·f·Vpp ≥ 50 V/µs `[D]`. Horní mez +15 dBm byla mez ochrany samotného klampu BAT15; **od 29. 11. s omezovačem MADL-011021 snese vstup +33 dBm** a kanál počítá i omezený signál (horní mez v tabulce tedy platí pro nezkreslený rozsah, ne pro poškození).

| Kmitočet | Dnes LMH7322 | ADCMP582 |
|---|---|---|
| 10 MHz | −38 … +15 dBm | +8 … +15 dBm |
| 30 MHz | −38 … +15 dBm | −1,5 … +15 dBm |
| 100 MHz | −38 … +15 dBm | −12 … +15 dBm |
| 300 MHz | −38 … +15 dBm | −21,5 … +15 dBm |
| 1 GHz | ≈ −30 … +15 dBm `[O]` | −32 … +15 dBm |
| 2 GHz | ≈ −16 … +15 dBm `[D]` | −38 … +15 dBm |
| 3,2 GHz | neměří | −38 … +15 dBm `[O]` |

* Úroveň (AD8317): −39 … +11 dBm na konektoru, nezkreslený signál do ≈ +9 dBm (začátek klampu ±0,9 V).
* Obdélník, hodiny a impulzy: od DC, pokud mají hrany ≥ 50 V/µs (např. 100 mV za 2 ns). Práh ±0,256 V.
* Pod mezí strmosti a do 200 MHz měří A/B (−38 dBm). Pásmo 200–300 MHz pro signály slabší než ≈ −20 dBm zůstane nepokryté.

## 7. Pravidla firmwaru proti kmitání (C/D)

1. Strmost: Vpp z AD8317 a f z čítače dají S = π·f·Vpp. Při S < 50 V/µs je výsledek C/D neplatný a firmware nabídne A/B.
2. Hystereze C/D nikdy není nulová (pevný odpor 3,01 kΩ). Vyšší stupeň (≈ 20 mV) firmware zapne u modulovaných nebo zarušených signálů, při S blízko meze a při nestabilním počtu impulzů.
3. Nečinný C/D: práh +0,25 V (konec rozsahu), dělička v resetu (RST_x16 = 0), jako dnes.
4. Skutečnou hysterezi a ofset (±10 mV max. `[D]`, posun od vstupního proudu ≈ 3 mV) změří samokalibrace sweepem prahu.

## 8. Cena a příkon

| Změna | A [USD] | B [USD] |
|---|---|---|
| + 2× ADCMP582BCPZ | +49,44 | +36,62 |
| + pasivní (blokování 3×, VTT a latch 3 R + 1 C, hystereze 2 R, zakončení nevyužitých polovin 2 R; na čip) | +0,40 | +0,20 |
| − U805 s okolím, R{k}23 | −0,60 | −0,25 |
| **Rozdíl** | **≈ +49** | **≈ +37** |
| **Modul** | **≈ 345** | **≈ 243** |

Příkon na kanál C/D: ADCMP582 ≈ 0,30 W + latch 0,06 W, nevyužitá polovina LMH7322 ≈ 0,19 W; dnes polovina LMH7322 0,29 W + ztráta LDO 0,075 W. Rozdíl ≈ +0,19 W na kanál, celkem **≈ +0,4 W** (modul ≈ 4,0 W typicky `[O]`). Na +3V3_ECL přibude ≈ 150 mA (VCCO ADCMP582, latch, nevyužité poloviny), celkem ≈ 0,41 A: perla FB811 musí mít jmenovitý proud ≥ 1 A.

## 9. Otevřené body

* [?] Statické zapojení latche ADCMP582 (DS popisuje výslovně jen ADCMP580/581): ověřit na prototypu, že komparátor po zapnutí porovnává.
* [?] Citlivost ADCMP582 při 3,2 GHz a průchod klampem BAT15 (kapacita) — změřit PSV a citlivost.
* Perla FB811 ≥ 1 A, oteplení ADCMP582 (θJA 70 °C/W × 0,36 W ≈ +25 °C).
* Pulsní RF, šířka pulsu a špičkový výkon: verze se silnějším FPGA (`TODO.md`).
* Varianta do 8 GHz (MMIC + HMC433E), kdyby byla potřeba pásma 5,7 GHz: kap. 4.

## Zdroje

[ADCMP582 (ADI)](https://www.analog.com/en/products/adcmp582.html), [ADCMP582 DigiKey](https://www.digikey.com/en/products/detail/analog-devices-inc/ADCMP582BCPZ-RL7/1218184), [ADCMP582 Mouser](https://www.mouser.com/c/semiconductors/amplifier-ics/analog-comparators/?series=ADCMP582), [SY89874U DS](http://ww1.microchip.com/downloads/en/DeviceDoc/SY89874U-2-5-GHz-Any-Diff-In-to-LVPECL-Prog-Clock-Divider-Fanout-Buffer-DS20006108B.pdf), [HMC433E DigiKey](https://www.digikey.com/en/products/detail/analog-devices-inc/HMC433E/5359939), [HMC433E Arrow](https://www.arrow.com/en/products/hmc433e/analog-devices), [HMC434E Mouser](https://www.mouser.com/en/ProductDetail/Analog-Devices/HMC434E?qs=3izLlwrMQ7l9w%2FaaMvbNpA%3D%3D), [HMC862ALP3E Mouser](https://www.mouser.com/ProductDetail/Analog-Devices/HMC862ALP3E?qs=JeIcUl65ClBGwj3wYTXQsA%3D%3D), [NB7V52MMNG DigiKey](https://www.digikey.com/en/products/detail/on-semiconductor/NB7V52MMNG/NB7V52MMNGOS-ND/2003325), [NB7V33M onsemi](https://www.onsemi.com/products/timing-logic-memory/clock-data-distribution/arithmetic-functions/nb7v33m?pdf=Y).
