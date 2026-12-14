"""Pretizeni vstupu A v x1: vnitrni D1 (IN->CLH) a D2 (VS- -> IN) BUF802, BAV199 na +-5V_A, CLH/CLL delic 3k3/1k + 1 uF.
Vystup BUF802 = G*V(bin) omezeny na <V(cll), V(clh)>. Smycka OPA140 vynechana (pomalejsi nez deje zde)."""
import math, ngs

def net(A, f, r50, tstop):
    L = ['Vg g 0 sin(0 %g %g)' % (A, f), 'Rg g in 50']
    if r50: L.append('Rt in 0 50')
    L += ['R181 in x 33', 'C181 x bin 330p', 'Cbin bin 0 4.7p', 'R182 bin 0 10Meg',
          'Vp p5 0 5', 'Vn n5 0 -5',
          '.model DI D(Is=1e-14 N=1 Rs=1 Cjo=1p)', '.model DB D(Is=2e-15 N=1 Rs=2 Cjo=1.5p)',
          'D1 bin clh DI', 'D2 n5 bin DI', 'Dbp bin p5 DB', 'Dbn n5 bin DB',
          'R187 p5 clh 3.3k', 'R188 clh 0 1k', 'C187 clh 0 1u',
          'R189 n5 cll 3.3k', 'R190 cll 0 1k', 'C189 cll 0 1u',
          'Bo out 0 V = min(max(0.978*V(bin), V(cll)), V(clh))',
          'Vd1 bin bin_s 0']
    return '\n'.join(L)

def run(A, f, r50, label):
    per = 1 / f; tstop = 400 * per
    r = ngs.run(net(A, f, r50, tstop), '.tran %g %g 0 %g' % (per / 50, tstop, per / 50))
    t = r['time']; n = len(t)
    k0 = [i for i in range(n) if t[i] > tstop - 20 * per]
    # proud D1 ze spadu na R187/R188 nelze primo -> spocti z diody: I = Is*(exp(V/Vt)-1)
    vt = 0.02585
    i1 = [1e-14 * (math.exp(min((r['bin'][i] - r['clh'][i]) / vt, 80)) - 1) for i in range(n)]
    ipk = max(i1[i] for i in k0)
    # prumer pres posledni 20 period (casove vazene)
    num = sum(i1[i] * (t[i] - t[i - 1]) for i in k0[1:]); den = t[k0[-1]] - t[k0[0]]
    iav = num / den
    clh = r['clh'][-1]
    print('%-26s BIN %+5.2f..%+5.2f V  OUT %+5.2f..%+5.2f V  I_D1 spicka %5.1f mA prumer %6.3f mA  -> CLH ustal. ~%.2f V' % (
        label, min(r['bin'][i] for i in k0), max(r['bin'][i] for i in k0), min(r['out'][i] for i in k0), max(r['out'][i] for i in k0),
        ipk * 1e3, iav * 1e3, 1.163 + iav * 767))

for A in (1.5, 2.5, 3.5, 5.0, 8.0):
    run(A, 10e6, 0, '1 MOhm x1, %.1f V pk' % A)
for dbm in (15, 20, 24):
    v = math.sqrt(10 ** (dbm / 10) * 1e-3 * 50) * math.sqrt(2)
    run(2 * v, 10e6, 1, '50 Ohm x1, %+d dBm' % dbm)
