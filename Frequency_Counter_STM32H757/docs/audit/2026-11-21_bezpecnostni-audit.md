# Bezpecnostni audit site, IPC a vzdaleneho pristupu - 2. cast (2026-11-21)

- **Commit:** 5a3f172 (strom v0.45.29 + opravy F-0309/F-0310/F-0312/F-0315; na desce bezi 0.45.28)
- **Jadro / domena:** CM4 (ETH, lwIP, HTTP, SCPI 5025, mDNS, webhook) + CM7 (IPC sluzby, SCPI jadro), sdilena SRAM4
- **Projite sekce:** HTTP server (`httpd_min.c` C-cast 1-1000 a 4780-5329, SPA: prihlaseni, errlog), `scpi_tcp.c` cely, `lwip_app.c` cely
  (mDNS, webhook), `alarm_push.h`, `lwipopts.h`, CM7 `ipc.c` 424-950 (datalog/errlog/raw/cmd ring), `ipc_scpi.c`, `scpi.c` (parsery),
  `hist_pyr.h` (`hp_query`), `gpsdo.h` + `core_step` (duveryhodnost GNSS), repo (tajemstvi, poloha v datech), `tools/audit.py` (pokryti).
- **Neprojite (a proc):** lwIP jadro a `ethernetif.c` (vendor, verze 2.2.1, jen konfigurace); USB CDC konzole a UART prikazy (fyzicky pristup =
  plna kontrola, model hrozby); FatFs/SD; ochrana cteni flash (RDP), option bytes a bootloader (**nelze bez zasahu do desky**, viz F-0329).
- **Bez zasahu do desky:** zadny sitovy provoz na pristroj, zadny COM10, zadny flash ani sonda; 72h test bezi dal. Vse je staticka analyza
  zdrojaku, preklad na hostu a fuzz parseru ve scratchpadu.

Severity v tomto auditu: **S2** = zneuzitelne bez hesla s dopadem na data/soukromi; **S3** = podminene nebo omezeny dopad; **S4** = hardening,
latentni vada, informace.

## Souhrn
Verdikt: **podminene** (laboratorni/izolovana sit prijatelna; sit s nedusymi klienty ne). Memory safety sitoveho kodu je dobra: `-fanalyzer` nad
sitovym kodem CM4 bez nalezu a 1,5 mil. fuzz vstupu HTTP parseru + 3 mil. radku SCPI bez padu (viz Dukazy). Hlavni rizika jsou jine:
(1) zapis lze vyvolat **cizi webovou strankou** (CSRF / cross-protocol na 5025), (2) **presna poloha** je verejna (zarizeni i repozitar),
(3) **dostupnost** web/SCPI jde zablokovat jednim hostem. Frekvencni vystup (DAC/OCXO/smycka GPSDO) pres sit **nelze ovlivnit** (viz "V poradku").

---

### F-0316 [S2] Zapis pres cizi webovou stranku: POST /api/scpi bez overeni puvodu a TCP 5025 snese HTTP

- **Misto:** `CM4/LWIP/App/httpd_min.c:157-227` (parser cte jen Content-Length, If-None-Match, Authorization), `:5019-5062` (dispatch POST),
  `:3180-3183` (SPA posila `Content-Type: text/plain`); `CM4/LWIP/App/scpi_tcp.c:93` (`set_cfg` jen podle `web_ctrl_en`), `:139-166` (radkovy parser).
- **Popis:** (a) HTTP: server nekontroluje `Origin`, `Host` ani vlastni hlavicku; `text/plain` je CORS-"safelisted", takze cizi stranka v prohlizeci
  uvnitr LAN muze `fetch('http://<IP>/api/scpi',{method:'POST',mode:'no-cors',body:'ABOR'})` bez preflight. S heslem (rezim 1) to nejde, protoze SPA
  posila `Authorization` z `sessionStorage` rucne a prohlizec zadne udaje sam nepripoji (server neposila 401 ani `WWW-Authenticate`: 0 vyskytu); **s volbou BEZ HESLA (F-0315,
  `web_ctrl_en` = 2) je to otevrene vzdy**. (b) 5025: HTTP pozadavek na `http://<IP>:5025/` pokryje hlavicky chybami (kazdy radek = SCPI chyba) a **telo
  provede jako prikaz** (`fetch` s telem `ABOR\n`). Port 5025 neni v seznamu zakazanych portu prohlizecu (HYPOTEZA, overit). Plati i v rezimu s heslem,
  protoze 5025 heslo nema (F-0308).
