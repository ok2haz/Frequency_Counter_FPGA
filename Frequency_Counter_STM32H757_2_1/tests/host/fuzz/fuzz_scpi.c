/* Fuzz SCPI parseru tak, jak bezi na CM4 (CORE_CM4: scpi.c + meas_math.c primo ze zdroju) = vse, co prijde po
 * TCP 5025 a POST /api/scpi. Vstup: nahodne radky a slozeniny ze slovniku z hlavicek v scpi.c.
 * Vystupni buffer i vstupni radek lezi tesne pred ochrannou strankou. */
#include "guard.h"
#include "scpi.h"
#include "scpi_dict.inc"          /* const char *DICT[]; DICT_N (vyrobi run_scpi.py ze scpi.c) */

static int stub_set(scpi_src_t *s, uint8_t key, uint32_t vu, double vd)
{
    if (rndn(4) == 0) return 0;
    (void)scpi_cfg_apply(&s->meas, key, vu, vd, 1.0e7);     /* jako ipc_scpi_set_cfg: lokalni readback */
    return 1;
}
static const char *ARGS[] = {"ON","OFF","1","0","-1","MIN","MAX","DEF","1e30","-1e308","nan","inf","-inf","0x10","1.5E-3","\"str\"",
    "#18abcdefgh","(@1)","1,2,3",";",";;",":","*","?","??"," ","\t","0.25","0.1","1","10","100","0.05","99999999999999999999","1e400",
    "-0","+5","1e-400","4294967296","4294967295","-4294967296","2147483648","TRUE","FALSE","A","B","CHAN1","1;","\r","\n","'","\"","\\"};
#define NARGS (sizeof ARGS / sizeof ARGS[0])

static uint8_t T[2048]; static size_t tl;
static void put(const char *s) { size_t n = strlen(s); if (tl + n < sizeof T) { memcpy(T + tl, s, n); tl += n; } }
static void putrand(size_t n, int mode)
{
    for (size_t i = 0; i < n && tl < sizeof T - 1; i++)
        T[tl++] = (mode == 0) ? (uint8_t)rnd() : (mode == 1 ? (uint8_t)(32 + rndn(95)) : (uint8_t)"0123456789.eE+-"[rndn(15)]);
}
static void gen_line(void)
{
    tl = 0;
    int nc = 1 + (int)rndn(4);
    for (int c = 0; c < nc; c++) {
        if (c) put(rndn(10) ? ";" : ";:");
        if (rndn(8) == 0) { putrand(rndn(40), rndn(2)); }
        else {
            const char *h = DICT[rndn(DICT_N)];
            size_t hl = strlen(h);
            if (rndn(6) == 0 && hl > 1) { /* zkrat/useknout hlavicku */ size_t k = 1 + rndn((uint32_t)hl - 1u); if (tl + k < sizeof T) { memcpy(T + tl, h, k); tl += k; } }
            else put(h);
        }
        if (rndn(4) == 0) put("?");
        if (rndn(6) == 0) put(rndn(2) ? "1" : "2");                   /* INPut1: apod. */
        int na = (int)rndn(4);
        for (int a = 0; a < na; a++) {
            put(a ? (rndn(5) ? "," : " ") : (rndn(8) ? " " : ""));
            if (rndn(5) == 0) putrand(rndn(25), 2); else put(ARGS[rndn(NARGS)]);
        }
        if (rndn(12) == 0) putrand(rndn(60), rndn(2));
    }
    if (rndn(40) == 0) putrand(rndn(300), rndn(3));               /* obcas dlouhy balast */
}
static void mutate(void)
{
    int k = (int)rndn(4);
    for (int i = 0; i < k && tl > 0; i++) {
        size_t p = rndn((uint32_t)tl);
        switch (rndn(5)) {
            case 0: T[p] ^= (uint8_t)(1u << rndn(8)); break;
            case 1: memmove(T + p, T + p + 1, tl - p - 1); tl--; break;
            case 2: if (tl + 1 < sizeof T) { memmove(T + p + 1, T + p, tl - p); T[p] = (uint8_t)(1 + rndn(255)); tl++; } break;
            case 3: T[p] = (uint8_t)(rndn(2) ? '\0' : '\n'); break;
            default: tl = p; break;
        }
    }
}

