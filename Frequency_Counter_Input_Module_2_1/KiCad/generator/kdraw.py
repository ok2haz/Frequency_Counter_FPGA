# Rucni kresleni schematu KiCad 10: symboly s otocenim a jednotkami, vodice, hierarchie, instance listu,
# kontrola netlistu proti zamyslenemu zapojeni.
import os, re, sys, math, uuid
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kgen as K

PROJ = 'FPGA_Counter_Input_Module_2_1'
CLIB = 'vstup'
U = lambda: str(uuid.uuid4())
def F(v):
    v = round(v, 4)
    return str(int(v)) if v == int(v) else ('%.4f' % v).rstrip('0').rstrip('.')
def snap(v):
    return round(round(v / 1.27) * 1.27, 3)

POWER = {'GND', 'VBUS', '+5V3', '+3V3', '+3V3_ECL', '+3V3_D', '+5V_A', '-5V_A', '+5V_B', '-5V_B', '+2V5'}

# ------------------------------------------------------------------ vlastni symboly (vyvody overene v PDF)
def _pin(num, name, x, y, ang, typ='passive', length=2.54, hide=False):
    return ('(pin %s line (at %s %s %d) (length %s)%s (name "%s" (effects (font (size 1.27 1.27)))) (number "%s" (effects (font (size 1.27 1.27)))))'
            % (typ, F(x), F(y), ang, F(length), ' (hide yes)' if hide else '', name, num))

def custom(name, units, props, pin_names=True, pin_numbers=True, desc='', fp='', ds='', ref='U'):
    """units: {cislo_jednotky: (grafika, [piny])}; jednotka 0 = spolecna"""
    o = ['(symbol "%s"%s%s (exclude_from_sim no) (in_bom yes) (on_board yes)' %
         (name, '' if pin_numbers else ' (pin_numbers (hide yes))', ' (pin_names (offset 0.762))' if pin_names else ' (pin_names (hide yes))')]
    rx, ry, vx, vy = props
    o.append('(property "Reference" "%s" (at %s %s 0) (effects (font (size 1.27 1.27)) (justify left)))' % (ref, F(rx), F(ry)))
    o.append('(property "Value" "%s" (at %s %s 0) (effects (font (size 1.27 1.27)) (justify left)))' % (name, F(vx), F(vy)))
    for k, v in (('Footprint', fp), ('Datasheet', ds), ('Description', desc)):
        o.append('(property "%s" "%s" (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))' % (k, v))
    for u in sorted(units):
        g, pins = units[u]
        o.append('(symbol "%s_%d_1" %s %s)' % (name, u, g, ' '.join(pins)))
    o.append('(embedded_fonts no))')
    return ' '.join(o)

def rect(x1, y1, x2, y2):
    return '(rectangle (start %s %s) (end %s %s) (stroke (width 0.254) (type default)) (fill (type background)))' % (F(x1), F(y1), F(x2), F(y2))
def poly(pts, fill='none', w=0.254):
    return '(polyline (pts %s) (stroke (width %s) (type default)) (fill (type %s)))' % (' '.join('(xy %s %s)' % (F(a), F(b)) for a, b in pts), F(w), fill)
def circ(x, y, r, fill='none'):
    return '(circle (center %s %s) (radius %s) (stroke (width 0.2) (type default)) (fill (type %s)))' % (F(x), F(y), F(r), fill)
def gtext(s, x, y, size=1.0):
    return '(text "%s" (at %s %s 0) (effects (font (size %s %s))))' % (s, F(x), F(y), F(size), F(size))

def sym_opa2277():
    """OPA2277 SOIC-8 (DS SBOS079C obr. 5-3): A = 1 OUT, 2 -IN, 3 +IN; B = 7 OUT, 6 -IN, 5 +IN; 8 V+, 4 V-."""
    tri = poly([(-5.08, 5.08), (-5.08, -5.08), (5.08, 0), (-5.08, 5.08)], 'background') + gtext('-', -3.8, 2.54, 1.5) + gtext('+', -3.8, -2.54, 1.5)
    a = (tri, [_pin('2', '-', -7.62, 2.54, 0, 'input'), _pin('3', '+', -7.62, -2.54, 0, 'input'), _pin('1', 'OUT', 7.62, 0, 180, 'output')])
    b = (tri, [_pin('6', '-', -7.62, 2.54, 0, 'input'), _pin('5', '+', -7.62, -2.54, 0, 'input'), _pin('7', 'OUT', 7.62, 0, 180, 'output')])
    pw = (rect(-2.54, 3.81, 2.54, -3.81), [_pin('8', 'V+', 0, 6.35, 270, 'power_in'), _pin('4', 'V-', 0, -6.35, 90, 'power_in')])
    return custom('OPA2277', {1: a, 2: b, 3: pw}, (2.0, 6.5, 2.0, -6.5), pin_names=False,
                  desc='Presny dvojity OZ, SO-8 (TI OPA2277): jednotka A, jednotka B, jednotka C napajeni',
                  fp='Package_SO:SOIC-8_3.9x4.9mm_P1.27mm', ds='https://www.ti.com/lit/ds/symlink/opa2277.pdf')

def sym_relay():
    coil = (rect(-2.54, 3.81, 2.54, -3.81) + poly([(-2.54, -3.81), (2.54, 3.81)]) + gtext('+', -1.6, 4.8),
            [_pin('1', 'A1', 0, 7.62, 270, length=3.81), _pin('8', 'A2', 0, -7.62, 90, length=3.81)])
    def pole(c, nc, no):
        g = (circ(-2.54, 0, 0.45) + circ(2.54, 0, 0.45) + circ(2.54, 2.54, 0.45) + poly([(-2.1, 0.2), (2.4, 0.75)]))
        return (g, [_pin(c, 'COM', -5.08, 0, 0), _pin(nc, 'NC', 5.08, 0, 180), _pin(no, 'NO', 5.08, 2.54, 180)])
    return custom('G6K-2F-Y', {1: coil, 2: pole('3', '2', '4'), 3: pole('6', '7', '5')}, (3.2, 1.27, 3.2, -1.27), pin_names=False,
                  desc='Rele DPDT monostabilni 5 V (Omron G6K-2F-Y): civka 1(+)-8; kontakty 3-2 (klid) / 3-4, 6-7 (klid) / 6-5',
                  fp='Relay_SMD:Relay_DPDT_Omron_G6K-2F-Y', ds='https://omronfs.omron.com/en_US/ecb/products/pdf/en-g6k.pdf', ref='K')

