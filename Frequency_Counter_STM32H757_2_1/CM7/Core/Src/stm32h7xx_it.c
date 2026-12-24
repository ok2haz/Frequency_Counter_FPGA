/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    stm32h7xx_it.c
  * @brief   Interrupt Service Routines.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2025 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "stm32h7xx_it.h"
/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "freertos_shared.h"   /* g_css_fail — NMI z CSS jen zaznamena, neresetuje */
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN TD */

/* USER CODE END TD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
/* USER CODE BEGIN PFP */
/* Atribut `naked` pro generovane definice nize (STATUS #454). Deklarace je tady,
 * protoze hlavicku definice CubeMX prepisuje; GCC atribut prevezme. Handlery tak
 * nemaji prolog a `FAULT_ENTRY` vidi neposunuty zasobnik, bez zasahu do `.ioc`. */
void MemManage_Handler(void)  __attribute__((naked));
void BusFault_Handler(void)   __attribute__((naked));
void UsageFault_Handler(void) __attribute__((naked));

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
/* Zachyceni kontextu faultu do crash black-boxu (BKP registry).
 * Tyto funkce jsou ZAMERNE v `USER CODE BEGIN 0` -> PREZIJI regeneraci z .ioc.
 * Obsluhy musi byt `naked` (commit b5f8411): prolog C funkce posune MSP a
 * `frame[6]` uz necte ramec vyjimky, ale prolog. `HardFault_Handler` proto zije
 * v USER CODE 1, ostatnim tremi dava atribut deklarace v USER CODE PFP. */

/* Smi se ze zachyceneho ramce cist? Pri chybe ukladani ramce (MSTKERR/STKERR) nebo
 * s ukazatelem mimo RAM jadra je obsah neplatny a cteni by vyvolalo dalsi fault
 * driv, nez se zaznam dokonci. Zasobniky CM7 lezi jen v AXI SRAM a DTCM. */
static int fault_frame_ok(const uint32_t *frame, uint32_t cfsr)
{
  const uint32_t a = (uint32_t)frame;
  if (cfsr & (SCB_CFSR_MSTKERR_Msk | SCB_CFSR_STKERR_Msk)) return 0;
  if (a & 3u) return 0;
  return (a >= 0x24000000u && a <= 0x24080000u - 32u) ||
         (a >= 0x20000000u && a <= 0x20020000u - 32u);
}

/* Zaznam padu do BKP a reset. `kind`: 4 HardFault, 8 MemManage, 9 BusFault,
 * 10 UsageFault (dekoduje `rtc.c`).
 * PORADI (audit F-0106): registry -> ramec -> magic NAPOSLED. Kdyz cteni ramce
 * presto spadne, nezustane v BKP platny magic nad daty predchozi udalosti. */
void fault_capture(const uint32_t *frame, uint32_t kind);
void fault_capture(const uint32_t *frame, uint32_t kind)
{
  const uint32_t cfsr = SCB->CFSR;
  PWR->CR1 |= PWR_CR1_DBP;          /* povol zapis do backup domeny */
  RTC->BKP5R = cfsr;
  RTC->BKP7R = (cfsr & SCB_CFSR_MMARVALID_Msk) ? SCB->MMFAR   /* adresa, ktera fault zpusobila */
             : (cfsr & SCB_CFSR_BFARVALID_Msk) ? SCB->BFAR : 0u;
  RTC->BKP9R = SCB->HFSR;           /* HFSR: bit1 VECTTBL, bit30 FORCED, bit31 DEBUGEVT */
  RTC->BKP4R = 0u;                  /* PC = LR = 0 znamena "ramec necitelny" */
  RTC->BKP8R = 0u;
  if (fault_frame_ok(frame, cfsr)) {
    RTC->BKP4R = frame[6];          /* stacknute PC = kde to spadlo (addr2line) */
    RTC->BKP8R = frame[5];          /* stacknute LR = ODKUD se skocilo (caller!) */
  }
  RTC->BKP3R = 0xC7A50000u | (kind & 0xFFu);   /* RTC_CRASH_MAGIC (AZ TED) */
  NVIC_SystemReset();
}

/* Jmeno drzi `HardFault_Handler` nize i `tools/post_generate.ps1`. */
void hard_fault_capture(uint32_t *frame);
void hard_fault_capture(uint32_t *frame)
{
  fault_capture(frame, 4u);
}

