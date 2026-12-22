/**
 * @file    bootled.c
 * @brief   Boot-time HW selftest diagnostika na LED_1 (PG3). Viz bootled.h.
 */
#include "bootled.h"
#include "main.h"
#include "led_pattern.h"

static volatile uint8_t s_step = 0;

/* LED_1 je aktivni v LOW (stejna konvence jako existujici bring-up bliknuti
 * v fmc.c po SDRAM initu: RESET=svit, SET=tma). */
static void led_set(uint8_t on)
{
    HAL_GPIO_WritePin(LED_1_GPIO_Port, LED_1_Pin, on ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

/* Nezavisle na MX_GPIO_Init poradi (Error_Handler muze v teorii spadnout i
 * pred nim, viz SystemClock_Config) - idempotentni, bezpecne zavolat znovu. */
static void led_gpio_init(void)
{
    __HAL_RCC_GPIOG_CLK_ENABLE();
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin   = LED_1_Pin;
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(LED_1_GPIO_Port, &gpio);
}

/* DWT cyklovy citac - nezavisly na SysTick (Error_Handler vypina IRQ, takze
 * HAL_Delay/HAL_GetTick by uz netikaly). */
static void dwt_enable(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
}

static void delay_ms(uint32_t ms)
{
    uint32_t ticks = ms * (SystemCoreClock / 1000u);
    uint32_t start = DWT->CYCCNT;
    while ((uint32_t)(DWT->CYCCNT - start) < ticks) { __NOP(); }
}

static void delay_us(uint32_t us)
{
    uint32_t ticks = us * (SystemCoreClock / 1000000u);
    uint32_t start = DWT->CYCCNT;
    while ((uint32_t)(DWT->CYCCNT - start) < ticks) { __NOP(); }
}

/* ── Pipani soubezne s blikanim ─────────────────────────────────────────────
 * ⚠️ NEPOUZIVA beeper.c! Ten generuje ton pres TIM7 IRQ, jenze bootled_fail()
 * bezi z Error_Handler(), kde jsou PRERUSENI VYPNUTA (presne proto tenhle modul
 * pouziva i DWT misto HAL_Delay). TIM7 by tedy nikdy netikl a beeper by mlcel.
 * Ton se proto bit-banguje primo na PH9 stejnym DWT casovanim jako blikani.
 * Duvod pridani: kdyz selze panel, LED je jediny vystup — a v krabicce nemusi
 * byt videt. Pipani projde i zavrenym pristrojem.
 * Pozn.: mute z Nastaveni (g_sound_muted) se ZAMERNE neuplatnuje — tohle neni
 * UX zvuk, ale hlaseni poruchy pri bootu (a pri ranem Error_Handleru nemusi byt
 * BKP s nastavenim jeste ani nactena). */
#define BOOT_BEEP_PORT   GPIOH
#define BOOT_BEEP_PIN    GPIO_PIN_9
#define BOOT_BEEP_HALF_US 625u   /* pulperioda -> 800 Hz (shodne s beeper.c) */

static void beep_gpio_init(void)
{
    __HAL_RCC_GPIOH_CLK_ENABLE();
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin   = BOOT_BEEP_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(BOOT_BEEP_PORT, &gpio);
    HAL_GPIO_WritePin(BOOT_BEEP_PORT, BOOT_BEEP_PIN, GPIO_PIN_RESET);   /* idle low */
}

/* Pipa 800 Hz po dobu ms (blokujici, DWT casovani). Konci vzdy v idle low. */
static void beep_ms(uint32_t ms)
{
    uint32_t halves = (ms * 1000u) / BOOT_BEEP_HALF_US;   /* 150 ms -> 240 pulperiod */
    uint8_t lvl = 0;
    for (uint32_t i = 0; i < halves; i++) {
        lvl ^= 1u;
        HAL_GPIO_WritePin(BOOT_BEEP_PORT, BOOT_BEEP_PIN,
                          lvl ? GPIO_PIN_SET : GPIO_PIN_RESET);
        delay_us(BOOT_BEEP_HALF_US);
    }
    HAL_GPIO_WritePin(BOOT_BEEP_PORT, BOOT_BEEP_PIN, GPIO_PIN_RESET);
}

/* LED a ton jdou SOUBEZNE: svit + pipnuti 150 ms, pak tma + ticho 150 ms.
 * Pocet bliknuti/pipnuti = poradove cislo kroku, ktery selhal (bootled_step). */
static void blink_pattern(uint8_t count)
{
    for (uint8_t i = 0; i < count; i++) {
        led_set(1);
        beep_ms(150);     /* misto delay_ms(150) — stejna delka, navic ton */
        led_set(0);
        delay_ms(150);
    }
}

/* ── Stavova LED D1: dychani / blikani (PWM v obsluze casovace TIM13) ────────────────────────────
 * Rezim nastavuje `led_status_set` (volá alarm_tick ~5x/s), vzor viz `led_pattern.h`. Casovac bezi s periodou 5 ms
 * (200 Hz): preruseni UPDATE zapne LED, preruseni CC1 ji vypne po strid. Dve preruseni za 5 ms = ~400/s, zatez CPU
 * radu 0,03 %. Priorita preruseni je NEJNIZSI (15), takze nikdy nezdrzi SPI2 k FPGA, LTDC ani USB.
 * ⚠️ Spousti se az z defaultTasku (lazy init v `led_status_set`), aby se nehybalo s casovanim bootu (CLAUDE.md 4c).
 * ⚠️ Zapis jen pres BSRR (atomicky); GPIOG sdili FMC a CM4 -> nikdy `HAL_GPIO_Init` za behu (trida PG8/PG11).
 * ⚠️ `bootled_fail*` casovac pred sebou zastavi (bezi s vypnutymi preruseními, LED se tam ridi primo). */
#define LEDT            TIM13
#define LED_PWM_ARR     (LED_PWM_PERIOD_US - 1u)   /* 1 MHz / 5000 = 200 Hz */
static volatile uint8_t  s_led_mode;
static volatile uint8_t  s_led_run;
static volatile uint32_t s_led_ccr;
static led_pwm_t         s_led_pwm;

/* Diagnostika zpozdeni obsluhy (UART `led`): `CNT` casovace je v us od preteceni, takze jeho hodnota na zacatku UPDATE
 * obsluhy = o kolik us se preruseni zpozdilo za sve idealni misto. Pulz LED trva 30 us az 5 ms; zpozdeni nad ~30 us znamena,
 * ze by se u nejnizsiho jasu cely pulz ztratil nebo zkratil — to je podezrelý pricina problikavani D1 (nejnizsi priorita). */
static volatile uint32_t s_led_trans, s_led_cause_n[5];
static volatile uint32_t s_led_hold;   /* 0 = normalni vzor, jinak konstantni delka pulzu [us] (diagnostika) */

void led_status_hold(uint32_t us) { s_led_hold = us; }
static volatile uint8_t  s_led_cause_last;
static volatile uint32_t s_led_lat_max, s_led_lat_n, s_led_late30, s_led_late100, s_led_late1000;

void led_status_diag(uint32_t *lat_max, uint32_t *n, uint32_t *l30, uint32_t *l100, uint32_t *l1000)
{
    *lat_max = s_led_lat_max; *n = s_led_lat_n; *l30 = s_led_late30; *l100 = s_led_late100; *l1000 = s_led_late1000;
}

void led_status_diag_reset(void)
{
    s_led_lat_max = s_led_lat_n = s_led_late30 = s_led_late100 = s_led_late1000 = 0u;
    s_led_trans = 0u;
    for (unsigned i = 0; i < 5u; i++) s_led_cause_n[i] = 0u;
}

/* Diagnostika prepinani rezimu (UART `led`): kolikrat se rezim zmenil a kolikrat kazda podminka (bit 0 signal, 1 reference,
 * 2 limit, 3 bez GPS fixu, 4 prahovy monitor) byla pri vyhodnoceni splnena. Rezim mimo OK = LED plne sviti/zhasina v rytmu
 * blikani, tedy kratke prepnuti uprostred dychani je viditelny zablesk. */
void led_status_note(uint8_t cause_mask)
{
    for (unsigned i = 0; i < 5u; i++) if (cause_mask & (1u << i)) s_led_cause_n[i]++;
    s_led_cause_last = cause_mask;
}

void led_status_diag2(uint32_t *trans, uint32_t cause_n[5], uint8_t *mode, uint8_t *cause_last)
{
    *trans = s_led_trans; *mode = s_led_mode; *cause_last = s_led_cause_last;
    for (unsigned i = 0; i < 5u; i++) cause_n[i] = s_led_cause_n[i];
}

void TIM8_UP_TIM13_IRQHandler(void)
{
    uint32_t sr  = LEDT->SR;
    uint32_t lat = LEDT->CNT;                                  /* us od zacatku periody = zpozdeni obsluhy */
    LEDT->SR = ~(sr & (TIM_SR_UIF | TIM_SR_CC1IF));
    /* 1) NEJDRIV vypnuti stareho pulzu (zpozdene CC1 z minule periody), pak teprve zapnuti noveho — jinak by pri zpozdene
     *    obsluze (obe vlajky najednou) novy pulz zhasl hned po zapnuti a perioda by se ztratila. */
    if ((sr & TIM_SR_CC1IF) && s_led_ccr < LED_PWM_PERIOD_US) LED_1_GPIO_Port->BSRR = LED_1_Pin;
    if (sr & TIM_SR_UIF) {
        s_led_lat_n++;
        if (lat > s_led_lat_max) s_led_lat_max = lat;
        if (lat > 30u)   s_led_late30++;
        if (lat > 100u)  s_led_late100++;
        if (lat > 1000u) s_led_late1000++;
        uint32_t c = led_pwm_next(&s_led_pwm, s_led_mode, HAL_GetTick());   /* delka pulzu [us] pro tuto periodu */
        if (s_led_hold == LED_HOLD_OFF) c = 0u;                             /* UART `led off` */
        else if (s_led_hold) c = (s_led_hold >= LED_PWM_PERIOD_US) ? LED_PWM_PERIOD_US : s_led_hold;   /* UART `led hold` */
        s_led_ccr = c;
        if (c) {
            /* Konec pulzu = ted + c, ne pevne c od zacatku periody: pulz ma presne pozadovanou delku i pri zpozdene obsluze. */
            uint32_t t = lat + c;
            LEDT->CCR1 = (c >= LED_PWM_PERIOD_US || t > LED_PWM_ARR) ? (LED_PWM_ARR + 1u) : t;
            LED_1_GPIO_Port->BSRR = (uint32_t)LED_1_Pin << 16;      /* svit (aktivni LOW) */
        } else {
            LED_1_GPIO_Port->BSRR = LED_1_Pin;                      /* F-0347: po periode s plnym svitem zadne CC1 neprijde (CCR1 = ARR + 1), nulu proto musi vypnout UPDATE.
                                                                     * Bez toho blikani (varovani/chyba) zustalo trvale svitit. */
        }
    }
}

void led_status_set(uint8_t mode)
{
    if (!s_led_run) {
        led_gpio_init();
        __HAL_RCC_TIM13_CLK_ENABLE();
        uint32_t pclk = HAL_RCC_GetPCLK1Freq();
        if (RCC->D2CFGR & RCC_D2CFGR_D2PPRE1_2) pclk *= 2u;      /* casovace bezi na 2x PCLK pri deliči APB > 1 */
        LEDT->PSC  = pclk / 1000000u - 1u;
        LEDT->ARR  = LED_PWM_ARR;
        LEDT->CCR1 = 0u;
        LEDT->EGR  = TIM_EGR_UG;
        LEDT->SR   = 0u;
        LEDT->DIER = TIM_DIER_UIE | TIM_DIER_CC1IE;
        HAL_NVIC_SetPriority(TIM8_UP_TIM13_IRQn, 15, 0);        /* nejnizsi priorita */
        HAL_NVIC_EnableIRQ(TIM8_UP_TIM13_IRQn);
        s_led_mode = mode;
        LEDT->CR1  = TIM_CR1_CEN;
        s_led_run  = 1u;
    }
    if (s_led_mode != mode) s_led_trans++;
    s_led_mode = mode;
}

static void led_status_stop(void)
{
    if (!s_led_run) return;
    LEDT->CR1  = 0u;
    LEDT->DIER = 0u;
    s_led_run  = 0u;
}

void bootled_step(uint8_t step)
{
    s_step = step;
}

void bootled_fail_n(uint8_t repeats)
{
    /* Stejny vzor jako `bootled_fail`, ale konecny pocet opakovani a NAVRAT.
     * ⚠️ Bezi z `Error_Handler` s vypnutymi preruseními, takze casovani jde
     * pres DWT (`blink_pattern`), ne pres `HAL_Delay`.
     * 🔴 Inicializace GPIO a DWT je tu POVINNA stejne jako v `bootled_fail`:
     * pri selhani pred `MX_GPIO_Init` (HSE v `SystemClock_Config`) nema LED ani
     * pipak takt a DWT necita — prvni `delay` by cekal navzdy a pristroj by
     * zustal temny, nemy a bez resetu (rev. 2.1 bez R63, 2026-12-19, L-0332). */
    led_status_stop();   /* dychani/blikani pryc: dal se LED ridi primo */
    led_gpio_init();
    beep_gpio_init();
    dwt_enable();
    for (uint8_t r = 0; r < repeats; r++) {
        blink_pattern(s_step);
        delay_ms(800);   /* mezera mezi vzory jako v `bootled_fail`, jinak splynou */
    }
}

uint8_t bootled_step_get(void)
{
    return s_step;
}


void bootled_blink_once(uint8_t count)
{
    led_gpio_init();
    beep_gpio_init();
    dwt_enable();
    blink_pattern(count);
}

void bootled_fail(void)
{
    led_status_stop();
    led_gpio_init();
    beep_gpio_init();
    dwt_enable();
    for (;;) {
        blink_pattern(s_step);
        delay_ms(800);
    }
}
