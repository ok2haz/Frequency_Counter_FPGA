/* Alokator s ochrannou strankou ZA bufferem (zig cc nema ASan): kazde cteni/zapis za `n` bajtu = pad procesu.
 * Windows (VirtualAlloc). Buffer konci PRESNE na hranici strany, takze i preteceni o 1 B se chyti. */
#ifndef GUARD_H
#define GUARD_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

static void *guard_alloc(size_t n)
{
    size_t pg = 4096u;
    size_t body = ((n + pg - 1u) / pg) * pg;
    if (body == 0u) body = pg;
    uint8_t *base = (uint8_t *)VirtualAlloc(NULL, body + pg, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!base) { fprintf(stderr, "VirtualAlloc selhal\n"); exit(2); }
    DWORD old;
    VirtualProtect(base + body, pg, PAGE_NOACCESS, &old);
    uint8_t *p = base + (body - n);
    memset(p, 0xA5, n);                 /* nenulovy obsah: kdo cte nezinicializovane, uvidi 0xA5 */
    return p;
}
static void guard_free(void *p, size_t n)
{
    size_t pg = 4096u;
    size_t body = ((n + pg - 1u) / pg) * pg;
    if (body == 0u) body = pg;
    VirtualFree((uint8_t *)p - (body - n), 0, MEM_RELEASE);
}

/* Pri padu vypis posledni vstup a iteraci (aby se dal zopakovat). */
static const uint8_t *g_in; static size_t g_in_len; static unsigned long long g_iter; static const char *g_what = "?";
static LONG WINAPI crash_filter(EXCEPTION_POINTERS *ep)
{
    fprintf(stderr, "\n*** PAD (%s) kod=0x%08lx adresa=%p iter=%llu delka=%zu\n", g_what,
            (unsigned long)ep->ExceptionRecord->ExceptionCode, ep->ExceptionRecord->ExceptionAddress, g_iter, g_in_len);
    FILE *f = fopen("crash_input.bin", "wb");
    if (f && g_in) { fwrite(g_in, 1, g_in_len, f); fclose(f); }
    fflush(stderr);
    ExitProcess(99);
    return EXCEPTION_EXECUTE_HANDLER;
}
static void install_crash_filter(void) { SetUnhandledExceptionFilter(crash_filter); }

static uint64_t g_rs = 88172645463325252ull;
static uint32_t rnd(void) { g_rs ^= g_rs << 13; g_rs ^= g_rs >> 7; g_rs ^= g_rs << 17; return (uint32_t)(g_rs >> 16); }
static uint32_t rndn(uint32_t n) { return n ? rnd() % n : 0u; }
#endif
