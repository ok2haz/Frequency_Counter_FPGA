# List "Komparator a vystup" (pouzit 2x: kanal A = 1xx, kanal B = 2xx)
# Rozvrzeni (stabni kultura, revize 2026-11-28):
#   radek signalu (y 58-77): CMP -> LMH7322 -> vyber K107 (komparator / C16) -> zakonceni Y -> LMK00804B -> SMA / U.FL
#   pod komparatorem hystereze (RHYS, RHREF -> TMUX6112 S1-S3), vpravo S4 (vstup C / D) a napajeni TMUX,
#   vlevo dole prah (OPA277), dole civka K107; kladne napajeni nahoru, zaporne a zem dolu.
from kdraw import Doc
import s_common

R, C, RL, TM = 'Device:R', 'Device:C', 'vstup:G6K-2F-Y', 'vstup:TMUX6112'
R0402, R0603 = 'Resistor_SMD:R_0402_1005Metric', 'Resistor_SMD:R_0603_1608Metric'
C0402, C0603 = 'Capacitor_SMD:C_0402_1005Metric', 'Capacitor_SMD:C_0603_1608Metric'
# X = kanal vstupu C (do A) nebo D (do B), jehoz komparator je druha polovina cipu U103 / U203
CTX = {'A': dict(n='1', ch='A', d='0', u='1', v='1', w='3', X='C'), 'B': dict(n='2', ch='B', d='1', u='2', v='2', w='4', X='D')}


def hier(ch):
    """nazvy pinu listu = nazvy siti (stejne jmeno na obou stranach spoje)"""
    c = CTX[ch]
    X = c['X']
    return ['CMP_%s' % ch, 'TH_%s_DAC' % ch, 'VREF1024', 'OE_OUT', 'K%s07_D' % c['n'], 'HYS_%s1' % ch, 'HYS_%s2' % ch, 'HYS_%s3' % ch, 'HYS_%s' % X,
            '%s_RHYS' % X, '%s_H4' % X, '%s16_P' % X, '%s16_N' % X]
RIGHT = (2.0, -0.9, 'left'), (2.0, 1.6, 'left')
LEFT = (-2.0, -0.9, 'right'), (-2.0, 1.6, 'right')
ABOVE = (0, -4.6, None), (0, -2.3, None)
BELOW = (0, 3.0, None), (0, 5.3, None)


