"""Spektrum chyby okna jednoho kanalu (A, nebo B pri CHAN 1): nejsilnejsi cary periodogramu.
e = (f / median - 1) * 0,25 s [ps], okna po ~0,25 s (fs ~ 4 Hz, Nyquist ~2 Hz).
Vypise podil vykonu v 5 nejsilnejsich carach a jejich kmitocet; pro srovnani alias dF*Tw.
Pouziti: r_spekt.py <adresar> konfig:dF ..."""
import csv, sys
import numpy as np
DIR = sys.argv[1]
for arg in sys.argv[2:]:
    c, df = arg.split(':'); df = float(df)
    t, f = [], []
    for x in csv.DictReader(open('%s/%s/ab.csv' % (DIR, c))):
        if x['signal_lost'] == 'True': continue
        p, s = float(x['f_primary'] or 'nan'), float(x['f_secondary'] or 'nan')
        if x['channel'] == '1': p = s if np.isfinite(s) and s > 1e6 else p
        if not (np.isfinite(p) and p > 1e6): continue
        f.append(p); t.append(len(t))
    f = np.array(f)
    e = (f / np.median(f) - 1) * 0.25e12
    mad = 1.4826 * np.median(abs(e - np.median(e)))
    e = np.where(abs(e - np.median(e)) < 6 * mad, e, np.median(e))
    e = e - e.mean()
    n = len(e)
    P = abs(np.fft.rfft(e * np.hanning(n))) ** 2
    fr = np.fft.rfftfreq(n, 0.25)
    P[0] = 0
    idx = np.argsort(P)[::-1]
    # seskup sousedni biny (Hann rozmaze caru do 3 binu)
    lines, used = [], set()
    for i in idx:
        if i in used: continue
        lines.append(i); used.update(range(i - 2, i + 3))
        if len(lines) == 5: break
    tot = P.sum()
    al = (df * 0.25) % 1.0; al = min(al, 1 - al) * 4.0
    s = ' '.join('%.3fHz:%2.0f%%' % (fr[i], 100 * P[max(i-2,0):i+3].sum() / tot) for i in lines)
    print('%-13s dF %6.3f alias dF*Tw %.3f Hz | sigma %6.1f ps | %s' % (c, df, al, e.std(), s))
