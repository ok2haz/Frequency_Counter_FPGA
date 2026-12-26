# Využití pamětí: vnitřní flash, vnější flash, SD karta a RAM jádra CM4 (2026-12-26, v1.5.33)

Zadání uživatele: *„Udělej analýzu a optimalizuj využití. Doporuč možné kroky, nebo kroky k ponechání stavu. Cílem je zlepšení stavu.“*
Upřesnění: *„hlavně využití flash CM7 + CM4 a externí flash“*, *„+SD“*, *„optimalizuj počet zápisů do flash a na SD, ať se maximalizuje jejich životnost“*.
Deska rev. 2.1, výchozí stav v1.5.32 (`93f39cf`). STATUS #491–#503, lekce L-0359–L-0366.

## 1. Výsledek

| Co | Před (v1.5.32) | Po (v1.5.33) | Jak |
|---|---:|---:|---|
| Flash CM7 (banka 1, 1 MB) | 854 888 B, **81,5 %** | 774 780 B, **73,9 %** | písma −65,6 kB, knihovna C −16,5 kB (a +2 kB za opravy z kap. 3 a 4) |
| Volné místo v bance 1 | 189 kB, ~7 týdnů růstu | 267 kB, ~11 týdnů růstu | růst ~26 kB/týden (28. 11. → 24. 12.) |
| Flash CM4 (banka 2, 1 MB) | 224 116 B, 21,4 % | 224 484 B, 21,4 % | beze změny |
| **Zásobník CM4** | **3 864 B, z toho volných 552 B** | **28 564 B, volných 25 276 B** | nepoužívaný fond bufferů lwIP (24,7 kB) |
| Web, historie 7 dní (celý graf) | ~5,5 s (4 díly po 1,38 s) | 1,5 s | dávkové čtení vnější flash |
| Web, historie 30 dní (dnes v ní je 5,4 dne dat) | 1,8 s, obálka min/max jen ze 43 % záznamů | 1,25 s, obálka ze všech záznamů | totéž |
| **Mazání oblasti nastavení ve vnější flash** (záruka 100 tis. na sektor) | **540 na sektor a den, vydrží ~půl roku** | řádově 1 na sektor a den, stovky let | vodotisk zrcadla se neukládá s každým záznamem (#502) |
| **Zápisy na SD kartu** | ~17 000 malých zápisů denně | nejvýš ~270 denně, po blocích (změřeno 12 za první hodinu) | zrcadlo 1× za hodinu (#503) |
| Export celého logu na SD (46,8 tisíce záznamů) | 10,8 s, občas chyběl záznam | **2,9 s, úplný** | pevná pozice čtení, zápis po 32 kB (#501) |

Obraz na displeji se nezměnil: všech 12 písem je po rozbalení shodných pixel po pixelu, 10 z 12 vyfocených oken je na desce shodných
do posledního bodu (zbylá dvě se liší jen v hodinách a měřeném napětí).

## 2. Vnitřní flash CM7: co v ní je

Skutečný obsah po úpravách (`python tools/mem_report.py`, součet sedí s obrazem na 0,1 %; celá tabulka `docs/PAMET_FUNKCI.md`):

| Část | kB | % banky |
|---|---:|---:|
| Okna displeje (`app_gpsdo.c`) | 130 | 12,7 |
| Písma | 126 | 12,3 |
| Čítač FPGA + smyčka GPSDO + metrologie | 117 | 11,4 |
| Konzole UART, benchmark, snímky | 110 | 10,7 |
| HAL ST | 42 | 4,1 |
| Hlavní obrazovka + statistika | 41 | 4,0 |
| SCPI + rozhraní mezi jádry | 40 | 3,9 |
| Datalog + SD karta (FatFs) | 32 | 3,1 |
| Knihovna C a matematika | 24 | 2,3 |
| Ostatní (senzory, FreeRTOS, úložiště, USB, GPS, kreslení, start) | 94 | 9,2 |
| **Volno** | **267** | **26,1** |

⚠️ Starší přehledy (`PAMET_FUNKCI.md` do dneška) měly součet o 80–100 kB vyšší než obraz: linker sloučené textové konstanty připíše
prvnímu souboru a skript je u ostatních počítal znovu (L-0364). Texty jsou 100 kB z celého obrazu.

### 2.1 Písma: bezeztrátové zhuštění (194,2 → 128,6 kB)

Generátor `gen_fonts.js` navíc:
1. ořezává znaky na těsný obdélník (posun nese tabulka),
2. znaky s diakritikou skládá z dílů: `Č` = `C` + háček. Díl smí být jen takový, kde se inkoust nepřekrývá, takže průhledné kreslení
   dá stejný výsledek,
3. shodné i překrývající se úseky bitmap ukládá jednou,
4. záznam znaku má 10 B místo 16 B (`prim_glyph_t`).

Ztráta kvality žádná: zůstaly 4 bity na bod, všechny velikosti i celá sada znaků (řečtina, indexy, šipky). Hlídá to `tools/font_check.py`
(porovná každý znak se zvolenou starší verzí z gitu bod po bodu, včetně šířky a posunu); spouštět po každém přegenerování.

### 2.2 Knihovna C: −16,5 kB za osm míst v kódu

`strtod`, `sscanf`, `pow` a `powf` používalo jen pár řádků (čtení čísel v konzoli, mocniny deseti). Linker kvůli nim bere převody na
libovolnou přesnost a tabulky. Nahrazeno: `uart_dec` a `strtoul` v `freertos_task_uart.c`, `pow10i.h` (největší relativní odchylka 8,9·10⁻¹⁶,
host test `tests/host/t_pow10i.c`). `tools/audit.py` nově hlásí, když se některá z těchto funkcí do obrazu vrátí.

### 2.3 Zkoušeno a nepoužito

| Možnost | Úspora | Proč ne |
|---|---:|---|
| Přepínače překladače (`-Oz`, `-fno-math-errno`, `-fno-schedule-insns2`, `-fno-data-sections`) | 0 / 1,0 / 1,0 / 3,1 kB | zisk pod 0,3 %, `-fno-data-sections` navíc zhorší hledání mrtvých dat |
| Optimalizace při linkování (LTO) | 21,7 kB | mění spotřebu zásobníku a vypne kontroly po souborech; dnes není potřeba |
| Komprese textů | max. ~50 kB teoreticky | 3 609 krátkých textů (jen 5 delších než 200 B), rozbalování by zdrželo každý výpis |
| Slučování velikostí písem, méně bitů na bod, vynechání řečtiny | 20–60 kB | zhorší zobrazení; rozhodnuto dřív nedělat |

## 3. Vnější flash (W25Q512, 64 MB)

| Oblast | Od | Velikost | K čemu |
|---|---|---:|---|
| Nastavení | `0x0000000` | 64 kB | uložené nastavení, střídání sektorů |
| Kalibrace | `0x0010000` | 64 kB | kalibrace AD8307, dělič, VBAT, TDC |
| Sestavy | `0x0020000` | 64 kB | 8 profilů nastavení |
| **Datalog** | `0x0030000` | **21,3 MB** | záznam 32 B každých 10 s, kruh na 80,7 dne; dnes 46,6 tisíce z 697 tisíc |
| Letový zapisovač | `0x1575000` | 256 kB | 60 s před poruchou |
| Test paměti | `0x15B5000` | 32 kB | jen `membench` |
| Záznam chyb | `0x15BD000` | 256 kB | trvalý log událostí |
| Učení holdoveru | `0x15FD000` | 64 kB | stárnutí a teplota OCXO |
| **Volno** | `0x160D000` | **41,9 MB (65 %)** | |

Čtení jde ~4,5 MB/s (limit je obsluha procesorem, ne čip).

### 3.1 Životnost (záruka 100 000 mazání na sektor, datasheet W25Q512JV, s. 6)

Rozhoduje počet mazání, ne objem dat: i změna jediného bajtu nastavení smaže celý sektor 4 kB.

| Oblast | Co ji přepisuje | Mazání na sektor | Vydrží |
|---|---|---:|---:|
| Nastavení, **před** | vodotisk zrcadla na SD s každým záznamem (8 640× denně do 16 sektorů) | **540 za den** | **~185 dní** |
| Nastavení, **po** | vodotisk 1× denně, kód DAC jen při změně ≥ 8 LSB, zásahy uživatele | řádově 1 za den | stovky let |
| Učení holdoveru | 1× za hodinu do 16 sektorů | 1,5 za den | ~180 let |
| Datalog | kruh 80,7 dne | 1 za 80 dní | neomezeně |
| Záznam chyb, zapisovač, kalibrace, sestavy | jen při události | zanedbatelné | neomezeně |

**Škoda nevznikla:** na desce je po třech měsících 17 774 zápisů nastavení, tedy 1 110 mazání na sektor, **1,1 % životnosti**. Zrcadlo tedy
většinu té doby nezapisovalo. Přesné místo v souboru na SD si zrcadlo při otevření stejně čte z konce souboru, uložená hodnota je jen záloha.
Kód DAC slouží k obnově po zapnutí; 8 LSB = 3·10⁻¹⁰, méně než odchylka OCXO po studeném startu.

`status` nově ukazuje mazání od startu po oblastech a odhad, kdy by nejzatíženější oblast dosáhla záruky (pod 20 let varuje).

### 3.2 Opravené vady

- **Čtení historie pro web** bralo záznamy po jednom, na každý vlastní příkaz a zámek. Souvislé úseky se teď čtou po 64 (`datalog_visit_try`).
  Díl 7denního grafu 1,38 → 0,45 s, díl 30denního 1,8 → 1,25 s a místo vzorkované obálky (43 % záznamů) je úplná.
  Zátěž úlohy `defaultTask` při nepřetržitém čtení 27 %.
- **Závod o společný buffer** (#492): `datalog_read_bulk` pouštěl zámek před rozbalením záznamů. Jiná úloha mohla buffer mezitím přepsat a
  kontrolní součet by to nepoznal. Rozbaluje se pod zámkem.
- **Počet záznamů v 16 bitech** (#493): rozhraní mezi jádry by od 65 536 záznamů (~za 2 dny) hlásilo na webu špatný počet.

Ověření čtení: `tests/host/t_datalog_hist.py` (kód vyjmutý ze zdroje, přetočení kruhu, vadné záznamy, obsazená flash, porovnání s výpočtem
hrubou silou, zápis během čtení, výpadky karty; 17/17 schválných chyb zachyceno).

## 4. SD karta

| Co | Stav |
|---|---|
| Karta | 30,4 GB, FAT32, obsazeno ~0,2 GB (0,7 %, hlavně snímky obrazovky) |
| Rychlost | zápis 5,9–6,5 MB/s, čtení 11,5–12,2 MB/s |
| Průběžné zrcadlo datalogu `GPSDOLOG.CSV` | 81 B na záznam = 0,7 MB za den = **0,26 GB za rok**; místo na víc než 100 let |
| Export celého logu `GPSDOnnn.CSV` | 2,9 s (dřív 10,8 s) |
| Další | snímky obrazovky, test karty |

**Role:** vnější flash je hlavní úložiště a vyrovnávací paměť na 80 dní, karta je dlouhodobý archiv čitelný v počítači. Přístroj měří a
zaznamenává dál i bez karty; co chybí, dopíše po jejím vložení.

**Opraveno (#501):** export i zrcadlo četly záznamy podle pořadí od nejnovějšího. Když během čtení přibyl nový, pořadí se posunulo a jeden
záznam v souboru tiše chyběl. Na desce to ztratilo záznam ve 3 ze 4 výpisů, pokaždé jiný; po opravě v žádném z pěti, včetně dvou celých logů.
Starší soubory na kartě proto mohou mít ojedinělé mezery; záznamy mladší než 80 dní jsou v přístroji a nový export je má všechny.

**Životnost (#503):** zrcadlo zapisovalo každých 10 s dva sektory (konec souboru a adresář), tedy ~17 000 zápisů denně. Kolik takový zápis
uvnitř karty opravdu přepíše, výrobce neuvádí [HYPOTÉZA: až celý blok, řádově desítky kB až MB], proto je jistější zapisovat málo a po větších
celcích. Teď jde na kartu 1× za hodinu jeden blok ~30 kB. Bez ztráty dat: do té doby je drží vnější flash, i při vytažení karty nebo výpadku
napájení. Tlačítko ODPOJIT i `sd unmount` dopíšou zbytek hned, stejně `datalog mirror sync`. Počet zápisů ukazuje `status`.

## 5. Vedlejší nález: zásobník CM4 (#494)

Při kontrole pamětí vyšlo, že RAM jádra CM4 je plná z 97 %. CM4 nemá operační systém; jeho jediný zásobník je to, co zbude za proměnnými:
**3 864 B**, zatímco dokumentace počítala se 43,9 kB (stav ze září). Změřená hloubka pod zátěží (web + SCPI, 7 000 dotazů) je **3 312 B**,
takže zbývalo **552 B**. Přetečení by tiše přepsalo proměnné sítě.

Příčina: výchozí nastavení lwIP drží 16 bufferů po 1,5 kB (`PBUF_POOL`), které tady nikdo nepoužívá, protože příjem má vlastní zásobu.
Ověřeno ve strojovém kódu: z 21 míst, která si buffer berou, o tenhle fond nežádá žádné. `PBUF_POOL_SIZE = 0` vrátilo zásobníku 24,7 kB.
Rezervu nově ukazuje `status` („CM4 zasobnik“), web (Verze a zatížení) a `/metrics`; velikost hlídá `tools/flash_budget.py`.

### RAM jádra CM7 (jen pro přehled, beze změny)

| Paměť | Obsazeno | Volno |
|---|---:|---:|
| Hlavní RAM (`RAM_D1`, 512 kB) | 479 764 B, 91,5 % | 43,5 kB |
| `SRAM1` (128 kB, sekce `.sram1_bss`) | 104 096 B, 79,4 % | 26,3 kB |
| Rychlá RAM (`DTCM_APP`, 64 kB, sekce `.dtcm_bss`) | 52 312 B, 79,8 % | 12,9 kB |
| SDRAM pro data programu (4 MB, sekce `.sdram`) | 1 133 536 B, 27,0 % | 2,9 MB |

Hlavní RAM je nejplnější, ale rezerva je vedle: až přesáhne 95 % (`flash_budget.py` upozorní), stačí přesunout velký buffer, který používá
jen procesor, do `SRAM1`.

## 6. Doporučené kroky

| # | Krok | Přínos | Cena a riziko | Kdy |
|---|---|---|---|---|
| 1 | **Rozdělit obraz CM7 do obou bank** (#497): horní půlka banky 2 (512 kB) pro písma, případně i konzoli, SCPI a SD | zkušební linkování: jen písma → banka 1 na **61,4 %**; vše uvedené → **45,8 %**, horní půlka banky 2 na 56 % | změna obou linker skriptů, CM4 omezit na 512 kB (dnes má 219 kB), upravit okno PAMĚŤ a nástroje; rychlost čtení je stejná | odloženo do 85 % (rozhodnutí uživatele 26. 12.; při dnešním tempu asi za měsíc) |
| 2 | **Ladicí konfigurace CM7: `-O0` → `-Og`** (#500) | ladění v CubeIDE bude zase možné: `-O0` má 1 196 kB (114 % banky, linkování selže), `-Og` 852 kB (81 %) | jedna volba v `.cproject`, v IDE Close → Open Project; vydávaného obrazu se netýká | ✅ hotovo (26. 12.) |
| 3 | **Kronika** (#498): 1 záznam za hodinu do 4 MB volné vnější flash | stárnutí OCXO (kód DAC), teploty, baterie a chyby za **~15 let**; datalog starší než 80 dní maže | ~2–3 kB kódu, nová oblast za učením holdoveru | kdykoli |
| 4 | **Sekundový záznam fáze a kmitočtu** (#498): 16 B/s do zbylých ~38 MB a odtud 1× za hodinu na SD | surová data pro ADEV: v přístroji **~29 dní**, na kartě **desítky let** (1,4 MB za den); dnes jen v RAM do vypnutí | ~3–4 kB kódu; opotřebení nevadí, sektor se smaže 1× za 29 dní | po kronice |
| 5 | Vyřadit starý protokol FPGA v2 a jeho emulátor | odhad 6–9 kB (nezměřeno) | ztratí se možnost vrátit starý bitstream | až bude v3 bez výhrad |
| 6 | LTO | 21,7 kB | viz 2.3 | jen kdyby krok 1 nestačil |

### Další nápady pro volných 41,9 MB vnější flash (velikost kódu nezměřena)

- **Aktualizace firmwaru po síti se zálohou minulé verze**: nový obraz se nahraje přes web do vnější flash (2 × ~1 MB), ověří kontrolním součtem
  a teprve pak přepíše vnitřní; předchozí verze zůstane jako návrat. Potřebuje kopírovací kód běžící z RAM a rozmyšlenou pojistku proti výpadku
  napájení (dnes je pojistkou ST-LINK).
- **Deník kalibrací**: dnes se pamatuje jen poslední kalibrace. Historie s datem, teplotou a hodnotami (stovky záznamů, desítky kB) dá do
  kalibračního listu doložený vývoj, ne jen poslední stav.
- **Záloha nastavení a kalibrace na SD** (na povel a po každé kalibraci, jeden malý soubor bez hesel): po výměně desky nebo čipu flash se
  přístroj obnoví z karty. Dnes žádná záloha kalibrace mimo přístroj není.

### Co ponechat, jak je

- **Písma ve vnitřní flash**, celou sadu znaků, velikosti i 4 bity na bod.
- **Vnější flash jen jako úložiště dat**, ne pro spouštění kódu nebo čtení písem: za běhu se do ní zapisuje a paměťově mapované čtení by se
  muselo při každém zápisu přerušovat; navíc má občasné chyby čtení (#415), které u dat zachytí kontrolní součet, u kódu ne.
- **Přepínače překladače** (`-Os`) a texty bez komprese.
- **SD jen jako archiv** přes souborový systém: datalog nepsat přímo na kartu (karta může kdykoli zmizet) a nezapisovat na ni častěji než
  1× za hodinu.
- **Rozložení vnější flash**: oblasti neposouvat, nové přidávat jen na konec (za `0x160D000`), jinak se ztratí datalog a záznam chyb.
- **5 HTTP + 4 SCPI spojení** na CM4; po uvolnění fondu je RAM na 78 %.

## 7. Hlídání do budoucna

- `scripts/build.sh` po každém překladu vypíše zaplnění flash obou bank, RAM a zásobník CM4, tempo růstu a odhad, na jak dlouho místo stačí
  (`tools/flash_budget.py`; upozorní nad 85 % flash a pod 8 kB zásobníku CM4). Při vydání verze `python tools/flash_budget.py --zapsat`.
- `tools/audit.py` hlásí návrat drahých funkcí knihovny.
- `tools/font_check.py` po každém přegenerování písem.
- `status` → `OPOTREBENI W25Q` a `OPOTREBENI SD`: počty mazání a zápisů od startu. Nová funkce, která něco ukládá, se tam hned projeví.

## 8. Co je ověřeno a co ne

| Ověření | Stav |
|---|---|
| Překlad obou jader, statický audit | ✅ 0 varování, 105 / 0 / 2 |
| Kreslení starých a nových písem na počítači (100 snímků: všechny znaky, ořez, průhlednost, cesta DMA2D) | ✅ shodné |
| Testy kreslicí knihovny s aktivními kontrolami | ✅ 4/4 |
| Deska po nahrání: selftest 16/16, FPGA v3 PASS, přeskočených znaků 0, podtečení displeje 0, chyb I²C 0 | ✅ |
| Zátěž procesoru proti v1.5.32 | viz kap. 9 |
| Studený start (odpojení napájení) | ⬜ čeká na uživatele |
| Přetočení kruhu datalogu na desce (~11. 3. 2027) | ⬜ zatím jen na počítači (#499) |

## 9. Zátěž procesoru: stará a nová verze

Podíl kreslicí úlohy (`UiTask`), obě verze měřené stejně dlouho po startu na téže desce:

| Okno | v1.5.32 | v1.5.33 |
|---|---:|---:|
| Hlavní obrazovka | 13,2–15,6 % | 14,8–15,8 % |
| Menu a detail čítače | 6,0–6,4 % | 6,0–6,4 % |

Rozdíl na hlavní obrazovce nedělá verze, ale to, jak rychle se mění čísla na kartách Offset, σ a Drift: při odchylce kolem 10⁻¹³ až 10⁻¹² se
poslední číslice mění skoro s každým krokem animace a karty se překreslí ~15× za sekundu místo ~4×. Stejnou hodnotu (15,6 % při 15,4
překreslení) ukázala i stará verze. Zhuštěná písma tedy procesor nezatěžují.
