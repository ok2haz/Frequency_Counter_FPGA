# Start pristroje - revize (STATUS #422), bez zmen kodu

Vse odvozeno ZE ZDROJAKU, NEZMERENO na desce.

## Sled
1. `main.c`: memset 3 MB framebufferu, bring-up displeje s pevnymi cekanimi (100 + 30 + 130 + 50 + 200 + 150 ms = ~0,66 s
   + I2C/DSI transakce a pripadne opakovani probe ATTINY po 100 ms).
2. `StartUiTask`: `app_gpsdo_boot_splash()` (snimek t=0), potom `beeper_boot_melody()` (blokuje ~0,53 s), potom 5x
   (`splash_tick` + 100 ms), potom hlavni obrazovka.

## Nalez 1 (chyba vzhledu): logo je plne videt jen ~0,1 s
Pri zapnutych animacich je prvni snimek `splash_draw_content(0.0)` = cerna na cerne. Melodie bezi PRED fade smyckou,
takze ~0,53 s je na displeji jen radek Selftest. Fade pak trva 5 x 100 ms a plny jas ma az 5. tik, po nemz za 100 ms
prijde hlavni obrazovka.

**Navrh:** fade dokoncit behem melodie (nebo prvni snimek rovnou v plnem jasu a melodii nechat po nem) a plne logo drzet
~0,5 s. Start se neprodlouzi, pokud se fade presune do melodie a drzeni nahradi dnesni fade.

## Dalsi moznosti (mensi prinos)
- `HAL_Delay(150)` / `HAL_Delay(100)` v bring-upu jsou kandidati na zkraceni, ale sahaji na casovani studeneho startu
  (ATTINY, mustek); bez mereni po power-cyklu nemenit (CLAUDE.md 4c). Nedoporucuji.
- Melodie neposouva bring-up (bezi az po nem, v UiTasku). OK.
- Splash neukazuje stav CM4/FPGA/GPS; pridat lze radek vedle Selftestu.

## Provedeno 2026-12-22 (se souhlasem)
Nalez 1 opraven: fade 5 x 40 ms, pak melodie nad hotovym logem, pak 3 x 100 ms. Overeno uzivatelem po power-cyklu.
