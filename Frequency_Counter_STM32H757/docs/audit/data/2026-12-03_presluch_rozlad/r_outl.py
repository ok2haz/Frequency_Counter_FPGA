"""Odlehle diference chyby okna kanalu A (stejna definice jako r_sigma.py): pocet nad 6 MAD, jejich velikost a sigma BEZ rezu.
Pouziti: python r_outl.py <adresar s ab.csv> [...]"""
import csv, math, os, statistics, sys

for dr in sys.argv[1:]:
    for ch in ('A', 'B'):
        v = []
        with open(os.path.join(dr, 'ab.csv'), newline='') as fh:
            for r in csv.DictReader(fh):
                p, s = r['f_primary'], r['f_secondary']
                if r.get('channel', '0') == '1':
                    p, s = s, p
                x = p if ch == 'A' else s
                try:
                    fx = float(x)
                except ValueError:
                    continue
                if fx > 0.0:
                    v.append(fx)
        if len(v) < 10:
            continue
        m = statistics.median(v)
        e = [(f / m - 1.0) * 0.25e12 for f in v]
        d = [b - a for a, b in zip(e, e[1:])]
        md = statistics.median(d)
        mad = statistics.median([abs(x - md) for x in d]) * 1.4826
        out = sorted((abs(x - md) for x in d if abs(x - md) > 6.0 * mad), reverse=True)
        print('%s %s: n %d, MAD %.1f ps, odlehlych %d, sigma bez rezu %.1f ps, nejvetsi: %s'
              % (dr, ch, len(d), mad, len(out), statistics.pstdev(d) / math.sqrt(2.0),
                 ' '.join('%.0f' % x for x in out[:8])))
