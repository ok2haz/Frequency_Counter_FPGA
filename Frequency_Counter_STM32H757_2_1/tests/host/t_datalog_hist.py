"""Host test cteni historie z datalogu: jednotlive, davkove (`datalog_read_bulk`, `datalog_visit_try`) a cela obsluha pozadavku webu
(`ipc_datalog_service`). Funkce se VYJMOU ze zdroju (CM7/Core/Src/datalog.c, ipc.c), testuje se tedy text, ktery jde do obrazu.

Dal cteni od pevne pozice (`datalog_read_fwd`) a prubezne zrcadlo na SD (`mirror_write_batch` z datalog_sd.c) pri soubeznem zapisu:
kazdy zaznam prave jednou, zadny nechybi (STATUS #501).

Overuje proti vypoctu hrubou silou: pretoceni kruhu a mazani bloku, vadne zaznamy, obsazenou flash (navrat -1), davky pres konec kruhu,
obalku min/max, reprezentanta, vzorkovani nad IPC_LOG_SCAN_MAX, pokracovani pres vic volani a pocet zaznamu nad 65 535. Stub zamku pri
uvolneni PREPISE spolecny buffer, takze se pozna, kdyby nekdo rozbaloval az po uvolneni (STATUS #492).

Pouziti:  python tests/host/t_datalog_hist.py <vystupni adresar> [--mutace]
Prekladac: promenna prostredi CC (napr. "python -m ziglang cc"), vychozi "cc". --mutace: schvalne chyby musi test zachytit.
"""
import io
import os
import re
import shlex
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
OUT = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 and not sys.argv[1].startswith('--') else None
if OUT is None:
    sys.exit('pouziti: python tests/host/t_datalog_hist.py <vystupni adresar> [--mutace]')
os.makedirs(OUT, exist_ok=True)
CC = shlex.split(os.environ.get('CC', 'cc'), posix=(os.name != 'nt'))


def rd(name):
    return io.open(os.path.join(ROOT, 'CM7', 'Core', 'Src', name), encoding='utf-8').read()


def func(s, head):
    a = s.index(head)
    return s[a:s.index('\n}\n', a) + 3]


def build(dl, ip, sd, ex):
    a = dl.index('static uint16_t crc16(const uint8_t *d, uint32_t n)')
    codec = dl[a:dl.index('\n}\n', dl.index('static bool unpack_rec(', a)) + 3]
    b = dl.index('static uint8_t s_bulk[')
    rdrs = '\n'.join([func(dl, 'static int read_back_lock('), func(dl, 'int datalog_read_back_try('),
                      dl[b:dl.index('\n}\n', dl.index('uint32_t datalog_read_bulk(', b)) + 3]])
    e = ip.index('typedef struct {                  /* co se sbira z jednoho bucketu */')
    svc = ip[e:ip.index('\n}\n', ip.index('void ipc_datalog_service(void)', e)) + 3]
    mir = func(sd, 'static bool mirror_write_batch(void)')
    k = re.findall(r'#define DL_MIRROR_(?:BATCHES|BACK) .*', sd)
    assert len(k) == 2
    k += [func(ex, 'bool sd_io_flush('), func(ex, 'bool sd_io_put(')]
    return PRE + codec + func(dl, 'static void vbat_pin_to_batt(') + rdrs + MID + svc + MIR + '\n'.join(k) + '\n' + mir + MAIN


