# List "Vstup" (pouzit 2x: kanal A = 1xx, kanal B = 2xx). Signal zleva doprava po lince y0.
from kdraw import Doc

R, C, L, RL = 'Device:R', 'Device:C', 'Device:L', 'vstup:G6K-2F-Y'
R0402, R0603, R1206, R2512 = 'Resistor_SMD:R_0402_1005Metric', 'Resistor_SMD:R_0603_1608Metric', 'Resistor_SMD:R_1206_3216Metric', 'Resistor_SMD:R_2512_6332Metric'
C0402, C0603, C0805, C1206 = 'Capacitor_SMD:C_0402_1005Metric', 'Capacitor_SMD:C_0603_1608Metric', 'Capacitor_SMD:C_0805_2012Metric', 'Capacitor_SMD:C_1206_3216Metric'
HIER = ['CAL', 'K_CAL', 'K_AC', 'K_50', 'K_X1', 'K_FLT', 'VP', 'VN', 'CMP', 'DET']
LEFT = (-1.8, -0.9, 'right'), (-1.8, 1.6, 'right')          # texty svisle soucastky vlevo
BELOW = (0, 3.0, None), (0, 5.3, None)                       # texty vodorovne soucastky pod ni

def build():
    d = Doc('vstup.kicad_sch', 'Vstupni cesta kanalu (A, B)', comment='List pouzit 2x: kanal A = soucastky 1xx, kanal B = 2xx; rele v klidu = bezpecny stav')
    y0 = 60.96
    d.xf = lambda x: x + 5.08 if x >= 127.5 else x     # cast za delicem o 5 mm doprava
    # ---------------- BNC a K_CAL
    d.T(15.24, 22.86, 'Vstup kanalu (rele bez proudu = BNC, DC, 1 MOhm, /10)', 1.8, True)
    d.S('Connector:Conn_Coaxial', 'J{n}01', 'BNC 50R', 20.32, y0, mirror=True, nets={1: 'BNC', 2: 'GND'}, rp=(-3.0, -3.8), vp=(-3.0, -2.3))
    d.P('GND', 20.32, y0 + 5.08)
    d.S(L, 'L{n}01', '0R / L', 30.48, y0, rot=90, fp='Inductor_SMD:L_0402_1005Metric', nets={1: 'BNC', 2: 'IN0'}, note='doladeni prizpusobeni u BNC')
    d.W((25.4, y0), (26.67, y0))
    d.S(RL, 'K{n}06', 'G6K-2F-Y', 44.45, 66.04, rot=90, unit=2, nets={3: 'IN', 2: 'IN0', 4: 'CAL'}, rp=(3.0, 4.5, 'left'), vp=(0, 0, None))
    d.W((34.29, y0), (39.37, y0))
    d.W((46.99, 66.04), (49.53, 66.04), (49.53, y0))
    d.W((39.37, 71.12), (39.37, 76.2)); d.H('CAL', 39.37, 76.2, 270)
    d.T(41.91, 76.2, 'K_CAL', 1.27)
    # ---------------- AC/DC
    d.S(RL, 'K{n}01', 'G6K-2F-Y', 59.69, 50.8, rot=270, unit=2, nets={3: 'IN', 2: 'DC', 4: ''}, rp=(-5.0, 7.5, 'left'), vp=(0, 0, None))
    d.S(RL, 'K{n}01', 'G6K-2F-Y', 59.69, 35.56, rot=270, unit=3, nets={6: 'IN', 7: 'DC', 5: ''}, rp=(-5.0, 7.5, 'left'), vp=(0, 0, None))
    d.S(C, 'C{n}01', '1u X7R 100V', 62.23, y0, rot=90, fp=C1206, nets={1: 'IN', 2: 'DC'})
    d.S(C, 'C{n}09', '1n C0G 100V', 62.23, 71.12, rot=90, fp=C0603, nets={1: 'IN', 2: 'DC'})
    d.W((49.53, y0), (53.34, y0))
    for yy in (35.56, 50.8):
        d.W((57.15, yy), (53.34, yy)); d.W((64.77, yy + 5.08), (72.39, yy + 5.08))
    for yy in (y0, 71.12):
        d.W((58.42, yy), (53.34, yy)); d.W((66.04, yy), (72.39, yy))
    d.W((53.34, 35.56), (53.34, 71.12)); d.W((72.39, 40.64), (72.39, 71.12))
    d.T(53.34, 27.94, 'AC/DC (klid = DC)', 1.27)
    # ---------------- zakonceni 50 Ohm
    d.W((72.39, y0), (104.14, y0))
    d.S(RL, 'K{n}02', 'G6K-2F-Y', 80.01, 63.5, mirror='x', unit=2, nets={3: 'DC', 2: '', 4: 'T50'}, rp=(-4.0, 9.0, 'right'), vp=(0, 0, None))
    d.S(RL, 'K{n}02', 'G6K-2F-Y', 92.71, 63.5, mirror='x', unit=3, nets={6: 'DC', 7: '', 5: 'T50'}, rp=(-4.0, 9.0, 'right'), vp=(0, 0, None))
    d.W((74.93, 68.58), (74.93, 81.28), (87.63, 81.28), (87.63, 68.58))
    d.S(R, 'R{n}01', '100R 1W', 77.47, 85.09, fp=R2512, nets={1: 'T50', 2: 'GND'}, note='1 %, 2512'); d.P('GND', 77.47, 88.9)
    d.S(R, 'R{n}02', '100R 1W', 87.63, 85.09, fp=R2512, nets={1: 'T50', 2: 'GND'}, note='1 %, 2512'); d.P('GND', 87.63, 88.9)
    d.W((77.47, 81.28), (77.47, 81.28))
    d.T(78.74, 96.52, '50 Ohm, 2 W', 1.27)
    # ---------------- delic /10
    d.S(RL, 'K{n}04', 'G6K-2F-Y', 111.76, 50.8, rot=270, unit=2, nets={3: 'DC', 2: '', 4: 'DIV'}, rp=(-3.0, -9.0, 'left'), vp=(0, 0, None))
    d.S(R, 'R{n}06', '900k 0.1%', 114.3, y0, rot=90, fp=R1206, nets={1: 'DC', 2: 'DIV'})
    d.S(C, 'C{n}06', '2p2 C0G', 114.3, 71.12, rot=90, fp=C0603, nets={1: 'DC', 2: 'DIV'})
    d.S('Device:C_Trim', 'CT{n}06', '1-5p', 114.3, 81.28, rot=90, nets={1: 'DC', 2: 'DIV'}, note='kompenzace /10')
    for yy in (y0, 71.12, 81.28):
        d.W((110.49, yy), (104.14, yy)); d.W((118.11, yy), (124.46, yy))
    d.W((109.22, 50.8), (104.14, 50.8), (104.14, 81.28))
    d.W((116.84, 45.72), (124.46, 45.72), (124.46, 91.44))
    d.S(RL, 'K{n}04', 'G6K-2F-Y', 121.92, 93.98, mirror='x', unit=3, nets={6: 'DIV', 7: 'BOT', 5: ''}, rp=(-4.0, 9.0, 'right'), vp=(0, 0, None))
    d.W((121.92, 91.44), (124.46, 91.44))
    d.W((127.0, 99.06), (127.0, 104.14), (124.46, 104.14)); d.W((124.46, 104.14), (134.62, 104.14))
    d.S(R, 'R{n}07', '111k 0.1%', 124.46, 107.95, fp=R0603, nets={1: 'BOT', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 124.46, 111.76)
    d.S(C, 'C{n}07', '33p C0G', 134.62, 107.95, fp=C0603, nets={1: 'BOT', 2: 'GND'}); d.P('GND', 134.62, 111.76)
    d.T(104.14, 33.02, '/10 (klid), x1 (sepnuto)', 1.27)
    # ---------------- clampy BUF802
    d.T(124.46, 20.32, 'Clamp BUF802 +-1,16 V [navrh]', 1.27)
    d.H('VP', 132.08, 25.4, 90, 'passive')
    d.S(R, 'R{n}87', '3k3', 132.08, 29.21, fp=R0603, nets={1: 'VP', 2: 'CLH'}, note='[navrh] CLH +1,16 V', rp=LEFT[0], vp=LEFT[1])
    d.S(R, 'R{n}88', '1k', 132.08, 36.83, fp=R0603, nets={1: 'CLH', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 132.08, 40.64)
    d.S(C, 'C{n}87', '1u', 139.7, 36.83, fp=C0603, nets={1: 'CLH', 2: 'GND'}); d.P('GND', 139.7, 40.64)
    d.W((132.08, 33.02), (139.7, 33.02))
    d.H('VN', 157.48, 25.4, 90, 'passive')
    d.S(R, 'R{n}89', '3k3', 157.48, 29.21, fp=R0603, nets={1: 'VN', 2: 'CLL'}, note='[navrh] CLL -1,16 V', rp=LEFT[0], vp=LEFT[1])
    d.S(R, 'R{n}90', '1k', 157.48, 36.83, fp=R0603, nets={1: 'CLL', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 157.48, 40.64)
    d.S(C, 'C{n}89', '1u', 165.1, 36.83, fp=C0603, nets={1: 'CLL', 2: 'GND'}); d.P('GND', 165.1, 40.64)
    d.W((157.48, 33.02), (165.1, 33.02))
    d.W((139.7, 33.02), (144.78, 33.02)); d.L('CLH', 144.78, 33.02, 0)
    d.W((165.1, 33.02), (167.64, 33.02)); d.L('CLL', 167.64, 33.02, 0)
    # ---------------- alfa sit, BUF802 (obr. 8-1 DS BUF802)
    d.W((124.46, y0), (133.35, y0))
    d.S(R, 'R{n}91', '800k 0.1%', 129.54, 68.58, fp=R1206, nets={1: 'DIV', 2: 'ALPHA'}, rp=LEFT[0], vp=LEFT[1])
    d.S(R, 'R{n}92', '200k 0.1%', 129.54, 76.2, fp=R0603, nets={1: 'ALPHA', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1])
    d.P('GND', 129.54, 80.01)
    d.W((129.54, y0), (129.54, 64.77))
    d.S(R, 'R{n}81', '33R', 137.16, y0, rot=90, fp=R0402, nets={1: 'DIV', 2: 'C1'}, rp=BELOW[0], vp=BELOW[1])
    d.S(C, 'C{n}81', '330p C0G', 148.59, y0, rot=90, fp=C0402, nets={1: 'C1', 2: 'BIN'}, rp=BELOW[0], vp=BELOW[1])
    d.W((140.97, y0), (144.78, y0)); d.W((152.4, y0), (162.56, y0))
    d.S(R, 'R{n}82', '10M', 158.75, 55.88, rot=90, fp=R0603, nets={1: 'BIN', 2: 'BIAS'}, rp=(-6.0, -0.6, 'right'), vp=(-6.0, 1.6, 'right'))
    d.W((154.94, 55.88), (154.94, y0)); d.W((162.56, 55.88), (162.56, 58.42))
    d.S('Amplifier_Buffer:BUF802', 'U{n}01', 'BUF802RGT', 175.26, y0, fp='Package_DFN_QFN:VQFN-16-1EP_3x3mm_P0.5mm_EP1.68x1.68mm',
        nets={1: 'VP', 12: 'VP', 2: 'BIN', 3: 'BIAS', 4: 'AUX', 5: 'VN', 8: 'VN', 10: 'VN', 6: 'VN', 17: 'VN', 7: 'RB', 11: 'BUF', 14: 'CLL', 15: 'CLH'},
        rp=(5.0, -12.5), vp=(5.0, -10.0))
    d.W((162.56, 53.34), (161.29, 53.34), (161.29, 48.26)); d.L('CLH', 161.29, 48.26, 90)
    d.W((162.56, 68.58), (161.29, 68.58), (161.29, 73.66)); d.L('CLL', 161.29, 73.66, 270)
    d.W((170.18, 50.8), (170.18, 45.72)); d.W((172.72, 50.8), (172.72, 45.72)); d.W((170.18, 45.72), (172.72, 45.72))
    d.W((170.18, 45.72), (170.18, 43.18)); d.H('VP', 170.18, 43.18, 90, 'passive')
    for xx in (170.18, 172.72, 175.26, 177.8):
        d.W((xx, 71.12), (xx, 76.2))
    d.W((170.18, 76.2), (177.8, 76.2)); d.W((170.18, 76.2), (170.18, 78.74)); d.H('VN', 170.18, 78.74, 270, 'passive')
    d.S(R, 'R{n}84', '35k7', 180.34, 74.93, fp=R0603, nets={1: 'RB', 2: 'VN'}, note='R_Bias, low Iq')
    d.W((180.34, 78.74), (177.8, 78.74), (177.8, 76.2))
    d.T(165.1, 86.36, 'PAD BUF802 izolovany -> VN', 1.0)
    # ---------------- OPA140 (presna cesta)
    d.S('Amplifier_Operational:OPA188xxDBV', 'U{n}02', 'OPA140AIDBV', 144.78, 88.9, fp='Package_TO_SOT_SMD:SOT-23-5',
        nets={3: 'ALPHA', 4: 'BETA', 1: 'OPO', 5: 'VP', 2: 'VN'}, rp=(4.0, 7.0), vp=(4.0, 9.5))
    d.W((129.54, 72.39), (133.35, 72.39), (133.35, 86.36), (137.16, 86.36))
    d.W((142.24, 81.28), (142.24, 78.74)); d.H('VP', 142.24, 78.74, 90, 'passive')
    d.W((142.24, 96.52), (142.24, 99.06)); d.H('VN', 142.24, 99.06, 270, 'passive')
    d.W((152.4, 88.9), (157.48, 88.9))
    d.S(R, 'R{n}83', '2k', 157.48, 85.09, fp=R0603, nets={1: 'AUX', 2: 'OPO'})
    d.W((157.48, 81.28), (157.48, 63.5), (162.56, 63.5))
    d.W((157.48, 73.66), (152.4, 73.66))
    d.S(C, 'C{n}83', '100p', 152.4, 77.47, fp=C0603, nets={1: 'AUX', 2: 'GND'}, note='C0G', rp=LEFT[0], vp=LEFT[1]); d.P('GND', 152.4, 81.28)
    # ---------------- beta sit
    d.W((187.96, y0), (190.5, y0)); d.W((190.5, y0), (190.5, 127.0))
    d.S(R, 'R{n}85', '80k6', 186.69, 116.84, rot=90, fp=R0603, nets={1: 'BETA', 2: 'BUF'})
    d.S(C, 'C{n}85', '56p C0G', 186.69, 127.0, rot=90, fp=C0603, nets={1: 'BETA', 2: 'BUF'}, note='CF', rp=BELOW[0], vp=BELOW[1])
    d.W((182.88, 116.84), (182.88, 127.0)); d.W((182.88, 116.84), (133.35, 116.84), (133.35, 91.44), (137.16, 91.44))
    d.S(R, 'R{n}86', '20k5', 177.8, 120.65, fp=R0603, nets={1: 'BETA', 2: 'RV'}, rp=LEFT[0], vp=LEFT[1])
    d.S('Device:R_Potentiometer_Trim', 'RV{n}81', '1k', 177.8, 128.27, nets={1: 'RV', 2: 'GND', 3: 'GND'}, note='doladeni zisku NF',
        rp=LEFT[0], vp=LEFT[1])
    d.W((181.61, 128.27), (181.61, 132.08), (177.8, 132.08)); d.P('GND', 177.8, 132.08)
    d.T(127.0, 139.7, 'Kompozitni smycka BUF802 + OPA140 (obr. 8-1 DS BUF802):', 1.27, True)
    d.T(127.0, 143.51, 'alfa = 200k / 1M = 0,2 = beta = (20k5 + RV) / (80k6 + 20k5 + RV); zisk ~0,96', 1.27)
    # ---------------- blokovani +-5 V
    d.T(200.66, 20.32, 'Blokovani BUF802, OPA140', 1.27)
    for i, (ref, net) in enumerate((('C{n}93', 'VP'), ('C{n}95', 'VP'), ('C{n}94', 'VN'), ('C{n}96', 'VN'))):
        x = 203.2 + i * 10.16
        d.H(net, x, 27.94, 90, 'passive'); d.W((x, 27.94), (x, 30.48))
        d.S(C, ref, '100n', x, 34.29, fp=C0402, nets={1: net, 2: 'GND'}); d.P('GND', x, 38.1)
    # ---------------- detektor urovne LT5537
    d.W((190.5, y0), (246.38, y0))
    d.S(R, 'R7{d}1', '953R', 198.12, 68.58, fp=R0603, nets={1: 'BUF', 2: 'TAP'}, rp=LEFT[0], vp=LEFT[1])
    d.W((198.12, y0), (198.12, 64.77))
    d.S(R, 'R7{d}2', '49R9', 198.12, 76.2, fp=R0603, nets={1: 'TAP', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1])
    d.P('GND', 198.12, 80.01)
    d.W((198.12, 72.39), (205.74, 72.39))
    d.S(C, 'C7{d}1', '47n', 209.55, 72.39, rot=90, fp=C0402, nets={1: 'TAP', 2: 'DIN'})
    d.W((213.36, 72.39), (213.36, 86.36))
    d.S('vstup:LT5537', 'U70{u}', 'LT5537EDDB', 226.06, 88.9, fp='Package_DFN_QFN:DFN-8-1EP_3x2mm_P0.5mm_EP1.75x1.45mm',
        nets={2: 'DIN', 3: 'DM', 1: 'EN', 6: '+3V3_D', 8: 'DET', 4: 'CP', 5: 'CM', 7: 'GND', 9: 'GND'}, rp=(-17.0, 15.0), vp=(-17.0, 17.3))
    d.W((213.36, 91.44), (208.28, 91.44))
    d.S(C, 'C7{d}2', '47n', 208.28, 95.25, fp=C0402, nets={1: 'DM', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 208.28, 99.06)
    d.S(R, 'R7{d}5', '10k', 220.98, 72.39, fp=R0402, nets={1: '+3V3_D', 2: 'EN'}, rp=LEFT[0], vp=LEFT[1])
    d.P('+3V3_D', 220.98, 68.58)
    d.W((228.6, 76.2), (228.6, 73.66)); d.P('+3V3_D', 228.6, 73.66); d.W((228.6, 73.66), (236.22, 73.66))
    d.S(C, 'C7{d}4', '100n', 236.22, 77.47, fp=C0402, nets={1: '+3V3_D', 2: 'GND'}); d.P('GND', 236.22, 81.28)
    d.W((220.98, 101.6), (220.98, 104.14)); d.W((228.6, 101.6), (228.6, 104.14))
    d.S(C, 'C7{d}3', '2u2', 224.79, 104.14, rot=90, fp=C0603, nets={1: 'CP', 2: 'CM'}, rp=BELOW[0], vp=BELOW[1])
    d.W((231.14, 101.6), (231.14, 104.14)); d.P('GND', 231.14, 104.14)
    d.W((238.76, 88.9), (251.46, 88.9)); d.H('DET', 251.46, 88.9, 0, 'output')
    d.S(R, 'R7{d}3', '33k', 243.84, 92.71, fp=R0603, nets={1: 'DET', 2: 'GND'}, note='20 mV/dB'); d.P('GND', 243.84, 96.52)
    d.T(198.12, 116.84, 'Detektor urovne LT5537 (navrh 4 tab. 3 DS: od 2,8 kHz),', 1.27)
    d.T(198.12, 120.65, '20 mV/dB; odbocka 953R / 49R9 z vystupu bufferu; DET -> ADS1115', 1.27)
    # ---------------- filtr 97 kHz a vystup ke komparatoru
    d.S(R, 'R{n}08', '49R9', 250.19, y0, rot=90, fp=R0402, nets={1: 'BUF', 2: 'CMP'}, note='trvale v serii, tlumi zakmity')
    d.W((254.0, y0), (270.51, y0)); d.H('CMP', 270.51, y0, 0, 'output')
    d.S(RL, 'K{n}05', 'G6K-2F-Y', 257.81, 63.5, mirror='x', unit=2, nets={3: 'CMP', 2: '', 4: 'FLT'}, rp=(4.0, 3.0, 'left'), vp=(0, 0, None))
    d.S(C, 'C{n}08', '33n C0G 50V', 252.73, 77.47, fp=C0805, nets={1: 'FLT', 2: 'GND'}); d.P('GND', 252.73, 81.28)
    d.W((252.73, 68.58), (252.73, 73.66))
    d.T(246.38, 50.8, 'Filtr 97 kHz', 1.27)
    d.T(256.54, 88.9, '49R9 x 33n', 1.0)
    # ---------------- civky rele (budice na listu Rizeni)
    d.T(15.24, 151.13, 'Civky rele G6K-2F-Y (237 Ohm, 21 mA z +5V4); budic TBD62083 na listu Rizeni', 1.27, True)
    for i, (ref, h) in enumerate((('K{n}06', 'K_CAL'), ('K{n}01', 'K_AC'), ('K{n}02', 'K_50'), ('K{n}04', 'K_X1'), ('K{n}05', 'K_FLT'))):
        x = 25.4 + i * 20.32
        d.S(RL, ref, 'G6K-2F-Y', x, 167.64, unit=1, nets={1: '+5V4', 8: h})
        d.P('+5V4', x, 160.02)
        d.W((x, 175.26), (x, 177.8)); d.H(h, x, 177.8, 270, 'input')
    d.T(132.08, 160.02, 'Nepouzite kontakty:', 1.0)
    d.S(RL, 'K{n}06', 'G6K-2F-Y', 137.16, 170.18, unit=3, nets={}, rp=(0, -3.2, None), vp=(0, 0, None))
    d.S(RL, 'K{n}05', 'G6K-2F-Y', 157.48, 170.18, unit=3, nets={}, rp=(0, -3.2, None), vp=(0, 0, None))
    return d