def sym_tmux():
    def sw(d, s, sel):
        g = (circ(-2.54, 0, 0.45) + circ(2.54, 0, 0.45) + poly([(-2.1, 0.2), (2.3, 1.6)]) +
             '(polyline (pts (xy 0 -2.54) (xy 0 0.9)) (stroke (width 0.15) (type dash)) (fill (type none)))')
        return (g, [_pin(d, 'D', -5.08, 0, 0), _pin(s, 'S', 5.08, 0, 180), _pin(sel, 'SEL', 0, -5.08, 90, typ='input')])
    pw = (rect(-5.08, 3.81, 5.08, -3.81), [_pin('13', 'VDD', -2.54, 6.35, 270, 'power_in'), _pin('12', 'NC/VL', 2.54, 6.35, 270),
                                           _pin('4', 'VSS', -2.54, -6.35, 90, 'power_in'), _pin('5', 'GND', 2.54, -6.35, 90, 'power_in')])
    return custom('TMUX6112', {1: sw('2', '3', '1'), 2: sw('15', '14', '16'), 3: sw('10', '11', '9'), 4: sw('7', '6', '8'), 5: pw},
                  (3.2, 2.54, 3.2, -2.54), pin_names=False, desc='4x SPST, log. 1 = sepnuto (TI SCDS383); pin 12 NC (DG412: VL)',
                  fp='Package_SO:TSSOP-16_4.4x5mm_P0.65mm', ds='https://www.ti.com/lit/ds/symlink/tmux6111.pdf')

def sym_lmh7322():
    tri = poly([(-7.62, 10.16), (-7.62, -10.16), (10.16, 0), (-7.62, 10.16)], 'background') + gtext('+', -6.0, 2.54, 1.5) + gtext('-', -6.0, -2.54, 1.5)
    def unit(inp, inn, q, qn, vcci, vcco, vee, rhys, rhref, le, len_, dap=None):
        p = [_pin(inp, '+', -10.16, 2.54, 0, 'input'), _pin(inn, '-', -10.16, -2.54, 0, 'input'),
             _pin(q, 'Q', 12.7, 1.27, 180, 'output', 7.62), _pin(qn, '~{Q}', 12.7, -1.27, 180, 'output', 7.62),
             _pin(vcci, 'VCCI', -5.08, 12.7, 270, 'power_in', 5.08), _pin(vcco[0], 'VCCO', -2.54, 12.7, 270, 'power_in', 7.62),
             _pin(vcco[1], 'VCCO', -2.54, 12.7, 270, 'passive', 7.62, hide=True), _pin(len_, '~{LE}', 0, 12.7, 270, 'input', 7.62),
             _pin(vee, 'VEE', -5.08, -12.7, 90, 'power_in', 5.08), _pin(le, 'LE', -2.54, -12.7, 90, 'input', 7.62),
             _pin(rhys, 'RHYS', 0, -12.7, 90, 'passive', 7.62), _pin(rhref, 'RHREF', 2.54, -12.7, 90, 'passive', 10.16)]
        if dap:
            p.append(_pin(dap, 'DAP', -5.08, -12.7, 90, 'passive', 5.08, hide=True))
        return (tri, p)
    return custom('LMH7322', {1: unit('8', '7', '23', '24', '5', ('1', '22'), '4', '6', '9', '2', '3', '25'),
                              2: unit('11', '12', '20', '19', '14', ('18', '21'), '15', '13', '10', '17', '16')},
                  (4.5, 8.0, 4.5, -8.0), pin_names=False,
                  desc='Dvojity komparator RSPECL 3,9 Gb/s, WQFN-24 (TI SNOSAU8I); nahore VCCI, VCCO, ~LE; dole VEE, LE, RHYS, RHREF; DAP = VEE',
                  fp='Package_DFN_QFN:Texas_RTW_WQFN-24-1EP_4x4mm_P0.5mm_EP2.7x2.7mm', ds='https://www.ti.com/lit/ds/symlink/lmh7322.pdf')

def sym_opa277():
    tri = poly([(-5.08, 5.08), (-5.08, -5.08), (5.08, 0), (-5.08, 5.08)], 'background') + gtext('-', -3.8, 2.54, 1.5) + gtext('+', -3.8, -2.54, 1.5)
    amp = (tri, [_pin('2', '-', -7.62, 2.54, 0, 'input'), _pin('3', '+', -7.62, -2.54, 0, 'input'), _pin('6', 'OUT', 7.62, 0, 180, 'output')])
    pw = (rect(-2.54, 3.81, 2.54, -3.81), [_pin('7', 'V+', 0, 6.35, 270, 'power_in'), _pin('4', 'V-', 0, -6.35, 90, 'power_in'),
                                          _pin('1', 'TRIM', -2.54, 0, 0, 'no_connect', 0, hide=True), _pin('8', 'TRIM', 2.54, 0, 180, 'no_connect', 0, hide=True),
                                          _pin('5', 'NC', 0, 0, 0, 'no_connect', 0, hide=True)])
    return custom('OPA277', {1: amp, 2: pw}, (2.0, 6.5, 2.0, -6.5), pin_names=False,
                  desc='Presny OZ, SO-8 (TI OPAx277): jednotka A zesilovac (- nahore), jednotka B napajeni; 1, 8 trim a 5 NC nezapojeny',
                  fp='Package_SO:SOIC-8_3.9x4.9mm_P1.27mm', ds='https://www.ti.com/lit/ds/symlink/opa2277.pdf')

