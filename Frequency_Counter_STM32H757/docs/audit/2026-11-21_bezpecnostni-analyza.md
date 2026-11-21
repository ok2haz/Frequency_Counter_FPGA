# Bezpecnostni analyza site a vzdaleneho pristupu (v0.45.29)

Datum: 2026-11-21. Faze auditu: kod se nemeni. Rozsah: CM4 HTTP (`httpd_min.c`), SCPI TCP 5025 (`scpi_tcp.c`),
generovani hesla (`app_gpsdo.c`), uloziste hesla (`syscfg.c`, `ipc.c`). Model hrozby: utocnik v lokalni siti (LAN),
bez fyzickeho pristupu. Nezkoumano: lwIP vendor kod, USB CDC konzole (fyzicky pristup = plna kontrola), webhook `alarmpush`.

## Co je v poradku
- Zapis pres HTTP vyzaduje `web_ctrl_en` A platne Basic Auth (`httpd_min.c:5013`); prazdne heslo nikdy neprojde (`httpd_min.c:285-305`).
- Delka hesla se nepublikuje (`httpd_min.c:293`); buffery `want[40]`/`dec[40]` odpovidaji max 15+1+19 B (`httpd_min.c:298`).
- Vzdalene ovladani je ve vychozim stavu zakazane (`scpi_tcp.c:93`).

## Nalezy

**F-0308 [S3] SCPI TCP 5025 nema autentizaci.** `scpi_tcp.c:93-96`: `set_cfg` se prirazuje jen podle `web_ctrl_en`.
Jakmile uzivatel povoli vzdalene ovladani kvuli webu, kdokoli v LAN muze bez hesla prez 5025 menit hradlo, kanal, RUN/STOP,
Math/limity a cas. Heslo na webu tak chrani jen HTTP, ne totez ovladani jinou cestou. Navrh: oddelit prepinac pro 5025
(vychozi VYP) nebo pozadovat prihlaseni prikazem; minimum = zobrazit varovani v okne PRISTUP.

**F-0309 [S3] Slaba entropie hesla.** `app_gpsdo.c:8258-8276`: heslo = 8 znaku z 32 (40 bitu), ale generator je xorshift32
se 32bitovym stavem, seedovanym `g_uptime_s`, poslednimi hodnotami senzoru a predchozim heslem. Prostor hesel je nejvyse 2^32
a zdroje seedu jsou casove predvidatelne (uptime) a malo variabilni (senzory). Je to prakticky brute-force v rozumnem case,
tim spis, ze viz F-0310. Navrh: seed z hardwaroveho RNG (STM32H7 ma periferii RNG) nebo z DWT/TIM + ADC sumu; delsi heslo.

**F-0310 [S3] Zadna ochrana proti hadani hesla.** `httpd_min.c:287-308` a `:5013`: neuspech se jen zapise do `s_auth_dbg`,
chybi pocitadlo, zpozdeni i zablokovani. Spolu s F-0309 jde zkouset hesla rychlosti sitove odpovedi. Navrh: po N chybach
v rade exponencialni prodleva, nebo docasny zamek 401->429.

**F-0311 [S4] Basic Auth pres nesifrovane HTTP.** Jmeno a heslo (`base64`) jdou po LAN v cistem textu a lze je odposlechnout
(ARP spoofing). Vlastni port 80 bez TLS; lwIP na CM4 TLS (mbedTLS) nema a nevejde se do 128 kB SRAM2. Prakticky: pouzivat jen
na duveryhodne/izolovane siti, uvest do dokumentace okna PRISTUP.

**F-0312 [S4] Nekonstantni porovnani hesla.** `httpd_min.c:305`: `strcmp(dec, want)` konci u prvniho rozdilu, tedy casova
postranni cesta. Pres sit s jitterem lwIP je zneuziti obtizne, ale oprava je triviala (porovnani celeho bufferu pres XOR).

**F-0313 [S4] Heslo je v cistem textu na vice mistech.** `freertos.c:264`, `syscfg.c:248-249` (W25Q, bez sifrovani),
`ipc.c:362-365` (SRAM4 sdilena s CM4) a na displeji (`app_gpsdo.c:8241`, okno PRISTUP). Pri fyzickem pristupu k flash nebo
ke screenshotu (`screenshot` pres UART/SD) heslo unika. Prijatelne pro tento typ pristroje; zapsat jako vedome omezeni.

**F-0314 [S4] Jmeno `admin` pevne.** `freertos.c:263`: vychozi `g_web_user = "admin"`. Utocnik tedy hada jen heslo.
Zmena vyzaduje uzivatelske rozhrani; priorita nizka.

## Shrnuti
Verdikt: pro uzavrenou/laboratorni sit prijatelne, pro sit s nedusymi klienty **podminene**. Nejrychlejsi zisk: F-0310
(zamek po chybach) + F-0309 (HW RNG) + upozorneni na F-0308. Zadne zmeny kodu v teto fazi.

## Stav oprav (2026-11-21)
- F-0309 opraveno: `sys_rng_u32` (HW RNG), heslo 10 znaku.
- F-0310 opraveno: zamek 5 chyb / 60 s, jen zapis; odpoved zustava -203 (puvodni navrh 429 se nepouzil, SCPI POST vraci vzdy 200).
- F-0312 opraveno: konstantni porovnani; navic odmitnuto prazdne heslo.
- F-0308 ceka na rozhodnuti; F-0311/F-0313/F-0314 odlozeno (platforma / fyzicky pristup / UI).
- Vse ⬜ neovereno na HW; flash po skonceni dlouheho testu (v0.45.29 + tyto opravy).
- F-0315 (na zadost uzivatele): okno PRISTUP ma tlacitko BEZ HESLA / POZADOVAT HESLO (`web_ctrl_en` = 2). Vedome snizeni ochrany, jen pri povolenem ovladani; persistuje se. ⬜ neovereno na HW.
- Dalsi nalezy a doplneni F-0308 (cross-protocol vektor, destruktivni dopad) + F-0315: [2026-11-21_bezpecnostni-audit.md](2026-11-21_bezpecnostni-audit.md) (F-0316..F-0329).
