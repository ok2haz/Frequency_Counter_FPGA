# Hlavní obvody a stav ověření

## Verze 7 (26. 11. 2026) — změny proti tabulce v5 níže

| Označení | Obvod | Úloha | Klíčový údaj | Ověřeno |
|---|---|---|---|---|
| U103, U203 | **LMH7322SQ/NOPB** | komparátor (U103 = A + C, U203 = B) | 700 ps, rozptyl 75 / 5 ps, 3,9 Gb/s, hystereze odporem RHYS–RHREF, VCCO samostatně | PDF TI SNOSAU8I |
| U301, U302, U305 | **MC100EP11DTG** | rozbočovač 1 : 2 (C÷1, C÷16 do obou multiplexerů) | VIHCMR 2,0–3,3 V, VINPP ≥ 150 mV, > 3 GHz, 0,2 ps | PDF onsemi |
| U107, U207 | MC100EP57DTG | MUX 4 : 1 (A↑/A↓/C÷1/C÷16, B↑/B↓/C÷1/C÷16) | VIHCMR 2,0–3,3 V při 3,3 V (tab. 8) | PDF onsemi (znovu 26. 11.) |
| ~~U805~~ | ~~TLV759PDRV~~ (zrušen 29. 11.) | ~~LDO VCCO 3,57 V~~ | VIN 1,5–6 V, VFB 0,55 V, ±1 %, 1 A, WSON-6 | PDF TI SBVS352A |
| K101–K106, K201–K206 | **Omron G6K-2F-Y 5 VDC** | relé monostabilní (CAL, AC, 50 Ω, ÷10, filtr) | 237 Ω, 21,1 mA, sepne ≤ 4,0 V, max. 7,5 V, 3 ms; VF parametry výrobce neudává | PDF Omron (1999); VF změřit |
| U105, U205 | AD8307ARZ (od v11; dřív LT5537) | detektor A, B | DC–500 MHz 92 dB | AD8307 PDF v5; LT5537 PDF nedostupné (web ADI) |
| U703 | ADL5513ACPZ | detektor C | 1 MHz – 4 GHz, 80 dB | PDF rev. 0 (v5) |
| U111, U211 | TMUX6112PW | přepínání odporů hystereze | VDD − VSS ≥ 10 V → VDD 10 V (zenerka z VBUS) / VSS −4,72 V | PDF `datasheets/tmux6112.pdf` |
| U602, U603 | MCP23017 ×2 | expandéry 0x20, 0x21 | | PDF v5 |
| U609 | TBD62083AFWG (druhý) | relé filtru K105, K205 | vstup ≥ 2,5 V, Ron 2,0–3,25 Ω | PDF v5; 2N7002 zamítnut (VGS(th) až 2,5 V, onsemi) |
| ~~ADCMP582, MC100EP11 (A), TPL7407L, TPS7A30, BAT54S, YAT-20A+~~ | — | odpadají | | |

Zamítnuto po přečtení PDF: Omron „G6KK“ (dvoucívková verze neexistuje, G6KU má 1 cívku), HMC434 (bez ÷1 a prahu; „Last Time Buy“).

## Verze 5 (původní tabulka)

„Ověřeno“ = vývody a klíčové údaje přečtené v PDF datasheetu. Kopie stažených PDF nejsou v repu.

