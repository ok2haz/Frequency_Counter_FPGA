# Sestaveni projektu: koren + listy, zapis, ERC, netlist, PDF a porovnani se zamyslenym zapojenim.
# python build.py <adresar projektu> [dpi]   (dpi = navic PDF a PNG stranek do out/)
import os, glob, sys, re, subprocess
sys.stdout.reconfigure(encoding='utf-8')

# ZAMCENO 4. 12. 2026: schema se od te doby upravuje rucne v KiCadu (hodnoty, MPN, trimry, C801, TBD62083AFWG,
# kanal A). Generator je se schematem mimo synchron a jeho spusteni by vsechny rucni upravy prepsalo.
# Odemknout jen vedome: promenna prostredi GENERATOR_ODEMKNOUT=ano (a pak zkontrolovat rozdily proti gitu).
if os.environ.get('GENERATOR_ODEMKNOUT') != 'ano':
    sys.exit('build.py je zamceny: schema se od 4. 12. 2026 upravuje v KiCadu, generator by ho prepsal. '
             'Viz KiCad/generator/README.md.')
import kdraw as KD
from kdraw import Doc, POWER, CLIB, PROJ, U

CLI = r'C:\Program Files\KiCad\10.0\bin\kicad-cli.exe'
OUT = sys.argv[1]
HERE = os.path.dirname(os.path.abspath(__file__))

import s_root
root, children = s_root.build()      # children: [(doc, hier_names, [(sheet_uuid, ctx, {pin: root_net}, page)])]

def write():
    os.makedirs(OUT, exist_ok=True)
    for old in ('vstup.kicad_sch', 'komparator.kicad_sch', 'vstup_c.kicad_sch'):     # soubory z doby listu s vice instancemi
        if os.path.exists(os.path.join(OUT, old)):
            os.remove(os.path.join(OUT, old))
    ru = root.uuid
    pwr = [0]
    for doc, hn, insts in children:
        paths = [('/%s/%s' % (ru, su), ctx) for su, ctx, mp, pg in insts]
        open(os.path.join(OUT, doc.fname), 'w', encoding='utf-8', newline='\n').write(doc.render(paths, ru, None, pwr))
    txt = root.render([('/%s' % ru, {})], ru, None, pwr).replace('{ROOT}', ru)
    open(os.path.join(OUT, PROJ + '.kicad_sch'), 'w', encoding='utf-8', newline='\n').write(txt)
    lib = ['(kicad_symbol_lib (version 20251024) (generator "kicad_symbol_editor") (generator_version "10.0")']
    for n in KD.CUSTOM:
        lib.append(KD.CUSTOM[n]())
    for n in sorted(POWER):
        lib.append(KD.K.power_sym(n, n == 'GND'))
    lib.append(')')
    open(os.path.join(OUT, CLIB + '.kicad_sym'), 'w', encoding='utf-8', newline='\n').write('\n'.join(lib))
    write_lib_tables(CLIB)

JNJ = r'G:/My Drive/JNJ-HAZ/11_Kicad_lib_PLUS_AI'
KICAD_TPL = r'C:/Program Files/KiCad/10.0/share/kicad/template'

