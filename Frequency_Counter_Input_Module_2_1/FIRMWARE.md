# Požadavky na firmware STM32 (vstupní modul)

## AKTUÁLNÍ STAV v11 (4. 12. 2026) — ZÁVAZNÉ, má přednost před vším níže

Oddíly níže (v7, v10, v11, revize, **„Verze 5“**) jsou **historie návrhu**. Kde se s tímto oddílem rozcházejí, platí tento oddíl
a `ZAPOJENI.md`. Zvlášť neplatí: bistabilní relé, pulzy SET/RST 30 ms, K103, linky SEL0/SEL1, „AIN3 = +5V3“, VTADJ z DAC.

- **Relé** (12× G6K-2F-Y, monostabilní): jedna linka expandéru → TBD62083AFWG → cívka; **log. 1 = sepnuto**, žádné pulzy.
  U602 GPA0–7 = REL_CAL_A, REL_AC_A, REL_50_A, REL_X1_A, REL_CAL_B, REL_AC_B, REL_50_B, REL_X1_B (K106, K101, K102, K104, K206 …);
  U603 GPA0–3 = REL_FLT_A (K105), REL_FLT_B (K205), C_SEL (K107), D_SEL (K207). Po přepnutí čekat ≥ 5 ms (operate/release ≤ 3 ms, DS G6K);
  po přepnutí vazby AC v 1 MΩ čekat 5 s (C101 1 µF, τ = 1 s). Výchozí stav = vše 0 = SMA, DC, 1 MΩ, ÷10, bez filtru, A a B na komparátorech.
- **Kontakty relé:** jmenovitě 1 A / 30 V DC, max. 60 V DC (DS G6K). **Nikdy nepřepínat relé pod signálem** (hlavně K102 50 Ω a K104 ×1).
- **ADS1115:** AIN0 = DET_A, AIN1 = DET_B, AIN2 = DET_C, AIN3 = DET_D.
- **MCP4728:** A = TH_A, B = TH_B, C = TH_CD (C i D), D = VREF1024 (kód 2048). EEPROM po zapnutí: A = B = C = 4048 (+0,5 V, komparátory stojí).
- **Start:** (1) pulz EXP_RST̅; (2) U603: OLAT DIV pinů = 1 *před* IODIR (jinak chvíli ÷2), ostatní výstupy 0, GPB0–3 vstupy PG;
  (3) PG: PG_5V3 = PG_3V3 = H, PG_A = PG_B = L (LM27762 má PGOOD aktivní v L); (4) MCP4728 dle EEPROM; (5) hystereze → práh → **OE_OUT = 1 až nakonec**.
- **Přetížení 50 Ω (audit 4. 12., K2):** v režimu 50 Ω měřit **jen detektor aktivního kanálu** kontinuálně (ADS1115 860 SPS = 1,2 ms; při
  kruhovém čtení 4 kanálů by to bylo ≈ 4,6 ms). Nad **+24 dBm** uvolnit K102. Celková reakce ≈ **5 ms** (1,2 ms převod + I2C + ≤ 3 ms
  uvolnění relé), ne 3 ms jako dřív. Do té doby nese zakončení R101 ∥ R102 (2× 100 Ω / 1 W) i přetížení; trvalý vstup v 50 Ω max.
  **+27 dBm** a **±5 V DC** (vyšší DC by K102 rozpínal nad jmenovitou zátěží kontaktu). V UI a datasheetu tak uvádět.
- **50 Ω = vazba AC (rozhodnutí 13. 12.):** zakončení K102 (R101 ∥ R102) je za vazebním C101 (1 µF / 100 V) → ve vazbě AC do něj
  stejnosměrná složka neteče. AD8307 je AC vázaný (≈ 2,9 kHz) a DC na vstupu nevidí, proto: při volbě 50 Ω firmware **sám přepne
  vazbu na AC** (K101 sepnout *před* K102). Vazba DC v 50 Ω jen na výslovnou volbu uživatele s varováním „max. ±5 V DC“
  (trvale snese ±10 V = 1 W na odpor; 12 V DC = 1,44 W na odpor krátkodobě, 24 V DC = 5,8 W → zničí zakončení). Při návratu z 50 Ω
  do 1 MΩ zůstává vazba, kterou měl uživatel v 1 MΩ nastavenou (dolní mez 50 Ω AC viz níže, 3,2 kHz).
- **Detektor v 50 Ω ×1 se nasytí (simulace 5. 12., S2):** AD8307 měří výstup BUF802 omezený klampem ±1,1 V, v ×1 tedy čte nejvýš
  ≈ +11 dBm a přetížení +24 dBm by nepoznal. Pravidlo: v 50 Ω ×1 brát čtení ≥ +10 dBm jako možné přetížení → okamžitě přepnout
  K104 na ÷10 (detektor pak měří do ≈ +29 dBm), změřit a nad +24 dBm uvolnit K102. Po odeznění vrátit ×1 s hysterezí (např. < +5 dBm v ÷10).
  Po změně prahu (MCP4728) čekat ≥ 12 ms (filtr U113, ustálení na 0,1 %).
