/**
 * @file    ipc.c
 * @brief   CM7 strana IPC (STATUS.md #19/#20): init + publikace snapshotu do
 *          SRAM4 (seqlock) + servis cmd ringu + pure-logic selftest.
 *
 * Protokol a datove struktury jsou v `ipc_shared.h` (ZDROJ PRAVDY pro OBA jadra);
 * tady je CM7-strana logiky, ktera je HW-nezavisla a bezi uz ted, jeste nez
 * nabehne CM4.
 *
 * ✅ STAV DVOUJADRA (2026-08-14): CM4 BEZI a round-trip je HW-OVERENY — CM4 cte
 * snapshot (overil magic+verzi) a publikuje heartbeat zpet (`CM4: alive`).
 * SRAM4 je non-cacheable (MPU region 2, `main.c`) + vyhrazena linkerem (sekce
 * `.ipc_shared` @RAM_D3). ⚠️ CM4 testuj VZDY po power-cyklu BEZ ladici sondy —
 * pripojeny debugger rozbiji boot handshake a CM4 pak vypada jako nenabehly.
 * Cmd/resp servis: `IPC_CMD_CFG_SET` (Math/limity) je funkcni, zbytek (GATE/RUN/
 * CHAN/LOG) dozraje se SCPI/webem na CM4 — tam vznikne producent prikazu.
 *
 * ⚠️ ZLATE PRAVIDLO (STATUS.md): do snapshotu se plni JEN realna data. Statistika
 * (sigma_tau) se ZATIM NEPUBLIKUJE — jejich zdroj je dnes simulace
 * headline (#2). Doplni se, az je bude pocitat MathTask z realnych dat FPGA (#27).
 * Pole zustavaji vynulovana (init), aby CM4 nikdy neservoval simulaci jako pravdu.
 */
#include "ipc_shared.h"
#include "str_copy.h"
#include "fpga_freq.h"        /* fpga_freq_get_last — REALNY kmitocet /4 i /16 */
#include "gps.h"              /* gps_get — GPS cast snapshotu */
#include "sensor_stat.h"      /* g_sensors[] — teploty + napajeni + RF */
#include "calib.h"            /* g_calib — AD8307 slope/intercept do snapshotu (v2) */
#include "meas_math.h"        /* g_meas_cfg, meas_cfg_t, meas_math_capture_null — config sync (v3) */
#include "datalog.h"          /* datalog_set_enabled — IPC_CMD_LOG z CM4 (W1); v12 datalog_read_back/status */
#include "w25q_map.h"   /* W25Q_DATALOG_SIZE: kapacita logu pro pojistku sirky pocitadla */
#include "denik.h"
#include "errlog.h"           /* v17: errlog_count/read_batch/fmt_detail — trvaly zaznamnik chyb na web */
#include "sdram_log.h"        /* v26: sdram_log_read_abs — surova mereni na web (/api/raw) */
#include "alarm.h"            /* g_alarm_*, g_mon_*_bad — dashboard STAV karta (v12, #4) */
#include "scpi.h"             /* JEN pro _Static_assert SCPI_CFG_* == IPC_CFG_* (viz nize) */
#include "ad5693.h"           /* g_dac — v24 stav DAC ladeni OCXO do snapshotu */
#include "gpsdo.h"            /* gpsdo_get — v24 blok `gpsdo` (smycka GPSDO) */
#include <stddef.h>           /* offsetof — kontrola layoutu ipc_sat_t vs gps_sat_t */
#include "freertos_shared.h"  /* g_spi_ok, g_freq_stale, g_si5356_*, g_ui_cfg, g_uptime_s, ... */
#include "FreeRTOS.h"         /* taskENTER_CRITICAL — atomicky commit g_meas_cfg */
#include "task.h"
#include "cmsis_os2.h"        /* osKernelGetTickCount — throttle bez HAL zavislosti */
#include <string.h>
#include "version.h"        /* v33: FW_VERSION_FULL do bloku `ext` */
#include "xcov.h"           /* v39: krizova kovariance A x B (#460) */
#include "gpsdo.h"          /* v39: guard_get (#464) */
#include "mod_an.h"         /* v39: analyzator modulace (#461) */
#include "sdram_log.h"      /* seg_log_get */
_Static_assert(IPC_XCOV_PTS == XCOV_LEVELS, "IPC_XCOV_PTS != XCOV_LEVELS");

/* ── v12: `ipc_sat_t` (ipc_shared.h, bez gps.h) MUSI mit shodny layout s
 * `gps_sat_t` (gps.h) — publikace druzic je proste `memcpy`. Kdyby se rozesly,
 * web by kreslil sky plot ze smetĺ. Ty dva headery se jinak nepotkaji v jedne TU. */
/* ── v17: `ipc_errlog_rec_t` rozmery MUSI sedet s `errlog_rec_t` (errlog.h) —
 * jinak `tag`/`text` v odpovedi weburi neco jineho, nez co `errlog_fmt_detail`
 * doopravdy naplnila (a ticho oriznute). */
_Static_assert(IPC_ERRLOG_TAG_LEN == ERRLOG_TAG_LEN, "IPC/errlog tag delka se rozesla");
_Static_assert(IPC_ERRLOG_DETAIL_LEN == ERRLOG_DETAIL_LEN, "IPC/errlog detail delka se rozesla");

_Static_assert(IPC_GPS_MAX_SATS == GPS_MAX_SATS, "IPC/GPS pocet druzic se rozesel");
_Static_assert(sizeof(ipc_sat_t) == sizeof(gps_sat_t), "ipc_sat_t != gps_sat_t velikost");
_Static_assert(offsetof(ipc_sat_t, prn)     == offsetof(gps_sat_t, prn),     "sat.prn offset");
_Static_assert(offsetof(ipc_sat_t, elev)    == offsetof(gps_sat_t, elev),    "sat.elev offset");
_Static_assert(offsetof(ipc_sat_t, snr)     == offsetof(gps_sat_t, snr),     "sat.snr offset");
_Static_assert(offsetof(ipc_sat_t, constel) == offsetof(gps_sat_t, constel), "sat.constel offset");
_Static_assert(offsetof(ipc_sat_t, azim)    == offsetof(gps_sat_t, azim),    "sat.azim offset");

/* ── Razitko: vynuluj celou sdilenou strukturu (seq=0 sude, ringy prazdne) a
 * orazitkuj snapshot (magic/verze/velikost). Pracuje nad DANOU instanci → sdili
 * ho ipc_init (g_ipc) i selftest (lokalni kopie), zadny duplikat. */
/* 🔴 NULUJE JEN TO, CO VLASTNI CM7 — blok `cm4` se ZAMERNE nechava (audit F-0017).
 * Driv to byl `memset` pres CELOU strukturu, a protoze `ipc_init()` bezi ze
 * `StartDefaultTask` (tedy SEKUNDY po bootu, az za bring-upem displeje), zatimco
 * CM4 je bare-metal a publikuje uz ~1,3 s po bootu, mohl dopadnout DOPROSTRED
 * publikovani a jednorazovy zapis do `cm4` tise smazat NAVZDY. Doloženo na HW
 * 2026-08-30: dopadl mezi publikaci httpd a eth, takze `status` hlasil
 * „SCPI(CM4): jeste nedobehl", prestoze selftest probehl a prosel.
 *
 * Nove plati jednoducha delba: **kazde jadro nuluje svuj blok.** `cm4` si nuluje
 * CM4 v `ipc_cm4_init()` (tam je jedinym zapisovatelem a jeste nepublikovala, tedy
 * bez race). Tim padá i to, ze pravidlo „publikuj opakovane" bylo jedinou obranou
 * — drzela ho jen disciplina a nic nebranilo napsat dalsi jednorazovy zapis.
 *
 * ⚠️ `cmd`, `log` a `errlog` se nuluji, prestoze do nich CM4 taky pise: `cmd` je
 * ring (vynulovany = prazdny, CM4 posle znovu) a `log`/`errlog` jsou HANDSHAKY
 * (`req_gen`/`resp_gen`) — vynulovane znamena „zadny pozadavek nebezi" a web si
 * o nej rekne pri dalsim HTTP dotazu. Obojí se tedy samo zhoji. Blok `cm4` je
 * jediny, kde ztrata NEVRATNA — proto jen on.
 * ⚠️ `snap` se nuluje CELY (nejen header) — CM7 je jeho jediny zapisovatel.
 * ⚠️ Layout se nemeni, takze `IPC_VERSION` se tim NEZVEDA. */
static void ipc_stamp(volatile ipc_shared_t *p)
{
    memset((void *)&p->snap,   0, sizeof p->snap);
    memset((void *)&p->cmd,    0, sizeof p->cmd);
    memset((void *)&p->resp,   0, sizeof p->resp);
    memset((void *)&p->log,    0, sizeof p->log);
    memset((void *)&p->errlog, 0, sizeof p->errlog);
    memset((void *)&p->stab,   0, sizeof p->stab);
    memset((void *)&p->fpgadiag, 0, sizeof p->fpgadiag);
    memset((void *)&p->gpsdo, 0, sizeof p->gpsdo);
    memset((void *)&p->push,  0, sizeof p->push);    /* v30: nastaveni se znovu publikuje ze syscfg, vysledky CM4 zacinaji od nuly */
    memset((void *)&p->raw,   0, sizeof p->raw);     /* v26: handshake, vynulovany = zadny pozadavek (jako log/errlog) */
    /* v34: `netcfg`/`evt`/`tm` pise jen CM7, `con` obe jadra (vynulovany = zadna relace, CM4 `attached` potvrzuje kazdy tik).
     * Blok `netst` vlastni CM4 a nuluje si ho sama -- stejne pravidlo jako u `cm4` (audit F-0017). */
    memset((void *)&p->netcfg, 0, sizeof p->netcfg);
    memset((void *)&p->con,   0, sizeof p->con);
    memset((void *)&p->evt,   0, sizeof p->evt);
    memset((void *)&p->tm,    0, sizeof p->tm);
    memset((void *)&p->xcov,  0, sizeof p->xcov);    /* v39: SRAM4 ma po zapnuti nahodny obsah */
    memset((void *)&p->guard, 0, sizeof p->guard);
    memset((void *)&p->hold,  0, sizeof p->hold);
    memset((void *)&p->mod,   0, sizeof p->mod);
    p->snap.magic   = IPC_MAGIC;
    p->snap.version = (uint16_t)IPC_VERSION;
    p->snap.size    = (uint16_t)sizeof(ipc_snapshot_t);
    IPC_DMB();
}

/* Vynuluje blok, ktery vlastni CM4. Volat VYHRADNE kdyz je DOLOZENE, ze CM4
 * publikovat nebude — tedy po vyprseni boot gate (`g_cm4_absent`). Bez toho by
 * pri studenem startu bez CM4 zustalo v `cm4` nahodne smeti ze SRAM4 a `magic`
 * by mohlo nahodou sednout (1 : 4 miliardam, ale je to argument pravdepodobnosti,
 * ne dukaz — a tady ho mit nemusime). */
void ipc_clear_cm4_block(void)
{
    memset((void *)&g_ipc.cm4, 0, sizeof g_ipc.cm4);
    IPC_DMB();
}

/* ── Init: orazitkuj sdileny g_ipc. Volat JEDNOU z CM7 pred rozjezdem publikace
 * (defaultTask, pred smyckou). CM4 po bootu overi magic+version+size; nesouhlas
 * -> IPC vypne a jede degradovane. */
void ipc_init(void) { ipc_stamp(&g_ipc); }

/* v20: statistika stability pro web (viz `ipc_stab_t`). Jediny zapisovatel je
 * UiTask, takze seqlock nepotrebuje zamek; CM4 cte s retry. */
void ipc_stab_publish(const ipc_stab_pt_t *pt, int np, int real, uint32_t nsamp,
                      float tau0, float sy1, float drift, float offset,
                      uint32_t outl, uint32_t outn, uint8_t mode)
{
    volatile ipc_stab_t *b = &g_ipc.stab;
    if (np < 0) np = 0;
    if (np > IPC_STAB_PTS) np = IPC_STAB_PTS;
    uint32_t s = b->seq;
    b->seq = s + 1u;                                   /* liche = rozepsano */
    IPC_DMB();
    b->gen++;
    b->np = (uint16_t)np;
    b->real = (uint8_t)(real ? 1 : 0);
    b->nsamp = nsamp;
    b->tau0 = tau0; b->sy1 = sy1; b->drift = drift; b->offset = offset;
    b->outl = outl; b->outn = outn; b->mode = mode;
    for (int i = 0; i < np; i++) {
        b->pt[i].tau = pt[i].tau;   b->pt[i].adev = pt[i].adev;
        b->pt[i].mdev = pt[i].mdev; b->pt[i].hdev = pt[i].hdev;
        b->pt[i].nterm = pt[i].nterm; b->pt[i].m = pt[i].m;
        b->pt[i]._pad[0] = b->pt[i]._pad[1] = b->pt[i]._pad[2] = 0u;
    }
    IPC_DMB();
    b->seq = s + 2u;
    IPC_DMB();
}

/* v39: body krizove kovariance pro web. Vola `ipc_publish` (defaultTask) 1x/s. */
static void ipc_xcov_publish(uint32_t now)
{
    static uint32_t s_ms;
    if ((now - s_ms) < 1000u) return;
    s_ms = now;
    static ipc_xcov_pt_t pt[IPC_XCOV_PTS];          /* static: mimo zasobnik defaultTasku */
    uint32_t np = 0u;
    for (uint32_t k = 0; k < IPC_XCOV_PTS; k++) {
        xcov_point_t p;
        if (!xcov_app_point(k, &p)) continue;
        pt[np].tau = (float)p.tau_s;   pt[np].adev_a = (float)p.adev_a; pt[np].adev_b = (float)p.adev_b;
        pt[np].xdev = (float)p.xdev;   pt[np].err = (float)p.err;       pt[np].n = p.n;
        pt[np].flags = (p.upper ? IPC_XCOV_F_UPPER : 0u) | (p.negative ? IPC_XCOV_F_NEG : 0u);
        np++;
    }
    uint32_t w, g, gl, rs, df; double f0, gs;
    xcov_app_info(&w, &g, &gl, &rs, &df, &f0, &gs);
    volatile ipc_xcov_t *x = &g_ipc.xcov;
    const uint32_t s = x->seq | 1u;                 /* liche = rozepsano (i kdyz SRAM4 po startu drzela smeti) */
    x->seq = s;
    IPC_DMB();
    x->windows = w; x->differ = df; x->on = xcov_app_enabled(); x->np = np; x->gate_s = (float)gs;
    for (uint32_t i = 0; i < np; i++) x->pt[i] = pt[i];
    IPC_DMB();
    x->seq = s + 1u;
    IPC_DMB();

    guard_stat_t gs2;                               /* strazce GPS (#464) ve stejnem taktu */
    guard_get(&gs2);
    volatile ipc_guard_t *q = &g_ipc.guard;
    const uint32_t s2 = q->seq | 1u;
    q->seq = s2;
    IPC_DMB();
    q->en = gs2.en; q->level = gs2.level; q->mask = gs2.mask; q->ref_src = gs2.ref_src;
    q->jam_valid = gs2.jam_valid; q->jam_ind = gs2.jam_ind; q->jam_state = gs2.jam_state; q->_pad = 0u;
    q->dist_m = gs2.dist_m; q->cn0_top = gs2.cn0_top; q->cn0_std = gs2.cn0_std; q->cn0_base = gs2.cn0_base;
    q->drift_ns_s = gs2.drift_ns_s; q->n_suspect = gs2.n_suspect; q->n_untrusted = gs2.n_untrusted;
    IPC_DMB();
    q->seq = s2 + 1u;
    IPC_DMB();

    holdover_stat_t hs;                              /* samouci holdover (#463) */
    holdover_get(&hs);
    volatile ipc_hold_t *h = &g_ipc.hold;
    const uint32_t s3 = h->seq | 1u;
    h->seq = s3;
    IPC_DMB();
    h->use_model = hs.use_model; h->fit_ok = hs.fit_ok; h->active = hs.active; h->_pad = 0u;
    h->points = hs.points; h->part_s = hs.part_s;
    for (int i = 0; i < 3; i++) { h->trials[i] = hs.trials[i]; h->hold_ns[i] = hs.hold_ns[i]; h->model_ns[i] = hs.model_ns[i]; }
    h->a_lsb_h = hs.a_lsb_h; h->b_lsb_c = hs.b_lsb_c; h->delta_lsb = hs.delta_lsb;
    IPC_DMB();
    h->seq = s3 + 1u;
    IPC_DMB();

    volatile ipc_mod_t *md = &g_ipc.mod;             /* analyzator modulace (#461): jen na vyzadani webu */
    static uint32_t s_mod_gen;
    if (md->want_gen != s_mod_gen) {
        s_mod_gen = md->want_gen;
        static float buf[IPC_MOD_N];
        const uint32_t ch = md->want_ch & 1u, dec = (md->want_dec == 0u || md->want_dec > 64u) ? 1u : md->want_dec;
        const mod_info_t mi = mod_series(seg_log_get, (uint8_t)ch, dec, fpga_v3_unit_ps(100u) * 1e-12, buf, (int)IPC_MOD_N);
        const uint32_t s4 = md->seq | 1u;
        md->seq = s4;
        IPC_DMB();
        md->n = (uint32_t)mi.n; md->ch = ch; md->dec = dec;
        md->step_s = (float)mi.step_s; md->sd = (float)mi.sd; md->min = (float)mi.min; md->max = (float)mi.max;
        md->f0 = mi.f0;
        for (int i = 0; i < mi.n; i++) md->v[i] = buf[i];
        IPC_DMB();
        md->seq = s4 + 1u;
        IPC_DMB();
    }
}

