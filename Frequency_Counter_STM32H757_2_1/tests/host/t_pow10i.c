/* Host test pow10i.h: 10^e pro cele e proti spravne zaokrouhlenym konstantam prekladace a proti strtod.
 *   cc -std=c11 -O2 -Wall -Wextra -ICM7/Core/Inc tests/host/t_pow10i.c -lm -o /tmp/t_pow10i && /tmp/t_pow10i   -> PASS */
#include "pow10i.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    int bad = 0;
    for (int e = -22; e <= 22; e++) {                /* rozsah, kde slibujeme PRESNY vysledek */
        char t[16]; snprintf(t, sizeof t, "1e%d", e);
        if (pow10i(e) != strtod(t, NULL)) { printf("e=%d: neni presne\n", e); bad++; }
    }
    double worst = 0.0;
    for (int e = -300; e <= 300; e++) {              /* jinde relativni chyba jednotky ulp */
        char t[16]; snprintf(t, sizeof t, "1e%d", e);
        const double r = strtod(t, NULL), d = fabs(pow10i(e) / r - 1.0);
        if (d > worst) worst = d;
    }
    if (!(worst < 5e-15)) { printf("nejhorsi relativni chyba %.2e\n", worst); bad++; }
    /* totez, co drive delaly volajici: rad cisla a mantisa pro vypis */
    for (double v = 1.0e-15; v < 1.0e10; v *= 1.37) {
        const int e = (int)floor(log10(v));
        if ((int)(v / pow10i(e) * 100.0 + 0.5) != (int)(v / pow(10.0, e) * 100.0 + 0.5)) { printf("v=%g: jina mantisa\n", v); bad++; }
        if ((int)(v * pow10i(-e) * 10.0 + 0.5) != (int)(v * pow(10.0, -e) * 10.0 + 0.5)) { printf("v=%g: jina mantisa (xcov)\n", v); bad++; }
    }
    for (int s = 0; s <= 8; s++) if ((float)pow10i(s) != powf(10.0f, (float)s)) { printf("float 10^%d\n", s); bad++; }
    printf("pow10i: nejhorsi relativni chyba %.1e, chyb %d -> %s\n", worst, bad, bad ? "FAIL" : "PASS");
    return bad ? 1 : 0;
}
