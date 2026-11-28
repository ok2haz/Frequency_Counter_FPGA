# Geometrie vyvodu knihovnich symbolu (x, y v knihovne = y nahoru, uhel smer k telu)
import sys, os, re
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kgen as K
sys.stdout.reconfigure(encoding='utf-8')
for a in sys.argv[1:]:
    l, n = a.split(':')
    try:
        b = K.lib_symbol(l, n)[1]
    except KeyError:
        print(a, 'NENI'); continue
    units = sorted(set(re.findall(r'\(symbol "%s_(\d+)_\d+"' % re.escape(n), b)))
    print('==', a, 'jednotky', units)
    for u in units:
        for m in re.finditer(r'\(symbol "%s_%s_(\d+)"' % (re.escape(n), u), b):
            blk = K._block(b, m.start())
            for num, nm, typ, x, y, ang in K.pins_of(blk):
                print('   u%s %3s %-12s %-12s (%6.2f, %6.2f) %3d' % (u, num, nm, typ, x, y, ang))
