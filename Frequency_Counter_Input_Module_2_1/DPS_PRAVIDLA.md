# Pravidla pro návrh DPS vstupního modulu (13. 12. 2026)

4 vrstvy, 1,6 mm, ENIG, impedančně řízená skladba JLC (JLC04161H-7628), osazení JLC PCBA.
Doporučené pořadí vrstev: L1 signály + RF, L2 **souvislá zem**, L3 napájení, L4 signály. RF vede jen po L1 nad L2.

## Síťové třídy (jsou v `.kicad_pro`)

| Třída | Šířka | Mezera | Sítě |
|---|---|---|---|
| RF50 | 0,30 mm **[ověřit]** | 0,15 mm | vstupy od SMA po komparátor, výstupy na J102/J202, U.FL, cesta CAL |
| DIFF | 0,25 / mezera 0,20 mm **[ověřit]** | 0,15 mm | LMH7322 → K107/K207 → LMK00804B, LMH7322 → SY89874U → K107/K207 |
| PWR | 0,50 mm | 0,15 mm | VBUS a všechny napájecí větve |
| Default | 0,20 mm | 0,15 mm | ostatní |

**[ověřit]:** šířky spočítej v kalkulačce impedance JLC pro zvolenou skladbu (50 Ω jednoduché vedení, resp. 50 Ω
každý vodič páru se zakončením 100 Ω). Zdroje na webu uvádějí pro 50 Ω mikropásek 0,30 až 0,35 mm.
Mezera 0,15 mm je nutná kvůli ploškám TDFN MADL (rozteč 0,4 mm, mezera plošek 0,18 mm).

## Rozmístění a vedení

- [ ] Tlumivky L801, L802 ≥ 30 mm od komparátorů i od relé; π filtry napájení těsně před komparátory a BUF802.
- [ ] RF cesty co nejkratší, bez odboček (stubů), se zemními prokovy podél vedení; A a B shodné (stejné délky).
- [ ] Koax ze SMA na panel stejně dlouhý pro A a B.
- [ ] D181/D281 (BAV199) těsně u pinu 2 BUF802 (U101/U201).
- [ ] Uzel vstupu C/D ≤ 2 pF: R301/R401 a BAT15 u vývodu LMH7322, výřez země pod ploškami.
- [ ] MADL-011021: zemní ploška s prokovy (DS MACOM), C301/C401 hned za SMA.
- [ ] Zakončení Y (49,9 Ω + 47 Ω) a sériové 22R u přijímače (LMK00804B), páry stejně dlouhé.
- [ ] Odbočky k detektorům: AD8307 (R103/R203 u výstupu bufferu), AD8317 (R331/R431 u uzlu), stejné pro oba kanály.
- [ ] TP618/TP619 u pinu 5 VOUT U331/U431, vedle zemní bod pro pružinku sondy; C333/C433 přístupný k výměně.
- [ ] 100 pF C335/C435 a 100 nF u pinu VPOS AD8317.
- [ ] C832/C842 (pumpa) a C833/C843 (vstup) těsně k U803/U804.
- [ ] LMH7322: DAP spojit s VEE plochou, ne jen přes piny.
- [ ] Exponované plošky QFN/DFN: prokovy 0,30–0,35 mm do země (SY89874U DS), pasta v okénkách.
- [ ] Pod U.FL (J103, J104, J203, J204) nevést spoje (Hirose).
- [ ] CT106/CT206: vývod s rotorem (šroubem) na stranu DC — vývod prozvonit na kusu (výkres SEHWA ho neuvádí).
- [ ] J601: ověřit mapování vývodů vůči J4 desky STM po rozmístění (přehození poškodí STM32: 12 V na PA6 a I2C; prozvonit kabel před prvním připojením, označit pin 1 — `REVIZE_PRED_DPS_2026-12-14.md`). MP plošky na GND.
- [ ] Trimry (CT106/CT206, RV181/RV281), testovací body a LED přístupné po osazení do přístroje.
- [ ] Fiducialy (3×) pro osazení, díry pro upevnění podle mechaniky.

## Postup

1. [ty] KiCad → deska → **Nástroje → Aktualizovat DPS ze schématu (F8)**; soubor desky je zatím prázdný.
2. [ty] Nastavení desky → Skladba: vrstvy a tloušťky podle JLC04161H-7628; síťové třídy zkontrolovat.
3. Obrys a upevnění podle mechaniky, rozmístění konektorů, pak RF část, napájení, řízení.
