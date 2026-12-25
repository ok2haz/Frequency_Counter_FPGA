#ifndef FUSB302_H
#define FUSB302_H
/**
 * @file    fusb302.h
 * @brief   Radic USB-C FUSB302B (U11, I2C4 0x24) na desce STM rev. 2.1: rozpoznani protistrany podle CC,
 *          orientace konektoru a spinani VBUS pres U13 (TPS2065C).
 *
 * @details Role se voli AUTOMATICKY podle zakonceni protistrany (STATUS #424, etapa 2):
 *          - protistrana ma Rp (PC, nabijecka)   -> my jsme SINK = zarizeni USB (konzole CDC jako dnes), VBUS dava ona;
 *          - protistrana ma Rd (flash, klavesnice) -> my jsme SOURCE = zapneme VBUS 5 V (PI3), host USB je etapa 3;
 *          - Ra/Ra (audio prislusenstvi)           -> jen se hlasi, nic se nespina.
 *          Hledani dela FUSB302 sam (hardwarove stridani Rp/Rd, rezim DRP); firmware jen cte vysledek (STATUS1A.TOGSS),
 *          overi zakonceni komparatorem MDAC a hlida odpojeni (SOURCE: CC nad 1,6 V; SINK: zmizi VBUS).
 *          Bezpecnost VBUS: zapne se jen pri overenem Rd a kdyz VBUS uz nikdo jiny nedava (VBUSOK = 0); /FLT (PI8)
 *          ho okamzite vypne, po 3 nadproudech se zdroj zablokuje (rezim jen SINK, `usbc mode drp` = znovu).
 *          Kdyz pri startu VBUS uz je (PC pripojene), nic se nestrida a zakonceni Rd zustava -> konzole CDC nespadne.
 *
 * @note    Vlakno: `fusb302_tick()` vola VYHRADNE SensorsTask (10 Hz), sbernici bere pod `i2c4MutexHandle`
 *          (400 kHz, jako TMP117; FUSB302 zvlada 1 MHz). Pri `i2cspeed` (`g_i2c4_sweep`) se na sbernici nesaha.
 *          Zadny printf (maly zasobnik SensorsTasku) - stav a posledni udalosti cte UART `usbc`.
 *          INT_N = PI0 (vnitrni pull-up); kdyz by nefungoval, stav se precte i bez nej 1x za sekundu.
 */
#include <stdint.h>

/* Stav automatu (`usbc_status_t.state`). */
#define USBC_ST_ABSENT    0u   /* radic neodpovida (zkousi se znovu 1x/s) */
#define USBC_ST_TOGGLE    1u   /* nic pripojeno, FUSB302 stridave hleda Rp/Rd */
#define USBC_ST_SRC_DEB   2u   /* nalezeno Rd, overovani (~200 ms) pred zapnutim VBUS */
#define USBC_ST_SRC       3u   /* SOURCE: VBUS zapnut, protistrana = zarizeni USB */
#define USBC_ST_SNK_WAIT  4u   /* nalezeno Rp, ceka se na VBUS od protistrany */
#define USBC_ST_SNK       5u   /* SINK: protistrana = host/zdroj (PC), my = zarizeni */
#define USBC_ST_AUDIO     6u   /* audio prislusenstvi (Ra/Ra) */
#define USBC_ST_COOL      7u   /* po odpojeni / nadproudu: VBUS vypnut, ceka se na vybiti */

/* Pozadavky z UART (`fusb302_request`), provede je SensorsTask v dalsim tiku. */
#define USBC_REQ_DRP      1u   /* automaticka role (vychozi je jen SINK, viz USBC_DEFAULT_SNK) */
#define USBC_REQ_SNK      2u   /* jen SINK - VBUS se nikdy nezapne */
#define USBC_REQ_RESET    3u   /* znovu inicializovat radic */

typedef struct {
    uint8_t  state;        /* USBC_ST_* */
    uint8_t  dev_id;       /* registr 0x01 (verze, varianta, revize) */
    uint8_t  cc;           /* orientace: 0 = nic, 1 = CC1, 2 = CC2 */
    uint8_t  rp;           /* SINK: nabizeny proud protistrany BC_LVL 0..3 (1 = vychozi USB, 2 = 1,5 A, 3 = 3,0 A) */
    uint8_t  vbus_ok;      /* FUSB302 STATUS0.VBUSOK (VBUS nad ~4 V) */
    uint8_t  vbus_en;      /* PI3 = EN spinace U13 */
    uint8_t  flt;          /* /FLT (PI8) aktivni pri poslednim tiku */
    uint8_t  snk_only;     /* 1 = rezim jen SINK (rucne nebo po 3 nadproudech) */
    uint8_t  flt_lock;     /* 1 = zdroj zablokovan po 3 nadproudech */
    uint8_t  st0, st1a;    /* posledni STATUS0 / STATUS1A */
    uint32_t attach, detach, flt_cnt, i2c_err, int_cnt, probe_fail, vbus_conflict, vbus_low;
    uint32_t since_ms;     /* HAL_GetTick vstupu do stavu */
} usbc_status_t;

/* Posledni udalosti (UART `usbc`), nejnovejsi posledni. */
#define USBC_EV_N  8u
typedef struct { uint32_t t_ms; uint8_t code, arg; } usbc_event_t;
#define USBC_EV_INIT      1u   /* arg: 0 = nic, 1 = pri startu uz VBUS, 2 = Rp bez VBUS (obe bez stridani) */
#define USBC_EV_ATT_SRC   2u   /* arg: CC */
#define USBC_EV_ATT_SNK   3u   /* arg: CC | rp << 4 */
#define USBC_EV_DETACH    4u   /* arg: predchozi stav */
#define USBC_EV_FAULT     5u   /* arg: pocet nadproudu za sebou */
#define USBC_EV_AUDIO     6u
#define USBC_EV_CONFLICT  7u   /* Rd nalezeno, ale VBUS uz nekdo dava -> nezapnuto */
#define USBC_EV_NOVBUS    8u   /* Rp nalezeno, VBUS neprisel do 1 s */
#define USBC_EV_LOST      9u   /* radic prestal odpovidat */

void        fusb302_tick(void);
void        fusb302_get(usbc_status_t *out);
int         fusb302_events(usbc_event_t *out, int max);       /* vrati pocet, nejstarsi prvni */
void        fusb302_request(uint8_t req);
const char *fusb302_state_name(uint8_t st);
const char *fusb302_event_name(uint8_t code);
/* Vypis registru pro UART (bere mutex I2C4 sam): r01[16] = 0x01..0x10, st[4] = 0x3C, 0x3D, 0x40, 0x41.
 * Registry preruseni se zamerne NECTOU (cteni je maze a automat by o udalost prisel). 1 = OK. */
int         fusb302_regs(uint8_t r01[16], uint8_t st[4]);

#endif /* FUSB302_H */
