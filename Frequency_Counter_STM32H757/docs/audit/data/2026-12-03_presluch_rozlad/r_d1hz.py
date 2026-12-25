"""Rozbor konfigurace d1Hz (B = A + 1 Hz): odstup A->B obehne 100 ns za 1 s = 4 okna.
Vypise autokorelaci chyby okna (lag 1..8) a spektralni cast na periode 4 oken.
Pouziti: r_d1hz.py <adresar>/d1Hz/ab.csv"""
import csv, sys
import numpy as np
fa, fb = [], []
for x in csv.DictReader(open(sys.argv[1])):
    p, s = float(x['f_primary'] or 'nan'), float(x['f_secondary'] or 'nan')
    if x['channel'] == '1': p, s = s, p
    fa.append(p); fb.append(s)
for ch, f in (('A', np.array(fa)), ('B', np.array(fb))):
    f = f[np.isfinite(f)]
    e = (f / np.median(f) - 1) * 0.25e12
    e = e - e.mean()
    ac = [np.mean(e[:-k] * e[k:]) / np.mean(e * e) for k in range(1, 9)]
    F = np.abs(np.fft.rfft(e)) ** 2
    fr = np.fft.rfftfreq(len(e))
    i4 = np.argmin(abs(fr - 0.25))
    print('%s rms %.1f ps | autokorelace lag1..8: %s' % (ch, e.std(), ' '.join('%+.2f' % a for a in ac)))
    print('  podil vykonu v pasmu 0,25/okno +-0,01: %.1f %%' % (100 * F[abs(fr - 0.25) < 0.01].sum() / F[1:].sum()))
    print('  4 nejsilnejsi cary [1/okno]: %s' % ' '.join('%.4f' % fr[j] for j in np.argsort(F)[-4:][::-1]))
