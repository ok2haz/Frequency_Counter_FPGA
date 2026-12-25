/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * File Name          : FMC.c
  * Description        : This file provides code for the configuration
  *                      of the FMC peripheral.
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
#include "fmc.h"

/* USER CODE BEGIN 0 */
#include "bootled.h"
#include "gpio_guard.h"   /* gpio_cfg_lock — PG8 sdili GPIOG s CM4 (ETH/LED_2), audit F-0149 */
/* 🔴 OPRAVENO 2026-09-04: 1835 -> 371. Puvodni hodnota byla prevzata z ST
 * prikladu pro JINOU desku a znamenala, ze se cela matice obnovi az za ~304 ms
 * misto 64 ms — tedy 4,7x pomaleji, nez SDRAM snese.
 *
 * Prepocet pro TUHLE desku:
 *   PLL2 VCO 200 MHz / R=1 -> FMC kernel 200 MHz, SDClockPeriod_2 -> SDCLK 100 MHz (od v1.5.22, STATUS #442; v1.5.21 = 66,7 MHz (perioda 3), puvodne R=2 a perioda 2 = 50 MHz).
 *   Casovani (cykly, takt 10 ns) pro osazenou tridu -6A: TMRD 2, TXSR 7 (67 ns), TRAS 5 (42 ns; do v1.5.21 4), TRC 7 (60 ns), TRP 2, TRCD 2 (18 ns), TWR 3; viz docs/audit/2026-12-21_sdram-takt.md.
 *   REFRESH_COUNT = tREF * SDCLK / pocet_radku - 20
 *                 = 64e-3 * 100e6 / 8192 - 20 = 761   (RowBitsNumber = 13 -> 8192 radku)
 *
 * ⚠️ PROC SE TO NEPOZNALO DRIV: framebuffery se prepisuji kazdy snimek a LTDC je
 * navic porad cte (cteni radku ho zaroven obnovi), takze displej „fungoval".
 * Rozpadaji se az data, ktera lezi dlouho nedotcena — a presne takove je
 * `bg_cache` (zapsana JEDNOU v `screen_main_init`, pak uz se z ni jen cte pri
 * kazdem partial redraw). Vyhasle bunky -> blituje se poskozene pozadi ->
 * PROBLIKAVANI CELE PLOCHY (STATUS #88/#107, hlaseno opakovane od 2026-08-30).
 *
 * ⚠️ Mereni 2026-08-23 ukazalo „retence po 1 s = 0 chybnych bitu" a PRAVE KVULI
 * TOMU se hodnota tehdy nechala. To mereni bylo bud stastne (blok jeste nestihl
 * vyhasnout), nebo probehlo za jinych podminek — 2026-09-04 dalo tyz test
 * **1 048 646 chybnych bitu** a `membench` hlasil `OBSAH SE ROZPADA (refresh?)`.
 * Zaver: jedno ciste mereni nestaci na to prohlasit retenci za v poradku.
 *
 * ⚠️ Kdyby je osazeny cip 4096-radkovy, byl by spatne `RowBitsNumber` a spravna
 * hodnota by byla 761 — ani tak ne 1835. Potvrdit datasheetem osazene SDRAM.
 * ⚠️ Po teto zmene ZNOVU zmerit `membench`: retence musi byt 0. Teprve pak ma
 * smysl verit verdiktu o prekryvu adres (#72) — rozpadle bunky ho matou.
 *
 * ─────────────────────────────────────────────────────────────────────────
 * 🔴 UZAVRENA SLEPA ULICKA (2026-09-09): pokus 371 -> 175 byl ZAMITNUT MERENIM.
 *
 * ⚠️ POZOR, co tu stalo do 2026-09-25 (F-0150): tenhle blok na 25 radcich
 * tvrdil, ze "371 NESTACILO" a ze hodnota BYLA zvysena na 175. Nebyla —
 * a duvod pro ni byl vyvracen. Kdo sem prijde hledat spravnou hodnotu,
 * musi odejit s 371, ne se 175.
 *
 * Jak to probehlo: po oprave 1835 -> 371 dal `membench` porad ~1 048 646
 * chybnych bitu retence (STATUS #238), takze vznikla hypoteza "371 je presne
 * tREF = 64 ms, tedy datasheetove MAXIMUM s nulovou rezervou; ujida ji teplota
 * (OCXO 45-55 °C v uzavrene krabicce) a propustnost (LTDC samo cte ~44 MB/s
 * ze 16bitove sbernice na 50 MHz)". Hodnota se docasne snizila na 175
 * (tREF 32 ms, dvojnasobna rezerva).
 *
 * 🔑 MERENI TU HYPOTEZU VYVRATILO: pri SDRTR=175 hlasil `membench` porad
 * 496 068 chybnych bitu retence a `bgcheck` 120/120 rozpadlych bloku. Kdyby
 * slo o rezervu obnovy, dvojnasobek by to vyrazne zlepsil. Nezlepsil ->
 * OBNOVA TO NENI. Hodnota vracena na spec 371, at castejsi obnova zbytecne
 * nebere pasmo LTDC, ktere podtekalo.
 *
 * ✅ SKUTECNA PRICINA se nasla 2026-09-10 ve CTECI CESTE FMC, ne v obnove:
 * `ReadPipeDelay = 0` (nize v tomto souboru, dnes `FMC_SDRAM_RPIPE_DELAY_1`)
 * + nikdy nezapnuta I/O kompenzacni cela (`SYSCFG_CCCSR`, zapina se v `main.c`
 * pred `MX_FMC_Init`). Po te oprave: `membench` 0 chybnych bitu (bylo 3 338 207),
 * retence 0, `LTDC podteceni` 0/1000. Pamet byla celou dobu v poradku.
 *
 * ⚠️ Platna hodnota zavisi na SDCLK (761 pri 100 MHz, 371 pri 50 MHz) a jejim jedinym zdrojem je
 * `REFRESH_COUNT_EXPECTED` ve `fmc.h`. Tam je od 2026-09-25 i mez
 * `REFRESH_COUNT_SPEC_MAX`, ktera vazbu na takt SDCLK hlida pri PREKLADU
 * (F-0151) — driv to mel hlidat `_Static_assert` zde, jenze byl tautologicky.
 * ⚠️ CASTEJSI OBNOVA JE BEZPECNA Z PRINCIPU — obnovovat se smi kdykoli casteji,
 * nikdy rideji. Cena je pasmo: refresh zabere ~tRFC (~4 takty SDCLK).
 * ⚠️ Kdyby to pasmo chybelo LTDC, projevi se to HNED a MERITELNE:
 * `status` -> `LTDC: podteceni FIFO` na flip. Tam se to hlida.
 * ⚠️ Ladi se ZA BEHU pres UART `sdrtr <n>` (stejny vzor jako `d2ddt`), takze
 * spravna hodnota se da hledat bez preflashovani.
 * ⚠️ OVERENI: `bgcheck` musi rict "BEZE ZMENY" a `membench` retence 0. */
