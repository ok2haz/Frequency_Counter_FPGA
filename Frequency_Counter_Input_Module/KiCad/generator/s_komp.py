# List "Komparator a vystup" (pouzit 2x: kanal A = 1xx, kanal B = 2xx)
from kdraw import Doc

R, C, RL, TM = 'Device:R', 'Device:C', 'vstup:G6K-2F-Y', 'vstup:TMUX6112'
R0402, R0603 = 'Resistor_SMD:R_0402_1005Metric', 'Resistor_SMD:R_0603_1608Metric'
C0402, C0603 = 'Capacitor_SMD:C_0402_1005Metric', 'Capacitor_SMD:C_0603_1608Metric'
HIER = ['CMP', 'TH_DAC', 'VREF', 'HYS1', 'HYS2', 'HYS3', 'HYS4', 'C_RHYS', 'C_H4', 'K_SEL', 'C16_P', 'C16_N', 'OE', 'VP', 'VN']
LEFT = (-1.8, -0.9, 'right'), (-1.8, 1.6, 'right')
ABOVE = (0, -4.6, None), (0, -2.3, None)
BELOW = (0, 3.0, None), (0, 5.3, None)

def build():
    d = Doc('komparator.kicad_sch', 'Komparator, prah, hystereze a vystup kanalu (A, B)',
            comment='List pouzit 2x: kanal A = 1xx, kanal B = 2xx')
    d.T(15.24, 22.86, 'Komparator, prah, hystereze a vystup do FPGA', 1.8, True)
    d.xf2 = lambda x, y: x + 25.4 if (x >= 118 and y < 90) else x       # vystupni blok o 25 mm doprava
    # ---------------- komparator LMH7322 (cast A)
    d.H('CMP', 20.32, 58.42, 180); d.W((20.32, 58.42), (60.96, 58.42))
    d.S('vstup:LMH7322', 'U{n}03', 'LMH7322SQ', 71.12, 60.96, unit=1, nets={8: 'CMP', 7: 'TH', 23: 'QP', 24: 'QN', 5: 'VP', 1: '+3V3_ECL', 22: '+3V3_ECL',
        3: 'LEN', 4: 'VN', 25: 'VN', 2: 'LE', 6: 'RHYS', 9: 'RHREF'}, rp=(4.5, -10.0), vp=(4.5, -7.6))
    d.W((60.96, 63.5), (55.88, 63.5)); d.L('TH', 55.88, 63.5, 180)
    d.W((66.04, 48.26), (66.04, 45.72), (60.96, 45.72)); d.H('VP', 60.96, 45.72, 180, 'passive')
    d.W((68.58, 48.26), (68.58, 38.1)); d.P('+3V3_ECL', 68.58, 38.1)
    d.S(R, 'R{n}11', '10k', 71.12, 44.45, fp=R0402, nets={1: '+3V3_ECL', 2: 'LEN'}, note='~LE na VCCO: trvale pruchozi')
    d.W((71.12, 40.64), (71.12, 38.1), (68.58, 38.1))
    d.W((66.04, 73.66), (66.04, 81.28)); d.W((66.04, 81.28), (68.58, 81.28)); d.W((66.04, 81.28), (66.04, 83.82)); d.H('VN', 66.04, 83.82, 270, 'passive')
    d.S(R, 'R{n}10', '10k', 68.58, 77.47, fp=R0402, nets={1: 'LE', 2: 'VN'}, note='LE na VEE', rp=(-5.0, -0.9, 'right'), vp=(-5.0, 1.6, 'right'))
    d.T(20.32, 66.04, 'U103 / U203 cast B: na listu Vstup C', 1.0)
    # ---------------- hystereze (TMUX6112, odpor RHYS-RHREF)
    d.W((71.12, 73.66), (71.12, 88.9), (78.74, 88.9), (78.74, 116.84))
    d.W((73.66, 73.66), (73.66, 86.36), (104.14, 86.36), (104.14, 116.84))
    for i, (u, rr, val, h) in enumerate(((1, 'R{n}21', '22k1', 'HYS1'), (2, 'R{n}22', '6k81', 'HYS2'), (3, None, None, 'HYS3'))):
        y = 96.52 + i * 10.16
        pins = {1: ('2', '3', '1'), 2: ('15', '14', '16'), 3: ('10', '11', '9')}[u]
        d.S(TM, 'U61{v}', 'TMUX6112PW', 86.36, y, unit=u, nets={pins[0]: 'RHYS', pins[1]: ('H%d' % u) if rr else 'RHREF', pins[2]: h},
            rp=(-4.0, -2.0, 'right'), vp=(0, 0, None))
        d.W((78.74, y), (81.28, y))
        if rr:
            d.S(R, rr, val, 95.25, y, rot=90, fp=R0603, nets={1: 'H%d' % u, 2: 'RHREF'})
            d.W((99.06, y), (104.14, y))
        else:
            d.W((91.44, y), (104.14, y))
        d.W((86.36, y + 5.08), (86.36, y + 6.35), (88.9, y + 6.35)); d.H(h, 88.9, y + 6.35, 0)
    d.T(76.2, 130.81, 'Hystereze (obr. 16 DS): S1 22k1 = 3,5 mV, S2 6k81 = 16 mV,', 1.0)
    d.T(76.2, 133.35, 'S1+S2 = 21 mV, S3 = 55 mV, vse rozpojeno = 0', 1.0)
    d.T(111.76, 93.98, 'S4: hystereze vstupu C (jen kanal B)', 1.0)
    d.S(TM, 'U61{v}', 'TMUX6112PW', 119.38, 99.06, unit=4, nets={'7': 'C_RHYS', '6': 'C_H4', '8': 'HYS4'}, rp=(-4.0, -2.0, 'right'), vp=(0, 0, None))
    d.H('C_RHYS', 114.3, 99.06, 180, 'passive'); d.H('C_H4', 124.46, 99.06, 0, 'passive')
    d.W((119.38, 104.14), (119.38, 106.68)); d.H('HYS4', 119.38, 106.68, 270)
    d.S(TM, 'U61{v}', 'TMUX6112PW', 139.7, 116.84, unit=5, nets={'13': '+5V4', '12': 'VL', '4': 'VN', '5': 'GND'}, rp=(4.0, -2.0), vp=(4.0, 0.5))
    d.W((137.16, 110.49), (137.16, 107.95)); d.P('+5V4', 137.16, 107.95)
    d.S(R, 'R61{w}', '0R', 142.24, 106.68, fp=R0402, nets={1: '+3V3_D', 2: 'VL'}, dnp=True, note='jen DG412 (pin 12 = VL)')
    d.P('+3V3_D', 142.24, 102.87)
    d.W((137.16, 123.19), (137.16, 125.73)); d.H('VN', 137.16, 125.73, 270, 'passive')
    d.W((142.24, 123.19), (142.24, 125.73)); d.P('GND', 142.24, 125.73)
    d.W((137.16, 107.95), (152.4, 107.95))
    d.S(C, 'C{n}13', '100n', 152.4, 111.76, fp=C0402, nets={1: '+5V4', 2: 'GND'}); d.P('GND', 152.4, 115.57)
    d.H('VN', 160.02, 107.95, 90, 'passive'); d.W((160.02, 107.95), (160.02, 107.95))
    d.S(C, 'C{n}14', '100n', 160.02, 111.76, fp=C0402, nets={1: 'VN', 2: 'GND'}); d.P('GND', 160.02, 115.57)
    # ---------------- prah
    import s_common
    s_common.threshold(d, 15.24, 110.49, 'U{n}13', 'R{n}3', 'C{n}3', 'TH_DAC', 'VREF', 'TH', 'VP', 'VN', True)
    # ---------------- blokovani komparatoru
    d.T(15.24, 26.67, 'Blokovani komparatoru', 1.0)
    for i, (ref, net) in enumerate((('C{n}10', 'VP'), ('C{n}11', 'VN'))):
        x = 22.86 + i * 7.62
        d.H(net, x, 30.48, 90, 'passive'); d.W((x, 30.48), (x, 33.02))
        d.S(C, ref, '100n', x, 36.83, fp=C0402, nets={1: net, 2: 'GND'}); d.P('GND', x, 40.64)
    d.P('+3V3_ECL', 38.1, 33.02); d.S(C, 'C{n}12', '100n', 38.1, 36.83, fp=C0402, nets={1: '+3V3_ECL', 2: 'GND'}); d.P('GND', 38.1, 40.64)
    # ---------------- vyber B / C (rele K07) a zakonceni Y
    d.W((83.82, 59.69), (86.36, 59.69), (86.36, 58.42), (93.98, 58.42))
    d.W((83.82, 62.23), (88.9, 62.23), (88.9, 63.5), (93.98, 63.5))
    d.S(RL, 'K{n}07', 'G6K-2F-Y', 99.06, 53.34, rot=90, unit=2, mirror='x', nets={3: 'CKP', 2: 'QP', 4: 'C16_P'}, rp=(1.5, -5.5, 'left'), vp=(0, 0, None))
    d.S(RL, 'K{n}07', 'G6K-2F-Y', 99.06, 68.58, rot=90, unit=3, nets={6: 'CKN', 7: 'QN', 5: 'C16_N'}, rp=(1.5, 7.0, 'left'), vp=(0, 0, None))
    d.W((101.6, 53.34), (104.14, 53.34)); d.W((101.6, 68.58), (104.14, 68.58))
    d.W((93.98, 48.26), (91.44, 48.26), (91.44, 45.72)); d.H('C16_P', 91.44, 45.72, 90)
    d.W((93.98, 73.66), (88.9, 73.66), (88.9, 76.2)); d.H('C16_N', 88.9, 76.2, 270)
    d.T(86.36, 30.48, 'K107 / K207: klid = komparator, sepnuto = C/16', 1.0)
    d.T(86.36, 33.02, '(kanal A: rele jen kvuli symetrii, K_SEL nezapojen)', 1.0)
    d.W((104.14, 53.34), (119.38, 53.34), (119.38, 60.96), (127.0, 60.96))
    d.W((104.14, 68.58), (121.92, 68.58), (121.92, 63.5), (127.0, 63.5))
    d.S(R, 'R{n}44', '49R9', 109.22, 57.15, fp=R0402, nets={1: 'CKP', 2: 'YN'}, rp=LEFT[0], vp=LEFT[1])
    d.S(R, 'R{n}45', '49R9', 109.22, 64.77, fp=R0402, nets={1: 'YN', 2: 'CKN'}, rp=LEFT[0], vp=LEFT[1])
    d.S(R, 'R{n}46', '47R', 113.03, 60.96, rot=90, fp=R0402, nets={1: 'YN', 2: 'GND'}, rp=(2.0, -3.2, 'left'), vp=(2.0, -1.0, 'left'))
    d.P('GND', 116.84, 60.96)
    d.T(99.06, 83.82, 'Zakonceni Y u prijimace: 2x 49R9 + 47R (uzel 1,3 V)', 1.0)
    # ---------------- LMK00804B a vystup
    d.S('vstup:LMK00804B', 'U{n}08', 'LMK00804BPW', 139.7, 66.04, nets={5: 'CKP', 6: 'CKN', 2: 'OE', 16: 'Q0', 14: 'Q1', 12: 'Q2', 10: 'Q3',
        3: '+3V3_ECL', 4: '+3V3_ECL', 7: '+3V3_ECL', 11: 'VDDO', 15: 'VDDO', 1: 'GND', 9: 'GND', 13: 'GND', 8: 'GND'})
    d.W((127.0, 71.12), (116.84, 71.12)); d.H('OE', 116.84, 71.12, 180)
    d.S(R, 'R{n}47', '10k', 124.46, 74.93, fp=R0402, nets={1: 'OE', 2: 'GND'}, note='OE po resetu = Hi-Z', rp=LEFT[0], vp=LEFT[1])
    d.P('GND', 124.46, 78.74)
    for x in (134.62, 137.16, 139.7):
        d.W((x, 50.8), (x, 48.26))
    d.W((129.54, 48.26), (139.7, 48.26)); d.P('+3V3_ECL', 129.54, 48.26)
    d.S(C, 'C{n}71', '100n', 129.54, 52.07, fp=C0402, nets={1: '+3V3_ECL', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 129.54, 55.88)
    d.W((137.16, 81.28), (137.16, 83.82)); d.W((142.24, 81.28), (142.24, 83.82)); d.W((137.16, 83.82), (142.24, 83.82)); d.P('GND', 137.16, 83.82)
    d.W((144.78, 50.8), (144.78, 45.72), (180.34, 45.72))
    d.S(R, 'R{n}74', '0R', 149.86, 41.91, fp=R0402, nets={1: '+3V3_ECL', 2: 'VDDO'}, note='VDDO 3,3 V (vychozi)'); d.P('+3V3_ECL', 149.86, 38.1)
    d.S(R, 'R{n}75', '0R', 160.02, 41.91, fp=R0402, nets={1: '+2V5', 2: 'VDDO'}, dnp=True, note='VDDO 2,5 V (jen do 200 MHz)'); d.P('+2V5', 160.02, 38.1)
    d.S('power:PWR_FLAG', '#FLG{n}1', 'PWR_FLAG', 167.64, 45.72, nets={1: 'VDDO'})
    d.S(C, 'C{n}72', '100n', 172.72, 49.53, fp=C0402, nets={1: 'VDDO', 2: 'GND'}); d.P('GND', 172.72, 53.34)
    d.S(C, 'C{n}73', '100n', 180.34, 49.53, fp=C0402, nets={1: 'VDDO', 2: 'GND'}); d.P('GND', 180.34, 53.34)
    for (q, yy, rr) in (('Q0', 55.88, 'R{n}72'), ('Q1', 63.5, 'R{n}73'), ('Q2', 71.12, 'R{n}77')):
        d.W((152.4, yy), (154.94, yy))
        d.S(R, rr, '110R', 158.75, yy, rot=90, fp=R0402, nets={1: q, 2: 'OUT'})
        d.W((162.56, yy), (165.1, yy))
    d.W((165.1, 55.88), (165.1, 71.12)); d.W((165.1, 63.5), (172.72, 63.5))
    d.S('Connector:Conn_Coaxial', 'J{n}02', 'SMA OUT', 177.8, 63.5, nets={1: 'OUT', 2: 'GND'}, note='kabel SMA-SMA k desce FPGA', rp=(2.5, -3.5), vp=(2.5, -1.5))
    d.P('GND', 177.8, 68.58)
    d.W((152.4, 76.2), (152.4, 81.28), (154.94, 81.28))
    d.S(R, 'R{n}76', '43R2', 158.75, 81.28, rot=90, fp=R0402, nets={1: 'Q3', 2: 'MON'}, rp=(0, 3.0, None), vp=(0, 5.3, None))
    d.W((162.56, 81.28), (170.18, 81.28))
    d.S('Connector:Conn_Coaxial', 'J{n}03', 'U.FL MON', 175.26, 81.28, nets={1: 'MON', 2: 'GND'}, rp=(2.5, 3.0), vp=(2.5, 5.0)); d.P('GND', 175.26, 86.36)
    d.T(170.18, 104.14, 'LMK00804B: Q0 + Q1 + Q2 paralelne pres 3x 110R (zdroj 39-46 Ohm) -> koax -> FPGA (R19/R20 1k)', 1.0)
    d.T(170.18, 106.68, 'Q3 -> U.FL (mereni); hrana nabezna/sestupna: XOR ve FPGA (FW 0x050D)', 1.0)
    d.T(170.18, 109.22, 'CLK_EN, CLK_SEL na VDD (DS: 1 = CLK/nCLK); LVCMOS_CLK na GND', 1.0)
    # ---------------- civka K07
    d.T(119.38, 140.97, 'Civka K107 / K207 (vyber B / C)', 1.0)
    d.S(RL, 'K{n}07', 'G6K-2F-Y', 127.0, 154.94, unit=1, nets={1: '+5V4', 8: 'K_SEL'})
    d.P('+5V4', 127.0, 147.32)
    d.W((127.0, 162.56), (127.0, 165.1)); d.H('K_SEL', 127.0, 165.1, 270)
    return d