/* Telo `naked` handleru: bez prologu ukazuje MSP/PSP PRESNE na ramec vyjimky.
 * EXC_RETURN bit2 rozlisuje, ktery zasobnik se pouzil. */
#define FAULT_STR_(x)  #x
#define FAULT_ENTRY(kind) \
  __asm volatile (                      \
    "tst  lr, #4                    \n" \
    "ite  eq                        \n" \
    "mrseq r0, msp                  \n" \
    "mrsne r0, psp                  \n" \
    "movs r1, #" FAULT_STR_(kind) " \n" \
    "b    fault_capture             \n" \
  )
/* USER CODE END 0 */

/* External variables --------------------------------------------------------*/
extern PCD_HandleTypeDef hpcd_USB_OTG_FS;
extern UART_HandleTypeDef huart1;
extern TIM_HandleTypeDef htim6;

/* USER CODE BEGIN EV */

/* USER CODE END EV */

/******************************************************************************/
/*           Cortex Processor Interruption and Exception Handlers          */
/******************************************************************************/
/**
  * @brief This function handles Non maskable interrupt.
  */
void NMI_Handler(void)
{
  /* USER CODE BEGIN NonMaskableInt_IRQn 0 */
  /* 🔴 POJISTKA, ne zivy kod. Tyhle ctyri vektory jsou dnes NEDOSAZITELNE:
   * `SCB->SHCSR` se nikde nezapisuje (Mem/Bus/Usage tedy eskaluji do
   * HardFaultu) a CSS neni zapnuty (NMI z vypadku HSE nemuze prijit).
   * Overeno v obrazu: kazdy z nich mel presne 2 B = jedina instrukce `b .`,
   * tedy TICHE zamrznuti. Kdyby je nekdo v budoucnu povolil, byla by to
   * regrese, kterou by nic neohlasilo (SKILL §3 — tiche selhani).
   * Proto: zapsat do crash black-boxu a resetnout, stejne jako HardFault. */
  /* Jediny realny zdroj NMI je tu CSS = ztrata HSE. Zapina se vedome pres UART
   * `css on`, pri bootu je zamerne vypnuty. Vypadek se ZAZNAMENA a jadro se
   * NECHA ZAMRZNOUT ve smycce nize; IWDG (~4 s) pak desku resetuje a po
   * restartu `status` duvod precte z crash black-boxu.
   * PROC se z NMI nevraci (opraveno 2026-09-09, audit F-0002): CSS pri vypadku
   * HSE ten oscilator vypne a prepne SYSCLK na HSI, takze SYSCLK spadne
   * 480 -> 64 MHz. Tim se rozjede baudrate USART1 (PCLK2 120 -> 16 MHz, konzole
   * necitelna) a PLL1/2/3 prijdou o referenci, takze FMC (SDRAM = framebuffery)
   * i LTDC zustanou bez hodin. "Bezet dal a hlasit nahlas" tedy na teto desce
   * NENI mozne — nebylo by to cim vypsat ani kam nakreslit.
   * Smycka resetu nehrozi: CSS se po resetu sam nezapina (neni persistentni).
   * POZOR: do 2026-09-09 tu stalo, ze se pristroj nezastavi a stav ohlasi —
   * kod to nikdy nedelal, `while (1)` nize je tu od zacatku. */
  if (RCC->CIFR & RCC_CIFR_HSECSSF) {
    RCC->CICR = RCC_CICR_HSECSSC;      /* potvrdit, jinak by NMI hned znovu */
    if (g_css_fail < 0xFFFFu) g_css_fail++;
    /* Crash black-box, kind 7 -> po restartu `status` ukaze `NMI@<RCC_CR>`.
     * Poradi data-pak-magic (jako watchdog.c i Error_Handler), aby reset
     * uprostred zapisu nenechal platny magic nad starymi daty.
     * DR4 = RCC->CR: z bitu HSEON/HSERDY/HSION se pozna, jestli HSE opravdu
     * zmizel, nebo slo o jinou pricinu NMI. */
    PWR->CR1 |= PWR_CR1_DBP;           /* povol zapis do backup domeny */
    /* 🔴 Citac vypadku i DO BKP (audit F-0019): `g_css_fail` je v `.bss`, kterou
     * reset vynuluje — a reset tu PRIJDE, protoze se nize zamrzne a IWDG zasahne.
     * Bez teto kopie by radek `HSE:` ve `status` byl nedosazitelny.
     * ⚠️ MUSI byt AZ ZA povolenim `DBP` o radek vyse, jinak by zapis do zalohovane
     * domeny propadl. (Pri prvnim pokusu jsem to mel obracene.) */
    RTC->BKP11R = RTC->BKP11R + 1u;
    RTC->BKP4R = RCC->CR;
    RTC->BKP5R = 0u;
    RTC->BKP3R = 0xC7A50000u | 7u;     /* RTC_CRASH_MAGIC | kind 7 = NMI/CSS */
  }

  /* USER CODE END NonMaskableInt_IRQn 0 */
  /* USER CODE BEGIN NonMaskableInt_IRQn 1 */
   /* Zamrznuti je ZAMERNE (duvod viz vyse) — resetuje az IWDG. */
   while (1)
  {
  }
  /* USER CODE END NonMaskableInt_IRQn 1 */
}

