/**
 * @file    fusb302.c
 * @brief   Radic USB-C FUSB302B (U11) na desce STM rev. 2.1 - automat role podle CC a spinani VBUS.
 *
 * @details Popis chovani a pravidla vlaken jsou v fusb302.h. Registry podle datasheetu onsemi FUSB302B
 *          (mapa registru 0x01..0x43). Prahy komparatoru MDAC pro zdroj s proudem "vychozi USB" (80 uA):
 *          Ra < 0,2 V < Rd < 1,6 V < otevreno; MDAC kod = mV / 42 - 1.
 *
 * @note    Prekladat jen pro rev. 2.1 (`HW_REV_STM` >= 21); na rev. 2.0 radic na desce neni.
 */
#include "board_rev.h"
#if HW_REV_STM >= 21
#include "fusb302.h"
#include "main.h"
#include "i2c.h"
#include "cmsis_os2.h"
#include "freertos_shared.h"   /* i2c4MutexHandle, g_i2c4_sweep */
#include <string.h>

#define FUSB_ADDR8     (0x24u << 1)    /* varianta B10 (overeno `scanner` 2026-12-19) */

#define R_DEVID        0x01u
#define R_SW0          0x02u
#define R_MEASURE      0x04u
#define R_CTRL0        0x06u
#define R_CTRL2        0x08u
#define R_MASK         0x0Au
#define R_POWER        0x0Bu
#define R_RESET        0x0Cu
#define R_MASKA        0x0Eu
#define R_MASKB        0x0Fu
#define R_STATUS0A     0x3Cu           /* blok 0x3C..0x42: STATUS0A, STATUS1A, INTA, INTB, STATUS0, STATUS1, INT */

#define SW0_PDWN1      0x01u
#define SW0_PDWN2      0x02u
#define SW0_MEAS_CC1   0x04u
#define SW0_MEAS_CC2   0x08u
#define SW0_PU_EN1     0x40u
#define SW0_PU_EN2     0x80u
#define SW0_MEAS(cc)   (((cc) == 2u) ? SW0_MEAS_CC2 : SW0_MEAS_CC1)

#define CTRL2_TOGGLE   0x01u
#define CTRL2_DRP      0x02u           /* MODE = 01 */
#define CTRL2_SNK      0x04u           /* MODE = 10 (hleda jen Rp) */

#define ST0_VBUSOK     0x80u
#define ST0_COMP       0x20u
#define ST0_BCLVL      0x03u

#define MDAC_MV(mv)    ((uint8_t)((mv) / 42u - 1u))
#define MDAC_RA        MDAC_MV(210u)   /* nad 0,21 V = neni Ra */
#define MDAC_OPEN      MDAC_MV(1596u)  /* nad 1,6 V = otevreno (nic nepripojeno) */

#define POLL_IDLE_MS   1000u           /* cteni stavu bez preruseni (pojistka, kdyby INT_N nefungoval) */
#define SNK_VBUS_MS    1000u           /* po nalezeni Rp ceka na VBUS tolik, pak plati Rp samo */
#define VBUS_SETTLE_MS 10u             /* po zapnuti mericich bloku (POWER) neni VBUSOK hned platny */
/* Vychozi rezim po startu: 1 = jen SINK (Rd drzeno trvale, VBUS se nezapina). DRP se zapina `usbc mode drp`.
 * Duvod: zkouska 2026-12-19 - DRP stridani odpojilo PC a konzole USB CDC zmizela (VBUS se cetl drive, nez
 * byl platny). Dokud neni zdroj overeny na HW, nesmi automat sahat na roli, ze ktere bezi konzole. */
#define USBC_DEFAULT_SNK 1u
#define COOL_MS        500u            /* po odpojeni zdroje: vybiti VBUS pred dalsim hledanim */
#define FAULT_COOL_MS  2000u
#define FAULT_LIMIT    3u              /* tolik nadproudu bez 60 s klidu -> zdroj zablokovan */

static usbc_status_t     s;
static usbc_event_t      s_ev[USBC_EV_N];
static uint32_t          s_ev_n;
static volatile uint8_t  s_req;
static uint32_t          s_next_poll, s_next_probe, s_cool_ms, s_src_ok_ms;
static uint8_t           s_fast, s_deb, s_bad, s_flt_run, s_flt_strikes, s_err_run, s_inited, s_mode_user, s_novbus;