- **Totéž v 1 MΩ ×1 (2. kolo simulace 5. 12., N2):** nad ≈ 3,5 V špičkově na vstupu nabíjí vnitřní dioda D1 BUF802 (IN → CLH)
  uzel CLH (dělič 3k3/1k bez zenerky) a kladný klamp povolí: výstup bufferu přes +1,16 V, CLH až ≈ 5 V během desítek µs až ms
  (nic se nepoškodí, ale komparátor a detektor dostanou víc a amplituda je chybná). **Pravidlo S2 platí v ×1 pro obě zakončení:**
  čtení detektoru ≥ +10 dBm ekvivalentu (≈ 2 V š-š sinus na výstupu bufferu) → okamžitě K104 na ÷10, změřit, zpět na ×1 s hysterezí.
  Po přepnutí na ÷10 se CLH vrací s τ ≈ 0,8 ms (767 Ω × 1 µF) → amplitudu a práh měřit až po ≈ 4 ms.
- **Zakončení 50 Ω s vazbou AC:** C101 1 µF ve stejné cestě → dolní mez ≈ 3,2 kHz (1/(2π·50 Ω·1 µF)); v 50 Ω AC nižší kmitočty zeslabeny.
- **Přeslech A ↔ C (D ↔ B):** při C_SEL (D_SEL) = 1 zaparkovat komparátor A (B): TH = +0,5 V a K106 (K206) na CAL bez signálu.
- **EEPROM 24LC256** je chráněná proti zápisu (WP + JP601); nastavení uživatele ukládat do flash desky STM.

## Změny ve verzi 7 (26. 11. 2026) — historie (viz „Aktuální stav“ výše)

- **Relé monostabilní**: jedna linka na relé (U602 GPA → TBD62083; filtr U603 GPA0/1 → U609 TBD62083), log. 1 = sepnuto. Žádné pulzy
  SET/RST ani časování 30 ms; po přepnutí čekat 5 ms (≤ 3 ms `[D]`), u AC v 1 MΩ 0,5 s. Výchozí stav = vše 0 (bezpečný).
- **Druhý expandér U603 (0x21)**: SEL0/SEL1 pinu A a B, RST_C16, REL_FLT_A/B.
- **Výběr pinu A**: SEL 00 A↑, 01 A↓, 10 C÷16, 11 nepoužito; pin B obdobně s B. C dělí vždy ÷16 (jen kmitočet). C na pinu A a B nikdy současně.
- **Hystereze**: v kanálu nejvýš jeden spínač S1 (3,5 mV) / S2 (16 mV) / S3 (55 mV), nebo S1+S2 (21 mV); C jen S4 (3,5 mV).
- **MCP4728**: A TH_A, B TH_B, **C TH_C**, D REF 1,024 V (VTADJ ADL5513 je pevný dělič). Nevyužitý C: TH_C = +0,5 V.
- **ADS1115**: AIN0 detektor A, AIN1 detektor B, AIN2 detektor C, AIN3 hlídání +5V3 (dělič 1 : 2).
- **Filtr 97 kHz**: s filtrem povolit jen kmitočet/periodu (zpoždění RC), interval a korekci zpoždění zakázat.
- **Slabý signál**: podle detektoru varovat, že přesnost jednorázového času je omezena jitterem.
- **K_CAL**: vždy s 50 Ω a ×1; generátor Si5356 CLK_4 po dobu K_CAL obsadit a pak vrátit nastavení uživatele.
- **Vybraný vstup C (C_SEL = 1) / D (D_SEL = 1)** (audit 29. 11. N2): komparátor A / B zaparkovat — TH_A (TH_B) = +0,5 V a K106 (K206) na CAL bez signálu, aby A nekmital do rozpojeného kontaktu K107 a nepronikal přes jeho kapacitu do LMK00804B. Po návratu na A obnovit práh a K106.
- **Nevybraný vstup C**: TH_C = +0,5 V, RST_C16 = 0 (aktivní L u SY89874U; bez přepínání na GHz vedle kanálu A); TH_C = +0,5 V i v EEPROM MCP4728.
- **Detektor A, B**: v 50 Ω zobrazit dBm, v 1 MΩ V š-š; vždy zohlednit ÷10. ADS1115: AIN0 det. A, AIN1 det. B, AIN2 det. C, AIN3 +5V3.

## Změny v10 (27. 11. 2026)

