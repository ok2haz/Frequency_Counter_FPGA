/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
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
#include "FreeRTOS.h"
#include "cmsis_os2.h"
#include "adc.h"
#include "dsihost.h"
#include "fatfs.h"
#include "i2c.h"
#include "ltdc.h"
#include "quadspi.h"
#include "rtc.h"
#include "sdmmc.h"
#include "spi.h"
#include "tim.h"
#include "usart.h"
#include "usb_device.h"
#include "gpio.h"
#include "fmc.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include "board_rev.h"
#include "ws_panel.h"
#include "tc358762.h"
#include "ft5x06.h"
#include "beeper.h"
#include "si5356.h"
#include "watchdog.h"      /* IWDG1 watchdog (init pred schedulerem) */
#include "bootled.h"       /* boot selftest blikani na LED_1 (PG3) */
#include "freertos_shared.h"  /* g_brightness — ulozeny jas z BKP */
#include <string.h>        /* strncpy — g_reset_text */
#include "usb_console.h"   /* prepinac konzole USART1 <-> USB CDC (USE_USB_CDC_CONSOLE) */
#include "netsvc.h"        /* konzole pres sit (telnet na CM4): netsvc_con_tee */
extern UART_HandleTypeDef huart1;
extern I2C_HandleTypeDef hi2c4;
extern DSI_HandleTypeDef hdsi;
extern LTDC_HandleTypeDef hltdc;
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

#ifndef HSEM_ID_0
#define HSEM_ID_0 (0U) /* HW semaphore 0*/
#endif

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
void PeriphCommonClock_Config(void);
void MX_FREERTOS_Init(void);
/* USER CODE BEGIN PFP */
static void MPU_Config(void);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/**
  * @brief  Konfigurace MPU pro SDRAM framebuffer.
  *
  * Bez MPU konfigurace bere ARM Cortex-M7 SDRAM (0xC0000000) jako default
  * Write-Back cacheable region. To znamena, ze CPU zapisy zustanou v D-cache
  * dokud neprijde SCB_CleanDCache flush. LTDC ale cte primo ze SDRAM pres AXI,
  * coz vede k race conditions zejmena pri psani menicich se dat.
  *
  * Tato funkce konfiguruje 4 MB region na 0xC0000000 jako Write-Through cache:
  *   - CPU zapisy jdou IHNED do SDRAM (LTDC vidi konzistentni data)
  *   - CPU cteni stale vyuziva cache (rychle)
  *   - Neni potreba explicitni SCB_CleanDCache po zapisu do FB
  */
static void MPU_Config(void)
{
    MPU_Region_InitTypeDef MPU_InitStruct = {0};

    /* Vypnout MPU pred zmenou */
    HAL_MPU_Disable();

    /* Region 0: SDRAM framebuffery (0xC0000000, 4 MB, Write-Through).
     * Triple buffering: FB0 @C0000000, FB1 @C0100000, FB2 @C0200000 (vse RGB565,
     * 1 MB stride); zbytek regionu (@C0300000) rezerva. WT = CPU zapisy jdou hned
     * do SDRAM (LTDC/DMA2D ctou konzistentni data). DMA2D zapisy ale obchazi
     * D-cache -> po DMA2D copy/blit do FB se cache zneplatnuje v prim_stm32_hal.c. */
    MPU_InitStruct.Enable           = MPU_REGION_ENABLE;
    MPU_InitStruct.Number           = MPU_REGION_NUMBER0;
    MPU_InitStruct.BaseAddress      = 0xC0000000;
    MPU_InitStruct.Size             = MPU_REGION_SIZE_4MB;   /* FB0/FB1/FB2 (triple buffer), vse WT */
    MPU_InitStruct.SubRegionDisable = 0x00;
    MPU_InitStruct.TypeExtField     = MPU_TEX_LEVEL0;
    MPU_InitStruct.AccessPermission = MPU_REGION_FULL_ACCESS;
    MPU_InitStruct.DisableExec      = MPU_INSTRUCTION_ACCESS_DISABLE;
    MPU_InitStruct.IsShareable      = MPU_ACCESS_NOT_SHAREABLE;
    MPU_InitStruct.IsCacheable      = MPU_ACCESS_CACHEABLE;
    MPU_InitStruct.IsBufferable     = MPU_ACCESS_NOT_BUFFERABLE;  /* WT = Cacheable+NotBufferable */
    HAL_MPU_ConfigRegion(&MPU_InitStruct);

    /* Region 1: sdram test buffer (UART 'sdram' write/read) + scratch (0xC0400000,
     * 4 MB, Normal Write-Back). Mimo framebuffery (region 0 = 4 MB); cachovane (WBWA).
     * Jen CPU (necte LTDC/DMA2D) -> WB je OK. */
    MPU_InitStruct.Enable           = MPU_REGION_ENABLE;
    MPU_InitStruct.Number           = MPU_REGION_NUMBER1;
    MPU_InitStruct.BaseAddress      = 0xC0400000;
    MPU_InitStruct.Size             = MPU_REGION_SIZE_4MB;
    MPU_InitStruct.SubRegionDisable = 0x00;
    MPU_InitStruct.TypeExtField     = MPU_TEX_LEVEL1;            /* TEX=001,C=1,B=1 -> WBWA */
    MPU_InitStruct.AccessPermission = MPU_REGION_FULL_ACCESS;
    MPU_InitStruct.DisableExec      = MPU_INSTRUCTION_ACCESS_DISABLE;
    MPU_InitStruct.IsShareable      = MPU_ACCESS_NOT_SHAREABLE;
    MPU_InitStruct.IsCacheable      = MPU_ACCESS_CACHEABLE;
    MPU_InitStruct.IsBufferable     = MPU_ACCESS_BUFFERABLE;
    HAL_MPU_ConfigRegion(&MPU_InitStruct);

    /* Region 2: IPC sdilena pamet CM7<->CM4 (SRAM4 / domena D3, 0x38000000, 64 KB)
     * — Normal NON-CACHEABLE + SHAREABLE. Bez D-cache: zapisy CM7 uvidi CM4 (a
     * naopak) bez SCB_Clean/Invalidate -> zaklad pro seqlock IPC snapshot + cmd/resp
     * ringy. Linker sekce .ipc_shared @RAM_D3 (STM32H757BITX_FLASH.ld). Zatim jen
     * priprava regionu (IPC vrstva prijde pozdeji). ⚠️ Bez tohoto by SRAM4 bela
     * default kesovana -> IPC "skoro funguje" a pada nahodne. */
    MPU_InitStruct.Enable           = MPU_REGION_ENABLE;
    MPU_InitStruct.Number           = MPU_REGION_NUMBER2;
    MPU_InitStruct.BaseAddress      = 0x38000000;
    MPU_InitStruct.Size             = MPU_REGION_SIZE_64KB;
    MPU_InitStruct.SubRegionDisable = 0x00;
    MPU_InitStruct.TypeExtField     = MPU_TEX_LEVEL1;            /* TEX=001,C=0,B=0 -> Normal non-cacheable */
    MPU_InitStruct.AccessPermission = MPU_REGION_FULL_ACCESS;
    MPU_InitStruct.DisableExec      = MPU_INSTRUCTION_ACCESS_DISABLE;
    MPU_InitStruct.IsShareable      = MPU_ACCESS_SHAREABLE;
    MPU_InitStruct.IsCacheable      = MPU_ACCESS_NOT_CACHEABLE;
    MPU_InitStruct.IsBufferable     = MPU_ACCESS_NOT_BUFFERABLE;
    HAL_MPU_ConfigRegion(&MPU_InitStruct);

    /* ── Region 3: datova cache mereni v SDRAM (`sdram_log.c`), 8 MB @0xC1000000
     * Normal, WRITE-BACK WRITE-ALLOCATE (TEX=001, C=1, B=1) — stejne jako region 1.
     * ⚠️ PROC cacheable: log se cte SEKVENCNE a opakovane (Allan pres dlouha tau,
     * spektrogram, proklad). Bez MPU regionu by adresa spadla do DEFAULTNI mapy,
     * kde je 0xA0000000-0xDFFFFFFF **Device pamet** — tam neni cache-line prefetch
     * a sekvencni cteni je radove pomalejsi.
     * ⚠️ DUSLEDEK: az bude log plnit SPI přes DMA (protokol v2 / STATUS #62), musi
     * konzument pred ctenim invalidovat D-cache — DMA obchazi cache uplne stejne
     * jako DMA2D u framebufferu. Dokud plni CPU, je to koherentni samo od sebe.
     * ⚠️ Region MUSI byt mocnina 2 a prirozene zarovnany: 8 MB @0xC1000000 sedi.
     * ⚠️ Do 2026-09-10 tu tri krat stalo 16 MB, zatimco kod i linker mely 8 MB
     * (audit F-0009). Zdroj pravdy je `SDRAM_LOG` v STM32H757BITX_FLASH.ld. */
    /* 🔴 `Enable` se NESMI prebirat ze zbytku po oblasti 2 (audit F-0008): dnes to
     * vychazi, ale pri prehozeni poradi nebo vlozeni zakazane oblasti by se tahle
     * tise neaktivovala a `.measlog` by spadl do Device pameti — bez jakekoli hlasky. */
    MPU_InitStruct.Enable           = MPU_REGION_ENABLE;
    MPU_InitStruct.Number           = MPU_REGION_NUMBER3;
    MPU_InitStruct.BaseAddress      = 0xC1000000;
    MPU_InitStruct.Size             = MPU_REGION_SIZE_8MB;
    MPU_InitStruct.SubRegionDisable = 0x00;
    MPU_InitStruct.TypeExtField     = MPU_TEX_LEVEL1;
    MPU_InitStruct.AccessPermission = MPU_REGION_FULL_ACCESS;
    MPU_InitStruct.DisableExec      = MPU_INSTRUCTION_ACCESS_DISABLE;
    MPU_InitStruct.IsShareable      = MPU_ACCESS_NOT_SHAREABLE;
    MPU_InitStruct.IsCacheable      = MPU_ACCESS_CACHEABLE;
    MPU_InitStruct.IsBufferable     = MPU_ACCESS_BUFFERABLE;
    HAL_MPU_ConfigRegion(&MPU_InitStruct);

    /* Zapnout MPU s default mapou pro nechraneny privilegovany pristup */
    HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);
}