- **Dukaz:** kod vyse; v `httpd_parse_request` neexistuje vetev pro `Origin`/`Host`/`Content-Type`; `scpi_tcp.c:143-150` zpracuje kazdy radek stejne.
- **Dopad:** stranka treti strany (reklama, odkaz) v prohlizeci uzivatele muze menit hradlo/kanal/RUN, **smazat statistiku** (`CALC:AVER:CLE` ->
  `g_stats_reset_req`, `CM7/Core/Src/ipc.c:778-779` = Allan/trend z mnoha dni) a prepsat Math/Limity (zkresli zobrazeny vysledek). Frekvencni vystup ne.
- **Reprodukce:** HYPOTEZA - overit PO testu: `curl -X POST http://<IP>/api/scpi -H "Origin: http://x.invalid" -H "Content-Type: text/plain" -d "*IDN?"`
  (cteni, bezpecne) -> odpoved = Origin se nekontroluje; `printf 'POST / HTTP/1.1\r\nHost: x\r\n\r\n*IDN?\r\n' | nc <IP> 5025` -> odpoved na `*IDN?`.
- **Navrh opravy:** 5025: u prvniho radku spojeni zacinajiciho `GET `/`POST `/`PUT `/`HEAD `/`OPTIONS ` nebo obsahujiciho `HTTP/1.` okamzite `tcp_abort`
  (ochrana protokolu). HTTP: u POST vyzadovat vlastni hlavicku (napr. `X-GPSDO: 1`, SPA ji pridava; ne-"safelisted" hlavicka vynuti preflight, na ktery
  server neodpovi) a odmitnout pozadavek, kdyz `Origin` je a nesedi s `Host`; `Host` pripustit jen IP literal nebo `gpsdo.local` (DNS rebinding).
- **Riziko opravy:** nizke (jen CM4, SPA +1 hlavicka, rozsirit `httpd_min_selftest`). Do opravy **nepouzivat BEZ HESLA** (F-0315).
- **Stav:** opraveno 2026-11-22 (`d357e9b`): 5025 `line_is_http` -> `tcp_abort`, zapis pres HTTP jen s hlavickou `X-GPSDO`. ✅ overeno na HW po power-cyklu (v0.45.30). Kontrola `Host` (DNS rebinding v rezimu BEZ HESLA): **Rozhodnuti uzivatele 2026-11-22: NECHAT (prijate riziko, domaci LAN povazovana za duveryhodnou) - neotvirat bez noveho zadani.**

### F-0317 [S2] Presna poloha anteny je verejna: v /api/state a v repozitari

- **Misto (zarizeni):** `httpd_min.c:563-570` (`lat`/`lon` na 7 desetin = ~1 cm, `alt_m`), stejne v SSE `:4997`; cteni je bez prihlaseni (`:5011-5018`, `:5091`).
- **Misto (repozitar):** sledovane soubory `docs/audit/data/2026-10-15_M3b_studeny.csv.raw.jsonl`, `..._M3c_teply.csv.raw.jsonl`,
  `2026-10-16_M4_studeny.csv.raw.jsonl` (465 / 357 / 449 radku se `"lat"`/`"lon"` na 7 desetin), `docs/AUDIT_STATUS.md:1417` (dvojice souradnic v textu),
  `CLAUDE.md:2393` (10znakovy lokator, ~40 m; **overit, zda je to skutecne QTH nebo priklad**). Vzdaleny repozitar je `github.com/ok2haz/Frequency_Counter_FPGA`
  (viditelnost se nezjistovala, aby neslo dotaz na vnejsi sluzbu). Data aktualniho 72h testu (`2026-11-17_dlouhy*`) polohu **neobsahuji** (0 shod).
