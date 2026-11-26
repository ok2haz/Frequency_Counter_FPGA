# Parametry vstupního modulu (verze 5)

Potvrzeno uživatelem 24. 11. 2026. Čísla `[O]` jsou výpočet ze skriptu `calc5.py` z hodnot `[D]` v datasheetech.
Kanál B má stejné vstupy a citlivost jako kanál A, jen nemá děličku ÷16.

## Vstupy

| Parametr | Hodnota | Podmínka, odvození |
|---|---|---|
| Kmitočet A, 50 Ω | DC – ≥ 1,5 GHz, typicky 3 GHz `[O]` | komparátor 8 GHz `[D]`, EP11 > 3 GHz typ. `[D]`, EP33 > 4 GHz typ. `[D]`, relé do 5 GHz `[D]`; zaručené minimum žádný výrobce neudává |
| Kmitočet B | DC – 200 MHz `[O]` | strop pinu FPGA, pracovní předpoklad (změřeno ≥ 200 MHz, STA 142–175 MHz); komparátor B sám jede výš |
| Kmitočet, 1 MΩ | DC – ≈ 400 MHz (×1), ≈ 530 MHz (÷10) `[O]` | zdroj 50 Ω proti ≈ 8 / 6 pF vstupu; BUF802 2,6 GHz `[D]` |
| Impedance | 50 Ω (47–53 Ω `[D]`) nebo 1 MΩ ∥ ≈ 8 pF `[O]` | zakončení na čipu ADCMP582; odbočka detektoru 1 kΩ ubere 0,2 dB |
| PSV, vstup 50 Ω | ≈ 1,3 do 1,5 GHz, ≈ 1,6 do 3 GHz `[O]` | 6 průchodů kontaktem (≤ 1,25 každý `[D]`), YAT-20A+ ≤ 1,5 do 5 GHz `[D]`; změřit VNA |
| Vazba | DC nebo AC; AC 50 Ω od 16 kHz, 1 MΩ od 1,6 Hz `[O]` | C101 100 nF ∥ 1 nF, 100 V |
| Útlum | 50 Ω: 0 / 20 dB; 1 MΩ: ×1 / ÷10 | jedna volba „útlum“ (K103 + K104); ÷10 kompenzovaný trimrem CT106 |

## Citlivost (sinus, práh na středu signálu)

Model: hystereze + 2 × chyba prahu 1 mV + 10 σ šumu (σ = 0,12 mV na 50 Ω `[D]`, 0,19 mV přes BUF802 `[D]`),
děleno útlumem cesty. Bez hystereze navíc strmost ≥ 50 V/µs `[D]`. S útlumem 20 dB nebo ÷10 vše × 10.

| Kmitočet | 50 Ω, hystereze 12 mV | 50 Ω, bez hystereze | 1 MΩ ×1, hystereze 12 mV |
|---|---|---|---|
| 10 MHz | 15,8 mV š-š | 1,69 V š-š | 16,2 mV š-š |
| 100 MHz | 15,8 mV | 170 mV | 16,7 mV |
| 200 MHz | 15,9 mV | 85 mV | 18,2 mV |
| 300 MHz | 16,0 mV | 57 mV | 20,4 mV |
| 1 GHz | 16,7 mV | 17,8 mV | 47 mV |
| 1,5 GHz | 17,2 mV | 12,3 mV | — |
| 3 GHz | 19,6 mV | 7,0 mV | — |

15,8 mV š-š odpovídá −32 dBm do 50 Ω.

## Spouštění

| Parametr | Hodnota | Podmínka, odvození |
|---|---|---|
| Proměnný práh | v celém kmitočtovém rozsahu | komparátor je před děličkou ÷16 |
| Rozsah prahu | ±0,512 V (×1); ±5,12 V (útlum 20 dB nebo ÷10); 1 MΩ ×1 ±0,533 V | obvodově omezeno: rozdíl vstupů komparátoru ±2 V `[D]`, klamp 1,3 V |
| Krok prahu | 0,25 mV (×1), 2,5 mV (útlum) | MCP4728 12 bit, reference 2,048 V `[D]`, rozdílový zesilovač ÷2 |
| Přesnost prahu | bez kalibrace až ±30 mV `[O]`; po kalibraci ±(1 mV + INL), INL max. 3,25 mV `[D]` | DAC: ofset ≤ 20 mV, zisk ±1,25 %, reference ±2 % `[D]`; OPA277U ≤ 20 µV `[D]` |
| Šum prahu | ≈ 13 µV ef. `[O]` | DAC 1,2 µV/√Hz `[D]`, filtr 1 ms, ustálení ≈ 5 ms |
| Drift prahu | ≈ 15 µV/°C u 0 V, ≈ 35 µV/°C u ±0,5 V `[O]` | komparátor 10 µV/°C `[D]`, reference DAC 45 ppm/°C `[D]` |
| Hystereze | 0 / ≈ 12 / ≈ 31 / ≈ 52 mV (rozptyl 9–14, 26–37, 43–60 mV) `[O]` | proud do HYS 0 / 155 / 295 / 414 µA, obr. 8 DS `[D]`; samokalibrace změří skutečnou |
| Sklon | náběžná nebo sestupná, oba kanály | MC100EP57 prohodí diferenciální pár, bez rozdílu zpoždění |
| Automatický práh | střed mezi minimem a maximem | prahový sweep: firmware posouvá práh, FPGA počítá hrany; jen opakující se signál, ≈ 1 s |