- **Hrana ↑/↓ nastavuje FPGA** (XOR v LUT, rozšíření `SET_CONFIG 0x09` na kanál A i B — úkol FPGA), ne SEL EP57; firmware posílá volbu hrany do FPGA a kalibruje rozdíl zpoždění ↑/↓ (K_CAL).
- **Vstup C:** U603 GPA2 = C_SEL → U609 IN3 → relé K107 (1 = C÷N do kanálu A); vstup D: GPA3 = D_SEL → U609 IN4 → K207 (1 = D÷N do kanálu B). Po přepnutí čekat ≥ 5 ms a zahodit rozpracované okno. Linky SEL0/SEL1 A, B odpadají.
- Pravidlo klidu C beze změny (TH_C +0,5 V, RST_C16 = 0, když C není vybrán; od v11 aktivní L, po resetu expanderu drží pull-down 4,7 kΩ R345/R445 dělič v klidu; do 28. 11. byl jen 100 kΩ v RN605, což proti vnitřnímu 25 kΩ nestačilo).
- **Hrana je implementovaná** (27. 11. 2026, neověřeno na desce): FPGA FW 0x050D (`SET_CONFIG 0x09` p1 bit2 = A invertovaný,
  bit1 = B invertovaný, CAPS bit26), STM v0.45.33 UART `fpga edge [a|b rise|fall]`. Po změně hrany je kanál 2 segmenty (50 ms)
  neplatný. Kmitočet a perioda na hraně nezávisí; s předděličkou FPGA P > 1 hrana nemá význam.
  **Ověřeno na desce 28. 11. 2026** (v0.45.34, FW 0x050D, bez vstupního modulu, A = ~137 MHz): `fpga edge` odešle `SET_CONFIG 0x09`
  0 / 4 / 6 / 2 podle hran, FPGA je přijme (echo o jeden poll pozadu), naměřený kmitočet se po přepnutí hrany A nezměnil (rozdíl < 2 mHz).
  **Neověřeno:** skutečný posun mezi hranami (šířka pulzu, interval) — potřebuje modul a vnější referenci. Korekci šířky pulzu po hranách
  zadává `fpga pw corr <high_ps> <low_ps>` (v0.45.34, nepersistuje se; `fpga pw clear` ji zruší); do doby kalibrace ze STATUS #401 se plní ručně.
- **Start pro v10 (nahrazuje kap. 2 body 3–5 verze 5):** MCP4728 D = 2048 (REF 1,024 V), A = B = 2048 (práh 0 V), C = 4048
  (TH_C +0,5 V, klid C); EEPROM MCP4728 viz v8 níže. Relé všechna 0 (monostabilní, bez pulzů). Hrana obou kanálů náběžná
  (`SET_CONFIG 0x09` bit1, bit2 = 0). Hystereze nenulová — výchozí stupeň zatím nerozhodnut (TODO). Pak práh a `OE_OUT` = 1 (v8).
- **Kap. 8 „VTADJ (MCP4728 C) podle kmitočtu“ neplatí:** detektor C je od v9 AD8317 bez VTADJ a kanál C DAC je TH_C.

## Změny v11 (28. 11. 2026): vstupy C a D, jména signálů

- **Dva vstupy 50 Ω / ÷16: C do kanálu A (relé K107, komparátor U103B), D do kanálu B (relé K207, komparátor U203B).** Dřívější „vstup C“ do B je nyní D.
  Všechna dřívější pravidla pro C (klidový stav, odměna ÷16, jen kmitočet, nikdy současně s přímým vstupem téhož kanálu) platí pro C i D.
- **Mapa expanderů (U602 0x20):** GPA0–7 = REL_CAL_A, REL_AC_A, REL_50_A, REL_X1_A, REL_CAL_B, REL_AC_B, REL_50_B, REL_X1_B;
  GPB0–7 = HYS_A1, HYS_A2, HYS_A3, **HYS_C**, HYS_B1, HYS_B2, HYS_B3, **HYS_D** (HYS_C = S4 komparátoru A pro vstup C, HYS_D = S4 komparátoru B pro vstup D).
- **U603 0x21 (pořadí pinů pro DPS, 28. 11. večer):** GPA0 **REL_FLT_A**, GPA1 **REL_FLT_B**, GPA2 **C_SEL** (K107, 1 = vstup C do A), GPA3 **D_SEL** (K207, 1 = vstup D do B) = U609 IN1–IN4;
  GPA4 **RST_C16** (aktivní L, 0 = dělič v klidu), GPA5 **DIV_C0** (S0), GPA6 **DIV_C1** (S1), GPA7 **OE_OUT**;
  GPB0 **PG_5V3** (H = v pořádku), GPB1 **PG_3V3** (H), GPB2 **PG_A** (L = v pořádku), GPB3 **PG_B** (L) — vstupy, jedno čtení GPIOB a maska 0x0F, v pořádku = 0b0011;
  GPB4 **RST_D16**, GPB5 **DIV_D0**, GPB6 **DIV_D1**, GPB7 **LED_STAT** (výstup, 1 = D607 svítí; doporučení: blikání 1 Hz = v pořádku, trvale = porucha napájení nebo I2C, zhasnuto = firmware neběží). Dělení SY89874U (S2 = 1 trvale): S1 S0 = 11 ÷16 (výchozí), 10 ÷8, 01 ÷4, 00 ÷2; vnitřní pull-up 25 kΩ drží ÷16, dokud jsou piny vstupy.
  **Pozor při inicializaci:** DIV piny (GPA5, GPA6, GPB5, GPB6) nastavit jako výstupy až po zápisu OLAT = 1 (jinak by chvíli platilo 00 = ÷2); ostatní nepoužité piny na výstupu 0. Volba (od 29. 11., viz „Prahy dělení pro 300 MHz“ níže): výstup dělení ≤ 270 MHz (mez 300 MHz × 0,9), tedy ÷2 do 540 MHz, ÷4 do 1,08 GHz, ÷8 do 2,16 GHz, ÷16 nad; číst hodnotu a násobit zvoleným dělením.
  Budiče U609: I1/O1 REL_FLT_A → K105, I2/O2 REL_FLT_B → K205, I3/O3 C_SEL → **K107_D**, I4/O4 D_SEL → K207_D.
