# Zapojení vstupního modulu (verze 7, se změnami v8 až v11)

> **Změny v11** (28. 11. 2026, `ROZHODNUTI.md` „Verze 11“): **druhý vstup do GHz (kanál C do A, přes K107 a polovinu U103); dřívější vstup C do B je D.**
> Schéma je rozdělené na soubory podle kanálu (`vstup_a/b/c/d`, `komparator_a/b`, `kalibrace`, `rizeni`, `napajeni`), generované stejným kódem.
> Napájení: u součástky napájecí symbol, u zdroje symbol + hierarchické návěští; `VP`/`VN` zanikla. Propojené vývody listů se jmenují stejně
> (`OE_OUT`, `HYS_A1`, `DET_A`, `CMP_A` ...). Návěští ve tvaru vlajky (globální) jsou v celém návrhu jedinečná. Signál K_CAL vedou globální `CAL_A`, `CAL_B`.

> **Změny v10** (27. 11. 2026, `ROZHODNUTI.md` „Verze 10“): **bez MC100EP57**; komparátor → relé K107 (A, bez cívky) / K207 (B: komparátor B nebo C÷16) → Y zakončení (49,9/49,9/47 Ω) → LMK00804B; Q0+Q1+Q2 paralelně přes 3× 110 Ω → SMA, Q3 přes 43,2 Ω → měřicí U.FL (neosazuje-li se U.FL, vypustit i R176). Hrana ↑/↓ ve FPGA (XOR, FPGA FW 0x050D). VCCO komparátorů A, B = +3V3_ECL, polovina C = +3V57_CO. ÷4/D3 a děliče SEL odpadají. Přehledné schéma: artefakt „Schéma vstupního modulu v10“.

> **Změny v9** (26. 11. 2026, rozhodnutí z průchodu zjednodušení; úplné schéma v HTML reportu „Vstupní modul v9“, simulace v `sim/`):
> - **Vstup C v pouzdře kanálu B** *(historické, platí v11: C do A, D do B, viz výše)*: komparátor C byl U203 část B. EP11 (U305) a EP57 odpadly (v10).
> - **÷4 pro 200–350 MHz** *(zrušeno v10)*: U109/U209 MC100EP33 a D3 EP57 neexistují. Kanály A, B se nedělí; strop je pracovně 200 MHz (pin FPGA). Dělí se jen C a D, pevně ÷16 (SY89871U).
> - **Detektor C:** AD8317 (U331) místo ADL5513; větev +5V4_DET odpadá, napájení +3V3_D. Vývody a okolí ověřeny v `datasheets/ad8317.pdf` (28. 11.): INHI 1, COMM 2, CLPF 3, VSET 4, VOUT 5, TADJ 6, VPOS 7, INLO 8, EP = GND `[D]`.
> - **Výstup do FPGA:** R172/R173/R177 (R272/R273/R277) = 3× 110 Ω paralelně (deska FPGA R19/R20 → 1 kΩ); měření Q3 přes R176/R276 43,2 Ω na U.FL J103/J203; SMA J102/J202 do FPGA.
> - **VDDO LMK00804B volitelné:** R174/R274 0 Ω z +3V3_ECL (výchozí), nebo R175/R275 z U806 TLV75525 (+2V5, jen do 200 MHz).
> - **Spínače hystereze:** footprint TSSOP-16 pro TMUX6112 / DG412 / ADG412 (pin 12 = VL, R114/R214 0 Ω na +3V3_D). C hystereze v U211 S4 (R223).
> - **L101/L201** 0402 u BNC (od 28. 11. 0603, vstup je SMA) (0 Ω, doladění přizpůsobení; od 5. 12. hodnota **0R**, UniOhm 0603WAF0000T5E, plošky L 0603 zůstávají). Číslování smyčky BUF802 viz v8.
> - **K_CAL:** `gen 4` (J6 desky FPGA = Si5356 CLK4/5).

> **Změny v8 — historické, kontrolováno 28. 11.:** v8 řádky o EP57 (U107/U207, U304, U305), BNC na DPS, „NC 3–6“ na J601 a děliči SEL/RESET už neplatí; platí v10 a v11 výše. Ponecháno kvůli dohledání rozhodnutí.
>
> **Změny v8** (kritická revize 26. 11. 2026, `REVIZE_2026-11-26.md` kap. 10; úplné schéma v8 ve 9 listech je v HTML reportu):
> - Zakončení Y (2× 49,9 Ω + 56 Ω k GND) u **každého** přijímače ECL: U107/U207 D0–D1, D2, U108/U208 CLK, U304, U305 (R01).
> - EP57 a LMK00804B ze stejné větve +3V3_ECL (rezerva VICM jen 45 mV `[D]`).
> - Výstupy J102/J202 **SMA**, kabely SMA–SMA stejné délky k J1/J2 desky FPGA 2.1 (netlist: CH_A → pin 25 IOB8A, CH_B → pin 27 IOB11A) (R03).
> - **Deska FPGA má na CH_A/CH_B R19/R20 120 Ω k GND (osazené)** → (historický údaj z v9) pro neupravenou desku s 120 Ω by bylo nutné znovu simulovat: s 3× 110 Ω (zdroj ~39 Ω) je dělič 120 Ω / (120 + 39) Ω jen ~75 %, hodnota **nesimulována**; platný stav je R19/R20 = 1 kΩ.
> - OE LMK00804B ← U603 GPA7 (`OE_OUT`) s **10 kΩ** k GND (vnitřní pull-up 51 kΩ `[D]`); Q3 přes 43,2 Ω (R176/R276) na měřicí U.FL.
> - Přečíslování smyčky BUF802 (kolize s 3xx vstupu C): A R180–R188, C181–C184, CF181, RV181, D181–D184, Rα R191/R192; B 28x/29x (R19).
> - J601 = FPC 20 pin 1 mm (J4 STM AFA11-S20GLA-00, 0,5 A/kontakt): GND 1, 2, 10; VBUS 19, 20; (v8: NC 3–6; v11 krátce PG na 3–6, od 28. 11. znovu NC, PG jsou v U603), **9 (PI8 = /FLT USB-C)**, 12, 16–18 (R21).
> - K_CAL J105 ← J6 „CLK_OUT_2“ desky FPGA = **Si5356 CLK_4** (pin 14), 33 Ω (R18).
> - +5V3 (do 28. 11. 2026 +5V4): cíl 5,31 V, R801/R802 100 k / 23,2 k 1 %; nejhůř 5,15–5,48 V při VFB 0,985–1,015 V `[D]` (LM27762 VIN max. 5,5 V `[D]`). Nahrazuje R04 (5,40 V s 0,1 %, ve schématu nebylo provedeno).
> - C101 1 µF X7R 100 V ∥ 1 nF C0G (AC v 50 Ω od 3,2 kHz) (R08).
> - Výstupy detektorů do ADS1115: AD8307 (A, B) přímo, filtr = vnitřních 12,5 kΩ + C641/C642 10 nF (1,3 kHz, od 29. 11.); AD8317 (C, D) přes 10 kΩ + 100 nF; AIN3 = DET_D.
> - Děliče SEL a RESET 1,5 kΩ / 3,9 kΩ místo 820 Ω / 2,2 kΩ (R07).
> - U každého spínače hystereze footprint pro pevný odpor (R06). TMP117 mezi U103 a U203 (R15).