#define REFRESH_COUNT        REFRESH_COUNT_EXPECTED   /* jediny zdroj: fmc.h */

/* Ustaleni po inicializacni sekvenci SDRAM. NOSNE pro studeny start — bez nej
 * neodpovi USB CDC konzole (zmereno 2026-09-25, viz zduvodneni u volani nize).
 * Pojmenovane zamerne: puvodne to bylo anonymni `HAL_Delay(200)` s blikanim
 * LED, takze to vypadalo jako pozustatek a audit ho navrhl smazat. */
#define FMC_POST_INIT_SETTLE_MS                  200u

#define SDRAM_TIMEOUT                            ((uint32_t)0xFFFF)
#define SDRAM_MODEREG_BURST_LENGTH_1             ((uint16_t)0x0000)
#define SDRAM_MODEREG_BURST_LENGTH_2             ((uint16_t)0x0001)
#define SDRAM_MODEREG_BURST_LENGTH_4             ((uint16_t)0x0002)
#define SDRAM_MODEREG_BURST_LENGTH_8             ((uint16_t)0x0004)
#define SDRAM_MODEREG_BURST_TYPE_SEQUENTIAL      ((uint16_t)0x0000)
#define SDRAM_MODEREG_BURST_TYPE_INTERLEAVED     ((uint16_t)0x0008)
#define SDRAM_MODEREG_CAS_LATENCY_2              ((uint16_t)0x0020)
#define SDRAM_MODEREG_CAS_LATENCY_3              ((uint16_t)0x0030)
#define SDRAM_MODEREG_OPERATING_MODE_STANDARD    ((uint16_t)0x0000)
#define SDRAM_MODEREG_WRITEBURST_MODE_PROGRAMMED ((uint16_t)0x0000)
#define SDRAM_MODEREG_WRITEBURST_MODE_SINGLE     ((uint16_t)0x0200)
/* ── Zachraneno PRED regeneraci (2026-09-12) ────────────────────────────────
 * Tenhle blok zil do 2026-09-12 MIMO `USER CODE` — mezi generovanym `hsdram1`
 * a `MX_FMC_Init` — a regenerace CubeMX ho SMAZALA (vcetne volani, ktere v
 * `USER CODE FMC_Init 2` zustalo -> nesestavitelny build). Ted je uvnitr bloku,
 * takze uz je regen bezpecny.
 * ⚠️ `hsdram1` deklaruje az generovany kod NIZE, proto `extern` — definice
 * prijde ve stejne translation unit o par radku dal. */
extern SDRAM_HandleTypeDef hsdram1;


