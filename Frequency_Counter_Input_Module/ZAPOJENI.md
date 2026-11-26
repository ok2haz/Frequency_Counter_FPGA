# Zapojení vstupního modulu (verze 5)

Popis podle listů výkresu (stránka v `README.md`). Kanál A má označení 1xx, kanál B 2xx; kde se kanály liší, je to uvedeno.
Čísla vývodů jsou z PDF datasheetů (`OBVODY.md`), u relé a EEPROM z katalogu.

## List 1: bloky

Signálová cesta každého kanálu:

1. BNC (J101 / J201) → **K106 / K206 K_CAL** (klid: BNC, sepnuto: kalibrační dělič).
2. **K101 / K201 AC/DC** (klid: DC), C101 100 nF ∥ 1 nF, 100 V.
3. **K102 / K202** výběr cesty (klid: 1 MΩ):
   - cesta 50 Ω: **K103** útlum 20 dB (klid: útlum v cestě) → VP komparátoru (50 Ω na čipu);
   - cesta 1 MΩ: **K104** ÷10 / ×1 (klid: ÷10) → BUF802 + OPA140 → výstup BUFOUT.
4. **K105 / K205** slévá cesty do VP komparátoru.
5. **ADCMP582** (U103 / U203): práh na VTN z MCP4728 přes OPA277U, hystereze proudem z HYS.
6. Odbočka u VP → detektor úrovně (ADL5513 v A, AD8307 v B) → ADS1115.
7. Kanál A: **MC100EP11** (1 : 2) → větev ÷16 (2× **MC100EP33**) a větev ÷1 → **MC100EP57** (4 : 1).
   Kanál B: komparátor → **MC100EP57** přímo (jen ÷1 a sklon).
8. **LMK00804B** (LVPECL → LVCMOS) → 43,2 Ω → SMA J102 / J202 → koax → deska FPGA.

## List 2: vstupní cesty (kanál A)

| Součástka | Hodnota | Poznámka |
|---|---|---|
| J101 | BNC 50 Ω | |
| K106 | ARJ22A03, K_CAL | klid: BNC; sepnuto: CAL_A z listu 7 |
| K101, C101 | ARJ22A03; 100 nF X7R ∥ 1 nF C0G, 100 V | klid: kontakt přemosťuje C101 (DC) |
| K102 | ARJ22A03 | klid: 1 MΩ, sepnuto: 50 Ω |
| K103, AT101 | ARJ22A03; YAT-20A+ | oba kontakty, klid: útlum v cestě. YAT-20A+: vstup 2, výstup 5, zem 1, 3, 4, 6 + plocha |
| K104 | ARJ22A03 | oba kontakty, klid: ÷10 |
| R106, C106 + CT106 | 900 kΩ 0,1 % 1206; 2,2 pF + trimr 1–5 pF | horní člen ÷10 |
| R107, C107 | 111 kΩ 0,1 %; 33 pF C0G | dolní člen ÷10 (s 1 MΩ sítě α dává 100 kΩ) |
| K105 | ARJ22A03 | zdroj VP: cesta 50 Ω nebo BUFOUT_A |
| D103, D104 | BAT15-04W | dvě diody v sérii na každou stranu k GND, klamp ≈ ±1,0–1,3 V |
| R701 | 953 Ω 0402 | odbočka k detektoru, u pinu VP |

Relé ARJ22A03: 2× přepínací, cívka 3 V 60 Ω, bistabilní (dvě cívky), PSV ≤ 1,25 a útlum ≤ 0,5 dB do 5 GHz, spínat nejvýš 30 V DC `[D]`.
Polarizovaná, citlivá na magnetické pole: tlumivky spínaných zdrojů dál než 30 mm.

## List 3: cesta 1 MΩ, BUF802 (kanál A)

Kompozitní smyčka podle obr. 8-1 datasheetu BUF802.

| Součástka | Hodnota | Poznámka |
|---|---|---|
| Rα2, Rα1 | 800 kΩ 0,1 % 1206, 200 kΩ 0,1 % | síť α = 0,2 a zároveň zakončení 1 MΩ |
| C301, R301 | 330 pF C0G 100 V, 33 Ω | vysoké kmitočty do IN (pin 2) |
| R302 | 10 MΩ | In_Bias (pin 3) |
| U101 | BUF802RGT | VS+ 1, VSO+ 12: +5V_A; VS− 5, 8, VSO− 10: −5V_A; OUT 11; NC 9, 13, 16 |
| R304 | 35,7 kΩ k −5V_A | R_Bias (pin 7): režim nízkého proudu, Iq 21–24 mA, pásmo 2,6 GHz `[D]` |
| Aux_Bias (pin 6) | na −5V_A | |
| U102 | OPA140 (DBV) | +IN 3, −IN 4, OUT 1, V+ 5, V− 2 |
| Rβ2, Rβ1 + RV301 | 80,6 kΩ 0,1 %; 20,5 kΩ + trimr 1 kΩ | β = 0,2081, plochost α/β = G |
| CF301 | 56 pF C0G, ladit | |
| R303, C302 | 2,0 kΩ, 100 pF | do In_Aux (pin 4) |
| CLH (15) | R305 1 kΩ z +5V_A, 2× 1N4148W k GND, C303 1 µF | klamp +1,2 V |
| CLL (14) | R306 1 kΩ z −5V_A, 2× 1N4148W od GND, C304 1 µF | klamp −1,2 V |
| R307, J104 | 453 Ω, U.FL | monitor 10 : 1 do 50 Ω, osadit při oživení |

