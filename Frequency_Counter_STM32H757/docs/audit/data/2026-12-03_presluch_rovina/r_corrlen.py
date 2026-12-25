"""Korelacni delka chyby okna v rovine (da, dd): kruhova autokorelace tabulky 4000 oken kazde hodiny,
posun L oken = (da = -0.025 k L mod 10, dd = -0.025 L mod 100). Sber pres vsech 10 hodin, kose.
Pouziti: r_corrlen.py <adresar>"""
import csv, sys
import numpy as np
DIR = sys.argv[1]
KA = [41, 43, 47, 53, 37] * 2
def wrap(x, P): return (x + P / 2) % P - P / 2
pts = {'A': [], 'B': []}
for h in range(1, 11):
    sq, fa, fb = [], [], []
    for x in csv.DictReader(open('%s/h%d/ab.csv' % (DIR, h))):
        sq.append(int(x['seq'])); fa.append(float(x['f_primary'])); fb.append(float(x['f_secondary']))
    sq = np.array(sq) - sq[0]
    for ch, f, k in (('A', np.array(fa), KA[h - 1]), ('B', np.array(fb), KA[h - 1] + 1)):
        e = (f / (1e7 + k * 1e-3) - 1) * 0.25e12; e -= np.median(e)
        m = abs(e) < 6 * 1.4826 * np.median(abs(e)); i = sq[m] % 4000
        t = np.bincount(i, e[m], 4000) / np.maximum(np.bincount(i, None, 4000), 1); t -= t.mean()
        ac = np.real(np.fft.ifft(np.abs(np.fft.fft(t)) ** 2)); ac /= ac[0]
        L = np.arange(4000)
        # faze kanalu: A posun k*0.025 na okno; pro B je jeho vlastni faze kB, odstup stejny
        pts[ch].append(np.c_[wrap(-0.025 * k * L, 10), wrap(-0.025 * L, 100), ac])
for ch in 'AB':
    P = np.vstack(pts[ch])
    print('\n=== kanal %s: korelace podle posunu vlastni faze vuci taktu (radky) a odstupu A-B (sloupce) ===' % ch)
    dd_edges = [0, 0.05, 0.15, 0.3, 0.6, 1.0, 2.0, 4.0, 8.0, 50]
    da_edges = [0, 0.05, 0.1, 0.2, 0.3, 0.5, 1.0, 2.0, 5.0]
    print('|da| \\ |dd| ' + ' '.join('%6s' % ('<%g' % x) for x in dd_edges[1:]))
    for a0, a1 in zip(da_edges[:-1], da_edges[1:]):
        row = []
        for d0, d1 in zip(dd_edges[:-1], dd_edges[1:]):
            s = (abs(P[:, 0]) >= a0) & (abs(P[:, 0]) < a1) & (abs(P[:, 1]) >= d0) & (abs(P[:, 1]) < d1) & ~((P[:, 0] == 0) & (P[:, 1] == 0))
            row.append('%6s' % ('%.2f' % P[s, 2].mean() if s.sum() >= 3 else '  .  '))
        print('%4.2f-%4.2f   ' % (a0, a1) + ' '.join(row))
