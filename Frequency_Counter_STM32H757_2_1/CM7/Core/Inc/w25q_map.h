/**
 * @file    w25q_map.h
 * @brief   Genericke rozdeleni W25Q512 (64 MB) flash na regiony.
 *
 * Deska je pouzitelna i pro jine ucely nez GPSDO -> regiony jsou OBECNE, ne
 * aplikacne specificke. Zarovnano na 64 KB bloky (16 sektoru a 4 KB). CONFIG a
 * CALIB jsou wear-leveled blob store (w25q_store.h); DATA je volny prostor
 * (raw w25q pristup / budouci log modul).
 */
#ifndef INC_W25Q_MAP_H_
#define INC_W25Q_MAP_H_

#include "w25q.h"   /* W25Q_SIZE_BYTES, W25Q_SECTOR_SIZE */

/* Runtime nastaveni (caste zmeny) — wear-leveled. */
#define W25Q_CONFIG_BASE     0x000000u
#define W25Q_CONFIG_SECTORS  16u                      /* 64 KB */

/* Kalibrace + zarizeni parametry (zridka menene) — wear-leveled. */
#define W25Q_CALIB_BASE      0x010000u
#define W25Q_CALIB_SECTORS   16u                      /* 64 KB */

/* Ulozene sestavy (instrument setup profily, #) — wear-leveled blob store.
 * Vsech N slotu = JEDEN blob (male, << 4080 B cap). ⚠️ Pridano 2026-08-01:
 * DATA_BASE posunuto 0x020000 -> 0x030000 (o 64 KB) => datalog se po tomto flashi
 * jednou zalozi znovu (stare zaznamy na 0x020000 osiroti — benigni, bring-up). */
#define W25Q_SETUP_BASE      0x020000u
#define W25Q_SETUP_SECTORS   16u                      /* 64 KB (wear-leveling headroom) */

/* Generic bulk / logy (datalog). */
#define W25Q_DATA_BASE       0x030000u
#define W25Q_DATA_SIZE       (W25Q_SIZE_BYTES - W25Q_DATA_BASE)   /* ~63,8 MB */

/* ⚠️ Datalog ZAMERNE vyuzije jen ~1/3 DATA regionu (zbytek zustava volny pro dalsi
 * bulk pouziti — fonty XIP, rekonstrukce Allan pyramidy apod.). Zarovnano DOLU na
 * erase sektor (4 KB), aby to byl cely pocet bloku. 1/3 = ~22,3 MB = 696 960 zaznamu
 * po 32 B => pri 10s vzorkovani ~80 dni kruhoveho logu (pak se prepisuje nejstarsi).
 * Pozn.: plny region by byl ~242 dni (NE „600", jak driv chybne uvadela dokumentace). */
#define W25Q_DATALOG_SIZE    (((W25Q_DATA_SIZE / 3u) / W25Q_SECTOR_SIZE) * W25Q_SECTOR_SIZE)

/* ── FLIGHT RECORDER (kontext pred resetem, STATUS.md #18) ───────────────────
 * Hned ZA datalogem, tedy ve volnych 2/3 DATA regionu. 64 sektoru = 256 kB;
 * z toho se v jednu chvili pouziva JEDEN (ostatni jsou rezerva pro rotaci kvuli
 * zivotnosti flash — dump se deje jen pri poruse, takze i pri jednom dumpu
 * denne to vydrzi radove stovky let). */
#define W25Q_FLIGHTREC_BASE     (W25Q_DATA_BASE + W25Q_DATALOG_SIZE)
#define W25Q_FLIGHTREC_SECTORS  64u
#define W25Q_FLIGHTREC_SIZE     (W25Q_FLIGHTREC_SECTORS * W25Q_SECTOR_SIZE)

/* ── BENCHMARK scratch (okno PAMETI, membench.c) ─────────────────────────────
 * ⚠️ DESTRUKTIVNI oblast: benchmark ji maze a prepisuje. Lezi za flight recorderem,
 * tedy porad ve VOLNYCH 2/3 DATA regionu — zadny modul sem nesaha, takze se test
 * nemuze potkat s datalogem ani s crash dumpem. Zamerne MALA (8 sektoru = 32 kB):
 * kazdy beh benchmarku stoji tolik erase cyklu, kolik je vzoru, a jeden sektor
 * mazani trva 50-400 ms -> vetsi oblast by test protahla na desitky sekund.
 * Zivotnost: 2 vzory/beh, endurance W25Q 100k cyklu -> i pri 10 spustenich denne
 * to vydrzi radove tisice let. */
#define W25Q_BENCH_BASE     (W25Q_FLIGHTREC_BASE + W25Q_FLIGHTREC_SIZE)
#define W25Q_BENCH_SECTORS  8u
#define W25Q_BENCH_SIZE     (W25Q_BENCH_SECTORS * W25Q_SECTOR_SIZE)

/* ── ERRLOG: trvaly zaznamnik chyb (viz `errlog.h`) ─────────────────────────
 * Lezi ZA benchmarkem, tedy v dosud nepouzite casti DATA regionu (za nim
 * zustava jeste ~42 MB volnych). Umistenim na konec se NEDOTYKA datalogu ani
 * flight recorderu — existujici zaznamy na deskach zustavaji platne.
 * 64 sektoru = 256 kB = 8192 zaznamu po 32 B. Pri rate-limitu (jeden zaznam
 * na druh a minutu) to je historie na mesice. */
#define W25Q_ERRLOG_BASE    (W25Q_BENCH_BASE + W25Q_BENCH_SIZE)
#define W25Q_ERRLOG_SECTORS 64u
#define W25Q_ERRLOG_SIZE    (W25Q_ERRLOG_SECTORS * W25Q_SECTOR_SIZE)

/* Samouci holdover (#463, `holdover_learn.h`): hodinova rada, 1 blob (<= 1 sektor), zapis 1x za hodinu. */
#define W25Q_HOLDLEARN_BASE     (W25Q_ERRLOG_BASE + W25Q_ERRLOG_SIZE)
#define W25Q_HOLDLEARN_SECTORS  16u

/* KRONIKA (#504, `kronika.h`): 1 zaznam 32 B za hodinu, 131 072 zaznamu = ~15 let. Nove oblasti se pridavaji jen NA KONEC,
 * aby se nehnulo tim, co uz na deskach je. */
#define W25Q_KRONIKA_BASE       (W25Q_HOLDLEARN_BASE + W25Q_HOLDLEARN_SECTORS * W25Q_SECTOR_SIZE)
#define W25Q_KRONIKA_SECTORS    1024u                   /* 4 MB */

/* DENIK KALIBRACI (#505, `denik.h`): 1 zaznam 64 B za kazdou zmenu, 1024 zaznamu. */
#define W25Q_DENIK_BASE         (W25Q_KRONIKA_BASE + W25Q_KRONIKA_SECTORS * W25Q_SECTOR_SIZE)
#define W25Q_DENIK_SECTORS      16u                     /* 64 kB */

#endif /* INC_W25Q_MAP_H_ */
