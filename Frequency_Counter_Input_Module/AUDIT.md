# Kritické kontroly návrhu

Každá verze vznikla kontrolou předchozí proti PDF datasheetům. Seznam ukazuje, co kontrola našla a kde.
Poučení pro další kontroly: na konci souboru.

## Verze 7 (26. 11. 2026): kritická revize v6 a ověření nových obvodů v PDF

| Závažnost | Verze 6 | Proč je to špatně | Verze 7 |
|---|---|---|---|
| chyba | relé „Omron G6KK-2F-Y“ (2 cívky, bistabilní) | taková verze neexistuje, bistabilní G6KU má jednu cívku (přepólování, H-můstek) `[D]` | monostabilní G6K-2F-Y 5 V, klidová poloha = bezpečný stav |
| chyba | výstup komparátoru do MC100EP57 při VCCO 3,3 V | EP57 chce horní stranu dif. vstupu ≥ 2,0 V `[D]`, LMH7322 dá 2,2 V typ., bez min/max → rezerva 0,2 V | VCCO 3,57 V z TLV759P, rezerva 0,47 V |
| chyba | jeden výstup C do dvou multiplexerů a do děličky | odbočky na GHz | 3× MC100EP11 (1 : 2) |
| chyba | odbočka detektoru C −26 dB | spodních 10 dB okna pod pásmem ±0,5 dB ADL5513 | −16 dB (267 Ω / 49,9 Ω), zakončení 59 Ω |
| nepřesnost | hystereze proudem, −6V_HYS | LMH7322 nastavuje hysterezi odporem RHYS–RHREF `[D]` | TMUX6112 přepíná odpory, −6 V zdroj odpadá |
| chybí | DAC pro práh C | MCP4728 má 4 kanály, VTADJ ho zabíral | VTADJ pevným děličem |
| chybí | linky expandéru | ~22 linek | druhý MCP23017 |
| zlepšení | citlivost 15 mV | nejmenší hystereze 11 mV | stupeň 3,5 mV (~7–8 mV š-š), filtr 97 kHz (~3–4 mV) |
| otevřené | LT5537 | PDF nedostupné | AD8307 navržen, čeká na PDF / rozhodnutí |

## Verze 5 (24. 11. 2026): audit verze 4 a zjednodušení

| Závažnost | Verze 4 | Proč je to špatně | Verze 5 |
|---|---|---|---|
| chyba | „1 MΩ ×1 i ÷10: ±50 V (DC + špička)“ | 330 pF odděluje DC, ale střídavý proud teče přes 330 pF a 33 Ω do diody BUF802: 100 mA trvale, přechodově víc `[D]`. Nad 30 MHz to je ≈ 9 V š-š v ×1. | specifikace opravena; ×1 až po změření, detektor hlídá úroveň |
| chybí | ochrana vstupu 50 Ω | +15 dBm bez útlumu, bistabilní relé drží stav i bez napájení | výchozí útlum, ×1 až po změření, detektor + ADS1115 ALERT |
| nepřesnost | „÷1 do 350 MHz“ | 350 MHz je mez LMK00804B, použitelný je strop pinu FPGA | „÷1 do 200 MHz“ (pracovní předpoklad) |
| dokumentace | U104 dvakrát (EP11 i OPA2277) | dvě součástky se stejným označením | U113, U213 OPA277U |
| zbytečné | TPS51200 a 12 párů do VTT | zakončení Y dá stejný uzel bez regulátoru | 8 párů, zakončení Y |
| zbytečné | 3× LMR33630 (jeden invertující), TPS7A4700, TPS7A33 | invertující zapojení omezuje vstup a je složitější | 2× LMR33630, 2× LM27762, TPS7A30 |
| zbytečné | BUF802 Iq 36–40 mA | vyšší proud jen snižuje zkreslení | R_Bias 35,7 kΩ, 21–24 mA |
| zbytečné | 2× TMUX6104, 3 odpory na kanál | dva odpory paralelně dají 4 stupně také | 1× TMUX6112, 2 odpory na kanál |
| ověřeno | „[?]“ diody, útlum 1 W, L a C zdrojů | neověřené součástky | BAT15-04W, YAT-20A+, LMR33630 podle tab. 9-2 |
| rozhraní | modul na J4 desky FPGA | uživatel chce připojení přímo k desce STM | J601 ↔ J4 „Board 2“ desky STM, vlastní I2C2 |

