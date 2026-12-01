"""Krizovy test tabulky chyby TDC mezi dvema behy (2026-12-01, priprava SW korekce faze, STATUS #347 bod 3).

Otazka: kdyz se tabulka E(faze) zmeri v behu 1, opravi chybu okna v behu 2? Mezi behy muze byt `tdc cal`
(nova kalibrace z ring oscilatoru) nebo power-cyklus. Pouziva stejny model jako tdc_gensweep.py (Fourierova rada,
chyba okna = sum ci * E(faze segmentu i)), ale faze oken pocita od SPOLECNEHO pocatku (seq prvniho okna behu 1):
v jedne relaci (bez restartu desky, generator se nemeni) faze okna n je fi0 + n * sweep pro oba behy, takze tabulku
z behu 1 jde pouzit na behu 2 BEZ ladeneho posunu. Po power-cyklu spojitost faze neplati -> --shift hleda posun.

Vystup pro kazdy kanal (sigma = MAD chyby okna [ps]):
  - surova chyba behu 2,
  - "self": tabulka z nahodne poloviny behu 2, test na druhe polovine (tolik by dala korekce, kdyby byla tabulka cerstva),
  - "cross": tabulka z behu 1 na behu 2, posun 0 (poctive), a s nejlepsim posunem (diagnostika),
  - totez jen pro slozku periodickou v taktu 10 ns (k nasobek 10) a jen pro slozku vazanou na 100 ns (ostatni k).

Pouziti:  python -I tdc_crossrun.py <ab1.csv> <ab2.csv> --a P1 P2 P3 R [--b P1 P2 P3 R] [--P 100000] [--K 130] [--shift]
  --shift  hleda nejlepsi posun fazi behu 2 proti behu 1 (po power-cyklu, nebo kdyz `tdc cal` zastavil pocitani oken)
K drz pod slepou harmonickou (L-0250): pri 102,5 ps/segment a P 100 ns je slepe k = 140 (K 130 je v poradku).
"""
import argparse, csv, math
from fractions import Fraction
import numpy as np

NSEG = 10
ci = 10.0 * (np.arange(NSEG) - 4.5) / 82.5          # vahy LSQ (jako tdc_gensweep.py)
VCO = 2200000000


def f_true(p1, p2, p3, r):
    return Fraction(VCO * 128) * p3 / ((p1 + 512) * p3 + p2) / r


def mad(v):
    return 1.4826 * np.median(np.abs(v - np.median(v)))


def num(s):
    try:
        return float(s)
    except (TypeError, ValueError):
        return 0.0


def load(path):
    seq, fa, fb, g = [], [], [], []
    for r in csv.DictReader(open(path)):
        if r['signal_lost'] != 'False':
            continue
        x, y = num(r['f_primary']), num(r['f_secondary'])
        if str(r.get('channel')).strip() in ('1', 'B'):          # f_primary je fyzicky B (viz tdc_gensweep.py)
            x, y = y, x
        if x > 0 and y > 0:
            seq.append(int(r['seq'])); fa.append(x); fb.append(y); g.append(float(r['gate_ns']))
    return np.array(seq), np.array(fa), np.array(fb), np.array(g)


def channel(seq, fm, g, FT, seq_ref):
    n = round(Fraction(100000000) / FT)
    fnom = Fraction(100000000, n)
    rel = float((FT - fnom) / fnom)
    ft = float(FT)
    gate_ps = 250e9                                   # 250 ms = 2,5e11 ps; pevna mrizka 10 x 25 ms (ne namerena `gate_ns`)
    e = (fm - ft) / ft * gate_ps
    sweep = rel * gate_ps
    phs = (seq - seq_ref) * sweep
    frac = (np.arange(NSEG) + 0.5) / NSEG
    phi = phs[:, None] + frac[None, :] * sweep
    return e, phi, sweep


def design(phi, K, P):
    cols = [np.ones(len(phi))]
    for k in range(1, K + 1):
        w = 2 * math.pi * k / P * phi
        cols.append(np.cos(w) @ ci)
        cols.append(np.sin(w) @ ci)
    return np.column_stack(cols)


def kmask(K, sel):
    """Maska sloupcu navrhove matice: sel = 'all' | 'p10' (k nasobek 10) | 'p100' (ostatni k); konstanta nikdy."""
    m = np.zeros(2 * K + 1, bool)
    for k in range(1, K + 1):
        ok = sel == 'all' or (sel == 'p10') == (k % 10 == 0)
        m[2 * k - 1] = m[2 * k] = ok
    return m


def table(coef, K, P, grid, mask):
    E = np.zeros(len(grid))
    for k in range(1, K + 1):
        if mask[2 * k - 1]:
            E += coef[2 * k - 1] * np.cos(2 * math.pi * k / P * grid) + coef[2 * k] * np.sin(2 * math.pi * k / P * grid)
    return E - E.mean()


