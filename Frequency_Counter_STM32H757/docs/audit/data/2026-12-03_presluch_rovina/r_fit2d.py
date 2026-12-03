"""Tabulka chyby HRANY e(a, d) (a = faze hrany vuci taktu 10 ns, d = odstup A->B mod 100 ns) z chyb oken.
Okno = LSQ sklonu pres 10 segmentu: E_w = sum_k w_k e(a_j, d_j), j = 10w + k.
Souradnice hodiny h: a_A(j) = thA_h - 0.0025 kA j, d(j) = d0_h - 0.0025 j, a_B = a_A + d.
thA_h z posunu 1D tabulek (r_fit1d), d0_h z kotev (r_anchor). Test: vynechany par (obe jeho hodiny).
Pouziti: r_fit2d.py <adresar> <e1d posuny A (10 cisel, ns, oddelene carkou)> <d0.npy>"""
import csv, sys
import numpy as np
DIR = sys.argv[1]
SA = np.array([float(x) for x in sys.argv[2].split(',')])
D0 = np.load(sys.argv[3])
KA = [41, 43, 47, 53, 37] * 2
W = -(np.arange(10) - 4.5) * 10 / 82.5

H = {}
for h in range(1, 11):
    sq, fa, fb = [], [], []
    for x in csv.DictReader(open('%s/h%d/ab.csv' % (DIR, h))):
        if x['signal_lost'] == 'True': continue
        sq.append(int(x['seq'])); fa.append(float(x['f_primary'])); fb.append(float(x['f_secondary']))
    sq = np.array(sq); fa = np.array(fa); fb = np.array(fb)
    ka = KA[h - 1]; kb = ka + 1
    ea = (fa / (1e7 + ka * 1e-3) - 1) * 0.25e12; eb = (fb / (1e7 + kb * 1e-3) - 1) * 0.25e12
    j = 10 * (sq - sq[0])[:, None] + np.arange(10)[None, :]
    aA = np.mod(-SA[h - 1] - 0.0025 * ka * j, 10.0)
    d = np.mod(D0[h - 1] - 0.0025 * j, 100.0)
    aB = np.mod(aA + d, 10.0)
    H[h] = dict(e={'A': ea - np.median(ea), 'B': eb - np.median(eb)}, a={'A': aA, 'B': aB}, d=d)

def cells(h, ch, ab, db):
    """index bunky pro kazdy segment (okna x 10); db = None -> jen a"""
    na = int(round(10 / ab)); ia = (H[h]['a'][ch] / ab).astype(int) % na
    if db is None: return ia, na
    nd = int(round(100 / db)); idd = (H[h]['d'] / db).astype(int) % nd
    return ia * nd + idd, na * nd

def ok(e):
    m = np.median(e); s = 1.4826 * np.median(abs(e - m)); return abs(e - m) < 6 * s

def train(hours, ch, ab, db, lam):
    n = cells(1, ch, ab, db)[1]
    A = np.zeros((n, n)); b = np.zeros(n)
    for h in hours:
        c, _ = cells(h, ch, ab, db); e = H[h]['e'][ch]; m = ok(e); c = c[m]; e = e[m]
        for k1 in range(10):
            np.add.at(b, c[:, k1], W[k1] * e)
            for k2 in range(10):
                np.add.at(A, (c[:, k1], c[:, k2]), W[k1] * W[k2])
    A += lam * np.eye(n)
    return np.linalg.solve(A, b)

def evalh(h, ch, ab, db, x):
    c, _ = cells(h, ch, ab, db); e = H[h]['e'][ch]; m = ok(e); c = c[m]; e = e[m]
    p = (x[c] * W[None, :]).sum(1)
    return np.sqrt(np.mean(e ** 2)), np.sqrt(np.mean((e - p) ** 2)), len(e)

CFG = [(0.1, None, 1.0), (0.1, 10.0, 3.0), (0.2, 4.0, 3.0), (0.1, 4.0, 3.0), (0.2, 2.0, 3.0)]
for ch in ('AB' if __name__ == '__main__' else ''):
    print('\n=== kanal %s: vynechany par (obe hodiny), sigma okna [ps] ===' % ch)
    print('par   bez  ' + '  '.join('a%.1f/%s' % (ab, ('d%g' % db) if db else '-') for ab, db, _ in CFG) + '   (in-sample vsech 10 h)')
    tot0 = 0; tot = np.zeros(len(CFG)); nn = 0
    for p in range(5):
        test = [p + 1, p + 6]; tr = [h for h in range(1, 11) if h not in test]
        out = []
        for ab, db, lam in CFG:
            x = train(tr, ch, ab, db, lam)
            s0 = s1 = n = 0
            for h in test:
                a0, a1, nh = evalh(h, ch, ab, db, x); s0 += a0 ** 2 * nh; s1 += a1 ** 2 * nh; n += nh
            out.append(np.sqrt(s1 / n))
        tot0 += s0; tot += np.array(out) ** 2 * n; nn += n
        print('k%d  %5.1f  ' % (KA[p], np.sqrt(s0 / n)) + '  '.join('%8.1f' % v for v in out))
    print('vse %5.1f  ' % np.sqrt(tot0 / nn) + '  '.join('%8.1f' % v for v in np.sqrt(tot / nn)))
    # in-sample (horni mez toho, co tabulka umi pri dane jemnosti)
    ins = []
    for ab, db, lam in CFG:
        x = train(range(1, 11), ch, ab, db, lam); s1 = n = 0
        for h in range(1, 11):
            a0, a1, nh = evalh(h, ch, ab, db, x); s1 += a1 ** 2 * nh; n += nh
        ins.append(np.sqrt(s1 / n))
    print('in-sample    ' + '  '.join('%8.1f' % v for v in ins))
