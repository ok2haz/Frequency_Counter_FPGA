# Audit v9: R172 33 ohm s neupravenou deskou FPGA (120 ohm) a VDDO 2,5 V na 200 MHz
import os, sys, json
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lib import *
cases = []
for ro in (7, 28):
    for f, vdd, rl, tag in ((350e6, 3.135, '120', 'v33_350_R120'), (200e6, 3.135, '120', 'v33_200_R120'),
                            (200e6, 2.375, '1k', 'v25_200_R1k'), (200e6, 2.375, '120', 'v25_200_R120')):
        name = 'a_%s_ro%d' % (tag, ro)
        s4(name, f, vdd, ro, 33, rl, 1.5)
        cases.append('s4_' + name)
out = {k: RES[k] for k in cases}
json.dump(out, open(os.path.join(D, 'vysledky3.json'), 'w'), indent=1, default=str)
for k, v in out.items():
    print('%-28s hmin %.2f  lmax %.2f  vmax %.2f  vmin %+.2f  strida %.3f' % (k, v['hmin'], v['lmax'], v['vmax'], v['vmin'], v['duty'] or 0))