## List 4: komparátor, práh, hystereze (kanál A)

**U103 ADCMP582BCPZ (LFCSP-16):** 1 VTP → GND; 2 VP ← VP_A; 3 VN nezapojeno (50 Ω na čipu k VTN);
4 VTN ← práh; 5, 16 VCCI = +5V_A; 13 VEE = −5V_A; 14 HYS; 15 GND; 6 LE̅ volný; 7 LE přes R115 150 Ω na VCCO;
8 VTT přes R116 240 Ω k GND (latch vypnutý: rozdíl 0,375 V, 0,34–0,42 V); 9, 12 VCCO = +3V3_ECL; 11 Q, 10 Q̅ → list 5. Pad nezapojený.

**Práh:** V_TH = (V_A − V_D) / 2. MCP4728 kanál A (TH_A, pin 6) → R110 20,0 kΩ / R111 10,0 kΩ ∥ C112 150 nF → +IN U113;
kanál D (REF 1,024 V, pin 9) → R112 20,0 kΩ → −IN, zpětná vazba R113 10,0 kΩ ∥ C113 100 nF.
**U113 OPA277U** (SOIC-8: −In 2, +In 3, Out 6, V+ 7 = +5V_A, V− 4 = −5V_A) → R114 100 Ω → VTN, C110 100 nF a C111 100 pF k GND, měřicí bod TP_TH_A.
Kanál B: U213 z ±5V_B, kanál B MCP4728 (pin 7).

**Hystereze (oba kanály v U112 TMUX6112PW, TSSOP-16):** HYS_A → R117 8,2 kΩ → S1 (3) a R118 3,9 kΩ → S2 (14); D1 (2) a D2 (15) → −6V_HYS.
SEL1 (1) ← HYS_A0, SEL2 (16) ← HYS_A1. Kanál B: R217 → S3 (11), R218 → S4 (6), D3 (10), D4 (7), SEL3 (9) ← HYS_B0, SEL4 (8) ← HYS_B1.
VDD 13 = +5V4, VSS 4 = −6V_HYS, GND 5, NC 12. Log. 1 = sepnuto. Odpory u pinu HYS, spínače za nimi. Kondenzátor na HYS nedávat.

| A1 A0 | Odpory | Hystereze `[O]` |
|---|---|---|
| 0 0 | — | 0 (< 1 mV `[D]`) |
| 0 1 | 8,2 kΩ | ≈ 12 mV (9–14) |
| 1 0 | 3,9 kΩ | ≈ 31 mV (26–37) |
| 1 1 | 8,2 ∥ 3,9 kΩ | ≈ 52 mV (43–60) |

## List 5: rozbočovač, dělička, multiplexery, výstupy

Diferenciální páry LVPECL 3,3 V, vedení 50 Ω. Zakončení **Y** u posledního přijímače: 2× 49,9 Ω do uzlu a uzel přes 56 Ω (ECL)
nebo 39 Ω (výstup komparátoru) k GND; uzel vyjde 1,30 V / 1,32 V jako dřívější VTT, bez regulátoru. VEE = GND, VBB volné.

**Kanál A:**
- U104 MC100EP11DTG: D 7, D̅ 6 ← Q, Q̅ komparátoru (Y39); Q0 1, Q̅0 2 → U105; Q1 3, Q̅1 4 → U107 D1 a s prohozením D3; VCC 8, VEE 5.
- U105, U106 MC100EP33DTG (÷4 + ÷4): CLK 2, C̅L̅K̅ 3, Q 7, Q̅ 6, RESET 1, VBB 4 volné. RESET U105 ← SEL0_A_ECL (SEL0 = 1 drží děličku v klidu).
- U107 MC100EP57DTG: D0 2, 3 a D2 6, 7 ← ÷16; D1 4, 5 ← ÷1; D3 9, 8 ← ÷1 s prohozeným párem; Q 16, Q̅ 15 → U108; SEL0 18, SEL1 19; VCC 1, 14, 17, 20; VEE 10, 11.
- U108 LMK00804BPW: CLK 5, nCLK 6 (Y56); OE 2, CLK_EN 4, CLK_SEL 7 na +3V3_ECL; LVCMOS_CLK 8 na GND; VDD 3, VDDO 11, 15; GND 1, 9, 13;
  Q0 16 → R140 43,2 Ω → J102 SMA (OUT A); Q1 14 → R141 43,2 Ω DNP → J103 U.FL (monitor); Q2, Q3 volné.

