/* Ovladac vstupniho modulu v11. Viz input_module.h. NEOVERENO na hardwaru. */
#include "input_module.h"
#include <string.h>

enum { ADDR_U602 = 0x20, ADDR_U603 = 0x21, ADDR_ADS = 0x48, ADDR_TMP = 0x49, ADDR_DAC = 0x60 };
enum { IODIRA = 0x00, GPINTENB = 0x05, INTCONB = 0x09, IOCON = 0x0A, GPIOB = 0x13, OLATA = 0x14 };
enum { DAC_TH_A = 0, DAC_TH_B = 1, DAC_TH_CD = 2, DAC_VREF = 3 };

/* U602 GPA: rele po kanalech (CAL, AC, 50, X1), kanal B o 4 bity vys */
#define R_CAL(ch) (uint8_t)(0x01u << (4 * (ch)))
#define R_AC(ch)  (uint8_t)(0x02u << (4 * (ch)))
#define R_50(ch)  (uint8_t)(0x04u << (4 * (ch)))
#define R_X1(ch)  (uint8_t)(0x08u << (4 * (ch)))
/* U603 */
#define A_FLT(ch) (uint8_t)(0x01u << (ch))     /* GPA0, GPA1 */
#define A_SEL(ch) (uint8_t)(0x04u << (ch))     /* GPA2 C_SEL, GPA3 D_SEL */
#define A_RST_C   0x10u
#define A_DIV_C   0x60u                        /* GPA5 = S0, GPA6 = S1 */
#define A_OE      0x80u
#define B_RST_D   0x10u
#define B_DIV_D   0x60u
#define B_LED     0x80u

#define TRY(x) do { int e_ = (x); if (e_ < 0) return e_; } while (0)

static int wr(im_t *m, uint8_t addr, const uint8_t *buf, uint16_t len)
{
    return m->bus.write(m->bus.ctx, addr, buf, len);
}

static int reg_write(im_t *m, uint8_t addr, uint8_t reg, uint8_t val)
{
    uint8_t b[2] = { reg, val };
    return wr(m, addr, b, 2);
}

static int reg_read(im_t *m, uint8_t addr, uint8_t reg, uint8_t *buf, uint16_t len)
{
    TRY(wr(m, addr, &reg, 1));
    return m->bus.read(m->bus.ctx, addr, buf, len);
}

/* oba porty jednim prenosem */
static int olat_write(im_t *m, uint8_t addr, uint8_t a, uint8_t b)
{
    uint8_t buf[3] = { OLATA, a, b };
    return wr(m, addr, buf, 3);
}

static int exp602(im_t *m) { return olat_write(m, ADDR_U602, m->u602a, m->u602b); }
static int exp603(im_t *m) { return olat_write(m, ADDR_U603, m->u603a, m->u603b); }

/* MCP4728 multi-write: vnitrni reference 2,048 V, zisk 1, LDAC na GND; 0,5 mV/LSB */
static int dac_code(im_t *m, unsigned ch, unsigned code)
{
    uint8_t b[3] = { (uint8_t)(0x40u | (ch << 1)), (uint8_t)(0x80u | (code >> 8)), (uint8_t)code };
    return wr(m, ADDR_DAC, b, 3);
}

/* V_TH = (V_DAC - 1,024 V) / 2  ->  kod = 2048 + V_TH / 0,25 mV */
static unsigned th_code(float v)
{
    float c = 2048.0f + v * 4000.0f;
    if (c < 0.0f) c = 0.0f;
    if (c > 4095.0f) c = 4095.0f;
    return (unsigned)(c + 0.5f);
}

static int apply_thresholds(im_t *m)
{
    for (int ch = 0; ch < 2; ch++) {
        float v = m->use_prescaled[ch] ? IM_PARK_V : m->th_v[ch];
        TRY(dac_code(m, (unsigned)ch, th_code(v)));
    }
    bool cd = m->use_prescaled[IM_CH_A] || m->use_prescaled[IM_CH_B];
    return dac_code(m, DAC_TH_CD, th_code(cd ? m->th_cd_v : IM_PARK_V));
}

