# Prezkum oprav 2026-11-21 a opravy skupiny A (2026-11-22)

Zadani uzivatele: "Udelej audit kodu, optimalizaci a aktualizaci komentaru". Bezi 72h test GPSDO (do 2026-11-22 ~13:00), proto
**bez flashe a bez zasahu do desky**; vse nize je jen v kodu, ⬜ **neovereno na HW**.

Rozsah:
1. **Audit** = prezkum vlastnich oprav z 2026-11-21 (`0b29e9a` F-0310/F-0312, `1e2ddba` F-0309, `5a3f172` F-0315), cteni diffu radek po radku
   + okoli (okno PRISTUP, syscfg, IPC, SPA, 5025). Nalezy F-0330..F-0333.
2. **Opravy** (zadani "optimalizace") = skupina A obou vcerejsich zapisu: F-0305, F-0306, F-0307 (`2026-11-21_celkovy-audit.md`),
   F-0316, F-0322, F-0323, F-0324 (`2026-11-21_bezpecnostni-audit.md`) + nalezy F-0330..F-0332 z bodu 1.
3. **Komentare** = F-0333 (samostatny `docs:` commit).

Skupina B (politika: poloha v JSON, prepis historie, per-IP zamek, limity spojeni, GNSS spoofing, prepinac 5025) a C se nemenily.

## Nalezy prezkumu (F-0330..F-0333)

Verdikt oprav z 2026-11-21: **funkcni**, 4 nalezy S4, zadny S1-S3. Abeceda hesla ma presne 32 znaku (`AB[w & 31u]` nikdy necte NUL),
`check_auth` porovnava celych 40 B obou vynulovanych poli, `b64_decode` necha misto na NUL (`out_cap - 1`), zamek pocita jen pozadavky
s hlavickou `Authorization` a porovnani casu je odolne pretoceni (`(int32_t)(now - until)`), `web_ctrl_en` 2 se pres `jbool` (`v ? true`)
a `scpi_tcp.c` (`snap.web_ctrl_en` != 0) chova jako "povoleno", HSI48 pro RNG uz zapina `main.c:654`.

### F-0330 [S4] Tlacitko BEZ HESLA pri zakazanem ovladani vypada jako aktivni cervena akce, ale nic nedela
- **Misto:** `CM7/app/app_gpsdo.c` `acc_upd_values` (varianta `UI_BUTTON_STOP` vzdy, kdyz `web_ctrl_en != 2`), obsluha doteku `ACC_NOPASS_RECT` (`if (g_web_ctrl_en)`).
- **Dopad:** uzivatel stiskne, nic se nestane, bez vysvetleni. **Oprava:** pri `web_ctrl_en == 0` neutralni `UI_BUTTON_NORMAL`. **Stav:** opraveno 2026-11-22.

### F-0331 [S4] "(zatim zadne)" v okne PRISTUP oriznute o 1-2 px
- **Misto:** `acc_upd_values`, `dtext_tall(230, 250, 190, ...)` s `mono_25` (advance 15 px, `ui_font_mono_25.c`): 13 znaku = 195 px > 190 px (clip boxu).
- **Oprava:** box 196 px (konci na x = 426, tlacitko zacina na 430). **Stav:** opraveno 2026-11-22.

### F-0332 [S4] Po chybe seedu HW RNG se jadro nerestartuje; heslo pak potichu ze zalozniho xorshiftu
- **Misto:** `CM7/Core/Src/freertos.c` `sys_rng_u32` (pri `SEIS` jen `RNG->SR = 0`).
- **Popis:** referencni manualy rodiny pozaduji po chybe seedu restart jadra (RNGEN 0 -> 1), pripadne zahozeni prvnich 12 slov (podle revize RNG).
  Bez toho muze `SECS` zustat, `DRDY` neprijde, funkce po 200 000 pokusech vrati 0 a `web_gen_password` pouzije xorshift32 - bez hlaseni.
