# Akce před dokončením schématu a začátkem DPS (13. 12. 2026)

Stav schématu: 412 součástek, ERC 0 chyb / 0 varování, 122/122 kontrol hodnot, styl 0 varování.
Chybí footprinty jen u 12 konektorů (J101–J105, J201–J204, J301, J401, J601).
Zadání: **deska musí vyjít na první pokus, další verze nebude** → vše, co by se jednou mohlo hodit, rozhodnout teď (oddíl A6).

Kdo: **[ty]** = rozhodnutí, měření nebo nákup na tvé straně, **[já]** = připravím po tvém rozhodnutí.
Čísla řádků odkazují na `TODO.md`.

## Rozhodnuto 13. 12. 2026

- **A1/A2:** všech 7 SMA svislých (Amphenol 132134), na panel vede koax.
- **A3:** U.FL Hirose U.FL-R-SMT-1 (DNP, footprint ano).
- **A4:** J601 = stejný konektor jako J4 desky STM (`Connector_FFC-FPC:AFA11-S20GLA-00`); pořadí vývodů podle kabelu
  (kontakty na stejné / opačné straně) — typ kabelu doplní měření B3.
- **A5:** 4 vrstvy, 1,6 mm, ENIG, impedančně řízená skladba JLC, osazení JLC PCBA (ručně jen DNP díly a konektory).
- **A6:** rezervy ANO — předzesilovač ≈ 1 mV (konkrétní IO navrhnu z datasheetů, před úpravou schématu ukážu),
  obálka DET_C/DET_D na U.FL/TP, cesta A/B nad 300 MHz navrhnout hned jako DNP (nezávisle na B4). Kosmetika: ponechat.
- **D1:** schváleno, dělám hned.

## A. Rozhodnutí [ty] — blokují footprinty a rozmístění

- [ ] **A1 Mechanika desky:** rozměr a upevnění (díry, výška nad deskou), poloha vůči přednímu panelu. Kudy vedou koaxy
      z panelových BNC (A/B) a zda SMA C/D (J301/J401) vedou na panel koaxem, nebo procházejí panelem přímo.
      → Určuje typ SMA. Při přímém průchodu panelem musí být konektor na hraně desky (úhlový nebo hranový), svislý jen s koaxem.
- [ ] **A2 Typ SMA** (J101, J102, J105, J201, J202, J301, J401). Návrh: **svislý Amphenol 132134** (footprint
      `Connector_Coaxial:SMA_Amphenol_132134_Vertical` je ve standardní knihovně KiCadu), úhlová varianta 132203-12.
      Do 2 GHz je svislý přechod v pořádku (≈ 0,3 pF → odraz ≈ −20 dB; přizpůsobení určuje vstupní uzel ≈ 1,5 pF, ne konektor).
- [ ] **A3 U.FL** (J103, J104, J203, J204; osazení DNP, footprint ano). Návrh: Hirose U.FL-R-SMT-1 — potvrdit.
- [ ] **A4 J601 (FPC 20 pin, 1 mm):** kabel J4 ↔ J601 — typ, délka, kontakty nahoře/dole (stejná / opačná strana).
      Konektor J601 musí být protějšek J4 desky STM; návrh připravím z projektu STM [já], ty potvrdíš kabel.
- [ ] **A5 Výrobce a skladba DPS:** počet vrstev (doporučuji 4, 1,6 mm, souvislá zem pod RF), impedančně řízená skladba
      výrobce (z ní šířka 50Ω vedení), povrch (ENIG kvůli QFN a TDFN 0,4 mm). Osazování: výrobce (např. JLC PCBA), nebo ručně.
