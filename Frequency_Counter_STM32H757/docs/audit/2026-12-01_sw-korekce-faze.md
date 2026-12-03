# SW korekce fázově závislé chyby TDC na STM – rozbor a návrh (2026-12-01)

Navazuje na STATUS #347 (bod 3 „pojistka = korekce součtů segmentů v STM z Fourierova modelu") a #369.
Bitstream ve flash `raw5@6` (FW 0x050D, BUILD 2026-10-24 13:58:50), hlídač koherence 100/10 MHz zapnutý (bez APP_OSC).
Měření: deník `docs/MERENI_A_KALIBRACE.md`, oddíl „2026-12-01 – SW korekce fáze“.

## Požadavek

Uživatel 2026-12-01: korekce musí fungovat **i na jiném HW** (jiný kus desky / čipu), a ne jen na této desce.

## Co ukázala měření (generátor Si5356 10 000 000,041 Hz na A i B, pravda z registrů MultiSynthu)

| | A | B |
|---|---|---|
| chyba okna surová (běh 1) | 78,6 ps | 62,3 ps |
| po odečtení složky 10 ns (čerstvá tabulka) | 22,3 ps | 14,8 ps |
| po odečtení obou složek (10 ns + 100 ns) | 11,8 ps | 6,5 ps |
| tabulka z běhu 1 po `tdc cal` (běh 2) | 24,3 ps (čerstvá 11,6) | 44,2 ps (čerstvá 6,6) |
| tabulka z běhu 1 po power-cyklu (běh 3) | 199 ps, surová 227 | 87 ps, surová 68 |
| tabulka ze 2 min téhož běhu | 22,4 / po power-cyklu 20,9 ps | 15,5 / 21,8 ps |

1. Většinu zisku dává **složka periodická v taktu 10 ns**. Její fázi STM zná z jemné části časové značky (T0 mod 16384).
   Složka vázaná na 100 ns (poloha vůči 10 MHz) skoro nepřidá a po zapnutí má neznámou polohu → **neopravovat**.
