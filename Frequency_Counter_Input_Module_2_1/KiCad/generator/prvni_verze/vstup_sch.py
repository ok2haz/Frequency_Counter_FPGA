# Schema vstupniho modulu v10 pro KiCad 10 (koren + 4 listy). Spusteni: python vstup_sch.py <adresar projektu>
import os, sys, math
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kgen as K
from kgen import Sheet, Layout, custom_ic, lib_symbol, pins_of, CLIB

OUT = sys.argv[1]
R0402, R0603, R1206, R2512 = 'Resistor_SMD:R_0402_1005Metric', 'Resistor_SMD:R_0603_1608Metric', 'Resistor_SMD:R_1206_3216Metric', 'Resistor_SMD:R_2512_6332Metric'
C0402, C0603, C0805, C1206 = 'Capacitor_SMD:C_0402_1005Metric', 'Capacitor_SMD:C_0603_1608Metric', 'Capacitor_SMD:C_0805_2012Metric', 'Capacitor_SMD:C_1206_3216Metric'

# ---------------------------------------------------------------- vlastni symboly (vyvody z PDF, viz ZAPOJENI.md)
CUST = {}
def cust(name, pins, **kw):
    CUST[name] = custom_ic(name, pins, **kw)

cust('LMH7322', [('8', 'INA+', 'L', 'input'), ('7', 'INA-', 'L', 'input'), ('6', 'RHYSA', 'L', 'passive'), ('9', 'RHREFA', 'L', 'passive'),
                 ('2', 'LEA', 'L', 'input'), ('3', '~{LEA}', 'L', 'input'), ('11', 'INB+', 'L', 'input'), ('12', 'INB-', 'L', 'input'),
                 ('13', 'RHYSB', 'L', 'passive'), ('10', 'RHREFB', 'L', 'passive'), ('17', 'LEB', 'L', 'input'), ('16', '~{LEB}', 'L', 'input'),
                 ('23', 'QA', 'R', 'output'), ('24', '~{QA}', 'R', 'output'), ('20', 'QB', 'R', 'output'), ('19', '~{QB}', 'R', 'output'),
                 ('5', 'VCCIA', 'T', 'power_in'), ('14', 'VCCIB', 'T', 'power_in'), ('1', 'VCCOA', 'T', 'power_in'), ('22', 'VCCOA', 'T', 'power_in'),
                 ('18', 'VCCOB', 'T', 'power_in'), ('21', 'VCCOB', 'T', 'power_in'),
                 ('4', 'VEEA', 'B', 'power_in'), ('15', 'VEEB', 'B', 'power_in'), ('25', 'DAP', 'B', 'power_in')],
     width=20.32, desc='Dvojity komparator RSPECL 3,9 Gb/s, WQFN-24 (TI SNOSAU8I); DAP = VEE', ds='https://www.ti.com/lit/ds/symlink/lmh7322.pdf')
cust('LMK00804B', [('5', 'CLK', 'L', 'input'), ('6', 'nCLK', 'L', 'input'), ('8', 'LVCMOS_CLK', 'L', 'input'), ('7', 'CLK_SEL', 'L', 'input'),
                   ('4', 'CLK_EN', 'L', 'input'), ('2', 'OE', 'L', 'input'), ('16', 'Q0', 'R', 'output'), ('14', 'Q1', 'R', 'output'),
                   ('12', 'Q2', 'R', 'output'), ('10', 'Q3', 'R', 'output'), ('3', 'VDD', 'T', 'power_in'), ('11', 'VDDO', 'T', 'power_in'),
                   ('15', 'VDDO', 'T', 'power_in'), ('1', 'GND', 'B', 'power_in'), ('9', 'GND', 'B', 'power_in'), ('13', 'GND', 'B', 'power_in')],
     width=20.32, desc='LVPECL -> LVCMOS 1:4, TSSOP-16 (TI SNAS642A); OE, CLK_EN, CLK_SEL 51k pull-up', fp='Package_SO:TSSOP-16_4.4x5mm_P0.65mm',
     ds='https://www.ti.com/lit/ds/symlink/lmk00804b.pdf')
cust('MC100EP33', [('2', 'CLK', 'L', 'input'), ('3', '~{CLK}', 'L', 'input'), ('1', 'RESET', 'L', 'input'), ('7', 'Q', 'R', 'output'),
                   ('6', '~{Q}', 'R', 'output'), ('4', 'VBB', 'R', 'output'), ('8', 'VCC', 'T', 'power_in'), ('5', 'VEE', 'B', 'power_in')],
     width=12.7, desc='ECL delicka 4, TSSOP-8 (onsemi MC10EP33/D)', fp='Package_SO:TSSOP-8_3x3mm_P0.65mm', ds='https://www.onsemi.com/pdf/datasheet/mc10ep33-d.pdf')
cust('OPA140', [('3', '+IN', 'L', 'input'), ('4', '-IN', 'L', 'input'), ('1', 'OUT', 'R', 'output'), ('5', 'V+', 'T', 'power_in'), ('2', 'V-', 'B', 'power_in')],
     width=15.24, desc='Presny OZ JFET, SOT-23-5 DBV (TI SBOS498F)', fp='Package_TO_SOT_SMD:SOT-23-5', ds='https://www.ti.com/lit/ds/symlink/opa140.pdf')
cust('OPA277', [('3', '+IN', 'L', 'input'), ('2', '-IN', 'L', 'input'), ('1', 'TRIM', 'L', 'passive'), ('8', 'TRIM', 'L', 'passive'),
                ('6', 'OUT', 'R', 'output'), ('5', 'NC', 'R', 'no_connect'), ('7', 'V+', 'T', 'power_in'), ('4', 'V-', 'B', 'power_in')],
     width=15.24, desc='Presny OZ, SO-8 (TI OPAx277)', fp='Package_SO:SOIC-8_3.9x4.9mm_P1.27mm', ds='https://www.ti.com/lit/ds/symlink/opa2277.pdf')
cust('TMUX6112', [('1', 'SEL1', 'L', 'input'), ('16', 'SEL2', 'L', 'input'), ('9', 'SEL3', 'L', 'input'), ('8', 'SEL4', 'L', 'input'),
                  ('2', 'D1', 'R', 'passive'), ('3', 'S1', 'R', 'passive'), ('15', 'D2', 'R', 'passive'), ('14', 'S2', 'R', 'passive'),
                  ('10', 'D3', 'R', 'passive'), ('11', 'S3', 'R', 'passive'), ('7', 'D4', 'R', 'passive'), ('6', 'S4', 'R', 'passive'),
                  ('13', 'VDD', 'T', 'power_in'), ('12', 'NC/VL', 'T', 'passive'), ('4', 'VSS', 'B', 'power_in'), ('5', 'GND', 'B', 'power_in')],
     width=12.7, desc='4x SPST, log. 1 = sepnuto, TSSOP-16 (TI SCDS383); pin 12 NC (DG412: VL)', fp='Package_SO:TSSOP-16_4.4x5mm_P0.65mm',
     ds='https://www.ti.com/lit/ds/symlink/tmux6111.pdf')