/* Minimalni agregace zdravi z REALNYCH globalu (samostatna od app compute_sys_level,
 * ktera zije v UI vrstve). 0=OK, 1=warn (degradovano, meri dal), 2=err (kriticke). */
static uint8_t ipc_sys_level(const gps_data_t *g)
{
    /* Kriticke = ztrata 10 MHz reference (Si5356 bit3 LOS_CLKIN / bit4 PLL_LOL). */
    if (g_si5356_ok && (g_si5356_status & ((1u << 3) | (1u << 4)))) return 2;
    /* Degradace = mrtvy SPI link, ztrata signalu, nebo bez GPS fixu. */
    if (!g_spi_ok || g_freq_stale || !(g->valid && g->fix_mode >= 2)) return 1;
    return 0;
}

/* ── Publikace snapshotu (CM7 -> CM4). Throttle ~2 Hz uvnitr — snapshot ma byt
 * cerstvy pro budouci dashboard, ale 100 Hz smycka defaultTasku by byla plytvani.
 * Vola defaultTask v hlavni smycce. */
/* v33: verze a zatizeni tasku pro web (/api/sys). Vola ipc_publish; sam omezuje na 1x/s.
 * Zatizeni = podil runtime tasku na celkovem runtime za okno (rozdil proti minulemu vzorku). */
static void ipc_ext_publish(const fpga_meas_t *m, int have_meas)
{
    static uint32_t s_ms, s_tot0;
    static uint32_t s_rt0[IPC_EXT_TASKS * 2u];
    static char     s_nm0[IPC_EXT_TASKS * 2u][12];
    static TaskStatus_t ts[IPC_EXT_TASKS * 2u];
    uint32_t now = osKernelGetTickCount();
    if ((uint32_t)(now - s_ms) < 1000u) return;
    s_ms = now;
    /* F-0346: verze i s ukoncovaci nulou se musi vejit; delsi (napr. v1.10.10) zastavi preklad. */
    _Static_assert(sizeof FW_VERSION_FULL <= sizeof g_ipc.ext.cm7_ver, "FW_VERSION_FULL je delsi nez ipc_ext_t.cm7_ver");
    strncpy((char *)g_ipc.ext.cm7_ver, FW_VERSION_FULL, sizeof g_ipc.ext.cm7_ver);
    if (have_meas) {
        char bb[40];
        fpga_freq_format_build(m->build_time, m->build_git, bb, sizeof bb);
        str_copy((char *)g_ipc.ext.fpga_build, sizeof g_ipc.ext.fpga_build, bb);
        g_ipc.ext.fpga_fw = (uint16_t)m->fw_version;
        g_ipc.ext.fpga_caps = (uint16_t)m->caps;
    }
    uint32_t tot = 0;
    UBaseType_t n = uxTaskGetSystemState(ts, (UBaseType_t)(sizeof ts / sizeof ts[0]), &tot);
    uint32_t dtot = tot - s_tot0; s_tot0 = tot;
    uint8_t k = 0;
    for (UBaseType_t i = 0; i < n && k < IPC_EXT_TASKS; i++) {
        uint32_t d = 0u;
        for (UBaseType_t j = 0; j < (sizeof s_rt0 / sizeof s_rt0[0]); j++)
            if (strncmp(s_nm0[j], ts[i].pcTaskName, 11) == 0) { d = ts[i].ulRunTimeCounter - s_rt0[j]; break; }
        ipc_ext_task_t *e = (ipc_ext_task_t *)&g_ipc.ext.task[k];
        strncpy(e->name, ts[i].pcTaskName, sizeof e->name - 1u); e->name[sizeof e->name - 1u] = '\0';
        e->cpu_pct = (dtot > 0u) ? (uint8_t)((uint64_t)d * 100u / dtot) : 0u;
        e->stack_free_w = (uint16_t)ts[i].usStackHighWaterMark;
        k++;
    }
    for (UBaseType_t i = 0; i < n && i < (sizeof s_rt0 / sizeof s_rt0[0]); i++) {
        s_rt0[i] = ts[i].ulRunTimeCounter; strncpy(s_nm0[i], ts[i].pcTaskName, 11); s_nm0[i][11] = '\0';
    }
    g_ipc.ext.ntask = k;
}

