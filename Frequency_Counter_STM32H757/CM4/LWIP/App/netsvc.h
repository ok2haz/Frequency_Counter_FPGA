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
    uint32_t freq_hz;                  /* celé Hz */
    uint16_t freq_mhz;                 /* tisiciny Hz */
    int16_t  t_ocxo, t_board;          /* °C x 100 */
    uint16_t vc_mv;
    int16_t  y_ppt;                    /* gpsdo y [ppt], saturovano */
    uint16_t flags;                    /* IPC_F_* (dolnich 16 bitu) */
    uint8_t  sats, state, cpu7, cpu4;
    uint16_t seq_lo;                   /* seq_meas mod 65536 */
    uint16_t _r;
} bb_rec_t;
_Static_assert(sizeof(bb_rec_t) == 32u, "bb_rec_t");

void netsvc_init(void);                                   /* po lwip_app_init() */
void netsvc_poll(void);                                   /* kazdou iteraci smycky (most konzole) */
void netsvc_slow(const ipc_snapshot_t *snap, uint32_t now_ms, uint32_t cpu4_pct);   /* 5 Hz; snap NULL = CM7 nepublikuje */

/** Cerna skrinka: idx-ty vzorek od nejnovejsiho (set 0 = tento beh, 1 = predchozi). NULL = neni. Vzorek je bb_rec_t (32 B, netsvc.c). */
const void *netsvc_bb_get(int set, unsigned idx, unsigned *total);
unsigned netsvc_bb_boot(int set);
#endif
