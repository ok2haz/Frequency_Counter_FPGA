"""Stredni hodnota kmitoctu po konfiguracich (prumer vs median) - ma presluch A-B i stejnosmernou slozku?
Odchylka proti nastavene hodnote generatoru v mHz a 1e-10. Pouziti: r_stred.py <adresar> konfig:fA:fB ..."""
import csv, sys
import numpy as np
DIR = sys.argv[1]
print('%-8s %-2s %8s %10s %10s %10s' % ('konfig', 'k', 'oken', 'prumer mHz', 'median mHz', 'sem mHz'))
for arg in sys.argv[2:]:
    c, fa0, fb0 = arg.split(':')
    fa, fb = [], []
    for x in csv.DictReader(open('%s/%s/ab.csv' % (DIR, c))):
        if x['signal_lost'] == 'True': continue
        p, s = float(x['f_primary'] or 'nan'), float(x['f_secondary'] or 'nan')
        if x['channel'] == '1': p, s = s, p
        fa.append(p); fb.append(s)
    for ch, f, f0 in (('A', np.array(fa), float(fa0)), ('B', np.array(fb), float(fb0))):
        f = f[np.isfinite(f) & (f > 1e6)]
        d = (f - f0) * 1e3
        d = d[abs(d - np.median(d)) < 50]
        print('%-8s %-2s %8d %10.2f %10.2f %10.2f' % (c, ch, len(d), d.mean(), np.median(d), d.std() / np.sqrt(len(d))))
