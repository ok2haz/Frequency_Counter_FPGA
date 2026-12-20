/**
  ******************************************************************************
  * @file    netsvc.h
  * @brief   Sitove sluzby CM4 -- strana CM7: nastaveni, konzole pres sit, udalosti, kotva casu.
  * @details CM4 (lwIP) provozuje telnet konzoli, NTP server, odesilani do InfluxDB / syslogu / MQTT a staticky IP.
  *          CM7 tyto sluzby jen NASTAVUJE (UART `net ...`, persist v syscfg) a poskytuje jim data pres sdilenou pamet
  *          (bloky `netcfg`, `netst`, `con`, `evt`, `tm` v `ipc_shared.h`, IPC v34). Implementace je v `ipc.c`
  *          (sekce "v34") -- novy `.c` by se bez Close/Open Project nedostal do buildu.
  * @note    Vsechny funkce volej z `defaultTask`, krome `netsvc_con_tee` (libovolny task, pouziva `_write`) a
  *          `netsvc_con_take_line` (UartTask).
  ******************************************************************************
  */
#ifndef NETSVC_H
#define NETSVC_H

#include <stdint.h>
#include <stddef.h>
#include "ipc_shared.h"

/** Nastaveni sluzeb (krome DHCP/staticke IP, ta zustava v `g_net_*` z okna SIT). Persistuje syscfg. */
typedef struct {
    uint8_t      flags;              /* IPC_NET_FL_* */
    int16_t      ntp_offset_ms;      /* korekce NTP casu [ms] */
    ipc_target_t influx, syslog, mqtt;
    char         mqtt_user[16];
    char         mqtt_pass[16];
} netsvc_cfg_t;
extern netsvc_cfg_t g_netsvc;

/** Zapne TIM5 (1 MHz, 32 bit, sdileny s CM4 jako zdroj casu) a nastavi vychozi hodnoty. Jednou pred hlavni smyckou defaultTasku. */
void netsvc_init(void);

/** Kazdy pruchod hlavni smyckou defaultTasku: kotva casu (10x/s), nastaveni (2x/s), radky z konzole pres sit. */
void netsvc_tick(void);

/** Zkopiruje vystup konzole do kruhoveho bufferu pro klienta site (jen kdyz je relace prihlasena). Neblokuje; z UartTasku pri
 *  plnem bufferu chvili ceka. Volá `_write` (main.c). */
void netsvc_con_tee(const uint8_t *p, uint32_t n);

/** UartTask: vezme radek poslany klientem site (bez koncoveho \n, 0-ukonceny, nejvyse n-1 znaku). 1 = radek je v `buf`, 0 = zadny. */
int  netsvc_con_take_line(char *buf, size_t n);

/** 1 = prikaz je po siti zakazan (nici HW nebo data; jen z USB). */
int  netsvc_cmd_denied(const char *line);

/** Udalost pro syslog a MQTT (hotova veta). Volat jen z `defaultTask` (jediny zapisovatel ringu). */
void netsvc_evt_put(uint8_t kind, uint8_t sev, uint32_t t_unix, const char *text);

/** Delka kabelu / zavada pro kartu SIT (v37): text do `b`, vraci 0 info, 1 upozorneni, 2 zavada, -1 bez dat.
 *  `link_up` a `speed` [Mbit] z `ipc_cm4_net`. */
int ipc_eth_cable_text(char *b, unsigned n, int link_up, unsigned speed);
/** Vysledek posledniho TDR po parech (v38, okno SIT > DIAGNOSTIKA). */
void ipc_eth_tdr_pairs_text(char *b, unsigned n);

/** UART `net ...`: zpracuje argumenty za slovem `net` (viz napoveda ve vystupu). */
void netsvc_uart_cmd(const char *args);

/** Radek(y) stavu sluzeb (UART `net`, `status`). */
void netsvc_print_status(void);

/** Jednoradkovy souhrn pro `status`. */
void netsvc_print_brief(void);

/** 1 = vystup konzole se docasne netee do site (echo Enteru u radku, ktery klient uz vidi). UartTask. */
void netsvc_con_mute(int m);

/** Rozbor "a.b.c.d[:port]" na cil (port se bere z `defport`, kdyz chybi). 1 = platne. */
int  netsvc_parse_target(const char *s, ipc_target_t *t, uint16_t defport);

/** Aktualni UTC okamzik z RTC [s] + zlomek [us] a hodnota TIM5 v tomtez okamziku; 1 = RTC srovnane z GPS. rtc.c, jen z defaultTasku. */
int  rtc_time_anchor(uint32_t *unix_s, uint32_t *frac_us, uint32_t *tick_us);

#endif /* NETSVC_H */