PRE = r'''
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "datalog.h"
#include "w25q_map.h"
#include "ipc_shared.h"
#undef  g_ipc
static ipc_shared_t h_ipc;
#define g_ipc h_ipc
#undef  IPC_DMB
#define IPC_DMB() ((void)0)
/* --- nahrady firmwaru --- */
typedef int osStatus_t; typedef void *osMutexId_t;
#define osOK 0
#define DL_LOCK_READ_MS 500u
static osMutexId_t qspiMutexHandle;
static struct { float vbat_corr_mv; } g_calib = { 75.6f };
static int h_held, h_busy_pct, h_reads; static uint8_t *h_bulk; static uint32_t h_bulk_n;
static void put(void); static int h_live_pct;                    /* % zamku, pred jejichz ziskanim zapisovac stihne pridat zaznam */
static osStatus_t osMutexAcquire(osMutexId_t m, uint32_t t)
{   (void)m; assert(!h_held);                                   /* nerekurzivni zamek */
    if ((rand() % 100) < h_live_pct) put();
    if (t == 0u && (rand() % 100) < h_busy_pct) return -1;      /* flash drzi nekdo jiny */
    h_held = 1; return osOK; }
static void osMutexRelease(osMutexId_t m)
{   (void)m; assert(h_held); h_held = 0;
    if (h_bulk) memset(h_bulk, 0x5A, h_bulk_n); }               /* jiny ctenar hned prepise spolecny buffer */
#define BLK 4096u
#define CAP (9u * BLK)                                          /* 9 bloku = 1152 zaznamu */
#define NREC (CAP / DATALOG_REC_SIZE)
static uint8_t h_mem[CAP];
static bool h_read(uint32_t off, uint8_t *b, uint32_t n) { assert(h_held && off + n <= CAP); h_reads++; memcpy(b, h_mem + off, n); return true; }
static const datalog_backend_t h_be = { "RAM", 0, h_read, 0, 0, BLK, CAP };
static const datalog_backend_t *s_be = &h_be; static bool s_ready = true; static uint32_t s_head, s_count, s_wpos = 77u;
datalog_rec_t g_dl_uart_buf[DATALOG_BULK_MAX];
'''

MID = r'''
/* skutecny pocet zaznamu muze byt vyssi nez 16 b (#493) -> stav se pro test da nadsadit */
static uint32_t h_extra;
static uint32_t h_last(void);
void datalog_get_status(datalog_status_t *o) { memset(o, 0, sizeof *o); o->records = s_count + h_extra; o->last_seq = h_last(); o->ready = true; }
static uint32_t h_scan_max = 65000u, h_budget = 512u;
#undef  IPC_LOG_SCAN_MAX
#undef  IPC_LOG_SCAN_BUDGET
#define IPC_LOG_SCAN_MAX    h_scan_max
#define IPC_LOG_SCAN_BUDGET h_budget
'''

MIR = r'''
/* --- zrcadlo na SD: nahrada FatFs, soubor = bajty v pameti; pri chybe zustane zapsana jen cast (i utrzeny radek) --- */
typedef int FRESULT; typedef unsigned UINT; typedef struct { int x; } FIL;
#define FR_OK 0
static FIL s_mirror_fil; static uint32_t s_mirror_seq, s_mirror_pos; static bool s_mirror_pos_ok; static char s_mirror_msg[40];
#define SD_SPEED_BUF 32768u
static uint8_t s_iobuf[SD_SPEED_BUF]; static char h_fb[8000000]; static uint32_t h_fbn, h_fw; static int h_fail_pct;
static FRESULT f_write(FIL *f, const void *b, UINT n, UINT *bw)
{ (void)f; assert(!h_held); h_fw++; const int bad = (rand() % 100) < h_fail_pct; if (bad) n = (UINT)rand() % n;
  assert(h_fbn + n < sizeof h_fb); memcpy(h_fb + h_fbn, b, n); h_fbn += n; *bw = n; return bad ? 1 : FR_OK; }
/* otevreni souboru (`mirror_open`): utrzeny radek pryc, posledni `seq` ze souboru */
static void h_reopen(void)
{ while (h_fbn && h_fb[h_fbn - 1u] != '\n') h_fbn--;
  uint32_t a = h_fbn ? h_fbn - 1u : 0u; while (a && h_fb[a - 1u] != '\n') a--;
  const uint32_t q = h_fbn ? (uint32_t)strtoul(h_fb + a, NULL, 10) : 0u; if (q > s_mirror_seq) s_mirror_seq = q; s_mirror_pos_ok = false; }
static FRESULT f_sync(FIL *f) { (void)f; return FR_OK; }
int sd_export_csv_row(char *b, size_t n, const datalog_rec_t *r) { return snprintf(b, n, "%lu;%078d\r\n", (unsigned long)r->seq, 0); }
'''