def write_lib_tables(clib):
    """Projektove tabulky knihoven: vlastni symboly + vsechny standardni knihovny KiCadu (podle sablony instalace) + knihovny uzivatele z JNJ_LIB."""
    def std(fn):
        try:
            return [l for l in open(os.path.join(KICAD_TPL, fn), encoding='utf-8').read().split(chr(10)) if l.lstrip().startswith('(lib ')]
        except OSError:
            return []
    sym = ['  (lib (name "%s")(type "KiCad")(uri "${KIPRJMOD}/%s.kicad_sym")(options "")(descr "Vstupni modul - vlastni symboly"))' % (clib, clib)]
    sym += std('sym-lib-table')
    fp = ['  (lib (name "%s")(type "KiCad")(uri "${KIPRJMOD}/%s.pretty")(options "")(descr "Vstupni modul - vlastni pouzdra (zdroj generator/fp)"))' % (clib, clib)]
    fp += std('fp-lib-table')
    pretty = os.path.join(OUT, clib + '.pretty')
    os.makedirs(pretty, exist_ok=True)
    for f in sorted(glob.glob(os.path.join(HERE, 'fp', '*.kicad_mod'))):
        open(os.path.join(pretty, os.path.basename(f)), 'w', encoding='utf-8', newline=chr(10)).write(open(f, encoding='utf-8').read())
    for d, pre in ((JNJ + '/kicad/library', 'JNJ'), (JNJ + '/!Kicad_lib_work/Library', 'JNJ_work')):
        for f in sorted(glob.glob(d + '/*.lib')):
            n = os.path.splitext(os.path.basename(f))[0]
            name = ('%s_%s' % (pre, n)) if pre == 'JNJ_work' or n == 'power' else n
            sym.append('  (lib (name "%s")(type "Legacy")(uri "%s")(options "")(descr "OK2HAZ, soubor %s"))' % (name, f, os.path.basename(f)))
    for d, pre in ((JNJ + '/!Kicad_lib_work/modules', 'JNJ_'), (JNJ, 'JNJ_')):
        for f in sorted(glob.glob(d + '/*.pretty')):
            n = os.path.basename(f)[:-7].lstrip('!')
            fp.append('  (lib (name "%s%s")(type "KiCad")(uri "%s")(options "")(descr "OK2HAZ, adresar %s"))' % (pre, n, f, os.path.basename(f)))
    for fn, head, rows in (('sym-lib-table', 'sym_lib_table', sym), ('fp-lib-table', 'fp_lib_table', fp)):
        open(os.path.join(OUT, fn), 'w', encoding='utf-8', newline=chr(10)).write('(' + head + chr(10) + '  (version 7)' + chr(10) + chr(10).join(rows) + chr(10) + ')' + chr(10))

def expected():
    """{(ref, pin): klic site}"""
    exp = {}
    def key(net, path, hn, mp, doc):
        if net in POWER:
            return net
        if net in doc.globals:
            return 'GLOBAL/' + net
        if net in hn:
            r = mp.get(net)
            if r is None:
                return '%s/%s' % (path, net)        # nezapojeny vyvod listu
            return r if r in POWER else 'ROOT/' + r
        return '%s/%s' % (path, net)
    for doc, hn, insts in children + [(root, set(), [(None, {}, {}, None)])]:
        for su, ctx, mp, pg in insts:
            path = su or 'ROOT'
            for p in doc.parts:
                ref = p.ref.format(**ctx)
                for pin, net in p.nets.items():
                    if net and not ref.startswith('#'):
                        exp[(ref, pin)] = key(net.format(**ctx), path, hn, mp, doc)
    return exp

def kicad_nets(netfile):
    t = open(netfile, encoding='utf-8').read()
    nets = {}
    for blk in re.split(r'\n\s*\(net\b', t)[1:]:
        nm = re.search(r'\(name "([^"]*)"\)', blk).group(1)
        nets[nm] = re.findall(r'\(node\s*\(ref "([^"]+)"\)\s*\(pin "([^"]+)"\)', blk)
    return nets

def compare(netfile):
    exp = expected()
    kn = kicad_nets(netfile)
    node2k = {}
    for nm, nodes in kn.items():
        for n in nodes:
            node2k[n] = nm
    bad = 0
    groups = {}
    for node, k in exp.items():
        groups.setdefault(k, set()).add(node)
    for k, nodes in groups.items():
        kk = {node2k.get(n, 'CHYBI:%s.%s' % n) for n in nodes}
        if len(nodes) > 1 and (len(kk) != 1 or any(x.startswith('unconnected') for x in kk)):
            bad += 1
            if bad <= 25:
                print('ROZDELENA SIT', k, sorted(nodes)[:8], '->', sorted(kk)[:6])
    for nm, nodes in kn.items():
        ks = {exp.get(n, '?') for n in nodes}
        if len(ks) > 1:
            bad += 1
            if bad <= 50:
                print('SLOUCENE SITE', nm, sorted(ks)[:6], [n for n in nodes if exp.get(n, '?') == '?'][:6])
    print('porovnani: %d rozdilu, ocekavanych uzlu %d, siti KiCad %d' % (bad, len(exp), len(kn)))
    return bad

