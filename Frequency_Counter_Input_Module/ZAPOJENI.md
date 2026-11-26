# Zapojení vstupního modulu (verze 7)

Verze 7 (26. 11. 2026) vychází z kritické revize v6 (`REVIZE_2026-11-26.md`) a rozhodnutí v `ROZHODNUTI.md`.
Kanál A má označení 1xx, kanál B 2xx, vstup C 3xx, řízení 6xx, detektory 7xx, napájení 8xx. Verze 5 je v historii gitu.
Značky: `[D]` přečteno v PDF datasheetu (u nových obvodů 26. 11. 2026, u převzatých z v5 tehdy), `[O]` výpočet, `[?]` ověřit.

## List 1: bloky

```
BNC A ─K106 CAL─K101 AC/DC─┬─K102 50Ω─K104 ÷10─síť α─BUF802+OPA140─┐
                           └ (2× 100 Ω 1 W)                         ├─ U103a LMH7322 (A) ─┬─ U107 EP57 D0/D1 (A↑/A↓)
                                               práh TH_A ───────────┘                       │
SMA C ─50 Ω─klamp───────────────────────────── U103b LMH7322 (C) ─ U301 EP11 ┬ Q0 ─ U302 EP11 ┬ U107 D2 (C÷1)
                                               práh TH_C                     │                └ U207 D2 (C÷1)
                                                                             └ Q1 ─ U303 EP33 ÷4 ─ U304 EP33 ÷4 ─ U305 EP11 ┬ U107 D3 (C÷16)
                                                                                                                              └ U207 D3 (C÷16)
BNC B ─(stejně jako A)─────────────────────── U203a LMH7322 (B) ─ U207 EP57 D0/D1 (B↑/B↓)
U107 EP57 ─ U108 LMK00804B ─ 43,2 Ω ─ OUT A (pin A FPGA)      U207 EP57 ─ U208 LMK00804B ─ 43,2 Ω ─ OUT B (pin B FPGA)
```

Výběr pinu A: A↑ / A↓ / C÷1 / C÷16; pinu B: B↑ / B↓ / C÷1 / C÷16 (dělení V5). Současně tedy A+B, A+C, C+B.
Jednorázové děje a interval vždy ÷1 (do 200 MHz, strop pinu FPGA). C má jen sklon ↑.

## List 2: vstupní cesta kanálu A (B shodně, 2xx)

Všechna relé jsou **monostabilní Omron G6K-2F-Y 5 VDC** `[D]`: cívka 237 Ω, 21,1 mA, sepne ≤ 80 % (4,0 V), max. 150 % (7,5 V),
přepnutí ≤ 3 ms, kontakt 100 mΩ, 60 V DC / 1 A. **Klidová poloha (bez proudu) = bezpečný stav**: BNC, DC, 1 MΩ, ÷10.

