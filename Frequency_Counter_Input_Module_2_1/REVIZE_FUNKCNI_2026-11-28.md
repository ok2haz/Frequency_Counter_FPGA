# Funkční revize schématu vstupního modulu v10 (28. 11. 2026)

Předmět: schéma z generátoru `KiCad/generator` po revizi kresby. Metoda:

1. Netlist z KiCadu 10.0.4 (`out/net.net`), ne zamýšlené zapojení z generátoru.
2. Validátor `kbtools` báze `KiCAD_AI_check` (L2/L3) s `net_voltages: VBUS 24 V`.
3. Ruční kontrola každého IC proti PDF datasheetu: vývody vlastních symbolů, pomocné piny, rozsahy, absolutní maxima v nejhorším případě, rozhraní mezi stupni.
4. Mapování J601 proti netlistu desky STM.

Datasheety: TI LMH7322 (SNOSAU8I), LMK00804B (SNAS642A), BUF802 (SBOS998E), OPA140, OPA277, TMUX6111/2/3 (SCDS383F), LM27762, LMR33630, TLV759P, TLV755P, TMP117; onsemi MC10EP33/D; ADI LT5537, AD8317 rev. D, ADS1115; Microchip MCP4728, MCP23017 (DS20001952), 24LC256. TBD62083 (Toshiba) se nepodařilo stáhnout, vývody převzaty jako ULN2803A podle dřívější revize.

Výsledek: zapojení je funkčně v pořádku. Opraveno 10 nálezů (1 rozhodnutí uživatele), 6 bodů zůstává otevřených. Po opravách ERC 0, netlist 0 rozdílů, kontrola kresby 0 varování, validátor 0 chyb.

## Ověřeno bez nálezu

| Blok | Co se kontrolovalo | Výsledek |
|---|---|---|
| LMH7322 (U103, U203) | všech 25 vývodů vlastního symbolu proti tabulce DS (Q/~Q 23/24 a 20/19, LE/~LE 2/3 a 17/16) | shoda |
| LMH7322 latch | LE přes 10 kΩ k VEE, ~LE přes 10 kΩ k **VCCO** = trvale průchozí (DS „Tips & Tricks“); U203B k +3V57_CO = jejímu VCCO | podle DS |
| LMH7322 hystereze | odpor mezi RHYS a RHREF (RHREF je uvnitř VEE), TMUX na VEE, otevřeno = bez hystereze | podle DS |
| Y zakončení | VOH = VCCO − 1,1 V, VOL = VCCO − 1,5 V: uzel 1,306 V (VCCO 3,3 V, 47 Ω), 1,571 V (VCCO 3,57 V, 56 Ω) = VCCO − 2 V; proud výstupu 18 / 10 mA (abs. 25 mA) | v pořádku |
| LMK00804B | vývody; CLK_SEL = 1 vybere CLK/nCLK; VICM ≤ VDD − 0,85 V: z komparátoru 2,2 V, z EP33 nejvýš 2,405 V (rezerva 45 mV) | v pořádku |
| MC100EP33 | vývody; VIHCMR 2,0–3,3 V (vstup 2,47 V); RESET z expanderu děličem 1k5 / 3k9 → 2,35 V (VIH ECL); MC100EP33DTG aktivní (ukončen jen MC10EP33) | v pořádku |
| BUF802 | Aux_Bias na VS− = kompozitní režim; In_Bias 10 MΩ, 330 pF, sítě α/β podle obr. 7-11; clampy ±1,16 V v rozsahu VCLH 0…VS+, VCLL VS−…0; tepelná ploška izolovaná | podle DS |
| OPA140, OPA277 | vývody DBV a SO-8, trim a NC volné | shoda |
| LT5537, AD8317 | vývody; vstupy AC vázané; ENBL 3,3 V > 1 V; VSET = VOUT | shoda |
| TMUX6112 | „1 = sepnuto“, VIH 2 V proti 3,3 V expanderu, vnitřní pull-down 6 MΩ (po zapnutí hystereze 0), signály v rozsahu VSS…VDD | v pořádku (viz O3) |
| LM27762 | PGOOD k zemi (DS: „connect to ground if not used“), EN± na VIN, VOUT = ±1,2 / −1,22 V × (R1 + R2) / R2 → ±4,99 V | podle DS |
| LMR33630B | tab. 9-2 pro 1,4 MHz: L 2,2 µH, COUT 2 × 22 µF, RFBT 100 k, CBOOT 100 nF, CVCC 1 µF; +3V3 = 3,31 V | podle DS |
| I2C2 | adresy 0x20, 0x21, 0x48, 0x49, 0x50, 0x60 bez kolize; pull-upy 2k2 jediné (deska STM žádné nemá), pro 400 kHz a ~150 pF vyhovují; GPA7/GPB7 MCP23017 jen jako výstupy | v pořádku |
| ADS1115 | vstupy ≤ VDD + 0,3 V: LT5537 ≤ 2,7 V, AD8317 ≤ VPOS − 0,1 V, AIN3 = +5V3 / 2 ≈ 2,65 V | v pořádku |
| MCP4728 | D = 2048 → 1,024 V; TH = (DAC − REF) / 2 = ±0,512 V po 0,25 mV; klid C = 4048 → +0,5 V | v pořádku |
| J601 ↔ J4 STM | 1, 2, 10 GND; 7 EXP_RST ↔ TIM3_CH2; 8 PG ↔ PH14; 11 ALERT ↔ ADC1_INP3; 13 LDAC ↔ DAC1_OUT1; 14/15 I2C2; 19/20 VBUS | shoda (viz F08) |