- **Oprava:** pri `SEIS` restart RNGEN + zahozeni 12 slov. **Zbyva (C):** zalozni cesta je dal tichá (zadne hlaseni slabeho hesla); chybovou
  vetev nejde na desce vyvolat. **Stav:** opraveno 2026-11-22 (castecne, viz Zbyva).

### F-0333 [S4] Zastarale komentare po F-0309/F-0315
- **Misto:** `freertos_shared.h:295`, `app_gpsdo.c:92`, `ipc_shared.h:325`, `syscfg.c:121`, `scpi_tcp.c:13` ("1 = povoleno", hodnota 2 chybi);
  `app_gpsdo.c` hlavicka `web_gen_password` ("NENI kryptograficky", "TRNG nezapnuta", "zkraceno na 8"); `httpd_min.c` hlavicka souboru (bez BEZ HESLA,
  zamku a X-GPSDO) a komentar nad `check_auth` ("zadny specialni pripad" - dnes je explicitni kontrola); `freertos.c:264` komentar
  "IPC_VERSION obrazu CM4" za `g_web_pass` (patri k `g_cm4_ipc_ver`).
- **Stav:** opraveno 2026-11-22 (`docs:`).

## Provedene opravy skupiny A

| nalez | zmena | overeni bez HW |
|---|---|---|
| F-0305 | `fpga_freq.c`: zadost o kalibraci TDC vyprsi po 15 s (`TDC_REQ_TTL_MS`, rc -1, kontrola i pred `g_init_ok`); okno AUTOKALIBRACE hlasi "bez odezvy FPGA" | preklad |
| F-0306 | `app_gpsdo.c` `wz_start`: PRUVODCE uz pri START nemaze zpozdeni B-A ani nulu A-B. **Jinak nez navrh:** misto ulozit/vratit se nemaze vubec - uspech kroku 1 se meri poctem BEZICI statistiky (`ei.sk_n`; kazda zadost SKEW ji restartuje, `fpga_freq_ev_pair` `s3e_gen[2]++`), ulozena hodnota drzi starou kalibraci az do prvnich 50 novych vzorku (od nich plati nova, stejne jako u `fpga pw cal`); nula A-B se do `s3e_pr.ab.nr` nepromita (odecitaji ji jen zobrazeni `fpga_freq_ti_offset`), takze mazat ji nebylo potreba | cteni toku `s3e_rec` / `fpga_freq_ev_pair` / `fpga_freq_ti_zero_eval` |
| F-0307 | `screenshot.c`: `emit` vraci 0 po 300 ms bez mista, `screenshot_emit_bmp` export prerusi (-2); UART hlasi `SCREENSHOT: chyba -2` | preklad |
| F-0316 | (a) `scpi_tcp.c` `line_is_http`: radek s metodou HTTP, `HTTP/1.` nebo `Host:` = `tcp_abort` driv, nez prijde telo; pocitadlo `conn.scpi.http_abort` v `/api/state`. (b) `httpd_min.c`: zapis pres `POST /api/scpi` jen s hlavickou `X-GPSDO` (SPA ji posila); bez ni se heslo ani nezkousi (cizi stranka nerozbehne zamek F-0310) | host test `line_is_http` 22 pripadu PASS (funkce vyjmuta ze zdroje); `httpd_min_selftest` +4 asserty; fuzz HTTP (viz nize); SPA `check.py --build` OK |
| F-0322 | `tools/audit.py`: `CM4/LWIP/App` + CM4 preklad `scpi.c`, `ipc_scpi.c`, `meas_math.c` | novy baseline viz nize |
| F-0323 | `scpi.c` `scpi_num_u(arg, &ok, max)` (zaokrouhleni, mimo rozsah -> `ok = 0`) u `SENS:FREQ:CHAN`, `*ESE`, `*SRE`, `STAT:OPER:ENAB`, `STAT:QUES:ENAB` | `scpi_selftest` +6 asserty (`CHAN -1`, `*ESE 300`, `*ESE -1`, `STAT:OPER:ENAB 1E30`); fuzz SCPI s UBSan BEZ zaplaty v kopii |
| F-0324 | SPA `hesc()` v `renderErrlog` (`&`, `<`, `>`) | SPA `check.py --build` OK |
| F-0330..F-0332 | viz vyse | preklad |

