# v10: dva vystupy LMK00804B paralelne (kazdy pres R) do koaxu a desky FPGA (R19 1k)
# Nahradni model: zdroj s odporem (Ro + Rs)/2. Ro typ 7, nejhur 28 ohm.
import os, sys, json
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lib import *
out = {}
for f in (200e6, 350e6):
    for ro in (7, 28):
        for rs, tag in ((33, '1x33'), (75, '2x75'), (68, '2x68')):
            req = (ro + rs) / 2 if tag != '1x33' else ro + rs
            name = 'p_%dM_ro%d_%s' % (f / 1e6, ro, tag)
            s4(name, f, 3.135, req, 0.001, '1k', 1.5)
            out[name] = RES['s4_' + name]
            v = out[name]
            print('%-22s Rzdroj %5.1f  hmin %.2f  lmax %.2f  vmax %.2f  vmin %+.2f  strida %.3f' % (
                name, req, v['hmin'], v['lmax'], v['vmax'], v['vmin'], v['duty']))
json.dump(out, open(os.path.join(D, 'vysledky4.json'), 'w'), indent=1, default=str)
