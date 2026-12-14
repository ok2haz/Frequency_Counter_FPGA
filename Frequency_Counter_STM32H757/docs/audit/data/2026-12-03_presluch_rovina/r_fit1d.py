"""Rovina (faze A vuci taktu x odstup A-B), noc 2026-12-03.
Model: chyba okna = LSQ sklonu pres 10 segmentu (teziste), segment j ma fazi hran vuci taktu 10 ns
a_j = theta - 0.0025*k*j [ns] (k = mHz nad 10 MHz). Chyba hrany e(a) se hleda jako tabulka (biny po BW ns).
E_w = sum_k w_k e(a_{10w+k}),  w_k = (k-4.5)*10/82.5 (znamenko se v porovnani vyrusi).
1) fit e_h(a) pro kazdou hodinu zvlast (theta = 0, tj. relativne),
2) zarovnani hodin kruhovou korelaci e_h, 3) prenos tabulky z jine hodiny / jineho paru.
"""
import csv, sys
import numpy as np
DIR = sys.argv[1]
KA = [41, 43, 47, 53, 37] * 2
BW = float(sys.argv[2]) if len(sys.argv) > 2 else 0.05
NB = int(round(10 / BW))
W = (np.arange(10) - 4.5) * 10 / 82.5

H = {}
for h in range(1, 11):
    sq, fa, fb = [], [], []
    for x in csv.DictReader(open('%s/h%d/ab.csv' % (DIR, h))):
        if x['signal_lost'] == 'True': continue
        sq.append(int(x['seq'])); fa.append(float(x['f_primary'])); fb.append(float(x['f_secondary']))
    sq = np.array(sq); fa = np.array(fa); fb = np.array(fb)
    ka = KA[h - 1]; kb = ka + 1
    ea = (fa / (1e7 + ka * 1e-3) - 1) * 0.25e12; eb = (fb / (1e7 + kb * 1e-3) - 1) * 0.25e12
    # odlehle (>6 MAD) ven
    def clean(e):
        m = np.median(e); s = 1.4826 * np.median(abs(e - m)); return (abs(e - m) < 6 * s)
    H[h] = dict(sq=sq - sq[0], ea=ea - np.median(ea), eb=eb - np.median(eb), ka=ka, kb=kb, oka=clean(ea), okb=clean(eb))

def design(sq, k, theta, nb=NB, bw=BW):
    """matice oken x biny: radek = sum_k w_k onehot(bin(a))"""
    j = 10 * sq[:, None] + np.arange(10)[None, :]
    a = np.mod(theta - 0.0025 * k * j, 10.0)
    b = (a / bw).astype(int) % nb
    M = np.zeros((len(sq), nb))
    for kk in range(10):
        np.add.at(M, (np.arange(len(sq)), b[:, kk]), W[kk])
    return M

def fit(M, e, lam=1e-3):
    # nulovy prostor = konstanta (sum w = 0) -> hrebenova regularizace + odecist prumer
    A = M.T @ M + lam * np.eye(M.shape[1]); x = np.linalg.solve(A, M.T @ e)
    return x - x.mean()

def rms(v): return float(np.sqrt(np.mean(v ** 2)))

res = {}
for ch in 'AB':
    print('\n=== kanal %s, biny %.3f ns (%d) ===' % (ch, BW, NB))
    E = {}
    for h in range(1, 11):
        d = H[h]; ok = d['ok' + ch.lower()]; e = d['e' + ch.lower()][ok]; sq = d['sq'][ok]; k = d['k' + ch.lower()]
        M = design(sq, k, 0.0)
        # krizova validace uvnitr hodiny: sude/liche cykly 4000 oken
        cyc = (sq // 2000) % 2
        x0 = fit(M[cyc == 0], e[cyc == 0]); x1 = fit(M[cyc == 1], e[cyc == 1])
        r0 = e[cyc == 1] - M[cyc == 1] @ x0; r1 = e[cyc == 0] - M[cyc == 0] @ x1
        cv = np.sqrt((np.sum(r0 ** 2) + np.sum(r1 ** 2)) / len(e))
        x = fit(M, e); E[h] = x
        print('h%-2d k %d  sigma %.1f ps  -> in-sample %.1f, krizova (pulky) %.1f ps,  e(a) p-p %.0f ps rms %.1f ps' % (
            h, k, rms(e), rms(e - M @ x), cv, np.ptp(x), rms(x)))
    res[ch] = E
    # zarovnani: kruhova korelace tabulek hodin proti h1
    print('posun tabulky (biny po %.3f ns) proti h1 a korelace po zarovnani:' % BW)
    sh = {}
    for h in range(1, 11):
        c = [np.dot(np.roll(E[h], -s), E[1]) for s in range(NB)]
        s = int(np.argmax(c)); sh[h] = s
        cc = np.corrcoef(np.roll(E[h], -s), E[1])[0, 1]
        print('  h%-2d posun %5.2f ns  korelace %.3f' % (h, s * BW, cc))
    res[ch + 'sh'] = sh
    # prenos: tabulka z hodiny g (posunuta) na hodinu h; posun se pro h urci z jeji vlastni tabulky (1 parametr)
    print('prenos tabulky e(a) mezi hodinami (sigma po korekci, ps); radek = cil, sloupec = zdroj:')
    print('      ' + ' '.join('  h%-3d' % g for g in range(1, 11)))
    for h in range(1, 11):
        d = H[h]; ok = d['ok' + ch.lower()]; e = d['e' + ch.lower()][ok]; sq = d['sq'][ok]; k = d['k' + ch.lower()]
        M = design(sq, k, 0.0)
        row = []
        for g in range(1, 11):
            xg = np.roll(E[g], -(sh[g] - sh[h]))   # tabulka g v souradnicich hodiny h
            row.append(rms(e - M @ xg))
        print('h%-2d %4.0f ' % (h, rms(e)) + ' '.join('%6.1f' % v for v in row))
np.save(sys.argv[3] if len(sys.argv) > 3 else 'e1d.npy', np.array([res['A'][h] for h in range(1, 11)] + [res['B'][h] for h in range(1, 11)]))