- [ ] **A6 Rezervy, protože další verze nebude:**
  - [x] Předzesilovač pro ≈ 1 mV (+20 dB) na A/B (ř. 37): rezervovat místo a footprint (osazení DNP), nebo ne.
    **13. 12. ZAMÍTNUTO uživatelem („necháme BUF“): A/B zůstává jen s BUF802, bez rezervy předzesilovače.**
    Návrh 13. 12. (pro záznam, nerealizován): TI **LMH6703MF/NOPB** (SOT-23-6, CFA, `datasheets/lmh6703.pdf` SNOSAF2E,
    addendum 10. 11. 2025: Active) mezi výstup BUF802 a R108, G = +10 (RF 300 Ω, RG 33,2 Ω; DS obr. 1: AV +10,
    RF 300 Ω, 0,5 Vš-š → −3 dB ≈ 450 MHz `[D]` graf). Obejití 0R osazené, vstup/výstup zesilovače 0R DNP. SD na +5V_X
    (DS: plovoucí / > 2 V = zapnuto). Napájení ±5V_X, 12,5 mA typ. / 15 mA max. `[D]`.
    Zamítnuto: LMH6702 (AV +10 jen ≈ 140 MHz při 2 Vš-š `[D]`), THS3201 (480 MHz, ale „Not Recommended for New Designs“).
    Přepínání citlivosti zůstává na K104: s osazeným zesilovačem ÷10 ≈ dnešní ×1, ×1 = +20 dB.
  - [x] A/B nad 300 MHz (ř. 148): ponechat strop LMK00804B (≈ 300 MHz), nebo připravit cestu (÷2 přes SY89874U nebo
        diferenciální výstup do FPGA). Závisí na měření B4.
    **13. 12. ROZHODNUTO: nerealizovat — A/B do 300 MHz, výš vstup C/D. B4 už jen pro prahy děličky C/D (firmware).**
    Rozbor 13. 12.: nad 300 MHz pokrývá totéž vstup C/D (50 Ω, 1 MHz–2 GHz,
    ÷2–÷16, přes K107/K207 do stejného pinu FPGA). A/B by navíc dal jen 1 MΩ a DC vazbu — nad 300 MHz bez užitku:
    uzel vstupu ≈ 8 pF má při 500 MHz ≈ 40 Ω (ZAPOJENI, List 2) `[O]`; měření intervalu potřebuje ÷1, s děličkou nejde.
    Cesta by znamenala druhý vstup do SY89874U (relé DPDT nebo mux na dif. páru LMH7322, odbočky na rychlém výstupu,
    další zátěž +3V3_ECL) nebo obejití LMK00804B na pin FPGA, jehož strop není změřen (B4, pracovně 200 MHz).
    Riziko pro desku „na první pokus“ bez nové funkce.
  - [x] Pulsní RF na C/D pro budoucí silnější FPGA (ř. 143): vyvést obálku z detektoru (DET_C/DET_D) na testovací bod
        nebo U.FL, aby šla později připojit bez nové desky — ano / ne.
    **13. 12. ROZHODNUTO podle doporučení: bez U.FL, schéma beze změny; pravidlo DPS v D6 (TP618/TP619 u VOUT + GND bod,
    C333/C433 0603 vyměnitelný).** Rozbor 13. 12.: DET_C/DET_D už mají TP618/TP619 (list Řízení). Rychlost obálky určuje CLPF
    C333/C433 (1 nF 0603): DS AD8317 Rev. D tab. 1 — CLPF rozpojen 6/10 ns (R_LOAD 150 Ω), 8 pF 18/20 ns `[D]`; 1 nF
    ≈ µs `[O]` → pro bursty 1–10 µs nutno změnit jen hodnotu C, ne desku. U.FL rezerva (R 100 Ω DNP + U.FL DNP + GND
    na kanál) dá čistý 50Ω výstup obálky (1/3 VOUT), ale v tomto systému ji nic nevyužije: do FPGA není volný pin (J601),
    chybí komparátor obálky a peak-hold (ř. 143). Kmitočet v burstu obálku nepotřebuje (FPGA dělí hrany podle mezer).
    Doporučení: místo U.FL pravidlo pro DPS — TP618/TP619 u pinu VOUT s GND bodem vedle (pružinka sondy), C333/C433
    ponechat vyměnitelný 0603.
  - [x] Kosmetika schématu (ř. 71, jen `info`): kreslit jinak, nebo ponechat. *13. 12.: ponechat.*

## B. Měření na stávajících deskách [ty] (ř. 7, 9, 14–16)

- [x] **B1** Úroveň Si5356 CLK_4 (J6 desky FPGA, `gen 4`) do 50 Ω (š-š), 1 MHz → potvrdí útlum π článku v cestě K_CAL (navržen na odhad 1,65 V š-š). **Změřeno 14. 12. (HMO1002, 1 MHz): bez zakončení Vpp 3,7 V / RMS 2,3 V, do 50 Ω Vpp 1,72 V / RMS 1,12 V → amplituda 3,25 V / 1,58 V, výstupní odpor ≈ 53 Ω (model v `kcal.py` 53 Ω). Útlum beze změny.**
- [ ] **B2** I2C2 a linky GPIO na J4 desky STM s pull-upy na přípravku (souběh s bývalými analogovými piny).
- [ ] **B3** Kabel J4–J601 a proud kontaktů 19, 20 (modul bere 0,28 / 0,38 A při 12 V).
- [ ] **B4** Strop vstupního pinu FPGA nad 200 MHz (se 120 Ω i 1 kΩ) → podklad pro A6 (A/B nad 300 MHz).
- [ ] **B5** Deska FPGA: R19/R20 120 Ω → 1 kΩ (schváleno 27. 11.; úprava v KiCadu desky FPGA).

## C. Nákup a dostupnost [ty]