/* FMC initialization function */
/* 🔴 KTERY krok inicializacni sekvence SDRAM selhal (0 = vsechny prosly).
 * Do 2026-09-07 se navratova hodnota KAZDEHO z peti prikazu i nastaveni
 * refreshe ZAHAZOVALA, takze se pri studenem startu mohla sekvence tise
 * nedokoncit a pamet zustala napul inicializovana — presne profil "po teplem
 * resetu OK, po studenem ne". `status` to ted hlasi. */
/* ⚠️ Zdejsi `_Static_assert(REFRESH_COUNT == REFRESH_COUNT_EXPECTED)` byl
 * ODSTRANEN 2026-09-25 (F-0151): po sjednoceni zdroje (radek `#define
 * REFRESH_COUNT REFRESH_COUNT_EXPECTED` vyse) porovnaval tentyz symbol sam se
 * sebou, tedy tautologii, ktera nemohla selhat. Kontrola, ktera SELHAT MUZE
 * — mez proti taktu SDCLK — je nove ve `fmc.h` u `REFRESH_COUNT_SPEC_MAX`. */

volatile uint8_t  g_fmc_init_fail;      /* 1..6 = cislo kroku, 0 = OK */

/* ── Druhy cip SDRAM (U3) na FMC SDNE1/SDCKE1 = PB6/PB5 ──────────────────────
 * Deska ma pozice U2 (SDNE0, banka FMC 1, 0xC0000000) i U3 (SDNE1, banka FMC 2,
 * 0xD0000000); adresy, data, BA, RAS/CAS/WE, DQM a SDCLK sdili. Do 2026-12-19
 * firmware PB5/PB6 nenastavoval, takze pri osazenem U3 jeho CS# a CKE PLAVALY:
 * U3 nahodne prijimal prikazy pro U2 a pral se s nim o datovou sbernici
 * (rev. 2.1: banky U2 s BA0 = 1 vadne, pixelovy sum displeje, L-0334).
 * Ted se banka FMC 2 inicializuje vzdy (CS# je tim drzeny v klidu) a U3 se
 * detekuje zapisem a ctenim; vysledek je v `g_sdram2_state`. */
SDRAM_HandleTypeDef hsdram2;
volatile uint8_t  g_sdram2_state;      /* SDRAM2_* ve fmc.h */
volatile uint32_t g_sdram2_bad_addr;   /* prvni nesouhlasna adresa detekce (0 = zadna) */
volatile uint32_t g_sdram2_bad_got;
static uint32_t   s_sdram_cmd_target = FMC_SDRAM_CMD_TARGET_BANK1;
volatile uint32_t g_fmc_init_runs;      /* kolikrat sekvence probehla (re-init pro pokus) */

/* Cela sekvence dle JEDEC; vraci 0 pri uspechu, jinak cislo kroku.
 * ⚠️ Vyclenena, aby sla spustit ZNOVU za behu (`sdraminit`) — to je pokus,
 * ktery rozhodne, jestli byl problem v CASOVANI prvni inicializace (studeny
 * start, rozbihajici se napajeni), nebo nekde jinde. */
uint8_t fmc_sdram_init_sequence(void)
{
  FMC_SDRAM_CommandTypeDef Command;
  __IO uint32_t tmpmrd = 0;

  g_fmc_init_runs++;

  Command.CommandMode            = FMC_SDRAM_CMD_CLK_ENABLE;
  Command.CommandTarget          = s_sdram_cmd_target;   /* U2, pri pripravene bance 2 i U3 */
  Command.AutoRefreshNumber      = 1;
  Command.ModeRegisterDefinition = 0;
  if (HAL_SDRAM_SendCommand(&hsdram1, &Command, SDRAM_TIMEOUT) != HAL_OK) return 1u;

  HAL_Delay(1);   /* JEDEC: >= 100 us po nabehu hodin */

  Command.CommandMode            = FMC_SDRAM_CMD_PALL;
  Command.AutoRefreshNumber      = 1;
  Command.ModeRegisterDefinition = 0;
  if (HAL_SDRAM_SendCommand(&hsdram1, &Command, SDRAM_TIMEOUT) != HAL_OK) return 2u;

  Command.CommandMode            = FMC_SDRAM_CMD_AUTOREFRESH_MODE;
  Command.AutoRefreshNumber      = 8;
  Command.ModeRegisterDefinition = 0;
  if (HAL_SDRAM_SendCommand(&hsdram1, &Command, SDRAM_TIMEOUT) != HAL_OK) return 3u;

  tmpmrd = (uint32_t)SDRAM_MODEREG_BURST_LENGTH_1 |
           SDRAM_MODEREG_BURST_TYPE_SEQUENTIAL    |
           SDRAM_MODEREG_CAS_LATENCY_3            |
           SDRAM_MODEREG_OPERATING_MODE_STANDARD  |
           SDRAM_MODEREG_WRITEBURST_MODE_SINGLE;
  Command.CommandMode            = FMC_SDRAM_CMD_LOAD_MODE;
  Command.AutoRefreshNumber      = 1;
  Command.ModeRegisterDefinition = tmpmrd;
  if (HAL_SDRAM_SendCommand(&hsdram1, &Command, SDRAM_TIMEOUT) != HAL_OK) return 4u;

  if (HAL_SDRAM_ProgramRefreshRate(&hsdram1, REFRESH_COUNT) != HAL_OK) return 5u;

  /* Kontrola, ze hodnota v HW opravdu sedi — `ProgramRefreshRate` muze vratit
   * OK a pritom se zapis neprojevi, kdyz je radic zaneprazdneny. */
  if ((((FMC_Bank5_6_R->SDRTR) >> 1) & 0x1FFFu) != (uint32_t)REFRESH_COUNT) return 6u;

  return 0u;
}
/* Pripravi banku FMC 2 (U3): piny PB5 = SDCKE1, PB6 = SDNE1 (AF12) a stejne
 * parametry jako banka 1. Volat PRED `fmc_sdram_init_sequence`, aby inicializacni
 * prikazy dostaly oba cipy najednou. Pri neuspechu zustava jen banka 1. */
