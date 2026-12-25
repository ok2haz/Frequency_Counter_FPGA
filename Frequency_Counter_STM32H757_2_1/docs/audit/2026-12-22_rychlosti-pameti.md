# Rychlosti pameti - STM rev. 2.1, v1.5.23 (STATUS #421)

Mereno `membench` po power-cyklu 2026-12-22 (CM7 480 MHz, SDCLK 100 MHz, QSPI SCK 60 MHz).
Meri propustnost CPU (pres cache, kde je), ne proudovy tok DMA. Mezi behy je rozptyl ~10 % (bezi soubezne s displejem).

| Pamet | Testovano | Zapis [kB/s] | Cteni [kB/s] | Chyby |
|---|---|---|---|---|
| DTCM | 64 kB | 1 248 882 | 789 210 | 0 |
| AXI SRAM | 32 kB | 1 069 935 | 498 798 | 0 |
| SRAM1 (D2) | 64 kB | 625 000 | 440 967 | 0 |
| SDRAM | 512 kB | 161 610 | 84 478 | 0, retence 1 s: 0 |
| FLASH bank1 | 256 kB | - | 213 013 | cteni stabilni |
| W25Q (QSPI) | 32 kB | 244 | 6 400 | 0 |

`sdram full` (volnych 12 MB U2, 4 vzory): PASS, 0 chyb, podteceni LTDC +0.

## Rezervy
- **SDRAM:** SDCLK 100 MHz z limitu STM32 110 MHz. Cisla se mezi behy lisi (drive 131/92 MB/s, dnes 162/84 MB/s).
- **QSPI:** cteni 6,4-7,7 MB/s proti ~30 MB/s spicky quad @ 60 MHz; omezuje polling CPU. MDMA/memory-mapped by dalo
  nekolikanasobek, pro datalog/nastaveni/kalibraci neni potreba. Nedoporucuji.
- **Interni pameti (TCM, AXI, SRAM, FLASH):** takty jader na maximu (480/240 MHz); zadna zmena konfigurace neni navrzena.

## Nezmereno
ITCM, SRAM2, SRAM3, SRAM4 (`membench` je netestuje: obsazene CM4, ETH DMA a IPC). Optimalizace ART/wait states FLASH nezkoumana.
