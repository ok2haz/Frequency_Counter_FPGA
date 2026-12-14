"""Kompozitni smycka BUF802 (CL rezim) + OPA140, kanal A, model podle DS BUF802 obr. 7-11 a 8-1.

BUF802 CL: gate (IN) -> JFET zdroj: Vsrc = V(IN) + Kaux*V(aux), OUT = G*Vsrc; In_Bias je pres RHF 100k na zdroji JFET,
R182 10M z IN na In_Bias (bootstrap) -> pomocna cesta ma pod 48 Hz integrator (C181 drzi DC korekci).
OPA140: Aol 126 dB, GBW 11 MHz, 2. pol 60 MHz, Ccm na kazdem vstupu, Cdiff mezi vstupy.
topo: 'ted' = C185 pres R185 (OUT BUF802 -> '-'), 'ti' = C185 z vystupu OPA140 na '-' (DS obr. 8-1)."""
import math
import ngs

P0 = dict(G=0.978, Kaux=None, Cbin=4.7e-12, R185=80.6e3, R186=20e3, RV=1200, CF=56e-12, topo='ted',
          Ccm=7e-12, Cdiff=10e-12, Cpad=0.5e-12, R191=806e3, R192=200e3, Cp191=0.08e-12,
          gbw=11e6, p2=60e6, R183=2e3, C183=100e-12, src='div', CT=4.0e-12, x1=0, clamp=0)


def net(p):
    q = dict(P0); q.update(p)
    if q['Kaux'] is None:
        q['Kaux'] = 0.2 / q['G']
    L = []
    a = L.append
    if q['src'] == 'div':          # idealni zdroj primo na uzlu DIV (izoluje smycku od delice)
        a('Vs div 0 dc 0 ac 1 %s' % q.get('tran', ''))
    else:                          # cely vstup: 50 Ohm zdroj, rele, delic /10
        a('Vs s 0 dc 0 ac 1 %s' % q.get('tran', ''))
        a('Rs s j 50'); a('L1 j in 6n'); a('Cin in 0 3p')
        a('Ck102 in t 0.8p'); a('Rt t 0 50')
        if q['x1']:
            a('Lk104 in div 3n'); a('Ck104c div bot 0.4p')
        else:
            a('R106 in div 909k'); a('Cp106 in div 0.08p'); a('CT in div %g' % (q['CT'] + 0.4e-12)); a('Lk104c div bot 3n')
        a('R107 bot 0 113k'); a('C107 bot 0 33p'); a('Cbot bot 0 1p')
    a('Cdivp div 0 1.5p')
    # alfa
    a('R191 div ap %g' % q['R191']); a('Cp191 div ap %g' % q['Cp191'])
    a('R192 ap 0 %g' % q['R192']); a('Cp192 ap 0 0.05p'); a('Cap ap 0 %g' % (q['Ccm'] + q['Cpad']))
    # VF cesta
    a('R181 div x 33'); a('C181 x bin 330p'); a('Cbin bin 0 %g' % q['Cbin'])
    a('R182 bin ib 10Meg'); a('Rhf ib src 100k')
    # BUF802: zdroj JFET a vystup
    a('Esrc src 0 value={V(bin)+%g*V(a1)}' % q['Kaux'])
    a('Ra auxin a1 1'); a('Ca a1 0 %g' % (1 / (2 * math.pi * 800e6)))
    a('Eo o0 0 src 0 %g' % q['G']); a('Ro o0 out 1')
    a('R108 out cmp 49.9'); a('Ccmp cmp 0 3p'); a('R701 out d1 332'); a('R702 d1 0 49.9')
    # OPA140 (dvoupolovy), vstupni kapacity
    a('Cfbn fbn 0 %g' % (q['Ccm'] + q['Cpad'])); a('Cdiff ap fbn %g' % q['Cdiff'])
    a0 = 2e6
    a('Gop 0 o1 ap fbn %g' % (1 / 1e3)); a('Rop o1 0 %g' % (a0 * 1e3)); a('Cop o1 0 %g' % (1 / (2 * math.pi * (q['gbw'] / a0) * a0 * 1e3)))
    a('Eop2 o2 0 o1 0 1'); a('Rop2 o2 o3 1'); a('Cop3 o3 0 %g' % (1 / (2 * math.pi * q['p2'])))
    a('Eop4 o4 0 o3 0 1'); a('Rout o4 opout 16')
    a('R183 opout auxin %g' % q['R183']); a('C183 auxin 0 %g' % q['C183'])
    # beta
    a('R185 out fbn %g' % q['R185'])
    a('R186 fbn rv %g' % q['R186']); a('RV rv 0 %g' % max(q['RV'], 1e-3))
    if q['topo'] == 'ted':
        a('C185 out fbn %g' % q['CF'])
    elif q['topo'] == 'ti':
        a('C185 opout fbn %g' % q['CF'])
    elif q['topo'] == 'gnd':
        a('C185 fbn 0 %g' % q['CF'])
    return '\n'.join(L)


def alpha_beta(q):
    a = q['R192'] / (q['R191'] + q['R192'])
    b = (q['R186'] + q['RV']) / (q['R185'] + q['R186'] + q['RV'])
    return a / b


def ac(p, f0=1, f1=1e9, ref='div'):
    r = ngs.run(net(p), '.ac dec 50 %g %g' % (f0, f1))
    f = [x.real for x in r['frequency']]
    den = r[ref] if ref in r else [1] * len(f)
    h = [o / d for o, d in zip(r['out'], den)]
    return f, h


def rv_for(G, q=None):
    """RV pro alfa/beta = G_eff (G * C181/(C181+Cbin))."""
    q = dict(P0, **(q or {}))
    geff = G * 330e-12 / (330e-12 + q['Cbin'])
    a = q['R192'] / (q['R191'] + q['R192'])
    b = a / geff
    # b = (R186+RV)/(R185+R186+RV) -> R186+RV = b*R185/(1-b)
    return b * q['R185'] / (1 - b) - q['R186']