MAIN = r'''
/* --- vzor: vsechno, co se kdy zapsalo, v poradi zapisu --- */
typedef struct { datalog_rec_t r; uint8_t bad; } hrec_t;
static hrec_t h_all[30000]; static uint32_t h_n;
static uint32_t h_last(void) { return h_n; }
static void put(void)
{
    if (s_head % BLK == 0u) memset(h_mem + s_head, 0xFF, BLK);  /* mazani bloku zahodi 128 nejstarsich */
    hrec_t *h = &h_all[h_n]; datalog_rec_t *r = &h->r; memset(h, 0, sizeof *h);
    r->seq = h_n + 1u; r->t_unix = 1766700000u + 10u * h_n; r->freq_avg = 1u;
    r->freq_x100000 = (rand() % 20 == 0) ? 0u : 1000000000000ull + (uint64_t)(rand() % 200001) - 100000u;
    r->t_ocxo_c100 = (int16_t)(rand() % 6000); r->t_board_c100 = 3000; r->ocxo_vc_mv = 1900; r->rf_mv = 500; r->vbat_mv = 2968; r->sats = 9u; r->hdop10 = 10u;
    pack_rec(h_mem + s_head, r);
    if (rand() % 33 == 0) { h->bad = 1u; h_mem[s_head + (uint32_t)(rand() % 28)] ^= 0x10u; }
    s_head = (s_head + DATALOG_REC_SIZE) % CAP; s_wpos++; if (s_count < NREC) s_count++;
    h_n++;
}
/* platny zaznam na pozici `i` od nejnovejsiho, NULL = vadny/smazany/neni */
static const hrec_t *ref(uint32_t i)
{
    if (i >= s_count || i >= h_n) return NULL;
    if (h_n > NREC) { uint32_t w = (s_head % BLK) / 32u; if (i >= NREC - (w ? 128u - w : 0u)) return NULL; }
    const hrec_t *h = &h_all[h_n - 1u - i];
    return h->bad ? NULL : h;
}
static int same(const datalog_rec_t *a, const hrec_t *h)
{ return h && a->seq == h->r.seq && a->t_unix == h->r.t_unix && a->freq_x100000 == h->r.freq_x100000 && a->t_ocxo_c100 == h->r.t_ocxo_c100 && a->vbat_mv > 3030 && a->vbat_mv < 3060; }

typedef struct { uint32_t from, i, got; } vis_t;
static void vis(void *c, const datalog_rec_t *r)
{ vis_t *v = c; assert(h_held); while (!ref(v->from + v->i)) v->i++; assert(same(r, ref(v->from + v->i))); v->i++; v->got++; }

static void check_readers(void)
{
    static datalog_rec_t o[DATALOG_BULK_MAX]; datalog_rec_t one;
    for (int k = 0; k < 400; k++) {
        uint32_t from = (uint32_t)rand() % (NREC + 40u), n = 1u + (uint32_t)rand() % 90u, exp = 0u, used, m;
        m = (from < s_count) ? s_count - from : 0u; if (m > n) m = n; if (m > DATALOG_BULK_MAX) m = DATALOG_BULK_MAX;
        for (uint32_t i = 0; i < m; i++) exp += ref(from + i) ? 1u : 0u;
        h_busy_pct = 0; h_reads = 0; vis_t v = { from, 0u, 0u };
        int rr = datalog_visit_try(from, n, vis, &v);
        assert(rr == (int)m && v.got == exp && h_reads <= 2 && !h_held);
        uint32_t g = datalog_read_bulk(from, o, n, &used), i = 0u;
        assert(used == m && g == exp && !h_held);
        for (uint32_t q = 0; q < g; q++) { while (!ref(from + i)) i++; assert(same(&o[q], ref(from + i))); i++; }
        rr = datalog_read_back_try(from, &one);
        assert(ref(from) ? (rr == 1 && same(&one, ref(from))) : rr == 0);
        h_busy_pct = 100; v.i = v.got = 0u;
        if (m) { assert(datalog_visit_try(from, n, vis, &v) == -1 && v.got == 0u); assert(datalog_read_back_try(from, &one) == -1); }
    }
    h_busy_pct = 0;
}

static void check_service(void)
{
    ipc_datalog_xfer_t *x = &h_ipc.log;
    for (int k = 0; k < 1500; k++) {
        h_scan_max = (rand() % 3) ? 65000u : 60u + (uint32_t)rand() % 900u; h_budget = (rand() % 2) ? 512u : 1u + (uint32_t)rand() % 80u;
        h_busy_pct = (rand() % 3) ? 0 : 30;
        uint32_t from = (rand() % 3) ? (uint32_t)rand() % 200u : (uint32_t)rand() % (NREC + 60u);
        uint32_t cnt = (uint32_t)rand() % (IPC_LOG_CHUNK + 8u), step = (rand() % 4) ? 1u + (uint32_t)rand() % 40u : (uint32_t)rand() % 3000u, env = (uint32_t)rand() % 2u;
        x->req_from = from; x->req_count = (uint16_t)cnt; x->req_step = (uint16_t)step; x->req_env = (uint8_t)env; x->req_gen++;
        int ticks = 0; while (x->resp_gen != x->req_gen) { ipc_datalog_service(); assert(!h_held && ++ticks < 200000); }
        /* totez hrubou silou podle zadani */
        uint32_t want = cnt > IPC_LOG_CHUNK ? IPC_LOG_CHUNK : cnt, st = step ? step : 1u, per = 1u, sub = 1u, full = 0u;
        if (want && s_count) { uint32_t mx = s_count / want; if (mx < 1u) mx = 1u; if (st > mx) st = mx; }
        if (!env || st <= 1u) full = (st <= 1u);
        else if (want * st <= h_scan_max) { per = st; full = 1u; }
        else { per = h_scan_max / (want ? want : 1u); if (per < 1u) per = 1u; sub = st / per; if (sub < 1u) sub = 1u; }
        uint32_t got = 0u, scanned = 0u; int end = 0;
        for (uint32_t b = 0; b < want && !end; b++) {
            const hrec_t *f = NULL; uint64_t mn = 0u, mxv = 0u;
            for (uint32_t q = 0; q < per; q++) {
                uint32_t idx = from + b * st + q * sub;
                if (idx >= s_count) { end = 1; break; }
                const hrec_t *h = ref(idx); if (!h) continue;
                scanned++; if (!f) f = h;
                uint64_t fx = h->r.freq_x100000; if (fx) { if (!mn || fx < mn) mn = fx; if (fx > mxv) mxv = fx; }
            }
            if (f) { const ipc_log_rec_t *o = &x->rec[got++];
                assert(o->t_unix == f->r.t_unix && o->freq_x100000 == f->r.freq_x100000 && o->freq_min_x100000 == mn && o->freq_max_x100000 == mxv && o->t_ocxo_c100 == f->r.t_ocxo_c100); }
        }
        assert(x->resp_count == got && x->resp_scanned == scanned && x->resp_full_env == full && ipc_log_total(x) == s_count + h_extra);
    }
    h_busy_pct = 0;
}

/* `s` = vzestupna rada `n` prectenych seq; v useku (od, do] nesmi chybet nic platneho, co je v logu jeste ted */
static void check_seq(const uint32_t *s, uint32_t n, uint32_t od, uint32_t do_)
{
    uint32_t i = 0; for (uint32_t q = 1; q < n; q++) assert(s[q] > s[q - 1]);
    for (uint32_t q = od + 1u; q <= do_; q++) {
        while (i < n && s[i] < q) i++;
        const int in = (i < n && s[i] == q);
        assert(!(in && h_all[q - 1u].bad));
        if (h_n - q < s_count && ref(h_n - q)) assert(in);
    }
}
static uint32_t h_s[20000];
static void check_live(void)
{
    datalog_rec_t o[DATALOG_BULK_MAX];
    h_live_pct = 25;
    for (int k = 0; k < 60; k++) {                              /* export: pevny usek, zapisovac bezi dal */
        const uint32_t end = datalog_pos(), total = (rand() % 3) ? s_count : 1u + (uint32_t)rand() % s_count, seq_end = h_n;
        uint32_t pos = end - total, n = 0; int guard = 0;
        while ((int32_t)(end - pos) > 0) {
            int g = datalog_read_fwd(&pos, o, (rand() % 2) ? end - pos : 1u + (uint32_t)rand() % 90u);
            assert(g >= 0 && ++guard < 5000);
            for (int i = 0; i < g; i++) { assert(same(&o[i], &h_all[o[i].seq - 1u])); h_s[n++] = o[i].seq; }
        }
        check_seq(h_s, n, seq_end - total, seq_end);
    }
    uint32_t p = s_wpos - 5000u * 1000u; h_live_pct = 0;        /* pozice davno prepsana -> zacne se nejstarsim */
    assert(datalog_read_fwd(&p, o, 1u) >= 0 && p == s_wpos - s_count + 1u);
    p = s_wpos; assert(datalog_read_fwd(&p, o, 9u) == 0 && p == s_wpos);
    /* zrcadlo: nahodne prirustky, vypadky zapisu, znovuotevreni souboru */
    s_mirror_seq = h_n > 700u ? h_n - 700u : 0u; const uint32_t od = s_mirror_seq; h_fbn = h_fw = 0; s_mirror_pos_ok = false;
    for (int k = 0; k < 120; k++) {
        h_live_pct = 25; h_fail_pct = (k % 7 == 0) ? 40 : 0;
        for (int i = rand() % 5; i > 0; i--) put();
        if (!mirror_write_batch() || rand() % 11 == 0) h_reopen();
    }
    h_live_pct = h_fail_pct = 0; for (int k = 0; k < 4; k++) assert(mirror_write_batch());
    uint32_t n = 0; for (uint32_t i = 0; i < h_fbn; i++) if (i == 0u || h_fb[i - 1u] == '\n') h_s[n++] = (uint32_t)strtoul(h_fb + i, NULL, 10);
    check_seq(h_s, n, od, h_n);
    h_fw = 0; for (int i = 0; i < 360; i++) put();             /* hodinovy zapis: 360 zaznamu nejvys jednim blokem */
    assert(mirror_write_batch() && h_fw == 1u);
}

int main(void)
{
    static const uint32_t N[] = { 0, 1, 5, 63, 64, 65, 127, 128, 129, 500, 1151, 1152, 1153, 1200, 1279, 1280, 1281, 2303, 2304, 2305, 3000, 5001, 7999 };
    h_bulk = s_bulk; h_bulk_n = sizeof s_bulk; srand(1); memset(h_mem, 0xFF, sizeof h_mem);
    for (unsigned k = 0; k < sizeof N / sizeof N[0]; k++) { while (h_n < N[k]) put(); check_readers(); check_service(); }
    for (int k = 0; k < 12; k++) check_live();
    h_extra = 600000u;                                          /* pocet zaznamu nad 16 b: pole ve sdilene pameti ho musi unest */
    { ipc_datalog_xfer_t *x = &h_ipc.log; x->req_from = 0u; x->req_count = 4u; x->req_step = 1u; x->req_env = 0u; x->req_gen++;
      while (x->resp_gen != x->req_gen) ipc_datalog_service();
      assert(ipc_log_total(x) == s_count + 600000u && x->resp_count > 0u); }
    printf("PASS (%u zaznamu, kruh %u, %u stavu logu)\n", (unsigned)h_n, (unsigned)NREC, (unsigned)(sizeof N / sizeof N[0]));
    return 0;
}
'''