cust('LT5537', [('2', 'IN+', 'L', 'input'), ('3', 'IN-', 'L', 'input'), ('1', 'ENBL', 'L', 'input'), ('4', 'CAP+', 'L', 'passive'),
                ('5', 'CAP-', 'L', 'passive'), ('8', 'OUT', 'R', 'output'), ('6', 'VCC', 'T', 'power_in'), ('7', 'VEE', 'B', 'power_in'),
                ('9', 'PAD', 'B', 'power_in')],
     width=12.7, desc='Log. detektor 10 MHz - 1 GHz, DFN-8 (ADI LT5537fa)', fp='Package_DFN_QFN:DFN-8-1EP_3x2mm_P0.5mm_EP1.75x1.45mm',
     ds='datasheets/LT5537fa.pdf')
cust('AD8317', [('1', 'INHI', 'L', 'input'), ('8', 'INLO', 'L', 'input'), ('3', 'CLPF', 'L', 'passive'), ('6', 'TADJ', 'L', 'passive'),
                ('5', 'VOUT', 'R', 'output'), ('4', 'VSET', 'R', 'input'), ('7', 'VPOS', 'T', 'power_in'), ('2', 'COMM', 'B', 'power_in'),
                ('9', 'EPAD', 'B', 'power_in')],
     width=12.7, desc='Log. detektor 1 MHz - 10 GHz, LFCSP-8 2x3 (ADI AD8317 rev. D)',
     ds='datasheets/ad8317.pdf', fp='')
cust('TLV759P', [('6', 'IN', 'L', 'power_in'), ('4', 'EN', 'L', 'input'), ('1', 'OUT', 'R', 'power_out'), ('2', 'FB', 'R', 'input'),
                 ('5', 'DNC', 'T', 'no_connect'), ('3', 'GND', 'B', 'power_in'), ('7', 'PAD', 'B', 'power_in')],
     width=12.7, desc='LDO 1 A nastavitelny, VFB 0,55 V, WSON-6 DRV (TI SBVS352A)', fp='Package_SON:WSON-6-1EP_2x2mm_P0.65mm_EP1x1.6mm',
     ds='https://www.ti.com/lit/ds/symlink/tlv759p.pdf')

def lib(libid):
    if libid.startswith(CLIB + ':'):
        n = libid.split(':')[1]
        return libid, CUST[n].replace('(symbol "%s"' % n, '(symbol "%s"' % libid, 1)
    l, n = libid.split(':')
    return libid, lib_symbol(l, n)[1]

# ---------------------------------------------------------------- odhad zabraneho mista
def bbox(body, nets):
    pins = pins_of(body)
    xs = [p[3] for p in pins] or [0]; ys = [p[4] for p in pins] or [0]
    def lab(n):
        return 0 if not n else (6 if n in K.POWER else len(n.replace('G:', '')) * 1.05 + 4)
    l = r = t = b = 0
    for num, nm, typ, px, py, a in pins:
        n = nets.get(num)
        e = 2.54 + lab(n)
        if a == 0: l = max(l, e)
        elif a == 180: r = max(r, e)
        elif a == 270: t = max(t, e)
        else: b = max(b, e)
    import re as _re
    for r_ in _re.findall(r'\(rectangle\s*\(start ([-\d.]+) ([-\d.]+)\)\s*\(end ([-\d.]+) ([-\d.]+)\)', body):
        xs += [float(r_[0]), float(r_[2])]; ys += [float(r_[1]), float(r_[3])]
    tt = t + (2 * 3.81 if any(p[5] == 270 for p in pins) and len(pins) > 2 else 0)
    bb = b + (2 * 3.81 if any(p[5] == 90 for p in pins) and len(pins) > 2 else 0)
    l = max(l, 0); r = max(r, 0)
    w = (max(xs) - min(xs)) + l + r + 6
    h = (max(ys) - min(ys)) + tt + bb + 6
    if len(pins) > 2:
        w += 12; h += 6
    return max(w, 12), max(h, 10), (min(xs) - l + max(xs) + r) / 2, (max(ys) + tt + min(ys) - bb) / 2

def item(sh, libid, ref, val, nets, fp='', dnp=False, note='', extra=0):
    libid, body = lib(libid)
    nets = {str(k): v for k, v in nets.items()}
    w, h, ox, oy = bbox(body, nets)
    w += max(len(ref), len(val)) * 1.0 if all(abs(p[3]) < 0.1 for p in pins_of(body)) else 0
    w += extra
    fields = {'Pozn.': note} if note else {}
    def fn(x, y):
        g = lambda v: round(v / 1.27) * 1.27
        sh.place(libid, body, ref, val, g(x - ox), g(y + oy), nets, fp=fp, dnp=dnp, fields=fields)
    return (w, h, fn)

def Rr(sh, ref, val, a, b, fp=R0603, **kw): return item(sh, 'Device:R', ref, val, {1: a, 2: b}, fp, **kw)
def Cc(sh, ref, val, a, b, fp=C0603, **kw): return item(sh, 'Device:C', ref, val, {1: a, 2: b}, fp, **kw)

def relay(sh, ref, coil, c1, nc1, no1, c2, nc2, no2, note=''):
    nets = {1: ('+5V4' if coil else ''), 8: coil or '', 3: c1, 2: nc1, 4: no1, 6: c2, 7: nc2, 5: no2}
    return item(sh, 'Relay:G6K-2', ref, 'G6K-2F-Y 5VDC', nets, 'Relay_SMD:Relay_DPDT_Omron_G6K-2F-Y',
                note=note or 'civka 1(+)/8, poloha klid: 3-2, 6-7; sepnuto 3-4, 6-5')

