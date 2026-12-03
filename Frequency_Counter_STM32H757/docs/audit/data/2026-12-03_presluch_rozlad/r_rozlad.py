"""Vyhodnoceni rozladeni A-B: sigma chyby okna kazdeho kanalu podle konfigurace.
e = (f / median(f) - 1) * 0,25 s [ps]; sigma = robustni (1,4826 MAD) i rms po vyrazeni > 6 MAD;
sigma z rozdilu sousednich oken / sqrt 2 (necitliva na pomaly drift).
Pouziti: r_rozlad.py <adresar> [konfigurace ...]"""
import csv, sys, os
import numpy as np
DIR = sys.argv[1]
CFG = sys.argv[2:] or ['stejne', 'jenA', 'jenB', 'd1Hz', 'd10Hz', 'd1kHz', 'd100kHz']
print('%-8s %-2s %7s %8s %8s %8s %8s' % ('konfig', 'k', 'oken', 'rms', 'robust', 'diff/v2', 'median Hz'))
for c in CFG:
    p = '%s/%s/ab.csv' % (DIR, c)
    if not os.path.exists(p):
        print('%-8s chybi' % c); continue
    fa, fb = [], []
    for x in csv.DictReader(open(p)):
        if x['signal_lost'] == 'True': continue
        p, s = float(x['f_primary'] or 'nan'), float(x['f_secondary'] or 'nan')
        if x['channel'] == '1': p, s = s, p   # CHAN B: f_primary je fyzicky B
        fa.append(p); fb.append(s)
    for ch, f in (('A', np.array(fa)), ('B', np.array(fb))):
        f = f[np.isfinite(f) & (f > 1e6)]
        if len(f) < 100:
            print('%-8s %-2s %7d   (bez signalu)' % (c, ch, len(f))); continue
        med = np.median(f)
        e = (f / med - 1) * 0.25e12
        mad = 1.4826 * np.median(abs(e))
        m = abs(e) < 6 * mad
        d = np.diff(e[m])
        print('%-8s %-2s %7d %8.1f %8.1f %8.1f %16.6f' % (c, ch, m.sum(), np.sqrt(np.mean(e[m] ** 2)), mad,
              np.std(d) / np.sqrt(2), med))