## Opraveno

| ID | Závažnost | Nález | Oprava | Zdroj |
|---|---|---|---|---|
| F01 | důležité | +5V4 s děličem 100k / 22k7 a VFB 0,985–1,015 V nejhůř 5,58 V > VIN max. 5,5 V LM27762. Rozhodnutí R04 (26. 11., odpory 0,1 %) ve schématu nebylo provedeno. | R802 → 23,2 kΩ, hladina **+5V3** = 5,31 V (nejhůř 5,15–5,48 V); rozhodnutí uživatele, `ROZHODNUTI.md` | DS LMR33630, LM27762 |
| F02 | střední | OE LMK00804B: vnitřní pull-up 51 kΩ, IIL až 150 µA; s 10 kΩ k zemi nejhůř 1,05 V > VIL 0,8 V → výstupy nemusí být po resetu v Hi-Z | R147, R247 → 4,7 kΩ (nejhůř 0,59 V) | DS LMK00804B 7.7 |
| F03 | střední | Kompozitní smyčka: DS žádá α/β = G (zisk hlavní cesty 0,96–0,99), RV181 dával jen 0,950–0,986; poznámka „alfa = beta“ chybná | R186, R286 20k5 → 20k3 (E192, 0,1 %): α/β 0,957–0,994; poznámka opravena | DS BUF802 7.4.2 |
| F04 | střední | BUF802 VS, VSO a OPA140 na ±5 V: 3 napájecí vývody, 2 blokovací kondenzátory na větev | přidány C197/C198, C297/C298 100 nF | SCH-DEC-01, DS BUF802 |
| F05 | nízká | LT5537 VCC: DS žádá 1000 pF + 0,1 µF, osazeno jen 100 nF | přidány C705, C715 1 nF C0G | DS LT5537 (pin VCC) |
| F06 | nízká | R333 (RTADJ AD8317) `[?]` | 18 kΩ (DS tab. 4: 50–900 MHz; od 1,8 GHz 8 kΩ) | DS AD8317 tab. 4 |
| F07 | nízká | CHF měničů 100 nF, DS tab. 9-2 220 nF | C812, C822 → 220 nF 50 V 0603 | DS LMR33630 tab. 9-2 |
| F08 | dokumentace | J601 pin 9: dokumentace uváděla PI8 (/FLT USB-C), na dnešní desce STM rev. 2.0 je to GND (PI8 až v plánované 2.1) | `FIRMWARE.md`; zapojení beze změny (nezapojený pin je bezpečný pro obě revize) | netlist STM32H747BIT_2.0 |
| F09 | střední | Vlastní symboly (LMH7322, LMK00804B, MC100EP33, TMUX6112, OPA277, relé G6K) neměly v netlistu pouzdro, AD8317 vůbec | generátor přebírá pouzdro z knihovního symbolu; LMH7322 = TI RTW (EP 2,7 mm), AD8317 = LFCSP-8 3 × 2 mm | DS LMH7322, AD8317 |
| F10 | nízká | Síť VIN měničů bez jména (`Net-(U801-EN)`) | návěští `VBUS_F` | — |

Firmware: nepoužité vývody U602/U603 nastavit jako výstupy v 0 a hlídání +5V3 na AIN3 (`FIRMWARE.md`, kapitola „Funkční revize schématu v10“).

## Otevřené

| ID | Nález | Návrh |
|---|---|---|
| O1 | Bez pouzdra: J101/J201 BNC, J102/J202/J105/J301 SMA, J103/J203 U.FL, J601 (FPC 20p 1 mm AFA11-S20GLA-00), CT106/CT206, RV181/RV281 | Vybrat konkrétní díly. Pouzdro J601 převzít z projektu desky STM (J4: `Connector_FFC-FPC:AFA11-S20GLA-00`). |
| O2 | AD8317 CP-8-23: rozměr exponované plošky ověřit proti obr. 40 DS | Porovnat s `LFCSP-8-1EP_3x2mm_P0.5mm_EP1.6x1.65mm`. |
| O3 | TMUX6112 doporučuje VSS ≤ −5 V, −5V_A/B je −4,99 V (nejhůř −4,92 V); LM27762 níž neumí | Změřit RON a hysterezi na prototypu; v záloze DG412 (pin 12 VL, R613/R623 DNP). |
| O4 | 70 kondenzátorů bez napěťové třídy (BOM-CAP-08); 22 µF na výstupech měničů ztrácí kapacitu s DC předpětím | Doplnit pole Voltage; COUT 22 µF ≥ 16 V, 1210, efektivně ≥ 2 × 10 µF. |
| O5 | Nepoužité vývody MCP23017 | Firmware (viz výše). |
| O6 | Napájení přes I2C/GPIO z desky STM, když modul ještě nemá +3V3_D | Nízké riziko (společné VBUS); ověřit náběh na prototypu. |
