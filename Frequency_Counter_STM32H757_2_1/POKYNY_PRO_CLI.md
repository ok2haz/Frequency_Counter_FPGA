# Pokyny pro Claude Code (druhý vývojář)

Tento soubor je určený pro Claude Code na počítači spolupracovníka. Člověku stačí
`SESTAVENI.md`.

## Jak začít

Spusťte Claude Code ve složce `Frequency_Counter_STM32H757_2_1` (načte si `CLAUDE.md`)
a jako první zprávu vložte:

> Přečti POKYNY_PRO_CLI.md a SESTAVENI.md a řiď se jimi. Zkontroluj, že jsem na správné
> větvi, sestav Release obou jader a řekni mi, co chybí. Nic nenahrávej, necommituj
> a nepushuj, dokud tě o to nepožádám.

## Pravidla pro Claude Code

**Projekt**
- Pracuj jen v `Frequency_Counter_STM32H757_2_1` (deska rev. 2.1).
- `CLAUDE.md` obsahuje i poznámky z počítače autora (cesty, čísla COM portů, zapojení).
  Na tomhle počítači je ověř, nepřebírej je.
- Před opravou čti `docs/LESSONS.md`. Po opravě přidej záznam a nález zapiš do `../STATUS.md`.
- Nespouštěj CubeMX „Generate Code". `.ioc`, linker skripty a startup soubory neměň
  bez výslovného souhlasu.

**Ověření před commitem**
- `./scripts/build.sh Release BOTH` bez varování.
- `python tools/audit.py`: všechny soubory přeložené, `SELHALO: 0`, varování jen ve dvou
  souborech s generovaným kódem.
- Po změně webu `python tools/spa/check.py --build`.
- Dokud změna neběžela na desce po vypnutí a zapnutí, piš „neověřeno na HW".

**Deska**
- Nahrávej jen po souhlasu uživatele, vždy obě jádra z `Release`.
- Za běhu nečti ladicí sondou, zastaví jádro a umí shodit dotyk. Diagnostiku dělej přes
  sériovou konzoli (`status`, `stats`, `selftest`).
- Přesnou polohu antény (`gps`, `/api/state`, `ZALOHA.BIN`) neukládej do repozitáře.

## Git: commit a push

Pracuj na vlastní větvi vycházející z `audit/2026-09-09-hodiny-pwr`:

```bash
git fetch origin
git switch -c franta/<tema> origin/audit/2026-09-09-hodiny-pwr
```

Commituj a pushuj jen na požádání uživatele:

```bash
git status                       # zkontroluj, co se změnilo
git add <konkrétní soubory>      # nikdy "git add -A" ani "git add ."
git commit -m "fix: co a proc"   # česky bez diakritiky
git push -u origin franta/<tema>
```

- Změny chování (`fix:`, `feat:`) a dokumentaci či komentáře (`docs:`) dávej do
  oddělených commitů.
- **Necommituj** soubory, které přepisuje IDE nebo vznikají měřením: `.cproject`, `.launch`,
  `.settings/`, `data/teplota_mcu.csv`, `tools/.audit_sizes.txt`. Výjimka: nový zdrojový
  adresář nebo volba překladače, kterou potřebují všichni.
- Nepoužívej `git push --force`, `git commit --amend` na odeslaných commitech,
  `git checkout .` ani `git stash` (v repozitáři jsou i projekty KiCad).
- Verze (`version.h`) a tagy `vX.Y.Z` přiděluje autor projektu, ať se nepřekrývají.
- Hotovou práci pošli jako pull request do `audit/2026-09-09-hodiny-pwr`.
  Bez práva zápisu do repozitáře pracuj přes vlastní fork.

Aktuální stav od autora si stáhni příkazem:

```bash
git pull --rebase origin audit/2026-09-09-hodiny-pwr
```
