"""Kde lezi zbytek: (1) urcitost v hodine (seq mod 4000, sude/liche cykly), (2) 1D e(a) s jemnymi biny v hodine,
(3) zbytek po hrube 2D tabulce podle odstupu d (jemne) a podle a_A, a_B (jemne).
Pouziti: r_resid.py <adresar> <posuny A> <d0.npy>"""
import sys, runpy
import numpy as np
sys.argv = [sys.argv[0]] + sys.argv[1:]
g = runpy.run_path(sys.argv[0].replace('r_resid.py', 'r_fit2d.py'), run_name='lib')
H, W, cells, ok, train, KA = g['H'], g['W'], g['cells'], g['ok'], g['train'], g['KA']

def rms(v): return float(np.sqrt(np.mean(v ** 2)))

for ch in 'AB':
    print('\n=== kanal %s ===' % ch)
    # (1) seq mod 4000 v hodine
    for h in range(1, 11):
        e = H[h]['e'][ch]; m = ok(e); w = np.arange(len(e)); e = e[m]; w = w[m]
        cyc = (w // 4000) % 2; P = w % 4000
        out = []
        for c in (0, 1):
            S = np.bincount(P[cyc == c], e[cyc == c], 4000); N = np.bincount(P[cyc == c], None, 4000)
            t = np.where(N > 0, S / np.maximum(N, 1), 0); r = e[cyc != c] - t[P[cyc != c]]
            out.append((r ** 2).sum())
        # 1D jemne: biny 0.025 / 0.05 v hodine, krizove
        res1 = []
        for ab in (0.1, 0.05, 0.025):
            c, n = cells(h, ch, ab, None); c = c[m]; cv = 0
            for half in (0, 1):
                A = np.zeros((n, n)); b = np.zeros(n); sel = cyc == half
                for k1 in range(10):
                    np.add.at(b, c[sel, k1], W[k1] * e[sel])
                    for k2 in range(10): np.add.at(A, (c[sel, k1], c[sel, k2]), W[k1] * W[k2])
                x = np.linalg.solve(A + 3.0 * np.eye(n), b)
                p = (x[c[~sel]] * W).sum(1); cv += ((e[~sel] - p) ** 2).sum()
            res1.append(np.sqrt(cv / len(e)))
        print('h%-2d sigma %5.1f | seq mod 4000 (krizove) %5.1f | 1D e(a) krizove biny 0.1/0.05/0.025: %s' % (
            h, rms(e), np.sqrt(sum(out) / len(e)), ' '.join('%5.1f' % v for v in res1)))
    # (3) zbytek po hrube 2D (0.2 x d2) fitu ze vsech hodin, rozlozeni podle d a a
    x = train(range(1, 11), ch, 0.2, 2.0, 3.0)
    R, D, AA, AB = [], [], [], []
    for h in range(1, 11):
        c, _ = cells(h, ch, 0.2, 2.0); e = H[h]['e'][ch]; m = ok(e)
        r = e[m] - (x[c[m]] * W).sum(1)
        R.append(r); D.append(H[h]['d'][m, 5]); AA.append(H[h]['a']['A'][m, 5]); AB.append(H[h]['a']['B'][m, 5])
    R = np.concatenate(R); D = np.concatenate(D); AA = np.concatenate(AA); AB = np.concatenate(AB)
    print('zbytek po 2D (a0.2 x d2), vse: %.1f ps' % rms(R))
    for nm, v, P, bw in (('d', D, 100.0, 2.0), ('a_A', AA, 10.0, 0.5), ('a_B', AB, 10.0, 0.5)):
        idx = (v / bw).astype(int)
        s = [rms(R[idx == i]) if np.any(idx == i) else 0 for i in range(int(P / bw))]
        print('  rms zbytku podle %-3s (kos %.1f ns): %s' % (nm, bw, ' '.join('%.0f' % q for q in s)))