/**
  * @brief  Kontrola, ze napajeni a hodiny SKUTECNE sedly (audit F-0001).
  *
  * `SystemClock_Config()` vola `HAL_PWREx_ConfigSupply()` bez kontroly navratove
  * hodnoty, pritom ta funkce umi po ~1 s vratit chybu (timeout ACTVOSRDY nebo
  * SMPSEXTRDY). Bez kontroly kod tise pokracuje a nastavi VOS0 + 480 MHz nad
  * napajenim, ktere na to nemusi byt pripravene — coz se projevi jako "obcas
  * nenabehne" nebo nahodne HardFaulty, tedy nejhur hledatelna trida poruch.
  *
  * Zamerne se NEKONTROLUJE navratova hodnota, ale DOSAZENY STAV registru:
  *   - rekne pravdu i tehdy, kdyz HAL vratil HAL_OK a VOS0 presto nesedlo,
  *   - je to jen cteni, takze to nemuze rozbit bezici konfiguraci,
  *   - a hlavne to zije v USER CODE, takze to PREZIJE regeneraci z CubeMX
  *     (`SystemClock_Config` zadny USER CODE blok nema, uprava v ni by se
  *     pri prvnim "Generate Code" ztratila).
  *
  * ⚠️ Nic to neopravuje ani nezastavuje — pri nesouladu jen zaznamena bitmasku
  * pro UART `status` a vypise radek do boot logu. Reset by tu byl spatne:
  * pri trvale vade napajeni by z toho byla smycka.
  */
