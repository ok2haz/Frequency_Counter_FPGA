# AUDIT_STATUS.md — stav auditu

> Aktualizuj **na začátku a na konci každého sezení**. Tenhle soubor je jediný
> zdroj pravdy o tom, co je hotové — kontext CLI sezení se nepřenáší.

**Poslední aktualizace:** 2026-12-26 - **využití pamětí (v1.5.33)**: analýza + úpravy na zadání uživatele. Flash CM7 81,5 → **73,7 %** (písma zhuštěná beze ztráty, bez drahých funkcí knihovny), zásobník CM4 **3,9 → 28,6 kB** (zbývalo 552 B, #494), dávkové čtení historie pro web, opravy #492 (závod o buffer) a #493 (počet záznamů v 16 b), **#501 (export/zrcadlo na SD vynechávaly záznam), #502 (nastavení ve vnější flash se mazalo 8 640× denně) a #503 (zápis na SD 1× za hodinu)**. `audit.py` 105/0/2 (nová kontrola drahých funkcí knihovny), překlad 0 varování, host testy PASS (nový `t_datalog_hist.py` se 17 mutacemi, `font_check.py`), na desce po nahrání selftest 16/16, FONTY 0, LTDC 0. ⬜ power-cyklus. Zápis a doporučené kroky [`audit/2026-12-26_vyuziti-flash.md`](audit/2026-12-26_vyuziti-flash.md). 🔑 **Pokračovat zde:** rozhodnutí #497 (obraz CM7 do obou bank), nápady #498.

**Předtím:** 2026-12-22 - **první audit projektu rev. 2.1: změny v1.0.0 → v1.5.24** (proti kopii v0.45.55, 39 souborů, ~2 900 řádků; U3, FUSB302, ETH diagnostika, stavové LED, SDCLK 100 MHz, QoS LTDC), fáze auditu, kód neměněn. **Verdikt funkční**, 6 nálezů: **F-0341 [S3]** `usbc reset` při zapnutém VBUS, **F-0342 [S3]** trvalý ústup na 10 Mbit bez autonegociace, F-0343..F-0346 [S4]. STATUS #445–#450. `audit.py` 105/0/2, `selftest` 16/16, deska 5,9 h bez vady. Zápis [`audit/2026-12-22_rev21-v1.0.0-v1.5.24.md`](audit/2026-12-22_rev21-v1.0.0-v1.5.24.md). **Opravy v1.5.25** (týž den): F-0341..F-0346 + **F-0347 [S3]** nalezený při opravách (LED D1/D2 při chybě neblikaly), L-0342..L-0344. Překlad obou jader 0 varování. **Na desce po power-cyklu bez vady** (selftest 16/16, LTDC 0/593, I2C4 err 0, ETH 100 FD bez chyb). ✅ F-0343, F-0344, F-0345, F-0346, F-0347; 🟡 F-0341 (čeká na U13), F-0342 (případ bez DHCP). 🔑 **Pokračovat zde:** dověřit STATUS #445, #446; jinak žádný otevřený nález z tohoto auditu.

**Předtím:** 2026-12-15 - **automatická kontrola celého kódu + ruční průchod změnami v0.45.38→v0.45.53** (17 souborů, +1 138/−164). Automaticky: `audit.py` 103/0/2, `selftest` 16/16, host testy (`t_fpga_v3`, `t_si5356_gen`, `t_gpsdo_core`, `t_gpsdo_ref`, `t_hist_json`) PASS, mutace zachyceny, SPA OK. Ručně verdikt **funkční**, 2 nálezy: **F-0339 [S3]** ochrana `fpga lin cal` proti rekalibraci TDC (#411) neúplná (kalibrace po výpadku hodin a po selhání hold ignorují) a `fpga_freq_lin_set` pak zaregistruje tabulku pod NOVÝM číslem kalibrace → korekce fáze z cizí kalibrace bez varování; **F-0340 [S4]** komentář `datalog.c:386` 3× vs kód 5×. Zápis [`audit/2026-12-15_rucni-prurez-v0.45.38-53.md`](audit/2026-12-15_rucni-prurez-v0.45.38-53.md). Necommitnuto: smazání mrtvé `fpga_crc_stats` (build 0 varování, `.text` beze změny). 🔑 **Pokračovat zde:** triáž F-0335..F-0340.

**Předtím:** 2026-12-14 - **systémový průřez celým SW (v0.45.53, `5c3354c`), fáze auditu, kód neměněn.** `/audit-modul` bez modulu, uživatel zvolil „systémový průřez". 8 průřezových tříd, 6 v pořádku (seqlock měření, kritické sekce survey, neblokující CDC `_write`, priority IRQ ≥ 5, SPI DMA buffery v AXI SRAM zarovnané + cache, ohraničená čekání SD); měřeno na desce přes UART/LAN (bez sondy). **Verdikt funkční**, 4 nálezy: **F-0335 [S3]** zotavený stall watchdogu nezanechá jméno úlohy ani čas (na desce 5 stallů za 33 min, příčina neurčena; `selftest` a klid kontrolovaně vyloučeny; odklad zápisu do errlog kvůli F-0092 neplatí, opraveno `28f801d`), **F-0336 [S3]** opakované čtení v bootovacím skenu datalogu (v0.45.53) bez stropu před první obnovou IWDG (dnes 304 ms / 133 opakování, mez ~400–700 nečitelných bloků → boot loop), **F-0337 [S4]** `*IDN?` USB v0.45.53 × LAN v0.45.30 (CM4 nepřeflashována, kód CM4 se od v0.45.30 nezměnil), **F-0338 [S4]** CLAUDE.md/ARCHITECTURE.md/`version.h:90` na 6 místech jiný stav než kód (USART1 = GPS, SPI DMA v buildu, DTCM_APP, halda 48 kB, DacTask, `fpga_freq_dt_ticks` mrtvá…). `audit.py` 103/0/2. Zápis [`audit/2026-12-14_systemovy-prurez.md`](audit/2026-12-14_systemovy-prurez.md). Mimo nálezy: LTDC 34 ‰ = zátěž před auditem (v klidu 0/631 flipů), TDC rezerva 2 tapy = záměr v0.45.48. 🔑 **Pokračovat zde:** triáž F-0335..F-0338 (A: F-0335, F-0338; B: F-0337; F-0336 malá oprava s rozpočtem), power-cyklus v0.45.53 + `datalog scan` (okno chyb IO1 za studena).

**Předtím:** 2026-11-28 (noc) - **U25 hotovo: v0.45.37 + v0.45.38** (`a383eb7`, tagy): diakritika v nadpisech oken, navigaci a ~390 textech oken (slovnik jednoznacnych slov, jen literaly kreslene na displej), mono_25 + cestina (+4,6 kB). ✅ deska po flashi: selftest 16/16, ui_check 56 oken glyfu +0 / LTDC +0. ⬜ power-cyklus. 🔑 **Pokracovat zde:** FPGA seed s rezervou >= 0,3 ns (#369, formalni vydani); power-cyklus.

**Předtím:** 2026-11-28 (vecer) - **v0.45.36 = optimalizace flash** (`33a5b96`, tag): z 7 plnych fontu odstraneno 110 nepouzitych znaku Latin Ext-A mimo cestinu (432 -> 322 glyfu, bez zasahu do recitiny/indexu/sipek), zaznamnik INL vypnut prekladem (`FPGA_INL_ENABLE 0`, s FPGA v3 byl prazdny). Build 0 varovani, `.text` 822 176 -> 755 000 (-67 kB), **flash CM7 86,4 -> 80,0 %**, audit 103/0/2. ✅ HW po flashi (SW reset): selftest 16/16, FONTY 0, `ui_check` 57 oken glyfu +0 / LTDC +0, napoveda s diakritikou OK, membench SRAM1 64 kB 0 chyb, ram write, sd test. ⬜ power-cyklus. Rozbor `docs/audit/2026-11-28_optimalizace.md`, nastroj `tools/font_usage.py`. 🔑 **Pokracovat zde:** power-cyklus + `status`; FPGA seed s rezervou >= 0,3 ns (#369); rozhodnuti U25 (diakritika) - fonty uz ceske znaky maji, zbyva prepsat retezce.

**Předtím:** 2026-11-28 (pozdeji) - **v0.45.35 = U27** (`648861e`, tag): `s_inl` + `sbuf` z RAM_D1 do SRAM1 (`.sram1_bss`, `sram1.h`), RAM_D1 95,6 -> 80,0 %, membench/`ram write` za sekci (zaklad z linkeru). Build 0 varovani, `.text` 822 176, audit 103/0/2. ✅ HW po flashi (SW reset): selftest 16/16, membench SRAM1 48 kB 0 chyb, `ram write/read`, `sd test`; LTDC podteceni a TX watchdog po testech rostly jen pri zatezi (membench), v klidu stabilni. ⬜ power-cyklus. Nalez: `s_inl` je mrtvy s FPGA v3 (STATUS #402). L-0321. 🔑 **Pokracovat zde:** celkova optimalizace (zadani uzivatele 2026-11-28) - zacit merenim (`stats`, `mem_report`, FPGA CLS/casovani), pak poradi podle vynosu.

**Předtím:** 2026-11-28 - **commit v0.45.33 + v0.45.34** (`4324a04`, tag `v0.45.34`; `fpga edge` volba hrany A/B pro FW 0x050D, `fpga pw corr`; docs `205270e`). Build Release CM7 0 varovani, `.text` 812 800 -> 822 032, `audit.py` 103/0/2. ✅ Deska po power-cyklu (COM10, v0.45.34, FPGA FW 0x050D): `selftest` 16/16, `fpga v3 test` PASS, LTDC 0/930, FONTY 0, 1PPS odmitnuto 0, GPSDO FLL -> LOCK. ✅ Z revize UI overeno U01 (pilulka LOCK ze smycky), U28 (CAL zelena = TDC kalibrace OK), U03 (Prezentace: pri zmene signalu 10 -> 20 MHz v `fpgasim` se statistika vynuluje, N 13 -> 7, bez michani). ⬜ Neovereno: U01 HOLD s dobou (GPS bez 1PPS), U28 CAL amber po ohrati FPGA o 3 C; v0.45.33/34 funkcne (`fpga edge`, `fpga pw corr`) na HW nezkouseno. ✅ **#398 test vydani FW 0x050D v SRAM** (rezerva +0,083 ns, ~17 min): link OK, CRC 0, 1PPS 1720/0 odmitnuto d -4..-3, TDC kalibrace OK, `fpga edge` a `fpga ab` funguji, SPI 0 chyb po nahrani; po testu zpet flash (TEST 0x050D +0,520 ns); vydani do flash NE (rezerva < 0,3 ns). `fpga edge`/`fpga pw corr` zkouseny (SET_CONFIG, kmitocet beze zmeny). Vstupni modul presunut do `Frequency_Counter_Input_Module_2_1` (`b312c28`). Podklady U25 (diakritika ~ +4 kB v mono_25) a U27 (presun s_inl + sbuf do SRAM1) v `docs/audit/2026-11-28_podklady-U25-U27.md` (`3668c22`). 🔑 **Pokracovat zde:** rozhodnuti U25 / U27; #369 `pps_ides3`; seed s rezervou >= 0,3 ns jako formalni vydani FPGA; power-cyklus s TEST 0x050D.

**Předtím:** 2026-11-26 (odpoledne, NECOMMITNUTO) - **v0.45.32 = revize UI displeje U01-U29** (`docs/audit/2026-11-26_revize-ui.md`,
STATUS #397, L-0316..L-0318): opraveno 27 nalezu (pilulka smycky GPSDO misto konstanty HOLD, CAL = stav kalibrace TDC, Prezentace nominal + statistika
pri zmene signalu, Holdover ze smycky, kanal B v Citac detail, heap 48 KB, prekryvy/orezy v 15 oknech, osa Trendu, Kvalita GPS, U+2014, demo okna do
NASTROJU, UART snimek z kopie FB); U25 diakritika odlozena, U27 RAM D1 jen rozbor. Build 0 varovani, `.text` 811 288 -> 812 800, audit 103/0/2;
✅ deska po flashi (SW reset): selftest 16/16, FONTY 0, LTDC 0, `ui_check` 56 oken +0/+0. **FPGA:** formalni vydani FW 0x050C (bez APP_OSC)
`ab_test/FW_0x050C_v3_20261126-1140_c51cb1f.fs`, PASS na 1. sestaveni, NENAHRANO (STATUS #398). 🔑 **Pokracovat zde:** commit v0.45.32 + tag,
power-cyklus, overit U01/U03/U28 v jinych stavech; test #398 v SRAM pred rozhodnutim o flashi.

**Předtím:** 2026-11-25 (vecer, samostatna nocni prace do 5:00 na zadani uzivatele, NECOMMITNUTO) - **v0.45.31:**
(1) **#395** okno stopu intervalu A->B (stop = prvni hrana B po start + NULA - 1 ns; L-0313; host test + 9 mutaci; ✅ deska t395: soubeh hran
bez zahazovani, NULA -16,27 ns -> +0,07 ns); (2) **#295 vedlejsi**: UART `si5356` zachova generator (`si5356_reinit_keep_gen`, ✅ deska);
(3) **F-0334** napoveda v okne PRISTUP + box jmena uz nemaze okraj tlacitka POVOLIT (✅ snimek pres UART). Build 0 varovani, audit 103/0/2,
flash CM7 (SW reset, `selftest` 16/16, `fpga v3 test` PASS). ⬜ **power-cyklus** (uzivatel ho dnes udelat nemohl). **#369:** t394 (bez
APP_OSC A->B nerozbije), `pnr_seeds base 8` na 0x050B: 7/8 PASS, median +0,160 ns -> zkusebni `ab_test/TEST_FW_0x050B_v3_noAppOscS7_20261125-2108.fs`
(+0,478 ns) v SRAM (t394/t396/t397/t398): TDC lepsi (sum znacek 2-10x nizsi, hodina A->B 0 skoku, sigma 92 misto 164 ps), **ALE vadny jemny
cas 1PPS v `pps_ides3`** (d = jemny - hruby -128 misto -3, chyby ~1,9 us, az 58 % hran odmitnuto) -> **flash FPGA bez APP_OSC NE** (L-0314).
(4) diagnostika `gpsdo pps [n]` (kruh 64 intervalu 1PPS vc. d); (5) pojistka GPSDO `gp_dchk_step` (hrana s d mimo ustaleny stav o > 2 takty
se odmitne; `gpsdo test` PASS; deska: APP_OSC 0 odmitnuti, SRAM bez APP_OSC chyby > 25 ns z 67,6 % na 0,3 %). Flash FPGA beze zmeny (appOscS6).
🔑 **Pokracovat zde:** rano power-cyklus + `status`/`selftest`/`gpsdo test`/`gpsdo pps`; oprava `pps_ides3` (STATUS #369); commit + tag v0.45.31.

**Předtím:** 2026-11-22 (odpoledne) - **vyhodnocen dlouhy beh GPSDO 111,3 h (`f36733b`, STATUS #392: 0 resetu, LOCK, novy nalez 3 skoky kmitoctu OCXO/EFC ~0,5 ppb), v0.45.30 (`bd4963b`, tag) = opravy skupiny A + prumer Vc za 10 s po 1 uV (IPC v32), flash CM7 + CM4 a POWER-CYKLUS. ✅ Overeno na HW po power-cyklu: `Reset: power-on`, `selftest` 16/16, SCPI(CM4) i HTTP(CM4) selftest PASS, IPC v32, displej/LTDC/I2C4/GPIO bez chyb, obnova kodu DAC z flash, 1PPS odmitnuto 0; F-0316 (5025: HTTP radek -> spojeni zruseno, `http_abort` +1; `POST /api/scpi` bez `X-GPSDO` -> `-203`, dotaz projde), F-0323 (`CHAN -1`, `*ESE 300`, `STAT:OPER:ENAB 1E30` -> `-224`, hodnota beze zmeny), `vc10_uv` v `status` i `/api/state`. ⬜ Zbyva na HW: F-0305 (AUTOKALIBRACE bez FPGA), F-0306 (PRUVODCE START + ZPET -> zpozdeni B-A beze zmeny), F-0307 (screenshot s necitajicim hostem; riziko zaseknute konzole, viz pamet usb-hub-console), F-0330/F-0331 (vyzaduji stav ZAKAZANO / bez hesla - nastaveni uzivatele se nemenilo), F-0332 (chybu seedu RNG nejde vyvolat). Novy nalez **F-0334 [S4]** v okne PRISTUP (snimek po power-cyklu): tlacitko NOVE HESLO (`ACC_NEWPASS_RECT` y 300-364) prekryva 2. a 3. radek napovedy (y 326/352, sans_16 az za x 430) - od `c802108` (2026-08-24), ne regrese F-0315; neopraveno.** 🔑 **Pokracovat zde:** F-0334 (posunout napovedu / tlacitko), zbyvajici body overeni, tydenni beh se sloupcem `vc10_uv` (rozlisit OCXO vs. EFC u skoku kmitoctu).

**Předtím:** 2026-11-22 (dopoledne) - **"audit kodu, optimalizace a aktualizace komentaru" (bez flashe, 72h test bezi): prezkum oprav F-0309/F-0310/F-0312/F-0315 = verdikt funkcni, 4 nalezy S4 (F-0330 tlacitko BEZ HESLA pri zakazanem ovladani, F-0331 orez "(zatim zadne)", F-0332 RNG bez zotaveni po chybe seedu, F-0333 komentare); opravena cela skupina A: F-0305/F-0306/F-0307 (`b47d438`), F-0330..F-0332 (`800b44d`), F-0316 5025 rusi HTTP + zapis z webu jen s `X-GPSDO` a F-0324 (`d357e9b`), F-0323 `scpi_num_u` (`24fd2ce`), F-0322 `audit.py` + fuzz (`7779432`), F-0333 (`c245dde`, docs). Novy baseline `audit.py` **103 OK / 0 / 2**; .text CM7 808 952 B, CM4 302 116 B, 0 varovani; SPA check OK; fuzz HTTP 1,5 mil. x 3 a SCPI 1 mil. (bez zaplaty) 0 padu, negativni kontroly spadly. Lekce L-0306..L-0312.** Zapis [`audit/2026-11-22_fixreview-a-opravy-A.md`](audit/2026-11-22_fixreview-a-opravy-A.md). ⬜ vse neovereno na HW. 🔑 **Pokracovat zde:** po skonceni testu (~13:00) zvysit verzi (v0.45.30 + tag), flash CM7 + CM4 po power-cyklu, plan overeni v zapisu (body 1-7) + plan z 2026-11-21; otevrena rozhodnuti B (poloha v JSON, prepis historie, per-IP zamek / `/api/login`, limity spojeni, GNSS spoofing, prepinac 5025, kontrola `Host`).

**Předtím:** 2026-11-21 (odpoledne) - **bezpecnostni analyza a audit site/IPC (bez zasahu do desky, 72h test bezi): analyza F-0308..F-0314, F-0309/F-0310/F-0312 opraveny (`0b29e9a`, `1e2ddba`), F-0315 volba BEZ HESLA (`5a3f172`, na zadost uzivatele), audit F-0316..F-0329: 2x S2 (F-0316 zapis pres cizi webovou stranku a HTTP na 5025, F-0317 presna poloha verejna v /api/state i v repozitari), 5x S3, 7x S4; `-fanalyzer` nad sitovym kodem CM4 bez nalezu (`audit.py` ho nepokryva, F-0322), host fuzz 1,5 mil. HTTP + 3 mil. SCPI vstupu bez padu (`tests/host/fuzz/`).** Zapis [`audit/2026-11-21_bezpecnostni-audit.md`](audit/2026-11-21_bezpecnostni-audit.md) a [`audit/2026-11-21_bezpecnostni-analyza.md`](audit/2026-11-21_bezpecnostni-analyza.md). Firmware zmeny ⬜ neovereno na HW (flash po skonceni testu); dalsi kroky = triaz v zapisu (A/B/C).

**Předtím:** 2026-11-21 - **celkovy audit v0.45.29: `audit.py` 97/0/2, rucni prezkum v0.45.26-v0.45.29 (AUTOKALIBRACE, PRUVODCE, screenshot): verdikt funkcni, 3 nalezy S4 (F-0305 zadost o kalibraci TDC visi bez FPGA, F-0306 PRUVODCE maze drivejsi kalibraci pri START, F-0307 screenshot pri neodebirajicim hostu blokuje UartTask ~22 min). Bez oprav (probiha 72h test).** Zapis [`audit/2026-11-21_celkovy-audit.md`](audit/2026-11-21_celkovy-audit.md).

**Předtím:** 2026-11-17 (večer) - **přezkum v0.45.20 … v0.45.24 (7 kódových commitů: vypnutí neměřeného kanálu, K DAC 3,85e-11, readback DAC, HW rev. 2.1 #383–#386, jednorázové děje a okna UDÁLOSTI/SPOJITÉ, `view`): verdikt podmíněně funkční, 7 nálezů – F-0297 [S2] NULA intervalu A–B dvojznačná o periodu při zpoždění B–A ≈ 0 nebo záporném (simulace nad skutečným `fpga_v3_ab_feed`: nula 0,4–99,5 ns místo δ, ukládá se bez kontroly σ), F-0298 [S3] AUTO-CAL při VREF+ mimo meze „VREF --“ a zelené OK, F-0299 [S3] ZRUŠIT KAL. během kalibrace nic nezruší, F-0300..F-0303 [S4] („BEZ DAT“ v `mono_30`, přetékající texty `kv_row_live`, stará K v SPA, `view` bez meze + `help`). ✅ F5 téhož dne na pokyn uživatele: všech 7 opraveno, v0.45.25 (tag): `77e1512` F-0298, `c587cae` F-0299, `5f8f09e` F-0300+F-0301, `6c3c044` F-0302, `8b99c39` F-0303, `6cc9cd3` F-0297 (jinak než návrh: nula ze znaménkové vzdálenosti k nejbližší hraně B před ochranou, host test + 5 mutací); lekce L-0296..L-0301. Při F5 nalezen a opraven F-0304 [S4] (`ba50893`, `tap_flash` bez překreslení, L-0302). Navazující zadání: okno AUTOKALIBRACE (v0.45.26, `4266fb7`, STATUS #391). ⬜ vše neověřeno na HW.** Zápis [`audit/2026-11-17_fixreview-v0.45.20-24.md`](audit/2026-11-17_fixreview-v0.45.20-24.md), simulace `audit/sim/2026-11-17_null_wrap.*`. Na desce (v0.45.23) mimo rozsah: `FONTY` 7 (poslední U+2014, ascent 14), `FORMAT` 19 – stopa k samostatnému hledání.

**Předtím:** 2026-11-14 (odpoledne) - **přezkum v0.45.18 (F-0294) a v0.45.19 (menu UI): verdikt funkční, 2 nálezy S4 (F-0295 zastaralé komentáře/dokumentace, F-0296 mutační test nekryje větev F-0294), F5 proběhla téhož dne (A+B+C): F-0295 `25c8c8e` (docs), F-0296 `fix:` (mut_ref.py v repu + případ v `mp_selftest`, 28 mutací zachyceno). Obě opraveno.** Zápis [`audit/2026-11-14_fixreview-v0.45.18-19.md`](audit/2026-11-14_fixreview-v0.45.18-19.md). F-0294 ověřeno na desce po power-cyklu; v0.45.19 (menu) ⬜ neověřeno na HW.

**Předtím:** 2026-10-24 (večer) - **FPGA v3 FW 0x0507: externí optimalizace integrována (13 patchů), N1/N2 opraveny (`d37ed5c`, `a3f2853`), úzká hlavička + opravy časování ze statistiky 8 sestavení (`tools/pnr_seeds.py`, L-0233) -> ŘÁDNÝ bitstream `ab_test/FW_0x0507_v3_20261024-1551_7fadfec.fs` (CLS 85 %, setup +0,012 ns), `build.sh` vybírá funkční Python (`20e1458`).** STATUS #338, #339; audit `docs/audit/2026-10-24_fw0507-casovani.md`. ⬜ neověřeno na HW, ⬜ stopa a mutace nad finálním RTL.

Předtím 2026-10-24 - **FPGA v3 0x0506 commitnuto (`c07bd23`), test 1PPS z externí instance (`0e2485e`, nálezy N1/N2), STM v0.40.0 úzká hlavička (`bf71399`, tag), host test opraven (`456dcd2`).**
Rozhodnutí uživatele (strom rozhodnutí 2026-10-24): N1 maska `wn`, N2 H1, opravy jako samostatné commity (do `src/` po doběhnutí mutací `tb_top_v3`), úplné ověření (8× `topv3*`, P&R, deska), STM část 0x0507 hned / FPGA část až po externí optimalizaci, zkušební bitstream s výjimkou CLS 90 %, bez push. Stav a TODO: `../STATUS.md` #334..#337. Lekce L-0225..L-0227. ⬜ nic z toho neověřeno na HW.

**Předchozí:** 2026-10-22 - **zajištění práce z 2026-10-21 + revize dokumentace (relace na macOS, disk projektu jen pro čtení, práce v sandboxovém klonu).**
Commitnuto: `.gitignore` (`118f0d7`), FPGA FW 0x0426 + 0x0427 (`a711784`), příprava v3 (`1c4dce7`), STM v0.31.1 … v0.33.0 (`c8900b2`, tag `v0.33.0`), dokumentace (`c15847d`), data měření 18./19. 10. (`c05c0ec`); **nic nepushnuto**.
Nově: `docs/HW_REFERENCE.md` oddíl „FW 0x0425 … 0x0427" (rámec ověřen proti `spi_app.v` i `fpga_freq.c`), hlavička `spi_app.v`, `STATUS.md` #328/#329 + sdílený kontrakt, L-0189 (Icarus 13: deklarace před použitím v `tdc.v`, opraveno).
Simulace na Icarus 13.0: všech 27 testů z `sim/run.ps1` se přeloží, výsledky běhu v #329. **STM přeloženo na macOS** (STM32CubeIDE 2.1.0, GCC 14.3.1, makefily `Release/` z Windows s přesměrovanými cestami jen v sandboxu): v0.33.1 CM7 `.text` 708 632 B (v0.33.0 708 608 B; změna = `ad5693_servo` +12 B + texty), CM4 295 220 B (rozdíl proti v0.33.0 jen délka cesty v 17 řetězcích `__FILE__` lwIP), 0 varování; `audit.py` 95 OK / 0 / 2 (= baseline + `fpga_tdccal.c`), mrtvý kód shodný s v0.33.0. ⚠️ Obraz z Macu se od Windows liší v `.rodata` CM4 (absolutní cesta v `__FILE__`) – na desku flashovat build z Windows, nebo počítat s rozdílem. **P&R nepřeloženo** (Gowin jen Windows). Rozbor optimalizace bitstreamu: `docs/audit/2026-10-22_optimalizace-bitstreamu.md`.
**Protokol v3 (2026-10-22, odpoledne):** specifikace `docs/PROTOKOL_V3.md` (rámec 1024 B, SCK 25 MHz, číslování z FW 0x0427; rozhodnutí uživatele: pinová rychlost a DMA regen-safe v kódu), plán TODO #330 (8 kroků). Krok 2: **v0.33.2** (`69ecb0a`, tag) piny SPI2 SCK/MOSI na MEDIUM ve `fpga_freq_init` (regen-safe), UART `spi` vypisuje rychlost pinů; přeloženo (CM7 `.text` 708 920 B, audit 95/0/2), ⬜ zkouška 25 MHz na desce podle `PROTOKOL_V3.md` kap. 9. Krok 3: PHY v3 `src/spi_slave_phy_v3.v` (`2d83b10`, nezapojeno), `tb_phy_v3` PASS při 5/25/30 MHz, 6/6 mutací zachyceno, detekce v2/v3 ověřena `tb_phy_v2_long`; L-0192 (porovnání s X v testbenchi). Krok 4: **v0.34.0** (`08bd986`, tag) modul `fpga_v3.c/.h` (rámec 1024 B, parser, emulátor, segmenty → okno; nezapojeno), UART `fpga v3 test`, host test `tests/host/t_fpga_v3.c`; **v0.34.1** (`0d98123`, tag) okna i při periodě > L (dřív pod ~40 Hz žádné okno) a ztráta signálu podle kap. 7; 15/15 mutací, CM7 `.text` 715 240 B, 0 varování, audit 96/0/2 (nový mrtvý `fpga_v3_grp_break` – čeká na 4c); L-0193 (scénáře testu z rozsahu přístroje). ⬜ 4c zapojení do driveru.
**Protokol v3 dokončen v simulaci (2026-10-22 večer / 23. ráno):** FPGA FW 0x0500 (`top_v3`, `v3_core`, `app_v3`, `tdc.v` BANKS, projekt `v3/`), `sim/tb_top_v3.sv` (3 režimy: měření, přetečení, výrobní kalibrace + rekalibrace jen A) PASS, regrese v2 29/29 PASS (s opravou AUTOCAL – L-0194); STM v0.35.0 (větev v3 ovladače, `fpgasim v3`, SPI DMA za běhu), 0 varování. Nálezy z testů: potvrzení tabulky bez masky kanálu (L-0195), `LUT_SUM` nepozná chybu bitu kanálu (L-0196), meze testů podle fyziky + kontrola T0 proti pravdě (L-0197); v2 podle rozboru kódu (ne testem) páruje při spouštění hrana za hranou (> ~11 MHz) značku s indexem následující hrany (kap. 10.1, ve v3 FIFO, ověřeno s B 17,3 MHz a mutací). ⬜ P&R v3 (Windows), deska (kap. 10.4).
**Rozložení FPGA (2026-10-23, STATUS #331):** mapa rozmístění z timing reportu (`tools/floorplan_svg.py`, `docs/audit/2026-10-23_rozlozeni-fpga.md`): 36 z 50 nejhorších cest 0x0427 z jednoho FF `u_tdca/lut_q3[15]` (+0,215 ns, vedení LUT → FF). Ve v3: `tdc.v` `TSPIPE` (registr za multiplexerem, `ts_valid` T+10), registrovaný konec `boot_cnt`/`rt_dly`. 🔴 **Při ověřování nalezena chyba FW 0x0500** (L-0198): značka v taktu `clear` se přičetla do nového segmentu se starým X0/T0 – opraveno v `seg_chan3`, test s necelým počtem period na segment + pokrytí; potvrzeno i na RTL z HEAD (T+9). Sweep voleb P&R připraven (`tools/pnr_sweep.tcl`, `pnr_sweep_report.py`). ⬜ P&R v3 a sweep (Windows), deska.
**Jednorázové děje (2026-10-23, větev `events/jednorazove`):** FPGA FW 0x0501 (`9cbc302`: `SET_CONFIG 0x09` zdroj kanálu B – pin A / invertovaný, B po změně 2 segmenty neplatný, CAPS bit20, echo bajt 66) – `tb_top_v3` režimy 0–3 PASS (šířka pulzu 37,3 ns ± 22 ps, zpoždění A/B 22 ps, RAW 511/511, 40 ps), mutace 15/15; STM v0.36.0 (`b2dd741`, tag `v0.36.0`): události ze záznamů, společné rozbalení času A/B (L-0200), párování start/stop a šířka pulzu (`fpga_v3_pr_*`, host test), RAW_CAPTURE, UART `fpga ev|ab|pw|raw`; Release obě jádra 0 varování, audit 97 OK / 2 s varováním (výchozí stav), statistika Welford (L-0201). ⬜ P&R, deska.
**Funkce FPGA (2026-10-23, STATUS #332):** E4 – jemný čas 1PPS přes rPLL + IDES8 (FW 0x0502, STM v0.37.0, tag): simulace (12 hran, max 600 ps vůči první, 8/8 poloh IDES8) a host test PASS, mutace FPGA 20/20 (nové: obrácené pořadí bitů IDES8, bez `t_rel`, jemný čas se nepoužije), STM 28/28, CM7+CM4 0 varování, audit 97/0/2. ⬜ P&R, deska (pořadí bitů IDES8). E5 – předdělička + automatický rozsah (FW 0x0503, STM v0.38.0, tag): režim 4 (B 143,3 MHz, P 8/16) PASS, mutace FPGA 23/23 (nové: záznam bez P, sonda /8, prohozený kanál 0x07), STM host test (11) rozsah, (12) emulátor B 143,3 MHz s P 8/16 (max |e| 9,9e-10), mutace 32/32; CM7+CM4 0 varování, audit 97/0/2; nalezena chyba pravdy testbenche (zaokrouhlení na 1 fs, L-0205). DSP – součty SX/ST v ALU54D (FW 0x0504): simulace PASS, mutace 2/2 + 7. PSRAM – hluboký RAW (FW 0x0505, STM v0.39.0, tag): řadič HyperBus se samokalibrací latence, simulace s modelem PASS, mutace FPGA 28/28 (nové: čtení bez RWDS, pevná latence zápisu, okno bez posunu adresy), STM 34/34; L-0206 (šířka složeného pole). ⬜ P&R, deska. Zpráva `docs/audit/2026-10-23_funkce-fpga.md`.
**Audit funkcí FPGA v3 (2026-10-23, STATUS #333):** F-0262..F-0284, zpráva `docs/audit/2026-10-23_v3-funkce-audit.md`. Opraveno 1× S1 (PSRAM: RWDS při CA = falešný první bajt; reprodukováno na původním RTL), 9× S2 (fáze čtení PSRAM, CDC T_RAW/CAL, výluka režimů RAW + potvrzení v bajtu 127, zaseknutí okna, P_B u B z pinu A, mezery v RAW, SDC/TA2003 u DSP, STM stará data RAW, rozsah pod 16 kHz), 5× S3; otevřeno F-0277..F-0284 (časování, šířka ST, IO PSRAM po P&R, drobnosti STM). FPGA `cb14596..ecfcb6c`, regrese 36/36, mutace FPGA 35/35, STM v0.39.1 (`12f559f`, tag). Lekce L-0207..L-0220. ⬜ P&R, deska.
🔑 **Pokračovat zde:** #328 (přestavět bitstream a CM7/CM4 z commitnutých zdrojů, Close → Open v IDE, deska + power-cyklus); **rozpor** `CLAUDE.md` („0x0426/0x0427 ověřeno na desce") × L-0186..L-0188 („neověřeno") čeká na potvrzení uživatele. F-0260 (halda 32 kB) je vyřešený od v0.30.3 (48 kB). **v0.33.1** (přeloženo na macOS, neověřeno na desce): F-0259 (dither, L-0190), text `dac dither` (výchozí 100 Hz), F-0261 (popisky, L-0191). F-0258 a #319 čekají na rozhodnutí.

**Předchozí aktualizace (zachováno):** 2026-10-20 večer - **E0 integrováno** (FPGA FW 0x0425 + STM v0.31.0, zadání druhé instance v `CLI_other_instance_exchange/E0_FW0425/`): simulace celé sady + 4 nové testy s negativní kontrolou, P&R brána PASS po třech opravách časování nového kódu, STM build 0 varování / audit 94-0-2. ⬜ **Neověřeno na desce** (zbývá body 5.3 zadání = TODO #327). Detail v CLAUDE.md blok „FPGA FW 0x0425 + STM v0.31.0“, lekce L-0182..L-0184.

**Předchozí aktualizace (zachováno):** 2026-10-20 rano - NAV5 Stationary test HOTOV (10h noc, `docs/MERENI_A_KALIBRACE.md` zaznam "2026-10-19 21:50..."): **zadny prokazatelny vliv** na ADEV faze OCXO-nase GPS pri tau 1-200 s; naznak pri 500-1000 s neni s n=2 prukazny. Pred testem nalezena a opravena chyba parsovani UART (L-0181) - obe volby puvodne posilaly stejnou hodnotu. Firmware v0.30.7 na desce.
🔑 **Otevrene:** #312 (OCXO vs GPS) zustava nerozhodnuto bez nezavisle reference (Rb/druhe OCXO, #313); externi GPSDO (okenni antena) je hlavni omezeni mereni, ne nase GPS konfigurace ani smycka/dither (#326 uzavren 2026-10-19).

**Předchozí aktualizace (zachováno):** 2026-10-18 odpoledne - 🟢 **STAV DESKY: firmware v0.30.5 (`17b1193`) NAFLASHOVÁN a po power-cyklu ověřen** (SPI2 12,5 MHz, CRC err 0, díry 0, `selftest` 16/16, LOCK za ~2 min, FPGA FW 0x0424, IPC v28). Čísla → `docs/MERENI_A_KALIBRACE.md` (záznam „2026-10-18 odpoledne“).
🔑 **Otevřené po dnešku:** (1) zamítání regrese (0,17 % s vlastní referencí, 3,1-8,5 % s externím GPSDO) a skoky v A (0,5 % vs 4,5-8,3 % oken) závisejí na ZDROJI, ne na stáří běhu, smyčce ani ditheru (měření 2026-10-18, kanál A: vlastní ref., ext. GPSDO s LOCK i OFF); podlaha přístroje ≲ 2,9·10⁻¹¹ @ 0,25 s; ext. zdroj 1,4-1,85·10⁻¹⁰; příště: osciloskop na vstupu (pin 25) a zdroj/kabel, A/B zapnuto/vypnuto po blocích, rozdělení |f_regr/f₂−1| v `regr`; (1b) `errlog` #5044 HardFault 240000 po SW resetu (14:02, uptime ≥ 6 721 s, verze neznámá), nevyšetřeno; (2) rezerva řetězu TDC kanál B 14 tapů (POZOR), sledovat při chladu; (3) UiTask 29-31 % CPU proti 5 % v rozboru optimalizace; (4) hláška `dac dither` píše „vychozi 200“ (výchozí je 100 Hz, `freertos_task_uart.c:2314`, čeká na `fix:`); (5) F-0258 [S3] a F-0259..F-0261 [S4] z auditu v0.21-v0.22 čekají na rozhodnutí; (6) oddělení šumu OCXO od přístroje (CH_A je teď externí GPSDO; vlastní 10 MHz nebo Si5356 s offsetem). Rozbor FPGA vs STM: `docs/audit/2026-10-18_fpga-vs-stm.md`. FPGA se zatím nemění.
**Dither DAC je 100 Hz** (ne 200 Hz, jak uvádí starší zápis níže u v0.21.0; změna ve v0.21.1, ověřeno měřením 2026-10-18).

**Předchozí aktualizace (zachováno):** 2026-10-17 — 🟡 **Přezkum změn v0.18.1 → v0.20.0 (5 nálezů: 1× S2, 2× S3, 2× S4), F3 zapsána, fáze oprav NEproběhla.**
Verdikt **podmíněně funkční**. Zápis → [`audit/2026-10-17_fixreview-v0.20.md`](audit/2026-10-17_fixreview-v0.20.md).
`/audit-modul` přišel bez jména modulu, žádný `nezačato` nezbývá → podle precedentu přezkum posledních kódových změn
(datalog `dac_code`, počítadla spojení CM4, `/api/raw` + IPC v26, `tau min.`, graf Vc).
**F-0238 [S2]** číslo epochy `sdram_log` se po restartu CM7 vrací na 1 → navazující klient `/api/raw` tiše slepí dvě řady;
**F-0237 [S3]** detekce přepsání v `sdram_log` o jedna mimo (`>` místo `>=`, všechny tři čtecí funkce, dvojčata bez bariéry);
**F-0239 [S3]** zrcadlo `GPSDOLOG.CSV` po upgradu míchá 11/12 sloupců pod starou hlavičkou;
**F-0240 [S4]** `conn.http.used` započítává i vlastní dotaz; **F-0241 [S4]** `tau min.` po změně τ míchá data dvou smyček.
✅ **F5 téhož dne (na pokyn uživatele A+B+C, v0.20.1):** `90c647a` F-0237 (`rec_still_valid`, `>=`, bariéry), `695b7ce` F-0238
(epocha z `DWT->CYCCNT` při prvním měření + pojistka kurzor za hlavou + `raw_fetch.py`), `056168e` F-0239 (B: starý soubor →
`GPSDOLnn.CSV`), `95d835b` F-0241 (C: úsek od změny τ), `e8925a8` F-0240 (`docs:`). Lekce **L-0164..L-0167**. Release CM7
`.text` 673 712 → 674 536 B, 0 varování, `audit.py` 92/0/2; CM4 jen komentář (velikost beze změny). ⬜ **vše neověřeno na HW.**
✅ **Ověřeno na desce 2026-10-17 (v0.20.1, bez power-cyklu):** `selftest` 16/16 PASS, `gpsdo` řádek `tau min. 137 s`. 🔴 **`gpsdo test` = FAIL** (STATUS #318: falešná divergence FLL při K modelu 1,7·10⁻¹¹, příčina doložena kopií testu na hostu) — nezačato opravou.
**v0.21.0 (2026-10-17, `a3aa147`):** dither DAC OCXO 200 Hz v novém `DacTask` (STATUS #317, L-0168); Release CM7 `.text` 674 536 → 675 728 B, 0 varování, `audit.py` 92/0/2. IPC beze změny (v26) → stačí flashnout CM7. ⬜ **neověřeno na HW.**
🔑 **Pokračovat zde (2026-10-18 noc, 2):** druhý audit (v0.21–v0.22: DacTask/dither, FLL #318, fázový monitor #319; `docs/audit/2026-10-18_dither-fll-monitor-v0.21-v0.22.md`): verdikt funkční; F-0258 [S3] prahy FLL nejsou normované šumem 1PPS (model: 2,5 % falešných divergencí při 60 ns, 11 % při 100 ns; na desce rezerva 3–15×) – čeká na rozhodnutí; F-0259..F-0261 [S4]. Web v0.27.2: štítek KANAL B + osy detailu Allanu (⬜ neověřeno v prohlížeči). Dříve: 🔑 **Pokračovat zde (2026-10-18 noc):** nálezy auditu v0.27.0 (F-0254 S1, F-0255..F-0257) OPRAVENY ve **v0.27.1** (K = 7 MAD, kanárek v selftestu); **flashnout CM7 + CM4 (IPC v28), power-cyklus**, pak `selftest` (16/16 a jeho délka), `membench`, `meas outlier`, `status full`, `/api/stab`, tlačítko VSE/OKNO/RAW. v0.27.0 NEFLASHOVAT. Dříve: 🔑 **Pokračovat zde (2026-10-18):** audit A2 V1–V9 PROVEDEN v kódu (v0.23.1 … v0.26.0, `docs/audit/2026-10-17_a2-allan.md`, tabulka „Stav provedení“); IPC v27 → **flashnout CM7 i CM4 + power-cyklus**, pak `selftest`, `membench` (DTCM), `meas gate`, `allan log`, `/api/stab`, VSE/OKNO v okně ALLAN; dále: A/B dither 2/100/200 Hz, free-run ≥ 2 h s fázovým monitorem v OFF (#319, #312), `raw_fetch.py --follow`, SD zrcadlo. Dřívější bod: flash CM7 v0.21.0 + power-cyklus; `stats` (DacTask stack/CPU/halda), `dac dither test`, `dac` (dither 200 Hz, kroky bez mutexu), A/B `dac dither 2` vs `200` (STATUS #317); pak `raw_fetch.py --follow` přes restart desky (`NOVA RADA`), SD karta se starým zrcadlem → `GPSDOL01.CSV`, graf Vc v prohlížeči; rozhodnout opravu #318.

**Předchozí, 2026-10-14** — **Volba kmitočtu hodin FPGA a rezerva TDC řetězu.** Audit `audit/2026-10-10_volba-kmitoctu-hodin.md` doplněn o kap. 10 (datasheet Si5356, pokus se 125 MHz nebyl čistý bisect — zlomkový dělič ÷17 3/5 a poměr 12,5, rezerva řetězu, simulace). Provedeny kroky 1 a 2:
(1) STM: včasné varování rezervy řetězu — `status` → `TDC REZERVA`, UART `tdc`, errlog `ERRLOG_K_TDC` (`ef07ca0`, oprava monotónnosti `a30b0b4`, L-0155); Release CM7 `.text` 653 856 → 655 768 B, 0 varování, `audit.py` 92/0/2.
(2) Simulace tap 39 → 29 ps: model přetečení sedí do ~1 % (σ² = σ₀² + (p^1,5·T/√12)²); užitečný řetěz ~264 tapů, B za studena má v rychlosti tapu jen ~2 % do přetečení (A ~4 %). ⬜ **Vše neověřeno na desce.**
✅ **Krok 3 / M2 (2026-10-14, A=ext GPSDO, B odpojen):** CM7 naflashován, `TDC REZERVA` v `status` funguje; po power-cyklu boot kalibrace A 252 (rezerva 16) / B 257 (rezerva 11), 8 ručních `tdc cal` za 90 min vždy A 252 / B 250, události za koncem 0, teplota čipu +1 °C → 100 MHz drží. Boot kalibrace B se liší od pozdějších (příčina otevřená). Data `docs/audit/data/2026-10-14_tdc_rez_M2.csv`, zápis v `MERENI_A_KALIBRACE.md`. ⬜ Zbývá M3 (skutečně studený start), M1 (10× `tdc cal`), `selftest` 16/16 a `ERRLOG_K_TDC` na desce.
✅ **M3b (2026-10-15 16:50, studený start podruhé, `docs/MERENI_A_KALIBRACE.md`, STATUS #295/#297):** Si5356 opět nezamkl (`28` od uptime 11 s); **UART `si5356` (re-init) v uptime 61 s ho zamkl** → hypotéza (a) potvrzena (FW oprava = opakovaný init při trvalém LOS_CLKIN, čeká na souhlas). Boot kalibrace č. 1 za studena (FPGA 23,9 °C): **rezerva A 14 / B 3 tapy (KRITICKÉ)**, ruční `tdc cal` A 14 / B 6, rekal. č. 7 A 16 / B 6; za tepla 16/18. Události za koncem 0. Pravidlo „≤ ~4 tapy → plán 110 MHz" splněno boot kalibrací B. 🔑 **Pokračovat zde (2026-10-15 odpoledne):** rozhodnout s uživatelem o 110 MHz (kap. 10.4 auditu); doměřit chladnější prostředí a studený start s připojeným signálem na B; opravit #295 (po souhlasu); #296 (errlog `from=0` opět `n:0`, `ERRLOG_K_TDC` neověřen).
✅ **2026-10-15 večer:** (a) **M3c** (zachycení boot kalibrace teplého startu) NEPROVEDENO — USB konzole mlčela na všech COM (STATUS #298). (b) **P&R test 110 MHz** (kopie mimo repo, jen `CLK_MHZ` + perioda v SDC): 6 ze 7 sestavení uzavře časování (slack +0,008…+0,51 ns vč. nejistoty 0,9 ns, na 100 MHz +1,33 ns), 1 ne (−0,415 ns); CLS beze změny → audit `audit/2026-10-10_volba-kmitoctu-hodin.md` kap. 10.7. Doporučení: zatím zůstat na 100 MHz (nejnižší rezerva jen u 1. kalibrace po náběhu hodin, kanál B byl ve všech měřeních odpojený; rozbor u STATUS #297). (c) **Opravy se souhlasem uživatele, v kódu, necommitnuto, ⬜ neověřeno na HW:** #295 automatický re-init Si5356 při trvalé ztrátě zámku (`si5356_lock_watch`, L-0156, errlog `ERRLOG_K_REFINIT`) a rezerva TDC + počet re-initů v `/api/state` (IPC_VERSION 23). Release: CM7 `.text` 655 768 → 657 136 B, CM4 267 956 → 268 316 B, 0 varování; `audit.py` 92/0/2; SPA `check.py --build` OK; nm ETH DMA OK.
✅ **2026-10-15 večer – konzole opravena a ověřena po power-cyklu (v0.16.1, STATUS #298, L-0158):** příčina = TX watchdog rozjel USB IN FIFO, když host neposlouchal; oprava `CDC_AbortTx` + vysílání jen pro přítomného hosta; tag `v0.16.0`, `v0.16.1` na `origin`. Po power-cyklu (OCXO ještě teplé): boot kalibrace č. 1 A 16 / B 18, Si5356 zamčen sám, `si_reinit` 0.
✅ **2026-10-15 večer – errlog opraven (v0.16.2, STATUS #296, L-0159):** příčina = poškozený (nesmazaný) slot brán za hlavu → každý boot přepsal minulý; oprava + test na desce (3 resety). Do M4 přibývá ověření zápisu `ERRLOG_K_TDC`/`REFRST` (teď jsou záznamy čitelné přes `errlog dump` a `/api/errlog`).
🔑 **Pokračovat zde (2026-10-16):** **M4 – studený start s připojeným kanálem B** (uživatel: „studený start necháme na zítra", STATUS #300): deska vychladlá ≥ 1 h, T-kus se signálem A na B, `tools/cold_start_log.ps1` od zapnutí, bez zásahu → ověří #295 (zámek do ~20 s, `si_reinit` ≥ 1), dá rezervu TDC A i B za studena a druhou řadu pro prahy `warmup_ready`. Rozhodnutí 100/110 MHz až po M4. Předpoklad: CM7 s novým `warmup_ready` a textem hlášky je nahraný (obě banky IPC v23).
(Dříve) 🔑 **Pokračovat zde (2026-10-15, splněno jako M3b):** **opakovat studený start (M3)** — 2026-10-14 po 55 min chladnutí se Si5356 nezamkl (`LOS_CLKIN`+`PLL_LOL` i při OCXO 45 °C, 19 min), hodiny FPGA visely v `ZOTAVENI`, kalibrace TDC neproběhla; teplý start hned OK (STATUS.md #295). Postup: vychladit ~55 min, od zapnutí logovat `http://10.0.0.106/api/state` po 5 s (`si5356_status`, `seq_meas`, `temp_ocxo_c`), v ~60 s zkusit UART `si5356` (re-init); konzole COM10 po ~190 s zmlkla, proto diagnostika přes ETH. Hotovo 2026-10-14: M1 (10× `tdc cal` za tepla: A 252 / B 250 pokaždé, rezerva 16/18, rozptyl 0 – rozdíl 257 vs 250 není statistický, viz `MERENI_A_KALIBRACE.md`), `selftest` 16/16 PASS. Rezerva TDC při studeném startu (krok 3) je tím zablokovaná; 110 MHz (2,2 GHz / 20) jen když rezerva mizí. Nezávisle: TODO #294 (vstupní cesta CH_A/CH_B) je hlavní zdroj šumu.

**Předchozí:** 2026-10-03 (pozdě) — TDC řetěz prodloužen (varianta B, FW 0x040A): 512 ALU/kanál, vzorkuje se každý druhý stupeň. Důvod: první CAL report z desky (FW 0x0408) ukázal ~32 ps/stupeň a 17–18 % hran za koncem 256stupňového řetězu (L-0125). Opravena i mez SHORT (L-0124, `7ada866`). Syntéza+P&R: `clk_p0_100m` 103,2 MHz, TNS 0, registry 76 %, logika 63 %, netlist 2 × 511 stupňů. Simulace: kontrola STRIDE 1 (model 32 ps) reprodukuje desku: 19 % za koncem, σ 351 ps; STRIDE 2: 0 za koncem, σ 28/32 ps, A−B 0,0 ps, 6/6 PASS. 🔑 **Pokračovat zde:** FW 0x040A na desce: pokrytí OK, ale σ okna ~1,9 ns — HOTOVO: pokrytí OK, ale σ okna ~1,9 ns (L-0125, ⚠️ otevřené); další krok výpis histogramu `tdc hist`.

**Předchozí:** 2026-10-03 (noc) — ✅ **SPI STM → FPGA opraveno** (FW 0x0408, ověřeno sondou: FPGA přijímá ACK, CRC sedí). Dvě příčiny: PHY mazala přijatý rámec (L-0120, `5a00b7f`) a vadný vstup pinu 54 na kusu Tang Nano (L-0121, výměna modulu). Měření z generátoru 10 MHz na CH_A běží reálně (~10 000 006 Hz). 🔑 **Pokračovat zde:** nahrát `Counter_FPGA.fs` FW 0x0408 (úklid voleb pinů, L-0122), konzole přímo do PC bez USB hubu (L-0123), pak `status` (`FW:0x0408`), `tdc cal`, `tdc` — ověřit CAL report (`nz` ≈ 170–180, „za koncem" ≈ 0), `fpgaraw` flags `0x41`/`0x43`.

**Předchozí:** 2026-10-03 (večer) — ✅ **Skutečný carry-chain TDC hotový (varianta b),
F-0201..F-0208 opraveny, ⬜ vše neověřeno na křemíku.** Detail → [audit/2026-10-02_fpga-tdc-napeti-dac.md](audit/2026-10-02_fpga-tdc-napeti-dac.md).
FPGA (`f968517`): `tdc.v` — 2 kanály po 256 přímo instancovaných `ALU` (STA 57 ps/tap, 14,5 ns na
řetěz), kalibrace code density ve FPGA (ring oscilátor + LFSR dělič), čas v jednotkách T_clk/16384
= 0,61 ps, přesný čas jen pro hranu na hranici okna (zmrazení vzorků + multicycle), hrany v okně
se počítají. FPGA už nepočítá kmitočet (host z `edge_count` a `dt`). Simulace Icarus (`sim/tb_tdc.sv`):
σ chyby okna 26/24 ps, střední chyba +1,3/−0,7 ps, rozdíl kanálů A–B 2 ps. Syntéza+P&R:
`clk_p0_100m` Fmax 101,3 MHz, TNS 0, logika 69 %, registry 74 %; netlist 512 `ALU` (kontrola
`sim/check_tdc_netlist.py`). Lekce L-0116..L-0119. STM: `fpga_meas_t.gate_ps`, emulátor dle RTL,
UART `tdc` / `tdc cal`, `status` řádek `TDC:`. 🔑 **Pokračovat zde:** flashnout OBĚ strany
(bitstream `impl/pnr/Counter_FPGA.fs` + CM7) po power-cyklu, pak `status`, `tdc cal`, `tdc`
(`nz` ≈ 170–180, `za koncem` ≈ 0 = řetěz pokrývá 10 ns; jinak řetěz rychlejší než STA model).

**Předchozí, 2026-10-03:** 🟡 **GPS TIMEPULSE: oprava F-0218 [S1] + audit UBX
konfigurační cesty (6 nálezů, verdikt podmíněně funkční).** Zápis →
[`audit/2026-10-03_gps-timepulse.md`](audit/2026-10-03_gps-timepulse.md).
Dotaz uživatele „proč nejde 1PPS signál z GPS": firmware posílal NEO-7M konfiguraci staré
desky 2.0, tedy **100 kHz s fixem** (reference HW PLL, která na desce 2.1 není). Na FPGA PIN33
(`GPS_CLK_Buff`, `GPS_1PPS`) tak 1PPS nikdy nebyl. **Opraveno `3cbbdb9`:** s fixem 1 Hz,
bez fixu dál 10 Hz (zadání uživatele). Do STM32 1PPS nevede; v další revizi tam povede jen
10 MHz z OCXO. Build CM7 0 varování, `audit.py` 92/0/2, `.text` 631 032 → 631 024 B
(kratší řetězce), rámec ověřen v disassembly. ⬜ **neověřeno na HW** (osciloskop na
R50/PIN33 po power-cyklu). Lekce **L-0113**.
Otevřené: **F-0219 [S3]** TP5 se posílá jednou, naslepo, jen do RAM modulu (skupina B),
**F-0220 [S3]** Fáze B musí 1PPS validovat periodou, protože bez fixu jde na týž pin 10 Hz
(skupina C), **F-0221** komentář o zámku HAL v `gps_init` neplatí pro HAL 1.11.6 (A, `docs:`),
**F-0222** blokující TX 37 ms v UiTasku (C), **F-0223** UBX-ACK zničí jednu NMEA větu (A),
**F-0224** dokumentace (3 místa opravena `docs:`, hlavička `gps.h` otevřena).
✅ **F5 téhož dne (na pokyn uživatele: skupina A + F-0219 periodicky 1×/min):**
`01c7e25` **F-0223** (parser se resynchronizuje na `$`, `RSY:` v `gpsraw`), `12ec7ac`
**F-0219** (`gps_tick` posílá TP5 1×/min) + **F-0222** (`ubx_send` přes IT TX, bez spinu)
+ **F-0221** (komentář o zámku HAL), `docs:` **F-0224** (hlavička `gps.h`). Build CM7
0 varování, `audit.py` 92/0/2, `.text` 631 024 → 631 080 → 631 600 B, v disassembly
`gps_tick` (mez 59 999 ms) a kritická sekce kolem `HAL_UART_Transmit_IT`. Lekce
**L-0114**, **L-0115**. Otevřený zůstává jen **F-0220** (požadavek na Fázi B).
⬜ **vše neověřeno na HW.**
🟡 **Přezkum vlastních oprav téhož dne:** 3 nálezy. **F-0225 [S3]** oprava F-0218 převzala
střídu 50 % → 1PPS s pulzem 500 ms; na upřesnění uživatele opraveno `b8019dd` (pulz 100 ms,
`isLength`, flags 0x7F). **F-0226 [S4]** komentář „Blokující TX" v `gps.h:93` po `12ec7ac`,
**F-0227 [S4]** `gps glonass` hlásí „odesláno" bez ohledu na výsledek — obojí **opraveno**
(`7219e0a` + `docs:`). Z dnešního GPS auditu zůstává otevřený jen **F-0220** (požadavek na Fázi B).
🔑 **Pokračovat zde:** HW test po power-cyklu: osciloskop na R50/PIN33 (bez fixu 10 Hz / 50 ms,
s fixem 1 Hz / **pulz 100 ms**, **žádný vynechaný pulz kolem minutového TP5**), `gpsraw` → `UBX:n/0`
roste o 1/min, `RSY` roste ~1/min, `SENT` dál přibývá.

**Předchozí, 2026-10-01:** ✅ **Hlubsi audit SPI v2 protokolu
(STM+FPGA) + oprava nalezu.** Krizova kontrola kazdeho pole `tx_b[]`
(`spi_app.v`) proti `parse_data()` (`fpga_freq.c`) bajt po bajtu — VSECH
15 poli DATA ramce (frequency_x100000..status_flags) sedi presne, vcetne
CRC pokryti (0..125 na obou stranach) a endianity SEQUENCE. **Zadna
neshoda.** FPGA funkcni simulace **nebyla mozna** (zadny Verilog
simulator v prostredi — jen synteza/P&R/timing, zapsano jako zname
omezeni metody, ne jako "otestovano").
🔴 **Nalezeno: `fpga_freq_format_info()` sliboval v komentari "zkontroluj
FW_VERSION v status/fpgaraw" pri podezreni na bring-up bitstream, ale
`status` FW_VERSION nikdy nevypisoval** — diagnostika, na kterou komentar
odkazoval, neexistovala. **Opraveno** (`fix: d6100be`): `status` ted
vypisuje FW/CAPS/CLK/WIN z posledniho DATA ramce (kdyz uz nejaky prisel).
Build 0 varovani, `audit.py` 92/0/2, `.text` +80 B (overeno v obraze).
⬜ neovereno na HW.
**Zbyva (NENI oprava, je to nove feature scope — nezahrnuto bez
samostatneho zadani):** STM nikdy neparsuje `window[0]`/`window[1]`
(abs 68-99), neposila SET_CONFIG (GATE tlacitko na displeji proto porad
nic nedela), nezada CAL report (0xA0) — vsechny tri jsou v
`FPGA_PROTOCOL_V2_NAVRH.md` vyslovne oznacene "volitelne", tedy vedomy
nedodelek, ne prehlednuty.

**Předchozí, 2026-10-01 (dřívější dnešní zápis):** **mimo audit cyklus: SPI PHY FPGA
presunuta z 10 MHz na 100 MHz (clk_p0_100m) + CDC vuci 10MHz aplikaci.**
Zadani uzivatele po diskuzi o limitech SPI rychlosti (viz konverzace
2026-10-01). Komplet:
- **Duvod:** `spi_slave_phy.v` oversampluje SCK vlastnim `clk` (zadny
  dedikovany clock vstup) — na 10 MHz byl spolehlivy strop jen ~2 MHz SCK
  (5x oversampling rezerva dle vlastniho komentare souboru), hluboko pod
  kontraktem (cil 6 MHz / max 10 MHz). Na 100 MHz (uz existuje na desce,
  REF_100MHz ze Si5356) je stejna rezerva ~20 MHz.
- **RX smer (PHY->app) nepotreboval zmenu** — `fe_s`/`rx_valid_pulse`
  v `top.v` byl uz od zacatku spravny 3-stupnovy toggle-sync, driv jen
  no-op v ramci stejne domeny.
- **TX smer potreboval novy CDC.** Misto noveho 1024b zachytavaciho
  registru (nevesel by se — registry FPGA byly na 79 %, 5245/6693) zvolen
  levny navrh: novy mezistav `S_TX_ARM` v `spi_app.v` (frame_ok padne
  CELY jeden takt clk_ref_10m = 100 ns pred prepisem `tx_b[]`) + 3-stupnovy
  level-synchronizer `txv_s` v `top.v` (+3 registry, stejny vzor jako
  `fe_s`). `tx_frame_flat` zustava kombinacni vodic bez noveho registru —
  bezpecne diky te 100ns rezerve (~3,3x nad potrebu 3-taktoveho/30ns
  zpozdeni synchronizeru). Bez tohohle mezikroku hrozil torn ramec (nova
  data + stara CRC) behem ~30ns okna — stejna trida vady, jakou uz projekt
  resil v ramci JEDNE domeny (puvodni komentar "audit V3" u `frame_ok`).
- **Overeno:** synteza+P&R cisty (0 chyb, stejne 1 benigni WARN jako driv),
  registry 5245→**5248** (+3, presne `txv_s`), **TNS=0 na obou hodinovych
  domenach** (0 selhavajicich koncovych bodu setup i hold v Gowin STA),
  Fmax clk_p0_100m=101,4 MHz (pozadavek 100 MHz), clk_ref_10m=51,6 MHz
  (pozadavek 10 MHz). STM strana beze zmeny (SCK target zustava 1 MHz
  bring-up, hluboko pod novym i starym stropem).
  Commit `feat(fpga)`: `7affd41`.
  ⬜ **Neovereno na HW** — deska jeste neni zapojena, zadny realny SCK
  signal tudy jeste neprosel.
- 🟡 **FIXREVIEW 2026-10-01 (sebekontrola téhož dne) — nalezena a opravena
  JEDNA nepřesnost, žádná funkční vada.** `txv_s` je `reg [2:0]` se čtením
  `txv_s[2]` — tedy **skutečně 3stupňový** synchronizér (shodný vzor s
  `fe_s`/`resA_s`/PHY vlastními `sck_s`/`cs_s`/`mosi_s`), ale komentáře
  v `top.v`/`spi_slave_phy.v` i tenhle zápis ho PŮVODNĚ označovaly jako
  „2stupňový" — čistě popisná chyba (commit `7affd41`), ne chyba kódu;
  3stupňová realizace je BEZPEČNĚJŠÍ než popsaná 2stupňová varianta, takže
  marže (100ns/30ns ≈ 3,3×) platí a je spíš konzervativnější, ne horší,
  než jak bylo tvrzeno. Opraveno `docs:` komentářem (3 soubory). Dál
  prověřeno a BEZ NÁLEZU: (1) `S_TX_ARM` nemění prioritu RX zpracování
  (ta zůstává vázaná jen na `S_IDLE`, nedotčeno); (2) race `meas_dirty`
  vs. souběžný `new_meas` v přesně té samé hraně — **existoval už
  PŘED touto změnou** (textové pořadí přiřazení v původním `S_IDLE` dávalo
  `case`-větvi přednost před `if(new_meas)` větví na stejném signálu);
  můj zásah ho NEZHORŠIL, spíš zúžil (`S_IDLE` už `meas_dirty` vůbec
  nepíše, takže na jeho rozhodovací hraně ke kolizi dojít nemůže) — je to
  ale pořád **latentní, předchozí nález**, mimo rozsah dnešní CDC opravy,
  nezapsaný jako nové F-číslo (žádný pozorovatelný dopad: `h_freq`/atd.
  se aktualizují vždy, jen `meas_dirty` flag by se teoreticky mohl ztratit
  na jedno okno — příští `new_meas` o ~100-250ms později to srovná). Pokud
  má mít formální nález, je to kandidát na **FPGA_PROTOCOL** audit, ne na
  dnešní práci.
🔑 **Pokracovat zde:** az bude nova deska zapojena, ozkouset SCK postupne
nad dnesnich 1 MHz (STM `FPGA_SCK_TARGET_HZ`) — novy FPGA strop dovoluje
az ~10 MHz s rezervou, ale zvysovat SCK az PO overeni 1 MHz linky
(postupne, s merenim, ne naslepo).

**Předchozí, 2026-09-30:** ✅ **F-0200 OPRAVENO** + **mimo
audit cyklus: SPI protokol CM7 driveru migrován v1→v2 (128B ramec) a
pripravena FPGA RTL pro novy dvoukanalovy vstupni modul.** Vse na explicitni
zadani uzivatele (priprava FPGA komunikace pred pripojenim nove desky), ne
jako soucast auditni smycky — zapsano sem kvuli stopovatelnosti.
- **F-0200 [S4] opraveno:** `app_gpsdo.c:8146` (demo dlazdice "eased cislo")
  prehozen z `ui_font_mono_25` (nema `+`) na `ui_font_mono_22` (plny charset).
  Cist `fix:` commit `6152c1a`, build 0 varovani, `audit.py` 92/0/2. ⬜
  neovereno na HW (cist kosmeticky, demo obrazovka).
- **v1→v2 migrace SPI ramce** (`fpga_freq.c`/`.h`, commit `4910330`):
  `FPGA_FRAME_LEN`=128 (bylo 64), `FR_VERSION`=0x02, CRC 0..125 (bylo 0..61,
  pozice 126/127), 4 nova pole `fpga_meas_t` (fw_version/caps/clk_status/
  win_count, abs offset 60-65). **Kriticky zachycen L-0012 vzor v miste
  vzniku** — `freertos_task_uart.c` (`fpgaloop`/`fpgaraw`) mely vlastni
  `uint8_t rx[64]` nezavisle na `FR_LEN`; pri 128B ramci by
  `HAL_SPI_TransmitReceive` prepsal zasobnik o 64 B navic. Opraveno soucasne,
  ne jako zapomenuty sourozenec. Fixreview sebe sama: nalezena a opravena
  `-Wsign-compare` regrese (`int i < FPGA_FRAME_LEN` — unsigned porovnani),
  audit baseline obnovena (92/0/2). Disassembly potvrzuje nova pole se
  skutecne ctou z abs offsetu 60/62/64/65 a zapisuji do struktury
  (`ldrh/ldrb [r4,#60..65]` → `strh/strb [r3,#54..59]`). ⬜ **neovereno na
  HW** — cilova FPGA jeste neposila v2 ramec (stara deska mrtva, RX0:FF).
- **FPGA RTL priprava pro dvoukanalovy modul** (`top.v`+4 dalsi soubory
  v `Frequency_Counter_FPGA_Module/`, commit `5f56bff`): novy
  `coarse_edge_detect` (jednohodinovy debounce misto 4fazoveho
  `phase_oversampler`), dva symetricke kanaly CH_A/CH_B sdileji `win_recip`
  ze stareho `spi_app.v` (beze zmeny), `FW_VERSION` 0x0201→0x0300. Synteza +
  P&R cisty (0 chyb, 1 benigni WARN). Fixreview (`coarse_edge_detect` —
  cisty 2-FF synchronizer + stavovy automat, zadny race) nenasel zadnou
  novou vadu. CH_B mozna jednorazova staleness o jedno okno zdokumentovana,
  ne opravena (nizka zavaznost, zdedena z `win_recip`). Symetricke rozlozeni
  na die NEreseno (Gowin floorplan LOC/region syntax neoverena). ⬜
  **neovereno na HW** — bitstream jeste nenaflashovan.
- **Dodatek 2026-10-01 (oprava uzivatelem):** reference pro merici
  kmitocet je **JEDNY hodiny REF_100MHz ze Si5356 + carry-chain TDC
  v FPGA fabric** (dle `citac_zadani_predavaci.md`), NE 4fazovy vernier
  (ten je metoda STARE desky). Dnesni `coarse_edge_detect` (`top.v`) tenhle
  carry-chain TDC jeste neimplementuje (`fine` natvrdo 0) — je to vedomy
  mezikrok pro elektricky bring-up, ne finalni presnost. Zaroven zjisten
  limit rychlosti teto docasne implementace: debounce potrebuje 2 takty
  synchronizeru + cely LOW usek mezi hranami, tedy ~clk_p0/3..clk_p0/2 ≈
  **33-50 MHz pri 100 MHz clk_p0** — hluboko pod cilovou specifikaci
  (200 MHz primo / 1,1 GHz pres ÷10), protoze zadna predelicka na nove
  desce jeste neni a FPGA cte signal primo. Dopsana poznamka do
  `spi_app.v`+`top.v` (komentare, `docs:` commit `b4b81fd`): protokolova
  pole S1/S2/fine/hist (caps bit4 rezerva) maji LSB=2,5 ns odvozene z
  vernieru a pri prechodu na skutecny carry-chain TDC se musi PRESKALOVAT
  (nove LSB ~22 ps/bin ~50 ps), ne jen propojit signaly.
🔑 **Pokracovat zde:** az bude nova deska zapojena — naflashovat FPGA v2
bitstream + tento CM7 build (obe strany musi mluvit v2 soucasne, jinak CS
zvedne v pulce ramce a CRC nikdy nesedi), pak `fpgaraw`/`status` na overeni
linky. Zbytek otevreneho auditniho backlogu (viz predchozi zaznamy nize)
cekal nedotceny.

**Předchozí, 2026-09-29 (noc, vyšetření) — 🔴 `FONTY:
preskocenych glyfu 6` vysvětleno — nalezen F-0200 [S4].** Zápis →
[`audit/2026-09-29_fonty-preskocene-glyfy.md`](audit/2026-09-29_fonty-preskocene-glyfy.md).
`app_gpsdo.c:8146` (demo dlaždice „eased číslo", okno PŘÍKLADY ANIMACÍ,
`s_view=25`) formátuje `"%+ld"` (vynucené znaménko `+` u kladných hodnot),
ale `ui_font_mono_25` má v sadě `-`, ne `+` (ověřeno v `gen_fonts.js` i
v kompilovaném fontu — glyfy skáčou `41→44`, `42`/`43` chybí). Jediný
výskyt `"%+` v celém CM7. Kladné hodnoty demo ukazuje bez znaménka; nulový
dopad na měření (čistě interní testovací obrazovka). Kontrastní precedent
v tomtéž souboru (`app_gpsdo.c:3907-3909`, ODCHYLKA×N) řeší identickou
třídu správně volbou `mono_30` (má `+`/`-`).
🔑 **Pokračovat zde:** oprava čeká na volbu varianty — (1) přepnout tuhle
jednu `prim_draw_text` na plný-charset font (`mono_22`, nízké riziko,
žádný zásah do fontů), nebo (2) přidat `+` do `ui_font_mono_25` a
přegenerovat (konzistentní s precedentem 2026-08-29, o něco dražší).

**Předchozí, 2026-09-29 (noc, HW test):** ✅ **F-0197 + F-0199
OVĚŘENY NA HW po reflashi + power-cyklu.** Deska přešla mezitím na jiný
COM port (COM10, ne COM8 — `tools/uartq.ps1 -Port COM10`). `status` →
`Reset: power-on` (skutečný studený start), `ULOZISTE: syscfg OK | calib OK
| sestavy OK | flightrec OK | errlog OK`; `selftest` → `SELFTEST: 16/16
PASS`; `scpi CALC:LIM:STAT?/LOW?/UPP?` → `0`/`0.00000`/`0.00000` (zdravá
SCPI cesta nad `g_meas_cfg`, žádný pád/NaN). Žádná regrese — přesně
očekávaný výsledek (vada F-0199 je ve výplňových bajtech struktury,
funkčně neviditelná, ověření dokazuje „bez regrese", ne přímo „garbage tam
byla"). Zápis doplněn do `docs/audit/2026-09-29_fixreview-f0197.md` a
`docs/LESSONS.md` L-0109.
📎 Vedlejší pozorování (nesouvisí, nesledováno dál): `status` hlásil
`pokusy o zachranu: syscfg 1` (existující mechanismus F-0098) a `FONTY:
preskocenych glyfu 6` — obojí mimo rozsah dnešní opravy.
🔑 **Pokračovat zde:** další kolo fixreview (kandidáti: F-0187 fázová
pyramida, F-0188/192 nulování při změně signálu, F-0193 díry v SEQUENCE),
nebo prošetřit `FONTY: preskocenych glyfu 6` (L-0017 — počitadlo existuje
právě proto, aby se nenulová hodnota nepřehlédla).

**Předchozí, 2026-09-29 (noc):** 🟢 **Přezkum vlastní opravy
F-0186 — 0 nových nálezů, verdikt funkční.** Zápis →
[`audit/2026-09-29_fixreview-f0186.md`](audit/2026-09-29_fixreview-f0186.md).
Uživatel zvolil pokračovat dalším kolem fixreview. F-0186 (přepočet délky
okna z přesných tiků místo `gate_time_ns`, kterou FPGA posílá jako floor —
7 souborů, +163/-50) je největší a nejrizikovější oprava „kritického
průchodu" 2026-09-27, ideální kandidát na chybu „převod se udělal jen na
některých místech". Staticky ověřena matematika `fpga_freq_dt_ticks()`
(`round(gate_ns/2,5)`, round-trip pro sudé i liché `dt` doložen ručním
přepočtem) a **všech 56 výskytů** `gate_time_ns`/`gate_ns` v CM7 prošlo
klasifikací — každé zbylé přímé použití syrového `gate_ns` je buď veřejné
API, které tikový převod dělá interně samo, nebo má toleranci o 5–8 řádů
větší než chyba floor zaokrouhlení (~2×10⁻⁹ relativně), nebo je čistě
diagnostický výpis. **Žádný přehlédnutý sourozenec** (na rozdíl od F-0199).
🔑 **Pokračovat zde:** další kolo fixreview (kandidáti: F-0187 fázová
pyramida, F-0188/192 nulování při změně signálu, F-0193 díry v SEQUENCE —
zbytek „kritického průchodu" ještě nepřezkoumán), nebo HW ověření F-0199.

**Předchozí, 2026-09-29 (pozdě večer):** 🟡 **Přezkum vlastní
opravy F-0197 — 1 nový nález F-0199 [S3], oprava NEproběhla.** Zápis →
[`audit/2026-09-29_fixreview-f0197.md`](audit/2026-09-29_fixreview-f0197.md).
`/audit-modul` přišel bez jména modulu, žádný `nezačato` nezbýval, takže
podle precedentu (stejný jako u F-0153→F-0155/156/157 a F-0194→F-0196)
vybrán přezkum poslední kódové opravy.
🔴 **F-0199 [S3]:** oprava F-0197 (`syscfg.c:256-271`) se odvolává na vzor
z `scpi.c`/`app_gpsdo.c` okno MATH/`setup.c` („stejný vzor jako…"), ale
**nedodržuje ho úplně** — všechny tři sesterské implementace nejdřív
přečtou `g_meas_cfg` do lokální kopie (`c = g_meas_cfg;`) a teprve pak
přepíší pojmenovaná pole; F-0197 tenhle první krok vynechala, takže
lokální `meas_cfg_t c;` zůstává neinicializovaná a výplňové bajty
struktury (mezery kolem `uint8_t` párů před `double` poli, zarovnání 8 B)
se do globálu zapíšou jako obsah zásobníku UiTasku. **Dnes bez
pozorovatelného dopadu** (jediné místo s `memcmp` nad `g_meas_cfg`,
`ipc.c:630-636`, porovnává dvě kopie vzniklé ze stejného zdroje ve stejném
okamžiku, takže je vůči tomu bezpečné) — riziko je latentní pro budoucí
kód. Potvrzeno i negativně: `-fanalyzer -Wmaybe-uninitialized` (GCC 14.3,
stejné flagy jako produkční build) tuhle třídu vady nezachytí — najde ji
jen srovnání proti sesterským implementacím.
✅ **F-0199 OPRAVENO 2026-09-29** (uživatel schválil skupinu A). Přidán
řádek `taskENTER_CRITICAL(); c = g_meas_cfg; taskEXIT_CRITICAL();`
(`syscfg.c:257-258`). Build Release CM7 0 varování, `tools/audit.py`
92/0/2, `.text` 629 704 → **629 752 B** (+48 B), v disassembly ověřeny
**dva páry** `vPortEnterCritical`/`vPortExitCritical` uvnitř
`syscfg_load()` (nová sekce čtení + stávající sekce commitu). Nová lekce
**L-0109** („citovat vzor nestačí, musí se dodržet celý"). ⬜ **Neověřeno
na HW** — čeká na reflash + power-cyklus.
🔑 **Pokračovat zde:** HW ověření F-0199 (`selftest` 16/16, `ULOZISTE:
syscfg OK`, okno MATH/LIMITY beze změny chování) — čistě potvrzení „bez
regrese", žádný nový pozorovatelný jev se neočekává.

**Předchozí, 2026-09-29:** 🟢 **Modul „optimalizace" (průřezový,
F3) — 0 nových nálezů, verdikt funkční.** Zápis →
[`audit/2026-09-29_optimalizace.md`](audit/2026-09-29_optimalizace.md).
Cíleně prověřeny optimalizační mechanismy **mimo** už hotová jádra modulů 8
(vykreslovací řetězec) a 24 (matematické funkce): `isqrt32` (gradient.c),
DMA2D backend + copy-forward (fresh re-čtení, potvrzuje F-0032..F-0140 beze
změny), glyph akcelerace (`prim_set_glyph_accel` — 3 párová volání, žádný
únik stavu), `gate_same()` guard (STATUS #88), decimační pyramidy
`trend_feed` vs. `sensor_hist.c` (typy `int32_t`/`float` v pořádku, L-0031
dodrženo), `dchg()` invariant u volatile globálů (`g_freq_info`/`g_spi_text`
— NUL vynucen explicitně, past se dnes neaktivuje), web `mdev()` po F-0182
(potvrzeno O(N), ne O(N²)). Žádný S1/S2/S3. Kód neměněn (F3 čistá, beze
zásahu).
🔑 **Pokračovat zde:** HW-dependentní optimalizace #140 (SDCLK 100 MHz) a
#144 (SDMMC 25/50 MHz) čekají na HW úpravu (odpor + kondenzátor), nejsou to
nálezy kódu — zůstávají v `STATUS.md`.

**Dodatek, 2026-09-29 (tentýž den):** Uživatel upřesnil zájem na
**efektivitu funkcí** konkrétně. Doplňkově prověřen dispatch tiku UI
(`app_gpsdo_tick`/`app_gpsdo_tick_anim` — čistý `s_view` dispatch, žádná
práce navíc pro neviditelná okna) a smyčka `StartFpgaTask` (~20 Hz poll —
levné formátování + drahé kreslení jen při změně, stejný vzor jako
`dchg()`). Citován precedens **F-0039/L-0021** (rekonstrukce ADEV z datalogu:
173 µs QSPI režie/záznam → dávka 64 = 1 h 47 min → ~4 min) jako doklad,
že tahle třída chyby v projektu už byla hledaná, nalezená a opravená.
**Nalezen a OPRAVEN F-0198 [S4]:** `CLAUDE.md:711` tvrdil „Největší CPU
výhra zůstává -O2/Release", ale `.cproject` (obě jádra) má Release
prokazatelně na `-Os` (potvrzeno grepem konfigurace) a zbytek dokumentu
to opakovaně stejně dokumentuje — čistě dokumentační rozpor. Uživatel
schválil skupinu A, opraveno (`CLAUDE.md:711`, čistě `docs:`, žádný
kód/`.cproject` se neměnil). `🔁` záznam doplněn k L-0008.

**Třetí kolo, tentýž den — revize CELÉHO kódu (105 vlastních souborů
CM7+CM4) s cílem optimalizace.** Doplňkově prověřeny `freertos_task_sensors.c`
(nejhustěji CPU-zdokumentovaný soubor projektu — každé rozhodnutí má
naměřené %), `gps.c` (NMEA parser O(1)/znak, `gps_get()` ~200 B kopie pod
kritickou sekcí — už vědomě zdokumentováno v `scpi.c:1076`, zanedbatelné),
UART RX smyčka (čistě interaktivní) a CM4 `lwip_app.c` (standardní ~1 ms
polling, pokryto moduly 12/22). **Žádný nový nález** — jediný nález celé
třetí revize zůstává F-0198 (viz výše, opravený). Nezkontrolováno cíleně
na výkon (jen funkčně, jinými moduly): `scpi.c`/`scpi_tcp.c`, QSPI write/
erase cesty ve `w25q.c`/`w25q_store.c`, zbytek web SPA JS mimo `mdev()`.
Detaily → `docs/audit/2026-09-29_optimalizace.md`, sekce „Třetí kolo".

**Předchozí, 2026-09-28 (večer):** 🟢 **Modul 24, DRUHÉ KOLO (F3,
souběh + kontrola proti `LESSONS.md`) — 1 nový nález, opraveno a ověřeno na HW.**
Zápis → [`audit/2026-09-28_matematika-druhe-kolo.md`](audit/2026-09-28_matematika-druhe-kolo.md).
✅ **F-0197 [S3]:** `syscfg_load()` (`syscfg.c:249-259`) byla **páté** místo, které
přepisovalo `g_meas_cfg` po jednotlivých polích bez `taskENTER_CRITICAL()` — L-0018
(2026-09-18, F-0052+F-0096) dřív opravila stejnou třídu ve **čtyřech** tehdy
známých místech (`scpi.c`, `ipc.c`, okno MATH, `setup_load`) a doslova zdůvodnila
proč (roztržená dvojice `lo`/`hi`), ale `syscfg_load()` do sweepu nespadla. Dopad
je užší než u F-0052 (jen `alarm_tick()` čte `limit_en`/`alarm_en` z tohoto okna,
ne `lo`/`hi`), proto S3 jako F-0096, ne S2 jako F-0052. Opraveno stejným vzorem
jako `setup_load()` (lokální kopie + atomický commit); build 0 varování,
`.text` +32 B, `bl vPortEnterCritical/vPortExitCritical` ověřeno v disassembly.
✅ **Ověřeno na HW** po reflash CM7 + power-cyklu: `SELFTEST: 16/16 PASS`,
`Reset: power-on`, `ULOZISTE: syscfg OK`, žádná anomálie. Zbytek modulu
(`meas_math.c`, `phase_noise.c`, `meas_present.c` celé, `fpga_freq_hires_*`)
prošel ručním rozborem znovu — nic dalšího nenalezeno.
🔑 **Pokračovat zde:** zbytek otevřených nálezů (F-0003, F-0061, F-0152,
F-0154, F-0168, F-0176, F-0181) čeká na skupinu C — reálná FPGA data,
CubeMX regen, nebo vědomě zamítnuto měřením; žádný z nich nejde vyřešit
dalším F3 přezkumem.

**Předchozí, 2026-09-28 (odpoledne):** 🟢 **F-0194 + F-0195 ověřeny na HW, nalezen
a opraven F-0196 (test vlastní opravy F-0194 byl sám vadný).** Deska bez FPGA i bez
GPS (obojí odpojeno). Zápis →
[`audit/2026-09-28_hw-test-f0194-f0195-f0196.md`](audit/2026-09-28_hw-test-f0194-f0195-f0196.md).
- **F-0194** (SCPI `*TST?` TCP/HTTP vs USB): `scpi *TST?` → `1`, `scpi ipc *TST?` →
  `CM7:1 IPC:1 SHODA` — obě cesty teď hlásí stejnou hodnotu. ✅ ověřeno.
- **F-0195** (datalog mixoval kmitočty přes hranici změny signálu): reprodukce
  `fpgasim on 10000000` → mid-period `fpgasim on 10500000` dala záznam s čistou
  hodnotou `10.500.000,00000Hz`, ne směs. ✅ ověřeno.
- 🔴 **Nalezeno při testu: `SELFTEST: 15/16 FAIL #12`** — nový test, který F-0194
  přidala do `ipc_selftest()`, spoléhal na to, že `ipc_stamp()` propíše
  `g_selftest_res` do lokální testovací kopie snapshotu; nepropíše (jen `memset` +
  magic/version/size). Produkční cesta (`ipc_scpi_src_from_snap`) byla v pořádku,
  vadný byl jen test. **F-0196 [S3]**, opraveno (`ipc.c:852,854`), L-0108.
  ✅ **ověřeno na HW** — po opravě + reflash CM7 + power-cyklus `SELFTEST: 16/16 PASS`.
- ⚠️ **SW reset (`-rst`) po flashi znovu nedal probudit USB CDC konzoli** (COM8 mlčel,
  SWD přitom funkční) — stejný jev jako `2026-09-27_hw-test-modul24.md`. Pomohl jen
  fyzický power-cyklus, dvakrát (po prvním i po druhém flashi).
- ✅ **Vizuální kroky ověřeny na HW 2026-09-28** (`fpgasim on 10000000 50` kvůli
  šumu pro Allan; uživatel u desky se díval přímo na displej): **F-0177**
  (`docs/audit/2026-09-26_matematika-mereni-2.md`) — jednotka „Hz" a nejisté
  desetiny menším šedým fontem, modré podtržení pod poslední důvěryhodnou
  číslicí, přesně dle návrhu. **F-0191** (`docs/audit/2026-09-27_matematika-kriticky.md`)
  — pás nejistoty v okně ALLAN rovnoměrný, bez tmavších svislých pruhů.
- 🔑 **Pokračovat zde:** rekonstrukce po WARM resetu (na rozdíl od POR) a cokoli
  závislé na reálném FPGA rámci zůstává neověřené — GPS i FPGA jsou teď odpojené.
  Zbytek otevřených nálezů (F-0003, F-0061, F-0154, F-0168, F-0176, F-0181) čeká
  na skupinu C (viz „Souhrn nálezů" níže) — většina potřebuje reálná FPGA data
  nebo CubeMX regen, ne jen další HW test.

**Předchozí, 2026-09-27 (noc):** 🟢 **Modul 24, KRITICKÝ PRŮCHOD — F5 hotová
(A + B s doporučenými variantami), všech 8 opraveno (vč. F-0193), HW TEST PROVEDEN
(zásadní část potvrzena přímo na desce).** Zápis →
[`audit/2026-09-27_matematika-kriticky.md`](audit/2026-09-27_matematika-kriticky.md).
- `98c4394` **F-0186 [S2]**: délka okna z **přesných ticků** 2,5 ns (`fpga_freq_dt_ticks`),
  ne z `gate_time_ns` (FPGA posílá floor) — hi-res, statistika, datalog, perioda, velké
  číslo; `fpgasim` teď skládá rámec jako FPGA (dřív vadu maskoval). Lekce L-0099.
- `35ca1ff` **F-0187 [S3]**: **fázová pyramida** — MDEV/TDEV nad 10 s jsou standardní MDEV
  (dřív bílý PM 3×/10× vysoko a klasifikovaný jako blikavý). RAM +2,9 kB. L-0100.
- `b619ea8` **F-0188 [S3] + F-0192 [S4]**: při nulování se vyprázdní fronta i akumulátor
  a konzument zahodí vzorek jiného signálu; detekce změny signálu z hi-res. L-0101.
- `4eee405` **F-0189 [S3]**: rekonstrukce z datalogu jen **posledního souvislého úseku
  téhož signálu**, po zapnutí napájení vůbec. L-0102.
- `d448b57` **F-0190 [S3]**: web — souvislost `seq_meas`, díry do 1 % řady tolerované
  (jinak by padla obnova po F5), poll řadu restartuje s důvodem v `aWarn`. L-0103.
- `378569b` **F-0191 [S4]**: pás nejistoty Allanova grafu blenduje každý sloupec jednou.
- `7f65f4a` **F-0193 [S4]** (nalezen kontrolou téhož vzoru): díry v `SEQUENCE` se počítají
  (`status` → `SEQ FPGA`) a vzorek s dírou se zahodí; totéž při ztrátě signálu (SEQ při ní
  stojí, díra by nebyla vidět); `fpgasim` měří na pevné mřížce + injektor `fault gap`. L-0104.
  Přitom opraveno nepravdivé tvrzení v CLAUDE.md, že FPGA drží měření do ACK.
- **HW test proveden po power-cyklu** ([`audit/2026-09-27_hw-test-modul24.md`](audit/2026-09-27_hw-test-modul24.md),
  `../STATUS.md` TODO #255): **`selftest` 16/16 PASS** vč. nových vektorů (F-0186, F-0187,
  F-0193) poprvé na reálném křemíku; **F-0186** opakovaně přesná hi-res hodnota na
  asynchronním kmitočtu (žádný posun z floor hradla); **F-0188/F-0192** změna signálu
  vynulovala pyramidu právě jednou; **F-0193** klidový stav `diry 0` i injektor
  `fpgasim fault gap` → `diry 1 (zmeskano 3 mereni)` přesně podle návrhu; **F-0189**
  POR-skip potvrzen (`ADEV rekonstrukce: preskocena — start po zapnuti napajeni`).
  ⬜ **Neověřeno:** rekonstrukce po WARM (ne POR) resetu a vizuální kroky F-0177/F-0191
  (`screenshot` přes USB CDC je best-effort a při čtení hostem se zasekl na ~30 %).
  Během testu spontánní výpadek desky (USB+síť+SWD najednou, vyřešen power-cyklem) —
  podezření na `cm4 restart` **vyvráceno** (`errlog` neobsahuje `NET reboot`, příkaz se
  k firmwaru vůbec nedostal), skutečná příčina neznámá, `cm4 restart` netestován.
  Nalezeno a opraveno: regrese F-0189 ve `status` (`a83bf1d`, L-0105) a **F-0194 [S3]**
  (`*TST?` přes TCP/HTTP vždy FAIL, `72bf839`, L-0106) — obojí ⬜ neověřeno na HW.
- 🔑 **Pokračovat zde:** ověřit F-0194 na HW (`scpi *TST?` vs `scpi ipc *TST?` → SHODA);
  vizuální ověření (F-0177 podtržení, F-0191 pás) potřebuje buď fyzický pohled na
  displej, nebo vyjmout SD kartu po `screenshot sd`/`screenshot all`.

**Předchozí, 2026-09-27:** 🟡 **Modul 24, TŘETÍ PRŮCHOD — F5 hotová
(skupiny A+B), ⬜ vše neověřeno na HW.**
- `6047fec` **F-0183 + nový F-0184 [S2]**: statistika se nuluje při změně SIGNÁLU
  (relativně > 10⁻⁴), ne při změně počtu celých číslic — signál přesně na 10 MHz ji
  dřív nuloval při každém překmitu přes hranici dekády (simulace: 1931 nulování na
  4000 měření → 1).
- `724e3f7` **F-0182**: webová `mdev()` klouzavým oknem nad druhými diferencemi
  (~20×), ne prefixovými součty fáze — ty ruší číslice (3,6·10⁻⁵ s offsetem, L-0096).
- `e5d7521` **F-0180**: **IPC v19** (`double freq4_hz` v bývalých `offset`+`drift`,
  layout beze změny), SCPI + JSON `freq_hz` s **15 platnými číslicemi**, datalog
  ukládá **IEEE double** (starý x1e5 se pozná podle exponentu). ⚠️ **Flashnout obě banky.**
- `f81e25a` **F-0185 [S3]** (mimo modul, na žádost uživatele): USB SCPI `GATE?`/`CHAN?`/
  `INIT:CONT?` vracely vždy výchozí hodnotu — `set_*` se plnilo NAD `memset`. Lekce L-0098.
- `6835bd5` + `708c120` **Hustota Allanova grafu 3 / 5 / 9 bodů na dekádu** (feature na
  žádost uživatele): displej volba v Nastavení → DISPLEJ (syscfg, bez bumpu magicu —
  bajt ve vycpávce), web přepínač BODY/DEK v kartě ALLAN; ring stage 24 → 60, stejná
  mřížka 1-2-5 × 10ⁿ na displeji i webu.
- 🔑 **Pokračovat zde:** HW test = `../STATUS.md` TODO #255 (kroky 11–17);
  F-0181 až s bodem 5.

**Předchozí, 2026-09-26:** 🔴 **Modul 24, TŘETÍ PRŮCHOD (přesnost / platnost /
rychlost, F3) — 4 nálezy, oprava NEproběhla.** Zápis →
[`audit/2026-09-26_matematika-mereni-3.md`](audit/2026-09-26_matematika-mereni-3.md).
🔴 **F-0180 [S3]** web, SCPI i datalog dostávají kmitočet jen po **10 µHz** (IPC snapshot
nese `x100000`); simulace: s TDC 2,5 ns ADEV 2–6× vysoko při 1 kHz, s novou deskou 7× při
100 kHz a **0** při 10 kHz / 1 kHz. Displej je od F-0171 na plné přesnosti → dvě pravdy.
**F-0181** `sdram_log` v µHz (bez konzumenta), **F-0182** webová `mdev()` O(N²) — prefixové
součty 18× rychleji se shodnými výsledky, **F-0183** pyramida se nenuluje při změně τ0.
🔑 **Pokračovat zde:** triáž nabídnuta (A: F-0182, F-0183; B: F-0180 — IPC bump + formát
datalogu; C: F-0181 s bodem 5).

**Předchozí, 2026-09-26 (konec sezení):** 🟡 **Modul 24 — #27 část 1 (`d0a02e5`):
vzorky statistiky se skládají PODLE POČTU měření** ve FpgaTasku (fronta hotových vzorků),
ne podle 1s tiku UiTasku (ten se opožďoval o latenci smyčky). Rozptyl délky vzorků
3,5 % → 0,00 % při 10 MHz, 9,8 % → 1,4 % při 40 Hz (simulace v `docs/audit/sim/`).
Doplněk k F-0171 a k L-0092. Build CM7 0 varování, `audit.py` 92/0/2, `.text` 622 984 B.
⬜ Neověřeno na HW. **#27 část 2 hotová** (osa τ a popisky tabulky podle změřeného τ0).
Zbývá bod 5 (přesné MTIE/TIE ze `sdram_log`) — až s běžícím FPGA.
🔑 **HW test všech změn modulu 24 = `../STATUS.md` TODO #255** (10 kroků, flash obou bank + power-cyklus).

**Předchozí, 2026-09-26:** 🟡 **Modul 24 — bod 6: skutečné τ0
vzorku (`a5ddf9d`).** Levná varianta: τ0 = součet oken měření za tik se MĚŘÍ, okno ALLAN
varuje (τ0 mimo ±2 % / kolísání > 5 %), UART `status full` ho vypíše. Osa τ se nepřepočítává
(poctivě = vzorkovat po počtu měření, TODO #27). Při rozboru se ukázalo, že 1Hz tik UiTasku
(~1,01 s) občas pobere 5 měření — nad ~1 kHz zanedbatelné, na desce to změří `status full`.
Build CM7 0 varování, `audit.py` 92/0/2, `.text` 622 584 B. ⬜ Neověřeno na HW.
🔑 **Pokračovat zde:** HW průchod (sonda); z matematiky zbývá bod 5 (MTIE/TIE ze
`sdram_log`) a poctivý přepočet τ0 (#27) — oba až s běžícím FPGA.

**Předchozí, 2026-09-26:** 🟡 **Modul 24 — bod 4: typ šumu
a EDF pásu podle něj (`06cbfd8`).** EDF podle lokálního typu šumu (5 typů, Howe–Allan–
Barnes), vzorce ověřené Monte Carlem (`docs/audit/sim/2026-09-26_edf_typ_sumu.js`, shoda
do ~12 %; simulace chytila můj chybně zapamatovaný vzorec pro blikavý FM → dodatek
k L-0088). Klasifikace shodná s webem (ověřeno na hostu). Okno ALLAN ukazuje typ šumu
a sklon. Build CM7 0 varování, `audit.py` 92/0/2, `.text` 621 912 B. ⬜ Neověřeno na HW.
🔑 **Pokračovat zde:** zbývá bod 5 (přesné MTIE/TIE z `sdram_log`) a 6 (τ0 = skutečný
rozestup) — oba potřebují k ověření běžící FPGA; jinak HW průchod.

**Předchozí, 2026-09-26:** 🟡 **Modul 24 — doplněk
„co dál s matematikou": F-0179 [S3] + podlaha čítače v grafu.** Rozhodnutí
uživatele „2 a 3, tvoje doporučení".
`5c019b1` **F-0179** — statistika stability ve `float`: nominál je celé Hz, |y| < 1/f,
a kvantizace smazala šum (simulace: ADEV 3–4× vysoko při 1 MHz/100 kHz, **0** při
10 kHz/1 kHz). Nově ring, obě pyramidy a součty v `double`, `float` jen relativně
při kreslení (+5,9 kB RAM). Lekce **L-0094** (přesnost typu vůči VARIACI, ne hodnotě).
`422fde5` **podlaha čítače** — čerchovaná čára v grafu stability (displej i web):
kvantizace TDC = bílý PM, pro tentýž estimátor jako křivka (ADEV tdc/(2τ), HDEV
0,527·tdc/τ, MDEV tdc/(2τ√m)); vzorce ověřeny simulací estimátorů do 0,6 %.
Ověření: build CM7+CM4 0 varování, `audit.py` 92/0/2, `check.py --build` vše OK
(SPA_HTML 153 488 B), CM7 `.text` 619 592 B, CM4 246 952 B. ⬜ Neověřeno na HW.
🔑 **Pokračovat zde:** HW průchod (viz níže); další matematika z nabídky: určení
typu šumu + EDF podle něj, přesné MTIE/TIE z `sdram_log`, τ0 = skutečný rozestup.

**Předchozí, 2026-09-26 (konec F5 druhého průchodu):** 🟡 **Modul 24, DRUHÝ
PRŮCHOD — F5 hotová: opraveno 7 z 8 (skupiny A+B), F-0176 do C.** Rozhodnutí
uživatele „a+b, u B tvoje doporučení". Commity: `ace2939` (F-0171/F-0172 —
akumulátor Σcyklů/Σhradel pro statistiku i datalog, příznak `freq_avg` v bitu 63),
`472ece6` (F-0173 — n_eff z autokorelace reziduí, firmware jedním průchodem +
web), `50b3124` (F-0177 — podtržení i v celé části), `2a39f44` (F-0178),
`937b5d6` (F-0174 web gate_ns, F-0175 Welch + periodický Hann na obou stranách).
Každá oprava má pozitivní kontrolu (stará SPA / přepis 1:1 v Node selhal, nová
prošla); simulace a kontroly v `docs/audit/sim/`. Ověření: build CM7+CM4 0
varování, `audit.py` 92/0/2 (chytil 1× `-Wshadow` ještě před commitem),
`check.py --build` vše OK (SPA_HTML 152 101 B), CM7 `.text` 618 856 B, CM4
245 564 B. Lekce **L-0092** (rozestup × okno průměrování), **L-0093** (test
ověřený na nezávislých datech). ⬜ **Neověřeno na HW** — sonda nepřipojená;
F-0171/F-0172 se ukážou až s během FPGA (HYPOTÉZA: navazující okna FPGA).
🔑 **Pokračovat zde:** HW průchod (TODO #254 + modul 24): flash OBOU bank,
`selftest` 16/16, web DRIFT/NEJISTOTA/ℒ(f), `fpgasim on 100000000` → podtržení
na desítkách Hz; F-0168 + F-0176 s reálnými daty z FPGA.

**Předchozí, 2026-09-26 (druhý průchod F3):** 🔴 **Modul 24, DRUHÝ PRŮCHOD (F3) —
8 nových nálezů (1× S2, 3× S3, 4× S4).** Zápis →
[`audit/2026-09-26_matematika-mereni-2.md`](audit/2026-09-26_matematika-mereni-2.md),
simulace v `docs/audit/sim/`. Tentokrát se ověřovaly PŘEDPOKLADY vzorců:
🔴 **F-0171 [S2]** statistika displeje bere 1 měření 0,25 s za sekundu (mrtvá doba
75 %) → σy 2× (bílý FM) až 23× (bílý PM, τ = 50 s) vysoko a šum přístroje dostane
sklon bílého FM; **první průchod to chybně prohlásil za „τ0 = 1 s správně"**.
**F-0172** datalog = okamžitý vzorek, rekonstrukce ho vkládá jako 10s průměr
(σy z historie 3,3× nad živými). **F-0173** t-test z F-0169 předpokládá nezávislá
rezidua — u autokorelovaných dat hlásí falešný drift v 63–91 % (moje doporučení
to zhoršilo; korekce n_eff → 7–28 %). **F-0174** web počítá nejistotu z nastavené
brány (dvojče STATUS #83). S4: web ℒ(f) bez F-0161, GUM u rozlišení, vynucené
podtržení desetin nad 7 MHz, σy(1 s) dvakrát v okně ALLAN.
*(Triáž F5.0 proběhla týž den — viz záznam výše.)*

**Předchozí, 2026-09-26 (konec F5/F6):** 🟡 **Modul 24 — F5
hotová: opraveno 11 z 12 (skupiny A+B), F-0168 odložen do C.** Rozhodnutí
uživatele „a+b, u B tvoje doporučení": F-0162 varianta (b), F-0165 politika
„nevím", F-0167 EDF bílý FM (SP1065), F-0169 t-test.
Commity: `c387409` (F-0158 + sourozenec: `RTC_CALR` se po resetu nečetl),
`35d3453` (F-0161; odečet trendu **zamítnut pozitivní kontrolou**),
`479d7d1` (F-0160/0163/0164), `32efe36` (F-0166/0167), `8c79ced` (F-0159/0169),
`2f9c015` (F-0165, 8 míst na obou jádrech + kontrola v `calib_load`),
`038288c` (F-0162), `7f29799` (`-Wshadow` z vlastní opravy F-0169 — chytil ho
až `audit.py`, L-0090).
Ověření: build CM7+CM4 0 varování, `audit.py` **92 / 0 / 2**, CM7 `.text`
615 184 → 616 272 B, CM4 242 692 → 242 700 B; `audit_stav.py --kontrola` OK.
Lekce **L-0086 až L-0090**.
⬜ **Neověřeno na HW** — ladicí sonda nebyla připojená (`No debug probe
detected`), takže ani flash, ani `selftest` na desce. Až bude: flashnout
**obě banky** (mění se i CM4 — `httpd_min.c`), `selftest` → 16/16 PASS
(nové případy v `pn_selftest`, `meas_math_selftest`, `mp_selftest`), okno
ANALÝZA bez FPGA musí ukazovat „-- (bez mereni)", SELF-SURVEY „Rozptyl fixu:"
neutrálně. Disciplinace LSE se ověřuje **hodiny** (12 oken po 10 min).
F6 (komentáře) hotová v `4ca647d` (`phase_noise.h`, hlavička okna ANALÝZA,
`CLAUDE.md`). Při ní nalezen **F-0170 [S4]**: webové JS dvojče estimátorů
(`httpd_min.c` SPA) se s F-0166/F-0169 nesrovnalo (L-0012 — měl jsem ho chytit
v commitu F-0169).
✅ **F-0170 opraveno týž den** na žádost uživatele: `e99ccbb` (SPA: `mdev()` se všemi
členy, `fitSig` = t-test jako firmware, nový vynucující `tools/spa/stat_test.js`,
`check.py --build` vše OK, `SPA_HTML` 150 353 B) a `a8089d2` (firmware: NaN
v `mp_fit_significant`/`mp_fit_solve` končí jako „nevím“ — vada v mé vlastní opravě
F-0169, L-0091). CM7 `.text` 616 480 B, CM4 243 816 B, `audit.py` 92/0/2.
🔑 **Pokračovat zde:** HW průchod (TODO #254 + tento modul) — flash **obou bank**,
`selftest` 16/16, web: karta DRIFT hned po RUN nesmí kreslit čáru nad šumem.

**Předchozí, 2026-09-26 (F3):** 🔴 **Modul 24 (matematické funkce měření,
průřezový) — F3 zapsána, 12 nálezů (1× S2, 7× S3, 4× S4).** Verdikt **podmíněně funkční**. Zápis →
[`audit/2026-09-26_matematika-mereni.md`](audit/2026-09-26_matematika-mereni.md).
Na žádost uživatele (audit + kontrola + optimalizace + komentáře); podle
pravidel 3/4 nejdřív jen F3, opravy (F5) a komentáře (F6) až po triáži.
🔴 **F-0158 [S2]** — disciplinace LSE **nekonverguje**: běžící průměr driftu se
po zápisu korekce nenuluje (`rtc_lse_reset` volá jen UART), takže míchá okna
z různých kalibrací. **Simulace přesně podle kódu:** zbytek osciluje −10…+6 ppm
a neustálí se ani po 4 dnech; s nulováním průměru hned +0,46 ppm (kvantizační
mez). Dopad v holdoveru; `RTC_CALR` přežije reset.
Dál: **F-0159** ANALÝZA počítá U a počet číslic z hradla, které `mp_budget`
tiše dosadí (1 s) — **živě, dokud neběží FPGA**; **F-0160** limitní tester
propustí NaN jako PASS a NaN jde vyrobit třemi SCPI příkazy (SCPI formátovač
je proti NaN ošetřený, UI dvojče ne — L-0012); **F-0161** ℒ(f) bez odečtu
průměru a se symetrickým Hannem (únik DC do binu 6: −66,7 dB, periodický: 0;
dnes maskováno TDC 2,5 ns, aktivní s novou deskou); **F-0162** survey hlásí
rozptyl fixů jako „konvergenci"; **F-0163** díra v opravě F-0053 (`fmt_fixed`
nehlídá `d = 0`, NaN, Inf); **F-0164** `fmt_frac` smyčka bez meze → +Inf
zasekne UiTask; **F-0165** převod mV→dBm 8×, tři politiky. S4: off-by-one
v overlapping estimátorech, přeceněný konfidenční pás, σy(1 s) vs hradlo
v rozpočtu (HYPOTÉZA), naivní proklad.
✅ Ověřeno a v pořádku: kadence 1 Hz (τ0 i `fs = 1.0` správně), mez přetečení
hi-res dělení, vzorce SP1065, TDEV exaktní, Welford, datalog bez času se do
prokladu nedostane.
*(Triáž F5.0 proběhla týž den — viz záznam výše.)*

**Předchozí, 2026-09-25 (konec sezení):** 🟡 **HW PRŮCHOD OPRAV
PŘERUŠEN na žádost uživatele, pokračování = `../STATUS.md` TODO #254.**
Seznam **negenerovat** z `HW_OVERENI_AUDIT_2026-09-19.md` (zastaralý, 11 ze 46),
ale **`python tools/hw_neovereno.py`** (nový nástroj; čte celé `Stav:` bloky
a zachytí i částečně ověřené `~`). Stav: **37 (S2=4, S3=26, S4=7)**, na
začátku průchodu 46. Uzavřeno na desce 9 nálezů (F-0036, F-0056, F-0057,
F-0064, F-0060, F-0131, F-0132, F-0128, F-0027), F-0026 jen částečně
(závod — vytažení karty během zápisu — čeká na souhlas uživatele).
Deska: CM7 = HEAD (`dc6ff88`+), ethernet nově zapojený (`IP 10.0.0.106`),
SD karta 30 GB ve slotu.
🔑 **Pokračovat zde:** `STATUS.md #254` — rozdělené na „vyžaduje uživatele
u desky", „jde bez uživatele", „důkaz už posbíraný, jen zapsat" a „ověřit
nelze vůbec".

**Předchozí, 2026-09-25 (čtvrtý běh):** ✅ **Tři odložené S4
komentářové nálezy skupiny C opraveny** (uživatel schválil "opravit S4
komentáře"). Čistě `docs:` — žádná změna chování, `.text` beze změny
(615096 B), build 0 varování, `audit.py` 92/0/2:
- **F-0147** — komentář u `d2d_wait()` (`prim_stm32_hal.c:177-180`) tvrdil
  scénář "před schedulerem", který v současném call-graphu nenastává;
  přepsán na "defenzivní pojistka pro hypotetickou budoucí early-boot cestu".
- **F-0144** — komentář u `alarm_sd_card()` (`alarm.c:151`) doplněn o
  oboustrannost (každé `pattern_start()` utne rozehraný SD dvouton).
- **F-0145** — komentář u `s_snd_grace` (`sd_export.c:131`) doplněn o vedlejší
  efekt L-0079 (skutečné vložení v prvních ~2 s po bootu se taky nepípne).

🔑 **Backlog NÁLEZŮ je vyčerpaný** — všech 22 číslovaných modulů auditováno
a opraveno, ad-hoc běhy nad posledními úpravami taky. Ověřeno tvrdě:
**142 `Stav:` řádků v `docs/audit/*.md`, všech 142 opraveno/uzavřeno/odloženo**
(žádný S1/S2/S3/S4 otevřený). Vědomě odložená zůstává jen S3 **F-0003**
(čeká na příští CubeMX regen).

🔴 **NOVÉ 2026-09-25 — ALE POKRYTÍ NENÍ ÚPLNÉ: `MODUL 23` (generované init
soubory periferií) CHYBÍ.** Zjištěno křížovou kontrolou souborového pokrytí
(seznam všech `.c` proti souborovým seznamům 22 modulů), ne dalším auditem.
Tabulka modulů **nikdy nevzala za předmět CubeMX-generované `MX_*_Init`
soubory**. Nejsou v žádném souborovém seznamu; zástupné položky (`libprim/*`,
`libui/*`, `freertos*.c`) je nepokrývají.

| soubor | celkem | ruční `USER CODE` | obsah |
|---|---|---|---|
| **`fmc.c`** | 477 ř. | **180 ř.** | celá `fmc_sdram_init_sequence()` — mode registr, CAS latency, `REFRESH_COUNT`, timing |
| **`usart.c`** | 229 ř. | **88 ř.** | `HAL_UART_RxCpltCallback` + `HAL_UART_ErrorCallback` |
| `adc/dsihost/ltdc/quadspi/spi/tim/eth.c` | 122–199 ř. | 17–19 ř. | boilerplate, nízká priorita |

🔑 **Proč to má prioritu, i když je to „generovaný kód":** `fmc.c` je přesně
ten soubor, kde žily **`ReadPipeDelay = 0`** a **`REFRESH_COUNT = 1835`** —
3 338 207 chybných bitů, černý displej, měsíce falešného podezření na pájku
a na vadný SDRAM čip. Obě byly v kódu **od prvního commitu** a našlo je
**měření, ne audit** (viz `CLAUDE.md`, „HW OBVINĚN — A BYL NEVINNÝ").
V `usart.c` sedí past „bez `AbortReceive` zůstane RX navždy `BUSY`" = mrtvá
konzole. ⚠️ Nuance: `fmc.c` **statickou analýzou prochází** — je to jeden ze
dvou souborů baseline `audit.py` 92/0/**2**. „Neauditováno" tedy znamená
*nebyl předmětem modulového auditu*, ne *nikdo se na něj nepodíval*.
⚠️ Past při opravách v těchto souborech: veškerá logika musí zůstat
v `USER CODE` blocích (pravidlo 6), jinak ji příští regen smaže.

✅ **F3 modulu 23 PROVEDENA týž den — 6 nálezů (1× S2, 2× S3, 3× S4),
fáze oprav NEproběhla.** Verdikt **podmíněně funkční**. Zápis →
[`audit/2026-09-25_generovane-init-periferie.md`](audit/2026-09-25_generovane-init-periferie.md).
🔴 **F-0149 [S2]** — obranné potvrzení PG8 ve `fmc.c:229-238` volá
`HAL_GPIO_Init(GPIOG,…)` **bez `gpio_cfg_lock()`**, zatímco CM4 kolem všech
svých GPIOG initů HSEM 1 drží (`CM4/main.c:175-193`). Zámek, který bere jen
jedna strana, nevylučuje nic. **Souběh doložen pořadím bootu staticky:** CM4 se
budí uvolněním HSEM 0 na `main.c:333-335`, `MX_FMC_Init()` běží až na `main.c:382`.
🔑 **Tím padá stojící výmluva** u `gpio_cfg_lock` (*„generované `MX_*_Init` nelze
regen-safe obalit"*) — tenhle blok **v `USER CODE` je**, obalit ho lze.
🔴 **A hlavně:** komentář `fmc.c:222-227` vyloučil CM4 jako původce přepisu
PG8 → ANALOG větou *„tedy PRED bootem CM4"* — **pořadí bootu tu premisu popírá**.
Uzavřelo to pátrání po příčině černého displeje a 10 551 639 chybných bitů.
Dál **F-0150** (komentář `fmc.c:53-79` tvrdí `REFRESH_COUNT=175`; skutečnost je
**371** a experiment se 175 byl měřením zamítnut), **F-0151**
(`_Static_assert` u `REFRESH_COUNT` je po sjednocení zdroje **tautologie** —
nemůže selhat, ale tváří se jako pojistka), **F-0152 [S3]** (200 ms blokující
`HAL_Delay` + blikání LED_1 v `fmc.c:245-249`, v boot cestě **před** bring-upem
displeje → pravidlo 4c), **F-0153 [S3]** (návrat `HAL_UART_Receive_IT()` se
zahazuje v obou callbacích `usart.c:197,224` — jediné selhání, které GPS příjem
zabije natrvalo, je jako jediné nepočítané), **F-0154 [S4]** (`SDRAM_TIMEOUT`
= 65,5 s, a to v době, kdy neběží watchdog).
✅ **Nízkoprioritních 7 souborů** (`adc/dsihost/ltdc/quadspi/spi/tim/eth.c`) má
v `USER CODE` **výhradně** `bootled_step()` — žádný nález, ověřeno extrakcí.
🔑 **Zároveň poctivě:** `fmc.c` je v podstatných věcech (vyhodnocení návratů,
**zpětné čtení `SDRTR` z HW** = L-0055, konzistence CAS latency na obou místech)
napsaný **lépe než průměr projektu**. Riziko nebylo v tom, že jde o generovaný
kód, ale v tom, že se na něj kvůli nálepce „generovaný" nikdo nepodíval.
✅ **FÁZE OPRAV PROBĚHLA TÝŽ DEN — skupiny A i B schváleny uživatelem („a+b"),
5 z 6 nálezů opraveno ve 3 commitech.** ⬜ **Neověřeno na HW.**

| nález | commit | jak | co ověřit na desce |
|---|---|---|---|
| **F-0149** [S2] | `9eeb0c0` | `gpio_cfg_lock()` kolem PG8 bloku + premisa v komentáři uvedena na pravdu | `status` → `GPIO HLIDAC` nižší/nulový; `errlog` (`ERRLOG_K_GPIO`) na porovnání četnosti |
| **F-0151** [S4] | `9eeb0c0` | varianta **(b)** — tautologie nahrazena mezí na takt SDCLK (`fmc.h`) | nic (kontrola překladu), ale ✅ **pozitivní kontrola hotová** |
| **F-0152** [S3] | `9eeb0c0` → 🔴 **vráceno** `830ea2c` | odstranění **ZAMÍTNUTO MĚŘENÍM** — zdržení je NOSNÉ pro USB CDC konzoli; vráceno jako `FMC_POST_INIT_SETTLE_MS` | ✅ **ověřeno na HW po studeném startu** |
| **F-0153** [S3] | `6296e75` | `g_uart1_rearm_fail` + `errlog_put`, re-arm vyčleněn do `uart1_rearm_rx()` | `errlog` po hot-plugu UART kabelu; GPS se musí vrátit k fixu |
| **F-0150** [S4] | *(docs)* | komentář `REFRESH_COUNT` uveden na pravdu (371, pokus o 175 = uzavřená slepá ulička) | nic — `.text` beze změny |

**Ověření (F5.2):** build Release CM7 **0 varování**, `audit.py` **92 OK /
0 selhání / 2 s varováním** (baseline, GCC 14.3), `.text` 615 096 → **615 112 B**
(+16). Protože se kód zároveň přidával i odebíral, velikost sama nestačí —
změny doloženy **přímo v `.elf`**: `objdump -d` nad `MX_FMC_Init` nově vypisuje
`bl <gpio_cfg_lock>` i `bl <gpio_cfg_unlock>` a **už neobsahuje** `bl <HAL_Delay>`
ani `bl <HAL_GPIO_WritePin>`; řetězec `REARM` je v obrazu přítomen.

🔑 **Nejcennější krok celé opravy byla POZITIVNÍ KONTROLA u F-0151** — nahradit
tautologii další tautologií je přesně vzor **L-0081**, takže nestačilo, že se
nový assert přeložil. Dočasnou úpravou `fmc.h` se ověřilo, že **selhat umí**,
a to na **obou** vadách, kvůli kterým vznikl (L-0039): historická hodnota
`1835` → build spadl, SDCLK 50 → 25 MHz → build spadl, nedotčený strom →
prošel. **Assert by tedy původní vadu z prvního commitu zachytil při překladu.**

**Nové lekce:** **L-0082** (zámek, který bere jen jedna strana, nevylučuje nic
— a premisa vylučující podezřelého se musí ověřit proti pořadí bootu),
**L-0083** (po sjednocení zdroje pravdy se kontrola rozchodu stane tautologií).

🔴🔴 **HW PRŮCHOD 2026-09-25 — F-0152 ZAMÍTNUTO MĚŘENÍM, zbytek ✅ OVĚŘEN.**
Naflashováno (CM7 Release, bank1) a proběhly **dva power-cykly**.

🔴 **Odstranění zdržení ve `fmc.c` bylo ŠPATNĚ a měření to ukázalo.** Po
studeném startu bez něj prošlo **všechno, co tenhle nález i checklist modulu
předepisoval** — `g_fmc_init_fail`=0, `g_display_init_step`=0,
`g_cm4_absent`=0, `membench` 0 chybných bitů, retence 0, `bgcheck` BEZE ZMĚNY,
`GPIO HLIDAC` 0, `uptime` rostl — **ale přestala odpovídat USB CDC konzole**
(zařízení vyenumerované, `VID/PID 0483:5740`, data netekla při žádné kombinaci
DTR/RTS; po SW resetu se vždy vrátila). Rozbil se subsystém, který
s auditovaným modulem nesouvisí — **a zrovna ten, kterým se všechno ostatní
měří.** Druhý kandidát (bouře ISR z F-0153) vyloučen měřením:
`g_uart1_rearm_fail`=0, `g_gps_rx_drop`=0, nerostly.
Zdržení **vráceno** jako `FMC_POST_INIT_SETTLE_MS` se zdůvodněním (`830ea2c`);
blikání LED_1 vráceno nebylo. **Nová lekce L-0084.**

✅ **Stav po vrácení, ověřeno po STUDENÉM STARTU** (`Reset: power-on`):
`ping`→`pong`, `selftest` **16/16 PASS**, `bgcheck` BEZE ZMĚNY, `membench`
**0 chybných bitů** / retence 0, `DISPLEJ: bring-up OK`, `LTDC` 0/285,
`GPIO HLIDAC` 0 oprav, I2C4 `SCL=1 SDA=1 idle` (`scanner` našel 0x38+0x45+0x48,
TMP117 err=0), `CM4: alive` + SCPI/HTTP selftest PASS, `ULOZISTE`/`WATCHDOG`/
`FORMAT`/`FONTY` OK, napájení 12,03 V / 5,01 V.
⇒ **F-0149, F-0150, F-0151, F-0153 jsou ✅ ověřené na HW po power-cyklu** (bez
regrese); **F-0152 uzavřeno jako zamítnuté**.

⚠️ **Co ověřit NELZE a nebylo:** účinek **F-0149** — `GPIO HLIDAC` bylo 0 před
i po, takže se závod na téhle desce právě neprojevuje a oprava je preventivní
bez pozorovatelného účinku (tvrdit „ověřeno účinkem" by bylo nepoctivé; ověřeno
je jen „bez regrese"). **F-0153** by chtěl opakovaný hot-plug GPS kabelu.
⚠️ **Past pro příště:** `status` umí ukázat `I2C4: SCL=0 SDA=1 BUSY`, což je
podpis mrtvé sběrnice — ale je to jen okamžik zachycený uprostřed přenosu.
Rozhodne `scanner` + `err v rade`.

🔑 **Pokračovat zde:** (1) F-0154 [S4] zůstává otevřený (skupina C —
`SDRAM_TIMEOUT` 65,5 s; měnit až spolu s jiným zásahem do `fmc.c`).
(2) Generovaný `HAL_FMC_MspInit` zůstává bez zámku — mimo `USER CODE`,
regen-safe obalit nejde; samostatné rozhodnutí.
(3) 🔑 **Otevřená otázka z L-0084:** proč 200 ms ve `fmc.c` rozhoduje o USB CDC,
se neví. Kdyby to někdo chtěl dořešit, začíná to zúžením zdržení (200 → 100 →
50 ms) s power-cyklem po každém kroku, ne úvahou.

---

🔴 **NOVÉ 2026-09-25 (čtvrtý běh) — PŘEZKUM VLASTNÍCH OPRAV modulu 23:
3 nálezy (2× S3, 1× S4), F3 zapsána, fáze oprav NEproběhla.** Verdikt
**podmíněně funkční**. Zápis →
[`audit/2026-09-25_fixreview-modul23.md`](audit/2026-09-25_fixreview-modul23.md).
`/audit-modul` přišel **bez jména modulu** a žádný modul se stavem `nezačato`
nezbyl, takže cíl vybrán podle precedensu posledních dvou sezení (přezkum
hotových oprav — právě ten našel F-0148 a L-0081).

🔴 **Obě S3 míří na TUTÉŽ opravu (F-0153) a obě znamenají, že nedoručuje,
co slibuje** — tedy že „převádí tichou poruchu na viditelnou":
- **F-0155 [S3]** — `errlog_put(ERRLOG_K_UART, **0xFE**, …)` jde do pole `sub`,
  jenže `errlog_fmt_detail` (`flightrec.c:912-919`) zná jen `sub == 0xFF`.
  Selhání re-armu se proto vypíše jako **falešné `ORE=<počet> FE=0 NE=0 PE=0`**
  — záznamník tvrdí chybu, která se nestala, a zamlčuje tu, která se stala.
- **F-0156 [S3]** — `errlog_put` má prodlevu **per DRUH** (`ERRLOG_COOLDOWN_MS`
  = **60 s**). `HAL_UART_ErrorCallback` ale loguje **dvakrát v jednom průchodu**:
  nejdřív chybu linky, pak (přes `uart1_rearm_rx()`) selhání re-armu. Druhé
  volání narazí na prodlevu, kterou si první právě nastavilo → **v hlavní cestě
  se záznam neemituje NIKDY**. A protože je selhání re-armu terminální (příjem
  je mrtvý, další callback nepřijde), nevyveze ho ani žádný příští záznam.
  Zbude jen `g_uart1_rearm_fail`, čitelné **pouze sondou** — což zpřísněná
  **L-0017** za dostatečné nepovažuje.
  🔑 Doporučená oprava (vlastní `kind` pro terminální poruchu) řeší **obě**
  S3 jedním zásahem.
- **F-0157 [S4]** — oprava F-0151 zavedla `SDRAM_ROWS`/`FMC_SDCLK_MHZ` jako
  druhé vyjádření faktů z `fmc.c:207`/`:212` (generovaný kód mimo `USER CODE`,
  takže vynutit to nejde) — čistá bilance F-0151 zůstává kladná, ale je to
  menší výskyt téže třídy, kterou odstraňovala (L-0018).

✅ **Zkontrolováno a v pořádku:** `uart1_rearm_rx()` jako jediný zdroj pravdy
pro obě obsluhy; **`errlog_put` doložen jako skutečně ISR-safe** (krátká sekce
`__disable_irq()`, zápis jen do RAM ringu, čas se dopočítává až v `tick`) —
tvrzení z mého komentáře tedy platí (L-0028); sentinel `0xFE` nekoliduje
s `ec & 0xFF` (max `0x3F`); F-0149 je celý v `USER CODE` a HSEM hodiny jsou
zapnuté před použitím; F-0144/145/147/150 obsahují **výhradně komentáře**
(doloženo i `.text` beze změny).

🔑 **Poučení, které tenhle běh potvrdil potřetí:** F-0153 prošlo buildem,
`audit.py`, kontrolou symbolu v `.elf` **i HW testem** — a přesto nefunguje,
jak má. Žádná z těch kontrol na tuhle třídu nedosáhne: všechny ověřují, že se
kód **přeložil a vykonal**, ne že jeho **výstup dává smysl**. Odhalilo to až
přečtení **konzumenta** (`errlog_fmt_detail`) a **mechanismu** (`errlog_put`)
— tedy kódu, který se vůbec neměnil.

✅ **FÁZE OPRAV PROBĚHLA TÝŽ DEN — skupina A schválena („oprav"), všechny
3 nálezy uzavřeny ve 2 commitech.** ⬜ **Neověřeno na HW.**

| nález | commit | jak |
|---|---|---|
| **F-0155 + F-0156** [S3] | `dc6ff88` | **jeden zásah na obě**: nový druh `ERRLOG_K_UARTFATAL` = 12 na KONEC výčtu, vlastní větev ve `errlog_fmt_detail`, jméno `GPS!`, posunutý `ERRLOG_KIND_MAX` |
| **F-0157** [S4] | *(docs)* | explicitní odkaz `viz fmc.c:207/:212` u obou maker + věta, že vynutit to nelze |

🔑 **Past nalezená AŽ při opravě:** `ERRLOG_KIND_MAX` byl navázaný na
**konkrétní** položku (`ERRLOG_K_CFG`), ne na poslední — bez jeho posunutí by
`errlog_put` nový druh **tiše odmítl** (`kind > MAX → return false`) a oprava
by nefungovala, aniž by to cokoli ohlásilo. Varování připsáno na obě místa.

✅ **Oddělení kbelíků prodlevy ověřeno ve slinkovaném obrazu, ne úvahou:**
`s_el_cool_next` má **52 B = 13 × uint32**, `s_el_pending` **26 B = 13 × uint16**
(`nm --print-size --radix=d`) ⇒ druh 12 indexuje vlastní slot nezávisle na
druhu 4. Věta hlásí **následek** (L-0056):
`GPS prijem MRTVY az do resetu (re-arm selhal, pokusu=N)`.

**Ověření (F5.2):** build **0 varování**, `audit.py` **92/0/2**, `.text`
615 112 → **615 184 B** (+72), nový řetězec doložen v `.elf`.

🔴 **Na HW ověřit NELZE a je to strop, ne opomenutí:** spouštěcí porucha dosud
nikdy nenastala (`g_uart1_rearm_fail = 0`, změřeno na desce) a **injektor
errlog záznamu v konzoli neexistuje**, takže novou větev dekodéru není čím
vyvolat. Ověření je proto statické + v obrazu.

**Nová lekce L-0085** (nová varianta pod existujícím druhem zdědí cizí
prodlevu i cizí dekodér; dvě hlášení v jednom průchodu ISR si můžou sdílený
rate-limit vyčerpat navzájem).

**Předchozí, 2026-09-25 (třetí `/audit-modul` běh):** ✅
**Přezkum opravy `bb0d7a7` (F-0148) — 0 nových nálezů.** Stejná třída
kontroly, která F-0148 samo odhalila (viz L-0081): rozšíření
`sd_blocking_begin/end` scope neporušuje L-0078 (žádná smyčka/cross-task
čekání, jen o pár řádků delší neblokující úsek), žádný double-close,
žádné další nezdůvodněné `s_mirror_open=false` bez `f_close()`. Zápis →
`docs/audit/2026-09-25_fixreview-f0148.md`.

**Předchozí, 2026-09-25 (druhý běh):** ✅ **F-0148 [S2] opraveno** (schváleno
uživatelem "a" = skupina A z triáže). Přezkum VLASTNÍCH OPRAV `1d18c28`
(d2d_wait yield) a `caa5f70` (SD zrcadlo F-0142/F-0143/F-0146) 2026-09-24
našel novou regresi: oprava F-0143 v `datalog_mirror_service()` znovu
zaváděla přesně tu chybu (`s_mirror_open=false` bez `f_close()`), kterou
F-0146 opravilo o 20 řádků výš **ve stejném commitu** (nová lekce **L-0081**).
Oprava: `f_close()` guard analogický F-0146, `sd_blocking_begin/end` scope
rozšířen tak, aby zahrnul i erase-detekci (`datalog_sd.c:717-747`).
Build 0 varování, `audit.py` 92/0/2. `.text` beze změny (615096 B) — ověřeno
přímo v `.elf`: `f_close` volání uvnitř `datalog_mirror_service` (po
inlinování `mirror_open`, `static` s jediným volajícím) vzrostla 3→4.
✅ **Naflashováno a regresně ověřeno na HW 2026-09-25** (deska byla
2026-09-24 dočasně bez napájení, o pár minut později zase dostupná):
`selftest` → 16/16 PASS, `status` zdravý, 4× `datalog mirror off/on`
cyklus bez chyby. 🔴 **Cílový scénář (`datalog erase` nad aktivním
zrcadlem) zůstává neověřený** — destruktivní nad živými daty, neprovedeno
bez výslovného souhlasu. Druhý nález **F-0147 [S4]** (nepřesný komentář
u `d2d_wait()`) zůstává odložený (skupina C, `docs:` dluh, neschváleno
k opravě).
Zápis → `docs/audit/2026-09-24_fixreview-d2dwait-sdmirror.md`,
`docs/LESSONS.md` L-0081.
🔑 **Pokračovat zde:** F-0147 komentář jen na vyžádání; jinak audit
backlogu momentálně nezbývá nic S1/S2 otevřeného.

**Předchozí, 2026-09-24 (první běh):** 🔴 **Cílený audit posledních úprav
(6 commitů `837d2d6`…`2fdd202` + 1 nekomitovaná oprava), NE číslovaný modul —
na žádost uživatele "projdi poslední úpravy".** Rozsah: SD dvouton (+ oprava
L-0079), automatické CSV zrcadlo datalogu na SD, ikona SD karty v headeru
(+ odebrání HDOP pilulky), F-0140 dokončeno (lineární copy-forward +
`fbdiff`/`tap`/`screenshot all`), sjednocení textů/stylu tlačítek, a živě
nalezený + opravený **výkonnostní nález mimo audit**: `d2d_wait()` busy-spin
v pomalé větvi (F-0140 zvětšil typický přenos, takže do ní začaly padat i
běžné redraw, ne jen celoobrazovkové) zvedal UiTask CPU% z ~65 na 80-93 %
beze změny skutečné práce — opraveno yieldem (`osDelay(1)` mezi kontrolami),
ověřeno na HW (UiTask 26-44 %, `LTDC podtečení` pořád 0).
Nálezy → `docs/audit/2026-09-24_sezeni-2026-09-23-24.md`: **F-0142 [S2]**
(vodotisk SD zrcadla v syscfg může při dlouhém dohánění zálohy zaostat za
obsahem souboru → duplicitní řádky po výpadku napájení) — **✅ opraveno**
(čte poslední řádek souboru při "same_card" otevření, `max()` s persistovaným
vodotiskem), **F-0143 [S3]** (`datalog erase` neresetuje vodotisk zrcadla →
tiše "zamrzne" jako hotové, L-0011 vzor) — **✅ opraveno** (detekce poklesu
`ds.last_seq` → reset vodotisku + nový soubor), a bonusový **F-0146 [S2]**
nalezený PŘI ověřování F-0142 (vypnutí zrcadla nezavíralo FatFs handle →
opětovné zapnutí selhávalo, jakmile F-0142 přidalo `FA_READ`) — **✅
opraveno** (`f_close()` v `datalog_mirror_set_enabled(false)`), viz
`docs/LESSONS.md` **L-0080**. **F-0144/F-0145 [S4]** zůstávají otevřené,
odložené do skupiny C (jen `docs:` dluh, cena opravy > přínos).
**Verdikt: podmíněně funkční → po opravách F-0142/F-0143/F-0146 funkční.**
⬜ **Opravy ověřeny jen SW toggly přes UART, NE skutečným power-cyklem
v přesném okamžiku poruchy** (výpadek při dohánění / erase za běhu) —
pravidlo 4b platí dál, nutné ověřit na HW po power-cyklu.
✅ **Zakomitováno** (3 commity: `1d18c28` d2d_wait yield, `caa5f70` SD
zrcadlo F-0142/F-0143/F-0146, `a1f4722` docs).
🔑 **Pokračovat zde:** (1) flashnout CM7 Release + skutečný power-cyklus,
ověřit F-0142/F-0143/F-0146 + d2d_wait na desce, (2) F-0144/F-0145
zůstávají jako `docs:` TODO (skupina C, cena opravy > přínos).

**Dodatek 2026-09-24 (stejné sezení): srovnání zastaralého stavu v tomto
souboru.** Tabulka „Přehled modulů" a sekce „Otevřené po F5" **lhaly** —
psaly se před koly oprav 2026-09-19/20 a od té doby se needitovaly, i když
nálezové dokumenty samy ukazovaly opravu. Zjištěno cíleným `grep` přes
všechny `Stav:` řádky v `docs/audit/*.md` (jediný spolehlivý zdroj).
Opraveno: moduly 1–5 v tabulce byly `nálezy zapsány`, přitom KAŽDÝ nález
v nich je `opraveno` (moduly 2/3/4/5 → `opraveno vše`; modul 1 → jen
F-0003 zůstává vědomě odložené na příští CubeMX regen). „Otevřené po F5"
tvrdilo, že F-0007/F-0014/F-0016/F-0017/F-0018 čekají na rozhodnutí/opravu
— všech pět je opraveno (F-0007 a F-0014 19.9., F-0016/F-0017 19.9.,
F-0018 v PLNÉM rozsahu 20.9., ne jen částečně jak tu dřív stálo). Navíc
oprava dokumentační chyby v `docs/audit/2026-09-18_diagnostika-pameti.md`
(F-0116 mělo dvě `Stav:` řádky — druhá, duchovská `otevřeno`, zůstala
po dřívější editaci a moje vlastní grep-kontrola na ni naletěla).
**Poučení pro příště:** tenhle typ zastarání se nehlídá sám — `python
tools/audit_stav.py --kontrola` (zmíněný v textu výše) buď neexistuje,
nebo se nespouští pravidelně; bez něj je jediná záruka manuální průchod
`grep -rn "Stav:" docs/audit/*.md` před každým shrnutím „co chybí".

**Předchozí, 2026-09-22:** ✅ **F-0140 VYŘEŠENO: problikávání při
RUN/STOP byl STRIDED copy-forward, ne propustnost sběrnice.** `copy_forward_dedup()`
kopíroval jednotlivé dirty obdélníky (`FGOR`/`OOR` ≠ 0 = strided přístup do SDRAM,
každý řádek jiná řada) → LTDC přišlo o propustnost, FIFO podteklo, na panel šel
poškozený snímek. Opraveno na **plnošířkové pásy slité po ose Y** (lineární
přístup, `FGOR`=`OOR`=0). **Naměřeno: 38 → 0 podtečení na 20 stisků**; 40 stisků
+ 30 plných renderů = 0/902 flipů; buffery se v STOP srovnají (`fbdiff` shoda);
UiTask 25 % CPU. Build 0 varování, `audit.py` 92/0/2, `.text` 609 456 → 610 952 B.
⬜ **Zbývá vizuální potvrzení uživatelem na displeji** (pravidlo 4b).
🔑 **Rozhodl to rozklad podtečení po FÁZÍCH `present()`** (`kresleni 0 | cekani 0 |
flip 0 | COPY-FORWARD 38`) — dokud se četl jen součet za flip, daly se obhájit
i vyvrátit všechny teorie (velikost burstu, glyph accel, `d2ddt`, `sdrtr`, fáze
vůči vblanku) a žádná nebyla správně. Druhý klíč byl paradox „plný render 768 kB
= 0 podtečení, malé překreslení = podteče vždy" → ne objem, ale **vzor přístupu**.
Nově trvale v kódu: UART **`fbdiff`** (porovná 3 framebuffery + rozklad fází) a
**`tap <0-4>`** (injektor doteku — vada šla reprodukovat jen fyzickým dotekem,
SCPI ekvivalent ne, takže do té doby každé měření stálo kolo s uživatelem).
Nová **L-0077**, revidovaná **L-0076** (původní závěr „fyzický strop sběrnice"
byl mylný). Nekomitováno.

**Předchozí, 2026-09-21:** cílený audit + první (částečná) oprava hlášeného
problikávání hlavní obrazovky při RUN/STOP. Uživatel nejdřív nahlásil jev,
proběhlo v konverzaci **pět neúspěšných pokusů o opravu** (buffer-„settling"
teorie nad `screen_main_redraw_freq()`), všechny odloženy do `git stash` beze
změny stromu — teorie byla po přečtení `prim_stm32_present()` vyvrácena. Na
uživatelův pokyn proveden **bisect** (build z 2026-09-06 přes `git checkout
<hash> -- .`): vada je přítomná i tam → **není regrese posledních ~15 dnů**.
Zapsán řádný nález **F-0140 [S2]** do `audit/2026-09-10_vykreslovaci-retezec.md`
(modul 8, dodatek): `screen_main_redraw_freq_area()` (RUN/STOP, format toggle)
je nejtěžší jednorázová DMA2D zátěž redraw řetězce hlavní obrazovky a **koreluje**
s měřeným podtečením LTDC FIFO (`status` → `LTDC: podtečení FIFO`, 52/1000 při
burst SCPI RUN/STOP toggle). Uživatel schválil opravu („oprav to úplně a
ideálně") → **F-0140 opraveno částečně**: nová `screen_main_redraw_freq_tint()`
(`screen_main.c`/`.h`, volající `app_gpsdo.c:7834,8642`) používá pro RUN/STOP
UZŠÍ DMA2D zónu (`freq_area()` místo `freq_clear_area()`) + bez HW glyph akcelerace
— bezpečné, protože RUN/STOP nemění geometrii čísla (na rozdíl od format-change
volání, které si `screen_main_redraw_freq_area()` ponechává beze změny).
Ověřovací řetězec F5.2 hotový (build 0 varování, `audit.py` 92/0/2, `.text`
+64 B, symbol v `.elf`), naflashováno a **změřeno na běžící desce**:
burst 20× toggle 52→**27**/1000 (d2ddt=240) resp. →**17**/1000 (d2ddt=255).
🔑 **Kombinace obou pák u d2ddt=255 dala prakticky totéž jako d2ddt=255 samotné
(17 vs. 15/1000) — ukazuje to na fyzický strop sdílené SDRAM sběrnice, ne na
chybu v SW** (nová **L-0076**). ⚠️ **Zásadní zjištění:** jediné izolované
přepnutí (reálné použití, ne umělý burst) bylo **čisté (0 podtečení) i PŘED
touto opravou** — LTDC podtečení tedy pro single-tap scénář nic nevysvětlovalo,
opravený ani neopravený kód. **Fyzický dotek nebylo možné otestovat** (žádný
UART hook na `app_gpsdo_handle_touch()`) — **zbývá ověřit uživatelem na desce**,
jestli hlášené problikávání po flashi zmizelo; pokud přetrvává i po JEDNOM
klepnutí, LTDC podtečení není vysvětlením a hledání musí pokračovat jinam.
Detaily, přesná čísla a otevřené otázky v `audit/2026-09-10_vykreslovaci-retezec.md`
(F-0140) a `docs/LESSONS.md` (L-0076). Nekomitováno.

**Předchozí:** 2026-09-20 (pokračování) — **F5 modulu 20 dokončena.**
Všech 5 dřívějších nálezů (F-0122…F-0126, zapsané 2026-09-18) bylo při kontrole
zdrojáku potvrzeno jako **skutečně opravené** (žádná z nich nebyla jen popsaná
v dokumentu — všech pět je ověřitelně v `encoder.c/.h`, `screenshot.c`, `autocal.c`).
Při HW verifikaci F-0125 (`enc div N`) se navíc našla a rovnou opravila **nová
regrese F-0139 [S3]**: UART handler po zafrontování požadavku porovnával proti
STARÉ hodnotě (čtenou dřív, než ji UiTask stihl aplikovat) → `enc div 2`/`enc div 4`
hlásily „neplatny delic" pro platné hodnoty a **persistence do syscfg se nikdy
neuplatnila** (ticho selhávající, dokumentovaná funkce). Opraveno (`encoder_set_div()`
teď vrací, jestli hodnotu přijala, místo aby volající hádal ze zpožděné async
hodnoty), **ověřeno přímo na desce** (`enc div 2`→`ulozeno`, `enc div 9`→správně
odmítnuto). Nová **L-0075**. Modul 20 je tím **kompletně opravený** (6/6 nálezů);
F-0122 (encoder HW počítání) a F-0139 (tahle oprava) jsou navíc ✅ **ověřené na HW**,
zbylé 4 (F-0123 screenshot BMP, F-0126 autocal) čekají na HW test, který dnes
neproběhl (mimo rozsah tohoto sezení).
⚠️ **Ověření je po SW resetu přes sondu, ne po plném power-cyklu** — viz L-0010/pravidlo 4b.

**Předchozí, týž den:** cílený audit encoderové logiky (NE celý modul 20), viz
[`audit/2026-09-20_encoder-fokus-session.md`](audit/2026-09-20_encoder-fokus-session.md).
Přehled dnešního sezení: (1) odstraněno dočasné profilovací
vybavení UiTasku (`UIP_*`, viz `freertos_task_ui.c`) po zodpovězení otázky
„čím je UiTask vytížený" — DMA2D glyph accel rozšiřovat nemá smysl (cíl by
pokryl jen ~4 %); (2) **L-0073** — fokus v cyklických seznamech se ZACYKLÍ
(modulo), ne zarazí na kraji; (3) **L-0074** — po dvou špatných odhadech
designu (rotace mění GATE/CHAN hodnotu → chybějící redraw bug → uživatel
rozhodl celou tu vlastnost zrušit) je finální stav: rotace na hlavní obrazovce
VŽDY jen listuje fokus, žádná výjimka pro GATE/CHAN. **Vše tři body ověřeno
na desce** (flash + SW reset přes sondu, ne plný power-cyklus — viz „Nezkontrolováno"
v nálezovém dokumentu). Cílený audit finálního stavu: **0 nových nálezů**,
jedna hypotéza (kolize `s_focus_shown` napříč okny) vyvrácena čtením `view_set()`.
Také ověřeno na HW a zapsáno do `CLAUDE.md`: **revize silikonu = rev V** (dřív
HYPOTÉZA, teď přímý odečet `STM32_Programmer_CLI` `Revision ID: Rev V`).
⚠️ **Nic z dnešního sezení není zatím komitnuté** (`git status` — `app_gpsdo.c`,
`CLAUDE.md`, `docs/LESSONS.md`, `docs/HW_OVERENI_AUDIT_2026-09-19.md` čekají).

**Předchozí:** 2026-09-19 — **dávka oprav ze skupiny B: 6 nálezů uzavřeno**
(uživatel rozhodl politiky, které F5.0 odkládala). ⬜ **Vše neověřeno na HW.**

| nález | rozhodnutí | commit | co je potřeba ověřit na HW |
|---|---|---|---|
| **F-0134** [S3] | smazat past `HAL_ETH_TxFreeCallback` | `ac5a369` | nic — odstraněný kód se nikdy nevykonával; jen že síť dál jede |
| **F-0138** [S3] | recyklovat rezervu, **`IPC_VERSION` 17→18** | `ac5a369` | `status` → `TX(CM4): odeslano N` musí růst; **flashnout OBĚ banky** |
| **F-0116** [S3] | měřit `fb_alias` vždy **+** příznak `checked` | `61a76f1` | `membench` → žádná z obou nových vět (tedy `fb_alias` 0 a změřeno) |
| **F-0118** [S3] | požadavek + fallback po 300 ms | `61a76f1` | `sdramlog reset` → „vynulovano (producentem)" při běžícím měření |
| **F-0122** [S3] | `.ioc` je jediný vlastník TIM1 | `e9c89a4` | 🔴 `enc` → jedna západka = `kroku=1` (kvůli novým `CC1E/CC2E`) |
| **F-0007 + F-0108** [S3] | „zůstat mrtvý, ale **rozlišitelně**" | `6b1dc19` | nejde bez odpojení HSE/LSE; regresně jen že normální boot funguje |

🔴 **Dvě věci z té dávky, které nálezy popisovaly MÍRNĚJI, než jaká byla skutečnost:**
- **F-0007/F-0108:** nešlo o „blikající LED v krabičce", ale o **naprosto tichou a temnou
  desku** — `bootled_step` startuje na 0 a `blink_pattern(0)` proběhne prázdnou smyčkou.
- **F-0122:** riziko nebylo „střední". `MX_TIM1_Init()` vyrábí **bit za bit tentýž** stav
  registrů, takže přechod na HAL cestu není změna chování; `.ioc` se dokonce **nemusel
  měnit vůbec** (jeho hodnoty už odpovídaly), nekonzistentní byl kód a hlavička.

🔴 **Druhá dávka téhož dne — skupina B dorozhodnuta, 4 další nálezy uzavřeny.**
⬜ **Vše neověřeno na HW.**

| nález | rozhodnutí | commit | co ověřit na HW |
|---|---|---|---|
| **F-0053** [S3] | clamp 0..3 **+** hlídání přetečení int32 **+** počítadlo | `689621c` | `status` → `FORMAT: omezenych desetin 0` |
| **F-0017** [S3] | každé jádro nuluje **svůj** blok sdílené paměti | `689621c` | po **studeném** startu `SCPI(CM4)`/`HTTP(CM4): selftest PASS` |
| **F-0016** [S3] | `.ipc_shared` rezervuje 64 K, a to v **obou** linkerech | `eae40a4` | jen regresně: `CM4: alive`, IPC funguje jako dřív |
| **F-0098** [S3] | `ULOZISTE:` v `status` + řádek v okně PAMĚŤ + amber SYS + retry | `b546aa1` | `ULOZISTE` 5× OK, okno PAMĚŤ `5/5 OK`, SYS zelená |

🔑 **Tři věci, kde byl nález sám nepřesný — a oprava se proto od návrhu liší:**
- **F-0053:** rozsah je **0–3, ne 1–3**. `default:` **není** chybová větev, ale
  legitimní implementace nuly a spoléhají na ni **čtyři skuteční volající**;
  navržené „ořízni na 3" by je rozbilo. A byla tam **druhá mez na HODNOTĚ**
  (`|v| · 10^dec < 2,15e9`), o které nemluvil nikdo.
- **F-0007/F-0108** (první dávka): nešlo o „blikající LED", ale o **tichou a temnou
  desku** — `blink_pattern(0)` proběhne prázdnou smyčkou.
- **F-0098:** retry **nesmí znovu načíst blob** — v RAM může být novější nastavení
  a přečtení staré verze by ho přetlačilo. Obnovuje se **přístup**, ne obsah.

🔑 **F-0016 má negativní test** (`L-0039`): do RAM_D3 se dočasně přidala sekce o 4 B
a link **selhal** (`region 'RAM_D3' overflowed by 4 bytes`). Bez toho by „build prošel"
nedokazovalo, že rezervace vůbec funguje.

**Předchozí:** 2026-09-18 (18. sezení — **modul 18 = senzory / drivery
periferií**: `si5356`, `ads1115`, `ws_panel`, `ft5x06`, `sensor_hist`; F3 i F5
skupina A týž den, 2 nálezy S3 opraveny, ⬜ neověřeno na HW).
✅ **Týž den F5 pro modul 11: F-0052 [S2] + F-0096 [S3] opraveny naráz** (`2253ac4`) —
`g_meas_cfg` se ze všech UI cest (okno MATH, `setup_load`, `syscfg_load`) zapisuje
atomicky (lokální kopie + kritická sekce, vzor scpi/ipc) a `lo>hi` se sanitizuje.
**S2 fronta je tím prázdná.** Zbývají v modulu 11 jen F-0053 [S3] a F-0054 [S4].
🔴 **NOVÉ 2026-09-18 — modul 19 (diagnostika paměti = MĚŘIDLO), 7 nálezů
(4× S3, 3× S4), F3 zapsána, fáze oprav NEproběhla.** Verdikt **podmíněně funkční**.
Nejzávažnější jsou dvě vady třídy „nástroj tvrdí, co neměřil" (**L-0011**):
**F-0116** — `membench` umí vypsat *„framebuffery se navzájem NEpřekrývají"*, aniž tu
kontrolu provedl (měří se jen `if (span)`, ale `alias_off` plní i druhá sonda s jiným
rozsahem); **F-0115** — `SDRAM_PROTECTED[]` neobsahuje `.measlog` (8 MB @`0xC1000000`),
přidaný 2026-08-30, takže bezpečnostní sonda na měřicí log nesáhne.
**F-0117** je zrcadlo F-0115 na druhé straně (`sdram_log` nekontroluje alias na
`bg_cache`) — **opravit spolu**. Dál **F-0118** (druhý zapisovatel `s_head`),
**F-0119** (hlavička pořád tvrdí 16 MB / 16 B / 1 048 576 — zbytek po F-0010),
F-0120, F-0121.
🔑 **Všechny cíle `membench` jsem doložil jako skutečně volné** (`.map` + `nm` obou
obrazů + linker + grep na absolutní adresy) — včetně toho, že `_estack` je v RAM_D1,
ne v DTCM, a že `#pragma location = 0x30000100` v CM4 je pod `__ICCARM__`, tedy pro
GCC neaktivní.
✅ **Skupina A opravena 2026-09-18 (5 ze 7, ve 2 commitech), ⬜ neověřeno na HW.**
`caa08b4` **F-0115 + F-0117** (chráněné oblasti SDRAM na **obou** stranách — `.measlog`
se nově bere z linker symbolu `_smeaslog`, `sdram_log` hlídá i `.sdram`/canvas)
+ část F-0120; `339c596` **F-0119 + F-0121** (`docs:` — zastaralá čísla kapacity,
`.text` binárně nezměněn). Lekce: výskyt **L-0012** s novou větou o **vzájemném**
vyloučení (strany jsou dvě a bývají v různých souborech).
⚠️ **Otevřené zůstávají F-0116 a F-0118 — skupina B, čekají na rozhodnutí o variantě:**
F-0116 (měřit `fb_alias` vždy × zavést `fb_alias_checked`), F-0118 (reset přes příznak
**mění pozorovatelné chování** — při mrtvém linku by `sdramlog reset` nezabral).
🔑 **Co ověřit na desce:** `membench` doběhne jako dřív (SDRAM `OK`, retence 0) — nové
položky smí test nejvýš **přeskočit**, ne hlásit chybu; `sdramlog` po bootu musí být
`ready` (falešný alias by log **nezapnul** a napsal důvod do `fail[]`).
🔴 **NOVÉ 2026-09-18 — modul 20 (metrologie, encoder, export), 5 nálezů (1× S3,
4× S4), F3 zapsána, fáze oprav NEproběhla.** Verdikt **funkční** — žádný S1/S2 a kód
je z velké části čistá logika napsaná velmi dobře (Welford, guardy na každé dělení,
`NaN` se korektně chytí, velké buffery `static`). Jediný S3 **F-0122**: `encoder.h`
slibuje, že v `.ioc` není nic z encoderu — TIM1 i PA8/PA9 tam jsou, `MX_TIM1_Init()`
se volá z `main.c:393` a jeho konfigurace se **nikdy neuplatní**, protože
`encoder_init()` tytéž registry přepíše později z UiTasku. **Skupina B** (varianta
(a) opravit dokumentaci × (b) přejít na CubeMX cestu = zásah do `.ioc`).
Dál **F-0123** (`bmp_header` „sdílí obě cesty" — USB ji nevolá), **F-0124** (výčet
uživatelů scratche vynechává `membench`), **F-0125** (`encoder_set_div` píše stav
UiTasku), **F-0126** (`g_autocal` píšou dvě úlohy).
🔴 **NOVÉ 2026-09-19 — modul 21 (DSI bridge, sdílený SCPI backend, USB CDC),
4 nálezy (1× S2, 2× S3, 1× S4), F3 zapsána, fáze oprav NEproběhla.** Verdikt
**podmíněně funkční**. Modul vznikl jako **mezera nalezená křížovou kontrolou**, ne
podle plánu — a vyplatilo se: je v něm **jediný S2 za poslední čtyři moduly**.
🔴 **F-0127 [S2]:** `usb_console_tx_pump()` uvolní slot kruhového bufferu ve chvíli, kdy
USB stack přenos **přijal**, ne kdy ho **dokončil**. Cesta CDC je prokazatelně
**zero-copy** (`USBD_CDC_SetTxBuffer` ukládá ukazatel, `TransmitPacket` vrací `USBD_OK`
před přenosem, `HAL_PCD_EP_Transmit` jen `xfer_buff = pBuf`, `dma_enable = DISABLE`
→ FIFO plní **USB ISR**), takže producent může přepsat data, která se právě vysílají.
Projev: poškozený výpis konzole a poškozený BMP u `screenshot` přes USB — což se dosud
připisovalo tearingu. Oprava (a) se vejde celá do `usb_console.c`.
Dál **F-0128** (konzole zahazuje v obou směrech bez počítadla — TX drop-oldest i
ignorovaný návrat `osMessageQueuePut`; projekt má vzor `OVF:`/`FONTY:`),
**F-0129** (`ipc_scpi_set_cfg` je napojený i na CM7 → **druhá instance F-0014**),
**F-0130** (`SYSCTRL 0x040F` bez rozkladu).
✅ **Skupina B rozhodnuta a opravena 2026-09-19 (3 ze 4), ⬜ neověřeno na HW.**
`f4f4ebf` **F-0127 + F-0128** (`s_pending` — slot se uvolní až po dokončení přenosu;
uživatel zvolil variantu (a), protože se **hojí sama**: uvolnění navázané na
`CDC_TransmitCplt_FS` by po odpojení hosta nechalo blok držený navždy a konzole by
se jevila trvale plná. Vynutilo si to změnu politiky zahazování → počítadla TX/RX
a řádek `KONZOLE: zahozeno TX n B / RX m B`).
`7cd8613` **F-0129** — provedeno **lépe než návrh F-0014**: soubor se kompiluje
dvakrát, takže stačila jádrová podmínka `#if defined(CORE_CM4)` a validace se
**neduplikovala**. Důkaz: `ipc_scpi_set_cfg` má na CM7 **128 B**, na CM4 **548 B**,
a CM4 `.text` je **bajt za bajtem shodný** → produkční cesta nedotčená.
Lekce: výskyt **L-0025** s novou větou („OK od cizí knihovny = zadání přijato, ne
práce hotova“ + „uvolnění navázané na cizí notifikaci musí přežít, že nepřijde“).
🔴 **OTEVŘENÁ OTÁZKA — `ipccmd` (F-0014):** jeho vlastní návrh opravy je pro něj
**špatný**. Kód u něj má napsaný účel *„pošli příkaz PŘESNĚ tou cestou, kterou
použije CM4 … ověřit ovládací cestu CM4→CM7 bez sítě, bez SCPI a bez webu“*
(kritérium W1), takže „volat `ipc_cfg_apply()` přímo“ by ten příkaz zrušil.
✅ **VYŘEŠENO 2026-09-19 rozhodnutím uživatele:** zvolena právě ta třetí cesta —
`ipccmd` **odmítne běžet**, když `ipc_cm4_alive() && g_web_ctrl_en` (vzor příkazu
`eth`: *„dva masteři na MDIO“*), s únikem `ipccmd force <podpříkaz>`. Účel příkazu
(kritérium W1 — ověřit cestu CM4→CM7 **bez sítě a bez webu**) tím zůstal zachovaný,
protože právě v tom stavu guard nezasahuje. **F-0014 je tím uzavřený**, vznikla
**L-0057**.
Předtím 2026-09-17 (16.–17. sezení — **modul 17 = čas, alarmy,
watchdog**; týž den modul 16 = perzistence
a záznamníky**: `datalog`, `flightrec` + nový `errlog`, `syscfg`, `setup`, `calib`;
týž den fáze oprav, skupina A)
🔴 **NOVÉ 2026-09-19 — modul 22 (CM4: ETH/lwIP glue, boot, IWDG2), 7 nálezů
(5× S3, 2× S4), F3 zapsána, fáze oprav NEproběhla.** Verdikt **podmíněně funkční**;
dvoujádrová část je výborná (per-core RCC, HSEM 1 kolem GPIO initů, degradovaný
bring-up, kde selhání periferie nezabije IPC — a to vše regen-safe).
🔑 **Pět S3 míří do jednoho místa, které tenhle projekt zná nejlépe: „link UP, ale nic
neteče".** **F-0131**: `ethernet_link_check_state` prohlásí `netif_set_up` +
`netif_set_link_up`, **aniž zkontroluje návrat `HAL_ETH_Start`** — a `heth.ErrorCode`
se nečte nikde, ETH IRQ není zapojený vůbec. **F-0132**: počítadlo `g_eth_tx_err`
míjí cestu „pbuf chain > 4 segmenty", která **je dosažitelná**
(`LWIP_NETIF_TX_SINGLE_PBUF` v `lwipopts.h` není definované). **F-0133**: vazba
`ETH_RX_BUFFER_SIZE` ↔ `heth.Init.RxBuffLen` je **jen v komentáři**, přitom rozpor =
zápis DMA za konec pbufu (dnes 1536 = 1536 ✅). **F-0134**: `HAL_ETH_TxFreeCallback`
je **nabitá zbraň** — dnes nestřílí (`HAL_ETH_ReleaseTxPacket` nevolá nikdo a
`HAL_ETH_Transmit` ji nevolá) a `pbuf_ref` chybí, takže účet je vyrovnaný; přepnutí TX
na `Transmit_IT` z toho udělá **dvojí `pbuf_free`**. **F-0135**: když se nepodaří vzít
HSEM 1, CM4 konfiguruje sdílená GPIO **bez zámku a bez záznamu** — právě ta podmínka,
za které vzniká třída PG8/PG11.
Dál **F-0136** (`iwdg2_kick()` 1000×/s tvrdí, že obnovuje watchdog, který nikdy
nestartoval) a **F-0137** (`iwdg2_init()` má tutéž vadu, kterou F-0104 opravil na CM7 —
**oprava se nepřenesla na dvojče**, L-0012; dormantní).
🔑 **Umístění bufferů doloženo z `.map`:** `.eth_dma` @`0x30040000` 12 740 B/32 kB,
deskriptory i RX pool na **systémových** adresách, `ram_heap` @`0x1002ac90` v **CM4
aliasu** — což potvrzuje, proč `eth_dma_addr()` existuje a proč RX nikdy netrpěl.
✅ **Skupina A opravena 2026-09-19 (5 z 8, ve 2 commitech), ⬜ neověřeno na HW.**
`356fe02` **F-0131 + F-0132 + F-0133 + F-0135**, `dd8ef75` **F-0136 + komentář F-0138**
(`docs:`). CM4 `.text` 242 504 → **242 552** (+48 B), **CM7 bajt za bajtem shodný** —
žádný soubor CM7 se nedotkl, takže pro CM7 stačí banka, která je už postavená.
🔑 **U F-0131 nebylo potřeba nové počítadlo:** selhání se projeví jako `NET: DOWN`
místo falešného `NET: UP`, a `net_link` se přes IPC publikuje už dnes.
🔴 **NOVÝ NÁLEZ Z FÁZE OPRAV — F-0138 [S3]:** při opravě F-0132 se ukázalo, že
`g_eth_tx_ok`/`g_eth_tx_err` **nečte nikdo**, přestože komentář tvrdil *„cte je CM7
pres IPC (`status`)"*. Inkrement do neviditelného počítadla je poloviční oprava —
z toho vzniklo **zpřísnění L-0017**: počítadlo musí být (1) zapsané a (2) **dosažitelné
bez ladicí sondy**. Komentář uveden na pravdu; **viditelnost je skupina B a NE před
HW průchodem** (znamenala by zásah do sdílené struktury).
⚠️ **Otevřené zůstávají F-0134** (skupina B: smazat `HAL_ETH_TxFreeCallback` × dopárovat
`pbuf_ref`, což dnes = únik paměti), **F-0137** (skupina C: mrtvý kód, navrženo místo
opravy připsat odkaz na F-0104/L-0055) a **F-0138**.
🔑 **Co ověřit na desce:** `status` → `NET: UP …, IP …` musí pořád naskočit — to je
nejdůležitější regresní kontrola této dávky (F-0131 nesmí falešně blokovat UP). Pak
stáhnout SPA z prohlížeče (ověří TX cestu včetně F-0132/F-0133).

🔑 **HW PRŮCHOD JE PŘIPRAVENÝ: [`docs/HW_OVERENI_AUDIT_2026-09-19.md`](HW_OVERENI_AUDIT_2026-09-19.md)**
— konsolidovaný kontrolní seznam pro **jedno sezení** (29 neověřených `fix:` commitů
z modulů 1–21, seřazeno na **dva restarty**). Obsahuje i past „Set Active → Release
nestačí" a test, který může **zavřít otevřený S1 F-0055** (`selftest` z konzole —
blokátor padl s `4b935c9`).
**Fáze:** modul 1 prošel F5 a je ✅ ověřený na HW; moduly 2–6 a 8 prošly F3 **i F5**, ale
⬜ **neověřeně na HW po power-cyklu** (nic z těch oprav studený start neviděl).
**Modul 7 má jen zapsané nálezy** — F5 zatím neproběhla (F-0025…F-0031, z toho 2× S2).
**Modul 8 nemá otevřený nález.**
**F1 je hotová** — `docs/ARCHITECTURE.md` doplněn 2026-09-10 z auditů 1–5 (dluh uzavřen).
**Branch:** `audit/2026-09-09-hodiny-pwr` (vychází z `feat/web-dashboard-v12`, commit `8521130`)
**Pokračovat zde:** 🔴 **`IPC_VERSION` je nově 15 → FLASHNOUT OBĚ BANKY** (bank1 CM7
+ bank2 CM4). Do té doby si jádra nebudou rozumět, pokud se přeflashne jen jedno —
a projeví se to tím, že CM4 přestane přijímat snapshot, **aniž by header přestal
svítit `4:xx%`** (viz „Nesoulad bank je NEVIDITELNÝ" v `CLAUDE.md`).
🔑 **Modul 15 je hotový celý** (11 z 11), včetně nové kontroly hranice JSON
(`tools/spa/json_kontrakt.py`, krok **5b** řetězce `check.py`).
🔴 **NOVÉ 2026-09-16 — modul 16 (perzistence a záznamníky), 14 nálezů.**
✅ **Skupina A opravena 2026-09-17 (6 nálezů, 5 commitů + 1 pojistka), ⬜ neověřeno na HW.**
Nejzávažnější byl **F-0089 [S1]**: tři nastavení datalogu (zap/vyp, úložiště,
perioda) se z flash obnovovala **jen při studeném startu**, přestože nejsou v BKP —
po každém teplém resetu (reflash, Menu→Restart, watchdog) se tiše vrátila na výchozí
hodnoty. Opraveno spolu s **F-0093** (falešné `ERRLOG_K_CFG` při obnově), dál
**F-0090** [S2] (okno pro dereferenci NULL při re-initu), **F-0094**, **F-0097**,
**F-0099**. Lekce **L-0050**…**L-0053** + rozšíření **L-0026**.
🔑 **Co ověřit na desce jako první:** `datalog off` → počkat >2 s → Menu→Restart →
`status` musí pořád hlásit `DATALOG W25Q OFF` (před opravou se vrátilo na `ON`).
Zbytek kontrolního seznamu je na konci sekce „Fáze oprav" v nálezovém dokumentu.
⚠️ **Otevřeno zůstává 8 nálezů modulu 16** — skupina B (F-0091 mazání nejnovějšího
dumpu, F-0092 crash bez jména tasku, F-0095 čtení po záznamech, F-0098 tichý init)
čeká na **rozhodnutí o variantě**; **F-0096 patří k otevřenému F-0052** (třetí cesta,
která píše `g_meas_cfg` bez kritické sekce) — opravovat jedním zásahem, ne zvlášť;
F-0100…F-0102 jsou kosmetika pro F6.
🔴 **NOVÉ 2026-09-17 — modul 17 (čas, alarmy, watchdog), 10 nálezů.**
✅ **Skupiny A+B opraveny 2026-09-17 (9 z 10, v 6 commitech), ⬜ neověřeno na HW.**
Verdikt **podmíněně funkční**. Nejzávažnější **F-0103 [S2]**: stav zvukového
patternu a `beeper` píšou TŘI úlohy (defaultTask, UartTask přes `alarm_test`,
UiTask přes `beeper_boot_melody`), ačkoli `alarm.c:133` deklaruje jediného
vlastníka — ztracený zápis do `s_on` může nechat pípák trvale troubit.
Dál **F-0104** (selhání propagace `PR`/`RLR` zkrátí watchdog 4 s → 0,5 s a nikdo
se to nedozví), **F-0105** (zotavený stall se ohlásí u příštího nesouvisejícího
resetu), **F-0106** (HardFault jako jediný píše magic první → může ohlásit cizí PC),
**F-0107** (`rtc_crash_assert` bez `DBP`), **F-0108** (nenaběhlý LSE zabije celý
přístroj — **čeká na rozhodnutí o politice**, souvisí s otevřeným F-0007).
🔑 **Premisa opravy F-0089 tím OVĚŘENA:** výčet v `MX_RTC_Init` obsahuje právě
těch deset globálů, takže kontrola v `check_lessons.sh` odvozuje správnou množinu.
⚠️ **Otevřen zůstává jediný nález modulu 17 — F-0108** (nenaběhlý LSE zabije
celý přístroj): leží v generovaném `SystemClock_Config()` **bez `USER CODE`**
a patří k otevřenému **F-0007** jako JEDNA politika „co dělat při výpadku
oscilátoru". Neotevírat samostatně.
🔑 **Co ověřit na desce jako první:** `status` → nový řádek
`WATCHDOG: PR=4 RLR=2000 -> 4000 ms | pipak ok`; cokoli jiného u `PR`/`RLR`
(zvlášť `<== NESEDI`) je nález sám o sobě. Pak `beep test` během běžícího
alarmu — pípák nesmí zůstat troubit.
Dál: **skupina B modulu 16** (F-0091/F-0092/F-0095/F-0098 — rozhodnout variantu),
**F-0053/F-0054 modulu 11** (S3/S4, drobné) a **politika oscilátoru F-0007+F-0108**.
✅ **F-0052 [S2] modulu 11 hotový** (`2253ac4`, viz nahoře).
⚠️ Opravy modulu 15 míří do **blobu `SPA_HTML`**, takže po nich MUSÍ projít
`python tools/spa/check.py --build` celý (8 kroků) — zvlášť krok 8 (`nm` nad
`SPA_HTML` = počet bajtů + 1), který jediný definitivně chytí utnutý literál.
Pak ⬜ **naflashovat a ověřit po POWER-CYKLU** — čeká na to modul 14
(`b1aa262`), oprava okna CHYBY (F-0063) a `21ac04e` (buffery do `.bss`, dotýká se
obou jader). `IPC_VERSION` se nemění, takže banky jdou flashovat nezávisle.
🔑 **F-0055 + F-0074 jsou rozhodnuté a odložené do `../STATUS.md` TODO #243:**
zásobník UartTasku se nejdřív konzistentně zvětší v `.ioc` (uživatel), teprve pak
se sáhne na kód — přesun bufferů do `.bss` je konkurenční oprava téhož.
✅ **2026-09-24: `selftest` z konzole je zase bezpečný** — F-0055 ověřen na HW
(viz „Souhrn nálezů" výše), `SELFTEST: 16/16 PASS` bez resetu.
🔒 Rezervu hlídá `scripts/check_lessons.sh` (rámec `UartTask_run` ≤ 1024 B, dnes 700 B).
🔑 **Co u modulu 14 ověřit na desce:** příkaz delší než 95 znaků musí skončit
`ERR prikaz delsi nez 95 znaku - NEPROVEDEN` (a `status` → `KONZOLE: N prikazu odmitnuto`),
`scpi SENSe:FREQuency:APERture 10` musí nastavit hradlo **10 s**, ne 1 s,
`fpgasim on 99999999999999999999` nesmí dát nesmyslný kmitočet (strop 4 GHz)
a `fpgaraw` má vypsat 64 bajtů beze změny.
🔑 **Co u modulu 13 ověřit:** `gps` a `gpsraw` přes UART (fix se musí chytit i s nově
povinným checksumem, `OVF:` má zůstat 0), `scpi SYST:GPS:POS?` → 7 desetin,
`scpi SYST:DATE?` bez antény → `9.91E37`, a **SURVEY nechat běžet ≥1 h** — rozptyl
by nově měl klesnout pod dřívější mez ~0,4 m (F-0070).
✅ **F5 pro modul 11 hotová, vše opraveno:** F-0052 (`2253ac4`, 2026-09-18),
F-0053 [S3] `fmt_fixed` default tiše zahodilo desetiny a F-0054 [S4] rozbitá
`grep` kontrola v `CLAUDE.md` (obě 2026-09-19), F-0055 [S1] ověřen na HW
2026-09-24 (viz „Souhrn nálezů").
⚠️ **Opravy modulu 12 míří do BANKY 2 (CM4)** — jiná cesta než všechno dosavadní.
`IPC_VERSION` se žádným z nich nemění, takže přeflashování obou bank nutné není.
⚠️ **F-0063 [S2] přišel z PROVOZU, ne z auditu** (2026-09-11): okno CHYBY se po tapu
na dlaždici nikdy nezobrazilo, protože `render_errlog` neflipovalo. Opraveno (`1b21c82`),
⬜ neověřeno na HW. Patří k modulu 11 a je to **jediný nález, který našel uživatel dřív
než audit** — modul 11 fázi oprav ještě neprošel, takže tam takové vady ještě mohou být.
🔑 **Co na desce ověřit** (z UART `status`, bez sondy — CM4 nemá konzoli):
`HTTP(CM4)`/`SCPI(CM4)` selftest PASS a `NET:` s IP; pak z prohlížeče **SPA + dlouhá
historie** (F-0056), **opakované requesty v řadě** (F-0057) a `/api/state` bez
`expected_len` (F-0060). SSE timeout (F-0059) se ověří jen odpojením klienta od sítě.
✅ **`selftest` z konzole je od 2026-09-24 bezpečný** — F-0055 ověřen na HW.
🔴 **Všechny moduly 1–16 mají zapsané nálezy; bez dokončené fáze oprav jsou 11 a 16.**
🔴 **OPRAVA TVRZENÍ (2026-09-16):** do té doby tu stálo *„tím je auditovaný veškerý
vlastní kód projektu"* — **neplatilo to.** Mimo moduly 1–15 leželo ~4 500 ř.
vlastního kódu a 2026-09-13 k nim přibyl celý nový podsystém **`errlog`** (FW v0.9.0,
IPC v17). Modul 16 z toho pokryl 2 456 ř. (perzistence a záznamníky).
## ✅ Pokrytí: každý vlastní `.c` je v souborovém seznamu nějakého modulu (2026-09-19)

Modulem 22 se uzavřela poslední mezera. **Doloženo měřením, ne dojmem:** výčet všech
`.c` v `CM7/Core/Src`, `CM7/app` (+`screens`, `hal`), `CM7/libui/src`, `CM7/libprim/src`,
`CM4/Core/Src`, `CM4/LWIP` = **72 souborů**; po odečtení generovaného CubeMX kódu
(`adc`, `dsihost`, `fmc`, `gpio`, `i2c`, `ltdc`, `quadspi`, `rtc`, `sdmmc`, `spi`, `tim`,
`usart`, `eth`, `*_hal_msp`, `*_timebase_tim`, `syscalls`, `sysmem`) je **každý zbylý
soubor v souborovém seznamu některého z 22 modulů** — jmenovitě, nebo zástupným zápisem
(`libui/*`, `libprim/*`, `freertos*.c`, `screens/…`).

🔴 **Ale „je v seznamu" NENÍ „přečteno řádek po řádku"**, a tuhle větu tu nechávám
schválně: právě přehnané tvrzení o kompletnosti se tu ukázalo jako nepravdivé **třikrát**
(2026-09-16, -18, -19). Hloubka se mezi moduly liší a dva to samy přiznávají:
- **modul 11** (aplikační okna, ≈6 200 ř.) — *rizikově cílený* průchod, ne řádek po
  řádku; geometrie a korektnost obsahu jednotlivých oken se nekontrolovaly;
- **modul 8** (`libui/*`, `libprim/*`, 2 247 ř.) — pokrytý zástupným zápisem, tedy
  s nejmenší dohledatelností jednotlivých souborů.

🔑 **Metoda, kterou se to ověřuje** (zopakovat, než kdokoli prohlásí audit za hotový):
porovnat `ls` všech vlastních `.c` proti souborovým seznamům tabulky a brát „soubor je
někde citovaný" **jako nepokrytý**, dokud v seznamu není. Ruční seznam „co zbývá"
selhal třikrát, `ls` ani jednou.

### Historie mezery (proč je ta věta výše tak opatrná)

Modul 21 uzavřel mezeru na CM7, kterou našla křížová kontrola při modulu 20.
**Táž kontrola pro CM4 (2026-09-19) našla další tři soubory** mimo souborové seznamy
tehdejších 21 modulů — a z nich vznikl **modul 22**:

| soubor | ř. | stav |
|---|---|---|
| `CM4/LWIP/Target/ethernetif.c` | 618 | citovaný v dokumentech modulu 12, ale **v jeho souborovém seznamu není**. 🔴 **Nejcitlivější zbylý kus:** je to lwIP glue včetně ETH DMA cesty — tedy soubor, ve kterém žila past „TX buffery musí mít systémovou adresu `0x30xxxxxx`" (nalezená 2026-09-08 **měřením, ne auditem**). |
| `CM4/Core/Src/main.c` | 431 | boot a hlavní smyčka CM4 (rychlá/pomalá část, `iwdg2_kick`, IPC heartbeat). Moduly 1 a 2 auditovaly `main.c` **CM7**, ne tenhle. |
| `CM4/Core/Src/iwdg2.c` | 31 | 🔴 v žádném dokumentu ani zmíněný. ⚠️ Prakticky **mrtvý** — `iwdg2_init()` je v `CM4/main.c` zakomentovaná (IWDG2 má system-wide reset scope, viz CLAUDE.md), takže priorita je nízká. |

Mimo rozsah zůstává záměrně: **vendor kód** (HAL, FatFs, lwIP, CMSIS), generovaný
CubeMX kód mimo `USER CODE` bloky a **fonty** (generovaná data).

🔴 **OPRAVA ČÍSLA (2026-09-18):** do teď tu stálo „~1 100 ř." a pak „~640 ř." —
**obojí bylo špatně** a druhé číslo jsem odvodil odečtem od toho prvního, aniž bych
ho ověřil. Už samotné čtyři vyjmenované soubory dávaly 1 608 ř. Skutečnost před
modulem 19 byla **2 718 ř.** Dvojí výskyt **L-0014** (ruční souhrn se rozešel se
zdrojem pravdy — jednou v počtu řádků, podruhé v tom, co všechno do seznamu patří);
čísla výše jsou spočítaná z `wc -l` a z `ls` nad skutečnými soubory.
🔴 **NOVÉ 2026-09-18 — modul 18 (senzory / drivery), 2 nálezy (2× S3).** Verdikt
**funkční**. ✅ **Oba opraveny 2026-09-18 (skupina A, 2 `fix:` commity), ⬜ neověřeno
na HW.** **F-0113** (`f128b59`): `si5356_init` nekontroloval návraty apply-sekvence —
selhání zápisu „výstupy ON" nechalo 4× 100 MHz vypnuté, FPGA bez časové základny,
ale init hlásil OK; nově se návrat každého kroku sčítá do `ok` (výskyt L-0003).
**F-0114** (`662e049`): sdílený `ws_write_reg` tiskl `printf` i pro dva runtime
settery (backlight/portc), kteří v komentáři slibovali opak (hlídaný UiTask) —
sjednoceno do `ws_write_reg_ex(…, log)`, settery `log=false` (výskyt L-0028, L-0018).
Oba nálezy ležely v chybových cestách; normální provoz byl správný.
🔑 **Co ověřit na desce jako první:** UART `si5356` → řádek stavu (LOCK/hodiny)
při běžícím FPGA linku; a při umělém výpadku jasu (I2C4) nesmí z UiTasku vzniknout
printf. Build Release CM7 0 varování, `audit.py` 92/0/2, `.text` 605344 → **605376 B**
(+32). `IPC_VERSION` beze změny → stačí flashnout bank1.
Zbytek čeká na **flash + POWER-CYKLUS** — nic z 2026-09-11 neběželo na desce.
⚠️ **F-0039 čeká na rozhodnutí uživatele** (tři varianty) a blokuje ověření F-0037 na desce.
⚠️ Modul 6 byl v tabulce původně zapsaný jako „SPI2/FPGA, QSPI, SDMMC“ — přes 3000 řádků na
jedno sezení. **SDMMC proto dostalo vlastní řádek (modul 7)**, aby se neauditovalo povrchně.
⚠️ **Týmž způsobem se 2026-09-10 rozdělil modul 8** („aplikační logika UI“ = `app_gpsdo.c` +
`screens/*` + `libui`, dohromady **14 375 řádků** bez fontů — 4× víc než modul 7). Nově:
**8 = vykreslovací řetězec** (2 247 ř.), **9 = hlavní obrazovka** (3 272 ř.),
**10 = aplikační okna, navigace, model fokusu** (9 188 ř.).
⚠️ **A modul 10 se 2026-09-11 rozdělil potřetí, přesně jak si ten řádek žádal.** `app_gpsdo.c`
má **9 031 řádků a 310 funkcí** — 2,8× modul 9. Dělící čára vede podle **třídy rizika**, ne
podle velikosti: **10 = strojovna** (navigace, model fokusu, registr tlačítek, vstup dotyk/
encoder, tiky, screensaver, varovný pruh; ≈ 2 800 ř. — sdílený stav a cross-task API, tedy
S1/S2) a **11 = jednotlivá okna** (~45 funkcí `render_*` + kreslicí helpery; ≈ 6 200 ř. —
převážně kreslení, tedy očekávané S3/S4). Oba moduly jsou v témže souboru; nálezový dokument
modulu 10 v sekci „Nezkontrolováno" přesně vymezuje, co zbývá na 11.

**Otevřené po F5** — 🔴 **přepsáno 2026-09-24, předchozí verze byla zastaralá**
(psána před koly oprav 2026-09-19/20, nikdy neaktualizovaná — F-0007/F-0014/
F-0016/F-0017/F-0018 mezitím dostaly opravu, kterou tenhle seznam pořád
popisoval jako neprovedenou). Zdroj pravdy jsou vždy **`Stav:`** řádky
v jednotlivých `docs/audit/*.md`, ne tenhle souhrn — ověř `python
tools/audit_stav.py --kontrola`, pokud existuje. Skutečně otevřené zbývá
už jen jedno:
- **F-0003** [S3] `VOSRDY` bez timeoutu — *odloženo 2026-09-20, vědomé rozhodnutí*:
  řádek leží v generovaném `SystemClock_Config()` bez `USER CODE` bloku (regen by
  opravu smazal); oprava (čítač, ne `HAL_GetTick()` — timebase v tom místě ještě
  běží na HSI) je **připravená v `CUBEMX_CHECKLIST.md`** a provede se při nejbližší
  regeneraci, kdy se generovaný kód beztak přepisuje a kontroluje. Do té doby vada
  nastane jen při závadě napájení (deska by byla nepoužitelná tak jako tak).
- **F-0007** [S3] ztráta HSE = mrtvý přístroj — **opraveno 2026-09-19**, politika
  „zůstat mrtvý, ale rozlišitelně" (`bootled.c`, ≥15 bliknutí = hodiny, ne periferie;
  zapsáno i v `CLAUDE.md`). ⬜ neověřeno skutečným výpadkem HSE na HW.
- ✅ **F-0014** [S3] `ipccmd` je druhý producent SPSC ringu — **opraveno 2026-09-19**
  (⬜ neověřeno na HW), spolu s druhou instancí **F-0129**. Každá **jinak**, protože
  návrh opravy v nálezu byl pro `ipccmd` špatný: `scpi ipc` ring nepotřebuje (jádrová
  podmínka), `ipccmd` ho potřebuje (to JE ten test), takže se místo zrušení **odmítne
  spustit**, když je `ipc_cm4_alive() && g_web_ctrl_en` (únik: `ipccmd force`).
  Vznikla z toho **`L-0057`** („odmítnutí je plnohodnotná oprava").
- **F-0016** [S3] `.ipc_shared` je prázdná rezervace — **opraveno 2026-09-19**,
  varianta (b) dle rozhodnutí uživatele. ⬜ neověřeno na HW.
- **F-0017** [S3] `ipc_stamp()` maže i blok CM4 — **opraveno 2026-09-19**, varianta
  „každé jádro nuluje svůj blok". ⬜ neověřeno na HW.
- **F-0018** [S1] — **opraveno 2026-09-20 v plném rozsahu** (dvoufázový zápis přes
  SDRAM staging, přesně jak nález navrhoval); dřívější poznámka „jen částečně" už
  neplatí. ⬜ neověřeno na HW (kritérium: `stacktest yes` → po restartu `status`
  hlásí „zachráněných po restartu 1").

Otevřené otázky na HW: crash black-box pro
`Error_Handler()` volaný **před** `MX_RTC_Init()` (modul 1) a retenční test `membench`
nad rozsahem `bg_cache` (modul 2, F-0013 — nástroj `bgcheck` už existuje).

## ✅ HW OVĚŘENO 2026-09-12 (moduly 12 + 13, `Reset: power-on`)

Uživatel naflashoval obě banky a poslal výpisy. **`Reset: power-on`**, takže
požadavek `L-0010` (ověření až po power-cyklu) je splněný.

| nález | co se ověřilo | důkaz z desky |
|---|---|---|
| **F-0065 + F-0066** | povinný checksum nic nerozbil a rámce se nezahazují | `gpsraw` → `RAW:37558 SENT:551 **OVF:0**`, `gps` → `FIX:1 SAT:10` — fix se chytil i s nově povinným checksumem, a nové počítadlo přetečení je na nule |
| **F-0070** | souřadnice mají **7 desetin** na obou cestách | `gps` → `50.2284400N 14.4838175E`; `scpi SYST:GPS:POS?` → `50.2284440,14.4838141`. 🔑 Sedm desetin je zároveň důkaz, že běží **nový** `fmt_scpi_deg7` — starý `fmt_scpi_deg6` tiskl `%06ld`, tedy šest |
| **F-0068** | `SYST:DATE?` vrací platné datum, když čas znám | `scpi SYST:DATE?` → `2026,9,12`. ⚠️ Záporná větev (bez antény → `9.91E37`) ověřená **není** |
| **modul 12 (CM4)** | opravy sítě běží a selftesty prošly | `SCPI(CM4): selftest PASS`, `HTTP(CM4): selftest PASS`, `NET: UP 100 Mbit full, IP 10.0.0.106`, `CM4: alive … stall x0` |
| ostatní | nic se nerozbilo | `DISPLEJ: bring-up OK`, `LTDC podtečení 0/326`, `DMA2D chyb 0`, `GPIO HLIDAC: 0 oprav`, `I2C4 … err 0` |

🔴 **A jedno zhoršení, které to měření odhalilo:** `stack Uart free` **168 B**
(bylo 976 B). Změřeno, že z toho **48 B způsobily opravy modulu 13** a zbytek je
tím, že se poprvé spustil `scpi` z konzole — ta cesta má ~1,6 kB rámců a F-0055
ji neměřil. `21ac04e` to vrátil s úrokem (−140 B proti stavu před modulem 13),
ale **F-0055 je tím naléhavější** — viz nový důkaz v jeho nálezu.

⚠️ **Neověřeno zůstává:** F-0064 (chce `nc` na port 5025), F-0067 (chce vadnou
NMEA větu), F-0069 (složená zpráva přes `;`), F-0063 (dlaždice „Chyby (log)"),
a hlavně **F-0070 v tom, kvůli čemu vznikl** — SURVEY musí běžet ≥1 h, aby se dalo
říct, jestli rozptyl klesl pod dřívější mez ~0,4 m.

## ✅ HW OVĚŘENO 2026-09-11 (po flashi a POWER-ON resetu)

První běh oprav z 2026-09-11 na desce. `status` hlásil `Reset: power-on`, takže
požadavek `L-0010` (ověření až po power-cyklu) je splněný.

| nález | co se ověřilo | důkaz z desky |
|---|---|---|
| **F-0037** | σy@1s už není nulová a má správný řád | `STATISTIKA: sigma_y@1s = 6224849 e-15` = **6,2e-9** (dřív `0 e-15`); mezi dvěma čteními se hýbe → živé vzorkování běží |
| **F-0039** | rekonstrukce ADEV už neblokuje | `ADEV rekonstrukce: hotova, vlozeno 0 z 133763 zaznamu` už při **uptime 33 s** — sonda našla log bez platného měření a přeskočila ho (dřív 1 h 47 min) |
| **F-0047** | diagnostika okna hlásí pravdu | `s_view=8` (spořič) → po `ui` → `s_view=0`, `zmen` 3→4. **Obě ta okna byla mezi 17, která se dřív do diagnostiky nikdy nezapsala.** |
| **F-0048** | počítadlo hloubky navigace | nový řádek `UI: navigace (ZPET) max 0/6`, bez značky přetečení |
| **F-0028** | 🔑 **pojistka na taktu se uplatnila** | `sbernice: 4-bit, SDMMC_CK 16.000 MHz, Default Speed (limit 25 MHz)` — HS přepnutí na téhle kartě **neprošlo**, takže takt zůstal v mezích a karta funguje (`f_mount: 0 OK`, 30 GB). `sd diag` se vrátil okamžitě → zbytkové riziko zatuhnutí se neprojevilo. ⚠️ **Tohle měření platilo pro 16MHz variantu; na žádost uživatele je provozní takt od té doby 32 MHz — viz níže.** |
| **F-0031** | odvozený výpis | `sd diag` nově uvádí **režim i platný limit**, ne jen takt |
| **F-0027** | nic se nerozbilo | `GPIO HLIDAC: 0 oprav` |
| modul 8 | meze z F-0033/F-0036 drží | `DMA2D: chyb 0, timeout 0 | max cekani 62.371 ms (mez 500)`, `LTDC podteceni 0/247`, `FONTY: 0` |

### Druhé kolo HW ověření 2026-09-11 (po návratu SD na `.ioc`, `Reset: power-on`)

| nález | co se ověřilo | důkaz z desky |
|---|---|---|
| **F-0028** | takt dle `.ioc` **a stav není tichý** | `sbernice: 4-bit, SDMMC_CK 32.000 MHz, Default Speed (limit 25 MHz)  <-- NAD LIMITEM (vedome, viz SD_CLKDIV)` |
| **F-0028** | 🔑 **na 32 MHz opravdu JDOU DATA**, ne jen mount | `sd test` → *„8 KB zapsano a precteno zpet bit po bitu shodne"*; **zápis 6,17 MB/s, čtení 9,25 MB/s** (1 MB soubor). Tím je doložená empirická opora pro rozhodnutí jet nad limitem DS. |
| **F-0029** | kontroly `f_write`/`f_close` nedělají falešné selhání | `sd export 2000` → `SD: export OK, 2000 zaznamu` |
| **F-0031** | jméno souboru už nelže | `SD: exportuji cast logu do GPSDOnnn.CSV` + `SD: zapisuji GPSDO004.CSV` |
| **F-0025** | mechanismus remountu (částečně) | `sd unmount` → `sd mount` → `OK (namountovano)` a `sd diag` zase 32 MHz 4-bit. Protáhlo `sd_export_unmount()` (reset `is_initialized`) + celý `BSP_SD_Init`. ⚠️ **Cesta přes tik** (fyzické vytažení karty) tím ověřená NENÍ. |
| F-0026, F-0027, F-0030 | nepřímo | mount, export i remount projdou; `GPIO HLIDAC: 0 oprav` |
| F-0037, F-0039 | drží i na novém obrazu | `sigma_y@1s = 6681405 e-15`, `ADEV rekonstrukce: hotova` při uptime 32 s |

### ✅ Ruční doověření uživatelem 2026-09-11 (to, co z UARTu nešlo)

- **F-0025 — HW test OK.** Fyzické vytažení karty za běhu a opětovné vložení: mount
  projde. Tím je ověřená **skutečná podstata nálezu** (cesta přes `sd_export_tick`),
  ne jen mechanismus `sd_export_unmount()`. Dřív to skončilo 30s čekáním a trvalým
  stavem ERROR až do dalšího vytažení.
- **F-0046 + F-0051 — OK.** Fokus po tapu v okně se seznamem sedí na stisknutém
  prvku a paměť fokusu per okno drží i při návratu prstem. Tím je doložené obojí:
  spojený indexový prostor (`ln + i`) i to, že `focus_load()` se volá při vstupu do
  okna, ne až při první události encoderu.

🔑 **Tím jsou VŠECHNY prakticky ověřitelné opravy z 2026-09-11 ověřené na HW.**
Neověřené zůstávají už jen tři, a u každé je důvod strukturální, ne opomenutí:
- **F-0038** (dvojí čtení RTC) — okno je mikrosekundové, pozorovat se nedá.
- **F-0049** (`case 49/50/13` v `render_view`) — projeví se až při úklidu banneru po
  mrtvé I2C4; vyvolat to jde jen haltem sondy, což zabije I2C4 do power-cyklu.
  Nestojí to za to u nálezu téhle závažnosti.
- **F-0026** (opt-in `s_busy` u třetího zapisovatele) — vyžaduje vytažení karty
  **uprostřed** `screenshot sd` nebo `f_getfree`; nepřímo kryté tím, že mount,
  export i remount procházejí.

🔴 **HW test odhalil nový nález — viz F-0055 níže.**

## Přehled modulů

Stav: `nezačato` → `probíhá` → `nálezy zapsány` → `opraveno` → `komentáře hotové`

| # | Modul | Soubory | Jádro | Stav | Datum | S1 | S2 | S3 | S4 | Nálezy |
|---|---|---|---|---|---|---|---|---|---|---|
| 1 | konfigurace hodin/PWR | `main.c`, `system_*.c` | CM7 | **opraveno vše krom F-0003** (odloženo na regen, ⬜ neověřeno na HW) | 2026-09-09 | 0 | 2 | 5 | 0 | [7](audit/2026-09-09_hodiny-pwr.md) |
| 2 | MPU / cache / linker | `main.c MPU_Config`, `*.ld` | oba | **opraveno vše** (⬜ neověřeno na HW) | 2026-09-09 | 0 | 0 | 4 | 2 | [6](audit/2026-09-09_mpu-cache-linker.md) |
| 3 | IPC CM7↔CM4 (HSEM) | `ipc.c`, `ipc_shared.h`, `ipc_cm4.c` | oba | **opraveno vše** (⬜ neověřeno na HW) | 2026-09-09 | 0 | 0 | 4 | 0 | [4](audit/2026-09-09_ipc-cm7-cm4.md) |
| 4 | přerušení a RTOS | `stm32h7xx_it.c`, `freertos*.c` | oba | **opraveno vše** (F-0055 ✅ ověřeno HW 2026-09-24, zbytek ⬜) | 2026-09-11 | 2 | 1 | 0 | 1 | [3](audit/2026-09-10_preruseni-rtos.md) |
| 5 | drivery: I2C1 + I2C4 | `i2c.c`, `*_sensors.c`, `*_ui.c`, `ft5x06.c`, `ws_panel.c` | CM7 | **opraveno vše** (⬜ neověřeno na HW) | 2026-09-10 | 0 | 0 | 2 | 0 | [2](audit/2026-09-10_i2c.md) |
| 6 | drivery: SPI2/FPGA + QSPI/W25Q | `fpga_freq.c`, `w25q.c`, `w25q_store.c` | CM7 | opraveno (⬜ neověřeno na HW) | 2026-09-10 | 0 | 0 | 1 | 1 | [2](audit/2026-09-10_spi-qspi.md) |
| 7 | drivery: SDMMC + FatFs | `sd_export.c`, `datalog_sd.c`, `sd_diskio.c`, `sdmmc.c`, `fatfs.c`, `bsp_driver_sd.c` | CM7 | **opraveno vše** (⬜ neověřeno na HW) | 2026-09-11 | 0 | 2 | 4 | 1 | [7](audit/2026-09-10_sdmmc-fatfs.md) |
| 8 | vykreslovací řetězec | `prim_stm32_hal.c`, `libprim/*`, `libui/*` (bez fontů) | CM7 | **opraveno vše** (F-0140 ✅ změřeno 38→0, ⬜ vizuálně nepotvrzeno) | 2026-09-22 | 0 | 2 | 4 | 0 | [6](audit/2026-09-10_vykreslovaci-retezec.md) |
| 9 | hlavní obrazovka | `screens/screen_main.c`, `screen_main_data.c` | CM7 | **opraveno vše** (⬜ neověřeno na HW) | 2026-09-11 | 1 | 1 | 0 | 1 | [3](audit/2026-09-11_hlavni-obrazovka.md) |
| 10 | navigace, model fokusu, vstup, tiky | `app_gpsdo.c` (strojovna, ≈2 800 ř.) | CM7 | **opraveno vše** (⬜ neověřeno na HW) | 2026-09-11 | 0 | 1 | 3 | 2 | [6](audit/2026-09-11_navigace-fokus-vstup.md) |
| 11 | aplikační okna (`render_*`) | `app_gpsdo.c` (≈6 200 ř.) | CM7 | **opraveno 3 ze 4** (F-0053/F-0054 otevřené, ⬜ neověřeno na HW). **Vyšetření `FONTY:` čítače 2026-09-29: nalezen F-0200 [S4]** (demo dlaždice „eased číslo" ztrácí `+`, `mono_25` sadu nemá) — otevřeno, čeká na volbu varianty opravy | 2026-09-29 | 0 | 2 | 1 | 2 | [4](audit/2026-09-11_aplikacni-okna.md) + [1](audit/2026-09-29_fonty-preskocene-glyfy.md) |
| 12 | síťová vrstva: HTTP + SCPI/TCP + mDNS | `httpd_min.c` (bez SPA blobu), `scpi_tcp.c`, `lwip_app.c` (≈1 460 ř.) | **CM4** | **opraveno 6 ze 7** (1 odložený, ⬜ neověřeno na HW) | 2026-09-11 | 0 | 2 | 3 | 2 | [7](audit/2026-09-11_sit-cm4.md) |
| 13 | parsery nedůvěryhodného vstupu: SCPI + NMEA | `scpi.c` (1 472 ř.), `gps.c` (511 ř.) | **oba** (`scpi.o` je i v obrazu CM4) | **opraveno vše** (✅ část ověřena na HW) | 2026-09-12 | 0 | 1 | 6 | 2 | [9](audit/2026-09-12_parsery-scpi-gps.md) |
| 14 | UART konzole (parser příkazů) | `freertos_task_uart.c` (2 365 ř., z toho `UartTask_run` 1 966 ř.) | CM7 | **opraveny 3, 1 částečně, F-0074 → TODO #243** (⬜ neověřeno na HW) | 2026-09-12 | 0 | 0 | 3 | 2 | [5](audit/2026-09-12_uart-konzole.md) |
| 15 | webová SPA (klientský dashboard) | `httpd_min.c` = blob `SPA_HTML` (~3 060 ř., 125 funkcí JS) | **prohlížeč** (obraz CM4) | **opraveno vše** (11 z 11, ⬜ neověřeno na HW) | 2026-09-12 | 2 | 1 | 3 | 5 | [11](audit/2026-09-12_spa-web.md) |
| 16 | perzistence a záznamníky | `datalog.c`, `flightrec.c` (+ **errlog**), `syscfg.c`, `setup.c`, `calib.c` (2 456 ř. vč. hlaviček) | CM7 (kanál `errlog` i na CM4) | **opraveno 7 ze 14** (A + F-0096, ⬜ neověřeno na HW) | 2026-09-17 | 1 | 1 | 8 | 4 | [14](audit/2026-09-16_perzistence-zaznamniky.md) |
| 17 | čas, alarmy, watchdog | `rtc.c`, `alarm.c`, `watchdog.c`, `beeper.c`, `bootled.c` (~1 290 ř. + hlavičky) | CM7 | **A+B opraveno** (9 z 10, 1 odložen, ⬜ neověřeno na HW) | 2026-09-17 | 0 | 1 | 5 | 4 | [10](audit/2026-09-17_cas-alarmy-watchdog.md) |
| 18 | senzory / drivery periferií | `si5356.c`, `ads1115.c`, `ws_panel.c`, `ft5x06.c`, `sensor_hist.c` (1 004 ř. vč. hlaviček) | CM7 | **opraveno vše** (⬜ neověřeno na HW) | 2026-09-18 | 0 | 0 | 2 | 0 | [2](audit/2026-09-18_senzory-drivery.md) |
| 19 | diagnostika paměti (**měřidlo**) | `membench.c`, `sdram_log.c` (1 269 ř. vč. hlaviček) | CM7 | **skupina A opravena** (5 ze 7, 2 čekají na rozhodnutí, ⬜ neověřeno na HW) | 2026-09-18 | 0 | 0 | 4 | 3 | [7](audit/2026-09-18_diagnostika-pameti.md) |
| 20 | metrologie, encoder, export | `meas_present.c`, `encoder.c`, `screenshot.c`, `phase_noise.c`, `autocal.c`, `meas_math.c` (1 449 ř. vč. hlaviček) | CM7 (+`meas_math` i CM4) | **opraveno vše** (6 z 6, F-0122+F-0139 ✅ na HW, 4 zbylé ⬜) | 2026-09-20 | 0 | 0 | 2 | 4 | [6](audit/2026-09-18_metrologie-encoder-export.md) |
| 21 | DSI bridge, sdílený SCPI backend, USB CDC | `tc358762.c`, `ipc_scpi.c`, `usb_console.c` (426 ř. vč. hlaviček) | CM7 (+`ipc_scpi` i CM4) | **opraveno 3 ze 4** (F-0130 [S4] otevřen, ⬜ neověřeno na HW) | 2026-09-19 | 0 | 1 | 2 | 1 | [4](audit/2026-09-19_bridge-ipcscpi-usbcdc.md) |
| 22 | CM4: ETH/lwIP glue, boot a smyčka, IWDG2 | `ethernetif.c`, `CM4/Core/Src/main.c`, `iwdg2.c` (1 218 ř. vč. hlaviček) | **CM4** | **skupina A opravena** (5 ze 8, ⬜ neověřeno na HW) | 2026-09-19 | 0 | 0 | 6 | 2 | [7](audit/2026-09-19_cm4-eth-boot.md) |
| **23** | **generované init soubory periferií** (`MX_*_Init` + `USER CODE`) | **`fmc.c`** (180 ř. ručně), **`usart.c`** (88 ř. ručně), dál `adc.c`, `dsihost.c`, `ltdc.c`, `quadspi.c`, `spi.c`, `tim.c`, `eth.c` (17–19 ř. ručně) | oba | **opraveno 4 z 6, ✅ OVĚŘENO NA HW po studeném startu** (F-0149/150/151/153). 🔴 **F-0152 ZAMÍTNUTO měřením** (zdržení je nosné pro USB CDC → vráceno, L-0084); F-0154 [S4] odložen do C | 2026-09-25 | 0 | 1 | 2 | 3 | [6](audit/2026-09-25_generovane-init-periferie.md) |
| **24** | **matematické funkce měření** (průřezový) | `meas_math.c`, `phase_noise.c`, `meas_present.c` celé; matematické úseky `screen_main.c`, `app_gpsdo.c`, `fpga_freq.c`, `rtc.c` (+ převody dBm v `scpi.c`, `httpd_min.c`) | oba | **1. průchod: opraveno 12 z 13** (F-0168 odložen do C; ⬜ neověřeno na HW). **2. průchod: opraveno 8 z 9** (vč. F-0179 float podlaha; F-0176 [S4] odložen do C s F-0168; ⬜ neověřeno na HW). **3. průchod (přesnost/rychlost): opraveno 5 z 6** (F-0180, F-0182, F-0183 + nalezený F-0184 [S2] + F-0185 [S3] mimo modul; F-0181 do C; ⬜ neověřeno na HW). **Hustota Allanova grafu 3/5/9 na dekádu** (`6835bd5` displej + Nastavení → DISPLEJ, `708c120` web). **Kritický průchod: opraveno 8 z 8** (F-0186..F-0192 vč. S2 + F-0193 [S4] nalezený při opravě; ✅ vše ověřeno na HW 2026-09-28). **Přezkum oprav: nalezeno F-0195 [S2] (opraveno) + F-0196 [S3] (opraveno, obojí ✅ ověřeno na HW).** **Druhé kolo (F3, souběh + lekce): nalezen a opraven F-0197 [S3]** (`syscfg_load()` páté nechráněné místo zápisu `g_meas_cfg`, ✅ ověřeno na HW). **Přezkum OPRAVY F-0197 (2026-09-29): nalezen a OPRAVEN F-0199 [S3]** — oprava sama nedodržela vzor tří sesterských míst (chybělo `c = g_meas_cfg;` před přepisem polí → nedourčené výplňové bajty struktury); doplněno, ✅ **ověřeno na HW** (reflash+power-cyklus, `Reset: power-on`, `SELFTEST: 16/16 PASS`, `ULOZISTE: syscfg OK`). **Přezkum OPRAVY F-0186 (2026-09-29): 0 nálezů, verdikt funkční** — matematika `fpga_freq_dt_ticks()` staticky ověřena, všech 56 výskytů `gate_ns`/`gate_time_ns` klasifikováno, žádný přehlédnutý sourozenec | 2026-09-29 | 0 | 6 | 19 | 15 | [13](audit/2026-09-26_matematika-mereni.md) + [9](audit/2026-09-26_matematika-mereni-2.md) + [6](audit/2026-09-26_matematika-mereni-3.md) + [8](audit/2026-09-27_matematika-kriticky.md) + [2](audit/2026-09-27_matematika-audit-oprav.md) + [1](audit/2026-09-28_matematika-druhe-kolo.md) + [1](audit/2026-09-29_fixreview-f0197.md) + [1](audit/2026-09-29_fixreview-f0186.md) |
| **26** | **dnešní změny 2026-10-02** (průřezový): FPGA TDC/`win_recip`/`spi_slave_phy`, napěťové kanály ADS1115 (a6db669), driver AD5693R | `top.v`, `spi_app.v`, `spi_slave_phy.v` + **netlist `.vg`**, `calib.c`, `scpi.c`, `ipc.c`, `httpd_min.c` (SPA), `freertos_task_sensors.c`, `freertos_task_uart.c`, `ad5693.h`, `.cproject` | FPGA + CM7 (+CM4 web) | **F3 hotová, kód neměněn.** 🔴 carry-chain TDC v netlistu **neexistuje** (F-0201..F-0203); projekt se od 2026-09-28 překládá jako H747 (F-0214) | 2026-10-02 | 3 | 4 | 8 | 2 | [17](audit/2026-10-02_fpga-tdc-napeti-dac.md) |
| **25** | **optimalizace** (průřezový, mimo moduly 8+24) | `gradient.c` (isqrt), `prim_stm32_hal.c` (fresh re-čtení), `text.c` (glyph accel), `screen_main.c` (`gate_same`, `trend_feed`), `sensor_hist.c`, `app_gpsdo.c` (`dchg`, tik dispatch), `freertos_task_fpga.c`, `httpd_min.c` (web `mdev`), `CLAUDE.md` vs `.cproject` | CM7 (+CM4 web) | **F3 hotová (2 kola) — 1 nález opraven (F-0198 [S4], doc/config rozpor, `docs:` commit).** | 2026-09-29 | 0 | 0 | 0 | 1 | [1](audit/2026-09-29_optimalizace.md) |

🔑 **Modul 15 uzavřel poslední velkou neauditovanou oblast projektu.** Je jediný,
jehož kód neběží na přístroji — a právě proto se na něj nevztahuje nic z toho, čím
se hlídá firmware (překladač, `tools/audit.py`, `check_lessons.sh`). Hlídá ho vlastní
řetězec `tools/spa/check.py`, který dělá svou práci dobře (literál celý, žádná
uvozovka, DOM konzistentní) — ale **nekontroluje hranici JSON**, a přesně tam leží
oba nálezy S1: `drawTfom` čte `gps.valid` a `drawGq` čte `gps.nsat`, což jsou pole,
která `/api/state` neposílá. Obě karty jsou proto trvale nefunkční, aniž by cokoli
zakřičelo. **Návrh je udělat z toho kontrolu** (prototyp z auditu obě vady najde).
🔑 **Modulem 14 je auditovaný VEŠKERÝ kód, který zpracovává vstup zvenčí**, a všechny
tři moduly (12 síť, 13 parsery, 14 konzole) našly **tutéž třídu vady**: pevný buffer,
který se při přetečení tiše ořízne a obsah se PŘESTO zpracuje. Celkem čtyři výskyty
(F-0056, F-0058, F-0069, F-0073) — proto z toho vznikla **L-0026** a hledá se dál
jako vzor, ne jako jednotlivost.
⚠️ **Modul 13 navazuje na 12 stejnou osou** (kód zpracovávající vstup zvenčí), ale
posouvá ji dovnitř: `scpi.c` je **jeden parser pro tři transporty** (USB CDC, TCP 5025,
HTTP `/api/scpi`) a běží na **obou jádrech**, takže jedna vada v něm je vada na všech
vstupech naráz — což je přesně případ F-0064. `gps.c` přidává čtvrtý vstup: anténu.
⚠️ **Modul 12 byl první auditovaný modul na CM4** a jediná část projektu, která
zpracovává **nedůvěryhodný vstup zvenčí**. Proto nešel v pořadí podle vrstev —
byl vybrán podle rizika. ⚠️ **Blob `SPA_HTML` (2 937 ř. HTML/CSS/JS z 3 906 ř.
souboru) auditovaný NENÍ** — je to klientský kód s vlastním ověřovacím řetězcem
(`tools/spa/check.py`) a zaslouží si samostatný modul 13.

**Doporučené pořadí:** hodiny/PWR → mapa paměti/MPU/cache → IPC mezi jádry →
přerušení a RTOS → jednotlivé drivery periferií → aplikační logika.
Důvod: chyba ve spodních vrstvách se v horních projeví jako „náhodná“ nestabilita
a bez opravy základu se horní vrstvy auditují zbytečně.

## Souhrn nálezů

✅ **Srovnáno 2026-09-28 (večer)** — čísla níže jsou výstup `tools/audit_stav.py
--kontrola` (190 nálezů celkem, po F-0197 z druhého kola modulu 24). Historie
rozjetí: moduly 23 (F-0026 částečně, F-0152 zamítnuto) a F-0144/F-0145/F-0147
(mezitím opraveny `docs:`) se do tabulky dřív nepropsaly; F-0195, F-0196 a
F-0197 (2026-09-27/28) byly nalezeny a rovnou opraveny, pokaždé se souhrnem
dorovnaným v témže sezení.

| Severity | Otevřené | Opravené | Zamítnuté (wontfix + důvod) |
|---|---|---|---|
| S1 | 0 | 6 | 0 |
| S2 | 1 | 26 | 0 |
| S3 | 2 | 95 | 0 |
| S4 | 5 | 55 | 0 |

⚠️ **Čísla nepiš ručně** — `python tools/audit_stav.py --kontrola` je odvodí z nálezových
dokumentů a při rozporu skončí nenulovým kódem (lekce **L-0014**). Sloupec „Otevřené“
zahrnuje i **částečně** opravené — dnes dvě: **F-0026** [S2] (závod vytažení karty
během zápisu čeká na souhlas uživatele s HW testem, `../STATUS.md` TODO #254) a
**F-0061** [S4] mDNS responder (4 drobné odchylky od RFC 6762, žádná paměťově nebezpečná).
✅ **S1 nově BEZ otevřených (aktualizováno 2026-09-24) — F-0055 ověřen na HW.**
UART `selftest` deterministicky přetékal zásobník UartTasku a shazoval desku
(změřeno 2×, `WATCHDOG! stack:UartTask`). Po flashi aktuálního HEAD + SW resetu
(`STM32_Programmer_CLI -rst`) `selftest` doběhl **„SELFTEST: 16/16 PASS" bez
resetu**, `status`/`stats` ukázaly `stack Uart free 6360 B` (bylo 168 B), ověřeno
2× (uptime 46 s a znovu 88 s). ⬜ Zbývá jen fyzický power-cyklus (formalita —
vada byla vlastností běžícího programu, ne cold-boot závodu).
**S2 „Otevřené" = F-0026 (částečně)** — F-0148 opraveno 2026-09-25,
F-0158 (disciplinace LSE) opraveno 2026-09-26, obojí ⬜ neověřeno na HW.
✅ **F-0195** [S2] — přezkum dnešních oprav modulu 24 nalezl a rovnou opravil
(`docs/audit/2026-09-27_matematika-audit-oprav.md`): `fpga_stat_break()`/
`fpga_stat_flush()` čistily jen `FPGA_ACC_STATS`, nikdy `FPGA_ACC_DATALOG` →
změna signálu uprostřed 10s periody by dala do datalogu `freq_avg=1` záznam
smíchaný ze dvou různých kmitočtů. Opraveno smyčkou přes `FPGA_ACC_N`
(`fpga_freq.c`), L-0107. ✅ **ověřeno na HW 2026-09-28**
(`docs/audit/2026-09-28_hw-test-f0194-f0195-f0196.md`): reprodukce dala
u záznamu z periody se změnou signálu čistou hodnotu `10.500.000,00000Hz`,
ne směs.
**Kritický průchod modulu 24 (2026-09-27):** F-0186 [S2], F-0187..F-0190 [S3],
F-0191/F-0192 [S4] **opraveny týž den** (⬜ neověřeno na HW), stejně jako při opravě
nalezený **F-0193 [S4]** (díry v `SEQUENCE`, `7f65f4a`).
**S3 „Otevřené" = F-0003** (VOSRDY timeout, vědomě odloženo na příští CubeMX regen)
**+ F-0152** (návrh zamítnut měřením na HW — zdržení je nosné, L-0084; v dokumentu
zůstává otevřený jako záznam, ne jako dluh)
**+ F-0194** — opraveno 2026-09-27 (`72bf839`, L-0106). ✅ **ověřeno na HW
2026-09-28** — `scpi *TST?` a `scpi ipc *TST?` hlásí stejnou hodnotu (SHODA).
Test přidaný touž opravou byl ale sám vadný — viz nový **F-0196 [S3]** níže.
**+ třetí průchod modulu 24:** F-0180, F-0182, F-0183 a nově nalezený **F-0184 [S2]**
opraveny 2026-09-27 (⬜ neověřeno na HW); **F-0181** [S4] skupina C (až s konzumentem
`sdram_log`); **F-0185 [S3]** (USB SCPI readback nastavení, mimo modul) opraven
tentýž den (`f81e25a`), ⬜ neověřeno na HW.
✅ **F-0196 [S3]** — nalezeno HW testem F-0194/F-0195 (2026-09-28,
`docs/audit/2026-09-28_hw-test-f0194-f0195-f0196.md`): test přidaný touž
opravou F-0194 v `ipc_selftest()` spoléhal na to, že `ipc_stamp()` propíše
`g_selftest_res` do lokální testovací kopie snapshotu — nepropíše (jen
`memset`+magic/version/size), takže `SELFTEST: 15/16 FAIL #12` hlásil
KAŽDÝ boot. Produkční cesta (`ipc_scpi_src_from_snap`) byla v pořádku, vadný
byl jen test sám. Opraveno doplněním `t.snap.selftest_res = g_selftest_res;`
(`ipc.c:852,854`), L-0108. ✅ **ověřeno na HW** — po opravě `SELFTEST: 16/16
PASS`.
**S4 „Otevřené" = F-0061 (částečně) + F-0154 + F-0168 + F-0181** (F-0154 a F-0168 skupina C;
F-0168 = metrologická definice rozpočtu nejistoty, otevřít s reálnými daty z FPGA).
**+ F-0176** (druhý průchod modulu 24: GUM u rozlišení v rozpočtu nejistoty — skupina C,
rozhoduje se spolu s F-0168). Ostatní nálezy druhého průchodu (F-0171..F-0175, F-0177,
F-0178) opraveny 2026-09-26, ⬜ neověřeno na HW.

**Modul 16 — nálezy zapsány 2026-09-16 (F3; fáze oprav NEproběhla):**
Verdikt **podmíněně funkční**. 14 nálezů (1×S1, 1×S2, 8×S3, 4×S4), dokument
[audit/2026-09-16_perzistence-zaznamniky.md](audit/2026-09-16_perzistence-zaznamniky.md).
- **F-0089** [S1] `syscfg_load()` obnovuje `datalog_en`/`datalog_store`/
  `datalog_period_s` **jen při studeném startu** — ty tři řádky skončily pod
  `if (g_syscfg_bkp_valid) return;` (`syscfg.c:266`), přestože v BKP nejsou
  (doloženo výčtem DR1/DR2/DR6 z `rtc.c:89-120`). Po každém teplém resetu se
  vrátí výchozí `ON`/`AUTO`/`10 s`. Reprodukce z konzole: `datalog off` →
  2 s → Menu→Restart → `status` ukáže zase `ON`.
- **F-0090** [S2] `datalog_init()` nuluje `s_be` **před** `s_ready`
  (`datalog.c:374`), zatímco čtyři čtenáři (`get_status`, `read_back`,
  `read_bulk`, `format_status`) dereferencují `s_be` guardované jen `s_ready`
  a QSPI mutex **neberou vůbec** — komentář `:371-372` přitom tvrdí, že je
  mutex chrání. Reachability je těsná: tlačítko na přepnutí úložiště je
  v okně Datalog a totéž okno volá `datalog_get_status()` v každém tiku.
- **F-0091** [S3] `flightrec_init()` při plném regionu maže natvrdo sektor 0
  místo sektoru za nejnovějším → **od 66. dumpu si log ničí vlastní nejnovější
  záznam při každém bootu**; `status` pak hlásí „je uložený záznam" a
  `flightrec` říká „žádný". Sesterský `errlog_init()` v témže souboru
  (`:473-477`) to dělá správně.
- **F-0092** [S3] `ERRLOG_TAG_LEN` = 6 utne `g_crash_text` přesně na dvojtečce
  (`"stall:"`, `"stack:"`) a `errlog_fmt_detail` u `K_CRASH` tag netiskne vůbec →
  okno CHYBY i web ukážou u přetečení zásobníku jen `CFSR=0x00000000
  BFAR=0x00000000`. **Ve spojení s otevřeným F-0018** jsou pro scénář #18 oba
  trvalé záznamy slepé.
- **F-0093** [S3] obnova uloženého nastavení při bootu zapíše do `errlog`
  falešnou „změnu nastavení uživatelem" (`datalog_set_period_s/_store` logují
  bezpodmínečně). 🔴 **Opravit spolu s F-0089** — jinak se to po přesunu řádků
  rozšíří ze studeného startu na každý reset.
- **F-0094** [S3] `calib_save()` zapíše errlog záznam jako **první příkaz**
  funkce, tedy před kontrolou `s_store.ready` i před zápisem.
- **F-0095** [S3] `errlog_read_batch()` čte záznam po záznamu (jeden QSPI příkaz
  na 32 B) — vzor, který `datalog.h:211-213` popisuje jako 25× režii a kvůli
  kterému vznikl `datalog_read_bulk` (F-0039/L-0021). Mez 64 v
  `ipc_errlog_service` dává ~11 ms spinu v defaultTasku pod mutexem.
- **F-0096** [S3] `setup_load()` je **třetí** cesta, která píše `g_meas_cfg` bez
  kritické sekce, a `slot_sanitize()` neověřuje `lo <= hi`. ⚠️ **Opravit jedním
  zásahem s otevřeným F-0052**, ne zvlášť.
- **F-0097** [S3] strop 4080 B na blob (`W25Q_STORE_MAX_BLOB`) není nikde
  vynucený `_Static_assert`em — přetečení by znamenalo, že se nastavení přestane
  ukládat a `syscfg_flash_tick` to bude 100×/s zkoušet bez jakéhokoli hlášení.
  Přímá **L-0026**; vzor už v projektu je (`httpd_min.c:84-85`).
- **F-0098** [S3] neúspěšná inicializace úložiště je trvalá a tichá (pět míst).
- **F-0099**…**F-0102** [S4] ignorované návraty v `errlog_erase()`; UART
  `errlog dump` obchází `errlog_fmt_detail` (**L-0049** nedodržena třetím
  konzumentem); `errlog_count()` po přetočení nadhodnocuje; `datalog_tick`
  dohání zameškané vzorky.

**Modul 9 — opraveno 2026-09-11 (⬜ neověřeno na HW):**
- **F-0037** [S1] frakční odchylka `y` počítaná pevným měřítkem `1e-14` → nový **jediný
  zdroj pravdy** `screen_main_frac_dev(double hz)`, používají ho `stats_sample()`
  i `stats_seed_tick()` v `app_gpsdo.c`. Lekce **L-0018**.
  ⚠️ **Účinek na desce zatím ověřit NELZE** — blokuje to F-0039 (viz níže):
  σy@1s zůstává 0, dokud běží rekonstrukce z datalogu.
- **F-0038** [S4] `rtc_time_date()` četl RTC bez ochrany proti přehoupnutí půlnoci →
  dvojí čtení se shodou (3 pokusy), stejný vzor jako `get_fattime()` ve `fatfs.c`.
- Navíc přidán řádek `STATISTIKA: sigma_y@1s` do `status` — bez něj nešla oprava F-0037
  na desce ověřit (σy byla čitelná jen z displeje).

**Modul 9 — nově otevřené (nalezeno AŽ ve fázi oprav, jako F-0036 u modulu 8):**
- **F-0039** [S2] ✅ **opraveno 2026-09-11** (⬜ neověřeno na HW), lekce **L-0021**.
  Rekonstrukce ADEV blokovala živé vzorkování ~1 h 47 min po každém bootu, protože
  rozpočet dávky byl spočítaný proti tiku 20 Hz, zatímco volající běží 1 Hz.
  🔑 Při opravě se ukázalo, že `datalog.h:203` u `datalog_read_back` **přímo varuje**
  „na průchod více záznamy použij `datalog_read_bulk`" — **včetně naměřených čísel**
  (~173 µs režie/záznam vs ~7 µs na data) — a bulk cesta už existovala a byla
  prověřená (používá ji web přes IPC). Žádná ze tří variant v nálezu ji neobsahovala,
  protože jsem hlavičku citované funkce nepřečetl.
  Zvolena **varianta „bulk + brzký konec"**: 8 dávek po 64 záznamech za tik ≈ 5 ms/tik
  → 512 zázn./s → **~4 min** místo 1 h 47 min, **kadence zůstává 1 Hz** (žádná nová
  expozice watchdogu). Navíc sonda: když nejnovější dávka nemá ani jedno použitelné
  měření, rekonstrukce se **vůbec nespustí** — což je dnešní stav (SPI link nenaběhl),
  takže dnes je blokování **nulové**. A řádek `ADEV rekonstrukce:` v `status`, bez
  kterého byla doba běhu neviditelná.
  ⚠️ **Tím se odblokovalo ověření F-0037 na desce** — σy@1s už nebude po bootu držená
  na nule.

**Modul 4 — nový nález z HW 2026-09-11:**
- **F-0055** [S1] **`selftest` z UART přeteče zásobník UartTasku a IWDG shodí desku.**
  Reprodukováno 2×; po restartu `Reset: WATCHDOG!  stack:UartTask`. UartTask má 4096 B
  a jen **976 B** volna (high-water), do kterých se musí vejít celý řetěz
  `run_selftests()` — přitom `gps_selftest` má rámec 468 B, `mp_selftest` 428 B,
  `scpi_selftest` 264 B → `scpi_exec_one` 260 B.
  🔴 Audit zásobníků ve STATUS #146 měřil UartTask na 33 % volna a uzavřel „ostatní
  tasky mají dost" — jenže **měřil běžný provoz**, ne stav se selftestem.
  ⚠️ `CLAUDE.md` přitom `selftest` vede jako nástroj č. 4 „nejdřív měř" s cenou
  **zdarma**, takže metodika doporučuje příkaz, který shodí desku.
  ✅ **Není to regrese z dnešních oprav** — obě verze `freertos_task_uart.c` přeloženy
  týmiž flagy dávají **shodný rámec 700 B**, a všechny těžké rámce leží v souborech,
  kterých se opravy nedotkly. **Potřebuje rozhodnutí** (3 varianty v nálezu).

**Modul 7 — skupina A opravena 2026-09-11 (⬜ neověřeno na HW):**
- **F-0025** [S2] tik volá `sd_export_unmount()` místo holého `f_mount(NULL,…)` → po
  vytažení a vložení karty se SD zase namountuje (dřív 30 s čekání a trvalý stav ERROR).
- **F-0026** [S2] `sd_export_busy_begin/end()` vystaveno v hlavičce; používá ho
  `screenshot_save_sd()` (osm chybových návratů → **obalka nad vyčleněným tělem**)
  i `ui_refresh_capacity()`. **Minimální varianta**, ne přesun vlastnictví unmountu —
  nález sám tu druhou označuje za střední riziko. Lekce **L-0022**.
- **F-0027** [S3] `gpio_cfg_lock()` kolem obou `HAL_GPIO_Init(GPIOC,…)` v SD cestě
  (v `sdmmc.c` přes USER CODE bloky → regen-safe).
  ⚠️ **PC8–PC12 se do `GG_PINS` ZÁMĚRNĚ nedoplnily** — hlídač by SD piny opravoval
  i v době, kdy je karta odmountovaná a mají být jinak. Vědomé rozhodnutí.
- **F-0029** [S3] `export_body()` kontroluje `f_close()` **i hlavičkový `f_write()`**.
- **F-0030** [S3] debounce detekce karty: dotaz oddělen od aktualizace
  (`datalog_sd_det_tick()` volá **jediná** úloha). Lekce **L-0023**.
- **Ověření:** build 0 varování, `audit.py` 92 OK/0/2, `.text` 599 176 → **599 272 B**
  (+96); v obrazu `datalog_sd_det_tick` (68 B), `sd_export_busy_begin/end`,
  `gpio_cfg_lock` nově volán z `HAL_SD_MspInit` i `sd_dat_pullup_enable`,
  `screenshot_save_sd` obepíná tělo dvojicí busy.
🔶 **F-0028 je ČÁSTEČNĚ opravený — takt je `SD_CLKDIV = 1` → 32 MHz, přesně jako `.ioc`
(`SDMMC1.ClockDiv=1`), a přepínání do High Speed je ODSTRANĚNÉ** (2026-09-11, po HW testu
a dvou zpřesněních od uživatele: *„karta dříve běžela spolehlivě na 32 MHz"*).
HW test téhož dne ukázal, že **CMD6 na této kartě neprojde**, takže celý HS aparát by za
cenu vendor volání s ~49denními smyčkami nepřinesl nic — odstraněním vypadl z obrazu
i ten vendor kód (`nm` už `HAL_SD_ConfigSpeedBusOperation` ani `SD_SwitchSpeed` nenajde,
`.text` −592 B), takže **zbytkové riziko zatuhnutí je pryč úplně**.
Sběrnice jede **~28 % nad limitem Default Speed**; opora je empirická (dlouhodobě
spolehlivý provoz po HW úpravě), ne odvozená ze specifikace.
🔑 **Co z opravy zůstává a je to to podstatné: stav přestal být tichý.** `sd diag` hlásí
takt, režim, platný limit **a značku `<-- NAD LIMITEM`**. Nález F-0028 vznikl právě
proto, že se o provozu mimo specifikaci nikde nic nedozvíš — a to opravené je.
⚠️ Až karta začne hlásit `DATA_CRC_FAIL` nebo přerušovaně poškozený export, **začni
řádkem `sbernice`**, ne datovou cestou. Lekce **L-0024** přepsána, aby netvrdila, že
kód padá na bezpečnou hodnotu (netvrdí — tvrdí, že ten stav je vidět).

✅ **F-0028 a F-0031 dobrány 2026-09-11** (rozhodnutí uživatele: doplnit High Speed):
- **F-0028** [S3] identifikace i CMD6 běží na **16 MHz** (`SD_CLKDIV_DS`, v mezích DS)
  a na **32 MHz** (`SD_CLKDIV_HS`) se jde **až po úspěšném** `HAL_SD_ConfigSpeedBusOperation`.
  🔴 Při opravě se zjistilo, že ta vendor funkce obsahuje **tutéž ~49denní smyčku**
  (`SDMMC_SWDATATIMEOUT`), kvůli které se obchází `HAL_SD_Init` — commit `ec64939`,
  a komentář v `BSP_SD_Init` říká „**Přesně to se stalo**" (IWDG shodil desku).
  Ošetřeno čtyřmi věcmi: pojistka na taktu (ověřeno v disassembly — `cmp/bne`
  přeskočí zápis `ClockDiv=1`, takže selhání = 16 MHz), **ohraničené čekání na
  TRANSFER před** vendor voláním (sdílené s `BSP_SD_Init`), HW DTIMER na datové fázi,
  a `sd_blocking_begin()` → priorita pod UiTaskem (heartbeat běží → žádný IWDG).
  ⚠️ **Zbytkové riziko zůstává**: karta, která na CMD6 odpoví a pak nedojde do
  TRANSFER, nechá vendor smyčku točit — zvenčí se to ohraničit nedá. Nejhorší
  následek je zatuhlá konzole, ne restart. Lekce **L-0024**.
- **F-0031** [S4] všech pět zastaralých míst; u taktu, `[a2]` výpisu i `CLAUDE.md` se
  hodnota nově **odvozuje**, ne opisuje. `sd diag` hlásí takt **i režim i limit**.
- **Ověření A+B:** build 0 varování, `audit.py` 92 OK/0/2, `.text` 599 272 → **599 968 B**
  (+696; přibyl `HAL_SD_ConfigSpeedBusOperation` 192 B + `SD_SwitchSpeed` 248 B).

**Modul 11 — nálezy zapsány 2026-09-11 (F3; fáze oprav NEproběhla):**
Verdikt **podmíněně funkční**. Okna se chovají jako kreslicí kód — přesně jak modul 10
předpovídal. ⚠️ **Nebyl to přezkum řádek po řádku** (≈6 200 ř. na jedno sezení nejde);
proběhl **rizikově cílený průchod** podle tříd chyb, které projekt už prokazatelně vyrobil.
Rozsah i to, co se nehledalo, vymezuje sekce „Rozsah a metoda" v nálezovém dokumentu.
- **F-0052** [S2] okno MATH přepisuje `g_meas_cfg` (pět polí typu `double`) **bez kritické
  sekce**, zatímco `scpi.c:953-955` i `ipc.c:539-543` kolem téhož globálu kritickou sekci
  mají — a `ipc.c:526` dokonce v komentáři **výslovně počítá se souběžnými zápisy z UI**.
  🔴 Rozhodující je, že **tatáž funkce `meas_math_capture_null()` má tři volající a dva
  z nich pracují nad lokální kopií**; jen `app_gpsdo.c:8639` píše přímo do globálu.
  V obrazu jsou `lo`/`hi` dvě samostatné instrukce `vstr`. Nejmenší pásmo je 0,001 Hz,
  takže inverze `lo > hi` (→ falešný FAIL → 4 pípnutí) je dosažitelná. `L-0012`.
- **F-0053** [S3] `fmt_fixed()` zná mez 1–3 desetiny, ale `default:` tiše zahodí desetinnou
  část. Dnes na to nikdo nešlape (ověřeno), je to past pro příští volání — a **už jednou
  kousla** (σ hlásila vždy „0 Hz", STATUS #132). `L-0015` + `L-0017`.
- **F-0054** [S4] kontrola, kterou `CLAUDE.md` na tu past předepisuje, **nemůže být nikdy
  zelená**: grep matchuje i komentáře varující před pastí a čte i `CM7/Debug/*.list`.
  6 shod ve zdravém stromě → skutečné volání se v nich utopí. `L-0011` + `L-0020`.

**Modul 10 — opraveno vše 2026-09-11 (⬜ neověřeno na HW):**
Verdikt **podmíněně funkční**. Nic tu neshodí přístroj: modul nemá jediné volání `HAL_*`,
žádný DMA buffer (vše v AXI SRAM, ověřeno `nm`) ani čekací smyčku bez meze. Vada je
soustředěná do **účetnictví fokusu a do diagnostiky** a má jednoho jmenovatele — `s_view` je
rozvětvené **pěti** nezávislými tabulkami (46 `case` + 32 větví + 10 + 10 + 57 testů).
- **F-0046** [S2] `btnreg_sync_focus()` ukládá do `s_focus` **surový index do registru
  tlačítek**, zatímco zbytek modelu čte spojený prostor `ln + index` (`enc_paint` dělá
  `idx -= ln`). V pěti oknech se seznamem (MENU, MĚŘENÍ, NÁSTROJE, FUNKCE, NÁPOVĚDA) tedy
  ukazuje na jiný prvek — a přes `focus_store()` se ta špatná hodnota **trvale uloží**.
  🔴 Komentář nad tou funkcí přitom říká, že existuje proto, aby se obě ovládací cesty
  nerozešly (`L-0008`).
- **F-0047** [S3] `g_ui_view`/`g_ui_view_changes` (diagnostika „otevřelo se okno?") nepokrývá
  **17 ze ~45 oken** — včetně **hlavní obrazovky, MENU, MĚŘENÍ, NÁSTROJŮ, FUNKCÍ a NÁPOVĚDY** —
  protože ta se kreslí přes `window_prep()`, ne `window_first()`. A protože si drží předchozí
  hodnotu, **aktivně lže**: uživatel otevře MENU, `status` ukáže staré okno → vypadá to jako
  nepřijatý dotyk, tedy přesně ten mylný závěr, kterému měla zabránit (`L-0011`).
- **F-0048** [S3] `nav_push()` při plném zásobníku (6 míst, nejhlubší dnešní cesta 5) položku
  **tiše zahodí** a `nav_back()` pak vede jinam. Registr tlačítek v témže souboru to dělá
  správně (`s_btnreg_ovf` → `status`); tady chybí (`L-0017`).
- **F-0049** [S3] `render_view()` nezná okna 49 (FUNKCE), 50 (NÁPOVĚDA) a 13 (modal) → po
  obnově I2C4 (`app_gpsdo_touch_dead`) vyhodí uživatele na hlavní obrazovku. Přímý důsledek
  F-0050. ✅ Ověřeno, že `nav_back()` je v pořádku: všech 13 `nav_push` cílů `case` má.
- **F-0050** [S4] pět dispatch tabulek nad `s_view`. **Kandidát na odložení** — plošný refaktor
  je dražší než vada a `render_view` vs. screensaver se liší z doloženého důvodu; levnější je
  kontrola (odvozená tabulka + `_Static_assert`, nebo skript do `check_lessons.sh`).
- **F-0051** [S4] paměť fokusu per okno (zadání UI §7) se přeskočí, když se uživatel do okna
  vrátí **bez použití encoderu** — `focus_load()` má jediné volání, schované za
  `s_shown_view != s_view`, a `s_shown_view` nuluje jen obsluha encoderu.
⚠️ **F-0046, F-0047 a F-0051 sahají na totéž účetnictví** („kde jsem" + „kde je fokus") a mají
společnou opravu (jednotné `view_set()`); opravovat je odděleně by se pletlo.

✅ **Skupina B opravena 2026-09-11 jedním zásahem** (F-0046 + F-0047 + F-0051), lekce **L-0019**:
- `view_set(uint8_t)` = **jediné místo, kde se mění `s_view`**; nese diagnostiku okna i paměť
  fokusu. Všech **53** přiřazení `s_view = N;` jde tudy, `window_first()` diagnostiku už neplní.
- `cur_list()` = **jediný zdroj** mapování `s_view → seznam`; díky němu má `btnreg_sync_focus()`
  konečně `ln` a počítá ve spojeném prostoru (`ln + i`).
- `s_focus_shown` (dřív funkční statik `s_shown_view`) je file-scope a nuluje ho `view_set()`,
  takže paměť fokusu funguje i při navigaci prstem.
- ⚠️ **Sentinely `s_view = 0xFF` / `-1` zůstaly záměrně mimo** — nejsou to přechody na jiné okno.
- Ověřeno: build 0 varování, `audit.py` 92 OK/0/2 (gcc 14.3.1), `.text` 598 248 → **598 448 B**
  (+200), v obrazu `view_set` 76 B s **53 volajícími** a v `app_gpsdo_handle_touch`
  inlinovaný `bl enc_items_n` → **`add r0, r2`** (= `ln + i`). Detekce v `zakazane_vzory.txt`.
✅ **Skupina A opravena 2026-09-11:**
- **F-0048** — `s_nav_peak` + `s_nav_ovf` + řádek `UI: navigace (ZPET) max N/6` v `status`
  (tentýž vzor, jaký v témže souboru už měl registr tlačítek); `NAV_DEPTH` ze `sizeof`.
  ⚠️ **Pole zůstává na 6 záměrně** — nález sám říká, že zvětšení není oprava; teď je
  rezerva měřitelná, takže bump na 8 je následný krok, až `max` doleze na 6.
- **F-0049** — doplněn `case 49` a `case 50`. 🔑 U okna **13 (modal restartu) padlo
  rozhodnutí: neobnovovat** a vést do MENU — tlačítko NE už tam vede taky, takže obě cesty
  zrušení dialogu končí stejně, a potvrzení destruktivní akce se nemá samo vynořit.
  Okna 8 a 11 zůstávají mimo dispatch záměrně a je to u `default:` napsané.

✅ **Skupina C (F-0050) vyřešena KONTROLOU, ne sjednocením** — lekce **L-0020**:
`scripts/check_lessons.sh` nově hlásí okno s `view_set(N)` bez `case N:` v `render_view()`
i okno živě tikané, které `render_view` nezná. **Pět tabulek v kódu zůstává** (plošný
refaktor sahá na každé okno v kódu, který funguje); odstraněna je tichost, ne duplicita.
🔑 Provedena **pozitivní kontrola**: nad kopií bez `case 49`/`case 26` obě větve zazněly.
⚠️ První verze kontroly se kotvila na dopřednou deklaraci `render_view` a „nenašla" nic —
přesně proto se pozitivní kontrola dělá (táž past jako `-fanalyzer` + `-fsyntax-only`).

**Ověření skupin A+C:** build 0 varování, `audit.py` 92 OK/0/2, `.text` 598 448 → **598 656 B**
(+208), v obrazu `app_gpsdo_nav_stats` (32 B), oba nové řetězce a skoky `render_view` →
`app_gpsdo_render_func` / `_help` / `_menu`.
⬜ **Modul 10 celý čeká na flash + POWER-CYKLUS.**

**Modul 6 — opraveno 2026-09-10 (⬜ neověřeno na HW):**
- **F-0023** [S3] `w25q.c` nekontroloval adresu proti kapacitě čipu → `range_ok()` na začátku
  `w25q_read` / `w25q_write` / `w25q_erase_sector`; bez součtu `addr + len` (přetečení).
  Commit `1f69ca9`, lekce **L-0015**.
- **F-0024** [S4] ignorované návraty SW resetu v `w25q_init` → **zdůvodněno v kódu**, ne
  vyhodnoceno: `cmd_only` selhává jen na straně hosta a výsledek resetu už hlídá
  následující kontrola JEDEC ID. Commit `d7dbd69` (`docs:`, chování se nemění).

**Modul 1 — opraveno:** F-0001 (`pwrclk_check()` v USER CODE ověřuje dosažený stav napájení
a hodin, výstup do `status`), F-0002 (NMI zapisuje výpadek HSE do black-boxu, kind 7),
F-0004 (jen dokumentace: I2C je ~50 kHz, ne ~100), F-0005 (pojistka v `check_lessons.sh`).

**Modul 1 — otevřené:**
- **F-0003** [S3] čekání na `VOSRDY` bez timeoutu — **vědomě odloženo.** Leží v generovaném
  `SystemClock_Config()` (regen by opravu smazal) a špatně zvolená mez by pustila 480 MHz
  dřív, než se regulátor ustálí, tedy riziko rozbít fungující desku. Vrátit se k tomu,
  pokud se objeví „deska občas nenaběhne“.
- ~~**F-0006** [S3] `WRHIGHFREQ`~~ — ✅ **UZAVŘENO 2026-09-10**: `status` hlásí `WRHIGHFREQ=3`,
  tedy nenulovou (ne reset default). Flash má zpoždění naprogramované, nález padá.
- **F-0007** [S3] ztráta HSE = mrtvý přístroj bez rozlišitelné diagnózy — čeká na rozhodnutí
  o politice (zůstat mrtvý, ale rozlišitelně / nabootovat na HSI a měření označit za neplatné).
- ~~S4 (z opravy F-0002): řádek `HSE: CSS…` ve `status`~~ → převzato modulem 4 jako **F-0019**.

**Stav ověření: ✅ OVĚŘENO NA HW po power-cyklu (2026-09-10).**
`status` po studeném startu hlásí `NAPAJENI/HODINY: OK SYSCLK 480 MHz HCLK 240 MHz WRHIGHFREQ=3`
→ **F-0001 i F-0006 uzavřeny** (kontrola napájení/hodin funguje; `WRHIGHFREQ=3` je nenulová,
tedy ne reset default — Flash má naprogramované zpoždění a nález F-0006 tím padá).
`SDRAM refresh: SDRTR=371, ve zdrojaku 371` a `SDRAM cteni: rpipe=1 HCLK | I/O kompenzace READY (CSI ok)`.

✅ **Problikávání displeje (#237/#238/#72) VYŘEŠENO 2026-09-10 — příčina byla ČTECÍ CESTA FMC.**
`ReadPipeDelay = 0` + nikdy nezapnutá I/O kompenzační cela. Naměřeno po opravě:
`membench` **0 chybných bitů** (bylo 3 338 207), retence **0** (bylo 496 068), překryv adres
zmizel, `LTDC podtečení` **0/1000** (bylo 1217/1000), displej po power-cyklu v pořádku.
⚠️ Paměť ani `FMC_A9`/`PF15` vinné nebyly — nová položka v tabulce „HW obviněn a byl nevinný“.
⚠️ Poučení z cesty k tomu je **L-0011** (převzal jsem hypotézu, kterou nabídl nástroj,
místo abych přečetl jeho čísla) — stálo to jeden flash cyklus a jednu vrácenou změnu.

## Log sezení

| Datum | Modul | Co se udělalo | Nové lekce |
|---|---|---|---|
| RRRR-MM-DD | — | inicializace kitu | — |
| 2026-09-09 | hodiny/PWR | F3 přezkum, 7 nálezů (2×S2, 5×S3). Přepočítán celý hodinový strom vč. odvozených frekvencí konzumentů (FMC/SDCLK, LTDC, ADC, SPI123, SDMMC, timery) — sedí až na I2C. Kód neměněn. | zatím žádná (lekce se zapisují až po opravě, F5) |
| 2026-09-09 | hodiny/PWR | F5 opravy: 4 nálezy uzavřeny v 5 commitech (2× `docs:`, 2× `fix:`, 1× `docs:` na komentář). ⚠️ Obě opravy firmwaru jsou zatím jen **přeložené** (build 0 varování, `audit.py` v baseline, `.text` 594 504 → 595 368) — **na HW po power-cyklu NEOVĚŘENO**, viz L-0010. F-0003 vědomě odloženo. | L-0006 … L-0009 |
| 2026-09-09 | hodiny/PWR | Reakce na hlášení „po power-resetu se rozbije displej“: doloženo, že opravy do hodin **nezapisují**, a symptom dohledán jako otevřené #141/#237/#238. `pwrclk_check()` přesto přesunuta až za bring-up displeje. Doplněn power-cyklus do ověřovacího řetězce. | L-0010 |
| 2026-09-09 | MPU/cache/linker | F3 přezkum, 6 nálezů (4×S3, 2×S4), verdikt **funkční**. Mapa 32 MB SDRAM, 4 MPU oblasti a umístění objektů ověřeny proti obrazu (`nm`), ne proti zdrojáku. Kód neměněn. | zatím žádná (F5 nebyla) |
| 2026-09-09 | IPC CM7↔CM4 | F3 přezkum, 4 nálezy (4×S3), verdikt **funkční**. Seqlock, SPSC ringy i čtenář na CM4 přečteny řádek po řádku — v jádru protokolu chyba není; nálezy jsou invarianty držené jen komentářem. Kód neměněn. | zatím žádná (F5 nebyla) |
| 2026-09-10 | hodiny/PWR + SDRAM | ✅ **HW ověření po power-cyklu.** F-0001 a F-0006 uzavřeny ze `status`. Problikávání displeje vyřešeno: příčina byla čtecí cesta FMC (`rpipe=0` + vypnutá I/O kompenzace), ne obnova a ne vadná paměť — `membench` 0 chybných bitů, LTDC podtečení 0/1000. Uzavřeno STATUS #237/#238/#72. | L-0011 |
| 2026-09-10 | přerušení a RTOS | F3 přezkum, 3 nálezy (1×S1, 1×S2, 1×S4), verdikt **podmíněně funkční**. Priority ISR, grouping, timebase i hooky v pořádku; stacky změřeny z běžícího přístroje (`stats`). Obě funkční vady jsou diagnostika, která selže právě při poruše. Kód neměněn. | zatím žádná (F5 nebyla) |
| 2026-09-10 | drivery I2C | F3 přezkum, 2 nálezy (2×S3), verdikt **funkční**. Modul s nejdelší historií incidentů je dnes dobře ošetřený; oba nálezy jsou o tom, že se dodržené pravidlo neuplatnilo všude. **Navíc doplněn `docs/ARCHITECTURE.md`** z auditů 1–5 → F1 uzavřena. Kód neměněn. | zatím žádná (F5 nebyla) |
| 2026-09-10 | F5 opravy (moduly 2–5) | Opraveno 10 nálezů ve 3 commitech: F-0008, F-0011, F-0015 (pojistky), F-0018 částečně, F-0019, F-0020, F-0021, F-0022 (tiché vady zviditelněny), F-0009, F-0010, F-0012 (dokumentace). Build 0 varování, audit.py baseline, `.text` 597 232 → 597 488. **⬜ neověřeno na HW.** Rozšířen `audit-modul` o fázi F5. | L-0012, L-0013 |
| 2026-09-10 | drivery SPI2/FPGA + QSPI | F3 přezkum, 2 nálezy (1×S3, 1×S4), verdikt **funkční**. Oba drivery jsou blokující (grep na DMA/IT prázdný → sekce C odpadá). Klíčové zjištění: **`NOLINK` není přičitatelný ovladači na CM7** — CS boot level, AFCNTR, časování i CRC gate jsou v pořádku. Kód neměněn. | zatím žádná (F5 nebyla) |
| 2026-09-11 | hlavní obrazovka | F3 přezkum, 2 nálezy (1×S1, 1×S4), verdikt **podmíněně funkční**. Vykreslovací část je v dobrém stavu — `gate_same` je nasazený podle vlastního pravidla (na každý tik, vlastní `reps` na kartu) a každý partial redraw začíná neprůhledným clearem. Vada je v **metrologii**: **F-0037 [S1]** — frakční odchylka `y` se počítá pevným měřítkem `1e-14`, které platí jen pro `frac=7` a `f0=10 MHz`; obojí je dynamické. Táž veličina se přitom v `app_gpsdo.c:7899` počítá SPRÁVNĚ a sype se do TÉŽE ADEV pyramidy. Kód neměněn. | zatím žádná (F5 nebyla) |
| 2026-09-10 | F5 opravy (modul 8, 2. dávka) | **F-0036** opraven variantou „mez v ms + zrušení přenosu + čítač nejdelšího čekání“ (commit `d3a099e`). 🔑 Ten čítač hned vyvrátil můj vlastní odhad: nejdelší legitimní čekání je **~61 ms**, ne ~12 ms — byl jsem 5× vedle a první verze s mezí 100 ms by byla HORŠÍ než původní stav (nově se přenos při vypršení ruší). Po změření mez 500 ms, rezerva ~8×. Na desce `chyb 0, timeout 0, max cekani 56,3 ms`. **F-0032** uzavřen dokumentací (`CLAUDE.md` + hlavička `prim_stm32_hal.c`) — oprava kódem by zhoršila F-0036, viz odůvodnění v nálezu. Modul 8 tím nemá otevřený nález. | rozšíření L-0016 |
| 2026-09-10 | F5 opravy (modul 8) | Skupina A: **F-0033** (chyby DMA2D se přestaly mazat naslepo + 3 počítadla a řádek `DMA2D:` ve `status`), **F-0034** (počítadlo přeskočených glyfů + řádek `FONTY:`), **F-0035** (`__DSB()` před startem DMA2D, ověřeno v disassembly). Build 0 varování, `audit.py` 92/0/2, `.text` 597 520 → 597 832. 🔑 **Oprava F-0033 hned odhalila nový nález F-0036** [S2]: hlídací mez v `d2d_wait()` vyprší i na legitimním celoobrazovkovém přenosu (14 vypršení za 25 s, roste s kreslením) a DMA2D se pak přeprogramuje za běhu. **F-0032 a F-0036 zůstávají otevřené.** ⬜ neověřeno na HW po power-cyklu. | L-0016, L-0017 |
| 2026-09-10 | vykreslovací řetězec | F3 přezkum, 4 nálezy (4×S3), verdikt **funkční**. **Modul 8 nejdřív rozdělen** (14 375 ř. → 8/9/10, viz poznámka nahoře). Nic dnes nekreslí špatně; všechny nálezy jsou latentní pasti a chybějící diagnostika. Nejzávažnější F-0032: pravidlo „partial redraw musí začít clear“ platí jen pro neprůhledné barvy, `sw_fill` obchází `mark_dirty`. Ověřeno rozborem indexů, že copy-forward nikdy nepíše do scanovaného bufferu, a že `keep[96]` v dedupu sedí přesně na mez. Kód neměněn. | zatím žádná (F5 nebyla) |
| 2026-09-10 | drivery SDMMC + FatFs | F3 přezkum, 7 nálezů (2×S2, 4×S3, 1×S4), verdikt **podmíněně funkční**. Blokující CPU/FIFO cesta místo IDMA je doložitelně správné rozhodnutí; ručně skládaný init obchází dvě vendor smyčky s timeoutem ~49 dní. Slabiny jsou v životním cyklu okolo mountu: **výměna karty za běhu je rozbitá deterministicky** (F-0025) a auto-unmount z defaultTasku umí smazat FatFs semafor drženy jiným taskem (F-0026). Umístění všech bufferů ověřeno `nm` nad `.elf`. Dvě falešné stopy prověřeny a zavrženy (BusFault přes `disk_status`, L-0007 přes `HAL_RCCEx_PeriphCLKConfig`). Kód neměněn. | zatím žádná (F5 nebyla) |
| 2026-09-10 | F5 opravy (modul 6) | F-0023 mez proti kapacitě W25Q (`fix:` `1f69ca9`), F-0024 zdůvodnění ignorovaných návratů (`docs:` `d7dbd69`). Před zásahem ověřeno, že žádný volající na hranici neleží. Build 0 varování, `audit.py` 92/0/2, `.text` 597 488 → 597 520 a mez `cmp.w r0, #67108864` dohledána v disassembly. **Přeložen i CM4/Release** — obraz byl starší než `ipc_shared.h` (assert z F-0017), takže `build.sh` varoval na možný nesoulad bank. **⬜ neověřeno na HW.** | L-0015 |
| 2026-09-11 | **sit CM4 (HTTP + SCPI/TCP + mDNS)** | F3 prezkum, 7 nalezu (2xS2, 3xS3, 2xS4), verdikt **podminene funkcni**. **Prvni auditovany modul na CM4** a jedina cast projektu zpracovavajici neduveryhodny vstup zvenci. Parsery samotne jsou v poradku — zadne preteceni vstupniho bufferu jsem nenasel (`httpd_parse_request`, `b64_decode`, `mdns_match_name` i `scpi_tcp` kontroluji meze pred kazdym zapisem). Vady lezi ve **vystupni** ceste a ve **sprave zivotniho cyklu spojeni**: **F-0056** (odpoved `/api/log` se od 100 MHz nevejde do `bodybuf` a tise se orizne — strop 48 bodu je z v12 a v13 pak pridalo dve dalsi cisla na bod, aniz by se prepocital; projevi se to hlaskou obvinujici datalog a IPC, ktere jsou nevinne) a **F-0057** (`pump_send` zavre pcb, ale neodregistruje `tcp_arg`/`tcp_err`/`tcp_poll`, takze cizi callback sahne na mezitim znovupouzity slot — doloženo ctenim vendorovaneho lwIP `tcp.c:484` a `tcp_priv.h:223`). Umisteni vsech bufferu overeno `nm` nad obrazem CM4. 🔑 Hypoteza „zasobnik jako F-0055, jen na CM4" **merenim vyvracena**: dostupnych 54 168 B proti nejhlubsimu retezu ~2–3 kB (rezerva ~18x). Kod nemenen. | zatim zadna (F5 nebyla) |
| 2026-09-11 | F5 opravy (modul 12) | **6 ze 7 nalezu uzavreno ve 3 commitech.** `d508139` zivotni cyklus spojeni (**F-0057** odregistrace callbacku pred uvolnenim slotu + test `c->pcb == pcb`; **F-0059** SSE dostalo timeout 120 s **a** vyhodnoceni `tcp_write`, ktere komentar uz tri mesice sliboval; **F-0062** mrtva vetev odpovida misto mlceni). `d2038cc` vystupni buffery (**F-0056** rozpocet `_Static_assert`em + `bodybuf` 4096->6144 B + konec ticheho orezu; **F-0058** `hdr_set()`). `3df104c` **F-0060** — `expected_len` pryc z `/api/state` i ze SPA. 🔑 **F-0056 se opravil JINAK, nez nalez navrhoval:** snizeni stropu na 40 bodu by uskodilo, protoze SPA sesiva dalsi davku jen kdyz dostane presne tolik bodu, kolik si vyzadala — rozpocet se musel ZVEDNOUT, ne oriznout. Build 0 varovani, `audit.py` 92/0/2, `.text` 76336 -> 76768 B, `.bss` +10240 B (vedome), SPA retezec `check.py --build` cely zeleny (krok 8: `nm` 139290 = extrakce +1). **F-0061** (mDNS konformita) vedome odlozen. ⬜ **neovereno na HW.** | L-0025, L-0026, L-0027, L-0028 |
| 2026-09-11 | oprava z provozu (modul 11) | **F-0063 [S2]** — uzivatel nahlasil, ze dlazdice „Chyby (log)" nic nedela, „jen slysim klik". Ten klik byl **dukaz**: UiTask ho prehraje (`alarm_click()`) prave kdyz `handle_touch` vrati true, takze vstupni cesta byla vyloucena hned a slo jit rovnou na vykresleni. `app_gpsdo_render_errlog()` neflipovalo — okno se kreslilo do zadniho bufferu a nikdy se neukazalo, prestoze `s_view` uz bylo 51. 🔑 Neresilo se jen hlasene misto: vyctem OBOU dlazdicovych tabulek doloženo, ze ze **22 oken** bylo `render_errlog` JEDINE bez vlastniho flipu. Opraveno `1b21c82` (+8 B `.text`), doplnena trvala kontrola do `check_lessons.sh` a **overena pozitivni kontrolou na tri funkcich** (pricemz se znovu potvrdila L-0020: prvni verze testu se ukotvila na forward deklaraci a „nic nenasla"). Doloženo, ze to NENI regrese z oprav site — vada prisla s `0cc2d90`. ⬜ **neovereno na HW.** | L-0029 |
| 2026-09-12 | parsery SCPI + NMEA | F3 prezkum, 9 nalezu (1xS2, 6xS3, 2xS4), verdikt **podminene funkcni**. Oba parsery jsou psane opatrne a **zadne preteceni bufferu jsem nenasel** — `tokenize`, `gsv_feed`, `nmea_coord`, `memcpy` ve slozene zprave i chybova fronta maji meze dopoctene a v poradku. Nalezy jsou o **chybejici validaci rozsahu**. Nejzavaznejsi **F-0064 [S2]**: `scpi_num` aplikuje exponent iterativne bez meze, takze `1E2147483647` da 2,1e9 iteraci — a protoze CM4 ma `-mfpu=fpv4-sp-d16` (double = softfloat), je to ~450 s zablokovane CM4. Dosazitelne **bez autorizace**, protoze argument se parsuje na `:869`, kdezto opravneni se testuje az na `:871`/`:876`. Dale: NMEA checksum je nepovinny (F-0065), po preteceni radku chybi zahazovani do konce radku — **tataz vada, jakou `scpi_tcp.c` opravil 2026-09-06** (F-0066, L-0012), `SYST:DATE?` pred prvnim fixem vraci `-3333,-33,-33` jako platne datum (F-0068) a souradnice ve `float` drzi self-survey na ~0,42 m at bezi jak chce dlouho (F-0070, spocitano z ULP). 🔑 Jeden kandidat na nalez **cilene provern a ZAMITNUT**: `fmt_scpi_f6` nema rozsahovou pojistku, ale jediny volajici mu dava tabulku `{0.1,1,10,100}` → UB neni dosazitelne. Kod nemenen. | zatim zadna (F5 nebyla) |
| 2026-09-12 | F5 opravy (modul 13) | **Vsech 9 nalezu uzavreno ve 4 commitech** (A+B+C na pokyn uzivatele). `b483158` validace NMEA (**F-0065** checksum povinny, **F-0066** zahazovani do konce radku + pocitadlo `OVF:`, **F-0071** HDOP jen z GGA). `aaacaf5` SCPI (**F-0064** mez exponentu 308 + zabraneni preteceni `int`, **F-0068** `SYST:DATE?/TIME?` pres `g_rtc_synced` a pod kritickou sekci, **F-0069** utnuta jednotka se neprovede). `868ed6e` **F-0070 + F-0067** souradnice celociselne v 1e-7 stupne (7 souboru). `docs:` **F-0072** komentar u `d2`. 🔑 **Dve veci se pri oprave ukazaly jinak, nez nalez odhadoval:** (1) F-0070 melo podle nalezu 'vysoke riziko, mezijaderny kontrakt' — `ipc_shared.h:135` ale ma `gps_lat_e7` jako `int32_t` uz dnes, takze `IPC_VERSION` se nemeni a preflashovat obe banky neni nutne; (2) F-0067 se opravil **lepe nez navrh** — prechodem na e7 zmizel cely problematicky cast z floatu, misto aby se jen doplnila validace. ⚠️ Zisk F-0070 limituje format NMEA (`ddmm.mmmm` = 1,85 m, `ddmm.mmmmm` = 18,5 cm) — zapsano u pole, ne domysleno. Build BOTH 0 varovani, `audit.py` 92/0/2, CM7 `.text` 599392 -> 599760 B; **CM4 klesl 231944 -> 231880 B**, takze zmena dolozena SYMBOLEM (`%07lu` v obou obrazech, mez 308 v disassembly CM4). ⬜ **neovereno na HW.** | L-0030, L-0031, L-0032 |
| 2026-09-12 | UART konzole | F3 prezkum `freertos_task_uart.c` (2365 r.), 5 nalezu (3xS3, 2xS4), verdikt **podminene funkcni**. 🔑 Soubor je psany nadprumerne opatrne — `stacktest_overflow` je vyclenena funkce S VYSVETLENIM proc, `bgcheck`/`stats`/`scpi ipc` maji buffery v `.bss`, skeny I2C ustupuji scheduleru (F-0020), SD blok je obaleny jako celek, `eth` ma pojistku proti kolizi s CM4. Nalezy jsou o dvou vecech: **F-0073** hlavni vstupni buffer ma 32 B a prikaz delsi nez 31 znaku se TISE utne a PROVEDE (`scpi SENSe:FREQuency:APERture 10` = 32 znaku -> nastavi hradlo 1 s misto 10 s) — **ctvrty vyskyt teze tridy** po F-0056/F-0058/F-0069; a **F-0074** pouceni o zasobniku se neuplatnilo vsude: `scpi ipc` ma vsechno staticke a komentar u nej to zduvodnuje, `scpi` o 70 radku niz ma `resp[128]` na zasobniku a vola `scpi_process` s ramcem 492 B. To je **podlozene merenim z desky** (`stack Uart free 168 B`) a spojuje se s otevrenym F-0055. Dale F-0075 (`fpgasim on` bez horni meze -> `(uint64_t)(hz*1e5)` je UB), F-0076 a F-0077. Jeden kandidat cilene provern a ZAMITNUT: `datalog interval 0` vypadalo na deleni nulou, ale `datalog_set_period_s` clampuje na 1..3600. Kod nemenen. | Kod nemenen. | `b1aa262` (F-0073/F-0075/F-0076) + kontrola ramce v `check_lessons.sh` (F-0077b); **F-0074 a F-0077a odlozeny do `../STATUS.md` TODO #243** na zadost uzivatele (nejdriv konzistentne zvetsit zasobnik v `.ioc`). Lekce **L-0033** (`continue` v dlouhe smycce vypina obsluhy na jejim konci — moje vlastni chyba, zachycena pred commitem), **L-0034** (mez PRED pouzitim: konverze mimo rozsah i odecet v `size_t`), **L-0035** (ramec je vlastnost cele funkce; meri se nad `.elf`). 🔴 Kontrola ramce napoprve nefungovala (vracela 0 B, awk cetl `m[2]` misto `m[3]`) — odhalila to az pozitivni kontrola podle **L-0020**. |
| 2026-09-12 | webova SPA (`SPA_HTML`) | F3 prezkum blobu 2 934 r. (CSS 354 / markup 421 / JS 2 003 r., 125 funkci), 11 nalezu (2xS1, 1xS2, 3xS3, 5xS4), verdikt **podminene funkcni**. 🔑 Overovaci retezec `tools/spa/check.py` je dobry v tom, co meri (literal cely: `nm` 139 290 = 139 289 + NUL; 0 uvozovek; 0 ne-ASCII; DOM bez visicich id), ale **nekontroluje hranici JSON** — a prave tam jsou oba S1: **F-0078** `drawTfom` cte `gps.valid`, ktere `/api/state` neemituje, takze vetve `2D FIX` i `LOCK` jsou nedosazitelne a karta hlasi `NO LOCK` i pri 3D fixu (vedle hlavicky, ktera z tehoz JSON pise `GPS 3D`); **F-0079** `push('ns')` cte `gps.nsat`, jenze `nsat` je v JSON o uroven vys a v bloku `gps` je `num_sat` -> karta KVALITA GPS je trvale prazdna. **F-0080** [S2]: casova osa zivych grafu predpoklada 1 vzorek = 1 s, ale vychozi cesta je SSE, kde server tlaci pri KAZDEM novem mereni (~4/s) — okno '1 h' tak ukaze ~15 minut popsanych jako hodina. Autor tuhle past zna a u Allanovy odchylky se ji brani (buffer `M` plnen jen na zmenu `seq_meas`), na historii grafu `H[]` se uvaha nepromitla. Dale F-0081 (vyjimka v `render()` se spolkne nebo se ohlasi jako chyba site), F-0082 (heslo v `localStorage` otevrene), F-0083 (stavove barvy jako identita rady -> OCXO ma trvale cerveny bar), F-0084..F-0088. Overeno a v poradku: zadna cesta pro vlozeni HTML (vsechny hodnoty ze serveru jsou cisla/booly, volny text jde pres `textContent`), `mathY`/`limitVerdict` sedi na `meas_math.c`, `resetInfo` ma totez poradi priorit jako `main.c`, TDEV se pocita z MDEV. | zatim zadna (F5 nebyla) |
| 2026-09-12 | F5 modul 15, skupina B | Tri nalezy, ktere vyzadovaly rozhodnuti uzivatele. **F-0082** heslo z `localStorage` do `sessionStorage` — a opraveno o jednu vec vic, nez nalez navrhoval: presun sam by minul ty, kdo web uz pouzivali (heslo by jim v `localStorage` zustalo navzdy), takze pribyl jednorazovy uklid + hlaska => **L-0037**. **F-0080** historie grafu throttlovana na 1 Hz (prah 0,95 s kvuli jitteru pollu); autor tu past znal a u bufferu `M` se ji branil, do `H[]` se uvaha nepromitla => **L-0036**. **F-0088** warm-up nove ze snapshotu (`g_warmup`, most app->Core jako `g_adev_1s`), **IPC v14 -> v15**; nova lekce z toho NENI, je to dalsi vyskyt L-0018. 🔑 Velikost sdilene struktury ZMERENA sondou `sizeof` nad starou i novou hlavickou: 480 B / 5 568 B pred i po -> v15 recykluje `_pad_h`; PRESTO se flashuji obe banky (bump je kvuli detekci nesouladu). Overeni: build BOTH 0 varovani, audit.py 92/0/2, `tools/spa/check.py --build` vsech 8 kroku OK (nm 141 769 + NUL = 141 770), .text CM7 600104->600136, CM4 231888->234392. | `e0e542e` |
| 2026-09-12 | F5 modul 15, skupina A | Osm nalezu. Oba **S1** byly tataz vada: klient cetl pole, ktere server neemituje — `gps.valid` (neexistuje) a `gps.nsat` (lezi o uroven vys, v bloku `gps` je `num_sat`). Karta HOLDOVER proto hlasila NO LOCK i pri 3D fixu a karta KVALITA GPS zustala navzdy prazdna; v JS je chybejici pole `undefined`, ne chyba, takze nic nezakricelo => **L-0038**. Dale F-0081 (`lastOk` az po praci + pocitadlo `renderErr` misto prazdneho `catch`), F-0083 (stavove barvy uz nejsou identita rady — OCXO se ridi `mon.ocxo`), F-0084 (jeden zdroj pravdy pro vzhled, `setTheme`/`THO`/klic `gt` zrusene), F-0085 (`okNums` validuje obnovena mereni), F-0086 (zastaraly rozpocet 4096 B -> 6144 B + `_Static_assert`), F-0087 (karta DVOJKANAL popisuje osazenou desku). 🔴 K obema S1 pribyla **kontrola** `tools/spa/json_kontrakt.py` jako krok **5b** retezce. Pozitivni kontrola odhalila, ze prvni verze nastroje prehlizela prave F-0078 (`drawTfom` bere stav pres `var s=LAST`) => **L-0039**: pozitivnich pripadu musi byt tolik, kolik nalezu kontrolu vyvolalo. Overeni: `check.py --build` vsech 9 kroku OK (nm 146 454 + NUL = 146 455), .text CM4 234392 -> 239080. | `4a6e4ba`, `001f3c3`, `2d5f35f` |
| 2026-09-16 | perzistence a záznamníky | F3 průchod řádek po řádku přes `datalog.c` + `flightrec.c` (vč. celého nového `errlog`) + `syscfg.c` + `setup.c` + `calib.c` (**2 456 ř.**), 14 nálezů (1×S1, 1×S2, 8×S3, 4×S4), verdikt **podmíněně funkční**. 🔴 **Modul vznikl z opravy nepravdivého tvrzení v tomto souboru** — „auditovaný veškerý vlastní kód" neplatilo a `errlog` (2026-09-13, FW v0.9.0) audit nikdy neviděl. Jádro modulu je psané dobře (ruční serializace, CRC u každého záznamu, power-safe pořadí zápisu, dvoustupňový zápis errlogu ISR→ring→flash). Nálezy mají dva jmenovatele: **(1) co má přežít reset, ho nepřežije** — **F-0089 [S1]** tři nastavení datalogu se obnovují jen při studeném startu, ačkoli v BKP nejsou (doloženo výčtem DR1/DR2/DR6 z `rtc.c:89-120`); **F-0091** `flightrec` si po 64 dumpech maže vlastní nejnovější záznam při každém bootu; **F-0092** záznam o pádu ztratí jméno tasku, protože 6B `tag` utne `g_crash_text` přesně na dvojtečce. **(2) komentář popisuje ochranu, kterou kód nedělá** (potřetí v projektu, L-0028) — **F-0090 [S2]** `datalog_init` nuluje `s_be` před `s_ready` a čtenáři mutex nikdy neberou → okno pro dereferenci NULL; **F-0094** `calib_save` zapíše „uložena kalibrace" dřív, než zjistí, jestli se uložila. Mapa regionů W25Q přepočtena numericky (žádný překryv, vše zarovnané), umístění **všech** bufferů ověřeno `nm` nad `.elf` (všechny v AXI SRAM), rámce všech funkcí změřeny `objdump`em (L-0035). Šest kandidátů cíleně prověřeno a **zamítnuto** (mj. neescapovaný `%s` v JSON, kopie neinicializovaného ocasu do IPC, dělení nulou v `read_bulk`). `tools/audit.py` 92 OK / 0 selhání / 2 s varováním (gcc 14.3.1), **žádné varování v tomto modulu**. Kód neměněn. | zatím žádná (F5 nebyla) |
| 2026-09-17 | F5 opravy (modul 16, skupina A) | **6 nálezů uzavřeno v 5 commitech + 1 pojistka.** `6d1b6e5` **F-0089 [S1] + F-0093** (musely spolu): obnova datalogu přesunuta nad `if (g_syscfg_bkp_valid) return;` — tři pole, která nejsou v BKP, se do té chvíle po KAŽDÉM teplém resetu tiše vracela na výchozí ON/AUTO/10 s; nový `datalog_cfg_quiet(bool)` potlačí falešné `ERRLOG_K_CFG` po dobu obnovy. `a80caed` **F-0090 [S2]**: `s_ready` se shazuje první a zvedá poslední (obě hranice `__DMB()`), čtyři čtenáři čtou `s_be` jednou do lokálu. `15aa8d3` **F-0094**, `e583432` **F-0097** (3× `_Static_assert`), `a9af9de` **F-0099**. `165023c` = rozdílová kontrola v `check_lessons.sh`, která F-0089 příště zachytí. 🔑 **Pět pozitivních kontrol** (L-0020/L-0039): každý ze tří assertů ověřen nafouknutím struktury o 4096 B, nová sekce check_lessons ověřena na OBOU podobách vady. 🔑 **Dvě věci dopadly jinak, než nález navrhoval:** F-0090 dostal OBĚ varianty (pořadí i lokální kopie ukazatele), ne jen minimální; F-0099 hlásí výsledek i v `qspi_req_service`, který dosud mlčel úplně — požadavek z okna CHYBY konzoli nevidí, takže to byla jediná chybějící stopa. Build Release BOTH 0 varování, audit.py 92/0/2, CM7 `.text` 604560 → **604752 B** (+192), CM4 beze změny. Dokázáno v obrazu (ne jen přeloženo): pořadí volání v `syscfg_load` před testem `g_syscfg_bkp_valid`, oba `dmb sy` v `datalog_init`, podmíněný `bl errlog_put` v `calib_save`. `IPC_VERSION` se nemění. ⬜ **neověřeno na HW.** | L-0050, L-0051, L-0052, L-0053 + rozšíření L-0026 |
| 2026-09-17 | čas, alarmy, watchdog | F3 průchod řádek po řádku přes `rtc.c` + `alarm.c` + `watchdog.c` + `beeper.c` + `bootled.c` (~1 290 ř.), 10 nálezů (1×S2, 5×S3, 4×S4), verdikt **podmíněně funkční**. 🔑 **Modul zvolen i proto, že oprava F-0089 na něm stojí** — a premisa se potvrdila: výčet v `MX_RTC_Init` obsahuje právě těch deset globálů, které BKP drží, takže nová kontrola v `check_lessons.sh` odvozuje správnou množinu; kódování všech tří bitových polí ověřeno round-tripem zápis↔čtení. Jádro modulu je kvalitní (kanonická sekvence IWDG dle RM0399, `rtc_lse_apply_calib` se **předem** vyhýbá tísňové smyčce s timeoutem 1 s uvnitř HAL, `mon_edge` guardy podložené naměřeným startovním transientem VBAT). Nálezy mají dva jmenovatele: **(1) diagnostika může přiřadit událost ke špatnému resetu** — F-0105 (stall se píše při DETEKCI, ne při resetu, a `s_stall_logged` se nikdy nenuluje; BKP je zálohovaná CR2032, takže záznam přežije dny), F-0106 (HardFault je jediný z devíti zapisovatelů, který píše magic PRVNÍ → při pádu z rozbitého zásobníku může ohlásit cizí PC), F-0104 (výsledek čekání na `PVU`/`RVU` se zahodí → watchdog tiše 0,5 s místo 4 s, přepočteno z LSI); **(2) jediný vlastník, který není jediný** — **F-0103 [S2]**, `alarm.c:133` deklaruje jediného vlastníka stavu patternu a `alarm_test()` (UartTask) i `beeper_boot_melody()` (UiTask) to porušují. Dále F-0107 (`rtc_crash_assert` bez `DBP`, 5 z 9 zapisovatelů ho má), F-0108 (nenaběhlý LSE → `Error_Handler` → mrtvý přístroj, ačkoli měření jede z HSE — politika, souvisí s F-0007). 🔑 **Tři kandidáti cíleně prověřeni a ZAMÍTNUTI**, mj. moje vlastní hypotéza, že halt sondou vyrobí falešný `stall` — `uwTick` jede z TIM6 ISR, která se během haltu nevykoná, takže heartbeaty nezestárnou (L-0011). Umístění všech statik ověřeno `nm` (vše v AXI SRAM, modul nemá DMA), rámce změřeny `objdump`em, časování TIM7/IWDG/LSE přepočteno z hodinového stromu. `audit.py` 92 OK / 0 / 2, žádné varování v modulu. Kód neměněn. | zatím žádná (F5 nebyla) |
| 2026-09-17 | F5 opravy (modul 17, A+B) | **9 z 10 nálezů uzavřeno v 6 commitech; F-0108 vědomě odložen.** `3ccddb4` **F-0106** (HardFault píše data první, magic naposled — byl jediný z devíti, kdo to měl obráceně), `887d9f4` **F-0107** (poslední dva zapisovatelé do BKP si odemykají `DBP`), `389690c` **F-0110 + F-0111** (clamp kmitočtu před výpočtem; `beeper_init()` vrací `bool`), `76bf1f6` **F-0104 + F-0105** (odečtené `PR`/`RLR` + řádek `WATCHDOG:` ve `status`; zotavený stall zneplatní záznam, aby se nepřipsal cizímu resetu), `68ae8c8` **F-0103 [S2]** (`alarm_test()` přes flag, boot melodie vzájemně vyloučena — stav pípáku má zase jednoho vlastníka), `0b0e5b6` **F-0109 + F-0112** (`docs:`). 🔑 **Rozhodnutí u skupiny B a jejich cena:** melodie se NEPŘESOUVÁ do defaultTasku (sahalo by to na časování startu, CLAUDE.md 4c) — zbytková vada je pojmenovaná v kódu; u F-0104 se vědomě NEDĚLÁ retry ani `Error_Handler` (IWDG už běží, START je neodvolatelný), jen se zveřejní dosažený stav (L-0009); u F-0105 se zvolilo zneplatnění záznamu místo zápisu do `errlog`, protože ten závisí na neschváleném F-0092. ⚠️ **Upřesnění proti nálezu:** `HAL_GPIO_Init` je v HAL `void`, takže u F-0111 jsou vyhodnotitelná čtyři volání z pěti. Build Release BOTH 0 varování, audit.py 92/0/2, CM7 `.text` 604752 → **605344 B** (+592), `.bss` +16 B, CM4 beze změny. Dokázáno v obrazu: nové pořadí zápisů do BKP u HardFaultu, `orr #256` (DBP) v `rtc_crash_assert`, `alarm_test` zkrácený na čtyři instrukce bez `bl pattern_start`, `alarm_tick` začínající `bl beeper_melody_busy`. `IPC_VERSION` se nemění → stačí flashnout bank1. ⬜ **neověřeno na HW.** | L-0054, L-0055, L-0056 |
| 2026-09-27 | matematika — přezkum dnešních oprav (F-0186..F-0194) | Cílený F3 přezkum, ne audit modulu od nuly: šest gitdiffů (`fpga_freq.c/h`, `freertos_task_fpga.c`, `screen_main.c/h`, `app_gpsdo.c/h`, `ipc.c`, `ipc_scpi.c`, `httpd_min.c`, `freertos_task_uart.c`, commity `98c4394..72bf839`) přečteny řádek po řádku. 1 nález (1×S2), verdikt **podmíněně funkční**. **F-0195**: `fpga_stat_break()`/`fpga_stat_flush()` (F-0188/F-0193) čistí jen `s_acc[FPGA_ACC_STATS]`, nikdy `s_acc[FPGA_ACC_DATALOG]` — při změně měřeného signálu uprostřed 10s datalogové periody vznikne `freq_avg=1` záznam, který je fyzikálně nesmyslným průměrem dvou různých kmitočtů, ale tváří se jako čisté měření (jde do CSV/`MMEM:DATA?`/webu i do vstupu F-0189 rekonstrukce). Sekvenční díra (F-0193) sama o sobě je pro tento akumulátor neškodná (stejný signál, jen míň vzorků, bez zkreslení). Potvrzeno v pořádku: F-0187 fázová pyramida (indexování `C_j`/`E_j` odvozeno ručně, `screen_main_stats_reset` nuluje celou strukturu), F-0189 index-drift při rekonstrukci (přeskočí, nezdvojí — potvrzena dřívější oprava vlastního závěru), F-0190/F-0191 web JS (uint32 wraparound přes `>>>0`, dělitele chráněné guardy volajících), F-0193 hranice `fpga_seq_gap`, F-0194 nový selftest. Nekonzistence `volatile` u nových čítačů F-0193 posouzena jako shodná s existujícím vzorem v tomtéž souboru (`g_rx_crc`, `s_link_ok` atd. taky bez `volatile`) — není to nová vada zavedená dnešními změnami. Kód neměněn. | zatím žádná (F5 nebyla) |
| 2026-09-27 | F5 oprava (F-0195, přezkum modulu 24) | **1 nález uzavřen v 1 commitu.** `fpga_stat_break()`/`fpga_stat_flush()` (`fpga_freq.c`) rozšířeny z pevného indexu `FPGA_ACC_STATS` na smyčku `for (i=0;i<FPGA_ACC_N;i++)` — čistí teď i `FPGA_ACC_DATALOG`, který dřív přežíval nulování a mohl uprostřed 10s periody smíchat dva různé kmitočty do jednoho `freq_avg=1` datalogového záznamu. Malá, jednoznačná oprava skupiny A (§F5.0), schválená uživatelem. Build Release CM7 0 varování, `tools/audit.py` 92/0/2 (baseline), `.text` 629640 → 629672 B (+32 B), ověřeno v disassembly (`fpga_stat_break`/`_flush` volají `memset` dvakrát — na `s_acc[0]` i `s_acc[0]+24`). `IPC_VERSION` beze změny (jen CM7, žádný sdílený layout). ⬜ **neověřeno na HW** (mechanismus vyžaduje zásah do 10s okna). | L-0107 |
| 2026-10-02 | kalibrace napětí ADS1115 (živé HW ladění, ne audit-modul) | **Oprava na základě hlášení „kmitočet na displeji přeškrtnutý"**, ne formální audit. Kořen: `warn_rail_bad()` a navazující UI/SCPI/IPC/datalog srovnávaly AIN0-3 proti **spekulativnímu** zapojení z komentáře „v2.0 rev2", nikdy neověřenému proti reálné desce. `kicad-cli sch export netlist` nad `FPGA_Module_2_1.kicad_sch` (5 listů) ukázal: AIN0=OCXO_VC (R51=15k/R52=10k, gain 2,5 — firmware ho dosud vůbec neaplikoval), AIN1=**VBUS** (R53=100k/R54=4k99, gain ~21,04 — **NE RF_Level/AD8307**, ten na desce fyzicky není v žádném z 5 listů), AIN2=+3V3 (R55=10k/R56=10k, gain 2,0 — bylo "12V"/4,768), AIN3=+5V (R57=10k/R58=22k, gain ~1,4545 — bylo gain 1,971). Nová konstanta `RF_LEVEL_HW_PRESENT=0` (`calib.h`) je jediné místo pravdy pro "AD8307 neexistuje" — `scpi.c`/`ipc.c` podle ní nenastavují `SCPI_V_RF`/`IPC_V_RF`, takže `MEAS:POW?`, web `rf_dbm` i čtyři UI místa (hbar, dualch, warn, main-screen bargraf) korektně hlásí "nevím" místo dBm spočítaného z VBUS napětí. **L-0110** zapsána (10 míst se stejným špatným předpokladem — širší varianta L-0012). Build Release BOTH 0 varování, `audit.py` 92/0/2. ⬜ **neověřeno na HW** (žádný multimetr na AIN0-3 po opravě zatím neměřil). | L-0110 |
| 2026-10-02 | FPGA `win_recip` S1 timing (Fáze A, carry-chain TDC) | Po rozšíření `ev_ts`/`ts_rel_d` z 34b na 36b (TAPS=15 carry-chain TDC nahrazující 4fázový vernier) selhala synteza na `clk_p0_100m`: Fmax 96,447 MHz (cíl 100), TNS −1,250 ns, nejhorší cesta `ts_rel_d→r_s1` (56b jednokroková sčítačka S1). Schválená oprava "přidat pipeline stupeň" implementována: S1 rozdělena na 28+28b dvoufázově stejným vzorem, jaký už používá S2 (80b) — nižší půlka + registrovaný přenos ve "stage 1" (`acc_d`), vyšší půlka + dokončení `r_s1` o takt později ve "stage 1b" (`acc_d2`/`close_d2`, stejné signály jako S2, takže `r_s1` je hotové ve STEJNÉM taktu jako `r_s2`/`res_tgl` — žádná změna kontraktu pro STM32 konzumenta). **A/B ověřeno kontrolovanou syntézou** (dočasný revert jen téhle změny, re-synthesis, obnova): bez pipeline fixu reprodukováno přesně hlášené Fmax 96,447/TNS −1,250/11 endpointů; s fixem **`u_wra` (win_recip) zmizelo ze VŠECH 25 nejhorších setup cest** — vlastní cíl opravy je prokazatelně splněný. 🔴 **Ale celkový `clk_p0_100m` timing closure NENÍ dosažen**: synteza s fixem hlásí HORŠÍ agregát (Fmax 94,020 MHz, TNS −13,524 ns, 56 endpointů) kvůli **samostatné, PŘEDEM EXISTUJÍCÍ** vadě v `spi_slave_phy.v` — `rx_shadow` (1024b shift registr) má enable odvozený z `bit_in != 11'd1024` (11bitové srovnání), které fanoutuje do 1024 CE/D vstupů; A/B test potvrdil, že tahle vada (slack už −0,002 až −0,246 ns) existovala I BEZ mého zásahu, jen umístění/routing po přidání pipeline registrů S1 zhoršilo její marži. ✅ **DORUČENO TÝŽ DEN po schválení uživatelem („Oprav kód FPGA"):** obě široká srovnání v `spi_slave_phy.v` nahrazena registrovanými příznaky spočtenými takt předem — `rx_done` místo `bit_in != 1024` (enable shiftu `rx_shadow`) a `rx_armed` místo `bit_in == 0` (load `tx_shadow` + nulování `rx_shadow`, dohromady 2048 FF). Ekvivalence rozebrána ručně (bit_in se mění jen v shift bloku a v `cs_rise`, příznaky přesně tam; `cs_rise` je textově později, takže při souběhu vyhraje reset stejně jako u `bit_in`). **Měřeno po každém kroku:** jen `rx_done` → nejhorší slack −0,636 → −0,085 ns, ale úzké hrdlo se přesunulo na `bit_in_0 → tx_shadow_*/CE` (387 endpointů); s `rx_armed` → **0 setup / 0 hold porušení, `clk_p0_100m` Fmax 114,508 MHz (rezerva 14,5 %), nejhorší slack +1,267 ns**, `clk_ref_10m` 53,22 MHz. Zdroje: registry 5333/6693 (80 %), logika 4785/8640 (56 %). ⬜ **neověřeno na HW** (bez simulátoru; ověření = SPI link + `fpgaraw` po flashi bitstreamu a power-cyklu). | L-0111 |
| 2026-10-02 | GPS 1PPS → FPGA (Fáze B, prerekvizita) — 🔴 OPRAVA VLASTNÍHO CHYBNÉHO ZÁVĚRU | Plán Fáze A/B měl otevřenou otázku „ověřit `GPS_1PPS` pin na nové desce před psaním RTL". **První průchod (chybný):** hledal jsem net s „PPS" v názvu, nenašel nic, a z toho usoudil, že 1PPS na desku vůbec nevede — **špatně**. Uživatel opravil: „výstup časových značek z GPS je na `GPS_CLK_Buff`". Netlist to potvrzuje: GPS modul (J3 pin2, `GPS_CLK_Out`) → `U7` (`74LVC1G17`, Schmitt buffer) → `GPS_CLK_Buff` → `R50` (33R sériový) → **`U6` (FPGA) pin 11, `Net-(U6-PIN33_IOB23A_RGB_DE)`** — tedy přímo na **FPGA PIN33**. A `src/pins.cst:53` to má **už dnes zapsané a zdůvodněné**: `// IO_LOC "gps_1pps" 33; // PIN33_IOB23A, carry chain C — čeká na time_error_ps (v3)` — přesně shoduje s plánem Fáze B. 🔑 **Chyba metody:** net-name grep bez cross-referencování `pins.cst` (ten odpověď už měl) a bez toho, že bych si uvědomil, že „CLK" v názvu nemusí znamenat hodinový signál — `GPS_CLK_Out`/`GPS_CLK_Buff` je historické pojmenování pro buffer timepulse výstupu GPS modulu, ne pro referenční hodiny. **Závěr: GPS 1PPS JE fyzicky zapojen do FPGA (PIN33), hardware není blokující — Fáze B lze rozpracovat, jakmile dojde na ni řada.** | žádná (oprava vlastního závěru, ne nález v kódu) |
| 2026-10-02 | **kritický audit dnešních změn (modul 26)** — 🔴 OPRAVA PŘEDCHOZÍCH ŘÁDKŮ | F3 bez zásahu do kódu, 17 nálezů (3×S1, 4×S2, 8×S3, 2×S4) → [audit/2026-10-02_fpga-tdc-napeti-dac.md](audit/2026-10-02_fpga-tdc-napeti-dac.md). 🔴 **Dva řádky výše („FPGA `win_recip` S1 timing (Fáze A, carry-chain TDC)" a „kalibrace napětí") popisují carry-chain TDC jako hotový — NENÍ:** syntetizovaný netlist `carry_tdc` neobsahuje jedinou ALU buňku (3 DFF + DFFE + DFFR + LUT2 + 2×LUT3 + INV), `fine` je trvale 1 a událost se spouští na **sestupné** hraně (F-0201, F-0202); 15 tapů by navíc periodu 10 ns pokrýt nemohlo (F-0203). Měření kmitočtu je přesto správné (hrubé 10 ns, číselně = HEAD). Opravy časování `win_recip`/`spi_slave_phy` platí (rozbor + 0 porušení, 114,5 MHz). Dál: web/SCPI hlásí +3V3 jako 12 V (F-0209), starý CALIB blob může opravu a6db669 zrušit (F-0210), AIN3 nad VDD převodníku (F-0211, HW), projekt se od **2026-09-28** překládá jako **STM32H747** (F-0214 — funkčně ekvivalentní, liší se jen krypto/IRQ80). 🔑 **Chyba metody:** TDC jsem prohlásil za funkční podle zdrojáku a timing reportu, nikdy podle netlistu — timing report přitom nic „neměřil", protože řetěz neexistoval. | nové lekce až po opravách |
| 2026-10-03 | GPS TIMEPULSE / UBX konfigurace (F3 + F5 F-0218) | Spouštěč: dotaz „proč nejde 1PPS z GPS". **F-0218 [S1]** `gps.c` posílal TP5 se 100 kHz s fixem, tedy hodnotu pro HW PLL desky 2.0. Deska 2.1 vede TIMEPULSE přes `GPS_CLK_Buff` na FPGA PIN33 jako 1PPS. Opraveno `3cbbdb9` (1 Hz s fixem, 10 Hz bez fixu podle zadání), texty UI srovnány; dokumentace `docs:` (CLAUDE.md, HW_OVERENI_PRUCHOD.md, ../STATUS.md). Audit UBX cesty: F-0219 (TP5 jednou, bez ACK, jen RAM modulu), F-0220 (10 Hz na pinu 1PPS = požadavek na validaci periody ve Fázi B), F-0221 (komentář o `huart->Lock` neplatí pro HAL 1.11.6: TX/RX bez `__HAL_LOCK`), F-0222 (37 ms blokující TX v UiTasku), F-0223 (UBX-ACK zahodí následující NMEA větu), F-0224 (dokumentace). Build CM7 0 varování, `audit.py` 92/0/2, `.text` 631032 → 631024 B, nové řetězce v `.elf`, rámec v disassembly. ⬜ **neověřeno na HW.** | L-0113 |
| 2026-10-03 | F5 GPS (skupina A + F-0219) | Na pokyn uživatele „oprav skupinu A, F-0219 periodicky 1x/min". `01c7e25` **F-0223**: `gps_feed_char` začne řádek znovu na `$`, takže UBX-ACK už nezničí následující NMEA větu; useknutý začátek se počítá (`RSY:` v `gpsraw`). `12ec7ac` **F-0219**: `gps_tick()` z defaultTasku posílá TP5 znovu 1×/min. Spolu s tím **F-0222** (`ubx_send` přes `HAL_UART_Transmit_IT` se statickým bufferem, start v kritické sekci, čekání `vTaskDelay` ≤200 ms, počítadla `UBX:n/m`) a **F-0221** (komentář o `huart->Lock` neplatí pro HAL 1.11.6). `docs:` **F-0224** hlavička `gps.h`. 🔑 F-0222 se opravil mimo triáž (byl C), protože bez něj by periodické TP5 dělalo 42ms spin v hlídaném defaultTasku. ⚠️ HYPOTÉZA: opakované TP5 nesmí rušit 1PPS, ověřit osciloskopem. Build CM7 0 varování, `audit.py` 92/0/2, `.text` 631024 → 631600 B. ⬜ **neověřeno na HW.** | L-0114, L-0115 |
| 2026-10-03 | přezkum vlastních oprav GPS (`3cbbdb9`, `01c7e25`, `12ec7ac`) | Bez jména modulu, žádný `nezačato` → přezkum posledních oprav (precedent F-0155/F-0199). **F-0225 [S3]**: F-0218 převzala střídu 50 % ze staré 100kHz konfigurace, 1PPS měl pulz 500 ms. Uživatel upřesnil „typická střída 1PPS" → opraveno `b8019dd` (`isLength`, s fixem 100 ms, bez fixu 50 ms, `_Static_assert` pulz < perioda); 🔁 L-0113. **F-0226 [S4]** zastaralý komentář „Blokující TX" (`gps.h:93`, třída L-0105), **F-0227 [S4]** `gps glonass` hlásí úspěch bezpodmínečně (L-0028) — otevřené, skupina A. IT TX vedle IT RX prověřen proti HAL 1.11.6 (chyba příjmu TX nepřeruší), buffer, kritická sekce, čekání a resync `$` v pořádku. Build CM7 0 varování, `audit.py` 92/0/2, `.text` 631600 → 631616 B, rámec ověřen v disassembly. ⬜ **neověřeno na HW.** | 🔁 L-0113 |
| 2026-10-03 | F5 GPS (F-0226, F-0227) | Na pokyn uživatele. `7219e0a` **F-0227**: `gps_config_gnss()` vrací `bool`, `gps glonass` vypíše `NEODESLANO`, když se rámec nespustil (🔁 L-0028). Commitnut jen vlastní hunk `freertos_task_uart.c` (pracovní kopie má cizí necommitnuté změny). `docs:` **F-0226**: komentář `gps.h:93` „Blokující TX" → TX v přerušení (🔁 L-0105). Build 0 varování, `audit.py` 92/0/2, `.text` 631616 → 631720 B (docs beze změny obrazu), rámec `UartTask_run` 476 B. Z GPS auditu otevřený jen F-0220. ⬜ **neověřeno na HW.** | 🔁 L-0028, L-0105 |
| 2026-10-03 | FPGA carry-chain TDC (varianta b, F-0201..F-0208) | `f968517` FPGA + STM commit. Detail viz hlavička a audit. ⬜ neověřeno na křemíku. | L-0116..L-0119 |
| 2026-10-03 | FPGA SPI STM→FPGA (PHY rx_shadow, vadný pin 54 Tang Nano, úklid voleb) | `5a00b7f`, `deeda88` + diag FW 0x0402–0x0407. ⬜ CAL report neověřen na HW. | L-0120..L-0123 |
| 2026-10-03 | TDC: OVF_LIM (L-0124) + řetěz 2× delší, STRIDE 2 (L-0125) | `7ada866`, `6e4fcd7`. Na desce pokrytí OK, přesnost horší (σ ~1,9 ns) — otevřené. | L-0124, L-0125 |
| 2026-10-10 | FPGA „někdy se nahraje špatně" — rozbor (#282) + systémová úprava SAMOKONTROLA (#283, FW 0x041F) | Na pokyn uživatele („proveď" po návrhu vrstev A–E). **A** identita bitstreamu v rámci (čas + git, `build.tcl` → `src/build_id.vh`), **B** brána `Frequency_Counter_FPGA_Module/tools/fpga_release.py` (vydání do `ab_test/` + `MANIFEST.md` jen při PASS), **C** STM: kontrola délky okna proti hradlu, kontrolní rozdíl počítání, hlídač hodin → zamítnuté okno se nezobrazí/nezapočte; oprava prosakování zamítnutého okna dalším rámcem se stejnou SEQUENCE, **D** RTL: hlídač 100 MHz + rekalibrace, kontrolní počítání hran (10 b), LFSR bez zamrznutí, uzavření okna z registru (`close` mimo cestu `rise_q → count/cy_q`), MCP `x0/xq → xm`, **E** `tools/fpga_load_test.py` (N× nahrání + měření z webu). Zamítnuto: snímek regrese (CLS 83 %), 26b kontrolní čítač (řetěz LUT, −4 ns). P&R TNS 0, Fmax 100,18 MHz s nejistotou 0,9 ns, rezerva +0,018 ns, CLS 80 % (+3 p. b.); CM7 0 varování, `.text` +2 kB, `audit.py` 92/0/2. Vlastní chyba zachycená při revizi: zachycení `snap` v close+1 by ztratilo přenos count_lo→count_hi (−256 hran v ~1/256 oken) → close+2. ⬜ **neověřeno na desce.** | L-0143..L-0146 |
| 2026-10-10 | Si5356 125 MHz + okno GENERATOR + FPGA na 125 MHz (FW 0x0421, #286/#287) | Na pokyn uživatele. CM7: REGMAP z CBPro, `si5356_gen_*`, okno 52, UART `gen`, `fpga_freq` čte kmitočet hodin z abs 99. FPGA: časování na 8 ns (3 z 8 sestavení bez porušení), jednotka 0,48828125 ps, hlídač 800. Sim PASS (vše): gatediv, regracc, regrfull, link, txequiv, refguard, coarse, decequiv288, phase, tdc, tdcinl268, tdcinl_dual, regre2e, topchan, topregr, topselfchk. `audit.py` 92/0/2, build 0 varování. ⬜ **neověřeno na desce** — nahrání bitstreamu blokuje obsazený USB kabel FPGA. | L-0148, L-0149 |
| 2026-10-11 | Měření stability + hodiny FPGA zpět na 100 MHz (FW 0x0423, #292) | Na pokyn uživatele (vrátit referenci na 100 MHz, bez pozůstatků). UART analýza na 125 MHz: chyba délky okna T/2 a T podle fáze hrany, ADEV(0,25 s) 1,4·10⁻⁸, regrese 0 %. Bisect (RTL beze změny, jen hodiny): na 100 MHz regrese 99 %, A−B odlehlých 3 % (bylo 19 %). Si5356 MS A 22, `top.v` `CLK_MHZ` 100, `timing.sdc` 10 ns, emulátor, UI, UART, dokumentace. Nový deník `docs/MERENI_A_KALIBRACE.md`. Po power-cyklu změřeno: výsledek (regrese) ADEV(0,25 s) 1,1·10⁻¹⁰, dvoubodový odhad σ 1,77 ppb (dokumentace čekala ~0,5) — dřívější „společná nestabilita 2·10⁻⁹" byla artefakt řady z `/api/fpga` (odvoláno, viz deník). Neuloženo do gitu. | L-0152, L-0154 |
| 2026-11-14 | Bitstream FPGA v3 (FW 0x050A: casovani, kapacity, presnost, jitter) + princip rizeni OCXO (smycka GPSDO, holdover, nejistota reference) | Audit na pokyn uzivatele, kod se nemenil. Nalezy F-0285..F-0293 v `docs/audit/2026-11-14_fpga-bitstream-a-rizeni-ocxo.md`, STATUS #381. **Triaz 2026-11-14 (poradi schvaleno): F-0291 `7405947` a F-0290 `098bdf8` opraveny (v0.45.15, host test + 16 mutaci, ⬜ neovereno na HW), F-0285 brana `64bb7d9` (⬜ strop predelicky nezmeren), F-0286 vychozi mereni 0 bublin za 36 h (RTL beze zmeny, ⬜ test v teple), F-0292 `5ca59de` (jen model nejistoty holdoveru; navrh zmenit povel data vyvratila). Deska: v0.45.17 (`1e1fad2`), SELFTEST 16/16, power-cyklus OK (2026-11-14). Zbyva F-0287..F-0289. F-0293 zmereno 2026-11-16 (K lokalne 3,85e-11 misto 3,4e-11, DNL pod rozlisenim 0,44 LSB) a vychozi K opraveno `5dbc057` (v0.45.21, ✅ overeno na HW 2026-11-16 po power-cyklu: `gpsdo` K 3.85e-11, `gpsdo test` PASS).** | L-0276 .. L-0280, L-0289 |
| 2026-12-14 | Systémový průřez celým SW (v0.45.53, F-0335..F-0338) | F3 bez modulu, průřezové třídy přes CM7 + hranici CM4: nekonečná čekání, 64bit globály, priority IRQ, neohraničené smyčky, DMA × cache, blokující boot, konzistence bank, dokumentace. Měřeno na desce přes UART/LAN (bez sondy). Verdikt **funkční**, 2× S3 (F-0335 zotavený stall bez stopy, 5× za 33 min; F-0336 sken datalogu bez stropu před IWDG), 2× S4 (F-0337 dvě verze v `*IDN?`; F-0338 dokumentace na 6 místech). `audit.py` 103/0/2. Kód neměněn. | zatím žádná (F5 nebyla) |