KB = os.environ.get('KBTOOLS', r'G:\My Drive\JNJ-HAZ\11_Kicad_lib_PLUS_AI\KiCAD_AI_check')

def kbtools():
    """kbtools ze znalostni baze (checks_schstyle, sch_fieldfix); None, kdyz neni k dispozici."""
    if not os.path.isdir(os.path.join(KB, 'kbtools')):
        print('kbtools nenalezeno (%s) - kontrola stabni kultury se preskakuje' % KB)
        return None
    sys.path.insert(0, KB)
    try:
        from kbtools import checks_schstyle, sch_fieldfix
        return checks_schstyle, sch_fieldfix
    except ImportError as e:
        print('kbtools nelze nacist (%s) - kontrola stabni kultury se preskakuje' % e)
        return None

def style(sch, S):
    """Odsunuti kolidujicich poli (jen pozice textu, zapojeni se nemeni) a kontrola STY-*."""
    kb = kbtools()
    if not kb:
        return
    chk, fix = kb
    n, uns = fix.run(sch, rounds=3)
    print('sch_fieldfix: posunuto poli %d, nevyreseno %d' % (n, len(uns)))
    for u in uns:
        print('   ', u)
    pdf = os.path.join(S, 'sch.pdf')
    chk.export_pdf(sch, pdf)
    findings, pages = chk.run(sch, pdf, png_dir=os.path.join(S, 'styl'))
    import json
    from kbtools.findings import summary
    json.dump({'summary': summary(findings), 'pages': pages, 'findings': [f.__dict__ for f in findings]},
              open(os.path.join(S, 'styl.json'), 'w', encoding='utf-8'), ensure_ascii=False, indent=1, default=str)
    for p in pages:
        print('  str. %d %-16s %s' % (p['page'], p['sheet'], p['metrics']))
    print('stabni kultura:', summary(findings), '(podrobnosti out/styl.json, obrazky out/styl/)')

if __name__ == '__main__':
    write()
    S = os.path.join(HERE, 'out'); os.makedirs(S, exist_ok=True)
    sch = os.path.join(OUT, PROJ + '.kicad_sch')
    style(sch, S)
    r = subprocess.run([CLI, 'sch', 'erc', '--severity-all', '-o', os.path.join(S, 'erc.rpt'), sch], capture_output=True, text=True)
    rpt = open(os.path.join(S, 'erc.rpt'), encoding='utf-8').read()
    print(re.search(r'ERC messages.*', rpt).group(0))
    cnt = {}
    for m in re.finditer(r'^\[(\w+)\]', rpt, re.M):
        cnt[m.group(1)] = cnt.get(m.group(1), 0) + 1
    print(cnt)
    r = subprocess.run([CLI, 'sch', 'export', 'netlist', '-o', os.path.join(S, 'net.net'), sch], capture_output=True, text=True)
    if r.stdout.strip() or r.stderr.strip():
        print((r.stdout + r.stderr).strip()[-300:])
    compare(os.path.join(S, 'net.net'))
    if len(sys.argv) > 2:
        subprocess.run([CLI, 'sch', 'export', 'pdf', '-o', os.path.join(S, 'sch.pdf'), sch], capture_output=True)
        for f in os.listdir(S):
            if f.endswith('.png'):
                os.remove(os.path.join(S, f))
        subprocess.run(['pdftoppm', '-r', sys.argv[2], '-png', os.path.join(S, 'sch.pdf'), os.path.join(S, 'pg')])