/* ---------- pristup ke sbernici ---------- */
static int bus_lock(void)
{
    if (g_i2c4_sweep) return 0;
    if (osMutexAcquire(i2c4MutexHandle, 50) != osOK) return 0;
    i2c4_speed_select(I2C4_TIMING_TMP117_400KHZ);
    return 1;
}
static void bus_unlock(void) { osMutexRelease(i2c4MutexHandle); }

static int rd(uint8_t reg, uint8_t *b, uint16_t n)
{
    if (HAL_I2C_Mem_Read(&hi2c4, FUSB_ADDR8, reg, I2C_MEMADD_SIZE_8BIT, b, n, 20) == HAL_OK) return 1;
    s.i2c_err++;
    return 0;
}
static int wr(uint8_t reg, uint8_t v)
{
    if (HAL_I2C_Mem_Write(&hi2c4, FUSB_ADDR8, reg, I2C_MEMADD_SIZE_8BIT, &v, 1, 20) == HAL_OK) return 1;
    s.i2c_err++;
    return 0;
}

/* ---------- pomocne ---------- */
static void ev(uint8_t code, uint8_t arg)
{
    usbc_event_t *e = &s_ev[s_ev_n % USBC_EV_N];
    e->t_ms = HAL_GetTick(); e->code = code; e->arg = arg;
    s_ev_n++;
}

static void set_state(uint8_t st)
{
    s.state = st;
    s.since_ms = HAL_GetTick();
}

