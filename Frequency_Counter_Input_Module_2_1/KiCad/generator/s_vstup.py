# List "Vstup" (pouzit 2x: kanal A = 1xx, kanal B = 2xx).
# Rozvrzeni (stabni kultura, revize 2026-11-28):
#   radek 1 (y0)  hlavni signalova cesta zleva doprava: BNC -> K_CAL -> AC/DC -> 50 Ohm -> /10 -> BUF802 -> filtr -> CMP
#   radek 2       civky rele (vlevo), blokovani, kompozitni smycka (beta), clampy, detektor AD8307 (vpravo)
#   kontakty rele kresleny u funkce, kterou spinaji; civky pohromade; kladne napajeni nahoru, zaporne a zem dolu.
# Napajeni kanalu: hier. navesti +5V_X / -5V_X (list ma 2 instance, napajeci symbol nejde menit podle instance);
#   v korenu se mapuji na +5V_A / -5V_A a +5V_B / -5V_B (DEC-41 baze KiCAD_AI_check).
from kdraw import Doc

R, C, L, RL = 'Device:R', 'Device:C', 'Device:L', 'vstup:G6K-2F-Y'
R0402, R0603, R1206, R2512 = 'Resistor_SMD:R_0402_1005Metric', 'Resistor_SMD:R_0603_1608Metric', 'Resistor_SMD:R_1206_3216Metric', 'Resistor_SMD:R_2512_6332Metric'
C0402, C0603, C0805, C1206 = 'Capacitor_SMD:C_0402_1005Metric', 'Capacitor_SMD:C_0603_1608Metric', 'Capacitor_SMD:C_0805_2012Metric', 'Capacitor_SMD:C_1206_3216Metric'
CTX = {'A': dict(n='1', ch='A', d='0', u='1', v='1', w='3'), 'B': dict(n='2', ch='B', d='1', u='2', v='2', w='4')}


def hier(ch):
    """nazvy pinu listu = nazvy siti (stejne jmeno na obou stranach spoje)"""
    c = CTX[ch]
    return ['K%s%s_D' % (c['n'], k) for k in ('06', '01', '02', '04', '05')] + ['CMP_%s' % ch, 'DET_%s' % ch]
# polohy poli (dx, dy, zarovnani) vuci stredu soucastky
RIGHT = (2.0, -0.9, 'left'), (2.0, 1.6, 'left')          # svisla soucastka, texty vpravo
LEFT = (-2.0, -0.9, 'right'), (-2.0, 1.6, 'right')       # svisla soucastka, texty vlevo
ABOVE = (0, -4.6, None), (0, -2.3, None)                 # vodorovna soucastka, texty nad
BELOW = (0, 3.0, None), (0, 5.3, None)                   # vodorovna soucastka, texty pod
CT_R = (-1.3, -3.4, None), (0, 0, None)                  # kontakt rele: reference nad nim, hodnota skryta


