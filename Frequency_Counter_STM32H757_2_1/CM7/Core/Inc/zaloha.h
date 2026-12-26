/**
 * @file    zaloha.h
 * @brief   ZALOHA pristroje na SD kartu (STATUS #506): kalibrace, nastaveni bez hesel, sestavy, uceni holdoveru, denik, kronika.
 *
 * Soubor ZALOHA.BIN (predchozi zustava jako ZALOHA1.BIN), vse little-endian:
 *   hlavicka 64 B: 0 "GPSDOZAL"  8 u16 verze  10 u16 casti  12 u32 delka souboru  16 u32 t_unix  20 char[16] firmware
 *                  36 u32[3] ID procesoru  48 rezerva  60 u32 CRC32 bajtu 0..59
 *   cast: u32 id, u32 delka, data, u32 CRC32 pres id + delku + data (CRC32 = zlib)
 * Cteni na PC: python tools/zaloha_info.py ZALOHA.BIN
 *
 * Obnova nejdriv overi CELY soubor a teprve pak pise. Historii (denik, kronika, holdover) nikdy neprepisuje: doplni ji jen do
 * pristroje, ktery zatim vlastni nema (vymena desky). ⚠️ Nastaveni obsahuje zamerenou polohu anteny. */
#ifndef INC_ZALOHA_H_
#define INC_ZALOHA_H_

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>

#define ZAL_MAGIC   "GPSDOZAL"
#define ZAL_VER     1u
#define ZAL_HDR     64u
#define ZAL_NAME    "ZALOHA.BIN"
#define ZAL_PREV    "ZALOHA1.BIN"
#define ZAL_TMP     "ZALOHA.NEW"
#define ZAL_AGE_S   (30u * 86400u)      /* starsi zaloha se sama obnovi, kdyz je karta pripojena */

enum { ZAL_CALIB = 1, ZAL_CONFIG, ZAL_SETUP, ZAL_HOLD, ZAL_DENIK, ZAL_KRONIKA, ZAL_N };

typedef struct { uint16_t ver, nsec; uint32_t len, t_unix, uid[3]; char fw[17]; } zal_hdr_t;

static inline uint32_t zal_crc(uint32_t c, const void *d, uint32_t n)     /* zlib CRC32; zacatek c = 0 */
{
    static const uint32_t T[16] = { 0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
                                    0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu, 0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu };
    const uint8_t *p = (const uint8_t *)d;
    c = ~c;
    while (n--) { c ^= *p++; c = (c >> 4) ^ T[c & 15u]; c = (c >> 4) ^ T[c & 15u]; }
    return ~c;
}
static inline void zal_hdr_pack(const zal_hdr_t *h, uint8_t b[ZAL_HDR])
{
    memset(b, 0, ZAL_HDR);
    memcpy(b, ZAL_MAGIC, 8); memcpy(b + 8, &h->ver, 2); memcpy(b + 10, &h->nsec, 2); memcpy(b + 12, &h->len, 4);
    memcpy(b + 16, &h->t_unix, 4); memcpy(b + 20, h->fw, 16); memcpy(b + 36, h->uid, 12);
    const uint32_t c = zal_crc(0u, b, 60u); memcpy(b + 60, &c, 4);
}
static inline int zal_hdr_unpack(const uint8_t b[ZAL_HDR], zal_hdr_t *h)
{
    uint32_t c; memcpy(&c, b + 60, 4);
    memset(h, 0, sizeof *h);
    if (memcmp(b, ZAL_MAGIC, 8) != 0 || c != zal_crc(0u, b, 60u)) return 0;
    memcpy(&h->ver, b + 8, 2); memcpy(&h->nsec, b + 10, 2); memcpy(&h->len, b + 12, 4);
    memcpy(&h->t_unix, b + 16, 4); memcpy(h->fw, b + 20, 16); memcpy(h->uid, b + 36, 12);
    return h->ver == ZAL_VER && h->nsec != 0u && h->nsec < 32u;
}

/* ── Sluzba (sd_export.c) ── */
/* Smi SAMOCINNA zaloha prepsat tu na karte? Ne, kdyz je z jine desky (vymena desky: nova by po minute znicila zalohu, ze ktere se
 * ma obnovit) nebo ma vyrazne delsi historii (vymazana flash). `restored` = z teto zalohy uz se obnovovalo. `hist` = bajty historie zde. */
static inline int zal_may_replace(const uint32_t have_uid[3], uint32_t have_len, const uint32_t my_uid[3], uint32_t hist, int restored)
{
    if (restored) return 1;
    if (memcmp(have_uid, my_uid, 12) != 0) return 0;
    return have_len <= 2u * hist + 16384u;               /* kalibrace, nastaveni a sestavy maji do 16 kB */
}

typedef struct {
    uint8_t  foreign;                   /* zaloha na karte je z jine desky / bohatsi: sama se neprepise, ceka na OBNOVA nebo ZALOHA */
    uint8_t  looked;                    /* karta uz se prohledla (1,5 min po startu); do te doby `known` nic nerika */
    uint8_t  known;                     /* na karte je platna zaloha (hlavicka) */
    uint8_t  pending;                   /* ceka se na zapis (zmena kalibrace, stara zaloha) */
    uint32_t t_unix, bytes;
    char     msg[48];                   /* vysledek posledni akce */
} zal_info_t;
const zal_info_t *zal_info(void);
void zal_service(void);                 /* UartTask: samocinna zaloha */
bool zal_write(void);                   /* ⚠️ blokuje; jen UartTask */
bool zal_restore(void);                 /* ⚠️ blokuje; po uspechu pristroj restartuje */
int32_t sd_csv_history(int denik);      /* KRONIKA.CSV / DENIK.CSV; @return radku, -1 = chyba. Jen UartTask */

#endif /* INC_ZALOHA_H_ */
