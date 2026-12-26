/**
 * @file    w25q_store.h
 * @brief   Genericky wear-leveled blob store nad W25Q regionem.
 *
 * Jeden blob (max W25Q_STORE_MAX_BLOB) na region. KRUHOVE wear-leveling: kazdy
 * zapis jde do DALSIHO sektoru (round-robin pres cely region), nejnovejsi platny
 * seq vyhrava. POWER-SAFE: payload se zapise PRVNI, hlavicka (s magic) NAPOSLED
 * -> vypadek napajeni uprostred zapisu = magic chybi = zaznam neplatny, stary
 * (nizsi seq, ale platny) zustava. Nezna aplikacni obsah — jen bajty.
 *
 * Pouziti: instancuj w25q_store_t na region z w25q_map.h (CONFIG/CALIB), volej
 * init (najde nejnovejsi zaznam), pak read/write. Vyzaduje uspesny w25q_init().
 */
#ifndef INC_W25Q_STORE_H_
#define INC_W25Q_STORE_H_

#include <stdint.h>
#include <stdbool.h>

#define W25Q_STORE_HDR       16u                       /* hlavicka zaznamu [B] */
#define W25Q_STORE_MAX_BLOB  (4096u - W25Q_STORE_HDR)  /* 4080 B (1 sektor - hlavicka) */

typedef struct {
    uint32_t base;      /* pocatek regionu (sector-aligned) */
    uint32_t sectors;   /* pocet 4 KB sektoru (>= 2) */
    uint32_t active;    /* addr sektoru s aktualnim zaznamem (platny jen kdyz seq>0) */
    uint32_t seq;       /* seq aktualniho zaznamu; 0 = PRAZDNO (jediny sentinel prazdna) */
    bool     ready;
} w25q_store_t;

/** Proskenuje region, najde nejnovejsi platny zaznam. Vrati true (i pro prazdny
 *  region -> ready, active=0). false jen pri sectors < 2. */
bool w25q_store_init(w25q_store_t *s, uint32_t base, uint32_t sectors);

/** Precte aktualni blob do buf. Vrati delku (0 = prazdno / nevalidni CRC / buf
 *  mensi nez ulozeny blob). ⚠️ maxlen musi byt >= ulozena delka (jinak 0). */
uint32_t w25q_store_read(w25q_store_t *s, void *buf, uint32_t maxlen);

/** Zapise blob (kruhove do dalsiho sektoru, seq+1, power-safe). true = OK. */
bool w25q_store_write(w25q_store_t *s, const void *buf, uint32_t len);

/* ── KRUHOVY ZAZNAM pevne dlouhych polozek (kronika, denik kalibraci; #504, #505) ─────────────────────────────────────────────
 * Kazda polozka: `seq` u32 v bajtech 0..3, CRC16 v poslednich dvou, zbytek patri volajicimu. Pripisuje se do volnych slotu, sektor
 * se maze az pri vstupu do nej, takze opotrebeni = 1 mazani na (4096 / rec) zaznamu. Zadna hlavicka: hlava se po startu najde
 * z `seq`. Slot, ktery neni smazany ani platny (vypadek pri zapisu), se preskoci a uz se do nej nepise (NOR umi jen 1 -> 0).
 * 🔴 Vsechny funkce volat s drzenym `qspiMutexHandle`. Cteni nejprve zkusi 3x: QSPI IO1 obcas precte 1 misto 0 (#415). */
typedef struct {
    uint32_t base, sectors;
    uint32_t rec;           /* velikost polozky [B]; deli 4096 */
    uint32_t cap;           /* slotu celkem */
    uint32_t head;          /* index slotu pro dalsi zapis */
    uint32_t count;         /* obsazenych slotu od nejstarsiho (vcetne vadnych) */
    uint32_t seq;           /* posledni pouzite; 0 = prazdno */
    uint32_t bad;           /* preskocene vadne sloty od startu */
    bool     ready;
} w25q_ring_t;
#define W25Q_RING_REC_MAX  64u

bool w25q_ring_init(w25q_ring_t *r, uint32_t base, uint32_t sectors, uint32_t rec);

/** Doplni do `b` seq a CRC a pripise ho. @return false = zapis selhal (hlava zustava, lze opakovat). */
bool w25q_ring_append(w25q_ring_t *r, uint8_t *b);

/** Precte az `n` slotu od `idx` (0 = nejstarsi) do `buf` (n * rec bajtu). @return kolik slotu precteno (0 = konec / chyba).
 *  Platnost kazde polozky overi `w25q_ring_ok`. */
uint32_t w25q_ring_read(const w25q_ring_t *r, uint32_t idx, uint8_t *buf, uint32_t n);
bool w25q_ring_ok(const w25q_ring_t *r, const uint8_t *b);

/** Smaze obsazene sektory; dalsi zapis zacne od seq 1. Jen pro obnovu ze zalohy (blokuje ~50 ms na sektor). */
bool w25q_ring_clear(w25q_ring_t *r);

/* Uloziste jednotlivych modulu, jen pro zalohu a obnovu (sd_export.c). */
w25q_store_t *calib_store(void);
w25q_store_t *syscfg_store(void);
w25q_store_t *setup_store(void);
w25q_store_t *holdover_store(void);

#endif /* INC_W25Q_STORE_H_ */
