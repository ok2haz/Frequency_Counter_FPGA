# Posudek: detektor LT5537 za BUF802 (28. 11. 2026)

> **Aktualizace téhož dne:** na přání uživatele je v A, B od v11 detektor **AD8307ARZ** (DC–500 MHz, 25 mV/dB, průsečík −84 dBm, +5V3); zapojení a rozsah v `ZAPOJENI.md`, list 7. Odstavce 1 (proč za BUF802) a 4 platí beze změny. Rozsah AD8307 na bufferu: −47,6 až +11,3 dBm (58,9 dB), na konektoru ×1 −47,4 až +11,5, ÷10 −28,2 až +30,7 dBm; strmost a průsečík nezávisí na kmitočtu do 100 MHz tak jako u LT5537 (DS: ±0,3 dB do 100 MHz, mírně hůř při 500 MHz). Číselné údaje níže se týkají LT5537.

Otázky: proč je detektor až za BUF802, bude měřit správně a jaký je rozsah měření. Podklad: datasheet LT5537 (5537fa), BUF802 (SBOS998E), schéma vstupního modulu v11, výpočet v jednom skriptu (čísla níže jsou z něj).

## 1. Proč za BUF802

1. **Vstupní uzel je vysokoimpedanční.** Před bufferem je 1 MΩ s děličem ÷10 (900 kΩ / 111 kΩ) nebo ×1. Odbočka 953 Ω / 49,9 Ω (≈ 1 kΩ) na tomto uzlu by dělič zatížila a rozladila (kompenzace 2,2 pF + trimr). Buffer s výstupní impedancí desítek ohmů je jediné místo, kde se dá signál odebrat bez zásahu do vstupu.
2. **Ochrana detektoru.** LT5537 snese 4 V špičkově diferenčně (≈ +22 dBm). Na výstupu bufferu drží signál clamp ±1,16 V (R187/R188, R189/R190), takže se na detektor nedostane víc ani při ±50 V na konektoru. Před bufferem by detektor potřeboval vlastní ochranu.
3. **Měří, co vidí komparátor.** Detektor ukazuje úroveň na vstupu komparátoru za dělením ÷10 / ×1 a za ziskem bufferu. To je veličina, která rozhoduje, jestli komparátor s danou hysterezí překlopí.
4. **Je před filtrem 97 kHz** (K105), takže filtr měření nezkresluje.

## 2. Bude měřit správně?

Ano pro **relativní úroveň sinusového signálu 10 MHz až 1 GHz**, absolutní správnost vyžaduje kalibraci po kmitočtu. Rozhodující body:

| Bod | Hodnota | Důsledek |
|---|---|---|
| Útlum odbočky | 953 Ω + (49,9 Ω ‖ 1,73 kΩ vstupu detektoru) → **−26,30 dB** (dokumentace uvádí −26,06 dB bez zátěže detektoru) | oprava +0,24 dB do kalibrace; na 1 GHz navíc vstupní kapacita 1,45 pF (~ −0,7 dB), v pásmu do 200 MHz zanedbatelná |
| Strmost podle DS (R1 = 33 kΩ, jako R703) | 20,3 mV/dB (100 MHz), 21,2 (200), 23,1 (400), 25,2 (600), 31,4 (1 GHz) | **strmost i průsečík závisí na kmitočtu** (−95 dBm při 100 MHz, −94 dBm při 200 MHz, −80 dBm při 1 GHz). Firmware musí použít kalibraci podle změřeného kmitočtu (ten čítač zná). Jedna konstanta 20 mV/dB by u 1 GHz dala chybu ~ 0,7 V na rozsahu 61 dB. |
| Tvar signálu | detektor odpovídá amplitudě základní harmonické | u obdélníku ukazuje přibližně o 2 dB víc než ekvivalentní sinus; „dBm“ je ekvivalent sinusu |
| Teplota | 0,004 až 0,026 dB/°C podle kmitočtu | při změně o 20 °C ≤ 0,5 dB |
| Hodnota C703 2,2 µF | DS: dolní mez „od 2,8 kHz“ (tab. 3 návrhu) | pod 10 MHz jsou parametry mimo tabulku DS (strmost 19,6 mV/dB při 10 MHz); úroveň označit jako orientační |
| Stejnosměrná složka | detektor je AC vázaný | DC a pomalý průběh měří prahový sweep komparátoru (viz `FIRMWARE.md`) |

Odhad přesnosti po kalibraci na jednom kmitočtu: ±1 až ±2 dB v celém rozsahu, lépe v blízkosti kalibračního bodu. Hodnoty „±1 dB / ±3 dB“ z DS (83,5 / 90,3 dB dynamiky při 200 MHz) platí pro samotný detektor v testovacím zapojení, ne pro celý řetězec.

## 3. Rozsah měření

Spodek omezuje citlivost detektoru, vršek clamp BUF802.

* **Na vstupu detektoru:** −76,4 dBm (citlivost DS při 200 MHz, ±3 dB) až −15,0 dBm (clamp). DS dovoluje monotónní výstup až do +14 dBm, rezerva 29 dB, detektor se tedy nepřebudí.
* **Na výstupu bufferu** (ekvivalent v 50 Ω, tj. 0 dBm = 224 mV rms): **−50,1 dBm (0,70 mV rms) až +11,3 dBm (820 mV rms), 61,4 dB.**
* **Na konektoru** (dělení ÷10: 111 kΩ / 1011 kΩ = 0,1098, zisk hlavní cesty bufferu 0,978, tedy 0,1074 = −19,4 dB):