Verze 7 (26. 11. 2026) vychází z kritické revize v6 (`REVIZE_2026-11-26.md`) a rozhodnutí v `ROZHODNUTI.md`.
Kanál A má označení 1xx, kanál B 2xx, vstup C 3xx, řízení 6xx, detektory 7xx, napájení 8xx. Verze 5 je v historii gitu.
Značky: `[D]` přečteno v PDF datasheetu (u nových obvodů 26. 11. 2026, u převzatých z v5 tehdy), `[O]` výpočet, `[?]` ověřit.

## List 1: bloky

```
BNC A ─K106 CAL─K101 AC/DC─┬─K102 50Ω─K104 ÷10─síť α─BUF802+OPA140─┐
                           └ (2× 100 Ω 1 W)                         ├─ U103a LMH7322 (A) ─┬─ K107 NC (komparátor A)
                                               práh TH_A ───────────┘                       │
SMA C ─omezovač─50 Ω─klamp─────────────────── U103b LMH7322 (C) ─ U303 SY89874U ÷16 ─ K107 NO (do komparátoru A)
                                               práh TH_C (TH_CD_DAC)
SMA D ─omezovač─50 Ω─klamp─────────────────── U203b LMH7322 (D) ─ U403 SY89874U ÷16 ─ K207 NO (do komparátoru B)
BNC B ─(stejně jako A)─────────────────────── U203a LMH7322 (B) ─ K207 NC (komparátor B)
K107 ─ zakončení Y ─ U108 LMK00804B ─ SMA J102 (pin A FPGA)    K207 ─ zakončení Y ─ U208 LMK00804B ─ SMA J202 (pin B FPGA)
```

Výběr zdroje pinu A: relé K107 = komparátor A nebo C÷16; pinu B: K207 = komparátor B nebo D÷16. Hrana ↑/↓ se volí ve FPGA (XOR), ne v modulu. Současně tedy A+B, C+B, A+D, C+D.
Vstup C a D **dělí SY89874U (od 29. 11. místo SY89871U, stejné plošky), výchozí ÷16** (rozhodnutí 26. 11.; od 28. 11. přepínatelné ÷2/÷4/÷8/÷16 linkami DIV_x0, DIV_x1 z U603 GPA5–6 a GPB5–6): jen kmitočet, bez jednorázových dějů. Děje a interval jen A, B v ÷1. **Od 29. 11. (předpoklad pinu FPGA 400 MHz): pracovní mez výstupu do FPGA 300 MHz, protože LMK00804B má max. 350 MHz a střídu zaručenou do 300 MHz `[D]`.** Dělení C/D: ÷2 do 540 MHz, ÷4 do 1,08 GHz, ÷8 do 2,16 GHz, ÷16 nad (prahy s hysterezí v `FIRMWARE.md`); A, B přímo do 300 MHz.

**Konektory na desce a na panelu:** na DPS jsou vstupy A, B (J101, J201) SMA stejně jako C, D; na předním panelu jsou BNC a spojuje je koaxiální kabel 50 Ω (pigtail SMA–BNC). Jde jen o řešení desky; zapojení, rozsahy a BOM se tím nemění (v schématu a BOM je J101, J201 SMA; panelové BNC a kabel jsou v BOM jako samostatná položka).

### Rozsah vstupního signálu A, B (28. 11. 2026, výpočet `[O]`)

Dolní mez určuje komparátor (hystereze 3,5 mV vyžaduje na bufferu ≥ −45,1 dBm), horní clamp BUF802 (±1,16 V, +11,3 dBm na bufferu). Zisk buffer×dělič: ×1 ≈ −0,2 dB, ÷10 −19,4 dB.

| Režim | Dolní mez komparátoru | Horní mez (clamp) | Měřicí rozsah AD8307 |
|---|---|---|---|
| ×1 (50 Ω nebo 1 MΩ) | ≈ −45 dBm | +11,5 dBm (0,84 V rms) | −55,8 až +11,5 dBm |
| ÷10 | ≈ −26 dBm | +30,7 dBm (7,6 V rms) | −36,6 až +30,7 dBm |

Hystereze 0: dolní mez ≈ −44 dBm na bufferu, ale hrozí překlápění na šumu. Nad +24 dBm se hlídá ÷10 a přepnutí K102 na 50 Ω.

**Co měří AD8307 (A, B):** amplitudu signálu na výstupu BUF802, jako ekvivalent sinusu v dBm do 50 Ω, odbočkou 332 Ω / 49,9 Ω (−18,0 dB). Výstup 25 mV/dB (průsečík −84 dBm) → `DET_A`, `DET_B` → ADS1115. Rozsah na bufferu −56,0 až +11,3 dBm (67,3 dB), rezerva proti mezi komparátoru 10,9 dB. Slouží k zobrazení úrovně, volbě hystereze a hlídání přebuzení. Vstup je AC vázaný (≈ 2,9 kHz), stejnosměrnou složku neměří (tu řeší prahový sweep komparátoru). Obdélník ukáže o ≈ 2 dB víc než ekvivalentní sinus. Bez kalibrace ±1 až 2 dB. Kanály C, D měří AD8317 (≈ −39 až +11 dBm na konektoru `[D]`, vždy ÷16).

## List 2: vstupní cesta kanálu A (B shodně, 2xx)

Všechna relé jsou **monostabilní Omron G6K-2F-Y 5 VDC** `[D]`: cívka 237 Ω, 21,1 mA, sepne ≤ 80 % (4,0 V), max. 150 % (7,5 V),
přepnutí ≤ 3 ms, kontakt 100 mΩ, 60 V DC / 1 A. **Klidová poloha (bez proudu) = bezpečný stav**: BNC, DC, 1 MΩ, ÷10.