def build(ch):
    d = Doc('vstup_%s.kicad_sch' % ch.lower(), 'Vstupni cesta kanalu %s' % ch, comment='Kanal %s = soucastky %sxx; rele v klidu = bezpecny stav' % (ch, CTX[ch]['n']), ctx=CTX[ch])
    y0 = 50.8
    d.T(15.24, 15.24, 'Vstup kanalu (rele bez proudu = SMA, DC, 1 MOhm, /10)', 1.8, True)

    # ---------------- SMA, prizpusobeni, K_CAL (vyber SMA / kalibracni signal)
    d.S('Connector:Conn_Coaxial', 'J{n}01', 'SMA 50R', 20.32, y0, mirror=True, nets={1: 'BNC', 2: 'GND'}, rp=(-1.3, -4.6, None), vp=(-1.3, -2.3, None))
    d.P('GND', 20.32, y0 + 5.08)
    d.W((25.4, y0), (29.21, y0))
    d.S(L, 'L{n}01', '0R / L', 33.02, y0, rot=90, fp='Inductor_SMD:L_0603_1608Metric', nets={1: 'BNC', 2: 'IN0'},
        note='doladeni prizpusobeni u SMA', rp=ABOVE[0], vp=ABOVE[1])
    d.W((36.83, y0), (43.18, y0))
    # K{n}06B: P (vpravo) = IN, O (vlevo nahore, klid) = IN0 z BNC, S (vlevo dole) = CAL
    d.S(RL, 'K{n}06', 'G6K-2F-Y', 48.26, y0 + 5.08, rot=90, unit=2, nets={3: 'IN', 2: 'IN0', 4: 'CAL_{ch}'}, rp=(1.3, 4.0, 'left'), vp=(0, 0, None))
    d.W((43.18, y0 + 10.16), (43.18, y0 + 15.24)); d.G('CAL_{ch}', 43.18, y0 + 15.24, 270)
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
    d.S(R, 'R{n}06', '909k 0.1%', 139.7, y0, rot=90, fp=R1206, nets={1: 'DC', 2: 'DIV'}, rp=BELOW[0], vp=BELOW[1])
    d.S(C, 'C{n}06', '2p2 C0G', 139.7, 63.5, rot=90, fp=C0603, nets={1: 'DC', 2: 'DIV'}, rp=BELOW[0], vp=BELOW[1])
    d.S('Device:C_Trim', 'CT{n}06', '1-5p', 139.7, 76.2, rot=90, nets={1: 'DC', 2: 'DIV'}, note='kompenzace /10', rp=BELOW[0], vp=BELOW[1])
    d.W((xl, y0), (135.89, y0)); d.W((143.51, y0), (xr, y0))
    for yy in (63.5, 76.2):
        d.W((xl + 2.54, yy), (135.89, yy)); d.W((143.51, yy), (xr, yy))
    d.S(RL, 'K{n}04', 'G6K-2F-Y', 129.54, 40.64, rot=270, mirror='x', unit=2, nets={3: 'DC', 2: '', 4: 'DIV'}, rp=(-3.0, -4.0, 'left'), vp=(0, 0, None))
    d.W((134.62, 45.72), (xr - 2.54, 45.72), (xr - 2.54, y0))
    d.S(RL, 'K{n}04', 'G6K-2F-Y', 149.86, 88.9, rot=90, unit=3, nets={6: 'DIV', 7: 'BOT', 5: ''}, rp=(-1.3, 7.0, 'left'), vp=(0, 0, None))
    d.W((144.78, 83.82), (116.84, 83.82))
    d.S(R, 'R{n}07', '113k 0.1%', 134.62, 91.44, fp=R0603, nets={1: 'BOT', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 134.62, 95.25)
    d.S(C, 'C{n}07', '33p C0G', 116.84, 91.44, fp=C0603, nets={1: 'BOT', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 116.84, 95.25)
    d.W((134.62, 83.82), (134.62, 87.63)); d.W((116.84, 83.82), (116.84, 87.63))

    # ---------------- alfa: R{n}91 / R{n}92 z uzlu DIV do + OPA140
    d.W((xr, y0), (168.91, y0))
    d.S(R, 'R{n}91', '806k 0.1%', 157.48, 69.85, fp=R1206, nets={1: 'DIV', 2: 'ALPHA'}, rp=RIGHT[0], vp=RIGHT[1])
    d.S(R, 'R{n}92', '200k 0.1%', 157.48, 85.09, fp=R0603, nets={1: 'ALPHA', 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 157.48, 88.9)
    d.W((157.48, y0), (157.48, 66.04)); d.W((157.48, 73.66), (157.48, 81.28))
    d.W((157.48, 78.74), (172.72, 78.74))

    # ---------------- vazba do BUF802: R{n}81, C{n}81, R{n}82 (IN_BIAS)
    d.S(R, 'R{n}81', '33R', 172.72, y0, rot=90, fp=R0603, nets={1: 'DIV', 2: 'C1'}, rp=ABOVE[0], vp=ABOVE[1])
    d.W((176.53, y0), (181.61, y0))
    d.S(C, 'C{n}81', '330p C0G', 185.42, y0, rot=90, fp=C0603, nets={1: 'C1', 2: 'BIN'}, rp=BELOW[0], vp=BELOW[1])
    d.W((189.23, y0), (200.66, y0))
    d.S(R, 'R{n}82', '10M', 194.31, 48.26, rot=90, fp=R0603, nets={1: 'BIN', 2: 'BIAS'}, rp=ABOVE[0], vp=ABOVE[1])
    d.W((190.5, 48.26), (190.5, y0)); d.W((198.12, 48.26), (200.66, 48.26))

    # ---------------- BUF802 (obr. 8-1 DS)
    d.S('Amplifier_Buffer:BUF802', 'U{n}01', 'BUF802IRGTR', 213.36, y0, fp='Package_DFN_QFN:VQFN-16-1EP_3x3mm_P0.5mm_EP1.68x1.68mm',
        nets={1: '+5V_{ch}', 12: '+5V_{ch}', 2: 'BIN', 3: 'BIAS', 4: 'AUX', 5: '-5V_{ch}', 8: '-5V_{ch}', 10: '-5V_{ch}', 6: '-5V_{ch}', 17: '-5V_{ch}', 7: 'RB', 11: 'BUF', 14: 'CLL_{ch}', 15: 'CLH_{ch}'},
        rp=(7.0, -12.0, 'left'), vp=(7.0, -9.5, 'left'))
    d.W((208.28, 40.64), (208.28, 38.1)); d.W((210.82, 40.64), (210.82, 38.1)); d.W((208.28, 38.1), (210.82, 38.1))
    d.W((208.28, 38.1), (208.28, 35.56)); d.P('+5V_{ch}', 208.28, 35.56)
    d.W((200.66, 43.18), (199.39, 43.18), (199.39, 38.1)); d.G('CLH_{ch}', 199.39, 38.1, 90)
    d.W((200.66, 58.42), (199.39, 58.42), (199.39, 60.96)); d.G('CLL_{ch}', 199.39, 60.96, 270)
    for xx in (208.28, 210.82, 213.36, 215.9):
        d.W((xx, 60.96), (xx, 63.5))
    d.W((208.28, 63.5), (215.9, 63.5)); d.W((208.28, 63.5), (208.28, 66.04)); d.P('-5V_{ch}', 208.28, 66.04, 180)
    d.S(R, 'R{n}84', '35k7', 218.44, 66.04, fp=R0603, nets={1: 'RB', 2: '-5V_{ch}'}, note='R_Bias, low Iq', rp=RIGHT[0], vp=RIGHT[1])
    d.W((218.44, 60.96), (218.44, 62.23)); d.W((218.44, 69.85), (218.44, 72.39)); d.P('-5V_{ch}', 218.44, 72.39, 180)
    d.T(200.66, 86.36, 'PAD BUF802 izolovany -> -5V_X', 1.0)

    # ---------------- OPA140: presna cesta (AUX)
    d.S('Amplifier_Operational:OPA188xxDBV', 'U{n}02', 'OPA140AIDBV', 180.34, 81.28, fp='Package_TO_SOT_SMD:SOT-23-5',
        nets={3: 'ALPHA', 4: 'BETA', 1: 'OPO', 5: '+5V_{ch}', 2: '-5V_{ch}'}, rp=(4.5, 4.6, 'left'), vp=(4.5, 7.0, 'left'))
    d.W((177.8, 73.66), (177.8, 71.12)); d.P('+5V_{ch}', 177.8, 71.12)
    d.W((177.8, 88.9), (177.8, 91.44)); d.P('-5V_{ch}', 177.8, 91.44, 180)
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
    d.S(R, 'R{n}86', '20k 0.1%', 170.18, 121.92, fp=R0603, nets={1: 'BETA', 2: 'RV'}, note='0,1 %, E96: alfa/beta pokryje G 0,962-1,000', rp=RIGHT[0], vp=RIGHT[1])
    d.W((170.18, 125.73), (170.18, 129.54))
    d.S('Device:R_Potentiometer_Trim', 'RV{n}81', '1k', 170.18, 133.35, nets={1: 'RV', 2: 'GND', 3: 'GND'}, note='doladeni zisku NF',
        rp=LEFT[0], vp=LEFT[1])
    d.W((173.99, 133.35), (173.99, 137.16), (170.18, 137.16)); d.P('GND', 170.18, 137.16)
    d.T(15.24, 147.32, 'Kompozitni smycka BUF802 + OPA140 (obr. 8-1 DS BUF802):', 1.27, True)
    d.T(15.24, 151.13, 'alfa / beta = G (zisk hlavni cesty, DS 7.4.2, G = 0,96-0,99); alfa = 200k / 1006k = 0,1988;', 1.27)
    d.T(15.24, 154.94, 'beta = (20k + RV) / (80k6 + 20k + RV) = 0,1988-0,2067 -> alfa / beta = 0,962-1,000', 1.27)

    # ---------------- vystup BUF802: odbocka NF (x 228,6), detektor (x 233,68), R{n}08 + filtr 97 kHz -> CMP
    d.W((226.06, y0), (240.03, y0)); d.W((228.6, y0), (228.6, 101.6))
    d.S(R, 'R{n}08', '49R9', 243.84, y0, rot=90, fp=R0603, nets={1: 'BUF', 2: 'CMP_{ch}'}, note='trvale v serii, tlumi zakmity', rp=ABOVE[0], vp=ABOVE[1])
    d.W((247.65, y0), (271.78, y0)); d.H('CMP_{ch}', 271.78, y0, 0, 'output')
    d.S(RL, 'K{n}05', 'G6K-2F-Y', 256.54, y0 + 7.62, rot=180, unit=2, nets={3: 'CMP_{ch}', 2: '', 4: 'FLT'}, rp=(-7.5, 0.6, 'left'), vp=(0, 0, None))
    d.W((256.54, y0), (256.54, y0 + 5.08)); d.W((261.62, y0 + 12.7), (261.62, 67.31))
    d.S(C, 'C{n}08', '33n C0G 50V', 261.62, 71.12, fp=C0805, nets={1: 'FLT', 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 261.62, 74.93)
    d.T(246.38, 86.36, 'Filtr 97 kHz (49R9 x 33n)', 1.27)

    # ---------------- detektor urovne AD8307 (DS rev. B, obr. 12; z +3V3_D od 29. 11.: vystup < 3,6 V = abs. max. ADS1115; bez OFS a INT)
    d.W((233.68, y0), (233.68, 105.41))
    d.S(R, 'R7{d}1', '332R', 233.68, 109.22, fp=R0603, nets={1: 'BUF', 2: 'TAP'}, rp=LEFT[0], vp=LEFT[1])
    d.S(R, 'R7{d}2', '49R9', 233.68, 121.92, fp=R0603, nets={1: 'TAP', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 233.68, 125.73)
    d.W((233.68, 113.03), (233.68, 118.11)); d.W((233.68, 115.57), (236.22, 115.57))
    d.S(C, 'C7{d}1', '100n', 240.03, 115.57, rot=90, fp=C0603, nets={1: 'TAP', 2: 'DIN'}, rp=ABOVE[0], vp=ABOVE[1])
    d.W((243.84, 115.57), (248.92, 115.57))
    # mereci bod vystupu bufferu (prototyp): U.FL na odbocce -18 dB, DNP; osciloskop 1 MOhm, nebo 50 Ohm (pak odbocka ~ -24 dB a AD8307 ukazuje mene)
    d.S('Connector:Conn_Coaxial', 'J{n}04', 'U.FL BUF', 220.98, 113.03, mirror=True, nets={1: 'TAP', 2: 'GND'}, dnp=True,
        note='mereni vystupu bufferu (-18 dB), osadit jen na prototypu', rp=(-1.3, -4.6, None), vp=(-1.3, -2.3, None))
    d.W((226.06, 113.03), (233.68, 113.03)); d.P('GND', 220.98, 118.11)
    d.S('vstup:AD8307', 'U70{u}', 'AD8307ARZ', 259.08, 118.11, fp='Package_SO:SOIC-8_3.9x4.9mm_P1.27mm',
        nets={8: 'DIN', 1: 'DM', 6: '+3V3_D', 7: '+3V3_D', 2: 'GND', 4: 'DET_{ch}'}, rp=(9.0, 14.0, 'left'), vp=(9.0, 16.5, 'left'))
    d.W((248.92, 120.65), (243.84, 120.65), (243.84, 121.92))
    d.S(C, 'C7{d}2', '100n', 243.84, 125.73, fp=C0603, nets={1: 'DM', 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 243.84, 129.54)
    d.W((256.54, 105.41), (256.54, 99.06), (261.62, 99.06)); d.W((261.62, 105.41), (261.62, 99.06)); d.P('+3V3_D', 261.62, 99.06)
    d.W((261.62, 99.06), (281.94, 99.06))
    d.S(C, 'C7{d}4', '100n', 274.32, 102.87, fp=C0603, nets={1: '+3V3_D', 2: 'GND'}, rp=(0, -7.1, None), vp=(0, -4.6, None)); d.P('GND', 274.32, 106.68)
    d.S(C, 'C7{d}5', '1n', 281.94, 102.87, fp=C0603, nets={1: '+3V3_D', 2: 'GND'}, note='C0G; DS AD8307: VPS 0,1 uF', rp=(0, -7.1, None), vp=(0, -4.6, None)); d.P('GND', 281.94, 106.68)
    d.P('GND', 256.54, 130.81); d.N(261.62, 130.81); d.N(269.24, 120.65)
    d.W((269.24, 115.57), (276.86, 115.57)); d.H('DET_{ch}', 276.86, 115.57, 0, 'output')
    d.T(231.14, 144.78, 'Detektor AD8307 (DS rev. B, obr. 12, od 2,9 kHz)', 1.0)
    d.T(231.14, 147.32, '25 mV/dB; odbocka 332R / 49R9 z vystupu bufferu (-18 dB)', 1.0)
    d.T(231.14, 149.86, 'DET -> ADS1115 (Rizeni), C64x 10n: pol 1,3 kHz', 1.0)

    # ---------------- clampy BUF802 (CLH +1,16 V, CLL -1,16 V) [navrh]
    d.T(193.04, 105.41, 'Clamp BUF802 +-1,16 V [navrh]', 1.27)
    d.P('+5V_{ch}', 203.2, 114.3); d.W((203.2, 114.3), (203.2, 115.57))
    d.S(R, 'R{n}87', '3k3', 203.2, 119.38, fp=R0603, nets={1: '+5V_{ch}', 2: 'CLH_{ch}'}, note='[navrh] CLH +1,16 V', rp=LEFT[0], vp=LEFT[1])
    d.S(R, 'R{n}88', '1k', 203.2, 127, fp=R0603, nets={1: 'CLH_{ch}', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 203.2, 130.81)
    d.W((203.2, 123.19), (220.98, 123.19)); d.G('CLH_{ch}', 220.98, 123.19, 0)
    d.S(C, 'C{n}87', '1u', 215.9, 127, fp=C0603, nets={1: 'CLH_{ch}', 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 215.9, 130.81)
    d.S(R, 'R{n}90', '1k', 203.2, 148.59, fp=R0603, nets={1: 'CLL_{ch}', 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 203.2, 152.4)
    d.W((195.58, 144.78), (220.98, 144.78)); d.G('CLL_{ch}', 220.98, 144.78, 0)
    d.S(C, 'C{n}89', '1u', 215.9, 148.59, fp=C0603, nets={1: 'CLL_{ch}', 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 215.9, 152.4)
    d.S(R, 'R{n}89', '3k3', 191.77, 144.78, rot=90, fp=R0603, nets={1: '-5V_{ch}', 2: 'CLL_{ch}'}, note='[navrh] CLL -1,16 V', rp=ABOVE[0], vp=ABOVE[1])
    d.W((187.96, 144.78), (187.96, 147.32)); d.P('-5V_{ch}', 187.96, 147.32, 180)

    # ---------------- ochrana vstupu BUF802 (audit 2026-11-29 bod 1): BAV199 z BIN k +-5V_X, za R181 (omezi proud)
    # BAV199 = BAV99 pinout (1 anoda, 2 katoda, 3 spolecny); svod pA, ~1,5 pF; na DPS tesne u pinu IN BUF802
    d.T(147.32, 157.48, d.fmt('Ochrana IN BUF802: BAV199 k +-5V_X (na DPS u pinu 2 U{n}01)'), 1.0)
    d.S('vstup:BAV199', 'D{n}81', 'BAV199', 162.56, 170.18, rot=90, fp='Package_TO_SOT_SMD:SOT-23',
        nets={2: '+5V_{ch}', 1: '-5V_{ch}', 3: 'BIN'}, note='nizkosvodova (pA), ESD a skok 50 V', rp=(-2.5, -0.9, 'right'), vp=(-2.5, 1.6, 'right'))
    d.P('+5V_{ch}', 162.56, 162.56); d.P('-5V_{ch}', 162.56, 177.8, 180)
    d.W((167.64, 170.18), (172.72, 170.18)); d.L('BIN', 172.72, 170.18, 0)
    d.L('BIN', 196.85, y0, 0)

    # ---------------- blokovani +-5 V (dvojice +5V_X / GND / -5V_X)
    d.T(104.14, 106.68, 'Blokovani BUF802 (VS, VSO), OPA140', 1.27)
    for i, (cp, cn) in enumerate((('C{n}97', 'C{n}98'), ('C{n}93', 'C{n}94'), ('C{n}95', 'C{n}96'))):
        x = 111.76 + i * 17.78
        d.P('+5V_{ch}', x, 115.57); d.W((x, 115.57), (x, 116.84))
        d.S(C, cp, '100n', x, 120.65, fp=C0603, nets={1: '+5V_{ch}', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1])
        d.W((x, 124.46), (x, 125.73)); d.W((x, 124.46), (x + 5.08, 124.46)); d.P('GND', x + 5.08, 124.46)
        d.S(C, cn, '100n', x, 129.54, fp=C0603, nets={1: 'GND', 2: '-5V_{ch}'}, rp=LEFT[0], vp=LEFT[1])
        d.W((x, 133.35), (x, 135.89)); d.P('-5V_{ch}', x, 135.89, 180)

    # ---------------- civky rele (budic TBD62083 na listu Rizeni)
    d.T(15.24, 88.9, 'Civky rele G6K-2F-Y (237 Ohm, 21 mA z +5V3); budic TBD62083 na listu Rizeni', 1.27, True)
    for i, (ref, h) in enumerate((('K{n}06', 'K{n}06_D'), ('K{n}01', 'K{n}01_D'), ('K{n}02', 'K{n}02_D'), ('K{n}04', 'K{n}04_D'), ('K{n}05', 'K{n}05_D'))):
        x = 22.86 + i * 17.78
        d.S(RL, ref, 'G6K-2F-Y', x, 101.6, unit=1, nets={1: '+5V3', 8: h}, rp=(3.2, -0.6, 'left'), vp=(3.2, 1.9, 'left'))
        d.P('+5V3', x, 96.52)
        d.W((x, 106.68), (x, 109.22)); d.H(h, x, 109.22, 270, 'input')
    d.T(15.24, 124.46, 'Nepouzite kontakty:', 1.0)
    d.S(RL, 'K{n}06', 'G6K-2F-Y', 25.4, 132.08, unit=3, nets={}, rp=(-6.5, 1.3, 'right'), vp=(0, 0, None))
    d.S(RL, 'K{n}05', 'G6K-2F-Y', 50.8, 132.08, unit=3, nets={}, rp=(-6.5, 1.3, 'right'), vp=(0, 0, None))
    return d
