# Změna kmitočtu hodin FPGA kvůli rezervě řetězce TDC (rozbor 2026-12-06)

Zadání: jak vhodně změnit referenční kmitočet (dnes 100 MHz, Si5356 CLK0/1), aby řetězec TDC měl větší rezervu,
při důrazu na přesnost a co nejvyšší rozlišení. Stav: modul II (Tang Nano, od 2026-12-05), FPGA v3 TEST 0x050D raw5@6
(APP_OSC), STM v0.45.51. **Rozbor, kód se neměnil.**

## 1. Co rezerva je a co se kmitočtem změní

- Spouštěč TDC bere vždy **první vzorek**, ve kterém hrana prošla tapem KD (`tdc.v:141–150`, `ec = ~dR & dRp`),
  a dekóduje teploměr téhož vzorku. Využitá délka řetězce = perioda T + slepota KD (~0,16 ns). Taps nad touto délkou
  se nikdy nepoužijí — **řetězec delší než perioda je neškodný** (hrana viditelná ve dvou vzorcích se dekóduje z prvního).
- Rezerva = 268 tapů (`TDC_NTAP`, `top_v3.v:173`) − (T + slepota)/zpoždění tapu. Modul II: koncový bin A ≈ 0 při 35 °C,
  tedy řetězec ≈ 10,0 ns, průměr ~37,3 ps/tap; B má trvale +2 tapy.
- **Rozlišení se změnou kmitočtu NEZMĚNÍ.** Šířky binů dává zpoždění carry ALU (běžné biny ~37 ps, nejširší běžný bin
  139–167 ps A / 211–293 ps B), ne takt. Jednodávkové σ TDC (~23 ps), rozlišení recipročního čítače √2·σ/hradlo
  i podlaha ADEV zůstanou stejné. Jednotka času T/16384 se jen přeškáluje (0,610 → 0,581 ps při 105 MHz).
- Kmitočet tedy ovlivní **jen koncový bin** (část periody, kterou řetězec nepokryje). Hrany v něm dostanou kalibrovaný
  střed binu, chyba ±w/2 (σ = w/√12). Přesnost začne trpět, až je w srovnatelné s nejširším běžným binem (~150 ps).

## 2. Kolik koncový bin skutečně dělá (po opravě v0.45.51)