static void vbus_set(int on)
{
    HAL_GPIO_WritePin(GPIOI, GPIO_PIN_3, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
    s.vbus_en = on ? 1u : 0u;
}

/* Spustit hardwarove hledani protistrany. Pull-up/pull-down musi byt pred zapnutim TOGGLE vypnute. */
static void start_toggle(void)
{
    vbus_set(0);
    (void)wr(R_CTRL2, 0x00u);
    (void)wr(R_SW0, 0x00u);
    (void)wr(R_CTRL2, (uint8_t)((s.snk_only ? CTRL2_SNK : CTRL2_DRP) | CTRL2_TOGGLE));
    s.cc = 0u; s.rp = 0u; s_fast = 0u; s_deb = 0u; s_bad = 0u;
    set_state(USBC_ST_TOGGLE);
}

/* Porovnani napeti na CC s prahem MDAC; ocekava nastaveny MEAS_CCx v SW0. -1 = chyba sbernice. */
static int comp_above(uint8_t mdac)
{
    uint8_t st0;
    if (!wr(R_MEASURE, mdac)) return -1;
    osDelay(2);                                     /* ustaleni komparatoru */
    if (!rd(0x40u, &st0, 1)) return -1;
    return (st0 & ST0_COMP) ? 1 : 0;
}

/* Je na CCx zakonceni Rd (0,21..1,6 V pri nasem Rp)? Nastavi SW0 = Rp na obou CC + mereni CCx. */
static int src_rd_present(uint8_t cc)
{
    if (!wr(R_SW0, (uint8_t)(SW0_PU_EN1 | SW0_PU_EN2 | SW0_MEAS(cc)))) return 0;
    int ra = comp_above(MDAC_RA);
    int op = comp_above(MDAC_OPEN);
    return (ra == 1 && op == 0) ? 1 : 0;
}

/* Uroven BC_LVL na CCx pri drzenem Rd (0 = zadne Rp, 1 = vychozi USB, 2 = 1,5 A, 3 = 3,0 A). Nastavi SW0. */
static uint8_t rp_bclvl(uint8_t cc)
{
    uint8_t t = 0;
    (void)wr(R_SW0, (uint8_t)(SW0_PDWN1 | SW0_PDWN2 | SW0_MEAS(cc)));
    osDelay(2);
    return rd(0x40u, &t, 1) ? (uint8_t)(t & ST0_BCLVL) : 0u;
}

/* ---------- inicializace ---------- */
static void probe_init(void)
{
    uint8_t id = 0, st0 = 0;
    /* F-0341: VBUS pred cimkoli jinym vypnout. Pri `usbc reset` ve stavu ZDROJ by se jinak VBUSOK precetl z NASEHO VBUS,
     * vzal se za cizi zdroj a automat by zustal ve stavu ZARIZENI s trvale zapnutym VBUS. Zbytkove napeti po vypnuti
     * nevadi: po vybiti se stav SNK sam odpoji. */
    vbus_set(0);
    if (!rd(R_DEVID, &id, 1)) {
        s.probe_fail++;
        set_state(USBC_ST_ABSENT);
        return;
    }
    s.dev_id = id;
    /* SW reset: registry na vychozi hodnoty, SW0 = PDWN1|PDWN2 (Rd) -> pripojene PC nic nepozna. Uklidi i stav
     * z predchoziho behu (reset MCU uprostred hledani by jinak nechal radic stridat dal). */
    (void)wr(R_RESET, 0x01u);
    osDelay(2);
    (void)wr(R_POWER, 0x07u);                        /* bandgap + prijimac/proudove reference + mereni */
    (void)wr(R_MASK, 0x5Eu);                         /* preruseni jen VBUSOK, COMP_CHNG, BC_LVL */
    (void)wr(R_MASKA, 0xBFu);                        /* ... a TOGDONE */
    (void)wr(R_MASKB, 0x01u);
    (void)wr(R_CTRL0, 0x04u);                        /* HOST_CUR = vychozi USB (80 uA), INT_MASK = 0 */
    osDelay(VBUS_SETTLE_MS);
    s_err_run = 0u;
    if (!s_mode_user) s.snk_only = USBC_DEFAULT_SNK;
    const int vbus = rd(0x40u, &st0, 1) && (st0 & ST0_VBUSOK);
    /* Rd zustava po resetu na obou CC, takze pripojene PC (Rp) je videt na BC_LVL i bez VBUS. */
    const uint8_t b1 = rp_bclvl(1u), b2 = rp_bclvl(2u);
    if (vbus || b1 != 0u || b2 != 0u) {
        /* Protistrana je zdroj (PC): bez stridani, Rd drzet, orientace podle vyssi urovne. */
        s.cc = (b1 == 0u && b2 == 0u) ? 1u : ((b2 > b1) ? 2u : 1u);
        s.rp = (s.cc == 2u) ? b2 : b1;
        (void)wr(R_SW0, (uint8_t)(SW0_PDWN1 | SW0_PDWN2 | SW0_MEAS(s.cc)));
        ev(USBC_EV_INIT, vbus ? 1u : 2u);
        s_novbus = 0u;
        if (vbus) {
            s.attach++;
            set_state(USBC_ST_SNK);
            ev(USBC_EV_ATT_SNK, (uint8_t)(s.cc | (s.rp << 4)));
        } else {
            s_fast = 1u;
            set_state(USBC_ST_SNK_WAIT);
        }
    } else {
        ev(USBC_EV_INIT, 0u);
        start_toggle();
    }
    s_inited = 1u;
}

static void detach(uint8_t cool_ms)
{
    uint8_t prev = s.state;
    vbus_set(0);
    (void)wr(R_CTRL2, 0x00u);
    (void)wr(R_SW0, 0x00u);
    s.detach++;
    ev(USBC_EV_DETACH, prev);
    s_cool_ms = cool_ms ? (uint32_t)cool_ms * 10u : COOL_MS;
    s.cc = 0u; s.rp = 0u;
    s_fast = 1u;
    set_state(USBC_ST_COOL);
}

/* ---------- automat ---------- */
static void run(const uint8_t *b, uint32_t now)
{
    const uint8_t st0 = b[4];
    s.st1a = b[1]; s.st0 = st0;
    s.vbus_ok = (st0 & ST0_VBUSOK) ? 1u : 0u;

    switch (s.state) {
    case USBC_ST_TOGGLE: {
        const uint8_t togss = (uint8_t)((b[1] >> 3) & 7u);
        if (togss == 1u || togss == 2u) {                       /* nase Rp, protistrana Rd */
            (void)wr(R_CTRL2, 0x00u);
            s.cc = togss; s_deb = 0u; s_fast = 1u;
            set_state(USBC_ST_SRC_DEB);
        } else if (togss == 5u || togss == 6u) {                /* nase Rd, protistrana Rp */
            (void)wr(R_CTRL2, 0x00u);
            s.cc = (uint8_t)(togss - 4u);
            (void)wr(R_SW0, (uint8_t)(SW0_PDWN1 | SW0_PDWN2 | SW0_MEAS(s.cc)));
            s_fast = 1u; s_novbus = 0u;
            set_state(USBC_ST_SNK_WAIT);
        } else if (togss == 7u) {                               /* Ra/Ra */
            (void)wr(R_CTRL2, 0x00u);
            (void)wr(R_SW0, SW0_PU_EN1 | SW0_PU_EN2 | SW0_MEAS_CC1);
            (void)wr(R_MEASURE, MDAC_OPEN);
            s_bad = 0u; s_fast = 0u;
            ev(USBC_EV_AUDIO, 0u);
            set_state(USBC_ST_AUDIO);
        }
        break;
    }
    case USBC_ST_SRC_DEB:
        if (s.snk_only || !src_rd_present(s.cc)) { start_toggle(); break; }
        if (++s_deb < 2u) break;                                /* 2 tiky = ~200 ms (tCCDebounce >= 100 ms) */
        if (s.vbus_ok) {                                        /* VBUS dava nekdo jiny: nezapinat */
            s.vbus_conflict++;
            ev(USBC_EV_CONFLICT, s.cc);
            start_toggle();
            break;
        }
        (void)wr(R_MEASURE, MDAC_OPEN);                         /* od ted hlida COMP odpojeni */
        vbus_set(1);
        s.attach++; s_bad = 0u; s_fast = 0u; s_src_ok_ms = now;
        ev(USBC_EV_ATT_SRC, s.cc);
        set_state(USBC_ST_SRC);
        break;
    case USBC_ST_SRC:
        if (s.snk_only) { detach(0u); break; }                  /* rezim jen SINK: VBUS nesmi zustat zapnuty */
        if (st0 & ST0_COMP) {                                   /* CC nad 1,6 V = protistrana odpojena */
            if (++s_bad >= 2u) { detach(0u); break; }
            s_fast = 1u;
        } else { s_bad = 0u; s_fast = 0u; }
        if (!s.vbus_ok && (uint32_t)(now - s.since_ms) > 500u) s.vbus_low++;
        if ((uint32_t)(now - s_src_ok_ms) > 60000u) s_flt_strikes = 0u;
        break;
    case USBC_ST_SNK_WAIT:
        /* Rp na CC rozhoduje; VBUS jen potvrzuje. Bez VBUS se po SNK_VBUS_MS prejde do SINK tez (udalost NOVBUS),
         * aby chyba cteni VBUSOK nikdy nevedla ke stridani roli a odpojeni PC. */
        s.rp = st0 & ST0_BCLVL;
        if (s.rp == 0u) {                                       /* Rp zmizelo: nic pripojeno */
            if (++s_bad >= 2u) { s_bad = 0u; start_toggle(); }
            break;
        }
        s_bad = 0u;
        if (s.vbus_ok || (uint32_t)(now - s.since_ms) > SNK_VBUS_MS) {
            if (!s.vbus_ok && !s_novbus) { s_novbus = 1u; ev(USBC_EV_NOVBUS, s.cc); }
            s.attach++; s_fast = 0u;
            ev(USBC_EV_ATT_SNK, (uint8_t)(s.cc | (s.rp << 4)));
            set_state(USBC_ST_SNK);
        }
        break;
    case USBC_ST_SNK:
        s.rp = st0 & ST0_BCLVL;
        if (s.rp == 0u && !s.vbus_ok) {                         /* SINK se odpojuje az bez Rp i bez VBUS */
            if (++s_bad >= 2u) { detach(0u); break; }
            s_fast = 1u;
        } else { s_bad = 0u; s_fast = 0u; }
        break;
    case USBC_ST_AUDIO:
        if (st0 & ST0_COMP) { if (++s_bad >= 2u) { detach(0u); break; } s_fast = 1u; }
        else { s_bad = 0u; s_fast = 0u; }
        break;
    case USBC_ST_COOL:
        if ((uint32_t)(now - s.since_ms) >= s_cool_ms && (!s.vbus_ok || (uint32_t)(now - s.since_ms) > 3000u))
            start_toggle();
        break;
    default:
        break;
    }
}

void fusb302_tick(void)
{
    const uint32_t now = HAL_GetTick();
    const uint8_t req = s_req;

    /* /FLT: jen pin, kazdy tik (TPS2065C ma vlastni deglitch ~7,5 ms; 2 tiky za sebou = trvaly nadproud). */
    s.flt = (HAL_GPIO_ReadPin(GPIOI, GPIO_PIN_8) == GPIO_PIN_RESET) ? 1u : 0u;
    if (s.vbus_en && s.flt) {
        if (++s_flt_run >= 2u) {
            vbus_set(0);                                        /* hned, i bez sbernice */
            s.flt_cnt++; s_flt_strikes++; s_flt_run = 0u;
            ev(USBC_EV_FAULT, s_flt_strikes);
            if (s_flt_strikes >= FAULT_LIMIT) { s.snk_only = 1u; s.flt_lock = 1u; }
            if (bus_lock()) { detach(FAULT_COOL_MS / 10u); bus_unlock(); }
            else { set_state(USBC_ST_COOL); s_cool_ms = FAULT_COOL_MS; s_fast = 1u; }
            return;
        }
    } else {
        s_flt_run = 0u;
    }

    if (req != 0u) {
        /* F-0341: pozadavek se smaze az po ziskani sbernice, jinak by se pri obsazene I2C4 ztratil. VBUS se u pozadavku
         * na SINK / reset vypne hned, na to sbernice neni potreba. */
        if (req != USBC_REQ_DRP && s.vbus_en) vbus_set(0);
        if (!bus_lock()) return;
        if (s_req == req) s_req = 0u;
        if (req == USBC_REQ_DRP) { s.snk_only = 0u; s.flt_lock = 0u; s_flt_strikes = 0u; s_mode_user = 1u; }
        if (req == USBC_REQ_SNK) { s.snk_only = 1u; s_mode_user = 1u; }
        if (req == USBC_REQ_RESET || !s_inited) probe_init();
        else if (s.state == USBC_ST_TOGGLE || s.state == USBC_ST_SRC_DEB) start_toggle();
        else if (req == USBC_REQ_SNK && s.state == USBC_ST_SRC) detach(0u);
        bus_unlock();
        return;
    }

    if (!s_inited || s.state == USBC_ST_ABSENT) {
        if ((int32_t)(now - s_next_probe) < 0) return;
        s_next_probe = now + 1000u;
        if (bus_lock()) { probe_init(); bus_unlock(); }
        return;
    }

    const int intn = (HAL_GPIO_ReadPin(GPIOI, GPIO_PIN_0) == GPIO_PIN_RESET);
    if (intn) s.int_cnt++;
    if (!intn && !s_fast && (int32_t)(now - s_next_poll) < 0) return;
    s_next_poll = now + POLL_IDLE_MS;

    if (!bus_lock()) return;
    uint8_t b[7];
    if (rd(R_STATUS0A, b, sizeof b)) {
        s_err_run = 0u;
        run(b, now);
    } else if (++s_err_run >= 5u) {                             /* radic zmizel: VBUS vypnout, hledat znovu */
        vbus_set(0);
        ev(USBC_EV_LOST, s.state);
        s_inited = 0u;
        set_state(USBC_ST_ABSENT);
    }
    bus_unlock();
}

void fusb302_get(usbc_status_t *out) { if (out) *out = s; }

int fusb302_events(usbc_event_t *out, int max)
{
    const uint32_t n = s_ev_n;
    uint32_t have = (n < USBC_EV_N) ? n : USBC_EV_N;
    if (max < 0) max = 0;
    if (have > (uint32_t)max) have = (uint32_t)max;
    for (uint32_t i = 0; i < have; i++) out[i] = s_ev[(n - have + i) % USBC_EV_N];
    return (int)have;
}

void fusb302_request(uint8_t req) { s_req = req; }

const char *fusb302_state_name(uint8_t st)
{
    static const char *const n[] = { "RADIC NEODPOVIDA", "nic pripojeno (hleda)", "Rd nalezeno, overuje",
        "ZDROJ VBUS (protistrana = zarizeni)", "Rp nalezeno, ceka na VBUS", "ZARIZENI (protistrana = host/zdroj)",
        "audio prislusenstvi", "VBUS vypnut, vybiti" };
    return (st < sizeof n / sizeof n[0]) ? n[st] : "?";
}

const char *fusb302_event_name(uint8_t code)
{
    static const char *const n[] = { "?", "init", "pripojeno ZDROJ", "pripojeno ZARIZENI", "odpojeno",
        "NADPROUD VBUS", "audio", "Rd, ale VBUS uz je (nezapnuto)", "Rp bez VBUS", "radic zmizel" };
    return (code < sizeof n / sizeof n[0]) ? n[code] : "?";
}

int fusb302_regs(uint8_t r01[16], uint8_t st[4])
{
    int ok = 0;
    if (!bus_lock()) return 0;
    if (rd(R_DEVID, r01, 16) && rd(0x3Cu, &st[0], 2) && rd(0x40u, &st[2], 2)) ok = 1;
    bus_unlock();
    return ok;
}
#endif /* HW_REV_STM >= 21 */
