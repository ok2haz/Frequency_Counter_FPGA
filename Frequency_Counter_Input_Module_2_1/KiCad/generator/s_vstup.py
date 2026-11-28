# List "Vstup" (pouzit 2x: kanal A = 1xx, kanal B = 2xx).
# Rozvrzeni (stabni kultura, revize 2026-11-28):
#   radek 1 (y0)  hlavni signalova cesta zleva doprava: BNC -> K_CAL -> AC/DC -> 50 Ohm -> /10 -> BUF802 -> filtr -> CMP
#   radek 2       civky rele (vlevo), blokovani, kompozitni smycka (beta), clampy, detektor LT5537 (vpravo)
#   kontakty rele kresleny u funkce, kterou spinaji; civky pohromade; kladne napajeni nahoru, zaporne a zem dolu.
from kdraw import Doc

R, C, L, RL = 'Device:R', 'Device:C', 'Device:L', 'vstup:G6K-2F-Y'
R0402, R0603, R1206, R2512 = 'Resistor_SMD:R_0402_1005Metric', 'Resistor_SMD:R_0603_1608Metric', 'Resistor_SMD:R_1206_3216Metric', 'Resistor_SMD:R_2512_6332Metric'
C0402, C0603, C0805, C1206 = 'Capacitor_SMD:C_0402_1005Metric', 'Capacitor_SMD:C_0603_1608Metric', 'Capacitor_SMD:C_0805_2012Metric', 'Capacitor_SMD:C_1206_3216Metric'
HIER = ['CAL', 'K_CAL', 'K_AC', 'K_50', 'K_X1', 'K_FLT', 'VP', 'VN', 'CMP', 'DET']
# polohy poli (dx, dy, zarovnani) vuci stredu soucastky
RIGHT = (2.0, -0.9, 'left'), (2.0, 1.6, 'left')          # svisla soucastka, texty vpravo
LEFT = (-2.0, -0.9, 'right'), (-2.0, 1.6, 'right')       # svisla soucastka, texty vlevo
ABOVE = (0, -4.6, None), (0, -2.3, None)                 # vodorovna soucastka, texty nad
BELOW = (0, 3.0, None), (0, 5.3, None)                   # vodorovna soucastka, texty pod
CT_R = (-1.3, -3.4, None), (0, 0, None)                  # kontakt rele: reference nad nim, hodnota skryta