| Součástka | Hodnota | Poznámka |
|---|---|---|
| J101 | SMA 50 Ω do DPS (dříve BNC; konektor na desce je SMA, koaxiálním kabelem na BNC na předním panelu; poznámka k návrhu DPS, schéma a BOM beze změny) | kabel 50 Ω co nejkratší, stejná délka A a B |
| K106 | G6K-2F-Y 5 V, K_CAL | klid: BNC; sepnuto: CAL_A (list 7) |
| K101, C101 | G6K-2F-Y; 1 µF X7R 100 V 1206 ∥ 1 nF C0G (netlist 14. 12.) | klid: kontakt přemosťuje C101 (DC); sepnuto: AC |
| K102, R101, R102 | G6K-2F-Y; 2× 100 Ω 1 % 2512 (1 W) paralelně k GND | sepnuto: zakončení 50 Ω (2 W, vstup max. 0,5 W ≈ +27 dBm) `[O]` |
| K104 | G6K-2F-Y, oba kontakty | klid: ÷10 v cestě; sepnuto: ×1 |
| R106, CT106 (C106 DNP) | **909 kΩ** 0,1 % **0805** (Yageo RT0805BRD07909KL, od 5. 12.; 150 V); **trimr 2–6 pF / 100 V SEHWA STC3MA06-T1**, C106 neosazen (4. 12.) | horní člen ÷10: potřeba 3,9–4,7 pF, trimr + parazitní 2,7–7,5 pF `[O]`; rotor trimru (šroub) na stranu DC |
| R107, C107 | **113 kΩ** 0,1 % (E96); 33 pF C0G | dolní člen ÷10: 113 k ∥ 1006 k = 101,6 k → dělení **9,947** (kalibrační konstanta v EEPROM), vstupní odpor 1,011 MΩ `[O]` |
| Rα2, Rα1 | **806 kΩ** 0,1 % 0805 (RT0805, 150 V; od 5. 12.), 200 kΩ 0,1 % 0603 | síť α = 0,1988 a zakončení 1,006 MΩ; Rβ **20,0 kΩ** (E96) + **RV 2 k (od 5. 12.)** → α/β = 0,927–1,000; potřeba G_eff = G · C181/(C181 + C_BIN) ≈ 0,957–0,976, s R185 1 % 0,950–0,985 (dříve RV 1 k: 0,962–1,000 nestačilo, viz `SIMULACE_2026-12-05.md`); R185/R285 80k6 **0,1 % 25 ppm** `[O]` |
| U101, U102 a síť | BUF802RGT + OPA140 | kompozitní smyčka podle obr. 8-1 DS BUF802 `[D]`, hodnoty z v5 (list 3 v5, tehdejší označení v závorce): C181 330 pF (C301), R181 33 Ω (R301), R182 10 MΩ (R302), R184 35,7 kΩ (R304), CF 56 pF, R183 2 k (R303), C183 100 pF (C302), klamp CLH/CLL ±1,2 V; Rβ se od v5 změnil na 80,6 k / 20,0 k + RV 2 k (řádek výše). **CF (C185/C285) je od 5. 12. zapojen jako v obr. 8-1: z výstupu OPA140 na jeho „−“** (od 5. 12. večer přímým vodičem v novém rozmístění listu, předtím vlajka `OPA_OUT_A`/`OPA_OUT_B`); do 5. 12. byl chybně paralelně k Rβ 80k6 (díra −34 dB 32–300 kHz, viz `SIMULACE_2026-12-05.md` oddíl 7) |
| R103, R104 | 332 Ω, 49,9 Ω (−18,0 dB) | odbočka k detektoru z výstupu bufferu (list 7) |
| **J104 (J204)** | U.FL, **DNP** (29. 11. 2026) | měřicí bod výstupu bufferu na odbočce R103/R104 (−18 dB vůči výstupu bufferu): ladění CT106 obdélníkem, tvar signálu do 300 MHz. Osadit jen na prototypu; osciloskop 1 MΩ nemění nic, vstup 50 Ω sníží odbočku na ≈ −24 dB a AD8307 pak ukazuje o ≈ 6 dB méně |
| R108 | 49,9 Ω 0603, trvale v sérii | výstup bufferu → IN+ LMH7322; s ~2 pF vstupu pól ~1,6 GHz `[O]`, tlumí zákmity; Ib 2,6 µA × 50 Ω = 0,13 mV |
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
| VEE | -5V_A (U103), -5V_B (U203) | DAP a oba VEE pinem na plochu VEE |
| VCCO | **+3V3_ECL** u všech polovin (od 29. 11.; +3V57_CO a U805 zrušeny) | VOH = VCCO − 1,1 V ≈ 2,2 V, VOL ≈ 1,8 V; A/B: VIH LMK00804B ≤ VDD − 0,85 V = 2,46 V, rezerva 0,25 V; C/D: vstup SY89874U od 0,1 V `[D]` |
| LE / LE̅ | LE přes 10 kΩ na VEE, LE̅ přes 10 kΩ na VCCO | trvale průchozí (str. 15 DS) |
| IN+ (A, B) | výstup bufferu BUF802 | |
| IN+ (C) | uzel vstupu C (list 4) | |
| IN− | práh TH_x přes 100 Ω (list 5) | |
| RHYS–RHREF | odpory přes TMUX6112 (list 5) | hystereze obr. 16 |
| výstupy | dif. pár 50 Ω na přijímač, zakončení Y u přijímače: 2× 49,9 Ω do uzlu, uzel 47 Ω k GND (≈ 1,3 V; se sériovými 22,1 Ω R148/R149 ≈ 1,13 V; od v10, dříve 56 Ω) | proudy 18 / 10 mA, max. 25 mA `[D]` |
| nepoužitá část U203 (B) | IN+ 10 kΩ k GND, IN− 10 kΩ k +0,5 V (dělič z +5V_B), výstupy bez zátěže, RHYS volný, LE/LE̅ jako výše | výstup stojí, emitorový sledovač bez zátěže nebere proud |

Vlastnosti `[D]`: zpoždění 700 ps, rozptyl 75 ps (překmit 20→100 mV) / 5 ps (100 mV→1 V), strmost 50 ps, souhlasné 24 ps, jitter 0,57 ps ef.,
toggle 3,9 Gb/s, min. pulz 260 ps, Vos ±8 mV (12 µV/°C), Ib −2,6 µA, ICCI 6,3 + ICCO 15,8 mA na část.
Ochrana vstupu: 250 Ω v sérii a diody mezi bázemi; nad ~1,5 V rozdílu tečou do vstupů mA (obr. 13). Nejhorší případ: klamp 1,2–1,3 V
na IN+ a práh ∓0,5 V na IN− → 1,8 V → ~0,6–1 mA `[O]` do bufferu prahu (OPA277 přes 100 Ω: posun prahu ~0,1 V jen při přebuzení).
Abs. max. rozdíl vstupů ±13 V `[D]` (u ADCMP582 byl problém ±2 V — odpadá).

## List 4: vstup C

- **DC blok (6. 12. 2026):** C301 (C401 u D) 10 nF 0603 X7R 50 V v sérii za SMA, před omezovačem MADL-011021; vstup je od té doby bez stejnosměrné vazby.