- **Popis:** kdokoli v LAN dostane polohu stanice bez hesla; stejny obsah (`/api/state` zaznamenany loggerem) se dostal do verzovanych souboru.
- **Dopad:** soukromi (poloha domova/QTH s presnosti centimetru). Pokud je repozitar verejny, je poloha ve **verejne historii** i po smazani z HEAD.
- **Navrh opravy:** zarizeni: v odpovedi bez prihlaseni polohu zaokrouhlit (napr. 0,01 stupne ~ 1 km) nebo vynechat, plna jen po prihlaseni;
  repozitar: souradnice z HEAD vyradit (skript), `*.raw.jsonl` pridat do `docs/audit/data/.gitignore`, **rozhodnout o prepisu historie**
  (`git filter-repo` + force-push = ruseni SHA, jen se souhlasem uzivatele, pravidlo 9) a overit viditelnost repa.
- **Riziko opravy:** zarizeni nizke (SPA ukazuje polohu v GPS karte - zkontrolovat); historie vysoke (prepis SHA).
- **Stav:** poloha v `/api/state` i soubory v repozitari (bez prepisu historie): **Rozhodnuti uzivatele 2026-11-22: NECHAT (prijate riziko, domaci LAN povazovana za duveryhodnou) - neotvirat bez noveho zadani.**

### F-0318 [S3] Zamek hesla je globalni a /api/state prozradi vysledek cizich prihlaseni

- **Misto:** `httpd_min.c:317-344` (`check_auth_guarded`, jeden citac pro vsechny), `:701-711` (`auth_debug` ve verejnem JSON), `:3210-3216` (SPA z nej cte `match`, `decoded_len`).
- **Popis:** (1) 5 spatnych pokusu za minutu od libovolneho hosta drzi zapis zamceny i opravnenemu uzivateli (znama cena F-0310; tady vedena jako nalez).
  (2) `auth_debug.match` a `decoded_len` ukazuji vysledek POSLEDNIHO pokusu kohokoli: pozorovatel pozna okamzik prihlaseni vlastnika a pri `match=true`
  i delku `user:pass` - tedy udaj, ktery F-0060 odstranila (`expected_len`). Po F-0309 je delka pevna (16), proto dnes bez dopadu; princip se vratil.
- **Dopad:** (1) dostupnost zapisu na minuty, mereni ne; (2) informace o aktivite vlastnika.
- **Navrh opravy:** vlastni `POST /api/login` (204/401) misto cteni `auth_debug`, ten z verejneho JSON odstranit; zamek po zdrojove IP (tabulka 4 polozek)
  nebo prodleva misto zamku.
- **Riziko opravy:** nizke az stredni (zmena SPA + protokolu prihlaseni).
- **Stav:** **Rozhodnuti uzivatele 2026-11-22: NECHAT (prijate riziko, domaci LAN povazovana za duveryhodnou) - neotvirat bez noveho zadani.**

### F-0319 [S3] Vycerpani spojeni: jeden host zablokuje web i SCPI

- **Misto:** `httpd_min.c:53` (`HTTPD_MAX_CONN` 5), `:5208` (kazdy prijem obnovi `last_ms`), `:5279-5297` (15 s od POSLEDNI aktivity), `:5299-5316` (accept bez
  limitu na IP), `:5091-5094` (`/api/stream` bez prihlaseni a bez stropu); `scpi_tcp.c:33` (4 spojeni), `:137`, `:182` (idle 300 s); `lwipopts.h:80` (`MEMP_NUM_TCP_PCB` 10 = 5 + 4 + webhook).
- **Popis:** pet pomalych spojeni (1 bajt za 14 s) nebo pet `GET /api/stream` obsadi vsechny sloty; novy klient dostane RST (`s_http_rej`++). SCPI 5025: ctyri
  mlcici spojeni drzi slot az 5 minut od posledniho bajtu. Pri vycerpani PCB muze lwIP zabit aktivni spojeni (HYPOTEZA, `tcp_alloc` prioritni vyber).
