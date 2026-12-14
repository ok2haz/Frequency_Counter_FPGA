# Parametry vstupního modulu (verze 11)

Stav 14. 12. 2026, návrh v11 před kreslením DPS. **Nic není postavené ani změřené**, kromě úrovně K_CAL (B1).
Zapojení a odvození jsou v `ZAPOJENI.md`, rozhodnutí v `ROZHODNUTI.md` („Verze 11“), firmware v `FIRMWARE.md`.
Hodnoty součástek ověřeny proti netlistu 14. 12. (C101 1 µF, C301 10 nF, R123/R223 22,1 kΩ, R301 59 Ω, C108 33 nF).
`[D]` datasheet, `[O]` výpočet/odhad, `[M]` změřeno, `[?]` ověřit. Verze 9 a starší jsou v historii gitu.

## Kanály

| | A, B | C, D |
|---|---|---|
| Konektor na DPS / na panelu | SMA / BNC (pigtail 50 Ω) | SMA / SMA |
| Kam vede | komparátor A (B) → relé K107 (K207) → pin A (B) FPGA | komparátor → SY89874U ÷2…÷16 → K107 (C do A) / K207 (D do B) |
| Současně | A+B, C+B, A+D, C+D (relé K107, K207) | |
| Kmitočet | DC – 300 MHz (mez LMK00804B, střída zaručena do 300 MHz `[D]`); pin FPGA ověřen do 200 MHz `[M]`, výš B4 | ≈ 1 MHz – ≈ 2 GHz (LMH7322 toggle 3,9 Gb/s `[D]`, SY89874U vstup do 3,2 GHz `[D]`) |
| Dělení | ÷1, hrana ↑/↓ ve FPGA (XOR, FW 0x050D) | ÷2 do 540 MHz, ÷4 do 1,08 GHz, ÷8 do 2,16 GHz, ÷16 nad (výchozí ÷16); jen kmitočet |
| Děje, interval A→B | ano (÷1) | ne |
| Impedance | 50 Ω (K102, 2× 100 Ω 1 W) nebo 1,011 MΩ ∥ ~8 pF `[O]` | 50 Ω (59 Ω ∥ odbočka 317 Ω) `[O]` |
| Vazba | DC / AC (C101 1 µF: 0,16 Hz v 1 MΩ, 1,6–3,2 kHz v 50 Ω) `[O]` | AC, C301/C401 10 nF (−3 dB ≈ 160 kHz) `[O]` |
| Útlum | ×1 / ÷10 (9,947, konstanta v EEPROM) | — |
| Filtr | vypnut / dolní propust 97 kHz (K105, 49,9 Ω × 33 nF) | — |
| PSV 50 Ω | ≈ 1,5–1,6 při 200 MHz `[O]`, změřit VNA | ≈ 1,1–1,3 `[O]`, změřit |
| Výchozí stav (bez napájení, po resetu) | 1 MΩ, DC, ÷10, bez filtru, bez K_CAL; výstupy do FPGA Hi-Z | dělič v klidu (RST aktivní L), ÷16 |

## Meze vstupu

| | A, B | C, D |
|---|---|---|
| Dolní mez komparátoru (hystereze 3,5 mV) | ×1 ≈ −45 dBm, ÷10 ≈ −26 dBm `[O]` | podobně do stovek MHz; u ≈ 2 GHz ≈ 100 mV š-š (≈ −16 dBm) `[D]` |
| Horní mez měření (klamp BUF802 ±1,16 V) | ×1 +11,5 dBm, ÷10 +30,7 dBm `[O]` | klamp BAT15 ≈ ±0,5 … ±1,6 V |
| Ochrana | 50 Ω ÷10: +27 dBm (0,5 W; zakončení 2 W); 1 MΩ: ±50 V ss (C101 100 V); BAV199 na vstupu BUF802 | MADL-011021: **+33 dBm CW** (abs. max. 85 °C), propustí ≤ +18 dBm `[D]`; za ním BAT15-04W |
| Nad +24 dBm (A, B) | firmware hlídá ÷10 a přepnutí na 50 Ω | — |

