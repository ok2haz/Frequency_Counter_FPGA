# Audit: ruční průchod změnami v0.45.38 → v0.45.53  (2026-12-15)

- **Commit:** `5c3354c` (v0.45.53), rozsah `git diff v0.45.38..5c3354c -- CM7/Core CM7/app CM4/Core CM4/LWIP/App`
  = 17 souborů, +1 138 / −164 řádků, 18 commitů (CM4 beze změny)
- **Jádro:** CM7 (FpgaTask, UartTask, defaultTask, UiTask)
- **Zadání:** uživatel: „projdi to ručně řádek po řádku" (navazuje na automatickou kontrolu 2026-12-15:
  `audit.py` 103/0/2, `selftest` 16/16, host testy + mutace PASS, SPA OK)
- **Metoda:** každý hunk diffu přečten a ověřen proti okolnímu kódu (typy, zámky, předčasné návraty, kapacity polí).
  Bez měření na desce, kód neměněn.

## Souhrn

Prošlo: datalog (#412/#413/#415: odložený zápis `s_pend`, robustní čtení, hlava = první smazaný slot,
zápis nikdy přes nesmazaný slot), `ipc.c` (čtení historie bez čekání), fronta GPS 2048 B, Si5356 (`si5356` jen čte,
`si5356 regs/seq` AN565), FPGA v3 (korekce fáze po kanálech, těžiště segmentu, Fourierova řada, doplnění dílů,
záznej s referencí), TDC rezerva podle koncového binu, UI (pruh varování 10 položek z kapacity 12, geometrie
velkého čísla L-0329), UART (`fpga lin cal` po kanálech, `qspi presc`, `datalog scan/verify`).
**Verdikt: funkční.** 2 nálezy: **F-0339 [S3]** ochrana sběru `fpga lin cal` proti rekalibraci TDC (#411) je
neúplná a tabulka se pak zaregistruje jako platná pro kalibraci, se kterou se neměřila; **F-0340 [S4]** komentář
u skenu datalogu uvádí 3 opakování, kód dělá 5.

---

### F-0339 [S3] Rekalibrace TDC během `fpga lin cal` není zcela blokována a tabulka se pak označí jako platná pro novou kalibraci

- **Místo:** `CM7/Core/Src/freertos_task_fpga.c:330` (kalibrace po ustálení hodin, v0.45.51) a `:344-…` (nová kalibrace
  po `FPGA_TDC_CAL_FAIL`); `CM7/Core/Src/fpga_freq.c:3807` (`fpga_freq_lin_set`: `s_lin_tdcrun[ch] = s_cal_info.runs`)
- **Popis:** v0.45.53 (#411) zavedl `g_tdc_recal_hold`, aby během sběru neproběhla kalibrace TDC. Hold ale kontroluje
  jen teplotní rekalibrace (`freertos_task_fpga.c:297`). Kalibraci po výpadku hodin FPGA (`:330`) ani opakování po
  selhané kalibraci (`:344`) nic nezastaví. Když některá z nich proběhne během sběru, `fpga_freq_lin_set` po sběru
  zapíše jako číslo kalibrace **aktuální** `s_cal_info.runs`, tedy tu novou. Tabulka změřená (zčásti) pod starou
  kalibrací je pak pro `lin_act()` platná a korekce se uplatňuje.
- **Důkaz:** `:330` podmínka bez `g_tdc_recal_hold` (porovnej `:297` `&& !g_tdc_recal_hold`); `fpga_freq.c:3807`
  bere číslo kalibrace v okamžiku nastavení, ne na začátku sběru (`fpga_freq_lin_start`, `:3768`, ho neukládá).
- **Dopad:** korekce fáze (#369) opravuje časové značky tabulkou z jiné kalibrace TDC (L-0323: po rekalibraci se tvar
  mění, u A až 3×) → chyba okna místo opravy, bez varování (`status` → `KOREKCE FAZE` hlásí „plati").
  Podmínka: výpadek hodin FPGA (na desce 17 za běh, #414) nebo selhaná kalibrace během 5–10 min sběru.
- **Reprodukce:** `HYPOTÉZA` (nesimulováno). Ověřit: během `fpga lin cal` vyvolat `si5356 init` (vypadnou hodiny →
  kalibrace po 10 s) a po sběru porovnat `fpga lin` (číslo kalibrace tabulky) s `tdc` (počet kalibrací).
- **Návrh opravy:** (1) `fpga_freq_lin_start` si zapamatuje `s_cal_info.runs`; `fpga_freq_lin_set` tabulku přijme
  jen tehdy, když se číslo mezitím nezměnilo (jinak „odmítnuto: TDC se během sběru kalibrovalo"); (2) obě cesty
  (`:330`, `:344`) respektují `g_tdc_recal_hold` (odložit, ne zahodit).
- **Riziko opravy:** nízké; mění jen chování během `fpga lin cal`.
- **Vztah k lekcím:** L-0323 (tabulka platí jen pro svou kalibraci TDC), #411.
- **Stav:** otevřeno

---

### F-0340 [S4] Komentář u skenu datalogu uvádí 3 opakování čtení, kód dělá 5

- **Místo:** `CM7/Core/Src/datalog.c:386` („zkusi znovu (3x)") vs. `read_rec_robust` `:342` (`for (t = 0; t < 5; …)`)
- **Dopad:** jen čitelnost; souvisí s odhadem doby skenu (F-0336).
- **Návrh opravy:** `docs:` — opravit číslo v komentáři.
- **Stav:** otevřeno

---

## Zkontrolováno a v pořádku (výběr)

| místo | proč je v pořádku |
|---|---|
| `datalog.c` `write_rec` přeskočení nesmazaných slotů | omezeno `RECS_PER_BLOCK`, na hranici bloku smaže, `seq` nikdy necouvne; nejhorší případ ~128 × 10 ms pod mutexem v defaultTasku < 2,5 s |
| `datalog.c` `pend_write` / `datalog_tick` | čekající záznam se ztratí jen při obsazené flash celou periodu (počítáno `busy`); `erase_all` čekající záznam ruší |
| `ipc.c` `datalog_read_back_try` | při obsazené flash návrat bez spotřeby rozpočtu, pokračuje se v dalším tiku |
| `fpga_v3.c` `grp_feed` index kanálu | `ch = r->ch & 1u` (`:753`) → `segc[ch]` v mezích |
| `fpga_v3_lin_table` doplnění dílů | `nmin_req ≥ 1`, dělení jen u nedoplněných dílů (`nk ≥ 1`), odmítnutí při všech dílech chybějících |
| `fpga_tdc_rez_eval` | `ev·per_ps·10` v u64 (max ~1e11), hranice ověřené selftestem (99,9/100,0, 199,9/200,0, 125 MHz) |
| `app_gpsdo.c` `warn_eval` | 10 podmínek, `WARN_MAX` 12 |
| `uart_lin_cal` `g_tdc_recal_hold` | jediný předčasný návrat (`:463`) je před nastavením holdu |
| `si5356_seq_an565` | pořadí podle AN565 (DIS_LOL, mapa, FCAL_OVRD_EN 0, soft reset + uvolnění, LOL restart, FCAL 235..237 → 45..47, 47[7:2] = 0x14); jen UartTask pod `i2c1MutexHandle` |
| `qspi presc` | spodní mez 2 (SCK ≤ 80 MHz < 133 MHz W25Q), pod QSPI mutexem |
| `screen_main.c` `num_geom_update` | volá se po každé změně `x_center` (num_layout i ukotvení čárky) |