- **MCP4728:** A TH_A, B TH_B, C **TH_CD** (jeden výstup pro oba vstupy, prahový zesilovač je v každém kanálu vlastní), D REF 1,024 V.
  Společný práh C a D: nelze nastavit různý; klid obou = +0,5 V (kód 4048).
- **ADS1115:** AIN0 DET_A, AIN1 DET_B, AIN2 DET_C, **AIN3 DET_D**. Hlídání +5V3 na AIN3 zrušeno (PG zdrojů se od v11 čtou zvlášť přes U603, viz níže).
- **Přepsané dřívější body:** „C na pinu A a B nikdy současně“ platí jen pro kanál, do kterého se vstup napojuje (C jen do A, D jen do B);
  C a D mohou běžet současně. „K207 / U609 IN3 = C_SEL“ z v10 je nyní IN4 = D_SEL → K207, IN3 = C_SEL → K107.

## Prahy dělení pro 300 MHz (29. 11. 2026)

Předpoklad: pin FPGA měří do 400 MHz (uživatel, změřit). **Úzké místo je LMK00804B: max. výstupní kmitočet 350 MHz, střída zaručená do 300 MHz `[D]`.** Pracovní mez výstupu do FPGA je proto **300 MHz** (A, B přímo i C, D po dělení).

| Dělení C/D | Mez 300 MHz | Přepnout nahoru (na vyšší N) nad | Přepnout dolů (na nižší N) pod |
|---|---|---|---|
| ÷2 | do 600 MHz | 540 MHz | – |
| ÷4 | do 1,2 GHz | 1,08 GHz | 420 MHz |
| ÷8 | do 2,4 GHz | 2,16 GHz | 840 MHz |
| ÷16 | do 4,8 GHz (LMH7322 končí na ≈ 2 GHz) | – | 1,68 GHz |

Nahoru se přepíná nad 90 % meze (f / N > 270 MHz), dolů až pod 70 % meze nižšího N (f / N_nižší < 210 MHz), aby rozsah na hraně nekmital.

Postup:
1. Po resetu a při ztrátě signálu vždy **÷16** (125 MHz při 2 GHz, bezpečné).
2. Změřit hrubý kmitočet, spočítat nejmenší N s f / N ≤ 270 MHz.
3. Zapsat DIV_x1 DIV_x0, krátce RST_x16 = 0 a zpět 1, počkat jedno hradlo.
4. Změřit znovu: f (= N × údaj) se musí shodovat s hrubou hodnotou na 1 %. Jinak (vypadávání hran nad mezí) vrátit o stupeň vyšší N a označit stav.
5. Rozlišení reciprokého čítače na N nezávisí; menší N jen přidá časových značek při regresi.

**Vstupy A, B (bez děliče):** uvádět **do 300 MHz** (dříve 200 MHz); 300–350 MHz jen jako „mimo zaručenou střídu LMK00804B“, nad 350 MHz signál přesměrovat na C/D. Pro 400 MHz by bylo nutné obejít LMK00804B (diferenciální výstup do FPGA) nebo dát A/B ÷2 přes SY89874U, viz `TODO.md`.

## Osciloskopická sonda na vstupech A, B (29. 11. 2026)

Na desce zůstává jen útlum ×1 / ÷10 (K104); vyšší napětí přes **pasivní sondu 1:1 / 10:1 / 100:1** na vstupu 1 MΩ.

- Nastavení na kanál: `sonda = 1 | 10 | 100` (SCPI `INPut[n]:PROBe 1|10|100`, uložit do flash desky STM spolu s nastavením kanálu, výchozí 1; 24LC256 modulu je chráněná WP a nese jen kalibraci).
- Celkový faktor = sonda × útlum modulu (1 nebo 10): práh, úrovně z AD8307 (přepočet dB → V), Vmax / Vmin ze sweepu, hystereze a nejistoty zobrazovat **na hrotu sondy**.
  Rozsah prahu na hrotu: sonda 10:1 → ±5,12 V (×1) / ±51,2 V (÷10); sonda 100:1 → ±51,2 V / ±512 V.
- Sonda je jen pro 1 MΩ: v režimu 50 Ω nastavení sondy ignorovat a upozornit (sonda 10:1 do 50 Ω dělí ≈ 1:200 a je přetížená).
- Ochrana: mez vstupu modulu ±50 V DC platí za sondou; přepočtená mez na hrotu (sonda × 50 V) se zobrazí jako informace, skutečný limit určuje sonda (typicky 300–600 V).
- Automatický práh a hystereze (níže) pracují s napětím na vstupu modulu; přepočet na hrot jen pro zobrazení.
- Kompenzace sondy: obdélník (např. K_CAL nebo vnější 1 kHz), uživatel ladí trimr sondy; firmware může zobrazit průběh ze sweepu prahu jako pomůcku.

