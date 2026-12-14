/* Ovladac vstupniho modulu v11 (I2C2 desky STM, J601).
 * Kostra podle ../FIRMWARE.md "Aktualni stav" a ../ZAPOJENI.md; NEOVERENO na hardwaru.
 * Nezavisly na HAL: sbernici, zpozdeni a RESET dodava volajici (im_bus_t).
 * Neni thread-safe: volat z jednoho tasku. Funkce vraci 0 = OK, zaporne = chyba.
 */
#ifndef INPUT_MODULE_H
#define INPUT_MODULE_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int  (*write)(void *ctx, uint8_t addr7, const uint8_t *buf, uint16_t len);
    int  (*read)(void *ctx, uint8_t addr7, uint8_t *buf, uint16_t len);
    void (*delay_ms)(void *ctx, uint32_t ms);
    void (*reset_pin)(void *ctx, bool level);      /* J601.7, false = reset expanderu */
    void *ctx;
} im_bus_t;

typedef enum { IM_CH_A = 0, IM_CH_B = 1 } im_ch_t;     /* C patri do A, D do B */
typedef enum { IM_DET_A = 0, IM_DET_B, IM_DET_C, IM_DET_D } im_det_t;
typedef enum { IM_HYS_0 = 0, IM_HYS_3M5, IM_HYS_16M, IM_HYS_21M, IM_HYS_55M } im_hys_t;

typedef struct {
    bool ac;            /* vazba AC (K101) */
    bool r50;           /* zakonceni 50 ohm (K102) */
    bool x1;            /* false = delic /10 (vychozi) */
    bool filter;        /* dolni propust (K105/K205) */
    bool allow_dc_50r;  /* jen na vyslovnou volbu uzivatele: DC vazba v 50 ohm, max. +-5 V */
} im_input_cfg_t;

typedef struct {
    im_bus_t bus;
    uint8_t  u602a, u602b, u603a, u603b;   /* stinove OLAT */
    float    th_v[2];                      /* prah primych vstupu A, B [V za delicem] */
    float    th_cd_v;                      /* spolecny prah C, D [V] */
    im_hys_t hys[2];
    bool     use_prescaled[2];             /* true = C (resp. D) misto A (resp. B) */
    im_input_cfg_t cfg[2];
    uint8_t  tripped;                      /* bit0 A, bit1 B: ochrana 50 ohm zasahla */
} im_t;

#define IM_PARK_V          0.5f            /* prah, pri kterem komparator stoji */
#define IM_PG_OK           0x03            /* PG_5V3, PG_3V3 = 1; PG_A, PG_B = 0 */
#define IM_SETTLE_RELAY_MS 5u
#define IM_SETTLE_AC_MS    5000u           /* po prepnuti vazby v 1 Mohm */

int  im_init(im_t *m, const im_bus_t *bus);          /* vystupy do FPGA zustanou vypnute */
int  im_output_enable(im_t *m, bool on);             /* az po nastaveni prahu a hystereze */
int  im_set_input(im_t *m, im_ch_t ch, const im_input_cfg_t *cfg, uint32_t *settle_ms);
int  im_set_threshold(im_t *m, im_ch_t ch, float volts);
int  im_set_threshold_cd(im_t *m, float volts);
int  im_set_hysteresis(im_t *m, im_ch_t ch, im_hys_t hys);
int  im_select_source(im_t *m, im_ch_t ch, bool prescaled);
int  im_set_divider(im_t *m, im_ch_t ch, unsigned n);  /* 2, 4, 8, 16 */
unsigned im_divider_for(double freq_hz, unsigned current_n);
int  im_set_cal(im_t *m, im_ch_t ch, bool on);
int  im_set_led(im_t *m, bool on);
int  im_read_pg(im_t *m, uint8_t *pg);               /* ocekavano IM_PG_OK */
int  im_read_detector_v(im_t *m, im_det_t det, float *volts);
float im_detector_dbm(const im_t *m, im_det_t det, float volts);  /* na konektoru, typ. bez kalibrace */
int  im_protect_poll(im_t *m, im_ch_t ch, float *dbm);  /* volat opakovane v rezimu 50 ohm */
int  im_read_temp_c(im_t *m, float *deg);

#endif
