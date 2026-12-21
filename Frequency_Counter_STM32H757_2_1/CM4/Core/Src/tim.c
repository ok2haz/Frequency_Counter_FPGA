/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    tim.c
  * @brief   This file provides code for the configuration
  *          of the TIM instances.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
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
#include "tim.h"

/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

TIM_HandleTypeDef htim12;

/* TIM12 init function */
void MX_TIM12_Init(void)
{

  /* USER CODE BEGIN TIM12_Init 0 */

  /* USER CODE END TIM12_Init 0 */

  TIM_ClockConfigTypeDef sClockSourceConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};

  /* USER CODE BEGIN TIM12_Init 1 */

  /* USER CODE END TIM12_Init 1 */
  htim12.Instance = TIM12;
  htim12.Init.Prescaler = 0;
  htim12.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim12.Init.Period = 65535;
  htim12.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim12.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim12) != HAL_OK)
  {
    Error_Handler();
  }
  sClockSourceConfig.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
  if (HAL_TIM_ConfigClockSource(&htim12, &sClockSourceConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim12, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM12_Init 2 */

  /* USER CODE END TIM12_Init 2 */

}

void HAL_TIM_Base_MspInit(TIM_HandleTypeDef* tim_baseHandle)
{

  if(tim_baseHandle->Instance==TIM12)
  {
  /* USER CODE BEGIN TIM12_MspInit 0 */

  /* USER CODE END TIM12_MspInit 0 */
    /* TIM12 clock enable */
    __HAL_RCC_TIM12_CLK_ENABLE();
  /* USER CODE BEGIN TIM12_MspInit 1 */

  /* USER CODE END TIM12_MspInit 1 */
  }
}

void HAL_TIM_Base_MspDeInit(TIM_HandleTypeDef* tim_baseHandle)
{

  if(tim_baseHandle->Instance==TIM12)
  {
  /* USER CODE BEGIN TIM12_MspDeInit 0 */

  /* USER CODE END TIM12_MspDeInit 0 */
    /* Peripheral clock disable */
    __HAL_RCC_TIM12_CLK_DISABLE();
  /* USER CODE BEGIN TIM12_MspDeInit 1 */

  /* USER CODE END TIM12_MspDeInit 1 */
  }
}

/* USER CODE BEGIN 1 */
#include "../../../CM7/Core/Inc/led_pattern.h"   /* sdileny vzor dychani/blikani (stejny jako D1 na CM7) */

/* ── Stavova LED D2 (PG7): dychani / blikani (PWM v obsluze casovace TIM14) ─────────────────────
 * Zrcadlo `led_status_set` z CM7 `bootled.c`: casovac 5 ms, UPDATE zapne, CC1 vypne po strid, priorita preruseni 15
 * (nejnizsi). Zapis jen pres BSRR; GPIOG sdili FMC a CM7 -> nikdy `HAL_GPIO_Init` za behu (trida PG8/PG11).
 * LED_2 sviti pri vysoke urovni PG7 (stejne jako drivejsi logika v main.c). */
#define LED2T           TIM14
#define LED2_PWM_ARR    (LED_PWM_PERIOD_US - 1u)   /* 1 MHz / 5000 = 200 Hz */
static volatile uint8_t  s_led2_mode;
static volatile uint8_t  s_led2_run;
static volatile uint32_t s_led2_ccr;
static led_pwm_t         s_led2_pwm;

/* Nejmensi pulz dychani D2 [us]. CM4 vykonava lwIP a obsluhu ETH, takze obsluha casovace se muze zpozdit o desitky us; pulz
 * kratsi nez zpozdeni se pri starem zpusobu (konec = pevny cas od zacatku periody) ztratil cely a D2 u dna problikavala. */
#define LED2_MIN_US     100u

void TIM8_TRG_COM_TIM14_IRQHandler(void)
{
    uint32_t sr  = LED2T->SR;
    uint32_t lat = LED2T->CNT;                                 /* us od zacatku periody = zpozdeni obsluhy */
    LED2T->SR = ~(sr & (TIM_SR_UIF | TIM_SR_CC1IF));
    /* 1) NEJDRIV vypnuti stareho pulzu (zpozdene CC1 z minule periody), pak zapnuti noveho — jinak by pri zpozdene
     *    obsluze (obe vlajky najednou) novy pulz zhasl hned po zapnuti a perioda by se ztratila. */
    if ((sr & TIM_SR_CC1IF) && s_led2_ccr < LED_PWM_PERIOD_US) LED_2_GPIO_Port->BSRR = (uint32_t)LED_2_Pin << 16;
    if (sr & TIM_SR_UIF) {
        s_led2_pwm.min_us = LED2_MIN_US;
        uint32_t c = led_pwm_next(&s_led2_pwm, s_led2_mode);   /* delka pulzu [us] pro tuto periodu */
        s_led2_ccr = c;
        if (c) {
            /* Konec pulzu = ted + c, ne pevne c od zacatku periody: pulz ma presne pozadovanou delku i pri zpozdene obsluze. */
            uint32_t t = lat + c;
            LED2T->CCR1 = (c >= LED_PWM_PERIOD_US || t > LED2_PWM_ARR) ? (LED2_PWM_ARR + 1u) : t;
            LED_2_GPIO_Port->BSRR = LED_2_Pin;                  /* svit */
        }
    }
}

void led2_status_set(uint8_t mode)
{
    if (!s_led2_run) {
        __HAL_RCC_TIM14_CLK_ENABLE();
        uint32_t pclk = HAL_RCC_GetPCLK1Freq();
        if (RCC->D2CFGR & RCC_D2CFGR_D2PPRE1_2) pclk *= 2u;      /* casovace bezi na 2x PCLK pri deliči APB > 1 */
        LED2T->PSC  = pclk / 1000000u - 1u;
        LED2T->ARR  = LED2_PWM_ARR;
        LED2T->CCR1 = 0u;
        LED2T->EGR  = TIM_EGR_UG;
        LED2T->SR   = 0u;
        LED2T->DIER = TIM_DIER_UIE | TIM_DIER_CC1IE;
        HAL_NVIC_SetPriority(TIM8_TRG_COM_TIM14_IRQn, 15, 0);   /* nejnizsi priorita */
        HAL_NVIC_EnableIRQ(TIM8_TRG_COM_TIM14_IRQn);
        s_led2_mode = mode;
        LED2T->CR1  = TIM_CR1_CEN;
        s_led2_run  = 1u;
    }
    s_led2_mode = mode;
}
/* USER CODE END 1 */

