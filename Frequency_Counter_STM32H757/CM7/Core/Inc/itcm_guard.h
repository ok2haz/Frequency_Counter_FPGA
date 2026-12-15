/**
  ******************************************************************************
  * @file    itcm_guard.h
  * @brief   Kanarek v ITCM: hlidac zapisu pres nulovy ukazatel (implementace ve freertos.c).
  * @details ITCM (64 kB) lezi od adresy 0x00000000 a obraz do ni nic neumistuje (STATUS #320).
  *          Zapis pres nulovy ukazatel (`p->pole` s p == NULL) proto nespadne do chyby, ale tise
  *          zapise do ITCM — chyba v kodu by tak zustala neviditelna. Hlidac ITCM pri startu
  *          defaultTasku vyplni vzorem zavislym na adrese, 1x za sekundu ji celou zkontroluje
  *          (16 384 slov, radove 100 us) a kazde poskozene slovo spocita, zapise udalost do trvaleho
  *          zaznamniku chyb (`ERRLOG_K_ITCM`) a vzor obnovi, aby byl videt i pristi zapis.
  * @note    Zachyti jen ZAPISY: cteni pres nulovy ukazatel vrati obsah ITCM a projde bez chyby.
  *          Zapisy pred `itcm_guard_init` (bring-up pred schedulerem) nevidi. DMA (krome MDMA)
  *          ani CM4 do ITCM nedosahnou, takze poskozeni muze zpusobit jen kod CM7.
  * @note    Kdyby se ITCM nekdy pouzila na kod nebo data, musi zacatek zustat volny (zapis pres
  *          NULL by jinak prepsal kod) a hlidac se zuzi na tuto volnou cast.
  ******************************************************************************
  */
#ifndef ITCM_GUARD_H
#define ITCM_GUARD_H

#include <stdint.h>

#define ITCM_GUARD_OFF   0u   /* jeste nezapnut */
#define ITCM_GUARD_ON    1u   /* hlida */
#define ITCM_GUARD_FAIL  2u   /* ITCM vypnuta nebo se zapsany vzor neprecetl zpet */

/** Vyplni ITCM vzorem a zapne hlidani. Vola defaultTask jednou pred hlavni smyckou. */
void itcm_guard_init(void);

/** Kontrola cele ITCM; vola defaultTask v kazdem pruchodu smyckou, throttle 1 s je uvnitr. */
void itcm_guard_tick(void);

/** UART `itcm test`: zapise 0xDEADBEEF na adresu 0x00000004 (jako `p->pole` s p == NULL a polem
 *  na offsetu 4). Nalez se v zaznamniku chyb oznaci "test". */
void itcm_guard_inject(void);

/** Stav hlidace (ITCM_GUARD_*). */
uint8_t itcm_guard_state(void);

/** Radek `ITCM KANAREK:` pro UART `status` a `itcm` (printf, jen z UartTasku). */
void itcm_guard_print(void);

extern volatile uint32_t g_itcm_hits;        /* kontrol, pri kterych byl vzor poskozen */
extern volatile uint32_t g_itcm_words;       /* poskozenych slov celkem od startu */
extern volatile uint32_t g_itcm_first_addr;  /* prvni nalez: nejnizsi poskozena adresa */
extern volatile uint32_t g_itcm_first_val;   /* prvni nalez: hodnota, ktera tam byla */
extern volatile uint32_t g_itcm_first_up_s;  /* prvni nalez: uptime [s] */
extern volatile uint32_t g_itcm_last_addr;   /* posledni nalez: nejnizsi poskozena adresa */
extern volatile uint32_t g_itcm_last_up_s;   /* posledni nalez: uptime [s] */

#endif /* ITCM_GUARD_H */
