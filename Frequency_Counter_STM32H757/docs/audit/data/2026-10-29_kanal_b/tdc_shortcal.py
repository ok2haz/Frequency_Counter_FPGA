"""Jak kratke mereni staci na tabulku chyby TDC (2026-12-01, priprava samokalibrace z generatoru, STATUS #347 bod 3).

Tabulka = jen slozka periodicka v taktu 10 ns (Fourier, P 10 ns, K harmonickych; to je ta, kterou STM zna z jemne
casti casove znacky). Fit z PRVNICH T minut behu 1, test (a) na zbytku behu 1 (tataz kalibrace TDC), (b) na celem
behu 2 (po `tdc cal`, volitelne). Faze oken od seq prvniho okna behu 1 (jedna relace, generator se nemeni).

Pouziti:  python -I tdc_shortcal.py <ab1.csv> [<ab2.csv>] --a P1 P2 P3 R [--K 13] [--min 1 2 5 10 20 30]
Model a vahy LSQ jako tdc_gensweep.py / tdc_crossrun.py. K 13 je pod slepou harmonickou 14 (P 10 ns, 102,5 ps/segment).
"""
import argparse, csv, math
from fractions import Fraction
import numpy as np

NSEG = 10
ci = 10.0 * (np.arange(NSEG) - 4.5) / 82.5
VCO = 2200000000
GATE_PS = 250e9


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
    seq, fa, fb = [], [], []
    for r in csv.DictReader(open(path)):
        if r['signal_lost'] != 'False':
            continue
        x, y = num(r['f_primary']), num(r['f_secondary'])
        if str(r.get('channel')).strip() in ('1', 'B'):
            x, y = y, x
        if x > 0 and y > 0:
            seq.append(int(r['seq'])); fa.append(x); fb.append(y)
    return np.array(seq), np.array(fa), np.array(fb)


def prep(seq, fm, FT, seq_ref):
    n = round(Fraction(100000000) / FT)
    fnom = Fraction(100000000, n)
    sweep = float((FT - fnom) / fnom) * GATE_PS
    e = (fm - float(FT)) / float(FT) * GATE_PS
    phi = ((seq - seq_ref) * sweep)[:, None] + ((np.arange(NSEG) + 0.5) / NSEG)[None, :] * sweep
    return e, phi


def design(phi, K, P):
    cols = [np.ones(len(phi))]
    for k in range(1, K + 1):
        w = 2 * math.pi * k / P * phi
        cols.append(np.cos(w) @ ci)
        cols.append(np.sin(w) @ ci)
    return np.column_stack(cols)


def resid(e, X, coef):
    c = coef.copy(); c[0] = 0.0                      # konstanta (stredni chyba) se neodecita, jen tvar
    r = e - X @ c
    return mad(r - np.median(r))


ap = argparse.ArgumentParser()
ap.add_argument('csv1'); ap.add_argument('csv2', nargs='?')
ap.add_argument('--a', nargs=4, type=int, required=True)
ap.add_argument('--K', type=int, default=13)
ap.add_argument('--P', type=float, default=10000.0)
ap.add_argument('--min', nargs='+', type=float, default=[0.5, 1, 2, 5, 10, 20, 30])
a = ap.parse_args()
FT = f_true(*a.a)
s1, a1, b1 = load(a.csv1)
ref = s1[0]
runs2 = load(a.csv2) if a.csv2 else None
wpm = 240.0                                           # oken za minutu (250 ms)
print('beh 1: %d oken%s; tabulka = slozka 10 ns (P %.0f ps, K %d), sigma = MAD chyby okna [ps]' %
      (len(s1), (', beh 2: %d oken' % len(runs2[0])) if runs2 else '', a.P, a.K))
for lab, f1, idx in (('A', a1, 1), ('B', b1, 2)):
    e1, ph1 = prep(s1, f1, FT, ref)
    X1 = design(ph1, a.K, a.P)
    if runs2:
        e2, ph2 = prep(runs2[0], runs2[idx], FT, ref)
        X2 = design(ph2, a.K, a.P)
    tail = slice(int(30 * wpm), None)                  # spolecny test na behu 1: okna od 30. minuty dal
    print('\n kanal %s: surova sigma beh 1 (od 30 min) %.1f%s' % (lab, mad(e1[tail]),
          ('  beh 2 %.1f' % mad(e2)) if runs2 else ''))
    coef_all, *_ = np.linalg.lstsq(X1, e1, rcond=None)
    print('  %-14s %12s %12s' % ('fit z', 'beh1 >=30min', 'beh 2'))
    for m in a.min:
        nfit = int(m * wpm)
        coef, *_ = np.linalg.lstsq(X1[:nfit], e1[:nfit], rcond=None)
        print('  %5.1f min      %12.1f %12s' % (m, resid(e1[tail], X1[tail], coef),
              ('%.1f' % resid(e2, X2, coef)) if runs2 else '-'))
    print('  %-14s %12.1f %12s' % ('cely beh 1', resid(e1[tail], X1[tail], coef_all),
          ('%.1f' % resid(e2, X2, coef_all)) if runs2 else '-'))
