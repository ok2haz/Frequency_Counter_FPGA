/**
 * @file    pow10i.h
 * @brief   10^e pro CELE e, misto pow(10.0, e) / powf(10.0f, e).
 *
 * Proc: jedine `pow`/`powf` v obrazu CM7 byly mocniny deseti s celym exponentem (rad cisla pro vypis, rad tau v
 * Allanovych grafech). Kvuli nim se linkovala obecna mocnina i s tabulkami (~8 kB flash).
 *
 * Presnost: mocniny 10^0 .. 10^22 jsou v double PRESNE a nasobi se jen presnymi mezivysledky, zaporny exponent je jedno
 * deleni presnym cislem = spravne zaokrouhleny vysledek. Pro |e| > 22 chyba jednotky posledniho bitu (pouziti: vypis
 * na 2-3 cislice). Hlida host test `tests/host/t_pow10i.c`.
 *
 * Ciste C bez HAL (host testy). Rozsah |e| <= 300; mimo nej jde vysledek do nuly / nekonecna.
 */
#ifndef POW10I_H
#define POW10I_H

static inline double pow10i(int e)
{
    double r = 1.0, b = 10.0;
    unsigned n = (e < 0) ? (unsigned)(-e) : (unsigned)e;
    while (n != 0u) {
        if (n & 1u) r *= b;
        n >>= 1;
        if (n != 0u) b *= b;
    }
    return (e < 0) ? 1.0 / r : r;
}

#endif /* POW10I_H */