| Režim | Dolní mez | Horní mez |
|---|---|---|
| ×1 (50 Ω nebo 1 MΩ) | −49,9 dBm (0,71 mV rms) | +11,5 dBm (0,84 V rms) |
| ÷10 | −30,7 dBm (6,5 mV rms) | +30,7 dBm (7,6 V rms) |

Výstupní napětí detektoru: 0,37 V (dolní mez) až 1,67 V (horní mez), pod mezí VCC − 0,6 = 2,7 V a v rozsahu ±4,096 V ADS1115.

**Souvislost s komparátorem:** hystereze 3,5 mV (S1) vyžaduje na bufferu nejméně −45,1 dBm, tedy detektor −71,4 dBm. To leží uvnitř lineární oblasti, takže detektor ukáže i signál, na kterém komparátor už nepřeklápí (16 mV: −31,9 dBm, 55 mV: −21,2 dBm na bufferu).

## 4. Omezení a doporučení

1. **Detektor neodliší přebuzení nad clampem.** Nad +11,5 dBm (×1) resp. +30,7 dBm (÷10) výstup jen saturuje. Přepnutí na ×1 proto vždy po změření v ÷10 a ochrana 50 Ω nad +24 dBm (K102) se hlídá v ÷10, kde je rezerva 6,7 dB pod clampem. To už je zapsáno v `FIRMWARE.md`.
2. **Tvar odbočky nechat.** Slabší útlum by zvýšil citlivost, ale ta už je pod mezí, kdy komparátor překlápí (−71 dBm na detektoru proti −76 dBm), a zvětšila by zátěž bufferu. Beze změny.
3. **Kalibrační tabulka v EEPROM po kmitočtech** (např. 10, 50, 100, 200, 400 MHz): strmost a průsečík, referenční sinus z generátoru; K_CAL (hodiny Si5356, obdélník) poslouží jen k relativní kontrole a ke kalibraci rozdílu kanálů.
4. **Zisk bufferu** závisí na zátěži (DS: 0,97 až 0,99 pro 200 Ω, 0,95 až 0,97 pro 50 Ω). Zátěž tvoří odbočka 1 kΩ, filtr a komparátor, takže ≈ 0,978; do kalibrace zahrnout jako konstantu dělení.
5. **Kanály C a D** mají vlastní detektor AD8317 (1 MHz až 10 GHz, strmost 22 mV/dB, rozsah −50 až 0 dBm na vstupu, RTADJ 18 kΩ pro 50 až 900 MHz). Posudek se jich netýká.

## 6. AD8307 místo LT5537 (v11, 28. 11. 2026)

Podklad: datasheet AD8307 rev. B (zrcadlo, `OBVODY.md`), zapojení v `ZAPOJENI.md`, list 7. Čísla pocházejí z tabulky datasheetu, neměřená.

| Veličina | Hodnota | Poznámka |
|---|---|---|
| Kmitočet | DC až 500 MHz | A, B jedou do 200 MHz přímo a ÷4 do ≈ 350 MHz → stačí |
| Strmost, průsečík | 25 mV/dB, −84 dBm (sinus, 50 Ω) | téměř nezávislé na kmitočtu do 100 MHz: ±0,3 dB v centrální části rozsahu, mírně horší k 500 MHz |
| Rozsah detektoru | −75 až +17 dBm (92 dB), výstup 0,25 V (−74 dBm) až 2,5 V (+16 dBm) | jednostranný vstup: +16 dBm při 5 V (VPS = +5V3) |
| Odbočka z bufferu | 332 Ω + (49,9 Ω ‖ 1,1 kΩ) = −18,0 dB (původně 953 Ω, −26,4 dB; změna 28. 11.) | vstup 1,1 kΩ ‖ 1,4 pF (diferenčně) |
| Rozsah na vstupu detektoru | −74 až −6,7 dBm | shora clamp BUF802 (+11,3 dBm na bufferu), zdola 0,25 V |
| Rozsah na bufferu | **−56,0 až +11,3 dBm (67,3 dB)** | dřív 61,4 dB u LT5537 |
| Rozsah na konektoru | ×1: −55,8 až +11,5 dBm; ÷10: −36,6 až +30,7 dBm | |
| Výstup | 0,25 až 1,72 V, zdroj 12,5 kΩ | ADS1115 PGA ±4,096 V, vstup do VDD + 0,3 V ✓ |
| Odezva | pól 12,5 kΩ × 10 nF = 1,3 kHz (≈ 125 µs) | pro sweep a ruční čtení dost |
| Horní propust vstupu | 1/(π · 1,1 kΩ · 100 nF) = 2,9 kHz | pod ní jen prahový sweep |

**Vliv na komparátor:** hystereze 3,5 mV vyžaduje na bufferu nejméně −45,1 dBm. AD8307 ukáže signál od −56,0 dBm, tedy s rezervou 10,9 dB (u LT5537 26 dB; s původní odbočkou 953 Ω jen 2,5 dB). I hystereze 0 (≈ −44 dBm na bufferu) leží ještě uvnitř rozsahu detektoru.

**Co ověřit:** přesnost nad 350 MHz (DS jen „mírně horší“), vliv ofsetové smyčky bez kondenzátoru na OFS (zkušební zapojení v DS nechává OFS nezapojený) a kalibrační tabulka strmosti a průsečíku po kmitočtech (10, 100, 200, 350 MHz).