static void fmc_sdram2_setup(FMC_SDRAM_TimingTypeDef *timing)
{
  GPIO_InitTypeDef g = {0};
  __HAL_RCC_GPIOB_CLK_ENABLE();
  g.Pin       = GPIO_PIN_5 | GPIO_PIN_6;
  g.Mode      = GPIO_MODE_AF_PP;
  g.Pull      = GPIO_NOPULL;
  g.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
  g.Alternate = GPIO_AF12_FMC;
  gpio_cfg_lock();
  HAL_GPIO_Init(GPIOB, &g);
  gpio_cfg_unlock();

  hsdram2.Instance    = FMC_SDRAM_DEVICE;
  hsdram2.Init        = hsdram1.Init;
  hsdram2.Init.SDBank = FMC_SDRAM_BANK2;
  if (HAL_SDRAM_Init(&hsdram2, timing) != HAL_OK) {
    g_sdram2_state = SDRAM2_INIT_FAIL;
    return;
  }
  s_sdram_cmd_target = FMC_SDRAM_CMD_TARGET_BANK1_2;
}

/* Je U3 osazeny? Zapise ruzne hodnoty na adresy pres sloupce, radky a vsechny
 * 4 vnitrni banky cipu a precte je zpet (normalne i negovane). 0xD0000000 lezi
 * mimo regiony MPU = Device pamet bez cache, cte se tedy primo z cipu.
 * ⚠️ Bez cipu nikdo datovou sbernici neridi a cteni muze vratit posledni hodnotu,
 * ktera po ni sla (kapacita sbernice). Pred kazdym ctenim se proto zapise jina
 * hodnota na navnadovou adresu — bez cipu se precte ta, ne ocekavana. */
static uint8_t fmc_sdram2_detect(void)
{
  static const uint32_t off[] = { 0x0u, 0x4u, 0x3FCu, 0x400u, 0x2000u, 0x400000u,
                                  0x7FFFFCu, 0x800000u, 0x1000000u, 0x1800000u, 0x1FFFFF8u };
  volatile uint32_t *const decoy = (volatile uint32_t *)(SDRAM2_BASE + 0x1FFF000u);
  const uint32_t n = sizeof off / sizeof off[0];
  for (uint32_t pass = 0; pass < 2u; pass++) {
    const uint32_t inv = pass ? 0xFFFFFFFFu : 0u;
    for (uint32_t i = 0; i < n; i++)
      *(volatile uint32_t *)(SDRAM2_BASE + off[i]) = (0xA5000000u ^ off[i] ^ (i << 4)) ^ inv;
    for (uint32_t i = 0; i < n; i++) {
      *decoy = 0x5A5A5A5Au ^ inv ^ i;
      __DSB();
      const uint32_t want = (0xA5000000u ^ off[i] ^ (i << 4)) ^ inv;
      const uint32_t got  = *(volatile uint32_t *)(SDRAM2_BASE + off[i]);
      if (got != want) {
        g_sdram2_bad_addr = SDRAM2_BASE + off[i];
        g_sdram2_bad_got  = got;
        return SDRAM2_ABSENT;
      }
    }
  }
  return SDRAM2_PRESENT;
}
/* MPU oblast 4 pro U3 (0xD0000000, 32 MB): Normal, WBWA, bez spousteni -- stejne atributy jako oblast 3 (`.measlog`).
 * Nastavuje se AZ po uspesne detekci: bez cipu zustava vychozi mapa (Device), aby spekulativni cteni Cortex-M7
 * nesahalo do prazdne banky FMC. Bezi pred schedulerem, kratke vypnuti MPU nikomu nevadi. */