| SEL1 | SEL0 | Vstup | Výstup do FPGA |
|---|---|---|---|
| 0 | 0 | D0 | ÷16 (výchozí po zapnutí) |
| 0 | 1 | D1 | ÷1, náběžná hrana; dělička v resetu |
| 1 | 0 | D2 | ÷16 |
| 1 | 1 | D3 | ÷1, sestupná hrana |

**Kanál B:** komparátor (Y39) → U207 MC100EP57 D1 a D3 (prohozený pár); D0, D2 volné; SEL0 = 1 trvale (R230 820 Ω z +3V3_ECL, R231 2,2 kΩ k GND),
SEL1 = sklon → U208 LMK00804B → R240 43,2 Ω → J202 (OUT B); R241 DNP → J203.

**Převod CMOS 3,3 V → ECL:** 820 Ω / 2,2 kΩ → 2,39 V (VIH 2,075–2,42 V `[D]`): SEL0_A R130/R131, SEL1_A R132/R133, SEL1_B R232/R233.

## List 6: řízení

**J601 (20 pin, ↔ J4 „Board 2“ desky STM, pinout z netlistu 2026-08-25):**

| Pin | Deska STM | Modul |
|---|---|---|
| 1, 2, 10 | GND | GND |
| 3–6 | SPI3 SCK, MOSI, MISO, NSS | rezerva |
| 7 | TIM3_CH1 (GPIO) | RESET̅ U602, pull-up 10 kΩ |
| 8 | TIM3_CH2 (GPIO) | PG (U801 PG + U802 PG, otevřený kolektor), pull-up 10 kΩ |
| 9 | PI8 | nezapojeno (rev. 2.1: USB-C /FLT) |
| 11 | PA6 (GPIO) | ALERT U601, pull-up 10 kΩ |
| 12 | PB1 | nezapojeno |
| 13 | PA4 (GPIO) | LDAC̅ U605, pull-up 10 kΩ |
| 14, 15 | I2C2 SDA, SCL | R601, R602 2,2 kΩ na +3V3_D (deska STM pull-upy nemá) |
| 16, 17 | USART2 RX, TX | rezerva |
| 18 | +5V | nezapojeno |
| 19, 20 | VBUS 12–24 V | napájení modulu (list 8) |

**I2C2:** U602 MCP23017 0x20 (A0–A2 na GND), U601 ADS1115 0x48 (ADDR na GND), U606 TMP117 0x49 (ADD0 na V+),
U607 24LC256 0x50 (A0–A2 na GND, WP na GND), U605 MCP4728 0x60 (A TH_A, B TH_B, C VTADJ pro U701, D REF 1,024 V).

**MCP23017 (U602):**

| Pin | GPIO | Signál | Kam |
|---|---|---|---|
| 21–24 | GPA0–3 | RST_A, AC_A, 50_A, X1_A | U603 IN1–4 |
| 25–28 | GPA4–7 | RST_B, AC_B, 50_B, X1_B | U603 IN5–8 |
| 1 | GPB0 | SEL0_A (÷1 / ÷16) | R130 |
| 2 | GPB1 | SEL1_A (sklon A) | R132 |
| 3 | GPB2 | SEL1_B (sklon B) | R232 |
| 4 | GPB3 | KCAL (K106 + K206) | U604 IN1 |
| 5, 6 | GPB4, 5 | HYS_A0, HYS_A1 | U112 1, 16 |
| 7, 8 | GPB6, 7 | HYS_B0, HYS_B1 | U112 9, 8 |

Všech 16 linek má pull-down 100 kΩ (RN601, RN602): po zapnutí a po RESET̅ jsou budiče vypnuté, SEL = 0, KCAL = 0, HYS = 0.

**Cívky relé** z +5V4 přes odpor v lince:

| Výstup | Linka | Cívky | Odpor |
|---|---|---|---|
| U603 O1 (18) | RST_A | reset K101–K106 (6 cívek paralelně) | R163 4,7 Ω 2512 |
| U603 O2 (17) | AC_A | set K101 | R162 47 Ω 1206 |
| U603 O3 (16) | 50_A | set K102 + K105 | R160 22 Ω 1206 |
| U603 O4 (15) | X1_A | set K103 + K104 | R161 22 Ω 1206 |
| U603 O5–O8 | RST_B, AC_B, 50_B, X1_B | totéž pro K201–K206 | R263, R262, R260, R261 |
| U604 OUT1 (16) | KCAL | set K106 + K206 | R164 22 Ω 1206 |

