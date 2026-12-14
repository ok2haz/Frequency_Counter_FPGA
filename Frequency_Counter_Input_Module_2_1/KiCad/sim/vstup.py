"""Behavioralni model vstupu A: SMA -> rele -> 1 MOhm (DC/AC) -> /10 nebo x1 -> BUF802 v CL rezimu + OPA140.
Parametry z netlistu 5. 12. 2026; parazity odhadem (rele G6K, plosky 0603/0805)."""
import sys, math
import ngs

BASE = dict(G=0.975, Cbin=4.7e-12, CT=4.0e-12, RV=500, C185=56e-12, R185=80.6e3, R186=20e3, R191=806e3, R192=200e3,
            Cap=3e-12, Cfb=3e-12, x1=0, ac=0, r50=0, Rs=50, gbw=11e6, Lk=3e-9, Copen=0.4e-12, Cpad=1.5e-12)


def net(p):
    q = dict(BASE); q.update(p)
    x1, ac = q['x1'], q['ac']
    L = []
    a = L.append
    a('Vs s 0 dc 0 ac 1')
    a('Rs s j %g' % q['Rs'])
    a('L101 j k1 0.8n')
    a('Lk106 k1 pn %g' % q['Lk'])
    a('Cpn pn 0 1p')
    # K101: DC = zkrat (2 kontakty paralelne), AC = C101 || C109
    if ac:
        a('C101 pn in 1u'); a('C109 pn in 1n'); a('Ck101 pn in %g' % (2 * q['Copen']))
    else:
        a('Lk101 pn in %g' % (q['Lk'] / 2))
    a('Cin in 0 %g' % q['Cpad'])
    # K102 50 Ohm
    if q['r50']:
        a('Lk102 in t %g' % (q['Lk'] / 2))
    else:
        a('Ck102 in t %g' % (2 * q['Copen']))
    a('Lt t t2 0.5n'); a('Rt t2 0 50')
    # delic /10 a K104
    a('R106 in div 909k'); a('Cp106 in div 0.08p'); a('CT106 in div %g' % q['CT'])
    if x1:
        a('Lk104b in div %g' % q['Lk']); a('Ck104c div bot %g' % q['Copen'])
    else:
        a('Ck104b in div %g' % q['Copen']); a('Lk104c div bot %g' % q['Lk'])
    a('Cdiv div 0 %g' % q['Cpad'])
    a('R107 bot 0 113k'); a('C107 bot 0 33p'); a('Cbot bot 0 1p')
    # alfa delic k OPA140 +
    a('R191 div ap %g' % q['R191']); a('Cp191 div ap 0.08p'); a('R192 ap 0 %g' % q['R192']); a('Cap ap 0 %g' % q['Cap'])
    # vf cesta
    a('R181 div x 33'); a('C181 x bin 330p'); a('Cbin bin 0 %g' % q['Cbin']); a('R182 bin 0 10Meg')
    # BUF802: OUT = G*V(bin) [3 GHz] + 0.2*V(aux) [800 MHz]
    a('Em m0 0 bin 0 %g' % q['G']); a('Rm m0 m1 1'); a('Cm m1 0 %g' % (1 / (2 * math.pi * 3e9)))
    a('Ra auxin a1 1'); a('Ca a1 0 %g' % (1 / (2 * math.pi * 800e6)))
    a('Eo o0 0 value={V(m1)+0.2*V(a1)}'); a('Ro o0 out 1')
    # zatez OUT
    a('R108 out cmp 49.9'); a('Ccmp cmp 0 3p')
    a('R701 out d1 332'); a('R702 d1 0 49.9')
    # OPA140: A0 1e6, GBW, 2. pol 60 MHz
    a('Gop 0 op1 ap fbn 1'); a('Rop op1 0 1Meg'); a('Cop op1 0 %g' % (1e6 / (2 * math.pi * q['gbw']) / 1e6 / 1e6 * 1e6))
    a('Eop2 op2 0 op1 0 1'); a('Rop2 op2 op3 1'); a('Cop3 op3 0 %g' % (1 / (2 * math.pi * 60e6)))
    a('R183 op3 auxin 2k'); a('C183 auxin 0 100p')
    # beta delic
    a('R185 out fbn %g' % q['R185']); a('C185 out fbn %g' % q['C185'])
    a('R186 fbn rv %g' % q['R186']); a('RV181 rv 0 %g' % max(q['RV'], 1e-3)); a('Cfb fbn 0 %g' % q['Cfb'])
    return '\n'.join(L)


def ac(p, f0=0.1, f1=3e9):
    r = ngs.run(net(p), '.ac dec 40 %g %g' % (f0, f1))
    f = [x.real for x in r['frequency']]
    return f, r


if __name__ == '__main__':
    f, r = ac({})
    for fx in (1, 10, 100, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 3e8, 1e9):
        i = min(range(len(f)), key=lambda k: abs(math.log(f[k] / fx)))
        print('%8g Hz  out/s %.4f  %.2f dB  fbn %.4f' % (f[i], abs(r['out'][i]), ngs.db(r['out'][i]), abs(r['fbn'][i])))
