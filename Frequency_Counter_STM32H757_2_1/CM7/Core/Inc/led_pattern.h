/**
 * @file    led_pattern.h
 * @brief   Vzor stavove LED (D1 na CM7, D2 na CM4): dychani = zdravy provoz, blikani = varovani / chyba.
 * @details Cista logika bez HW, sdilena obema jadry (CM4 ji vkládá relativním include jako `ipc_shared.h`).
 *          Vstup: rezim a cas [ms] od startu, vystup: stridu 0..255. Obe jadra ji vyhodnocuji v obsluze casovace
 *          s NEJNIZSI prioritou preruseni (viz `led_status_*` v bootled.c a `led2_*` v CM4 tim.c).
 * @note    Boot POST (`bootled_fail`, N bliknuti + pipani) tohle NEMENI: bezi z `Error_Handler` s vypnutymi preruseními
 *          a casovac se pred nim zastavi. Dychani se spousti az z defaultTasku po startu scheduleru.
 */
#ifndef LED_PATTERN_H
#define LED_PATTERN_H
#include <stdint.h>

#define LED_MODE_OK    0u   /* zdravy provoz: plynule dychani, perioda 3,2 s */
#define LED_MODE_WARN  1u   /* varovani (ztrata GPS, prahovy monitor): blikani 1 Hz */
#define LED_MODE_ERR   2u   /* chyba (ztrata signalu, reference, druhe jadro mlci): blikani 5 Hz */

/* Perioda PWM = 5 ms (casovac 1 MHz, ARR 4999), `CCR1` = delka pulzu v us (0..5000; 5000 = trvale svit). */
#define LED_PWM_PERIOD_US   5000u
#define LED_PWM_MIN_US      30u    /* nejkratsi pulz, ktery se vubec vysila (kratsi by zmizel v jitteru preruseni) */

/* Stridu 0..65535 pro dany rezim a cas. Dychani = trojuhelnik s kvadratickou gama (oko vnima jas nelinearne). */
static inline uint16_t led_pattern_duty16(uint8_t mode, uint32_t t_ms)
{
    if (mode == LED_MODE_ERR)  return ((t_ms % 200u)  < 100u) ? 65535u : 0u;
    if (mode == LED_MODE_WARN) return ((t_ms % 1000u) < 500u) ? 65535u : 0u;
    uint32_t p   = t_ms % 3200u;
    uint32_t tri = (p < 1600u) ? p : (3200u - p);        /* 0..1600 */
    uint32_t d   = (tri * tri * 1024u) / 40000u;         /* 0..65536 */
    return (uint16_t)((d > 65535u) ? 65535u : d);
}

/* Stav generatoru pulzu pro obsluhu casovace (jedno volani za periodu 5 ms). */
typedef struct {
    uint8_t  div;        /* delic: vzor se prepocita kazdych 8 period = 40 ms */
    uint32_t t_ms;       /* cas vzoru */
    uint32_t target_q8;  /* cilova delka pulzu [us] * 256 */
    uint32_t acc_q8;     /* akumulator pro slabe jasy */
} led_pwm_t;

/* Vrati delku pulzu pro dalsi periodu v us (0 = zadny pulz, LED_PWM_PERIOD_US = trvale svit).
 * 🔴 Pod `LED_PWM_MIN_US` se pulz NEZKRACUJE (v jitteru preruseni by se jas chaoticky menil a LED by u nejnizsiho
 * jasu "problikavala"), ale vysila se jen v ulomku period (akumulator, hustotni modulace) — prumerny jas je spravny,
 * kazdy pulz ma stabilni delku. Gama je pocitana v 16 bitech, takze u dna nevznikaji velke skoky (drive 8 bitu: 0 -> 1
 * z 255 = viditelny skok uprostred dychani). */
static inline uint32_t led_pwm_next(led_pwm_t *s, uint8_t mode)
{
    if (++s->div >= 8u) {
        s->div = 0u;
        s->t_ms += 40u;
        s->target_q8 = ((uint32_t)led_pattern_duty16(mode, s->t_ms) * LED_PWM_PERIOD_US) >> 8;
    }
    if (s->target_q8 >= (LED_PWM_PERIOD_US - 10u) * 256u) { s->acc_q8 = 0u; return LED_PWM_PERIOD_US; }
    if (s->target_q8 >= LED_PWM_MIN_US * 256u)            { s->acc_q8 = 0u; return s->target_q8 >> 8; }
    s->acc_q8 += s->target_q8;
    if (s->acc_q8 >= LED_PWM_MIN_US * 256u) { s->acc_q8 -= LED_PWM_MIN_US * 256u; return LED_PWM_MIN_US; }
    return 0u;
}

#endif /* LED_PATTERN_H */
