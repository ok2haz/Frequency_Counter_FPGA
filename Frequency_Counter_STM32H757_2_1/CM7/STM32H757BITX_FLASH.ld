/*
******************************************************************************
**
**  File        : LinkerScript.ld
**
**  Author      : STM32CubeIDE
**
**  Abstract    : Linker script for STM32H7 series
**                      1024Kbytes FLASH
**                      800Kbytes RAM
**
**                Set heap size, stack size and stack location according
**                to application requirements.
**
**                Set memory bank area and size if external memory is used.
**
**  Target      : STMicroelectronics STM32
**
**  Distribution: The file is distributed as is without any warranty
**                of any kind.
**
*****************************************************************************
** @attention
**
** Copyright (c) 2024 STMicroelectronics.
** All rights reserved.
**
** This software is licensed under terms that can be found in the LICENSE file
** in the root directory of this software component.
** If no LICENSE file comes with this software, it is provided AS-IS.
**
*****************************************************************************
*/

/* Entry Point */
ENTRY(Reset_Handler)

/* Highest address of the user mode stack */
_estack = ORIGIN(RAM_D1) + LENGTH(RAM_D1); /* end of "RAM_D1" Ram type memory */

_Min_Heap_Size = 0x200; /* required amount of heap  */
_Min_Stack_Size = 0x400; /* required amount of stack */

/* Memories definition */
MEMORY
{
  RAM_D1 (xrw)   : ORIGIN = 0x24000000, LENGTH =  512K
  FLASH   (rx)   : ORIGIN = 0x08000000, LENGTH = 1024K    /* Memory is divided. Actual start is 0x08000000 and actual length is 2048K */
  /* DTCM se DELI (STATUS #320, audit A2 V9): spodnich 64 kB = testovaci oblast `membench` (DTCM_TEST_ADDR/SIZE v membench.c,
   * destruktivni zapis vzoru!) -> sem se NIC neumistuje; hornich 64 kB (DTCM_APP) = statistika CPU-only (Allan pyramida,
   * trend pyramida, plochy ring). DMA1/2, SDMMC IDMA, LTDC, DMA2D, ETH ani CM4 do DTCM nedosahnou -> NIKDY DMA buffer. */
  DTCMRAM (xrw)  : ORIGIN = 0x20000000, LENGTH = 64K
  DTCM_APP (xrw) : ORIGIN = 0x20010000, LENGTH = 64K
  RAM_D2 (xrw)   : ORIGIN = 0x30000000, LENGTH = 128K  /* D2 SPLIT: CM7 = SRAM1 (128K). CM4 vlastni SRAM2+3 (160K @0x10020000, viz CM4 linker + NAVRH §11.5). Diagnosticky 'ram write/read' (0x30001000, ~78 KB) se vejde do SRAM1. CM7 do RAM_D2 nic nelinkuje. */
  RAM_D3 (xrw)   : ORIGIN = 0x38000000, LENGTH = 64K
  ITCMRAM (xrw)  : ORIGIN = 0x00000000, LENGTH = 64K
  /* Externi SDRAM scratch (FMC). 0xC0800000 = volne nad bignum regionem
   * (viz CLAUDE.md SDRAM mapa: R0 2MB @C0000000, R1 4MB @C0400000). Slouzi pro
   * .sdram sekci (libprim glow + screen caches). Mimo MPU R0/R1 -> default mapa
   * = Device pamet (pristupne, DMA2D-koherentni). */
  SDRAM (xrw)    : ORIGIN = 0xC0800000, LENGTH = 4M
  /* Datova cache mereni v SDRAM (`sdram_log.c`) — dlouha PRESNA historie pro
   * analyzu (Allan na dlouhych tau, spektrogram, proklad), na rozdil od
   * decimacni pyramidy v RAM.
   * ⚠️ ORIGIN i LENGTH musi byt mocnina 2 a prirozene zarovnane — pokryva to
   * MPU region 3 (Normal, WBWA cacheable) v main.c MPU_Config(). Bez toho by
   * to spadlo do defaultni mapy = Device pamet, kde je sekvencni CPU cteni
   * radove pomalejsi (zadny cache-line prefetch).
   *
   * ⚠️ ROZLOZENI 32MB SDRAM (revize 2026-08-30 — drz REZERVU, nemapuj vse):
   *   0xC0000000  4M  MPU R0 WT     framebuffery FB0/1/2 (3 MB) + 1 MB volno
   *   0xC0400000  4M  MPU R1 WBWA   scratch (membench, screenshot)
   *   0xC0800000  4M  default/Device `.sdram` = glow + bg_cache + glyph atlas
   *                                  (realne 1,79 MB -> 2,2 MB rezerva)
   *   0xC0C00000  4M  ---           VOLNE
   *   0xC1000000  8M  MPU R3 WBWA   `.measlog` datova cache mereni
   *   0xC1800000  8M  ---           VOLNE
   *   => obsazeno 20 MB, VOLNO 12 MB (37 %)
   * ⚠️ `.sdram` MUSI zustat mimo cacheable MPU region — glyph atlas z nej cte
   * primo DMA2D a Device pamet je koherentni bez udrzby cache.
   * Kdyby bylo potreba delsi historie, log muze narust 8->16 MB (soused
   * 0xC1800000 je volny a zarovnani sedi) = jeden radek zde + `SDRAM_LOG_BYTES`. */
  SDRAM_LOG (xrw) : ORIGIN = 0xC1000000, LENGTH = 8M
}