- [ ] **C1** Ověřit sklad a koupit kritické díly ještě před objednávkou DPS: SY89874UMG, MADL-011021-14150T,
      **BAT15-04W** (Farnell JP hlásil „ukončeno“, ř. 84), BUF802, LMH7322, AD8307, AD8317, G6K-2F-Y (12 ks), LM27762,
      TMUX6112, trimry SEHWA STC3MA06-T1 a Bourns 3224W. Při změně dílu se může změnit footprint.
- [ ] **C2** Co osadí výrobce a co ručně (DNP: J103/J104/J203/J204, U806, C106/C206, C861/C862, R114/R214 …).

**C1 – rešerše 13. 12. (jen vyhledávání na webu, stavy zásob jsou orientační a zdroje si odporují; před nákupem ověřit
přímo u distributora):**

| Díl | Zjištění | Co udělat |
|---|---|---|
| BAT15-04W | oznámení o ukončení pro tento typ nenalezeno; Infineon „Active“, Mouser „Restricted Availability“ | koupit zásobu brzy; prověřit PCN |
| MADL-011021-14150T | DigiKey: jedna stránka 0 ks (naskladnění 5/2027), druhá 13 418 ks; LCSC 491 ks / „Out of Stock“ | **riziko, koupit nejdřív** |
| SY89874UMG | Mouser ≈ 4 959 ks, DigiKey skladem (lhůta 7 týdnů), u Future 0 ks | koupit; TR i bez TR |
| LMH7322SQ/NOPB | DigiKey „Active“, lhůta 26 týdnů (SQX veden jako „Obsolete“) | **koupit brzy** |
| BUF802IRGTR | TI: Active (tabulka 1/2026) | běžný nákup |
| AD8317ACPZ, G6K-2F-Y a ostatní | neověřeno (vyhledávání nic nevrátilo) | ověřit u distributora |

## D. Udělám já (po rozhodnutích výše)

- [x] **D1** Projektová kopie footprintu G6K-2F-Y s vývody 1–8 do `vstup.pretty`, přiřadit všem 12 relé
      (ochrana proti přejmenování padů v KiCadu 10.0.8). *13. 12.: hotovo — `vstup:Relay_DPDT_Omron_G6K-2F-Y`
      (12 relé + symbol ve `vstup.kicad_sym` + `generator/fp` a `kdraw.py`).*
- [ ] **D2** Footprinty konektorů podle A2–A4, výkresy ověřit v datasheetech výrobců.
  - [x] *13. 12. přiřazeno:* 7× SMA `Connector_Coaxial:SMA_Amphenol_132134_Vertical`, 4× U.FL
        `Connector_Coaxial:U.FL_Hirose_U.FL-R-SMT-1_Vertical`, J601 `vstup:AFA11-S20GLA-00` (kopie footprintu J4 přímo
        z desky STM, 20 padů ve dvou řadách ±2 mm + 2× MP). Kontrola: 412/412 footprintů, ERC 0, sítě beze změny,
        122/122, styl 0 varování.
  - [x] Hirose U.FL-R-SMT-1: *13. 12. OK* — `datasheets/hirose_ufl.pdf` (katalog 8/2025, str. 12): zem 2× 1,05 × 2,2 se středy
        ±1,475, signál 1,0 × 1,05 ve vzdálenosti 1,525 = footprint KiCadu. Pod konektorem nevést spoje (DPS).
  - [ ] Amphenol 132134: výkres se nepodařilo stáhnout (web výrobce vrací 403). Stáhni ručně
        https://www.amphenolrf.com/en-us/part/132134/662/ (customer drawing) do `datasheets/` — porovnám s footprintem
        (střed vrták 1,5; 4× 1,7 v rozteči ±2,54).
  - [ ] J601 ↔ J4 (rozbor 13. 12.): footprinty jsou shodné a vodič plochého kabelu drží příčnou polohu, takže to, jestli
        se J4.n spojí s J601.n, **závisí na natočení obou desek a tvaru kabelu**, ne jen na straně kontaktů. Koplanární desky
        s konektory proti sobě a rovný kabel dají 1↔20; desky nad sebou s kabelem do U dají 1↔1.
        **Oprava 14. 12.:** přehození otočí polaritu napájení modulu. Proud jde přes D801 v propustném směru a pojistku F801, ta se má přetavit (netlist: D801 je za F801). Dřívější „zkrat před pojistkou“ bylo chybně. Signály se přitom prohodí, přežití obvodů není zaručené.
        Ověřit po rozmístění (mechanika, 3D) před objednávkou; případné prohození vývodů J601 ve schématu je jednoduché.
  - [ ] MP pady J601 nejsou v symbolu — na DPS je připojit k GND (nebo nechat volné, jak je to na desce STM).