2. **Tvar je stálý uvnitř jedné kalibrace TDC** (celou hodinu, i za ohřevu po studeném startu), ale **mění se s každou
   kalibrací z ring oscilátoru**, po power-cyklu u kanálu A až 3,2× (souhlasí se známým nálezem #347: RO kalibrace A se neopakuje).
3. **Na tabulku stačí 1–2 min** měření z generátoru.
4. Tvar je specifický pro bitstream (proti F0a korelace 0,65–0,73) a nutně i pro kus křemíku.

## Důsledek: pevná tabulka ve firmwaru NE, samokalibrace z generátoru ANO

Pravdu dává **Si5356 na desce FPGA**: generátor i takt FPGA 100 MHz jsou z téhož VCO, takže skutečný kmitočet je přesně
dán registry MultiSynthu (nezávisí na OCXO, okolí ani na jiném přístroji). To platí na každé desce tohoto typu.

**Postup samokalibrace (na každém kusu, automaticky):**
1. Po každé kalibraci TDC (start, `tdc cal`, teplotní rekalibrace) přepnout vstupy na generátor
   (dnes kabel CLK_2 → A, CLK_4 → B; na nové vstupní desce relé **K_CAL**, STATUS #347).
2. Generátor 10 000 000,041 Hz (posun fáze 1 025 ps za okno, perioda 10 ns projde za 2,4 s) — přesné registry
   P1 27647, P2 213052243, P3 213076844, R 1.
3. ~2 min záznamů segmentů, proložit E(φ) = Σ_k≤13 (a_k cos + b_k sin)(2πkφ / 10 ns) pro každý kanál zvlášť.
4. Uložit 2 × 26 koeficientů s **identitou bitstreamu (BUILD) a pořadím kalibrace TDC**; korekce platí jen při shodě.

## Kam korekci dát

### Zamítnuto: složit do tabulky TDC (LUT kód → čas)

FPGA počítá čas značky `ts = tick·16384 − V[kód]` (`v3_core.v:1387`). STM zapisuje jen dolních 14 bitů (`neg`),
horní část `amt` si FPGA **odvozuje samo** (`lw_amt = lw_r + (lw_neg != 0)`, `v3_core.v:1441`). Korigovaný čas proto
nesmí přejít přes hranici periody taktu — u kódů blízko hrany (amplituda korekce až ±0,7 ns, tj. ~5–15 % kódů) by se
musel ořezat. Bez změny FPGA to nejde.

### Navrženo: korekce těžiště segmentu v STM (`fpga_v3.c`, místo vkládání `pT` do LSQ)

Do regrese okna vstupuje těžiště segmentu `T = ST/n` proti `X = SX/n`. Značky segmentu mají fáze
φ_j = φ0 + j·δ, kde φ0 = T0 mod 16384 (jemný čas první značky, už po LUT) a δ = krok fáze mezi značkami
(rozestup značek m = 2(X̄ − X0)/(n − 1) hran × perioda, mod 10 ns). Oprava těžiště = střední hodnota E přes značky:

    ΔT = (1/n) Σ_j E(φ0 + j·δ) = Σ_k Re[c_k e^{iθ0} (1 − e^{i n α_k}) / (n (1 − e^{i α_k}))],  α_k = 2πkδ / P

(geometrická řada, 13 harmonických, žádná smyčka přes značky).
- **Koherentní signál (10 / 5 / 1 MHz, GPSDO):** δ ≈ 0 → všechny značky mají stejnou fázi → plná oprava. To je přesně
  případ, kdy chyba vadí (u koherentního signálu se v segmentu nezprůměruje).
- **Nekoherentní signál:** δ velké → průměr E přes mnoho fází → oprava sama klesne k ~0 (správně, chyba se zprůměrovala).
- FPGA ani protokol se nemění, žádné ořezávání.

## Otevřené (rozhoduje o nasazení)

- ⬜ **Závisí tvar na kmitočtu signálu?** Test 1 MHz (`1000000.004`) a 25 MHz (`25000000.102`), táž kalibrace TDC —
  probíhá 2026-12-01 večer. Pokud ano, tabulka z 10 MHz neplatí pro jiné koherentní kmitočty.
- ⬜ **Je kalibrace z pinu (`tdc cal pin gen`) opakovatelná?** Pokud ano, dává menší a stálejší zbytek než RO a samokalibrace
  by se mohla dělat jen po zapnutí.
- ⬜ Absolutní fáze: fit offline používá fázi od čísla okna (libovolný počátek). Ve firmwaru se fituje proti T0 mod 16384,
  tedy přímo v souřadnici, ve které se korekce aplikuje.

## Stav po implementaci (2026-12-01 večer)

- **Existující mechanismus:** samokalibrace podle fáze taktu z generátoru už byla v kódu (`fpga lin`, v0.45.7, STATUS #366),
  ale jen pro jednotlivé události (interval A→B). Nebylo třeba ji vymýšlet znovu.
- **v0.45.39 (`c39da2a`):** tatáž tabulka i na cestu kmitočtu (`fpga_v3_segc_corr` v `fpga_v3_grp_feed`, těžiště segmentu); korekce
  (události i segmenty) platí jen při kalibraci TDC, se kterou se tabulka měřila. Na desce 10 MHz: σ okna A 72,6 → 31,1 ps, B 57,8 → 26,7 ps.
- **v0.45.40 (`e1b2ec0`):** tabulka z těžišť segmentů (`fpga_v3_lin_add_seg`) místo z událostí – na desce v0.45.39 omezoval šum tabulky
  z událostí (~17 ps/díl za 2 min).
- **Odpověď na otevřené body:** tvar velké složky (chyba kalibrace TDC) na kmitočtu nezávisí (1 / 10 / 25 MHz, korelace ≥ 0,99);
  zbytková složka desítek ps ano. Kalibrace z pinu opakovatelná NENÍ → samokalibrace po každé kalibraci TDC zůstává nutná.
- **Na jiném HW:** postup je stejný na každém kusu (`fpga lin cal` s generátorem Si5356 na desce), tabulka se nikam nepřenáší.
  Automaticky (bez kabelu) až s relé K_CAL na nové vstupní desce; do té doby kabel CLK_2 → A, CLK_4 → B.

- **v0.45.41 (`786957c`, oprava v0.45.39/40):** faze znacek segmentu z indexu hrany (perioda ST/SX mod takt) misto casu teziste --
  cast znacek chybi (maska CS). Na desce B: sigma okna 63,8 -> 26,7 ps, tvar podle faze 4,4x mensi. Sber `fpga lin cal` aspon 300 s.
- **HW, sber 300 s, oba kanaly (v0.45.41):** sigma okna A 57,8 -> 22,2 ps, B 93,4 -> 20,8 ps; tvar podle faze 10-13x mensi
  (A 8,2, B 8,9 ps rms). Zbytek ~21 ps = chyba mimo fazovy model (dalsi krok: 25 MHz / presluch A-B #367).

## 2026-12-02: tabulka závisí na vzájemné fázi A a B (přeslech)

- 4 h s korekcí: tvar chyby se časem ani teplotou nemění, ale tabulka změřená s A i B na generátoru platí jen pro **odstup výstupů A → B**,
  při kterém vznikla. Přeprogramování Si5356 odstup mění náhodně a tabulka se změní o 22–64 ps rms (MERENI 2026-12-02).
- **Tabulka po kanálech** (druhý výstup vypnutý) je opakovatelná na 4–5 ps i přes přeprogramování → **správný postup samokalibrace**
  (i na jiném HW): `gen 4 off` + `fpga lin cal 300 keep` (platí A), `gen 4 on`, `gen 2 off` + `fpga lin cal 300 keep` (platí B), `gen 2 on`.
  ⬜ Zabudovat do `fpga lin cal` (dnes ručně) – kanál, který nemá signál, se odmítne a ponechá si předchozí tabulku.
- **Přeslech A ↔ B (30–50 ps rms podle odstupu) SW tabulkou jedné proměnné opravit nejde**; souvisí s #367 a #382 (vypnutí nepoužitého kanálu).
  Při různých kmitočtech na A a B se zprůměruje do šumu, při stejném zůstává soustavný.
- **v0.45.42 (`678eb3e`):** `fpga lin cal [s]` sbírá po kanálech (2 × s, druhý výstup vypnutý), `spolu` = původní A+B naráz.
  HW 2026-12-02: σ okna A 170,5 → 44,5 / 25,2 ps, B 80,1 → 31,1 / 31,1 ps při dvou různých odstupech A–B – postup pro jiný HW je
  tedy `fpga lin cal` (kabely CLK_2 → A, CLK_4 → B, ≥ 300 s na kanál) po každé kalibraci TDC a `fpga lin on`.

  3 × 1 h (08:25–11:27, korekce zap, každou hodinu přeprogramovaný generátor = nový odstup A–B, TDC bez rekalibrace, 0 děr,
  `noc_logs/ab_20261202_v42_h1..h3`):

  | hodina | odstup A → B | σ okna A | σ okna B |
  |---|---|---|---|
  | 1 | 18,0 ns | 63,8 ps | 40,0 ps |
  | 2 | 58,2 ns | 43,0 ps | 31,1 ps |
  | 3 | 18,1 ns | 63,8 ps | 37,1 ps |

  Tabulky po kanálech drží hodinu po hodině (bez korekce A 170,5 / B 80,1 ps). Stejný odstup (h1, h3) dal A na desetinu ps
  stejně → zbytek je deterministický přeslech A–B podle odstupu (#367), ne drift tabulky.

  Podlaha bez přeslechu a mapa přeslechu podle odstupu (2026-12-02 11:28–15:03, v0.45.42, korekce zap, TDC cal #2 bez rekalibrace,
  `noc_logs/ab_20261202_v42_soloA`, `soloB2`, `map1..map6`):

  - **Jen jeden kanál** (druhý výstup generátoru vypnutý, 30 min): σ okna **A 19,3 ps**, **B 13,3 ps** = podlaha korekce bez přeslechu.
    Pozor: při jednokanálovém běhu musí být `SENS:FREQ:CHAN` na měřeném kanálu, jinak `ab_night.py` nezapíše nic (první pokus
    `soloB` prázdný).
  - **Mapa** (6 × 20 min, pokaždé přeprogramovaný generátor) + předchozí běhy:

    | odstup A → B | σ okna A | σ okna B | běhy |
    |---|---|---|---|
    | 18 ns | 60,8 / 63,8 / 63,8 ps | 38,5 / 40,0 / 37,1 ps | map3, h1, h3 |
    | 38 ns | 31,1 / 29,7 ps | 93,4 / 89,0 ps | map4, map5 |
    | 58 ns | 46,0 / 43,0 / 44,5 ps | 31,1 / 31,1 / 31,1 ps | map2, h2, 15 min |
    | 78 ns | 35,6 / 34,1 ps | 86,0 / 84,5 ps | map1, map6 |
    | 98 ns | 25,2 ps | 31,1 ps | 15 min |
    | jen jeden kanál | 19,3 ps | 13,3 ps | soloA, soloB2 |

  Odstup po přeprogramování padá jen na mřížku po 20 ns (18/38/58/78/98) a **stejný odstup dává stejný zbytek** (do ~3 ps) →
  přeslech je deterministický, mapa je úplná. A a B se chovají opačně: A nejhůř při 18 ns, B nejhůř při 38 a 78 ns (≈ 3× nad
  podlahou). Korekce sama (tabulky po kanálech) drží podlahu 13–19 ps; vše nad ní je přeslech A–B (#367), který tabulka fáze
  odstranit neumí – závisí na vzájemné poloze hran, ne na fázi vůči taktu. Pro ostrý provoz (jeden signál) platí podlaha.

  **Noční mapa přeslechu podle odstupu A–B (2026-12-02 18:02 → 12-03 04:10, v0.45.42, korekce zap, TDC cal #2 bez rekalibrace,
  `noc_logs/ab_20261202_v43_noc/h1..h10`, skripty a výsledek `docs/audit/data/2026-12-03_presluch_noc/`):**
  A = 10 000 000,041 Hz, B = 10 000 000,042 Hz → odstup A→B se posouvá −0,1 ns/s, celá perioda 100 ns za 1000 s, 10 × 1 h,
  před každou hodinou dvě kotvy `fpga ab`. Kotvy sedí na přímku −0,099998 ns/s, rezidua rms 0,23 ns (max 0,40 ns).
  143 866 oken, 0 děr, teplotní rekalibrace TDC 0×, tabulky platné do konce.

  - **σ okna podle odstupu (MAD, koše 0,5 ns, ~720 oken/koš):** A 15–82 ps, B 15–103 ps. Hrby A u ~16–28 a ~60–76 ns,
    B u ~28–38 a ~76–92 ns – souhlasí s dřívější mřížkou po 20 ns (A nejhůř 18 ns, B 38/78 ns). Celkem σ okna A 75,7 / B 73,3 ps.
  - **Opakovatelnost:** křivka z hodin 1–5 proti hodinám 6–10 – korelace A 0,951 / B 0,970, rms rozdíl 5,9 / 5,5 ps.
  - **Hladká NENÍ:** skok mezi sousedními koši 0,5 ns rms 17,6 (A) / 16,9 (B) ps, max 56 ps, šum odhadu jen ~2,5–2,8 ps →
    struktura jemnější než 0,5 ns, která se opakuje.
  - **Tabulka jen podle odstupu chybu NESNÍŽÍ** (z lichých hodin na sudé, koše 0,5 ns): A 75,7 → 75,2, B 73,3 → 72,7 ps.
    Chyba okna je rozdíl chyb krajních hran a odstup se za okno změní jen o 25 ps – závislost na samotném odstupu se v okně vyruší.
  - **Chyba je ale téměř celá DETERMINISTICKÁ:** autokorelace chyby okna má vrchol +0,46 při posunu 10 oken a +0,50 při 19
    (fáze hrany vůči taktu 10 ns se posouvá o 1,025 ns na okno → perioda 9,76 okna). Celý stav (fáze A, fáze B vůči taktu,
    odstup) se tu opakuje přesně po 4000 oknech (1000 s). Tabulka podle `seq mod 4000` z lichých hodin na sudé:
    **A 75,7 → 8,4 ps, B 73,3 → 8,1 ps**; kontrola `seq mod 3999` / `4001`: 77,1 / 75,0 ps (nic). Náhodná část chyby okna
    je tedy jen **~8 ps** – méně než „podlaha" jednoho kanálu 13–19 ps, takže i ta je z velké části opakovatelná chyba.
  - ⚠️ Past při rozboru: tabulka (odstup × fáze vůči taktu) dala A 16,5 / B 16,9 ps i při kroku fáze 0,9/1,0/1,3 ns.
    Všechny tyto kroky jsou násobky 0,025 ns (posun odstupu za okno), takže buňka = pozice v cyklu 4000 oken a „2D tabulka"
    jen přeindexovala tentýž cyklus; skutečná kontrola (krok 1,0123 / 1,0377 ns) nedala nic. V tomto pokusu jsou odstup
    a fáze vůči taktu **svázané** (jedna čára v rovině), takže 2D tabulku z něj postavit nejde.

  **Verdikt k bodu 1 (#403):** odečet přeslechu v SW **podle odstupu (jedna proměnná) nefunguje** – křivka je opakovatelná,
  ale chyba okna závisí na vzájemné poloze hran A, B a taktu v měřítku < 0,5 ns, ne na odstupu samotném. Protože je
  opakovatelná do ~8 ps, oprava by musela být **na každé hraně** jako tabulka dvou proměnných (fáze hrany vůči taktu ×
  odstup od hrany druhého kanálu, krok ≤ 0,25 ns, tj. ~40 × 400 buněk na kanál) a k jejímu změření je potřeba pokus,
  kde se obě fáze pohybují nezávisle (A a B nesoudělně vůči taktu i vůči sobě). Pro jednokanálový provoz platí dál
  podlaha korekce 13–19 ps; i ta je podle tohoto měření z většiny opakovatelná.
