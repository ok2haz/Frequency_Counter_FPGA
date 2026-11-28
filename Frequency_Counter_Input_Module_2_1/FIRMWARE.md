# Požadavky na firmware STM32 (vstupní modul)

## Změny ve verzi 7 (26. 11. 2026) — mají přednost před textem v5 níže

- **Relé monostabilní**: jedna linka na relé (U602 GPA → TBD62083; filtr U603 GPA5/6 → U609 TBD62083), log. 1 = sepnuto. Žádné pulzy
  SET/RST ani časování 30 ms; po přepnutí čekat 5 ms (≤ 3 ms `[D]`), u AC v 1 MΩ 0,5 s. Výchozí stav = vše 0 (bezpečný).
- **Druhý expandér U603 (0x21)**: SEL0/SEL1 pinu A a B, RST_C16, REL_FLT_A/B.
- **Výběr pinu A**: SEL 00 A↑, 01 A↓, 10 C÷16, 11 nepoužito; pin B obdobně s B. C dělí vždy ÷16 (jen kmitočet). C na pinu A a B nikdy současně.
- **Hystereze**: v kanálu nejvýš jeden spínač S1 (3,5 mV) / S2 (16 mV) / S3 (55 mV), nebo S1+S2 (21 mV); C jen S4 (3,5 mV).
- **MCP4728**: A TH_A, B TH_B, **C TH_C**, D REF 1,024 V (VTADJ ADL5513 je pevný dělič). Nevyužitý C: TH_C = +0,5 V.
- **ADS1115**: AIN0 detektor A, AIN1 detektor B, AIN2 detektor C, AIN3 hlídání +5V4 (dělič 1 : 2).
- **Filtr 97 kHz**: s filtrem povolit jen kmitočet/periodu (zpoždění RC), interval a korekci zpoždění zakázat.
- **Slabý signál**: podle detektoru varovat, že přesnost jednorázového času je omezena jitterem.
- **K_CAL**: vždy s 50 Ω a ×1; generátor Si5356 CLK_2 po dobu K_CAL obsadit a pak vrátit nastavení uživatele.
- **Nevybraný vstup C**: TH_C = +0,5 V, RST_C16 = 1 (bez přepínání na GHz vedle kanálu A); TH_C = +0,5 V i v EEPROM MCP4728.
- **Detektor A, B**: v 50 Ω zobrazit dBm, v 1 MΩ V š-š; vždy zohlednit ÷10. ADS1115: AIN0 det. A, AIN1 det. B, AIN2 det. C, AIN3 +5V4.

## Změny v10 (27. 11. 2026)

- **Hrana ↑/↓ nastavuje FPGA** (XOR v LUT, rozšíření `SET_CONFIG 0x09` na kanál A i B — úkol FPGA), ne SEL EP57; firmware posílá volbu hrany do FPGA a kalibruje rozdíl zpoždění ↑/↓ (K_CAL).
- **Vstup C:** U603 GPA0 = C_SEL → U609 IN3 → relé K207 (1 = C÷16 do kanálu B). Po přepnutí čekat ≥ 5 ms a zahodit rozpracované okno. Linky SEL0/SEL1 A, B odpadají.
- Pravidlo klidu C beze změny (TH_C +0,5 V, RST_C16 = 1, když C není vybrán).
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

## Doplněno revizí v8 (26. 11. 2026, `REVIZE_2026-11-26.md` kap. 10)

- **EEPROM MCP4728 při prvním startu**: A = B = C = kód 4048 (práh +0,5 V; V_A = 2,024 V), D = kód 2048 (REF 1,024 V). Po zapnutí pak komparátory stojí (R02, oprava R20).
- **K_CAL bere J6 „CLK_OUT_2“ desky FPGA = Si5356 pár CLK4/5 = UART `gen 4`** (netlist: CLK4 pin 14 → R70 → J6; ověřeno v `uart_gen_cmd`: `gen 2` = CLK2/3 = J15 „CLK_OUT_1“, `gen 6` = CLK6/7 = J7 „CLK_OUT_3“). Starší text „`gen 2`“ pro K_CAL byl chybný (R18).
- **J601 pin 9 (PI8)** je na desce STM /FLT USB-C: modul ho nepřipojuje, firmware na něm nic nečeká (R21).
- **Pořadí inicializace**: hystereze → práh → teprve pak `OE_OUT` = 1 (U603 GPA7, výstupy LMK00804B do FPGA; po resetu Hi-Z, R11).
- **AC v 1 MΩ**: C101 je 1 µF, τ = 1 s → po přepnutí čekat 5 s (dřív 0,5 s) (R08).
- **Přetížení 50 Ω**: úroveň nad +24 dBm → okamžitě uvolnit K102 (≤ 3 ms) a ohlásit (R10).
- **Vstup C** uvádět do 1,5 GHz, dokud mez neověří měření (R12). LT5537 pod 10 MHz: úroveň označit jako orientační (R13).