# ---------------------------------------------------------------- kanal A / B (+ vstup C, K_CAL)
def channel(ch, page):
    A = ch == 'A'
    n = '1' if A else '2'
    P, M = ('+5V_A', '-5V_A') if A else ('+5V_B', '-5V_B')
    X = ch + '_'
    s = Sheet('kanal_%s.kicad_sch' % ('A' if A else 'B_C'), 'Kanal %s%s' % (ch, '' if A else ' + vstup C'), 'A1', page,
              'Signalova cesta BNC %s -> SMA OUT %s (pin %s FPGA); relé klid = BNC, DC, 1 MOhm, /10' % (ch, ch, '25' if A else '27'))
    L = Layout(s, x0=20, y0=25, colw=205)
    r = lambda k: 'R%s%s' % (n, k)
    c = lambda k: 'C%s%s' % (n, k)
    # 1 vstup
    L.block('1  Vstup %s: BNC, K_CAL, AC/DC, 50 Ohm, /10 (rele G6K-2F-Y, klid = bezpecny stav)' % ch, [
        item(s, 'Connector:Conn_Coaxial', 'J%s01' % n, 'BNC 50R', {1: X + 'BNC', 2: 'GND'}),
        item(s, 'Device:L', 'L%s01' % n, '0R / L 0402', {1: X + 'BNC', 2: X + 'IN0'}, 'Inductor_SMD:L_0402_1005Metric', note='doladeni prizpusobeni u BNC'),
        relay(s, 'K%s06' % n, 'G:K%s06_D' % n, X + 'IN', X + 'IN0', (X + 'CAL') if A else 'G:CAL_B', '', '', '', 'K_CAL: klid BNC, sepnuto CAL'),
        relay(s, 'K%s01' % n, 'G:K%s01_D' % n, X + 'IN', X + 'DC', '', X + 'IN', X + 'DC', '', 'AC/DC: klid = DC (kontakty premostuji C)'),
        Cc(s, c('01'), '1u X7R 100V', X + 'IN', X + 'DC', C1206),
        Cc(s, c('09'), '1n C0G 100V', X + 'IN', X + 'DC'),
        relay(s, 'K%s02' % n, 'G:K%s02_D' % n, X + 'DC', '', X + 'T50', X + 'DC', '', X + 'T50', 'sepnuto = zakonceni 50 Ohm'),
        Rr(s, r('01'), '100R 1% 1W', X + 'T50', 'GND', R2512), Rr(s, r('02'), '100R 1% 1W', X + 'T50', 'GND', R2512),
        relay(s, 'K%s04' % n, 'G:K%s04_D' % n, X + 'DC', '', X + 'DIV', X + 'DIV', X + 'BOT', '', 'klid = /10; sepnuto = x1 (3-4 zkrat horniho clenu, 6-7 rozpoji dolni)'),
        Rr(s, r('06'), '900k 0.1%', X + 'DC', X + 'DIV', R1206), Cc(s, c('06'), '2p2 C0G', X + 'DC', X + 'DIV'),
        item(s, 'Device:C_Trim', 'CT%s06' % n, '1-5p trimr', {1: X + 'DC', 2: X + 'DIV'}, note='kompenzace /10'),
        Rr(s, r('07'), '111k 0.1%', X + 'BOT', 'GND'), Cc(s, c('07'), '33p C0G', X + 'BOT', 'GND'),
    ])
    # 2 buffer
    L.block('2  BUF802 + OPA140 kompozitni smycka (obr. 8-1 DS BUF802), 1 MOhm, zisk ~0,96', [
        Rr(s, r('91'), '800k 0.1%', X + 'DIV', X + 'ALPHA', R1206, note='sit alfa = 0,2, s R%s92 zakonceni 1 MOhm' % n),
        Rr(s, r('92'), '200k 0.1%', X + 'ALPHA', 'GND'),
        Rr(s, r('81'), '33R', X + 'DIV', X + 'C1', R0402), Cc(s, c('81'), '330p C0G', X + 'C1', X + 'BIN', C0402),
        Rr(s, r('82'), '10M', X + 'BIN', X + 'BIAS'),
        item(s, 'Amplifier_Buffer:BUF802', 'U%s01' % n, 'BUF802RGT', {1: P, 2: X + 'BIN', 3: X + 'BIAS', 4: X + 'AUX', 5: M, 6: M, 7: X + 'RB', 8: M,
             10: M, 11: X + 'BUF', 12: P, 14: X + 'CLL', 15: X + 'CLH', 17: 'GND'}, 'Package_DFN_QFN:VQFN-16-1EP_3x3mm_P0.5mm_EP1.68x1.68mm'),
        Rr(s, r('84'), '35k7', X + 'RB', M, note='R_Bias: low Iq rezim'),
        item(s, CLIB + ':OPA140', 'U%s02' % n, 'OPA140AIDBV', {3: X + 'ALPHA', 4: X + 'BETA', 1: X + 'OPO', 5: P, 2: M}, 'Package_TO_SOT_SMD:SOT-23-5'),
        Rr(s, r('85'), '80k6', X + 'BUF', X + 'BETA', note='R beta 2'), Cc(s, c('85'), '56p C0G', X + 'BUF', X + 'BETA', note='CF'),
        Rr(s, r('86'), '20k5', X + 'BETA', X + 'RV', note='R beta 1'),
        item(s, 'Device:R_Potentiometer_Trim', 'RV%s81' % n, '1k', {1: X + 'RV', 2: 'GND', 3: 'GND'}, note='doladeni zisku nizkych kmitoctu'),
        Rr(s, r('83'), '2k', X + 'OPO', X + 'AUX'), Cc(s, c('83'), '100p C0G', X + 'AUX', 'GND'),
        Rr(s, r('87'), '3k3', P, X + 'CLH', note='[navrh] klamp CLH +1,16 V'), Rr(s, r('88'), '1k', X + 'CLH', 'GND'), Cc(s, c('87'), '1u', X + 'CLH', 'GND'),
        Rr(s, r('89'), '3k3', M, X + 'CLL', note='[navrh] klamp CLL -1,16 V'), Rr(s, r('90'), '1k', X + 'CLL', 'GND'), Cc(s, c('89'), '1u', X + 'CLL', 'GND'),
        Cc(s, c('93'), '100n', P, 'GND'), Cc(s, c('94'), '100n', M, 'GND'), Cc(s, c('95'), '100n', P, 'GND'), Cc(s, c('96'), '100n', M, 'GND'),
    ])
    # 3 detektor
    d = '0' if A else '1'
    L.block('3  Detektor urovne %s: LT5537 (navrh 4 tab. 3: od 2,8 kHz), 20 mV/dB -> ADS1115 AIN%s' % (ch, d), [
        Rr(s, 'R7%s1' % d, '953R', X + 'BUF', X + 'TAP'), Rr(s, 'R7%s2' % d, '49R9', X + 'TAP', 'GND'),
        Cc(s, 'C7%s1' % d, '47n', X + 'TAP', X + 'DIN'), Cc(s, 'C7%s2' % d, '47n', X + 'DM', 'GND'),
        Cc(s, 'C7%s3' % d, '2u2', X + 'CP', X + 'CM'),
        item(s, CLIB + ':LT5537', 'U70%s' % ('1' if A else '2'), 'LT5537EDDB', {2: X + 'DIN', 3: X + 'DM', 1: X + 'EN', 4: X + 'CP', 5: X + 'CM',
             8: 'G:DET_' + ch, 6: '+3V3_D', 7: 'GND', 9: 'GND'}, 'Package_DFN_QFN:DFN-8-1EP_3x2mm_P0.5mm_EP1.75x1.45mm'),
        Rr(s, 'R7%s3' % d, '33k', 'G:DET_' + ch, 'GND', note='20 mV/dB'), Rr(s, 'R7%s5' % d, '10k', '+3V3_D', X + 'EN'),
        Cc(s, 'C7%s4' % d, '100n', '+3V3_D', 'GND'),
    ])
    # 4 komparator, filtr, hystereze, prah
    vco = '+3V3_ECL'
    cmp_nets = {5: P, 14: P, 4: M, 15: M, 25: M, 8: X + 'CMP', 7: X + 'TH', 6: X + 'RHYS', 9: X + 'RHREF', 2: X + 'LEA', 3: X + 'LEAN',
                23: X + 'QP', 24: X + 'QN', 1: vco, 22: vco, 17: X + 'LEB', 16: X + 'LEBN'}
    if A:
        cmp_nets.update({11: 'A_RESP', 12: 'A_RESN', 18: vco, 21: vco})
    else:
        cmp_nets.update({11: 'C_IN', 12: 'C_TH', 13: 'C_RHYS', 10: 'C_RHREF', 20: 'C_QP', 19: 'C_QN', 18: '+3V57_CO', 21: '+3V57_CO'})
    vcob = vco if A else '+3V57_CO'
    hys = {13: '+5V4', 12: X + 'VL', 4: M, 5: 'GND', 1: 'G:HYS_%s1' % ch, 16: 'G:HYS_%s2' % ch, 9: 'G:HYS_%s3' % ch,
           2: X + 'RHYS', 3: X + 'H1', 15: X + 'RHYS', 14: X + 'H2', 10: X + 'RHYS', 11: X + 'RHREF'}
    hys.update({8: 'GND'} if A else {8: 'G:HYS_C', 7: 'C_RHYS', 6: 'C_H4'})
    items = [
        Rr(s, r('08'), '49R9', X + 'BUF', X + 'CMP', R0402, note='trvale v serii, tlumi zakmity'),
        relay(s, 'K%s05' % n, 'G:K%s05_D' % n, X + 'CMP', '', X + 'FLT', '', '', '', 'filtr 97 kHz: sepnuto = C%s08 k uzlu' % n),
        Cc(s, c('08'), '33n C0G 50V', X + 'FLT', 'GND', C0805),
        item(s, CLIB + ':LMH7322', 'U%s03' % n, 'LMH7322SQ', cmp_nets, 'Package_DFN_QFN:WQFN-24-1EP_4x4mm_P0.5mm_EP2.6x2.6mm',
             note='cast A = kanal %s, cast B = %s' % (ch, 'rezerva' if A else 'vstup C'), extra=10),
        Rr(s, r('10'), '10k', X + 'LEA', M), Rr(s, r('11'), '10k', X + 'LEAN', vco),
        Rr(s, r('12'), '10k', X + 'LEB', M), Rr(s, r('13'), '10k', X + 'LEBN', vcob),
        Cc(s, c('10'), '100n', P, 'GND'), Cc(s, c('11'), '100n', M, 'GND'), Cc(s, c('12'), '100n', vco, 'GND'),
        item(s, CLIB + ':TMUX6112', 'U61%s' % n, 'TMUX6112PW', hys, 'Package_SO:TSSOP-16_4.4x5mm_P0.65mm', extra=6,
             note='S1 3,5 mV / S2 16 mV / S3 55 mV%s' % ('' if A else '; S4 = hystereze C')),
        Rr(s, r('21'), '22k1', X + 'H1', X + 'RHREF'), Rr(s, r('22'), '6k81', X + 'H2', X + 'RHREF'),
        Rr(s, 'R61%s' % ('3' if A else '4'), '0R', X + 'VL', '+3V3_D', dnp=True, note='jen pro DG412 (pin 12 = VL)'),
        Cc(s, c('13'), '100n', '+5V4', 'GND'), Cc(s, c('14'), '100n', M, 'GND'),
    ]
    if A:
        items += [Rr(s, 'R114', '10k', 'A_RESP', 'GND', note='rezerva cast B'), Rr(s, 'R115', '91k', '+5V_A', 'A_RESN'), Rr(s, 'R116', '10k', 'A_RESN', 'GND')]
    else:
        items += [Rr(s, 'R223', '22k1', 'C_H4', 'C_RHREF', note='hystereze C 3,5 mV'), Cc(s, 'C215', '100n', '+3V57_CO', 'GND')]
    L.block('4  Komparator LMH7322%s, filtr 97 kHz, hystereze (TMUX6112)' % ('' if A else ' (cast A = B, cast B = C)'), items, newcol=True)
    # 5 prah
    def thr(u, rb, cb, dac, th, pp, mm, tag):
        return [
            Rr(s, 'R%s0' % rb, '20k', dac, tag + 'THP'), Rr(s, 'R%s1' % rb, '10k', tag + 'THP', 'GND'), Cc(s, 'C%s1' % cb, '150n', tag + 'THP', 'GND'),
            Rr(s, 'R%s2' % rb, '20k', 'G:VREF1024', tag + 'THM'), Rr(s, 'R%s3' % rb, '10k', tag + 'THO', tag + 'THM'),
            Cc(s, 'C%s3' % cb, '150n', tag + 'THO', tag + 'THM'),
            item(s, CLIB + ':OPA277', u, 'OPA277UA', {3: tag + 'THP', 2: tag + 'THM', 6: tag + 'THO', 7: pp, 4: mm}, 'Package_SO:SOIC-8_3.9x4.9mm_P1.27mm'),
            Rr(s, 'R%s4' % rb, '100R', tag + 'THO', th), Cc(s, 'C%s4' % cb, '100n', th, 'GND'), Cc(s, 'C%s5' % cb, '100p C0G', th, 'GND'),
            Cc(s, 'C%s6' % cb, '100n', pp, 'GND'), Cc(s, 'C%s7' % cb, '100n', mm, 'GND')]
    L.block('5  Prah %s: V_TH = (DAC - REF) / 2, +-0,512 V po 0,25 mV' % ch, thr('U%s13' % n, n + '3', n + '3', 'G:TH_%s_DAC' % ch, X + 'TH', P, M, X))
    # 6 vystup
    outs = [
        relay(s, 'K%s07' % n, '' if A else 'G:K207_D', X + 'CKP', X + 'QP', '' if A else 'C16_P', X + 'CKN', X + 'QN', '' if A else 'C16_N',
              'A: cívka nezapojena (symetrie s B)' if A else 'klid = komparator B; sepnuto = C/16'),
        Rr(s, r('44'), '49R9', X + 'CKP', X + 'YN', R0402, note='zakonceni Y'), Rr(s, r('45'), '49R9', X + 'CKN', X + 'YN', R0402),
        Rr(s, r('46'), '47R', X + 'YN', 'GND', R0402),
        item(s, CLIB + ':LMK00804B', 'U%s08' % n, 'LMK00804BPW', {1: 'GND', 9: 'GND', 13: 'GND', 2: 'G:OE_OUT', 3: '+3V3_ECL', 4: '+3V3_ECL',
             5: X + 'CKP', 6: X + 'CKN', 7: '+3V3_ECL', 8: 'GND', 11: X + 'VDDO', 15: X + 'VDDO', 12: X + 'Q2', 14: X + 'Q1', 16: X + 'Q0'},
             'Package_SO:TSSOP-16_4.4x5mm_P0.65mm', extra=6),
        Rr(s, r('47'), '10k', 'G:OE_OUT', 'GND', note='OE po resetu = Hi-Z'),
        Rr(s, r('74'), '0R', '+3V3_ECL', X + 'VDDO', note='VDDO 3,3 V (vychozi)'),
        Rr(s, r('75'), '0R', '+2V5', X + 'VDDO', dnp=True, note='VDDO 2,5 V (jen do 200 MHz)'),
        Rr(s, r('72'), '68R', X + 'Q0', X + 'OUT', note='Q0+Q1 paralelne, zdroj 38-48 Ohm'), Rr(s, r('73'), '68R', X + 'Q1', X + 'OUT'),
        Rr(s, r('76'), '43R2', X + 'Q2', X + 'MON'),
        item(s, 'Connector:Conn_Coaxial', 'J%s02' % n, 'SMA OUT %s' % ch, {1: X + 'OUT', 2: 'GND'}, note='kabel SMA-SMA k J%s desky FPGA' % ('1' if A else '2')),
        item(s, 'Connector:Conn_Coaxial', 'J%s03' % n, 'U.FL MON', {1: X + 'MON', 2: 'GND'}),
        Cc(s, c('71'), '100n', '+3V3_ECL', 'GND'), Cc(s, c('72'), '100n', X + 'VDDO', 'GND'), Cc(s, c('73'), '100n', X + 'VDDO', 'GND'),
        item(s, 'power:PWR_FLAG', '#FLG%s1' % n, 'PWR_FLAG', {1: X + 'VDDO'}),
    ]
    L.block('6  Vystup %s: rele %s -> zakonceni Y -> LMK00804B -> SMA (hrana vola FPGA)' % (ch, 'K107' if A else 'K207 (B nebo C/16)'), outs)
    if A:
        L.block('7  K_CAL: J105 <- J6 desky FPGA (Si5356 CLK4/5, gen 4), pi 6 dB, delic 3x 16,5 Ohm na A a B', [
            item(s, 'Connector:Conn_Coaxial', 'J105', 'SMA K_CAL', {1: 'KCAL_IN', 2: 'GND'}),
            Cc(s, 'C150', '10n', 'KCAL_IN', 'KCAL_1'), Rr(s, 'R153', '150R', 'KCAL_1', 'GND'), Rr(s, 'R154', '37R4', 'KCAL_1', 'KCAL_2'),
            Rr(s, 'R155', '150R', 'KCAL_2', 'GND'), Rr(s, 'R150', '16R5', 'KCAL_2', 'KCAL_S'), Rr(s, 'R151', '16R5', 'KCAL_S', 'A_CAL'),
            Rr(s, 'R152', '16R5', 'KCAL_S', 'G:CAL_B', note='vedeni k K206 stejne dlouhe jako k K106')], newcol=True)
    else:
        L.block('7  Vstup C: SMA 50 Ohm, klamp, odbocka k AD8317, komparator U203 cast B, /4 /4 -> K207', [
            item(s, 'Connector:Conn_Coaxial', 'J301', 'SMA C 50R', {1: 'C_IN', 2: 'GND'}),
            Rr(s, 'R301', '59R 0.5%', 'C_IN', 'GND', note='s odbockou uzel 50 Ohm'),
            item(s, 'Diode:BAT54S', 'D301', 'BAT15-04W', {1: 'C_IN', 3: '', 2: 'GND'}, 'Package_TO_SOT_SMD:SOT-323_SC-70', note='[?] vyvody BAT15-04W overit (zde jako BAT54S)'),
            item(s, 'Diode:BAT54S', 'D302', 'BAT15-04W', {1: 'GND', 3: '', 2: 'C_IN'}, 'Package_TO_SOT_SMD:SOT-323_SC-70', note='[?] vyvody overit'),
            Rr(s, 'R331', '267R', 'C_IN', 'C_TAP'), Rr(s, 'R332', '49R9', 'C_TAP', 'GND'),
            Cc(s, 'C331', '47n', 'C_TAP', 'C_DIN'), Cc(s, 'C332', '47n', 'C_LO', 'GND'), Cc(s, 'C333', '1n', 'C_LPF', 'GND', note='CLPF 1000 pF jako v DS'),
            Rr(s, 'R333', '[?]', 'C_TADJ', 'GND', note='RTADJ podle kmitoctu, tab. DS AD8317'),
            item(s, CLIB + ':AD8317', 'U703', 'AD8317ACPZ', {1: 'C_DIN', 8: 'C_LO', 3: 'C_LPF', 6: 'C_TADJ', 5: 'G:DET_C', 4: 'G:DET_C', 7: '+3V3_D',
                 2: 'GND', 9: 'GND'}, '', note='mereni: VSET = VOUT; pouzdro LFCSP-8 2x3 mm doplnit podle DS'),
            Cc(s, 'C334', '100n', '+3V3_D', 'GND'),
            Rr(s, 'R344', '49R9', 'C_QP', 'C_YN', R0402), Rr(s, 'R345', '49R9', 'C_QN', 'C_YN', R0402), Rr(s, 'R346', '56R', 'C_YN', 'GND', R0402, note='VCCO 3,57 - 2 V'),
            item(s, CLIB + ':MC100EP33', 'U303', 'MC100EP33DTG', {2: 'C_QP', 3: 'C_QN', 1: 'C_RST', 8: '+3V3_ECL', 5: 'GND', 7: 'C4_P', 6: 'C4_N'},
                 'Package_SO:TSSOP-8_3x3mm_P0.65mm'),
            Rr(s, 'R347', '1k5', 'G:RST_C16', 'C_RST', note='log. 1 drzi /16 v klidu'), Rr(s, 'R348', '3k9', 'C_RST', 'GND'),
            Rr(s, 'R354', '49R9', 'C4_P', 'C4_YN', R0402), Rr(s, 'R355', '49R9', 'C4_N', 'C4_YN', R0402), Rr(s, 'R356', '47R', 'C4_YN', 'GND', R0402),
            item(s, CLIB + ':MC100EP33', 'U304', 'MC100EP33DTG', {2: 'C4_P', 3: 'C4_N', 1: 'GND', 8: '+3V3_ECL', 5: 'GND', 7: 'C16_P', 6: 'C16_N'},
                 'Package_SO:TSSOP-8_3x3mm_P0.65mm', note='C/16 do K207 NO'),
            Cc(s, 'C303', '100n', '+3V3_ECL', 'GND'), Cc(s, 'C304', '100n', '+3V3_ECL', 'GND'),
        ], newcol=True)
        L.block('8  Prah C (U313, napajeni +-5V_B)', thr('U313', '36', '36', 'G:TH_C_DAC', 'C_TH', '+5V_B', '-5V_B', 'C_'))
    return s