static uint8_t hys_bits(im_hys_t h)        /* bit0 = S1 (22k1), bit1 = S2 (6k81), bit2 = S3 (0R) */
{
    static const uint8_t t[] = { 0x0, 0x1, 0x2, 0x3, 0x4 };
    return t[h];
}

static int apply_hysteresis(im_t *m)
{
    uint8_t v = 0;
    for (int ch = 0; ch < 2; ch++) {
        int sh = 4 * ch;
        if (!m->use_prescaled[ch])
            v |= (uint8_t)(hys_bits(m->hys[ch]) << sh);
        else if (ch == IM_CH_A && m->hys[ch] != IM_HYS_0)
            v |= 0x08u;                    /* HYS_C = S4 (3,5 mV); kanal D zadne nema */
    }
    m->u602b = v;
    return exp602(m);
}

int im_init(im_t *m, const im_bus_t *bus)
{
    memset(m, 0, sizeof *m);
    m->bus = *bus;
    m->th_cd_v = 0.0f;
    m->hys[IM_CH_A] = m->hys[IM_CH_B] = IM_HYS_3M5;

    m->bus.reset_pin(m->bus.ctx, false);
    m->bus.delay_ms(m->bus.ctx, 1);
    m->bus.reset_pin(m->bus.ctx, true);
    m->bus.delay_ms(m->bus.ctx, 1);

    /* U603: DIV = 1 (/16) zapsat PRED nastavenim smeru, jinak by chvili platilo /2 */
    m->u603a = A_DIV_C;
    m->u603b = B_DIV_D;
    TRY(exp603(m));
    TRY(olat_write(m, ADDR_U602, 0, 0));
    uint8_t dir602[3] = { IODIRA, 0x00, 0x00 };
    uint8_t dir603[3] = { IODIRA, 0x00, 0x0F };
    TRY(wr(m, ADDR_U602, dir602, 3));
    TRY(wr(m, ADDR_U603, dir603, 3));
    TRY(reg_write(m, ADDR_U603, IOCON, 0x04));     /* INT jako otevreny kolektor */
    TRY(reg_write(m, ADDR_U603, INTCONB, 0x00));   /* preruseni pri zmene */
    TRY(reg_write(m, ADDR_U603, GPINTENB, 0x0F));  /* jen PG */

    /* ADS1115: ALERT/RDY jako "prevod hotov" (Hi MSB = 1, Lo MSB = 0) */
    uint8_t hi[3] = { 0x03, 0x80, 0x00 }, lo[3] = { 0x02, 0x00, 0x00 };
    TRY(wr(m, ADDR_ADS, hi, 3));
    TRY(wr(m, ADDR_ADS, lo, 3));

    TRY(dac_code(m, DAC_VREF, 2048));              /* reference prahu 1,024 V */
    TRY(apply_hysteresis(m));
    TRY(apply_thresholds(m));

    uint8_t pg;
    for (int i = 0; i < 50; i++) {                 /* zdroje nabehnou do stovek ms */
        TRY(im_read_pg(m, &pg));
        if (pg == IM_PG_OK) return 0;
        m->bus.delay_ms(m->bus.ctx, 10);
    }
    return -2;                                     /* porucha napajeni, viz im_read_pg */
}

int im_output_enable(im_t *m, bool on)
{
    m->u603a = on ? (uint8_t)(m->u603a | A_OE) : (uint8_t)(m->u603a & ~A_OE);
    return exp603(m);
}

