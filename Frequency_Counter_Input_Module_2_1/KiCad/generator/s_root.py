# Korenovy list: bloky propojene draty mezi piny listu (styl desek STM a FPGA, bez navesti).
# Rozvrzeni (stabni kultura, revize 2026-11-28):
#   Rizeni vlevo, vstupy A / C / B uprostred, komparatory A / B vpravo, Napajeni pod Rizenim.
#   Signaly jen na leve (vstupy) a prave (vystupy) strane listu, napajeni napajecimi symboly.
#   Vyvody Rizeni ve stejne vysce jako vyvody cilovych listu -> rovne vodice: skupina pro komparator A
#   vede nad Vstupem A, skupina pro komparator B pod Vstupem B. VREF1024 svisle mezi sloupci,
#   OE_OUT ke komparatoru B obchvatem nad komparatorem A, kalibracni signaly kratkymi smyckami.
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
    # ---------------- Rizeni (vlevo)
    R_PINS = [('OE_OUT', 22.86), ('HYS_A3', 25.4), ('HYS_A2', 27.94), ('HYS_A1', 30.48), ('TH_A_DAC', 33.02), ('VREF1024', 35.56),
              ('K106_D', 43.18), ('K101_D', 45.72), ('K102_D', 48.26), ('K104_D', 50.8), ('K105_D', 53.34), ('DET_A', 55.88),
              ('TH_C_DAC', 68.58), ('RST_C16', 71.12), ('DET_C', 73.66),
              ('K206_D', 106.68), ('K201_D', 109.22), ('K202_D', 111.76), ('K204_D', 114.3), ('K205_D', 116.84), ('DET_B', 119.38),
              ('TH_B_DAC', 124.46), ('HYS_B1', 127.0), ('HYS_B2', 129.54), ('HYS_B3', 132.08), ('HYS_C', 134.62), ('K207_D', 137.16),
              ('PG', 152.4)]
    RX, RY = 20.32, 20.32
    su_r, pr = sheet(r, 'Rizeni', RX, RY, 40.64, 137.16, [(nm, 'R', yy - RY) for nm, yy in R_PINS], '7')
    # ---------------- Napajeni (pod Rizenim), PG smyckou po prave strane
    su_n, pn = sheet(n, 'Napajeni', 20.32, 167.64, 40.64, 12.7, [('PG', 'R', 5.08)], '8')
    W(pn['PG'], (66.04, pn['PG'][1]), (66.04, pr['PG'][1]), pr['PG'])
    # ---------------- Vstup A, C, B (stredni sloupec)
    VX, VW = 101.6, 40.64
    su_va, pva = sheet(v, 'Vstup A', VX, 40.64, VW, 17.78,
                       [('K_CAL', 'L', 2.54), ('K_AC', 'L', 5.08), ('K_50', 'L', 7.62), ('K_X1', 'L', 10.16), ('K_FLT', 'L', 12.7), ('DET', 'L', 15.24),
                        ('CMP', 'R', 2.54), ('VP', 'R', 7.62), ('VN', 'R', 10.16), ('CAL', 'R', 15.24)], '2')
    su_vc, pvc = sheet(c, 'Vstup C', VX, 66.04, VW, 22.86,
                       [('TH_C_DAC', 'L', 2.54), ('RST_C16', 'L', 5.08), ('DET_C', 'L', 7.62),
                        ('CAL_A', 'R', 2.54), ('VREF', 'R', 5.08), ('C_RHYS', 'R', 10.16), ('C_H4', 'R', 12.7), ('C16_P', 'R', 15.24),
                        ('C16_N', 'R', 17.78), ('CAL_B', 'R', 20.32)], '4')
    su_vb, pvb = sheet(v, 'Vstup B', VX, 104.14, VW, 17.78,
                       [('K_CAL', 'L', 2.54), ('K_AC', 'L', 5.08), ('K_50', 'L', 7.62), ('K_X1', 'L', 10.16), ('K_FLT', 'L', 12.7), ('DET', 'L', 15.24),
                        ('CAL', 'R', 2.54), ('CMP', 'R', 5.08), ('VP', 'R', 10.16), ('VN', 'R', 12.7)], '3')
    # ---------------- Komparator A, B (vpravo)
    KX, KW = 185.42, 45.72
    su_ka, pka = sheet(k, 'Komparator A', KX, 20.32, KW, 45.72,
                       [('OE', 'L', 2.54), ('HYS3', 'L', 5.08), ('HYS2', 'L', 7.62), ('HYS1', 'L', 10.16), ('TH_DAC', 'L', 12.7), ('VREF', 'L', 15.24),
                        ('CMP', 'L', 22.86), ('HYS4', 'L', 27.94), ('K_SEL', 'L', 33.02), ('C_RHYS', 'L', 35.56), ('C_H4', 'L', 38.1),
                        ('C16_P', 'L', 40.64), ('C16_N', 'L', 43.18), ('VP', 'R', 5.08), ('VN', 'R', 7.62)], '5')
    su_kb, pkb = sheet(k, 'Komparator B', KX, 93.98, KW, 45.72,
                       [('VREF', 'L', 2.54), ('C_RHYS', 'L', 5.08), ('C_H4', 'L', 7.62), ('C16_P', 'L', 10.16), ('C16_N', 'L', 12.7),
                        ('CMP', 'L', 15.24), ('TH_DAC', 'L', 30.48), ('HYS1', 'L', 33.02), ('HYS2', 'L', 35.56), ('HYS3', 'L', 38.1),
                        ('HYS4', 'L', 40.64), ('K_SEL', 'L', 43.18), ('VP', 'R', 5.08), ('VN', 'R', 7.62), ('OE', 'R', 12.7)], '6')
    # ---------------- rovne vodice Rizeni -> listy
    for a, b in (('OE_OUT', 'OE'), ('HYS_A3', 'HYS3'), ('HYS_A2', 'HYS2'), ('HYS_A1', 'HYS1'), ('TH_A_DAC', 'TH_DAC'), ('VREF1024', 'VREF')):
        W(pr[a], pka[b])
    for a, b in (('K106_D', 'K_CAL'), ('K101_D', 'K_AC'), ('K102_D', 'K_50'), ('K104_D', 'K_X1'), ('K105_D', 'K_FLT'), ('DET_A', 'DET')):
        W(pr[a], pva[b])
    for a in ('TH_C_DAC', 'RST_C16', 'DET_C'):
        W(pr[a], pvc[a])
    for a, b in (('K206_D', 'K_CAL'), ('K201_D', 'K_AC'), ('K202_D', 'K_50'), ('K204_D', 'K_X1'), ('K205_D', 'K_FLT'), ('DET_B', 'DET')):
        W(pr[a], pvb[b])
    for a, b in (('TH_B_DAC', 'TH_DAC'), ('HYS_B1', 'HYS1'), ('HYS_B2', 'HYS2'), ('HYS_B3', 'HYS3'), ('HYS_C', 'HYS4'), ('K207_D', 'K_SEL')):
        W(pr[a], pkb[b])
    W(pva['CMP'], pka['CMP']); W(pvb['CMP'], pkb['CMP'])
    # ---------------- VREF1024: svisle na x 157,48 ke vstupu C a komparatoru B
    XV = 157.48
    W((XV, pka['VREF'][1]), (XV, pkb['VREF'][1]), pkb['VREF'])
    W((XV, pvc['VREF'][1]), pvc['VREF'])
    # ---------------- OE_OUT: obchvat nad komparatorem A ke komparatoru B (vyvod vpravo)
    W((177.8, pka['OE'][1]), (177.8, 17.78), (246.38, 17.78), (246.38, pkb['OE'][1]), pkb['OE'])
    # ---------------- vstup C -> komparator B (schody bez kriseni)
    for nm, xx in (('C_RHYS', 154.94), ('C_H4', 152.4), ('C16_P', 149.86), ('C16_N', 147.32)):
        (x0, y0), (x1, y1) = pvc[nm], pkb[nm]
        W((x0, y0), (xx, y0), (xx, y1), (x1, y1))
    # ---------------- kalibracni signal C -> A, B
    W(pvc['CAL_A'], (144.78, pvc['CAL_A'][1]), (144.78, pva['CAL'][1]), pva['CAL'])
    W(pvc['CAL_B'], (144.78, pvc['CAL_B'][1]), (144.78, pvb['CAL'][1]), pvb['CAL'])
    # ---------------- napajeni kanalu (symboly vpravo od listu), nepouzite vyvody komparatoru A
    for (pp, ch) in ((pva, 'A'), (pka, 'A'), (pvb, 'B'), (pkb, 'B')):
        for nm, net in (('VP', '+5V_' + ch), ('VN', '-5V_' + ch)):
            x, y = pp[nm]
            W((x, y), (x + 5.08, y)); P(net, x + 5.08, y, 0 if nm == 'VP' else 180)
    x, y = pka['HYS4']; W((x, y), (x - 2.54, y)); P('GND', x - 2.54, y)
    for nm in ('C_RHYS', 'C_H4', 'K_SEL', 'C16_P', 'C16_N'):
        N(*pka[nm])
    # ---------------- poznamky
    root.T(20.32, 15.24, 'Vstupni modul citace v10: A, B DC-200 MHz (pin FPGA), C SMA 50 Ohm /16; hrana nabezna / sestupna ve FPGA (FW 0x050D)', 1.27, True)
    root.T(73.66, 152.4, 'Rizeni: I2C2 z desky STM pres J601 (rele, prah, hystereze, OE, detektory).', 1.0)
    root.T(73.66, 154.94, 'Komparator A nema vstup C: HYS4 na GND, vyvody C/16 a K_SEL nezapojene.', 1.0)
    root.T(73.66, 157.48, 'VREF1024 ke vstupu C a komparatoru B svisle mezi sloupci; OE_OUT ke komparatoru B obchvatem nahore.', 1.0)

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