# (soubor, puvodni text, chyba) -- kazda musi test shodit
MUT = [
    ('dl', '    osMutexRelease(qspiMutexHandle);\n    if (consumed) *consumed = n;', '    if (consumed) *consumed = n;', 'zamek se nepusti'),
    ('dl', '    if (bulk_fetch(be, from_newest, n, DL_LOCK_READ_MS) <= 0) return 0;\n',
     '    if (bulk_fetch(be, from_newest, n, DL_LOCK_READ_MS) <= 0) return 0;\n    osMutexRelease(qspiMutexHandle); (void)osMutexAcquire(qspiMutexHandle, 1u);\n',
     'rozbaleni po uvolneni zamku (puvodni vada #492)'),
    ('dl', '&s_bulk[(n - 1u - i) * DATALOG_REC_SIZE], &r)', '&s_bulk[i * DATALOG_REC_SIZE], &r)', 'obracene poradi'),
    ('dl', 'const uint32_t back  = (from_newest + n) * DATALOG_REC_SIZE;', 'const uint32_t back  = (from_newest + n - 1u) * DATALOG_REC_SIZE;', 'posun o zaznam'),
    ('dl', '&& be->read(0u, s_bulk + first, len - first);', '&& be->read(0u, s_bulk, len - first);', 'preteceni pres konec kruhu'),
    ('dl', '    if (osMutexAcquire(qspiMutexHandle, DL_LOCK_READ_MS) != osOK) return -1;\n\n    /* Od ted',
     '    const uint32_t w0 = s_wpos;\n    if (osMutexAcquire(qspiMutexHandle, DL_LOCK_READ_MS) != osOK) return -1;\n    const uint32_t s_wpos = w0;\n    /* Od ted', 'pozice hlavy pred zamkem'),
    ('dl', 'if (s_wpos - *pos > s_count) *pos = s_wpos - s_count;', '', 'prepsane zaznamy se nepreskoci'),
    ('dl', 'bulk_read_locked(be, behind - n, n)', 'bulk_read_locked(be, behind - n + 1u, n)', 'dopredne cteni posunute o zaznam'),
    ('sd', 'if (r->seq <= last) continue;', '', 'zrcadlo zapise zaznam dvakrat'),
    ('sd', 'if (!sd_io_flush(&s_mirror_fil, &fill) || f_sync', 'if (f_sync', 'zbytek bufferu se nezapise'),
    ('ex', '*fill += c; p += c; n -= c;', '*fill += c; n -= c;', 'blokovy zapis opakuje zacatek'),
    ('sd', 'const int got = datalog_read_fwd(&s_mirror_pos, g_dl_uart_buf, DATALOG_BULK_MAX);',
     'datalog_status_t d2; datalog_get_status(&d2); uint32_t i0 = d2.last_seq - last, us = 0; if (i0 == 0u) break; '
     'const uint32_t nn = i0 < DATALOG_BULK_MAX ? i0 : DATALOG_BULK_MAX; put(); uint32_t gg = datalog_read_bulk(i0 - nn, g_dl_uart_buf, nn, &us); s_mirror_pos += us; '
     'for (uint32_t x = 0; x < gg / 2u; x++) { datalog_rec_t t = g_dl_uart_buf[x]; g_dl_uart_buf[x] = g_dl_uart_buf[gg - 1u - x]; g_dl_uart_buf[gg - 1u - x] = t; } const int got = (int)gg;',
     'zrcadlo podle indexu od nejnovejsiho (puvodni vada #501)'),
    ('ip', 's_k = (uint16_t)(s_k + (uint16_t)rr);', 's_k = (uint16_t)(s_k + 1u);', 'davka se zapocte jen jednou'),
    ('ip', 'uint32_t n = (uint32_t)s_per_bucket - s_k;', 'uint32_t n = (uint32_t)s_per_bucket;', 'davka pres konec bucketu'),
    ('ip', 'if (r->freq_x100000 > e->max)', 'if (r->freq_x100000 < e->max)', 'spatne maximum'),
    ('ip', 'g_ipc.log.resp_total_hi = (uint8_t)(st.records >> 16);', '', 'pocet zaznamu jen 16 b (puvodni vada #493)'),
    ('ip', 's_acc.have_first = 0u; s_acc.min = 0u; s_acc.max = 0u;\n            if (endofdata)', 's_acc.have_first = 0u;\n            if (endofdata)', 'obalka se nenuluje'),
]


