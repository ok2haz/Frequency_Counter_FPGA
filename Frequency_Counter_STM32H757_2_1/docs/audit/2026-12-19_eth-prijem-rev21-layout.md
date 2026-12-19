# Příjem Ethernetu na desce rev. 2.1 — rozbor DPS proti rev. 2.0 (2026-12-19)

STATUS #426. Měření: při 100 Mbit PHY LAN8742A hlásí ~1 700 chybných symbolů/s (registr 26). Při vynuceném
10 Mbit má ~3 % rámců chybu CRC nebo zarovnání. Vysílání funguje. Chyby tedy vznikají při příjmu z kabelu, na analogové straně PHY.

Porovnávané soubory (jen čtení, skripty v scratchpadu sezení):
- rev. 2.0: `STM32H747BIT/STM32H747BIT.kicad_pcb`, shodný s `Frequency_Counter_STM32H757/STM32H747BIT/`;
- rev. 2.1: `STM32H747BIT_2.1/STM32H747BIT.kicad_pcb`.

## 1. Schéma Ethernetu

Je v obou revizích shodné:
- PHY U4 LAN8742A, transformátor TR1 TG110-E050N5, ochrana U5 USBLC6 na B.Cu pod TR1, konektor RJ45 J8;
- zakončení R27–R30 (v rev. 2.0 50R, v rev. 2.1 49R9), střední odbočka přes FB4;
- hodiny PHY z X1 25 MHz přes R6 50R na XTAL1.

Přijímací pár PHY (RXP pin 23 / RXN pin 22) vede na TR1 3/1 = sítě `Net-(TR1-TX+)` / `Net-(TR1-TX-)`. Kabelová strana TR1 14/16 = `TR1-TD±` vede na J8 3/6.

## 2. Meandry (ladicí vzory) přidané v rev. 2.1

| síť | role | rev. 2.0 [mm] | rev. 2.1 [mm] | druhý vodič páru 2.1 [mm] | nesoulad 2.0 → 2.1 [mm] |
|---|---|---|---|---|---|
| TR1-TX+ | PHY RXP | 11,65 | 15,91 (meandr) | TX− 14,29 | 2,25 → 1,62 |
| TR1-TD− | kabel RX (J8.6) | 4,93 | 10,41 (meandr) | TD+ 8,98 | 4,42 → 1,43 |
| TR1-RX− | PHY TXN | 13,87 | 19,11 (meandr) | RX+ 15,89 | 2,02 → 3,22 |
| TR1-RD− | kabel TX (J8.2) | 4,41 | 6,39 (meandr) | RD+ 6,42 | 2,01 → 0,03 |

Parametry všech čtyř vzorů jsou stejné: `tuning_mode single` (vlnovka jen na jednom vodiči páru), šířka 0,16 mm, amplituda 0,65–1,05 mm, rozestup 0,6 mm.
Na kabelové straně TR1 se navíc vodiče zúžily z 0,3 na 0,16 mm.

**Hodnocení: meandry příčinou nejsou.**
- **Rozdíly délek jsou zanedbatelné.** 100BASE-TX má 125 Mbaud MLT-3, spektrum do ~60 MHz a hrany ~3 ns. Nesoulad 1–5 mm odpovídá 7–35 ps. Norma připouští na kabelu rozdíl zpoždění párů v desítkách ns.
- **Nespojitost impedance je malá.** Úsek 5–10 mm je proti délce hrany (~450 mm v FR4) zanedbatelný.
- **Chyby jsou i při 10 Mbit.** Tam geometrie spojů v řádu mm nehraje žádnou roli.

Doporučení pro další revizi: meandry na Ethernetu odstranit a páry vést souběžně jako diferenciální 100 Ω. Délky není potřeba ladit.
Meandr na TR1-RX− nesoulad dokonce zvětšil.

## 3. Změny v okolí přijímací cesty

| nález | rev. 2.0 | rev. 2.1 | význam |
|---|---|---|---|
| **R62 (RBIAS 12k1)** | **na DPS chybí**: pin 24 = `unconnected-(U4-RBIAS-Pad24)`, ve schématu přitom je | osazen 5 mm od PHY, spoj 4,5 mm (F.Cu, 0,16 mm) | spoj RBIAS běží **0,34 mm souběžně s RXP** (TR1-TX+), právě vedle meandru RXP; pod ním je na In1 C_RX (střední odbočka) |
| C_RX (střední odbočka PHY) | 0,48 mm od RXP | 0,21 mm od RXP | malá změna |
| nové sítě v okolí PHY a TR1 | — | I2C4 (In2), budič pípáku Q1 (B.Cu), VBAT D8-A, PG_+3V3, +5V (B.Cu) | žádná nevede blíž než 1 mm k přijímacímu páru |

RBIAS nastavuje vnitřní předpětí (proudové reference) analogové části PHY. Doporučení výrobce je mít rezistor co nejblíž pinu a spoj vést mimo rušivé signály.
**HYPOTÉZA:** přijímaný signál (~1 V) se přes souběh 0,34 mm (odhad ~0,1 pF) váže do uzlu RBIAS a moduluje předpětí přijímače.

Ověření: osciloskopem s krátkou zemí sondy změřit pin R62 na straně PHY.
- Má tam být stejnosměrné napětí bez zvlnění.
- Pak porovnat střídavou složku 25–30 MHz bez provozu a s provozem.

Rozpor: na DPS rev. 2.0 R62 chybí a síť tam přesto funguje. Buď je na desce 2.0 rezistor připájený ručně, nebo neplatí, že bez RBIAS PHY nefunguje. To musí rozhodnout pohled na desku 2.0.

## 4. Společné oběma revizím (snižuje rezervu, rozdíl to nevysvětluje)

- Přijímací pár na F.Cu kříží na In1 (0,1 mm pod ním) VBUS a C_RX. Zemní plocha In1 je pod párem přerušená.
- Zemní plochy In1/In4 pokrývají celou desku včetně oblasti pod TR1 a J8. Pod kabelovou stranou transformátoru není izolační mezera.

## 5. Závěr a pořadí ověření

Návrh DPS se mezi revizemi v cestě příjmu liší jen meandry a nově vedeným RBIAS. Chyby jsou i při 10 Mbit, a to ukazuje spíš na osazení nebo součástku než na geometrii.

1. **Lupou zkontrolovat zapájení** TR1 (vývody 1, 2, 3 a 14, 16 = přijímací pár), R29/R30 (B.Cu) a U5 (B.Cu pod TR1, přijímací pár na vývodech 3/4).
2. **Zkušebně vyjmout U5** (jen ochrana ESD). Zmizí-li chyby, vadí U5 (poškozená, otočená nebo s můstkem). Kontrola: `status` → řádky `MAC RX` a `PHY` a `net phy auto`.
3. **Osciloskopem změřit RBIAS** (bod 3).
4. Zjistit, jak je R62 vyřešený na desce 2.0.
5. Osciloskopem hodiny PHY na vývodu 5 U4 (X1 25 MHz, přepájený při oživení).