/* Sections */
SECTIONS
{
  /* The startup code into "FLASH" Rom type memory */
  .isr_vector :
  {
    . = ALIGN(4);
    KEEP(*(.isr_vector)) /* Startup code */
    . = ALIGN(4);
  } >FLASH

  /* The program code and other data into "FLASH" Rom type memory */
  .text :
  {
    . = ALIGN(4);
    *(.text)           /* .text sections (code) */
    *(.text*)          /* .text* sections (code) */
    *(.glue_7)         /* glue arm to thumb code */
    *(.glue_7t)        /* glue thumb to arm code */
    *(.eh_frame)

    KEEP (*(.init))
    KEEP (*(.fini))

    . = ALIGN(4);
    _etext = .;        /* define a global symbols at end of code */
  } >FLASH

  /* Constant data into "FLASH" Rom type memory */
  .rodata :
  {
    . = ALIGN(4);
    *(.rodata)         /* .rodata sections (constants, strings, etc.) */
    *(.rodata*)        /* .rodata* sections (constants, strings, etc.) */
    . = ALIGN(4);
  } >FLASH

  .ARM.extab (READONLY) : /* The READONLY keyword is only supported in GCC11 and later, remove it if using GCC10 or earlier. */
  {
    . = ALIGN(4);
    *(.ARM.extab* .gnu.linkonce.armextab.*)
    . = ALIGN(4);
  } >FLASH
  .ARM (READONLY) : /* The READONLY keyword is only supported in GCC11 and later, remove it if using GCC10 or earlier. */
  {
    . = ALIGN(4);
    __exidx_start = .;
    *(.ARM.exidx*)
    __exidx_end = .;
    . = ALIGN(4);
  } >FLASH

  .preinit_array (READONLY) : /* The READONLY keyword is only supported in GCC11 and later, remove it if using GCC10 or earlier. */
  {
    . = ALIGN(4);
    PROVIDE_HIDDEN (__preinit_array_start = .);
    KEEP (*(.preinit_array*))
    PROVIDE_HIDDEN (__preinit_array_end = .);
    . = ALIGN(4);
  } >FLASH

  .init_array (READONLY) : /* The READONLY keyword is only supported in GCC11 and later, remove it if using GCC10 or earlier. */
  {
    . = ALIGN(4);
    PROVIDE_HIDDEN (__init_array_start = .);
    KEEP (*(SORT(.init_array.*)))
    KEEP (*(.init_array*))
    PROVIDE_HIDDEN (__init_array_end = .);
    . = ALIGN(4);
  } >FLASH

  .fini_array (READONLY) : /* The READONLY keyword is only supported in GCC11 and later, remove it if using GCC10 or earlier. */
  {
    . = ALIGN(4);
    PROVIDE_HIDDEN (__fini_array_start = .);
    KEEP (*(SORT(.fini_array.*)))
    KEEP (*(.fini_array*))
    PROVIDE_HIDDEN (__fini_array_end = .);
    . = ALIGN(4);
  } >FLASH

  /* Used by the startup to initialize data */
  _sidata = LOADADDR(.data);

  /* Initialized data sections into "RAM" Ram type memory */
  .data :
  {
    . = ALIGN(4);
    _sdata = .;        /* create a global symbol at data start */
    *(.data)           /* .data sections */
    *(.data*)          /* .data* sections */
    *(.RamFunc)        /* .RamFunc sections */
    *(.RamFunc*)       /* .RamFunc* sections */

    . = ALIGN(4);
    _edata = .;        /* define a global symbol at data end */
  } >RAM_D1 AT> FLASH

  /* Uninitialized data section into "RAM" Ram type memory */
  . = ALIGN(4);
  .bss :
  {
    /* This is used by the startup in order to initialize the .bss section */
    _sbss = .;         /* define a global symbol at bss start */
    __bss_start__ = _sbss;
    *(.bss)
    *(.bss*)
    *(COMMON)

    . = ALIGN(4);
    _ebss = .;         /* define a global symbol at bss end */
    __bss_end__ = _ebss;
  } >RAM_D1

  /* Data v DTCM (NOLOAD, nulovana v main.c USER CODE 2 pred prvnim pouzitim — startup nuluje jen .bss). Viz `dtcm.h`. */
  .dtcm_bss (NOLOAD) :
  {
    . = ALIGN(8);
    _sdtcm_bss = .;
    *(.dtcm_bss)
    *(.dtcm_bss*)
    . = ALIGN(8);
    _edtcm_bss = .;
  } >DTCM_APP

  /* Data v SRAM1 (D2, 0x30000000) -- NOLOAD, jen data pro CPU (zadne DMA, zadny CM4); STATUS U27, audit 2026-11-26.
   * Nulovana v main.c USER CODE 2 PO zapnuti hodin D2 SRAM1 (C1). Volna cast za sekci (od `_esram1_bss`) patri `membench`
   * a UART `ram write/read` (viz `sram1.h`). */
  .sram1_bss (NOLOAD) :
  {
    . = ALIGN(32);
    _ssram1_bss = .;
    *(.sram1_bss)
    *(.sram1_bss*)
    . = ALIGN(32);
    _esram1_bss = .;
  } >RAM_D2

  /* Externi SDRAM scratch (NOLOAD): libprim glow scratch + GPSDO screen caches.
   * Naplnuje se za behu, takze zadny load z FLASH. @0xC0800000 (viz MEMORY). */
  .sdram (NOLOAD) :
  {
    . = ALIGN(32);
    *(.sdram)
    *(.sdram*)
    . = ALIGN(32);
  } >SDRAM

  /* Datova cache mereni (NOLOAD — plni se za behu z FpgaTasku). Vlastni region,
   * aby nemohla kolidovat s `.sdram`; hranice exportujeme jako symboly, takze
   * `sdram_log.c` nemusi mit adresu natvrdo a linker hlida preteceni.
   * ⚠️ Sekce se jmenuje `.measlog`, NE `.sdram_log`: sekce `.sdram` vyse ma
   * hladovy wildcard `*(.sdram*)`, ktery by `.sdram_log` spolkl driv (prvni
   * shoda vyhrava) a 16MB pole by skoncilo v 8MB regionu SDRAM. */
  .measlog (NOLOAD) :
  {
    . = ALIGN(32);
    _smeaslog = .;
    *(.measlog)
    *(.measlog*)
    . = ALIGN(32);
    _emeaslog = .;
  } >SDRAM_LOG

  /* IPC sdilena pamet CM7<->CM4 (SRAM4 / domena D3, 0x38000000, 64 KB). NOLOAD
   * (plni se za behu, zadny load z FLASH). ⚠️ MUSI byt non-cacheable — zajistuje
   * MPU region 2 v main.c MPU_Config(); bez toho by CM7 cetl stara data z D-cache
   * a IPC by "skoro fungovalo" a padalo nahodne. Zatim jen REZERVACE celeho D3
   * regionu (nic jineho ho nepouziva); vlastni obsah (ipc_snapshot + cmd/resp
   * ringy) prijde s IPC vrstvou. Data se sem umisti: __attribute__((section(".ipc_shared"))). */
  .ipc_shared (NOLOAD) :
  {
    . = ALIGN(32);
    _sipc_shared = .;
    KEEP(*(.ipc_shared))
    KEEP(*(.ipc_shared*))
    /* 🔴 REZERVACE CELEHO REGIONU, ne jen znacky (audit F-0016). Do 2026-09-19 tu
     * bylo jen `ALIGN(32)`, takze sekce mela DELKU 0 (`_sipc_shared ==
     * _eipc_shared == 0x38000000`) — `g_ipc` je totiz makro nad pevnou adresou
     * (`ipc_shared.h`), ne objekt, takze do teto sekce nikdy nic nespadlo.
     * Sekce tedy NECHRANILA NIC: prvni dalsi sekce s `>RAM_D3` by zacala presne
     * na `0x38000000`, tedy na hlavicce IPC (magic/verze/size), a projevilo by se
     * to jako „IPC obcas nenabehne" nebo poskozeny snapshot.
     * Ted region zabira cely, takze **kazde dalsi umisteni do RAM_D3 ho PRETECE
     * a link SELZE** — nejdrivejsi a nejlevnejsi mozna detekce.
     * ⚠️ `. = _sipc_shared + 64K` (absolutne), NE `. = . + 64K` — jinak by se 64 K
     * pricitalo ZA pripadne umistene objekty a rezervace by presahla region. */
    . = _sipc_shared + 64K;
    _eipc_shared = .;
  } >RAM_D3

  /* Adresa je zdvojena: v `ipc_shared.h` jako `IPC_BASE` a tady jako `RAM_D3`.
   * Tenhle ASSERT je jedine misto, kde se ty dve pravdy potkaji — bez nej by se
   * mohly rozejit a nic by to neohlasilo (trida L-0018). */
  ASSERT(_sipc_shared == 0x38000000, "IPC: .ipc_shared nezacina na IPC_BASE (0x38000000) — srovnej linker a ipc_shared.h")

  /* User_heap_stack section, used to check that there is enough "RAM" Ram  type memory left */
  ._user_heap_stack :
  {
    . = ALIGN(8);
    PROVIDE ( end = . );
    PROVIDE ( _end = . );
    . = . + _Min_Heap_Size;
    . = . + _Min_Stack_Size;
    . = ALIGN(8);
  } >RAM_D1

  /* Remove information from the compiler libraries */
  /DISCARD/ :
  {
    libc.a ( * )
    libm.a ( * )
    libgcc.a ( * )
  }

  .ARM.attributes 0 : { *(.ARM.attributes) }
}