int im_set_input(im_t *m, im_ch_t ch, const im_input_cfg_t *cfg, uint32_t *settle_ms)
{
    im_input_cfg_t c = *cfg;
    if (c.r50 && !c.allow_dc_50r) c.ac = true;     /* 50 ohm = vazba AC */

    bool ac_changed = c.ac != m->cfg[ch].ac;

    /* pri prechodu na DC nejdriv uvolnit 50 ohm, az pak K101 */
    if (!c.ac && ac_changed && m->cfg[ch].r50) {
        m->u602a &= (uint8_t)~R_50(ch);
        TRY(exp602(m));
        m->bus.delay_ms(m->bus.ctx, IM_SETTLE_RELAY_MS);
    }
    uint8_t v = m->u602a;

    /* nejdriv vazba (K101 pred K102), pak zbytek */
    v = c.ac ? (uint8_t)(v | R_AC(ch)) : (uint8_t)(v & ~R_AC(ch));
    if (c.ac && ac_changed) {
        m->u602a = v;
        TRY(exp602(m));
        m->bus.delay_ms(m->bus.ctx, IM_SETTLE_RELAY_MS);
    }
    v = c.r50 ? (uint8_t)(v | R_50(ch)) : (uint8_t)(v & ~R_50(ch));
    v = c.x1  ? (uint8_t)(v | R_X1(ch)) : (uint8_t)(v & ~R_X1(ch));
    m->u602a = v;
    TRY(exp602(m));

    m->u603a = c.filter ? (uint8_t)(m->u603a | A_FLT(ch)) : (uint8_t)(m->u603a & ~A_FLT(ch));
    TRY(exp603(m));

    m->cfg[ch] = c;
    m->tripped &= (uint8_t)~(1u << ch);
    if (settle_ms)
        *settle_ms = (ac_changed && !c.r50) ? IM_SETTLE_AC_MS : IM_SETTLE_RELAY_MS;
    return 0;
}

int im_set_threshold(im_t *m, im_ch_t ch, float volts)
{
    m->th_v[ch] = volts;
    return apply_thresholds(m);
}

int im_set_threshold_cd(im_t *m, float volts)
{
    m->th_cd_v = volts;
    return apply_thresholds(m);
}

int im_set_hysteresis(im_t *m, im_ch_t ch, im_hys_t hys)
{
    if (hys > IM_HYS_55M) return -1;
    m->hys[ch] = hys;
    return apply_hysteresis(m);
}

int im_set_cal(im_t *m, im_ch_t ch, bool on)
{
    m->u602a = on ? (uint8_t)(m->u602a | R_CAL(ch)) : (uint8_t)(m->u602a & ~R_CAL(ch));
    return exp602(m);
}

int im_select_source(im_t *m, im_ch_t ch, bool prescaled)
{
    uint8_t *rst_port = (ch == IM_CH_A) ? &m->u603a : &m->u603b;
    uint8_t rst = (ch == IM_CH_A) ? A_RST_C : B_RST_D;

    m->use_prescaled[ch] = prescaled;
    if (prescaled) {
        TRY(apply_thresholds(m));              /* primy komparator zaparkovat */
        TRY(im_set_cal(m, ch, true));          /* vstup na CAL bez signalu (generator vypnout) */
        m->u603a |= A_SEL(ch);
        *rst_port |= rst;                      /* delic bezi */
        TRY(exp603(m));
    } else {
        m->u603a &= (uint8_t)~A_SEL(ch);
        *rst_port &= (uint8_t)~rst;            /* delic v klidu */
        TRY(exp603(m));
        TRY(im_set_cal(m, ch, false));
        TRY(apply_thresholds(m));
    }
    TRY(apply_hysteresis(m));
    m->bus.delay_ms(m->bus.ctx, IM_SETTLE_RELAY_MS);
    return 0;                                  /* volajici zahodi rozpracovane okno */
}

int im_set_divider(im_t *m, im_ch_t ch, unsigned n)
{
    unsigned s;                                /* bit0 = S0, bit1 = S1 */
    switch (n) {
    case 2:  s = 0; break;
    case 4:  s = 1; break;
    case 8:  s = 2; break;
    case 16: s = 3; break;
    default: return -1;
    }
    uint8_t *port = (ch == IM_CH_A) ? &m->u603a : &m->u603b;
    uint8_t rst = (ch == IM_CH_A) ? A_RST_C : B_RST_D;
    bool running = m->use_prescaled[ch];

    *port = (uint8_t)((*port & ~A_DIV_C) | (s << 5));
    *port &= (uint8_t)~rst;
    TRY(exp603(m));
    if (running) {
        *port |= rst;
        TRY(exp603(m));
    }
    return 0;
}

