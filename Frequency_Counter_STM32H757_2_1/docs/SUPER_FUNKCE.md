# Nové funkce 2026-12-24 (STATUS #460–#467)

Stav všech: **v desce od v1.5.30, statistika a opravy razítek od v1.5.31, ⬜ po power-cyklu neověřeno** (#466 a #467 jsou skripty
na PC, do desky se nenahrávají).
Zadání a rozbor: `NAVRH_SUPER_FUNKCE_2026-12-24.md`. IPC v40 (flashovat obě jádra).

## Přehled ovládání

| # | Funkce | Displej | Konzole | Web | Kód | Test |
|---|---|---|---|---|---|---|
| 460 | Měření pod vlastní podlahou | ALLAN, tlačítko VŠE→OKNO→RAW→A×B | `xcov [on\|off\|reset\|view]` | STABILITA, `/api/xcov` | `xcov.h` | `t_xcov.c` |
| 464 | Strážce GPS | okno GPS (řádek FIX), pilulka SYS | `guard [on\|off\|relearn]` | GPS, `/api/guard` | `gnss_guard.h` | `t_gnss_guard.c` |
| 465 | Razítka v UTC | – | `fpga ev on`, `fpga ev utc [n]` | – | `fpga_freq.c` | na desce proti hodinám PC |
| 463 | Samoučící holdover | – | `holdover [reset]` | GPS, `/api/holdover` | `holdover_learn.h` | `t_holdover.c` |
| 462 | Kalibrační list | – | – | MĚŘENÍ | `web/index.html` | `cert_test.js` |
| 461 | Analyzátor modulace | – | `mod [a\|b] [segmentů na bod]` | STABILITA, `/api/mod` | `mod_an.h` | `t_mod_an.c`, `mod_test.js` |
| 466 | Porovnání hodin | – | – | – | `tools/clock_compare.py` | `selftest` |
| 467 | Ionosférický monitor | – | – | – | `tools/doppler_wav.py` | `--selftest` |

## Měření pod vlastní podlahou (#460)
Tentýž signál přes rozbočovač do A i B; křížová kovariance zprůměruje šum TDC. `A×B` se znakem „<“ je jen horní mez.
Sběr se nuluje uživatelským RESET statistik a `xcov reset`; flash nebo restart ho ukončí (výchozí vypnuto).
Nepomůže proti tomu, co mají kanály společné (OCXO, Si5356, přeslech). Kanál B s předděličkou 1 viz #469.

## Strážce GPS (#464)
Znaky: 1PPS utíká proti OCXO (> 3 ns/s přes 60 s, jen po zamčení), skok > 300 ns, poloha dál než 50 m (300 m) od
reference, pokles C/N0 o 8 dB, všechny družice stejně silné, indikátor rušení modulu (≥ 100 z 255).
PODEZŘENÍ = zápis a amber; NEDŮVĚRA = smyčka drží kód (HOLD, důvod „stráž GPS“), 3 pípnutí, záznam `STRAZ`.
Mez: podvržení pomalejší než 3·10⁻⁹ nebo běžící už před startem nepozná. Prahy neověřeny skutečným rušením.
Referenční poloha: zaměření (survey), jinak průměr prvních 10 min; po přemístění antény `guard relearn`.