Citlivost: hystereze + 2× chyba prahu 1 mV + 10σ šumu (σ 0,19 mV přes BUF802 `[D v5]`) → ≈ 7–8 mV š-š, s filtrem 97 kHz ≈ 3–4 mV
(jen signály do ~100 kHz) `[O]`. Šum LMH7322 datasheet neuvádí `[?]`. Jitter hrany u slabého signálu: 8 mV š-š na 10 MHz ≈ 0,8 ns `[O]`.

## Spouštění

| Parametr | Hodnota |
|---|---|
| Práh | V_TH = (V_DAC − 1,024 V) / 2: ±0,512 V (×1), ±5,12 V (÷10), krok 0,25 mV; MCP4728 + OPA2277 `[D v5]`; C a D sdílí výstup DAC (TH_CD_DAC) |
| Hystereze A, B | 0 / ≈ 3,5 / ≈ 16 / ≈ 21 / ≈ 55 mV (TMUX6112, obr. 16 LMH7322, typ. `[D]`) |
| Hystereze C, D | 0 / ≈ 3,5 mV (S4 U111 / U211, 22,1 kΩ) |
| Automatický práh | prahový sweep (min, max, střed), jen opakující se signál; skutečnou hysterezi změří samokalibrace |

## Úroveň signálu

| | A, B | C, D |
|---|---|---|
| Detektor | AD8307 (DC – 500 MHz, 25 mV/dB) `[D]` | AD8317 (1 MHz – 10 GHz, 22 mV/dB) `[D]` |
| Odbočka | 332 Ω / 49,9 Ω z výstupu bufferu (−18,0 dB) | 267 Ω / 49,9 Ω u pinu (−16,05 dB) |
| Rozsah na konektoru | ×1 −55,8 … +11,5 dBm, ÷10 −36,6 … +30,7 dBm `[O]` | ≈ −39 … +11 dBm; nad ≈ +3 dBm zkresluje klamp `[O]` |
| Pod ≈ 2,9 kHz / ss | jen prahovým sweepem | — |
| ADC | ADS1115: AIN0 A, AIN1 B, AIN2 C, AIN3 D | |

## Časování

| Zdroj | Hodnota |
|---|---|
| Komparátor LMH7322 | zpoždění 700 ps; rozptyl 75 ps (překmit 20→100 mV), 5 ps (100 mV→1 V); jitter 0,57 ps ef. `[D]` |
| Výstup LMK00804B | jitter 0,04 ps `[D v5]`; SY89874U < 1 ps ef. `[D]` |
| Cesta do FPGA | 3× 110 Ω paralelně → SMA J102/J202, deska FPGA R19/R20 = 1 kΩ (TODO #396) |
| TDC ve FPGA | 5–35 ps při stojící fázi `[M]` (2026-11-26); dnes rozhodující |

## Kalibrace K_CAL

Si5356 CLK_4 (J6 desky FPGA, `gen 4`) → J105 → π 6 dB → dělič 3× 16,5 Ω → K106, K206.
Zdroj změřen 14. 12. (B1): amplituda 3,25 V, výstupní odpor ≈ 53 Ω `[M]`; na vstupu každého kanálu s 50 Ω ≈ 0,40 V `[O]` (`KiCad/sim/kcal.py`).

## Řízení a napájení

| Parametr | Hodnota |
|---|---|
| Rozhraní | J601 FPC 20 pin ↔ J4 desky STM: VBUS 19, 20; GND 1, 2, 10; I2C2 14/15; RESET̅ 7 (PC6); EXP_INT 8 (PC7); ALERT 11 (PA6) |
| I2C2 | 0x20, 0x21 MCP23017; 0x48 ADS1115; 0x49 TMP117; 0x50 24LC256 (WP = zákaz zápisu, JP601); 0x60 MCP4728 |
| Relé | 12× G6K-2F-Y 5 V monostabilní, 0,105 W na sepnuté `[D]`, přepnutí ≤ 3 ms |
| Napájení | VBUS 12 V (do 15 V), F801 1 A, TVS SMAJ18A; ≈ 6,2 W max., ≈ 0,52 A při 12 V `[O]` |
| Cena součástek | 304 USD autorizovaní distributoři / 209 USD nejnižší (LCSC) za 1 modul (`BOM_CENA_2026-11-28.md`) |