| Součástka | Hodnota | Poznámka |
|---|---|---|
| J301 | SMA 50 Ω (přední panel) | jen 50 Ω; od 6. 12. vazba AC přes C301 10 nF (−3 dB ≈ 160 kHz se zdrojem 50 Ω; C/D se používají od ≈ 1 MHz, zadání podle auditu 29. 11.) |
| **D303 (D403)** | **MADL-011021-14150T** (MACOM, PIN + Schottky antiparalelně, TDFN-6 1,5 × 1,2 mm, `datasheets/MADL-011021-14150T.pdf` `[D]`) | **1. stupeň omezení** (29. 11. 2026, podle Pendulum CNT-90): mezi SMA (RFIN 2) a uzlem C_IN (RFOUT 5), ploška 7 a N/C 1, 3, 4, 6 na GND (DS); 10 MHz – 6 GHz, **snese +33 dBm CW** (abs. max. při 85 °C, typ. +34 dBm), propustí ≤ +18 dBm (flat leakage), špička +20 dBm, P1dB +5 dBm, útlum 0,15 dB, RL 20 dB (750 MHz), zotavení 100 ns. Bez oddělovacích kondenzátorů kolem omezovače (DS je má jen na zkušební desce); vazbu AC dělá C301 před ním (od 6. 12.). Pouzdro `vstup:TDFN-6-1EP_1.5x1.2mm_P0.4mm_EP0.47x0.85mm` (vlastní, podle výkresu DS) |
| R301 | **59 Ω** 0,5 % 0603 | zakončení u pinu; s odbočkou 317 Ω paralelně vyjde uzel 50 Ω `[O]` |
| D301, D302 | 2× BAT15-04W (dvě diody v sérii na každou stranu k GND; vývody 1 = A, 2 = K, 3 = společný bod, shodně s BAT54S, DS Infineon v1.0 `[D]`) | **2. stupeň omezení**: klamp ≈ ±0,5 V při 1 mA, ±0,7 V při 10 mA, ±1,0–1,3 V při 20–50 mA, ±1,6 V při 100 mA (DS: VF 0,25 / 0,35 V při 1 / 10 mA, RF 5,8 Ω `[D]`); sám snese ≈ +15 až +20 dBm (I_F 110 mA, P_tot 100 mW `[D]`), za MADL-011021 dostane nejvýš +18 až +20 dBm (≈ 72 mA špička) `[O]`. Drží uzel komparátoru v ±1,6 V (LMH7322: vstup VEE − 0,2 … VCCI − 2 V; původně kvůli ADCMP582, rozdíl vstupů ±2 V). R301 zůstává 0603 (≈ 14 mW). Úroveň z AD8317 se nad ≈ +3 dBm (typ.; při min. VF už od ≈ 0 dBm) zkresluje klampem (firmware hlásí přebuzení). **D301/D302 (D401/D402) lze vypustit (DNP) bez nové verze desky** (rozhodnutí 13. 12.: osazovat): detektor pak do ≈ +5 dBm (P1dB MADL-011021 `[D]`), LMH7322 chrání jen omezovač (únik +18 / +20 dBm ≈ 2,8–3,2 V špičkově vs. abs. max. ±5,2 V) |
| R331, R332 (R431, R432) | **267 Ω, 49,9 Ω** | odbočka −16,05 dB k detektoru AD8317 u pinu: uzel −39…+11 dBm (clamp) → detektor −55…−5 dBm; DS: ±1 dB −54…−4 dBm při 5,8 GHz, nominálně −50…0 dBm, abs. max. +12 dBm `[D]`; s 953 Ω (−26 dB) by spodních 10 dB leželo pod pásmem |
| U103 část B | LMH7322 | IN+ = uzel C, IN− = TH_C |
| U303 (C) / U403 (D) | **SY89874UMG** (od 29. 11. místo SY89871UMG: dostupný, 10 místo 19,5 USD; ÷2/÷4/÷8/÷16 podle S1 S0 z `DIV_x1` `DIV_x0` ← U603 GPA5/6 (C) a GPB5/6 (D), S2 (vývod 5) nezapojen = 1 vnitřním pull-upem = dělení, výchozí ÷16 vnitřními pull-upy 25 kΩ, QFN-16 3×3, `datasheets/sy89874u.pdf` `[D]`) | vstup IN/~IN přímo z LMH7322 (vnitřní zakončení 100 Ω k VT; VT přes R344 49,9 Ω k zemi a C344 10 nF k +3V3_ECL, DS obr. 7-3); vstup 0,1 V až VCC + 0,3 V, rozkmit ≥ 0,1 V `[D]`; výstup Q0/~Q0 → K107/K207 NO; Q1 nezapojen; VCC 2,375–3,63 V ← +3V3_ECL (50 / 75 mA `[D]`), 100 nF + 10 nF; ~RESET ← RST_C16 (**aktivní L**: 0 drží dělič v klidu, 1 = běh), vnitřní pull-up 25 kΩ, práh VCC/2; vstup do 3,2 GHz při dělení, výstup do 2,5 GHz, tpd 480–790 ps, jitter < 1 ps ef. `[D]`. Plošky shodné se SY89871U (liší se jen vývody 5, 6 = S2, NC proti QA, ~QA; oba volné), lze osadit i SY89871U |

Nevyužitý vstup C: firmware nastaví TH_C = +0,5 V → výstup stojí, žádné GHz přepínání u ostatních kanálů.

## List 5: práh a hystereze

**Práh** (beze změny z v5, pro A, B, C, D): V_TH = (V_DAC − V_REF) / 2, **OPA2277UA** (od 28. 11. dvojitý: U113 A = kanál A, U113 B = vstup C; U213 A = B, U213 B = D; vývody DS SBOS079C obr. 5-3 `[D]`), R **100 k / 49,9 k ∥ 33 nF** (od 29. 11.: zátěž VREF1024 4× 100 k = 25 kΩ místo 5 kΩ, přeslech prahů ≈ 0,02 mV; Ib OPA2277 1 nA × 50 k = 50 µV), výstup přes 100 Ω, C 100 nF + 100 pF.
MCP4728 (U605): **A TH_A, B TH_B, C TH_C, D REF 1,024 V**. AD8317 nemá VTADJ z DAC (RTADJ pevný odpor 18 kΩ, list 7). Od v11 sdílí C a D jeden výstup DAC (TH_CD_DAC, každý kanál má vlastní zesilovač prahu).
Rozsah ±0,512 V (×1), krok 0,25 mV `[D v5]`.

