# Testy pres ladicku (ST-LINK, JTAG na J1) - deska rev. 2.1

Jen ctou a zastavuji CM7, nic neflashuji.

## Konektor J1 "JTAG" (2x5, 1.27 mm, standardni ARM 10pin)

| pin | signal | pin | signal |
|---|---|---|---|
| 1 | +3V3 | 2 | TMS / SWDIO (PA13) |
| 3 | GND | 4 | TCK / SWCLK (PA14) |
| 5 | GND | 6 | TDO / SWO (PB3) |
| 7 | nezapojen | 8 | TDI (PA15) |
| 9 | GND | 10 | NRST |

PB3 a PA15 vedou zaroven na J4 (SPI3) - behem JTAG nesmi byt na J4 nic, co je budi.

| skript | co dela | cil pred spustenim |
|---|---|---|
| `t1_boot.gdb` | reset, hlasi milniky bootu (main, hodiny, SDRAM, scheduler, defaultTask) a poruchy | zastaveny |
| `t2_hlidac.gdb` | nastrahy na HardFault, Error_Handler, preteceni zasobniku, bootled_fail | zastaveny |
| `t3_stav.gdb` | uptime, uloha, pricina resetu, selftest, displej, FPGA, reference, CM4 | zastaveny |
| `t4_hw.gdb` | SYSCLK, PG8 (hodiny SDRAM), refresh, I2C4, IWDG, fault registry | zastaveny |
| `t5_ulohy.gdb` | ulohy FreeRTOS primo z pameti, volne misto na zasobniku | zastaveny |
| `t6_zastaveni.gdb` | 300 zastaveni; potom zkontrolovat `status` -> I2C4 | zastaveny |
| `t7_fpb.gdb` | breakpointy, ktere v jadre zbyly po ladeni | zastaveny |
| `uklid_fpb.gdb` | vypne je | zastaveny |
| `inj_memmanage.gdb`, `inj_busfault.gdb`, `inj_usagefault.gdb`, `inj_hardfault.gdb` | **umyslny pad** (zkouska hlidace a zaznamu, deska se resetuje; po restartu ma `status` misto padu) | zastaveny |
| `inj_vypis.gdb` | zkouska vypisu bez padu | zastaveny |

Preteceni zasobniku: pustit `t2_hlidac` a po konzoli poslat `stacktest yes`.

## Z CubeIDE

1. Debug Configurations -> `H757_21_CM7 Release` -> zalozka Debugger -> Interface **JTAG** (ulozena
   konfigurace ma SWD), spustit Debug.
2. Otevrit konzoli **Debugger Console** (Console -> ikona monitoru -> `arm-none-eabi-gdb`).
3. Napsat (cesta s lomitky `/`):

       cd C:/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757_2_1/tools/jtag
       source t1_boot.gdb

4. Pro stav za behu: `continue`, pockat, tlacitko **Suspend**, `source t3_stav.gdb`.

## Z prikazove radky (bez CubeIDE)

    powershell -File run_jtag.ps1            # boot, 20 s beh, stav, registry
    powershell -File run_jtag.ps1 -Test stav
    powershell -File run_jtag.ps1 -Test hlidac -TimeoutS 60   # limit bez hlaseni = zadna porucha
    powershell -File run_jtag.ps1 -Test inj_memmanage.gdb
    powershell -File run_jtag.ps1 -Interface swd

Vystup se uklada do `logs/`.

## Omezeni

- **Zastaveni jadra muze shodit I2C4** (dotyk, jas, TMP117 0x48) az do vypnuti napajeni. Zmereno
  na desce rev. 2.0; na rev. 2.1 se 300 zastavenimi neprojevilo (STATUS #455).
- **Nasilne ukoncene ladeni necha v cipu zapnute breakpointy** -> pozdejsi falesny HardFault.
  Kontrola `t7_fpb.gdb`; `run_jtag.ps1` po limitu uklidi sam.
- **Behem mereni nepoustet** (zastaveni i reset ho prerusi).
- Jeden pristup k ST-LINK: pred `run_jtag.ps1` ukoncit debug session v IDE.
- Release obraz nema typy promennych, breakpointy jsou jen na funkcich, ne na radcich.
