# TODO: vstupní modul

Stav k 24. 11. 2026, návrh verze 5. Co se udělá, odškrtnout a dopsat datum a výsledek.

## Vyřešit později (rozhodnutí uživatele)

- [ ] **R19, R20 na desce FPGA 120 Ω → 1 kΩ** (zakončení vstupů CH_A, CH_B, piny 25 a 27; `STATUS.md` #396).
      Se 120 Ω je na pinu ≈ 2,33 V (VIH 2,0 V) a 19 mA, s 1 kΩ 3,14 V. Modul funguje s oběma; LMK00804B je zkoušený do 50 Ω k VDDO/2 (≈ 27 mA).
- [ ] **Strop vstupního pinu FPGA** je pracovní předpoklad 200 MHz. Změřit nad 200 MHz (se 120 Ω i 1 kΩ) a podle výsledku
      posunout prahy přepínání ÷1 / ÷16 (dnes 180 / 190 MHz).

## Změřit na dnešních deskách, než se kreslí modul

- [ ] Úroveň Si5356 CLK_2 do 50 Ω (útlum v cestě K_CAL je navržený na odhad 1,65 V š-š).
- [ ] I2C2 a linky GPIO na J4 desky STM s pull-upy na přípravku (souběh s bývalými analogovými piny).
- [ ] Typ konektoru a kabelu J4–J601 a proud kontaktů 19, 20 (modul bere 0,28 / 0,38 A při 12 V).

## Cena (odhad 26. 11. 2026, kusově, bez DPH)

- [x] **Relé ARJ22A03 ×12 jsou většina ceny modulu** (~86–350 USD/ks, 26. 11. 2026) → verze 6 se vstupem C bez relé (`ROZHODNUTI.md`).
- [ ] **Verze 6: ověřit kandidáty v PDF, než se kreslí:** MAX9601 (vývody, VCCO 3,3 V, vstupní proud, HYS, jitter, zakončení 50 Ω
      externě), AD8317 (rozsah, TADJ, odbočka pro −58…−14 dBm), relé Omron G6KK-2F-Y DC3 (bistabilní 2 cívky, útlum a izolace
      do 200 MHz, cívka), zakončení 50 Ω 1 W. Rozpočet v6 ~300 USD kusově (odhad 26. 11. 2026, ceny distributorů, ne objednávka).

## Verze 7 (26. 11. 2026)

- [ ] **PDF LT5537** uložit do `datasheets/` (web ADI automatické stažení blokuje) → rozhodnout LT5537 / AD8307 pro A, B.
- [ ] ADL5513 rev. B: vývody a údaje (v5 četla rev. 0).
- [x] 2N7002 zamítnut (VGS(th) až 2,5 V) → druhý TBD62083 (U609).
- [ ] Kalibrace asymetrie náběžná/sestupná hrana kanálů A, B a zpoždění A/B po osazení modulu v10 (STATUS #401): uložit zvlášť pro obě hrany, ověřit vnější referencí.
- [ ] Výchozí stupeň hystereze po startu (3,5 / 16 / 21 / 55 mV) — rozhodnout; `FIRMWARE.md` v10 „Start“ ho zatím nechává otevřený.
- [ ] Šum komparátoru LMH7322 (DS neuvádí) a skutečná citlivost: změřit na prototypu (3,5 mV hystereze, filtr 97 kHz).
- [ ] VF chování G6K-2F-Y do 200 MHz (PSV, útlum, kapacita kontaktů) změřit VNA na prototypu.
- [ ] Příkon ~6,2 W: proud kontaktů J601 19, 20 a odvod tepla.
- [x] Rozpočet v7: ~290 USD ≈ 6 800 Kč kusově (LMH7322 22, buffery 24, práh 13, cesta C 33, MUX+výstupy 28, detektory 2× AD8307 + ADL5513 31, řízení 25, napájení 21, 10 relé 40, konektory 19, pasivní 31) — odhad cen distributorů 26. 11. 2026.
- [ ] Stránku návrhu (artefakt) překreslit na v7.
- [ ] Předzesilovač pro ještě slabší signály (~1 mV, +20 dB) — rozhodnout po změření šumu prototypu.

## Ověřit `[?]`

- [ ] Číslování vývodů cívek ARJ22A03 (katalog je nečitelný).
- [ ] Odpor sepnutí TMUX6112 při +5,4 / −6 V (odhad 120–400 Ω; samokalibrace hystereze ho pokryje).
- [ ] ADL5513: vývody a údaje v aktuální revizi B (stažena revize 0 ze zrcadla).
- [ ] Rušení nábojových pump LM27762 (2 MHz) do komparátorů a BUF802 (změřit, případně silnější π filtry).
- [ ] ESD odolnost vstupů (pistolí), PSV a izolace kanálů na hotové desce.
- [x] SY89871U zvolen pro ÷16 kanálů C a D (28. 11.): [ ] ověřit v prototypu VT (obr. 3c), pouzdro QFN-16: DS výkres má EP 1,55 × 1,55 mm, pitch 0,5, vývod 0,4 × 0,23 `[D]`; v knihovně je EP 1,7 × 1,7 (o 0,15 mm větší, přijatelné, při návrhu DPS zkontrolovat pastu pod EP), polaritu /RESET ve firmwaru.

## Návrh a dokumentace

- [ ] Přenést výpočty a skripty výkresů do repa (`calc5.py`, `diagrams5.py`, `s345v5.py`, `s678v5.py`; dnes jen v pracovním adresáři sezení).
- [ ] Přepsat `citac_zadani_predavaci.md` §3, §5 a STATUS #78 podle verze 5 (I2C2, adresy, mapa GPIO).
- [ ] Kreslení desky v KiCadu: symboly a pouzdra; rozmístění: tlumivky ≥ 30 mm od relé, R701 a R711 u pinu VP, stejně dlouhé
      vedení K_CAL k K106 a K206 a koaxy OUT A a OUT B, koplanární vedení 50 Ω v cestě 50 Ω bez odboček.
- [ ] Uspořádání EEPROM 24LC256 (`FIRMWARE.md` bod 9).

## Firmware

- [ ] Ovladač I2C2 a modulu podle `FIRMWARE.md` (start, relé, ochrana, rozsah, sweep, detektory, K_CAL).
- [ ] SCPI `INPut[n]:` napojit, doplnit `SLOPe` a `LEVel:AUTO`.
- [ ] Encoder a okno nastavení vstupu (STATUS #78, #90).

## Schéma v10: štábní kultura (28. 11. 2026)

Měřeno nástrojem `kbtools.checks_schstyle` (pravidla STY, báze `KiCAD_AI_check` 0.9.0); vzorová schémata FPGA a STM mají 12 a 13 varování.

- [x] Listy Vstup (A, B), Vstup C, Komparátor (A, B) a kořen překresleny podle toku signálu; Řízení a Napájení opraveny místně.
      Varování STY 206 → 0, křížení vodičů 4 → 1, zapojení beze změny (ERC 0, netlist 0 rozdílů z 1061 uzlů).
- [x] Kořen: všechny signálové vývody listů vlevo / vpravo (dřív 25 nahoře a dole), vývody Řízení ve výšce protějšků → rovné vodiče.
- [x] Opraven vlastní symbol AD8317 (jména spodních vývodů se překrývala s bočními); C605 a C601 už neleží v tělech U605 a U601.
- [x] `build.py` po sestavení odsune kolidující pole (`sch_fieldfix`) a vypíše kontrolu STY; obrázky s nálezy v `generator/out/styl/`.
- [ ] Zbývá jen `info`: napájecí symboly naležato v blocích LM27762 (PGOOD, EN, děliče FB), GND u J601 pin 10, +3V3_D u U603 a U606;
      jedno křížení v kořeni (VREF1024 × CMP_A); čtyřcestná spojka v Komparátoru. Rozhodnout, zda kreslit jinak.
- [x] Symbol diod klampu C kreslený jako BAT54S: vývody BAT15-04W ověřeny v DS Infineon v1.0 (29. 11.): 1 = A, 2 = K, 3 = společný bod, shodné s BAT54S.
- [x] Jména napájecích hladin sjednocena (28. 11.): `VP`/`VN` v listech Vstup a Komparátor → `+5V_X`/`-5V_X`; v dokumentaci
      přesná jména sítí (`-5V_A` místo `−5V_A`, `±5V_B` rozepsáno); tabulka hladin v `ZAPOJENI.md`, list 8. ERC 0, netlist 0 rozdílů.
- [x] `ZAPOJENI.md`: detektor C/D přepsán na AD8317 (28. 11.); [x] rozsah AD8317 ověřen v PDF (28. 11.).

## Verze 11: vstupy C a D, jména signálů, napájení (28. 11. 2026)

- [x] Kanál C do A (K107, U103B), dřívější C do B je D (K207, U203B); soubory podle kanálu, kořen A3; ERC 0, netlist 0 rozdílů z 1174 uzlů, kontrola kresby 0 varování.
- [x] Jména vývodů listů = jména sítí (OE_OUT, HYS_A1, DET_A, CMP_A ...); napájení u součástky symbol, u zdroje symbol + hier. návěští; globální návěští ve tvaru vlajky v listech jednou použitých.
- [x] `POSUDEK_LT5537.md` (rozsah měření 61 dB na bufferu, ÷10: −30,7…+30,7 dBm, ×1: −49,9…+11,5 dBm; kalibrace po kmitočtu).
- [x] `BOM_CENA_2026-11-28.md`: 323 USD (autorizovaní) / 239 USD (nejlevnější nalezené) bez DPS a osazení; SY89871UMG (2 ks) je dostupnostní riziko (dřív MC100EP33DTG ×4).
- [ ] ~~Objednat SY89871UMG (2 ks) jako první~~ (od 29. 11. SY89874UMG, skladem), ověřit BAT15-04W (Farnell JP „ukončeno“), LT5537 (zásoba ~55 ks).
- [ ] Firmware: nová mapa expanderů, `TH_CD_DAC` společný, AIN3 = DET_D (viz `FIRMWARE.md` „Změny v11“).
- [x] ~~+3V57_CO: změřit oteplení TLV75901P~~ — U805 zrušen (audit 29. 11. bod 8).
- [ ] Prototyp: zkouška ESD pistolí na SMA A/B s BAV199 (×1 i ÷10); VIH na vstupu LMK00804B při C/D za tepla (se 22R1); kalibrace ÷10 = 9,947.
- [ ] Prototyp: −5V_A/B (−4,72 V) při 85 °C a +5V3 na spodní mezi — zvlnění 2 MHz, PG_A/PG_B.
- [ ] Prototyp: C/D při 1, 3, 10 MHz a +20 až +30 dBm (MADL-011021 je v DS jen od 10 MHz).
- [ ] Prototyp: izolace kontaktů G6K-2F-Y na 100–350 MHz (přeslech A ↔ C přes K107).
- [x] A, B: detektor AD8307ARZ místo LT5537 (28. 11.); [ ] ověřit v PDF zbytek (OFS bez kondenzátoru, 2,9 kHz horní mez) a změřit linearitu 10–350 MHz, kalibrační tabulka po kmitočtech (`POSUDEK_LT5537.md` bod 3).
- [x] Projektové tabulky knihoven (`sym-lib-table`, `fp-lib-table`) obsahují všechny standardní knihovny KiCadu 10 a knihovny z `11_Kicad_lib_PLUS_AI` (generuje `build.py`).

## Funkční revize schématu v10 (28. 11. 2026, `REVIZE_FUNKCNI_2026-11-28.md`)

- [x] F01–F10 opraveno: +5V4 → **+5V3** (R802 23k2, LM27762 VIN ≤ 5,5 V), R147/R247 4k7 (OE LMK), R186/R286 20k3 (α/β = G),
      C197/C198/C297/C298 (blokování OPA140), C705/C715 1 nF (LT5537), R333 18k, C812/C822 220 nF, pouzdra vlastních symbolů,
      návěští VBUS_F; `FIRMWARE.md` (J601.9 = GND na desce rev. 2.0, nepoužité vývody expanderů, hlídání +5V3).
- [ ] O1 pouzdra konektorů (BNC, SMA, U.FL, J601 z projektu STM) a trimrů CT106/206, RV181/281 — vybrat díly.
- [ ] O2 AD8317: plošku pouzdra ověřit proti výkresu CP-8-23 v DS; vývody a rozsah ověřeny 28. 11.
- [x] O3 TMUX6112 VSS: vyřešeno 29. 11. večer — VDD 10 V ze zenerky (VDD − VSS 14,7 V ≥ 10 V, DS).
- [ ] O4 napěťové třídy kondenzátorů (pole Voltage), COUT 22 µF ≥ 16 V 1210.
- [ ] O5 firmware: nepoužité vývody MCP23017 jako výstupy v 0.
- [ ] O6 napájení přes I2C/GPIO od desky STM před náběhem +3V3_D — ověřit na prototypu.

## Otevřené po auditu v9 (26. 11. 2026)

- [ ] **AD8317 PDF** do `datasheets/` → ověřit vývody, TADJ/CLPF, vazební C, napájení; doplnit list 7 (A3).
- [x] **Deska FPGA 2.1: R19/R20 → 1 kΩ** schváleno 27. 11. (změnu v KiCadu udělá uživatel); R172/R272 = 33 Ω (A1).
- [ ] **÷4 U109/U209 + firmware** (přepnutí D3 nad ~200 MHz, `SEL` kódování, `fpga presc` souběh s předděličkou FPGA) (A2).
- [ ] Tang Primer 20K: mez vstupu a banka 2,5 V v datasheetu; TLV75525 v PDF (A7).
- [ ] TMUX6112 vs DG412/ADG412: práh logiky pro VL 3,3 V (A4).
- [x] Cena ~190–225 USD přes LCSC schválena 27. 11. (A8).
- [ ] Firmware: `gen 4` pro K_CAL a `tdc cal gen` (R18), pravidlo klidu C (TH_C +0,5 V, RST_C16 = 1).

## PG zdrojů (28. 11. 2026)

- [x] Čtyři signály PG zvlášť na J601 3–6 (PG_5V3, PG_3V3, PG_A, PG_B), společné PG na 8 zrušeno; pull-upy R604, R607–R609.
- [x] Mapa J4 ověřena podle netlistu STM rev. 2.0 (28. 11.): J4.3–6 SPI3, J4.7 TIM3_CH2 (RESET expandérů), J4.8 PH14 volný, J4.11 ADC1_INP3 = PA6, J4.13 DAC1_OUT1 = PA4; opraveno v `FIRMWARE.md` (pin 7 = TIM3_CH2).
- [x] LM27762 PGOOD ověřen v DS (28. 11.): otevřený kolektor, **aktivní L** (L = OUT+ i OUT− > 95 %, H = chyba nebo EN+ = EN− = L), pull-up 10 kΩ doporučen; zapojení v pořádku, firmware musí číst PG_A, PG_B obráceně než PG_5V3, PG_3V3.

- [x] Přepínatelné dělení SY89871U (28. 11.): DIV_C0/C1/D0/D1 z U603 GPB0–3, výchozí ÷16; [ ] firmware: po resetu OLAT = 1 před IODIR, volba dělení podle kmitočtu.
- [x] Ochrana vstupů STM na PG: seriové 1 kΩ R620–R623 (28. 11.). [ ] Ověřit, že J4.3 (PB3) a J4.6 (PA15) nejsou ve firmwaru použité jako JTAG/SWO a že ST-LINK jede v režimu SWD.
- [x] Seriové 1 kΩ R624–R626 na EXP_RST, ALERT, LDAC (28. 11.). EN+/EN− LM27762 ověřeny: pin 12 a 8 na +5V3 (DS).
- [x] I2C2 adresy zkontrolovány a popsány ve schématu (28. 11.): 0x20, 0x21, 0x48, 0x49, 0x50, 0x60, bez kolize; na desce STM nejsou na I2C2 jiné součástky.
- [x] LDAC MCP4728 na GND (28. 11.): výstupy se mění hned po zápisu; R606, R626 a J601.13 zrušeny.
- [x] PG zdrojů přesunuty z J601 3–6 (SPI3, JTAG) do U603: GPB4 PG_5V3, GPB5 PG_3V3, GPB6 PG_A, GPA3 PG_B (GPA7 a GPB7 jsou u MCP23017 jen výstupy); R620–R623 zrušeny (28. 11.).
- [ ] Firmware: U603 IODIR GPA3, GPB4–6 = 1 (vstupy), GPB0–3 OLAT = 1 před IODIR = 0, PG_A, PG_B čtou aktivní L.
- [x] I2C2 rozpočet a pravidla do `FIRMWARE.md` (28. 11.): ADS1115 128 SPS kruhově AIN0–3 s RDY, klidná sběrnice během měřicího okna.
- [ ] Prototyp: změřit náběh SCL (≤ 300 ns při 400 kHz) a vliv provozu I2C na jitter TDC (I2C v klidu proti ADS1115 860 SPS).
- [x] Optimalizace 28. 11. večer: RST_C16/D16 pull-down 4k7 (R345, R445; oprava proti vnitřnímu pull-upu 25 kΩ SY89871U), RN606 zrušena (RN605 = C_SEL, D_SEL, REL_FLT_A/B), dvojí pouzdra sjednocena na 0603.
- [x] Celá deska převedena na 0603 (28. 11. večer): 268 R/C/L 0603, 60 řádků R/C v BOM. [ ] PCB: při aktualizaci `.kicad_pcb` počítat s většími pouzdry.
- [x] U603 přeřazen pro DPS, OPA277 ×4 → OPA2277 ×2, AD8317 doplněn 100 pF C335/C435 (28. 11. večer). [x] Blokování LMK00804B, BUF802, LMH7322, TMUX6112 ověřeno v doplněných PDF.
- [x] LED na zdroje (D601–D606) a stavová LED D607 (U603 GPB7), testovací body TP601–TP629 (28. 11. večer).
- [x] ~~ESD U608 USBLC6-4SC6 na linkách J601~~ (zrušeno 29. 11., vnitřní kabel), TVS D801 SMAJ24A na VBUS; pull-down sítě relé zrušeny (vnitřní pull-down TBD62083A), RN601/RN602 jen pro TMUX6112 (28. 11. noc).
- [x] J601 pin 8 = EXP_INT (INTB U603, přerušení při změně PG), R606 10k, R626 1k, ~~ESD U610~~ zrušeno 29. 11. (28. 11. noc). [ ] Firmware: IOCON.ODR, GPINTENB, EXTI PH14.

## Optimalizace 29. 11. 2026

- [x] DNP: U806 TLV75525 s C861, C862 (VDDO 2,5 V až s Tang Primer 20K) a měřicí výstupy J103, J203 s R176, R276; ERC 0, netlist 0 rozdílů, styl 0 varování; BOM 315 / 229 USD.
- [x] Náhrada SY89871U: **SY89874UMG** (29. 11., uživatel; Microchip, ÷1/2/4/8/16, vstup do 3,2 GHz v režimu dělení, QFN-16 3×3, vývody shodné kromě 5/6 = S2/NC proti QA/~QA, které jsou u nás volné); ERC 0, netlist 0 rozdílů; BOM −19 USD; strop C/D pak určuje LMH7322 (3,9 Gb/s ≈ 1,95 GHz při překmitu 50 mV `[D]`).
- [x] Rozhodnuto (29. 11., `ANALYZA_KANALY_2026-11-29.md`): C a D = ADCMP582 → SY89874U, strop 3,2 GHz, práh ±0,256 V hardwarem, hystereze 4 mV pevně + 20 mV přes S4, A/B beze změny; ~~[ ] zapracovat do schématu~~ — **29. 11. večer zrušeno: C/D zůstávají s LMH7322** (do ≈ 2 GHz), viz `ROZHODNUTI.md`. Podklad: ADCMP582 (DS Rev. B v `datasheets/`: toggle 12,5 Gb/s, BW 8 GHz, RJ 0,2 ps, Vos ±10 mV max, IB 15–30 µA, vstup −2…+3 V, **rozdíl vstupů abs. max. ±2 V** (klamp BAT15 ±1,3 V + práh ±0,512 V = 1,8 V), **min. strmost vstupu 50 V/µs** (jinak kmitá), hystereze odporem HYS–VEE až ±70 mV, ≈ 0,3 W, LFCSP-16 3×3, 18–30 USD). Jen C/D: +36…+59 USD, celá výměna LMH7322 za 4× ADCMP582: +54…+97 USD. Předděličky: HMC433 (÷4, 0,2–8 GHz sinus, −12…+12 dBm, 3 V / 53 mA), NB7V52M je D klopný obvod 10 GHz (÷2 zapojením /Q → D), ne ÷4.
- [ ] **Verze se silnějším FPGA: pulsní RF (radar, bursty 1–10 µs) na C/D** (29. 11., uživatel: zatím vynechat). Kmitočet uvnitř burstu: FPGA zaznamená čas každé hrany za děličkou a podle mezer rozdělí hrany na bursty (1 µs při 1 GHz a ÷8 = 125 hran, ≈ 20 ppm na burst při TDC 20 ps). Šířka a perioda pulsu potřebují signál obálky z detektoru do FPGA (dnes není volný pin), špičkový výkon pulsu potřebuje špičkový detektor (peak-hold) na DET_C/DET_D s nulováním. Hystereze C/D nesmí být nulová (mezi pulsy kmitání na šumu).
- [ ] **Verze se silnějším FPGA: digitální dolní propust** (29. 11., podle CNT-90: 1 Hz až 50 MHz): ve FPGA ignorovat hrany kratší než nastavená mez po předchozí hraně (zákmity, odrazy, šum na pomalých hranách), mez z firmwaru; doplňuje RC filtr 97 kHz (relé K105/K205) bez dalších relé.
- [ ] **Verze se silnějším FPGA: burst a PRF** (podle CNT-90: kmitočet v burstu od 40 ns, nejméně 3 pulsy v burstu, u C/D 3 × dělicí poměr; PRF 0,5 Hz až 1 MHz; zpoždění startu 10 ns až 2 s po 10 ns). Navazuje na bod „pulsní RF“ výše.
- [x] Automatický práh 50 % a automatická hystereze (1/3 rozkmitu, kompenzace hystereze u intervalu) zapsány do `FIRMWARE.md` (29. 11.); [ ] implementovat ve firmwaru STM32.
- [x] **Ochrana vstupů C/D (29. 11., podle CNT-90):** 1. stupeň MADL-011021-14150T (D303, D403, +33 dBm CW, 10 MHz–6 GHz), 2. stupeň stávající BAT15-04W; vlastní pouzdro `vstup:TDFN-6-1EP_1.5x1.2mm_P0.4mm_EP0.47x0.85mm` (generátor `fp/`); ERC 0, netlist 0 rozdílů, styl 0 varování; BOM 304 / 209 USD. [ ] Prototyp: změřit PSV C/D do 3,2 GHz s omezovačem, citlivost a přežití +30 dBm; pouzdro zkontrolovat proti MACOM S2083 při návrhu DPS. Pro práci s vysílači nad 2 W vnější atenuátor 20 dB.
- [ ] **Pin FPGA do 400 MHz** (29. 11., předpoklad uživatele): změřit. Prahy dělení C/D a mez A/B přepočteny na 300 MHz (LMK00804B: max. 350 MHz, střída do 300 MHz `[D]`), viz `FIRMWARE.md` „Prahy dělení pro 300 MHz“. Pro 300–400 MHz na A/B: buď diferenciální výstup do FPGA bez LMK00804B (ověřit banky desky FPGA), nebo ÷2 pro A/B přes SY89874U. Změřit i relé G6K nad 200 MHz.
- [x] Měřicí bod výstupu bufferu J104 / J204 (U.FL, DNP) na odbočce R701/R702 (29. 11.); ERC 0, netlist 0 rozdílů, styl 0 varování. [ ] Prototyp: osadit J104/J204 a J103/J203 + R176/R276; naladit CT106/CT206 obdélníkem; přenos ÷10/×1 do 300 MHz přes AD8307; pin FPGA 200–400 MHz externím generátorem.
- [x] Vstupy A/B: na desce jen ×1 / ÷10, vyšší napětí sondou 10:1 / 100:1; podpora sondy ve `FIRMWARE.md` (29. 11.). [ ] Prototyp: změřit vstupní kapacitu v ×1 a ÷10 (odhad ≈ 8 pF, sondy se kompenzují na 10–25 pF); pokud sondu nepůjde vyladit nebo se kompenzace mění s přepnutím rozsahu, doplnit vyrovnávací kondenzátor na vstup (≈ 15 pF v obou rozsazích).