static void pwrclk_check(void)
{
  uint8_t bad = 0u;

  /* 1) Konfigurace napajeni v PWR_CR3 (SMPS 1,8 V napaji externi obvody + LDO,
   *    LDO napaji Vcore). VOS0 je pripustne JEN kdyz Vcore jede z LDO. */
  if ((PWR->CR3 & PWR_SUPPLY_CONFIG_MASK) != PWR_SMPS_1V8_SUPPLIES_EXT_AND_LDO)
    bad |= PWRCLK_BAD_SUPPLY;
  /* 2) Prave na tento priznak ceka `HAL_PWREx_ConfigSupply` a prave jeho timeout
   *    je ta zahozena chyba. */
  if ((PWR->CR3 & PWR_CR3_SMPSEXTRDY) == 0u)   bad |= PWRCLK_BAD_SMPSEXT;
  if ((PWR->CSR1 & PWR_CSR1_ACTVOSRDY) == 0u)  bad |= PWRCLK_BAD_ACTVOS;

  /* 3) VOS0 se na H74x/75x nedela zapisem "0" do VOS, ale kombinaci
   *    VOS = scale 1 + SYSCFG_PWRCR.ODEN (viz makro __HAL_PWR_VOLTAGESCALING_CONFIG).
   *    Kontroluji se proto oba kusy + VOSRDY. Bez ODEN by cip bezel 480 MHz na
   *    VOS1, tedy mimo spec, a nic by to neohlasilo. */
  if (((PWR->D3CR & PWR_D3CR_VOS) != PWR_REGULATOR_VOLTAGE_SCALE1) ||
      ((SYSCFG->PWRCR & SYSCFG_PWRCR_ODEN) == 0u) ||
      ((PWR->D3CR & PWR_D3CR_VOSRDY) == 0u))
    bad |= PWRCLK_BAD_VOS0;

  /* 4) Skutecne frekvence dopoctene z RCC registru (ne z komentaru). */
  g_pwrclk_sysclk_hz = HAL_RCC_GetSysClockFreq();
  g_pwrclk_hclk_hz   = HAL_RCC_GetHCLKFreq();
  if (g_pwrclk_sysclk_hz != 480000000u) bad |= PWRCLK_BAD_SYSCLK;
  if (g_pwrclk_hclk_hz   != 240000000u) bad |= PWRCLK_BAD_HCLK;

  /* 5) Flash: latence musi byt 4 WS pro VOS0 @ AXI 240 MHz.
   *    WRHIGHFREQ se jen ODECITA — nikde se neprogramuje (audit F-0006) a
   *    nez se to zmeni, musi se vedet, jaka hodnota tam po resetu vlastne je.
   *    Slepy zapis do FLASH_ACR na bezicim cipu, ze ktereho se vykonava kod,
   *    by byl horsi nez dnesni stav. */
  if ((FLASH->ACR & FLASH_ACR_LATENCY) != FLASH_LATENCY_4) bad |= PWRCLK_BAD_LATENCY;
  g_pwrclk_wrhighfreq = (uint8_t)((FLASH->ACR & FLASH_ACR_WRHIGHFREQ) >> FLASH_ACR_WRHIGHFREQ_Pos);

  g_pwrclk_bad = bad;

  /* Bez `%f` (nano.specs) — MHz jako cele cislo. */
  printf("[PWR/CLK] SYSCLK %lu MHz, HCLK %lu MHz, VOS0 %s, WRHIGHFREQ=%u -> %s\n",
         (unsigned long)(g_pwrclk_sysclk_hz / 1000000u),
         (unsigned long)(g_pwrclk_hclk_hz / 1000000u),
         (bad & PWRCLK_BAD_VOS0) ? "NE" : "ano",
         (unsigned)g_pwrclk_wrhighfreq,
         bad ? "NESOULAD" : "OK");
  if (bad)
    printf("[PWR/CLK] bitmaska 0x%02X (bit0 napajeni, 1 SMPSEXT, 2 ACTVOS, "
           "3 VOS0, 4 SYSCLK, 5 HCLK, 6 latence)\n", (unsigned)bad);
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */
  /* USER CODE END 1 */
/* USER CODE BEGIN Boot_Mode_Sequence_0 */
  int32_t timeout;
  /* MPU MUSI byt nakonfigurovan PRED enable D-Cache.
   * Voláme zde misto v USER CODE BEGIN MPU_Configuration, protože
   * tamten region existuje pouze kdyz MPU je povoleno v IOC.
   * V IOC mame CORTEX_M7.MPU_Control=__NULL (vypnuto), takze region
   * po regeneraci CubeMX zmizi a volani by se ztratilo.
   * Boot_Mode_Sequence_0 region je naopak generovan vzdycky. */
  MPU_Config();
/* USER CODE END Boot_Mode_Sequence_0 */

  /* Enable the CPU Cache */

  /* Enable I-Cache---------------------------------------------------------*/
  SCB_EnableICache();

  /* Enable D-Cache---------------------------------------------------------*/
  SCB_EnableDCache();

/* USER CODE BEGIN Boot_Mode_Sequence_1 */
  /* Wait until CPU2 boots and enters in stop mode or timeout.
   * ⚠️ NEspadnout do Error_Handler pri timeoutu! Displej + veskera logika bezi
   * na CM7; CM4 dnes jen blika LED. Kdyz CM4 nenabehne (prazdna/vadna bank2 nebo
   * BCM4=0 v option bytes), D2CKRDY se nikdy nenastavi -> puvodni Error_Handler
   * = tichy zasek PRED init displeje = CERNA obrazovka. Misto toho pokracujeme
   * degradovane a priznak g_cm4_absent zviditelnime (UART boot log + Health + SYS
   * pill amber). Behem tohoto boot fragmentu jeste nebezi HAL/UART, jen RAM zapis. */
  timeout = 0xFFFF;
  while((__HAL_RCC_GET_FLAG(RCC_FLAG_D2CKRDY) != RESET) && (timeout-- > 0));
  if ( timeout < 0 )
  {
    g_cm4_absent = 1;
  }
/* USER CODE END Boot_Mode_Sequence_1 */
  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */
  setvbuf(stdout, NULL, _IONBF, 0);
  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* Configure the peripherals common clocks */
  PeriphCommonClock_Config();
/* USER CODE BEGIN Boot_Mode_Sequence_2 */
/* When system initialization is finished, Cortex-M7 will release Cortex-M4 by means of
HSEM notification */
/*HW semaphore Clock enable*/
__HAL_RCC_HSEM_CLK_ENABLE();
/*Take HSEM */
HAL_HSEM_FastTake(HSEM_ID_0);
/*Release HSEM in order to notify the CPU2(CM4)*/
HAL_HSEM_Release(HSEM_ID_0,0);
/* wait until CPU2 wakes up from stop mode.
 * ⚠️ Stejny duvod jako Boot_Mode_Sequence_1: kdyz CM4 vubec nenabehl, ani se
 * neprobudi z HSEM -> timeout. Pokracuj degradovane misto tiche tmy. */
timeout = 0xFFFF;
while((__HAL_RCC_GET_FLAG(RCC_FLAG_D2CKRDY) == RESET) && (timeout-- > 0));
if ( timeout < 0 )
{
g_cm4_absent = 1;
}
/* USER CODE END Boot_Mode_Sequence_2 */

  /* USER CODE BEGIN SysInit */
  /* 🔴 KOMPENZACNI CELA I/O — chybejici bod checklistu A (doplneno 2026-09-09).
   *
   * PROC: cela dorovnava budici silu (slew rate) rychlych I/O proti rozptylu
   * VDD, procesu a TEPLOTY. Vsechny piny FMC jsou na `GPIO_SPEED_FREQ_VERY_HIGH`
   * a jedou 100 MHz (do v1.5.20 50 MHz) ven z pouzdra do SDRAM — presne trida, pro kterou ST celu
   * predepisuje. Bez ni jsou hrany nekompenzovane a data se vzorkuji na hrane
   * okna, coz sedi na namerenych 3 338 207 chybnych bitu na EXTERNI sbernici
   * pri 100% zdravych internich pametech.
   *
   * ⚠️ MUSI BYT PRED `MX_FMC_Init()` (o par radku niz) — jinak by inicializacni
   * sekvence SDRAM probehla jeste nekompenzovanymi piny. Tohle je jediny duvod,
   * proc se sahá na casovani bootu pred bring-upem displeje (viz mechanicke
   * pravidlo 4c v CLAUDE.md); cekani je ohranicene a v radu mikrosekund.
   *
   * ⚠️ Cela potrebuje bezici CSI. Ten se zapina PRIMYM zapisem do `RCC->CR`,
   * NE pres `HAL_RCC_OscConfig()` — ten by prekonfiguroval i PLL, ktere uz bezi.
   * ⚠️ Obe cekaci smycky maji strop (L-0004): pri neuspechu se jen zaznamena
   * priznak pro `status`, nic se nezastavuje. Cela je zlepseni, ne podminka behu. */
  {
    uint32_t guard = 100000u;
    RCC->CR |= RCC_CR_CSION;
    while (((RCC->CR & RCC_CR_CSIRDY) == 0u) && (--guard != 0u)) { }
    g_csi_ready = (guard != 0u) ? 1u : 0u;

    __HAL_RCC_SYSCFG_CLK_ENABLE();          /* idempotentni (uz zapnul HAL_MspInit) */
    HAL_EnableCompensationCell();
    guard = 100000u;
    while (((SYSCFG->CCCSR & SYSCFG_CCCSR_READY) == 0u) && (--guard != 0u)) { }
    g_iocomp_ready = (guard != 0u) ? 1u : 0u;
  }
  /* STATUS #383: PH1 = /RESET pameti W25Q512JV (sit QUADSPI_BK1_RESET na soucasne desce i rev. 2.1). V `.ioc` je
   * PinAttribute=Free, takze ho CubeMX negeneruje a pin po resetu MCU plave jako analogovy vstup; pamet dnes funguje
   * jen diky (nepotvrzenemu) vnitrnimu pull-upu. Drzet v log. 1 PRED `MX_QUADSPI_Init`, bez pulzu (reset pameti dela
   * `w25q_init` softwarove 66h/99h). PH1 je OSC_OUT, volny diky HSE bypass (`main.c` SystemClock_Config).
   * ⚠️ ODR nejdriv na 1, teprve pak rezim vystupu (HAL_GPIO_Init na ODR nesaha, L-0012) -> zadny kratky pulz do 0.
   * GPIOH neinicializuje CM4 (zavod jader o MODER jako u GPIOG tu nehrozi). */
  {
    GPIO_InitTypeDef gi = {0};
    __HAL_RCC_GPIOH_CLK_ENABLE();
    HAL_GPIO_WritePin(GPIOH, GPIO_PIN_1, GPIO_PIN_SET);
    gi.Pin = GPIO_PIN_1;
    gi.Mode = GPIO_MODE_OUTPUT_PP;
    gi.Pull = GPIO_NOPULL;
    gi.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOH, &gi);
  }
