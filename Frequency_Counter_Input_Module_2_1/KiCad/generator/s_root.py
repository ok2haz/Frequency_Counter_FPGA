# Korenovy list (A3): bloky propojene draty mezi piny listu (styl desek STM a FPGA).
# Pravidla (revize 2026-11-28):
#   * spojene vyvody listu se jmenuji STEJNE (OE_OUT, HYS_A1, DET_A ...); mapovani vyvodu je identicke
#   * signaly jen vlevo (vstupy) a vpravo (vystupy) listu, napajeni napajecimi symboly (zdroj = symbol + hier. navesti)
#   * vyvody Rizeni ve vysce vyvodu cilovych listu -> rovne vodice; spolecne site (TH_CD_DAC, VREF1024, OE_OUT) sbernicemi
# Rozmisteni: Rizeni vlevo; uprostred Vstup A, C, D, B (C se napojuje do A, D do B); vpravo Komparator A (nahore) a B (dole);
# Napajeni a Kalibrace dole.
from kdraw import Doc
import s_vstup, s_komp, s_vstupc, s_rizeni, s_napajeni, s_kcal

RAILS = ['+5V3', '+3V3', '+3V3_ECL', '+3V3_D', '+3V57_CO', '+2V5', '+5V_A', '-5V_A', '+5V_B', '-5V_B']


def shapes(doc):
    return {name: shape for (name, x, y, ang, shape) in doc.hl}