- **Dopad:** nedostupnost webu a 5025 (mereni na CM7 ne - CM4 je oddelena a CM7 se kvuli ni neresetuje).
- **Navrh opravy:** absolutni lhuta na dokonceni hlavicek (napr. 5 s od accept, neprodluzovana prijmem), max 2 spojeni na zdrojovou IP, strop 2 SSE streamu,
  pri plnem poolu vyhodit nejstarsi nectouci SSE misto odmitnuti noveho.
- **Riziko opravy:** nizke az stredni (stavovy kod spojeni; selftest to nepokryje - overit na desce).
- **Stav:** **Rozhodnuti uzivatele 2026-11-22: NECHAT (prijate riziko, domaci LAN povazovana za duveryhodnou) - neotvirat bez noveho zadani.**

### F-0320 [S3] Verejne GET endpointy spousteji praci na CM7 bez omezeni tempa (HYPOTEZA)

- **Misto:** `httpd_min.c:5097-5180` (`/api/log`, `/api/errlog`, `/api/raw` bez prihlaseni); `CM7/Core/Src/ipc.c:493-494`, `CM7/Core/Inc/ipc_shared.h:406-407`
  (`IPC_LOG_SCAN_MAX` 20 000 zaznamu/pozadavek, `IPC_LOG_SCAN_BUDGET` 128 cteni (~5 ms) na tik defaultTasku).
- **Popis:** opakovane `GET /api/log?win=...` (mimo pokryti RAM pyramidy CM4) zere ~50 % casu defaultTasku po ~1,6 s na pozadavek; defaultTask nese `gpsdo_tick`
  (100 Hz), `datalog_tick` a watchdog. Parametry CM7 spravne omezuje (viz "V poradku"), jde jen o zatez.
- **Reprodukce:** HYPOTEZA - po testu: smycka `curl "http://<IP>/api/log?win=2592000&n=48"` a sledovat UART `stats` (CPU defaultTasku), `datalog` `write_errors`.
- **Navrh opravy:** nejmene 1 s mezi pozadavky na stejny kanal, nebo dlouhou historii za prihlaseni.
- **Stav:** otevreno (k overeni).

### F-0321 [S3] CM4 nema MPU ani ochranu zasobniku; kompromitace CM4 = kompromitace pristroje

- **Misto:** `CM4/Core/Src/*.c` (0 vyskytu "MPU"), `CM4/Release/Core/Src/subdir.mk` a `CM7/...` (0 vyskytu `-fstack-protector`); naproti tomu `CM7/Core/Src/main.c:106-192`
  (MPU s `DisableExec`).
- **Popis:** CM4 je sitove exponovana a (znalost platformy, ne z repa) ma pristup ke vsem periferiim a pameti (I2C1 = DAC OCXO, SPI2 = FPGA, QSPI, SRAM4); STM32H7 nema
  TrustZone. Pamet je na CM4 spustitelna a zasobnik bez straze, takze budouci chyba pametove bezpecnosti by znamenala spusteni kodu s plnym pristupem.
  Dnes: `-fanalyzer` bez nalezu a fuzz bez padu (F-0322 + Dukazy), tedy **latentni riziko**, ne zname zneuziti.
- **Navrh opravy:** (1) MPU na CM4: SRAM2/3/4 `XN`, ochranna oblast pod zasobnikem; (2) fuzz v `tests/host/fuzz` pustit po kazde zmene parseru (viz dole);
  (3) F-0322 (pokryti auditem).
- **Riziko opravy:** stredni (MPU na CM4 muze rozbit ETH DMA/boot handshake; nutna zkouska po power-cyklu).
- **Stav:** otevreno; odlozit (po testu a s HW zkouskou).

### F-0322 [S3] `tools/audit.py` nepokryva sitovy kod CM4 (zdanlive "97/0/2")