**Hystereze LMH7322** (obr. 16 DS, VCM 0,3 V, typ.): odpor RHYS–RHREF 0 Ω ≈ 58 mV, 2,7 kΩ ≈ 31 mV, 10 kΩ ≈ 11 mV, rozpojeno ≈ 0 `[D]` (graf).
Přepínají ho TMUX6112PW (4× SPST, log. 1 = sepnuto, VDD − VSS 10–34 V, logika TTL `[D]`). **VDD z VBUS přes R115/R215 4k7 + zenerku D115/D215 BZX84C10** (od 29. 11. večer): VDD − VSS ≈ 14,7 V místo dřívějších 10,06 V nejhůř; Iz 0,4–1 mA, při výboji na VBUS (Vc 29 V) 4 mA:

| Spínač | U111 (VDD +5V3, VSS -5V_A) | U211 (VDD +5V3, VSS -5V_B) |
|---|---|---|
| S1 | A: RHYS_A — 22,1 kΩ — RHREF_A (≈ 3,5 mV) | B: totéž (22,1 kΩ) |
| S2 | A: 6,81 kΩ (≈ 16 mV) | B: 6,81 kΩ |
| S3 | A: 0 Ω, jen Ron spínače (≈ 52–58 mV) | B: 0 Ω |
| S4 | C: 22,1 kΩ R123 (≈ 3,5 mV), HYS_C | D: 22,1 kΩ R223 (≈ 3,5 mV), HYS_D = U602 GPB7 |

Stupně (odečteno z obr. 16, typ.): 0 (vše rozpojeno) / ≈ 3,5 (S1) / ≈ 16 (S2) / ≈ 21 (S1 + S2 paralelně, 5,2 kΩ) / ≈ 55 mV (S3).
Nejmenší nenulový stupeň 3,5 mV zvyšuje citlivost z ~15 na ~7–8 mV š-š (≈ −38 dBm) `[O]`: hystereze + 2× chyba prahu 1 mV + 10σ šumu
(σ 0,19 mV přes BUF802 `[D v5]`); vlastní šum LMH7322 DS neuvádí `[?]` → změřit. Nulová hystereze jen pro rychlé hrany (chvění u pomalých).
Skutečnou hysterezi změří samokalibrace (sweep prahu).
~~VDD − VSS = 5,42 + 5,0 = 10,4 V~~ (neplatí od 29. 11.: VDD ze zenerky D115/D215, VDD − VSS ≈ 14,7 V, viz výše).

## List 6: řízení

**J601** (20 pin ↔ J4 „Board 2“ desky STM), stav 28. 11.: zapojeno jen GND 1, 2, 10; VBUS 19, 20; I2C2 14 (SDA), 15 (SCL); RESET̅ expandérů 7; ALERT/RDY ADS1115 11; **INT U603 (INTB, EXP_INT) 8** (od 28. 11., pull-up R606 10 kΩ, sériově R626 1 kΩ; ESD pole zrušena 29. 11., vnitřní kabel). RESET̅ a ALERT mají seriový **1 kΩ (R624, R625)** jako ochranu vstupů STM proti proudu pull-upů +3V3_D při vypnuté STM; I2C bez odporu. **Ostatní piny (3–6, 9, 12, 13, 16–18) jsou nepřipojené**: PG zdrojů (PG_5V3, PG_3V3 aktivní H; PG_A, PG_B aktivní L, otevřený kolektor, pull-upy 10 kΩ R604, R607–R609 na +3V3_D) se čtou v expanderu U603 (GPB4, GPB5, GPB6, GPA3), LDAC̅ MCP4728 je na GND (výstupy se mění hned po zápisu). Pin 9 se nepřipojuje (rev. 2.0 GND, rev. 2.1 PI8).

**I2C2:** U601 ADS1115 0x48, U602 MCP23017 0x20, **U603 MCP23017 0x21** (A0 na +3V3_D), U605 MCP4728 0x60, U606 TMP117 0x49, U607 24LC256 0x50. **Sériové 22,1 Ω R148/R149 (R248/R249) za společným kontaktem K107/K207** (od 29. 11. večer, platí pro komparátor A/B i ÷16 C/D): s Y zakončením u LMK00804B VIH max. 2,03 V (VICM = VIH ≤ VDD − 0,85 V = 2,46 V `[D]`), rezerva 0,43 V místo 45 mV, VID ≈ 0,55 V; cesta A/B VIH ≈ 1,87 V, VID ≈ 0,28 V (min. 0,15 V) `[O]`. **WP U607 (29. 11.):** R615 10 kΩ na +3V3_D = zápis zakázán (celé pole, DS 24LC256); pájecí propojka JP601 (WP → GND) zkratovat jen při zápisu kalibrace.
RESET̅ obou expandérů společně z J601.7.

| Expandér | Linky | Kam |
|---|---|---|
| U602 GPA0–3 | REL_CAL_A, REL_AC_A, REL_50_A, REL_X1_A | U604 TBD62083 IN1–4 |
| U602 GPA4–7 | REL_CAL_B, REL_AC_B, REL_50_B, REL_X1_B | U604 IN5–8 |
| U602 GPB0–3 | HYS_A1, HYS_A2, HYS_A3, HYS_C | U111 SEL1–4 |
| U602 GPB4–7 | HYS_B1, HYS_B2, HYS_B3, HYS_D | U211 SEL1–4 (GPB7 je jen výstup) |
| U603 GPA0–3 | REL_FLT_A, REL_FLT_B, C_SEL, D_SEL | **U609 TBD62083AFWG** IN1–IN4 ve stejném pořadí (pořadí pinů pro DPS, 28. 11.) → K105, K205, K107, K207; COMMON na +5V3, IN5–8 na GND. 2N7002 zamítnut: VGS(th) až 2,5 V `[D]` |
| U603 GPA4 | RST_C16 | U303 ~RESET (aktivní L); pull-down **R345 4,7 kΩ** u děliče (vnitřní pull-up SY89874U i SY89871U 25 kΩ, práh VCC/2: se 100 kΩ by bylo 2,64 V = běh, se 4,7 kΩ 0,52 V = klid); stejně RST_D16 s R445 |
| U603 GPA5, GPA6 | DIV_C0, DIV_C1 | U303 S0, S1: 11 = ÷16 (výchozí), 10 = ÷8, 01 = ÷4, 00 = ÷2 (DS Truth Table, S2 = 1); piny SY89874U mají pull-up 25 kΩ, po resetu ÷16 |
| U603 GPA7 | OE_OUT | LMK00804B U108, U208 (GPA7 je jen výstup) |
| U603 GPB0–3 | PG_5V3, PG_3V3, PG_A, PG_B | vstupy, jeden nibble GPIOB; PG_5V3, PG_3V3 aktivní H, PG_A, PG_B aktivní L |
| U603 GPB4–6 | RST_D16, DIV_D0, DIV_D1 | kanál D zrcadlově ke C (RST bit 4, DIV0 bit 5, DIV1 bit 6) |
| U603 GPB7 | LED_STAT | D607 přes R636 1k5 (jen výstup; 1 = svítí) |

