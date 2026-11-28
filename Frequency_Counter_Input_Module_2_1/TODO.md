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
- [ ] SY89871U: když se sežene PDF datasheetu, ušetří v kanálu A EP11 a obě EP33.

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
- [ ] Symbol diod klampu C kreslený jako BAT54S `[?]` (vývody BAT15-04W ověřit v PDF) — beze změny.

## Otevřené po auditu v9 (26. 11. 2026)

- [ ] **AD8317 PDF** do `datasheets/` → ověřit vývody, TADJ/CLPF, vazební C, napájení; doplnit list 7 (A3).
- [x] **Deska FPGA 2.1: R19/R20 → 1 kΩ** schváleno 27. 11. (změnu v KiCadu udělá uživatel); R172/R272 = 33 Ω (A1).
- [ ] **÷4 U109/U209 + firmware** (přepnutí D3 nad ~200 MHz, `SEL` kódování, `fpga presc` souběh s předděličkou FPGA) (A2).
- [ ] Tang Primer 20K: mez vstupu a banka 2,5 V v datasheetu; TLV75525 v PDF (A7).
- [ ] TMUX6112 vs DG412/ADG412: práh logiky pro VL 3,3 V (A4).
- [x] Cena ~190–225 USD přes LCSC schválena 27. 11. (A8).
- [ ] Firmware: `gen 4` pro K_CAL a `tdc cal gen` (R18), pravidlo klidu C (TH_C +0,5 V, RST_C16 = 1).