def build(ch):
    d = Doc('komparator_%s.kicad_sch' % ch.lower(), 'Komparator, prah, hystereze a vystup kanalu %s' % ch,
            comment='Kanal %s = %sxx, druha polovina komparatoru = vstup %s' % (ch, CTX[ch]['n'], CTX[ch]['X']), ctx=CTX[ch])
    d.T(15.24, 15.24, 'Komparator, prah, hystereze a vystup do FPGA', 1.8, True)

    # ---------------- blokovani komparatoru (+5V_X / GND / -5V_X, +3V3_ECL)
    d.T(15.24, 22.86, 'Blokovani komparatoru', 1.0)
    d.P('+5V_{ch}', 22.86, 31.75); d.W((22.86, 31.75), (22.86, 33.02))
    d.S(C, 'C{n}10', '100n', 22.86, 36.83, fp=C0603, nets={1: '+5V_{ch}', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1])
    d.W((22.86, 40.64), (22.86, 41.91)); d.W((22.86, 40.64), (27.94, 40.64)); d.P('GND', 27.94, 40.64)
    d.S(C, 'C{n}11', '100n', 22.86, 45.72, fp=C0603, nets={1: 'GND', 2: '-5V_{ch}'}, rp=LEFT[0], vp=LEFT[1])
    d.W((22.86, 49.53), (22.86, 52.07)); d.P('-5V_{ch}', 22.86, 52.07, 180)
    d.P('+3V3_ECL', 38.1, 33.02)
    d.S(C, 'C{n}12', '100n', 38.1, 36.83, fp=C0603, nets={1: '+3V3_ECL', 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 38.1, 40.64)

    # ---------------- komparator LMH7322 (cast A; cast B je na listu Vstup C)
    d.H('CMP_{ch}', 22.86, 62.23, 180); d.W((22.86, 62.23), (63.5, 62.23))
    d.S('vstup:LMH7322', 'U{n}03', 'LMH7322SQ', 73.66, 64.77, unit=1, nets={8: 'CMP_{ch}', 7: 'TH_{ch}', 23: 'QP', 24: 'QN', 5: '+5V_{ch}', 1: '+3V3_ECL', 22: '+3V3_ECL',
        3: 'LEN', 4: '-5V_{ch}', 25: '-5V_{ch}', 2: 'LE', 6: 'RHYS', 9: 'RHREF'}, rp=(6.0, -9.0, 'left'), vp=(6.0, -6.5, 'left'))
    d.W((63.5, 67.31), (55.88, 67.31)); d.G('TH_{ch}', 55.88, 67.31, 180)
    d.T(22.86, 76.2, d.fmt('U{n}03 cast B: komparator vstupu {X} na listu Vstup {X}'), 1.0)
    d.W((68.58, 52.07), (68.58, 49.53)); d.P('+5V_{ch}', 68.58, 49.53)
    d.W((71.12, 52.07), (71.12, 41.91), (76.2, 41.91)); d.P('+3V3_ECL', 71.12, 41.91)
    d.W((73.66, 52.07), (73.66, 49.53), (76.2, 49.53))
    d.S(R, 'R{n}11', '10k', 76.2, 45.72, fp=R0603, nets={1: '+3V3_ECL', 2: 'LEN'}, note='~LE na VCCO: trvale pruchozi', rp=RIGHT[0], vp=RIGHT[1])
    d.W((68.58, 77.47), (68.58, 87.63)); d.W((68.58, 85.09), (71.12, 85.09)); d.P('-5V_{ch}', 68.58, 87.63, 180)
    d.S(R, 'R{n}10', '10k', 71.12, 81.28, fp=R0603, nets={1: 'LE', 2: '-5V_{ch}'}, note='LE na VEE', rp=(-4.5, -0.9, 'right'), vp=(-4.5, 1.6, 'right'))

    # ---------------- vyber B / C (rele K07) a zakonceni Y
    d.W((86.36, 63.5), (93.98, 63.5))
    d.W((86.36, 66.04), (91.44, 66.04), (91.44, 68.58), (93.98, 68.58))
    d.S(RL, 'K{n}07', 'G6K-2F-Y', 99.06, 58.42, rot=90, unit=2, mirror='x', nets={3: 'CKS', 2: 'QP', 4: '{X}16_P'}, rp=(1.5, -4.5, 'left'), vp=(0, 0, None))
    d.S(RL, 'K{n}07', 'G6K-2F-Y', 99.06, 73.66, rot=90, unit=3, nets={6: 'CKSN', 7: 'QN', 5: '{X}16_N'}, rp=(1.5, 6.0, 'left'), vp=(0, 0, None))
    d.W((93.98, 53.34), (93.98, 50.8)); d.H('{X}16_P', 93.98, 50.8, 90)
    d.W((93.98, 78.74), (93.98, 81.28)); d.H('{X}16_N', 93.98, 81.28, 270)
    d.T(86.36, 22.86, d.fmt('K{n}07: klid = komparator {ch}, sepnuto = vstup {X} (/16)'), 1.0)
    # seriove 22R1 za spolecnym kontaktem K{n}07 (komparator i /16): VIH LMK00804B nejhur 2,03 V (C/D), 1,87 V (A/B); VID >= 0,28 V (audit 5, N6)
    d.S(R, 'R{n}48', '22R1', 105.41, 58.42, rot=90, fp=R0603, nets={1: 'CKS', 2: 'CKP'}, rp=ABOVE[0], vp=ABOVE[1])
    d.S(R, 'R{n}49', '22R1', 105.41, 73.66, rot=90, fp=R0603, nets={1: 'CKSN', 2: 'CKN'}, rp=BELOW[0], vp=BELOW[1])
    d.W((109.22, 58.42), (124.46, 58.42), (124.46, 60.96), (127.0, 60.96))
    d.W((109.22, 73.66), (121.92, 73.66), (121.92, 63.5), (127.0, 63.5))
    d.S(R, 'R{n}44', '49R9', 109.22, 62.23, fp=R0603, nets={1: 'CKP', 2: 'YN'}, rp=LEFT[0], vp=LEFT[1])
    d.S(R, 'R{n}45', '49R9', 109.22, 69.85, fp=R0603, nets={1: 'YN', 2: 'CKN'}, rp=LEFT[0], vp=LEFT[1])
    d.S(R, 'R{n}46', '47R', 113.03, 66.04, rot=90, fp=R0603, nets={1: 'YN', 2: 'GND'}, rp=ABOVE[0], vp=ABOVE[1])
    d.P('GND', 116.84, 66.04)
    d.T(86.36, 30.48, 'Zakonceni Y u prijimace: 2x 49R9 + 47R (uzel 1,3 V)', 1.0)

    # ---------------- LMK00804B a vystup
    d.S('vstup:LMK00804B', 'U{n}08', 'LMK00804BPW', 139.7, 66.04, nets={5: 'CKP', 6: 'CKN', 2: 'OE_OUT', 16: 'Q0', 14: 'Q1', 12: 'Q2', 10: 'Q3',
        3: '+3V3_ECL', 4: '+3V3_ECL', 7: '+3V3_ECL', 11: 'VDDO', 15: 'VDDO', 1: 'GND', 9: 'GND', 13: 'GND', 8: 'GND'},
        rp=(-10.16, 18.5, 'left'), vp=(-10.16, 21.0, 'left'))
    d.W((127.0, 71.12), (124.46, 71.12), (124.46, 81.28)); d.H('OE_OUT', 124.46, 81.28, 270)
    d.W((124.46, 76.2), (119.38, 76.2))
    d.S(R, 'R{n}47', '4k7', 119.38, 80.01, fp=R0603, nets={1: 'OE_OUT', 2: 'GND'}, note='OE po resetu = Hi-Z; proti vnitrnimu pull-upu 51k (IIL az 150 uA) VIL < 0,8 V', rp=LEFT[0], vp=LEFT[1])
    d.P('GND', 119.38, 83.82)
    for x in (134.62, 137.16, 139.7):
        d.W((x, 50.8), (x, 48.26))
    d.W((127.0, 48.26), (139.7, 48.26)); d.P('+3V3_ECL', 127.0, 46.99); d.W((127.0, 46.99), (127.0, 48.26))
    d.S(C, 'C{n}71', '100n', 127.0, 52.07, fp=C0603, nets={1: '+3V3_ECL', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 127.0, 55.88)
    d.W((137.16, 81.28), (137.16, 83.82)); d.W((142.24, 81.28), (142.24, 83.82)); d.W((137.16, 83.82), (144.78, 83.82)); d.P('GND', 144.78, 83.82)
    d.W((144.78, 50.8), (144.78, 45.72), (193.04, 45.72))
    d.S(R, 'R{n}74', '0R', 149.86, 41.91, fp=R0603, nets={1: '+3V3_ECL', 2: 'VDDO'}, note='VDDO 3,3 V (vychozi)', rp=RIGHT[0], vp=RIGHT[1])
    d.P('+3V3_ECL', 149.86, 38.1)
    d.S(R, 'R{n}75', '0R', 162.56, 41.91, fp=R0603, nets={1: '+2V5', 2: 'VDDO'}, dnp=True, note='VDDO 2,5 V (jen do 200 MHz)', rp=RIGHT[0], vp=RIGHT[1])
    d.P('+2V5', 162.56, 38.1)
    d.S('power:PWR_FLAG', '#FLG{n}1', 'PWR_FLAG', 175.26, 45.72, nets={1: 'VDDO'})
    d.S(C, 'C{n}72', '100n', 182.88, 49.53, fp=C0603, nets={1: 'VDDO', 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 182.88, 53.34)
    d.S(C, 'C{n}73', '100n', 193.04, 49.53, fp=C0603, nets={1: 'VDDO', 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 193.04, 53.34)
    for (q, yy, rr) in (('Q0', 55.88, 'R{n}72'), ('Q1', 63.5, 'R{n}73'), ('Q2', 71.12, 'R{n}77')):
        d.W((152.4, yy), (154.94, yy))
        d.S(R, rr, '110R', 158.75, yy, rot=90, fp=R0603, nets={1: q, 2: 'OUT'}, rp=ABOVE[0] if q != 'Q2' else BELOW[0], vp=ABOVE[1] if q != 'Q2' else BELOW[1])
        d.W((162.56, yy), (165.1, yy))
    d.W((165.1, 55.88), (165.1, 71.12)); d.W((165.1, 63.5), (172.72, 63.5))
    d.S('Connector:Conn_Coaxial', 'J{n}02', 'SMA OUT', 177.8, 63.5, nets={1: 'OUT', 2: 'GND'}, note='kabel SMA-SMA k desce FPGA',
        rp=(2.5, -3.5, 'left'), vp=(2.5, -1.2, 'left'))
    d.P('GND', 177.8, 68.58)
    d.W((152.4, 76.2), (152.4, 81.28), (154.94, 81.28))
    d.S(R, 'R{n}76', '43R2', 158.75, 81.28, rot=90, fp=R0603, nets={1: 'Q3', 2: 'MON'}, dnp=True, rp=BELOW[0], vp=BELOW[1])
    d.W((162.56, 81.28), (170.18, 81.28))
    d.S('Connector:Conn_Coaxial', 'J{n}03', 'U.FL MON', 175.26, 81.28, nets={1: 'MON', 2: 'GND'}, dnp=True, rp=(2.5, -3.5, 'left'), vp=(2.5, -1.2, 'left'))
    d.P('GND', 175.26, 86.36)
    d.T(198.12, 58.42, 'LMK00804B: Q0 + Q1 + Q2 paralelne', 1.0)
    d.T(198.12, 60.96, 'pres 3x 110R (zdroj 39-46 Ohm) -> koax', 1.0)
    d.T(198.12, 63.5, '-> FPGA (R19 / R20 1k)', 1.0)
    d.T(198.12, 68.58, 'Q3 -> U.FL (mereni, DNP); hrana nabezna /', 1.0)
    d.T(198.12, 71.12, 'sestupna: XOR ve FPGA (FW 0x050D)', 1.0)
    d.T(198.12, 76.2, 'CLK_EN, CLK_SEL na VDD (DS: 1 = CLK/nCLK);', 1.0)
    d.T(198.12, 78.74, 'LVCMOS_CLK na GND', 1.0)

    # ---------------- hystereze (TMUX6112 S1-S3, odpor mezi RHYS a RHREF); dal vse o 7,62 mm niz (misto pro navesti OE_OUT)
    # vodice od pinu RHYS a RHREF komparatoru (pin se neposouva, spodni cast uz je o 7,62 mm niz)
    d.W((73.66, 77.47), (73.66, 99.06), (121.92, 99.06), (121.92, 132.08))
    d.W((76.2, 77.47), (76.2, 96.52), (147.32, 96.52), (147.32, 132.08))
    d.dy = 7.62
    for i, (u, rr, val, h) in enumerate(((1, 'R{n}21', '22k1', 'HYS_{ch}1'), (2, 'R{n}22', '6k81', 'HYS_{ch}2'), (3, None, None, 'HYS_{ch}3'))):
        y = 99.06 + i * 12.7
        pins = {1: ('2', '3', '1'), 2: ('15', '14', '16'), 3: ('10', '11', '9')}[u]
        d.S(TM, 'U61{v}', 'TMUX6112PW', 129.54, y, unit=u, nets={pins[0]: 'RHYS', pins[1]: ('H%d' % u) if rr else 'RHREF', pins[2]: h},
            rp=(-5.0, 4.5, 'right'), vp=(0, 0, None))
        d.W((121.92, y), (124.46, y))
        if rr:
            d.S(R, rr, val, 140.97, y, rot=90, fp=R0603, nets={1: 'H%d' % u, 2: 'RHREF'}, rp=ABOVE[0], vp=ABOVE[1])
            d.W((134.62, y), (137.16, y)); d.W((144.78, y), (147.32, y))
        else:
            d.W((134.62, y), (147.32, y))
        d.W((129.54, y + 5.08), (129.54, y + 6.35), (132.08, y + 6.35)); d.H(h, 132.08, y + 6.35, 0)
    d.T(15.24, 152.4, 'Hystereze (obr. 16 DS): S1 22k1 = 3,5 mV, S2 6k81 = 16 mV,', 1.0)
    d.T(15.24, 154.94, 'S1+S2 = 21 mV, S3 = 55 mV, vse rozpojeno = 0', 1.0)

    # ---------------- S4: hystereze vstupu C (jen kanal B)
    d.T(180.34, 93.98, d.fmt('S4: hystereze vstupu {X}'), 1.0)
    d.S(TM, 'U61{v}', 'TMUX6112PW', 195.58, 101.6, unit=4, nets={'7': '{X}_RHYS', '6': '{X}_H4', '8': 'HYS_{X}'}, rp=(-5.0, 4.5, 'right'), vp=(0, 0, None))
    d.H('{X}_RHYS', 190.5, 101.6, 180, 'passive'); d.H('{X}_H4', 200.66, 101.6, 0, 'passive')
    d.W((195.58, 106.68), (195.58, 109.22)); d.H('HYS_{X}', 195.58, 109.22, 270)

    # ---------------- napajeni TMUX6112: VDD z VBUS pres R{n}15 4k7 + D{n}15 BZX84C10 (VDD - VSS = 14,7 V >= 10 V, DS SCDS383F), VSS -5V_X
    d.S(TM, 'U61{v}', 'TMUX6112PW', 175.26, 124.46, unit=5, nets={'13': 'MXVDD', '12': 'VL', '4': '-5V_{ch}', '5': 'GND'}, rp=(6.5, -1.3, 'left'), vp=(6.5, 1.2, 'left'))
    d.W((172.72, 118.11), (172.72, 115.57), (152.4, 115.57))
    d.S(C, 'C{n}13', '100n', 160.02, 119.38, fp=C0603, nets={1: 'MXVDD', 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 160.02, 123.19)
    d.S('Diode:BZX84Cxx', 'D{n}15', 'BZX84C10', 152.4, 119.38, rot=270, fp='Package_TO_SOT_SMD:SOT-23', nets={3: 'MXVDD', 1: 'GND', 2: ''},
        note='10 V; DS onsemi BZX84C', rp=(-2.0, 6.35, 'right'), vp=(-2.0, 8.89, 'right')); d.P('GND', 152.4, 123.19)
    d.S('power:PWR_FLAG', '#FLG{n}2', 'PWR_FLAG', 167.64, 115.57, nets={1: 'MXVDD'})
    d.S(R, 'R{n}15', '4k7', 152.4, 111.76, fp=R0603, nets={1: 'VBUS', 2: 'MXVDD'}, note='Iz 0,4-1 mA (VBUS 12-15 V)', rp=LEFT[0], vp=LEFT[1])
    d.P('VBUS', 152.4, 107.95)
    d.W((177.8, 118.11), (177.8, 115.57))
    d.S(R, 'R61{w}', '0R', 177.8, 111.76, fp=R0603, nets={1: '+3V3_D', 2: 'VL'}, dnp=True, note='jen DG412 (pin 12 = VL)', rp=RIGHT[0], vp=RIGHT[1])
    d.P('+3V3_D', 177.8, 107.95)
    d.W((177.8, 130.81), (177.8, 133.35)); d.P('GND', 177.8, 133.35)
    d.W((172.72, 130.81), (172.72, 138.43), (165.1, 138.43)); d.P('-5V_{ch}', 172.72, 138.43, 180)
    d.S(C, 'C{n}14', '100n', 165.1, 134.62, rot=180, fp=C0603, nets={1: '-5V_{ch}', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1])
    d.W((165.1, 130.81), (160.02, 130.81)); d.P('GND', 160.02, 130.81)

    # ---------------- prah (OPA277)
    s_common.threshold(d, 22.86, 101.6, 'U{n}13', 'R{n}3', 'C{n}3', 'TH_{ch}_DAC', 'VREF1024', 'TH_{ch}', '+5V_{ch}', '-5V_{ch}')

    # ---------------- civka K07
    d.T(132.08, 144.78, d.fmt('Civka K{n}07 (vyber {ch} / {X})'), 1.0)
    d.S(RL, 'K{n}07', 'G6K-2F-Y', 139.7, 154.94, unit=1, nets={1: '+5V3', 8: 'K{n}07_D'}, rp=(3.2, -0.6, 'left'), vp=(3.2, 1.9, 'left'))
    d.P('+5V3', 139.7, 149.86)
    d.W((139.7, 160.02), (139.7, 162.56)); d.H('K{n}07_D', 139.7, 162.56, 270)
    return d
