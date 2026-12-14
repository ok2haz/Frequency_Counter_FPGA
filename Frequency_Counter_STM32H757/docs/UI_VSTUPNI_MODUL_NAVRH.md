# Návrh UI pro funkce vstupního modulu (#405)

> **Typ dokumentu:** analýza + návrh. Žádný kód se tímto nemění. Výstup se rozpadne na dílčí TODO
> ve `../STATUS.md` (#405). Vstupní modul (`Frequency_Counter_Input_Module_2_1/`, #394) se teprve
> staví, proto je tohle návrh dopředu; datový model (`INPut[n]:` SCPI) a dvě ovládací cesty
> (encoder + dotyk) ale platí už dnes.
>
> **Autorita podkladů:** `Frequency_Counter_Input_Module_2_1/FIRMWARE.md` (oddíl „AKTUÁLNÍ STAV v11“
> má přednost), `ZAPOJENI.md`, `PARAMETRY.md`. UI pravidla: `CLAUDE.md`, `citac_zadani_UI.md`,
> `UI_ENCODER_NAVRH.md`.

## 1. Cíl

Aby šly funkce vstupního modulu ovládat **snadno, pohodlně a úplně** — každá dosažitelná encoderem
samotným **i** dotykem samotným (tvrdé pravidlo `CLAUDE.md`), s okamžitou zpětnou vazbou a bez pastí,
které vedou k tichému měření vedle (špatná cesta prahu, přepnutí relé pod signálem, nezobrazený
nesmyslný práh).

## 2. Co modul přináší a co musí UI zpřístupnit

Dva měřicí kanály čítače **A** a **B**. Do každého vede buď **přímý vstup** (SMA, DC–300 MHz), nebo
**dělený vstup** (C→A, D→B, 50 Ω, předdělička SY89874U ÷2/4/8/16 do ≈ 2 GHz). Vždy jen jeden z dvojice.

| Funkce | Hodnoty | HW | Pozn. k UI |
|---|---|---|---|
| Zdroj kanálu | přímý (A/B) · dělený (C/D ÷N) | K107/K207 (C_SEL/D_SEL) | při C/D se přímý komparátor zaparkuje (TH +0,5 V, K106/K206 → CAL) |
| Vazba | AC · DC | K101/K201 (REL_AC) | po AC v 1 MΩ čekat **5 s** (τ ≈ 1 s), 50 Ω AC dolní mez ≈ 3,2 kHz |
| Impedance | 50 Ω · 1 MΩ | K102/K202 (REL_50) | 50 Ω: trvale max **+27 dBm / ±5 V DC**, nad +24 dBm FW uvolní K102 |
| Dělič / útlum | ×1 · ÷10 | K104/K204 (REL_X1) | na ÷10 je práh **bez významu** → nastavit na střed a NEZOBRAZOVAT |
| Sonda (jen 1 MΩ) | 1 · 10 · 100 | pasivní vnější | `INP:PROBe`; hodnoty (práh, úrovně, meze) zobrazovat **na hrotu sondy** |
| Filtr | zap · vyp | K105/K205 (REL_FLT) | 97 kHz LPF; se zapnutým jen kmitočet/perioda, interval a korekce zpoždění **zakázat** |
| Práh (trigger) | ±0,512 V (×1), krok 0,5 mV | MCP4728 TH_A/TH_B | C+D sdílí **TH_CD** → při dvou různých signálech hlásit konflikt |
| Hystereze | S1 3,5 / S2 16 / S3 55 / S1+S2 21 mV | expandér HYS | C/D jen S4 3,5 mV |
| Hrana | ↑ · ↓ | FPGA `SET_CONFIG 0x09` | `fpga edge`; po změně 50 ms kanál neplatný; na kmitočtu nezáleží |
| Auto práh | ZAP · VYP · JEDNOU | sweep + detektor | 50 % rozkmitu; `INP:LEV:AUTO`; přepočet amplitudy z detektoru |
| Auto hystereze | ZAP · VYP | samokalibrace | `INP:HYST:AUTO` |
| RF úroveň (čtení) | dBm (50 Ω) / Vš-š (1 MΩ) | ADS1115 DET_A..D | vždy zohlednit ÷10 a sondu; bargraf už existuje |

## 3. Tvrdé požadavky (z CLAUDE.md a zadání) — návrh je musí splnit

1. **Dvě úplné ovládací cesty** — každá funkce encoderem samotným i dotykem samotným. Každý nový
   interaktivní prvek v libui musí dostat **pozorovatele registru fokusu** (`ui_*_set_observer`),
   jinak bude dostupný jen dotykem.
2. **Práh znamená na každé cestě něco jiného:** 1 MΩ lineární DC = absolutní volty; 50 Ω (AC vázané) =
   relativně ke střední hodnotě; přes ÷10 nebo dělený vstup C/D = **bez významu → nastavit na střed a
   NEZOBRAZOVAT** (přímý požadavek na UI z FIRMWARE.md).
3. **Relé:** nikdy nepřepínat pod signálem (hlavně K102 50 Ω a K104 ×1); po přepnutí čekat ≥ 5 ms, po
   vazbě AC v 1 MΩ **5 s**; měřicí okno po dobu ustálení označit neplatné (jako při změně hrany).
4. **Pořadí při startu:** OE_OUT = 1 **až nakonec** (nejdřív DAC/práh/hystereze/relé, pak povolit výstup);
   DIV piny nastavit jako výstupy až po zápisu OLAT = 1 (jinak chvíli ÷2).
5. **Kalibrace je MATICE** (cesta × útlum × amplituda, dispersion MAX9601/LMH7322) → CALIB blob 4080 B
   se na ni nemusí vejít. Úložiště rozhodnout (víc sektorů / DATA region); ukládat s hashem bitstreamu.
6. **Nic neukládat, co se neuplatní** (past okna SÍŤ). Nastavení kanálu do flash **desky STM**, ne do
   EEPROM modulu (24LC256 je WP).
7. Dotykové cíle ≥ 60 px (7 mm), pohodlně 77 px; nové texty ověřit proti **subsetům fontů**
   (`status` → `FONTY: přeskočených glyfů 0`).

## 4. Navigace a umístění

Kanál má ~10 nastavitelných věcí × 2 kanály → nevejde se to do patky ani do hlavičky. Návrh:

- **Nové okno `VSTUP` (s_view = 59, dlaždice v MĚŘENÍ)** se segmentovým přepínačem **A / B** nahoře.
  Jedno okno pro oba kanály (přepínač A/B), ne dvě — šetří kód i orientaci, přepínač je jediný prvek navíc.
- **Rychlý přístup z hlavní obrazovky** bez vstupu do okna (to je jádro „pohodlně“):
  - **Encoder:** `citac_zadani_UI.md` §4 — dlouhý stisk na hlavní obrazovce (dnes no-op) spustí **cyklus
    parametrů aktivního kanálu**: Práh → Hystereze → Vazba → Impedance → Dělič → Hrana → (zpět). Otáčení
    mění vybraný parametr, krátký stisk potvrdí. To je ten „cyklus parametrů“, který dnešní fokus tlačítek
    patky nahradí.
  - **Dotyk:** v hlavičce / patce **kompaktní „input chip“** per kanál (např. `A: DC 1MΩ ×1 ↑ +0mV`),
    tap → otevře okno VSTUP na tom kanálu. Chip je živý (mění se při změně nastavení).
- Oba vstupy vedou do téže logiky `app_gpsdo_handle_touch()` na střed prvku → cesty se nemohou rozejít.

## 5. Okno VSTUP — řádky (každý v registru fokusu)

Pořadí shora (nejčastěji měněné nahoře), výška řádku ≥ 60 px:

1. **Zdroj:** `PŘÍMÝ A ·  C ÷N` (segmentový). Při C/D ukázat zvolené dělení (auto) a poznámku „jen kmitočet“.
2. **Vazba:** `AC · DC` (segmentový). Při přepnutí na AC v 1 MΩ ukázat „ustaluji 5 s…“ a kanál neplatný.
3. **Impedance:** `50 Ω · 1 MΩ` (segmentový). U 50 Ω vedle řádku trvalé meze `+27 dBm / ±5 V`.
4. **Dělič + sonda:** `×1 · ÷10` + volba sondy `1 / 10 / 100` (jen v 1 MΩ; v 50 Ω sonda ignorována + upozornění).
5. **Práh:** hodnota + `−/+` (krok 0,5 mV, hrubý krok encoderem) + tlačítko **AUTO** (ZAP/VYP) a **JEDNOU**.
   Zobrazení dle §3.2: absolutní V (1 MΩ DC) / relativně ke středu (50 Ω AC) / `—` nedostupné (÷10, C/D).
   S nenulovou sondou zobrazit **na hrotu** (rozsah ±5,12 V pro 10:1 ×1 atd.).
6. **Hystereze:** `3,5 · 16 · 21 · 55 mV` (segmentový) + **AUTO** (ZAP/VYP). C/D jen 3,5 mV (ostatní zašedit).
7. **Hrana:** `↑ · ↓` (segmentový). Poznámka „na kmitočtu/periodě nezáleží; s ÷N nemá význam“.
8. **Filtr 97 kHz:** `ZAP · VYP`. Se zapnutým zašednout/zakázat interval a korekci zpoždění.

Vpravo (nebo pod řádky) **živé čtení:** RF úroveň daného kanálu (dBm v 50 Ω / Vš-š v 1 MΩ, přepočtené
přes ÷10 a sondu), zda FPGA počítá hrany, a při slabém signálu **varování** o omezené přesnosti
jednorázového času (jitter).

## 6. Chování relé a bezpečnost (promítnout do UI)

- Přepnutí vazby/impedance/děliče/zdroje provede **FW** (sekvence relé + ustálení), UI jen pošle
  požadovaný stav a po dobu ustálení kreslí „přepínám…“ + měřicí okno neplatné (50 ms, u AC v 1 MΩ 5 s).
- **Nikdy nepřepínat pod signálem** řeší FW sekvencí (uvolnit → počkat → sepnout); UI to nemusí hlídat,
  ale nesmí umožnit „bleskové“ cvakání (debounce požadavků).
- **Přetížení 50 Ω:** FW uvolní K102 nad +24 dBm → UI musí ukázat **stav „PŘETÍŽENO, 50 Ω odpojeno“**
  (ne tiše přejít na 1 MΩ chování).
- **Start:** `OE_OUT` až nakonec — do té doby UI hlásí „inicializace vstupu“.

## 7. Auto práh / hystereze (Pendulum CNT-90)

- `INP:LEV:AUTO ON|OFF|ONCE`, `INP:HYST:AUTO ON|OFF`; u prahu a hystereze značka **„AUTO“**.
- Spustit znovu, když FPGA přestane počítat (2 hradla bez hrany) nebo se úroveň detektoru změní o > 3 dB.
- C+D sdílí TH_CD → auto práh podle vybraného vstupu; při dvou různých signálech **konflikt** (hlásit).
- Když rozkmit přesáhne rozsah prahu, nejdřív ÷10 (dle ochrany), pak sweep znovu — UI to musí vysvětlit,
  ne jen „nejde nastavit“.

## 8. Datový model a perzistence

- **SCPI `INPut[n]:` je datový model** a už existuje (`COUP/IMP/ATT/LEV/HYST`, dnes vrací `-241 HW missing`;
  `PROBe`, `LEV:AUTO`, `HYST:AUTO` doplnit). UI, displej i web čtou/zapisují **přes tentýž stav** → readback
  musí číst **nastavení**, ne poslední naměřenou hodnotu (past slepého readbacku, F-0185/#129).
- **Web:** stejné prvky v `/api/state` + ovládání (vyžaduje `web_ctrl_en`); přepínač A/B jako na displeji.
- **Perzistence:** nastavení kanálu do **syscfg flash blobu desky STM** (nový magic), ne do EEPROM modulu.
  Kalibrační matice zvlášť (CALIB / DATA region, s hashem bitstreamu) — viz §3.5.

## 9. Otevřené otázky (rozhodnout před implementací)

1. **Umístění okna:** MĚŘENÍ (dlaždice), nebo vlastní skupina „VSTUP“ nejvyšší úrovně? (zadání UI §7 má
   jinou organizaci oken — sladit, ať se nepřerovnává dvakrát.)
2. **C/D v UI:** samostatný „zdroj“ v okně kanálu (návrh §5.1), nebo vlastní dlaždice? Dělení ruční, nebo
   jen auto s indikací?
3. **Input chip na hlavní obrazovce:** kam (hlavička je plná — viz `HDR_PILL_LIMIT`), a co přesně zobrazit,
   aby se vešel.
4. **Kalibrační matice:** rozměr (kolik bodů cesta × útlum × amplituda) → podle toho úložiště.
5. **Pořadí parametrů v encoder cyklu** (§4) — potvrdit s uživatelem (ergonomie).
6. **Kalibrace (K_CAL) v UI:** uživatel 2026-12-05 — pro kalibraci bude **vyhrazený výstup Si5356**, na měřený kanál
   se přepne relé K_CAL (K106/K206); FIRMWARE.md v7 přitom počítá s půjčením CLK_2 a vrácením nastavení uživatele → sladit.
   UI: tlačítko „KALIBRACE FÁZE“ (dnes UART `fpga lin cal`, #404), stav korekce per kanál (platí / NEPLATNÁ po rekalibraci TDC)
   a během kalibrace kanál označit „kalibrace — vstup odpojen“.

## 10. Rozpad na TODO (po schválení návrhu)

- T1: SCPI doplnit `INP:PROBe`, `INP:LEV:AUTO`, `INP:HYST:AUTO` (+ readback z nastavení).
- T2: stav vstupu v IPC snapshotu + `/api/state` (per kanál), bez bumpu kde to jde.
- T3: okno VSTUP (s_view 59) — segmenty A/B, 8 řádků, registr fokusu, živé RF.
- T4: encoder cyklus parametrů na hlavní obrazovce (§4) + input chip (dotyk).
- T5: sekvencer relé + stav „přepínám / přetíženo / inicializace“ (po HW modulu).
- T6: auto práh/hystereze (sweep) — po HW modulu.
- T7: perzistence nastavení (syscfg) + kalibrační matice (úložiště).