Stav po zapnutí a resetu expanderů (vstupy MCP23017 plavou): relé bez proudu (vnitřní pull-down vstupů TBD62083), hystereze 0 (RN601, RN602 100 kΩ na HYS_x), výstupy LMK00804B v Hi-Z (OE_OUT R147/R247 4,7 kΩ), děliče C/D v klidu (RST_C16/RST_D16 R345/R445 4,7 kΩ), volba ÷16 (vnitřní pull-up S0, S1 SY89874U).

**Relé:** U604 TBD62083AFWG (P-SOP18 = SOIC-18W, 8 kanálů, Ron 2,0–3,25 Ω `[D v5]`, diody k COMMON) → cívka 237 Ω přímo z +5V3, COMMON na +5V3.
Napětí cívky 5,42 − 0,021 × 3,25 = 5,35 V (sepne ≥ 4,0 V, max. 7,5 V `[D]`). TPL7407L a pulzní C 220 µF z v5 odpadají.
Příkon: 0,105 W na sepnuté relé; výchozí stav 0 W, typicky 50 Ω ×1 v obou kanálech = 4 relé = 0,42 W.

## List 7: detektory a K_CAL

**A, B: AD8307ARZ** (datasheet ADI rev. B přečten 28. 11. 2026 `[D]`; v11 nahradil LT5537): DC – 500 MHz, 92 dB (−75 až +17 dBm), 25 mV/dB,
průsečík −84 dBm, výstup 0,25 V (−74 dBm) až 2,5 V (+16 dBm), výstupní odpor 12,5 kΩ, vstup 1,1 kΩ ∥ 1,4 pF, VPS 2,7–5,5 V, 7,5 mA.
Vývody SOIC-8: 1 INM, 2 COM, 3 OFS, 4 OUT, 5 INT, 6 ENB, 7 VPS, 8 INP (symbol `vstup:AD8307`, pořadí podle `ok2haz.lib`).
- **Napájení VPS = +5V3** (jednostranný vstup snese +10 dBm při 3 V, +16 dBm při 5 V; odbočka dává do detektoru nejvýš −15 dBm, takže stačí i 3,3 V,
  ale +5V3 dává plný rozsah výstupu 0,25–2,5 V). ENB přímo na VPS (stále zapnuto). OFS a INT nezapojeny (DS, zkušební zapojení obr. TPC 15).
- **Vstup:** C1 = C2 = 100 nF (INP přes C1 z odbočky, INM přes C2 na GND), horní propust 1/(π · 1,1 kΩ · 100 nF) = 2,9 kHz, podobně jako dřív u LT5537.
  Pod ní úroveň jen prahovým sweepem.
- Odbočka z výstupu bufferu: R103 332 Ω, R104 49,9 Ω k GND (útlum −18,0 dB se zátěží 1,1 kΩ; změna 28. 11. z 953 Ω: rezerva dole 10,9 dB místo 2,5 dB, zátěž bufferu ≈ 380 Ω, pól s 1,4 pF ≈ 340 MHz).
- Výstup: přímo na ADS1115 AIN0 (A), AIN1 (B), u ADC C641/C642 10 nF (s 12,5 kΩ pól 1,3 kHz; C703/C713 a R641/R642 zrušeny 29. 11.), PGA ±4,096 V; rozsah 0,25–1,93 V. **Napájení AD8307 z +3V3_D** (od 29. 11.): výstup fyzicky < 3,6 V = abs. max. vstupu ADS1115, napájení detektoru oddělené od cívek relé.
  Zatížení ADS1115 (≈ 6 MΩ) dá chybu 0,2 %.
- **Rozsah na výstupu bufferu:** −56,0 až +11,3 dBm (67,3 dB); na konektoru ×1 −55,8 až +11,5 dBm, ÷10 −36,6 až +30,7 dBm. Shora omezuje clamp, zdola 0,25 V (−74 dBm na pinu).
  Komparátor (3,5 mV hystereze) překlápí od −45 dBm na bufferu, detektor to tedy pokrývá s rezervou 10,9 dB. Nahoře je na pinu detektoru −6,7 dBm, daleko pod +16 dBm.
**C, D: AD8317ACPZ** (U331, U431; 1 MHz – 10 GHz, 22 mV/dB, rozsah ≈ −55 … −5 dBm, ±1 dB −54…−4 dBm `[D]` z `datasheets/ad8317.pdf`; výstup klesá s výkonem: 1,40 V při −50 dBm, 0,35 V při 0 dBm): VPOS ← +3V3_D, VSET propojeno s VOUT (režim měření), CLPF 1 nF (C333),
RTADJ 18 kΩ (R333; DS tab. 4, 50–900 MHz, od 1,8 GHz 8 kΩ), vstup INHI přes DC blok, INLO 47 nF (C332) k zemi. Výstup DET_C → ADS1115 **AIN2**, DET_D → **AIN3** (v11; hlídání +5V3 děličem zrušeno).
Ss složku a pomalý průběh A, B měří prahový sweep
(funguje i na DC), samostatný kanál ADC na to není potřeba.

**K_CAL:** beze změny z v5: J105 SMA ← Si5356 CLK_4 (J6 desky FPGA, `gen 4`) → 10 nF → π 6 dB → dělič 3× 16,5 Ω → K106 a K206, vedení stejně dlouhá.

## List 8: napájení

