# Vstupní modul čítače

Deska vstupů pro GPSDO a dvoukanálový čítač (OK2HAZ). Dva kanály A a B s proměnným prahem,
vstupy 50 Ω a 1 MΩ, výstupy LVCMOS koaxem do desky FPGA 2.1, řízení po I2C z desky STM32H757.

**Stav: návrh verze 11 (14. 12. 2026), před kreslením DPS. Nic není postavené ani změřené.** Parametry v11: `PARAMETRY.md`.
Parametry a funkce potvrdil uživatel 24. 11. 2026 (viz `ROZHODNUTI.md`).

## Dokumenty

| Soubor | Obsah |
|---|---|
| `PARAMETRY.md` | potvrzená specifikace s odvozením a původem čísel |
| `ZAPOJENI.md` | bloky, osm listů zapojení, rozhraní, označení součástek, vývody a hodnoty |
| `ROZHODNUTI.md` | deník rozhodnutí: co, kdy, kdo a proč |
| `AUDIT.md` | kritické kontroly verzí 1–5 a co našly |
| `FIRMWARE.md` | co musí umět firmware STM32 (I2C2, GPIO, relé, ochrana, kalibrace) |
| `OBVODY.md` | hlavní součástky, stav ověření, odkud je datasheet |
| `TODO.md` | otevřené body, měření před kreslením desky, úkoly |

Výkresy (systém, blokové schéma a sedm podrobných listů) a grafy citlivosti a příkonu jsou na stránce
<https://claude.ai/artifact/6VyBKPeAxzmprogceM9rBQ> (soukromá, verze stránky 7 = návrh v5 se stropem FPGA 200 MHz).

## Připojení

| Konektor | Kam | Co |
|---|---|---|
| J601 (20 pin) | J4 „Board 2“ desky STM | VBUS, I2C2 (PH4, PH5), RESET̅ expandérů, ALERT ADS1115 a INT U603 (3 GPIO, ESD); ostatní piny nepřipojeny (SPI3, USART2, PA4, ADC v rezervě) |
| J102 (OUT A), J202 (OUT B), SMA | J1, J2 desky FPGA (piny 25, 27) | LVCMOS 3,3 V, zdroj 50 Ω, stejně dlouhé koaxy |
| J105 (CAL), SMA | J6 desky FPGA (Si5356 CLK_4, `gen 4`) | kalibrační signál K_CAL |
| J101 (A), J201 (B), SMA | BNC na předním panelu (pigtail 50 Ω) | měřené vstupy A, B |
| J301 (C), J401 (D), SMA | přední panel | vstupy C, D do ≈ 2 GHz |

## Pracovní předpoklady (platí, dokud se nezmění)

- Strop vstupního pinu FPGA je **200 MHz** (uživatel 24. 11. 2026; změřeno ≥ 200 MHz, STA 142–175 MHz).
- R19, R20 na desce FPGA se mění na **1 kΩ** (výpočet cesty počítá s 1 kΩ); úkol v `TODO.md` a ve `STATUS.md` #396.

## Značky u čísel

`[D]` přečteno v datasheetu, `[M]` změřeno na desce, `[O]` odhad nebo výpočet, `[?]` ještě ověřit.

## Zdroj čísel

Všechna čísla s `[O]` pocházejí ze skriptu `calc5.py` (citlivost, ochrana, cívky relé, zakončení,
příkon, hystereze). Skript a skripty výkresů jsou zatím jen v pracovním adresáři sezení; přenesení do repa je v `TODO.md`.