ap = argparse.ArgumentParser()
ap.add_argument('csv1'); ap.add_argument('csv2')
ap.add_argument('--a', nargs=4, type=int, required=True, metavar=('P1', 'P2', 'P3', 'R'))
ap.add_argument('--b', nargs=4, type=int, metavar=('P1', 'P2', 'P3', 'R'))
ap.add_argument('--P', type=float, default=100000.0)
ap.add_argument('--K', type=int, default=130)
ap.add_argument('--shift', action='store_true')
a = ap.parse_args()
P, K = a.P, a.K

s1, a1, b1, g1 = load(a.csv1)
s2, a2, b2, g2 = load(a.csv2)
seq_ref = s1[0]
FA = f_true(*a.a)
FB = f_true(*(a.b if a.b else a.a))
print('beh 1: %d oken (seq %d..%d), beh 2: %d oken (seq %d..%d), mezera mezi behy %d oken' %
      (len(s1), s1[0], s1[-1], len(s2), s2[0], s2[-1], s2[0] - s1[-1]))
G = int(P / 50)
grid = np.linspace(0, P, G, endpoint=False)

for lab, f1, f2, FT in (('A', a1, a2, FA), ('B', b1, b2, FB)):
    e1, ph1, sw = channel(s1, f1, g1, FT, seq_ref)
    e2, ph2, _ = channel(s2, f2, g2, FT, seq_ref)
    X1 = design(ph1, K, P)
    coef1, *_ = np.linalg.lstsq(X1, e1, rcond=None)
    X2 = design(ph2, K, P)
    coef2, *_ = np.linalg.lstsq(X2, e2, rcond=None)
    tr = np.random.default_rng(7).random(len(e2)) < 0.5
    coef2h, *_ = np.linalg.lstsq(X2[tr], e2[tr], rcond=None)
    print('\n=== kanal %s: pravda %.6f Hz, posun faze %.1f ps/okno, K %d, P %.0f ps ===' % (lab, float(FT), sw, K, P))
    print('  surova chyba okna beh 2: sigma %.1f ps (rms %.1f), stredni %+.2f ps' % (mad(e2), e2.std(), e2.mean()))
    print('  %-26s %8s %8s %8s' % ('model (sigma chyby okna, ps)', 'vse', 'jen 10ns', 'jen 100ns'))
    rows = {}
    for name, coefs, X, y in (('self (pulka behu 2)', coef2h, X2[~tr], e2[~tr]),
                              ('cross, posun 0', coef1, X2, e2)):
        r = []
        for sel in ('all', 'p10', 'p100'):
            m = kmask(K, sel)
            c = np.where(m, coefs, 0.0)
            r.append(mad(y - X @ c - np.median(y - X @ c)))
        rows[name] = r
        print('  %-26s %8.1f %8.1f %8.1f' % (name, *r))
    # tvar tabulek: korelace a rozdil (posun 0)
    for sel, nm in (('all', 'vse'), ('p10', 'jen 10 ns'), ('p100', 'jen 100 ns')):
        m = kmask(K, sel)
        E1, E2 = table(coef1, K, P, grid, m), table(coef2, K, P, grid, m)
        print('  tvar %-10s: rms E1 %.1f, rms E2 %.1f ps, korelace %+.3f, rms rozdilu %.1f ps' %
              (nm, E1.std(), E2.std(), np.corrcoef(E1, E2)[0, 1], (E1 - E2).std()))
    if a.shift:
        E1a, E2a = table(coef1, K, P, grid, kmask(K, 'all')), table(coef2, K, P, grid, kmask(K, 'all'))
        cc = np.fft.irfft(np.fft.rfft(E2a) * np.conj(np.fft.rfft(E1a)), G)      # korelace E2(f) ~ E1(f + s)
        s0 = float(grid[int(np.argmax(cc))])
        s0 = s0 - P if s0 > P / 2 else s0
        best = None
        for s in np.arange(s0 - 600, s0 + 601, 50.0):
            Xs = design(ph2 + s, K, P)
            res = e2 - Xs @ coef1
            v = mad(res - np.median(res))
            if best is None or v < best[0]:
                best = (v, s)
        v, s = best
        Xs = design(ph2 + s, K, P)
        r = []
        for sel in ('all', 'p10', 'p100'):
            c = np.where(kmask(K, sel), coef1, 0.0)
            res = e2 - Xs @ c
            r.append(mad(res - np.median(res)))
        print('  %-26s %8.1f %8.1f %8.1f   (posun %+.0f ps, odhad z korelace %+.0f ps)' % ('cross, nejlepsi posun', *r, s, s0))