#if HW_REV_STM >= 21
  /* STATUS #387, rev. 2.1: USB-C. PI3 = EN spinace VBUS U13 (TPS2065C, aktivni v log. 1) -> hned v log. 0, aby do
   * konektoru neslo 5 V, dokud o tom nerozhodne logika FUSB302 (R67 100k k zemi drzi EN v 0 i pred touto chvili).
   * PI8 = /FLT spinace (open drain, pull-up R68 47k) -> vstup bez pull-upu. PI0 = INT_N radice FUSB302 U11 (open drain,
   * na desce bez pull-upu) -> vstup s vnitrnim pull-upem. Stejne poradi jako PH1: ODR nejdriv, pak rezim (L-0012).
   * GPIOI neinicializuje CM4. */
  {
    GPIO_InitTypeDef gi = {0};
    __HAL_RCC_GPIOI_CLK_ENABLE();
    HAL_GPIO_WritePin(GPIOI, GPIO_PIN_3, GPIO_PIN_RESET);
    gi.Pin = GPIO_PIN_3;
    gi.Mode = GPIO_MODE_OUTPUT_PP;
    gi.Pull = GPIO_NOPULL;
    gi.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOI, &gi);
    gi.Pin = GPIO_PIN_8;
    gi.Mode = GPIO_MODE_INPUT;
    HAL_GPIO_Init(GPIOI, &gi);
    gi.Pin = GPIO_PIN_0;
    gi.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOI, &gi);
  }
