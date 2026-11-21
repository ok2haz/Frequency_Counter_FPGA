/* Fuzz parseru HTTP z CM4/LWIP/App/httpd_min.c (httpd_parse_request, b64_decode, qparam, path_is).
 * Kod se NEKOPIRUJE rucne: run_fuzz.py ho vyjme primo ze zdroje do http_extract.inc. */
#include "guard.h"
#include <ctype.h>

typedef struct {
    char   method[8];
    char   path[80];
    long   content_length;
    size_t header_len;
    char   auth_b64[64];
    char   inm[40];
} http_req_t;

#include "http_extract.inc"

static uint8_t T[8192]; static size_t tl;
static void put(const char *s) { size_t n = strlen(s); if (tl + n < sizeof T) { memcpy(T + tl, s, n); tl += n; } }
static void putb(const void *s, size_t n) { if (tl + n < sizeof T) { memcpy(T + tl, s, n); tl += n; } }
static void putrand(size_t n, int mode)
{
    for (size_t i = 0; i < n && tl < sizeof T - 1; i++) {
        uint8_t c;
        switch (mode) {
            case 0: c = (uint8_t)rnd(); break;                                   /* cokoli */
            case 1: c = (uint8_t)(32 + rndn(95)); break;                         /* tisknutelne */
            default: { static const char al[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/="; c = (uint8_t)al[rndn(sizeof al - 1)]; }
        }
        T[tl++] = c;
    }
}
static const char *methods[] = {"GET","POST","HEAD","OPTIONS","PUT","DELETE","G","POSTPOSTP","","TRACE","get"};
static const char *paths[] = {"/","/api/state","/api/scpi","/api/log?win=3600&n=48&from=0","/api/raw?n=100&from=5&epoch=3",
    "/api/errlog?n=32&from=4","/api/stream","/api/stab","/a?b=c&d","/%00","/../../etc/passwd","/api/log?win=99999999999&n=-5&from=99999999999999999999"};
static const char *clv[] = {"0","5","96","97","2047","99999999999999999999","-5"," 7","abc","","1e3","0x10","+8","12 34","4294967296","2147483648"};

static void gen_request(void)
{
    tl = 0;
    const char *m = methods[rndn(11)];
    put(m); put(rndn(20) ? " " : "  ");
    if (rndn(4) == 0) { putrand(rndn(200), rndn(2)); } else put(paths[rndn(12)]);
    if (rndn(6) == 0) { size_t n = 60 + rndn(300); for (size_t i = 0; i < n; i++) T[tl++] = (uint8_t)('a' + rndn(26)); }
    put(rndn(15) ? " HTTP/1.1\r\n" : (rndn(2) ? " HTTP/1.0\n" : "\r\n"));
    int nh = (int)rndn(10);
    for (int h = 0; h < nh; h++) {
        switch (rndn(8)) {
            case 0: put("Host: 10.0.0.106\r\n"); break;
            case 1: put("User-Agent: "); putrand(rndn(600), 1); put("\r\n"); break;
            case 2: { static const char *nm[] = {"Content-Length:","content-length:","CONTENT-LENGTH:","Content-Length :","Content-Length"};
                      put(nm[rndn(5)]); put(rndn(4) ? " " : ""); put(clv[rndn(16)]); put(rndn(10) ? "\r\n" : "\n"); } break;
            case 3: { static const char *nm[] = {"Authorization:","authorization:","Authorization :","Authorization"};
                      put(nm[rndn(4)]); put(rndn(3) ? " " : "   "); put(rndn(5) ? "Basic " : (rndn(2) ? "basic  " : "Bearer "));
                      if (rndn(3)) { size_t n = rndn(100); putrand(n, 2); } else put("YWRtaW46QUJDREVGR0hKSw==");
                      put(rndn(5) ? "\r\n" : "  \r\n"); } break;
            case 4: put("If-None-Match: "); putrand(rndn(100), rndn(2)); put("\r\n"); break;
            case 5: putrand(rndn(40), 1); put(": "); putrand(rndn(60), 1); put("\r\n"); break;
            case 6: put("Authorization: Basic "); putrand(rndn(200), 2); put("\r\n"); break;
            default: put("Content-Type: text/plain\r\n"); break;
        }
    }
    put(rndn(20) ? "\r\n" : (rndn(2) ? "\n" : ""));
    if (rndn(3) == 0) putrand(rndn(150), rndn(2));
}
static void mutate(void)
{
    int k = (int)rndn(6);
    for (int i = 0; i < k && tl > 0; i++) {
        size_t p = rndn((uint32_t)tl);
        switch (rndn(5)) {
            case 0: T[p] ^= (uint8_t)(1u << rndn(8)); break;
            case 1: memmove(T + p, T + p + 1, tl - p - 1); tl--; break;
            case 2: if (tl + 1 < sizeof T) { memmove(T + p + 1, T + p, tl - p); T[p] = (uint8_t)rnd(); tl++; } break;
            case 3: T[p] = 0; break;
            default: tl = p; break;
        }
    }
}

static unsigned long long n_ret[3];
static void check_parse(const uint8_t *src, size_t len)
{
    uint8_t *buf = (uint8_t *)guard_alloc(len + 1u);
    memcpy(buf, src, len); buf[len] = 0;                     /* jako on_recv: rxbuf[rxlen] = 0 */
    g_in = buf; g_in_len = len;
    http_req_t r; memset(&r, 0x5A, sizeof r);
    int rc = httpd_parse_request((const char *)buf, len, &r);
    n_ret[rc < 0 ? 2 : rc]++;
    if (rc == 1) {
        if (!memchr(r.method, 0, sizeof r.method) || !memchr(r.path, 0, sizeof r.path) ||
            !memchr(r.auth_b64, 0, sizeof r.auth_b64) || !memchr(r.inm, 0, sizeof r.inm) ||
            r.header_len < 4u || r.header_len > len || r.content_length < -1) {
            fprintf(stderr, "INVARIANT porusen iter=%llu\n", g_iter); g_what = "invariant"; *(volatile int *)0 = 1;
        }
        /* dalsi krok jako check_auth: dekodovani do bufferu o 40 B (guard) */
        char *dec = (char *)guard_alloc(40);
        int dn = b64_decode(r.auth_b64, dec, 40);
        if (dn < -1 || dn > 39 || (dn >= 0 && dec[dn] != '\0')) { fprintf(stderr, "b64 invariant iter=%llu dn=%d\n", g_iter, dn); *(volatile int *)0 = 1; }
        guard_free(dec, 40);
    } else if (rc != 0 && rc != -1) { fprintf(stderr, "navratova hodnota %d\n", rc); *(volatile int *)0 = 1; }
    guard_free(buf, len + 1u);
}

int main(int argc, char **argv)
{
    unsigned long long N = (argc > 1) ? strtoull(argv[1], 0, 10) : 1000000ull;
    if (argc > 2) g_rs ^= strtoull(argv[2], 0, 10) * 0x9E3779B97F4A7C15ull;
    install_crash_filter();
    g_what = "parse_request";
    for (g_iter = 0; g_iter < N; g_iter++) {
        gen_request();
        if (rndn(2)) mutate();
        size_t len = tl > 2047u ? 2047u : tl;                       /* HTTPD_RXBUF_MAX - 1 */
        if (rndn(50) == 0) len = tl;                                /* obcas i delsi, nez povoli on_recv */
        check_parse(T, len);
        /* postupne prichazejici data (TCP segmentace): par prefixu */
        for (int k = 0; k < 3 && len > 0; k++) check_parse(T, rndn((uint32_t)len + 1u));
    }
    g_what = "b64_decode";
    for (g_iter = 0; g_iter < N; g_iter++) {
        size_t n = rndn(130);
        char *s = (char *)guard_alloc(n + 1u);
        for (size_t i = 0; i < n; i++) {
            static const char al[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=";
            s[i] = rndn(8) ? al[rndn(sizeof al - 1)] : (char)rnd();
            if (s[i] == 0) s[i] = 'A';
        }
        s[n] = 0; g_in = (uint8_t *)s; g_in_len = n;
        static const size_t caps[] = {2, 3, 4, 5, 40, 41};
        size_t cap = caps[rndn(6)];
        char *o = (char *)guard_alloc(cap);
        int rc = b64_decode(s, o, cap);
        if (rc != -1 && (rc < 0 || (size_t)rc > cap - 1 || o[rc] != '\0')) { fprintf(stderr, "b64 rc=%d cap=%zu\n", rc, cap); *(volatile int *)0 = 1; }
        guard_free(o, cap); guard_free(s, n + 1u);
    }
    g_what = "qparam/path_is";
    for (g_iter = 0; g_iter < N; g_iter++) {
        size_t n = rndn(80);                                          /* path[80] -> max 79 znaku */
        char *s = (char *)guard_alloc(n + 1u);
        static const char al[] = "/?&=abcdefghijklmnoprstw0123456789- %.";
        for (size_t i = 0; i < n; i++) { s[i] = rndn(10) ? al[rndn(sizeof al - 1)] : (char)(1 + rndn(255)); }
        s[n] = 0; g_in = (uint8_t *)s; g_in_len = n;
        static const char *keys[] = {"win", "n", "from", "env", "epoch", "", "winwin"};
        (void)qparam(s, keys[rndn(7)], 7);
        (void)path_is(s, "/api/log"); (void)path_is(s, "/api/stream");
        guard_free(s, n + 1u);
    }
    printf("http fuzz OK: %llu iteraci x 3 sekce; parse_request: ret1=%llu ret0=%llu ret-1=%llu\n", N, n_ret[1], n_ret[0], n_ret[2]);
    return 0;
}