def sym_box(name, w, h, pins, desc='', fp='', ds='', props=None):
    """pins: [(cislo, jmeno, x, y, uhel, typ, hide)] - x, y = konec vyvodu"""
    pp = [_pin(n, nm, x, y, a, t, 2.54, hide) for n, nm, x, y, a, t, hide in pins]
    return custom(name, {1: (rect(-w / 2, h / 2, w / 2, -h / 2), pp)}, props or (w / 2 + 0.8, h / 2 + 1.0, w / 2 + 0.8, -h / 2 - 1.0),
                  desc=desc, fp=fp, ds=ds)

def sym_lmk():
    P = [('5', 'CLK', -12.7, 5.08, 0, 'input', 0), ('6', 'nCLK', -12.7, 2.54, 0, 'input', 0), ('2', 'OE', -12.7, -5.08, 0, 'input', 0),
         ('16', 'Q0', 12.7, 10.16, 180, 'output', 0), ('14', 'Q1', 12.7, 2.54, 180, 'output', 0), ('12', 'Q2', 12.7, -5.08, 180, 'output', 0),
         ('10', 'Q3', 12.7, -10.16, 180, 'output', 0),
         ('3', 'VDD', -5.08, 15.24, 270, 'power_in', 0), ('4', 'CLK_EN', -2.54, 15.24, 270, 'input', 0), ('7', 'CLK_SEL', 0, 15.24, 270, 'input', 0),
         ('11', 'VDDO', 5.08, 15.24, 270, 'power_in', 0), ('15', 'VDDO', 5.08, 15.24, 270, 'passive', 1),
         ('1', 'GND', -2.54, -15.24, 90, 'power_in', 0), ('9', 'GND', -2.54, -15.24, 90, 'passive', 1), ('13', 'GND', -2.54, -15.24, 90, 'passive', 1),
         ('8', 'LVCMOS_CLK', 2.54, -15.24, 90, 'input', 0)]
    return sym_box('LMK00804B', 20.32, 25.4, P, 'LVPECL -> LVCMOS 1:4, TSSOP-16 (TI SNAS642A); OE, CLK_EN, CLK_SEL pull-up 51k',
                   'Package_SO:TSSOP-16_4.4x5mm_P0.65mm', 'https://www.ti.com/lit/ds/symlink/lmk00804b.pdf', props=(11.0, 14.0, 11.0, -14.0))

def sym_sy89874():
    # vyvody podle Microchip SY89874U (DS20006108B, 2018), QFN-16 3x3; Q1 se nepouziva. Stejne plosky jako SY89871U:
    # lisi se jen vyvod 5 (S2, u SY89871U vystup QA) a 6 (NC, u SY89871U ~QA) - oba nechat nezapojene (S2 = 1 vnitrnim 25k = deleni)
    P = [('12', 'IN', -10.16, 2.54, 0, 'input', 0), ('9', '~{IN}', -10.16, -2.54, 0, 'input', 0),
         ('14', 'VCC', -2.54, 17.78, 270, 'power_in', 0), ('7', 'VCC', -2.54, 17.78, 270, 'passive', 1),
         ('5', 'S2', -5.08, 17.78, 270, 'input', 0),
         ('15', 'S1', 2.54, 17.78, 270, 'input', 0), ('16', 'S0', 5.08, 17.78, 270, 'input', 0),
         ('1', 'Q0', 10.16, 2.54, 180, 'output', 0), ('2', '~{Q0}', 10.16, -2.54, 180, 'output', 0),
         ('3', 'Q1', 10.16, 7.62, 180, 'output', 0), ('4', '~{Q1}', 10.16, 5.08, 180, 'output', 0),
         ('6', 'NC', 10.16, -7.62, 180, 'no_connect', 1),
         ('11', 'VT', -5.08, -17.78, 90, 'passive', 0), ('10', 'VREF-AC', -2.54, -17.78, 90, 'output', 0),
         ('13', 'GND', 2.54, -17.78, 90, 'power_in', 0), ('17', 'EP', 2.54, -17.78, 90, 'passive', 1),
         ('8', '~{RESET}', 5.08, -17.78, 90, 'input', 0)]
    return sym_box('SY89874U', 15.24, 30.48, P, 'Delicka 1/2/4/8/16 s LVPECL vystupem 1:2, vstup do 3,2 GHz, vnitrni zakonceni 100 Ohm, QFN-16 3x3 (Microchip SY89874U); '
                   '/RESET aktivni L, S2 S1 S0 = 111: /16, S2 = 0: /1; S0-S2 a /RESET vnitrni pull-up 25k',
                   'Package_DFN_QFN:QFN-16-1EP_3x3mm_P0.5mm_EP1.7x1.7mm', 'datasheets/sy89874u.pdf', props=(8.4, 16.5, 8.4, -16.5))

def sym_madl011021():
    # MACOM MADL-011021-14150T Rev. V2: omezovac PIN + Schottky antiparalelne mezi vedenim RFIN (2) - RFOUT (5) a GND (7 = ploska);
    # 1, 3, 4, 6 N/C - MACOM doporucuje spojit se zemi (zde skryte vyvody na pozici GND)
    P = [('2', 'RFIN', -12.7, 0, 0, 'passive', 0), ('5', 'RFOUT', 12.7, 0, 180, 'passive', 0),
         ('7', 'GND', 0, -5.08, 90, 'power_in', 0),
         ('1', 'NC', 0, -5.08, 90, 'passive', 1), ('3', 'NC', 0, -5.08, 90, 'passive', 1),
         ('4', 'NC', 0, -5.08, 90, 'passive', 1), ('6', 'NC', 0, -5.08, 90, 'passive', 1)]
    return sym_box('MADL-011021', 20.32, 5.08, P, 'Omezovac PIN-Schottky 10 MHz - 6 GHz, +33 dBm CW, flat leakage +18 dBm, TDFN-6 1,5 x 1,2 mm (MACOM MADL-011021-14150T Rev. V2)',
                   'vstup:TDFN-6-1EP_1.5x1.2mm_P0.4mm_EP0.47x0.85mm', 'datasheets/MADL-011021-14150T.pdf', props=(11.0, 3.6, 11.0, -3.6))