| Obvod | Výstup | Pozn. |
|---|---|---|
| F801 **1 A 1206 JDTfuse JFC1206-1100FS (LCSC C136343, 63 V, 50 A, I²t 0,1 A²s; od 5. 12., díl uživatele)**, **FB801 BLM21SP601SN1D** (0805, 2,3 A, 60 mΩ; od 5. 12.), **C801 elektrolyt 47 µF / 35 V EEE-FK1V470P** (4. 12.; ESR tlumí rezonanci s FB801) | VBUS_F | **D801 SMAJ18A** (VRWM 18 V, Vc 29,2 V < C801 35 V < LMR33630 38 V `[D]`); VBUS 12 V (do 15 V) |
| U801 LMR33630 | +5V3 (5,31 V) | ~0,5 A `[O]`: LM27762 ×2, relé ≤ 0,17 A, TMUX (AD8307 a U805 od 29. 11. ne) |
| U802 LMR33630 | +3V3 (3,31 V) | ≈ 0,5 A `[O]` (v11 přepočet): ECL větev ≤ 0,3 A (2× SY89871U až 2 × 75 mA `[D]`, 2× LMK00804B ≈ 2 × 40 mA `[O]`, LMH7322 A, B VCCO 2 × 16 mA `[D]`, zakončení LVPECL ≈ 26 mA na pár), +3V3_D ≈ 0,1 A, TLV75901P EN, U806; rezerva 3 A (LMR33630) |
| U803, U804 LM27762 | +5V_A / -5V_A, +5V_B / -5V_B (**+4,99 / −4,72 V**, R833/R843 287k, audit N1: pumpa R_NEG 2,5 Ω × až 107 mA + LDO 30 mV; okno −4,63 až −4,72 V mezi rozkmitem BUF802 ke klampu a rezervou pumpy) | A napájí U103 obě poloviny (komparátor A a vstup C), B napájí U203 obě poloviny (komparátor B a vstup D) |
| ~~U805 TLV75901PDRVR~~ | ~~+3V57_CO~~ | zrušeno 29. 11. (audit bod 8): VCCO C/D z +3V3_ECL, ušetří ≈ 0,6 W ze VBUS |
| ~~FB803 + 10 µF~~ | ~~+5V4_DET~~ | odpadá ve v10: detektory AD8317 ×2 napájí +3V3_D, AD8307 ×2 napájí +5V3 |
| FB811 **BLM21SP601SN1D** (0805, 2,3 A) + π 22 µF 0805 | +3V3_ECL | ECL, VCCO všech komparátorů, LMK00804B, zakončení Y (≈ 0,5 A) |
| FB812 **BLM18KG601SN1D** (0603, 1,3 A) + π 10 µF | +3V3_D | expandéry, DAC, ADC, TMP117, EEPROM, pull-upy I2C2, detektory AD8317 ×2 a AD8307 ×2 |
| U806 TLV75525 | +2V5 | VDDO LMK00804B jen při osazení R175 / R275 (výstup 2,5 V do 200 MHz) |
| ~~TPS7A30, nábojová pumpa, −6V_HYS~~ | odpadá | hystereze LMH7322 odporem, ne proudem |

**Jména napájecích hladin (sjednoceno 28. 11. 2026, platí pro schéma i dokumentaci):** znaménko, napětí zápisem RKM
(5V3 = 5,3 V, 3V57 = 3,57 V) a za podtržítkem účel nebo kanál. Záporné hladiny se píšou s ASCII `-` jako ve schématu.

| Síť | Napětí | Zdroj | Účel |
|---|---|---|---|
| VBUS | 12 V (do 15 V) | J601 19, 20 (deska STM) | vstup modulu; za F801 a FB801 interní síť VBUS_F |
| +5V3 | 5,31 V (5,15–5,48) | U801 | relé, LM27762 ×2 |
| +3V3 | 3,31 V | U802 | větve +3V3_ECL, +3V3_D, +2V5 |
| +3V3_ECL | 3,31 V | FB811 z +3V3 | VCCO U103, U203 (A, B, C, D), SY89874U, LMK00804B, zakončení Y |
| +3V3_D | 3,31 V | FB812 z +3V3 | logika I2C2, DAC, ADC, TMP117, EEPROM, detektory AD8307, AD8317 |
| +2V5 | 2,5 V | U806 | volitelné VDDO LMK00804B |
| +5V_A / -5V_A | +4,99 / −4,72 V | U803 | kanál A a vstup C: BUF802, OPA140, OPA2277 U113 (A + C), LMH7322 U103, TMUX U111 VSS |
| +5V_B / -5V_B | +4,99 / −4,72 V | U804 | kanál B a vstup D: totéž pro U2xx (OPA2277 U213 = B + D), U203, U211 VSS |

Soubory listů jsou od v11 podle kanálu, takže se kanálová napájení kreslí napájecími symboly (`+5V_A`, `-5V_B` ...); návěští `VP`, `VN`, `+5V_X` zanikla. `VP` v `FIRMWARE.md` je signálový uzel na vstupu komparátoru. Zdroj hladiny: v listu Napájení napájecí symbol + hierarchické návěští, na kořeni vývod listu s napájecím symbolem.

**Příkon `[O]`:** +5V3 ≈ 0,55 A × 5,31 V ≈ 2,9 W, +3V3 ≈ 0,7 A × 3,31 V ≈ 2,3 W → ~6,2 W ze VBUS při účinnosti ~85 % (≈ 0,52 A při 12 V).
**Více než v5 (4,6 W max.)** — ověřit proud kontaktů J601 19, 20 (TODO) a odvod tepla.
Tlumivky L801, L802 ≥ 30 mm od komparátorů; π filtry před komparátory a BUF802.

## Optimalizace 28. 11. 2026 (večer)

