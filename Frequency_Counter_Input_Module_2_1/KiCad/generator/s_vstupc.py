# List "Vstup C a K_CAL": vstup C (SMA 50 Ohm, /16), detektor C, komparator U203 cast B, rezerva U103 cast B, K_CAL
# Rozvrzeni (stabni kultura, revize 2026-11-28):
#   radek signalu (y0): SMA -> 59R, klamp, odbocka detektoru -> U203B -> zakonceni Y -> /4 -> zakonceni Y -> /4 -> C16_P/N
#   pod vstupem detektor AD8317, vlevo dole prah C, uprostred rezerva U103B, vpravo K_CAL, vpravo nahore blokovani.
from kdraw import Doc
import s_common
from s_common import R, C, R0402, R0603, C0402, C0603

HIER = ['DET_C', 'TH_C_DAC', 'VREF', 'RST_C16', 'C_RHYS', 'C_H4', 'C16_P', 'C16_N', 'CAL_A', 'CAL_B']
RIGHT = (2.0, -0.9, 'left'), (2.0, 1.6, 'left')
LEFT = (-2.0, -0.9, 'right'), (-2.0, 1.6, 'right')
ABOVE = (0, -4.6, None), (0, -2.3, None)
BELOW = (0, 3.0, None), (0, 5.3, None)


def yterm(d, xs, xc, xg, rp, rn, rg, vg, p, n, yn, note=''):
    """Zakonceni Y mezi vodici p (nahore, y 50,8) a n (dole, y 66,04): svisle rp, rn na x = xc, rg vodorovne k zemi vlevo (x = xg)."""
    d.S(R, rp, '49R9', xc, 54.61, fp=R0402, nets={1: p, 2: yn}, rp=RIGHT[0], vp=RIGHT[1])
    d.S(R, rn, '49R9', xc, 62.23, fp=R0402, nets={1: yn, 2: n}, rp=RIGHT[0], vp=RIGHT[1])
    d.S(R, rg, vg, (xg + xc) / 2, 58.42, rot=270, fp=R0402, nets={1: yn, 2: 'GND'}, note=note, rp=ABOVE[0], vp=ABOVE[1])
    d.P('GND', xg, 58.42)


