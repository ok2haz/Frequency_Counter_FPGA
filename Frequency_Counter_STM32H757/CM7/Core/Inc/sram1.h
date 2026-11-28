#ifndef INC_SRAM1_H_
#define INC_SRAM1_H_

#include <stdint.h>

/**
 * @file    sram1.h
 * @brief   Data v SRAM1 (D2, 0x30000000, 128 kB) -- STATUS U27, revize UI 2026-11-26.
 *
 * RAM_D1 byla z 95,6 % plna; do SRAM1 (do ni CM7 predtim nelinkoval nic) se presunuly velke buffery jen pro CPU:
 * `sbuf` (sd_export.c, 32 kB test rychlosti SD) a `s_inl` (fpga_freq.c, 48 kB; od v0.45.36 jen s FPGA_INL_ENABLE=1, vychozi 0).
 *
 * Do sekce `.sram1_bss` patri JEN data, na ktera sahne vyhradne CM7 -- ⚠️ NIKDY buffer pro DMA (DMA1/2, SDMMC IDMA, LTDC,
 * DMA2D, ETH; SDMMC1 IDMA na D2 SRAM nedosahne) ani data sdilena s CM4 (ten vlastni SRAM2+3 na 0x10020000, SRAM1 nepouziva).
 * Pro data jen pro CPU neni treba udrzba cache (SRAM1 nema MPU region, vychozi mapa = Normal cacheable).
 *
 * ⚠️ Sekci startup NENULUJE (jako .dtcm_bss) a SRAM1 ma po resetu zapnute hodiny az po `__HAL_RCC_C1_D2SRAM1_CLK_ENABLE()`.
 * `main()` (USER CODE 2) proto hodiny zapne a sekci vynuluje DRIVE, nez na ni nekdo sahne. Bez zapnutych hodin cte D2 same nuly.
 *
 * Volna cast SRAM1 za sekci (od `sram1_free_base()` do konce SRAM1) slouzi diagnostice: benchmark pameti (`membench`) a UART
 * `ram write/read`. Zaklad se odvozuje z linker. symbolu, takze se s nimi sekce nemuze prekryt ani po dalsim presunu.
 */
#define SRAM1_BSS __attribute__((section(".sram1_bss")))

#define SRAM1_BASE_ADDR 0x30000000u
#define SRAM1_SIZE      (128u * 1024u)

/* Prvni volna adresa SRAM1 za sekci `.sram1_bss`, zarovnana na 4 kB. */
static inline uint32_t sram1_free_base(void)
{
    extern uint8_t _esram1_bss[];
    return ((uint32_t)(uintptr_t)_esram1_bss + 0xFFFu) & ~0xFFFu;
}

/* Kolik bajtu SRAM1 zbyva za sekci `.sram1_bss`. */
static inline uint32_t sram1_free_size(void)
{
    const uint32_t end = SRAM1_BASE_ADDR + SRAM1_SIZE;
    const uint32_t b = sram1_free_base();
    return (b < end) ? (end - b) : 0u;
}

#endif /* INC_SRAM1_H_ */