int main(int argc, char **argv)
{
    unsigned long long N = (argc > 1) ? strtoull(argv[1], 0, 10) : 1000000ull;
    if (argc > 2) g_rs ^= strtoull(argv[2], 0, 10) * 0x9E3779B97F4A7C15ull;
    int g_lie = (argc > 3 && strcmp(argv[3], "ctrl") == 0);
    install_crash_filter();
    g_what = "scpi_process_ctx";
    static const size_t OUTS[] = {1, 2, 3, 8, 16, 64, 120, 198, 200, 1024, 6143};
    scpi_ctx_t ctx; scpi_ctx_init(&ctx);
    unsigned long long with_reply = 0, with_set = 0, total_out = 0;
    for (g_iter = 0; g_iter < N; g_iter++) {
        gen_line();
        if (rndn(2)) mutate();
        size_t len = tl;
        if (len > 95u && rndn(8)) len = 95u;                  /* TCP: 95 zn. (rxbuf 96 vc. NUL); HTTP: 96 */
        /* radek smi obsahovat cokoli KROME NUL uprostred (v TCP/HTTP se konci NUL; LF/CR uz byly odstripovany) */
        char *line = (char *)guard_alloc(len + 1u);
        for (size_t i = 0; i < len; i++) { uint8_t c = T[i]; if (c == 0 || c == '\n' || c == '\r') c = ' '; line[i] = (char)c; }
        line[len] = 0;
        g_in = (uint8_t *)line; g_in_len = len;
        size_t osz = OUTS[rndn(11)];
        char *out = (char *)guard_alloc(osz);
        scpi_src_t src;
        for (size_t i = 0; i < sizeof src; i++) ((uint8_t *)&src)[i] = (uint8_t)rnd();
        /* Pole ze SENZORU/snapshotu maji realny obor (int32 cm -> float m, kalibrace konecna, kmitocet < 4e9);
         * jen `meas` (m, b, null_ref, lo, hi) nastavuje utocnik pres SCPI, proto zustava uplne nahodne. */
        src.gps_alt_m = (float)((int32_t)rnd()) / 100.0f;
        src.ad8307_slope_mv_db = (float)rndn(100000) / 100.0f;
        src.ad8307_intercept_dbm = (float)((int)rndn(40000) - 20000) / 100.0f;
        src.freq4_hz = rndn(2) ? 0.0 : (double)rndn(4000000000u) + (double)rndn(100000) / 100000.0;
        src.be = NULL; src.read_log = NULL; src.dl_backend = rndn(2) ? NULL : "W25Q";
        src.set_cfg = rndn(3) ? stub_set : NULL; src.ctrl_locked = (uint8_t)(src.set_cfg == NULL);
        if (rndn(50) == 0) scpi_ctx_init(&ctx);
        size_t n = scpi_process_ctx(&ctx, &src, line, out, g_lie ? osz + 400u : osz);   /* g_lie = negativni kontrola */
        if (n >= osz && osz > 0) { fprintf(stderr, "delka odpovedi %zu >= buffer %zu iter=%llu\n", n, osz, g_iter); *(volatile int *)0 = 1; }
        if (n > 0 && out[n] != '\0') { fprintf(stderr, "odpoved neni 0-terminovana n=%zu osz=%zu iter=%llu\n", n, osz, g_iter); *(volatile int *)0 = 1; }
        if (n) { with_reply++; total_out += n; }
        guard_free(out, osz); guard_free(line, len + 1u);
    }
    printf("scpi fuzz OK: %llu radku (odpoved u %llu, soucet %llu B)\n", N, with_reply, total_out);
    return 0;
}