void ipc_publish(void)
{
    static uint32_t s_last_ms, s_last_seq_meas;
    uint32_t now = osKernelGetTickCount();

    /* Posbirej realny stav MIMO seqlock (kratke drzeni licheho seq = min. retry CM4). */
    fpga_meas_t m;
    int have_meas = fpga_freq_get_last(&m);
    ipc_ext_publish(&m, have_meas);
    ipc_xcov_publish(now);

    /* EVENT-DRIVEN: publikuj na NOVE mereni (seq_meas se zmeni) NEBO periodicky (>=2 Hz
     * heartbeat, aby snapshot seq stale rostl -> CM4 pozna zivy CM7). FPGA meri ~4/s
     * (gate 0,25 s) -> pevny 2 Hz throttle by mereni PODVZORKOVAL; takhle snapshot chytne
     * kazde mereni s min. latenci (~jeden defaultTask tik po tom, co ho FpgaTask zverejni). */
    int meas_new = have_meas && (m.sequence != s_last_seq_meas);
    {   /* v22: surova diagnostika FPGA ~2 Hz, nezavisle na tom, jestli prislo (nezamitnute) mereni */
        static uint32_t s_diag_ms;
        if ((now - s_diag_ms) >= 500u) {
            s_diag_ms = now;
            uint32_t w[IPC_FPGADIAG_N];
            fpga_freq_diag_fill(w, IPC_FPGADIAG_N);
            for (uint32_t i = 0; i < IPC_FPGADIAG_N; i++) g_ipc.fpgadiag.w[i] = w[i];
            IPC_DMB();
            g_ipc.fpgadiag.gen++;

            /* v24: smycka GPSDO (#305) -- seqlock (gen liche = zapis), hodnoty spolu souvisi */
            gpsdo_status_t gs;
            gpsdo_get(&gs);
            uint32_t q = (uint32_t)((gs.code < 0.0 ? 0.0 : (gs.code > 65535.0 ? 65535.0 : gs.code)) * 65536.0 + 0.5);
            double ye = gs.y * 1e12;
            double xe = gs.x_ns;
            g_ipc.gpsdo.gen++; IPC_DMB();
            g_ipc.gpsdo.state  = gs.state;  g_ipc.gpsdo.why = gs.why;
            g_ipc.gpsdo.locked = gs.locked; g_ipc.gpsdo.saw = gs.saw;
            g_ipc.gpsdo.y_e12  = (int32_t)((ye > 2e9) ? 2e9 : (ye < -2e9 ? -2e9 : ye));
            g_ipc.gpsdo.x_ns   = (int32_t)((xe > 2e9) ? 2e9 : (xe < -2e9 ? -2e9 : xe));
            g_ipc.gpsdo.code_q16 = q;
            g_ipc.gpsdo.state_s  = gs.state_s;
            g_ipc.gpsdo.pps_ok   = gs.pps_ok; g_ipc.gpsdo.pps_rej = gs.pps_rej;
            g_ipc.gpsdo.tau_s    = (uint16_t)gs.tau_s;
            g_ipc.gpsdo.kdac_e13 = (uint16_t)(gs.kdac * 1e13 + 0.5);
            g_ipc.gpsdo.x_raw_ns = (int32_t)((gs.x_raw_ns > 2e9) ? 2e9 : (gs.x_raw_ns < -2e9 ? -2e9 : gs.x_raw_ns));
            { uint8_t rm = 0; double rp = gpsdo_ref_ppb(&rm);
              g_ipc.gpsdo.ref_ppb_x100 = (uint32_t)((rp > 4.0e7) ? 4.0e9 : rp * 100.0 + 0.5);
              g_ipc.gpsdo.ref_meas = rm; }
            { const double tp = fpga_freq_tdc_sigma_ps(-1, NULL, NULL);   /* v0.44.5 (STATUS #350) */
              g_ipc.gpsdo.tdc_meas   = (uint8_t)(tp > 0.0);
              g_ipc.gpsdo.tdc_ps_x10 = (uint16_t)((tp > 6553.0) ? 65530.0 : (tp > 0.0 ? tp * 10.0 + 0.5 : 0.0)); }
            { int32_t vu; const uint16_t vn = vc10_get(&vu);   /* v32 (STATUS #392): prumer Vc za 10 s po 1 uV */
              g_ipc.gpsdo.vc10_uv = vu; g_ipc.gpsdo.vc10_n = vn; }
            IPC_DMB(); g_ipc.gpsdo.gen++;

            /* v30: nastaveni webhooku alarmu (TODO #249) -- seqlock; pole CM4 (sent/failed/last/pending) se nezapisuji */
            g_ipc.push.gen++; IPC_DMB();
            g_ipc.push.en = g_apush_en;
            for (int i = 0; i < 4; i++) g_ipc.push.ip[i] = g_apush_ip[i];
            g_ipc.push.port = g_apush_port;
            g_ipc.push.test_seq = g_apush_test;
            for (unsigned i = 0; i < APUSH_PATH_MAX; i++) g_ipc.push.path[i] = g_apush_path[i];
            IPC_DMB(); g_ipc.push.gen++;
        }
    }
    if (!meas_new && (now - s_last_ms) < 500u) return;
    s_last_ms = now;
    if (have_meas) s_last_seq_meas = m.sequence;

    int meas_ok = have_meas && (m.measurement_status & 0x01u)
                  && !(m.error_flags & FPGA_ERR_SIGNAL_LOST);

    gps_data_t g; gps_get(&g);
    /* Math/limit cfg kopie MIMO seqlock (kriticka sekce kvuli double) — zkracuje seq-odd
     * okno (drive byla uvnitr begin/end -> maskovala IRQ behem publikace = vic retry CM4). */
    meas_cfg_t mc; taskENTER_CRITICAL(); mc = g_meas_cfg; taskEXIT_CRITICAL();

    uint32_t flags = 0;
    if (g_spi_ok)                        flags |= IPC_F_FPGA_LINK;
    if (g_freq_stale)                    flags |= IPC_F_SIGNAL_LOST;
    if (g.valid)                         flags |= IPC_F_GPS_VALID;
    if (!g.valid && g.fixes > 0)         flags |= IPC_F_HOLDOVER;   /* fix byl a ztratil se */
    if (g_si5356_ok && (g_si5356_status & (1u << 3))) flags |= IPC_F_SI5356_LOS;
    if (g_ui_cfg & (1u << 4))            flags |= IPC_F_RUNNING;    /* bit4 = RUN (BKP_DR1) */
    if (fpga_sim_active())               flags |= IPC_F_SIM;        /* emulovana data, ne mereni */
    if (fpga_freq_est_pi())              flags |= IPC_F_EST_PI;    /* #471 */
    if (g_dual_web)                      flags |= IPC_F_DUAL;       /* v0.45.23: web / SCPI zada mereni obou kanalu */

    uint8_t sysl = ipc_sys_level(&g);

    /* ── Atomicka publikace (seqlock: liche seq behem zapisu). ── */
    ipc_snap_publish_begin();

    if (meas_ok) {
        g_ipc.snap.freq4_x100000  = m.frequency_x100000;
        g_ipc.snap.freq16_x100000 = (m.status2 & FPGA_ST2_DIV16_ERR) ? 0u : m.freq16_x100000;
        g_ipc.snap.freq_x100000   = m.frequency_x100000;   /* zvoleny zdroj = /4 (vyber /16 je app vrstva) */
        g_ipc.snap.gate_ns        = (uint32_t)m.gate_time_ns;
        g_ipc.snap.seq_meas       = m.sequence;
        /* F-0180: presna hodnota ze TEHOZ ramce (0 = nasobitel neoveren). */
        g_ipc.snap.freq4_hz       = fpga_freq_hires_hz(m.frequency_x100000,
                                                       m.edge_count, m.gate_ps);
        g_ipc.snap.freq_pi_hz     = fpga_freq_hires_hz(m.frequency_x100000, m.edge_count,
                                                       m.gate2_ps ? m.gate2_ps : m.gate_ps);
    } else {
        g_ipc.snap.freq4_x100000 = g_ipc.snap.freq16_x100000 = g_ipc.snap.freq_x100000 = 0u;
        g_ipc.snap.gate_ns = 0u;
        g_ipc.snap.freq4_hz = 0.0;
        g_ipc.snap.freq_pi_hz = 0.0;
    }

    /* sigma_tau[0] = NAMERENA σy@1s (g_adev_1s z firmwarove Allan pyramidy) —
     * web (headline) z ni pocita hranici podtrzeni posledni duveryhodne cislice
     * STEJNE jako displej (jediny zdroj σy), takze podtrhavaji TOTEZ cislo.
     * Zbytek pole (ADEV krivka) se dal neplni — web si ADEV kresli vlastni cestou
     * z realnych mereni. Driv tu stalo "zdroj = simulace #2", to uz neplati (SPI
     * link je realny), ale servirujeme JEN σy@1s pro headline, ne celou krivku. */
    g_ipc.snap.sigma_tau[0] = g_adev_1s_cum;   /* V4: tatez hodnota jako karta/tabulka (A2), ne okno monitoru */

    /* ⚠️ Uz zadny prevod pres float — `gps_data_t` nese e7 primo (F-0070),
     * takze snapshot dostane tutez hodnotu bez kvantizace. `IPC_VERSION` se
     * NEMENI: pole tu bylo `int32_t` uz predtim. */
    g_ipc.snap.gps_lat_e7   = g.lat_e7;
    g_ipc.snap.gps_lon_e7   = g.lon_e7;
    g_ipc.snap.gps_alt_cm   = (int32_t)(g.alt_m * 100.0f);
    g_ipc.snap.gps_hdop     = g.hdop;
    g_ipc.snap.gps_valid    = g.valid;
    g_ipc.snap.gps_fix_mode = g.fix_mode;
    g_ipc.snap.gps_num_sat  = g.num_sat;
    /* rtc_unix = aktualni UTC z RTC (0 = nesynchronizovano). Bez toho web/SCPI
     * ukazoval CAS UTC "00:00:00" (pole zustavalo 0 z memsetu). ipc_publish bezi
     * v defaultTasku, stejne jako pisatel g_rtc_text -> cteni je konzistentni.
     * ✅ Overeno na HW 2026-08-25 (cas na webu spravne). */
    g_ipc.snap.rtc_unix     = datalog_now_unix();

    /* ⚠️ Hodnota + BIT PLATNOSTI musi vzniknout ZAROVEN a stejnym pravidlem jako
     * ve `scpi_src_load_cm7_ex()`, jinak by tentyz pristroj rekl pres USB neco jineho
     * nez pres TCP. Dokud bit neni nastaven, obsah pole je nezavazny (drzime tam
     * posledni dobrou hodnotu — pro trendy se hodi, jako mereni se servirovat NESMI).
     * Do v3 se neplatna napeti publikovala jako 0 (nerozeznatelne od skutecne nuly)
     * a neplatne teploty vubec neoznacene. */
    uint32_t sv = 0u;
    #define IPC_PUB_SENS(id, field, scale, bit)                                   \
        do { g_ipc.snap.field = (typeof(g_ipc.snap.field))(g_sensors[id].last * (scale)); \
             if (g_sensors[id].valid) sv |= (bit); } while (0)

    IPC_PUB_SENS(SENS_T49,    t_ocxo_c100,  100.0f, IPC_V_T_OCXO);
    IPC_PUB_SENS(SENS_T48,    t_board_c100, 100.0f, IPC_V_T_BOARD);
    IPC_PUB_SENS(SENS_CORE_T, t_mcu_c100,   100.0f, IPC_V_T_MCU);
    IPC_PUB_SENS(SENS_T4A,    t_fpga_c100,  100.0f, IPC_V_T_FPGA);   /* 0x4A dnes neosazen */
    IPC_PUB_SENS(SENS_ADS0,   ocxo_vc_mv,     1.0f, IPC_V_VC);
    /* 🔴 2026-10-02: AD8307 na teto desce neni (RF_LEVEL_HW_PRESENT=0, calib.h),
     * AIN1 je VBUS — `rf_mv` se do snapshotu dal plni (syrove napeti), ale
     * IPC_V_RF/SCPI_V_RF se NESTAVI, aby CM4/web MEAS:POW? nehlasilo dBm
     * spocitane ze spatneho vstupu (stejna politika jako scpi.c). */
    g_ipc.snap.rf_mv = (uint16_t)(g_sensors[SENS_ADS1].last * 1.0f);
    if (RF_LEVEL_HW_PRESENT && g_sensors[SENS_ADS1].valid) sv |= IPC_V_RF;
    IPC_PUB_SENS(SENS_ADS2,   v_12v_mv,       1.0f, IPC_V_V12);
    IPC_PUB_SENS(SENS_ADS3,   v_5v_mv,        1.0f, IPC_V_V5);
    IPC_PUB_SENS(SENS_VDDA,   vref_mv,        1.0f, IPC_V_VREF);
    IPC_PUB_SENS(SENS_VBAT,   vbat_mv,        1.0f, IPC_V_VBAT);
    #undef IPC_PUB_SENS

    /* Mereni + GPS do tehoz slova — CM4 pak jen priradi `src->valid = snap.sens_valid`.
     * Podminky MUSI doslova odpovidat `scpi_src_load_cm7_ex()` (scpi.c):
     *   FRAME  = `fpga_freq_get_last()` vratil ramec (zdejsi `have_meas`),
     *   FREQ   = k tomu measurement_status bit0 a zadny SIGNAL_LOST (`meas_ok`),
     *   DIV16  = k tomu bez FPGA_ST2_DIV16_ERR.
     * ⚠️ FREQ zamerne NEvyzaduje novou SEQ — `scpi_src_load_cm7_ex` ji taky nekontroluje
     * (staleness hlasi zvlast `MEAS:FREQ:STAL?`). */
    if (have_meas) {
        sv |= IPC_V_FRAME;
        if (meas_ok) {
            sv |= IPC_V_FREQ;
            if (!(m.status2 & FPGA_ST2_DIV16_ERR)) sv |= IPC_V_DIV16;
        }
    }
    if (g.valid) sv |= IPC_V_GPS;
    g_ipc.snap.sens_valid = sv;
    g_ipc.snap.channel_id   = meas_ok ? m.channel_id : 0u;
    /* v11: NASTAVENI mereni (brana/kanal/RUN). ⚠️ Zamerne `g_ui_cfg`, ne `g_ui_cfg_req`:
     * publikuje se to, co UiTask uz APLIKOVAL, ne cekajici pozadavek — jinak by readback
     * hlasil zmenu drive, nez se projevi na pristroji. Radek nad tim (`channel_id`) je
     * neco jineho: kanal, ktery ohlasil FPGA ramec. */
    g_ipc.snap.ui_cfg       = g_ui_cfg;
    g_ipc.snap.si5356_status = g_si5356_status;
    g_ipc.snap.si5356_ok    = g_si5356_ok;
    /* Kalibrace RF (aby CM4 spocital MEAS:POW? dBm z rf_mv) — g_calib je volatile float. */
    g_ipc.snap.ad8307_slope_mv_db  = g_calib.ad8307_slope_mv_db;
    g_ipc.snap.ad8307_intercept_dbm = g_calib.ad8307_intercept_dbm;

    g_ipc.snap.flags        = flags;
    g_ipc.snap.sys_level    = sysl;
    g_ipc.snap.uptime_s     = g_uptime_s;
    g_ipc.snap.cm7_cpu_pct  = g_rtos_cpu_pct;
    g_ipc.snap.reset_cause  = g_reset_rsr;

    /* Math/limit cfg mirror (v3) — z predem posbirane kopie `mc` (mimo seqlock, viz vyse). */
    g_ipc.snap.math_m   = mc.m;   g_ipc.snap.math_b   = mc.b;   g_ipc.snap.null_ref = mc.null_ref;
    g_ipc.snap.lim_lo   = mc.lo;  g_ipc.snap.lim_hi   = mc.hi;
    g_ipc.snap.math_en  = mc.math_en; g_ipc.snap.null_en = mc.null_en; g_ipc.snap.limit_en = mc.limit_en;

    /* v8 (W3): hlavni vypinac vzdaleneho OVLADANI (okno PRISTUP) — TCP SCPI server na
     * CM4 ho kontroluje pred pripojenim `set_cfg`. Cteni je vzdy povolene, bez ohledu
     * na tenhle bit. */
    g_ipc.snap.web_ctrl_en = g_web_ctrl_en;

    /* v10 (W5): prihlasovaci udaje pro HTTP Basic Auth na CM4. `g_web_user/g_web_pass`
     * i `g_ipc.snap.*` jsou volatile (`g_ipc` makro), ale `strncpy` bere `char *` —
     * cast je bezpecny, protoze poradi zapisu vuci CM4 hlida VYHRADNE `IPC_DMB()`
     * v `ipc_snap_publish_begin/end` (viz seqlock), ne `volatile` samotne. Vzdy
     * 0-terminovano (rezerva -1 v cilove velikosti + explicitni zapis posl. bajtu). */
    str_copy((char *)g_ipc.snap.web_user, sizeof g_ipc.snap.web_user, (const char *)g_web_user);
    ((char *)g_ipc.snap.web_user)[sizeof g_ipc.snap.web_user - 1] = '\0';
    str_copy((char *)g_ipc.snap.web_pass, sizeof g_ipc.snap.web_pass, (const char *)g_web_pass);
    ((char *)g_ipc.snap.web_pass)[sizeof g_ipc.snap.web_pass - 1] = '\0';

    /* v12 (#4): alarmy/prahy/selftest pro dashboard. Pocitadla saturuj na 0xFFFF. */
    #define IPC_SAT16(x) ((uint16_t)((x) > 0xFFFFu ? 0xFFFFu : (x)))
    g_ipc.snap.alarm_fpga_lost  = IPC_SAT16(g_alarm_fpga_lost);
    g_ipc.snap.alarm_gps_lost   = IPC_SAT16(g_alarm_gps_lost);
    g_ipc.snap.alarm_limit_fail = IPC_SAT16(g_alarm_limit_fail);
    g_ipc.snap.alarm_vbat       = IPC_SAT16(g_alarm_vbat);
    g_ipc.snap.alarm_ocxo       = IPC_SAT16(g_alarm_ocxo);
    g_ipc.snap.alarm_adev       = IPC_SAT16(g_alarm_adev);
    #undef IPC_SAT16
    g_ipc.snap.mon_vbat_bad = g_mon_vbat_bad;
    g_ipc.snap.mon_ocxo_bad = g_mon_ocxo_bad;
    g_ipc.snap.mon_adev_bad = g_mon_adev_bad;
    g_ipc.snap.selftest_res = g_selftest_res;
    g_ipc.snap.warmup       = g_warmup;   /* v15, F-0088 */
    /* v23: rezerva TDC retezu z posledni kalibrace + pocet automatickych re-initu Si5356 (#295/#297). */
    {
        fpga_tdc_rez_t rz;
        uint8_t st = 0u;
        if (fpga_tdc_rez_get(&rz)) {
            st = (uint8_t)(IPC_TDCREZ_VALID | (rz.lvl[0] & 3u) | ((rz.lvl[1] & 3u) << 2));
            if (rz.ovf_ev[0]) st |= IPC_TDCREZ_OVF_A;
            if (rz.ovf_ev[1]) st |= IPC_TDCREZ_OVF_B;
            g_ipc.snap.tdc_rez_a = (uint8_t)((rz.rez_tap[0] < 0) ? 0 : (rz.rez_tap[0] > 255) ? 255 : rz.rez_tap[0]);
            g_ipc.snap.tdc_rez_b = (uint8_t)((rz.rez_tap[1] < 0) ? 0 : (rz.rez_tap[1] > 255) ? 255 : rz.rez_tap[1]);
            g_ipc.snap.tdc_rez_n = (uint8_t)rz.n;
        } else {
            g_ipc.snap.tdc_rez_a = 0u;
            g_ipc.snap.tdc_rez_b = 0u;
            g_ipc.snap.tdc_rez_n = 0u;
        }
        g_ipc.snap.tdc_rez_st  = st;
        uint32_t rn = g_si5356_reinit_cnt;
        g_ipc.snap.si_reinit_n = (uint8_t)((rn > 255u) ? 255u : rn);
    }
    /* v24: DAC ladeni OCXO (#304). `g_dac` plni SensorsTask; roztrzene cteni je neskodne
     * (zobrazovaci udaj, obnovi se pri dalsi publikaci). */
    {
        uint8_t f = 0u;
        if (g_dac.present)      f |= IPC_DAC_F_PRESENT;
        if (g_dac.ctrl_ok)      f |= IPC_DAC_F_CTRL;
        if (g_dac.code_valid)   f |= IPC_DAC_F_VALID;
        if (g_dac.restore_done) f |= IPC_DAC_F_RSTDONE;
        g_ipc.snap.dac_code    = g_dac.code;
        g_ipc.snap.dac_restore = g_dac.restore;
        g_ipc.snap.dac_flags   = f;
    }

    /* v12 (#5): GPS druzice pro sky plot. Layout ipc_sat_t == gps_sat_t (assert
     * vyse) -> proste memcpy platnych polozek. */
    {
        uint8_t nsat = (g.sat_count > IPC_GPS_MAX_SATS) ? IPC_GPS_MAX_SATS : g.sat_count;
        g_ipc.snap.gps_sat_count = nsat;
        memcpy((void *)g_ipc.snap.gps_sats, g.sats, (size_t)nsat * sizeof(ipc_sat_t));
    }

    ipc_snap_publish_end();
}

/* ── v12 (#6): obsluha datalog transfer kanalu (CM4 -> CM7 -> CM4). ────────────
 * CM4 zapise pozadavek (req_from/count/step) a zvedne `req_gen`; my precteme az
 * IPC_LOG_CHUNK zaznamu z W25Q datalogu (s decimaci `req_step`) a nastavime
 * `resp_gen = req_gen`. Datalog cte JEN CM7 (flash je fyzicky tady) — proto tudy.
 * ⚠️ BLOKUJICI (W25Q cteni pod qspiMutexHandle) -> vola VYHRADNE defaultTask, jako
 * datalog_tick; probiha jen kdyz uzivatel na webu vyzada dlouhou historii, ne
 * periodicky. Na obsazenou flash se neceka, zkusi se v dalsim tiku (nezdrzi watchdog).
 * Uplna obalka cte SOUVISLE useky -> davky po 64 zaznamech (`datalog_visit_try`);
 * jednotliva cteni zustala jen tam, kde se zaznamy preskakuji. */
typedef struct {                  /* co se sbira z jednoho bucketu */
    uint64_t min, max;            /* obalka kmitoctu, 0 = zatim nic */
    datalog_rec_t first;          /* reprezentant bucketu (prvni precteny) */
    uint8_t  have_first;
    uint32_t scanned;             /* prectenych zaznamu od zacatku pozadavku */
} log_env_t;

static void log_env_add(void *ctx, const datalog_rec_t *r)
{
    log_env_t *e = (log_env_t *)ctx;
    e->scanned++;
    if (!e->have_first) { e->first = *r; e->have_first = 1u; }
    if (r->freq_x100000 == 0u) return;                /* 0 = tehdy nebyl FPGA link */
    if (e->min == 0u || r->freq_x100000 < e->min) e->min = r->freq_x100000;
    if (r->freq_x100000 > e->max)                 e->max = r->freq_x100000;
}