- **Misto:** `tools/audit.py:44-53` (`DIRS`: z CM4 jen `CM4/Core/Src`); mimo: `CM4/LWIP/App/httpd_min.c` (5 329 radku), `scpi_tcp.c`, `lwip_app.c` a CM4 preklad
  linkovanych `scpi.c`/`ipc_scpi.c`/`meas_math.c` (vetve `CORE_CM4`).
- **Popis:** baseline "97 OK / 0 selhani / 2 s varovanim" se tyka jen 97 souboru; nejdulezitejsi nechranena cast (sit) v nem neni.
- **Dukaz / napravne mereni:** jednorazove (GCC 14.3.1, `-fanalyzer -Wformat-overflow=2 -Warray-bounds=2 -Wstringop-overflow=4` + presna varovani) nad temi soubory:
  **0 nalezu** (httpd_min.c, scpi_tcp.c, lwip_app.c, ipc_scpi.c, meas_math.c); scpi.c 68x `-Wformat-truncation=` jen proto, ze prekladac nezna `out_sz` (snprintf je omezeny, ne vada).
  Pozitivni kontrola analyzatoru (`int*q=0;return *q;`) -> `-Wanalyzer-null-dereference` 1x.
- **Navrh opravy:** pridat do `DIRS` radek `CM4/LWIP/App` a CM4 preklad linkovanych souboru; baseline se zmeni (97 -> ~100), odsouhlasit.
- **Riziko opravy:** nizke (nastroj, ne firmware).
- **Stav:** opraveno 2026-11-22 (`7779432`): novy baseline 103 OK / 0 / 2.

### F-0323 [S4] Neosetrene pretypovani double -> uint8/16/32 z parametru SCPI prikazu (UB)

- **Misto:** `CM7/Core/Src/scpi.c:387` (`SENS:FREQ:CHAN`), `:480` (`*ESE`), `:486` (`*SRE`), `:959` (`STAT:OPER:ENAB`), `:965` (`STAT:QUES:ENAB`); `scpi_num` (`:290`) vrati libovolny double.
- **Popis:** `(uint32_t)scpi_num(arg,&ok)` a `(uint8_t)v`/`(uint16_t)v` jsou v C nedefinovane mimo rozsah (zaporna hodnota, `1e30`, `9999999999999`).
  Cortex-M (`vcvt`) saturuje, takze prakticky nespadne; dusledek je spatna validace: `SENS:FREQ:CHAN -1` ustoji jako kanal A, `*ESE 9999999999999` nastavi 255.
  Dosazitelne pres 5025 i HTTP (vcetne CM4 buildu).
- **Dukaz:** UBSan (`float-cast-overflow`) v hostovem buildu CM4 variant: panika na `scpi.c:387` a `:480` pri nahodnych radcich; 3 mil. radku bez dalsi chyby po saturaci techto 5 mist v KOPII.
- **Dopad:** nizky (neplatny vstup se prijme jako platny; UB pri jine optimalizaci prekladace).
- **Navrh opravy:** pred pretypovanim kontrola rozsahu a `-224 Illegal parameter value`; jeden pomocnik `scpi_num_u(arg,&ok,max)`.
- **Riziko opravy:** nizke (obe jadra, scpi.c sdileno; `scpi_selftest` rozsirit).
- **Stav:** opraveno 2026-11-22 (`24fd2ce`, `scpi_num_u`, selftest +6, fuzz bez zaplaty 0 padu). ⬜ neovereno na HW.

### F-0324 [S4] SPA vklada text ze serveru pres `innerHTML` bez escapovani (latentni XSS)

- **Misto:** `httpd_min.c:4623-4631` (`renderErrlog`: `'<span>'+r.x+'</span>'`).
- **Popis:** `r.x` je veta z `errlog_fmt_detail` (CM7). Dnes tvori vsechny zaznamy jen konstantni tagy (kazde volani `errlog_put` ma literal), takze neni zneuzitelne;
  kdyby nektery druh zaznamu nesl text z venku (radek SCPI, nazev), vznikl by ulozeny XSS s pristupem k `sessionStorage['gp']` (heslo).