/* FIRMWARE.md "Prahy deleni pro 300 MHz": nahoru nad f/N > 270 MHz, dolu pod 210 MHz */
unsigned im_divider_for(double freq_hz, unsigned n)
{
    if (n < 2 || n > 16) n = 16;
    while (n < 16 && freq_hz / n > 270e6) n *= 2;
    while (n > 2 && freq_hz / (n / 2) < 210e6) n /= 2;
    return n;
}

int im_set_led(im_t *m, bool on)
{
    m->u603b = on ? (uint8_t)(m->u603b | B_LED) : (uint8_t)(m->u603b & ~B_LED);
    return exp603(m);
}

int im_read_pg(im_t *m, uint8_t *pg)
{
    TRY(reg_read(m, ADDR_U603, GPIOB, pg, 1));
    *pg &= 0x0F;
    return 0;
}

/* single-shot, +-4,096 V, 128 SPS; blokuje asi 9 ms */
int im_read_detector_v(im_t *m, im_det_t det, float *volts)
{
    uint16_t cfg = (uint16_t)(0x8000u | ((4u + (unsigned)det) << 12) | (1u << 9) | (1u << 8) | (4u << 5));
    uint8_t b[3] = { 0x01, (uint8_t)(cfg >> 8), (uint8_t)cfg };
    uint8_t r[2];
    TRY(wr(m, ADDR_ADS, b, 3));
    m->bus.delay_ms(m->bus.ctx, 9);
    TRY(reg_read(m, ADDR_ADS, 0x00, r, 2));
    *volts = (float)(int16_t)((r[0] << 8) | r[1]) * 125e-6f;
    return 0;
}

float im_detector_dbm(const im_t *m, im_det_t det, float v)
{
    if (det <= IM_DET_B) {                     /* AD8307 na vystupu bufferu */
        float buf = v / 0.025f - 84.0f + 18.0f;
        return buf + (m->cfg[det].x1 ? 0.2f : 19.4f);
    }
    /* AD8317: vystup klesa s vykonem (1,40 V pri -50 dBm, 0,35 V pri 0 dBm), odbocka -16,05 dB */
    return (1.40f - v) / 0.021f - 50.0f + 16.05f;
}

/* FIRMWARE.md: v 50 ohm x1 od +10 dBm prepnout na /10, nad +24 dBm uvolnit K102 */
int im_protect_poll(im_t *m, im_ch_t ch, float *dbm)
{
    float v, p;
    if (!m->cfg[ch].r50) return 0;
    TRY(im_read_detector_v(m, (im_det_t)ch, &v));
    p = im_detector_dbm(m, (im_det_t)ch, v);

    if (m->cfg[ch].x1 && p >= 10.0f) {
        m->u602a &= (uint8_t)~R_X1(ch);
        m->cfg[ch].x1 = false;
        TRY(exp602(m));
        m->bus.delay_ms(m->bus.ctx, 4);
        TRY(im_read_detector_v(m, (im_det_t)ch, &v));
        p = im_detector_dbm(m, (im_det_t)ch, v);
    }
    if (p > 24.0f) {
        m->u602a &= (uint8_t)~R_50(ch);
        m->cfg[ch].r50 = false;
        m->tripped |= (uint8_t)(1u << ch);
        TRY(exp602(m));
    }
    if (dbm) *dbm = p;
    return 0;
}

int im_read_temp_c(im_t *m, float *deg)
{
    uint8_t r[2];
    TRY(reg_read(m, ADDR_TMP, 0x00, r, 2));
    *deg = (float)(int16_t)((r[0] << 8) | r[1]) * 0.0078125f;
    return 0;
}