void ipc_datalog_service(void)
{
    /* Stav rozpracovaneho pozadavku — cteni se DAVKUJE pres vic volani (viz nize). */
    static uint32_t s_gen;            /* generace, kterou prave obsluhujeme (0 = nic) */
    static uint32_t s_records;        /* pocet zaznamu v logu (zjisteno na zacatku) */
    static uint32_t s_from;
    static uint16_t s_want, s_step, s_bucket, s_got, s_per_bucket, s_sub, s_k;
    static uint8_t  s_env, s_full;
    static log_env_t s_acc;           /* aktualni bucket + pocet prectenych */

    uint32_t req = g_ipc.log.req_gen;
    if (req == g_ipc.log.resp_gen) return;          /* zadny novy pozadavek */

    if (s_gen != req) {                              /* NOVY pozadavek -> priprav stav */
        datalog_status_t st;
        datalog_get_status(&st);
        s_records = st.records;
        _Static_assert(W25Q_DATALOG_SIZE / DATALOG_REC_SIZE < (1ul << 24), "pocet zaznamu se nevejde do resp_total_lo/hi (#493)");
        g_ipc.log.resp_total_lo = (uint16_t)st.records;
        g_ipc.log.resp_total_hi = (uint8_t)(st.records >> 16);

        s_want = g_ipc.log.req_count;
        if (s_want > IPC_LOG_CHUNK) s_want = IPC_LOG_CHUNK;
        s_step = g_ipc.log.req_step ? g_ipc.log.req_step : 1u;
        /* ⚠️ Kdyz log jeste nema dost zaznamu na pozadovane okno (typicky „30 dni" po
         * dvou dnech behu), pozadovany krok by nasbiral jen par bodu a graf by byl
         * temer prazdny. Krok se proto zmensi tak, aby se vyuzila CELA dostupna
         * historie; skutecne pokryty cas si klient odvodi z casovych znacek. */
        if (s_want > 0u && s_records > 0u) {
            uint32_t max_step = s_records / s_want;
            if (max_step < 1u) max_step = 1u;
            if ((uint32_t)s_step > max_step) s_step = (uint16_t)max_step;
        }
        s_from = g_ipc.log.req_from;
        s_env  = g_ipc.log.req_env ? 1u : 0u;

        /* Kolik zaznamu z KAZDEHO bucketu se opravdu precte. Bez obalky staci jeden
         * (reprezentant). S obalkou ideealne vsechny, ale jen do stropu
         * IPC_LOG_SCAN_MAX — nad nim se bucket VZORKUJE a `resp_full_env` to prizna. */
        if (!s_env || s_step <= 1u) {
            s_per_bucket = 1u; s_sub = 1u; s_full = (s_step <= 1u) ? 1u : 0u;
        } else {
            uint32_t total = (uint32_t)s_want * s_step;
            if (total <= IPC_LOG_SCAN_MAX) { s_per_bucket = s_step; s_full = 1u; }
            else {
                uint32_t pb = IPC_LOG_SCAN_MAX / (s_want ? s_want : 1u);
                if (pb < 1u) pb = 1u;
                s_per_bucket = (uint16_t)pb; s_full = 0u;
            }
            s_sub = (uint16_t)(s_step / s_per_bucket);
            if (s_sub < 1u) s_sub = 1u;
        }
        s_bucket = 0u; s_k = 0u; s_got = 0u;
        memset(&s_acc, 0, sizeof s_acc);
        s_gen = req;
    }

    /* ⚠️ ROZPOCET NA JEDNO VOLANI: cteni W25Q je blokujici a
     * defaultTask nesmi spinovat dele nez ~10 ms (viz watchdog v CLAUDE.md).
     * Zbytek se dobere v dalsich ticich; HTTP odpoved na CM4 na to ceka. */
    uint32_t budget = IPC_LOG_SCAN_BUDGET;
    while (s_bucket < s_want && budget > 0u) {
        uint32_t idx = s_from + (uint32_t)s_bucket * s_step + (uint32_t)s_k * s_sub;
        /* ⚠️ ROZLISUJ „log dosel" od „cteni se nepovedlo". `datalog_read_back` vraci
         * false v obou pripadech, ale znamenaji neco jineho: mimo rozsah = konec
         * dat, kdezto neuspech je typicky jen ZANEPRAZDNENA flash (kratky timeout
         * QSPI mutexu, do ktereho obcas trefi datalog_tick nebo syscfg zapis).
         * Drive se oboji brala jako konec -> jedina kolize uprostred skenu by
         * uriznula zbytek grafu. U obalky se cte az IPC_LOG_SCAN_MAX zaznamu, takze na to
         * dojde skoro jiste; proto se neuspesny vzorek jen PRESKOCI. */
        int endofdata = (idx >= s_records);
        if (!endofdata) {
            uint32_t cost;
            int rr;                          /* < 0 = flash obsazena, jinak kolik vzorku bucketu je vyrizeno */
            /* 🔴 NA OBSAZENOU FLASH SE NECEKA (#413, brutal soak 2026-12-14). Drive
             * `datalog_read_back` cekal az 500 ms NA ZAZNAM, az 128 zaznamu na volani,
             * zatimco flash drzel `membench` sekundy -> defaultTask stal a fronta GPS
             * pretekla (178 kB zahozeno). Ted se tentyz zaznam zkusi v dalsim tiku. */
            if (s_sub == 1u && s_per_bucket > 1u) {  /* souvisly usek bucketu -> davka jednim prikazem */
                uint32_t n = (uint32_t)s_per_bucket - s_k;
                if (n > budget) n = budget;
                rr = datalog_visit_try(idx, n, log_env_add, &s_acc);
                cost = (rr > 0) ? (uint32_t)rr : 1u;
            } else {
                datalog_rec_t r;
                rr = datalog_read_back_try(idx, &r);
                if (rr > 0) log_env_add(&s_acc, &r);
                if (rr >= 0) rr = 1;                 /* i poskozeny zaznam je vyrizeny vzorek */
                cost = IPC_LOG_SINGLE_COST;
            }
            if (rr < 0) return;                      /* flash obsazena -> pokracuj priste */
            if (rr == 0) rr = 1;                     /* nic necteno: posunout se, jinak by se smycka zacyklila */
            budget = (budget > cost) ? budget - cost : 0u;   /* i neuspesne cteni stoji cas */
            s_k = (uint16_t)(s_k + (uint16_t)rr);
        }
        /* Na konci dat se rozpracovany bucket JESTE DOPISE (ma min vzorku, ale je
         * platny) — jinak by posledni bod grafu zmizel. */
        if (s_k >= s_per_bucket || endofdata) {      /* bucket hotov */
            if (s_acc.have_first) {
                const datalog_rec_t *r0 = &s_acc.first;
                ipc_log_rec_t *o = (ipc_log_rec_t *)&g_ipc.log.rec[s_got];
                o->t_unix       = r0->t_unix;
                o->freq_x100000 = r0->freq_x100000;
                o->freq_min_x100000 = s_acc.min;
                o->freq_max_x100000 = s_acc.max;
                o->t_ocxo_c100  = r0->t_ocxo_c100;
                o->t_board_c100 = r0->t_board_c100;
                o->ocxo_vc_mv   = (uint16_t)r0->ocxo_vc_mv;
                o->rf_mv        = (uint16_t)r0->rf_mv;
                o->vbat_mv      = (uint16_t)r0->vbat_mv;
                o->flags        = r0->flags;
                o->sats         = r0->sats;
                o->hdop10       = r0->hdop10;
                o->_pad         = 0u;
                s_got++;
            }
            s_bucket++; s_k = 0u;
            s_acc.have_first = 0u; s_acc.min = 0u; s_acc.max = 0u;
            if (endofdata) { s_bucket = s_want; break; }   /* dal uz data nejsou */
        }
    }
    if (s_bucket < s_want) return;                   /* jeste nehotovo, pokracuj priste */

    g_ipc.log.resp_count    = s_got;
    g_ipc.log.resp_scanned  = s_acc.scanned;
    g_ipc.log.resp_full_env = s_full;
    IPC_DMB();
    g_ipc.log.resp_gen = req;                        /* az PO naplneni rec[] -> CM4 vidi konzistentne */
}

/* ── v17: obsluha errlog transfer kanalu (CM4 -> CM7 -> CM4). ────────────────
 * Podstatne jednodussi nez `ipc_datalog_service`: `errlog_read_batch` uz sama
 * davkuje pod JEDNIM zamknutim QSPI (viz flightrec.c), takze na rozdil od
 * datalogu (ktery muze skenovat az IPC_LOG_SCAN_MAX zaznamu kvuli obalce) tu neni co
 * rozkladat pres vic ticku defaultTasku — jeden pozadavek (<= IPC_ERRLOG_CHUNK
 * zaznamu, typicky desitky) se vyridi v JEDNOM volani. */
void ipc_errlog_service(void)
{
    uint32_t req = g_ipc.errlog.req_gen;
    if (req == g_ipc.errlog.resp_gen) return;          /* zadny novy pozadavek */

    /* Docasny buffer NA STACKU by prekrocil rozpocet defaultTasku
     * (IPC_ERRLOG_CHUNK × sizeof(errlog_rec_t) = 64×32 B = 2048 B proti
     * stacku 384 slov = 1536 B) — proto `static`, stejny duvod jako u
     * ostatnich velkych bufferu selftestu (viz CLAUDE.md). Bezpecne: volani
     * jen z defaultTasku, jednovlaknove. */
    static errlog_rec_t s_tmp[IPC_ERRLOG_CHUNK];

    uint16_t want = g_ipc.errlog.req_count;
    if (want > IPC_ERRLOG_CHUNK) want = IPC_ERRLOG_CHUNK;
    if (g_ipc.errlog.req_from & IPC_ERRLOG_DENIK) {      /* #505: tentyz kanal vraci denik kalibraci (web `&d=1`) */
        const uint32_t from = g_ipc.errlog.req_from & ~IPC_ERRLOG_DENIK;
        uint32_t k = 0;
        for (uint32_t i = 0; i < want; i++) {
            denik_rec_t d;
            if (!denik_get(from + i, &d)) continue;
            volatile ipc_errlog_rec_t *o = &g_ipc.errlog.rec[k++];
            o->seq = d.seq; o->t_unix = d.t_unix; o->uptime_s = d.uptime_s; o->repeat = 0u; o->kind = (d.flags & DN_F_INIT) ? 201u : 200u;
            for (uint32_t c = 0; c < IPC_ERRLOG_TAG_LEN; c++) o->tag[c] = '\0';
            char x[80], t[128];
            denik_text(&d, x, sizeof x);
            snprintf(t, sizeof t, "%s: %s", denik_item(d.kind)->name, x);
            uint32_t len = (uint32_t)strlen(t);
            if (len >= IPC_ERRLOG_DETAIL_LEN) { len = IPC_ERRLOG_DETAIL_LEN - 1u; while (len && ((uint8_t)t[len] & 0xC0u) == 0x80u) len--; }   /* nerozriznout UTF-8 */
            t[len] = '\0';
            for (uint32_t c = 0; c <= len; c++) o->text[c] = t[c];
        }
        g_ipc.errlog.resp_count = (uint16_t)k; g_ipc.errlog.resp_total = (uint16_t)denik_count(); g_ipc.errlog.resp_dropped = 0u;
        IPC_DMB();
        g_ipc.errlog.resp_gen = req;
        return;
    }
    uint32_t got = errlog_read_batch(g_ipc.errlog.req_from, want, s_tmp);

    for (uint32_t i = 0; i < got; i++) {
        volatile ipc_errlog_rec_t *o = &g_ipc.errlog.rec[i];
        o->seq      = s_tmp[i].seq;
        o->t_unix   = s_tmp[i].t_unix;
        o->uptime_s = s_tmp[i].uptime_s;
        o->repeat   = s_tmp[i].repeat;
        o->kind     = s_tmp[i].kind;
        for (uint32_t k = 0; k < IPC_ERRLOG_TAG_LEN; k++) o->tag[k] = s_tmp[i].tag[k];
        char det[ERRLOG_DETAIL_LEN];
        errlog_fmt_detail(&s_tmp[i], det, sizeof det);
        for (uint32_t k = 0; k < IPC_ERRLOG_DETAIL_LEN; k++) o->text[k] = det[k];
    }

    g_ipc.errlog.resp_count   = (uint16_t)got;
    g_ipc.errlog.resp_total   = (uint16_t)(errlog_count()   > 0xFFFFu ? 0xFFFFu : errlog_count());
    g_ipc.errlog.resp_dropped = (uint16_t)(errlog_dropped() > 0xFFFFu ? 0xFFFFu : errlog_dropped());
    IPC_DMB();
    g_ipc.errlog.resp_gen = req;                        /* az PO naplneni rec[] -> CM4 vidi konzistentne */
}

/* ── v26: obsluha raw transfer kanalu (web /api/raw, STATUS #308 E). ─────────
 * Kopie <= IPC_RAW_CHUNK zaznamu ze `sdram_log` (SDRAM, cacheable na CM7) do SRAM4.
 * Neblokuje producenta (FpgaTask): `sdram_log_read_abs` jen cte a na konci overi, ze mu
 * producent data pod rukama neprepsal. Trva desitky µs, takze se vyridi v JEDNOM volani. */
void ipc_raw_service(void)
{
    uint32_t req = g_ipc.raw.req_gen;
    if (req == g_ipc.raw.resp_gen) return;              /* zadny novy pozadavek */

    /* `static` ze stejneho duvodu jako u errlog: 100 x 32 B = 3,2 kB by stack defaultTasku
     * (1,5 kB) neunesl. Volani jen z defaultTasku, jednovlaknove. */
    static sdram_log_rec_t s_tmp[IPC_RAW_CHUNK];

    uint16_t want = g_ipc.raw.req_count;
    if (want > IPC_RAW_CHUNK) want = IPC_RAW_CHUNK;
    sdram_log_win_t w;
    uint32_t first = 0, got = 0;
    uint8_t  fl = 0;
    (void)sdram_log_read_abs(0u, NULL, 0u, NULL, &w);   /* jen okno: epocha, hlava, nejstarsi */
    uint32_t from = g_ipc.raw.req_from;
    if (g_ipc.raw.req_epoch != w.epoch) { from = 0u; if (g_ipc.raw.req_epoch != 0u) fl |= IPC_RAW_F_NEWEP; }
    /* F-0238 pojistka: kurzor ZA hlavou je ve stejne epose nemozny -> klient zna jinou radu se shodnym cislem
     * (napr. z predchoziho behu, kdyby se cislo epochy po restartu nahodou shodlo) -> zacit od nejstarsiho. */
    else if (from > w.head) { from = 0u; fl |= IPC_RAW_F_NEWEP; }
    uint32_t ep0 = w.epoch;
    for (int pokus = 0; pokus < 2; pokus++) {           /* producent mohl behem kopie prepsat data / zmenit epochu */
        got = sdram_log_read_abs(from, s_tmp, want, &first, &w);
        if (got > 0u || first >= w.head) break;         /* data, nebo opravdu nic noveho */
        if (w.epoch != ep0) { from = 0u; fl |= IPC_RAW_F_NEWEP; ep0 = w.epoch; }
    }
    if (from != 0u && first > from) fl |= IPC_RAW_F_TRUNC;
    if (w.ready) fl |= IPC_RAW_F_READY;
    if (w.sim)   fl |= IPC_RAW_F_SIM;

    for (uint32_t i = 0; i < got; i++) {
        volatile ipc_raw_rec_t *o = &g_ipc.raw.rec[i];
        o->seq = s_tmp[i].seq; o->t_ms = s_tmp[i].t_ms;
        o->fa_uhz = s_tmp[i].fa_uhz; o->flags = s_tmp[i].flags; o->_pad = 0;
    }
    g_ipc.raw.resp_epoch   = w.epoch;
    g_ipc.raw.resp_first   = first;
    g_ipc.raw.resp_head    = w.head;
    g_ipc.raw.resp_oldest  = w.oldest;
    g_ipc.raw.resp_gate_ns = w.gate_ns;
    g_ipc.raw.resp_count   = (uint16_t)got;
    g_ipc.raw.resp_flags   = fl;
    IPC_DMB();
    g_ipc.raw.resp_gen = req;                           /* az PO naplneni rec[] -> CM4 vidi konzistentne */
}

/* Posledni REALNY kmitocet /4 [Hz] (pro NULL_ACQ). @return 1 = platne. */
static int ipc_real_freq_hz(double *hz)
{
    fpga_meas_t m;
    if (fpga_freq_get_last(&m) && (m.measurement_status & 0x01u)
        && !(m.error_flags & FPGA_ERR_SIGNAL_LOST)) {
        *hz = (double)m.frequency_x100000 / 100000.0;
        return 1;
    }
    return 0;
}

/* Aplikuje JEDEN CFG_SET klic na PREDANOU cfg (mirror scpi_calc_set — testovatelne na
 * lokalni cfg). @return 1 = klic rozpoznan a aplikovan. NULL_ACQ potrebuje platny freq_hz
 * (>0); jinak 0 (neni co nulovat). Bool klice berou `arg`, double klice `argd`. */
/* ⚠️⚠️ `SCPI_CFG_*` (scpi.h) a `IPC_CFG_*` (ipc_shared.h) jsou DVA paralelní
 * výčty, které MUSÍ sedět 1:1. CM4 SCPI parser vyrobí `SCPI_CFG_*` klíč, pošle
 * ho cmd ringem jako `ipc_cmd_t.key` a `ipc_cfg_apply()` ho níže přečte jako
 * `IPC_CFG_*` — mezi nimi NENÍ žádný převod, je to holý přenos čísla.
 * Kdyby někdo do jednoho výčtu vložil položku, hodnoty by se tiše posunuly a
 * třeba `CALC:LIM:LOW` by zapsal do `null_ref`: bez chyby, bez varování,
 * jen špatná data. Doteď to nešlo odhalit ani teoreticky — ty dvě hlavičky se
 * nikdy nepotkaly v jedné translation unit. `scpi.h` se sem includuje
 * VÝHRADNĚ kvůli téhle kontrole.
 * (Alternativa = smazat tenhle duplikát a volat rovnou `scpi_cfg_apply()`,
 * které je veřejné a pure. Je to čistší, ale mění dvoujádrový kontrakt —
 * záměrně to nedělám bez zadání.) */
_Static_assert((int)SCPI_CFG_MATH_EN  == (int)IPC_CFG_MATH_EN,  "SCPI/IPC klic MATH_EN se rozesel");
_Static_assert((int)SCPI_CFG_MATH_M   == (int)IPC_CFG_MATH_M,   "SCPI/IPC klic MATH_M se rozesel");
_Static_assert((int)SCPI_CFG_MATH_B   == (int)IPC_CFG_MATH_B,   "SCPI/IPC klic MATH_B se rozesel");
_Static_assert((int)SCPI_CFG_NULL_EN  == (int)IPC_CFG_NULL_EN,  "SCPI/IPC klic NULL_EN se rozesel");
_Static_assert((int)SCPI_CFG_NULL_ACQ == (int)IPC_CFG_NULL_ACQ, "SCPI/IPC klic NULL_ACQ se rozesel");
_Static_assert((int)SCPI_CFG_LIM_EN   == (int)IPC_CFG_LIM_EN,   "SCPI/IPC klic LIM_EN se rozesel");
_Static_assert((int)SCPI_CFG_LIM_LO   == (int)IPC_CFG_LIM_LO,   "SCPI/IPC klic LIM_LO se rozesel");
_Static_assert((int)SCPI_CFG_LIM_HI   == (int)IPC_CFG_LIM_HI,   "SCPI/IPC klic LIM_HI se rozesel");
_Static_assert((int)SCPI_CFG_GATE     == (int)IPC_CFG_GATE,     "SCPI/IPC klic GATE se rozesel");
_Static_assert((int)SCPI_CFG_CHAN     == (int)IPC_CFG_CHAN,     "SCPI/IPC klic CHAN se rozesel");
_Static_assert((int)SCPI_CFG_RUN      == (int)IPC_CFG_RUN,      "SCPI/IPC klic RUN se rozesel");
_Static_assert((int)SCPI_CFG_STATS_CLR == (int)IPC_CFG_STATS_CLR, "SCPI/IPC klic STATS_CLR se rozesel");
_Static_assert((int)SCPI_CFG_DUAL      == (int)IPC_CFG_DUAL,      "SCPI/IPC klic DUAL se rozesel");