- **Navrh opravy:** `textContent`/escape. **Riziko opravy:** nizke. **Stav:** opraveno 2026-11-22 (`d357e9b`, `hesc()`). ⬜ neovereno v prohlizeci.

### F-0325 [S4] GNSS: kvalita reseni se hlida, verohodnost ne (spoofing/jamming)

- **Misto:** `CM7/Core/Inc/gpsdo.h:51-55` (>= 5 druzic, HDOP <= 2,5), `CM7/Core/Src/freertos_task_fpga.c:505` (`GPSDO_Y_MAX`), `:558-560` (trvaly "odlehly" skok po 30 intervalech
  = `core_start_fll`, tedy nova reference se prijme).
- **Popis:** spoofer v dosahu anteny muze OCXO odtahnout pomalou rampou (projde outlier testem) nebo skokem (po 30 s se smycka znovu zachyti). Je to **jedina cesta,
  jak lze ovlivnit frekvencni vystup**. Ulozena poloha (self-survey, `g_survey_*`) se k posouzeni verohodnosti nepouziva.
- **Navrh opravy:** tri levne kontroly: (1) poloha vs. survey > ~100 m -> `GPSDO_WHY_GNSS` + alarm; (2) pozadovana zmena kodu DAC nad obalku stareni OCXO
  (napr. > N LSB/h po 6 h LOCK) -> HOLD + alarm; (3) po `bad_run > 30` neprevzit referenci automaticky, ale HOLD (napr. 10 min) + alarm.
- **Riziko opravy:** stredni (zmena chovani smycky, nutne zmerit na HW, politika = rozhodnuti uzivatele).
- **Stav:** **Rozhodnuti uzivatele 2026-11-22: NECHAT (domaci pouziti; proti vypadkum chrani F-0290 a HOLD) - neotvirat bez noveho zadani.**

### F-0326 [S4] mDNS: pevne jmeno `gpsdo.local` bez detekce konfliktu; MAC pousti veskery multicast

- **Misto:** `CM4/LWIP/App/lwip_app.c:69`, `:96-168` (responder), `:228-231` (`PassAllMulticast`).
- **Popis:** kdokoli v LAN muze odpovedet na `gpsdo.local` driv a podstrcit falesnou SPA; pri HTTP bez TLS (F-0311) pak uzivatel opise heslo utocnikovi. Responder sam je v poradku
  (meze, rate limit 250 ms, odpoved jen na multicast = bez reflexe). `PassAllMulticast` zvysuje zatez CM4 na rusne siti.
- **Navrh opravy:** dokumentovat (pouzivat IP, ne jmeno, na neduveryhodne siti); hashovy filtr jen 224.0.0.251. **Stav:** otevreno (nizka priorita).

### F-0327 [S4] Odpovedi bez hlavicek proti clickjackingu a MIME sniffingu

- **Misto:** `httpd_min.c:4855-4857`, `:4877-4890` (jen Content-Type/Length, ETag, Cache-Control); `:63` (`HTTPD_HDRBUF_MAX` 160), `:4841` (nejdelsi hlavicka 141 B).
- **Popis:** SPA lze vlozit do `<iframe>` na cizi strance a lakat na kliknuti (RUN/STOP, reset Allanu) pri povolenem ovladani. `X-Frame-Options: DENY` (~22 B) se do rezervy 19 B
  **nevejde** - `hdr_set` by hlavicku orizl (F-0058), je nutne zvetsit `HTTPD_HDRBUF_MAX`.
- **Navrh opravy:** pridat `X-Frame-Options: DENY` a `X-Content-Type-Options: nosniff` + zvetsit buffer a `_Static_assert` na delku. **Stav:** otevreno.

### F-0328 [S4] Webhook alarmu: HTTP bez TLS a bez podpisu (informativni)