- **RST_C16, RST_D16:** pull-down 4,7 kΩ (R345, R445) přímo u ~RESET SY89871U místo 100 kΩ v RN605 (oprava: dělič po resetu skutečně stojí).
- **Pull-down sítě:** RN605 = C_SEL, D_SEL, REL_FLT_A, REL_FLT_B; **RN606 zrušena** (OE_OUT má 4,7 kΩ R147, R247 u LMK00804B, 100 kΩ navíc nic nepřidával).
- **Pouzdra:** hodnoty, které byly ve dvou pouzdrech (10k, 49R9, 1k, 100p, 1u, 4k7), jsou sjednocené na **0603**; pull-upy I2C (2k2) také 0603. R852 „10k 1%“ je běžná položka 10k. **Následně celá deska převedena na 0603** (všechny R, C a L101/L201, 268 kusů); 0805, 1206 a 2512 zůstávají tam, kde jsou kvůli napětí, kapacitě nebo výkonu. Parazitní indukčnost 0603 (~0,9 nH proti ~0,6 nH u 0402) je u odboček, zakončení Y a VT děliče do 3 GHz zanedbatelná proti spojům; na DPS držet RF uzly krátké.
- **Zesilovače prahu:** 4× OPA277UA nahrazeny 2× OPA2277UA (U113 = A + C na ±5V_A, U213 = B + D na ±5V_B); U313, U413 a jejich blokování (4 C) odpadly; oddělení napájení kanálů A a B zůstává.
- **Blokování (revize 28. 11.):** AD8317 U331, U431 doplněn **100 pF C0G (C335, C435)** k 100 nF na VPOS (DS AD8317 rev. D: „100 pF a 0,1 µF musí být u pinu“). Ostatní obvody proti DS v pořádku: SY89871U 100 nF + 10 nF, AD8307 100 nF + 1 nF, ADS1115, MCP23017, MCP4728, TMP117, 24LC256 100 nF, LM27762 a LMR33630 podle typického zapojení (**5. 12.: kondenzátory LM27762 přepočteny na skutečnou kapacitu při 5 V**, viz níže), TLV759/TLV755 1 µF. Proti PDF neověřeno: LMK00804B, BUF802, LMH7322, TMUX6112 (PDF nejsou v `datasheets/`).
- **VDDO 2,5 V (U806, R175/R275) zůstává:** důvod je v `ROZHODNUTI.md` (cesta do FPGA): dnešní Tang Nano 9K má banku 3,3 V, výhledová Tang Primer 20K může mít vstupní banku 2,5 V, kam by 3,3 V výstup LMK00804B nesměl.
- **Indikace (list Řízení):** LED 0805 **žluto-zelená AlInGaP, Vf 2,0 V (Lite-On LTST-C171KGKT, LCSC C98224)** ~0,9 mA; zelená InGaN (Vf ≈ 3 V) by na +3V3 přes 1k5 skoro nesvítila na +5V3 (D802, R805 3k3), +3V3 (D803, R806 1k5), +5V_A, −5V_A, +5V_B, −5V_B (D603–D606, R632–R635 3k3; u záporných větví LED z GND přes R do −5 V). **D607 stav modulu** z U603 GPB7 (`LED_STAT`, R636 1k5; GPB7 je u MCP23017 jen výstup, takže sedí). Odběr celkem ≈ 6 mA.
- **Testovací body TP601–TP628 (TestPoint_Pad_D1.5mm, list Řízení):** VBUS, +5V3, +3V3, +3V3_ECL, +3V3_D, +2V5, ±5V_A, ±5V_B, 3× GND; SDA2, SCL2, DET_A–D, TH_A–D, VREF1024, PG_5V3, PG_3V3, PG_A, PG_B.
- **Pull-down sítě (podle doplněných DS):** vstupy TBD62083A mají vnitřní pull-down (DS ekvivalentní obvod; IIN(OFF) ≤ 1 µA při 0 V), sítě pro relé a U609 (dřívější RN601, RN602, RN605) **zrušeny**. TMUX6112 má na SELx jen 6 MΩ (DS SCDS383F), proti svodu vstupu MCP23017 (±1 µA) málo, takže sítě pro HYS zůstávají a jsou přečíslované na **RN601 (HYS_A1–A3, HYS_C), RN602 (HYS_B1–B3, HYS_D)**.
- **ESD a přepětí:** linky J601 bez ESD polí (U608, U610 zrušeny 29. 11.: modul je s deskou STM spojen kabelem uvnitř přístroje; v sérii zůstávají R624–R626 1 kΩ). D801 **SMAJ18A** (TVS 600 W) na VBUS za pojistkou F801: VRWM 18 V, Vc 29,2 V při plném Ipp, pod C801 35 V i LMR33630 VIN max. 38 V `[D]`; VBUS jen 12 V (do 15 V), deska STM měří 11,98 V. Vstupy A/B: **D181/D281 BAV199** z uzlu BIN (IN BUF802, za R181) k ±5V_X, svod pA, ≈ 1,5 pF (audit 29. 11. bod 1); na DPS těsně u pinu 2 BUF802.
- **DNP (29. 11. 2026):** U806 TLV75525 s C861, C862 se neosazuje, dokud se VDDO 2,5 V nepoužije (R175/R275 jsou DNP, U806 by běžel naprázdno). Pouzdra zůstávají. Stejně měřicí výstupy J103, J203 s R176, R276: výstup Q3 LMK00804B zůstane bez zátěže (DS kap. 10.6.2: nepoužitý výstup může zůstat volný, bez spoje; spoj k plošce R176 držet krátký) `[D]`.
- **Blokování ověřeno v doplněných DS:** LMK00804B 3× 100 nF (VDD C171, VDDO C172, C173 — DS: tolik 0,1 µF, kolik je napájecích pinů), BUF802 oddělené kondenzátory pro VS± a VSO± (DS kap. 8.4), TMUX6112 0,1 µF na VDD a VSS, LMH7322 bez zvláštního požadavku.

## Kondenzátory LM27762 a specifikace pasivů (5. 12. 2026)

- **LM27762 (U803, U804):** DS SNVSAF7C chce na výstupu nábojové pumpy **≥ 2 µF skutečné kapacity** (jinak přepínání PFM/plný režim)
  a na vstupu ≥ 2 µF po započtení DC bias. 4,7 µF 0603 má při 5 V jen ≈ 1,5 µF. Nově: **C832/C833/C842/C843 10 µF 0805 25 V X5R**
  (Samsung CL21A106KAYNNNE, ≈ 5 µF při 5 V), **výstupy LDO C834/C835/C844/C845 4,7 µF 0805 25 V X5R** (CL21A475KAQNNNE, ≈ 2,5 µF;
  DS: 2,2 µF pro stabilitu), létající C831/C841 2,2 µF 0603 16 V X5R (≈ 1 µF, DS doporučuje 0,47–1 µF).
- **LMR33630 (1,4 MHz):** výstup 2× 22 µF (DS tab. 9-2), pro výstup 5 V DS chce kondenzátory ≥ 16 V → **CL31A226KAHNNNE 22 µF 1206 25 V X5R**
  i na +3V3, +3V3_ECL (jeden typ).
- **Všechny pasivy mají pole `MPN`, `LCSC`, `Manufacturer`; C navíc `Voltage`, `Dielectric`, R `Tolerance`, `Power`.** Kondenzátory 100 pF jsou C0G,
  blokování X7R 50 V. Odpory 0603 1 % UniOhm 0603WAF (většinou základní díly JLC). Přesné odpory: MPN i LCSC = Yageo RT 0,1 % 25 ppm
  (R107/R207, R186/R286, R192/R292 sjednoceno 14. 12.; R191/R291 přímo ERA-8AEB8063V). C181/C281, C101/C201: LCSC je stejný díl jiné balení / řada TDK.

## Pouzdra: 1206 jen výjimečně (5. 12. 2026)

Pravidlo: běžně **0603**, kde je vysoké napětí nebo proud **0805**, 1206 jen jako výjimka.
- **LM27762:** všechny C832–C835, C842–C845 a C874 jsou **10 µF 0603 25 V X5R** (Samsung CL10A106MA8NRNC, LCSC C96446; ≈ 4 µF při 5 V, DS ≥ 2 µF). Nahrazuje předchozí 0805 variantu výše.
- **Do 0805:** C811/C821 10 µF 50 V (GRM21BR61H106KE43L), C871/C873 22 µF 25 V (CL21A226MAQNNNE), R106/R206 909k a R191/R291 806k 0,1 % (Yageo RT0805, 150 V), FB801/FB811 BLM21SP601SN1D (2,3 A, 60 mΩ).
- **Výjimky 1206:** C815/C816/C825/C826 22 µF (výstupy LMR33630, kapacita při DC bias), C101/C201 1 µF 100 V (vazba AC na vstupu ±50 V), F801 pojistka JFC1206-1100FS. 2512: R101/R102/R201/R202 (1 W).
