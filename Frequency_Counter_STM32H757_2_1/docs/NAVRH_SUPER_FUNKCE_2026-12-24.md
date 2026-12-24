# Návrh: osm výjimečných funkcí (výběr uživatele 2026-12-24)

> **Stav:** návrh, nic z toho není v kódu. Úkoly: `../../STATUS.md` #460–#468.
> **Důkazy:** „změřeno" = spočteno ze záznamů v repu; „odhad" a `HYPOTÉZA` ověřit na desce.
> Stav implementace a návod k použití: `SUPER_FUNKCE.md` (2026-12-24).
> Skripty: `audit/data/2026-12-24_gcov.py`, `audit/data/2026-12-24_holdover_emulace.py`.

## 1. Pořadí a závislosti

| Krok | Funkce | Kde | Práce | Závisí na |
|---|---|---|---|---|
| 1 | Měření pod vlastní podlahou (#460) | CM7 + web | střední | nic, metoda ověřena na datech |
| 2 | Strážce GPS (#464) | CM7 | střední | nic |
| 3 | Časová razítka v UTC (#465) | CM7 + web | malá až střední | nic |
| 4 | Samoučící holdover (#463) | CM7 | velká | týdny nepřerušeného záznamu ve stavu LOCK |
| 5 | Kalibrační list (#462) | CM4 web + CM7 | střední | lepší po krocích 1 a 4 |
| 6 | Analyzátor modulace (#461) | CM7, později FPGA | 1. etapa střední | dlouhé záznamy chtějí místo ve FPGA (#425) |
| 7 | Porovnání hodin na dálku (#466) | skript na PC, pak CM4 | střední | druhý přístroj |
| 8 | Ionosférický monitor (#467) | HW + web | velká | přijímač, výběr stanice |

Sběr dat pro krok 4 může běžet souběžně se vším ostatním, ale každé nahrání firmwaru ho přeruší.

## 2. Měření pod vlastní podlahou (#460)

**Princip:** tentýž signál jde přes rozbočovač do A i B. Šum obou TDC je z velké části nezávislý, takže se v kovarianci
rozdílů (Groslambertova kovariance) zprůměruje; zůstane, co mají kanály společné, tedy zdroj proti referenci.

**Změřeno na záznamech (odmocnina z |kovariance| proti běžné ADEV kanálu A):**

| Záznam | τ | ADEV A | kovariance | zlepšení |
|---|---|---|---|---|
| Si5356 CLK2/CLK4, 10 000 040 Hz, 1 h | 0,25 s | 1,8·10⁻¹¹ | 2,1·10⁻¹² | 8× |
| totéž | 1 s | 7,9·10⁻¹² | 1,6·10⁻¹² | 5× |
| totéž | 4 s | 3,8·10⁻¹² | pod nejistotou odhadu (~5·10⁻¹³) | nejméně ~7× |
| externí GPSDO, 15 min | 0,25 s | 6,2·10⁻¹¹ | 2,7·10⁻¹¹ | 2,3× |
| externí GPSDO, 9 h | ≥ 0,25 s | 6·10⁻¹⁰ a víc | stejné | žádné, šumí zdroj |

**Meze:** nepomůže proti tomu, co je oběma kanálům společné: OCXO, Si5356 a přeslech A–B. U signálu téměř soudělného se
100 MHz (záznam 2026-11-02) vychází kovariance i záporná; to se musí označit jako neplatné, ne zobrazit jako stabilita.

**Kde:** vzorky A i B z téhož hradla už jsou v `sdram_log` (`fa_uhz`, `fb_uhz`). Akumulátor součinů vedle pyramidy ADEV,
v okně ALLAN čtvrtá volba `A×B` s pásem nejistoty. Druhá etapa: křížové spektrum pro fázový šum (dnes do 0,5 Hz, ze segmentů 25 ms do 20 Hz).

**Hotovo, když:** na CLK2/CLK4 vyjde na desce totéž co skriptem a u nesouvisejících zdrojů kovariance klesá k nule.

## 3. Analyzátor modulace (#461)

Kmitočet v čase, histogram a spektrum odchylek, doba ustálení, zdvih FM. Navazuje na #48 a #66.

| Rozsah | Zdroj dat | Stav |
|---|---|---|
| krok 25 ms, bez mrtvé doby, hodiny | záznamy segmentů (`seglog`) | data jsou |
| 512 po sobě jdoucích hran | RAW_CAPTURE | data jsou; u 10 MHz jen ~51 µs, s předděličkou 16 ~0,8 ms |
| ~1–25 ms mezi tím | – | **díra**: chce ve FPGA záchyt každé N-té hrany nebo hluboký RAW |

Rozlišení kmitočtu mezi dvěma značkami je zhruba 28 ps / Δt (20 ps na značku): 3·10⁻⁵ pro 1 µs, 3·10⁻⁸ pro 1 ms.
**1. etapa** využije jen to, co už FPGA posílá, plus spouštění (kmitočet překročí mez). **2. etapa** = záchyt každé N-té
hrany; bitstream s hlubokým RAW (`-DDEEP_RAW`) časováním neprošel (#346).

## 4. Kalibrační list na tlačítko (#462)

Průběh: kontrola přístroje (selftest, stav kalibrace TDC, LOCK) → měření zvolené délky → list. Obsah: identifikace
přístroje a zdroje, odchylka, ADEV/MDEV s pásmy, stárnutí a vliv teploty (jen při průkazném prokladu), rozpočet
nejistoty k = 2, návaznost na GPS, podmínky, verze FW a FPGA. Web stránka pro tisk do PDF, data i jako CSV a JSON.

⚠️ List musí říkat, že jde o vlastní měření s návazností přes GPS, **ne o akreditovanou kalibraci**. Když podmínky
neplatí (HOLD, výpadek, rekalibrace během měření), vypíše se to na první straně.

## 5. Samoučící holdover (#463, rozšíření prioritního #303)

**Zjištění:** holdover jde vyhodnocovat bez odpojení antény. Z posunu kódu DAC ve stavu LOCK je vidět, o kolik by OCXO
ujel, kdyby kód zůstal stát: `x_hold = (x − x0) − K·∫(kód − kód_hold) dt`.

**Emulace ze čtyř nocí (efektivní chyba času, K = 3,85·10⁻¹¹/LSB):**

| Bez GPS | drží poslední kód | přímka z posledních 2 h |
|---|---|---|
| 1 h | 42–92 ns | 67–120 ns |
| 2 h | 0,10–0,30 µs | 0,13–0,31 µs |
| 4 h | 0,26–0,76 µs | 0,20–1,26 µs |

- Model z datasheetu (scénář B) čekal 1 µs už za 54 min; ve čtyřech nocích je OCXO řádově lepší.
- 🔴 **Jednoduchá předpověď přímkou výsledek většinou zhorší.** Za 4 h pomohla jen v jedné noci ze čtyř, jinde chybu
  zvětšila až ~4×. Krátký trend kódu je hlavně šum smyčky a teplota, ne stárnutí.
- Omezení: čtyři noci, klidná místnost, překrývající se starty (u 4 h jen 3–126), smyčka s τ 1000 s zpožďuje. Dny a týdny neověřeny.

**Návrh:** stavový model (stárnutí + teplota OCXO + náhodná procházka) z datalogu, doba učení ve dnech. Každou hodinu
se sám zpětně ověří emulací; **předpověď se použije, jen když prokazatelně poráží držení kódu.** Displej ukáže odhad
chyby v ppb (rozhodnutí uživatele 2026-10-16) i v µs, obojí ze změřených zpětných zkoušek.
**Hotovo, když:** skutečný výpadek (odpojená anténa) skončí uvnitř udávaného pásma.

## 6. Strážce GPS (#464)

| Znak | Zdroj | Co pozná |
|---|---|---|
| skok nebo ujíždění 1PPS proti OCXO | smyčka, historie po 1 s | podvržený čas; rychleji než ~0,1–0,3 µs/h (z emulace výše) |
| změna polohy proti uložené | self-survey | podvrženou polohu |
| nezvykle silné a stejně silné družice | GSV (C/N0) | typický znak jednoho vysílače |
| pokles C/N0 všech družic naráz | GSV | rušení |
| indikátor rušení a AGC | UBX-MON-HW | rušení; ⬜ `HYPOTÉZA`: rozsah polí u NEO-7M ověřit v protokolu u-blox 7 a na modulu |

Rozhodnutí z více znaků: PODEZŘENÍ (zápis, amber) → NEDŮVĚRA (smyčka do HOLD, alarm, webhook, uložený úsek dat).
Návrat až po čase v klidu. **Mez:** velmi pomalé podvržení, menší než nejistota OCXO, nepozná.
Základ je hotový: smyčka už odchází do HOLD při špatné kvalitě GNSS (`gp_gnss_step`).

## 7. Časová razítka v UTC (#465)

FPGA razítkuje A, B i 1PPS na jedné ose, `fpga ev` už ukazuje čas od 1PPS. Chybí přiřazení k sekundě UTC (z RTC/NMEA,
křížová kontrola s UBX-TIM-TP), oprava sawtooth, zpoždění kabelu, trvalý zápis a export.

- Rozlišení TDC ~20 ps; o přesnosti rozhoduje GPS: po opravě sawtooth rozptyl ~63 ns² (~8 ns), smyčka to dál průměruje.
- ⚠️ Absolutní posun přijímače a antény změřen není, takže absolutně počítat s **desítkami ns**, dokud se nezkalibruje.
- Mez dnešního FPGA: 1–2 přesné hrany za 25 ms a kanál, tedy ~40 událostí/s.
- Každé razítko nese stav smyčky a nejistotu; ve stavu HOLD nejistota roste podle kap. 5.

## 8. Porovnání hodin na dálku (#466)

Každý přístroj ukládá po 1 s fázi OCXO − GPS. Rozdíl dvou řad z téže doby zruší společnou část chyb GPS a zůstane rozdíl
obou OCXO. NEO-7M nedává měření po družicích, takže je to „řešení proti řešení", ne plný metrologický common-view.

1. **Skript na PC** nad exportem dvou přístrojů; první zkouška vedle sebe na jedné anténě (ukáže vlastní podlahu metody).
2. Teprve pak přenos přes MQTT a karta na webu.

⚠️ Soukromí: posílat jen čas, fázi, stav a kvalitu, **nikdy polohu antény**.

## 9. Ionosférický monitor (#467)

Vzor je HamSCI Grape: jednoduchý přijímač s oscilátorem z GPSDO 1 kHz pod nosnou; ze záznamu se čte Dopplerův posun.
U nás by oscilátor dal volný výstup Si5356 a nízkou mezifrekvenci změřil čítač.

- Otevřené: čítač potřebuje čistý signál, slabá nosná v šumu spouštění rozhodí. Než se navrhne HW, zkusit záznam
  z existujícího přijímače; pravděpodobně bude vhodnější úzkopásmové zpracování vzorků než počítání průchodů nulou.
- Stanice: vybrat poslechem. RWM (4996/9996/14996 kHz) je uvedena v přehledu BIPM za rok 2025, dnešní vysílání jsem neověřil.
- Zapojení se předloží až po ověření z datasheetů a výpočtu.

## 10. Zařazeno jen do TODO

**Přístroj, se kterým mluvíš (#468):** MCP server v přístroji. Nejdřív most na PC nad stávajícím SCPI a web API,
jen pro čtení; ovládání za heslem jako dnes. DMTD přídavek zůstává jako #58.

## Zdroje mimo repozitář

- Groslambertova kovariance a šum čítačů: arXiv 1810.01530, arXiv 1904.05849
- u-blox 7 Receiver Description, Protocol V14 (UBX-MON-HW)
- HamSCI Grape 1: HardwareX 11 (2022) e00289; data.mendeley.com/datasets/nbbhy2yxmz
- BIPM Time signals 2025 (RWM)
