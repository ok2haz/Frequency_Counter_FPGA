# Generator schematu KiCad 10: knihovni symboly, vlastni symboly, umisteni, vodice + jmena siti.
import os, re, uuid, math

KLIB = r'C:\Program Files\KiCad\10.0\share\kicad\symbols'
PROJ = 'FPGA_Counter_Input_Module_2_1'
CLIB = 'vstup'
U = lambda: str(uuid.uuid4())
F = lambda v: ('%.4f' % v).rstrip('0').rstrip('.') if v != int(v) else str(int(v))

# ---------------------------------------------------------------- knihovny KiCad
_libtxt = {}
def _lib(lib):
    if lib not in _libtxt:
        _libtxt[lib] = open(os.path.join(KLIB, lib + '.kicad_sym'), encoding='utf-8').read()
    return _libtxt[lib]

def _block(txt, start):
    d = 0; i = start; n = len(txt)
    while i < n:
        c = txt[i]
        if c == '"':
            i += 1
            while txt[i] != '"':
                i += 2 if txt[i] == '\\' else 1
        elif c == '(':
            d += 1
        elif c == ')':
            d -= 1
            if d == 0:
                return txt[start:i + 1]
        i += 1
    raise ValueError('neuzavreny blok')

def _find_sym(lib, name):
    t = _lib(lib)
    m = re.search(r'\n\t\(symbol "%s"' % re.escape(name), t)
    if not m:
        raise KeyError('%s:%s' % (lib, name))
    return _block(t, m.start() + 2)

def _props(b):
    return dict(re.findall(r'\(property "([^"]+)" "((?:[^"\\]|\\.)*)"', b))

def lib_symbol(lib, name):
    """ploche (bez extends) telo symbolu, prejmenovane na lib:name"""
    b = _find_sym(lib, name)
    m = re.search(r'\(extends "([^"]+)"\)', b)
    if m:
        parent = m.group(1)
        pb = lib_symbol(lib, parent)[1]
        child = _props(b)
        for k, v in child.items():
            pb = re.sub(r'(\(property "%s" ")((?:[^"\\]|\\.)*)(")' % re.escape(k), lambda mm: mm.group(1) + v.replace('\\', '\\\\') + mm.group(3), pb, count=1)
        pb = pb.replace('(symbol "%s:%s"' % (lib, parent), '(symbol "%s:%s"' % (lib, name), 1)
        pb = re.sub(r'\(symbol "%s_(\d+_\d+)"' % re.escape(parent), lambda mm: '(symbol "%s_%s"' % (name, mm.group(1)), pb)
        b = pb
    else:
        b = b.replace('(symbol "%s"' % name, '(symbol "%s:%s"' % (lib, name), 1)
    return lib, b

def pins_of(body):
    """[(cislo, jmeno, typ, x, y, uhel)] z tela symbolu"""
    out = []
    for m in re.finditer(r'\(pin (\w+) \w+\s*\(at ([-\d.]+) ([-\d.]+) ([-\d.]+)\)(.*?)\(number "([^"]*)"', body, re.S):
        nm = re.search(r'\(name "((?:[^"\\]|\\.)*)"', m.group(5))
        out.append((m.group(6), nm.group(1) if nm else '', m.group(1), float(m.group(2)), float(m.group(3)), float(m.group(4))))
    return out

