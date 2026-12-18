/**
  * @file    netsvc.h
  * @brief   Sitove sluzby CM4 (telnet, NTP, InfluxDB, syslog, MQTT, cerna skrinka) -- viz netsvc.c.
  */
#ifndef NETSVC_CM4_H
#define NETSVC_CM4_H
#include <stdint.h>
#include "ipc_cm4.h"

typedef struct {                       /* 32 B */
    uint32_t up_s;                     /* uptime CM7 [s], 0 = CM7 nepublikoval */
    uint32_t unix_s;                   /* UTC, 0 = nezname */
    uint32_t freq_hz;                  /* kanal A: cele Hz */
    uint32_t freq_b_hz;                /* kanal B: cele Hz (platne jen s bb_b_ok) */
    uint32_t pk;                       /* bity 0..9 tisiciny Hz A, 10..19 tisiciny Hz B, 20..22 stav GPSDO, 23..27 druzice, 28 B platne */
    int16_t  t_ocxo, t_board;          /* °C x 100 */
    uint16_t vc_mv;
    int16_t  y_ppt;                    /* gpsdo y [ppt], saturovano */
    uint16_t flags;                    /* IPC_F_* (dolnich 16 bitu) */
    uint8_t  cpu7, cpu4;
} bb_rec_t;
#define BB_MHZ_A(r)  ((unsigned)((r)->pk & 0x3FFu))
#define BB_MHZ_B(r)  ((unsigned)(((r)->pk >> 10) & 0x3FFu))
#define BB_STATE(r)  ((unsigned)(((r)->pk >> 20) & 0x7u))
#define BB_SATS(r)   ((unsigned)(((r)->pk >> 23) & 0x1Fu))
#define BB_B_OK(r)   ((unsigned)(((r)->pk >> 28) & 1u))
_Static_assert(sizeof(bb_rec_t) == 32u, "bb_rec_t");

void netsvc_init(void);                                   /* po lwip_app_init() */
void netsvc_poll(void);                                   /* kazdou iteraci smycky (most konzole) */
void netsvc_slow(const ipc_snapshot_t *snap, uint32_t now_ms, uint32_t cpu4_pct);   /* 5 Hz; snap NULL = CM7 nepublikuje */

/** Cerna skrinka: idx-ty vzorek od nejnovejsiho (set 0 = tento beh, 1 = predchozi). NULL = neni. Vzorek je bb_rec_t (32 B, netsvc.c). */
/** Posledni znamy kmitocet kanalu ch (0 = A, 1 = B) [Hz]; 0 = neni (starsi nez 10 s nebo nemereny). */
/** Nejmensi dosud zbyly zasobnik CM4 [B] (vyplneni vzorem pri startu, hledani prvniho zmeneneho slova od konce haldy). */
unsigned netsvc_stack_free(void);
double netsvc_freq_hz(unsigned ch, uint32_t now_ms);
const void *netsvc_bb_get(int set, unsigned idx, unsigned *total);
unsigned netsvc_bb_boot(int set);
#endif