# Verze 5

Nic z toho zatím není v kódu. Dnešní stav: SCPI `INPut[n]:` vrací −241 (STATUS #189), encoder na hlavní obrazovce
čeká na parametry vstupu (STATUS #78, #90). Číslování a adresy podle `ZAPOJENI.md`.

## 1. Sběrnice a linky

- **I2C2** (PH4, PH5; J4 piny 14 SDA, 15 SCL), 400 kHz. Deska STM nemá pull-upy, dává je modul (2,2 kΩ).
  Bez modulu sběrnice plave: timeouty, obnova sběrnice (9 pulzů SCL), analogový filtr zapnutý, zvážit DNF 2–4
  (`POZADAVKY_FW_Z_HW_REVIZE_2026-11-15.md` bod 11).
- **Adresy:** MCP23017 0x20, ADS1115 0x48, TMP117 0x49, 24LC256 0x50, MCP4728 0x60. Sběrnice je jen pro modul.
  MCP4728 nikdy General Call 0x06.
- **GPIO na J4** (pomalé hrany `GPIO_SPEED_FREQ_LOW`, vedou vedle I2C2, bod 10 téhož dokumentu):

| Pin J4 | Síť | Směr | Funkce |
|---|---|---|---|
| 7 | TIM3_CH1 | výstup | RESET̅ MCP23017 (klid H, pull-up na modulu) |
| 8 | TIM3_CH2 | vstup | PG modulu (H = oba spínané zdroje v pořádku) |
| 11 | PA6 | vstup, EXTI | ALERT/RDY ADS1115 (otevřený kolektor, pull-up na modulu) |
| 13 | PA4 | výstup | LDAC̅ MCP4728 (klid H; L = převzít nové hodnoty všech kanálů naráz) |
| 9 | PI8 | — | nepoužívat (rev. 2.1: USB-C) |

## 2. Start

1. Počkat na PG = H.
2. MCP23017: pulz RESET̅, všechny linky výstupy v log. 0 (pull-down to drží i předtím).
3. MCP4728: nejdřív D = 2048 (REF 1,024 V), pak A = B = 2048 (práh 0 V), C = VTADJ ≈ 0,85 V (kód ≈ 1700).
   Stejné hodnoty uložit do EEPROM MCP4728 jako výchozí po zapnutí.
4. Relé: pulz RST_A a RST_B 30 ms (bistabilní relé drží stav i bez napájení). Výsledek: BNC, DC, 1 MΩ, ÷10, útlum v cestě 50 Ω, K_CAL vypnuto.
5. SEL0_A = 0 (÷16), SEL1 = 0 (náběžná), hystereze 12 mV (HYS = 01).
6. TMP117: 2 Hz. EEPROM: přečíst identifikaci a kalibraci (bod 9).
7. ADS1115: režim „conversion ready“ na ALERT, střídat AIN0 (DET_A) a AIN1 (DET_B), 860 SPS (≈ 2,3 ms na kanál).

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

- Výkon na VP = (V − V0) / strmost + oprava odbočky 26,1 dB; ADL5513 21 mV/dB, průsečík −88 dBm; AD8307 25 mV/dB, průsečík −84 dBm `[D]`.
- Strmost a průsečík pro každý kanál kalibrovat přes K_CAL dvěma úrovněmi (s útlumem a bez), uložit do EEPROM.
- VTADJ (MCP4728 C) podle změřeného kmitočtu: 100 MHz 0,89 V; 900 MHz 0,86 V; 1,9 GHz 0,80 V; 2,14 GHz 0,84 V; 2,6 GHz 0,83 V; 3,6 GHz 0,90 V `[D]`.

## 9. Kalibrace přes K_CAL

- Si5356 CLK_2 (dnešní `gen 2`) → J105. KCAL = 1, oba kanály stejně nastavené.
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
