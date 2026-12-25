# Pravidla pro návrh DPS vstupního modulu (13. 12. 2026)

4 vrstvy, 1,6 mm, ENIG, impedančně řízená skladba JLC (JLC04161H-7628), osazení JLC PCBA.
Doporučené pořadí vrstev: L1 signály + RF, L2 **souvislá zem**, L3 napájení, L4 signály. RF vede jen po L1 nad L2.

## Síťové třídy (jsou v `.kicad_pro`)

| Třída | track_width | diff_pair_width / gap | clearance | Cílová impedance | Sítě |
|---|---|---|---|---|---|
| RF50 | **0,30 mm** | — | 0,15 mm | 50 Ω single-ended | vstupy od SMA po komparátor, výstupy J102/J202, U.FL, CAL |
| DIFF | 0,18 mm | **0,18 / 0,15 mm** | 0,15 mm | 100 Ω diferenciální | ECL páry LMH7322↔SY89874U, vstup LMK00804B |
| PWR | 0,50 mm | — | 0,15 mm | — | VBUS a všechny napájecí větve |
| Default | 0,20 mm | 0,20 / 0,25 mm | 0,15 mm | — | ostatní |

### Šířky pro impedanci na JLC04161H-7628 (15. 12. 2026)

Skladba **JLC04161H-7628** (4 vrstvy, 1,6 mm): vnější měď, prepreg **7628 ≈ 0,2104 mm** k L2 (souvislá zem), jádro
1,065 mm, prepreg 7628 k L3, vnější měď. εr 7628 ≈ 4,4. **RF i diff vést na L1 (nebo L4) jako mikropásek přímo nad
zemní plochou L2** (resp. L3) — pod vedením nesmí být mezera v zemi.

- **50 Ω single-ended (RF50) → 0,30 mm.** Kalkulačky pro přesně tuto skladbu dávají 0,296 mm (indierf, 1 GHz,
  s maskou) až 0,324 mm (JITX). 0,30 mm je uprostřed → nastaveno.
- **100 Ω diferenciální (DIFF) → šířka 0,18 mm, mezera 0,15 mm** (těsně vázaný pár, mikropásek). JITX pro tuto skladbu
  uvádí 100 Ω při 0,172 mm / 0,15 mm; zaokrouhleno na 0,18 mm (dál od min. výrobce). Mezera 0,15 mm = společné
  minimum (i kvůli ploškám TDFN MADL, rozteč 0,4 mm).

⚠️ **Před trasováním potvrdit v kalkulačce impedance přímo na webu JLCPCB** (publikuje skladbu a εr pro objednávku) —
čísla výše jsou z kalkulaček třetích stran a mohou se o ~5–10 % lišit podle masky a tolerance. Pokud JLC vyjde jinak,
přepsat `track_width`/`diff_pair_*` v `.kicad_pro`. Alternativa pro diff (volně vázaný pár): každý vodič 0,30 mm
(50 Ω) s mezerou ≥ ~0,6 mm → ~100 Ω; robustnější na toleranci mezery, ale širší — zvážit podle místa.

### Přiřazení sítí do tříd (15. 12. 2026 — do `.kicad_pro`, `netclass_patterns`)

Dřív byly třídy nadefinované, ale **bez přiřazení (0 patternů)** — všechny sítě by dostaly Default. Doplněno 26 patternů:

- **PWR** (11 sítí): `+*` (+2V5, +3V3, +3V3_D, +3V3_ECL, +5V3, +5V_A, +5V_B), `-5V*` (−5V_A/B), `*VBUS*` (VBUS, VBUS_F). GND je plocha, do třídy nepatří.
- **DIFF** (12 sítí): C16_P/N (A), D16_P/N (B) = K107/K207 → SY89874U; Q/~Q LMH7322 → SY89874U (U103B, U203B); vstup LMK00804B (U108, U208).
  - **15. 12.: vstup LMK přejmenován na _P/_N** — `/Komparator A/A_LMKIN_P` + `_N` (dřív `Net-(U108-CLK)/nCLK`), totéž `B_LMKIN_*` (U208). Lokální sítě → lokální návěští, ověřeno netlistem (uzly beze změny), styl 0 varování. Patterny v `.kicad_pro` aktualizované.
  - ⚠️ **Q/~Q (LMH7322 → SY89874U) zatím BEZ _P/_N** — jsou to **mezilistové** sítě (komparator ↔ vstup_c/d), lokální návěští by je rozdělilo. Přejmenovat v GUI jako C16/D16 (hierarchická návěští): otevři `komparator_a`, klikni na vodič U103 pin 20 (Q) → přidej hierarchické návěští `A_SY_P`, pin 19 (~Q) → `A_SY_N`; totéž na listu `vstup_c` u sheet-pinu a na sheet symbolu; obdobně `komparator_b`/`vstup_d` → `B_SY_P/N`. Pak doplnit patterny do DIFF. Interaktivní router dif. párů bez _P/_N nespáruje (šířku z třídy ale dostanou).
- **RF50** (11 sítí): úseky **u konektorů** — vstupy J101/J201/J301/J401, výstupy J102/J202, CAL J105, U.FL J103/J104/J203/J204. ⚠️ **Jen segment u konektoru, ne celá cesta „SMA → komparátor".** Mezilehlé úseky (přes L101, BUF802, relé) zůstávají Default — při trasování je doplnit do RF50 (klik na síť → Net Class), nebo potvrdit, které úseky jsou skutečně impedančně řízené.

Ověřeno (15. 12.): JSON platný, všechny patterny mají shodu, GND nikde.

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