## Automatický práh a hystereze (29. 11. 2026, podle Pendulum CNT-90)

Bez změny HW: používá prahový sweep (kap. 7), detektory (kap. 8) a samokalibraci hystereze. SCPI `INPut[n]:LEVel:AUTO ON|OFF|ONCE`
a `INPut[n]:HYSTeresis:AUTO ON|OFF`; na displeji u prahu a hystereze značka „AUTO“.

- **Automatický práh (50 %):** sweepem prahu najít Vmax a Vmin, při nichž FPGA ještě počítá hrany; práh = (Vmax + Vmin) / 2,
  pro náběh a doběh 10 % a 90 % rozkmitu. Odhad amplitudy z detektoru (AD8307 A/B, AD8317 C/D) zúží výchozí interval hledání;
  stejnosměrnou složku dá jen sweep. Jen opakující se signál, A/B 1 Hz až 200 MHz. Znovu spustit, když FPGA přestane počítat
  (žádná hrana po dobu 2 hradel) nebo se úroveň z detektoru změní o víc než 3 dB. Když rozkmit přesáhne rozsah prahu
  (×1: ±0,512 V), nejdřív ÷10 podle pravidel ochrany (kap. 4), pak sweep znovu. C a D mají společný TH_CD: automatický
  práh nastavit podle vybraného vstupu, druhý vstup dostane stejný práh (při dvou různých signálech hlásit konflikt).
- **Automatická hystereze (měření kmitočtu):** cíl ≈ 1/3 rozkmitu (jako CNT-90), zvolit největší stupeň ≤ Vpp/3
  (A/B: 0 / 3,5 / 16 / 21 / 55 mV, skutečné hodnoty ze samokalibrace v EEPROM). Hystereze 0 jen při strmosti
  π·f·Vpp ≥ 50 V/µs a vypnutém filtru 97 kHz, jinak nejméně 3,5 mV, se zapnutým filtrem nejméně 16 mV (`ANALYZA_KANALY_2026-11-29.md` kap. 3).
  Při nestabilním počtu (rozptyl po sobě jdoucích hodnot nad očekávaný šum) o stupeň výš.
- **Automatická hystereze (interval, šířka impulzu, náběh):** nejmenší nenulový stupeň (3,5 mV) a **kompenzace hystereze**:
  komparátor překlápí na prahu ± H/2, proto pro náběžnou hranu nastavit DAC na požadovaný práh − H/2, pro sestupnou + H/2
  (H = změřená hystereze stupně). Když měření používá obě hrany téhož kanálu (šířka impulzu), kompenzovat nelze jedním DAC:
  ponechat 3,5 mV a do nejistoty uvést ±H/2. Cíl: chyba spouštěcí úrovně ≈ 2 mV místo 15–20 mV bez kompenzace.
- **C/D:** dnes hystereze 0 / 3,5 mV (S4). Varianta ADCMP582 (`ANALYZA_KANALY_2026-11-29.md`): 4 mV pevně / 20 mV, nikdy 0;
  výsledek neplatný při π·f·Vpp < 50 V/µs.

## Funkční revize schématu v10 (28. 11. 2026)

- **Nepoužité vývody expandérů:** po resetu jsou MCP23017 vstupy bez pull-upu (plavou). Při inicializaci nastavit U603 GPA1–GPA3
  a GPB0–GPB7 jako výstupy v log. 0 (IODIR = 0, OLAT = 0); od 28. 11. jen U603 GPB7 (DIV piny OLAT = 1, GPB0–3 jsou vstupy PG; viz mapa U603 výše).
  GPA7 a GPB7 jsou u MCP23017 jen výstupy (DS20001952); použité jsou jako výstupy (U602 GPA7 = REL_X1_B, GPB7 = HYS_D, U603 GPA7 = OE_OUT).