| stav | koncový bin A | zdroj |
|---|---|---|
| kalibrace FPGA po zapnutí / po resetu STM | 54–108 ps | artefakt ustalování hodin (STATUS #410, opraveno v0.45.51) |
| `tdc cal` 29,9 °C | 5,6 ps | MĚŘENÍ 2026-12-06, studený start modulu II |
| `tdc cal` 34,9–35,2 °C | 0,1–0,9 ps | tamtéž + 10:45 |

Dřívější závěr „~6,7 ps/°C, pod ~16 °C ≥ 100 ps“ vycházel z bodu s artefaktem a **neplatí**. Skutečný teplotní sklon
koncového binu pod 30 °C změřený není (studený start s v0.45.51 zatím neproběhl). **Dnes je chyba z koncového binu
v ustáleném provozu ≤ ~6 ps, tedy pod σ TDC.**

## 3. Které kmitočty vůbec přicházejí v úvahu

Omezení (všechna doložená v kódu):
1. Rámec v3 nese kmitočet hodin jako **celé MHz** (bajt 22, `fpga_v3.c:160`); STM z něj počítá vše
   (`fpga_v3_unit_ps`, GPSDO `p.clk_mhz`, `freertos_task_fpga.c:1115–1141`) → nutné celé MHz.
2. Hlídač koherence bez APP_OSC: `CM_EXP = CLK_MHZ·32/5` (`top_v3.v:122`, tolerance ±4) → **CLK_MHZ násobek 5**.
   (Varianta APP_OSC má toleranci ±20 % a zaokrouhlení jí nevadí, ale výrobní varianta bez ní musí jít taky.)
3. Si5356: celočíselný zpětnovazební dělič N (VCO = 10 MHz × N) a celočíselný MultiSynth = nejnižší jitter.
   VCO dnes 2,2 GHz (`si5356.c:22`, `SI5356_VCO_HZ`); na něm stojí i generátor CLK2–7 (výpočet je přesný racionální
   z `SI5356_VCO_HZ`, `si5356.c:99–198`). Rozsah VCO řady Si5338/56 2,2–2,84 GHz — HYPOTÉZA, ověřit v DS.
4. rPLL pro jemný čas 1PPS: FCLK = 4 × hodiny (IDES8 + CLKDIV /4 musí dát PCLK = takt, `v3_core.v:594–641`).
   VCO rPLL = 8 × hodiny. Mez IDES8/FCLK GW1NR-9 nad 400 MHz — HYPOTÉZA, ověřit v DS/UG Gowin.
5. Časování FPGA: 8 sestavení při 100 MHz má setup +0,31 až +0,78 ns (brána `fpga_release.py` s nejistotou 0,9 ns).
   Potřebná rezerva při f: 10 ns − 1000/f.

| f [MHz] | T [ns] | rezerva mod. II | Si5356 | CM_EXP | FCLK rPLL | časování (potřeba / dnes 0,31–0,78) | verdikt |
|---|---|---|---|---|---|---|---|
| 100 | 10,000 | 0 tapů (B 2) | VCO 2200 / 22 | 640 | 400 | 0 / ✓ | dnešní stav |
| 104,762 | 9,545 | ~12 tapů | VCO 2200 / 21 | 670,5 ✗ | 419 | 0,455 / část | **vyloučeno** (ne celé MHz, CM_EXP) |
| **105** | 9,524 | **~13 tapů (0,48 ns)** | **VCO 2310 (N 231) / 22** | **672 ✓** | 420 | 0,476 / **asi 3–4 z 8** | **nejlepší kompromis** |
| **110** | 9,091 | **~24 tapů (0,91 ns)** | **VCO 2200 beze změny / 20** | 704 ✓ | 440 | 0,909 / **0 z 8** | nejčistší, ale časování nevychází |
| 120 | 8,333 | ~45 tapů | VCO 2400 (N 240) / 20 | 768 ✓ | 480 | 1,667 / ✗ | nereálné |
| 125 | 8,000 | — | VCO 2500 / 20 | 800 ✓ | 500 | 2,0 / ✗ | zkoušeno, selhalo (L-0154) |

- **110 MHz**: VCO zůstane 2,2 GHz → generátor, REGMAP N i host test `t_si5356_gen` beze změny, mění se jen MS A (22 → 20).
  Poměr k 10 MHz zůstane celý (11). Brání jen časování (chybí ~0,13 ns i proti nejlepšímu sestavení).
- **105 MHz**: změna VCO na 2,31 GHz (N 231, stále celočíselné) → nový REGMAP export z CBPro + `SI5356_VCO_HZ`, přepočet
  a test generátoru. Poměr k 10 MHz 10,5: hrana 10MHz signálu padá střídavě do dvou fází taktu místo jedné → INL TDC se
  u téměř koherentních signálů průměruje přes 2 body. Dopad na „zázněj s referencí“ (#403) je nutné změřit.
- Mez aliasu okna (48 b `dt`) klesne ze 171,8 s na 163,6 s (105) / 156,2 s (110); maximální hradlo 100 s je pod ní.

## 4. Co by se muselo změnit

FPGA: `top_v3.v` `CLK_MHZ`; `timing_v3.sdc` perioda `clk_p0_100m` (a odvozené multicycle cesty); `v3_core.v` rPLL
`FCLKIN` (+ ověřit FCLK 420/440 MHz); kontrola všech konstant v taktech (délka segmentu 25 ms = 2,625 M / 2,75 M taktů
— celé, OK), hlídač 640 přechodů, epochy, `gate_ns = dt·5>>13` (informativní, platí jen pro 100 MHz). Název signálu
`clk_p0_100m` je jen jméno.
Si5356: REGMAP (MS A; u 105 MHz i N a VCO), `SI5356_VCO_HZ`.
STM: v3 dekódování i GPSDO jsou parametrické podle `clk_mhz`; projít výchozí hodnoty „0 → 100“ (`fpga_v3.c:26, 264`,
`freertos_task_fpga.c:475`) a emulátor (`fpgasim`, `e->clk_mhz = 100`); `fpga_tdc_rez_eval` bere periodu z rámce (v0.45.48).
Ověření podle L-0154 (povinné, STA a simulace nestačí): `sdramlog dump 200` → podíl oken v ±0,5 ns od mediánu > 95 %,
ADEV(0,25 s) proti 100 MHz, regrese použita, `fpga v3 test` PASS, 1PPS `d` stabilní, generátor CLK2/4 přesný.

## 5. Riziko z pokusu 125 MHz (L-0154)

Příčina chyb T/2 a T se nenašla. Z RTL výše plyne, že to **nebyla** delší délka řetězce než perioda (spouštěč bere první
vzorek). Zbývají kandidáti mimo TDC jako takové: časování na křemíku pod STA (multicycle předpoklady dekodéru při 8 ns),
přiřazení hrany k taktu. Při 105/110 MHz je zkrácení periody 5–9 % (při 125 MHz 20 %), takže riziko je menší, ale
nevyloučené — proto závazný ověřovací postup výše a možnost okamžitého návratu (bitstream 100 MHz + REGMAP z HEAD).

## 6. Doporučení (priorita přesnost)

1. **Teď kmitočet neměnit.** Po opravě v0.45.51 je koncový bin v teple 0–6 ps, tedy pod σ TDC; rozlišení změna nezlepší.
2. **Rozhodne studený start s v0.45.51** (deska přes noc vychladlá, jako 0a): koncový bin A/B v prvních 30 min po
   `kalibraci po ustálení hodin`. Práh pro změnu: koncový bin > ~50 ps při nejnižší očekávané provozní teplotě
   (třetina nejširšího běžného binu).
3. Když práh padne: **105 MHz** (VCO 2,31 GHz, N 231, MS 22), sestavení přes `pnr_seeds` (8×) s periodou 9,524 ns,
   vydat jen sestavení s kladnou rezervou; pak ověření podle kap. 4.
4. **110 MHz** až po optimalizaci časování o ≥ 0,15 ns proti dnešnímu nejlepšímu sestavení (nejčistší volba: beze změny
   VCO, celočíselný poměr 11 k referenci, rezerva ~24 tapů).
5. Levnější alternativy bez změny kmitočtu zůstávají (výběr pomalejšího řádku čipu v `pins.cst` + měření jen do SRAM;
   druhá sada vzorků posunutá o 180° = rezerva ~130 tapů, ale +268 FF/kanál při CLS 89 %).