| Součástka | Hodnota | Poznámka |
|---|---|---|
| J101 | BNC 50 Ω | |
| K106 | G6K-2F-Y 5 V, K_CAL | klid: BNC; sepnuto: CAL_A (list 7) |
| K101, C101 | G6K-2F-Y; 100 nF X7R ∥ 1 nF C0G, 100 V | klid: kontakt přemosťuje C101 (DC); sepnuto: AC |
| K102, R101, R102 | G6K-2F-Y; 2× 100 Ω 1 % 2512 (1 W) paralelně k GND | sepnuto: zakončení 50 Ω (2 W, vstup max. 0,5 W ≈ +27 dBm) `[O]` |
| K104 | G6K-2F-Y, oba kontakty | klid: ÷10 v cestě; sepnuto: ×1 |
| R106, C106 + CT106 | 900 kΩ 0,1 % 1206; 2,2 pF + trimr 1–5 pF | horní člen ÷10 (beze změny z v5) |
| R107, C107 | 111 kΩ 0,1 %; 33 pF C0G | dolní člen ÷10 |
| Rα2, Rα1 | 800 kΩ 0,1 % 1206, 200 kΩ 0,1 % | síť α = 0,2 a zakončení 1 MΩ |
| U101, U102 a síť | BUF802RGT + OPA140 | kompozitní smyčka podle obr. 8-1 DS BUF802 `[D]`, hodnoty beze změny z v5 (list 3 v5): C301 330 pF, R301 33 Ω, R302 10 MΩ, R304 35,7 kΩ, Rβ 80,6 k / 20,5 k + RV 1 k, CF 56 pF, R303 2 k, C302 100 pF, klamp CLH/CLL ±1,2 V |
| R701, R702 | 953 Ω, 49,9 Ω | odbočka k detektoru z výstupu bufferu (list 7) |
| R108 | 49,9 Ω 0402, trvale v sérii | výstup bufferu → IN+ LMH7322; s ~2 pF vstupu pól ~1,6 GHz `[O]`, tlumí zákmity; Ib 2,6 µA × 50 Ω = 0,13 mV |
| **K105, C108** | G6K-2F-Y 5 V; 33 nF C0G 50 V 0805 | **filtr pro nízké kmitočty**: sepnuto = C108 z uzlu IN+ k GND → RC 49,9 Ω × 33 nF, **f−3dB ≈ 97 kHz** `[O]`; klid = filtr vypnut. Relé místo analogového spínače: Ron spínače 120–400 Ω by s C k zemi omezil útlum filtru na HF na ~−2 dB, kontakt relé 0,1 Ω `[D]` ne |

Filtr snižuje šum bufferu √(pásmo)-krát → citlivost pro pomalé signály ~3–4 mV š-š `[O]` (šum komparátoru DS neuvádí `[?]`, změřit).
Filtr posune zpoždění hrany (fáze RC) → firmware s filtrem zakáže interval a korekci zpoždění, kmitočet a perioda jdou.

Pásmo v režimu 50 Ω: zdroj 50 Ω ∥ zakončení 50 Ω = 25 Ω proti ~8 pF uzlu → ~800 MHz `[O]`; cesta je omezena pinem FPGA na 200 MHz.
PSV 50 Ω při 200 MHz ≈ 1,5–1,6 `[O]` (8 pF ≈ 100 Ω) — změřit VNA.
Kapacita kontaktů relé při 200 MHz: výrobce neudává `[?]` → změřit na prototypu (PSV, útlum); do 200 MHz se nečeká problém.

## List 3: komparátory LMH7322 (U103 = A + C, U203 = B + rezerva)

LMH7322SQ/NOPB, WQFN-24 `[D]` (TI SNOSAU8I). Piny části A / B: VCCOA 1, 22 / VCCOB 18, 21; LEA 2, LE̅A 3 / LEB 17, LE̅B 16;
VEEA 4 / VEEB 15; VCCIA 5 / VCCIB 14; RHYSA 6 / RHYSB 13; INA− 7, INA+ 8 / INB+ 11, INB− 12; RHREFA 9 / RHREFB 10;
QA 23, Q̅A 24 / QB 20, Q̅B 19; DAP = VEE (spojit na VEE plochou, ne jen přes DAP).

| Pin | Zapojení | Důvod `[D]` |
|---|---|---|
| VCCI | +5V_A (U103), +5V_B (U203) | VCCI − VEE = 10 V ≤ 12 V; vstupní rozsah VEE − 0,2 … VCCI − 1,5 = −5,2 … +3,5 V |
| VEE | −5V_A / −5V_B | DAP a oba VEE pinem na plochu VEE |
| VCCO | **+3V57_CO** (TLV759P, list 8) | VOH = VCCO − 1,1 V = 2,47 V, VOL = VCCO − 1,5 V = 2,07 V; EP11/EP57 chtějí horní stranu 2,0–3,3 V a rozkmit ≥ 150 mV `[D]` → rezerva 0,47 V |
| LE / LE̅ | LE přes 10 kΩ na VEE, LE̅ přes 10 kΩ na VCCO | trvale průchozí (str. 15 DS) |
| IN+ (A, B) | výstup bufferu BUF802 | |
| IN+ (C) | uzel vstupu C (list 4) | |
| IN− | práh TH_x přes 100 Ω (list 5) | |
| RHYS–RHREF | odpory přes TMUX6112 (list 5) | hystereze obr. 16 |
| výstupy | dif. pár 50 Ω na přijímač, zakončení Y u přijímače: 2× 49,9 Ω do uzlu, uzel 56 Ω k GND (1,57 V = VCCO − 2) | proudy 18 / 10 mA, max. 25 mA `[D]` |
| nepoužitá část U203 (B) | IN+ 10 kΩ k GND, IN− 10 kΩ k +0,5 V (dělič z +5V_B), výstupy bez zátěže, RHYS volný, LE/LE̅ jako výše | výstup stojí, emitorový sledovač bez zátěže nebere proud |