- [x] **D3** *13. 12. hotovo — výsledek:*
  - **AD8317 U331/U431: CHYBA** — knihovní `Package_CSP:LFCSP-8-1EP_3x2mm_P0.5mm_EP1.6x1.65mm` je ADI CP-8-4 (vývody na
    krátkých stranách, řady 2,65 mm, EP 1,6 × 1,65). DS AD8317 Rev. D obr. 40 (CP-8-23): vývody na dlouhých stranách 3 mm,
    řady 2 mm od sebe, vývod 0,23 × 0,40, EP 1,74 × 0,45 `[D]` → čip by nešel osadit. Nový
    `vstup:LFCSP-8-1EP_3x2mm_P0.5mm_EP1.74x0.45mm_CP-8-23` (plošky 0,28 × 0,70, vnitřní hrana 0,55 od středu → 0,33 od EP;
    EP = nominál; pin 1 vlevo dole v pohledu shora).
  - **Trimr SEHWA CT106/CT206: NESHODA** — Murata TZC3 má plošky 0,85 × 1,0, mezera 3,30; SEHWA STC3M-SP-14 rev. 4
    str. 3 doporučuje 1,30 × 1,40, vnější 5,10, mezera 2,60 `[D]`. Nový `vstup:C_Trimmer_SEHWA_STC3M`.
    Který vývod je rotor (šroub), výkres neuvádí → ověřit na kusu (prozvonit) před osazením kvůli „rotor na stranu DC“.
  - **SY89874U: OK** — QFN-16 3×3: Microchip výkres QFN33-16LD-PL-1 lead 0,23 × 0,40, EP 1,55 `[D]`; knihovna plošky
    0,25 × 0,825, EP 1,7 (+0,075/stranu), mezera plošky–EP 0,2; pasta 4× 0,69 (DS doporučuje 4× 0,60 s mezerou 0,20 —
    přijatelné). DS: tepelné prokovy 0,30–0,35 mm do GND pod EP → pravidlo DPS.
  - **MADL-011021: OK** — vlastní TDFN-6 odpovídá výkresu MACOM Rev. V2 (lead 0,20 × 0,29, EP 0,47 × 0,85, pořadí
    vývodů); mezera plošky–EP 0,195 mm (výkres 0,20 min.) — přijatelné. S2083 je jen doporučení pro přetavení.
  - Úprava schématu připravena a ověřena na kopii (ERC 0, sítě beze změny); **do projektu až po zavření KiCadu**.
- [ ] *(původní znění D3)* Kontrola vlastních a kritických footprintů proti výkresům: AD8317 CP-8-23 (O2, ř. 100), SY89874U EP 1,55 vs. 1,7 mm
      (ř. 46), MADL-011021 TDFN-6 proti MACOM S2083 (ř. 147), SEHWA STC3MA06 proti TZC3 (ř. 99).
- [ ] **D4** Rezervy z A6 zapracovat do schématu (DNP), ověřit (netlist, ERC, styl, hodnoty).
- [x] **D5** *14. 12.: 412/412 footprintů, ERC 0, styl 0, 122/122; PDF schématu a datasheet obnoveny. BOM (412 ks): bez čísla
      LCSC jsou konektory J101–J601, U105/U205 (AD8307), C801, L801/L802, C106/C206 (DNP; JP601 a TP jsou jen plošky) —
      doplnit a ověřit před objednáním JLC PCBA.*
- [ ] *(původní znění D5)* Závěrečná kontrola schématu: 412/412 footprintů, ERC 0, styl 0, 122/122, BOM s čísly LCSC; PDF a datasheet.
- [x] **D6 (příprava)** *13. 12.: síťové třídy v `.kicad_pro` (RF50 47 sítí, DIFF 20, PWR 13; clearance 0,15 mm) a pravidla
      v `DPS_PRAVIDLA.md`. Zbývá: [ty] F8 v KiCadu (deska je prázdná) a ověřit šířky v kalkulačce JLC.*
- [ ] *(původní znění D6)* Příprava DPS: síťové třídy (RF 50 Ω, diferenciální LMH7322 → SY89874U 100 Ω, napájení, I2C), pravidla
      z TODO (ř. 52 rozmístění, ř. 155 blokování LM27762, ř. 160 uzel C/D ≤ 2 pF, ř. 187 RF layout C/D), aktualizace DPS ze schématu.
  - [ ] Obálka C/D (rozhodnutí 13. 12.): TP618 (DET_C) a TP619 (DET_D) umístit přímo u pinu 5 VOUT U331/U431, vedle
        GND bod pro pružinku sondy; C333/C433 (CLPF) 0603 přístupný k výměně (1 nF měření / 8 pF nebo DNP rychlá obálka
        18/20 resp. 6/10 ns podle DS AD8317).

## Doporučené pořadí

1. A1 (mechanika) → z ní A2; souběžně A3–A5 a měření B1–B5.
2. A6 (rezervy) — po B4.
3. C1 (nákup) — než se zafixují footprinty.
4. D1 hned; D2–D5 po A a C; pak D6 a kreslení DPS.