static void fmc_sdram2_mpu(void)
{
  MPU_Region_InitTypeDef r = {0};
  HAL_MPU_Disable();
  r.Enable           = MPU_REGION_ENABLE;
  r.Number           = MPU_REGION_NUMBER4;
  r.BaseAddress      = SDRAM2_BASE;
  r.Size             = MPU_REGION_SIZE_32MB;
  r.SubRegionDisable = 0x00;
  r.TypeExtField     = MPU_TEX_LEVEL1;
  r.AccessPermission = MPU_REGION_FULL_ACCESS;
  r.DisableExec      = MPU_INSTRUCTION_ACCESS_DISABLE;
  r.IsShareable      = MPU_ACCESS_NOT_SHAREABLE;
  r.IsCacheable      = MPU_ACCESS_CACHEABLE;
  r.IsBufferable     = MPU_ACCESS_BUFFERABLE;
  HAL_MPU_ConfigRegion(&r);
  HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);
}
/* USER CODE END 0 */

SDRAM_HandleTypeDef hsdram1;

/* FMC initialization function */
void MX_FMC_Init(void)
{
  /* USER CODE BEGIN FMC_Init 0 */
  bootled_step(BOOTLED_STEP_FMC);
  /* USER CODE END FMC_Init 0 */

  FMC_SDRAM_TimingTypeDef SdramTiming = {0};

  /* USER CODE BEGIN FMC_Init 1 */

  /* USER CODE END FMC_Init 1 */

  /** Perform the SDRAM1 memory initialization sequence
  */
  hsdram1.Instance = FMC_SDRAM_DEVICE;
  /* hsdram1.Init */
  hsdram1.Init.SDBank = FMC_SDRAM_BANK1;
  hsdram1.Init.ColumnBitsNumber = FMC_SDRAM_COLUMN_BITS_NUM_9;
  hsdram1.Init.RowBitsNumber = FMC_SDRAM_ROW_BITS_NUM_13;
  hsdram1.Init.MemoryDataWidth = FMC_SDRAM_MEM_BUS_WIDTH_16;
  hsdram1.Init.InternalBankNumber = FMC_SDRAM_INTERN_BANKS_NUM_4;
  hsdram1.Init.CASLatency = FMC_SDRAM_CAS_LATENCY_3;
  hsdram1.Init.WriteProtection = FMC_SDRAM_WRITE_PROTECTION_DISABLE;
  hsdram1.Init.SDClockPeriod = FMC_SDRAM_CLOCK_PERIOD_2;
  hsdram1.Init.ReadBurst = FMC_SDRAM_RBURST_ENABLE;
  hsdram1.Init.ReadPipeDelay = FMC_SDRAM_RPIPE_DELAY_1;
  /* SdramTiming */
  SdramTiming.LoadToActiveDelay = 2;
  SdramTiming.ExitSelfRefreshDelay = 7;
  SdramTiming.SelfRefreshTime = 5;
  SdramTiming.RowCycleDelay = 7;
  SdramTiming.WriteRecoveryTime = 3;
  SdramTiming.RPDelay = 2;
  SdramTiming.RCDDelay = 2;

  if (HAL_SDRAM_Init(&hsdram1, &SdramTiming) != HAL_OK)
  {
    Error_Handler( );
  }

  /* USER CODE BEGIN FMC_Init 2 */

  /* 🔴🔴 PG8 = FMC_SDCLK MUSI BYT V AF12 — jinak SDRAM nedostane HODINY a cely
   * cip je mrtvy: nikdy neprijme prikaz, nikdy se neobnovi, cte same nuly.
   * Projev na HW (mereno 2026-09-06 sondou): `GPIOG->MODER` melo pro PG8
   * hodnotu 11 (ANALOG), zatimco `AFR[1]` melo spravne AF12 — tedy funkce
   * nastavena, rezim ne. Dusledky, ktere to zpusobovalo:
   *   - framebuffery cetly same nuly -> CERNY DISPLEJ po power-resetu
   *   - `membench` hlasil 10 551 639 chybnych bitu a rozpad retence
   *   - `sdramlog` se sam vypnul (`zapis/cteni selhalo @+0`)
   * Overeno primym zasahem: po prepnuti PG8 do AF ozily framebuffery a chyby
   * `membench` klesly na 1 375 771 (zbytek proto, ze sekvence nize probehla
   * bez hodin — po teto oprave uz bezi spravne).
   *
   * ⚠️ KDO to prepisoval, se ve zdrojich NENASLO: zadne `GPIO_MODE_ANALOG` ani
   * `HAL_GPIO_DeInit` na `GPIOG` pin 8 (mimo `HAL_FMC_MspDeInit`, ktery se
   * nevola — ostatni piny te skupiny AF drzi). Dokud se puvodce nenajde, je
   * tohle OBRANA NA SPRAVNEM MISTE, ne zaslepka: pin se znovu potvrdi TESNE
   * PRED inicializacni sekvenci nize, takze ta uz probehne s hodinami.
   * ⚠️ Musi zustat PRED krokem 1 (CLK_ENABLE).
   *
   * 🔴 OPRAVENO 2026-09-25 (F-0149) — DVE veci naraz:
   * (1) Do teto zmeny tu stalo, ze stav byl analog uz ~200 ms po resetu,
   *     "tedy PRED bootem CM4", a tim se CM4 vyloucil jako puvodce. TA PREMISA
   *     NEPLATI: CM4 se budi uvolnenim HSEM 0 v `Boot_Mode_Sequence_2`
   *     (`main.c:333-335`), zatimco `MX_FMC_Init()` bezi az z `main.c:382`.
   *     CM4 tedy bezi DRIV, nez CM7 vubec sahne na FMC, a jeho `MX_GPIO_Init`
   *     (`CM4/gpio.c:56`, PG7/PG14) i `MX_ETH_Init` (`CM4/eth.c:150`, PG11/PG13)
   *     pisou do TEHOZ portu. CM4 je tedy kandidat, ne vyloucena moznost.
   * (2) Tenhle blok sam delal `HAL_GPIO_Init` = neatomicky read-modify-write
   *     nad `GPIOG->MODER`/`AFR` BEZ zamku, zatimco CM4 kolem vsech svych initu
   *     HSEM 1 poctive drzi (`CM4/main.c:175-193`). Zamek, ktery bere jen jedna
   *     strana, NEVYLUCUJE NIC — a byla to zrovna obrana proti ztrate PG8,
   *     napsana tak, ze tu ztratu sama umoznovala (i v opacnem smeru: mohla
   *     sebrat `AFR` pinu PG11 = `ETH_TX_EN` a nechat desku bez IP).
   * ⚠️ `gpio_cfg_lock()` je best-effort (omezene cekani, pri neuspechu
   *    pokracuje) — okno zuzuje, negarantuje. Zachytnou siti zustava
   *    `gpio_guard_tick()`, ktery ale bezi az 1x/s z defaultTasku.
   * ⚠️ Generovany `HAL_FMC_MspInit()` nize (radek s `HAL_GPIO_Init(GPIOG, …)`)
   *    chraneny NENI — lezi mimo `USER CODE`, takze ho regen-safe obalit nejde.
   *    Tenhle blok obalit LZE prave proto, ze v `USER CODE` je. */
  gpio_cfg_lock();
  {
    GPIO_InitTypeDef sdclk = {0};
    __HAL_RCC_GPIOG_CLK_ENABLE();
    sdclk.Pin       = GPIO_PIN_8;
    sdclk.Mode      = GPIO_MODE_AF_PP;
    sdclk.Pull      = GPIO_NOPULL;
    sdclk.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
    sdclk.Alternate = GPIO_AF12_FMC;
    HAL_GPIO_Init(GPIOG, &sdclk);
  }
  gpio_cfg_unlock();

  /* ⚠️ Sekvence je vyclenena do `fmc_sdram_init_sequence()`, aby (a) NEZAHAZOVALA
   * navratove hodnoty a (b) sla spustit znovu za behu (UART `sdraminit`).
   * Selhany krok se ulozi do `g_fmc_init_fail` a hlasi ho `status`. */
  fmc_sdram2_setup(&SdramTiming);   /* banka FMC 2 = U3; drzi jeho CS# v klidu i bez detekce */
  g_fmc_init_fail = fmc_sdram_init_sequence();
  if (g_sdram2_state != SDRAM2_INIT_FAIL)
    g_sdram2_state = g_fmc_init_fail ? SDRAM2_INIT_FAIL : fmc_sdram2_detect();
  if (g_sdram2_state == SDRAM2_PRESENT) fmc_sdram2_mpu();   /* U3 cacheovatelny (sdram_map.h) */

  /* 🔴🔴 NOSNE ZDRZENI — NEODSTRANOVAT. Zmereno na HW 2026-09-25 (F-0152).
   *
   * Historie: tady stalo bezpodminecne `HAL_GPIO_WritePin(LED_1, RESET);
   * HAL_Delay(200); HAL_GPIO_WritePin(LED_1, SET);` plus zakomentovany
   * `FMC_Bank1->BTCR[0]`, vsechno bez zduvodneni. Vypadalo to jako pozustatek
   * z bring-upu a `CLAUDE.md` pravidlo 4c blokujici zdrzeni v boot ceste pred
   * bring-upem displeje zakazuje, takze audit navrhl vsechno smazat.
   *
   * 🔴 MERENI TEN NAVRH VYVRATILO. Po smazani a STUDENEM STARTU:
   *   - SDRAM, displej i CM4 byly v poradku (`g_fmc_init_fail`=0,
   *     `g_display_init_step`=0, `g_cm4_absent`=0, `membench` 0 chybnych bitu,
   *     `bgcheck` BEZE ZMENY, `GPIO HLIDAC` 0) — jadro pristroje bezelo,
   *   - ale **USB CDC KONZOLE prestala odpovidat** (zarizeni se vyenumerovalo
   *     se spravnym VID/PID 0483:5740, data ale netekla pri zadne kombinaci
   *     DTR/RTS). Po SW resetu se konzole VZDY vratila -> rozdil je vylucne
   *     ve studenem startu, ne v obrazu.
   * Vylouceni druheho kandidata: `g_uart1_rearm_fail` i `g_gps_rx_drop` byly
   * 0 a nerostly, takze to NENI bourka chybovych ISR z F-0153.
   *
   * 🔑 Zdrzeni tedy nechtene serializuje neco v ranem bootu, na cem USB CDC
   * zavisi (nejspis rozbeh napajeni / enumeracni okno vuci hostu). Presny
   * mechanismus NENI znamy — je to HYPOTEZA; jista je jen ta zavislost.
   * ⚠️ Konzole je u tohohle pristroje HLAVNI diagnosticky kanal (UART `status`,
   * `membench`, `selftest`), takze jeji ztrata po kazdem power-cyklu je horsi
   * nez 200 ms delsi boot.
   * ⚠️ Blikani LED_1 vraceno NENI — na casovani nema vliv (dva zapisy do GPIO)
   * a LED_1 je vystup `bootled` pro hlaseni poruch, takze slo splest vzor. */
  HAL_Delay(FMC_POST_INIT_SETTLE_MS);
  /* USER CODE END FMC_Init 2 */
}

