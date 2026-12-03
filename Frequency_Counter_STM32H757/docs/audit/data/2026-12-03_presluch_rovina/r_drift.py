"""Stalost tabulky v case: tabulka podle seq mod 4000 z jedne hodiny proti ostatnim hodinam TEHOZ behu.
Noc 2026-12-02 (generator se neprepinal) a dnesni hodiny podle paru (mezi nimi preprogramovani).
Pouziti: r_drift.py <adresar> <kA ... po hodinach (carkou)> [<posuny seq mezi hodinami se stejnym parem: auto>]"""
import csv, sys
import numpy as np
DIR = sys.argv[1]; KA = [int(x) for x in sys.argv[2].split(',')]
T = {}; R = {}
for h in range(1, 11):
    sq, fa, fb = [], [], []
    for x in csv.DictReader(open('%s/h%d/ab.csv' % (DIR, h))):
        if x['signal_lost'] == 'True': continue
        sq.append(int(x['seq'])); fa.append(float(x['f_primary'])); fb.append(float(x['f_secondary']))
    sq = np.array(sq)
    for ch, f, k in (('A', np.array(fa), KA[h - 1]), ('B', np.array(fb), KA[h - 1] + 1)):
        e = (f / (1e7 + k * 1e-3) - 1) * 0.25e12; e -= np.median(e)
        m = abs(e) < 6 * 1.4826 * np.median(abs(e)); i = sq[m] % 4000
        S = np.bincount(i, e[m], 4000); N = np.bincount(i, None, 4000)
        T[ch, h] = (np.where(N > 0, S / np.maximum(N, 1), np.nan), N); R[ch, h] = (i, e[m], sq[m])
for ch in 'AB':
    print('=== kanal %s: korelace tabulek (seq mod 4000, bez posunu) a sigma hodiny h s tabulkou hodiny g ===' % ch)
    hs = list(range(1, 11))
    for h in hs:
        line = []
        for g in hs:
            if KA[g - 1] != KA[h - 1] or g == h: line.append('   -  '); continue
            a, _ = T[ch, g]; b, _ = T[ch, h]; ok = ~np.isnan(a) & ~np.isnan(b)
            c = np.corrcoef(a[ok], b[ok])[0, 1]
            i, e, s = R[ch, h]; r = e - np.nan_to_num(a[i])
            line.append('%.2f/%2.0f' % (c, np.sqrt(np.mean(r ** 2))))
        i, e, s = R[ch, h]
        # uvnitr hodiny: prvni cyklus proti poslednimu (stejna hodina, ~45 min)
        c0 = (s - s[0]) // 4000; P = s % 4000
        t0 = np.bincount(P[c0 == 0], e[c0 == 0], 4000) / np.maximum(np.bincount(P[c0 == 0], None, 4000), 1)
        sel = c0 == c0.max(); r = e[sel] - t0[P[sel]]
        print('h%-2d sigma %4.1f | cyklus 1 -> posledni %4.1f | ' % (h, np.sqrt(np.mean(e ** 2)), np.sqrt(np.mean(r ** 2))) + ' '.join(line))
