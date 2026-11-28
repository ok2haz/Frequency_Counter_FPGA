import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lib import *
for f in (200e6, 350e6):
    for n, rs in ((1, 33), (2, 68), (3, 110), (4, 150)):
        row = []
        for ro in (7, 28):
            req = (ro + rs) / n
            name = 't_%dM_%dx%d_ro%d' % (f/1e6, n, rs, ro)
            s4(name, f, 3.135, req, 0.001, '1k', 1.5)
            v = RES['s4_' + name]
            row.append('Rz %4.1f H %.2f L %.2f max %.2f min %+.2f' % (req, v['hmin'], v['lmax'], v['vmax'], v['vmin']))
        print('%d MHz %dx%3d | Ro 7: %s | Ro 28: %s' % (f/1e6, n, rs, row[0], row[1]))
