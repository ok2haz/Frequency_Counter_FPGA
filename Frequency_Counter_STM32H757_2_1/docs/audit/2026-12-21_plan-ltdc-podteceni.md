# Plan opravy podteceni LTDC (STATUS #435)

**Stav 2026-12-21 (konec dne):** kroky 1 a 2 hotove (v1.5.8 - v1.5.12), cil splnen v beznem provozu. Krok 3 zamerne preskocen, krok 4 ceka
na souhlas (zasah do hodin). Vychozi stav pred krokem 4 je zmeren a ulozen v `docs/audit/data/2026-12-21_baseline_sdram_50MHz_*.txt`.

## Vysledky merenich (v1.5.7 -> v1.5.20)

| Mereni | Podteceni LTDC | Poznamka |
|---|---|---|
| v1.5.7, hodina, 5 HTTP vlaken (QoS 0) | 3 623 (243 / 1000 flipu) | vychozi stav; 83 % ve fazi copy-forward, 21 % flipu plna kopie |
| `ltdc_bisect` 40 s, QoS 0 -> `qos ltdc 15` | membench 76 -> 55, screenshot sd 277 -> 21, HTTP5 60 -> 0 | `qos dma2d 8` navic zhorsilo (84 / 139 / 3) |
| v1.5.10, hodina, QoS 15 | 269 (18,3 / 1000) | |
| v1.5.12, hodina, QoS 15 + slucovani pasu | 240 (16,0 / 1000), plnych kopii 0 | |
| v1.5.12, 30 min `--no-heavy` | +4 (~0,2 / 1000) | bez tezkych prikazu cil splnen |
| v1.5.18, hodina `--no-heavy` | **0** | HTTP 17,8 % = test zahlcuje 5 slotu serveru (STATUS #438), ne firmware |
| v1.5.19, 30 min s tezkymi prikazy | 118 (16,6 / 1000) | HTTP 0,2 % pri 2 vlaknech; STATUS #440 |

Zbytek podteceni vznika jen behem tezkych prikazu (`membench`, `sdram full`, `sdram banks`, `screenshot sd`, `bgcheck`, `sd test`), ktere
streamuji SDRAM naplno. V beznem provozu je 0. Rozhodnuti 2026-12-21: `help` na ne upozornuje (v1.5.20), ustupovani po blocich
se nedela (odhad: prikaz 2-3x pomalejsi, bez zaruky odstraneni, neodzkouseno).

**Krok 4a (66,7 MHz) PROVEDEN 2026-12-21 (v1.5.21): `ltdc_bisect` VADY 0, membench 54 -> 0, screenshot sd 19 -> 0. Rozbor, tabulky a postup pro 100 MHz: `docs/audit/2026-12-21_sdram-takt.md` (STATUS #441).**

## Vychozi stav pred krokem 4 (SDCLK 50 MHz, v1.5.20, zmereno 2026-12-21)

| Mereni | Hodnota |
|---|---|
| `membench` SDRAM (512 kB, CPU) | zapis 36 691 kB/s, cteni 23 470 kB/s, retence po 1 s 0 chybnych bitu |
| `membench` DTCM / AXI SRAM / SRAM1 | zapis 1 248 171 / 1 069 935 / 625 012 kB/s, cteni 789 210 / 498 863 / 439 246 kB/s |
| `membench` FLASH / W25Q | cteni 213 657 kB/s / 6 400 kB/s (zapis W25Q 245 kB/s) |
| `sdram full` U2 (12 MB, 4 vzory) | PASS, 0 chyb, doba ~18 s vcetne UART, LTDC +0 |
| `sdram banks` U3 (4 banky) | 0 chyb, ~10 s |
| `bgcheck` | beze zmeny (bg_cache 750 kB, 120 bloku) |
| `status` LTDC v klidu | 0 / 4 507 flipu |
| CPU v klidu | 11 % (UiTask 6 %, IDLE 89 %) |
| LTDC podteceni po prikazech (`ltdc_bisect` 40 s) | viz `docs/audit/data/2026-12-21_baseline_sdram_50MHz_bisect.md` (doplneno po skonceni mereni) |

Po zmene SDCLK zopakovat TOTEZ (stejne prikazy, stejny stroj) a porovnat; pouzit i zaznam teploty (`tools/templog.py`).

## Vychozi cisla
LTDC 25 MHz, 849x509 -> 57,9 Hz, ctení 44,4 MB/s z 16bitove SDRAM na 50 MHz (strop 100 MB/s, CPU meri 23/36 MB/s).
FIFO LTDC 64x64 bit = 512 B = ~10 us obrazu. AXI QoS vsech iniciatoru po resetu 0 (RM0399 kap. 2.2.2), projekt je nenastavuje.
Radic FMC drzi aktivni radek pro kazdou vnitrni banku zvlast (RM0399 "Multibank ping-pong access"). Dnes jsou FB0-FB2 vsechny v bance 0.

## Kroky (kazdy se meri stejnym testem: `tools/ltdc_bisect.py` + hodinovy `tools/stress21.py`; cil < 10 podteceni na 1000 flipu)

| # | Krok | Riziko | Overeni |
|---|---|---|---|
| 1 | UART `qos` (priorita LTDC/DMA2D/CPU/MDMA za behu), pak pevna hodnota v bootu | nizke, vratne | `fbdiff` rozklad, `status` LTDC |
| 2 | Pri preteceni `MAX_DIRTY` slucovat pasy (nebo zvysit limit) misto plne kopie + citac pricin plnych kopii | nizke | pocet plnych kopii v `fbdiff` |
| 3 | Rozlozeni bank U2 (viz nize) | stredni: MPU, linker; chyba = cerny displej | po power-cyklu, `sdram full`, `membench`, `fbdiff` |
| 4 | SDCLK 100 MHz, po krocich: nejdriv 66 MHz (FMC jadro 200 MHz, deleni 3), pak 100 MHz (deleni 2). Casovani pocitat pro NEJPOMALEJSI tridu cipu (133 MHz, CL3): TMRD 2, TXSR 7, TRAS 5, **TRC 7** (drive 6 = 60 ns, pro pomalejsi tridu malo), TRP 2, TRCD 2, TWR 3, REFRESH 761 (hodnoty z pameti, PRED zmenou overit proti datasheetu MT48LC16M16A2); overit i mez FMC SDCLK pro dany rezim napajeni (VOS0) | vyssi: integrita signalu U2/U3, `ReadPipeDelay`, I/O kompenzace | `sdram full`, `membench`, `bgcheck`, `ltdc_bisect`, hodinovy `stress21`, power-cyklus; PLL2 je v generovanem kodu -> souhlas |

Kroky 3 a 4 jen kdyz 1-2 nestaci. Krok 3 vyzaduje souhlas (linker skript), krok 4 zvlast (zasahuje hodiny).

## Rozlozeni bank U2 pro krok 3 (stejne pro U2 i U2 + U3)

| Banka | Adresa | Obsah |
|---|---|---|
| 0 | C0000000 | FB0 + scratch (C0400000, beze zmeny) |
| 1 | C0800000 | FB1; C0C00000 okenni zaznam 1. pul. (bez U3) / historie GPSDO (s U3) |
| 2 | C1000000 | okenni zaznam 2. pul. (bez U3) / RAW kopie (s U3); C1400000 FB2 |
| 3 | C1800000 | `.sdram` (bg_cache, glyph atlas, masky), C1C00000 volne 4 MB |

Zmeny: `FB1_ADDR`/`FB2_ADDR` (prim_stm32_hal.c), MPU (main.c: region 0 jen FB0, nove WT oblasti pro FB1, FB2; region 3 pro zaznam
8 MB @C0C00000 s presunem; potreba 7 z 16 oblasti), `memset` 3 MB v main.c, linker (`SDRAM` -> C1800000, `SDRAM_LOG` -> C0C00000, FB2 uvnitr
zaznamu je tedy NEPRIPUSTNY: zaznam C0C00000-C13FFFFF konci pred C1400000), `sdram_map.h`, `sdram_log.c` (tabulka sond FB), `membench.c`
(nedotknutelne oblasti, test aliasu FB), `sdram full`/`sdram banks`, `fbdiff`.