/**
  * @brief This function handles Memory management fault.
  */
void MemManage_Handler(void)
{
  /* USER CODE BEGIN MemoryManagement_IRQn 0 */
  /* ZIVY vektor: MEMFAULTENA zapina `HAL_MPU_Enable` (main.c, fmc.c). Sem vede
   * poruseni MPU i skok na nespustitelnou adresu. */
  FAULT_ENTRY(8);

  /* USER CODE END MemoryManagement_IRQn 0 */
  while (1)
  {
    /* USER CODE BEGIN W1_MemoryManagement_IRQn 0 */
    /* USER CODE END W1_MemoryManagement_IRQn 0 */
  }
}

/**
  * @brief This function handles Pre-fetch fault, memory access fault.
  */
void BusFault_Handler(void)
{
  /* USER CODE BEGIN BusFault_IRQn 0 */
  /* Pojistka: BUSFAULTENA nikdo nezapina, chyba sbernice dnes eskaluje do HardFaultu. */
  FAULT_ENTRY(9);

  /* USER CODE END BusFault_IRQn 0 */
  while (1)
  {
    /* USER CODE BEGIN W1_BusFault_IRQn 0 */
    /* USER CODE END W1_BusFault_IRQn 0 */
  }
}

/**
  * @brief This function handles Undefined instruction or illegal state.
  */
void UsageFault_Handler(void)
{
  /* USER CODE BEGIN UsageFault_IRQn 0 */
  /* Pojistka: USGFAULTENA nikdo nezapina, chyba instrukce dnes eskaluje do HardFaultu. */
  FAULT_ENTRY(10);

  /* USER CODE END UsageFault_IRQn 0 */
  while (1)
  {
    /* USER CODE BEGIN W1_UsageFault_IRQn 0 */
    /* USER CODE END W1_UsageFault_IRQn 0 */
  }
}

/**
  * @brief This function handles Debug monitor.
  */
void DebugMon_Handler(void)
{
  /* USER CODE BEGIN DebugMonitor_IRQn 0 */

  /* USER CODE END DebugMonitor_IRQn 0 */
  /* USER CODE BEGIN DebugMonitor_IRQn 1 */

  /* USER CODE END DebugMonitor_IRQn 1 */
}

/******************************************************************************/
/* STM32H7xx Peripheral Interrupt Handlers                                    */
/* Add here the Interrupt Handlers for the used peripherals.                  */
/* For the available peripheral interrupt handler names,                      */
/* please refer to the startup file (startup_stm32h7xx.s).                    */
/******************************************************************************/

/**
  * @brief This function handles USART1 global interrupt.
  */
void USART1_IRQHandler(void)
{
  /* USER CODE BEGIN USART1_IRQn 0 */

  /* USER CODE END USART1_IRQn 0 */
  HAL_UART_IRQHandler(&huart1);
  /* USER CODE BEGIN USART1_IRQn 1 */

  /* USER CODE END USART1_IRQn 1 */
}

/**
  * @brief This function handles TIM6 global interrupt, DAC1_CH1 and DAC1_CH2 underrun error interrupts.
  */