Vlastnosti `[D]`: zpoždění 700 ps, rozptyl 75 ps (překmit 20→100 mV) / 5 ps (100 mV→1 V), strmost 50 ps, souhlasné 24 ps, jitter 0,57 ps ef.,
toggle 3,9 Gb/s, min. pulz 260 ps, Vos ±8 mV (12 µV/°C), Ib −2,6 µA, ICCI 6,3 + ICCO 15,8 mA na část.
Ochrana vstupu: 250 Ω v sérii a diody mezi bázemi; nad ~1,5 V rozdílu tečou do vstupů mA (obr. 13). Nejhorší případ: klamp 1,2–1,3 V
na IN+ a práh ∓0,5 V na IN− → 1,8 V → ~0,6–1 mA `[O]` do bufferu prahu (OPA277 přes 100 Ω: posun prahu ~0,1 V jen při přebuzení).
Abs. max. rozdíl vstupů ±13 V `[D]` (u ADCMP582 byl problém ±2 V — odpadá).

## List 4: vstup C

| Součástka | Hodnota | Poznámka |
|---|---|---|
| J301 | SMA 50 Ω (přední panel) | jen 50 Ω, DC vazba |
| R301 | **59 Ω** 0,5 % 0603 | zakončení u pinu; s odbočkou 317 Ω paralelně vyjde uzel 50 Ω `[O]` |
| D301, D302 | 2× BAT15-04W (dvě diody v sérii na každou stranu k GND) | klamp ≈ ±1,0–1,3 V; max. ≈ +15 dBm `[O]` (výpočet v5, BAT15 110 mA `[D]`) |
| R331, R332 | **267 Ω, 49,9 Ω** | odbočka −16 dB k detektoru ADL5513 u pinu: uzel −42…+15 dBm → detektor −58…−1 dBm, tedy uvnitř pásma ±0,5 dB ADL5513 (−58…+6 dBm `[V]`); s 953 Ω (−26 dB) by spodních 10 dB leželo pod pásmem |
| U103 část B | LMH7322 | IN+ = uzel C, IN− = TH_C |
| U301, U302, U305 | MC100EP11DTG (1 : 2) `[D]` | U301: Q0 → U302 (C÷1 do U107 D2 a U207 D2), Q1 → U303; U305: C÷16 do U107 D3 a U207 D3 |
| U303, U304 | MC100EP33DTG (÷4 + ÷4) `[D v5]` | RESET U303 ← RST_C16 (log. 1 drží ÷16 v klidu, když C÷16 není vybrán) |

Nevyužitý vstup C: firmware nastaví TH_C = +0,5 V → výstup stojí, žádné GHz přepínání u ostatních kanálů.

## List 5: práh a hystereze

**Práh** (beze změny z v5, pro A, B a nově C): V_TH = (V_DAC − V_REF) / 2, OPA277U, R 20 k / 10 k ∥ 150 nF, výstup přes 100 Ω, C 100 nF + 100 pF.
MCP4728 (U605): **A TH_A, B TH_B, C TH_C, D REF 1,024 V**. VTADJ pro ADL5513 už z DAC ne (pevný dělič, list 7).
Rozsah ±0,512 V (×1), krok 0,25 mV `[D v5]`.

