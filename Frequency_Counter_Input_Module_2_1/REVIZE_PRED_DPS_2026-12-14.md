# Revize před DPS (14. 12. 2026)

## 1. Vývody a pouzdra

Vývody (netlist) proti tabulkám vývodů v datasheetech — **bez nálezu**: BUF802, OPA140, OPA2277, LMH7322 (vč. buzení LE),
AD8307, AD8317, LMK00804B (CLK_SEL = 1 → diferenciální vstup), TMUX6112, SY89874U (vč. pravdivostní tabulky), LM27762,
LMR33630 (HSOIC), TLV755 (DRV), TMP117, ADS1115; MCP23017, MCP4728, TBD62083A, diody BAV199/BZX84/BAT15 podle standardního
zapojení pouzdra (BAT15-04W a BAV199 jsou sériové páry, střed u BAT15 záměrně volný).

Plošky proti výkresům výrobců:

| Díl | Výkres | Footprint KiCadu | Hodnocení |
|---|---|---|---|
| LMR33630 | DDA0008J: 1,55 × 0,6, ±2,7, EP 2,95 × 4,9 | shodný | OK |
| LM27762 | DSS0012B: 0,5 × 0,25, ±0,95, EP 1 × 2,65 | shodný | OK |
| BUF802 | RGT0016C: 0,6 × 0,24, ±1,4, EP 1,68 | 0,825 × 0,25, ±1,46, EP 1,68 | OK (delší vně) |
| LMH7322 | RTW0024A: 0,6 × 0,25, ±1,9, EP 2,6 | 0,825 × 0,25, ±1,96, EP 2,7 | OK (mezera 0,2) |
| TBD62083AFWG | P-SOP18-0812: tělo 7,5 × 11,5, rozpětí 10,3 | SOIC-18W | OK |
| TLV755, TMP117 | DRV: 0,45 × 0,3, ±0,975 | 0,375 × 0,4, ±0,89 | OK, špička jen 0,08 mm (při ručním pájení horší) |
| AD8317, SY89874U, MADL, U.FL, SEHWA | viz `PRED_DPS_AKCE.md` D3 | | opraveno / OK |

TMP117: TI výkres nemá střední plošku (doporučuje nepájet), footprint ji má. Elektricky bez vlivu, jen přesnost teploty;
ponecháno.

## 2. Přehozený kabel J601 (J601.n ↔ J4.(21−n))

- 12 V z J4.19/20 se dostane na **GND modulu**, VBUS modulu na GND desky STM. Proud jde přes D801 (propustně) a F801; pojistka
  chrání napájecí cestu.
- **Signály nechrání:** J601.10 (GND modulu) se spojí s J4.11 (PA6, vstup STM), takže 12 V přijde přímo na pin procesoru;
  přes ochranné diody obvodů modulu i na SDA/SCL. Poškození STM32 je pravděpodobné.
- **Sériová dioda ani MOSFET v +12 V to nevyřeší** (problém je 12 V na zemi modulu, ne směr proudu). Obvodovou úpravu
  nedoporučuji.
- **Opatření:** před prvním připojením prozvonit bez napájení: J4.1 ↔ GND modulu a J4.19 ↔ vstup F801 (TP VBUS). Na DPS
  výrazně označit pin 1 u J601 a popsat orientaci kabelu.

## 3. Sklad dílů (katalog JLC, 14. 12.; sklad u 52 z 92 čísel neuveden)

- **OPA140AIDBVR (U102, U202): sklad 0.** Alternativa stejného pouzdra v katalogu není (jen DGK = MSOP-8). Koupit u
  DigiKey/Mouser a osadit ručně, nebo počkat.
- **MADL-011021: 52–55 ks** — dost na prototypy, koupit brzy. BAT1504WH6327: 201 ks.
- V katalogu JLC nenalezeno: AD8307ARZ, EEE-FK1V470P, ASPI-4030S-2R2N, AFA11-S20GLA-00.
- Čísla LCSC u R107/R207, R186/R286, R192/R292 jsou Yageo RT0603BRD (0,1 %), v poli MPN je Panasonic ERA-3AEB — ekvivalent,
  MPN sjednotit při úpravě schématu.
