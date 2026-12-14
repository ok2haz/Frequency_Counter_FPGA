"""Kompozitni smycka BUF802 + OPA140 (kanal A/B): porovnani zapojeni C185/C285.
'ted' = C185 pres R185 (z OUT BUF802 na '-' OPA140) - stav schematu 5. 12. 2026
'ti'  = C185 z vystupu OPA140 na jeho '-' (DS BUF802 obr. 8-1, CF 56 pF)
Spusteni: python kompozit.py  (model v komp.py, ngspice.dll z KiCadu 10 pres ngs.py)"""
import math, cmath
import ngs, komp

G = 0.978
RV = komp.rv_for(G)
GEFF = G * 330 / 334.7
FX = (10, 100, 1e3, 1e4, 3e4, 1e5, 3e5, 1e6, 1e7, 1e8)


def db(h):
    return 20 * math.log10(abs(h) / GEFF)


def odezva():
    print('1) Prenos DIV -> OUT normovany na G_eff (dB), G = %.3f, RV = %.0f Ohm (vyvazeno)' % (G, RV))
    print('   f [Hz]        ' + ' '.join('%6s' % ('%g' % x) for x in FX) + ' | max / min 20 Hz-30 MHz')
    for topo, cf in (('ted', 56e-12), ('ti', 47e-12), ('ti', 56e-12), ('ti', 68e-12)):
        f, h = komp.ac({'topo': topo, 'CF': cf, 'G': G, 'RV': RV}, 1, 1e9)
        row = [db(h[min(range(len(f)), key=lambda k: abs(math.log(f[k] / fx)))]) for fx in FX]
        band = [db(x) for fx, x in zip(f, h) if 20 <= fx <= 3e7]
        print('   %-3s CF %2.0f pF  ' % (topo, cf * 1e12) + ' '.join('%+6.2f' % v for v in row) + ' | %+.2f / %+.2f' % (max(band), min(band)))


def citlivost():
    print('2) Zapojeni ti, CF 56 pF: rozptyl (max / min dB, 20 Hz-30 MHz)')
    for name, p in (('CF 50 pF', {'CF': 50e-12}), ('CF 62 pF', {'CF': 62e-12}), ('Ccm OPA140 3,5 pF', {'Ccm': 3.5e-12}),
                    ('Ccm OPA140 5 pF', {'Ccm': 5e-12}), ('C_BIN 3 pF', {'Cbin': 3e-12}), ('C_BIN 7 pF', {'Cbin': 7e-12}),
                    ('G 0,97 bez dorovnani RV', {'G': 0.97}), ('G 0,99 bez dorovnani RV', {'G': 0.99}), ('GBW 8 MHz', {'gbw': 8e6})):
        f, h = komp.ac(dict({'topo': 'ti', 'G': G, 'RV': RV}, **p), 20, 3e7)
        v = [db(x) for x in h]
        print('   %-26s %+.2f / %+.2f' % (name, max(v), min(v)))


def smycka():
    print('3) Zisk smycky OPA140 -> In_Aux -> OUT -> beta (vlozeni napeti za vystup OPA140)')
    for topo in ('ted', 'ti'):
        n = komp.net({'topo': topo, 'G': G, 'RV': RV}).replace('Vs div 0 dc 0 ac 1', 'Vs div 0 dc 0')
        n = n.replace('R183 opout auxin', 'Vinj opout ox dc 0 ac 1\nR183 ox auxin')
        r = ngs.run(n, '.ac dec 100 10 1e9')
        f = [x.real for x in r['frequency']]
        T = [-y / x for x, y in zip(r['ox'], r['opout'])]
        for i in range(1, len(f)):
            if abs(T[i - 1]) >= 1 > abs(T[i]):
                print('   %-3s: pruchod 0 dB %.3f MHz, fazova rezerva %.0f st.' % (topo, f[i] / 1e6, 180 + math.degrees(cmath.phase(T[i]))))


def prah():
    print('4) Obdelnik 1 V, zdroj 50 Ohm, 1 MOhm /10, prah 0 V: nabeznych pruchodu prahem na periodu (spravne = 1)')
    for fsq in (1e3, 1e4, 1e5, 3e5):
        res = []
        for topo in ('ted', 'ti'):
            per = 1 / fsq
            tr = 'pulse(-1 1 0 5n 5n %g %g)' % (per / 2 - 5e-9, per)
            r = ngs.run(komp.net({'topo': topo, 'G': G, 'RV': RV, 'tran': tr, 'src': 'full'}),
                        '.tran %g %g 0 %g' % (per / 4000, 6 * per, per / 4000))
            seg = [o for t, o in zip(r['time'], r['out']) if t >= 4 * per]
            res.append(sum(1 for a, b in zip(seg, seg[1:]) if a < 0 <= b) / 2)
        print('   %7.0f Hz: ted %.0f   ti %.0f' % (fsq, res[0], res[1]))


if __name__ == '__main__':
    odezva(); citlivost(); smycka(); prah()