def sym_ep33():
    P = [('2', 'CLK', -10.16, 2.54, 0, 'input', 0), ('3', '~{CLK}', -10.16, -2.54, 0, 'input', 0),
         ('7', 'Q', 10.16, 2.54, 180, 'output', 0), ('6', '~{Q}', 10.16, -2.54, 180, 'output', 0),
         ('8', 'VCC', -2.54, 10.16, 270, 'power_in', 0), ('4', 'VBB', 2.54, 10.16, 270, 'output', 0),
         ('5', 'VEE', -2.54, -10.16, 90, 'power_in', 0), ('1', 'RESET', 2.54, -10.16, 90, 'input', 0)]
    return sym_box('MC100EP33', 15.24, 15.24, P, 'ECL delicka 4, TSSOP-8 (onsemi MC10EP33/D); RESET aktivni H, 75k k VEE',
                   'Package_SO:TSSOP-8_3x3mm_P0.65mm', 'https://www.onsemi.com/pdf/datasheet/mc10ep33-d.pdf')

def sym_lt5537():
    P = [('2', 'IN+', -12.7, 2.54, 0, 'input', 0), ('3', 'IN-', -12.7, -2.54, 0, 'input', 0), ('1', 'ENBL', -5.08, 12.7, 270, 'input', 0),
         ('6', 'VCC', 2.54, 12.7, 270, 'power_in', 0), ('8', 'OUT', 12.7, 0, 180, 'output', 0), ('4', 'CAP+', -5.08, -12.7, 90, 'passive', 0),
         ('5', 'CAP-', 2.54, -12.7, 90, 'passive', 0), ('7', 'VEE', 5.08, -12.7, 90, 'power_in', 0), ('9', 'PAD', 5.08, -12.7, 90, 'passive', 1)]
    return sym_box('LT5537', 20.32, 20.32, P, 'Log. detektor 10 MHz - 1 GHz, DFN-8 (ADI LT5537fa)', 'Package_DFN_QFN:DFN-8-1EP_3x2mm_P0.5mm_EP1.75x1.45mm',
                   'datasheets/LT5537fa.pdf')

def sym_ad8307():
    # vyvody a cisla podle ok2haz.lib (AD8307) a ADI AD8307 rev. B, SOIC-8
    P = [('8', 'INP', -10.16, 2.54, 0, 'input', 0), ('1', 'INM', -10.16, -2.54, 0, 'input', 0),
         ('6', 'ENB', -2.54, 12.7, 270, 'input', 0), ('7', 'VPS', 2.54, 12.7, 270, 'power_in', 0),
         ('2', 'COM', -2.54, -12.7, 90, 'power_in', 0), ('3', 'OFS', 2.54, -12.7, 90, 'passive', 0),
         ('4', 'OUT', 10.16, 2.54, 180, 'output', 0), ('5', 'INT', 10.16, -2.54, 180, 'passive', 0)]
    return sym_box('AD8307', 15.24, 20.32, P, 'Log. detektor DC - 500 MHz, 92 dB, 25 mV/dB, SOIC-8 (ADI AD8307 rev. B)',
                   'Package_SO:SOIC-8_3.9x4.9mm_P1.27mm', 'datasheets/AD8307.pdf')

def sym_ad8317():
    # telo 25,4 x 20,32: spodni vyvody (svisla jmena) nesmi zasahovat do jmen bocnich vyvodu (STY-TXT-01, revize 2026-11-28)
    P = [('1', 'INHI', -15.24, 2.54, 0, 'input', 0), ('8', 'INLO', -15.24, -2.54, 0, 'input', 0), ('7', 'VPOS', 0, 12.7, 270, 'power_in', 0),
         ('5', 'VOUT', 15.24, 2.54, 180, 'output', 0), ('4', 'VSET', 15.24, -2.54, 180, 'input', 0), ('2', 'COMM', -5.08, -12.7, 90, 'power_in', 0),
         ('9', 'EPAD', -5.08, -12.7, 90, 'passive', 1), ('3', 'CLPF', 0, -12.7, 90, 'passive', 0), ('6', 'TADJ', 5.08, -12.7, 90, 'passive', 0)]
    return sym_box('AD8317', 25.4, 20.32, P, 'Log. detektor 1 MHz - 10 GHz, LFCSP-8 2x3 mm CP-8-23 (ADI AD8317 rev. D)',
                   'Package_CSP:LFCSP-8-1EP_3x2mm_P0.5mm_EP1.6x1.65mm', 'datasheets/ad8317.pdf')

def sym_tlv759():
    P = [('6', 'IN', -10.16, 2.54, 0, 'power_in', 0), ('4', 'EN', -10.16, -2.54, 0, 'input', 0), ('1', 'OUT', 10.16, 2.54, 180, 'power_out', 0),
         ('2', 'FB', 10.16, -2.54, 180, 'input', 0), ('5', 'DNC', 0, 7.62, 270, 'no_connect', 0), ('3', 'GND', 0, -7.62, 90, 'power_in', 0),
         ('7', 'PAD', 0, -7.62, 90, 'passive', 1)]
    return sym_box('TLV759P', 15.24, 10.16, P, 'LDO 1 A nastavitelny, VFB 0,55 V, WSON-6 DRV (TI SBVS352A)',
                   'Package_SON:WSON-6-1EP_2x2mm_P0.65mm_EP1x1.6mm', 'https://www.ti.com/lit/ds/symlink/tlv759p.pdf')