def build():
    root = Doc('FPGA_Counter_Input_Module_2_1.kicad_sch', 'Vstupni modul citace v11 - prehled', paper='A3')
    docs = dict(va=s_vstup.build('A'), vb=s_vstup.build('B'), vc=s_vstupc.build('C'), vd=s_vstupc.build('D'),
                ka=s_komp.build('A'), kb=s_komp.build('B'), kc=s_kcal.build(), r=s_rizeni.build(), n=s_napajeni.build())
    shp = {id(d): shapes(d) for d in docs.values()}

    def sheet(doc, name, x, y, w, h, pins, page):
        sp = shp[id(doc)]
        return root.sheet(doc, name, x, y, w, h, [(nm, sp.get(nm, 'passive'), side, t) for nm, side, t in pins], page)

    W, P, T = root.W, root.P, root.T
    MX, MW, KX, KW, RX, RY = 101.6, 40.64, 190.5, 45.72, 20.32, 20.32
    XM, XK, XR = MX + MW, KX, RX + 40.64           # prava hrana strednich bloku, leva hrana komparatoru, prava hrana Rizeni
    drv = lambda ch: s_vstup.hier(ch)[:5]          # K106_D ... K105_D
    # ---------------- vstupy (stredni sloupec): y a vyvody
    A_Y, C_Y, D_Y, B_Y = 46.99, 69.85, 95.25, 120.65
    left_drv = lambda ch: [(nm, 'L', 2.54 + 2.54 * i) for i, nm in enumerate(drv(ch))] + [('DET_%s' % ch, 'L', 15.24)]
    su_va, pva = sheet(docs['va'], 'Vstup A', MX, A_Y, MW, 17.78, left_drv('A') + [('CMP_A', 'R', 2.54)], '2')
    su_vb, pvb = sheet(docs['vb'], 'Vstup B', MX, B_Y, MW, 17.78, left_drv('B') + [('CMP_B', 'R', 2.54)], '3')

    def cd(doc, ch, y, page):
        pins = [('TH_CD_DAC', 'L', 2.54), ('RST_%s16' % ch, 'L', 5.08), ('DET_%s' % ch, 'L', 7.62), ('DIV_%s0' % ch, 'L', 10.16), ('DIV_%s1' % ch, 'L', 12.7),
                ('VREF1024', 'R', 2.54), ('%s_RHYS' % ch, 'R', 7.62), ('%s_H4' % ch, 'R', 10.16), ('%s16_P' % ch, 'R', 12.7), ('%s16_N' % ch, 'R', 15.24)]
        return sheet(doc, 'Vstup %s' % ch, MX, y, MW, 20.32, pins, page)
    su_vc, pvc = cd(docs['vc'], 'C', C_Y, '4')
    su_vd, pvd = cd(docs['vd'], 'D', D_Y, '5')
    # ---------------- Rizeni: vyvody ve vysce cilu
    ctrl_a = ['HYS_A1', 'HYS_A2', 'HYS_A3', 'HYS_C', 'TH_A_DAC', 'K107_D', 'OE_OUT', 'VREF1024']
    ctrl_b = ['TH_B_DAC', 'HYS_B1', 'HYS_B2', 'HYS_B3', 'HYS_D', 'K207_D']
    ya = {nm: 22.86 + 2.54 * i for i, nm in enumerate(ctrl_a)}
    yb = {nm: 142.24 + 2.54 * i for i, nm in enumerate(ctrl_b)}
    rpins = dict(ya)
    rpins.update(yb)
    for ch, y0 in (('A', A_Y), ('B', B_Y)):
        for nm, side, t in left_drv(ch):
            rpins[nm] = y0 + t
    rpins.update({'TH_CD_DAC': C_Y + 2.54, 'RST_C16': C_Y + 5.08, 'DET_C': C_Y + 7.62, 'RST_D16': D_Y + 5.08, 'DET_D': D_Y + 7.62,
                  'DIV_C0': C_Y + 10.16, 'DIV_C1': C_Y + 12.7, 'DIV_D0': D_Y + 10.16, 'DIV_D1': D_Y + 12.7})
    rpins['VBUS'] = 160.02
    PGS = ['PG_5V3', 'PG_3V3', 'PG_A', 'PG_B']
    for i, nm in enumerate(PGS):
        rpins[nm] = 162.56 + 2.54 * i
    R_H = 162.56 + 2.54 * 3 - RY + 5.08
    su_r, pr = sheet(docs['r'], 'Rizeni', RX, RY, 40.64, R_H, [(nm, 'R', y - RY) for nm, y in rpins.items()], '9')
    # ---------------- komparatory (vpravo)
    ka_pins = [(nm, ya[nm]) for nm in ctrl_a] + [('CMP_A', A_Y + 2.54)] + [(nm, C_Y + 7.62 + 2.54 * i) for i, nm in enumerate(('C_RHYS', 'C_H4', 'C16_P', 'C16_N'))]
    KA_Y = 20.32
    su_ka, pka = sheet(docs['ka'], 'Komparator A', KX, KA_Y, KW, ka_pins[-1][1] - KA_Y + 5.08, [(nm, 'L', y - KA_Y) for nm, y in ka_pins], '6')
    KB_Y = 95.25
    kb_pins = [('OE_OUT', KB_Y + 2.54), ('VREF1024', KB_Y + 5.08)] + [(nm, D_Y + 7.62 + 2.54 * i) for i, nm in enumerate(('D_RHYS', 'D_H4', 'D16_P', 'D16_N'))] \
        + [('CMP_B', B_Y + 2.54)] + [(nm, yb[nm]) for nm in ctrl_b]
    su_kb, pkb = sheet(docs['kb'], 'Komparator B', KX, KB_Y, KW, kb_pins[-1][1] - KB_Y + 5.08, [(nm, 'L', y - KB_Y) for nm, y in kb_pins], '7')
    su_kc, _ = sheet(docs['kc'], 'Kalibrace', RX, 185.42, 40.64, 12.7, [], '8')
    # ---------------- Napajeni: PG vlevo, napajeci vetve vpravo (hier. navesti zdroje -> napajeci symbol)
    NY = 182.88 - 2.54
    n_pins = [(nm, 'L', 2.54 + 2.54 * i) for i, nm in enumerate(PGS)] + [(nm, 'R', 2.54 + 7.62 * i) for i, nm in enumerate(RAILS)]
    su_n, pn = sheet(docs['n'], 'Napajeni', MX, NY, MW, 2.54 + 7.62 * (len(RAILS) - 1) + 5.08, n_pins, '10')

    # ---------------- vodice
    for pv, ch in ((pva, 'A'), (pvb, 'B')):
        for nm, side, t in left_drv(ch):
            W(pr[nm], pv[nm])                                       # rele a detektor: rovne vodice Rizeni -> vstup
    for pv, ch in ((pvc, 'C'), (pvd, 'D')):
        for nm in ('RST_%s16' % ch, 'DET_%s' % ch, 'DIV_%s0' % ch, 'DIV_%s1' % ch):
            W(pr[nm], pv[nm])
    W(pr['TH_CD_DAC'], pvc['TH_CD_DAC'])
    W((86.36, pr['TH_CD_DAC'][1]), (86.36, pvd['TH_CD_DAC'][1]), pvd['TH_CD_DAC'])      # spolecny prah C a D: odbocka k bloku D
    for nm in ctrl_a:
        W(pr[nm], pka[nm])                                          # ovladani komparatoru A (vcetne OE_OUT, VREF1024)
    for nm in ctrl_b:
        W(pr[nm], pkb[nm])
    W((165.1, pr['OE_OUT'][1]), (165.1, pkb['OE_OUT'][1]), pkb['OE_OUT'])               # OE_OUT ke komparatoru B
    W((160.02, pr['VREF1024'][1]), (160.02, pkb['VREF1024'][1]), pkb['VREF1024'])       # VREF1024 ke komparatoru B
    W(pvc['VREF1024'], (160.02, pvc['VREF1024'][1])); W(pvd['VREF1024'], (160.02, pvd['VREF1024'][1]))   # ... a ke vstupum C, D
    W(pva['CMP_A'], pka['CMP_A']); W(pvb['CMP_B'], pkb['CMP_B'])
    for nm in ('C_RHYS', 'C_H4', 'C16_P', 'C16_N'):
        W(pvc[nm], pka[nm])
    for nm in ('D_RHYS', 'D_H4', 'D16_P', 'D16_N'):
        W(pvd[nm], pkb[nm])
    # napajeni: zdroj Napajeni konci napajecimi symboly; VBUS a PG z Rizeni
    for nm in RAILS:
        x, y = pn[nm]
        W((x, y), (x + 5.08, y)); P(nm, x + 5.08, y, 180 if nm.startswith('-') else 0)
    W(pr['VBUS'], (66.04, pr['VBUS'][1])); P('VBUS', 66.04, pr['VBUS'][1])
    for i, nm in enumerate(PGS):
        xv = 66.04 + 2.54 * (3 - i)
        W(pr[nm], (xv, pr[nm][1]), (xv, pn[nm][1]), pn[nm])
    # ---------------- poznamky
    T(20.32, 16.51, 'Vstupni modul citace v11: A, B DC-200 MHz (pin FPGA), C a D SMA 50 Ohm /16 (C do A, D do B); hrana nabezna / sestupna ve FPGA (FW 0x050D)', 1.27, True)
    T(160.02, 190.5, 'Rizeni: I2C2 z desky STM pres J601 (rele, prah, hystereze, OE, detektory).', 1.0)
    T(160.02, 262.0, 'TH_CD_DAC: jeden vystup DAC pro prah kanalu C i D (kazdy kanal ma vlastni zesilovac prahu).', 1.0)
    T(160.02, 264.54, 'VREF1024 a OE_OUT: svisle sbernice mezi bloky; CAL_A, CAL_B z listu Kalibrace jsou globalni navesti.', 1.0)

    ident = lambda doc, names: {nm: nm for nm in names}
    kids = []
    for key, mod, fl in (('va', s_vstup, 'A'), ('vb', s_vstup, 'B'), ('vc', s_vstupc, 'C'), ('vd', s_vstupc, 'D'), ('ka', s_komp, 'A'), ('kb', s_komp, 'B')):
        names = mod.hier(fl)
        su = {'va': su_va, 'vb': su_vb, 'vc': su_vc, 'vd': su_vd, 'ka': su_ka, 'kb': su_kb}[key]
        page = {'va': '2', 'vb': '3', 'vc': '4', 'vd': '5', 'ka': '6', 'kb': '7'}[key]
        kids.append((docs[key], set(names), [(su, docs[key].ctx, ident(docs[key], names), page)]))
    kids.append((docs['kc'], set(), [(su_kc, {}, {}, '8')]))
    kids.append((docs['r'], set(s_rizeni.HIER), [(su_r, {}, ident(docs['r'], s_rizeni.HIER), '9')]))
    kids.append((docs['n'], set(s_napajeni.HIER), [(su_n, {}, ident(docs['n'], s_napajeni.HIER), '10')]))
    return root, kids
