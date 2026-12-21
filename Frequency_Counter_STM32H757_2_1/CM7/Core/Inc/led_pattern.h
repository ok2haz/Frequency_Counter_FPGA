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

/* Stridu 0..255 pro dany rezim a cas. Dychani = trojuhelnik s kvadratickou gama (oko vnima jas nelinearne). */
static inline uint8_t led_pattern_duty(uint8_t mode, uint32_t t_ms)
{
    if (mode == LED_MODE_ERR)  return ((t_ms % 200u)  < 100u) ? 255u : 0u;
    if (mode == LED_MODE_WARN) return ((t_ms % 1000u) < 500u) ? 255u : 0u;
    uint32_t p   = t_ms % 3200u;
    uint32_t tri = (p < 1600u) ? p : (3200u - p);        /* 0..1600 */
    uint32_t x   = (tri * 255u) / 1600u;                 /* 0..255 */
    return (uint8_t)((x * x) / 255u);
}

#endif /* LED_PATTERN_H */