# ---------------------------------------------------------------- vlastni symboly
def custom_ic(name, pins, width=15.24, desc='', ref='U', fp='', ds=''):
    """pins: [(cislo, jmeno, strana L/R/T/B, typ)]; vraci telo symbolu (bez prefixu knihovny)"""
    side = {s: [p for p in pins if p[2] == s] for s in 'LRTB'}
    nlr = max(len(side['L']), len(side['R']), 1)
    tl = math.ceil((max([len(p[1]) for p in side['T']] or [0]) * 1.0 + 1.0) / 2.54) * 2.54 if side['T'] else 0
    bl = math.ceil((max([len(p[1]) for p in side['B']] or [0]) * 1.0 + 1.0) / 2.54) * 2.54 if side['B'] else 0
    h = nlr * 2.54 + 2.54 + tl + bl
    w = max(width, (max(len(side['T']), len(side['B'])) + 1) * 5.08)
    w = math.ceil(w / 5.08) * 5.08
    y0 = h / 2 - tl - 2.54
    out = ['(symbol "%s" (pin_names (offset 1.016)) (exclude_from_sim no) (in_bom yes) (on_board yes)' % name]
    def prop(k, v, x, y, hide=False):
        out.append('(property "%s" "%s" (at %s %s 0) (effects (font (size 1.27 1.27))%s))' % (k, v, F(x), F(y), ' (hide yes)' if hide else ''))
    prop('Reference', ref, 0, h / 2 + 1.27); prop('Value', name, 0, -h / 2 - 1.27)
    prop('Footprint', fp, 0, -h / 2 - 3.81, True); prop('Datasheet', ds, 0, -h / 2 - 6.35, True)
    prop('Description', desc, 0, -h / 2 - 8.89, True)
    out.append('(symbol "%s_0_1" (rectangle (start %s %s) (end %s %s) (stroke (width 0.254) (type default)) (fill (type background))))'
               % (name, F(-w / 2), F(h / 2), F(w / 2), F(-h / 2)))
    pl = []
    for s in 'LRTB':
        lst = side[s]
        for i, (num, nm, _, typ) in enumerate(lst):
            if s in 'LR':
                y = y0 - i * 2.54
                x = -w / 2 - 2.54 if s == 'L' else w / 2 + 2.54
                a = 0 if s == 'L' else 180
            else:
                x = -(len(lst) - 1) * 5.08 / 2 + i * 5.08
                x = round(x / 2.54) * 2.54
                y = h / 2 + 2.54 if s == 'T' else -h / 2 - 2.54
                a = 270 if s == 'T' else 90
            pl.append('(pin %s line (at %s %s %d) (length 2.54) (name "%s" (effects (font (size 1.27 1.27)))) (number "%s" (effects (font (size 1.27 1.27)))))'
                      % (typ, F(x), F(y), a, nm, num))
    out.append('(symbol "%s_1_1" %s)' % (name, ' '.join(pl)))
    out.append('(embedded_fonts no))')
    return ' '.join(out)

def power_sym(net, gnd=False):
    """napajeci symbol podle power:+5V / power:GND, prejmenovany na net"""
    _, b = lib_symbol('power', 'GND' if gnd else '+5V')
    src = 'GND' if gnd else '+5V'
    b = b.replace('(symbol "power:%s"' % src, '(symbol "%s"' % net, 1)
    b = re.sub(r'\(symbol "%s_(\d+_\d+)"' % re.escape(src), lambda m: '(symbol "%s_%s"' % (net, m.group(1)), b)
    b = re.sub(r'(\(property "Value" ")[^"]*(")', lambda m: m.group(1) + net + m.group(2), b, count=1)
    b = re.sub(r'(\(name ")%s(")' % re.escape(src), lambda m: m.group(1) + net + m.group(2), b)
    b = re.sub(r'(\(property "Description" ")(?:[^"\\]|\\.)*(")', lambda m: m.group(1) + 'Napajeci sit ' + net + m.group(2), b, count=1)
    return b