Oprava během auditu: nejdřív jsem tvrdil, že špička při připojení zdroje do 1 MΩ ×1 přetíží diodu BUF802. Datasheet ale říká,
že diody snesou přechodově mnohem víc než 100 mA; skutečná mez je trvalý střídavý proud.

## Verze 4 (23. 11. 2026): audit verze 3

| Závažnost | Verze 3 | Proč je to špatně | Verze 4 |
|---|---|---|---|
| chyba | BUF802 „v režimu CL“ bez sítě | režim CL potřebuje 330 pF do IN, 10 MΩ na In_Bias, síť α a β, CF, 2 kΩ a 100 pF do In_Aux (obr. 8-1) | zapojení podle obr. 8-1 |
| chyba | linka RST 5 cívek přes TBD62083A z 3,0 V | Ron 2,0–3,25 Ω: cívka dostane ≈ 2,2 V, relé potřebuje 2,25 V | cívky přes odpor v lince z vyššího napětí |
| chyba | EPT23 → LMK1C1102 | VOH EPT23 min. 2,4 V a s kmitočtem klesá; LMK1C1102 chce VIH 0,7·VDD | LMK00804B |
| past | komparátor budí dvě zátěže jednou linkou | odbočka odráží na 3 GHz | MC100EP11 1 : 2 |
| nepřesnost | hystereze 2 odpory k VEE | vnitřních 600 Ω: jen 3 použitelné stupně | multiplexer a odpory k −6 V |
| nepřesnost | práh bez filtru a kalibrace | MCP4728: ofset 20 mV, zisk ±1,25 %, reference ±2 %, INL ±13 LSB | filtr 1 ms, TP_TH, samokalibrace |
| chybí | volba sklonu | TDC časuje jen náběžné hrany | MC100EP57, pár prohozený |
| ověření | LT3045, LT3094, ADG1412 | web ADI blokuje stažení | obvody TI s ověřenými vývody |

## Verze 3 (22.–23. 11. 2026)

Zjednodušení řízení (méně expandérů) po otázce „na co je tam tolik MCP23017?“; relé, která se přepínají vždy spolu,
sdílí linku, bistabilní relé kanálu sdílí reset.

## Verze 2 (22. 11. 2026): audit verze 1, otázka „jsi si jistý?“

Čtyři chyby v místech, která verze 1 nekontrolovala: latch LE a LE̅ na stejném napětí (nedefinovaný stav), absolutní maximum
v nejhorším stavu (klamp na jedné straně a práh na druhé přes ±2 V), cívky 3 V na větvi 5 V, směr proudu do zdrojů klampů
(bočník záporný proud nedodá).

## Verze 1 (22. 11. 2026)

Obvody vybrané ze shrnutí vyhledávače: LMH6401 nejde budit jednostranně s prahem na IN−, pásmo cesty 50 Ω omezil odpor ochrany
a kapacita uzlu na ≈ 200 MHz, interval 45 ps ignoroval změřený strop FPGA.

## Kontrolní seznam pro další verze

- Každý pin včetně latch, VTT, klampů, nepoužitých vstupů a výchozích stavů po resetu.
- Nejhorší kombinace: práh × přebuzení × tolerance; absolutní maxima; trvalé i přechodové meze ochran zvlášť.
- Každé rozhraní VOH_min / VIH_max při nejvyšším kmitočtu; každý budič Ron × I proti nutnému napětí v horkém rohu.
- Aplikační zapojení opsat z obrázku datasheetu i s hodnotami, ne jen podle názvu režimu.
- Proudový rozpočet včetně zakončení; napětí a proud každé zátěže proti její větvi.
- Kam se deska připojuje a co rozhraní nabízí, ověřit v netlistu hostitelské desky a u uživatele.
- Položka `[?]` nesmí zůstat v zapojení, které se kreslí: ověřit, nebo nahradit ověřitelným obvodem.
