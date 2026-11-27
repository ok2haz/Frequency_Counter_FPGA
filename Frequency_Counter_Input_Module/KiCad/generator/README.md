# Generátor schématu vstupního modulu v10

Schéma v `../FPGA_Counter_Input_Module_2_1/` vyrábí tenhle generátor. Ruční úpravy
v KiCadu se při dalším spuštění přepíšou, takže každou změnu zapojení dělej tady.

## Spuštění

```
python build.py ../FPGA_Counter_Input_Module_2_1 110
```

Skript zapíše listy, knihovnu `vstup.kicad_sym` a `sym-lib-table`, spustí ERC,
exportuje netlist a porovná ho s očekávaným zapojením. Druhý argument (DPI) navíc
vyrobí `out/sch.pdf` a PNG stránek. Výsledek musí být:

```
ERC messages: 0  Errors 0  Warnings 0
porovnani: 0 rozdilu
```

Projekt nesmí být během generování otevřený v KiCadu. Jinak ho zavři **bez uložení**
a otevři znovu, protože uložení by přepsalo nové soubory starým obsahem z paměti.

## Struktura (styl desek STM a FPGA)

| list | soubor | obsah |
|---|---|---|
| kořen | `FPGA_Counter_Input_Module_2_1.kicad_sch` | bloky propojené dráty mezi piny listů, žádná návěští |
| Vstup A, Vstup B | `vstup.kicad_sch` (1 list, 2 instance) | BNC, relé, AC/DC, 50 Ω, ÷10, BUF802 + OPA140, filtr 97 kHz, detektor LT5537 |
| Vstup C | `vstup_c.kicad_sch` | SMA 50 Ω, klamp, detektor AD8317, komparátor C (U203 část B), ÷4 ÷4 (MC100EP33), práh C, kalibrační signál J105 → CAL_A/B |
| Komparátor A, B | `komparator.kicad_sch` (1 list, 2 instance) | LMH7322, práh (OPA277), hystereze (TMUX6112), relé K_07, LMK00804B |
| Řízení | `rizeni.kicad_sch` | J601, I2C2, MCP23017 ×2, budiče relé, MCP4728, ADS1115, TMP117, 24LC256 |
| Napájení | `napajeni.kicad_sch` | VBUS → +5V4, +3V3 (LMR33630B), ±5V_A/B (LM27762), +3V57_CO, větve +3V3, +2V5 |

Instance listů nesou vlastní reference: kanál A = 1xx, kanál B = 2xx (v `s_root.py`
kontext `n`, `ch`, `d`, `u`, `v`, `w`).

## Soubory

- `kdraw.py`: kreslení s ručním umístěním, rotace a zrcadlení, vícejednotkové
  symboly, automatické dělení vodičů a spoje, hierarchická návěští, listy s více
  instancemi, vlastní symboly (`vstup:`).
- `s_*.py`: jednotlivé listy; `nets={pin: síť}` u každé součástky je zamýšlené
  zapojení, se kterým `build.py` porovnává netlist z KiCadu.
- `s_root.py`: kořen, rozmístění bloků a mapování pinů listů na sítě kořene.
- `kgen.py`: čtení knihovních symbolů KiCadu 10.
- `pingeo.py`: výpis geometrie vývodů (`python pingeo.py Knihovna:Symbol`).
- `prvni_verze/`: první generátor (mřížkové rozmístění, propojení jen návěštími),
  nahrazený 27. 11. 2026. Jeho výstup je v záloze projektu
  `FPGA_Counter_Input_Module_2_1-backups/prvni_verze_2026-11-27_1808/`.
