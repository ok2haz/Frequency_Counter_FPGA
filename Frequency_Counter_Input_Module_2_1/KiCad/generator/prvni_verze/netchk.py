# Kontrola netlistu: pocty, site s jednim vyvodem, klicove site.
import re, sys
sys.stdout.reconfigure(encoding='utf-8')
t = open(sys.argv[1], encoding='utf-8').read()
comps = re.findall(r'\(comp \(ref "([^"]+)"\)\s*\(value "([^"]*)"', t)
print('soucastek', len(comps))
nets = {}
for m in re.finditer(r'\(net \(code "\d+"\) \(name "([^"]*)"\)(.*?)\n\s*\)\s*(?=\(net |\)\s*\)\s*$)', t, re.S):
    nodes = re.findall(r'\(node \(ref "([^"]+)"\) \(pin "([^"]+)"\)', m.group(2))
    nets[m.group(1)] = nodes
if not nets:   # jiny format: kazdy uzel na vlastnim radku
    for blk in re.split(r'\n\s*\(net\b', t)[1:]:
        nm = re.search(r'\(name "([^"]*)"\)', blk).group(1)
        nets[nm] = re.findall(r'\(node\s*\(ref "([^"]+)"\)\s*\(pin "([^"]+)"\)', blk)
print('siti', len(nets))
single = {k: v for k, v in nets.items() if len(v) == 1 and not k.startswith('unconnected')}
print('site s jednim vyvodem:', len(single))
for k, v in sorted(single.items()):
    print('   ', k, v)
show = sys.argv[2].split(',') if len(sys.argv) > 2 else []
for k in show:
    for nm, v in nets.items():
        if nm.split('/')[-1] == k:
            print('%-28s %s' % (nm, ' '.join('%s.%s' % x for x in sorted(v))))