U603 TBD62083AFNG: IN1–8 (1–8), O1–O8 (18–11), GND 9, COMMON 10 na +5V4, Ron 2,0–3,25 Ω `[D]`.
U604 TPL7407LPW: IN1 (1) ← GPB3, IN2–7 na GND, OUT1 (16), GND 8, COM 9 na VBUS (≥ 8,5 V `[D]`).

## List 7: detektory a K_CAL

**U701 ADL5513ACPZ (kanál A):** VP_A → R701 953 Ω (list 2) → R702 49,9 Ω k GND → C701 10 nF ∥ 100 pF → INHI 2;
INLO 3 → C703 10 nF ∥ 100 pF → GND; TADJ 9 ← VTADJ (MCP4728 C) přes R705 10 kΩ, C705 100 nF; VSET 11 spojený s VOUT 12;
VOUT → R706 1 kΩ, C708 100 nF → ADS1115 AIN0 (DET_A); CLPF 14 → C709 1 nF; VPOS 1, 4 ← +5V4_DET (FB701, C706 100 nF, C707 10 µF);
COMM 10 a plocha na GND; NC 5–8, 13, 15, 16.

**U702 AD8307ARZ (kanál B):** VP_B → R711 953 Ω → R712 49,9 Ω → C711 1 µF ∥ 100 pF → INP 8; INM 1 → C713 1 µF ∥ 100 pF → GND;
OFS 3 → C715 1 µF; INT 5 volný; ENB 6 přes R715 10 kΩ na +5V4_DET; OUT 4 → R716 1 kΩ, C718 100 nF → ADS1115 AIN1 (DET_B);
VPS 7 ← +5V4_DET (FB702, C716 100 nF, C717 10 µF); COM 2 na GND.

**Kalibrační vstup K_CAL:** J105 SMA ← Si5356 CLK_2 → C150 10 nF → π 6 dB (R153 150 Ω, R154 37,4 Ω, R155 150 Ω) →
odporový dělič R150, R151, R152 16,5 Ω → CAL_A (K106) a CAL_B (K206). Vedení od děliče k K106 a K206 stejně dlouhá (1 mm ≈ 7 ps).
Úroveň na vstupu kanálu v 50 Ω ≈ 0,41 V š-š `[O]` (odhad zdroje 1,65 V š-š do 50 Ω, změřit).

## List 8: napájení

| Obvod | Výstup | Hodnoty |
|---|---|---|
| F801, FB801, C801 | VBUS_F | vratná pojistka 1 A; 47 µF / 35 V + 2× 4,7 µF / 50 V |
| U801 LMR33630BDDA | +5V4 (5,42 V), 1,4 MHz | L801 2,2 µH, 2× 22 µF, FB 100 kΩ / 22,6 kΩ, CBOOT 100 nF, CVCC 1 µF, CIN 10 µF + 220 nF `[D]` |
| U802 LMR33630BDDA | +3V3 (3,31 V), 1,4 MHz | L802 2,2 µH, 2× 22 µF, FB 100 kΩ / 43,2 kΩ `[D]` |
| U803 LM27762DSS | +5V_A, −5V_A | FB+ 95,3 kΩ / 30,1 kΩ → +5,00 V; FB− 95,3 kΩ / 30,9 kΩ → −4,98 V; C1 1 µF, CP 4,7 µF, OUT± 2,2 µF; EN± na +5V4; PGOOD na GND |
| U804 LM27762DSS | +5V_B, −5V_B | totéž pro kanál B |
| FB803 + 10 µF | +5V4_DET | ADL5513, AD8307, VDD U112 |
| C806 220 µF | +5V4 relé | pulz ≤ 427 mA, 30 ms |
| C805, D801, C807 | nábojová pumpa | 100 nF / 50 V ze SW U801 (pin 8); BAT54S: 3 → uzel, 2 → GND, 1 → výstup; 1 µF / 50 V: −(VBUS − 2 Vf) |
| U805 TPS7A30DGN | −6V_HYS (−6,02 V) | IN 8, OUT 1, FB 2 (100 kΩ / 24,3 kΩ), GND 4, EN 5 na IN, NR/SS 6: 10 nF, NC 3, DNC 7 |
| FB811 + π 22 µF | +3V3_ECL | komparátory VCCO, ECL, LMK00804B, zakončení Y, převody SEL |
| FB812 + π 10 µF | +3V3_D | MCP23017, MCP4728, ADS1115, TMP117, EEPROM, pull-upy I2C2 |

Tlumivky L801, L802 dál než 30 mm od relé a od komparátorů; π filtry před komparátory a BUF802 (nábojové pumpy spínají na 2 MHz).
