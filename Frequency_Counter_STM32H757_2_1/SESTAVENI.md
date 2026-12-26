# Sestavení a nahrání firmwaru (deska STM rev. 2.1)

Tento návod platí pro projekt `Frequency_Counter_STM32H757_2_1`. Složka
`Frequency_Counter_STM32H757` je firmware pro starší desku rev. 2.0, do desky 2.1 ji nenahrávejte.

## 1. Co je potřeba

- **STM32CubeIDE 2.1.0** (obsahuje překladač GCC 14.3 i STM32CubeProgrammer).
- Programátor **ST-LINK** (SWD/JTAG, konektor J1).
- Repozitář na větvi **`audit/2026-09-09-hodiny-pwr`**. Větev `main` je starší.

## 2. Otevření v IDE

1. *File → Open Projects from File System* a vyberte složku `Frequency_Counter_STM32H757_2_1`.
2. Zaškrtněte projekty **`H757_21_CM7`** a **`H757_21_CM4`**.
3. **Nespouštějte „Generate Code"** z CubeMX. Soubor `.ioc` nepopisuje celé zapojení
   a generování by přepsalo ruční úpravy (viz `CUBEMX_CHECKLIST.md`).

## 3. Nastavení překladače

Hodnoty jsou uložené v projektu, ručně se nic nenastavuje. Jen je zkontrolujte:

| Konfigurace | Optimalizace | K čemu |
|---|---|---|
| **Release** | **`-Os`** (obě jádra) | **do přístroje** |
| Debug | `-Og` (CM7) | jen ladění |

- U **obou** projektů nastavte *Project → Build Configurations → Set Active → Release*.
- Na `-O2` Release nepřepínejte. Na desce není vyzkoušený.
- Volby `-ffunction-sections` a `-fdata-sections` nechte zapnuté, jinak obraz zbytečně naroste.

## 4. Sestavení

Sestavte **obě jádra** (*Project → Build All*). Očekávaný výsledek, verze v1.5.34:

| Obraz | `text` | Varování |
|---|---|---|
| `CM7/Release/H757_21_CM7.elf` | asi 797 000 B | 0 |
| `CM4/Release/H757_21_CM4.elf` | asi 224 500 B | 0 |

Kdyby CM7 mělo kolem 900 000 B nebo víc, sestavil se Debug.

## 5. Nahrání

Nahrávají se **vždy obě jádra** (CM7 do banky 1, CM4 do banky 2). Jinak se mohou rozejít
ve sdílené paměti a přístroj bude hlásit `IPC NESOULAD`.

**Nejjistější je příkazová řádka**, protože je vidět, které soubory se nahrávají
(cesta k programátoru se může lišit):

```bash
"/c/Program Files/STMicroelectronics/STM32Cube/STM32CubeProgrammer/bin/STM32_Programmer_CLI.exe" \
  -c port=SWD \
  -w CM7/Release/H757_21_CM7.elf -v \
  -w CM4/Release/H757_21_CM4.elf -v -rst
```

**Z IDE:** spusťte konfiguraci `H757_21_CM7 Release`, ta nahraje obě jádra ze složek `Release`.
Pokud máte vlastní konfiguraci, zkontrolujte v *Run Configurations → záložka Startup*,
že v seznamu nejsou soubory z `Debug`. Přepnutí aktivní konfigurace projektu samo nestačí.

Po nahrání ukončete ladění (*Terminate*) a přístroj **vypněte a zapněte**.
Se spuštěným laděním se nemusí rozběhnout CM4 a dotyk.

## 6. Kontrola po zapnutí

USB konzole (virtuální sériový port, 115200 Bd):

| Příkaz | Očekávaný výsledek |
|---|---|
| `version` | verze, kterou jste sestavil |
| `selftest` | `SELFTEST: 16/16 PASS` |
| `fpga v3 test` | `FPGA v3 selftest: PASS` |
| `status` | `CM4: alive`, `FONTY: ... 0`, `LTDC: podteceni FIFO 0` |

Datum a čas sestavení nahraného obrazu ukazuje okno **O přístroji**.

## 7. Sestavení bez IDE

`./scripts/build.sh Release BOTH` (Git Bash). Makefily musí napřed aspoň jednou vyrobit IDE.
Po přidání nebo smazání souboru projekt v IDE zavřete a znovu otevřete.

## 8. Git

```bash
git clone https://github.com/ok2haz/Frequency_Counter_FPGA.git
cd Frequency_Counter_FPGA
git switch audit/2026-09-09-hodiny-pwr
```

Jak commitovat, pushovat a co do gitu nepatří, je v `POKYNY_PRO_CLI.md`
(oddíl „Git: commit a push“). Platí i pro ruční práci. Tamtéž jsou pokyny
a úvodní zpráva pro Claude Code.