# ---------------------------------------------------------------- list schematu
class Sheet:
    def __init__(self, fname, title, paper='A2', page='1', comment=''):
        self.fname, self.title, self.paper, self.page, self.comment = fname, title, paper, page, comment
        self.uuid = U(); self.syms = {}; self.items = []; self.comps = []; self.pwr_n = [0]
        self.path = None

    def use(self, libid, body):
        self.syms[libid] = body

    def text(self, x, y, s, size=2.0, bold=False):
        self.items.append('(text "%s" (exclude_from_sim no) (at %s %s 0) (effects (font (size %s %s)%s) (justify left bottom)) (uuid "%s"))'
                          % (s.replace('"', "'"), F(x), F(y), F(size), F(size), ' (bold yes)' if bold else '', U()))

    def wire(self, x1, y1, x2, y2):
        self.items.append('(wire (pts (xy %s %s) (xy %s %s)) (stroke (width 0) (type default)) (uuid "%s"))' % (F(x1), F(y1), F(x2), F(y2), U()))

    def rect(self, x1, y1, x2, y2):
        self.items.append('(rectangle (start %s %s) (end %s %s) (stroke (width 0.2) (type dash)) (fill (type none)) (uuid "%s"))' % (F(x1), F(y1), F(x2), F(y2), U()))

    def nc(self, x, y):
        self.items.append('(no_connect (at %s %s) (uuid "%s"))' % (F(x), F(y), U()))

    def label(self, net, x, y, d, glob=False):
        ang = {(1, 0): 0, (-1, 0): 180, (0, -1): 90, (0, 1): 270}[d]
        just = 'left' if ang in (0, 90) else 'right'
        if glob:
            self.items.append('(global_label "%s" (shape bidirectional) (at %s %s %d) (fields_autoplaced yes) (effects (font (size 1.27 1.27)) (justify %s)) (uuid "%s") '
                              '(property "Intersheetrefs" "${INTERSHEET_REFS}" (at %s %s 0) (effects (font (size 1.27 1.27)) (hide yes))))'
                              % (net, F(x), F(y), ang, just, U(), F(x), F(y)))
        else:
            self.items.append('(label "%s" (at %s %s %d) (effects (font (size 1.27 1.27)) (justify %s bottom)) (uuid "%s"))' % (net, F(x), F(y), ang, just, U()))

    def power(self, net, x, y, d):
        gnd = net in ('GND',)
        libid = '%s:%s' % (CLIB, net)
        self.use(libid, power_sym(net, gnd).replace('(symbol "%s"' % net, '(symbol "%s"' % libid, 1))
        base = (0, 1) if gnd else (0, -1)       # smer grafiky na obrazovce (y dolu)
        rot = {((0, -1), (0, -1)): 0, ((0, -1), (0, 1)): 180, ((0, -1), (-1, 0)): 90, ((0, -1), (1, 0)): 270,
               ((0, 1), (0, 1)): 0, ((0, 1), (0, -1)): 180, ((0, 1), (1, 0)): 90, ((0, 1), (-1, 0)): 270}[(base, d)]
        self.pwr_n[0] += 1
        self.comps.append(dict(libid=libid, ref='#PWR%s%03d' % (self.page, self.pwr_n[0]), val=net, x=x, y=y, rot=rot, pins=['1'], fp='', ds='', dnp=False, fields={}, hide_ref=True))

    def place(self, libid, body, ref, val, x, y, nets, fp='', ds='', dnp=False, fields=None, stub=2.54):
        """nets: {cislo_pinu: sit}; sit '' nebo None = nezapojeno (no_connect); 'G:X' = globalni; napajeci site z POWER"""
        self.use(libid, body)
        pins = pins_of(body)
        seen = set()
        lev = {}
        for sd in (90, 270):
            row = sorted([p for p in pins if p[5] == sd], key=lambda p: p[3])
            for k, p in enumerate(row):
                lev[p[0]] = k % 3
        for num, nm, typ, px, py, a in pins:
            if num in seen and (num not in nets):
                continue
            seen.add(num)
            sx, sy = x + px, y - py
            ar = math.radians(a)
            dx, dy = -round(math.cos(ar)), round(math.sin(ar))
            net = nets.get(num, nets.get(nm, None))
            if net is None or net == '':
                if typ in ('no_connect', 'free'):
                    continue
                self.nc(sx, sy); continue
            st = stub + (lev.get(num, 0) * 3.81 if dy != 0 and not (len(pins) <= 2) else 0)
            ex, ey = sx + dx * st, sy + dy * st
            self.wire(sx, sy, ex, ey)
            if net in POWER:
                self.power(net, ex, ey, (dx, dy))
            elif net.startswith('G:'):
                self.label(net[2:], ex, ey, (dx, dy), glob=True)
            else:
                self.label(net, ex, ey, (dx, dy))
        two = all(abs(p[3]) < 0.1 for p in pins) and len(pins) <= 2
        rc = re.findall(r'\(rectangle\s*\(start ([-\d.]+) ([-\d.]+)\)\s*\(end ([-\d.]+) ([-\d.]+)\)', body)
        box = None
        if rc and not two:
            xs = [float(v) for r_ in rc for v in (r_[0], r_[2])]; ys = [float(v) for r_ in rc for v in (r_[1], r_[3])]
            box = (max(xs), max(ys), min(ys))
        self.comps.append(dict(libid=libid, ref=ref, val=val, x=x, y=y, rot=0, pins=sorted({p[0] for p in pins}), fp=fp, ds=ds, dnp=dnp, fields=fields or {}, hide_ref=False, two=two, box=box))

    def render(self, root_uuid, inst_path):
        o = ['(kicad_sch (version 20260306) (generator "eeschema") (generator_version "10.0") (uuid "%s") (paper "%s")' % (self.uuid, self.paper)]
        o.append('(title_block (title "%s") (date "2026-11-27") (rev "v10") (company "OK2HAZ - GPSDO citac, vstupni modul") (comment 1 "%s") (comment 2 "Generovano z Frequency_Counter_Input_Module/*.md (v10); vyvody overeny v PDF, [?] = overit"))'
                 % (self.title, self.comment))
        o.append('(lib_symbols %s)' % ' '.join(self.syms[k] for k in sorted(self.syms)))
        for c in self.comps:
            props = [('Reference', c['ref'], c['hide_ref']), ('Value', c['val'], False), ('Footprint', c['fp'], True), ('Datasheet', c['ds'], True)]
            props += [(k, v, True) for k, v in c['fields'].items()]
            pr = []
            for i, (k, v, hide) in enumerate(props):
                cen = not c.get('two', True)
                bx = c.get('box')
                if bx and k in ('Reference', 'Value'):
                    px = c['x'] + bx[0] + 1.0
                    py = c['y'] - bx[1] - 1.0 if k == 'Reference' else c['y'] - bx[2] + 2.2
                elif k == 'Reference':
                    px, py = (c['x'], c['y'] - 1.6) if cen else (c['x'] + 2.5, c['y'] - 1.0)
                elif k == 'Value':
                    px, py = (c['x'], c['y'] + 1.6) if cen else (c['x'] + 2.5, c['y'] + 1.5)
                else:
                    px, py = c['x'], c['y']
                if c['ref'].startswith('#PWR') and k == 'Value':
                    px, py = c['x'], c['y'] + (-3.8 if c['rot'] == 0 and c['val'] != 'GND' else 3.8)
                pr.append('(property "%s" "%s" (at %s %s 0) (effects (font (size 1.27 1.27))%s%s))'
                          % (k, v.replace('"', "'"), F(px), F(py), ' (justify left)' if k in ('Reference', 'Value') and (c.get('two') or c.get('box')) and not c['ref'].startswith('#') else '', ' (hide yes)' if hide else ''))
            o.append('(symbol (lib_id "%s") (at %s %s %d) (unit 1) (exclude_from_sim no) (in_bom %s) (on_board yes) (dnp %s) (uuid "%s") %s %s (instances (project "%s" (path "%s" (reference "%s") (unit 1)))))'
                     % (c['libid'], F(c['x']), F(c['y']), c['rot'], 'no' if c['ref'].startswith('#') else 'yes', 'yes' if c['dnp'] else 'no', U(), ' '.join(pr),
                        ' '.join('(pin "%s" (uuid "%s"))' % (p, U()) for p in c['pins']), PROJ, inst_path, c['ref']))
        o += self.items
        o.append('(sheet_instances (path "/" (page "%s")))' % self.page if inst_path == '/' + root_uuid and self.uuid == root_uuid else '')
        o.append('(embedded_fonts no))')
        return '\n'.join(o)

