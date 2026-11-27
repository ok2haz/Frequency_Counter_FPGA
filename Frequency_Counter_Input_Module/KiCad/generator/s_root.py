# Korenovy list: bloky propojene draty mezi piny listu (styl desek STM a FPGA, bez navesti).
# Rozvrzeni: Rizeni vlevo, vstupy A / C / B uprostred, komparatory A / B vpravo.
# Ovladani komparatoru A vede sbernici NAD radou A (piny nahore), komparatoru B POD radou B (piny dole);
# VREF1024 a OE_OUT pokracuji pravym okrajem ke komparatoru B a ke vstupu C.
from kdraw import Doc
import s_vstup, s_komp, s_vstupc, s_rizeni, s_napajeni


def shapes(doc):
    return {name: shape for (name, x, y, ang, shape) in doc.hl}


def build():
    root = Doc('FPGA_Counter_Input_Module_2_1.kicad_sch', 'Vstupni modul citace v10 - prehled')
    v, k, c, r, n = s_vstup.build(), s_komp.build(), s_vstupc.build(), s_rizeni.build(), s_napajeni.build()
    shp = {id(d): shapes(d) for d in (v, k, c, r, n)}

    def sheet(doc, name, x, y, w, h, pins, page):
        sp = shp[id(doc)]
        return root.sheet(doc, name, x, y, w, h, [(nm, sp.get(nm, 'passive'), side, t) for nm, side, t in pins], page)

    W, P, N = root.W, root.P, root.N
    # ---------------- Rizeni
    R_PINS = [('VREF1024', 25.4), ('OE_OUT', 27.94), ('HYS_A3', 30.48), ('HYS_A2', 33.02), ('HYS_A1', 35.56), ('TH_A_DAC', 38.1),
              ('K106_D', 45.72), ('K101_D', 48.26), ('K102_D', 50.8), ('K104_D', 53.34), ('K105_D', 55.88), ('DET_A', 58.42),
              ('TH_C_DAC', 76.2), ('RST_C16', 78.74), ('DET_C', 81.28),
              ('K206_D', 101.6), ('K201_D', 104.14), ('K202_D', 106.68), ('K204_D', 109.22), ('K205_D', 111.76), ('DET_B', 114.3),
              ('TH_B_DAC', 124.46), ('HYS_B1', 127.0), ('HYS_B2', 129.54), ('HYS_B3', 132.08), ('HYS_C', 134.62), ('K207_D', 137.16)]
    RX, RY = 20.32, 22.86
    su_r, pr = sheet(r, 'Rizeni', RX, RY, 40.64, 116.84, [(nm, 'R', yy - RY) for nm, yy in R_PINS] + [('PG', 'B', 20.32)], '7')
    # ---------------- Napajeni
    su_n, pn = sheet(n, 'Napajeni', 20.32, 152.4, 40.64, 12.7, [('PG', 'T', 20.32)], '8')
    W(pn['PG'], pr['PG'])
    # ---------------- Vstup A, B
    VX = 96.52

    def vstup(name, y, page, cal_side):
        a = cal_side == 'B'
        pins = [('K_CAL', 'L', 2.54), ('K_AC', 'L', 5.08), ('K_50', 'L', 7.62), ('K_X1', 'L', 10.16), ('K_FLT', 'L', 12.7), ('DET', 'L', 15.24),
                ('CMP', 'R', 2.54 if a else 7.62), ('VP', 'R', 10.16 if a else 15.24), ('VN', 'R', 12.7 if a else 17.78),
                ('CAL', cal_side, 20.32 if a else 25.4)]
        return sheet(v, name, VX, y, 40.64, 20.32, pins, page)
    su_va, pva = vstup('Vstup A', 43.18, '2', 'B')
    su_vb, pvb = vstup('Vstup B', 99.06, '3', 'T')
    # ---------------- Vstup C
    su_vc, pvc = sheet(c, 'Vstup C', VX, 73.66, 40.64, 15.24,
                       [('TH_C_DAC', 'L', 2.54), ('RST_C16', 'L', 5.08), ('DET_C', 'L', 7.62),
                        ('VREF', 'R', 2.54), ('C_RHYS', 'R', 5.08), ('C_H4', 'R', 7.62), ('C16_P', 'R', 10.16), ('C16_N', 'R', 12.7),
                        ('CAL_A', 'T', 20.32), ('CAL_B', 'B', 25.4)], '4')
    # ---------------- Komparator A, B
    KX = 175.26
    su_ka, pka = sheet(k, 'Komparator A', KX, 43.18, 45.72, 22.86,
                       [('CMP', 'L', 2.54), ('TH_DAC', 'T', 5.08), ('HYS1', 'T', 10.16), ('HYS2', 'T', 15.24), ('HYS3', 'T', 20.32),
                        ('OE', 'T', 30.48), ('VREF', 'T', 35.56), ('VP', 'R', 5.08), ('VN', 'R', 7.62), ('HYS4', 'R', 15.24),
                        ('C_RHYS', 'B', 5.08), ('C_H4', 'B', 10.16), ('K_SEL', 'B', 15.24), ('C16_P', 'B', 20.32), ('C16_N', 'B', 25.4)], '5')
    su_kb, pkb = sheet(k, 'Komparator B', KX, 91.44, 45.72, 27.94,
                       [('C_RHYS', 'L', 2.54), ('C_H4', 'L', 5.08), ('C16_P', 'L', 7.62), ('C16_N', 'L', 10.16), ('CMP', 'L', 15.24),
                        ('TH_DAC', 'B', 5.08), ('HYS1', 'B', 10.16), ('HYS2', 'B', 15.24), ('HYS3', 'B', 20.32), ('HYS4', 'B', 25.4),
                        ('K_SEL', 'B', 30.48), ('VREF', 'B', 35.56), ('OE', 'B', 40.64), ('VP', 'R', 5.08), ('VN', 'R', 7.62)], '6')
    # ---------------- Rizeni -> vstupy (primo)
    for a, b in (('K106_D', 'K_CAL'), ('K101_D', 'K_AC'), ('K102_D', 'K_50'), ('K104_D', 'K_X1'), ('K105_D', 'K_FLT'), ('DET_A', 'DET')):
        W(pr[a], pva[b])
    for a, b in (('K206_D', 'K_CAL'), ('K201_D', 'K_AC'), ('K202_D', 'K_50'), ('K204_D', 'K_X1'), ('K205_D', 'K_FLT'), ('DET_B', 'DET')):
        W(pr[a], pvb[b])
    for a in ('TH_C_DAC', 'RST_C16', 'DET_C'):
        W(pr[a], pvc[a])
    # ---------------- sbernice A (nad radou A, piny komparatoru nahore)
    for a, b in (('TH_A_DAC', 'TH_DAC'), ('HYS_A1', 'HYS1'), ('HYS_A2', 'HYS2'), ('HYS_A3', 'HYS3')):
        (x0, y0), (x1, y1) = pr[a], pka[b]
        W((x0, y0), (x1, y0), (x1, y1))
    XO, XV = 269.24, 274.32           # pravy okraj: OE_OUT, VREF1024
    yo, yv = pr['OE_OUT'][1], pr['VREF1024'][1]
    W(pr['OE_OUT'], (XO, yo)); W((pka['OE'][0], yo), pka['OE'])
    W(pr['VREF1024'], (XV, yv)); W((pka['VREF'][0], yv), pka['VREF'])
    # ---------------- sbernice B (pod radou B, piny komparatoru dole)
    for a, b in (('TH_B_DAC', 'TH_DAC'), ('HYS_B1', 'HYS1'), ('HYS_B2', 'HYS2'), ('HYS_B3', 'HYS3'), ('HYS_C', 'HYS4'), ('K207_D', 'K_SEL')):
        (x0, y0), (x1, y1) = pr[a], pkb[b]
        W((x0, y0), (x1, y0), (x1, y1))
    zo, zv = 124.46, 127.0
    W((XO, yo), (XO, zo), (pkb['OE'][0], zo), pkb['OE'])
    W((XV, yv), (XV, zv), (pkb['VREF'][0], zv), pkb['VREF'])
    W(pvc['VREF'], (XV, pvc['VREF'][1]))
    # ---------------- vstup C -> komparator B (C/16, hystereze C)
    for nm, xx in (('C_RHYS', 165.1), ('C_H4', 160.02), ('C16_P', 154.94), ('C16_N', 149.86)):
        (x0, y0), (x1, y1) = pvc[nm], pkb[nm]
        W((x0, y0), (xx, y0), (xx, y1), (x1, y1))
    # ---------------- kalibracni signal C -> A, B; komparatory
    W(pvc['CAL_A'], pva['CAL']); W(pvc['CAL_B'], pvb['CAL'])
    W(pva['CMP'], pka['CMP']); W(pvb['CMP'], pkb['CMP'])
    # ---------------- napajeni kanalu, nepouzite piny komparatoru A
    for (pp, ch) in ((pva, 'A'), (pka, 'A'), (pvb, 'B'), (pkb, 'B')):
        for nm, net in (('VP', '+5V_' + ch), ('VN', '-5V_' + ch)):
            x, y = pp[nm]
            W((x, y), (x + 5.08, y)); P(net, x + 5.08, y, 0 if nm == 'VP' else 180)
    x, y = pka['HYS4']; W((x, y), (x + 2.54, y)); P('GND', x + 2.54, y, 90)
    for nm in ('C_RHYS', 'C_H4', 'K_SEL', 'C16_P', 'C16_N'):
        N(*pka[nm])
    # ---------------- poznamky
    root.T(20.32, 15.24, 'Vstupni modul citace v10: A, B DC-200 MHz (pin FPGA), C SMA 50 Ohm /16; hrana nabezna / sestupna ve FPGA (FW 0x050D)', 1.27, True)
    root.T(71.12, 157.48, 'Rizeni: I2C2 z desky STM pres J601 (rele, prah, hystereze, OE, detektory).', 1.0)
    root.T(71.12, 160.02, 'Komparator A nema vstup C: HYS4 na GND, piny C/16 a K_SEL nezapojene.', 1.0)
    root.T(71.12, 162.56, 'VREF1024 a OE_OUT vedou pravym okrajem ke komparatoru B a ke vstupu C.', 1.0)

    mp_va = {'CAL': 'CAL_A', 'K_CAL': 'K106_D', 'K_AC': 'K101_D', 'K_50': 'K102_D', 'K_X1': 'K104_D', 'K_FLT': 'K105_D',
             'VP': '+5V_A', 'VN': '-5V_A', 'CMP': 'CMP_A', 'DET': 'DET_A'}
    mp_vb = {'CAL': 'CAL_B', 'K_CAL': 'K206_D', 'K_AC': 'K201_D', 'K_50': 'K202_D', 'K_X1': 'K204_D', 'K_FLT': 'K205_D',
             'VP': '+5V_B', 'VN': '-5V_B', 'CMP': 'CMP_B', 'DET': 'DET_B'}
    mp_ka = {'CMP': 'CMP_A', 'TH_DAC': 'TH_A_DAC', 'VREF': 'VREF1024', 'HYS1': 'HYS_A1', 'HYS2': 'HYS_A2', 'HYS3': 'HYS_A3',
             'HYS4': 'GND', 'OE': 'OE_OUT', 'VP': '+5V_A', 'VN': '-5V_A'}
    mp_kb = {'CMP': 'CMP_B', 'TH_DAC': 'TH_B_DAC', 'VREF': 'VREF1024', 'HYS1': 'HYS_B1', 'HYS2': 'HYS_B2', 'HYS3': 'HYS_B3',
             'HYS4': 'HYS_C', 'K_SEL': 'K207_D', 'C_RHYS': 'C_RHYS', 'C_H4': 'C_H4', 'C16_P': 'C16_P', 'C16_N': 'C16_N',
             'OE': 'OE_OUT', 'VP': '+5V_B', 'VN': '-5V_B'}
    mp_vc = {h: h for h in s_vstupc.HIER}
    mp_vc['VREF'] = 'VREF1024'
    mp_r = {h: h for h in s_rizeni.HIER}
    ctx_a = dict(n='1', ch='A', d='0', u='1', v='1', w='3')
    ctx_b = dict(n='2', ch='B', d='1', u='2', v='2', w='4')
    return root, [(v, set(s_vstup.HIER), [(su_va, ctx_a, mp_va, '2'), (su_vb, ctx_b, mp_vb, '3')]),
                  (c, set(s_vstupc.HIER), [(su_vc, {}, mp_vc, '4')]),
                  (k, set(s_komp.HIER), [(su_ka, ctx_a, mp_ka, '5'), (su_kb, ctx_b, mp_kb, '6')]),
                  (r, set(s_rizeni.HIER), [(su_r, {}, mp_r, '7')]),
                  (n, set(s_napajeni.HIER), [(su_n, {}, {'PG': 'PG'}, '8')])]