| Označení | Obvod | Úloha | Klíčový údaj | Ověřeno |
|---|---|---|---|---|
| U103, U203 | ADCMP582BCPZ | komparátor | 8 GHz, 50 Ω na čipu, rozdíl vstupů ±2 V, VCCI 4,5–5,5 V, VEE −4,5 až −5,5 V | PDF Rev. A (zrcadlo RS) |
| U104 | MC100EP11DTG | rozbočovač 1 : 2 (jen A) | > 3 GHz typ., jitter 0,2 ps | PDF onsemi |
| U105, U106 | MC100EP33DTG | ÷4 ×2 (jen A) | > 4 GHz typ., RESET aktivní H | PDF onsemi |
| U107, U207 | MC100EP57DTG | MUX 4 : 1 | > 3 GHz, jitter 0,14 ps, vstupy 75 kΩ k VEE | PDF onsemi |
| U108, U208 | LMK00804BPW | LVPECL → LVCMOS | 350 MHz, 0,04 ps, ROUT 7 Ω, CLK_SEL = 1 vybírá CLK/nCLK | PDF TI |
| U101, U201 | BUF802RGT | buffer 1 MΩ | R_Bias 35,7 kΩ: Iq 21–24 mA, 2,6 GHz; dioda 100 mA trvale | PDF TI |
| U102, U202 | OPA140 (DBV) | smyčka CL | ofset ≤ 120 µV, drift ≤ 1 µV/°C | PDF TI |
| U113, U213 | OPA277U | práh ÷2 | ofset ≤ 20 µV, drift ≤ 0,15 µV/°C | PDF TI (OPAx277) |
| U112 | TMUX6112PW | hystereze A, B | 4× SPST, log. 1 = sepnuto, VDD − VSS 10–34 V, logika TTL | PDF TI (TMUX611x) |
| U605 | MCP4728 | DAC prahu, VTADJ, REF | 12 bit, 2,048 V ±2 %, 0x60 | PDF Microchip |
| U601 | ADS1115IDGS | ADC detektorů | 16 bit, ALERT/RDY, 0x48 | PDF TI |
| U701 | ADL5513ACPZ | detektor A | 1 MHz – 4 GHz, 80 dB, 21 mV/dB, 31 mA, abs. max. +20 dBm | PDF rev. 0 (zrcadlo), aktuální rev. B neověřena |
| U702 | AD8307ARZ | detektor B | DC – 500 MHz, 92 dB, 25 mV/dB, 7,5 mA | PDF rev. B (zrcadlo) |
| U602 | MCP23017 | expandér | 16 linek, 0x20, GPA7/GPB7 jen výstupy | PDF Microchip |
| U604 | TBD62083AFWG | budič cívek | 8 kanálů, Ron 2,0–3,25 Ω, vstup ≥ 2,5 V | PDF Toshiba |
| U604 | TPL7407LPW | budič cívek K_CAL | 7 kanálů, COM ≥ 8,5 V, vstupy 1 MΩ pull-down | PDF TI |
| U606 | TMP117AIDRV | teplota | ±0,1 °C, 0x49 (ADD0 na V+) | PDF TI |
| U607 | 24LC256 | EEPROM | 32 kB, 0x50 | katalog |
| U801, U802 | LMR33630BDDA | +5,31 V, +3,3 V | 3,8–36 V, 1,4 MHz, 2,2 µH, 2× 22 µF (tab. 9-2) | PDF TI |
| U803, U804 | LM27762DSS | ±5 V pro každý kanál | vstup 2,7–5,5 V, ±250 mA, 22 µV ef., 2 MHz | PDF TI |
| U805 | TPS7A30DGN | −6V_HYS | vstup −3 až −35 V, úbytek 216 mV při 100 mA | PDF TI |
| D801 | BAT54S | nábojová pumpa | 30 V, 200 mA; 1 anoda, 2 katoda, 3 společný | PDF Diodes |
| D103, D104 | BAT15-04W | klamp VP | 0,30 / 0,35 pF, 110 mA, 4 V, dvojice v sérii | PDF Infineon (zrcadlo) |
| AT101, AT201 | YAT-20A+ | útlum 20 dB | DC–18 GHz, 0,8 W (0,6 W při 85 °C), PSV ≤ 1,5 do 5 GHz | PDF Mini-Circuits |
| K101–K106, K201–K206 | ARJ22A03 | relé | 3 V 60 Ω, bistabilní, ≤ 75 % nastavení, ≤ 110 %, PSV 1,25, 1 W, spínat ≤ 30 V | katalog RJ; číslování cívek ověřit |

## Datasheety

- ADCMP580/581/582: <https://docs.rs-online.com/d82e/0900766b8133541d.pdf>
- BUF802: <https://www.ti.com/lit/ds/symlink/buf802.pdf>; OPA140: <https://www.ti.com/lit/ds/symlink/opa140.pdf>; OPAx277: <https://www.ti.com/lit/ds/symlink/opa2277.pdf>
- MC100EP11: <https://www.onsemi.com/pdf/datasheet/mc10ep11-d.pdf>; MC100EP33: <https://www.onsemi.com/pdf/datasheet/mc10ep33-d.pdf>; MC100EP57: <https://www.onsemi.com/pdf/datasheet/mc10ep57-d.pdf>
- LMK00804B: <https://www.ti.com/lit/ds/symlink/lmk00804b.pdf>
- ADL5513 (zrcadlo, rev. 0): <https://datasheet.chipsmall.com/ADL5513ACPZ-R7/529070.pdf>; AD8307 (zrcadlo, rev. B): <https://www.ene.unb.br/gaborges/disciplinas/ic/datasheets/AD8307.pdf>
- ADS1115: <https://www.ti.com/lit/ds/symlink/ads1115.pdf>; TMP117: <https://www.ti.com/lit/ds/symlink/tmp117.pdf>
- TMUX611x: <https://www.ti.com/lit/ds/symlink/tmux6111.pdf>; MCP4728: <https://ww1.microchip.com/downloads/en/DeviceDoc/22187E.pdf>
- MCP23017: <https://ww1.microchip.com/downloads/aemDocuments/documents/APID/ProductDocuments/DataSheets/MCP23017-Data-Sheet-DS20001952.pdf>
- TBD62083A: <https://toshiba.semicon-storage.com/info/docget.jsp?did=29893>; TPL7407L: <https://www.ti.com/lit/ds/symlink/tpl7407l.pdf>
- LMR33630: <https://www.ti.com/lit/ds/symlink/lmr33630.pdf>; LM27762: <https://www.ti.com/lit/ds/symlink/lm27762.pdf>; TPS7A30: <https://www.ti.com/lit/ds/symlink/tps7a30.pdf>
- BAT54S: <https://www.diodes.com/assets/Datasheets/ds11005.pdf>; BAT15: <https://nonprod.docs.rs-online.com/fd56/0900766b80c5a7d0.pdf>
- YAT-20A+: <https://www.minicircuits.com/pdfs/YAT-20A+.pdf>
- Relé ARJ (katalog RJ): <https://assets.rs-online.com/v1698859727/Datasheets/7b69db9c4dab17f646b06a4cf49ea7b3.pdf>
