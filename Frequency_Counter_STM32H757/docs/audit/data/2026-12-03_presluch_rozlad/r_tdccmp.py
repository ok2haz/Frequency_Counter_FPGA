"""Porovnani kalibracnich histogramu TDC dvou kusu FPGA (vystupy UART `tdc hist`, k;A;B). Pouziti:
python r_tdccmp.py <stitek1>=<soubor1> <stitek2>=<soubor2> ...
Pro kazdy kanal: pocet kodu, nejvyssi kod, prumerna / nejsirsi sirka binu, rms DNL (sirka/prumer - 1), podil binu > 1,5x prumer,
kumulativni poloha nejsirsich 3 binu v periode 10 ns."""
import sys, math


def load(p):
    rows = []
    for ln in open(p, encoding='utf-8', errors='replace'):
        q = ln.strip().split(';')
        if len(q) == 3 and q[0].isdigit():
            rows.append((int(q[0]), int(q[1]), int(q[2])))
    return rows


def stat(rows, ci):
    tot = sum(r[ci] for r in rows)
    w = [(r[0], r[ci] / tot * 10000.0) for r in rows if r[ci]]
    mean = 10000.0 / len(w)
    dnl = [x / mean - 1.0 for _, x in w]
    cum, pos = 0.0, {}
    for r in rows:
        pos[r[0]] = cum
        cum += r[ci] / tot * 10000.0
    top = sorted(w, key=lambda t: -t[1])[:3]
    return dict(n=len(w), kmax=max(k for k, _ in w), mean=mean, wmax=top[0][1],
                rms=math.sqrt(sum(d * d for d in dnl) / len(dnl)), wide=sum(1 for d in dnl if d > 0.5),
                top=' '.join('k%d %.0fps@%.0f' % (k, x, pos[k]) for k, x in top))


print('%-10s %-2s %5s %5s %7s %7s %8s %5s  %s' % ('kus', 'ch', 'kodu', 'kmax', 'prum ps', 'max ps', 'DNL rms', '>1.5x', 'nejsirsi (kod, sirka, poloha ps)'))
for a in sys.argv[1:]:
    lbl, p = a.split('=', 1)
    rows = load(p)
    for ci, ch in ((1, 'A'), (2, 'B')):
        s = stat(rows, ci)
        print('%-10s %-2s %5d %5d %7.1f %7.0f %8.3f %5d  %s' % (lbl, ch, s['n'], s['kmax'], s['mean'], s['wmax'], s['rms'], s['wide'], s['top']))
