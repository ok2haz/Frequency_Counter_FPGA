"""sigma chyby okna A a B z ab.csv (ab_night.py): e = (f/median - 1) * 0,25e12 ps (hradlo 0,25 s), sigma = std(diff)/sqrt(2)
po rezu 6 MAD na diferencich. channel 0 -> f_primary = A, f_secondary = B; channel 1 obracene.
Pouziti: python r_sigma.py <adresar s ab.csv> [...]"""
import csv, math, os, statistics, sys


def sig(v):
    m = statistics.median(v)
    e = [(f / m - 1.0) * 0.25e12 for f in v]
    d = [b - a for a, b in zip(e, e[1:])]
    md = statistics.median(d)
    mad = statistics.median([abs(x - md) for x in d]) * 1.4826
    k = [x for x in d if abs(x - md) <= 6.0 * mad] if mad > 0 else d
    return statistics.pstdev(k) / math.sqrt(2.0), len(v), len(d) - len(k)


for dr in sys.argv[1:]:
    a, b = [], []
    with open(os.path.join(dr, 'ab.csv'), newline='') as fh:
        for r in csv.DictReader(fh):
            try:
                p = float(r['f_primary']) if r['f_primary'] else None
                s = float(r['f_secondary']) if r['f_secondary'] else None
            except ValueError:
                continue
            if r.get('channel', '0') == '1':
                p, s = s, p
            if p: a.append(p)        # kanal bez signalu (vypnuty vystup) = prazdne pole -> jen druhy kanal
            if s: b.append(s)
    for nm, v in (('A', a), ('B', b)):
        if len(v) < 10:
            print('%s  %s: bez dat' % (dr, nm)); continue
        sg, n, cut = sig(v)
        print('%s  %s: sigma okna %.1f ps (n %d, vyrazeno %d)' % (dr, nm, sg, n, cut))
