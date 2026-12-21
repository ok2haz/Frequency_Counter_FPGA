# Plan opravy podteceni LTDC (STATUS #435)

**Stav 2026-12-21:** merim. Hodinovy test (v1.5.7, 5 HTTP vlaken) = 3 623 podteceni za hodinu (243 na 1000 flipu, limit 10).
`ltdc_bisect` (40 s na zatez): `membench` 86-94, `sdram full` 20, `screenshot sd` 17, `sdram banks` 6, ostatni 0-2.
83 % podteceni je ve fazi COPY-FORWARD; 21 % flipu je plna kopie snimku (768 kB, preteceni `MAX_DIRTY` = 48).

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
| 4 | SDCLK 100 MHz (TMRD 2, TXSR 7, TRAS 5, TRC 6, TRP 2, TRCD 2, TWR 3, REFRESH 761) | vyssi: integrita signalu U2/U3 | `sdram full`, `membench`, `bgcheck`, SPI2 |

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