def build():
    d = Doc('vstup_c.kicad_sch', 'Vstup C (/16), rezerva komparatoru, K_CAL', comment='Vstup C: SMA 50 Ohm, jen kmitocet (/16 do kanalu B pres K207)')
    y0 = 58.42
    d.T(15.24, 15.24, 'Vstup C: SMA 50 Ohm, klamp, detektor AD8317, komparator, /4 /4 -> K207 (kanal B)', 1.8, True)

    # ---------------- vstup: SMA, 59R, klamp, odbocka detektoru
    d.S('Connector:Conn_Coaxial', 'J301', 'SMA C 50R', 20.32, y0, mirror=True, nets={1: 'C_IN', 2: 'GND'}, rp=(-1.3, -4.6, None), vp=(-1.3, -2.3, None))
    d.P('GND', 20.32, y0 + 5.08)
    d.W((25.4, y0), (116.84, y0))
    d.S(R, 'R301', '59R', 30.48, 62.23, fp=R0603, nets={1: 'C_IN', 2: 'GND'}, note='0,5 %; s odbockou uzel 50 Ohm', rp=LEFT[0], vp=LEFT[1])
    d.P('GND', 30.48, 66.04)
    # D301 rot 270: A nahore (C_IN), K dole (GND), COM vlevo; D302 rot 90: K nahore (C_IN), A dole (GND), COM vpravo
    d.S('Diode:BAT54S', 'D301', 'BAT15-04W', 43.18, 66.04, rot=270, fp='Package_TO_SOT_SMD:SOT-323_SC-70', nets={1: 'C_IN', 2: 'GND'},
        note='[?] vyvody BAT15-04W overit (kresleno jako BAT54S)', rp=RIGHT[0], vp=RIGHT[1])
    d.N(38.1, 66.04); d.P('GND', 43.18, 73.66)
    d.S('Diode:BAT54S', 'D302', 'BAT15-04W', 60.96, 66.04, rot=90, fp='Package_TO_SOT_SMD:SOT-323_SC-70', nets={2: 'C_IN', 1: 'GND'},
        note='[?] vyvody BAT15-04W overit', rp=(6.5, -0.9, 'left'), vp=(6.5, 1.6, 'left'))
    d.N(66.04, 66.04); d.P('GND', 60.96, 73.66)
    d.T(33.02, 83.82, 'Klamp: 2x 2 diody v serii, +-1,0..1,3 V', 1.0)
    d.S(R, 'R331', '267R', 81.28, 62.23, fp=R0603, nets={1: 'C_IN', 2: 'C_TAP'}, rp=RIGHT[0], vp=RIGHT[1])
    d.S(R, 'R332', '49R9', 81.28, 69.85, fp=R0603, nets={1: 'C_TAP', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 81.28, 73.66)
    d.W((81.28, 66.04), (86.36, 66.04), (86.36, 69.85))
    d.S(C, 'C331', '47n', 86.36, 73.66, fp=C0402, nets={1: 'C_TAP', 2: 'C_DIN'}, rp=RIGHT[0], vp=RIGHT[1])
    d.W((86.36, 77.47), (86.36, 91.44))

    # ---------------- detektor C: AD8317
    d.S('vstup:AD8317', 'U703', 'AD8317ACPZ', 101.6, 93.98, nets={1: 'C_DIN', 8: 'C_LO', 7: '+3V3_D', 5: 'DET_C', 4: 'DET_C', 2: 'GND', 9: 'GND',
        3: 'C_LPF', 6: 'C_TADJ'}, rp=(-15.8, -6.0, 'right'), vp=(-15.8, -3.5, 'right'))
    d.W((86.36, 96.52), (81.28, 96.52))
    d.S(C, 'C332', '47n', 81.28, 100.33, fp=C0402, nets={1: 'C_LO', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 81.28, 104.14)
    d.W((101.6, 81.28), (101.6, 71.12), (106.68, 71.12)); d.P('+3V3_D', 101.6, 71.12)
    d.S(C, 'C334', '100n', 106.68, 74.93, fp=C0402, nets={1: '+3V3_D', 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 106.68, 78.74)
    d.W((116.84, 91.44), (119.38, 91.44)); d.W((116.84, 96.52), (119.38, 96.52)); d.W((119.38, 91.44), (119.38, 101.6))
    d.H('DET_C', 119.38, 101.6, 270, 'output')
    d.P('GND', 96.52, 106.68)
    d.W((101.6, 106.68), (101.6, 109.22)); d.W((106.68, 106.68), (106.68, 109.22))
    d.S(C, 'C333', '1n', 101.6, 113.03, fp=C0402, nets={1: 'C_LPF', 2: 'GND'}, note='CLPF 1000 pF (DS)', rp=LEFT[0], vp=LEFT[1]); d.P('GND', 101.6, 116.84)
    d.S(R, 'R333', '[?]', 106.68, 113.03, fp=R0402, nets={1: 'C_TADJ', 2: 'GND'}, note='RTADJ podle kmitoctu, tab. DS AD8317', rp=RIGHT[0], vp=RIGHT[1])
    d.P('GND', 106.68, 116.84)
    d.T(17.78, 104.14, 'AD8317: VSET = VOUT (mereni), RTADJ podle DS [?];', 1.0)
    d.T(17.78, 106.68, 'DET_C -> ADS1115 AIN2 na listu Rizeni', 1.0)

    # ---------------- komparator C (U203 cast B)
    d.S('vstup:LMH7322', 'U203', 'LMH7322SQ', 127.0, 60.96, unit=2, nets={11: 'C_IN', 12: 'TH_C', 20: 'C_QP', 19: 'C_QN', 14: '+5V_B', 18: '+3V57_CO',
        21: '+3V57_CO', 16: 'C_LEN', 15: '-5V_B', 17: 'C_LE', 13: 'C_RHYS', 10: 'C_RHREF'}, rp=(5.0, -12.0, 'left'), vp=(5.0, -9.5, 'left'))
    d.W((116.84, 63.5), (111.76, 63.5)); d.L('TH_C', 111.76, 63.5, 180)
    d.W((121.92, 48.26), (121.92, 45.72), (116.84, 45.72)); d.P('+5V_B', 116.84, 45.72)
    d.W((124.46, 48.26), (124.46, 38.1), (127.0, 38.1)); d.P('+3V57_CO', 124.46, 38.1)
    d.W((127.0, 48.26), (127.0, 45.72))
    d.S(R, 'R213', '10k', 127.0, 41.91, fp=R0402, nets={1: '+3V57_CO', 2: 'C_LEN'}, rp=RIGHT[0], vp=RIGHT[1])
    d.W((121.92, 73.66), (121.92, 81.28)); d.W((124.46, 81.28), (121.92, 81.28)); d.P('-5V_B', 121.92, 81.28, 180)
    d.S(R, 'R212', '10k', 124.46, 77.47, fp=R0402, nets={1: 'C_LE', 2: '-5V_B'}, rp=(-4.5, -0.9, 'right'), vp=(-4.5, 1.6, 'right'))
    d.W((127.0, 73.66), (127.0, 83.82)); d.H('C_RHYS', 127.0, 83.82, 270, 'passive')
    d.W((129.54, 73.66), (129.54, 76.2), (132.08, 76.2))
    d.S(R, 'R223', '22k1', 135.89, 76.2, rot=90, fp=R0603, nets={1: 'C_RHREF', 2: 'C_H4'}, note='hystereze C 3,5 mV (S4 U612)', rp=BELOW[0], vp=BELOW[1])
    d.W((139.7, 76.2), (144.78, 76.2)); d.H('C_H4', 144.78, 76.2, 0, 'passive')
    d.T(124.46, 96.52, 'Hystereze C: RHYS - S4 (list Komparator B) - R223 - RHREF', 1.0)

    # ---------------- /4 /4 (MC100EP33) se zakoncenim Y u kazdeho prijimace
    d.W((139.7, 59.69), (144.78, 59.69), (144.78, 50.8), (165.1, 50.8), (165.1, 55.88), (167.64, 55.88))
    d.W((139.7, 62.23), (144.78, 62.23), (144.78, 66.04), (165.1, 66.04), (165.1, 60.96), (167.64, 60.96))
    yterm(d, 144.78, 154.94, 147.32, 'R344', 'R345', 'R346', '56R', 'C_QP', 'C_QN', 'C_YN', 'uzel VCCO - 2 V')
    d.S('vstup:MC100EP33', 'U303', 'MC100EP33DTG', 177.8, y0, nets={2: 'C_QP', 3: 'C_QN', 7: 'C4_P', 6: 'C4_N', 8: '+3V3_ECL', 5: 'GND', 1: 'C_RST'},
        rp=(-8.0, 11.0, 'right'), vp=(-8.0, 13.5, 'right'))
    d.N(180.34, 48.26)
    d.W((175.26, 48.26), (175.26, 45.72)); d.P('+3V3_ECL', 175.26, 45.72)
    d.W((175.26, 68.58), (175.26, 71.12)); d.P('GND', 175.26, 71.12)
    d.W((180.34, 68.58), (180.34, 73.66), (184.15, 73.66))
    d.S(R, 'R348', '3k9', 180.34, 77.47, fp=R0603, nets={1: 'C_RST', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 180.34, 81.28)
    d.S(R, 'R347', '1k5', 187.96, 73.66, rot=90, fp=R0603, nets={1: 'C_RST', 2: 'RST_C16'}, note='log. 1 drzi /16 v klidu', rp=BELOW[0], vp=BELOW[1])
    d.W((191.77, 73.66), (196.85, 73.66)); d.H('RST_C16', 196.85, 73.66, 0)
    d.W((187.96, 55.88), (190.5, 55.88), (190.5, 50.8), (215.9, 50.8), (215.9, 55.88), (218.44, 55.88))
    d.W((187.96, 60.96), (190.5, 60.96), (190.5, 66.04), (215.9, 66.04), (215.9, 60.96), (218.44, 60.96))
    yterm(d, 190.5, 200.66, 193.04, 'R354', 'R355', 'R356', '47R', 'C4_P', 'C4_N', 'C4_YN')
    d.S('vstup:MC100EP33', 'U304', 'MC100EP33DTG', 228.6, y0, nets={2: 'C4_P', 3: 'C4_N', 7: 'C16_P', 6: 'C16_N', 8: '+3V3_ECL', 5: 'GND', 1: 'GND'},
        rp=(-8.0, 11.0, 'right'), vp=(-8.0, 13.5, 'right'))
    d.N(231.14, 48.26)
    d.W((226.06, 48.26), (226.06, 45.72)); d.P('+3V3_ECL', 226.06, 45.72)
    d.W((226.06, 68.58), (226.06, 71.12), (231.14, 71.12)); d.W((231.14, 68.58), (231.14, 71.12)); d.P('GND', 226.06, 71.12)
    d.W((238.76, 55.88), (248.92, 55.88)); d.H('C16_P', 248.92, 55.88, 0, 'output')
    d.W((238.76, 60.96), (248.92, 60.96)); d.H('C16_N', 248.92, 60.96, 0, 'output')
    d.T(205.74, 81.28, 'C/4 a C/16 (MC100EP33); zakonceni Y u kazdeho prijimace;', 1.0)
    d.T(205.74, 83.82, 'C/16 -> K207 NO (list Komparator B);', 1.0)
    d.T(205.74, 86.36, 'RST_C16 = 1 drzi delicku v klidu', 1.0)

    # ---------------- prah C
    s_common.threshold(d, 17.78, 119.38, 'U313', 'R36', 'C36', 'TH_C_DAC', 'VREF', 'TH_C', '+5V_B', '-5V_B', True, False)

    # ---------------- rezerva: U103 cast B (+ na GND, - na +0,5 V, vystupy volne)
    d.S('vstup:LMH7322', 'U103', 'LMH7322SQ', 149.86, 124.46, unit=2, nets={11: 'R_P', 12: 'R_N', 14: '+5V_A', 18: '+3V3_ECL', 21: '+3V3_ECL',
        16: 'R_LEN', 15: '-5V_A', 17: 'R_LE'}, rp=(6.0, -9.0, 'left'), vp=(6.0, -6.5, 'left'))
    for x, y in ((162.56, 123.19), (162.56, 125.73), (149.86, 137.16), (152.4, 137.16)):
        d.N(x, y)
    d.S(R, 'R114', '10k', 133.35, 121.92, rot=90, fp=R0402, nets={1: 'GND', 2: 'R_P'}, rp=ABOVE[0], vp=ABOVE[1])
    d.W((137.16, 121.92), (139.7, 121.92)); d.P('GND', 129.54, 121.92)
    d.P('+5V_A', 124.46, 119.38)
    d.S(R, 'R115', '91k', 124.46, 123.19, fp=R0402, nets={1: '+5V_A', 2: 'R_N'}, rp=LEFT[0], vp=LEFT[1])
    d.S(R, 'R116', '10k', 124.46, 130.81, fp=R0402, nets={1: 'R_N', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 124.46, 134.62)
    d.W((124.46, 127.0), (139.7, 127.0))
    d.W((144.78, 111.76), (144.78, 109.22), (139.7, 109.22)); d.P('+5V_A', 139.7, 109.22)
    d.W((147.32, 111.76), (147.32, 101.6), (152.4, 101.6)); d.P('+3V3_ECL', 147.32, 101.6)
    d.W((149.86, 111.76), (149.86, 109.22), (152.4, 109.22))
    d.S(R, 'R113', '10k', 152.4, 105.41, fp=R0402, nets={1: '+3V3_ECL', 2: 'R_LEN'}, rp=RIGHT[0], vp=RIGHT[1])
    d.W((144.78, 137.16), (144.78, 144.78)); d.W((147.32, 144.78), (144.78, 144.78)); d.P('-5V_A', 144.78, 144.78, 180)
    d.S(R, 'R112', '10k', 147.32, 140.97, fp=R0402, nets={1: 'R_LE', 2: '-5V_A'}, rp=RIGHT[0], vp=RIGHT[1])
    d.T(154.94, 147.32, 'U103 cast B: rezerva', 1.0)
    d.T(154.94, 149.86, '(+ na GND, - na +0,5 V, vystupy volne)', 1.0)

    # ---------------- K_CAL: J105 -> pi 6 dB -> delic 3x 16R5 -> CAL_A, CAL_B
    d.T(180.34, 93.98, 'K_CAL: J105 <- J6 desky FPGA (Si5356 CLK4/5, UART gen 4); pi 6 dB; delic 3x 16R5', 1.0)
    d.T(180.34, 96.52, 'vedeni k K106 (kanal A) a K206 (kanal B) stejne dlouhe; 0,44 V s-s v 50 Ohm', 1.0)
    yk = 109.22
    d.S('Connector:Conn_Coaxial', 'J105', 'SMA K_CAL', 190.5, yk, mirror=True, nets={1: 'KC_IN', 2: 'GND'}, rp=(-1.3, -4.6, None), vp=(-1.3, -2.3, None))
    d.P('GND', 190.5, yk + 5.08)
    d.W((195.58, yk), (198.12, yk))
    d.S(C, 'C150', '10n', 201.93, yk, rot=90, fp=C0402, nets={1: 'KC_IN', 2: 'KC_1'}, rp=ABOVE[0], vp=ABOVE[1])
    d.W((205.74, yk), (213.36, yk))
    d.S(R, 'R153', '150R', 209.55, yk + 3.81, fp=R0402, nets={1: 'KC_1', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 209.55, yk + 7.62)
    d.S(R, 'R154', '37R4', 217.17, yk, rot=90, fp=R0402, nets={1: 'KC_1', 2: 'KC_2'}, rp=ABOVE[0], vp=ABOVE[1])
    d.W((220.98, yk), (232.41, yk))
    d.S(R, 'R155', '150R', 226.06, yk + 3.81, fp=R0402, nets={1: 'KC_2', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 226.06, yk + 7.62)
    d.S(R, 'R150', '16R5', 236.22, yk, rot=90, fp=R0402, nets={1: 'KC_2', 2: 'KC_S'}, rp=ABOVE[0], vp=ABOVE[1])
    d.W((240.03, yk), (242.57, yk)); d.W((242.57, yk - 5.08), (242.57, yk + 5.08))
    d.W((242.57, yk - 5.08), (246.38, yk - 5.08)); d.W((242.57, yk + 5.08), (246.38, yk + 5.08))
    d.S(R, 'R151', '16R5', 250.19, yk - 5.08, rot=90, fp=R0402, nets={1: 'KC_S', 2: 'CAL_A'}, rp=ABOVE[0], vp=ABOVE[1])
    d.S(R, 'R152', '16R5', 250.19, yk + 5.08, rot=90, fp=R0402, nets={1: 'KC_S', 2: 'CAL_B'}, rp=BELOW[0], vp=BELOW[1])
    d.W((254.0, yk - 5.08), (259.08, yk - 5.08)); d.H('CAL_A', 259.08, yk - 5.08, 0, 'output')
    d.W((254.0, yk + 5.08), (259.08, yk + 5.08)); d.H('CAL_B', 259.08, yk + 5.08, 0, 'output')

    # ---------------- blokovani U203B, U103B, U303, U304 (kladne nahoru, zaporne dolu, zem odbockou)
    d.T(190.5, 17.78, 'Blokovani U203B, U103B, U303, U304', 1.0)
    for x, ref, net in ((190.5, 'C303', '+3V3_ECL'), (203.2, 'C304', '+3V3_ECL'), (215.9, 'C117', '+3V3_ECL'), (228.6, 'C215', '+3V57_CO')):
        d.P(net, x, 25.4); d.S(C, ref, '100n', x, 29.21, fp=C0402, nets={1: net, 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', x, 33.02)
    for x, cp, cn, ch in ((248.92, 'C216', 'C217', 'B'), (266.7, 'C115', 'C116', 'A')):
        d.P('+5V_' + ch, x, 25.4)
        d.S(C, cp, '100n', x, 29.21, fp=C0402, nets={1: '+5V_' + ch, 2: 'GND'}, rp=LEFT[0], vp=LEFT[1])
        d.W((x, 33.02), (x, 34.29)); d.W((x, 33.02), (x + 5.08, 33.02)); d.P('GND', x + 5.08, 33.02)
        d.S(C, cn, '100n', x, 38.1, fp=C0402, nets={1: 'GND', 2: '-5V_' + ch}, rp=LEFT[0], vp=LEFT[1])
        d.P('-5V_' + ch, x, 41.91, 180)
    return d