## Úroveň signálu

| Parametr | Hodnota | Podmínka, odvození |
|---|---|---|
| Detektor A | ADL5513: 1 MHz – 4 GHz, 80 dB (±3 dB), 21 mV/dB, průsečík −88 dBm `[D]` | VTADJ 0,80–0,90 V podle kmitočtu `[D]` |
| Detektor B | AD8307: DC – 500 MHz, 92 dB, 25 mV/dB, průsečík −84 dBm `[D]` | |
| Odbočka | −26,1 dB (953 Ω + 49,9 Ω), zátěž VP 1 kΩ `[O]` | VP −32 až +12 dBm → na detektoru −58 až −14 dBm |
| Převodník | ADS1115, 16 bit, výstup ALERT na STM | hlídání přetížení, prahy v ADS1115 |

## Ochrana a největší vstup

| Parametr | Hodnota | Podmínka, odvození |
|---|---|---|
| 50 Ω bez útlumu | lineárně ±0,5 V; +15 dBm ze zdroje 50 Ω `[O]` | BAT15-04W: dioda 19 mA při +15 dBm, 75 mA při +20 dBm (IF 110 mA `[D]`) |
| 50 Ω s útlumem 20 dB | lineárně ±5 V; +27 dBm (0,5 W) `[O]` | YAT-20A+ 0,8 W při 25 °C, 0,6 W při 85 °C `[D]`; relé 1 W `[D]` |
| 1 MΩ | ±50 V ss; střídavě v ×1 trvale ≈ 9 V š-š nad 30 MHz, 14 V š-š při 10 MHz `[O]` | 330 pF + 33 Ω do diody BUF802: 100 mA trvale, přechodově víc `[D]`; v ÷10 desetkrát víc |
| Rozdíl vstupů komparátoru | nejhůř 1,81 V (50 Ω), 1,71 V (1 MΩ) | dovoleno ±2 V `[D]` |
| Výchozí stav | útlum 20 dB, 1 MΩ, DC, K_CAL vypnuto | po zapnutí a po každé změně; ×1 až po změření amplitudy |
| ESD | BUF802 ±1 kV HBM `[D]` | ověřit pistolí `[?]` |

## Výstupy do desky FPGA

| Parametr | Hodnota | Podmínka, odvození |
|---|---|---|
| Úroveň | LVCMOS 3,3 V, zdroj 7 Ω + 43,2 Ω `[D]` | LMK00804B, zdrojové zakončení koaxu 50 Ω |
| Úroveň na pinu FPGA | R19, R20 = 120 Ω (dnes): ≈ 2,33 V, 19 mA `[O]`; 1 kΩ (TODO): 3,14 V | VIH LVCMOS33 2,0 V; LMK00804B zkoušený do 50 Ω k VDDO/2 (≈ 27 mA) `[D]` |
| Režim ÷1 | do 200 MHz; jednorázové události vždy ÷1 | LMK00804B 350 MHz `[D]`, omezuje pin FPGA |
| Režim ÷16 (jen A) | vstup do ≥ 3 GHz typ. → do FPGA ≤ 187,5 MHz | automatika: ÷16 nad 190 MHz, ÷1 pod 180 MHz `[O]` |
| Hrana | 0,05–0,7 ns (20–80 %) `[D]` | LMK00804B |

## Časování

| Zdroj | Hodnota |
|---|---|
| Jitter cesty ÷1, kanál A (ADCMP582, EP11, EP57, LMK00804B) | 0,32 ps typ., 1,06 ps max. `[D]` |
| Jitter cesty ÷1, kanál B (ADCMP582, EP57, LMK00804B) | 0,25 ps typ., 0,36 ps max. `[D]` |
| Šum vstupu / strmost | 1 V/ns 0,12 ps; 0,1 V/ns 1,2 ps; sinus 10 MHz 1 V š-š 3,9 ps `[O]` |
| Disperze komparátoru | 10–15 ps `[D]`, korekce podle amplitudy |
| Zpoždění ÷1 bez koaxu | A 2,27 ns (1,56–3,12), B 2,05 ns (1,41–2,86) `[D]`; rozdíl vyruší nula A–B přes K_CAL |
| Rozdíl cest (impedance, útlum, sklon, hystereze) | desítky až stovky ps `[O]`; matice zpoždění v EEPROM |
| TDC ve FPGA | 30–250 ps `[M]`, dnes rozhodující |

## Řízení a napájení

| Parametr | Hodnota | Podmínka, odvození |
|---|---|---|
| Rozhraní | I2C2 400 kHz: 0x20, 0x48, 0x49, 0x50, 0x60; GPIO J601.7, 8, 11, 13 | vlastní sběrnice modulu, pull-upy 2,2 kΩ na modulu |
| Přepnutí cesty | RST 30 ms + SET 30 ms + 10 ms; AC 1 MΩ dalších 0,5 s | bistabilní relé: pulz ≥ 20 ms, přítah ≤ 5 ms `[D]` |
| Napájení | VBUS 12–24 V z J601; 3,41 W typ., 4,60 W max. `[O]` | 0,28 / 0,38 A při 12 V, 0,14 / 0,19 A při 24 V |
| Teplota okolí | 0–60 °C doporučeno `[O]` | relé −30 až +70 °C `[D]`, LM27762 −40 až +85 °C `[D]` |