#endif
  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_FMC_Init();
  MX_SPI2_Init();
  MX_I2C4_Init();
  MX_DSIHOST_DSI_Init();
  MX_LTDC_Init();
  MX_USART1_UART_Init();
  MX_RTC_Init();
  MX_ADC3_Init();
  MX_QUADSPI_Init();
  MX_SDMMC1_SD_Init();
  MX_FATFS_Init();
  MX_TIM1_Init();
  /* USER CODE BEGIN 2 */
  /* DTCM_APP (`dtcm.h`): startup nuluje jen .bss, sekce .dtcm_bss ma po resetu nahodny/stary obsah -> nulovat pred prvnim
   * pouzitim (statistika Allan/trend). ~20 kB = desitky us, boot se tim nezdrzi. */
  { extern uint8_t _sdtcm_bss[], _edtcm_bss[];
    memset(_sdtcm_bss, 0, (size_t)(_edtcm_bss - _sdtcm_bss)); }
  /* SRAM1 (`sram1.h`, U27): sekce .sram1_bss (s_inl, sbuf) je NOLOAD, startup ji nenuluje. D2 SRAM1 ma vlastni hodiny, ktere CubeMX
   * pro CM7 nezapina (bez nich by region cetl same nuly) -> zapnout VARIANTU C1 (tak jako membench) a az pak nulovat.
   * ~80 kB = desitky us, nic pred bring-upem displeje to nezdrzi. */
  { extern uint8_t _ssram1_bss[], _esram1_bss[];
    __HAL_RCC_C1_D2SRAM1_CLK_ENABLE();
    (void)RCC_C1->AHB2ENR;                      /* zpozdeni po zapnuti hodin (jako ostatni enable makra) */
    __DSB();
    memset(_ssram1_bss, 0, (size_t)(_esram1_bss - _ssram1_bss)); }
  /* 🔑 CSS (Clock Security System): pri vypadku krystalu HSE vyvola NMI.
   * ⚠️ PROC to u tohohle pristroje neni kosmetika: cela casova zakladna stoji
   * na HSE 25 MHz. Bez CSS by se pri jeho ztrate mlcky prepnulo na HSI a
   * pristroj by MERIL DAL proti spatne referenci — nejtissi mozna porucha
   * u kmitoctoveho normalu. S CSS to skonci v `NMI_Handler`, ktery od
   * 2026-09-08 zapise crash black-box (kind 7) a resetuje, takze `status`
   * po restartu rekne, co se stalo.
   * ⚠️ Zapinat AZ po `SystemClock_Config()` — driv neni HSE jeste rozbehnuta. */
  /* 🔴 ZAPNUTI CSS ZDE ZPUSOBILO RESET SMYCKU (2026-09-08) — nezapinat.
   * Zmereno sondou: `s_step` cykloval 0->1, `g_uptime_s` zustal 0 a `BKP3R`
   * byl trvale 0. Sedelo to na poradi: `MX_RTC_Init()` (o 15 radku vys) crash
   * black-box precte a SMAZE, hned nato se zapnul CSS, ten okamzite vyhodnotil
   * vypadek, NMI zapsalo magic a resetovalo — a dokola.
   * ⚠️ Podstatne: `RCC_CR` ukazuje **HSEBYP=1**, tedy HSE bezi z VNEJSICH
   * hodin, ne z krystalu. Na teto desce CSS na takovy zdroj reaguje hned.
   * ⚠️ A hlavne byla spatne i MOJE REAKCE: u kmitoctoveho normalu je reset pri
   * ztrate casove zakladny nespravny — kdyz stav trva, vyrobi presne tuhle
   * smycku. Spravne je bezet dal (HW se sam prepne na HSI) a NAHLAS to hlasit,
   * viz `NMI_Handler`. Zapnout se da vedome pres UART `css on`. */
  /* HAL_RCC_EnableCSS();  <- viz vyse */

  /* Pricina resetu (24/7 diagnostika): zachyt RCC->RSR a smaz flagy (RMVF),
   * aby pristi boot videl cerstvou pricinu. IWDG1RSTF = watchdog zasahl (system
   * v behu zatuhl a auto-zotavil se) -> Health okno to ukaze cervene. */
  g_reset_rsr = RCC->RSR;
  RCC->RSR |= RCC_RSR_RMVF;
  {
    const char *rc; uint8_t bad = 0;
    if      (g_reset_rsr & RCC_RSR_IWDG1RSTF) { rc = "WATCHDOG!"; bad = 1; }
    else if (g_reset_rsr & RCC_RSR_WWDG1RSTF) { rc = "WWDG!";     bad = 1; }
    else if (g_reset_rsr & RCC_RSR_SFT1RSTF)    rc = "SW reset";
    else if (g_reset_rsr & RCC_RSR_PORRSTF)     rc = "power-on";
    else if (g_reset_rsr & RCC_RSR_BORRSTF)     rc = "brownout";
    else if (g_reset_rsr & RCC_RSR_PINRSTF)     rc = "NRST pin";
    else                                        rc = "---";
    strncpy((char *)g_reset_text, rc, sizeof(g_reset_text) - 1);
    g_reset_text[sizeof(g_reset_text) - 1] = '\0';
    g_reset_bad = bad;
    printf("[RESET] pricina: %s%s\n", rc,
           bad ? " (system zatuhl a byl auto-resetovan!)" : "");
  }

  /* CM4 (D2) boot handshake vyhodnoceny v Boot_Mode_Sequence_1/2 (pred UART).
   * Kdyz nenabehl, jedeme dal (displej je na CM7) — jen o tom nahlas rekni:
   * typicky priznak = naflashovana jen bank1, nebo BCM4=0 v option bytes. */
  if (g_cm4_absent)
    printf("[BOOT] CM4 (D2) nenabehl -> degradovany rezim. Zkontroluj: "
           "naflashovana bank2 @0x08100000 + option byte BCM4=1.\n");

  /* ⚠️ Vycisti framebuffery na CERNO hned na zacatku: SDRAM (FMC, 0xC0000000)
   * NENI resetem nulovana -> po soft resetu (napr. Menu->Restart) drzi POSLEDNI
   * snimek pred restartem (klidne trend/jine okno) a LTDC ho zacne skenovat drive,
   * nez ho UiTask prekresli -> vypadalo, ze system "nabootuje do trendu". Cerne FB
   * = cisty start. FB0/1/2 = 3x 1 MB stride od 0xC0000000. */
  memset((void *)0xC0000000u, 0, 3u * 0x100000u);

  /* ⚠️ ADC reference VREFBUF: VREF+ (pin 43) NENI na desce spojen s VDDA (zamerne —
   * kvuli sumu ze SMPS), budi se vnitrnim bufferem. Bez reference VREF+ visi (~0,5 V)
   * a ADC3 interni kanaly railuji na 0xFFFF. SCALE0 = VREF_OUT1 ~2,5 V (zmereno 2,51 V),
   * HIZ=0 -> buffer skutecne zene pin VREF+. Vyzaduje >=1uF na VREF+ (na desce dodano).
   * ⚠️🔑 KLICOVE: VREFBUF ma VLASTNI clock `RCC_APB4ENR.VREFEN` (NE pres SYSCFG!) —
   * bez `__HAL_RCC_VREF_CLK_ENABLE()` je cely VREFBUF->CSR MRTVY (zapisy ignorovany,
   * cteni vraci 0, ENVR nedrzi). Tohle byla nejskrytejsi pricina railovani.
   * Neni fatal: kdyby buffer nenabehl, ADC railuje, ale zbytek (displej/FPGA) pojede;
   * stav pres `adcraw` (VREFBUF CSR=0x09 = ENVR+VRR). SensorsTask meri skutecne VREF+
   * z VREFINT (self-measuring) -> presna hodnota SCALE0 nemusi sedet, dopocita se. */
  __HAL_RCC_VREF_CLK_ENABLE();
  HAL_SYSCFG_VREFBUF_VoltageScalingConfig(SYSCFG_VREFBUF_VOLTAGE_SCALE0);
  HAL_SYSCFG_VREFBUF_HighImpedanceConfig(SYSCFG_VREFBUF_HIGH_IMPEDANCE_DISABLE);
  /* STATUS #384: kdyz VRR nenabehne (rev. 2.1: VDDA zapina U12 az po PG z +3V3, muze nabehnout pozde), zapnuti
   * opakuje SensorsTask (`vrefbuf_service`, freertos_task_sensors.c) a stav hlasi `status` -> radek `VREFBUF:`. */
  if (HAL_SYSCFG_EnableVREFBUF() != HAL_OK) {
    printf("[WARN] VREFBUF nenabehl (VRR timeout) - ADC reference plovouci, SensorsTask zkusi znovu\n");
  } else {
    g_vrefbuf_boot_ok = 1u;
  }

  /* I2C1 (FPGA deska: TMP117 0x49/0x4A, ADS1115 0x48, Si5356A 0x70/0x71) */
  MX_I2C1_Init();

  /* Si5356A clock generator: aplikovat CBPro register map (100 MHz + faze).
   * Pred schedulerem -> bez mutexu (zadna I2C1 konkurence). */
  si5356_init(&hi2c1);

  /* Beeper na PH9 (800 Hz pres TIM7). Vysledek se NEIGNORUJE, ale ani neshazuje
   * pristroj — nemy pipak je vada diagnostiky, ne mereni; stav hlasi `status`
   * pres `beeper_ready()` (audit F-0111). */
  (void)beeper_init();

  /* DMA2D (Chrom-ART) si inicializuje primitives HAL (prim_stm32_init)
   * pri prvnim renderu obrazovky. */

  /* === Inicializace Waveshare 43H-800480-IPS displeje === */
  printf("\n=== Display init start ===\n");

  /* 1) ATTINY MCU 0x45 potrebuje cas po power-on.
   * 🔴 RETRY, ne jeden pokus (2026-09-01): ATTINY je bit-bang I2C slave a po
   * STUDENEM startu nabiha vlastnim tempem. Jeden probe po 100 ms je hraniční —
   * kdyz neACKne, cely bring-up se preskoci (`goto display_skip`) a pristroj
   * bezi DAL s CERNYM displejem, zatimco dotyk, UART i mereni funguji.
   * Presne tak se porucha projevila. 10 pokusu po 100 ms = az ~1 s;
   * `watchdog_init()` bezi az za timhle blokem, takze IWDG to neohrozi. */
  HAL_Delay(100);

  /* 2) Probe MCU a precist FW ID */
  {
    int probe_ok = 0;
    for (int i = 0; i < 10 && !probe_ok; i++) {
        probe_ok = ws_panel_probe(&hi2c4) ? 1 : 0;
        if (!probe_ok) HAL_Delay(100);
    }
    if (!probe_ok) {
        printf("[ERR] Panel probe selhal (10 pokusu) - pokracuji bez displeje\n");
        g_display_init_step = BOOTLED_STEP_PANEL_PROBE;
        bootled_blink_once(BOOTLED_STEP_PANEL_PROBE);
        goto display_skip;
    }
  }

  /* 3) Power-on sekvence: napajeni LCD, uvolnit reset bridge, backlight enable */
  if (!ws_panel_power_on(&hi2c4)) {
      printf("[ERR] Panel power-on selhal\n");
      g_display_init_step = BOOTLED_STEP_PANEL_POWERON;
      bootled_blink_once(BOOTLED_STEP_PANEL_POWERON);
      goto display_skip;
  }

  /* 4) Spustit DSI signal - bridge ho potrebuje pred inicializaci */
  if (HAL_DSI_Start(&hdsi) != HAL_OK) {
      printf("[ERR] HAL_DSI_Start selhal\n");
      g_display_init_step = BOOTLED_STEP_DSI_START;
      bootled_blink_once(BOOTLED_STEP_DSI_START);
      goto display_skip;
  }
  HAL_Delay(50);

  /* 5) Inicializovat TC358762 bridge pres DSI generic write */
  if (!tc358762_init(&hdsi)) {
      printf("[ERR] TC358762 init selhal\n");
      g_display_init_step = BOOTLED_STEP_TC358762;
      bootled_blink_once(BOOTLED_STEP_TC358762);
      goto display_skip;
  }

  /* 6) Reload LTDC layer - aby zacal tlacit pixely z framebufferu */
  HAL_LTDC_Reload(&hltdc, LTDC_RELOAD_IMMEDIATE);

  /* 7) Zapnout podsviceni na ulozeny jas (g_brightness z BKP, jinak default 200) */
  ws_panel_set_backlight(&hi2c4, g_brightness);

  printf("=== Display init dokoncen ===\n");

  /* 8) Probe touch controlleru (po panel power-on, kdy uz neni v resetu).
   * I2C4 se prepina na 75 kHz — FT5x06 je skutecna I2C periferie, ne
   * bit-bang jako ATTINY (viz i2c4_speed_select v i2c.c).
   * ⚠️ Klidova mezera PRED prepnutim rychlosti — stejny duvod jako
   * `s_bl_settle` v `freertos_task_ui.c` (150 ms po zapisu jasu, nez
   * na sbernici pusti dalsiho mastera). Tady zadna mezera nebyla (2026-09-13
   * podezreni na "po power-cyklu nejde dotyk"); i kdyz `i2c4_speed_select`
   * uz nedela DeInit/Init (viz i2c.c), mezera zustava jako levna pojistka —
   * scheduler jeste nebezi, takze mutex neni potreba. */
  HAL_Delay(150);
  printf("=== Touch init start ===\n");
  i2c4_speed_select(I2C4_TIMING_TOUCH_75KHZ);
  if (!ft5x06_probe(&hi2c4)) {
      printf("ft5x06: probe FAILED - touch nebude k dispozici\n");
  } else {
      printf("=== Touch init dokoncen ===\n");
  }
