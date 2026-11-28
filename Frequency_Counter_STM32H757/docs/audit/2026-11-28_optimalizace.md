# Celková optimalizace přístroje — měření 2026-11-28 (STM v0.45.35, FPGA FW 0x050D)

Navazuje na `2026-10-18_optimalizace.md`. Čísla jsou z běžící desky (`stats`, `status`) a z buildu (`tools/mem_report.py`, `nm`).

## 1. Zdroje podle hrdla (dnes proti 18. 10.)

| # | Zdroj | 2026-10-18 | 2026-11-28 | Hrdlo? |
|---|---|---|---|---|
| 1 | FPGA logika (CLS) | 85 %, rezerva setup 0,06 ns | 80–81 %, vydání 0x050D jen **+0,083 ns** (test seed +0,520) | **ANO** — formální vydání s rezervou ≥ 0,3 ns neexistuje |
| 2 | TDC řetěz | rezerva A 16 / B 14 tapů | A 16 / B 15–16 (5,5–5,9 %) | **ANO** (fyzikální) |
| 3 | **Flash CM7** | 739 / 1024 kB (72 %), volných 285 kB | **884,9 kB (86,4 %), volných 139 kB** | **ANO** — +146 kB za 6 týdnů (~24 kB/týden) |
| 4 | RAM_D1 | (nesledováno) | 409,6 / 512 kB (80,0 %) po U27, bylo 95,6 % | vyřešeno (v0.45.35) |
| 5 | CPU CM7 | 10–11 % (UiTask 5 %) | 11 % ve statických oknech, **18–23 % na hlavní obrazovce** (UiTask 13–18 %) | ne (rezerva ≈ 80 %) |
| 6 | Halda FreeRTOS | 48 kB od v0.30.3 | volných 21,1 kB (min-ever shodně) | ne |
| 7 | Stacky | FpgaTask 628 B, IDLE 428 B, DacTask 808 B | FpgaTask 1 292 B, IDLE 428 B, DacTask 800 B, I2C4Task 956 B, defaultTask 1 720 B | okrajově (IDLE/DacTask) |
| 8 | DTCM_APP | 51,1 / 64 kB | beze změny | ne |
| 9 | CM4 | flash 29 %, RAM 68 % | beze změny | ne |

**Závěr:** premisa z 18. 10. „při 10 % zátěži je optimalizace CPU zbytečná" je dnes z poloviny pravdivá — CPU má stále ~80 % rezervu, takže se mu nevěnovat. **Hrdlo je flash CM7** (při dnešním tempu růstu by došla za ~6 týdnů) a **časování FPGA** (žádný vydatelný bitstream s rezervou ≥ 0,3 ns).

## 2. Flash: kam jde (z `mem_report`, kB)

Fonty 250,4 · UI okna 109,7 · Senzory/I2C/alarmy 91,3 · Diagnostika (UART příkazy, benchmark, screenshot) 87,5 · Čítač FPGA + smyčka 65,7 · HAL ST 42,4 · libc 40,2 · `fpga_v3.o` 37,2 · SCPI + IPC 30,6 · Datalog + SD 29,0.
Samotné selftesty (`scpi_selftest` 10,1, `fpga_v3_selftest` 9,3, `mp_selftest` 5,0, `screen_main_selftest` 3,8 …) dělají ~33 kB; patří k idiomu projektu (testy na cíli) a nechávají se.

## 3. Fonty: nepoužité glyfy (`python tools/font_usage.py <kořen STM32 projektu>`, `KEEP=used|cz|latin1|k4safe`)

Sedm plných fontů (`mono_14/16/18/22`, `sans_14/16/18`) má po **432 glyfech** (ASCII + Latin-1 + Latin Ext-A + řečtina + horní indexy + šipky). Z řetězcových a znakových literálů ve zdrojích (komentáře vyřazeny; `\xNN`, `\uNNNN` a oktaly dekódovány; číselné skládání UTF-8 se nepoužívá) se skutečně používá jen **47 ne-ASCII kódových bodů**. Úspora při ořezu na…

| Varianta | Zůstane | Úspora flash |
|---|---|---:|
| `used` | ASCII + použité | 155,7 kB |
| `cz` | ASCII + použité + celá čeština (připraveno pro U25) | 147,0 kB |
| `latin1` | `cz` + celý Latin-1 | 107,2 kB |
| **`k4safe`** | vše kromě nepoužitých znaků **Latin Ext-A mimo češtinu** (řečtina, indexy, šipky, Latin-1, čeština zůstávají) | **65,1 kB** |

⚠️ **Krok 4 z redukce fontů (ořez řeckých znaků, horních indexů a šipek) je uživatelem výslovně zakázaný** (paměť `font-reduction`, 2026-06-21). Varianty `used`/`cz`/`latin1` ho porušují; **`k4safe` ne** a stačí na návrat z 86 % na ~80 %.
Riziko ořezu: chybějící glyf se tiše přeskočí → po regeneraci ověřit `status` → `FONTY: přeskočených glyfů 0`, `ui_check` (56 oken) a snímky oken přes UART. Statická analýza literálů nezná text, který vznikne za běhu z dat (zdroje: GPS NMEA, názvy souborů SD — dnes ASCII).

## 4. Nález: `s_inl` je mrtvý s FPGA v3
`s_inl` (48 kB) se plní jen v cestě protokolu v2 (`fpga_freq.c` poll, `tmp.codes_ok`); s FPGA v3 je `inl` vždy 0 (STATUS #402).

## 5. Doporučené pořadí
1. Ořez fontů `k4safe` (−65 kB flash, bez změny vzhledu, nezasahuje do zakázaného kroku 4) — vyžaduje regeneraci fontů a ověření na HW.
2. Rozhodnout osud INL ve v3 (−48 kB SRAM1, nepatrně flash).
3. FPGA: sestavit seed s rezervou ≥ 0,3 ns jako formální vydání (`pnr_seeds`), souvisí s #369.
4. Nedělat: optimalizace CPU, slučování velikostí fontů (kvalita), nižší BPP (zakázáno).

## 6. Provedeno (v0.45.36, `33a5b96`)
- **Fonty `k4safe`:** 7 plných fontů 432 → 322 glyfů; zachované glyfy bit po bitu shodné s HEAD (`font_cmp`: 0 změněných), subsetové fonty beze změny.
- **INL:** `FPGA_INL_ENABLE 0` (výchozí) — pole `s_inl` (48 kB SRAM1) a zápis mimo překlad, API a UART `inl` zůstaly (hlásí vypnutí). Pro bitstream v2: `-DFPGA_INL_ENABLE=1`.
- **Výsledek:** `.text` 822 176 → 755 000 B (−67,2 kB); flash CM7 884,9 → **819,2 kB (80,0 %)**; SRAM1 62,5 → 25 % (zůstal jen `sbuf`, `membench` zase 64 kB).
- **Ověřeno na desce po flashi (SW reset):** `selftest` 16/16, `FONTY` 0, **`ui_check` 57 oken: glyfů +0, LTDC +0**, nápověda s diakritikou i `÷`/`↔` OK (snímek), `membench` 0 chyb, `ram write`, `sd test`. ⬜ studený start po power-cyklu.
- Zbývá z doporučení: FPGA seed s rezervou ≥ 0,3 ns (bod 3); odstranění kroku 4 (−82 kB navíc) jen s výslovným souhlasem.