def sym_bav199():
    """Nexperia BAV199 (SOT-23): 1 = A1, 2 = K2, 3 = K1/A2 - dve diody v serii (DS Rev. 2020)."""
    g = (poly([(-5.08, 0), (5.08, 0)]) +
         poly([(-3.81, 1.27), (-1.27, 0), (-3.81, -1.27), (-3.81, 1.27)], 'outline') + poly([(-1.27, 1.27), (-1.27, -1.27)]) +
         poly([(1.27, 1.27), (3.81, 0), (1.27, -1.27), (1.27, 1.27)], 'outline') + poly([(3.81, 1.27), (3.81, -1.27)]) +
         poly([(0, 0), (0, -2.54)]) + circ(0, 0, 0.3, 'outline'))
    pins = [_pin('1', 'A1', -7.62, 0, 0), _pin('2', 'K2', 7.62, 0, 180), _pin('3', 'K1A2', 0, -5.08, 90)]
    return custom('BAV199', {1: (g, pins)}, (0, 3.2, 0, -7.0), pin_names=False, ref='D',
                  desc='Dvojita nizkosvodova dioda v serii, SOT-23 (Nexperia BAV199): 1 A1, 2 K2, 3 K1/A2',
                  fp='Package_TO_SOT_SMD:SOT-23', ds='datasheets/BAV199.pdf')

def sym_smaj_uni():
    """Jednosmerna TVS SMAJ..A (Littelfuse): 1 = katoda (prouzek), 2 = anoda; D_SMA pad 1 = katoda."""
    g = (poly([(1.27, 1.27), (-1.27, 0), (1.27, -1.27), (1.27, 1.27)], 'outline') +
         poly([(-1.778, 1.778), (-1.27, 1.27), (-1.27, -1.27), (-0.762, -1.778)]) + poly([(-2.54, 0), (2.54, 0)]))
    pins = [_pin('1', 'K', -3.81, 0, 0, length=1.27), _pin('2', 'A', 3.81, 0, 180, length=1.27)]
    return custom('SMAJ18A', {1: (g, pins)}, (0, 2.54, 0, -2.54), pin_names=False, ref='D',
                  desc='TVS jednosmerna 600 W, VRWM 18 V, Vc 29,2 V, SMA (Littelfuse SMAJ18A): 1 K, 2 A',
                  fp='Diode_SMD:D_SMA', ds='datasheets/SMAJ-Datasheet.pdf')

def sym_relay_ok2haz():
    """Symbol rele z Counter_input_2.0 (jnj_haz:G6K-2F-Y): jednotka 1 civka 1(+)-8, jednotky 2 a 3 prepinac
    P = spolecny (dole), S = spinaci (vlevo nahore), O = rozpinaci (vpravo nahore)."""
    return open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'g6k_ok2haz.sym'), encoding='utf-8').read().strip()

CUSTOM = {'OPA277': sym_opa277, 'OPA2277': sym_opa2277, 'G6K-2F-Y': sym_relay_ok2haz, 'TMUX6112': sym_tmux, 'LMH7322': sym_lmh7322, 'LMK00804B': sym_lmk, 'SY89874U': sym_sy89874,
          'AD8307': sym_ad8307, 'AD8317': sym_ad8317, 'TLV759P': sym_tlv759, 'MADL-011021': sym_madl011021,
          'BAV199': sym_bav199, 'SMAJ18A': sym_smaj_uni}
_cache = {}
def body_of(libid):
    if libid in _cache:
        return _cache[libid]
    lib, n = libid.split(':')
    if lib == CLIB:
        if n in CUSTOM:
            b = CUSTOM[n]()
        else:
            b = K.power_sym(n, n == 'GND')
        b = b.replace('(symbol "%s"' % n, '(symbol "%s"' % libid, 1)
    else:
        b = K.lib_symbol(lib, n)[1]
    _cache[libid] = b
    return b

def unit_pins(libid, unit):
    """[(cislo, jmeno, typ, x, y, uhel)] pro jednotku (vcetne spolecne jednotky 0)"""
    b = body_of(libid)
    base = libid.split(':')[1]
    out = []
    for m in re.finditer(r'\(symbol "%s_(\d+)_(\d+)"' % re.escape(base), b):
        if int(m.group(1)) in (0, unit):
            out += K.pins_of(K._block(b, m.start()))
    return out

def lib_fp(libid):
    """Pouzdro z vlastnosti Footprint knihovniho symbolu ('' kdyz neni)."""
    m = re.search(r'\(property "Footprint" "([^"]*)"', body_of(libid))
    return m.group(1) if m else ''

def lib_prop_at(libid, prop):
    m = re.search(r'\(property "%s" "[^"]*"\s*\(at ([-\d.]+) ([-\d.]+)' % prop, body_of(libid))
    return (float(m.group(1)), float(m.group(2))) if m else (0.0, 0.0)

# ------------------------------------------------------------------ dokument (list)
class Part:
    def __init__(self, doc, libid, ref, val, x, y, rot, unit, mirror, fp, nets, fields, dnp, rp=None, vp=None):
        self.doc, self.libid, self.ref, self.val, self.x, self.y = doc, libid, ref, val, snap(x), snap(y)
        self.rot, self.unit, self.mirror, self.fp, self.nets, self.fields, self.dnp = rot, unit, mirror, fp, nets or {}, fields or {}, dnp
        self.pins = {}
        for num, nm, typ, px, py, a in unit_pins(libid, unit):
            X, Y = self.tf(px, py)
            self.pins.setdefault(num, (X, Y, typ, nm))
        self.rp, self.vp = rp, vp

    def tf(self, px, py):
        r = math.radians(self.rot)
        X = px * math.cos(r) - py * math.sin(r)
        Y = px * math.sin(r) + py * math.cos(r)
        # KiCad: nejdriv otoceni, az potom zrcadleni (mirror x preklopi y, mirror y preklopi x)
        if self.mirror == 'x':
            Y = -Y
        elif self.mirror:
            X = -X
        return (round(self.x + X, 3), round(self.y - Y, 3))

    def p(self, num):
        x, y, _, _ = self.pins[str(num)]
        return (x, y)