- **Misto:** `lwip_app.c:305-515`, `CM7/Core/Inc/alarm_push.h:70-82`.
- **Popis:** telo `{"device":"gpsdo","event":...,"count":...,"uptime_s":...}` neobsahuje tajne udaje; kazda `2xx` odpoved se bere jako potvrzeni. Cil se nastavuje **jen
  prikazem UART** (ne pres sit), takze neni SSRF. **Stav:** prijato.

### F-0329 [S4] HYPOTEZA: ochrana cteni flash, SWD a bootloader nejsou overeny; heslo je v externi W25Q otevrene

- **Misto:** `CM7/Core/Src/syscfg.c:248-249` (heslo v CONFIG blobu W25Q, bez sifrovani), option bytes (RDP) nejsou v kodu.
- **Popis:** externi QSPI flash neni chranena RDP vubec; RDP 0 by umoznilo precist firmware pres SWD/DFU. Neni to sitove riziko (fyzicky pristup), ale F-0313 uz heslo v clear text vede.
- **Reprodukce:** HYPOTEZA - overit az po testu a po power-cyklu: `STM32_Programmer_CLI -c port=SWD mode=HOTPLUG -ob displ` (**pozor: sonda cil haltuje a zabije I2C4**, viz CLAUDE.md).
- **Stav:** otevreno (k overeni).

---

## Doplneni k F-0308 a F-0315
- **F-0308** (5025 bez prihlaseni) ma navic vektor z F-0316b (cizi stranka bez pristupu do site) a destruktivni dopad (`CALC:AVER:CLE` maze statistiku, zmena hradla resetuje pyramidu).
  Doporuceni se zesiluje: samostatny prepinac pro 5025 (vychozi VYP) **a** ochrana protokolu z F-0316.
- **F-0315** (volba BEZ HESLA) je vedome snizeni ochrany; do opravy F-0316 ji nepouzivat. Pri navratu na "s heslem" se heslo drzi (nevygeneruje se nove, pokud existuje).

## Co bylo zkontrolovano a je v poradku
- **Sit nedosahne na frekvencni vystup:** `ipc_service_rings` (`CM7/Core/Src/ipc.c:770-791`) prijima jen hradlo/kanal/RUN/DUAL/clear statistiky/Math/limity/datalog zap-vyp; `ipc_scpi_set_cfg`
  posila jen `IPC_CMD_CFG_SET` (`ipc_scpi.c:121-123`); `IPC_CMD_LOG` posila jen UART (`freertos_task_uart.c:2251`). DAC, smycka GPSDO, FPGA konfigurace, mazani flash nejsou pres sit dosazitelne.
- **CM7 neveri parametrum z CM4:** `req_count` omezen (`ipc.c:454-455`, `:570-571`, `:607-608`), `req_step` 0 -> 1 (`:456`) a zkracen podle poctu zaznamu (`:461-465`), index mimo log = konec (`:503`),
  kurzor raw za hlavou/jina epocha -> od nejstarsiho (`:613-617`). `hp_query` indexuje jen po kontrole `need + 1 <= cnt` (`hist_pyr.h`), pretekani 32 bitu se tam nedostane.
- **HTTP parser:** cesta se orizne (`:187`), `Authorization` omezeno na 63 B (`:220`), telo POST <= 96 B a `avail` se overuje pred `memcpy` (`:5020-5038`), RX buffer 2047 B -> 431 (`:5222`),
  `hdr_set` orezava (`:4844`), pozdni callbacky (`c->pcb != pcb`) uzavrene. Konstantni porovnani hesla a zamek (F-0310/F-0312) verifikovany cteni.
