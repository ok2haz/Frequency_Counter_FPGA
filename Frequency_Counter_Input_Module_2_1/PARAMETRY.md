# Parametry vstupního modulu (verze 9)

> **Verze 9 (26. 11. 2026) má přednost před tabulkami v7 níže.** Úplný přehled, schéma a cena: HTML report „Vstupní modul v9“; rozhodnutí v `ROZHODNUTI.md`.
> - **Vstup C je připojený ke kanálu B** (komparátor C = druhá polovina U203, ÷16 do D2 výběru kanálu B): měří se **buď B, nebo C**; A a C současně lze. Kanál A má symetrický řetěz s nevyužitým D2.
> - **Kmitočet A, B: DC–200 MHz přímo, 200–350 MHz přes ÷4 (U109/U209, MC100EP33 na D3 výběru).** Přímo na pin FPGA 350 MHz nelze zaručit (změřeno do 200 MHz, STA zaručuje 142/175 MHz). Děje a interval A–B jen do 200 MHz.
> - **Detektor C: AD8317** (místo ADL5513), `[?]` ověřit v PDF; A, B: LT5537.
> - **Výstup do FPGA:** SMA J102/J202, sériově 33 Ω, deska FPGA R19/R20 120 Ω → 1 kΩ (simulace: H nejhůř 2,35 V při 350 MHz); VDDO LMK00804B volitelné 3,3 V / 2,5 V odpory 0 Ω.
> - **Hystereze:** footprint pro TMUX6112 / DG412 / ADG412; AC vazba C101 1 µF (0,16 Hz v 1 MΩ, 1,6 kHz v 50 Ω); +L101/L201 pro doladění 50 Ω.
> - **Cena** součástek ~295 USD DigiKey, přes LCSC ~190–225 USD (cíl 200 USD).

Verze 7 (26. 11. 2026), rozhodnutí v `ROZHODNUTI.md`, odvození v `REVIZE_2026-11-26.md` a `ZAPOJENI.md`.
`[D]` datasheet, `[O]` výpočet/odhad, `[?]` ověřit, `[M]` změřeno. Verze 5 je v historii gitu.

## Vstupy

| Parametr | Kanály A, B | Vstup C |
|---|---|---|
| Konektor | BNC | SMA |
| Kmitočet | DC – 200 MHz (strop pinu FPGA, pracovní předpoklad) | DC – ~2 GHz (toggle LMH7322 3,9 Gb/s při překmitu 50 mV `[D]`); do FPGA ÷16 |
| Dělení | ÷1 (sklon ↑ nebo ↓) | vždy ÷16 (jen kmitočet); na pin A i na pin B |
| Impedance | 50 Ω (relé, 2× 100 Ω 1 W) nebo 1 MΩ ∥ ~8 pF `[O]` | 50 Ω (59 Ω ∥ odbočka 317 Ω) `[O]` |
| Vazba | DC / AC (od 16 kHz v 50 Ω, 1,6 Hz v 1 MΩ) | DC |
| Útlum | ×1 / ÷10 (pro 50 Ω i 1 MΩ) | — |
| Filtr | vypnut / dolní propust ~97 kHz (relé) | — |
| PSV 50 Ω při 200 MHz | ≈ 1,5–1,6 `[O]`, změřit | ≈ 1,1–1,3 `[O]`, změřit |
| Max. vstup | 50 Ω ÷10: +27 dBm (0,5 W, zakončení 2 W); 50 Ω ×1: ~+20 dBm (dioda BUF802 100 mA trvale `[D]`); 1 MΩ: ±50 V ss, střídavě viz v5 | ~+15 dBm (klamp BAT15) `[O]` |
| Výchozí stav (bez napájení i po resetu) | BNC, DC, 1 MΩ, ÷10, bez filtru, bez K_CAL (klidová poloha relé) | — |

## Citlivost (sinus, práh uprostřed)

Model: hystereze + 2× chyba prahu (1 mV po kalibraci) + 10σ šumu (σ 0,19 mV přes BUF802 `[D v5]`), děleno útlumem. Šum komparátoru
LMH7322 datasheet neuvádí `[?]`.

| Nastavení | A, B | C |
|---|---|---|
| hystereze 3,5 mV, bez filtru | ~7–8 mV š-š ≈ −38 dBm `[O]` | podobně do stovek MHz; u stropu (~2 GHz) potřebuje ~100 mV š-š (≈ −16 dBm) `[D]` |
| hystereze 3,5 mV, filtr 97 kHz | ~3–4 mV š-š (signály do ~100 kHz) `[O]` | — |
| s útlumem ÷10 | × 10 | — |

U slabých signálů roste jitter hrany (šum / strmost): 8 mV š-š na 10 MHz ≈ 0,8 ns na hranu `[O]` — kmitočet se zprůměruje,
jednorázový interval ne (přístroj varuje podle detektoru).

## Spouštění

| Parametr | Hodnota |
|---|---|
| Práh | ±0,512 V (×1), ±5,12 V (÷10); krok 0,25 mV; MCP4728 + OPA277 ÷2 `[D v5]` |
| Hystereze | 0 / ≈ 3,5 / ≈ 16 / ≈ 21 / ≈ 55 mV (A, B), 0 / ≈ 3,5 mV (C); obr. 16 LMH7322, typ. `[D]`; skutečnou změří samokalibrace |
| Sklon | A, B ↑/↓ (MC100EP57 prohodí pár); C ↑ |
| Automatický práh | prahový sweep (min, max, střed), jen opakující se signál |

## Úroveň signálu

| | A, B | C |
|---|---|---|
| Detektor | AD8307 (DC – 500 MHz, 92 dB) `[D v5]` — nebo LT5537 (čeká na PDF) | ADL5513 (1 MHz – 4 GHz, 80 dB; ±0,5 dB −58…+6 dBm `[V]`) |
| Odbočka | −26 dB z výstupu bufferu | −16 dB u pinu |
| Potřebný rozsah | ~60–67 dB s chybou ±1 dB (okno −48…+15 dBm na uzlu komparátoru) — odvození `REVIZE_2026-11-26.md` | |
| Pod 1 MHz / ss | ADS1115 přímo na výstupu bufferu + prahový sweep | — |

## Časování

| Zdroj | Hodnota |
|---|---|
| Komparátor LMH7322 | zpoždění 700 ps; rozptyl 75 ps (překmit 20→100 mV), 5 ps (100 mV→1 V); strmost 50 ps; jitter 0,57 ps ef. `[D]` |
| ECL a výstup | MC100EP11 jitter 0,2 ps `[D]`, MC100EP57 0,14 ps, LMK00804B 0,04 ps `[D v5]` |
| TDC ve FPGA | 5–35 ps při stojící fázi, FW 0x050C bez APP_OSC `[M]` (2026-11-26); dnes rozhodující |

## Řízení a napájení

| Parametr | Hodnota |
|---|---|
| I2C2 | 0x20, 0x21 (MCP23017), 0x48, 0x49, 0x50, 0x60 |
| Relé | 10× G6K-2F-Y 5 V monostabilní, 0,105 W na sepnuté `[D]`; přepnutí ≤ 3 ms |
| Napájení | VBUS 12 V (do 15 V; TVS SMAJ18A); ~5,6 W max `[O]` po zrušení +3V57_CO (dříve 6,2 W) (≈ 0,52 A při 12 V) — víc než v5, ověřit kontakty J601 |