def run(code, name):
    p, exe = os.path.join(OUT, name + '.c'), os.path.join(OUT, name + '.exe')
    io.open(p, 'w', encoding='utf-8', newline='\n').write(code)
    r = subprocess.run(CC + ['-std=c11', '-O1', '-UNDEBUG', '-Wall', '-Wextra', '-I' + os.path.join(ROOT, 'CM7', 'Core', 'Inc'), p, '-lm', '-o', exe],
                       capture_output=True, text=True, errors='replace')
    if r.returncode:
        return None, r.stderr[:2500]
    try:
        t = subprocess.run([exe], capture_output=True, text=True, errors='replace', timeout=60)
    except subprocess.TimeoutExpired:
        return 99, 'zacyklilo se'
    return t.returncode, ((t.stdout or '') + (r.stderr or '') + (t.stderr or '')).strip()[:600]


def main():
    src = {'dl': rd('datalog.c'), 'ip': rd('ipc.c'), 'sd': rd('datalog_sd.c'), 'ex': rd('sd_export.c')}
    rc, txt = run(build(src['dl'], src['ip'], src['sd'], src['ex']), 't_datalog_hist')
    print(txt)
    if rc is None:
        sys.exit('PREKLAD SELHAL')
    if rc or 'PASS' not in txt:
        sys.exit('FAIL')
    if '--mutace' in sys.argv:
        from concurrent.futures import ThreadPoolExecutor

        def one(k):
            which, a, b, why = MUT[k]
            assert src[which].count(a) == 1, ('mutace nesedi na zdroj', why, src[which].count(a))
            m = dict(src, **{which: src[which].replace(a, b)})
            rc2, _ = run(build(m['dl'], m['ip'], m['sd'], m['ex']), 'mut_%d' % k)
            return why, rc2
        with ThreadPoolExecutor(4) as ex:
            res = list(ex.map(one, range(len(MUT))))
        for why, rc2 in res:
            print('  mutace %-52s %s' % (why, 'neprelozena' if rc2 is None else 'ZACHYCENA' if rc2 else '*** PROSLA ***'))
        if any(rc2 in (0, None) for _, rc2 in res):
            sys.exit('nektera mutace nebyla zachycena')
        print('vsechny mutace zachyceny (%d)' % len(res))


if __name__ == '__main__':
    main()