def build():
    d = Doc('vstup.kicad_sch', 'Vstupni cesta kanalu (A, B)', comment='List pouzit 2x: kanal A = soucastky 1xx, kanal B = 2xx; rele v klidu = bezpecny stav')
    y0 = 50.8
    d.T(15.24, 15.24, 'Vstup kanalu (rele bez proudu = BNC, DC, 1 MOhm, /10)', 1.8, True)

    # ---------------- BNC, prizpusobeni, K_CAL (vyber BNC / kalibracni signal)
    d.S('Connector:Conn_Coaxial', 'J{n}01', 'BNC 50R', 20.32, y0, mirror=True, nets={1: 'BNC', 2: 'GND'}, rp=(-1.3, -4.6, None), vp=(-1.3, -2.3, None))
    d.P('GND', 20.32, y0 + 5.08)
    d.W((25.4, y0), (29.21, y0))
    d.S(L, 'L{n}01', '0R / L', 33.02, y0, rot=90, fp='Inductor_SMD:L_0402_1005Metric', nets={1: 'BNC', 2: 'IN0'},
        note='doladeni prizpusobeni u BNC', rp=ABOVE[0], vp=ABOVE[1])
    d.W((36.83, y0), (43.18, y0))
    # K{n}06B: P (vpravo) = IN, O (vlevo nahore, klid) = IN0 z BNC, S (vlevo dole) = CAL
    d.S(RL, 'K{n}06', 'G6K-2F-Y', 48.26, y0 + 5.08, rot=90, unit=2, nets={3: 'IN', 2: 'IN0', 4: 'CAL'}, rp=(1.3, 4.0, 'left'), vp=(0, 0, None))
    d.W((43.18, y0 + 10.16), (43.18, y0 + 15.24)); d.H('CAL', 43.18, y0 + 15.24, 270)
    d.W((50.8, y0 + 5.08), (58.42, y0 + 5.08))

    # ---------------- AC/DC: C{n}01 || C{n}09, premostene dvema kontakty K{n}01 (klid = DC)
    xl, xr = 58.42, 83.82
    d.T(58.42, 17.78, 'AC/DC (klid = DC)', 1.27)
    d.W((xl, 25.4), (xl, y0 + 10.16)); d.W((xr, 20.32), (xr, y0)); d.W((xr - 2.54, y0), (xr - 2.54, y0 + 10.16))
    d.S(C, 'C{n}01', '1u X7R 100V', 71.12, y0, rot=90, fp=C1206, nets={1: 'IN', 2: 'DC'}, rp=ABOVE[0], vp=ABOVE[1])
    d.S(C, 'C{n}09', '1n C0G 100V', 71.12, y0 + 10.16, rot=90, fp=C0603, nets={1: 'IN', 2: 'DC'}, rp=BELOW[0], vp=BELOW[1])
    d.W((xl, y0), (67.31, y0)); d.W((74.93, y0), (xr, y0))
    d.W((xl, y0 + 10.16), (67.31, y0 + 10.16)); d.W((74.93, y0 + 10.16), (xr - 2.54, y0 + 10.16))
    for unit, yr in ((2, 38.1), (3, 25.4)):
        # rot 270 + zrcadleni x: P vlevo, O vpravo nahore, S vpravo dole
        nets = {3: 'IN', 2: 'DC', 4: ''} if unit == 2 else {6: 'IN', 7: 'DC', 5: ''}
        d.S(RL, 'K{n}01', 'G6K-2F-Y', 60.96, yr, rot=270, mirror='x', unit=unit, nets=nets, rp=(4.0, -0.4, 'left'), vp=(0, 0, None))
        d.W((66.04, yr - 5.08), (xr, yr - 5.08))

    # ---------------- zakonceni 50 Ohm: K{n}02B, K{n}02C -> 2x 100R 1W
    d.W((xr, y0), (127.0, y0))
    d.S(RL, 'K{n}02', 'G6K-2F-Y', 91.44, y0 + 7.62, rot=180, unit=2, nets={3: 'DC', 2: '', 4: 'T50'}, rp=(2.0, 0.6, 'left'), vp=(0, 0, None))
    d.S(RL, 'K{n}02', 'G6K-2F-Y', 111.76, y0 + 7.62, rot=180, mirror='y', unit=3, nets={6: 'DC', 7: '', 5: 'T50'}, rp=(2.0, 0.6, 'left'), vp=(0, 0, None))
    d.W((91.44, y0), (91.44, y0 + 5.08)); d.W((111.76, y0), (111.76, y0 + 5.08))
    d.W((96.52, y0 + 12.7), (106.68, y0 + 12.7))
    d.S(R, 'R{n}01', '100R 1W', 96.52, 71.12, fp=R2512, nets={1: 'T50', 2: 'GND'}, note='1 %, 2512', rp=LEFT[0], vp=LEFT[1]); d.P('GND', 96.52, 74.93)
    d.S(R, 'R{n}02', '100R 1W', 106.68, 71.12, fp=R2512, nets={1: 'T50', 2: 'GND'}, note='1 %, 2512', rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 106.68, 74.93)
    d.W((96.52, y0 + 12.7), (96.52, 67.31)); d.W((106.68, y0 + 12.7), (106.68, 67.31))
    d.T(91.44, 83.82, '50 Ohm, 2 W', 1.27)

    # ---------------- delic /10: R{n}06 || C{n}06 || CT{n}06, premosteni K{n}04B (sepnuto = x1), dolni vetev pres K{n}04C
    xl, xr = 127.0, 152.4
    d.T(119.38, 25.4, '/10 (klid), x1 (sepnuto)', 1.27)
    d.W((xl, 40.64), (xl, y0)); d.W((xl + 2.54, y0), (xl + 2.54, 76.2)); d.W((xr, y0), (xr, 88.9))
    d.S(R, 'R{n}06', '900k 0.1%', 139.7, y0, rot=90, fp=R1206, nets={1: 'DC', 2: 'DIV'}, rp=BELOW[0], vp=BELOW[1])
    d.S(C, 'C{n}06', '2p2 C0G', 139.7, 63.5, rot=90, fp=C0603, nets={1: 'DC', 2: 'DIV'}, rp=BELOW[0], vp=BELOW[1])
    d.S('Device:C_Trim', 'CT{n}06', '1-5p', 139.7, 76.2, rot=90, nets={1: 'DC', 2: 'DIV'}, note='kompenzace /10', rp=BELOW[0], vp=BELOW[1])
    d.W((xl, y0), (135.89, y0)); d.W((143.51, y0), (xr, y0))
    for yy in (63.5, 76.2):
        d.W((xl + 2.54, yy), (135.89, yy)); d.W((143.51, yy), (xr, yy))
    d.S(RL, 'K{n}04', 'G6K-2F-Y', 129.54, 40.64, rot=270, mirror='x', unit=2, nets={3: 'DC', 2: '', 4: 'DIV'}, rp=(-3.0, -4.0, 'left'), vp=(0, 0, None))
    d.W((134.62, 45.72), (xr - 2.54, 45.72), (xr - 2.54, y0))
    d.S(RL, 'K{n}04', 'G6K-2F-Y', 149.86, 88.9, rot=90, unit=3, nets={6: 'DIV', 7: 'BOT', 5: ''}, rp=(-1.3, 7.0, 'left'), vp=(0, 0, None))
    d.W((144.78, 83.82), (116.84, 83.82))
    d.S(R, 'R{n}07', '111k 0.1%', 134.62, 91.44, fp=R0603, nets={1: 'BOT', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 134.62, 95.25)
    d.S(C, 'C{n}07', '33p C0G', 116.84, 91.44, fp=C0603, nets={1: 'BOT', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 116.84, 95.25)
    d.W((134.62, 83.82), (134.62, 87.63)); d.W((116.84, 83.82), (116.84, 87.63))

    # ---------------- alfa: R{n}91 / R{n}92 z uzlu DIV do + OPA140
    d.W((xr, y0), (168.91, y0))
    d.S(R, 'R{n}91', '800k 0.1%', 157.48, 69.85, fp=R1206, nets={1: 'DIV', 2: 'ALPHA'}, rp=RIGHT[0], vp=RIGHT[1])
    d.S(R, 'R{n}92', '200k 0.1%', 157.48, 85.09, fp=R0603, nets={1: 'ALPHA', 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 157.48, 88.9)
    d.W((157.48, y0), (157.48, 66.04)); d.W((157.48, 73.66), (157.48, 81.28))
    d.W((157.48, 78.74), (172.72, 78.74))

    # ---------------- vazba do BUF802: R{n}81, C{n}81, R{n}82 (IN_BIAS)
    d.S(R, 'R{n}81', '33R', 172.72, y0, rot=90, fp=R0402, nets={1: 'DIV', 2: 'C1'}, rp=ABOVE[0], vp=ABOVE[1])
    d.W((176.53, y0), (181.61, y0))
    d.S(C, 'C{n}81', '330p C0G', 185.42, y0, rot=90, fp=C0402, nets={1: 'C1', 2: 'BIN'}, rp=BELOW[0], vp=BELOW[1])
    d.W((189.23, y0), (200.66, y0))
    d.S(R, 'R{n}82', '10M', 194.31, 48.26, rot=90, fp=R0603, nets={1: 'BIN', 2: 'BIAS'}, rp=ABOVE[0], vp=ABOVE[1])
    d.W((190.5, 48.26), (190.5, y0)); d.W((198.12, 48.26), (200.66, 48.26))

    # ---------------- BUF802 (obr. 8-1 DS)
    d.S('Amplifier_Buffer:BUF802', 'U{n}01', 'BUF802RGT', 213.36, y0, fp='Package_DFN_QFN:VQFN-16-1EP_3x3mm_P0.5mm_EP1.68x1.68mm',
        nets={1: 'VP', 12: 'VP', 2: 'BIN', 3: 'BIAS', 4: 'AUX', 5: 'VN', 8: 'VN', 10: 'VN', 6: 'VN', 17: 'VN', 7: 'RB', 11: 'BUF', 14: 'CLL', 15: 'CLH'},
        rp=(7.0, -12.0, 'left'), vp=(7.0, -9.5, 'left'))
    d.W((208.28, 40.64), (208.28, 38.1)); d.W((210.82, 40.64), (210.82, 38.1)); d.W((208.28, 38.1), (210.82, 38.1))
    d.W((208.28, 38.1), (208.28, 35.56)); d.H('VP', 208.28, 35.56, 90, 'passive')
    d.W((200.66, 43.18), (199.39, 43.18), (199.39, 38.1)); d.L('CLH', 199.39, 38.1, 90)
    d.W((200.66, 58.42), (199.39, 58.42), (199.39, 60.96)); d.L('CLL', 199.39, 60.96, 270)
    for xx in (208.28, 210.82, 213.36, 215.9):
        d.W((xx, 60.96), (xx, 63.5))
    d.W((208.28, 63.5), (215.9, 63.5)); d.W((208.28, 63.5), (208.28, 66.04)); d.H('VN', 208.28, 66.04, 270, 'passive')
    d.S(R, 'R{n}84', '35k7', 218.44, 66.04, fp=R0603, nets={1: 'RB', 2: 'VN'}, note='R_Bias, low Iq', rp=RIGHT[0], vp=RIGHT[1])
    d.W((218.44, 60.96), (218.44, 62.23)); d.W((218.44, 69.85), (218.44, 72.39)); d.H('VN', 218.44, 72.39, 270, 'passive')
    d.T(200.66, 86.36, 'PAD BUF802 izolovany -> VN', 1.0)

    # ---------------- OPA140: presna cesta (AUX)
    d.S('Amplifier_Operational:OPA188xxDBV', 'U{n}02', 'OPA140AIDBV', 180.34, 81.28, fp='Package_TO_SOT_SMD:SOT-23-5',
        nets={3: 'ALPHA', 4: 'BETA', 1: 'OPO', 5: 'VP', 2: 'VN'}, rp=(4.5, 4.6, 'left'), vp=(4.5, 7.0, 'left'))
    d.W((177.8, 73.66), (177.8, 71.12)); d.H('VP', 177.8, 71.12, 90, 'passive')
    d.W((177.8, 88.9), (177.8, 91.44)); d.H('VN', 177.8, 91.44, 270, 'passive')
    d.W((200.66, 53.34), (191.77, 53.34), (191.77, 66.04))
    d.S(R, 'R{n}83', '2k', 191.77, 69.85, fp=R0603, nets={1: 'AUX', 2: 'OPO'}, rp=RIGHT[0], vp=RIGHT[1])
    d.W((187.96, 81.28), (191.77, 81.28), (191.77, 73.66))
    d.W((191.77, 59.69), (185.42, 59.69))
    d.S(C, 'C{n}83', '100p', 185.42, 63.5, fp=C0603, nets={1: 'AUX', 2: 'GND'}, note='C0G', rp=LEFT[0], vp=LEFT[1]); d.P('GND', 185.42, 67.31)

    # ---------------- beta: R{n}85 || C{n}85 z vystupu BUF802, R{n}86 + RV{n}81 k zemi
    d.W((172.72, 83.82), (170.18, 83.82), (170.18, 111.76))
    d.S(R, 'R{n}85', '80k6', 177.8, 101.6, rot=90, fp=R0603, nets={1: 'BETA', 2: 'BUF'}, rp=ABOVE[0], vp=ABOVE[1])
    d.S(C, 'C{n}85', '56p C0G', 177.8, 111.76, rot=90, fp=C0603, nets={1: 'BETA', 2: 'BUF'}, note='CF', rp=BELOW[0], vp=BELOW[1])
    d.W((170.18, 101.6), (173.99, 101.6)); d.W((170.18, 111.76), (173.99, 111.76))
    d.W((181.61, 101.6), (228.6, 101.6)); d.W((181.61, 111.76), (186.69, 111.76), (186.69, 101.6))
    d.W((170.18, 111.76), (170.18, 118.11))
    d.S(R, 'R{n}86', '20k5', 170.18, 121.92, fp=R0603, nets={1: 'BETA', 2: 'RV'}, rp=RIGHT[0], vp=RIGHT[1])
    d.W((170.18, 125.73), (170.18, 129.54))
    d.S('Device:R_Potentiometer_Trim', 'RV{n}81', '1k', 170.18, 133.35, nets={1: 'RV', 2: 'GND', 3: 'GND'}, note='doladeni zisku NF',
        rp=LEFT[0], vp=LEFT[1])
    d.W((173.99, 133.35), (173.99, 137.16), (170.18, 137.16)); d.P('GND', 170.18, 137.16)
    d.T(15.24, 147.32, 'Kompozitni smycka BUF802 + OPA140 (obr. 8-1 DS BUF802):', 1.27, True)
    d.T(15.24, 151.13, 'alfa = 200k / 1M = 0,2 = beta = (20k5 + RV) / (80k6 + 20k5 + RV); zisk ~0,96', 1.27)

    # ---------------- vystup BUF802: odbocka NF (x 228,6), detektor (x 233,68), R{n}08 + filtr 97 kHz -> CMP
    d.W((226.06, y0), (240.03, y0)); d.W((228.6, y0), (228.6, 101.6))
    d.S(R, 'R{n}08', '49R9', 243.84, y0, rot=90, fp=R0402, nets={1: 'BUF', 2: 'CMP'}, note='trvale v serii, tlumi zakmity', rp=ABOVE[0], vp=ABOVE[1])
    d.W((247.65, y0), (271.78, y0)); d.H('CMP', 271.78, y0, 0, 'output')
    d.S(RL, 'K{n}05', 'G6K-2F-Y', 256.54, y0 + 7.62, rot=180, unit=2, nets={3: 'CMP', 2: '', 4: 'FLT'}, rp=(-7.5, 0.6, 'left'), vp=(0, 0, None))
    d.W((256.54, y0), (256.54, y0 + 5.08)); d.W((261.62, y0 + 12.7), (261.62, 67.31))
    d.S(C, 'C{n}08', '33n C0G 50V', 261.62, 71.12, fp=C0805, nets={1: 'FLT', 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 261.62, 74.93)
    d.T(246.38, 86.36, 'Filtr 97 kHz (49R9 x 33n)', 1.27)

    # ---------------- detektor urovne LT5537 (navrh 4, tab. 3 DS)
    d.W((233.68, y0), (233.68, 105.41))
    d.S(R, 'R7{d}1', '953R', 233.68, 109.22, fp=R0603, nets={1: 'BUF', 2: 'TAP'}, rp=LEFT[0], vp=LEFT[1])
    d.S(R, 'R7{d}2', '49R9', 233.68, 121.92, fp=R0603, nets={1: 'TAP', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 233.68, 125.73)
    d.W((233.68, 113.03), (233.68, 118.11)); d.W((233.68, 115.57), (236.22, 115.57))
    d.S(C, 'C7{d}1', '47n', 240.03, 115.57, rot=90, fp=C0402, nets={1: 'TAP', 2: 'DIN'}, rp=ABOVE[0], vp=ABOVE[1])
    d.W((243.84, 115.57), (246.38, 115.57))
    d.S('vstup:LT5537', 'U70{u}', 'LT5537EDDB', 259.08, 118.11, fp='Package_DFN_QFN:DFN-8-1EP_3x2mm_P0.5mm_EP1.75x1.45mm',
        nets={2: 'DIN', 3: 'DM', 1: 'EN', 6: '+3V3_D', 8: 'DET', 4: 'CP', 5: 'CM', 7: 'GND', 9: 'GND'}, rp=(9.0, 14.0, 'left'), vp=(9.0, 16.5, 'left'))
    d.W((246.38, 120.65), (243.84, 120.65), (243.84, 121.92))
    d.S(C, 'C7{d}2', '47n', 243.84, 125.73, fp=C0402, nets={1: 'DM', 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 243.84, 129.54)
    d.S(R, 'R7{d}5', '10k', 254.0, 99.06, fp=R0402, nets={1: '+3V3_D', 2: 'EN'}, rp=LEFT[0], vp=LEFT[1]); d.P('+3V3_D', 254.0, 95.25)
    d.W((254.0, 102.87), (254.0, 105.41))
    d.W((261.62, 105.41), (261.62, 101.6)); d.P('+3V3_D', 261.62, 101.6); d.W((261.62, 101.6), (276.86, 101.6))
    d.S(C, 'C7{d}4', '100n', 276.86, 105.41, fp=C0402, nets={1: '+3V3_D', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 276.86, 109.22)
    d.W((254.0, 130.81), (254.0, 134.62)); d.W((261.62, 130.81), (261.62, 134.62))
    d.S(C, 'C7{d}3', '2u2', 257.81, 134.62, rot=90, fp=C0603, nets={1: 'CP', 2: 'CM'}, rp=BELOW[0], vp=BELOW[1])
    d.P('GND', 264.16, 130.81)
    d.W((271.78, 118.11), (276.86, 118.11)); d.H('DET', 276.86, 118.11, 0, 'output')
    d.W((274.32, 118.11), (274.32, 119.38))
    d.S(R, 'R7{d}3', '33k', 274.32, 123.19, fp=R0603, nets={1: 'DET', 2: 'GND'}, note='20 mV/dB', rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 274.32, 127.0)
    d.T(231.14, 144.78, 'Detektor LT5537 (navrh 4, tab. 3 DS, od 2,8 kHz)', 1.0)
    d.T(231.14, 147.32, '20 mV/dB; odbocka 953R / 49R9 z vystupu bufferu', 1.0)
    d.T(231.14, 149.86, 'DET -> ADS1115 na listu Rizeni', 1.0)

    # ---------------- clampy BUF802 (CLH +1,16 V, CLL -1,16 V) [navrh]
    d.T(193.04, 110.49, 'Clamp BUF802 +-1,16 V [navrh]', 1.27)
    d.H('VP', 203.2, 114.3, 90, 'passive'); d.W((203.2, 114.3), (203.2, 115.57))
    d.S(R, 'R{n}87', '3k3', 203.2, 119.38, fp=R0603, nets={1: 'VP', 2: 'CLH'}, note='[navrh] CLH +1,16 V', rp=LEFT[0], vp=LEFT[1])
    d.S(R, 'R{n}88', '1k', 203.2, 127, fp=R0603, nets={1: 'CLH', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 203.2, 130.81)
    d.W((203.2, 123.19), (215.9, 123.19)); d.L('CLH', 208.28, 123.19, 0)
    d.S(C, 'C{n}87', '1u', 215.9, 127, fp=C0603, nets={1: 'CLH', 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 215.9, 130.81)
    d.S(R, 'R{n}90', '1k', 203.2, 148.59, fp=R0603, nets={1: 'CLL', 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 203.2, 152.4)
    d.W((195.58, 144.78), (215.9, 144.78)); d.L('CLL', 208.28, 144.78, 0)
    d.S(C, 'C{n}89', '1u', 215.9, 148.59, fp=C0603, nets={1: 'CLL', 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 215.9, 152.4)
    d.S(R, 'R{n}89', '3k3', 191.77, 144.78, rot=90, fp=R0603, nets={1: 'VN', 2: 'CLL'}, note='[navrh] CLL -1,16 V', rp=ABOVE[0], vp=ABOVE[1])
    d.W((187.96, 144.78), (187.96, 147.32)); d.H('VN', 187.96, 147.32, 270, 'passive')

    # ---------------- blokovani +-5 V (dvojice VP / GND / VN)
    d.T(119.38, 106.68, 'Blokovani BUF802, OPA140', 1.27)
    for i, (cp, cn) in enumerate((('C{n}93', 'C{n}94'), ('C{n}95', 'C{n}96'))):
        x = 129.54 + i * 17.78
        d.H('VP', x, 110.49, 90, 'passive'); d.W((x, 110.49), (x, 111.76))
        d.S(C, cp, '100n', x, 115.57, fp=C0402, nets={1: 'VP', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1])
        d.W((x, 119.38), (x, 120.65)); d.W((x, 119.38), (x + 5.08, 119.38)); d.P('GND', x + 5.08, 119.38)
        d.S(C, cn, '100n', x, 124.46, fp=C0402, nets={1: 'GND', 2: 'VN'}, rp=LEFT[0], vp=LEFT[1])
        d.W((x, 128.27), (x, 130.81)); d.H('VN', x, 130.81, 270, 'passive')

    # ---------------- civky rele (budic TBD62083 na listu Rizeni)
    d.T(15.24, 88.9, 'Civky rele G6K-2F-Y (237 Ohm, 21 mA z +5V4); budic TBD62083 na listu Rizeni', 1.27, True)
    for i, (ref, h) in enumerate((('K{n}06', 'K_CAL'), ('K{n}01', 'K_AC'), ('K{n}02', 'K_50'), ('K{n}04', 'K_X1'), ('K{n}05', 'K_FLT'))):
        x = 22.86 + i * 17.78
        d.S(RL, ref, 'G6K-2F-Y', x, 101.6, unit=1, nets={1: '+5V4', 8: h}, rp=(3.2, -0.6, 'left'), vp=(3.2, 1.9, 'left'))
        d.P('+5V4', x, 96.52)
        d.W((x, 106.68), (x, 109.22)); d.H(h, x, 109.22, 270, 'input')
    d.T(15.24, 124.46, 'Nepouzite kontakty:', 1.0)
    d.S(RL, 'K{n}06', 'G6K-2F-Y', 25.4, 132.08, unit=3, nets={}, rp=(-6.5, 1.3, 'right'), vp=(0, 0, None))
    d.S(RL, 'K{n}05', 'G6K-2F-Y', 50.8, 132.08, unit=3, nets={}, rp=(-6.5, 1.3, 'right'), vp=(0, 0, None))
    return d
