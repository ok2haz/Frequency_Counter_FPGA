/**
 * @file    tc358762.h
 * @brief   Driver pro Toshiba TC358762 DSI->DPI bridge
 *
 * Bridge je na Waveshare 43H-800480-IPS PCB, programuje se pres DSI
 * generic write (NE pres I2C). DSI Host musi byt JIZ SPUSTENY (HAL_DSI_Start),
 * predtim nez vola se tc358762_init().
 *
 * Zdroj: linux/drivers/gpu/drm/bridge/tc358762.c (Marek Vasut, 2020)
 * https://github.com/raspberrypi/linux/blob/rpi-6.6.y/drivers/gpu/drm/bridge/tc358762.c
 */
#ifndef TC358762_H
#define TC358762_H

#include "stm32h7xx_hal.h"
#include <stdbool.h>

/**
 * @brief Pocet datovych linek DSI (1 nebo 2); jediny zdroj pravdy pro host i bridge.
 * @note  Vychozi 1 (overeny stav). Zkouska se dvema: prelozit s -DDSI_LANES=2.
 *        Rychlost linky zustava 700 Mbps/lane (DSI PLL NDIV 28), tedy 2 linky = 2x kapacita
 *        proti dnesku. Bridge TC358762 podle datasheetu umi 2 linky, max 800 Mbps/lane.
 *        Jinemu displeji staci zmenit toto cislo (a pripadne NDIV, nesmi presahnout limit bridge).
 */
#ifndef DSI_LANES
#define DSI_LANES 1
#endif
/**
 * @brief Nasobitel DSI PLL (NDIV): rychlost linky = 25 MHz * NDIV / 1 / 2 [Mbps/lane]
 *        (28 = 700 Mbps, overeno; limit bridge 800). Casovani video modu v dsihost.c
 *        se skaluje podle NDIV (jsou v taktech lane byte clock).
 */
#ifndef DSI_NDIV
#define DSI_NDIV 28
#endif

/**
 * @brief Prohozeni P/N datove linky 1 v DSI hostu (WPCR0.SWDL1); 0 = beze zmeny.
 *        Jen pro zkousku, zda panel nema linku 1 zapojenou s opacnou polaritou.
 */
#ifndef DSI_D1_SWAP
#define DSI_D1_SWAP 0
#endif

#if (DSI_LANES != 1) && (DSI_LANES != 2)
#error "DSI_LANES musi byt 1 nebo 2"
#endif

/**
 * @brief  Provede 11 DSI generic writes pro inicializaci bridge.
 *         Po dokonceni teto funkce zacne bridge prevadet DSI->DPI signal
 *         a panel zacne dostavat pixely z LTDC.
 *
 * @param  hdsi  Inicializovany DSI Host handle (po HAL_DSI_Start!)
 * @return true pri uspechu
 */
bool tc358762_init(DSI_HandleTypeDef *hdsi);

/** @brief Precte 32bit registr bridge (DSI generic read, LP). @return false pri chybe DSI. */
bool tc358762_read(DSI_HandleTypeDef *hdsi, uint16_t addr, uint32_t *val);

/** @brief Vypise stav linek a hlavni registry bridge na konzoli (UART `dsi tc`). */
void tc358762_dump(DSI_HandleTypeDef *hdsi);

#endif /* TC358762_H */
