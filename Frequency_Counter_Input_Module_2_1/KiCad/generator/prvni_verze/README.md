# Generator schematu vstupniho modulu (KiCad 10)

`python vstup_sch.py <adresar projektu>` prepise `FPGA_Counter_Input_Module_2_1/*.kicad_sch`, `vstup.kicad_sym` a `sym-lib-table`.
POZOR: rucni upravy v KiCadu se pregenerovanim ztrati - po prvni rucni uprave generator uz nepoustet.

Kontrola po vygenerovani (z adresare projektu):
- `kicad-cli sch erc --severity-all -o erc.rpt FPGA_Counter_Input_Module_2_1.kicad_sch` -> 0 chyb, 0 varovani
- `kicad-cli sch export netlist -o net.net ...` a `python netchk.py net.net A_CMP,OE_OUT` -> zadna sit s jednim vyvodem

Vyvody vlastnich symbolu (LMH7322, LMK00804B, MC100EP33, OPA140, OPA277, TMUX6112, LT5537, AD8317, TLV759P) jsou z PDF datasheetu.
Oznaceno [?] / [navrh]: vyvody BAT15-04W (kresleno jako BAT54S), RTADJ a pouzdro AD8317, delic klampu BUF802 (CLH/CLL +-1,16 V).
