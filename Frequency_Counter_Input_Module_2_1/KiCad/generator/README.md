# Generátor schématu vstupního modulu v10

> **ZAMČENO od 4. 12. 2026.** Schéma se od té doby upravuje ručně v KiCadu (hodnoty a pole MPN/LCSC, trimry, C801 elektrolyt, TBD62083AFWG, přeuspořádaný kanál A …). Generátor je se schématem mimo synchron a `build.py` by všechny ruční úpravy přepsal, proto se po spuštění zastaví. Platná je uložená verze `.kicad_sch`; generátor slouží jen jako historie návrhu. Odemknout jen vědomě (`GENERATOR_ODEMKNOUT=ano`) a výsledek porovnat s gitem.

Schéma v `../FPGA_Counter_Input_Module_2_1/` vyrábí tenhle generátor. Ruční úpravy
v KiCadu se při dalším spuštění přepíšou, takže každou změnu zapojení dělej tady.

## Spuštění

```
set PYTHONUTF8=1
python build.py ../FPGA_Counter_Input_Module_2_1 110
```

Skript zapíše listy, knihovnu `vstup.kicad_sym`, vlastní pouzdra z `fp/` do `vstup.pretty` (od 29. 11.: TDFN-6 1,5 × 1,2 mm pro MADL-011021) a tabulky `sym-lib-table`, `fp-lib-table`, odsune kolidující
pole symbolů a zkontroluje kresbu (štábní kulturu), spustí ERC, exportuje netlist
a porovná ho s očekávaným zapojením. Druhý argument (DPI) navíc vyrobí PNG stránek
do `out/`. Výsledek musí být:

```
stabni kultura: {'error': 0, 'warning': 0, ...}
ERC messages: 0  Errors 0  Warnings 0
porovnani: 0 rozdilu
```

Kontrola kresby a posun polí jsou nástroje `checks_schstyle` a `sch_fieldfix` ze znalostní
báze `KiCAD_AI_check` (kapitola 6.27 a 10.17 báze). Cesta k ní je v proměnné `KBTOOLS`
(výchozí `G:\My Drive\JNJ-HAZ\11_Kicad_lib_PLUS_AI\KiCAD_AI_check`); potřebují PyMuPDF
(`pip install pymupdf`). Bez nich se krok přeskočí a zbytek sestavení proběhne.
Nálezy jsou v `out/styl.json`, stránky s očíslovanými nálezy v `out/styl/`.
Posun polí mění jen polohy textů, zapojení ne. Pole, které se nevejde, skript vypíše:
to je chyba rozvržení a opravuje se rozestupy v `s_*.py`, ne ručním posunem.

Projekt nesmí být během generování otevřený v KiCadu. Jinak ho zavři **bez uložení**
a otevři znovu, protože uložení by přepsalo nové soubory starým obsahem z paměti.

## Zásady kreslení (revize 28. 11. 2026)

- Signál zleva doprava po jedné lince; pomocné obvody (napájení, blokování, nastavení, detektory)
  ve vlastních blocích pod ní nebo nad ní, s nadpisem.
- Rozestupy na mřížce 2,54 mm tak, aby blok polí (reference + hodnota) měl místo; pole svislé
  součástky vpravo (`RIGHT`) nebo vlevo (`LEFT`), vodorovné nad (`ABOVE`) nebo pod (`BELOW`).
- Kontakty relé u funkce, kterou spínají; cívky pohromadě. Vývody kontaktu v symbolu OK2HAZ:
  rot 90 → P vpravo, O vlevo nahoře, S vlevo dole; rot 270 + mirror x → P vlevo, O vpravo nahoře.
- **Jména hladin:** znaménko + napětí zápisem RKM + `_účel` (`+5V3`, `+3V3_ECL`, `+3V57_CO`, `-5V_A`); tabulka v `ZAPOJENI.md`, list 8.
- **Napájení:** u součástky jen napájecí symbol (kladné nahoru, zem a záporné dolů); u zdroje napájecí symbol + hierarchické návěští (`passive`),
  na kořeni vývod listu zakončený napájecím symbolem. Blokování ±V jako sloupec +V / C / zem odbočkou / C / −V.
- **Soubor podle kanálu:** list použitý pro více kanálů se negeneruje jako jedna instance, ale jako samostatné soubory (`vstup_a/b`, `komparator_a/b`,
  `vstup_c/d`) z jedné funkce `build(ch)`. Důvod: napájecí symbol ani globální návěští nejde měnit podle instance. Názvy sítí a referencí se do
  `{ch}`, `{n}`, `{k}`, `{host}`, `{X}` doplňují kontextem `Doc.ctx` (`Doc.fmt`).