void TIM6_DAC_IRQHandler(void)
{
  /* USER CODE BEGIN TIM6_DAC_IRQn 0 */

  /* USER CODE END TIM6_DAC_IRQn 0 */
  HAL_TIM_IRQHandler(&htim6);
  /* USER CODE BEGIN TIM6_DAC_IRQn 1 */

  /* USER CODE END TIM6_DAC_IRQn 1 */
}

/**
  * @brief This function handles USB OTG FS global interrupt.
  */
void OTG_FS_IRQHandler(void)
{
  /* USER CODE BEGIN OTG_FS_IRQn 0 */

  /* USER CODE END OTG_FS_IRQn 0 */
  HAL_PCD_IRQHandler(&hpcd_USB_OTG_FS);
  /* USER CODE BEGIN OTG_FS_IRQn 1 */

  /* USER CODE END OTG_FS_IRQn 1 */
}

/* USER CODE BEGIN 1 */
/* TIM7 - generuje 1600 Hz pro beeper (PH9, 800 Hz ton) */
extern TIM_HandleTypeDef htim7;
void TIM7_IRQHandler(void)
{
  HAL_TIM_IRQHandler(&htim7);
}

/* ⚠️⚠️ SDMMC1 — PRIDANO 2026-08-13, bez tohohle byl FatFs STRUKTURALNE ROZBITY.
 *
 * `sd_diskio.c` (ST) provadi kazde cteni/zapis pres `BSP_SD_ReadBlocks_DMA()`
 * a pak ceka na zpravu ve fronte `SDQueueID`. Tu zpravu posila JEDINE retezec
 *     SDMMC1_IRQHandler -> HAL_SD_IRQHandler -> HAL_SD_RxCpltCallback
 *                       -> BSP_SD_ReadCpltCallback -> osMessageQueuePut
 * Jenze `SDMMC1_IRQHandler` v projektu NEEXISTOVAL (ve startupu je `__weak`
 * napojeny na `Default_Handler`) a NVIC nebyl povoleny — takze zprava nemohla
 * NIKDY prijit. Dusledek: kazdy `f_mount`/`f_read` cekal celych `SD_TIMEOUT`
 * = **30 sekund**, pak vratil chybu a nechal `hsd1.State` viset v BUSY.
 * Kdyz takove volani padlo do defaultTasku (auto-mount po vlozeni karty), nestihl
 * `watchdog_supervise()` a desku shodil IWDG (~4 s) — presne pozorovane
 * "po `sd fs` je vzdy reset".
 *
 * Priorita 5 = `configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY`; nizsi (cislo)
 * nesmi byt, obsluha vola FreeRTOS API (`osMessageQueuePut`).
 * NVIC se povoluje v `BSP_SD_Init()` (sd_export.c) — regen-safe, mimo `.ioc`.
 * Blokujici cesta `datalog_sd.c` (`HAL_SD_ReadBlocks`/`WriteBlocks`, FIFO polling)
 * zadne preruseni nepovoluje, takze se s touhle obsluhou nebije. */
extern SD_HandleTypeDef hsd1;
void SDMMC1_IRQHandler(void)
{
  HAL_SD_IRQHandler(&hsd1);
}

/* HardFault: crash black-box (PC/LR/CFSR/BFAR/HFSR -> BKP registry).
 *
 * Handler je ZAMERNE TADY, v USER CODE 1, a v `.ioc` je u HardFault odskrtnute
 * "Generate IRQ handler" (`NVIC1.HardFault_IRQn` pole 6 = false, stejne jako to
 * ma FreeRTOS u PendSV/SysTick). Diky tomu ho CubeMX NEGENERUJE a regen ho uz
 * nemuze prepsat - do 2026-08-16 zil mimo USER CODE a `Generate Code` ho smazal
 * pokazde (15. i 16. 8.), takze crash black-box HardFaultu byl tise nefunkcni.
 *
 * MUSI byt `naked`: prolog bezne C funkce posune MSP, takze `frame[6]` uz necte
 * exception frame, ale prolog (kvuli tomu vracel drive nesmyslne adresy).
 * EXC_RETURN bit2 rozlisuje, ktery zasobnik se pouzil. */
__attribute__((naked)) void HardFault_Handler(void)
{
  __asm volatile (
    "tst  lr, #4             \n"
    "ite  eq                 \n"
    "mrseq r0, msp           \n"
    "mrsne r0, psp           \n"
    "b    hard_fault_capture \n"
  );


}

/* USER CODE END 1 */