- **J601 pin 9:** v netlistu i gerberech desky STM je J4.9 síť **PI8** (oprava 14. 12.; dřívější „GND“ neplatí), PI8 = /FLT USB-C platí pro rev. 2.1
  (STATUS #387). Modul pin 9 nepřipojuje, takže je to bezpečné pro obě revize; firmware na něm nic nečeká.
- **OE LMK00804B:** pull-down zesílen na 4,7 kΩ (vnitřní pull-up 51 kΩ, IIL až 150 µA): bez zápisu `OE_OUT` = 1 jsou výstupy
  spolehlivě v Hi-Z.
- **Hladina +5V3** (do 28. 11. 2026 +5V4): jmenovitě 5,31 V (R802 23,2 kΩ), nejhůř 5,15–5,48 V. Hlídání na ADS1115 AIN3 **zrušeno ve v11**
  (AIN3 je DET_D), napájení hlídají čtyři signály PG zvlášť, čtené z expanderu U603 (GPB0 PG_5V3, GPB1 PG_3V3, GPB2 PG_A, GPB3 PG_B).

## Doplněno revizí v8 (26. 11. 2026, `REVIZE_2026-11-26.md` kap. 10)

- **EEPROM MCP4728 při prvním startu**: A = B = C = kód 4048 (práh +0,5 V; V_A = 2,024 V), D = kód 2048 (REF 1,024 V). Po zapnutí pak komparátory stojí (R02, oprava R20).
- **K_CAL bere J6 „CLK_OUT_2“ desky FPGA = Si5356 pár CLK4/5 = UART `gen 4`** (netlist: CLK4 pin 14 → R70 → J6; ověřeno v `uart_gen_cmd`: `gen 2` = CLK2/3 = J15 „CLK_OUT_1“, `gen 6` = CLK6/7 = J7 „CLK_OUT_3“). Starší text „`gen 2`“ pro K_CAL byl chybný (R18).
- **J601 pin 9 (PI8)** je na desce STM /FLT USB-C: modul ho nepřipojuje, firmware na něm nic nečeká (R21).
- **Pořadí inicializace**: hystereze → práh → teprve pak `OE_OUT` = 1 (U603 GPA7, výstupy LMK00804B do FPGA; po resetu Hi-Z, R11).
- **AC v 1 MΩ**: C101 je 1 µF, τ = 1 s → po přepnutí čekat 5 s (dřív 0,5 s) (R08).
- ~~**Přetížení 50 Ω**: … ≤ 3 ms~~ → nahrazeno v „Aktuální stav“ (≈ 5 ms, jen aktivní kanál; audit 4. 12. K2).
- **Vstup C** uvádět do 1,5 GHz, dokud mez neověří měření (R12). LT5537 pod 10 MHz: úroveň označit jako orientační (R13).

# Verze 5 — HISTORIE (bistabilní relé, SET/RST; neplatí, viz „Aktuální stav“ nahoře)

Nic z toho zatím není v kódu. Dnešní stav: SCPI `INPut[n]:` vrací −241 (STATUS #189), encoder na hlavní obrazovce
čeká na parametry vstupu (STATUS #78, #90). Číslování a adresy podle `ZAPOJENI.md`.

## 1. Sběrnice a linky

- **I2C2** (PH4, PH5; J4 piny 14 SDA, 15 SCL), 400 kHz. Deska STM nemá pull-upy, dává je modul (2,2 kΩ).
  Bez modulu sběrnice plave: timeouty, obnova sběrnice (9 pulzů SCL), analogový filtr zapnutý, zvážit DNF 2–4
  (`POZADAVKY_FW_Z_HW_REVIZE_2026-11-15.md` bod 11).
- **Adresy:** MCP23017 0x20, ADS1115 0x48, TMP117 0x49, 24LC256 0x50, MCP4728 0x60. Sběrnice je jen pro modul.
- **24LC256 je chráněná proti zápisu** (WP = 1 přes R615, od 29. 11.). Zápis jen se zkratovanou JP601 při kalibraci; firmware po každém zápisu přečte stránku zpět a při neshodě ohlásí „EEPROM chráněna (JP601)“ (chování ACK při WP = 1 neověřeno `[?]`). Uživatelská nastavení (sonda, prahy) proto ukládat do flash desky STM, ne do 24LC256.
  MCP4728 nikdy General Call 0x06.
- **Rozpočet I2C2 (28. 11. 2026, výpočet `[O]`; bajt = 9 hodin SCL, start/stop ≈ 1 hodina):**

| Provoz | Hodin SCL na přenos | Četnost | 100 kHz | 400 kHz |
|---|---|---|---|---|
| ADS1115: zápis konfigurace (kanál, single-shot) + nastavení ukazatele + čtení 2 B | ≈ 85 | **128 SPS** (4 kanály, 32 vzorků/s na kanál) | ≈ 11 % | ≈ 2,7 % |
| (pro srovnání ADS1115 na 860 SPS) | ≈ 85 | 860 SPS | ≈ 73 % | ≈ 18 % |
| PG z U603: GPIOB (1 bajt) | ≈ 39 | 10 Hz | 0,5 % | 0,1 % |
| TMP117: čtení teploty (ukazatel zůstává na 0x00) | ≈ 30 | 2 Hz | < 0,1 % | < 0,1 % |
| MCP4728: binární hledání prahu (≈ 24 zápisů po 38 hodinách) | ≈ 900 | jednou za ≈ 1 s hledání | ≈ 1 % | 0,2 % |
| MCP23017: relé, hystereze, SEL, DIV (OLATA + OLATB jedním zápisem) | ≈ 30 | jen při změně | ~0 | ~0 |
| 24LC256: čtení ≈ 1 kB kalibrace | ≈ 9 300 | jednou při startu | 93 ms | 23 ms |

  Pravidla: **400 kHz** (24LC256 dovoluje nejvýš 400 kHz, Fast-mode Plus by chtěl 24FC256); pull-upy 2,2 kΩ stačí pro náběh ≤ 300 ns do ≈ 160 pF,
  na prototypu změřit náběh SCL. **ADS1115 128 SPS**, single-shot, kruhově AIN0 → AIN3, konec převodu hlásí ALERT/RDY
  (Hi_thresh MSB = 1, Lo_thresh MSB = 0, COMP_QUE ≠ 11), bit OS nepollovat. Šum při ±4,096 V: 128 SPS 125 µV š-š, 860 SPS 267 µV š-š
  (DS tab. 6-1), obojí ≤ 0,01 dB detektoru, takže 860 SPS nic nepřináší. MCP23017 číst a zapisovat oba porty jedním přenosem.
  24LC256 zapisovat po stránkách 64 B a po každé stránce čekat 5 ms časovačem (ne ACK polling, který blokuje sběrnici).
- **Klidná sběrnice při měření:** během jemného měření (okno TDC, interval, jednorázový děj) nespouštět žádný I2C přenos;
  ADS1115 a PG jen mezi okny (převod ADS1115 smí běžet, je analogově na modulu, ale čtení až po okně). Změny relé, hystereze
  a prahu nikdy během okna. Vliv provozu I2C na jitter ověřit měřením (stejný signál s I2C v klidu a s ADS1115 na 860 SPS).
- **GPIO na J4** (pomalé hrany `GPIO_SPEED_FREQ_LOW`, vedou vedle I2C2, bod 10 téhož dokumentu):

| Pin J4 | Síť | Směr | Funkce |
|---|---|---|---|
| 7 | PC6 (síť TIM3_CH1) | výstup | RESET̅ MCP23017 (klid H, pull-up na modulu) |
| 8 | PC7 (síť TIM3_CH2) | vstup, EXTI sestupná | **EXP_INT** = INTB U603 (od 28. 11.): IOCON.ODR = 1 (otevřený kolektor; pull-up 10 kΩ R606 a 1 kΩ R626 na modulu), GPINTENB = 0x0F (PG_5V3…PG_B), INTCONB = 0 (přerušení při každé změně); v obsluze přečíst INTCAPB a GPIOB, tím se INT uvolní. PG se dál čte i periodicky (kontrola) |
| 11 | PA6 | vstup, EXTI | ALERT/RDY ADS1115 (otevřený kolektor, pull-up na modulu) |
| 9 | PI8 | — | nepoužívat (rev. 2.1: USB-C) |
| 3–6, 12, 13, 16, 17, 18 | SPI3, ADC1_INP5, DAC1_OUT1 (PA4), USART2, +5V | — | od v11 **nepřipojeny** (modul tam nic nevede); PG zdrojů jsou v U603, LDAC MCP4728 je na GND |

## 2. Start

1. Po pulzu RESET̅ a nastavení IODIR (krok 2) číst PG z U603 (GPIOB bity 0–3, vstupy; v pořádku = 0b0011): počkat, až PG_5V3 a PG_3V3 = H a PG_A, PG_B = L (opačná polarita než u LMR33630, DS LM27762 tab. 6-1: PGOOD = L při OUT± > 95 %), případně hlásit, který chybí. Žádný PG nevede na J601.
2. MCP23017: pulz RESET̅, všechny linky výstupy v log. 0 (pull-down to drží i předtím).
3. MCP4728: nejdřív D = 2048 (REF 1,024 V), pak A = B = 2048 (práh 0 V), C = VTADJ ≈ 0,85 V (kód ≈ 1700).
   Stejné hodnoty uložit do EEPROM MCP4728 jako výchozí po zapnutí.
4. Relé: pulz RST_A a RST_B 30 ms (bistabilní relé drží stav i bez napájení). Výsledek: BNC, DC, 1 MΩ, ÷10, útlum v cestě 50 Ω, K_CAL vypnuto.
5. SEL0_A = 0 (÷16), SEL1 = 0 (náběžná), hystereze 12 mV (HYS = 01).
6. TMP117: 2 Hz. EEPROM: přečíst identifikaci a kalibraci (bod 9).
7. ADS1115: režim „conversion ready“ na ALERT, single-shot, kruhově AIN0–AIN3 (DET_A až DET_D), **128 SPS** (7,8 ms převod, 32 vzorků/s na kanál); nepoužívané kanály vynechat. Mezi měřicími okny, viz „Klidná sběrnice“ v bodě 1.

## 3. Přepínání vstupu

- Pořadí: RST kanálu 30 ms → potřebné linky SET naráz 30 ms → čekat 10 ms (vazba AC v 1 MΩ dalších 0,5 s).
- Linky SET: `50` (K102 + K105 → cesta 50 Ω), `X1` (K103 + K104 → bez útlumu), `AC` (K101 → vazba AC), `KCAL` (K106 + K206, oba kanály).
- Nikdy současně SET a RST téhož kanálu. Relé nespínat se signálem nad 30 V (nelze změřit; výchozí 1 MΩ ÷10 je bezpečný).
- K_CAL vrací RST kanálu (resetuje i K106, K206).

## 4. Ochrana

- Po zapnutí a při každé změně nastavení nejdřív s útlumem (×10).
- Na ×1 přepnout až po změření amplitudy s útlumem (sweep, detektor): amplituda na VP v ×1 nesmí přesáhnout ≈ ±0,45 V.
- V ×1 hlídat detektor; při překročení meze (nastavit u ≈ +10 dBm na VP) okamžitě RST kanálu a hlášení do UI a SCPI.
- 1 MΩ v ×1 snese střídavě trvale jen ≈ 9 V š-š nad 30 MHz (dioda BUF802 100 mA); rozsah ×1 je stejně ±0,5 V, takže stačí totéž pravidlo.

## 5. Rozsah a jednorázové události

- Kanál A: nový signál přes ÷16 (SEL0_A = 0). Nad 190 MHz ÷16, pod 180 MHz ÷1 (SEL0_A = 1 zastaví i děličku).
  Strop FPGA pracovně 200 MHz; ÷16 dá při 3 GHz 187,5 MHz.
- V režimu ÷16 násobit změřený kmitočet 16× (k tomu vnitřní předdělička FPGA, jak dnes).
- Kanál B: vždy ÷1; nad 200 MHz hlásit „mimo rozsah B“.
- Jednorázové události (okno UDÁLOSTI, `fpga ev`, `fpga ab`, `fpga pw`): oba kanály ÷1 před spuštěním, během měření rozsah nepřepínat.

## 6. Práh, hystereze, sklon

- V_TH = (V_A − V_D) / 2; kód = 2048 + V_TH / 0,25 mV (×1). S útlumem 20 dB nebo ÷10 je práh na vstupu desetkrát větší.
- Hystereze: HYS A1 A0 = 00 / 01 / 10 / 11 → 0 / 12 / 31 / 52 mV (skutečnou změří samokalibrace). Výchozí 12 mV; 0 jen pro strmé hrany (≥ 50 V/µs).
- Sklon: SEL1 = 1 → sestupná hrana (oba kanály). V ÷16 bez vlivu.

## 7. Prahový sweep

- Automatický práh: binárním hledáním najít nejvyšší a nejnižší práh, při kterém FPGA ještě počítá hrany; 50 % = střed; ≈ 1 s, jen opakující se signál.
- Samokalibrace ofsetu a hystereze: K_CAL zapnutý, generátor vypnutý (VP = 0 V); práh nahoru a dolů, FPGA hlásí překlopení:
  střed = ofset, rozdíl = skutečná hystereze. Po startu a při změně teploty o 5 °C (TMP117).

## 8. Detektory

- Výkon na bufferu A, B (AD8307, v11) = V / 0,025 − 84 + 18,0 dB (odbočka 332 Ω / 49,9 Ω se zátěží 1,1 kΩ), tedy ve dBm ekvivalentu sinusu; strmost 25 mV/dB, průsečík −84 dBm, na konektoru ×1 +0,2 dB, ÷10 +19,4 dB `[D]`. Platný rozsah detektoru 0,25–1,72 V. Kanál C a D: AD8317 22 mV/dB.
- Strmost a průsečík pro každý kanál kalibrovat přes K_CAL dvěma úrovněmi (s útlumem a bez), uložit do EEPROM.
- VTADJ (MCP4728 C) podle změřeného kmitočtu: 100 MHz 0,89 V; 900 MHz 0,86 V; 1,9 GHz 0,80 V; 2,14 GHz 0,84 V; 2,6 GHz 0,83 V; 3,6 GHz 0,90 V `[D]`.

## 9. Kalibrace přes K_CAL

- Si5356 CLK_4 (`gen 4`, J6 desky FPGA) → J105. KCAL = 1, oba kanály stejně nastavené.
- **Nula A–B:** interval A→B pro každé nastavení, uložit posun.
- **Matice zpoždění:** impedance × útlum × sklon × hystereze, vztaženo k referenční cestě.
- **Kalibrace TDC přes vstupní cestu** (postup #347): kmitočet nesoudělný se 100 MHz (např. 11,603104 MHz jako `tdc cal gen`).
- **Řetězec prahu ve výrobě:** multimetr na TP_TH_A a TP_TH_B při kódech 1024 a 3072 → zisk a ofset.

Návrh obsahu EEPROM 24LC256: hlavička (značka, verze, výrobní číslo, datum), práh A/B (zisk, ofset), ofset komparátoru a hystereze
(s teplotou), detektory A/B (strmost, průsečík), matice zpoždění, CRC. Uspořádání ještě navrhnout.

## 10. Rozhraní pro uživatele

- SCPI `INPut[n]:COUPling|IMPedance|ATTenuation|LEVel|HYSTeresis` napojit (dnes −241); doplnit `SLOPe` a `LEVel:AUTO`.
  Hysterezi zaokrouhlit na nejbližší stupeň a vrátit skutečnou hodnotu.
- Encoder na hlavní obrazovce: cyklus práh A/B, hystereze A/B (UI_ENCODER_NAVRH, STATUS #78).
- `status`: řádek VSTUPNÍ MODUL (PG, chyby I2C2, stav relé, teplota, úrovně detektorů, poslední zásah ochrany).

## 11. Dokumenty k přepsání

- `citac_zadani_predavaci.md` §3, §5 (zadání vstupního modulu) a STATUS #78 (adresy, mapa GPIO, I2C2 místo I2C1).