- **Návěští:** v listech bez opakování globální (`Doc.G`, tvar vlajky s ohrádkou, jména jedinečná v celém návrhu: `CLH_A`, `TH_C`, `SDA2` ...),
  lokální jen tam, kde se jméno vyskytuje jednou (název sítě). Mezi listy hierarchické (`Doc.H`).
- **Vývody listů:** spojené vývody se jmenují stejně na obou stranách (`OE_OUT`, `HYS_A1`, `DET_A`, `CMP_A`, `K106_D` ...); mapování `s_root.py` je identické.
- Žádná čtyřcestná spojka: sběrnici rozdělit na dvě T-spojky posunuté o 2,54 mm.
- V kořeni signály jen na levé a pravé straně listů a vývody ve výšce svých protějšků; kořen je A3.
- Nic do rohového razítka (A4: x ≥ 175 mm, y ≥ 164 mm). `Doc.dy` posune svisle všechno následně kreslené (pozor na vodiče od pevných pinů).

## Struktura (styl desek STM a FPGA)

| list | soubor | obsah |
|---|---|---|
| kořen (A3) | `FPGA_Counter_Input_Module_2_1.kicad_sch` | bloky propojené dráty mezi piny listů, napájecí symboly u vývodů Napájení |
| Vstup A, Vstup B | `vstup_a.kicad_sch`, `vstup_b.kicad_sch` | BNC, relé, AC/DC, 50 Ω, ÷10, BUF802 + OPA140, filtr 97 kHz, detektor AD8307, globální CLH/CLL/CAL |
| Vstup C, Vstup D | `vstup_c.kicad_sch`, `vstup_d.kicad_sch` | SMA 50 Ω, klamp, AD8317, komparátor (druhá polovina U103 resp. U203), ÷16 (SY89874U, od 29. 11.; plošky shodné se SY89871U), prahový zesilovač; C → A, D → B |
| Komparátor A, B | `komparator_a.kicad_sch`, `komparator_b.kicad_sch` | LMH7322, práh (OPA277), hystereze (TMUX6112 S1–S4), relé K107 / K207, LMK00804B |
| Kalibrace | `kalibrace.kicad_sch` | J105, π 6 dB, dělič 3× 16R5, globální CAL_A, CAL_B |
| Řízení (A3) | `rizeni.kicad_sch` | J601, I2C2, MCP23017 ×2, budiče relé, MCP4728, ADS1115, TMP117, 24LC256 |
| Napájení | `napajeni.kicad_sch` | VBUS → +5V3, +3V3 (LMR33630B), ±5V_A/B (LM27762), +3V57_CO, větve +3V3, +2V5 |

Reference: kanál A = 1xx, B = 2xx, C = 3xx, D = 4xx (kontext `n` v `s_vstup.py`, `s_komp.py`, `s_vstupc.py`); komparátor vstupu C je U103B, vstupu D U203B (`k`).

## Soubory

- `kdraw.py`: kreslení s ručním umístěním, rotace a zrcadlení, vícejednotkové
  symboly, automatické dělení vodičů a spoje, hierarchická a globální návěští, kontext
  instance (`Doc.ctx`), vlastní symboly (`vstup:`).
- `s_*.py`: jednotlivé listy; `nets={pin: síť}` u každé součástky je zamýšlené
  zapojení, se kterým `build.py` porovnává netlist z KiCadu.
- `s_root.py`: kořen, rozmístění bloků a mapování pinů listů na sítě kořene.
- `kgen.py`: čtení knihovních symbolů KiCadu 10.
- `pingeo.py`: výpis geometrie vývodů (`python pingeo.py Knihovna:Symbol`).
- `prvni_verze/`: první generátor (mřížkové rozmístění, propojení jen návěštími),
  nahrazený 27. 11. 2026. Jeho výstup je v záloze projektu
  `FPGA_Counter_Input_Module_2_1-backups/prvni_verze_2026-11-27_1808/`.

## Pozor: generátor je od 29. 11. 2026 jen historický (5. 12. 2026)

Schéma se upravuje v KiCadu, platný je uložený `.kicad_sch`. `s_vstup.py` (ř. 132) kreslí C{n}85 (CF 56 pF) na síť `BUF`
(paralelně k R{n}85), což je chyba proti DS BUF802 obr. 8-1 — ve schématu je od 5. 12. CF z výstupu OPA140 na jeho „−“
(vlajky `OPA_OUT_A`/`OPA_OUT_B`, viz `SIMULACE_2026-12-05.md` oddíl 7). Generátor nespouštět.