Zbytkove riziko F-0316 (skupina B): **DNS rebinding** - stranka na cizim jmenu presmerovanem na IP pristroje je pro prohlizec "same origin",
X-GPSDO tedy posle. V rezimu s heslem to nevadi (prohlizec heslo sam nepripoji), v rezimu BEZ HESLA ano. Obrana = kontrola hlavicky `Host`
(jen IP literal nebo `gpsdo.local`) - politika: zablokovala by pristup pres jine DNS jmeno v LAN. Dal plati: BEZ HESLA nepouzivat na siti s nedusymi klienty.

## Mechanicke kontroly
- `./scripts/build.sh Release BOTH`: 0 varovani; `.text` CM7 808 432 -> 808 952 B (+520), CM4 300 812 -> 302 116 B (+1 304). IPC_VERSION 31 beze zmeny.
- `python tools/spa/check.py --build`: vsechny kontroly OK, SPA_HTML 197 618 B + NUL = ELF 197 619 B.
- `python tools/audit.py` (GCC 14.3.1): **103 OK / 0 selhani / 2 soubory s varovanim** = NOVY BASELINE (bylo 97/0/2; +3 `CM4/LWIP/App`, +3 CM4 preklad
  `scpi.c`/`ipc_scpi.c`/`meas_math.c`). Varovani dal jen generovane `fmc.c` a `main.c`; sitovy kod CM4 vcetne `-fanalyzer` bez nalezu. Mrtvy kod: CM7 4
  (`fpga_crc_stats` navic proti 2026-11-21 - jen v `-fanalyzer` vypisu, neplati flash), CM4 1 (`iwdg2_config_ok`). Odkazy v komentarich 0.
- Fuzz (`tests/host/fuzz/run_fuzz.py`, zig cc + UBSan): HTTP 1 500 000 iteraci x 3 sekce (vcetne `X-GPSDO`), **0 padu**; SCPI 1 000 000 radku
  **bez saturacni zaplaty v kopii** (F-0323 opraven ve zdroji, puvodni UB tvar 0x), **0 padu**; negativni kontroly `http mut` a `scpi ctrl` **spadly**.
  Harness: `http_req_t` se nove vyjima z `httpd_min.h` (rucni kopie se rozesla pri pridani `xg` - preklad selhal, coz je spravne).
- Host test `line_is_http` (funkce vyjmuta primo z `scpi_tcp.c`, skript `scratchpad/t_line_http.py`, neni v repu): 9 HTTP + 13 SCPI radku, PASS.

## Commity
`b47d438` F-0305/F-0306/F-0307, `800b44d` F-0330/F-0331/F-0332, `d357e9b` F-0316/F-0324, `24fd2ce` F-0323, `7779432` (test:) F-0322 + fuzz,
`c245dde` (docs:) F-0333. Verze zustava v0.45.29 (pred flashi zvysit, viz AUDIT_STATUS).

## Plan overeni po skonceni testu (doplnek k planu z 2026-11-21)
1. Flash CM7 + CM4 po power-cyklu; `selftest` 16/16, `status` -> `SCPI(CM4)` a `HTTP(CM4)` selftest PASS.
2. F-0316: `printf 'POST / HTTP/1.1\r\nHost: x\r\n\r\n*IDN?\r\n' | nc <IP> 5025` -> spojeni zruseno bez odpovedi, `/api/state` `conn.scpi.http_abort` + 1;
   `curl -X POST http://<IP>/api/scpi -d "SENS:FREQ:GATE 1"` (bez X-GPSDO) -> `-203`; z webu (SPA) zapis funguje.
