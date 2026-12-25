"""Porovnani tabulky `fpga lin tab` (64 dilu, ps, z UART vypisu) s tvarem E z oken (tdc_gensweep.py --out, 400 bodu).

Fazova osa oken (od cisla okna) ma libovolny pocatek a muze byt zrcadlena proti fazi znacky v taktu -> hleda se kruhovy
posun i zrcadleni. Vypise korelaci, pomer amplitud (tabulka / okna) a rms rozdilu po srovnani.
Pouziti:  python -I tdc_tabcmp.py <lin_tab.txt> <predpona>   (predpona_A.npy, predpona_B.npy z tdc_gensweep.py --out)
"""
import re, sys
import numpy as np

txt = open(sys.argv[1], encoding='utf-8', errors='replace').read()
rows = re.findall(r'^\s+\d+:((?:\s+[+-]\d+)+)\s*$', txt, re.M)
vals = [int(v) for r in rows for v in r.split()]
assert len(vals) == 128, 'cekam 2 x 64 hodnot, mam %d' % len(vals)
tabs = {'A': np.array(vals[:64], float), 'B': np.array(vals[64:], float)}
for ch in 'AB':
    E = np.load('%s_%s.npy' % (sys.argv[2], ch))
    G = len(E)
    x = (np.arange(64) + 0.5) / 64.0
    g = np.arange(G) / G
    T = np.interp(g, x, tabs[ch], period=1.0)
    T -= T.mean()
    best = None
    for mir in (False, True):
        Tm = T[::-1].copy() if mir else T
        for s in range(G):
            c = np.corrcoef(np.roll(Tm, s), E)[0, 1]
            if best is None or c > best[0]:
                best = (c, s, mir)
    c, s, mir = best
    Tm = np.roll(T[::-1] if mir else T, s)
    k = np.dot(Tm, E) / np.dot(Tm, Tm)
    print('%s: tabulka rms %.1f ps, okna rms %.1f ps | korelace %.3f (posun %d/%d, zrcadleno %s) | okna = %.2f x tabulka, '
          'rms rozdilu (tabulka 1:1) %.1f ps' % (ch, T.std(), E.std(), c, s, G, 'ano' if mir else 'ne', k, np.std(E - Tm)))