/* ⚠️ Totez pro masku platnosti: `snap.sens_valid` se na CM4 priradi PRIMO do
 * `scpi_src_t.valid`, takze bitove pozice musi sedet 1:1 se `SCPI_V_*`.
 * Rozejiti by nebylo videt jako chyba — jen by treba `MEAS:VOLT? P5` hlasilo
 * NaN misto hodnoty (nebo hur: hodnotu misto NaN). */
_Static_assert((int)SCPI_V_FREQ    == (int)IPC_V_FREQ,    "SCPI/IPC bit FREQ se rozesel");
_Static_assert((int)SCPI_V_DIV16   == (int)IPC_V_DIV16,   "SCPI/IPC bit DIV16 se rozesel");
_Static_assert((int)SCPI_V_FRAME   == (int)IPC_V_FRAME,   "SCPI/IPC bit FRAME se rozesel");
_Static_assert((int)SCPI_V_T_OCXO  == (int)IPC_V_T_OCXO,  "SCPI/IPC bit T_OCXO se rozesel");
_Static_assert((int)SCPI_V_T_BOARD == (int)IPC_V_T_BOARD, "SCPI/IPC bit T_BOARD se rozesel");
_Static_assert((int)SCPI_V_T_MCU   == (int)IPC_V_T_MCU,   "SCPI/IPC bit T_MCU se rozesel");
_Static_assert((int)SCPI_V_T_FPGA  == (int)IPC_V_T_FPGA,  "SCPI/IPC bit T_FPGA se rozesel");
_Static_assert((int)SCPI_V_VC      == (int)IPC_V_VC,      "SCPI/IPC bit VC se rozesel");
_Static_assert((int)SCPI_V_RF      == (int)IPC_V_RF,      "SCPI/IPC bit RF se rozesel");
_Static_assert((int)SCPI_V_V12     == (int)IPC_V_V12,     "SCPI/IPC bit V12 se rozesel");
_Static_assert((int)SCPI_V_V5      == (int)IPC_V_V5,      "SCPI/IPC bit V5 se rozesel");
_Static_assert((int)SCPI_V_VREF    == (int)IPC_V_VREF,    "SCPI/IPC bit VREF se rozesel");
_Static_assert((int)SCPI_V_VBAT    == (int)IPC_V_VBAT,    "SCPI/IPC bit VBAT se rozesel");
_Static_assert((int)SCPI_V_GPS     == (int)IPC_V_GPS,     "SCPI/IPC bit GPS se rozesel");

/* ── W1 (2026-08-22): stav MERENI (brana/kanal/RUN) z CM4 ────────────────────
 * ⚠️ Tohle NEPATRI do `ipc_cfg_apply` (to je cista funkce nad `meas_cfg_t`, kterou
 * pousti i selftest nad lokalni kopii) — stav mereni vlastni UiTask, ne `g_meas_cfg`.
 * `ipc_service` bezi v defaultTasku, takze se sem zapisuje jen POZADAVEK a UiTask ho
 * aplikuje (`screen_main_apply_cfg_req`) vcetne prekresleni footeru a persistence.
 *
 * Je to ZAMERNE tentyz most, jaky uz pouziva SCPI pres USB (`scpi_src_set_cfg_cm7`) —
 * ne druha cesta, ktera by se casem rozesla. Skladame na AKTUALNI hodnotu, aby dva
 * SETy za sebou nesmazaly jeden druhy.
 * ⚠️ Funkce je NECISTA (globaly) → nesmi se volat z `ipc_selftest`.
 * ⚠️ Do W1 tyhle klice spadaly do `default: return 0`, takze z CM4 NESLO RUN/STOP,
 * branu ani kanal — dokumentace tvrdila opak (viz WEB_UI_PLAN.md, nalez 1.1).
 * @return 1 = prijato. */
static int ipc_ui_cfg_apply(uint8_t key, uint32_t arg)
{
    uint8_t cur = g_ui_cfg_req_pend ? g_ui_cfg_req : g_ui_cfg;
    switch (key) {
        case IPC_CFG_GATE:                              /* arg = index presetu 0..4 */
            if (arg >= IPC_GATE_N) return 0;
            cur = IPC_UICFG_SET_GATE(cur, arg);
            break;
        case IPC_CFG_CHAN:                              /* mame jen kanal 0/1 */
            if (arg > 1u) return 0;
            cur = (uint8_t)((cur & ~(1u << 1)) | ((arg & 1u) << 1));
            break;
        case IPC_CFG_RUN:
            /* ⚠️ Na rozdil od GATE/CHAN se validace pridava az ted (2026-08-23, HW test
             * odhalil): `arg` != 0/1 se drive tise bralo jako "bez", stejny (existujici)
             * vzor jako CM7 SCPI backend `scpi_src_set_cfg_cm7`. Tady se ale utahuje,
             * protoze `ipccmd run <cislo>` je primy vstup z UART bez SCPI bool parseru
             * (ON/OFF/1/0) pred sebou — bez teto kontroly `run 9` tise projde jako "run". */
            if (arg > 1u) return 0;
            cur = (uint8_t)((cur & ~(1u << 4)) | ((arg ? 1u : 0u) << 4));
            break;
        default: return 0;
    }
    g_ui_cfg_req = cur;
    g_ui_cfg_req_pend = 1;      /* az teprve ted -> UiTask cte hotovou hodnotu */
    return 1;
}

static int ipc_cfg_apply(meas_cfg_t *c, uint8_t key, uint32_t arg, double argd, double freq_hz)
{
    switch (key) {
        case IPC_CFG_MATH_EN:  c->math_en  = arg ? 1u : 0u; return 1;
        case IPC_CFG_MATH_M:   c->m  = argd; return 1;
        case IPC_CFG_MATH_B:   c->b  = argd; return 1;
        case IPC_CFG_NULL_EN:  c->null_en  = arg ? 1u : 0u; return 1;
        case IPC_CFG_NULL_ACQ: if (freq_hz > 0.0) { meas_math_capture_null(c, freq_hz); return 1; } return 0;
        case IPC_CFG_LIM_EN:   c->limit_en = arg ? 1u : 0u; return 1;
        case IPC_CFG_LIM_LO:   c->lo = argd; return 1;
        case IPC_CFG_LIM_HI:   c->hi = argd; return 1;
        default:               return 0;
    }
}

/* ── Servis prikazu z CM4 (cmd ring -> odpoved do resp ringu). Vola defaultTask.
 * NOP echuje OK; CFG_SET aplikuje Math/limit config na predanou cfg; neznamy typ/klic
 * -> status=1. Jadro nad DANYMI ringy+cfg → testovatelne na lokalni kopii. */
static int ipc_service_rings(volatile ipc_cmd_ring_t *cmd, volatile ipc_resp_ring_t *resp,
                             meas_cfg_t *cfg, double freq_hz)
{
    int handled = 0;
    ipc_cmd_t c;
    while (ipc_ring_cmd_pop(cmd, &c)) {
        ipc_resp_t r = { .id = c.id, .status = 0u, ._pad = 0, .value = c.arg };
        switch (c.type) {
            case IPC_CMD_NOP:      break;                       /* zdravi ringu — echo OK */
            case IPC_CMD_CFG_SET:
                /* Klice stavu mereni jdou mostem do UiTasku, Math/limity na predanou cfg.
                 * ⚠️ Rozdeleni je nutne: `ipc_cfg_apply` je cista funkce nad `meas_cfg_t`
                 * (bezi i v selftestu nad lokalni kopii), kdezto GATE/CHAN/RUN sahaji na globaly. */
                if (c.key == IPC_CFG_GATE || c.key == IPC_CFG_CHAN || c.key == IPC_CFG_RUN) {
                    if (!ipc_ui_cfg_apply(c.key, c.arg)) r.status = 1u;
                } else if (c.key == IPC_CFG_STATS_CLR) {
                    g_stats_reset_req = 1;      /* stav statistiky vlastni UiTask (screen_main_stats_reset) -> jen pozadavek */
                } else if (c.key == IPC_CFG_DUAL) {
                    g_dual_web = c.arg ? 1u : 0u;   /* v0.45.23: UiTask z toho slozi pozadavek na FPGA (app_gpsdo_tick) */
                } else if (!ipc_cfg_apply(cfg, c.key, c.arg, c.argd, freq_hz)) {
                    r.status = 1u;
                }
                break;
            /* Starsi „prikazove" varianty tehoz (CM4 muze poslat obojí). */
            case IPC_CMD_GATE:     if (!ipc_ui_cfg_apply(IPC_CFG_GATE, c.arg)) r.status = 1u; break;
            case IPC_CMD_CHAN:     if (!ipc_ui_cfg_apply(IPC_CFG_CHAN, c.arg)) r.status = 1u; break;
            case IPC_CMD_RUNSTOP:  if (!ipc_ui_cfg_apply(IPC_CFG_RUN,  c.arg)) r.status = 1u; break;
            case IPC_CMD_LOG:      datalog_set_enabled(c.arg ? 1 : 0); break;
            default:               r.status = 1u; break;
        }
        ipc_ring_resp_push(resp, &r);   /* pri plnem resp ringu se odpoved zahodi (CM4 si vyzada znovu) */
        handled++;
    }
    return handled;
}

/* Produkcni servis: kopie g_meas_cfg -> local, aplikace CFG_SET, commit JEN pri realne
 * zmene (jinak by 100Hz commit klobrcoval soubezne zapisy UI/USB SCPI do g_meas_cfg).
 * Zbytkovy race (UI zmeni mezi kopii a commitem) je stejny jako u scpi.c SET — vzacny,
 * config je user-driven. NULL_ACQ dostane realny kmitocet z FPGA. */
int ipc_service(void)
{
    /* ⚠️ Fast-path: prazdny cmd ring = bezna cesta (100 Hz z defaultTasku, CM4 posila
     * prikazy zridka) -> okamzity return. Bez toho by se KAZDY tik delala 2× kopie
     * g_meas_cfg + fpga_freq_get_last (oboji IRQ-off) + memcmp naprazdno. SPSC empty
     * check (head==tail) je jen porovnani dvou volatile citacu; pripadny stale head
     * jen o tik zpozdi zpracovani (pop uvnitr ma spravne DMB). */
    if (g_ipc.cmd.head == g_ipc.cmd.tail) return 0;

    meas_cfg_t before, cfg;
    taskENTER_CRITICAL(); before = cfg = g_meas_cfg; taskEXIT_CRITICAL();
    double fhz = 0.0; (void)ipc_real_freq_hz(&fhz);
    int n = ipc_service_rings(&g_ipc.cmd, &g_ipc.resp, &cfg, fhz);
    if (memcmp(&cfg, &before, sizeof cfg) != 0) {   /* commit jen kdyz CFG_SET neco zmenil */
        taskENTER_CRITICAL(); g_meas_cfg = cfg; taskEXIT_CRITICAL();
    }
    return n;
}

/* ── Liveness CM4: heartbeat ve snapshotu CM4 roste ~1/s. @return 1 = zivy
 * (pokrocil za posledni ~3 s). Bez beziciho CM4 vraci vzdy 0 (spravne). */
int ipc_cm4_alive(void)
{
    static uint32_t s_last_hb, s_last_ms;
    uint32_t hb  = g_ipc.cm4.heartbeat;
    uint32_t now = osKernelGetTickCount();
    if (g_ipc.cm4.magic != IPC_MAGIC) return 0;   /* CM4 jeste nezapsal magic */
    if (hb != s_last_hb) { s_last_hb = hb; s_last_ms = now; return 1; }
    return (now - s_last_ms) < 3000u;
}

/* ── CM4 vlastni zatez [%] z heartbeatu (pro "CM4:xx%" v headeru). Bez CM4 (magic
 * nezapsan) vraci 0. Clamp 0..100. */
uint32_t ipc_cm4_cpu_pct(void)
{
    if (g_ipc.cm4.magic != IPC_MAGIC) return 0u;
    uint32_t p = g_ipc.cm4.cm4_cpu_pct;
    return (p > 100u) ? 100u : p;
}

/* ── Uptime CM4 [s] z heartbeatu (`now / 1000` z jejiho HAL_GetTick). Slouzi k OVERENI, zda ms tik CM4 bezi spravne (STATUS #436).
 * Bez CM4 (magic nezapsan) vraci 0. */
uint32_t ipc_cm4_uptime_s(void)
{
    if (g_ipc.cm4.magic != IPC_MAGIC) return 0u;
    return g_ipc.cm4.cm4_uptime_s;
}

/* ── Velikost obrazu CM4 (v16) — pro okno PAMET, viz app_gpsdo.c. Bez CM4
 * (magic nezapsan) vraci 0 a vynuluje oba vystupy (degradovane "--"). */
int ipc_cm4_mem(uint32_t *flash_bytes, uint32_t *ram_bytes)
{
    if (g_ipc.cm4.magic != IPC_MAGIC) {
        if (flash_bytes) *flash_bytes = 0u;
        if (ram_bytes)   *ram_bytes   = 0u;
        return 0;
    }
    if (flash_bytes) *flash_bytes = g_ipc.cm4.cm4_flash_bytes;
    if (ram_bytes)   *ram_bytes   = g_ipc.cm4.cm4_ram_bytes;
    return 1;
}

int ipc_cm4_stack(uint32_t *free_b, uint32_t *total_b)
{
    uint32_t ram = 0u;
    if (!ipc_cm4_mem(NULL, &ram) || ram >= 128u * 1024u) return 0;
    if (free_b)  *free_b  = (uint32_t)g_ipc.ext.cm4_stk_free_w * 4u;
    if (total_b) *total_b = 128u * 1024u - ram;
    return 1;
}

/* ── Stav ETH linky z CM4 (v5, F1). @return 1 = link UP. Vyplni volitelne
 * speed [Mbps], duplex (0=half/1=full) a IP (oktety a.b.c.d v uint32). Bez zapsaneho
 * CM4 magicu vraci 0 a nuluje vystupy (degradovane "NET: down"). */
int ipc_cm4_net(uint8_t *speed_mbps, uint8_t *duplex, uint32_t *ip)
{
    if (g_ipc.cm4.magic != IPC_MAGIC) {
        if (speed_mbps) *speed_mbps = 0;
        if (duplex)     *duplex     = 0;
        if (ip)         *ip         = 0;
        return 0;
    }
    if (speed_mbps) *speed_mbps = g_ipc.cm4.net_speed_mbps;
    if (duplex)     *duplex     = g_ipc.cm4.net_duplex;
    if (ip)         *ip         = g_ipc.cm4.net_ip;
    return g_ipc.cm4.net_link ? 1 : 0;
}

/* ── Vysledek ETH bring-upu na CM4 (v6, F3). @return 1 = HAL_ETH_Init proslo.
 * `phy_id` = PHYID1<<16|PHYID2 (LAN8742A 0x0007C131), 0 = neprecteno.
 * Stejna degradace jako ipc_cm4_net: bez CM4 magicu 0 + vynulovany vystup.
 * ⚠️ init_ok == 0 znamena "CM4 se k MDIO nedostala" (typicky stoji RMII REF_CLK),
 * NE "PHY mlci" — PHY ID se cte az po uspesnem initu (nastaveny MDIO CSR clock). */