class Doc:
    def __init__(self, fname, title, paper='A4', comment='', ctx=None):
        self.fname, self.title, self.paper, self.comment = fname, title, paper, comment
        self.ctx = ctx or {}            # kontext instance (kanal, cislice referenci); nazvy siti a navesti se podle nej formatuji
        self.globals = set()            # nazvy globalnich navesti listu
        self.dy = 0.0                   # svisly posun vsech nasledne umistenych prvku (pro posun skupiny bez prepisu souradnic)
        self.uuid = U(); self.parts = []; self.wires = []; self.items = []; self.pwr = []; self.hl = []; self.ncs = []
        self.sheets = []
        self.xf = lambda x: x
        self.xf2 = lambda x, y: x

    # -- soucastky
    def S(self, libid, ref, val, x, y, rot=0, unit=1, mirror=False, fp='', nets=None, note='', dnp=False, rp=None, vp=None, hv=None,
          stubs=False):
        fields = {'Pozn.': note} if note else {}
        small = libid in self.SMALL                 # 2026-11-29: kondenzatory jako C_Small (vyvody +-2,54 misto +-3,81)
        if small:
            libid = self.SMALL[libid]
        y = y + self.dy
        x = self.xf2(self.xf(x), y)
        fp = fp or lib_fp(libid)          # funkcni revize 2026-11-28: vlastni symboly nesly pouzdro jen v knihovne
        p = Part(self, libid, ref, val, x, y, rot, unit, mirror, fp, {str(k): v for k, v in (nets or {}).items()}, fields, dnp, rp, vp)
        p.hv = hv if hv is not None else (libid.endswith('G6K-2F-Y') and unit != 1) or (libid.endswith('TMUX6112') and unit != 5)
        self.parts.append(p)
        if libid.endswith('G6K-2F-Y'):
            self._relay_stubs(p, stubs)
        if small:
            self._small_stubs(p)
        return p

    # maly symbol kondenzatoru: vodice v listech konci v puvodnich polohach vyvodu Device:C (0, +-3,81)
    SMALL = {'Device:C': 'Device:C_Small', 'Device:C_Trim': 'Device:C_Trim_Small'}

    def _small_stubs(self, p):
        for num, (X, Y, typ, nm) in p.pins.items():
            if not p.nets.get(num):
                continue
            ox, oy = p.tf(0, 3.81 if num == '1' else -3.81)
            ox, oy, X, Y = snap(ox), snap(oy), snap(X), snap(Y)
            if (ox, oy) != (X, Y):
                self.wires.append(((ox, oy), (X, Y)))

    # puvodni polohy vyvodu rele (symbol z prvni verze); vodice v listech konci tam
    RELAY_OLD = {1: {'1': (0, 7.62), '8': (0, -7.62)},
                 2: {'3': (-5.08, 0), '2': (5.08, 0), '4': (5.08, 2.54)},
                 3: {'6': (-5.08, 0), '7': (5.08, 0), '5': (5.08, 2.54)}}

    def _relay_stubs(self, p, stubs):
        """Nezapojene vyvody rele oznacit; stubs=True doplni vodic z puvodni polohy vyvodu civky (stare listy)."""
        for num, (X, Y, typ, nm) in p.pins.items():
            if not p.nets.get(num):
                self.ncs.append((snap(X), snap(Y)))
                continue
            if p.unit != 1 or not stubs:
                continue
            ox, oy = p.tf(*self.RELAY_OLD[p.unit][num])
            ox, oy = snap(ox), snap(oy)
            X, Y = snap(X), snap(Y)
            if (ox, oy) == (X, Y):
                continue
            pts = [(ox, oy), (X, Y)] if (ox == X or oy == Y) else [(ox, oy), (X, oy), (X, Y)]
            for a, b in zip(pts, pts[1:]):
                self.wires.append((a, b))

    def fmt(self, s):
        return s.format(**self.ctx) if self.ctx and '{' in s else s

    def W(self, *pts):
        pts = [(snap(self.xf2(self.xf(a), b + self.dy)), snap(b + self.dy)) for a, b in pts]
        for (x1, y1), (x2, y2) in zip(pts, pts[1:]):
            if (x1, y1) == (x2, y2):
                continue
            if x1 != x2 and y1 != y2:
                raise ValueError('sikmy vodic %s -> %s v %s' % ((x1, y1), (x2, y2), self.fname))
            self.wires.append(((x1, y1), (x2, y2)))

    def P(self, net, x, y, rot=0):
        """napajeci symbol (vyvod v bode x, y); rot 0 = sipka nahoru (GND dolu)"""
        y = y + self.dy
        self.pwr.append((self.fmt(net), snap(self.xf2(self.xf(x), y)), snap(y), rot))

    def H(self, name, x, y, ang, shape='input'):
        """hierarchicke navesti; ang 0 = navesti vpravo od bodu, 180 vlevo, 90 nahoru, 270 dolu"""
        y = y + self.dy
        self.hl.append((self.fmt(name), snap(self.xf2(self.xf(x), y)), snap(y), ang, shape))

    def L(self, name, x, y, ang):
        y = y + self.dy
        self.items.append(('label', self.fmt(name), snap(self.xf2(self.xf(x), y)), snap(y), ang))

    def G(self, name, x, y, ang, shape='passive'):
        """globalni navesti (tvar vlajky); jmeno musi byt v cele navrhu jedinecne, proto jen v listech bez opakovane instance"""
        name = self.fmt(name)
        self.globals.add(name)
        y = y + self.dy
        self.items.append(('glabel', name, snap(self.xf2(self.xf(x), y)), snap(y), ang, shape))

    def N(self, x, y):
        y = y + self.dy
        self.ncs.append((snap(self.xf2(self.xf(x), y)), snap(y)))

    def T(self, x, y, s, size=1.27, bold=False):
        y = y + self.dy
        self.items.append(('text', s, snap(self.xf2(self.xf(x), y)), snap(y), size, bold))

    def B(self, x1, y1, x2, y2, title=''):
        self.items.append(('box', snap(self.xf(x1)), snap(y1), snap(self.xf(x2)), snap(y2)))
        if title:
            self.T(x1 + 1.27, y1 + 2.54, title, 1.5, True)

    # -- vystup
    def _junctions(self):
        segs = list(self.wires)
        pts = set()
        for a, b in segs:
            pts.add(a); pts.add(b)
        anchor = set(pts)
        for p in self.parts:
            for num, (X, Y, typ, nm) in p.pins.items():
                anchor.add((X, Y))
        for net, x, y, rot in self.pwr:
            anchor.add((x, y))
        for name, x, y, ang, shape in self.hl:
            anchor.add((x, y))
        for it in self.items:
            if it[0] in ('label', 'glabel'):
                anchor.add((it[2], it[3]))
        # rozdelit usecky v bodech, ktere na nich lezi
        changed = True
        while changed:
            changed = False
            new = []
            for a, b in segs:
                cut = None
                for q in anchor:
                    if q in (a, b):
                        continue
                    if a[0] == b[0] == q[0] and min(a[1], b[1]) < q[1] < max(a[1], b[1]):
                        cut = q; break
                    if a[1] == b[1] == q[1] and min(a[0], b[0]) < q[0] < max(a[0], b[0]):
                        cut = q; break
                if cut:
                    new += [(a, cut), (cut, b)]; changed = True
                else:
                    new.append((a, b))
            segs = new
        deg = {}
        for a, b in segs:
            deg[a] = deg.get(a, 0) + 1; deg[b] = deg.get(b, 0) + 1
        pinpts = {}
        for p in self.parts:
            for num, (X, Y, typ, nm) in p.pins.items():
                pinpts[(X, Y)] = pinpts.get((X, Y), 0) + 1
        for net, x, y, rot in self.pwr:
            pinpts[(x, y)] = pinpts.get((x, y), 0) + 1
        js = [q for q, d in deg.items() if d >= 3 or (d >= 2 and pinpts.get(q, 0) >= 1)]
        return segs, js

    def _auto_nc(self, segs):
        """Kazdy nezapojeny vyvod (nic na nem nekonci: vodic, navesti, napajeci symbol, jiny vyvod) dostane krizek no_connect.
        Skryte vyvody typu no_connect (TRIM, NC) se nekresli."""
        used = set(self.ncs)
        for a, b in segs:
            used.add(a); used.add(b)
        for net, x, y, rot in self.pwr:
            used.add((x, y))
        for name, x, y, ang, shape in self.hl:
            used.add((x, y))
        for it in self.items:
            if it[0] in ('label', 'glabel'):
                used.add((it[2], it[3]))
        cnt = {}
        for p in self.parts:
            for num, (X, Y, typ, nm) in p.pins.items():
                cnt[(snap(X), snap(Y))] = cnt.get((snap(X), snap(Y)), 0) + 1
        for p in self.parts:
            for num, (X, Y, typ, nm) in p.pins.items():
                q = (snap(X), snap(Y))
                if q in used or cnt[q] > 1 or typ == 'no_connect':
                    continue
                self.ncs.append(q); used.add(q)

    def render(self, insts, root_uuid, page_of, pwr_counter):
        """insts: [(cesta, ctx)]; ctx pro formatovani referenci"""
        o = ['(kicad_sch (version 20260306) (generator "eeschema") (generator_version "10.0") (uuid "%s") (paper "%s")' % (self.uuid, self.paper)]
        o.append('(title_block (title "%s") (date "2026-11-28") (rev "v11") (company "OK2HAZ - GPSDO citac, vstupni modul") (comment 1 "%s"))'
                 % (self.title, self.comment))
        libs = sorted({p.libid for p in self.parts} | {'%s:%s' % (CLIB, n) for n, *_ in self.pwr})
        o.append('(lib_symbols %s)' % ' '.join(body_of(l) for l in libs))
        for p in self.parts:
            o.append(self._sym(p, insts))
        for net, x, y, rot in self.pwr:
            libid = '%s:%s' % (CLIB, net)
            refs = []
            for path, ctx in insts:
                pwr_counter[0] += 1
                refs.append((path, '#PWR%04d' % pwr_counter[0]))
            gnd = net == 'GND'
            vy = (3.8 if gnd else -3.8)
            if rot in (90, 270):
                vx, vy2 = (-3.0 if rot == 90 else 3.0), 0
            else:
                vx, vy2 = 0, (vy if rot == 0 else -vy)
            o.append('(symbol (lib_id "%s") (at %s %s %d) (unit 1) (exclude_from_sim no) (in_bom no) (on_board yes) (dnp no) (uuid "%s") '
                     '(property "Reference" "#PWR" (at %s %s 0) (effects (font (size 1.27 1.27)) (hide yes))) '
                     '(property "Value" "%s" (at %s %s 0) (effects (font (size 1.27 1.27)))) '
                     '(property "Footprint" "" (at %s %s 0) (effects (font (size 1.27 1.27)) (hide yes))) '
                     '(property "Datasheet" "" (at %s %s 0) (effects (font (size 1.27 1.27)) (hide yes))) (pin "1" (uuid "%s")) '
                     '(instances (project "%s" %s)))'
                     % (libid, F(x), F(y), rot, U(), F(x), F(y), net, F(x + vx), F(y + vy2), F(x), F(y), F(x), F(y), U(), PROJ,
                        ' '.join('(path "%s" (reference "%s") (unit 1))' % (pa, r) for pa, r in refs)))
        segs, js = self._junctions()
        self._auto_nc(segs)
        for a, b in segs:
            o.append('(wire (pts (xy %s %s) (xy %s %s)) (stroke (width 0) (type default)) (uuid "%s"))' % (F(a[0]), F(a[1]), F(b[0]), F(b[1]), U()))
        for x, y in js:
            o.append('(junction (at %s %s) (diameter 0) (color 0 0 0 0) (uuid "%s"))' % (F(x), F(y), U()))
        for x, y in self.ncs:
            o.append('(no_connect (at %s %s) (uuid "%s"))' % (F(x), F(y), U()))
        for name, x, y, ang, shape in self.hl:
            just = 'left' if ang in (0, 90) else 'right'
            o.append('(hierarchical_label "%s" (shape %s) (at %s %s %d) (effects (font (size 1.27 1.27)) (justify %s)) (uuid "%s"))'
                     % (name, shape, F(x), F(y), ang, just, U()))
        for it in self.items:
            if it[0] == 'label':
                _, name, x, y, ang = it
                just = 'left' if ang in (0, 90) else 'right'
                o.append('(label "%s" (at %s %s %d) (effects (font (size 1.27 1.27)) (justify %s bottom)) (uuid "%s"))' % (name, F(x), F(y), ang, just, U()))
            elif it[0] == 'glabel':
                _, name, x, y, ang, shape = it
                just = 'left' if ang in (0, 90) else 'right'
                o.append('(global_label "%s" (shape %s) (at %s %s %d) (fields_autoplaced yes) (effects (font (size 1.27 1.27)) (justify %s)) (uuid "%s") '
                         '(property "Intersheetrefs" "${INTERSHEET_REFS}" (at %s %s 0) (effects (font (size 1.27 1.27)) (justify %s) (hide yes))))'
                         % (name, shape, F(x), F(y), ang, just, U(), F(x), F(y), just))
            elif it[0] == 'text':
                _, s, x, y, size, bold = it
                o.append('(text "%s" (exclude_from_sim no) (at %s %s 0) (effects (font (size %s %s)%s) (justify left bottom)) (uuid "%s"))'
                         % (s.replace('"', "'"), F(x), F(y), F(size), F(size), ' (bold yes)' if bold else '', U()))
            elif it[0] == 'box':
                _, x1, y1, x2, y2 = it
                o.append('(rectangle (start %s %s) (end %s %s) (stroke (width 0.15) (type dash)) (fill (type none)) (uuid "%s"))' % (F(x1), F(y1), F(x2), F(y2), U()))
        for sh in self.sheets:
            o.append(sh)
        if self.uuid == root_uuid:
            o.append('(sheet_instances (path "/" (page "1")))')
        o.append('(embedded_fonts no))')
        return '\n'.join(o)

    def _sym(self, p, insts):
        two = len(p.pins) == 2 and p.libid.startswith('Device:')
        props = []
        fa = p.rot if p.rot in (90, 270) else 0
        def pr(k, v, x, y, hide=False, just=None):
            props.append('(property "%s" "%s" (at %s %s %d) (effects (font (size 1.27 1.27))%s%s))'
                         % (k, v.replace('"', "'"), F(x), F(y), fa, (' (justify %s)' % just) if just else '', ' (hide yes)' if hide else ''))
        if p.rp:
            rx, ry = p.x + p.rp[0], p.y + p.rp[1]; vx, vy = p.x + p.vp[0], p.y + p.vp[1]; just = p.rp[2] if len(p.rp) > 2 else 'left'
        elif two:
            if p.rot in (90, 270):
                rx, ry, vx, vy, just = p.x, p.y - 2.3, p.x, p.y + 3.0, None
            else:
                rx, ry, vx, vy, just = p.x + 2.0, p.y - 0.9, p.x + 2.0, p.y + 1.6, 'left'
        else:
            ax, ay = lib_prop_at(p.libid, 'Reference'); bx, by = lib_prop_at(p.libid, 'Value')
            (rx, ry), (vx, vy) = p.tf(ax, ay), p.tf(bx, by)
            just = 'left'
        ref0 = p.ref.format(**insts[0][1])
        pr('Reference', ref0, rx, ry, ref0.startswith('#'), just); pr('Value', p.val, vx, vy, getattr(p, 'hv', False), just)
        pr('Footprint', p.fp, p.x, p.y, True); pr('Datasheet', '', p.x, p.y, True)
        for k, v in p.fields.items():
            pr(k, v, p.x, p.y, True)
        pins = sorted({n for n in p.pins})
        return ('(symbol (lib_id "%s") (at %s %s %d)%s (unit %d) (exclude_from_sim no) (in_bom yes) (on_board yes) (dnp %s) (uuid "%s") %s %s '
                '(instances (project "%s" %s)))' % (p.libid, F(p.x), F(p.y), p.rot, (' (mirror x)' if p.mirror == 'x' else ' (mirror y)') if p.mirror else '', p.unit,
                                                    'yes' if p.dnp else 'no', U(), ' '.join(props),
                                                    ' '.join('(pin "%s" (uuid "%s"))' % (n, U()) for n in pins), PROJ,
                                                    ' '.join('(path "%s" (reference "%s") (unit %d))' % (pa, p.ref.format(**ctx), p.unit) for pa, ctx in insts)))

    # -- symbol listu na nadrazenem listu
    def sheet(self, child, name, x, y, w, h, pins, page_insts):
        """pins: [(jmeno, typ, strana L/R/T/B, poloha)]; vraci {jmeno: (x, y)} bodu vyvodu"""
        pos = {}
        pl = []
        for nm, typ, side, t in pins:
            if side == 'L':
                px, py, a, j = x, y + t, 180, 'left'
            elif side == 'R':
                px, py, a, j = x + w, y + t, 0, 'right'
            elif side == 'T':
                px, py, a, j = x + t, y, 90, 'right'
            else:
                px, py, a, j = x + t, y + h, 270, 'left'
            pos[nm] = (snap(px), snap(py))
            pl.append('(pin "%s" %s (at %s %s %d) (uuid "%s") (effects (font (size 1.27 1.27)) (justify %s)))' % (nm, typ, F(px), F(py), a, U(), j))
        su = U()
        self.sheets.append(('(sheet (at %s %s) (size %s %s) (exclude_from_sim no) (in_bom yes) (on_board yes) (dnp no) (fields_autoplaced yes) '
                            '(stroke (width 0.1524) (type solid)) (fill (color 0 0 0 0.0000)) (uuid "%s") '
                            '(property "Sheetname" "%s" (at %s %s 0) (effects (font (size 1.27 1.27)) (justify left bottom))) '
                            '(property "Sheetfile" "%s" (at %s %s 0) (effects (font (size 1.27 1.27)) (justify left top))) %s '
                            '(instances (project "%s" (path "/%s" (page "%s")))))')
                           % (F(x), F(y), F(w), F(h), su, name, F(x), F(y - 0.7), child.fname, F(x), F(y + h + 0.6), ' '.join(pl), PROJ,
                              '{ROOT}', page_insts))
        return su, pos
