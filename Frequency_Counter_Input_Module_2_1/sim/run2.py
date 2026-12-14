# Doplnkove simulace: varianty zakonceni vystupu do FPGA, prizpusobeni 50 ohm a vstupu C.
import os, sys, json
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lib import *

# Vystup do FPGA, 350 MHz: varianty
cases = []
for vdd, tagv in ((3.135, '33'), (2.375, '25')):
    for ro in (7, 28):
        for rs, rl, tag in ((0.001, '120', 'rs0_R120'), (10, '120', 'rs10_R120'),
                            (33, '1k', 'rs33_R1k'), (43.2, '1k', 'rs43_R1k'),
                            (33, '100Meg', 'rs33_bez'), (43.2, '100Meg', 'rs43_bez')):
            for cab in (1.5, 5.0):
                name = '%s_ro%d_%s_kab%g' % (tagv, ro, tag, cab)
                s4('x' + name, 350e6, vdd, ro, rs, rl, cab)
                cases.append('s4_x' + name)
out = {k: RES[k] for k in cases}

# 50 ohm: kompenzace kapacity uzlu seriovou indukcnosti (dolni propust Pi)
for L in ('5n', '10n', '14n', '18n'):
    body = '''V1 src 0 AC 2
Rs src bnc 50
Cbnc bnc 0 1.5p
Lk bnc n0 %s
Rt n0 0 50
Cn n0 0 6p
Cb n0 0 5p
.ac dec 100 1Meg 1G
.meas AC g200 FIND mag(V(n0)) AT=200Meg
.meas AC g350 FIND mag(V(n0)) AT=350Meg
.meas AC rl200 FIND mag(V(bnc)-1) AT=200Meg
.meas AC rl350 FIND mag(V(bnc)-1) AT=350Meg
''' % L
    out['s2L_' + L] = meas(run('s2L_' + L.replace('.', 'p'), body))
for cn in ('2p', '4p'):
    body = '''V1 src 0 AC 2
Rs src bnc 50
Cbnc bnc 0 1.5p
Lk bnc n0 5n
Rt n0 0 50
Cn n0 0 %s
Cb n0 0 3p
.ac dec 100 1Meg 1G
.meas AC g350 FIND mag(V(n0)) AT=350Meg
.meas AC rl350 FIND mag(V(bnc)-1) AT=350Meg
''' % cn
    out['s2C_' + cn] = meas(run('s2C_' + cn, body))

# vstup C: uroven v uzlu a kompenzace indukcnosti
for lj in ('1n', '3n', '5n'):
    body = '''V1 src 0 AC 2
Rs src j 50
Lj j n %s
R301 n 0 59
Cd n 0 0.5p
Ccmp n 0 1.5p
Ctr n 0 0.8p
R331 n t 267
R332 t 0 49.9
Cdet t 0 1p
.ac dec 100 1Meg 3G
.meas AC g1g FIND mag(V(n)) AT=1G
.meas AC g15g FIND mag(V(n)) AT=1.5G
.meas AC rl1g FIND mag(V(j)-1) AT=1G
.meas AC rl15g FIND mag(V(j)-1) AT=1.5G
''' % lj
    out['s6L_' + lj] = meas(run('s6L_' + lj, body))

json.dump(out, open(os.path.join(D, 'vysledky2.json'), 'w'), indent=1, default=str)
for k, v in out.items():
    if k.startswith('s4'):
        print('%-34s hmin %.2f  lmax %.2f  vmax %.2f  vmin %+.2f  strida %.3f  krizeni/T %.2f' % (
            k, v['hmin'], v['lmax'], v['vmax'], v['vmin'], v['duty'] or 0, v['cross_per_period']))
    else:
        print(k, {kk: round(vv['v'], 2) for kk, vv in v.items() if vv['v'] is not None})