# ---------------------------------------------------------------- rizeni
def control(page):
    s = Sheet('rizeni.kicad_sch', 'Rizeni: J601, I2C2, expandery, budice rele, DAC, ADC, TMP117, EEPROM', 'A2', page,
              'I2C2: ADS1115 0x48, MCP23017 0x20/0x21, MCP4728 0x60, TMP117 0x49, 24LC256 0x50; nikdy General Call 0x06')
    L = Layout(s, x0=20, y0=25, colw=190)
    j = {i: '' for i in range(1, 21)}
    j.update({1: 'GND', 2: 'GND', 10: 'GND', 19: 'VBUS', 20: 'VBUS', 14: 'SDA2', 15: 'SCL2', 7: 'EXP_RST', 8: 'G:PG', 11: 'ALERT', 13: 'LDAC'})
    L.block('1  J601 <-> J4 "Board 2" desky STM (FPC 20 pin 1 mm; 9 = PI8 /FLT USB-C nepripojen)', [
        item(s, 'Connector_Generic:Conn_01x20', 'J601', 'FPC 20p 1mm', j, note='0,5 A na kontakt; VBUS 19, 20'),
        Rr(s, 'R601', '2k2', '+3V3_D', 'SDA2'), Rr(s, 'R602', '2k2', '+3V3_D', 'SCL2'), Rr(s, 'R603', '10k', '+3V3_D', 'EXP_RST'),
        Rr(s, 'R604', '10k', '+3V3_D', 'G:PG'), Rr(s, 'R605', '10k', '+3V3_D', 'ALERT'), Rr(s, 'R606', '10k', '+3V3_D', 'LDAC'),
    ])
    gpa = ['REL_CAL_A', 'REL_AC_A', 'REL_50_A', 'REL_X1_A', 'REL_CAL_B', 'REL_AC_B', 'REL_50_B', 'REL_X1_B']
    gpb = ['G:HYS_A1', 'G:HYS_A2', 'G:HYS_A3', 'G:HYS_C', 'G:HYS_B1', 'G:HYS_B2', 'G:HYS_B3', '']
    u602 = {9: '+3V3_D', 10: 'GND', 12: 'SCL2', 13: 'SDA2', 15: 'GND', 16: 'GND', 17: 'GND', 18: 'EXP_RST', 19: '', 20: '', 11: '', 14: ''}
    for i in range(8):
        u602[21 + i] = gpa[i]; u602[1 + i] = gpb[i]
    u603 = {9: '+3V3_D', 10: 'GND', 12: 'SCL2', 13: 'SDA2', 15: '+3V3_D', 16: 'GND', 17: 'GND', 18: 'EXP_RST', 19: '', 20: '', 11: '', 14: '',
            21: 'C_SEL', 22: '', 23: '', 24: '', 25: 'G:RST_C16', 26: 'REL_FLT_A', 27: 'REL_FLT_B', 28: 'G:OE_OUT'}
    for i in range(8):
        u603[1 + i] = ''
    pd = [Rr(s, 'R%d' % (660 + i), '100k', nn, 'GND') for i, nn in enumerate(gpa + gpb[:7] + ['C_SEL', 'G:RST_C16', 'REL_FLT_A', 'REL_FLT_B', 'G:OE_OUT'])]
    L.block('2  Expandery MCP23017 0x20 (rele, hystereze) a 0x21 (C_SEL, RST_C16, filtr, OE); vsechny linky 100k k GND', [
        item(s, 'Interface_Expansion:MCP23017x-x-SS', 'U602', 'MCP23017-E/SS', u602, 'Package_SO:SSOP-28_5.3x10.2mm_P0.65mm', extra=6),
        item(s, 'Interface_Expansion:MCP23017x-x-SS', 'U603', 'MCP23017-E/SS', u603, 'Package_SO:SSOP-28_5.3x10.2mm_P0.65mm', note='0x21 (A0 = 1)', extra=6),
        Cc(s, 'C602', '100n', '+3V3_D', 'GND'), Cc(s, 'C603', '100n', '+3V3_D', 'GND')] + pd)
    drv = ['G:K106_D', 'G:K101_D', 'G:K102_D', 'G:K104_D', 'G:K206_D', 'G:K201_D', 'G:K202_D', 'G:K204_D']
    u604 = {9: 'GND', 10: '+5V4'}
    for i in range(8):
        u604[1 + i] = gpa[i]; u604[18 - i] = drv[i]
    u609 = {9: 'GND', 10: '+5V4', 1: 'REL_FLT_A', 2: 'REL_FLT_B', 3: 'C_SEL', 4: 'GND', 5: 'GND', 6: 'GND', 7: 'GND', 8: 'GND',
            18: 'G:K105_D', 17: 'G:K205_D', 16: 'G:K207_D', 15: '', 14: '', 13: '', 12: '', 11: ''}
    L.block('3  Budice civek TBD62083AFNG (vyvody = ULN2803A): cívka 237 Ohm z +5V4, COM na +5V4', [
        item(s, 'Transistor_Array:ULN2803A', 'U604', 'TBD62083AFNG', u604, 'Package_SO:SOIC-18W_7.5x11.6mm_P1.27mm', note='8 rele kanalu A a B', extra=6),
        item(s, 'Transistor_Array:ULN2803A', 'U609', 'TBD62083AFNG', u609, 'Package_SO:SOIC-18W_7.5x11.6mm_P1.27mm', note='filtr A, B; K207 (C_SEL)', extra=6),
        Cc(s, 'C604', '100n', '+5V4', 'GND'), Cc(s, 'C609', '100n', '+5V4', 'GND')], newcol=True)
    L.block('4  DAC prahu MCP4728 0x60 (A TH_A, B TH_B, C TH_C, D REF 1,024 V; EEPROM A=B=C 4048, D 2048)', [
        item(s, 'Analog_DAC:MCP4728', 'U605', 'MCP4728-E/UN', {1: '+3V3_D', 10: 'GND', 2: 'SCL2', 3: 'SDA2', 4: 'LDAC', 5: '', 6: 'G:TH_A_DAC',
             7: 'G:TH_B_DAC', 8: 'G:TH_C_DAC', 9: 'G:VREF1024'}, 'Package_SO:MSOP-10_3x3mm_P0.5mm', extra=6),
        Cc(s, 'C605', '100n', '+3V3_D', 'GND'), Cc(s, 'C606', '10u', '+3V3_D', 'GND')])
    L.block('5  ADC ADS1115 0x48: AIN0 det. A, AIN1 det. B, AIN2 det. C, AIN3 +5V4/2', [
        item(s, 'Analog_ADC:ADS1115IDGS', 'U601', 'ADS1115IDGS', {1: 'GND', 2: 'ALERT', 3: 'GND', 4: 'AIN0', 5: 'AIN1', 6: 'AIN2', 7: 'AIN3',
             8: '+3V3_D', 9: 'SDA2', 10: 'SCL2'}, 'Package_SO:TSSOP-10_3x3mm_P0.5mm', extra=6),
        Rr(s, 'R641', '10k', 'G:DET_A', 'AIN0'), Cc(s, 'C641', '100n', 'AIN0', 'GND'),
        Rr(s, 'R642', '10k', 'G:DET_B', 'AIN1'), Cc(s, 'C642', '100n', 'AIN1', 'GND'),
        Rr(s, 'R643', '10k', 'G:DET_C', 'AIN2'), Cc(s, 'C643', '100n', 'AIN2', 'GND'),
        Rr(s, 'R644', '100k', '+5V4', 'AIN3'), Rr(s, 'R645', '100k', 'AIN3', 'GND'), Cc(s, 'C644', '100n', 'AIN3', 'GND'),
        Cc(s, 'C601', '100n', '+3V3_D', 'GND')])
    L.block('6  Teplota TMP117 0x49 (mezi U103 a U203), EEPROM 24LC256 0x50 (kalibrace modulu)', [
        item(s, 'Sensor_Temperature:TMP117xxDRV', 'U606', 'TMP117AIDRV', {1: 'SCL2', 2: 'GND', 3: '', 4: '+3V3_D', 5: '+3V3_D', 6: 'SDA2'},
             'Package_SON:WSON-6-1EP_2x2mm_P0.65mm_EP1x1.6mm', extra=4),
        item(s, 'Memory_EEPROM:24LC256', 'U607', '24LC256-I/SN', {1: 'GND', 2: 'GND', 3: 'GND', 4: 'GND', 5: 'SDA2', 6: 'SCL2', 7: 'GND', 8: '+3V3_D'},
             'Package_SO:SOIC-8_3.9x4.9mm_P1.27mm', extra=4),
        Cc(s, 'C607', '100n', '+3V3_D', 'GND'), Cc(s, 'C608', '100n', '+3V3_D', 'GND')], newcol=True)
    return s

