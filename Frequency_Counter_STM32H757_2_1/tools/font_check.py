# -*- coding: utf-8 -*-
"""font_check.py - nezavisla kontrola vygenerovanych fontu: obraz musi zustat PIXEL PO PIXELU stejny.

    python tools/font_check.py                 # pracovni kopie proti posledni verzi v gitu (HEAD)
    python tools/font_check.py <revize>        # proti jine revizi
    python tools/font_check.py --dir <adresar> # proti adresari se soubory ui_font_*.c
    python tools/font_check.py ... --new <adresar>   # misto pracovni kopie zkontrolovat jiny adresar

Generator (`CM7/libui/tools/font_gen/gen_fonts.js`) od 2026-12-26 obrazky bezztratove zhustuje (tesne ramecky, slozene
znaky, sdilene bajty). Tenhle skript s nim nesdili zadny kod: fonty si rozbali sam ze zapisu v C, slozi z dilu presne tak,
jak je kresli `libprim/src/text.c`, a porovna. Umi stary (7 poli) i novy zapis (8 poli, posledni = `base`).

Kontroluje: stejnou sadu znaku, posuvy a rozmery radku; stejne pixely na stejnem miste; ze se dily jednoho znaku nikde
neprekryvaji (jinak by se okraj michal dvakrat); vzestupne poradi znaku (binarni hledani); meze ukazatelu a odkazu.
Navratovy kod 0 = shoda, 1 = rozdil. ZAMERNA zmena fontu (jina velikost, znaky) rozdil hlasit MA - pak si vypis precti.
"""
import glob
import os
import re
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
REL = "CM7/libui/src/fonts"


def parse(src):
    """-> (bajty, [(cp, off, w, h, ox, oy, adv, base)], {metriky})"""
    body = src[src.index("_bmp[]"):]
    bmp = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]{2})\b", body[:body.index("};")]))
    body = src[src.index("_glyphs[]"):]
    gl = []
    for m in re.finditer(r"\{(-?\d[^{}]*)\}", body[:body.index("};")]):
        v = [int(x) for x in m.group(1).split(",")]
        if len(v) not in (7, 8):
            raise ValueError("neznamy zapis znaku: %r" % m.group(0))
        gl.append(tuple(v + [0] * (8 - len(v))))
    met = dict((k, int(v)) for k, v in re.findall(r"\.(glyph_count|line_height|baseline|ascent|descent|bpp)\s*=\s*(\d+)", src))
    return bmp, gl, met


def piece(bmp, g):
    """nenulove pixely jednoho ulozeneho dilu: {(x od pera, y od ucari dolu): kryti}"""
    cp, off, w, h, ox, oy, _, _ = g
    if off + (w * h + 1) // 2 > len(bmp):
        raise ValueError("U+%04X: obrazek saha za konec dat" % cp)
    out = {}
    for i in range(w * h):
        b = bmp[off + (i >> 1)]
        v = (b & 15) if i & 1 else b >> 4
        if v:
            out[(ox + i % w, i // w - oy)] = v
    return out


def glyph(bmp, gl, i, err):
    """slozi znak z dilu jako text.c: dil + dily, na ktere ukazuje `base`"""
    out, seen = {}, set()
    while True:
        if i in seen:
            err.append("U+%04X: zacykleny odkaz base" % gl[i][0])
            return out
        seen.add(i)
        p = piece(bmp, gl[i])
        if any(k in out for k in p):
            err.append("U+%04X: dily se prekryvaji" % gl[i][0])
        out.update(p)
        b = gl[i][7]
        if b == 0:
            return out
        if b > 255 or b > len(gl):
            err.append("U+%04X: base %d mimo tabulku" % (gl[i][0], b))
            return out
        i = b - 1


def compare(name, old, new):
    err = []
    ob, og, om = parse(old)
    nb, ng, nm = parse(new)
    if om != nm:
        err.append("jine metriky: %s -> %s" % (om, nm))
    for tag, gl, m in (("stary", og, om), ("novy", ng, nm)):
        cps = [g[0] for g in gl]
        if cps != sorted(set(cps)):
            err.append("%s: znaky nejsou vzestupne a jedinecne" % tag)
        if m.get("glyph_count") != len(gl):
            err.append("%s: glyph_count nesedi" % tag)
        if m.get("bpp") != 4:
            err.append("%s: kontrola umi jen bpp 4" % tag)
    oi = {g[0]: k for k, g in enumerate(og)}
    ni = {g[0]: k for k, g in enumerate(ng)}
    for cp in sorted(set(oi) ^ set(ni)):
        err.append("U+%04X je jen %s" % (cp, "ve starem" if cp in oi else "v novem"))
    px = 0
    for cp in sorted(set(oi) & set(ni)):
        a, b = glyph(ob, og, oi[cp], err), glyph(nb, ng, ni[cp], err)
        px += len(b)
        if a != b:
            err.append("U+%04X: jine pixely (%d proti %d)" % (cp, len(a), len(b)))
        if og[oi[cp]][6] != ng[ni[cp]][6]:
            err.append("U+%04X: jiny posuv" % cp)

    def size(b, g, s):
        return len(b) + len(g) * (16 if re.search(r"\{\d+(, -?\d+){6}\}", s) else 10)
    so, sn = size(ob, og, old), size(nb, ng, new)
    print("%-18s znaku %3d  slozenych %3d  pixelu %6d  %6d -> %6d B  %s"
          % (name, len(ng), sum(1 for g in ng if g[7]), px, so, sn, "SHODA" if not err else "ROZDIL"))
    for e in err[:8]:
        print("    " + e)
    if len(err) > 8:
        print("    ... a dalsich %d" % (len(err) - 8))
    return so, sn, len(err)


def main():
    a = sys.argv[1:]
    newdir = os.path.join(ROOT, REL)
    olddir = None
    if "--new" in a:
        k = a.index("--new"); newdir = a[k + 1]; del a[k:k + 2]
    if "--dir" in a:
        k = a.index("--dir"); olddir = a[k + 1]; del a[k:k + 2]
    rev = a[0] if a else "HEAD"
    names = sorted(os.path.basename(f) for f in glob.glob(os.path.join(newdir, "ui_font_*.c")))
    if not names:
        print("zadne fonty v", newdir)
        return 1
    tot = [0, 0, 0]
    for n in names:
        new = open(os.path.join(newdir, n), encoding="utf-8").read()
        if olddir:
            old = open(os.path.join(olddir, n), encoding="utf-8").read()
        else:
            r = subprocess.run(["git", "show", "%s:./%s/%s" % (rev, REL, n)], capture_output=True, cwd=ROOT)
            if r.returncode:
                print("%-18s v revizi %s neni" % (n[:-2], rev))
                tot[2] += 1
                continue
            old = r.stdout.decode("utf-8")
        for k, v in enumerate(compare(n[:-2], old, new)):
            tot[k] += v
    print("CELKEM %d -> %d B (%+d)  %s" % (tot[0], tot[1], tot[1] - tot[0], "VSE SHODNE" if tot[2] == 0 else "ROZDILU: %d" % tot[2]))
    return 1 if tot[2] else 0


if __name__ == "__main__":
    sys.exit(main())