## Razítka v UTC (#465)
`fpga ev utc` potřebuje tři po sobě shodná přiřazení pulzu 1PPS k sekundě z NMEA. Oprava sawtooth podle TIM-TP.
Ověřeno jen to, že nejde o posun o sekundu (desítky ms proti PC). Koax kompenzuje GPS modul;
zpoždění antény, cesty 1PPS a vstupů se zadává v okně RAZÍTKA UTC (dnes nuly, nezměřeno, #472).

## Samoučící holdover (#463)
Hodinové průměry kódu DAC a teploty OCXO ze stavu LOCK (≥ 3000 s z hodiny), nejvýš 320 h, ve W25Q. Model
stárnutí + teplota se použije jen když má ≥ 24 zpětných zkoušek na 4 h a chybu ≤ 0,8× proti držení kódu.
**Potřebuje ≥ 48 hodin v LOCK.** Po vypnutí napájení začíná nový úsek. Na skutečném výpadku neověřeno.

## Kalibrační list (#462)
Sbírá každé měření přímo ve stránce (stránka musí zůstat otevřená). Výhrady se vypíšou nahoře (smyčka není LOCK,
náběh, selftest, mezery, změna nastavení). Jde o vlastní měření s návazností přes GPS, **ne o akreditovanou kalibraci**.

## Analyzátor modulace (#461)

| Co lze měřit | Jak | Parametry a omezení |
|---|---|---|
| Pomalá FM (sinus, trojúhelník) | zdvih, výrazná složka spektra, průběh | 25 ms: −3 dB ~13 Hz, bez přeložení do 20 Hz; útlum `sinc²(f·25 ms)`; nad 20 Hz se přeloží |
| Skokové klíčování, přeskoky | průběh, rozdělení | setrvání aspoň ~100 ms, jinak průměr skoky slije |
| Ustálení po přeladění | největší skok, ustálení na 2 % | krok 25 ms; skok musí být > 8× šum a ustálit se v okně |
| Drift, náběh, pomalé rozmítání | okno 60 s / 4 min | krok 100 / 400 ms; útlum navíc `sinc(f·krok)` |
| Pomalá PM | jako změna kmitočtu (derivace fáze) | fázový zdvih se nevyčísluje |
| AM | **nelze** | čítač měří jen hrany; AM může jen rušit spouštění |
| Rychlá FM (řeč, data v kHz) | **nelze** | chtělo by kratší segment ve FPGA |

Okna: 600 bodů; při 25 ms = 15 s / 60 s / 4 min, při 10 ms = 6 / 24 / 96 s. Segment 10 ms: konzole `mod seg 10`
(zpět `mod seg 25`, po restartu 25; z webu nejde, zápisy z webu chtějí oprávnění). Změřeno: šum bodu 0,7–1,1 mHz
(25 ms) a 1,4–1,9 mHz (10 ms) u 10 MHz, tj. 1–2·10⁻¹⁰ nosné; s 10 ms je −3 dB asi 32 Hz a bez přeložení do 50 Hz.
Nosná zhruba od 1 kHz. Bere se jen nejnovější souvislý úsek. Hradlo přístroje na analyzátor nemá vliv.
Amplituda výrazné složky se opravuje na průměrování (`1/(sinc(f·krok)·sinc(f·segment))`), zdvih a průběh ne.

**Velký zdvih (např. 50 kHz):** velikost zdvihu nevadí, omezuje jen rychlost modulace. Skok 10,00 → 10,05 MHz se na
desce zobrazil správně. Modulace 1 kHz se zdvihem 50 kHz se ale v průměru přes 10 ms vyruší a vidět nebude (#470).
Ověřeno synteticky (FM 2 Hz, skok) a na desce klidným signálem a přeladěním generátoru; **skutečný FM zdroj zkoušen nebyl.**

**Špičkový zdvih rychlé FM** (i 50 kHz při 1 kHz): na PC `tools/fm_raw.py` nad `fpga raw`, viz `FM_AM_HLAS_NAVRH.md`; v přístroji nenasazeno.

## Porovnání hodin (#466)
```
python tools/clock_compare.py record --host <IP přístroje> --out a.csv     (na každý přístroj, souběžně)
python tools/clock_compare.py compare a.csv b.csv
```
Porovná jen společné sekundy, kdy jsou oba v LOCK; po návratu do LOCK se fáze kotví znovu (nový úsek). Polohu neukládá.
Se dvěma skutečnými přístroji nezkoušeno; přenos přes MQTT a karta na webu zatím nejsou.

## Ionosférický monitor (#467)
`python tools/doppler_wav.py nahravka.wav --csv out.csv` — kmitočet tónu z SSB přijímače po 10 s oknech.
Bez reference z GPSDO jsou to jen relativní změny. S nahrávkou z přijímače nezkoušeno; HW se nenavrhoval.

## Metrologické výhrady (platí, dokud se nevyřeší)

1. **Statistika stability** (#471): zobrazený kmitočet je proložení přes hradlo (Ω). **ADEV a HDEV** se počítají
   z dvoubodových čtení bez mrtvé doby (Π), **MDEV a TDEV** z průměrné fáze oken. Signál **soudělný s referencí**
   (např. z vlastního generátoru) nemá rozptýlené fáze hran, ADEV z Π pak vychází pod rozlišením nebo nulová a nic
   neříká. Křivka A×B a σ v okně MĚŘENÍ jdou z času zobrazeného odhadu. Kalibrační list má rozpočet podle GUM;
   akreditovaná kalibrace to není.
2. **Razítka UTC** (#472): koax k anténě kompenzuje GPS modul. Zpoždění antény a cesty 1PPS a obou vstupů se zadává
   ručně v okně NASTAVENÍ GPS → RAZÍTKA UTC (čas = razítko + anténa − vstup). Dokud nejsou změřené, razítka nejsou
   kalibrovaná.
3. **Kalibrační list** není akreditovaná kalibrace; nejistota reference je vlastní odhad přístroje, složka typu A je z ADEV
   při nejdelším τ s aspoň 10 bloky a dál extrapolovaná podle typu šumu; k je ze Studentova rozdělení (95,45 %).
   Začátek měření je z hodin PC, `tau0` z hradla.
4. **Analyzátor modulace:** zdvih a průběh jsou tlumené průměrováním; opravena je jen amplituda výrazné složky.
5. **Holdover a porovnání hodin** vycházejí z dat smyčky a z řešení GNSS, ne z nezávislé reference.
