import csv, re, sys, math, statistics as st
import numpy as np

OUT = sys.argv[1]          # vystup ulohy (kotvy)
DIR = sys.argv[2]          # noc_logs/ab_20261202_v43_noc

# --- kotvy odstupu A->B
anc = []
for ln in open(OUT, encoding='utf-8', errors='replace'):
    m = re.match(r'kotva (\d+\.\d+)\s+intervalu \d+: stredni ([0-9.]+) s', ln)
    if m:
        anc.append((float(m.group(1)), float(m.group(2)) * 1e9))
t0 = anc[0][0]
# rozbaleni s nominalni rychlosti -0.1 ns/s
un = [anc[0][1]]
for i in range(1, len(anc)):
    dt = anc[i][0] - anc[i-1][0]
    pred = un[-1] - 0.1 * dt
    k = round((pred - anc[i][1]) / 100.0)
    un.append(anc[i][1] + 100.0 * k)
T = np.array([a[0] - t0 for a in anc]); D = np.array(un)
r, d0 = np.polyfit(T, D, 1)
res = D - (d0 + r * T)
print('kotvy %d, rychlost %.6f ns/s, rezidua rms %.3f ns, max %.3f ns' % (len(anc), r, res.std(), abs(res).max()))

def dof(t):
    return np.mod(d0 + r * (t - t0), 100.0)

# --- okna
rows = []
for h in range(1, 11):
    fn = '%s/h%d/ab.csv' % (DIR, h)
    with open(fn) as f:
        rd = csv.DictReader(f)
        tt, sq, fa, fb, g = [], [], [], [], []
        for x in rd:
            if x['signal_lost'] == 'True':
                continue
            tt.append(float(x['t_unix'])); sq.append(int(x['seq']))
            fa.append(float(x['f_primary'])); fb.append(float(x['f_secondary'])); g.append(int(x['gate_ns']))
    tt = np.array(tt); fa = np.array(fa); fb = np.array(fb); g = np.array(g) * 1e-9; sq = np.array(sq)
    ma, mb = np.median(fa), np.median(fb)
    ea = (fa / ma - 1) * g * 1e12
    eb = (fb / mb - 1) * g * 1e12
    rows.append((h, tt, sq, ea, eb, ma, mb))
    print('h%d oken %d  fA %.6f fB %.6f  sigma A %.1f B %.1f ps' % (h, len(tt), ma, mb, ea.std(), eb.std()))

def mad(v):
    return 1.4826 * np.median(abs(v - np.median(v)))

BW = 0.5
NB = int(100 / BW)
allA = [[] for _ in range(NB)]; allB = [[] for _ in range(NB)]
perh = {}
for (h, tt, sq, ea, eb, ma, mb) in rows:
    d = dof(tt)
    b = (d / BW).astype(int) % NB
    pa = np.full(NB, np.nan); pb = np.full(NB, np.nan)
    for i in range(NB):
        s = b == i
        if s.sum() > 20:
            allA[i].append(ea[s]); allB[i].append(eb[s])
            pa[i] = mad(ea[s]); pb[i] = mad(eb[s])
    perh[h] = (pa, pb)

sA = np.array([mad(np.concatenate(x)) for x in allA])
sB = np.array([mad(np.concatenate(x)) for x in allB])
sdA = np.array([np.concatenate(x).std() for x in allA])
sdB = np.array([np.concatenate(x).std() for x in allB])
mA = np.array([np.concatenate(x).mean() for x in allA])
mB = np.array([np.concatenate(x).mean() for x in allB])
nA = np.array([len(np.concatenate(x)) for x in allA])

with open(DIR + '/mapa_0p5ns.csv', 'w') as f:
    f.write('d_ns,n,sigmaA_mad_ps,sigmaB_mad_ps,stdA_ps,stdB_ps,meanA_ps,meanB_ps\n')
    for i in range(NB):
        f.write('%.2f,%d,%.2f,%.2f,%.2f,%.2f,%.3f,%.3f\n' % ((i + .5) * BW, nA[i], sA[i], sB[i], sdA[i], sdB[i], mA[i], mB[i]))

print('\nbinu %d, oken/bin %d..%d' % (NB, nA.min(), nA.max()))
print('d[ns]  sA   sB   (MAD, po 2 ns)')
for i in range(0, NB, 4):
    print('%5.1f %5.1f %5.1f   mean A %+5.2f B %+5.2f' % ((i + .5) * BW, sA[i], sB[i], mA[i], mB[i]))

# opakovatelnost: hodiny 1-5 vs 6-10
H1 = np.nanmean([perh[h][0] for h in range(1, 6)], axis=0); H2 = np.nanmean([perh[h][0] for h in range(6, 11)], axis=0)
G1 = np.nanmean([perh[h][1] for h in range(1, 6)], axis=0); G2 = np.nanmean([perh[h][1] for h in range(6, 11)], axis=0)
print('\nopakovatelnost (h1-5 vs h6-10): A korelace %.3f, rms rozdil %.1f ps; B korelace %.3f, rms rozdil %.1f ps'
      % (np.corrcoef(H1, H2)[0, 1], np.sqrt(np.nanmean((H1 - H2) ** 2)), np.corrcoef(G1, G2)[0, 1], np.sqrt(np.nanmean((G1 - G2) ** 2))))
# hladkost: rozdil sousednich binu vs ocekavany sum odhadu
for nm, s, n in (('A', sA, nA), ('B', sB, nA)):
    dd = np.diff(np.append(s, s[0]))
    noise = s * 1.65 / np.sqrt(2 * n) * math.sqrt(2)   # MAD sigma: rel chyba ~1.65/sqrt(2n)
    print('hladkost %s: rms skok sousednich binu %.2f ps, ocekavany z sumu %.2f ps, max skok %.1f ps' % (nm, dd.std(), noise.mean(), abs(dd).max()))

# autokorelace chyby okna (zjisti, zda chyba zavisi na rychle promenne - fazi vuci taktu)
for (h, tt, sq, ea, eb, ma, mb) in rows[:1]:
    for nm, e in (('A', ea), ('B', eb)):
        e = e - e.mean()
        ac = [np.corrcoef(e[:-k], e[k:])[0, 1] for k in range(1, 25)]
        print('autokorelace %s h1 lag1..24: ' % nm + ' '.join('%+.2f' % a for a in ac))