# ---------------------------------------------------------------- napajeni
def power(page):
    s = Sheet('napajeni.kicad_sch', 'Napajeni: VBUS -> +5V4, +3V3, +-5V_A/B, +3V57_CO, +3V3_ECL, +3V3_D, +2V5', 'A2', page,
              'Sekvence: +3V57_CO az po +3V3 (EN U805); prikon 5,0-6,2 W ze VBUS')
    L = Layout(s, x0=20, y0=25, colw=190)
    L.block('1  Vstup VBUS (J601 19, 20)', [
        item(s, 'Device:Fuse', 'F801', '1A', {1: 'VBUS', 2: 'VBUS_FU'}, 'Fuse:Fuse_1206_3216Metric'),
        item(s, 'Device:FerriteBead_Small', 'FB801', '600R@100MHz', {1: 'VBUS_FU', 2: 'VBUS_F'}, 'Inductor_SMD:L_0805_2012Metric'),
        Cc(s, 'C801', '47u 35V', 'VBUS_F', 'GND', C1206), Cc(s, 'C802', '100n 50V', 'VBUS_F', 'GND')])
    def buck(u, out, rt, rb, rr, cc, lref, note):
        t = u + '_'
        return [
            item(s, 'Regulator_Switching:LMR33630BDDA', u, 'LMR33630BDDA', {1: 'GND', 9: 'GND', 2: 'VBUS_F', 3: 'VBUS_F', 4: 'G:PG', 5: t + 'FB',
                 6: t + 'VCC', 7: t + 'BOOT', 8: t + 'SW'}, 'Package_SO:Texas_HSOP-8-1EP_3.9x4.9mm_P1.27mm_ThermalVias', note=note, extra=4),
            Cc(s, 'C%s1' % cc, '10u 50V', 'VBUS_F', 'GND', C1206), Cc(s, 'C%s2' % cc, '100n 50V', 'VBUS_F', 'GND'),
            Cc(s, 'C%s3' % cc, '100n', t + 'BOOT', t + 'SW'), Cc(s, 'C%s4' % cc, '1u', t + 'VCC', 'GND'),
            item(s, 'Device:L', lref, '2u2', {1: t + 'SW', 2: out}, 'Inductor_SMD:L_Abracon_ASPI-4030S', note='tab. 9-2 DS LMR33630'),
            Cc(s, 'C%s5' % cc, '22u', out, 'GND', C1206), Cc(s, 'C%s6' % cc, '22u', out, 'GND', C1206),
            Rr(s, rr[0], rt, out, t + 'FB', note='VFB 1,0 V, 0,1 %'), Rr(s, rr[1], rb, t + 'FB', 'GND')]
    L.block('2  U801 LMR33630B -> +5V4 (5,40 V): LM27762 x2, rele, TMUX, TLV759P', buck('U801', '+5V4', '100k', '22k7', ('R801', 'R802'), '81', 'L801', '~0,6 A'))
    L.block('3  U802 LMR33630B -> +3V3 (3,31 V): ECL, LMK, logika', buck('U802', '+3V3', '100k', '43k2', ('R803', 'R804'), '82', 'L802', '~0,4 A'))
    def inv(u, pp, mm, cc, rr, tag):
        t = tag + '_'
        return [
            item(s, 'Regulator_SwitchedCapacitor:LM27762', u, 'LM27762DSS', {3: '+5V4', 12: '+5V4', 8: '+5V4', 4: 'GND', 13: 'GND', 1: t + 'PG',
                 10: t + 'C1P', 9: t + 'C1N', 5: t + 'CP', 11: pp, 2: t + 'FBP', 6: mm, 7: t + 'FBN'},
                 'Package_SON:WSON-12-1EP_3x2mm_P0.5mm_EP1x2.65_ThermalVias', note='V+ = 1,2(R1+R2)/R2; V- = -1,22(R3+R4)/R4 (SNVSAF7C)', extra=4),
            Cc(s, 'C%s1' % cc, '2u2', t + 'C1P', t + 'C1N', note='C1 letajici'), Cc(s, 'C%s2' % cc, '4u7', t + 'CP', 'GND', note='CCP'),
            Cc(s, 'C%s3' % cc, '4u7', '+5V4', 'GND', note='CIN'), Cc(s, 'C%s4' % cc, '2u2', pp, 'GND'), Cc(s, 'C%s5' % cc, '2u2', mm, 'GND'),
            Rr(s, rr[0], '316k', pp, t + 'FBP', note='+4,99 V'), Rr(s, rr[1], '100k', t + 'FBP', 'GND'),
            Rr(s, rr[2], '309k', mm, t + 'FBN', note='-4,99 V'), Rr(s, rr[3], '100k', t + 'FBN', 'GND'),
            Rr(s, rr[4], '0R', t + 'PG', 'GND', note='PGOOD nepouzit: na GND (DS)')]
    L.block('4  U803 LM27762 -> +-5V_A (komparator U103, BUF802 A, OPA140 A, OPA277 A)', inv('U803', '+5V_A', '-5V_A', '83', ('R831', 'R832', 'R833', 'R834', 'R835'), 'U803'), newcol=True)
    L.block('5  U804 LM27762 -> +-5V_B (komparator U203 = B + C, BUF802 B, OPA277 B, C)', inv('U804', '+5V_B', '-5V_B', '84', ('R841', 'R842', 'R843', 'R844', 'R845'), 'U804'))
    L.block('6  U805 TLV759P -> +3V57_CO (VCCO komparatoru C; EN <- +3V3 = az po napajeni ECL)', [
        item(s, CLIB + ':TLV759P', 'U805', 'TLV759PDRV', {6: '+5V4', 4: '+3V3', 1: '+3V57_CO', 2: 'U805_FB', 3: 'GND', 7: 'GND'},
             'Package_SON:WSON-6-1EP_2x2mm_P0.65mm_EP1x1.6mm', extra=4),
        Rr(s, 'R851', '54k9 1%', '+3V57_CO', 'U805_FB'), Rr(s, 'R852', '10k 1%', 'U805_FB', 'GND'),
        Cc(s, 'C851', '1u', '+5V4', 'GND'), Cc(s, 'C852', '1u', '+3V57_CO', 'GND')], newcol=True)
    L.block('7  Vetve +3V3: +3V3_ECL (ECL, LMK, zakonceni Y), +3V3_D (logika, detektory), U806 +2V5 (volba VDDO)', [
        item(s, 'Device:FerriteBead_Small', 'FB811', '600R@100MHz', {1: '+3V3', 2: '+3V3_ECL'}, 'Inductor_SMD:L_0805_2012Metric'),
        Cc(s, 'C871', '22u', '+3V3_ECL', 'GND', C1206), Cc(s, 'C872', '100n', '+3V3_ECL', 'GND'), Cc(s, 'C873', '22u', '+3V3', 'GND', C1206),
        item(s, 'Device:FerriteBead_Small', 'FB812', '600R@100MHz', {1: '+3V3', 2: '+3V3_D'}, 'Inductor_SMD:L_0805_2012Metric'),
        Cc(s, 'C874', '10u', '+3V3_D', 'GND', C0805), Cc(s, 'C875', '100n', '+3V3_D', 'GND'),
        item(s, 'Regulator_Linear:TLV75525PDRV', 'U806', 'TLV75525PDRV', {6: '+3V3', 4: '+3V3', 1: '+2V5', 3: 'GND', 7: 'GND', 2: '', 5: ''},
             'Package_SON:WSON-6-1EP_2x2mm_P0.65mm_EP1x1.6mm', note='jen s R175/R275', extra=4),
        Cc(s, 'C861', '1u', '+3V3', 'GND'), Cc(s, 'C862', '1u', '+2V5', 'GND')])
    flags = []
    for i, net in enumerate(['VBUS', 'VBUS_F', 'GND', '+5V4', '+3V3', '+3V3_ECL', '+3V3_D']):
        flags.append(item(s, 'power:PWR_FLAG', '#FLG%02d' % (i + 1), 'PWR_FLAG', {1: net}))
    L.block('8  PWR_FLAG (ERC: site bez vystupu regulatoru - konektor, feritove perly, civky)', flags)
    return s