static uint32_t FMC_Initialized = 0;

static void HAL_FMC_MspInit(void){
  /* USER CODE BEGIN FMC_MspInit 0 */

  /* USER CODE END FMC_MspInit 0 */
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  if (FMC_Initialized) {
    return;
  }
  FMC_Initialized = 1;

  /* Peripheral clock enable */
  __HAL_RCC_FMC_CLK_ENABLE();

  /** FMC GPIO Configuration
  PF0   ------> FMC_A0
  PF1   ------> FMC_A1
  PF2   ------> FMC_A2
  PF3   ------> FMC_A3
  PF4   ------> FMC_A4
  PF5   ------> FMC_A5
  PC0   ------> FMC_SDNWE
  PH2   ------> FMC_SDCKE0
  PH3   ------> FMC_SDNE0
  PF11   ------> FMC_SDNRAS
  PF12   ------> FMC_A6
  PF13   ------> FMC_A7
  PF14   ------> FMC_A8
  PF15   ------> FMC_A9
  PG0   ------> FMC_A10
  PG1   ------> FMC_A11
  PE7   ------> FMC_D4
  PE8   ------> FMC_D5
  PE9   ------> FMC_D6
  PE10   ------> FMC_D7
  PE11   ------> FMC_D8
  PE12   ------> FMC_D9
  PE13   ------> FMC_D10
  PE14   ------> FMC_D11
  PE15   ------> FMC_D12
  PD8   ------> FMC_D13
  PD9   ------> FMC_D14
  PD10   ------> FMC_D15
  PD14   ------> FMC_D0
  PD15   ------> FMC_D1
  PG2   ------> FMC_A12
  PG4   ------> FMC_BA0
  PG5   ------> FMC_BA1
  PG8   ------> FMC_SDCLK
  PD0   ------> FMC_D2
  PD1   ------> FMC_D3
  PG15   ------> FMC_SDNCAS
  PE0   ------> FMC_NBL0
  PE1   ------> FMC_NBL1
  */
  /* GPIO_InitStruct */
  GPIO_InitStruct.Pin = GPIO_PIN_0|GPIO_PIN_1|GPIO_PIN_2|GPIO_PIN_3
                          |GPIO_PIN_4|GPIO_PIN_5|GPIO_PIN_11|GPIO_PIN_12
                          |GPIO_PIN_13|GPIO_PIN_14|GPIO_PIN_15;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF12_FMC;

  HAL_GPIO_Init(GPIOF, &GPIO_InitStruct);

  /* GPIO_InitStruct */
  GPIO_InitStruct.Pin = GPIO_PIN_0;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF12_FMC;

  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /* GPIO_InitStruct */
  GPIO_InitStruct.Pin = GPIO_PIN_2|GPIO_PIN_3;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF12_FMC;

  HAL_GPIO_Init(GPIOH, &GPIO_InitStruct);

  /* GPIO_InitStruct */
  GPIO_InitStruct.Pin = GPIO_PIN_0|GPIO_PIN_1|GPIO_PIN_2|GPIO_PIN_4
                          |GPIO_PIN_5|GPIO_PIN_8|GPIO_PIN_15;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF12_FMC;

  HAL_GPIO_Init(GPIOG, &GPIO_InitStruct);

  /* GPIO_InitStruct */
  GPIO_InitStruct.Pin = GPIO_PIN_7|GPIO_PIN_8|GPIO_PIN_9|GPIO_PIN_10
                          |GPIO_PIN_11|GPIO_PIN_12|GPIO_PIN_13|GPIO_PIN_14
                          |GPIO_PIN_15|GPIO_PIN_0|GPIO_PIN_1;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF12_FMC;

  HAL_GPIO_Init(GPIOE, &GPIO_InitStruct);

  /* GPIO_InitStruct */
  GPIO_InitStruct.Pin = GPIO_PIN_8|GPIO_PIN_9|GPIO_PIN_10|GPIO_PIN_14
                          |GPIO_PIN_15|GPIO_PIN_0|GPIO_PIN_1;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF12_FMC;

  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /* USER CODE BEGIN FMC_MspInit 1 */

  /* USER CODE END FMC_MspInit 1 */
}

