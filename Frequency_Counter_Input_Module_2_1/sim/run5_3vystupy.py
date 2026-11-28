import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lib import *
for f in (200e6, 350e6):
    for ro in (7, 28):
        for n, rs in ((2, 68), (3, 100), (3, 110), (3, 120), (3, 130)):
            req = (ro + rs) / n
            name = 'r_%dM_ro%d_%dx%d' % (f / 1e6, ro, n, rs)
            s4(name, f, 3.135, req, 0.001, '1k', 1.5)
            v = RES['s4_' + name]
            print('%3d MHz Ro %2d %dx%3d R Rz %5.1f H min %.2f L max %.2f max %.2f min %+.2f' % (f/1e6, ro, n, rs, req, v['hmin'], v['lmax'], v['vmax'], v['vmin']))
