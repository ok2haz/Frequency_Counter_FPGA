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
#define LED_PWM_MIN_US      100u   /* nejkratsi pulz, ktery se vubec vysila (kratsi by zmizel v jitteru preruseni) */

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
    uint8_t  div;        /* (nepouzito od v1.5.14, ponechano kvuli rozlozeni struktury) */
    uint16_t min_us;     /* nejmensi pulz dychani [us]; 0 = vychozi LED_PWM_MIN_US (CM4 ma vetsi: zpozdeni obsluhy desitky us) */
    uint32_t t_ms;       /* cas vzoru */
    uint32_t target_q8;  /* cilova delka pulzu [us] * 256 */
} led_pwm_t;

/* Vrati delku pulzu pro dalsi periodu v us (0 = zadny pulz, LED_PWM_PERIOD_US = trvale svit).
 * 🔴 Dychani (OK) NIKDY nekleso pod `LED_PWM_MIN_US` (slaby zbytkovy svit ~0,6 %), misto aby se vypnulo. Duvod: pulz kratsi nez
 * ~30 us se v jitteru preruseni chaoticky meni, a vypinat/zapinat LED na dne (ani skokem, ani hustotni modulaci pulzu
 * v ulomku period — ta davala viditelne blikani ~6 Hz) se u nejnizsiho jasu projevi jako problikavani. Varovani/chyba
 * (blikani) potrebuji skutecne nuly a plny svit, ty se nemeni. Gama je ve 16 bitech, takze nahoru od dna jsou kroky jemne. */
static inline uint32_t led_pwm_next(led_pwm_t *s, uint8_t mode, uint32_t now_ms)
{
    /* 🔴 Vzor se prepocita KAZDOU periodu (5 ms), ne po 40 ms: u dna je gama kvadraticka, takze relativni skok jasu mezi
     * dvema kroky je 2*dt/t — pri 40 ms to u dna davalo +40...+100 % na krok (viditelne „skokove problikne"), pri 5 ms jen
     * jednotky procent. Zpozdeni obsluhy se zmerilo (UART `led`): nejvetsi 7 us, tedy PWM samo problikavani nedela. */
    s->t_ms = now_ms;   /* realny cas v ms (CM7: HAL_GetTick, CM4: citac DWT), ne pocet period casovace: obe jadra dychaji stejne rychle
                         * bez ohledu na presny kmitocet casovace a zpozdeni obsluhy (v1.5.16) */
    s->target_q8 = ((uint32_t)led_pattern_duty16(mode, s->t_ms) * LED_PWM_PERIOD_US) >> 8;
    if (s->target_q8 >= (LED_PWM_PERIOD_US - 10u) * 256u) return LED_PWM_PERIOD_US;
    uint32_t us = s->target_q8 >> 8;
    uint32_t mn = s->min_us ? s->min_us : LED_PWM_MIN_US;
    if (mode == LED_MODE_OK && us < mn) us = mn;
    return us;
}

#endif /* LED_PATTERN_H */