int ipc_cm4_eth(uint32_t *phy_id)
{
    if (g_ipc.cm4.magic != IPC_MAGIC) {
        if (phy_id) *phy_id = 0;
        return 0;
    }
    if (phy_id) *phy_id = g_ipc.cm4.eth_phy_id;
    return g_ipc.cm4.eth_init_ok ? 1 : 0;
}

/* ── Pocitadla vyslani z CM4 (v18, audit F-0138). Do teto opravy se
 * `g_eth_tx_ok`/`g_eth_tx_err` inkrementovaly na CM4, ale nikdo je necetl —
 * byly dosazitelne jen ladici sondou, ktera za behu zabiji I2C4 do power-cyklu.
 * ⚠️ Navratova hodnota rika jen „CM4 zapsala magic", NE ze vysilani funguje:
 * `ok == 0` pri zive CM4 je prave ta diagnoza „neodeslala ani jeden paket". */
int ipc_cm4_eth_tx(uint16_t *ok, uint8_t *err)
{
    if (g_ipc.cm4.magic != IPC_MAGIC) {
        if (ok)  *ok  = 0u;
        if (err) *err = 0u;
        return 0;
    }
    if (ok)  *ok  = g_ipc.cm4.eth_tx_ok;
    if (err) *err = g_ipc.cm4.eth_tx_err;
    return 1;
}

/* ── IPC_VERSION obrazu CM4 (v6). 0 = CM4 nezapsala magic, nebo bezi starsi obraz,
 * ktery verzi nehlasi. Existuje proto, ze nesoulad bank byl do ted TICHY: CM4 pri
 * neshode jen prestane cist snapshot, ale heartbeat publikuje dal -> `ipc_cm4_alive()`
 * hlasi ZIVOU CM4 a v headeru svití "4:xx%", takze to vypada v poradku. */
uint8_t ipc_cm4_ipc_version(void)
{
    if (g_ipc.cm4.magic != IPC_MAGIC) return 0u;
    return g_ipc.cm4.cm4_ipc_version;
}

/* ── Vysledek `scpi_selftest()` na CM4 (v7, W2). Bez ziveho CM4 vraci 0 (stejna
 * degradace jako ostatni ipc_cm4_* gettery). */
uint8_t ipc_cm4_scpi_selftest(void)
{
    if (g_ipc.cm4.magic != IPC_MAGIC) return 0u;
    return g_ipc.cm4.scpi_selftest_ok;
}

/* ── Vysledek `httpd_min_selftest()` na CM4 (v9, W4). Stejna degradace. */
uint8_t ipc_cm4_fault(uint32_t *pc, uint32_t *lr, uint32_t *cfsr)
{
    uint8_t k = g_ipc.cm4.cm4_fault_kind;
    if (k == 0u) return 0u;
    if (pc)   *pc   = g_ipc.cm4.cm4_fault_pc;
    if (lr)   *lr   = g_ipc.cm4.cm4_fault_lr;
    if (cfsr) *cfsr = g_ipc.cm4.cm4_fault_cfsr;
    return k;
}

uint8_t ipc_cm4_httpd_selftest(void)
{
    if (g_ipc.cm4.magic != IPC_MAGIC) return 0u;
    return g_ipc.cm4.httpd_selftest_ok;
}

/* ── Pure-logic selftest: seqlock parita + cteni-retry + cmd/resp ring
 * (push/pop/wrap/full/empty) + servis dispatch. Bezi nad LOKALNI instanci `t`
 * (static → nezatezuje stack malych tasku), takze NEsaha na zivy g_ipc → zadny
 * soubeh s ipc_publish/ipc_service z defaultTasku, kdyz se selftest spusti za
 * behu (UART "selftest"). Neni reentrantni (run_selftests je serializovany). */
int ipc_selftest(void)
{
    static ipc_shared_t t;   /* lokalni IPC instance (bss, ~0,5 kB), NE g_ipc */
    int ok = 1;

    /* Razitko: magic/verze/velikost + seq sude (konzistentni). */
    ipc_stamp(&t);
    ok &= (t.snap.magic == IPC_MAGIC);
    ok &= (t.snap.version == (uint16_t)IPC_VERSION);
    ok &= (t.snap.size == (uint16_t)sizeof(ipc_snapshot_t));
    ok &= ((t.snap.seq & 1u) == 0u);

    /* Seqlock parita: begin -> liche, end -> sude a +2. */
    uint32_t s0 = t.snap.seq;
    ipc_snap_wr_begin(&t.snap);
    ok &= (t.snap.seq & 1u);                       /* probiha zapis */
    ipc_snap_wr_end(&t.snap);
    ok &= ((t.snap.seq & 1u) == 0u) && (t.snap.seq == s0 + 2u);

    /* Ctenarsky protokol: mimo zapis nedava retry; rozecteny zapis (liche) ano. */
    { uint32_t s = ipc_snap_rd_begin(&t.snap); ok &= (ipc_snap_rd_retry(&t.snap, s) == 0); }
    ipc_snap_wr_begin(&t.snap);
    { uint32_t s = ipc_snap_rd_begin(&t.snap); ok &= (ipc_snap_rd_retry(&t.snap, s) != 0); }
    ipc_snap_wr_end(&t.snap);

    /* cmd ring: naplnit pres kapacitu -> drzi presne IPC_RING_N, FIFO poradi. */
    ipc_stamp(&t);
    ipc_cmd_t c = { .type = IPC_CMD_NOP, .key = 0, .id = 0, .arg = 0, .argd = 0 };
    int pushed = 0;
    for (int i = 0; i < IPC_RING_N + 3; i++) { c.id = (uint16_t)i; if (ipc_ring_cmd_push(&t.cmd, &c)) pushed++; }
    ok &= (pushed == IPC_RING_N);
    ipc_cmd_t o; int popped = 0, fifo = 1;
    while (ipc_ring_cmd_pop(&t.cmd, &o)) { if (o.id != (uint16_t)popped) fifo = 0; popped++; }
    ok &= (popped == IPC_RING_N) && fifo;
    ok &= (ipc_ring_cmd_pop(&t.cmd, &o) == 0);     /* prazdno */

    /* wrap pres hranici: push+pop opakovane posune head/tail za IPC_RING_N. */
    for (int i = 0; i < IPC_RING_N * 3; i++) {
        c.id = (uint16_t)(1000 + i);
        ok &= ipc_ring_cmd_push(&t.cmd, &c);
        ok &= ipc_ring_cmd_pop(&t.cmd, &o) && (o.id == (uint16_t)(1000 + i));
    }

    /* resp ring symetricky. */
    ipc_resp_t r = { .id = 7, .status = 0, ._pad = 0, .value = 42 }, rr;
    ok &= ipc_ring_resp_push(&t.resp, &r);
    ok &= ipc_ring_resp_pop(&t.resp, &rr) && rr.id == 7 && rr.value == 42;
    ok &= (ipc_ring_resp_pop(&t.resp, &rr) == 0);

    /* servis nad lokalni cfg: NOP echo, CFG_SET aplikace, neznamy typ status=1. */
    ipc_stamp(&t);
    meas_cfg_t tc; meas_math_defaults(&tc);
    ipc_cmd_t nop = { .type = IPC_CMD_NOP, .key = 0, .id = 55, .arg = 9, .argd = 0 };
    ipc_ring_cmd_push(&t.cmd, &nop);
    ok &= (ipc_service_rings(&t.cmd, &t.resp, &tc, 1e7) == 1);
    ipc_resp_t sr;
    ok &= ipc_ring_resp_pop(&t.resp, &sr) && sr.id == 55 && sr.status == 0 && sr.value == 9;
    /* CFG_SET M=2 pres ring -> aplikuje se na lokalni cfg. */
    ipc_cmd_t cs = { .type = IPC_CMD_CFG_SET, .key = IPC_CFG_MATH_M, .id = 56, .arg = 0, .argd = 2.0 };
    ipc_ring_cmd_push(&t.cmd, &cs);
    ipc_service_rings(&t.cmd, &t.resp, &tc, 1e7);
    ok &= ipc_ring_resp_pop(&t.resp, &sr) && sr.id == 56 && sr.status == 0;
    ok &= (tc.m > 1.99 && tc.m < 2.01);
    ipc_cmd_t bad = { .type = 0xFE, .key = 0, .id = 57, .arg = 0, .argd = 0 };
    ipc_ring_cmd_push(&t.cmd, &bad);
    ipc_service_rings(&t.cmd, &t.resp, &tc, 1e7);
    ok &= ipc_ring_resp_pop(&t.resp, &sr) && sr.id == 57 && sr.status == 1;

    /* ipc_cfg_apply primo — vsechny klice + edge (neznamy klic, NULL_ACQ bez/s freq). */
    {
        meas_cfg_t c2; meas_math_defaults(&c2);
        ok &= (ipc_cfg_apply(&c2, IPC_CFG_MATH_M, 0, 2.0, 0) == 1 && c2.m > 1.99 && c2.m < 2.01);
        ok &= (ipc_cfg_apply(&c2, IPC_CFG_MATH_B, 0, 100.0, 0) == 1 && c2.b > 99.9 && c2.b < 100.1);
        ok &= (ipc_cfg_apply(&c2, IPC_CFG_MATH_EN, 1, 0, 0) == 1 && c2.math_en == 1);
        ok &= (ipc_cfg_apply(&c2, IPC_CFG_LIM_LO, 0, 9.9e6, 0) == 1 && c2.lo > 9.8e6 && c2.lo < 10.0e6);
        ok &= (ipc_cfg_apply(&c2, IPC_CFG_LIM_HI, 0, 1.011e7, 0) == 1 && c2.hi > 1.010e7);
        ok &= (ipc_cfg_apply(&c2, IPC_CFG_LIM_EN, 1, 0, 0) == 1 && c2.limit_en == 1);
        ok &= (ipc_cfg_apply(&c2, 0xEE, 0, 0, 0) == 0);                      /* neznamy klic */
        ok &= (ipc_cfg_apply(&c2, IPC_CFG_NULL_ACQ, 0, 0, 0.0) == 0);        /* bez platneho freq */
        ok &= (ipc_cfg_apply(&c2, IPC_CFG_NULL_ACQ, 0, 0, 1e7) == 1 && c2.null_en == 1);  /* s freq */
    }

    /* F-0194: `selftest_pass` musi ze snapshotu vyjit STEJNE jako `g_selftest_res`
     * — jinak `*TST?` pres TCP/HTTP rika neco jineho nez USB/`/api/state`. Obe
     * hodnoty (PASS i FAIL), pres cisty `ipc_scpi_src_from_snap` nad lokalni `t`,
     * ne nad `g_ipc`.
     * 🔴 F-0196: `ipc_stamp()` (viz vyse) `t.snap.selftest_res` NEPLNI — jen
     * memsetuje snap na nulu a nastavi magic/version/size. Skutecne plneni dela
     * az `ipc_publish()` nad `g_ipc`, ne nad lokalni `t`. Bez explicitniho
     * dopsani zustavalo `t.snap.selftest_res` porad 0, `ss.selftest_pass` tedy
     * vzdy false, a assert `== 1` spolehlive spadl -> `ipc_selftest()` FAIL,
     * "SELFTEST: 15/16 FAIL #12" pri kazdem bootu. Puvodni komentar tvrdil
     * presny opak ("ktere ho plni ipc_stamp nize") — stejny vzorec jako L-0018,
     * ktery tato oprava sama cituje: overuj proti kodu, ne proti okolnimu textu. */
    {
        scpi_src_t ss; uint8_t save = g_selftest_res;
        g_selftest_res = 1; ipc_stamp(&t); t.snap.selftest_res = g_selftest_res;
        ok &= (ipc_scpi_src_from_snap(&ss, &t.snap) == 1) && (ss.selftest_pass == 1);
        g_selftest_res = 2; ipc_stamp(&t); t.snap.selftest_res = g_selftest_res;
        ok &= (ipc_scpi_src_from_snap(&ss, &t.snap) == 1) && (ss.selftest_pass == 0);
        g_selftest_res = save; ipc_stamp(&t);
    }

    return ok;
}

/* ══════════════ SCPI nad IPC snapshotem (priprava CM4 backendu, #25) ═════════
 * Naplni `scpi_src_t` VYHRADNE ze snapshotu — presne to, co bude delat CM4.
 * Viz komentar u deklarace v ipc_shared.h.
 *
 * ⚠️ Bity platnosti se prenaseji PRIMYM prirazenim (`valid = sens_valid`), ne
 * prekladem — SCPI_V_* a IPC_V_* maji ZAMERNE shodne pozice a hlidaji to
 * staticke asserty nize. Kdyby se rozesly, preklad by neprosel.
 *
 * ⚠️ Co snapshot NEMA, zustava nulove/neplatne — a to je spravne: lepe "nevim"
 * nez vymysleny udaj. Konkretne datalog (MMEM:*) snapshot nenese, takze CM4 na
 * ne odpovi prazdno; az to bude potreba, doplni se do snapshotu s bumpem
 * IPC_VERSION (dnes by to byla mrtva vaha).
 * 🔴 `selftest_pass` TADY DO 2026-09-27 CHYBNE STALO jako dalsi priklad —
 * nepravda: snapshot ho nese uz od zacatku (`selftest_res` nize, viz F-0088
 * a okolni pole), jen ho `ipc_scpi_src_from_snap` do F-0194 necetla (oprava
 * `ipc_scpi.c`). Tenhle komentar sam byl zdrojem omylu, ne jen jeho popisem —
 * priste overuj proti kodu, ne proti okolnimu textu (L-0018). */
_Static_assert((int)SCPI_V_FREQ    == (int)IPC_V_FREQ,    "SCPI/IPC bit FREQ se rozesel");
_Static_assert((int)SCPI_V_DIV16   == (int)IPC_V_DIV16,   "SCPI/IPC bit DIV16 se rozesel");
_Static_assert((int)SCPI_V_FRAME   == (int)IPC_V_FRAME,   "SCPI/IPC bit FRAME se rozesel");
_Static_assert((int)SCPI_V_T_OCXO  == (int)IPC_V_T_OCXO,  "SCPI/IPC bit T_OCXO se rozesel");
_Static_assert((int)SCPI_V_T_BOARD == (int)IPC_V_T_BOARD, "SCPI/IPC bit T_BOARD se rozesel");
_Static_assert((int)SCPI_V_T_MCU   == (int)IPC_V_T_MCU,   "SCPI/IPC bit T_MCU se rozesel");
_Static_assert((int)SCPI_V_T_FPGA  == (int)IPC_V_T_FPGA,  "SCPI/IPC bit T_FPGA se rozesel");
_Static_assert((int)SCPI_V_VC      == (int)IPC_V_VC,      "SCPI/IPC bit VC se rozesel");
_Static_assert((int)SCPI_V_RF      == (int)IPC_V_RF,      "SCPI/IPC bit RF se rozesel");
_Static_assert((int)SCPI_V_V12     == (int)IPC_V_V12,     "SCPI/IPC bit V12 se rozesel");
_Static_assert((int)SCPI_V_V5      == (int)IPC_V_V5,      "SCPI/IPC bit V5 se rozesel");
_Static_assert((int)SCPI_V_VREF    == (int)IPC_V_VREF,    "SCPI/IPC bit VREF se rozesel");
_Static_assert((int)SCPI_V_VBAT    == (int)IPC_V_VBAT,    "SCPI/IPC bit VBAT se rozesel");
_Static_assert((int)SCPI_V_GPS     == (int)IPC_V_GPS,     "SCPI/IPC bit GPS se rozesel");

/* ⚠️ `ipc_scpi_src_from_snap` se PRESTEHOVALA do `ipc_scpi.c` — je to cista funkce
 * (snapshot -> scpi_src_t) a linkuje se do OBOU jader, aby CM4 i testovaci cesta
 * `scpi ipc` na CM7 pouzivaly doslova tentyz kod a nemohly se rozejit. */


/* ══════════════════════════════════════════════════════════════════════════════════════════════════════════════════════
 * v34 (2026-12-15): SITOVE SLUZBY CM4 -- strana CM7 (popis a API v netsvc.h)
 * CM7 sluzby jen nastavuje a krmi daty; provozuje je CM4 (lwIP). Nastaveni jde seqlockem `netcfg`, vysledky se vraci v `netst`.
 * ══════════════════════════════════════════════════════════════════════════════════════════════════════════════════════ */