# ---------------------------------------------------------------- koren a zapis
root = Sheet(K.PROJ + '.kicad_sch', 'Vstupni modul citace v10 - prehled', 'A3', '1',
             'A, B: DC-200 MHz (pin FPGA), C: SMA 50 Ohm /16; hrana nabezna/sestupna ve FPGA (FW 0x050D)')
root.uuid = None
subs = [('Kanal A', channel('A', '2')), ('Kanal B + vstup C', channel('B', '3')), ('Rizeni', control('4')), ('Napajeni', power('5'))]

def write(out):
    os.makedirs(out, exist_ok=True)
    ru = K.U()
    root.uuid = ru
    sheets_txt = []
    for i, (nm, s) in enumerate(subs):
        su = K.U()
        x, y = 30 + (i % 2) * 150, 50 + (i // 2) * 90
        sheets_txt.append('(sheet (at %d %d) (size 120 60) (exclude_from_sim no) (in_bom yes) (on_board yes) (dnp no) (fields_autoplaced yes) '
                          '(stroke (width 0.1524) (type solid)) (fill (color 0 0 0 0.0000)) (uuid "%s") '
                          '(property "Sheetname" "%s" (at %d %s 0) (effects (font (size 2 2)) (justify left bottom))) '
                          '(property "Sheetfile" "%s" (at %d %d 0) (effects (font (size 1.27 1.27)) (justify left top))) '
                          '(instances (project "%s" (path "/%s" (page "%s")))))'
                          % (x, y, su, nm, x, K.F(y - 0.8), s.fname, x, y + 61, K.PROJ, ru, s.page))
        txt = s.render(ru, '/%s/%s' % (ru, su))
        open(os.path.join(out, s.fname), 'w', encoding='utf-8', newline='\n').write(txt)
    root.text(30, 30, 'Vstupni modul citace v10 (27. 11. 2026): kanaly A, B (BNC, 1 MOhm / 50 Ohm, /10, DC-200 MHz), vstup C (SMA 50 Ohm, /16)', 2.5, True)
    root.text(30, 245, 'Podklady: Frequency_Counter_Input_Module/ZAPOJENI.md, ROZHODNUTI.md (v10), FIRMWARE.md. Vyvody obvodu overeny v PDF datasheetu;', 1.8)
    root.text(30, 250, 'hodnoty oznacene [?] nebo [navrh] (klamp BUF802, RTADJ AD8317, vyvody BAT15-04W) pred objednanim overit. Hrana A/B se voli ve FPGA.', 1.8)
    root.text(30, 255, 'Site mezi listy = globalni navesti (G:...), napajeni = napajeci symboly. Kontrola: kicad-cli sch erc / export netlist.', 1.8)
    o = ['(kicad_sch (version 20260306) (generator "eeschema") (generator_version "10.0") (uuid "%s") (paper "A3")' % ru,
         '(title_block (title "Vstupni modul citace v10") (date "2026-11-27") (rev "v10") (company "OK2HAZ - GPSDO citac"))',
         '(lib_symbols)'] + root.items + sheets_txt + ['(sheet_instances (path "/" (page "1")))', '(embedded_fonts no))']
    open(os.path.join(out, K.PROJ + '.kicad_sch'), 'w', encoding='utf-8', newline='\n').write('\n'.join(o))
    # projektova knihovna vlastnich symbolu
    lib_o = ['(kicad_symbol_lib (version 20251024) (generator "kicad_symbol_editor") (generator_version "10.0")']
    lib_o += [v for v in CUST.values()]
    for net in sorted(K.POWER):
        lib_o.append(K.power_sym(net, net == 'GND'))
    lib_o.append(')')
    open(os.path.join(out, CLIB + '.kicad_sym'), 'w', encoding='utf-8', newline='\n').write('\n'.join(lib_o))
    open(os.path.join(out, 'sym-lib-table'), 'w', encoding='utf-8', newline='\n').write(
        '(sym_lib_table (version 7)\n  (lib (name "%s")(type "KiCad")(uri "${KIPRJMOD}/%s.kicad_sym")(options "")(descr "Vstupni modul - vlastni symboly"))\n)\n' % (CLIB, CLIB))
    print('zapsano:', [s.fname for _, s in subs])

write(OUT)
