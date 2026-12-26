# -*- coding: utf-8 -*-
"""flash_budget.py - kolik mista zbyva v obrazech obou jader a jak rychle ubyva.

  python tools/flash_budget.py [Release|Debug]   tabulka: flash obou bank, RAM_D1 (CM7), SRAM2 a zasobnik (CM4)
  python tools/flash_budget.py --zapsat          navic pripise radek do data/flash_historie.csv (pri vydani verze)

Cte primo hlavicky ELF (co se zapise do flash = segmenty podle adresy ulozeni), takze nepotrebuje prekladac ani mapu.
Tempo = soucet PRIRUSTKU flash CM7 za poslednich 60 dni historie; jednorazove uspory se nezapocitaji, jinak by odhad
po kazdem uklidu tvrdil, ze misto pribyva. Meze jsou v LIMITS; prekroceni jen vypise upozorneni, build nezastavi.
Proc: docs/audit/2026-12-26_vyuziti-flash.md (flash CM7 rostla o 27 kB tydne a nikdo to nehlidal, STATUS #491/#494).
"""
import csv
import datetime
import os
import re
import struct
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
HIST = os.path.join(ROOT, "data", "flash_historie.csv")
HEAD = ["datum", "verze", "cm7_flash", "cm4_flash", "cm7_ram_d1", "cm4_ram", "zdroj"]
# mez zaplneni v %, od ktere se vypise upozorneni; u zasobniku CM4 naopak nejmensi volne misto v B
LIMITS = {"flash": 85.0, "ram_d1": 95.0, "cm4_stack": 8192}


def elf(path):
    """-> (bajty zapisovane do interni flash, {jmeno sekce: (adresa, velikost)} jen sekce v pameti)"""
    d = open(path, "rb").read()
    phoff, shoff = struct.unpack_from("<II", d, 28)
    phsz, phn, shsz, shn, shstr = struct.unpack_from("<HHHHH", d, 42)
    flash = 0
    for k in range(phn):
        typ, _, _, paddr, filesz = struct.unpack_from("<IIIII", d, phoff + k * phsz)
        if typ == 1 and 0x08000000 <= paddr < 0x08200000:
            flash += filesz
    sec = [struct.unpack_from("<IIIIII", d, shoff + k * shsz) for k in range(shn)]
    names, out = sec[shstr][4], {}
    for name, _, flags, addr, _, size in sec:
        if flags & 2 and size:                                       # SHF_ALLOC
            s = names + name
            out[d[s:d.index(b"\0", s)].decode()] = (addr, size)
    return flash, out


def used(sec, lo, size):
    """bajty obsazene od zacatku oblasti (rezervace zasobniku/haldy na konci se nepocita)"""
    e = [a + n for k, (a, n) in sec.items() if lo <= a < lo + size and k != "._user_heap_stack"]
    return max(e) - lo if e else 0


def growth(rows, now, today):
    """soucet prirustku flash CM7 za 60 dni -> B/tyden (None = malo dat)"""
    pts = [(datetime.date.fromisoformat(r["datum"]), int(r["cm7_flash"])) for r in rows if r["cm7_flash"]] + [(today, now)]
    pts = [p for p in pts if (today - p[0]).days <= 60]
    days = (pts[-1][0] - pts[0][0]).days if len(pts) > 1 else 0
    if days < 7:
        return None
    return sum(max(0, b[1] - a[1]) for a, b in zip(pts, pts[1:])) * 7.0 / days


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    cfg = args[0] if args else "Release"
    paths = {c: os.path.join(ROOT, c, cfg, "H757_21_%s.elf" % c) for c in ("CM7", "CM4")}
    miss = [p for p in paths.values() if not os.path.exists(p)]
    if miss:
        print("flash_budget: chybi " + ", ".join(miss))
        return 2
    f7, s7 = elf(paths["CM7"])
    f4, s4 = elf(paths["CM4"])
    ram7, ram4 = used(s7, 0x24000000, 512 * 1024), used(s4, 0x10020000, 128 * 1024)
    stack4 = 128 * 1024 - ram4
    warn = []
    print("%-26s %11s %11s %9s" % ("OBLAST (%s)" % cfg, "pouzito [B]", "volno [B]", "zaplneni"))
    for name, u, cap, lim in (("CM7 flash (banka 1)", f7, 1 << 20, LIMITS["flash"]), ("CM4 flash (banka 2)", f4, 1 << 20, LIMITS["flash"]),
                              ("CM7 RAM_D1", ram7, 512 * 1024, LIMITS["ram_d1"])):
        p = 100.0 * u / cap
        print("%-26s %11d %11d %8.1f %%%s" % (name, u, cap - u, p, "  <== nad %.0f %%" % lim if p >= lim else ""))
        if p >= lim:
            warn.append(name)
    print("%-26s %11d %11s %8.1f %%   zbytek = zasobnik CM4: %d B%s" % (
        "CM4 RAM (SRAM2)", ram4, "-", 100.0 * ram4 / (128 * 1024), stack4, "  <== MALO" if stack4 < LIMITS["cm4_stack"] else ""))
    if stack4 < LIMITS["cm4_stack"]:
        warn.append("zasobnik CM4")
    rows = list(csv.DictReader(open(HIST, encoding="utf-8"), delimiter=";")) if os.path.exists(HIST) else []
    today = datetime.date.today()
    g = growth(rows, f7, today)
    if g:
        print("Tempo flash CM7: +%.1f kB/tyden (prirustky za 60 dni) -> volne misto vydrzi ~%.0f tydnu" % (g / 1024, ((1 << 20) - f7) / g))
    if warn:
        print("*** POZOR: dochazi misto: %s. Moznosti a namerene uspory: docs/audit/2026-12-26_vyuziti-flash.md" % ", ".join(warn))
    if "--zapsat" in sys.argv:
        v = open(os.path.join(ROOT, "CM7", "Core", "Inc", "version.h"), encoding="utf-8").read()
        ver = "v" + ".".join(re.search(r"#define FW_VERSION_%s\s+(\d+)" % k, v).group(1) for k in ("MAJOR", "MINOR", "PATCH"))
        rows = [r for r in rows if r["verze"] != ver]                # opakovany zapis teze verze prepise radek
        rows.append(dict(zip(HEAD, [today.isoformat(), ver, f7, f4, ram7, ram4, "flash_budget"])))
        with open(HIST, "w", encoding="utf-8", newline="") as fo:
            w = csv.DictWriter(fo, HEAD, delimiter=";", lineterminator="\n")
            w.writeheader()
            w.writerows(rows)
        print("zapsano do data/flash_historie.csv: %s" % ver)
    return 0


if __name__ == "__main__":
    sys.exit(main())