**Hystereze LMH7322** (obr. 16 DS, VCM 0,3 V, typ.): odpor RHYS–RHREF 0 Ω ≈ 58 mV, 2,7 kΩ ≈ 31 mV, 10 kΩ ≈ 11 mV, rozpojeno ≈ 0 `[D]` (graf).
Přepínají ho TMUX6112PW (4× SPST, log. 1 = sepnuto, VDD − VSS 10–34 V, logika TTL `[D v5]`):

| Spínač | U611 (VDD +5V4, VSS −5V_A) | U612 (VDD +5V4, VSS −5V_B) |
|---|---|---|
| S1 | A: RHYS_A — 22,1 kΩ — RHREF_A (≈ 3,5 mV) | B: totéž (22,1 kΩ) |
| S2 | A: 6,81 kΩ (≈ 16 mV) | B: 6,81 kΩ |
| S3 | A: 0 Ω, jen Ron spínače (≈ 52–58 mV) | B: 0 Ω |
| S4 | C: 22,1 kΩ (≈ 3,5 mV) | rezerva |

Stupně (odečteno z obr. 16, typ.): 0 (vše rozpojeno) / ≈ 3,5 (S1) / ≈ 16 (S2) / ≈ 21 (S1 + S2 paralelně, 5,2 kΩ) / ≈ 55 mV (S3).
Nejmenší nenulový stupeň 3,5 mV zvyšuje citlivost z ~15 na ~7–8 mV š-š (≈ −38 dBm) `[O]`: hystereze + 2× chyba prahu 1 mV + 10σ šumu
(σ 0,19 mV přes BUF802 `[D v5]`); vlastní šum LMH7322 DS neuvádí `[?]` → změřit. Nulová hystereze jen pro rychlé hrany (chvění u pomalých).
Skutečnou hysterezi změří samokalibrace (sweep prahu).
VDD − VSS = 5,42 + 5,0 = 10,4 V (s ±5 V by bylo 9,98 V < 10 V min).

## List 6: řízení

**J601** (20 pin ↔ J4 „Board 2“ desky STM): beze změny z v5 (VBUS 19, 20; I2C2 14, 15; RESET̅ expandérů 7; PG 8; ALERT 11; LDAC̅ 13).

**I2C2:** U601 ADS1115 0x48, U602 MCP23017 0x20, **U603 MCP23017 0x21** (A0 na +3V3_D), U605 MCP4728 0x60, U606 TMP117 0x49, U607 24LC256 0x50.
RESET̅ obou expandérů společně z J601.7.

| Expandér | Linky | Kam |
|---|---|---|
| U602 GPA0–3 | REL_CAL_A, REL_AC_A, REL_50_A, REL_X1_A | U604 TBD62083 IN1–4 |
| U602 GPA4–7 | REL_CAL_B, REL_AC_B, REL_50_B, REL_X1_B | U604 IN5–8 |
| U602 GPB0–3 | HYS_A1, HYS_A2, HYS_A3, HYS_C | U611 SEL1–4 |
| U602 GPB4–6 | HYS_B1, HYS_B2, HYS_B3 | U612 SEL1–3 |
| U603 GPA0–1 | SEL0_A, SEL1_A | U107 přes 820 Ω / 2,2 kΩ (2,39 V, VIH 2,075–2,42 `[D]`) |
| U603 GPA2–3 | SEL0_B, SEL1_B | U207 tamtéž |
| U603 GPA4 | RST_C16 | U303 RESET přes 820 Ω / 2,2 kΩ |
| U603 GPA5, GPA6 | REL_FLT_A, REL_FLT_B | Q601, Q602 2N7002 (spínač k GND) → cívka K105 / K205 z +5V4, dioda 1N4148W přes cívku (TBD62083 má jen 8 kanálů) |
| U603 ostatní | rezerva (vyvést na testovací body) | |

Všechny linky pull-down 100 kΩ: po zapnutí a resetu relé bez proudu (bezpečná poloha), hystereze 0, SEL = 0 (A↑, B↑), ÷16 běží.

