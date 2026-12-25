"""#408/#267: poloha nejsirsich binu kalibrace TDC v periode taktu (10 ns). Vstup = vystup UART `tdc hist` (k;A;B).
Sirka binu = podil hran x 10 000 ps; poloha = kumulativni soucet od kodu 0 (a doplnek 10 ns - konec binu, smer neznamy).
Dil fazove tabulky `fpga lin` = 156,25 ps (64 dilu). Pouziti: python r_tdchist.py <soubor>"""
import sys

rows = []
for ln in open(sys.argv[1], encoding='utf-8', errors='replace'):
    p = ln.strip().split(';')
    if len(p) == 3 and p[0].isdigit():
        rows.append((int(p[0]), int(p[1]), int(p[2])))
for ci, nm in ((1, 'A'), (2, 'B')):
    tot = sum(r[ci] for r in rows)
    cum, bins = 0.0, []
    for r in rows:
        w = r[ci] / tot * 10000.0
        bins.append((w, r[0], cum, cum + w))
        cum += w
    print('kanal %s: hran %d, kodu %d' % (nm, tot, sum(1 for r in rows if r[ci])))
    for w, k, a, b in sorted(bins, reverse=True)[:5]:
        print('  kod %3d: %5.0f ps, od %5.0f do %5.0f ps (dil %4.1f-%4.1f); doplnek %5.0f-%5.0f ps (dil %4.1f-%4.1f)'
              % (k, w, a, b, a / 156.25, b / 156.25, 10000 - b, 10000 - a, (10000 - b) / 156.25, (10000 - a) / 156.25))
