/**
 * @file    sdram_map.h
 * @brief   Rozdeleni SDRAM na datova uloziste podle osazeni druheho cipu U3 (rozhodnuto 2026-12-19).
 *
 * @details Pevne casti (framebuffery 0xC0000000, scratch 0xC0400000, `.sdram` 0xC0800000) se nemeni.
 *          Datova uloziste se volí pri startu podle `g_sdram2_state` (detekce v `MX_FMC_Init`, fmc.c):
 *
 *          | U3 osazen | oblast                   | velikost | obsah                                         |
 *          |-----------|--------------------------|----------|-----------------------------------------------|
 *          | ano       | 0xD0000000 (U3)          | 16 MB    | okenni zaznam mereni (`sdram_log`), 524 288 z.|
 *          | ano       | 0xD1000000 (U3)          | 16 MB    | kruh segmentu v3 po 25 ms (`seg_log`)          |
 *          | ano       | 0xC1000000 (U2 .measlog) | 4 MB     | historie GPSDO po 1 s (`gpsdo_shist`)          |
 *          | ano       | 0xC1400000 (U2 .measlog) | 4 MB     | kopie hlubokeho RAW z FPGA (`raw_buf`)         |
 *          | ne        | 0xC1000000 (U2 .measlog) | 8 MB     | okenni zaznam jako drive (262 144 zaznamu)     |
 *
 *          Bez U3 kruh segmentu, historie GPSDO po 1 s ani kopie RAW nejsou (funkce hlasi "nedostupne").
 * @note    U3 sdili s U2 datovou sbernici FMC: pridava kapacitu, ne propustnost. Dlouhe pruchody (analyza,
 *          export) ctou po blocich a ustupuji scheduleru, jinak podteka LTDC (viz `membench`).
 * @note    U3 = MPU oblast 4 (Normal, WBWA jako oblast 3, bez spousteni), nastavi ji `MX_FMC_Init` jen pri
 *          uspesne detekci; bez U3 zustava vychozi mapa (Device), aby spekulativni cteni nesahalo do prazdne banky.
 */
#ifndef SDRAM_MAP_H
#define SDRAM_MAP_H

#define SDRAM_U3_BASE          0xD0000000u
#define SDRAM_U3_BYTES         (32u * 1024u * 1024u)

#define SDRAM_MAP_LOG_U3       0xD0000000u                 /* okenni zaznam pri osazenem U3 */
#define SDRAM_MAP_LOG_U3_BYTES (16u * 1024u * 1024u)
#define SDRAM_MAP_SEG          0xD1000000u                 /* kruh segmentu v3 */
#define SDRAM_MAP_SEG_BYTES    (16u * 1024u * 1024u)
#define SDRAM_MAP_GPSDO        0xC1000000u                 /* historie GPSDO po 1 s (jen s U3) */
#define SDRAM_MAP_GPSDO_BYTES  (4u * 1024u * 1024u)
#define SDRAM_MAP_RAW          0xC1400000u                 /* kopie hlubokeho RAW (jen s U3) */
#define SDRAM_MAP_RAW_BYTES    (4u * 1024u * 1024u)

#endif /* SDRAM_MAP_H */