**Relé:** U604 TBD62083AFNG (8 kanálů, Ron 2,0–3,25 Ω `[D v5]`, diody k COMMON) → cívka 237 Ω přímo z +5V4, COMMON na +5V4.
Napětí cívky 5,42 − 0,021 × 3,25 = 5,35 V (sepne ≥ 4,0 V, max. 7,5 V `[D]`). TPL7407L a pulzní C 220 µF z v5 odpadají.
Příkon: 0,105 W na sepnuté relé; výchozí stav 0 W, typicky 50 Ω ×1 v obou kanálech = 4 relé = 0,42 W.

## List 7: detektory a K_CAL

**A, B: AD8307ARZ** (DC – 500 MHz, 92 dB, 25 mV/dB `[D v5]`), zapojení jako v5 U702 (vstup přes 1 µF ∥ 100 pF, OFS 1 µF, ENB přes 10 kΩ),
odbočka z výstupu bufferu přes R701 953 Ω / R702 49,9 Ω. Výstup → ADS1115 AIN0 (A), AIN1 (B).
*Návrh místo LT5537 (rozhodnuto 26. 11. odpoledne): datasheet LT5537 se nepodařilo stáhnout (web ADI, zrcadla), AD8307 je ověřený z v5
a má větší rozsah (92 proti 83 dB) — potvrdit u uživatele.*

**C: ADL5513ACPZ** (1 MHz – 4 GHz, 80 dB, 21 mV/dB `[D v5, rev. 0]`), zapojení jako v5 U701; **VTADJ pevně 0,85 V** děličem
z +5V4_DET (střed doporučeného rozsahu 0,80–0,90 V; DAC kanál C uvolněn pro TH_C). Výstup → ADS1115 AIN2.
**ADS1115 AIN3:** ss složka výstupu bufferu A nebo B (dělič, přepínání firmwarem přes výběr kanálu… `[?]` — zatím jen A; rozhodnout).

**K_CAL:** beze změny z v5: J105 SMA ← Si5356 CLK_2 → 10 nF → π 6 dB → dělič 3× 16,5 Ω → K106 a K206, vedení stejně dlouhá.

## List 8: napájení

| Obvod | Výstup | Pozn. |
|---|---|---|
| F801, FB801, C801 | VBUS_F | beze změny |
| U801 LMR33630 | +5V4 (5,42 V) | ~0,55 A `[O]`: LM27762 ×2, relé ≤ 0,17 A, detektory, TLV759P, TMUX |
| U802 LMR33630 | +3V3 (3,31 V) | ~0,7 A `[O]`: ECL (2× EP57 52 mA, 3× EP11 35 mA, 2× EP33, 2× LMK00804B) + zakončení Y ~26 mA na pár |
| U803, U804 LM27762 | ±5V_A, ±5V_B | beze změny; A napájí i vstup C (U103 část B) |
| **U805 TLV759PDRV** | **+3V57_CO** (VCCO komparátorů) | IN 6 ← +5V4, OUT 1, FB 2, GND 3, EN 4 ← IN, DNC 5 `[D]`; VFB 0,55 V, R1 54,9 kΩ / R2 10,0 kΩ → 3,57 V (±1 % `[D]`); CIN, COUT 1 µF; zátěž ~0,13 A, ztráta 0,24 W (80 °C/W → +20 °C) |
| FB803 + 10 µF | +5V4_DET | AD8307 ×2, ADL5513 |
| FB811 + π 22 µF | +3V3_ECL | ECL, LMK00804B, zakončení Y, převody SEL |
| FB812 + π 10 µF | +3V3_D | expandéry, DAC, ADC, TMP117, EEPROM, pull-upy I2C2 |
| ~~TPS7A30, nábojová pumpa, −6V_HYS~~ | odpadá | hystereze LMH7322 odporem, ne proudem |

**Příkon `[O]`:** +5V4 ≈ 0,55 A × 5,42 V ≈ 3,0 W, +3V3 ≈ 0,7 A × 3,31 V ≈ 2,3 W → ~6,2 W ze VBUS při účinnosti ~85 % (≈ 0,52 A při 12 V).
**Více než v5 (4,6 W max.)** — ověřit proud kontaktů J601 19, 20 (TODO) a odvod tepla.
Tlumivky L801, L802 ≥ 30 mm od komparátorů; π filtry před komparátory a BUF802.
