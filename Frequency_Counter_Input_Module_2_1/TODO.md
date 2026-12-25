# TODO: vstupní modul

Stav k 24. 11. 2026, návrh verze 5. Co se udělá, odškrtnout a dopsat datum a výsledek.

## Vyřešit později (rozhodnutí uživatele)

- [ ] **R19, R20 na desce FPGA 120 Ω → 1 kΩ** (zakončení vstupů CH_A, CH_B, piny 25 a 27; `STATUS.md` #396).
      Se 120 Ω je na pinu ≈ 2,33 V (VIH 2,0 V) a 19 mA, s 1 kΩ 3,14 V. Modul funguje s oběma; LMK00804B je zkoušený do 50 Ω k VDDO/2 (≈ 27 mA).
- [ ] **Strop vstupního pinu FPGA** je pracovní předpoklad 200 MHz. Změřit nad 200 MHz (se 120 Ω i 1 kΩ) a podle výsledku
      posunout prahy přepínání ÷1 / ÷16 (dnes 180 / 190 MHz).

## Změřit na dnešních deskách, než se kreslí modul

- [x] Úroveň Si5356 CLK_4 (J6, `gen 4`; dřívější „CLK_2“ bylo chybně) do 50 Ω (útlum v cestě K_CAL je navržený na odhad 1,65 V š-š). **Změřeno 14. 12. (HMO1002, 1 MHz): bez zakončení Vpp 3,7 V / RMS 2,3 V, do 50 Ω Vpp 1,72 V / RMS 1,12 V → amplituda 3,25 V / 1,58 V, výstupní odpor ≈ 53 Ω (model v `kcal.py` 53 Ω). Útlum beze změny.**
- [ ] I2C2 a linky GPIO na J4 desky STM s pull-upy na přípravku (souběh s bývalými analogovými piny).
- [ ] Typ konektoru a kabelu J4–J601 a proud kontaktů 19, 20 (modul bere 0,28 / 0,38 A při 12 V).

## Cena (odhad 26. 11. 2026, kusově, bez DPH)

- [x] **Relé ARJ22A03 ×12 jsou většina ceny modulu** (~86–350 USD/ks, 26. 11. 2026) → verze 6 se vstupem C bez relé (`ROZHODNUTI.md`).
- [x] **Verze 6: ověřit kandidáty v PDF, než se kreslí:** MAX9601 (vývody, VCCO 3,3 V, vstupní proud, HYS, jitter, zakončení 50 Ω — **uzavřeno 5. 12.:** bez předmětu ve v11 (komparátor LMH7322, kandidáti v6 vyřešeni).
      externě), AD8317 (rozsah, TADJ, odbočka pro −58…−14 dBm), relé Omron G6KK-2F-Y DC3 (bistabilní 2 cívky, útlum a izolace
      do 200 MHz, cívka), zakončení 50 Ω 1 W. Rozpočet v6 ~300 USD kusově (odhad 26. 11. 2026, ceny distributorů, ne objednávka).

## Verze 7 (26. 11. 2026)

- [x] **PDF LT5537** uložit do `datasheets/` (web ADI automatické stažení blokuje) → rozhodnout LT5537 / AD8307 pro A, B. — **uzavřeno 5. 12.:** bez předmětu ve v11 (A, B mají AD8307, PDF v `datasheets/`).
- [x] ADL5513 rev. B: vývody a údaje (v5 četla rev. 0). — **uzavřeno 5. 12.:** bez předmětu ve v11 (ADL5513 ve v11 není, C/D mají AD8317).
- [x] 2N7002 zamítnut (VGS(th) až 2,5 V) → druhý TBD62083 (U609).
- [ ] Kalibrace asymetrie náběžná/sestupná hrana kanálů A, B a zpoždění A/B po osazení modulu v10 (STATUS #401): uložit zvlášť pro obě hrany, ověřit vnější referencí.
- [ ] Výchozí stupeň hystereze po startu (3,5 / 16 / 21 / 55 mV) — rozhodnout; `FIRMWARE.md` v10 „Start“ ho zatím nechává otevřený.
- [ ] Šum komparátoru LMH7322 (DS neuvádí) a skutečná citlivost: změřit na prototypu (3,5 mV hystereze, filtr 97 kHz).
- [ ] VF chování G6K-2F-Y do 200 MHz (PSV, útlum, kapacita kontaktů) změřit VNA na prototypu.
- [ ] Příkon ~6,2 W: proud kontaktů J601 19, 20 a odvod tepla.
- [x] Rozpočet v7: ~290 USD ≈ 6 800 Kč kusově (LMH7322 22, buffery 24, práh 13, cesta C 33, MUX+výstupy 28, detektory 2× AD8307 + ADL5513 31, řízení 25, napájení 21, 10 relé 40, konektory 19, pasivní 31) — odhad cen distributorů 26. 11. 2026.
- [ ] Stránku návrhu (artefakt) překreslit na v7.
- [x] Předzesilovač pro ještě slabší signály (~1 mV, +20 dB) — rozhodnout po změření šumu prototypu. *13. 12.: rozhodnuto bez předzesilovače („necháme BUF“), ani rezerva na DPS.*

## Ověřit `[?]`

- [x] Číslování vývodů cívek ARJ22A03 (katalog je nečitelný). — **uzavřeno 5. 12.:** bez předmětu ve v11 (relé G6K-2F-Y, ARJ22A03 ve v11 nejsou).
- [ ] Odpor sepnutí TMUX6112 při +5,4 / −6 V (odhad 120–400 Ω; samokalibrace hystereze ho pokryje).
- [x] ADL5513: vývody a údaje v aktuální revizi B (stažena revize 0 ze zrcadla). — **uzavřeno 5. 12.:** bez předmětu ve v11 (ADL5513 ve v11 není, C/D mají AD8317).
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
- [ ] O1 pouzdra konektorů (SMA, U.FL, J601 z projektu STM) — vybrat díly. Trimry hotové 4. 12. (CT: SEHWA STC3MA06-T1, RV: Bourns 3224W; ověřit výkres SEHWA proti footprintu TZC3). *13. 12.: konektory přiřazeny (D2); výkres SEHWA ověřen — TZC3 NESEDÍ (plošky 0,85 × 1,0 / mezera 3,30 proti 1,30 × 1,40 / 2,60) → nový `vstup:C_Trimmer_SEHWA_STC3M`; rotor (šroub) prozvonit na kusu.*
- [x] O2 AD8317: plošku pouzdra ověřit proti výkresu CP-8-23 v DS; vývody a rozsah ověřeny 28. 11. *13. 12.: CHYBA nalezena — knihovní footprint byl CP-8-4 (vývody na krátkých stranách), AD8317 je CP-8-23 (vývody na dlouhých stranách, EP 1,74 × 0,45) → nový `vstup:LFCSP-8-1EP_3x2mm_P0.5mm_EP1.74x0.45mm_CP-8-23` (`PRED_DPS_AKCE.md` D3).*
- [x] O3 TMUX6112 VSS: vyřešeno 29. 11. večer — VDD 10 V ze zenerky (VDD − VSS 14,7 V ≥ 10 V, DS).
- [x] O4 napěťové třídy kondenzátorů (pole Voltage), COUT 22 µF ≥ 16 V 1210 → hotovo 5. 12.: pole Voltage u všech C (C801 doplněno odpoledne), COUT CL31A226KAHNNNE 25 V 1206 (optimalizace O2).
- [ ] O5 firmware: nepoužité vývody MCP23017 jako výstupy v 0.
- [ ] O6 napájení přes I2C/GPIO od desky STM před náběhem +3V3_D — ověřit na prototypu.

## Otevřené po auditu v9 (26. 11. 2026)

- [x] **AD8317 PDF** do `datasheets/` → ověřit vývody, TADJ/CLPF, vazební C, napájení; doplnit list 7 (A3). — **uzavřeno 5. 12.:** bez předmětu ve v11 (PDF AD8317 v `datasheets/`, vývody ověřeny při kontrole 5. 12.).
- [x] **Deska FPGA 2.1: R19/R20 → 1 kΩ** schváleno 27. 11. (změnu v KiCadu udělá uživatel); R172/R272 = 33 Ω (A1).
- [x] **÷4 U109/U209 + firmware** (přepnutí D3 nad ~200 MHz, `SEL` kódování, `fpga presc` souběh s předděličkou FPGA) (A2). — **uzavřeno 5. 12.:** bez předmětu ve v11 (U109/U209 zrušeny, A/B do 200 MHz bez ÷4, C/D dělí SY89874U ÷2–16).
- [ ] Tang Primer 20K: mez vstupu a banka 2,5 V v datasheetu; TLV75525 v PDF (A7).
- [x] TMUX6112 vs DG412/ADG412: práh logiky pro VL 3,3 V (A4). — **uzavřeno 5. 12.:** bez předmětu ve v11 (TMUX6112 osazen, VL nezapojen (R613/R614 DNP), logika 3,3 V z MCP23017).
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
- [x] ~~Firmware: U603 IODIR GPA3, GPB4–6 = 1 (vstupy), GPB0–3 OLAT = 1 před IODIR = 0~~ — **neplatí** (kritická kontrola 5. 12.): podle mapy od 28. 11. je GPA3 = D_SEL a GPB4–6 = RST_D16, DIV_D0, DIV_D1 (výstupy; jako vstupy by dělič D stál v resetu přes R445), GPB0–3 = PG (vstupy; výstup H by se přetahoval s otevřeným kolektorem PG). Platí `FIRMWARE.md` „U603 0x21“; PG_A, PG_B aktivní L (DS LM27762).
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
- [ ] **Pin FPGA do 400 MHz** (29. 11., předpoklad uživatele): změřit. Prahy dělení C/D a mez A/B přepočteny na 300 MHz (LMK00804B: max. 350 MHz, střída do 300 MHz `[D]`), viz `FIRMWARE.md` „Prahy dělení pro 300 MHz“. Pro 300–400 MHz na A/B: buď diferenciální výstup do FPGA bez LMK00804B (ověřit banky desky FPGA), nebo ÷2 pro A/B přes SY89874U. Změřit i relé G6K nad 200 MHz. *13. 12.: cesta A/B nad 300 MHz se NEDĚLÁ (uživatel) — výš slouží C/D; měření pinu jen pro prahy děličky C/D.*
- [x] Měřicí bod výstupu bufferu J104 / J204 (U.FL, DNP) na odbočce R701/R702 (29. 11.); ERC 0, netlist 0 rozdílů, styl 0 varování. [ ] Prototyp: osadit J104/J204 a J103/J203 + R176/R276; naladit CT106/CT206 obdélníkem; přenos ÷10/×1 do 300 MHz přes AD8307; pin FPGA 200–400 MHz externím generátorem.
- [x] Vstupy A/B: na desce jen ×1 / ÷10, vyšší napětí sondou 10:1 / 100:1; podpora sondy ve `FIRMWARE.md` (29. 11.). [ ] Prototyp: změřit vstupní kapacitu v ×1 a ÷10 (odhad ≈ 8 pF, sondy se kompenzují na 10–25 pF); pokud sondu nepůjde vyladit nebo se kompenzace mění s přepnutím rozsahu, doplnit vyrovnávací kondenzátor na vstup (≈ 15 pF v obou rozsazích).

## Optimalizace 5. 12. 2026
- [x] Kondenzátory LM27762 0805 (skutečná kapacita při 5 V), 22 µF 25 V, specifikace a LCSC u všech pasivů, L101/L201 = 0R, LED Vf 2 V.
- [x] Postup exportu BOM bez záměny DNP (BOM_CENA, oddíl Změny 5. 12.).
- [ ] Na DPS: C832/C842 (pumpa) a C833/C843 (vstup) těsně k U803/U804 (od 5. 12. pouzdro 0603, CL10A106MA8NRNC).

## Simulace 2. kolo 5. 12. 2026 (`SIMULACE_2026-12-05.md`, oddíly 7–10)
- [x] **N1 (kritické):** C185/C285 přepojeny z OUT BUF802 na výstup OPA140 (U102/U202 vývod 1) podle DS BUF802 obr. 8-1, vlajky `OPA_OUT_A`/`OPA_OUT_B` (5. 12.; ERC 0, netlist: jen vývod 2 C185/C285, styl 0 varování). Předtím díra −34 dB v pásmu 32–300 kHz a obdélníky/1PPS počítané 3–5×. [ ] Prototyp: obdélník 1 kHz a 100 kHz — rovná střecha, RV181/RV281 na rovnou střechu při 1 kHz.
- [x] N2: `FIRMWARE.md` — pravidlo S2 (nasycení detektoru → ÷10) rozšířeno na ×1 v 1 MΩ (nad ≈ 3,5 V špičkově se nabíjí CLH a klamp povolí) (5. 12.). [ ] Implementovat ve firmwaru STM32.
- [ ] N3 (DPS): kapacita uzlu vstupů C/D ≤ 2 pF (R301/R401 a BAT15 u vývodu LMH7322, výřez země pod ploškami).
- [x] Viditelná pole Description (18 symbolů z úprav 4.–5. 12.: F801, C106/C206, C181/C281, CT106/CT206, RV181/RV281, D601–D607, L101/L201) skryta; hodnota C181/C281 posunuta z vodiče → kontrola stylu 0 varování (ráno 122, před opravou 144).
- [x] Kontrola hodnot součástek 5. 12. (uložené schéma, netlist 410 součástek): 281 pasivů s MPN — hodnota, pouzdro, napětí, dielektrikum, tolerance a výkon odpovídají dekódovanému MPN; kanály A/B a C/D shodné; IO a polovodiče hodnota = MPN; DNP jen C106/C206, C861/C862, U806, J103/J203, J104/J204, R175/R275, R176/R276, R613/R614. Přepočet: +5,31 / +3,31 / +4,99 / −4,72 V, ÷10 0,1005 a Rin 1,006 MΩ, CT106 cíl ≈ 4,5 pF v rozsahu, RV181 ≈ 0,94 kΩ z 0–2 kΩ, práh ±0,511 V, π článek K_CAL 6,0 dB / 50 Ω, uzel C 49,7 Ω, Y zakončení, LED 0,9–1 mA, Iz D115 0,43 mA. **Ve schématu žádná chybná hodnota.** Opraveny jen zastaralé texty: `ZAPOJENI.md` (806k 1206 → 0805, Rβ 20,5 k + RV 1 k → 20,0 k + RV 2 k), `BOM_CENA` ř. 32 (143 → 146 R, 10 → 12 ks 0,1 %).
- [x] Rozhodnutí z auditů 29. 11.–5. 12. a simulací proti uloženému schématu (122 kontrol: hodnoty, MPN, pouzdra, DNP, CF na výstupu OPA140): vše provedeno. Doplněno: pole Voltage C801 (35V); texty na listech Vstup A/B: β 0,1988–0,2144 → α/β 0,927–1,000 (RV 2k, dříve 0,962–1,000 pro RV 1k), klamp +1,16 / −1,10 V. ERC 0, propojení beze změny, styl 0 varování.
- [x] Vstup A po ručním přeuspořádání (5. 12. večer) zkontrolován: propojení shodné s předchozím stavem kromě **R701 vývod 1 nezapojen** (odbočka k AD8307, DET_A bez signálu) → doplněn vodič + spoj; R189 otočen (elektricky jedno). RV181/RV281 → `Device:R_Potentiometer_Small` (šipka = běžec). **Vstup B vytvořen jako kopie A** (reference 2xx, U702/R711/R712/C711–C715, ±5V_B, návěští _B; UUID symbolů zachovány kvůli DPS); vlajky CLH_B/CLL_B/OPA_OUT_B nahrazeny vodiči jako v A. U102/U202 označení za výstupní vodič, text PAD nad U101/U201. Ověření: ERC 0 chyb, propojení B shodné s předchozím (jen R289 otočen), A/B symetrické, 122 kontrol hodnot OK, styl 0 varování.
- [x] Vstup A/B: 215 + 215 konců vodičů a vývodů mimo mřížku 1,27 mm (posun 0,635 mm z ručního rozmístění) — 5. 12. srovnáno skriptem: každá souřadnice na půlmřížce posunuta o −0,635 mm (jednotně → shodné body zůstanou shodné), symboly podle vývodů včetně polí, návěští, spoje, texty. Ověření: netlist beze změny, ERC 0 chyb / 0 varování (dříve 430 off_grid), 122/122 hodnot, A/B symetrické, styl 0 varování.
- [x] LED D601–D607 → 0805 (5. 12.): Lite-On LTST-C171KGKT (LCSC C98224), `LED_SMD:LED_0805_2012Metric`; stejný čip AlInGaP jako dosavadní 0603 LTST-C191KGKT (DS: Vf typ. 2,0 / max. 2,4 V při 20 mA, λp 574 nm, λd 571 nm, IF DC max. 30 mA) → R630–R636 beze změny. Upraveno rizeni.kicad_sch (pouzdro, MPN, LCSC, Description, nadpis), s_rizeni.py, BOM ř. 36, ZAPOJENI. Ověření: netlist mění jen pouzdra D601–D607, ERC 0 chyb, 122/122, styl 0 varování.
- [x] List Řízení (5. 12.): blokovací 100n C601 (U601), C605 (U605), C607 (U606), C608 (U607) přesunuty do bloku vlevo dole za C609 (+3V3_D nahoře, GND dole, rozestup 10,16; nadpis bloku doplněn; C608 bez zrcadlení). Celý list (po ručním uložení 22:00 368 konců mimo mřížku, vč. TP601–TP613; ERC je chybně hlásil pod „/“) srovnán na 1,27 mm stejně jako Vstup A/B (posun −0,635 mm). Ověření: netlist beze změny, ERC 0 chyb / 0 varování, 122/122, A/B symetrické, styl 0 varování. Pozn.: R615 otočen při ručním uložení (elektricky jedno).
- [x] C106/C206 hodnota „2p2“ (dříve „2p2 C0G“, DNP) — změna z ručních úprav, ponechána. — **uzavřeno 13. 12.:** „C0G“ je samostatný text vedle hodnoty (delší hodnota by přetékala přes svislý vodič) → ponecháno; do Description doplněno „při osazení C0G ≥ 100 V, 0603“ (uzel vidí až ±50 V). MPN nezadáno: GRM1885C2A2R2CA01D se nepodařilo ověřit (nalezeny jen sousední hodnoty řady a 50V verze NRND) — vybrat až při osazení.
- [x] Kritická kontrola a funkční analýza 5. 12. (`KONTROLA_2026-12-05.md`): **elektrická chyba nenalezena** (každý IO vývod po vývodu proti DS; CF podle DS BUF802 obr. 8-1 správně). Opraveno: popisek GND #PWR0180 (Komparátor A, 47 mm od symbolu), texty na listu Napájení (PG → U603 GPB0–3, ne J601 3–6; TMUX z VBUS), `ZAPOJENI.md` (zakončení Y 47 Ω, ADCMP582, pull-downy po resetu, GPB7 = LED_STAT, TP601–TP628), `FIRMWARE.md` (C_SEL → K107, C do A), TODO ř. 128 (chybné IODIR). Skript mřížky: vodiče nulové délky maže. Ověření: netlist beze změny, ERC 0, 122/122, styl 0 varování.
- [x] Uzavřít zastaralé body z dřívějších verzí (bez předmětu ve v11): ř. 21 verze 6, ř. 27 LT5537/AD8307, ř. 28 + 43 ADL5513, ř. 41 ARJ22A03, ř. 108 PDF AD8317, ř. 110 ÷4 U109/U209, ř. 112 TMUX6112 vs DG412 (VL) — uzavřeny 5. 12. se souhlasem uživatele.
- [x] Kořenový list: popisky `−5V_A` a `+5V_B` u listu Napájení těsně u sebe (kosmetika). — opraveno 6. 12.: popisky všech 9 napájecích symbolů vpravo od šipky (zarovnání vlevo, u symbolů otočených o 180° KiCad zarovnání zrcadlí → `right`).
- [x] KiCad hlásil „Library 'NXP': file is not a valid symbol library“ — `G:/…/kicad/library/NXP.lib` je uložená HTML stránka (2017), ne knihovna; v projektu nepoužitá → položka odebrána z projektové `sym-lib-table` (6. 12., přidána v f28dcad). Ostatní vlastní knihovny OK. Soubor na G: ponechán (nahradit skutečnou knihovnou, nebo smazat — rozhodne uživatel).
- [x] Grafické oddělení funkčních bloků 6. 12.: čárkované rámečky s tučným nadpisem vlevo nahoře na listech Komparátor A/B (komparátor + volba K107/K207, blokování U103/U203, práh V_TH, hystereze TMUX6112, cívka), Vstup A/B (vstupní relé, kompozitní BUF802 + OPA140, smyčka/blokování/ochrana, výstupní filtr 97 kHz, detektor AD8307, cívky relé), Vstup C/D (ochrana + AD8317 + komparátor, dělič SY89874U, práh), Napájení (VBUS, LMR33630 ×2, LM27762 ×2, PWR_FLAG, větve +3V3), Řízení (pull-upy I2C2/PG, J601, U603, U602 + pull-downy, budiče, DAC, ADC, TMP117, EEPROM, LED, testovací body, blokování). Mírný úklid: posun skupin o 1–4 mřížky (mezery mezi bloky, od okrajů a razítka), nadpisy listů na (15,24; 15,24), poznámky přesunuty/zalomeny, pole U101/U201 a #PWR0214. Kalibrace (jeden blok) beze změny. Ověření: netlist beze změny (410 součástek, 0 rozdílů sítí), ERC 0, 122/122, styl 0 varování, PDF přegenerována. Záloha před úpravou ve scratchpadu sezení.
- [x] **HYS_C přerušeno** (6. 12., po ručním přesunu U611D z Komparátoru A na Vstup C): SEL4 U611 (pin 8) visel — HYS_C na listu Vstup C neměl vývod na kořeni, vývod HYS_C na Komparátoru A neměl návěští (ERC: 2× hier_label_mismatch + pin_not_driven). Opraveno: kořen HYS_C Řízení → Vstup C (y 85,09), HYS_D Řízení → Vstup D (y 110,49); zrušeny D_RHYS/D_H4 mezi Vstupem D a Komparátorem B.
- [x] Vstup B / Vstup D / Komparátor B překresleny podle A / C / A (6. 12.): klon kresby s přemapováním referencí (1xx→2xx, 3xx→4xx, U611→U612, R613→R614, U701→U702, C70x→C71x, R70x→R71x, U703→U704), návěští a napájení; hodnoty a pole z původních B/D součástek. U612D přesunut na Vstup D (jako U611D na Vstup C). Z Vstupu B zmizel text „Ochrana IN BUF802: BAV199…“ a lokální návěští BIN (na A nejsou, žádná součástka BAV199 ve schématu není).
- [x] Napájení: U802 překreslen podle U801 (vč. LED D602/R631 u výstupu jako D601/R630), U804 podle U803; hodnoty U802/U804 ponechány (R803 100k / R804 43k2, R631 1k5). Šipky −5V_A/−5V_B dolů. Kontrola: V+ = 1,2 × (316k + 100k) / 100k = 4,99 V, V− = −1,22 × (287k + 100k) / 100k = −4,72 V (DS LM27762 rov. VOUT− = −1,22 (R3 + R4) / R4) — A i B shodně.
- [x] Mřížka: ruční úpravy 6. 12. posunuly části listů Komparátor A, Vstup A, Vstup C, Napájení a Řízení o 0,635 mm mimo mřížku 1,27 (ERC 853× endpoint_off_grid) — srovnáno (snap.py, netlist beze změny). Ověření celku: ERC 0, 122/122, styl 0 varování.
- [x] **Vstup C/D bez oddělovacího kondenzátoru** — doplněno 6. 12.: **C301 / C401 10 nF 0603** X7R 50 V (0603B103K500NT, LCSC C57112 — stejný díl jako C150/C344/C641, BOM bez nového řádku) v sérii J301→MADL (J401→MADL), před omezovačem. 0603 místo 0805: menší ESL (≈ 0,45 vs ≈ 0,7 nH) → lepší přizpůsobení v GHz. Xc(10 MHz) 1,6 Ω; při 2,5 GHz ≈ 7 Ω induktivně (RL ≈ 23 dB). Vstup D a Komparátor B znovu překresleny podle C a A (ruční úpravy 19:32 převzaty, srovnána mřížka). Ověření: netlist = předchozí + C301/C401, ERC 0, 122/122, styl 0.
- [ ] Poznámka LMH7322: klamp BAT15 ±1,3–1,6 V + práh ±0,512 V → rozdíl na vstupech až ≈ 2,1 V > VRID ±1 V (provozní, DS); abs. max ±13 V nepřekročeno, vnitřní antiparalelní diody přes 2× 250 Ω vedou (≈ 2 mA). Neškodné, jen zatížení uzlu při velkém signálu.
- [x] **Číslování** (revize 6. 12.): schéma kanálové (1xx A, 2xx B, 3xx C, 4xx D, 6xx Řízení, 8xx Napájení). Přečíslovány výjimky (se souhlasem): AD8307 U701/U702 → **U105/U205**, C701/C702/C704/C705 → C102–C105, R701/R702 → R103/R104, C711–C715 → C202–C205, R711/R712 → R203/R204; AD8317 U703/U704 → **U331/U431**; TMUX6112 U611/U612 → **U111/U211**, R613/R614 → R114/R214; LED D601/D602 → **D802/D803**, R630/R631 → R805/R806. Ověřeno: netlist po přemapování shodný (sítě, hodnoty, pouzdra), ERC 0, 122/122, styl 0. Aktualizováno: ZAPOJENI.md, OBVODY.md (kromě historických řádků v5), BOM_CENA, TODO ř. „Kreslení desky“. Staré audity/kontroly ponechány (historie). PCB: aktualizovat ze schématu (vazba přes UUID).
- [ ] **Externí validace (ChatGPT, 6. 12.) – rozbor 7. 12., schéma beze změny.** Potvrzeno: 412 referencí, ERC bez chyb, výpočty (8 mVpp = −38 dBm; −16 dBm = 100 mVpp; pól C301 ≈ 160 kHz; S11 pro 1,5 pF při 2 GHz −7,4 dB; 0,8 ns RMS při 0,25 V/µs; J104 se 50 Ω −5,4 dB). Níže body k řešení.
- [x] **Relé G6K-2F-Y – drift knihovny footprintu:** u mě (KiCad 10.0.4) mají symbol i footprint pady 1–8 a odpovídají Omronu (1 +cívka, 8 −cívka, 2/3/4 NC/COM/NO, 7/6/5). Externí kontrola (knihovna 10.0.8) uvádí přejmenované pady A1/A2/11/12/14/21/22/24. Fp-lib-table míří na `${KICAD10_FOOTPRINT_DIR}` → po aktualizaci KiCadu se čísla rozejdou. Před kreslením desky: projektová kopie footprintu v `vstup.pretty` s pady 1–8, přiřadit všem 12 relé (K101, 102, 104, 105, 106, 107 a 2xx), po aktualizaci DPS ověřit K107: cívka +5V3 – budič, klid 3–2 a 6–7, sepnuto 3–4 a 6–5. *13. 12.: hotovo — projektová kopie `vstup:Relay_DPDT_Omron_G6K-2F-Y` (pady 1–8), přiřazena 12 relé.*
- [x] **Footprinty konektorů chybí (blokuje desku):** SMA J101, J102, J105, J201, J202, J301, J401 (doporučuji hranový SMA pro 1,6 mm s CPWG vstupem, geometrii přesně podle výkresu výrobce), U.FL J103, J104, J203, J204 (DNP, ale s footprintem), FPC J601 (strana kontaktů a orientace proti J4 desky STM). TMP117 U606: tepelná ploška nepřipojena – TI povoluje (pro přesnost doporučuje nepájet). *13. 12.: přiřazeno — uživatel zvolil svislý SMA Amphenol 132134 (koax na panel) místo hranového, U.FL Hirose U.FL-R-SMT-1, J601 = footprint J4 z desky STM; zbývá ověření výkresů a orientace kabelu (`PRED_DPS_AKCE.md` D2).*
- [x] **DC přetížení v režimu 50 Ω** — **rozhodnuto 13. 12.: firmware, deska beze změny.** Zakončení K102 (R101 ∥ R102) je za C101 1 µF / 100 V → ve vazbě AC DC neteče. Pravidlo ve `FIRMWARE.md`: při volbě 50 Ω firmware přepne vazbu na AC (K101 před K102), DC v 50 Ω jen na výslovnou volbu s varováním ±5 V DC; datasheet upraven (vazba, max. vstup, reakce ≈ 5 ms). Na listech Vstup A/B poznámka u K102/K202. Oba kanály v 50 Ω: pravidlo platí pro každý zvlášť. [ ] Implementovat ve firmwaru STM32. Původní text: AD8307 (U105/U205) je AC vázaný od ≈ 2,9 kHz, DC nevidí. Omyl 12 V DC = 2,88 W do 2× 100 Ω / 1 W (1,44 W na rezistor). FIRMWARE.md uvádí limit ±5 V DC a +27 dBm, reakce ≈ 5 ms jen na RF (+24 dBm). Rozhodnout: (a) jen limit ±5 V DC v UI a datasheetu, nebo (b) silnější zakončení (2 W rezistory / 4× paralelně), nebo (c) DC snímání na zátěži. Určit i chování, když jsou v 50 Ω oba kanály.
- [x] **Vstup C/D – oddělovací C** — **uzavřeno 13. 12.: C301/C401 zůstává 10 nF X7R 0603** (zadání C/D od ≈ 1 MHz podle `AUDIT_2026-11-29.md` N3 → 1 nF s −3 dB 1,6 MHz nevyhovuje; nad SRF ≈ 50–80 MHz rozhoduje ESL pouzdra, ne hodnota, takže 1 nF by v GHz nepomohl). Datasheet a ZAPOJENI opraveny: vstup C/D je od 6. 12. AC vázaný (dříve „DC vazba“, „DC až 2 GHz“). Plošky 0603 umožňují osadit 0R nebo jinou hodnotu. Původní návrh: změnit C301/C401 z 10 nF X7R na **1 nF C0G 0603** (−3 dB ≈ 1,6 MHz, −0,1 dB při 10 MHz, stabilní, jako referenční deska MACOM 100 pF) – pokud nejnižší kmitočet C/D má být 10 MHz; jinak ponechat 10 nF (−3 dB 160 kHz, C0G 10 nF jen 0805). Rozhodnout dle nejnižšího kmitočtu. Díl a LCSC ověřit před objednávkou. Plošky C301/C401 udělat tak, aby šla osadit 0R nebo jiná hodnota (pouzdro 0603).
- [x] **Vstup C/D – BAT15-04W** — **rozhodnuto 13. 12.: osadit, vypustitelné.** Poznámka na listech Vstup C/D („lze vypustit (DNP)“), ZAPOJENI a datasheet doplněny. **Oprava údaje níže:** bez diod detektor neskončí na +6 dBm, ale na ≈ +5 dBm, protože MADL-011021 má P1dB +5 dBm typ. (DS Rev. V2) → přínos vypuštění jen ≈ 2 dB. Klamp ve schématu sjednocen podle DS BAT15-04W (VF 0,25 / 0,35 V při 1 / 10 mA, RF 5,8 Ω): ±0,5..1,3 V při 1..50 mA (dříve dva různé údaje ±1,0..1,3 a ±1,3..1,6 V). Původní text: zapojení je správné (antiparalelně, 2 diody v sérii na polaritu). Opodstatnění: MADL-011021 propouští +18 dBm (plochý únik) a +20 dBm (špička), tj. 2,8–3,2 V špičkově vs. abs. max. vstupu LMH7322 ±5,2 V (rezerva jen 1,6×, hodnoty MADL typické). Cena: klamp ±0,5–0,7 V (VF 0,25 V při 1 mA, 0,35 V při 10 mA) komprimuje signál od ≈ 0 až +4 dBm → **detektor AD8317 (odbočka R331 z téhož uzlu) končí kolem +3 dBm, ne +6 dBm** (oprava dřívějšího údaje); +0,3 pF. Doporučení: ponechat, ale **D301/D302/D401/D402 označit DNP-capable** (vypustitelné bez nové verze); omezení měřicího rozsahu zapsat do ZAPOJENI.md / datasheetu.
- [ ] **RF layout C/D (aby šla deska na první pokus):** impedančně řízená skladba (výrobce, šířka vedení z jeho kalkulátoru), pořadí SMA → C301 → MADL → uzel (R301 59R, BAT15, R331, IN+ U103B), všechny prvky na uzlu do 3–4 mm, stuby minimální, u každého zemního vývodu vlastní via, souvislá zem pod cestou, via kolem SMA a u MADL (ploška 7 a NC piny na zem – ve schématu už je). BAT15 má Ls 1,4 nH – krátké a široké zemní spojení. Diferenciální výstup LMH7322 → SY89874U 100 Ω, krátce, bez stubů před děličem (zakončení ve vstupu děliče, VT). Rezervy bez nové verze: DNP BAT15, 0R/jiné C v sérii, paralelně doplnitelný odpor k R301, 0R na odbočce k AD8317.
- [ ] **Charakterizace na prototypu (ne změna schématu):** S11 na J301/J401 10 MHz–2 GHz; nejvyšší kmitočet bez chyby počtu při různých úrovních a dělicích poměrech (÷2/4/8/16); časová chyba A–B (společný zdroj, prohození kabelů, amplituda/práh/sklon/teplota) – 0,8 ns RMS při −38 dBm a 10 MHz je limit pro TDC 100 ps; tvar hrany na pinu FPGA (3× 110 Ω, překmit, opakované křížení prahu), vliv zakončení základní desky (120 Ω vs. 1 kΩ); přeslechy (jeden vstup zakončený, na sousední silný signál, s aktivními relé); KCAL (C150 10 nF s malým R → pokles střechy 1 kHz obdélníku; kompenzaci nastavovat DC vázaným generátorem na panelu); při měření J104/J204 zaznamenat nebo odstranit 50Ω zátěž (−5,4 dB detektoru).

## Doladění schématu 13. 12. 2026
- [x] Napájení: blok D801 / C801 / C802 (+ #PWR0302–0304) po ručním uložení 6. 12. o 0,635 mm mimo mřížku (ERC 12× endpoint_off_grid) → srovnáno (−0,635 mm).
- [x] Vstup A/B: poznámka u K102/K202 (50 Ω za C101/C201 → ve vazbě AC bez DC; firmware 50 Ω = AC, DC jen na volbu, max. ±5 V). Vstup C/D: klamp sjednocen podle DS (±0,5..1,3 V při 1..50 mA), poznámka „D301/D302 (D401/D402) lze vypustit (DNP), AD8317 pak ≈ +5 dBm (MADL), osazené ≈ +3 dBm“. C106/C206: Description doplněn.
- [x] Ověření: netlist beze změny (412 součástek, 0 rozdílů sítí), ERC 0 chyb / 0 varování, mřížka 0, 122/122 hodnot, styl 0 varování. Dokumentace: FIRMWARE.md (pravidlo 50 Ω = AC), ZAPOJENI.md (klamp, rozsah AD8317, J301 vazba AC), datasheet.py (C/D vazba AC, ≈ 1 MHz–2 GHz, AD8317 do ≈ +3 dBm; A/B max. vstup a reakce ≈ 5 ms).
- [ ] **Akce před DPS: `PRED_DPS_AKCE.md`** (13. 12.: rozhodnutí, měření, nákup, moje kroky, pořadí).
- [x] Další krok před deskou (fáze 2): projektová kopie footprintu relé (ř. „Relé G6K-2F-Y – drift“), footprinty konektorů SMA / U.FL / FPC (O1 a ř. „Footprinty konektorů chybí“). *13. 12.: rozhodnuto (svislý SMA Amphenol 132134 + koax na panel, U.FL Hirose, J601 = J4 STM, 4 vrstvy JLC + PCBA, rezervy ano) a přiřazeno — 412/412 footprintů, ERC 0, sítě beze změny; zbývající ověření v `PRED_DPS_AKCE.md` D2.*
- [ ] J601 ↔ J4: mapování vývodů závisí na natočení desek a tvaru kabelu (nejen na straně kontaktů); přehození = 12 V na zemi modulu a tím na PA6/I2C STM32 (F801 to nechrání); prozvonit před prvním připojením. Ověřit po rozmístění, před objednávkou DPS (`PRED_DPS_AKCE.md` D2).
- [x] Rezervy A6 (13. 12. schváleny; vyřízeno 13. 12.: předzesilovač ne, obálka jen TP + CLPF, A/B > 300 MHz ne): předzesilovač ≈ 1 mV na A/B (návrh IO z datasheetů, ukázat před úpravou), obálka DET_C/DET_D na U.FL/TP, cesta A/B nad 300 MHz jako DNP.
  - [x] Obálka DET_C/DET_D: *13. 12. bez U.FL (nic by ji v systému nevyužilo: chybí pin do FPGA, komparátor obálky, peak-hold); schéma beze změny, pravidlo DPS: TP618/TP619 u pinu VOUT + GND bod, CLPF C333/C433 0603 vyměnitelný (rozbor `PRED_DPS_AKCE.md` A6, D6).*
  - [x] Předzesilovač: návrh LMH6703MF/NOPB G = +10 za BUF802 (podrobnosti `PRED_DPS_AKCE.md` A6) — *13. 12. zamítnuto („necháme BUF“), A/B zůstává jen s BUF802; citlivost ≈ 7–8 mV š-š (s filtrem K105 ≈ 3–4 mV).* Pozor: se zesilovačem při nejhorším odběru −5V_X ≈ −4,70 V (pumpa LM27762 lehce mimo regulaci, audit N1), práh v ×1 jen ±51 mV, filtr K105 zatíží výstup ≈ 50 Ω.
- [x] Audit schématu před DPS (15. 12., `AUDIT_PRED_DPS_2026-12-15.md`): ERC 0, 412/412 footprintů (vč. opravených AD8317 CP-8-23, SEHWA trimr, MADL TDFN, G6K, AFA11), napájení a blokování u všech IO OK, 77 jednovývodových sítí jsou jen záměrné NC. **Schéma je k rozkreslení připravené**; blokátory jsou v rozhodnutích pro layout (A1 mechanika, A2 SMA, A5 skladba → z ní šířky RF) a v kontrolách před objednávkou (výkres SMA, EP SY89874U, rotor trimru).
- [ ] DPS (13. 12.): `DPS_PRAVIDLA.md` + síťové třídy v `.kicad_pro`; uživatel: F8 (aktualizovat desku ze schématu), skladba JLC04161H-7628, ověřit šířky 50 Ω / 100 Ω v kalkulačce JLC. **Pořadí (audit 15. 12.): A1 → A2+A5 → spočítat šířky → F8 → obrys+konektory → RF → napájení → řízení.**
- [x] 15. 12.: přiřazení sítí do tříd (byl prázdný `netclass_patterns`) + šířky pro impedanci na JLC04161H-7628 (RF50 50 Ω → 0,30 mm; DIFF 100 Ω → 0,18/0,15 mm). ⚠️ **potvrdit v kalkulačce JLCPCB** před trasováním. Diff LMKIN přejmenováno na `_P/_N` (ověřeno).
- [ ] Diff páry Q/~Q (LMH7322→SY89874U) přejmenovat v GUI na `A_SY_P/N`, `B_SY_P/N` (mezilistové, hierarchická návěští jako C16/D16) a doplnit patterny do DIFF — postup v `DPS_PRAVIDLA.md`.
- [ ] Před objednávkou: výkres SMA Amphenol 132134 proti footprintu (ruční stažení), sklad MADL-011021 / LMH7322 / BAT15-04W (`PRED_DPS_AKCE.md` C1, D2).
- [ ] BOM pro JLC PCBA (14. 12.): doplnit LCSC u J101–J105, J201–J204, J301, J401, J601, U105/U205, C801, L801/L802, C106/C206; čísla ověřit u LCSC. *14. 12. večer: konektory SMA a U.FL hotové (ř. níže); zbývá J601, U105/U205, C801, L801/L802, C106/C206.*
- [x] 14. 12. revize před DPS (`REVIZE_PRED_DPS_2026-12-14.md`): vývody a plošky IO bez nálezu; kostra ovladače `firmware/`, postup oživení `OZIVENI.md`.
- [ ] OPA140AIDBVR (U102, U202): v katalogu JLC sklad 0 — koupit u DigiKey/Mouser (ruční osazení) nebo počkat.
- [ ] Ovladač `firmware/input_module.c`: zapojit do STM32 (I2C2 v .ioc), doplnit sweep, kalibraci, EEPROM, SCPI; ověřit na HW.
- [x] Schéma (až bude KiCad zavřený): doplnit LCSC (SMA C3174425, U.FL C88373), sjednotit MPN u R107/R207, R186/R286, R192/R292 na Yageo. *14. 12. večer hotovo skriptem (KiCad zavřený): J101/102/105/201/202/301/401 = Amphenol RF 132134 C3174425, J103/104/203/204 = Hirose U.FL-R-SMT-1(10) C88373 (LCSC píše „not recommended for new designs“), R107/R207 RT0603BRD07113KL C705718, R186/R286 RT0603BRD0720KL C723637, R192/R292 RT0603BRD07200KL C728585 — všech 5 čísel ověřeno na lcsc.com. Styl 0 varování, ERC 0, BOM export pole nese.*
- [x] Kritická validace celku (14. 12.): `firmware/input_module.c` nezapínal hysterezi kanálu D (`HYS_D` = U602 GPB7 → U211.8). Opraveno, přeloží se; na HW neověřeno.
- [x] `PARAMETRY.md` přepsán na v11 (14. 12.), hodnoty ověřeny proti netlistu.
- [ ] Deska FPGA má konektor J4 „Input_board“ s jiným zapojením (I2C sdílené s obvody desky FPGA, bez RESET/INT/ALERT). Modul patří do J4 desky STM — popsat na DPS / v `OZIVENI.md`.
- [x] Oprava 14. 12. (platí místo řádku „Mapa J4 ověřena“): J4.7 = **PC6** (RESET expandérů), J4.8 = **PC7** (EXP_INT), J4.9 = PI8 — podle netlistu, PCB a gerberů desky STM. PH14 na J4 není. `FIRMWARE.md` opraveno.
- [x] 14. 12.: `README.md` (stav v11, K_CAL = CLK_4, vstupy SMA, R19/R20 1 kΩ) a `ZAPOJENI.md` (C101 1 µF, vazba AC vstupu C přes C301, S4 U211 = HYS_D, zastaralé VDD − VSS) srovnány s netlistem.
- [x] Schéma: LCSC a sjednocení MPN (řádek výše) stále čeká, až bude KiCad zavřený (14. 12. večer byl otevřený). *Hotovo 14. 12. večer.*
- [ ] R192/R292 200k 0,1 % (C728585): LCSC sklad 0 (14. 12.) — před objednávkou PCBA ověřit, jinak náhrada se stejnými parametry (0603, 0,1 %, 25 ppm) nebo ruční osazení.