POWER = {'GND', 'VBUS', '+5V3', '+3V3', '+3V3_ECL', '+3V3_D', '+3V57_CO', '+5V_A', '-5V_A', '+5V_B', '-5V_B', '+2V5'}

# ---------------------------------------------------------------- jednoduche rozmisteni
class Layout:
    """bloky skladane do sloupcu; v bloku soucastky zleva doprava v radcich"""
    def __init__(self, sheet, x0=20, y0=30, colw=190):
        self.s, self.x, self.y, self.x0, self.y0, self.colw = sheet, x0, y0, x0, y0, colw

    def block(self, title, items, width=None, newcol=False):
        """items: [(sirka, vyska, funkce(x, y))]; funkce umisti soucastku se stredem v (x, y)"""
        width = width or self.colw - 10
        if newcol:
            self.x += self.colw; self.y = self.y0
        bx, by = self.x, self.y
        cx, cy, rowh = bx + 4, by + 10, 0
        for w, h, fn in items:
            if cx + w > bx + width and cx > bx + 4:
                cx = bx + 4; cy += rowh; rowh = 0
            fn(round((cx + w / 2) / 1.27) * 1.27, round((cy + h / 2) / 1.27) * 1.27)
            cx += w; rowh = max(rowh, h)
        bh = cy + rowh - by + 4
        self.s.rect(bx, by, bx + width, by + bh)
        self.s.text(bx + 2, by + 5, title, 2.0, True)
        self.y = by + bh + 6
        return bh
