# Postup oživení prototypu vstupního modulu v11

Očekávané hodnoty jsou z návrhu (datasheety a výpočty), **ne z měření**. Když se hodnota liší, zastav a hledej příčinu.

## 0. Před prvním napájením

- [ ] Vizuálně: polarita D801, D115/D215, C801, orientace IO a relé, zkraty u QFN/TDFN (lupa).
- [ ] Ohmmetrem proti GND: TP601–TP610 nesmí být zkrat.
- [ ] CT106/CT206: prozvonit, který vývod je rotor (šroub) — má být na straně DC.
- [ ] Kabel J601: **bez napájení** prozvonit J4.1 ↔ GND modulu (TP611) a J4.19 ↔ TP601. Přehození poškodí desku STM.

## 1. Napájení z laboratorního zdroje (bez desky STM)

12 V na TP601 (VBUS), zem na TP611, **proudové omezení 0,5 A**. Očekávaný odběr bez sepnutých relé ≈ 0,3 A `[odhad]`.

| Bod | Síť | Očekávání |
|---|---|---|
| TP601 | VBUS | 12 V |
| TP602 | +5V3 | 5,31 V (5,15–5,48) |
| TP603 / 604 / 605 | +3V3, +3V3_ECL, +3V3_D | 3,31 V ± 0,1 |
| TP606 | +2V5 | 0 V (U806 neosazen) |
| TP607 / 608 | +5V_A, +5V_B | 4,99 V ± 0,15 |
| TP609 / 610 | −5V_A, −5V_B | −4,72 V (−4,63 až −4,72 V a víc do −5 V) |
| TP625 / 626 | PG_5V3, PG_3V3 | H (≈ 3,3 V) |
| TP627 / 628 | PG_A, PG_B | L (aktivní v L) |

- [ ] LED D802, D803, D603–D606 svítí.
- [ ] Po 2 minutách teplota: U801/U802, U803/U804, BUF802, LMH7322 jen vlažné až teplé (ne horké na dotek).

## 2. Řízení (deska STM nebo přípravek I2C na J601)

- [ ] I2C scan: 0x20, 0x21, 0x48, 0x49, 0x50, 0x60.
- [ ] `im_init` vrátí 0; TP624 = 1,024 V; TP620/621 = 0 V, TP622/623 = +0,5 V (C, D nevybrané).
- [ ] TMP117 ukazuje teplotu místnosti + několik °C.
- [ ] Každé relé jednotlivě: cvakne; K101/K102/K104 ohmmetrem na cestě.
- [ ] Práh: nastavit −0,4 / 0 / +0,4 V a ověřit na TP620, TP621 (chyba ≤ 2 mV).

## 3. Analogová cesta A, B (generátor do J101 / J201)

- [ ] Bez signálu: DC na výstupu BUF802 (R103 / R203) jen jednotky až desítky mV.
- [ ] 1 MHz, sinus 100 mV š-š, 1 MΩ ×1: na výstupu bufferu stejná amplituda (−0,2 dB).
- [ ] 10 MHz, 0 dBm, 50 Ω: TP616/617 ≈ **1,65 V** v ×1, ≈ 1,17 V v ÷10.
- [ ] Kompenzace děliče ÷10: obdélník 1 kHz, CT106/CT206 a RV181/RV281 na rovný průběh.
- [ ] Komparátor → FPGA: `OE_OUT` = 1, kmitočet souhlasí s generátorem.
- [ ] Citlivost ×1 (hystereze 3,5 mV): cíl ≈ 7–8 mV š-š; s filtrem 3–4 mV.
- [ ] Kmitočtová řada 1, 10, 50, 100, 200, 300 MHz; zapsat minimální úroveň (podklad pro B4).

## 4. Vstupy C, D (J301 / J401)

- [ ] Bez signálu: TP618/619 na horní mezi detektoru (≈ 1,4 V a víc).
- [ ] 1 GHz, 0 dBm: TP618/619 ≈ **0,7 V**; −20 dBm ≈ 1,1 V.
- [ ] Dělení ÷16, ÷8, ÷4, ÷2: údaj × N = kmitočet generátoru; najít skutečnou mez LMH7322.
- [ ] Citlivost 100 MHz až 2 GHz; PSV do 3,2 GHz (omezovač MADL).

## 5. Kalibrace a ochrana

- [ ] Změřit úroveň Si5356 CLK_2 do 50 Ω (B1), zapnout K_CAL: oba kanály vidí signál.
- [ ] Samokalibrace ofsetu a hystereze sweepem prahu; zapsat skutečné stupně hystereze.
- [ ] Ochrana 50 Ω: nejdřív +10 dBm (musí přepnout na ÷10), pak +25 dBm krátce (musí uvolnit K102).

## Zapsat při oživení

Skutečný odběr, teploty, hystereze, citlivost, mez C/D, chyba prahu — do `TODO.md` / nového protokolu.