- **5025:** radek delsi nez 95 znaku se zahodi cely (`scpi_tcp.c:151-164`), odpoved v 200 B bufferu, idle timeout, odregistrace callbacku.
- **mDNS:** meze `mdns_match_name`, odpoved 39 B v bufferu 64 B, rate limit, jen multicast (`lwip_app.c:76-168`).
- **Heslo:** nikde v UART vypisu (grep `web_pass` jen `app_gpsdo.c`/`syscfg.c`/`ipc.c`/`freertos.c`), v prohlizeci jen `sessionStorage` (F-0082), HW RNG (F-0309), 5 chyb/60 s.
- **lwIP 2.2.1** (`init.h`), bez DNS/IPv6/SNMP/TFTP/socket API/HTTPD (`lwipopts.h`); zadny OTA ani sitovy zpusob nahrani kodu; v repu zadne klice/tokeny/hesla (grep).
- **Cesty bez zasahu na CM7 mereni:** CM7 se kvuli mrtve CM4 neresetuje (CLAUDE.md, IWDG2 vypnut).

## Triaz oprav (F5.0) - navrh, nic se neopravuje bez souhlasu
| skupina | nalezy | poznamka |
|---|---|---|
| **A - opravit hned** (jednoznacne, maly diff) | F-0316 (5025 ochrana protokolu + hlavicka u POST), F-0323 (kontrola rozsahu), F-0324 (escape), F-0322 (`audit.py`), F-0317 cast "repozitar: HEAD" | firmware po skonceni testu (flash CM4 + CM7), dokumenty a nastroj lze hned |
| **B - rozhodnout** | F-0317 (zaokrouhleni polohy v JSON; prepis historie; viditelnost repa), F-0318 (per-IP zamek / `/api/login`), F-0319 (limity spojeni), F-0325 (co delat pri podezreni na spoofing), F-0308 (prepinac 5025) | politika, ne kod -- **2026-11-22 uzivatel rozhodl u vsech: NECHAT** (vcetne kontroly `Host` u F-0316) |
| **C - odlozit / overit** | F-0320, F-0321 (MPU CM4), F-0326, F-0327, F-0328, F-0329 | hypotezy nebo riziko vetsi nez vada |

## Dukazy a reprodukce
- **`-fanalyzer` + presna varovani nad sitovym kodem CM4** (GCC 14.3.1): 0 nalezu, viz F-0322 (jednorazovy skript ve scratchpadu; v repu navrzena zmena `audit.py`).
- **Host fuzz** (`tests/host/fuzz/`, `python tests/host/fuzz/run_fuzz.py http|scpi [N] [seed] [mut|ctrl]`; zig cc + UBSan, alokator s ochrannou strankou za bufferem, protoze zig nema ASan):
  - `http`: parser vyjmut PRIMO z `httpd_min.c` (`httpd_parse_request`, `b64_decode`, `qparam`, `path_is`), 1 500 000 iteraci x 3 sekce (1 067 337 kompletnich pozadavku,
    4 598 756 neuplnych, 320 113 odmitnutych; vcetne postupne prichazejicich prefixu a mutaci), **0 padu, 0 poruseni invariantu**. Negativni kontrola (`mut`: odstraneno orezani cesty) **spadne**.
  - `scpi`: `scpi.c` + `meas_math.c` ve variante `CORE_CM4` (ta sitova), 3 x 1 000 000 radku (slovnik z hlavicek, mutace, vystupni buffer 1..6143 B), **0 padu**; po saturaci peti mist z F-0323 v KOPII.
    Pred tim UBSan chytil pretypovani z F-0323 (`scpi.c:387`, `:480`). Negativni kontrola (`ctrl`: lze o velikosti vystupu) **spadne**.
- Zadny sitovy provoz na pristroj a zadny zasah do desky; test 2026-11-17 bezi (kontrola 14:47 OK, dalsi 16:47).

## Plan overeni po skonceni testu (vse HYPOTEZY z vyse)
1. F-0316: dva `curl`/`nc` radky z reprodukce (jen cteni `*IDN?`), pred i po oprave. 2. F-0319: 5 spojeni `nc` bez dat, sledovat `/api/state` `conn.http.rej`. 3. F-0320: smycka `/api/log` + `stats`.
4. F-0329: option bytes po power-cyklu, jednim pripojenim. 5. Po flashi oprav: sada 6 spatnych hesel -> -203, `BEZ HESLA` -> zapis bez `Authorization` a s cizim `Origin` ODMITNUT.
