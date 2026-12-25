"""Odstup A->B (d, ns) na zacatku kazde hodiny z kotev `fpga ab` + kontrola proti posunum 1D tabulek.
Pouziti: r_anchor.py <vystup ulohy> <adresar> <e1d posuny: sA,sB po hodinach jako text 'a1,..;b1,..'>"""
import csv, re, sys
import numpy as np
OUT, DIR = sys.argv[1], sys.argv[2]
LAT = float(sys.argv[3]) if len(sys.argv) > 3 else 4.5   # stred sberu intervalu pred casem kotvy [s]
anc = []; hstart = {}
for ln in open(OUT, encoding='utf-8', errors='replace'):
    m = re.match(r'kotva (\d+\.\d+)\s+intervalu \d+: stredni ([0-9.]+) s', ln)
    if m: anc.append((float(m.group(1)) - LAT, float(m.group(2)) * 1e9))
    m = re.match(r'== hodina (\d+) start \S+ (\d+)', ln)
    if m: hstart[int(m.group(1))] = len(anc)
anc = np.array(anc)
# kotvy patri hodine h: 2 pred (indexy hstart-2, hstart-1) a 1 po (hstart)
D0 = {}
for h in range(1, 11):
    i = hstart[h]; A = anc[i - 2:i + 1]
    rows = list(csv.DictReader(open('%s/h%d/ab.csv' % (DIR, h))))
    sq = np.array([int(r['seq']) for r in rows]); tu = np.array([float(r['t_unix']) for r in rows])
    off = np.median(tu - 0.25 * sq)
    u0 = off + 0.25 * sq[0]           # (prichozi) cas prvniho okna
    # rozbal kotvy s nominalni rychlosti -0.1 ns/s od prvni
    un = [A[0, 1]]
    for k in range(1, 3):
        pred = un[0] - 0.1 * (A[k, 0] - A[0, 0]); un.append(A[k, 1] + 100 * round((pred - A[k, 1]) / 100))
    un = np.array(un)
    r_fit = np.polyfit(A[:, 0] - A[0, 0], un, 1)[0]
    # d v case u0 z nominalni rychlosti (prumer pres kotvy)
    d0 = np.mean(un - 0.1 * (u0 - A[:, 0])) % 100
    res = (un - 0.1 * (u0 - A[:, 0])) - np.mean(un - 0.1 * (u0 - A[:, 0]))
    D0[h] = d0
    print('h%-2d d(prvni okno) %7.3f ns   rezidua kotev %s ns   rychlost z kotev %.6f ns/s' % (
        h, d0, ' '.join('%+.3f' % x for x in res), r_fit))
np.save(sys.argv[4] if len(sys.argv) > 4 else 'd0.npy', np.array([D0[h] for h in range(1, 11)]))