display_skip:
  ;
  /* Napajeni + hodiny: overit DOSAZENY stav (audit F-0001).
   * 🔴 ZAMERNE AZ ZA BRING-UPEM DISPLEJE (presunuto 2026-09-09). Puvodne to bylo
   * hned za vypisem priciny resetu, tedy PRED bring-upem — a to je presne misto,
   * kde se na teto desce nesmi bezduvodne menit casovani: studeny start ma
   * pomalu nabihajici ATTINY (probe ma proto 10 pokusu po 100 ms) a zavod obou
   * jader o sdilena GPIO (STATUS #219/#208). Kontrola je jen cteni registru a
   * dva printf, takze na jejim vysledku poradi nic nemeni — zato tim prestava
   * byt podezrela z ovlivneni bootu displeje.
   * ⚠️ Porad je PRED schedulerem, takze `status` ma hodnoty od prvniho dotazu. */
  pwrclk_check();

  /* IWDG1 watchdog (~4 s) — az tesne pred schedulerem (min. hlidany cas pred
   * prvnim refreshem z defaultTasku; startup grace pokryje rozjezd tasku). */
  watchdog_init();
  /* USER CODE END 2 */

  /* Init scheduler */
  osKernelInitialize();  /* Call init function for freertos objects (in cmsis_os2.c) */
  MX_FREERTOS_Init();

  /* Start scheduler */
  osKernelStart();

  /* We should never get here as control is now taken by the scheduler */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {

    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Supply configuration update enable
  */
  HAL_PWREx_ConfigSupply(PWR_SMPS_1V8_SUPPLIES_EXT_AND_LDO);

  /** Configure the main internal regulator output voltage
  */
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE0);

  while(!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) {}

  /** Configure LSE Drive Capability
  */
  HAL_PWR_EnableBkUpAccess();
  __HAL_RCC_LSEDRIVE_CONFIG(RCC_LSEDRIVE_MEDIUMLOW);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI48|RCC_OSCILLATORTYPE_HSE
                              |RCC_OSCILLATORTYPE_LSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_BYPASS;
  RCC_OscInitStruct.LSEState = RCC_LSE_ON;
  RCC_OscInitStruct.HSI48State = RCC_HSI48_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 5;
  RCC_OscInitStruct.PLL.PLLN = 192;
  RCC_OscInitStruct.PLL.PLLP = 2;
  RCC_OscInitStruct.PLL.PLLQ = 15;
  RCC_OscInitStruct.PLL.PLLR = 2;
  RCC_OscInitStruct.PLL.PLLRGE = RCC_PLL1VCIRANGE_2;
  RCC_OscInitStruct.PLL.PLLVCOSEL = RCC_PLL1VCOWIDE;
  RCC_OscInitStruct.PLL.PLLFRACN = 0;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2
                              |RCC_CLOCKTYPE_D3PCLK1|RCC_CLOCKTYPE_D1PCLK1;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.SYSCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB3CLKDivider = RCC_APB3_DIV2;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_APB1_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_APB2_DIV2;
  RCC_ClkInitStruct.APB4CLKDivider = RCC_APB4_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_4) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief Peripherals Common Clock Configuration
  * @retval None
  */
