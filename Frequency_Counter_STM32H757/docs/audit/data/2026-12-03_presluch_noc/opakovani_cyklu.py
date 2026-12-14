import csv, re, sys
import numpy as np
OUT, DIR = sys.argv[1], sys.argv[2]
anc = []
for ln in open(OUT, encoding='utf-8', errors='replace'):
    m = re.match(r'kotva (\d+\.\d+)\s+intervalu \d+: stredni ([0-9.]+) s', ln)
    if m: anc.append((float(m.group(1)), float(m.group(2)) * 1e9))
t0 = anc[0][0]; un = [anc[0][1]]
for i in range(1, len(anc)):
    pred = un[-1] - 0.1 * (anc[i][0] - anc[i-1][0]); un.append(anc[i][1] + 100 * round((pred - anc[i][1]) / 100))
T = np.array([a[0] - t0 for a in anc]); r, d0 = np.polyfit(T, np.array(un), 1)

H = {}
for h in range(1, 11):
    tt, sq, fa, fb = [], [], [], []
    for x in csv.DictReader(open('%s/h%d/ab.csv' % (DIR, h))):
        if x['signal_lost'] == 'True': continue
        tt.append(float(x['t_unix'])); sq.append(int(x['seq'])); fa.append(float(x['f_primary'])); fb.append(float(x['f_secondary']))
    tt, sq, fa, fb = map(np.array, (tt, sq, fa, fb))
    ea = (fa / 10000000.041 - 1) * 0.25e12; eb = (fb / 10000000.042 - 1) * 0.25e12
    H[h] = (np.mod(d0 + r * (tt - t0), 100), sq, ea - ea.mean(), eb - eb.mean())
    gaps = np.diff(sq); print('h%d seq %d..%d mezery %s' % (h, sq[0], sq[-1], np.unique(gaps[gaps != 1])[:8]))

def phase(sq, step, h):
    return np.mod(step * sq, 10.0)

def run(dmod, dbw, pbw, stepA, stepB, label):
    nd = int(dmod / dbw); npb = int(10 / pbw)
    for ch, step, col in (('A', stepA, 2), ('B', stepB, 3)):
        S = np.zeros((nd, npb)); N = np.zeros((nd, npb))
        for h in (1, 3, 5, 7, 9):
            d, sq, *e = H[h]; e = e[col - 2]
            i = (np.mod(d, dmod) / dbw).astype(int) % nd; j = (phase(sq, step, h) / pbw).astype(int) % npb
            np.add.at(S, (i, j), e); np.add.at(N, (i, j), 1)
        tab = np.where(N > 0, S / np.maximum(N, 1), 0)
        v0 = v1 = 0; n = 0
        for h in (2, 4, 6, 8, 10):
            d, sq, *e = H[h]; e = e[col - 2]
            i = (np.mod(d, dmod) / dbw).astype(int) % nd; j = (phase(sq, step, h) / pbw).astype(int) % npb
            c = e - tab[i, j]
            v0 += (e ** 2).sum(); v1 += (c ** 2).sum(); n += len(e)
        print('%-28s %s: sigma bez %.1f ps -> s tabulkou %.1f ps  (bunek %d, oken/bunku %.1f)' % (label, ch, np.sqrt(v0 / n), np.sqrt(v1 / n), nd * npb, N.mean()))

# krok faze na okno: A 0.041 Hz -> 1.025 ns, B 0.042 Hz -> 1.050 ns (mod 10 ns takt)
run(100, 0.5, 10, 1.025, 1.05, 'jen odstup 0.5 ns')
run(100, 0.5, 0.5, 1.025, 1.05, 'odstup 0.5 x faze 0.5 ns')
run(100, 1.0, 0.5, 1.025, 1.05, 'odstup 1 x faze 0.5 ns')
run(10, 0.25, 0.5, 1.025, 1.05, 'odstup mod10 0.25 x faze 0.5')
for st in (1.0123, 1.0377):
    run(100, 0.5, 0.5, st, st, 'kontrola krok %.4f' % st)
# cyklus 4000 oken: tabulka podle seq mod P (lichy -> sudy hodiny)
for P in (4000, 3999, 4001, 2000):
    for ch, col in (('A', 2), ('B', 3)):
        S = np.zeros(P); N = np.zeros(P)
        for h in (1, 3, 5, 7, 9):
            d, sq, *e = H[h]; np.add.at(S, sq % P, e[col - 2]); np.add.at(N, sq % P, 1)
        tab = S / np.maximum(N, 1)
        v0 = v1 = n = 0
        for h in (2, 4, 6, 8, 10):
            d, sq, *e = H[h]; e = e[col - 2]; c = e - tab[sq % P]
            v0 += (e ** 2).sum(); v1 += (c ** 2).sum(); n += len(e)
        # sum odhadu tabulky (prumer z ~18 oken) se pricita: odecti ho
        s1 = np.sqrt(v1 / n)
        print('seq mod %d %s: %.1f -> %.1f ps (oken/bunku %.1f, bez sumu tabulky ~%.1f ps)'
              % (P, ch, np.sqrt(v0 / n), s1, N.mean(), s1 / np.sqrt(1 + 1 / N.mean())))
