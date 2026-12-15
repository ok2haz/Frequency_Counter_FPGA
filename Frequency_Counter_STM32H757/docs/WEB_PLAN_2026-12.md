# Plán přestavby webového rozhraní CM4 (2026-12-15)

Zdroj: výběr uživatele z katalogu návrhů (58 položek, téměř vše). Realizace po fázích; každá fáze je samostatný
commit(y), končí `python tools/spa/check.py --build`, `Release CM4` bez varování a porovnáním `.text`/`.rodata`.
Stav ověření vždy `⬜ neověřeno na HW`, dokud neběželo po power-cyklu.

Rozpočet CM4 (změřeno 2026-12-15): `.text` 86 kB, `.rodata` 215 kB (SPA 198 kB), `.bss` 113 kB z 128 kB SRAM2.
Flash banky 2 je dost (~700 kB), RAM málo (~15 kB, spojení = 8,4 kB). Proto se nová funkce staví do flash a do JS.

## Fáze 1 – technický základ (odemyká zbytek)
1. **Zdroj pravdy `web/index.html`** (běžné HTML/CSS/JS, bez omezení „žádné uvozovky/regexy"). Jednorázově vyextrahovat
   z `SPA_HTML[]` (tools/spa/spa_size.py dump).
2. **`tools/spa/build_spa.py`**: `web/index.html` → gzip -9 → `CM4/LWIP/App/spa_data.h` (pole bajtů, délka, ETag =
   hash obsahu). Hlavička (ne .c), takže netřeba Close/Open Project.
3. **`httpd_min.c`**: `Content-Encoding: gzip`, tělo ze `spa_data.h`; staré `SPA_HTML[]` smazat. Klient bez gzip: žádný
   (všechny prohlížeče umí).
4. **Přepojit `tools/spa/*`** (check.py, extract_test.py, spa_size.py, json_kontrakt.py, pwr_test.js) z `httpd_min.c` na
   `web/index.html`; krok 8 (nm) nahradit kontrolou délky pole proti `spa_data.h`.
5. Kontroly: velikost před/po, `nm` symbol pole, test načtení přes LAN (`curl --compressed`, ETag/304).

## Fáze 2 – navigace a rámec (jen JS/CSS, bez změny firmwaru)
Záložky sekcí s `#sekce`, kreslení jen aktivní sekce, horní lišta stavu, sjednocený pruh varování, spodní lišta na
telefonu, Ctrl+K paleta, klávesové zkratky, čerstvost dat/odpojení, témata, vysvětlivky, formát čísel, režim tabule,
jedno SSE (sdílené rozdělení událostí).

## Fáze 3 – grafová komponenta a analýzy (JS, Web Worker; data už existují)
Jedna grafová komponenta (zoom, Δ-kurzory, export), velké číslo, mini grafy, časová osa událostí, prohlížeč surových
dat, statistika s oknem, Allan přepínač metrik, Allan z `/api/raw`, model šumu, fázový šum, porovnání běhů, f(T), drift,
Q-Q, stárnutí OCXO z kódu DAC, kalkulátor holdoveru, panel smyčky, Vc×DAC, mapa překážek antény, sky plot,
kvalita GPS, prohlížeč chyb, zdraví linky FPGA, stally, A−B a A/B, limity s historií, self-survey, formuláře
(přes stávající `POST /api/scpi`), potvrzení změn.

## Fáze 4 – změny IPC (jedna dávka = jeden `IPC_VERSION` bump, flash OBOU bank)
CPU/zásobníky po úlohách, kalibrace TDC jako graf, verze obou jader + bitstreamu (řeší F-0337), interval A→B/šířka
pulzu/časy hran (SCPI `MEAS:TINT?`, `MEAS:PWID?`), generátor Si5356, statická IP. Sloučit do jedné změny struktury.

## Fáze 5 – služby na CM4 (každá zvlášť, nutné ověřit RAM)
`/metrics` (Prometheus), MQTT + Home Assistant, push do InfluxDB, NTP server stratum 1, přihlášení na relaci,
záznam vzdálených zápisů.

## Rizika
- RAM CM4 (15 kB): MQTT/NTP/Influx nejspíš nutí snížit `HTTPD_MAX_CONN` nebo uvolnit buffery; změřit před nasazením.
- Vzdálené zápisy: zachovat `web_ctrl_en`, Basic Auth, hlavičku `X-GPSDO`.
- Nálezy F-0335..F-0340 jsou nezávislé a zůstávají otevřené (F-0337 se vyřeší ve fázi 4).

## Stav (2026-12-15, konec sezení) -- vse ⬜ neoverene na HW ani v prohlizeci
Hotovo a commitnuto: faze 1 (`97cae20`), faze 2 zaklad (`180f128`: sekce, zalozky #sekce, paleta Ctrl+K, klavesy 1-8,
pilulky -> sekce), karta STAV PRISTROJE (`686df34`, `aa4eeed`: skore zdravi, duvody, pas stavu smycky, udalosti),
rezim tabule `#tabule`/klavesa T + vysvetlivky u 12 karet (`663d76e`), `GET /metrics` Prometheus (`c01571b`).
Nehotovo: spodni lista a zalozky jsou jen CSS (neoverene na telefonu); kresleni jen aktivni sekce; klavesy R/G/C;
temata/format cisel; jedno SSE; cela faze 3 (grafova komponenta, Allan z /api/raw, model sumu, f(T), stari OCXO,
mapa prekazek...); faze 4 (IPC); z faze 5 zbyva MQTT, Influx, NTP, relace, zaznam zapisu.
CM4 neflashovana -> nic z toho dosud nebezelo na desce (flash banky 2 + power-cyklus; IPC se nezmenilo).

## Stav (2026-12-15, pozdeji) -- CM4 nahrana (bank 2), deska po power-cyklu, prohlizec neoveren
Pribylo: klavesy R/G/C, filtr chyb, kalkulator holdoveru (`hold_test`), pruh PRISTROJ NEODPOVIDA, kontrastni tema (H),
robustni skala grafu kmitoctu (percentily), vetsi pismo a hodnoty, GPS ctvercovy sky plot + souhrn souhvezdi,
zalozky s ikonami a znackou zdravi, bohatsi grafika karet (`e476ee3`).
Zbyva: faze 3 (MDEV/HDEV v detailu, sdilena grafova komponenta, Allan z /api/raw, model sumu, f(T), stari OCXO, mapa
prekazek), faze 4 (IPC bump, flash obou bank), faze 5 (MQTT, Influx, NTP, relace, zaznam zapisu), kresleni jen aktivni sekce, jedno SSE.

## Stav (2026-12-15, vecer) -- obe banky nahrane (IPC v33), SPA 83,5 kB gzip, browser neoveren
Hotovo navic: IPC v33 blok `ext` (verze CM7/CM4/bitstream, CPU+zasobnik tasku) -> `/api/sys`, karta VERZE A ZATIZENI, metriky tasku;
velky kmitocet + dvoukanal v MERENI (`big_test`); 4. vzhled FOSFOR, 5. PAPIR; karta ZOBRAZENI (pismo A-/A++, hustota,
tema podle casu, barvoslepost, animace); budiky (OCXO, Vc, RF, rezerva DAC); tri velka cisla v tabuli; citelnejsi STAV PRISTROJE.
Overeno na desce po flashi obou bank: `/api/sys`, `/metrics`, IPC 33, stranka 200 gzip. Nezkouseno v prohlizeci.
Nehotovo: MEAS:TINT?/PWID?, Si5356 generator, staticka IP, graf kalibrace TDC (IPC faze 4); MQTT+HA, Influx, NTP, relace, zaznam zapisu (faze 5);
heatmapa, canvas, vlastni usporadani karet, mini grafy v hlavickach, kruhovy graf druzic, vodoznak min/max, plynule cislice, lazy-load detailu.
Pozn.: commit 16ce228 omylem obsahuje i web soubory a IDE .settings (pridano `git add -A`).

## Stav 2026-12-15 (odpoledne)

- Zalozka DVOUKANAL hned za PREHLEDEM (jen karta Velky kmitocet, kmitocty A/B pod sebou pres celou radku, tabulka dvojkanalu uvnitr).
- Allan vedle spektrogramu, mensi hlavni kmitocet, teploty s puvodnim sloupcem os.
- Ovladani mereni (RUN/STOP, BRANA, VSTUP, KANALY) v hero pod kmitoctem; zbytek zustal v karte OVLADANI.
- GPS: kruhovy graf souhvezdi; budik KVALITA GPSDO.
- Chybi: heatmapa, mini grafy v hlavickach, vodoznak min/max, plynule cislice, drag karet, canvas; faze 4 (MEAS:TINT?/PWID?, Si5356, static IP, TDC graf), faze 5.
- Vzhled stale nevidet v prohlizeci (rozsireni Chrome nepripojene).

## Zaverecna revize ergonomie (2026-12-15 vecer)

- Vzhled poprve overen snimky: headless Edge nad deskou 10.0.0.106 (desktop 1400 px, mobil 390 px pres
  CDP Emulation.setDeviceMetricsOverride, svetle tema). Pozor: `msedge --screenshot` fotí hned po nacteni
  a animace/prechody zamrzne (karty vypadaji vybledle, vybrana tlacitka bez barvy) -> fotit s
  `--force-prefers-reduced-motion`; okno headless Edge ma minimalne ~490 px, mobil jen pres emulaci.
- Poradi karet po zalozkach: PREHLED kmitocet+ovladani, graf, stav, budiky | DVOUKANAL velky kmitocet |
  MERENI statistika/nejistota/histogram, drift+odchylka, math | STABILITA allan+spektrogram, fazovy sum |
  GPSDO smycka+Vc, holdover/kalkulator/reference | GPS konstelace, kvalita v case + cas |
  SYSTEM aktualni hodnoty, grafy v case, linka/RF/verze/stav, log | NASTAVENI zobrazeni (vc. vzhledu), pristup.
- Na 390 px zadna zalozka nepretika (kontrola scrollWidth == clientWidth).