void PeriphCommonClock_Config(void)
{
  RCC_PeriphCLKInitTypeDef PeriphClkInitStruct = {0};

  /** Initializes the peripherals clock
  */
  PeriphClkInitStruct.PeriphClockSelection = RCC_PERIPHCLK_FMC|RCC_PERIPHCLK_ADC
                              |RCC_PERIPHCLK_SPI2|RCC_PERIPHCLK_LTDC;
  PeriphClkInitStruct.PLL2.PLL2M = 5;
  PeriphClkInitStruct.PLL2.PLL2N = 40;
  PeriphClkInitStruct.PLL2.PLL2P = 1;
  PeriphClkInitStruct.PLL2.PLL2Q = 1;
  PeriphClkInitStruct.PLL2.PLL2R = 1;
  PeriphClkInitStruct.PLL2.PLL2RGE = RCC_PLL2VCIRANGE_2;
  PeriphClkInitStruct.PLL2.PLL2VCOSEL = RCC_PLL2VCOWIDE;
  PeriphClkInitStruct.PLL2.PLL2FRACN = 0;
  PeriphClkInitStruct.PLL3.PLL3M = 5;
  PeriphClkInitStruct.PLL3.PLL3N = 35;
  PeriphClkInitStruct.PLL3.PLL3P = 2;
  PeriphClkInitStruct.PLL3.PLL3Q = 2;
  PeriphClkInitStruct.PLL3.PLL3R = 7;
  PeriphClkInitStruct.PLL3.PLL3RGE = RCC_PLL3VCIRANGE_2;
  PeriphClkInitStruct.PLL3.PLL3VCOSEL = RCC_PLL3VCOMEDIUM;
  PeriphClkInitStruct.PLL3.PLL3FRACN = 0;
  PeriphClkInitStruct.FmcClockSelection = RCC_FMCCLKSOURCE_PLL2;
  PeriphClkInitStruct.Spi123ClockSelection = RCC_SPI123CLKSOURCE_PLL2;
  PeriphClkInitStruct.AdcClockSelection = RCC_ADCCLKSOURCE_PLL3;
  if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInitStruct) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */
/* Pozn.: SPI2 nyni slouzi pro FPGA citac kmitoctu (viz fpga_freq.c).
 * Puvodni ShiftRegister_SendByte (74HC595) byl odstranen - kolidoval s PB12,
 * ktere je nyni CS k FPGA. */

/**
  * Přesměrování standardního výstupu (printf) na UART
  */
extern osMutexId_t uartTxMutexHandle;

/* Vystup jednoho bloku konzole: USB CDC (neblokujici, ring) nebo USART1 (blokujici).
 * Prepina USE_USB_CDC_CONSOLE (usb_console.h) — vychozi 0 = USART1 jako dosud. */
static HAL_StatusTypeDef console_send(uint8_t *buf, uint16_t n)
{
  netsvc_con_tee(buf, n);   /* kopie vystupu pro klienta telnetu (jen kdyz je relace prihlasena); neblokuje USB cestu */
#if USE_USB_CDC_CONSOLE
  usb_console_tx(buf, n);
  return HAL_OK;
#else
  return HAL_UART_Transmit(&huart1, buf, n, 100);
#endif
}

int _write(int file, char *ptr, int len)
{
  /* \n -> \r\n expanze: kazda zprava zacne na novem radku od kraje (jinak LF
   * bez CR dela "schodiste"). Timeout 100ms; mutex serializuje soubezne printf
   * (jen za behu scheduleru - pred startem je jednovlaknove). */
  uint8_t buf[160];
  int n = 0;
  HAL_StatusTypeDef status = HAL_OK;
  uint8_t locked = (uartTxMutexHandle != NULL) && (osKernelGetState() == osKernelRunning);

  if (locked) osMutexAcquire(uartTxMutexHandle, osWaitForever);
  for (int i = 0; i < len; i++) {
    if (ptr[i] == '\n' && (n == 0 || buf[n - 1] != '\r')) {
      buf[n++] = '\r';
    }
    buf[n++] = (uint8_t)ptr[i];
    if (n >= (int)sizeof(buf) - 1) {                 /* prubezny flush */
      if (console_send(buf, (uint16_t)n) != HAL_OK) { status = HAL_ERROR; break; }
      n = 0;
    }
  }
  if (status == HAL_OK && n > 0) status = console_send(buf, (uint16_t)n);
  if (locked) osMutexRelease(uartTxMutexHandle);

  /* Vrátí počet vstupních znaku, nebo -1 při chybě */
  return (status == HAL_OK) ? len : -1;
}

/* USER CODE END 4 */