#include "netsvc.h"
#include "main.h"             /* HAL_GetTick, TIM5 */
#include <stdio.h>
#include <stdlib.h>

netsvc_cfg_t g_netsvc = {
    .flags = 0u, .ntp_offset_ms = 0,
    .influx = { {0, 0, 0, 0}, 8089u, 10u },     /* InfluxDB UDP listener / Telegraf socket_listener (obvykle 8089) */
    .syslog = { {0, 0, 0, 0}, 514u, 0u },
    .mqtt   = { {0, 0, 0, 0}, 1883u, 10u },
    .mqtt_user = "", .mqtt_pass = "",
};

extern osThreadId_t UartTaskHandle;                    /* freertos.c */

/* Vychozi a hranice period [s]. */
#define NETSVC_PERIOD_MIN   1u
#define NETSVC_PERIOD_MAX   3600u

void netsvc_init(void)
{
    /* TIM5: 32bitovy, 1 MHz (APB1 timer kernel 240 MHz, stejne jako TIM7 beeperu). Cte ho i CM4 (kotva casu pro NTP);
     * TIM5 v `.ioc` neni pouzit. Zapnuti hodin na CM7 stoji jen tady -- CM4 si zapne svoje (C2) samo. */
    __HAL_RCC_TIM5_CLK_ENABLE();
    TIM5->CR1  = 0u;
    TIM5->PSC  = 239u;
    TIM5->ARR  = 0xFFFFFFFFu;
    TIM5->EGR  = TIM_EGR_UG;
    TIM5->CR1  = TIM_CR1_CEN;
    g_ipc.tm.tim_ok = 1u;
}

/* ── nastaveni -> sdilena pamet ─────────────────────────────────────────────────────────────────────────────────────── */
static void netcfg_publish(void)
{
    ipc_netcfg_t *n = (ipc_netcfg_t *)&g_ipc.netcfg;
    g_ipc.netcfg.gen++; IPC_DMB();
    n->dhcp  = g_net_dhcp ? 1u : 0u;
    n->flags = g_netsvc.flags;
    n->ntp_offset_ms = g_netsvc.ntp_offset_ms;
    for (int i = 0; i < 4; i++) {
        n->ip[i]   = (uint8_t)(g_net_ip   >> (24 - 8 * i));      /* g_net_* je v poradi hostu (192.168.1.100 = 0xC0A80164) */
        n->mask[i] = (uint8_t)(g_net_mask >> (24 - 8 * i));
        n->gw[i]   = (uint8_t)(g_net_gw   >> (24 - 8 * i));
    }
    memcpy(&n->influx, &g_netsvc.influx, sizeof n->influx);
    memcpy(&n->syslog, &g_netsvc.syslog, sizeof n->syslog);
    memcpy(&n->mqtt,   &g_netsvc.mqtt,   sizeof n->mqtt);
    memcpy(n->mqtt_user, g_netsvc.mqtt_user, sizeof n->mqtt_user);
    memcpy(n->mqtt_pass, g_netsvc.mqtt_pass, sizeof n->mqtt_pass);
    IPC_DMB(); g_ipc.netcfg.gen++;
}

/* ── kotva casu pro NTP ─────────────────────────────────────────────────────────────────────────────────────────────── */
static void tm_publish(void)
{
    uint32_t u = 0u, f = 0u, k = 0u;
    int ok = rtc_time_anchor(&u, &f, &k);
    datalog_status_t st;
    datalog_get_status(&st);
    g_ipc.tm.gen++; IPC_DMB();
    g_ipc.tm.valid = ok ? 1u : 0u;
    if (ok) { g_ipc.tm.unix_s = u; g_ipc.tm.frac_us = f; g_ipc.tm.tick_us = k; }
    g_ipc.tm.log_records  = st.records;
    g_ipc.tm.log_period_s = datalog_period_s();
    IPC_DMB(); g_ipc.tm.gen++;
}

/* ── konzole pres sit ───────────────────────────────────────────────────────────────────────────────────────────────── */
static volatile uint8_t s_con_mute;      /* 1 = vystup se netee (echo Enteru u radku, ktery uz klient vidi) */
void netsvc_con_mute(int m) { s_con_mute = m ? 1u : 0u; }

void netsvc_con_tee(const uint8_t *p, uint32_t n)
{
    if (!g_ipc.con.attached || s_con_mute) return;
    const uint8_t from_uart = (osKernelGetState() == osKernelRunning) && (osThreadGetId() == UartTaskHandle);
    uint32_t h = g_ipc.con.tx_head;
    for (uint32_t i = 0; i < n; i++) {
        if ((uint32_t)(h - g_ipc.con.tx_tail) >= IPC_CON_TX) {
            g_ipc.con.tx_head = h;                         /* ukaz CM4, co uz je pripraveno, a pockej na uvolneni mista */
            if (from_uart) {                               /* UartTask nema watchdog; ostatni tasky nikdy neceka */
                for (uint32_t w = 0u; w < 40u && g_ipc.con.attached &&
                                      (uint32_t)(h - g_ipc.con.tx_tail) >= IPC_CON_TX; w++) osDelay(1);
            }
            if ((uint32_t)(h - g_ipc.con.tx_tail) >= IPC_CON_TX) { g_ipc.con.tx_dropped++; continue; }
        }
        g_ipc.con.tx[h & (IPC_CON_TX - 1u)] = p[i];
        h++;
    }
    IPC_DMB();
    g_ipc.con.tx_head = h;
}

/* Prikazy, ktere po siti NEJDOU: nici hardware nebo data (viz CLAUDE.md "zakazano na desce") nebo shazuji sbernici/jadro. */
int netsvc_cmd_denied(const char *line)
{
    static const char *const deny[] = { "i2cspeed", "stacktest", "qspitest", "storetest", "datalog erase", "si5356 init" };
    for (unsigned i = 0; i < sizeof deny / sizeof deny[0]; i++) {
        size_t l = strlen(deny[i]);
        if (strncmp(line, deny[i], l) == 0 && (line[l] == '\0' || line[l] == ' ')) return 1;
    }
    return 0;
}

static char    s_cl[96];                 /* radek z klienta site, ceka na UartTask */
static uint8_t s_cl_n, s_cl_ready;

static void con_rx_pump(void)
{
    if (!g_ipc.con.attached) {           /* klient odpojen -> zahod, co po nem zbylo (radek by se provedl naslepo) */
        g_ipc.con.rx_tail = g_ipc.con.rx_head;
        s_cl_n = 0u; s_cl_ready = 0u;
        return;
    }
    uint32_t tl = g_ipc.con.rx_tail;
    while (!s_cl_ready && tl != g_ipc.con.rx_head) {
        uint8_t b = g_ipc.con.rx[tl & (IPC_CON_RX - 1u)];
        tl++;
        if (b == '\n') {
            s_cl[s_cl_n] = '\0';
            if (s_cl_n > 0u) {
                if (netsvc_cmd_denied(s_cl)) {
                    static const char m[] = "ERR prikaz je po siti zakazan (jen USB)\r\n";
                    netsvc_con_tee((const uint8_t *)m, (uint32_t)sizeof m - 1u);
                } else {
                    s_cl_ready = 1u;
                }
            }
            if (!s_cl_ready) s_cl_n = 0u;
        } else if (b != '\r' && s_cl_n < sizeof s_cl - 1u) {
            s_cl[s_cl_n++] = (char)b;
        }
    }
    IPC_DMB();
    g_ipc.con.rx_tail = tl;
}

int netsvc_con_take_line(char *buf, size_t n)
{
    if (!s_cl_ready || n == 0u) return 0;
    size_t l = s_cl_n;
    if (l > n - 1u) l = n - 1u;
    memcpy(buf, s_cl, l);
    buf[l] = '\0';
    s_cl_n = 0u; s_cl_ready = 0u;
    return 1;
}

/* ── udalosti pro syslog a MQTT ─────────────────────────────────────────────────────────────────────────────────────── */
void netsvc_evt_put(uint8_t kind, uint8_t sev, uint32_t t_unix, const char *text)
{
    uint32_t h = g_ipc.evt.head;
    if ((uint32_t)(h - g_ipc.evt.tail) >= IPC_EVT_N) { g_ipc.evt.dropped++; return; }
    volatile ipc_evt_rec_t *r = &g_ipc.evt.rec[h & (IPC_EVT_N - 1u)];
    r->t_unix = t_unix;
    r->kind = kind;
    r->sev  = sev;
    size_t i = 0;
    for (; text[i] != '\0' && i < IPC_EVT_TXT - 1u; i++) r->text[i] = text[i];
    r->text[i] = '\0';
    IPC_DMB();
    g_ipc.evt.head = h + 1u;
}

/* ── hlavni tik (defaultTask) ───────────────────────────────────────────────────────────────────────────────────────── */
void netsvc_tick(void)
{
    static uint32_t s_tm_ms, s_cfg_ms;
    const uint32_t now = HAL_GetTick();
    if ((uint32_t)(now - s_tm_ms) >= 100u)  { s_tm_ms = now;  tm_publish(); }
    if ((uint32_t)(now - s_cfg_ms) >= 500u) { s_cfg_ms = now; netcfg_publish(); }
    con_rx_pump();
}

/* ── UART `net ...` ─────────────────────────────────────────────────────────────────────────────────────────────────── */
static const char *skip_sp(const char *s) { while (*s == ' ') s++; return s; }

/* a.b.c.d -> 4 oktety; vraci ukazatel za posledni cislici nebo NULL. */
static const char *parse_ip4(const char *s, uint8_t ip[4])
{
    for (int i = 0; i < 4; i++) {
        if (*s < '0' || *s > '9') return NULL;
        unsigned v = 0;
        int dg = 0;
        while (*s >= '0' && *s <= '9') { v = v * 10u + (unsigned)(*s - '0'); s++; if (++dg > 3) return NULL; }
        if (v > 255u) return NULL;
        ip[i] = (uint8_t)v;
        if (i < 3) { if (*s != '.') return NULL; s++; }
    }
    return s;
}

int netsvc_parse_target(const char *s, ipc_target_t *t, uint16_t defport)
{
    uint8_t ip[4];
    const char *e = parse_ip4(s, ip);
    if (e == NULL) return 0;
    unsigned port = defport;
    if (*e == ':') {
        e++;
        if (*e < '0' || *e > '9') return 0;
        port = 0;
        while (*e >= '0' && *e <= '9') { port = port * 10u + (unsigned)(*e - '0'); e++; if (port > 65535u) return 0; }
        if (port == 0u) return 0;
    }
    if (*e != '\0' && *e != ' ') return 0;
    memcpy(t->ip, ip, 4);
    t->port = (uint16_t)port;
    return 1;
}

static uint32_t ip4_host(const uint8_t ip[4]) { return ((uint32_t)ip[0] << 24) | ((uint32_t)ip[1] << 16) | ((uint32_t)ip[2] << 8) | ip[3]; }

static void print_tgt(const char *name, uint8_t flag, const ipc_target_t *t, int period)
{
    printf("  %-7s %s -> %u.%u.%u.%u:%u", name, (g_netsvc.flags & flag) ? "ZAP" : "VYP",
           (unsigned)t->ip[0], (unsigned)t->ip[1], (unsigned)t->ip[2], (unsigned)t->ip[3], (unsigned)t->port);
    if (period) printf(", perioda %u s", (unsigned)t->period_s);
    printf("\n");
}

void netsvc_print_status(void)
{
    const ipc_netst_t *s = (const ipc_netst_t *)&g_ipc.netst;
    printf("SIT SLUZBY (CM4): IP %s", g_net_dhcp ? "DHCP" : "staticka");
    if (!g_net_dhcp)
        printf(" %lu.%lu.%lu.%lu / %lu.%lu.%lu.%lu gw %lu.%lu.%lu.%lu (%s)",
               (unsigned long)(g_net_ip >> 24), (unsigned long)((g_net_ip >> 16) & 255u), (unsigned long)((g_net_ip >> 8) & 255u), (unsigned long)(g_net_ip & 255u),
               (unsigned long)(g_net_mask >> 24), (unsigned long)((g_net_mask >> 16) & 255u), (unsigned long)((g_net_mask >> 8) & 255u), (unsigned long)(g_net_mask & 255u),
               (unsigned long)(g_net_gw >> 24), (unsigned long)((g_net_gw >> 16) & 255u), (unsigned long)((g_net_gw >> 8) & 255u), (unsigned long)(g_net_gw & 255u),
               s->static_ok ? "uplatnena" : "CEKA na CM4");
    printf("\n");
    printf("  telnet  %s (TCP 23, vyzaduje povolene vzdalene ovladani %s), relace %s, prihlaseni %lu, chybne heslo %lu, zahozeno vystupu %lu B\n",
           (g_netsvc.flags & IPC_NET_FL_TELNET) ? "ZAP" : "VYP", g_web_ctrl_en ? "-- ano" : "-- ZAKAZANO, telnet nepusti nikoho",
           s->telnet_on ? "PRIHLASENA" : "zadna", (unsigned long)s->telnet_sess, (unsigned long)s->telnet_authfail,
           (unsigned long)g_ipc.con.tx_dropped);
    printf("  NTP     %s (UDP 123), korekce %d ms, dotazu %lu, odpovedi %lu, RTC %s, TIM5 %s\n",
           (g_netsvc.flags & IPC_NET_FL_NTP) ? "ZAP" : "VYP", (int)g_netsvc.ntp_offset_ms,
           (unsigned long)s->ntp_req, (unsigned long)s->ntp_ok,
           g_ipc.tm.valid ? "srovnane z GPS" : "NESROVNANE", g_ipc.tm.tim_ok ? "bezi" : "stoji");
    print_tgt("influx", IPC_NET_FL_INFLUX, &g_netsvc.influx, 1);
    printf("          odeslano %lu, chyb %lu\n", (unsigned long)s->influx_ok, (unsigned long)s->influx_err);
    print_tgt("syslog", IPC_NET_FL_SYSLOG, &g_netsvc.syslog, 0);
    printf("          odeslano %lu, chyb %lu, udalosti prevzato %lu, zahozeno %lu\n", (unsigned long)s->syslog_ok,
           (unsigned long)s->syslog_err, (unsigned long)s->evt_taken, (unsigned long)g_ipc.evt.dropped);
    print_tgt("mqtt", IPC_NET_FL_MQTT, &g_netsvc.mqtt, 1);
    printf("          uzivatel \"%s\", heslo %s, stav %s, zprav %lu, pripojeni %lu, chyb %lu\n", g_netsvc.mqtt_user,
           g_netsvc.mqtt_pass[0] ? "nastaveno" : "zadne",
           (s->mqtt_state == 2u) ? "PRIPOJENO" : (s->mqtt_state == 1u) ? "pripojuje" : (s->mqtt_state == 3u) ? "CHYBA" : "vypnuto",
           (unsigned long)s->mqtt_pub, (unsigned long)s->mqtt_conn, (unsigned long)s->mqtt_err);
    printf("  cerna skrinka CM4: %u vzorku v tomto behu, %u z predchoziho behu\n", (unsigned)s->bb_cur, (unsigned)s->bb_prev);
}

/* Jednoradkovy souhrn pro `status`. */
void netsvc_print_brief(void)
{
    const ipc_netst_t *s = (const ipc_netst_t *)&g_ipc.netst;
    printf("SIT SLUZBY: telnet %s%s, NTP %s (%lu/%lu), influx %s (%lu/%lu), syslog %s (%lu), mqtt %s | `net` = podrobnosti\n",
           (g_netsvc.flags & IPC_NET_FL_TELNET) ? "ZAP" : "VYP", s->telnet_on ? " (relace)" : "",
           (g_netsvc.flags & IPC_NET_FL_NTP) ? "ZAP" : "VYP", (unsigned long)s->ntp_ok, (unsigned long)s->ntp_req,
           (g_netsvc.flags & IPC_NET_FL_INFLUX) ? "ZAP" : "VYP", (unsigned long)s->influx_ok, (unsigned long)s->influx_err,
           (g_netsvc.flags & IPC_NET_FL_SYSLOG) ? "ZAP" : "VYP", (unsigned long)s->syslog_ok,
           (g_netsvc.flags & IPC_NET_FL_MQTT) ? ((s->mqtt_state == 2u) ? "PRIPOJENO" : "ZAP") : "VYP");
}

