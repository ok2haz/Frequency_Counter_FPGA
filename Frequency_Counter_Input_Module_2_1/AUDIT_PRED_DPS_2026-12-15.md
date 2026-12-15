# Audit schématu před rozkreslením DPS (15. 12. 2026)

Cíl: potvrdit, že schéma v11 je připravené začít kreslit desku (zadání: **deska musí vyjít na první pokus**).
Ověřeno nezávisle z uložených souborů (KiCad 10, `kicad-cli`), ne z dřívějších auditů. KiCad byl při auditu otevřený
→ jen čtení, do `.kicad_sch` nezapsáno.

## Výsledek: schéma je k rozkreslení PŘIPRAVENÉ

Elektrická a knihovní část je hotová. Blokátory nejsou ve schématu, ale v rozhodnutích pro layout a v pár ověřeních
před objednávkou. Viz oddíly níže.

## Ověřeno (zelená)

| Kontrola | Výsledek |
|---|---|
| ERC (`--severity-all`) | **0 porušení** |
| Footprinty | **412/412** přiřazeno, 0 bez footprintu |
| Opravené vlastní footprinty z D3 v projektu | AD8317 `LFCSP…CP-8-23`, trimr `C_Trimmer_SEHWA_STC3M`, MADL `TDFN-6…EP0.47x0.85`, relé `G6K-2F-Y`, J601 `AFA11-S20GLA-00` — **všechny na místě** |
| Napájecí raily po IO | každé IO má správné raily; analogové (BUF802, OPA140, LMH7322, OPA2277) bez pinu GND = správně (bipolární ±5 V) |
| Blokování | +3V3_D 16×C, +3V3_ECL 14×C, ±5V_A/B po 7–8×C, +5V3 6×C, VBUS_F 6×C — dostatečné |
| Jednovývodové sítě (77) | všechny jen záměrné NC (nevyužité kontakty relé, piny expandérů, NC pinů IO, nevyužité piny J601) |
| GND | 263 uzlů, souvislá zemní síť |

## Blokátory PŘED kreslením (nutné rozhodnout, jinak se nedá začít)

Tyto body z `PRED_DPS_AKCE.md` jsou stále otevřené a určují obrys, konektory a RF vedení:

1. **A1 — mechanika:** rozměr desky, upevnění, poloha vůči panelu, kudy vedou koaxy. Bez obrysu a polohy konektorů
   nelze rozmístit. (určuje i A2)
2. **A2 — typ SMA fyzicky:** svislý Amphenol 132134 je navržen a footprint přiřazen; potvrdit po A1 (svislý jen s koaxem,
   přímý průchod panelem = hranový/úhlový → jiný footprint).
3. **A5 — skladba DPS:** počet vrstev (4), tloušťka, povrch, a hlavně **impedančně řízená skladba JLC** — z ní se počítají
   šířky 50 Ω a 100 Ω. Bez skladby nejdou nastavit RF50/DIFF šířky (viz níže).
4. **A4/B3 — kabel J4↔J601:** typ a natočení určují mapování vývodů J601. Přehození polarity napájení přetaví F801,
   ale signály se prohodí (ohrožení STM). Prozvonit, označit pin 1. (nutné před prvním připojením, ne před layoutem,
   ale rozmístění J601 na to musí myslet)

## Kontroly PŘED objednávkou výroby (ne před kreslením)

5. **RF50 / DIFF šířky vedení `[ověřit]`** (`DPS_PRAVIDLA.md`): 0,30 mm (50 Ω) a 0,25/0,20 (dif. 100 Ω) jsou jen odhad.
   **Spočítat v kalkulačce impedance JLC pro zvolenou skladbu** (bod A5) před trasováním RF.
6. **Footprint SMA Amphenol 132134 vs. zákaznický výkres:** výkres se nepodařilo stáhnout (web 403). Použit standardní
   `SMA_Amphenol_132134_Vertical` z knihovny KiCadu. **Stáhnout ručně výkres a porovnat rozteč padů** (střed 1,5; 4× 1,7
   v rozteči ±2,54) před objednávkou.
7. **SY89874U EP 1,7 vs. DS 1,55 mm:** použit knihovní QFN-16 EP 1,7 (D3 vyhodnotil jako přijatelné, +0,075/strana).
   Potvrdit, že JLC osadí (jinak zmenšit EP masku pasty).
8. **CT106/CT206 (SEHWA trimr):** který vývod je rotor (šroub), výkres neuvádí → **prozvonit na kusu** a orientovat
   rotor na stranu DC (pravidlo v `DPS_PRAVIDLA.md`).

## Osazení JLC PCBA (po layoutu, neblokuje kreslení)

9. **Chybí LCSC u reálných dílů:** C801, L801, L802, U105/U205 (AD8307), J601 (AFA11), C106/C206 (DNP trimr caps).
   Konektory SMA/U.FL a 6 přesných odporů **doplněno 14. 12.** (commit). TP6xx a JP601 jsou jen plošky — bez čísla OK.
10. **DNP díly (15), osadí se ručně nebo vůbec:** C106, C206, C861, C862?, J103/J104/J203/J204 (U.FL),
    R114/R214, R175/R176, R275/R276, U806 (+2V5 LDO = rezerva). Pozn.: U806 DNP → rail **+2V5 je rezerva** (R175/R275
    k němu jsou taky DNP), takže +2V5 ve výchozím osazení není napájen — konzistentní.
11. **Dostupnost (C1):** MADL-011021 (riziko, koupit první), BAT15-04W, LMH7322SQ (lhůta 26 týdnů), SY89874U —
    koupit dřív, než se zafixují footprinty.

## Pořadí

A1 → A2 + A5 (skladba) → spočítat šířky (#5) → F8 (deska ze schématu) → obrys + konektory → RF → napájení → řízení.
Souběžně nákup (C1) a stažení výkresu SMA (#6).