/**
  * @brief  Period elapsed callback in non blocking mode
  * @note   This function is called  when TIM6 interrupt took place, inside
  * HAL_TIM_IRQHandler(). It makes a direct call to HAL_IncTick() to increment
  * a global variable "uwTick" used as application time base.
  * @param  htim : TIM handle
  * @retval None
  */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  /* USER CODE BEGIN Callback 0 */

  /* USER CODE END Callback 0 */
  if (htim->Instance == TIM6)
  {
    HAL_IncTick();
  }
  /* USER CODE BEGIN Callback 1 */
  else if (htim->Instance == TIM7)
  {
    beeper_isr_toggle();   /* 1600 Hz -> 800 Hz na PH9 */
  }
  /* USER CODE END Callback 1 */
}

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  /* 🔴 Bez tohohle zapisu je runtime HAL chyba po IWDG resetu k NEROZEZNANI od
   * obycejneho watchdogu (`bootled_fail` blika, ale v krabicce to nikdo nevidi
   * a `status` o tom nevi nic). Kind 5 + cislo kroku -> `status` rekne
   * `hal_err@krok N`. Poradi: data prvni, magic naposled. */
  /* 🔴 Bez tohohle zapisu je runtime HAL chyba po IWDG resetu k NEROZEZNANI od
   * obycejneho watchdogu. Kind 5 + cislo kroku -> `status` rekne `hal_err@krok N`.
   * ⚠️ `bootled_step` pokryva jen BRING-UP; runtime volani z HAL driveru by
   * ukazalo posledni bootovni krok, coz mate. Proto se do DR5 uklada i
   * NAVRATOVA ADRESA volajiciho — `addr2line` z ni rekne, KDO Error_Handler
   * zavolal (38 volajicich v CM7). */
  /* ── POLITIKA PRI VYPADKU OSCILATORU: „zustat mrtvy, ale ROZLISITELNE" ──────
   * (rozhodnuto uzivatelem 2026-09-19; nalezy F-0007 + F-0108, varianta (a).)
   * U kmitoctoveho normalu je beh proti spatne casove zaklade HORSI nez neběh,
   * takze odmitnout start je spravne. Co spravne NEBYLO: ta smrt byla
   * NEROZLISITELNA a navic UPLNE TICHA.
   *   - `SystemClock_Config()` je generovany kod BEZ `USER CODE` bloku, takze
   *     tam `bootled_step()` pridat nejde (pravidlo 6 + L-0009). `s_step` proto
   *     zustal 0 a `blink_pattern(0)` neudela NIC — zadne bliknuti, zadne
   *     pipnuti. Deska byla temna a nema.
   *   - HSE i LSE se konfiguruji v JEDNOM `HAL_RCC_OscConfig()`, takze navratova
   *     adresa v black-boxu je pro oba stejna a nerozlisi je.
   * Resi se to TADY, tedy v `USER CODE`: stav oscilatoru se ODVODI z registru
   * (dosazeny stav, ne navratova hodnota na miste) — presne vzor L-0009.
   * ⚠️ Cist RCC se musi JAKO PRVNI, driv nez cokoli jineho stav zmeni.
   * ⚠️ Pri selhani HSE bezi CPU dal na HSI (default po resetu), takze se tenhle
   *    kod SKUTECNE provede; jen `SystemCoreClock` je jiny, tedy delky bliknuti
   *    a vyska tonu budou mimo — vzor zustava citelny (uz to tak plati pro kazde
   *    selhani pred `SystemClock_Config`). */
  const uint32_t eh_rcc_cr   = RCC->CR;
  const uint32_t eh_rcc_bdcr = RCC->BDCR;
  if (bootled_step_get() == 0u) {
    uint8_t osc_step = BOOTLED_STEP_EARLY;
    if (!(eh_rcc_cr & RCC_CR_HSERDY))         osc_step = BOOTLED_STEP_HSE;
    else if (!(eh_rcc_bdcr & RCC_BDCR_LSERDY)) osc_step = BOOTLED_STEP_LSE;
    bootled_step(osc_step);   /* aby vzor NEBYL nulovy = aby vubec byl videt */
  }

  PWR->CR1 |= PWR_CR1_DBP;
  /* Stav oscilatoru do black-boxu (BKP12 je volny; 3..5 crash, 7..9 HardFault,
   * 10 priznak "uz jsem zkusil reset", 11 pocitadlo CSS). Cte to `rtc.c` a
   * `status` z toho misto `hal_err@krok 15` rekne `hal_err@HSE`. */
  RTC->BKP12R = ((eh_rcc_bdcr & RCC_BDCR_LSERDY) ? 2u : 0u)
              | ((eh_rcc_cr   & RCC_CR_HSERDY)   ? 1u : 0u)
              | 0x05CE0000u;   /* razitko "OSC" — 0 by znamenalo "nezapsano" */
  RTC->BKP4R = (uint32_t)bootled_step_get();
  RTC->BKP5R = (uint32_t)__builtin_return_address(0);
  RTC->BKP3R = 0xC7A50000u | 5u;   /* RTC_CRASH_MAGIC | kind 5 = Error_Handler */
  __disable_irq();
  /* 🔴 DRIVE TU BYLO `bootled_fail()`, ktere blika DONEKONECNA. Jenze pri
   * selhani BEHEM INITU jeste nebezi IWDG (`watchdog_init` je az pred
   * schedulerem), takze pristroj tam uvizl NATRVALO a jedinou zpravou byla
   * blikajici LED — v krabicce neviditelna. Ted se vzor zopakuje nekolikrat
   * (aby sel precist) a pak se resetuje: crash black-box uz duvod nese, takze
   * `status` po restartu rekne `hal_err@krok N` misto ticha. */
  /* 🔴 RESET NEJVYS JEDNOU ZA POWER-CYKLUS. Puvodne se resetovalo vzdy — jenze
   * kdyz je pricina TRVALA (vadny init), je z toho nekonecna smycka, ktera
   * je pro uzivatele horsi nez zamrznuti: nejde precist ani blikaci vzor.
   * Prvni pokus tedy resetuje (casta chyba je prechodna a restart pomuze),
   * druhy uz jen blika donekonecna — a duvod je v crash black-boxu. */
  /* ⚠️ Priznak se MAZE po uspesnem startu (defaultTask), takze tohle je
   * "jednou za POKUS O START", ne jednou za zivot desky. Bez toho mazani by
   * po prvni HAL chybe uz pristroj NIKDY restart nezkusil — a komentar by lhal. */
  if ((RTC->BKP10R & 0xFFFF0000u) != 0xE7A50000u) {
    RTC->BKP10R = 0xE7A50000u | 1u;   /* priznak "uz jsem to jednou zkusil" */
    bootled_fail_n(5u);
    NVIC_SystemReset();
  }
  bootled_fail();   /* podruhe uz jen blikat: pocet bliknuti = bootled_step */
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
