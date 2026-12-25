#ifndef BOARD_REV_H
#define BOARD_REV_H
/**
 * @file    board_rev.h
 * @brief   Revize desky STM, pro kterou je firmware prelozeny.
 *
 * @details Projekt `Frequency_Counter_STM32H757_2_1` je kopie projektu desky rev. 2.0
 *          (`Frequency_Counter_STM32H757`, 2026-12-19). Rozdily rev. 2.1, na kterych firmware
 *          zalezi (STATUS #423, docs/MERENI_A_KALIBRACE.md „Oziveni desky STM rev. 2.1“):
 *          - detekce SD karty: PI10 (rev. 2.0 PE3), `datalog_sd.c`;
 *          - VBAT bez diody D3: vychozi korekce 0 mV (rev. 2.0 75,6 mV), `calib.c`;
 *          - VDD12DSI napaji vnejsi LDO U10 (TPS7A2412), VCAPDSI neni spojen s VDD12DSI:
 *            vnitrni regulator DSI ale musi zustat ZAPNUTY - napaji DSI PLL pres VCAPDSI
 *            (zmereno 2026-12-19, L-0333), `dsihost.c`;
 *          - USB-C: EN spinace VBUS U13 = PI3 (v log. 0 hned po startu), /FLT = PI8,
 *            INT_N radice FUSB302 U11 = PI0 (I2C4), `main.c` SysInit; role podle CC a VBUS `fusb302.c`;
 *          - druhy cip SDRAM U3 (SDNE1/SDCKE1 = PB6/PB5) s detekci, `fmc.c`, `sdram_map.h`.
 *          Ciselne hodnoty: `HW_REV_STM` = 10 x revize (20 = rev. 2.0, 21 = rev. 2.1).
 */
#define HW_REV_STM   21
#define HW_REV_TEXT  "2.1"

#endif /* BOARD_REV_H */
