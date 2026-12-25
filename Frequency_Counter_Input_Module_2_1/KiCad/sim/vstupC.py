"""Vstup C/D: SMA -> MADL-011021 (prubezny, ~0,3 pF) -> uzel: R301 59R (ESL 0,4 nH) || BAT15 2x || LMH7322 IN+ || odbocka 267R/49R9 k AD8317.
S11 a napeti na uzlu proti idealnimu 50 Ohm pro ruznou kapacitu uzlu (plosky + diody + vstup komparatoru)."""
import math, cmath, ngs
def net(Cn):
    return '\n'.join(['Vs s 0 dc 0 ac 2', 'Rs s j 50', 'Csma j 0 0.25p',
        'Ll1 j m 0.35n', 'Clim m 0 0.3p', 'Ll2 m n 0.35n',
        'R301 n r1 59', 'L301 r1 0 0.4n', 'Cn n 0 %g' % Cn,
        'R331 n t 267', 'Cp331 n t 0.05p', 'R332 t 0 49.9', 'Cad t 0 1p'])
FX = (1e8, 5e8, 1e9, 1.5e9, 2e9, 2.5e9)
print('C uzlu   ' + '  '.join('%9s' % ('%g GHz' % (f / 1e9)) for f in FX) + '   (S11 dB / napeti na uzlu dB)')
for Cn in (1.5e-12, 2.5e-12, 3.5e-12):
    r = ngs.run(net(Cn), '.ac lin 251 1e8 2.6e9')
    f = [x.real for x in r['frequency']]
    out = []
    for fx in FX:
        i = min(range(len(f)), key=lambda k: abs(f[k] - fx))
        vj = r['j'][i]; zin = vj / ((2 - vj) / 50)
        s11 = abs((zin - 50) / (zin + 50))
        out.append('%5.1f/%+4.1f' % (20 * math.log10(s11), 20 * math.log10(abs(r['n'][i]))))
    print('%4.1f pF  ' % (Cn * 1e12) + '  '.join('%9s' % o for o in out))
