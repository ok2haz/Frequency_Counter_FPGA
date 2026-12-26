"""font_usage.py - kolik flash zabiraji glyfy plnych fontu, ktere zadny retezec ve zdrojich nepouziva.

Od 2026-12-26 znaky sdileji bajty obrazku a skladaji se z dilu, takze uspora vynechanim znaku je HORNI odhad
(vlastni dil + 10 B zaznamu v tabulce); presne ji ukaze az nove vygenerovani.

Cte vygenerovane fonty (ui_font_*.c) a vsechny .c/.h zdrojaky UI/Core, vybere znaky z retezcovych a znakovych literalu
(vc. escape \\xNN a \\uNNNN a oktalovych), a spocita velikost nepouzitych glyfu. Nic nezapisuje do repa.
"""
import re, sys, os, glob, collections

ROOT = sys.argv[1]
FONTS = sorted(glob.glob(os.path.join(ROOT, 'CM7/libui/src/fonts/ui_font_*.c')))

SRC = []
for d in ('CM7/app', 'CM7/Core/Src', 'CM7/Core/Inc', 'CM7/libui/src', 'CM7/libui/include', 'CM7/libprim/src'):
    for dp, dn, fn in os.walk(os.path.join(ROOT, d)):
        if 'fonts' in dp.replace('\\', '/').split('/') or 'Backup' in dp or 'tools' in dp.split(os.sep):
            continue
        for f in fn:
            if f.endswith(('.c', '.h')):
                SRC.append(os.path.join(dp, f))


def strip_comments(s):
    out, i, n = [], 0, len(s)
    st = 0  # 0 kod, 1 retezec, 2 znak, 3 radkovy kom., 4 blokovy kom.
    while i < n:
        c = s[i]
        d = s[i + 1] if i + 1 < n else ''
        if st == 0:
            if c == '/' and d == '/': st = 3; i += 2; continue
            if c == '/' and d == '*': st = 4; i += 2; continue
            if c == '"': st = 1
            elif c == "'": st = 2
            out.append(c)
        elif st == 1:
            out.append(c)
            if c == '\\': out.append(d); i += 2; continue
            if c == '"': st = 0
        elif st == 2:
            out.append(c)
            if c == '\\': out.append(d); i += 2; continue
            if c == "'": st = 0
        elif st == 3:
            if c == '\n': st = 0; out.append(c)
        elif st == 4:
            if c == '*' and d == '/': st = 0; i += 2; continue
        i += 1
    return ''.join(out)


lit_re = re.compile(r'"((?:[^"\\\n]|\\.)*)"|\'((?:[^\'\\\n]|\\.)*)\'')
esc_re = re.compile(r'\\(u[0-9a-fA-F]{4}|x[0-9a-fA-F]{1,2}|[0-7]{1,3}|.)')


def decode_literal(body):
    """vrati seznam kodovych bodu z tela literalu (UTF-8 bajty z \\x/oktalu se slepi a dekoduji)."""
    raw = bytearray()
    cps = set()
    i = 0
    while i < len(body):
        c = body[i]
        if c == '\\':
            m = esc_re.match(body, i)
            e = m.group(1)
            if e[0] == 'u': cps.add(int(e[1:], 16))
            elif e[0] == 'x': raw.append(int(e[1:], 16) & 0xFF)
            elif e[0].isdigit(): raw.append(int(e, 8) & 0xFF)
            else: raw.append(ord({'n': '\n', 't': '\t', 'r': '\r'}.get(e, e)) & 0xFF)
            i = m.end()
        else:
            raw.extend(c.encode('utf-8'))
            i += 1
    cps.update(ord(ch) for ch in raw.decode('utf-8', 'replace'))
    return cps


used = collections.Counter()
for f in SRC:
    try:
        s = open(f, encoding='utf-8', errors='replace').read()
    except OSError:
        continue
    s = strip_comments(s)
    for m in lit_re.finditer(s):
        body = m.group(1) if m.group(1) is not None else m.group(2)
        for cp in decode_literal(body):
            used[cp] += 1

# ASCII 0x20-0x7E nechavame cele (format, dynamicke retezce); kontrolni znaky ignorujeme.
keep_always = set(range(0x20, 0x7F))
import os as _os
_mode = _os.environ.get('KEEP', 'used')
_cz = [0xC1,0x10C,0x10E,0xC9,0x11A,0xCD,0x147,0xD3,0x158,0x160,0x164,0xDA,0x16E,0xDD,0x17D,0xE1,0x10D,0x10F,0xE9,0x11B,0xED,0x148,0xF3,0x159,0x161,0x165,0xFA,0x16F,0xFD,0x17E]
if _mode in ('cz', 'latin1'): keep_always |= set(_cz)
if _mode == 'latin1': keep_always |= set(range(0xA0, 0x100))
if _mode == 'k4safe':
    # krok 4 zakazan: zachovat vse mimo Latin Extended-A (U+0100..U+017F); z nej jen cestina
    keep_always |= set(_cz)
    keep_always |= set(range(0xA0, 0x100)) | set(range(0x391, 0x3CA)) | set(range(0x2070, 0x20A0)) | set(range(0x2190, 0x219A))
    keep_always |= {0x2022, 0x2261, 0x25B6, 0x25B7, 0x25CF}
nonascii_used = sorted(cp for cp in used if cp > 0x7E)
print('nepouzitych/pouzitych ne-ASCII kodovych bodu ve zdrojich:', len(nonascii_used))
print('pouzite ne-ASCII: ' + ' '.join('U+%04X' % c for c in nonascii_used))
print()

glyph_re = re.compile(r'\{(\d+),\s*(\d+),\s*(\d+),\s*(\d+),\s*(-?\d+),\s*(-?\d+),\s*(\d+),\s*(\d+)\}')
REC = 10    # sizeof(prim_glyph_t)
bmp_re = re.compile(r'_bmp\[\]\s*=\s*\{(.*?)\};', re.S)
tot_saved = 0
tot_font = 0
rows = []
for ff in FONTS:
    name = os.path.basename(ff)[:-2]
    s = open(ff, encoding='utf-8').read()
    nbmp = len(re.findall(r'0x[0-9a-fA-F]{2}', bmp_re.search(s).group(1)))
    gl = [tuple(int(x) for x in m.groups()) for m in glyph_re.finditer(s)]
    if not gl:
        sys.exit('%s: tabulka znaku nema cekany zapis (8 poli) -- uprav glyph_re' % name)
    if len(gl) < 200:
        rows.append((name, len(gl), 0, nbmp + REC * len(gl), 0))
        tot_font += nbmp + REC * len(gl)
        continue  # subsety neresime
    saved = 0
    unused = 0
    for g in gl:
        cp = g[0]
        if cp in keep_always or cp in used:
            continue
        unused += 1
        saved += (g[2] * g[3] + 1) // 2 + REC  # vlastni dil + zaznam tabulky (horni odhad)
    rows.append((name, len(gl), unused, nbmp + REC * len(gl), saved))
    tot_saved += saved
    tot_font += nbmp + REC * len(gl)

print('%-18s %6s %8s %10s %10s' % ('font', 'glyfu', 'nepouz.', 'flash [B]', 'usetri [B]'))
for r in rows:
    print('%-18s %6d %8d %10d %10d' % r)
print()
print('fonty celkem %.1f kB, nepouzite glyfy plnych fontu = %.1f kB (%.0f %%)' % (tot_font / 1024, tot_saved / 1024, 100.0 * tot_saved / tot_font))