3. F-0323: `SENS:FREQ:CHAN -1` -> chyba, kanal beze zmeny.
4. F-0305: AUTOKALIBRACE bez FPGA -> po 15 s "bez odezvy FPGA" a po pripojeni FPGA se kalibrace sama NEspusti.
5. F-0306: PRUVODCE krok 1/2 START a hned ZPET -> v okne UDALOSTI zustava drivejsi zpozdeni / nula.
6. F-0307: `screenshot` s terminalem, ktery necte -> `SCREENSHOT: chyba -2` do ~0,5 s.
7. F-0330/F-0331: okno PRISTUP pri ZAKAZANO - tlacitko neutralni; "(zatim zadne)" cele.

## Vysledek overeni na HW (2026-11-22 odpoledne, v0.45.30 `bd4963b`, po power-cyklu)
- Bod 1 ✅ `Reset: power-on`, `SELFTEST: 16/16 PASS`, SCPI(CM4) a HTTP(CM4) selftest PASS, IPC v32.
- Bod 2 ✅ 5025 `POST / HTTP/1.1 ... *IDN?` -> spojeni zruseno (RST) bez odpovedi, `conn.scpi.http_abort` 0 -> 1; normalni spojeni
  `*IDN?` dal odpovida. `POST /api/scpi` bez `X-GPSDO`: `SENS:FREQ:GATE?` -> `0.250000`, `SENS:FREQ:GATE 1` -> `-203,"Command protected"`.
- Bod 3 ✅ `SENS:FREQ:CHAN -1`, `*ESE 300`, `STAT:OPER:ENAB 1E30` -> `-224,"Illegal parameter value"`, `CHAN?` 0 a `*ESE?` 0 beze zmeny.
- Body 4, 5, 6 ⬜ (F-0305 vyzaduje odpojenou FPGA, F-0306 dotyk v PRUVODCI, F-0307 hosta, ktery necte - riziko zaseknute konzole CDC).
- Bod 7 ⬜ castecne: okno PRISTUP ve stavu "povoleno s heslem" vykresleno spravne (`view 42` + snimek pres UART); stav ZAKAZANO a "(zatim zadne)"
  nebyly navozeny (nastaveni pristupu uzivatele se nemenilo).

### F-0334 [S4] Tlacitko NOVE HESLO prekryva napovedu v okne PRISTUP
- **Misto:** `CM7/app/app_gpsdo.c:7840` `ACC_NEWPASS_RECT = {430, 300, 300, 64}` proti textum `app_gpsdo.c:8318-8323` (baseline 326 a 352,
  `ui_font_sans_16`, zacatek x = 40; "Cteni je vzdy povolene; tenhle prepinac ridi jen ZAPIS" sahá za x = 430).
- **Dukaz:** snimek obrazovky po power-cyklu 2026-11-22 - konec 2. a 3. radku napovedy je pod tlacitkem.
- **Puvod:** oba prvky od `c802108` (2026-08-24); NEJDE o regresi F-0315 (ta pridala `ACC_NOPASS_RECT` na y 212, NOVE HESLO uz na 300 bylo).
- **Oprava (navrh):** zalomit napovedu do sloupce x 40..420 (4 kratsi radky) nebo ji presunout pod karty. **Stav:** opraveno
  2026-11-25 v0.45.31 (necommitnuto) podle navrhu: 4 radky po <= 36 znacich, baseline 300/322/344/366, x 40..~370. Overeno
  snimkem pres UART (`view 42` + `tools/screenshot_uart.py`) po flashi. Tymz snimkem nalezen a opraven i box jmena uzivatele
  (`dtext_tall` 380 px do x 610 mazal spodni okraj tlacitka POVOLIT v x 430-610; mono_22 ma ascent 22, komentar pocital s mono_20)
  -> 196 px jako heslo (F-0331). ⬜ po power-cyklu.
