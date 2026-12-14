import csv, re, sys
import numpy as np
OUT, DIR = sys.argv[1], sys.argv[2]
KA = [41, 43, 47, 53, 37] * 2

# --- parse ev blocks
blocks = []; cur = None
for ln in open(OUT, encoding='utf-8', errors='replace'):
    m = re.match(r'ev (\d+\.\d+)', ln)
    if m:
        cur = {'u': float(m.group(1)), 'A': [], 'B': []}; blocks.append(cur); continue
    m = re.search(r'ev\|\s+([AB]) souhrn seg (\d+)\s+t ([0-9.]+) s .*N (\d+)', ln)
    if m and cur is not None:
        cur[m.group(1)].append((int(m.group(2)), float(m.group(3)), int(m.group(4))))
print('ev bloku', len(blocks))

def amod(t, P=10.0):
    # t [s] -> ns mod P, presne pres celociselnou cast
    ps = round(t * 1e12)
    return (ps % int(P * 1000)) / 1000.0

for i, b in enumerate(blocks):
    for ch in 'AB':
        s = np.array([x[0] for x in b[ch]]); t = np.array([x[1] for x in b[ch]])
        if len(s) < 3: print(i, ch, 'malo'); continue
        # posun hrany vuci mrizce: unwrap mod 100 ns
        ps = np.array([round(x * 1e12) for x in t])
        off = (ps - ps[0]) - (s - s[0]) * 25_000_000_000  # ps vs 25 ms mrizka
        sl = np.polyfit(s - s[0], off, 1)[0]
        print('blok %2d %s seg %5d..%5d  t0 %.6f  a0 %.3f ns  sklon %.2f ps/seg  rez %.1f ps' % (
            i, ch, s[0], s[-1], t[0], amod(t[0]), sl, np.std(off - np.polyval(np.polyfit(s - s[0], off, 1), s - s[0]))))

# --- ab.csv: stredni kmitocet, seq vs unix
for h in range(1, 11):
    rows = list(csv.DictReader(open('%s/h%d/ab.csv' % (DIR, h))))
    sq = np.array([int(r['seq']) for r in rows]); tu = np.array([float(r['t_unix']) for r in rows])
    fa = np.array([float(r['f_primary']) for r in rows]); fb = np.array([float(r['f_secondary']) for r in rows])
    g = np.diff(sq)
    off = np.median(tu - 0.25 * sq)
    print('h%d kA %d seq %d..%d mezery %s  fA-1e7 %.5f mHz  fB-1e7 %.5f mHz  u-0.25seq med %.3f (min %.3f)' % (
        h, KA[h-1], sq[0], sq[-1], np.unique(g[g != 1])[:5], (fa.mean() - 1e7) * 1e3, (fb.mean() - 1e7) * 1e3,
        off, np.min(tu - 0.25 * sq)))