/* net <sluzba> <ip[:port]> | on | off | period <s>; vraci 1 = zpracovano. */
static int svc_arg(uint8_t flag, ipc_target_t *t, uint16_t defport, int has_period, const char *a)
{
    if (strcmp(a, "on") == 0)  { g_netsvc.flags |= flag; return 1; }
    if (strcmp(a, "off") == 0) { g_netsvc.flags = (uint8_t)(g_netsvc.flags & ~flag); return 1; }
    if (has_period && strncmp(a, "period ", 7) == 0) {
        long v = strtol(skip_sp(a + 7), NULL, 10);
        if (v < (long)NETSVC_PERIOD_MIN || v > (long)NETSVC_PERIOD_MAX) { printf("NET: perioda %u..%u s\n", NETSVC_PERIOD_MIN, NETSVC_PERIOD_MAX); return 1; }
        t->period_s = (uint16_t)v;
        return 1;
    }
    if (a[0] >= '0' && a[0] <= '9') {
        if (!netsvc_parse_target(a, t, defport)) { printf("NET: adresa ve tvaru a.b.c.d[:port]\n"); return 1; }
        return 1;
    }
    return 0;
}

/* Vypis jednoho paru z registru 25 LAN8742A (TDR Control/Status): 10:9 typ, 7:0 elektricka delka.
 * Vzdalenost = delka x konstanta pro neznamy typ kabelu (DS00001989A tab. 3-8: rozpojeni 0,769, zkrat 0,793 m),
 * typicka chyba +-5 az 13 m (tab. 3-9/3-10). Pri "zakonceno" se delka nehodnoti (pozn. pod tab. 3-11). */
static void net_tdr_pair(const char *name, uint16_t r25)
{
    static const char *const TYP[4] = { "neurceno (zadny odraz)", "ZKRAT", "ROZPOJENO", "zakonceno (v poradku)" };
    const unsigned typ = (r25 >> 9) & 3u, len = r25 & 0xFFu;
    printf("  %s: %s", name, TYP[typ]);
    if (typ == 1u || typ == 2u) {
        const unsigned dm = (len * (typ == 1u ? 793u : 769u) + 50u) / 100u;   /* decimetry */
        printf(", delka %u -> asi %u.%u m", len, dm / 10u, dm % 10u);
    }
    printf("  (reg25 0x%04X)\n", (unsigned)r25);
}

/* Delka kabelu a jeho zavada pro kartu SIT (v37). Linka 100 Mbit: odhad z utlumu (reg28 CBLN, +-20 m). Bez linky:
 * vysledek posledniho automatickeho TDR (CM4 ho spousti po 5 s bez linky, nejvys 1x / 10 s). Vraci 0 = informace,
 * 1 = upozorneni, 2 = zavada, -1 = bez dat. Text v cestine (fonty mono_18 ji maji). */
int ipc_eth_cable_text(char *b, unsigned n, int link_up, unsigned speed)
{
    static const uint8_t CBLN_M[16] = { 0, 0, 0, 0, 6, 17, 27, 38, 49, 59, 70, 81, 91, 102, 113, 123 };  /* tab. 3-11 */
    if (!g_ipc.eth.valid) { snprintf(b, n, "--"); return -1; }
    if (link_up) {
        const uint16_t cb = g_ipc.eth.cbln_now;
        if (speed != 100u || cb == 0xFFFFu) { snprintf(b, n, "odhad délky jen při 100 Mbit"); return 0; }
        const unsigned c = (cb >> 12) & 0xFu;
        /* Kroky CBLN jsou hrube (4 = 6 m, 5 = 17 m, +-20 m): pri 3 m kabelu desky rev. 2.1 hlasil 4 -> "6 m" klamalo. */
        if (c <= 4u) snprintf(b, n, "krátký, do ~10 m (z útlumu)");
        else        snprintf(b, n, "asi %u m (z útlumu, ±20 m)", (unsigned)CBLN_M[c]);
        return 0;
    }
    if (g_ipc.eth.tdr_auto_n == 0u) { snprintf(b, n, "bez linky, měřím kabel..."); return 1; }
    if (g_ipc.eth.tdr_err)          { snprintf(b, n, "test kabelu (TDR) selhal"); return 1; }
    const uint16_t r[2] = { g_ipc.eth.tdr_mdi, g_ipc.eth.tdr_mdix };
    unsigned sh = 0, op = 0, dsh = 0, dop = 0;
    for (int i = 0; i < 2; i++) {
        const unsigned typ = (r[i] >> 9) & 3u, len = r[i] & 0xFFu;
        const unsigned dm = (len * (typ == 1u ? 793u : 769u) + 50u) / 100u;   /* decimetry, DS tab. 3-8 */
        if (typ == 1u) { sh++; if (dm > dsh) dsh = dm; }
        if (typ == 2u) { op++; if (dm > dop) dop = dm; }
    }
    if (sh) { snprintf(b, n, "ZKRAT asi %u m od přístroje", (dsh + 5u) / 10u); return 2; }
    if (op == 2u && dop < 50u) { snprintf(b, n, "kabel nezapojen (u přístroje)"); return 1; }
    if (op == 2u) { snprintf(b, n, "rozpojeno asi %u m (nezapojeno?)", (dop + 5u) / 10u); return 1; }
    if (op == 1u) { snprintf(b, n, "PŘERUŠENÍ páru asi %u m", (dop + 5u) / 10u); return 2; }
    /* TDR LAN8742A na kratke vzdalenosti odraz nevidi: 3 m kabel bez protejsku i konektor vytazeny primo z pristroje
     * davaji oba "bez odrazu" (zmereno 2026-12-20), takze se to rozlisit neda. */
    snprintf(b, n, "bez odrazu (nezapojeno, nebo krátký kabel)");
    return 1;
}

/* Vysledek posledniho TDR po parech pro okno SIT > DIAGNOSTIKA (v38): "TX: ROZPOJENO ~12 m | RX: zakonceno". */
void ipc_eth_mac_read(ipc_eth_mac_t *m)
{
    /* Offsety standardni mapy MMC (Synopsys GMAC4, RM0399 kap. Ethernet MMC); 0x794/0x798/0x7C4 uz pouziva `status`. */
    const volatile uint32_t *r = (const volatile uint32_t *)ETH_BASE;
    m->rx_fifo      = r[0x7D4u / 4u];
    m->rx_pause     = r[0x7D0u / 4u];
    m->tx_underflow = r[0x748u / 4u];
    m->rx_runt      = r[0x79Cu / 4u];
    m->rx_jabber    = r[0x7A0u / 4u];
    m->rx_length    = r[0x7C8u / 4u];
    m->rx_wdog      = r[0x7DCu / 4u];
    m->rx_rxerr     = r[0x7E0u / 4u];
}

uint32_t ipc_eth_mac_other(const ipc_eth_mac_t *m)
{
    return m->tx_underflow + m->rx_runt + m->rx_jabber + m->rx_length + m->rx_wdog + m->rx_rxerr;
}

void ipc_eth_tdr_pairs_text(char *b, unsigned n)
{
    static const char *const TYP[4] = { "bez odrazu", "ZKRAT", "ROZPOJENO", "zakončeno" };
    const uint16_t r[2] = { g_ipc.eth.tdr_mdi, g_ipc.eth.tdr_mdix };
    char p[2][28];
    for (int i = 0; i < 2; i++) {
        const unsigned typ = (r[i] >> 9) & 3u, len = r[i] & 0xFFu;
        if (typ == 1u || typ == 2u) {
            const unsigned dm = (len * (typ == 1u ? 793u : 769u) + 50u) / 100u;
            snprintf(p[i], sizeof p[i], "%s ~%u m", TYP[typ], (dm + 5u) / 10u);
        } else {
            snprintf(p[i], sizeof p[i], "%s", TYP[typ]);
        }
    }
    snprintf(b, n, "TX: %s | RX: %s", p[0], p[1]);
}

/* `net tdr` (v36): CM4 provede TDR test TX a RX paru PHY. Ceka max. 4 s, ustupuje scheduleru (UartTask). */
static void net_tdr_run(void)
{
    static const uint8_t CBLN_M[16] = { 0, 0, 0, 0, 6, 17, 27, 38, 49, 59, 70, 81, 91, 102, 113, 123 };  /* tab. 3-11 */
    if (!g_ipc.eth.valid) { printf("TDR: CM4 neposila diagnostiku PHY (CM4 nebezi nebo starsi obraz)\n"); return; }
    const uint8_t r = (uint8_t)(g_ipc.eth.tdr_done + 1u);
    g_ipc.eth.tdr_req = r;
    printf("TDR: test kabelu, linka na ~3 s spadne...\n");
    uint32_t w = 0;
    while (g_ipc.eth.tdr_done != r && w < 4000u) { osDelay(10); w += 10u; }
    if (g_ipc.eth.tdr_done != r) {
        printf("TDR: CM4 neodpovedela do 4 s (obraz CM4 bez `net tdr`? IPC v%u)\n", (unsigned)IPC_VERSION);
        return;
    }
    static const char *const ERR[4] = { "OK", "chyba MDIO", "TX par nedobehl", "RX par nedobehl" };
    printf("TDR: %s\n", ERR[g_ipc.eth.tdr_err & 3u]);
    net_tdr_pair("TX par PHY (TXP/TXN, MDI) ", g_ipc.eth.tdr_mdi);
    net_tdr_pair("RX par PHY (RXP/RXN, MDIX)", g_ipc.eth.tdr_mdix);
    if (g_ipc.eth.tdr_link100) {
        const unsigned c = (g_ipc.eth.cbln >> 12) & 0xFu;
        printf("  delka kabelu z linky 100 Mbit (reg28 CBLN %u): asi %u m (+-20 m)\n", c, (unsigned)CBLN_M[c]);
    } else {
        printf("  delka kabelu z linky: neplati (pred testem nebyla linka 100 Mbit)\n");
    }
    printf("  Pozn.: s pripojenym protejskem ruseji vysledek jeho pulzy; spolehlive merit i s kabelem odpojenym\n"
           "  na druhem konci (pak ocekavej ROZPOJENO na delce kabelu u obou paru).\n");
}

void netsvc_uart_cmd(const char *args)
{
    const char *a = skip_sp(args);
    int changed = 1;
    if (a[0] == '\0') {
        netsvc_print_status();
        printf("pouziti: net dhcp | static <ip> <maska> <brana> | telnet on|off | ntp on|off|offset <ms> | influx|syslog|mqtt <ip[:port]>|on|off"
               "|period <s> | mqtt user <jmeno> | mqtt pass <heslo> | phy [auto|10|100] | tdr\n");
        return;
    }
    if (strcmp(a, "tdr") == 0) { net_tdr_run(); return; }               /* v36: TDR diagnostika kabelu */
    if (strncmp(a, "phy", 3) == 0 && (a[3] == '\0' || a[3] == ' ')) {   /* v35: diagnostika PHY, nic se neuklada */
        const char *m = skip_sp(a + 3);
        if (strcmp(m, "auto") == 0)     g_ipc.eth.phy_req = IPC_PHY_AUTO;
        else if (strcmp(m, "10") == 0)  g_ipc.eth.phy_req = IPC_PHY_10FD;
        else if (strcmp(m, "100") == 0) g_ipc.eth.phy_req = IPC_PHY_100FD;
        else if (m[0] != '\0') { printf("pouziti: net phy [auto|10|100]  (vynuceni rychlosti PHY, do resetu)\n"); return; }
        printf("PHY: pozadavek %s, uplatneno %s (CM4 ho prevezme do 200 ms; `status` -> radky PHY/MAC RX)\n",
               g_ipc.eth.phy_req == IPC_PHY_AUTO ? "auto" : (g_ipc.eth.phy_req == IPC_PHY_10FD ? "10 Mbit FD" : "100 Mbit FD"),
               g_ipc.eth.phy_act == IPC_PHY_AUTO ? "auto" : (g_ipc.eth.phy_act == IPC_PHY_10FD ? "10 Mbit FD" : "100 Mbit FD"));
        return;
    }
    if (strcmp(a, "dhcp") == 0) {
        g_net_dhcp = 1u;
    } else if (strncmp(a, "static ", 7) == 0) {
        uint8_t ip[4], mk[4], gw[4];
        const char *p = skip_sp(a + 7);
        p = parse_ip4(p, ip);
        if (p) p = parse_ip4(skip_sp(p), mk);
        if (p) p = parse_ip4(skip_sp(p), gw);
        if (p == NULL || ip4_host(ip) == 0u) { printf("NET: net static <ip> <maska> <brana>, napr. net static 192.168.1.50 255.255.255.0 192.168.1.1\n"); return; }
        g_net_ip = ip4_host(ip); g_net_mask = ip4_host(mk); g_net_gw = ip4_host(gw);
        g_net_dhcp = 0u;
    } else if (strncmp(a, "telnet ", 7) == 0) {
        const char *v = skip_sp(a + 7);
        if (strcmp(v, "on") == 0)       g_netsvc.flags |= IPC_NET_FL_TELNET;
        else if (strcmp(v, "off") == 0) g_netsvc.flags = (uint8_t)(g_netsvc.flags & ~IPC_NET_FL_TELNET);
        else { printf("NET: net telnet on|off\n"); return; }
    } else if (strncmp(a, "ntp ", 4) == 0) {
        const char *v = skip_sp(a + 4);
        if (strcmp(v, "on") == 0)       g_netsvc.flags |= IPC_NET_FL_NTP;
        else if (strcmp(v, "off") == 0) g_netsvc.flags = (uint8_t)(g_netsvc.flags & ~IPC_NET_FL_NTP);
        else if (strncmp(v, "offset ", 7) == 0) {
            long o = strtol(skip_sp(v + 7), NULL, 10);
            if (o < -2000 || o > 2000) { printf("NET: korekce -2000..2000 ms\n"); return; }
            g_netsvc.ntp_offset_ms = (int16_t)o;
        } else { printf("NET: net ntp on|off|offset <ms>\n"); return; }
    } else if (strncmp(a, "influx ", 7) == 0) {
        if (!svc_arg(IPC_NET_FL_INFLUX, &g_netsvc.influx, 8089u, 1, skip_sp(a + 7))) { printf("NET: net influx <ip[:port]>|on|off|period <s>\n"); return; }
    } else if (strncmp(a, "syslog ", 7) == 0) {
        if (!svc_arg(IPC_NET_FL_SYSLOG, &g_netsvc.syslog, 514u, 0, skip_sp(a + 7))) { printf("NET: net syslog <ip[:port]>|on|off\n"); return; }
    } else if (strncmp(a, "mqtt user", 9) == 0 && (a[9] == ' ' || a[9] == '\0')) {
        const char *v = skip_sp(a + 9);
        if (strlen(v) >= sizeof g_netsvc.mqtt_user) { printf("NET: jmeno nejvyse %u znaku\n", (unsigned)sizeof g_netsvc.mqtt_user - 1u); return; }
        memset(g_netsvc.mqtt_user, 0, sizeof g_netsvc.mqtt_user);
        strcpy(g_netsvc.mqtt_user, v);                    /* prazdne = bez prihlaseni */
    } else if (strncmp(a, "mqtt pass", 9) == 0 && (a[9] == ' ' || a[9] == '\0')) {
        const char *v = skip_sp(a + 9);
        if (strlen(v) >= sizeof g_netsvc.mqtt_pass) { printf("NET: heslo nejvyse %u znaku\n", (unsigned)sizeof g_netsvc.mqtt_pass - 1u); return; }
        memset(g_netsvc.mqtt_pass, 0, sizeof g_netsvc.mqtt_pass);
        strcpy(g_netsvc.mqtt_pass, v);
    } else if (strncmp(a, "mqtt ", 5) == 0) {
        if (!svc_arg(IPC_NET_FL_MQTT, &g_netsvc.mqtt, 1883u, 1, skip_sp(a + 5))) { printf("NET: net mqtt <ip[:port]>|on|off|period <s>|user <jmeno>|pass <heslo>\n"); return; }
    } else {
        printf("NET: neznamy podprikaz (`net` vypise napovedu)\n");
        return;
    }
    if (changed) g_sys_cfg_dirty = 1;
    netsvc_print_status();
}