void HAL_SDRAM_MspInit(SDRAM_HandleTypeDef* sdramHandle){
  /* USER CODE BEGIN SDRAM_MspInit 0 */

  /* USER CODE END SDRAM_MspInit 0 */
  HAL_FMC_MspInit();
  /* USER CODE BEGIN SDRAM_MspInit 1 */

  /* USER CODE END SDRAM_MspInit 1 */
}

static uint32_t FMC_DeInitialized = 0;

static void HAL_FMC_MspDeInit(void){
  /* USER CODE BEGIN FMC_MspDeInit 0 */

  /* USER CODE END FMC_MspDeInit 0 */
  if (FMC_DeInitialized) {
    return;
  }
  FMC_DeInitialized = 1;
  /* Peripheral clock enable */
  __HAL_RCC_FMC_CLK_DISABLE();

  /** FMC GPIO Configuration
  PF0   ------> FMC_A0
  PF1   ------> FMC_A1
  PF2   ------> FMC_A2
  PF3   ------> FMC_A3
  PF4   ------> FMC_A4
  PF5   ------> FMC_A5
  PC0   ------> FMC_SDNWE
  PH2   ------> FMC_SDCKE0
  PH3   ------> FMC_SDNE0
  PF11   ------> FMC_SDNRAS
  PF12   ------> FMC_A6
  PF13   ------> FMC_A7
  PF14   ------> FMC_A8
  PF15   ------> FMC_A9
  PG0   ------> FMC_A10
  PG1   ------> FMC_A11
  PE7   ------> FMC_D4
  PE8   ------> FMC_D5
  PE9   ------> FMC_D6
  PE10   ------> FMC_D7
  PE11   ------> FMC_D8
  PE12   ------> FMC_D9
  PE13   ------> FMC_D10
  PE14   ------> FMC_D11
  PE15   ------> FMC_D12
  PD8   ------> FMC_D13
  PD9   ------> FMC_D14
  PD10   ------> FMC_D15
  PD14   ------> FMC_D0
  PD15   ------> FMC_D1
  PG2   ------> FMC_A12
  PG4   ------> FMC_BA0
  PG5   ------> FMC_BA1
  PG8   ------> FMC_SDCLK
  PD0   ------> FMC_D2
  PD1   ------> FMC_D3
  PG15   ------> FMC_SDNCAS
  PE0   ------> FMC_NBL0
  PE1   ------> FMC_NBL1
  */

  HAL_GPIO_DeInit(GPIOF, GPIO_PIN_0|GPIO_PIN_1|GPIO_PIN_2|GPIO_PIN_3
                          |GPIO_PIN_4|GPIO_PIN_5|GPIO_PIN_11|GPIO_PIN_12
                          |GPIO_PIN_13|GPIO_PIN_14|GPIO_PIN_15);

  HAL_GPIO_DeInit(GPIOC, GPIO_PIN_0);

  HAL_GPIO_DeInit(GPIOH, GPIO_PIN_2|GPIO_PIN_3);

  HAL_GPIO_DeInit(GPIOG, GPIO_PIN_0|GPIO_PIN_1|GPIO_PIN_2|GPIO_PIN_4
                          |GPIO_PIN_5|GPIO_PIN_8|GPIO_PIN_15);

  HAL_GPIO_DeInit(GPIOE, GPIO_PIN_7|GPIO_PIN_8|GPIO_PIN_9|GPIO_PIN_10
                          |GPIO_PIN_11|GPIO_PIN_12|GPIO_PIN_13|GPIO_PIN_14
                          |GPIO_PIN_15|GPIO_PIN_0|GPIO_PIN_1);

  HAL_GPIO_DeInit(GPIOD, GPIO_PIN_8|GPIO_PIN_9|GPIO_PIN_10|GPIO_PIN_14
                          |GPIO_PIN_15|GPIO_PIN_0|GPIO_PIN_1);

  /* USER CODE BEGIN FMC_MspDeInit 1 */

  /* USER CODE END FMC_MspDeInit 1 */
}

void HAL_SDRAM_MspDeInit(SDRAM_HandleTypeDef* sdramHandle){
  /* USER CODE BEGIN SDRAM_MspDeInit 0 */

  /* USER CODE END SDRAM_MspDeInit 0 */
  HAL_FMC_MspDeInit();
  /* USER CODE BEGIN SDRAM_MspDeInit 1 */

  /* USER CODE END SDRAM_MspDeInit 1 */
}
/**
  * @}
  */

/**
  * @}
  */
