# Celkovy audit programu 2026-11-21 (stav v0.45.29, 8659a48 + d2cbfaf)

Rozsah: mechanicky pruchod CELEHO stromu STM (CM7 + CM4) + rucni cteni vseho, co se zmenilo od posledniho zapisu
(`2026-11-17_fixreview-v0.45.20-24.md`, tj. v0.45.25 .. v0.45.29). Starsi moduly nebyly znovu cteny radek po radku
(CM7 ~52 000 radku) -- opiraji se o drivejsi zapisy v `docs/audit/`. Bez zasahu do kodu a desky (probiha 72h test).

## Mechanicke kontroly
- `python tools/audit.py` (GCC 14.3.1, strict warnings + -fanalyzer): **97 OK / 0 selhani / 2 soubory s varovanim** (= baseline,
  generovany CubeMX kod), obsluha vyjimek a ETH DMA adresy v poradku, odkazy na neexistujici funkci/soubor 0.
- Mrtvy kod (nic neplati flash): CM7 `fpga_freq_dt_ticks`, `screen_main_redraw_signal`, `syscfg_store_ready`, +1; CM4 `iwdg2_config_ok`
  (IWDG2 je zamerne vypnuty, CLAUDE.md). Zadna nova polozka vyzadujici zasah.

## Nalezy (v0.45.26 .. v0.45.29: okno AUTOKALIBRACE, PRUVODCE KALIBRACE, screenshot)
Verdikt: **funkcni**, 3 nalezy S4, zadny S1-S3.

- **F-0305 [S4]** `fpga_freq.c:1897-1910` -- zadost o kalibraci TDC (`s_tdc_req`) se vyridi jen kdyz je znamy protokol (`s_proto != 0`)
  nebo bezi emulator. Bez FPGA zustane priznak navzdy nastaveny; okno po 15 s hlasi "bez odezvy", ale kalibrace se spusti sama,
  az FPGA nekdy naskoci. Oprava: casove omezeni zadosti (zahodit po ~15 s) nebo `s_tdc_req=0` pri vyhodnoceni "bez odezvy".
- **F-0306 [S4]** `app_gpsdo.c` `wz_start()` -- krok 1 a 2 PRUVODCE maze ulozene zpozdeni B-A / nulu A-B (`fpga_freq_pw_skew_clear`,
  `fpga_freq_ti_offset_set(0,0)`) hned pri START, ne az pri prijeti noveho vysledku. Nezdareny nebo zruseny pokus (sd > 1 ns,
  timeout, ZPET) tak nechava pristroj bez drive platne kalibrace. Oprava: ulozit stare hodnoty a vratit je pri selhani, nebo mazat az pri uspechu.
- **F-0307 [S4]** `screenshot.c` `emit()` (v0.45.28) -- ceka max 300 ms na blok a pak jede dal; kdyz host prestane cist, blokuje
  UartTask az ~4 500 bloku x 300 ms (~22 min) a snimek je tise neuplny (jen citac `tx_dropped`). Oprava: po prvnim vyprseni
  prerusit export a vypsat chybu.

**Stav (2026-11-22, `b47d438`):** F-0305 opraveno (zadost vyprsi po 15 s, rc -1 -> "bez odezvy FPGA"), F-0306 opraveno **jinak nez navrh**
(stara kalibrace se pri START nemaze vubec, uspech kroku podle bezici statistiky), F-0307 opraveno podle navrhu (`SCREENSHOT: chyba -2`).
Detail `2026-11-22_fixreview-a-opravy-A.md`. ⬜ neovereno na HW.

Prekontrolovano bez nalezu: S_VIEW_MAX 59 a `render_view` case 57/58, SHOT_VIEWS 57/58, `nav_push(57)`/`nav_back`, velikosti cache
`dchg` (24/48 B), `%.43s` do bufferu 44 B, `usb_console_tx_used` (uint16, kruh 4096, bloky 256 B < prah 3072), vraceni parovani FPGA
pri odchodu z okna 58, `autocal_eval` nemeni `g_autocal` (F-0126).

## Nezkoumano / mimo rozsah
FPGA RTL a simulace (`../Frequency_Counter_FPGA_Module`), web SPA (`tools/spa/check.py`), host testy (`tests/host`) -- nespousteny,
posledni znamy stav dle `AUDIT_STATUS.md`. Otevrene polozky beze zmeny: FPGA 0x050B, #369, #387, `tap_flash`, fbdiff podteceni,
#303 stari OCXO, skoky 20 ns, hrbol ADEV. Vse ⬜ neoverene na HW (v0.45.26+ nenaflashovano; deska bezi v0.45.28... viz STATUS #392).
