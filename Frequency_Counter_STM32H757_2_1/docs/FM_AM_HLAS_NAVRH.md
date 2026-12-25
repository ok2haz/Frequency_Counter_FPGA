# FM s velkým zdvihem, AM a hlas (STATUS #470) — rozpracování 2026-12-24

**Stav:** hotový je jen nástroj na PC pro špičkový zdvih (`tools/fm_raw.py`). **V přístroji nic z toho nasazeno není.**

## 1. Co už jde: špičkový zdvih rychlé FM ze záznamu hran

`fpga raw a|b dump` dává 512 po sobě jdoucích časovaných hran (FPGA, bez úprav).

| Veličina | Hodnota (nosná 10 MHz, předdělička 16) |
|---|---|
| délka jednoho záznamu | 0,82 ms (rozestup 1,6 µs) |
| rozptyl rozdílu dvou značek | 29 ps (změřeno) |
| okno 20 µs: mez šumu / špička u klidné nosné | ~14 Hz / ~28 Hz (změřeno, 4 záznamy) |
| umělá FM 50 kHz / 1 kHz | 49,995 kHz (selftest) |

```
python tools/fm_raw.py --port COM4 --carrier 10e6 --channel a --captures 20
```
Meze: kanál musí být právě měřený; mezi záznamy je mezera (vysílání po sériové lince, sekundy), takže z toho nejde průběh
ani zvuk, jen statistika. Pomalá modulace (pod ~1 kHz) se do jednoho záznamu nevejde celá a špička vyžaduje mnoho záznamů.
Okno tlumí modulaci jako `sinc(f_m·okno)` (20 µs: 5 kHz o 1,6 %). Na skutečném FM generátoru **neověřeno**.

## 2. Nasazení do přístroje (zůstává v TODO)

1. Volba „zdvih FM“ v okně a na webu: stejný výpočet v STM32 nad `fpga_freq_v3_raw` (512 × 8 B), opakovaně a se špičkou
   s výdrží. Zátěž: jeden záznam a přenos ~5 stránek, odhad desítky ms; měření kmitočtu běží dál.
2. Automatická předdělička a okno podle nosné a modulačního kmitočtu (dnes `--window`).

## 3. Hlas a průběh rychlé modulace

Potřebuje **souvislý** proud časů hran, ne dávky. Varianta ve FPGA: zapsat každou N-tou hranu a posílat proudem.
Pro zvuk do 3,4 kHz stačí ~8 000 až 16 000 bodů/s; po ~8 B je to 64–128 kB/s, což je pod propustností SPI, ale nad
dnešním dotazováním (25 transakcí/s) — chtělo by to úpravu rámce a příjmu. Ve FPGA je málo místa (#425, #346),
takže nejdřív zjistit, jestli se záchyt vejde. Rozlišení jednoho bodu: 29 ps / 62,5 µs ≈ 5·10⁻⁷ (10 MHz: ~5 Hz).

## 4. AM

Čítač měří jen okamžiky hran, amplitudu neměří. Možnosti, **žádná neověřená v datasheetu ani výpočtem**:
- detektor AD8317 na vstupním modulu (rozhodnutí o něm je v dokumentaci vstupní desky) a rychlé vzorkování jeho
  výstupu převodníkem STM32 — ověřit šířku pásma detektoru s jeho filtrem a cestu signálu na převodník;
- dnešní AD8307 přes ADS1115 vzorkuje ~10× za sekundu, pro modulaci nepoužitelné.
Zapojení se navrhne až po ověření z datasheetů.
