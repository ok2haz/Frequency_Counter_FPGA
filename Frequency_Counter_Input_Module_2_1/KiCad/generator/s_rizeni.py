# List "Rizeni": J601, I2C2, expandery, pull-down, budice rele, DAC, ADC, TMP117, EEPROM
from kdraw import Doc
from s_common import R, C, R0402, R0603, C0402, C0603, LEFT, RIGHT, ABOVE, BELOW

DRV = ['K106_D', 'K101_D', 'K102_D', 'K104_D', 'K206_D', 'K201_D', 'K202_D', 'K204_D', 'K105_D', 'K205_D', 'K207_D']
HYS = ['HYS_A1', 'HYS_A2', 'HYS_A3', 'HYS_C', 'HYS_B1', 'HYS_B2', 'HYS_B3']
HIER = DRV + HYS + ['TH_A_DAC', 'TH_B_DAC', 'TH_C_DAC', 'VREF1024', 'DET_A', 'DET_B', 'DET_C', 'OE_OUT', 'RST_C16', 'PG']
REL = ['REL_CAL_A', 'REL_AC_A', 'REL_50_A', 'REL_X1_A', 'REL_CAL_B', 'REL_AC_B', 'REL_50_B', 'REL_X1_B']

def build():
    d = Doc('rizeni.kicad_sch', 'Rizeni: J601, I2C2, expandery, rele, DAC, ADC',
            comment='I2C2: 0x48 ADC, 0x20/0x21 expandery, 0x60 DAC, 0x49 TMP117, 0x50 EEPROM')
    d.T(15.24, 22.86, 'Rizeni modulu (I2C2 z desky STM)', 1.8, True)
    # ---------------- J601
    nets = {k: '' for k in range(1, 21)}
    nets.update({1: 'GND', 2: 'GND', 10: 'GND', 19: 'VBUS', 20: 'VBUS', 14: 'SDA2', 15: 'SCL2', 7: 'EXP_RST', 8: 'PG', 11: 'ALERT', 13: 'LDAC'})
    d.S('Connector_Generic:Conn_01x20', 'J601', 'FPC 20p 1mm', 35.56, 78.74, nets=nets, note='J4 desky STM: AFA11-S20GLA-00, 0,5 A/kontakt',
        rp=(0, -26.0, None), vp=(0, 28.5, None))
    y = lambda k: 55.88 + 2.54 * (k - 1)
    for k in (3, 4, 5, 6, 9, 12, 16, 17, 18):
        d.N(30.48, y(k))
    d.W((30.48, y(1)), (25.4, y(1))); d.W((30.48, y(2)), (25.4, y(2))); d.W((25.4, y(1)), (25.4, y(2))); d.P('GND', 25.4, y(2) + 0.0)
    d.W((30.48, y(10)), (27.94, y(10))); d.P('GND', 27.94, y(10), 270)
    d.W((30.48, y(19)), (25.4, y(19))); d.W((30.48, y(20)), (25.4, y(20))); d.W((25.4, y(19)), (25.4, y(20))); d.P('VBUS', 25.4, y(19))
    for k, nm in ((7, 'EXP_RST'), (11, 'ALERT'), (13, 'LDAC'), (14, 'SDA2'), (15, 'SCL2')):
        d.W((30.48, y(k)), (20.32, y(k))); d.L(nm, 20.32, y(k), 180)
    d.W((30.48, y(8)), (20.32, y(8))); d.H('PG', 20.32, y(8), 180, 'output')
    d.T(15.24, 111.76, 'J601 <-> J4 "Board 2" desky STM: GND 1, 2, 10;', 1.0)
    d.T(15.24, 114.3, 'VBUS 19, 20; pin 9 = PI8 (/FLT USB-C) nepripojen', 1.0)
    # pull-upy
    d.T(40.64, 25.4, 'Pull-upy, nikdy General Call 0x06 na I2C2', 1.0)
    d.P('+3V3_D', 43.18, 30.48); d.W((43.18, 30.48), (43.18, 33.02)); d.W((43.18, 33.02), (87.63, 33.02))
    for i, (ref, val, nm) in enumerate((('R601', '2k2', 'SDA2'), ('R602', '2k2', 'SCL2'), ('R603', '10k', 'EXP_RST'), ('R604', '10k', 'PG'),
                                        ('R605', '10k', 'ALERT'), ('R606', '10k', 'LDAC'))):
        x = 43.18 + i * 8.89
        d.S(R, ref, val, x, 36.83, fp=R0402, nets={1: '+3V3_D', 2: nm}, rp=(1.6, -0.9, 'left'), vp=(1.6, 1.6, 'left'))
        d.W((x, 40.64), (x, 43.18))
        if nm == 'PG':
            d.H('PG', x, 43.18, 270, 'output')
        else:
            d.L(nm, x, 43.18, 270)
    # ---------------- expander 0x20
    d.T(88.9, 27.94, 'U602 0x20: rele kanalu A, B; hystereze', 1.27, True)
    u = {9: '+3V3_D', 10: 'GND', 12: 'SCL2', 13: 'SDA2', 15: 'GND', 16: 'GND', 17: 'GND', 18: 'EXP_RST', 19: '', 20: ''}
    for i in range(8):
        u[21 + i] = REL[i]; u[1 + i] = HYS[i] if i < 7 else ''
    d.S('Interface_Expansion:MCP23017x-x-SS', 'U602', 'MCP23017-E/SS', 104.14, 68.58, fp='Package_SO:SSOP-28_5.3x10.2mm_P0.65mm', nets=u)
    X0, Y0 = 104.14, 68.58
    d.W((X0 - 12.7, Y0 - 20.32), (X0 - 17.78, Y0 - 20.32)); d.L('SCL2', X0 - 17.78, Y0 - 20.32, 180)
    d.W((X0 - 12.7, Y0 - 17.78), (X0 - 17.78, Y0 - 17.78)); d.L('SDA2', X0 - 17.78, Y0 - 17.78, 180)
    d.N(X0 - 12.7, Y0 - 5.08); d.N(X0 - 12.7, Y0 - 2.54)
    d.W((X0 - 12.7, Y0 + 2.54), (X0 - 17.78, Y0 + 2.54)); d.L('EXP_RST', X0 - 17.78, Y0 + 2.54, 180)
    for k in range(3):
        d.W((X0 - 12.7, Y0 + 15.24 + 2.54 * k), (X0 - 15.24, Y0 + 15.24 + 2.54 * k))
    d.W((X0 - 15.24, Y0 + 15.24), (X0 - 15.24, Y0 + 22.86)); d.P('GND', X0 - 15.24, Y0 + 22.86)
    for i in range(8):
        yy = Y0 - 20.32 + 2.54 * i
        d.W((X0 + 12.7, yy), (X0 + 17.78, yy)); d.L(REL[i], X0 + 17.78, yy, 0)
        yy = Y0 + 2.54 + 2.54 * i
        if i < 7:
            d.W((X0 + 12.7, yy), (X0 + 17.78, yy)); d.H(HYS[i], X0 + 17.78, yy, 0, 'output')
        else:
            d.N(X0 + 12.7, yy)
    d.W((X0, Y0 - 25.4), (X0, Y0 - 27.94)); d.P('+3V3_D', X0, Y0 - 27.94)
    d.W((X0, Y0 + 25.4), (X0, Y0 + 27.94)); d.P('GND', X0, Y0 + 27.94)
    # ---------------- expander 0x21
    d.T(83.82, 111.76, 'U603 0x21: C_SEL, RST_C16, filtr, OE', 1.27, True)
    X1, Y1 = 104.14, 144.78
    u = {9: '+3V3_D', 10: 'GND', 12: 'SCL2', 13: 'SDA2', 15: '+3V3_D', 16: 'GND', 17: 'GND', 18: 'EXP_RST', 19: '', 20: '',
         21: 'C_SEL', 22: '', 23: '', 24: '', 25: 'RST_C16', 26: 'REL_FLT_A', 27: 'REL_FLT_B', 28: 'OE_OUT'}
    for i in range(8):
        u[1 + i] = ''
    d.S('Interface_Expansion:MCP23017x-x-SS', 'U603', 'MCP23017-E/SS', X1, Y1, fp='Package_SO:SSOP-28_5.3x10.2mm_P0.65mm', nets=u, note='A0 = 1 -> 0x21')
    d.W((X1 - 12.7, Y1 - 20.32), (X1 - 17.78, Y1 - 20.32)); d.L('SCL2', X1 - 17.78, Y1 - 20.32, 180)
    d.W((X1 - 12.7, Y1 - 17.78), (X1 - 17.78, Y1 - 17.78)); d.L('SDA2', X1 - 17.78, Y1 - 17.78, 180)
    d.N(X1 - 12.7, Y1 - 5.08); d.N(X1 - 12.7, Y1 - 2.54)
    d.W((X1 - 12.7, Y1 + 2.54), (X1 - 17.78, Y1 + 2.54)); d.L('EXP_RST', X1 - 17.78, Y1 + 2.54, 180)
    d.W((X1 - 12.7, Y1 + 15.24), (X1 - 17.78, Y1 + 15.24)); d.P('+3V3_D', X1 - 17.78, Y1 + 15.24, 90)
    d.W((X1 - 12.7, Y1 + 17.78), (X1 - 15.24, Y1 + 17.78)); d.W((X1 - 12.7, Y1 + 20.32), (X1 - 15.24, Y1 + 20.32))
    d.W((X1 - 15.24, Y1 + 17.78), (X1 - 15.24, Y1 + 22.86)); d.P('GND', X1 - 15.24, Y1 + 22.86)
    for i, nm in enumerate(['C_SEL', '', '', '', 'RST_C16', 'REL_FLT_A', 'REL_FLT_B', 'OE_OUT']):
        yy = Y1 - 20.32 + 2.54 * i
        if not nm:
            d.N(X1 + 12.7, yy); continue
        d.W((X1 + 12.7, yy), (X1 + 17.78, yy))
        if nm in ('RST_C16', 'OE_OUT'):
            d.H(nm, X1 + 17.78, yy, 0, 'output')
        else:
            d.L(nm, X1 + 17.78, yy, 0)
    for i in range(8):
        d.N(X1 + 12.7, Y1 + 2.54 + 2.54 * i)
    d.W((X1, Y1 - 25.4), (X1, Y1 - 27.94)); d.P('+3V3_D', X1, Y1 - 27.94)
    d.W((X1, Y1 + 25.4), (X1, Y1 + 27.94)); d.P('GND', X1, Y1 + 27.94)
    d.T(142.24, 127.0, 'Po zapnuti (vystupy expanderu = vstupy):', 1.0)
    d.T(142.24, 129.54, 'rele bez proudu, hystereze 0, OE = Hi-Z', 1.0)
    # ---------------- pull-down site
    d.T(142.24, 91.44, 'Pull-down 100k (4x 0603 v siti)', 1.27, True)
    packs = [('RN601', REL[:4]), ('RN602', REL[4:]), ('RN603', HYS[:4]), ('RN604', HYS[4:] + ['C_SEL']), ('RN605', ['RST_C16', 'REL_FLT_A', 'REL_FLT_B', 'OE_OUT'])]
    for i, (ref, nn) in enumerate(packs):
        x = 147.32 + i * 17.78
        pins = {8: nn[0], 7: nn[1], 6: nn[2], 5: nn[3], 1: 'GND', 2: 'GND', 3: 'GND', 4: 'GND'}
        d.S('Device:R_Pack04', ref, '4x100k', x, 111.76, fp='Resistor_SMD:R_Array_Convex_4x0603', nets=pins, rp=(4.0, 3.0), vp=(4.0, 5.3))
        for k, nm in enumerate(nn):
            xp = x - 5.08 + 2.54 * k
            d.W((xp, 106.68), (xp, 104.14))
            if nm in HYS or nm in ('RST_C16', 'OE_OUT'):
                d.H(nm, xp, 104.14, 90, 'output')
            else:
                d.L(nm, xp, 104.14, 90)
        d.W((x - 5.08, 116.84), (x + 2.54, 116.84)); d.W((x - 5.08, 116.84), (x - 5.08, 119.38)); d.P('GND', x - 5.08, 119.38)
    # ---------------- budice rele
    d.T(142.24, 30.48, 'Budice civek TBD62083AFNG (vyvody = ULN2803A), COM na +5V4', 1.27, True)
    for (ref, x0, ins, outs, note) in (('U604', 162.56, REL, DRV[:8], 'rele kanalu A a B'),
                                        ('U609', 220.98, ['REL_FLT_A', 'REL_FLT_B', 'C_SEL', 'GND', 'GND', 'GND', 'GND', 'GND'], DRV[8:] + ['', '', '', '', ''], 'filtr A, B; K207')):
        yc = 58.42
        u = {9: 'GND', 10: '+5V4'}
        for i in range(8):
            u[1 + i] = ins[i]; u[18 - i] = outs[i]
        d.S('Transistor_Array:ULN2803A', ref, 'TBD62083AFNG', x0, yc, fp='Package_SO:SOIC-18W_7.5x11.6mm_P1.27mm', nets=u, note=note, rp=(4.0, 15.5), vp=(4.0, 18.0))
        for i in range(8):
            yy = yc - 5.08 + 2.54 * i
            if ins[i] == 'GND':
                d.W((x0 - 10.16, yy), (x0 - 12.7, yy))
            else:
                d.W((x0 - 10.16, yy), (x0 - 15.24, yy)); d.L(ins[i], x0 - 15.24, yy, 180)
            if outs[i]:
                d.W((x0 + 10.16, yy), (x0 + 15.24, yy)); d.H(outs[i], x0 + 15.24, yy, 0, 'output')
            else:
                d.N(x0 + 10.16, yy)
        if 'GND' in ins:
            d.W((x0 - 12.7, yc + 2.54), (x0 - 12.7, yc + 15.24)); d.P('GND', x0 - 12.7, yc + 15.24)
        d.W((x0 + 10.16, yc - 7.62), (x0 + 12.7, yc - 7.62), (x0 + 12.7, yc - 10.16)); d.P('+5V4', x0 + 12.7, yc - 10.16)
        d.W((x0, yc + 17.78), (x0, yc + 20.32)); d.P('GND', x0, yc + 20.32)
    d.T(142.24, 86.36, 'Civky rele 237 Ohm mezi +5V4 a vystupem budice; diody budice ke COM', 1.0)
    # ---------------- DAC
    d.T(233.68, 83.82, 'DAC prahu MCP4728 0x60', 1.27, True)
    d.T(233.68, 86.36, 'EEPROM: A = B = C 4048 (+0,5 V), D 2048', 1.0)
    XD, YD = 251.46, 109.22
    d.S('Analog_DAC:MCP4728', 'U605', 'MCP4728-E/UN', XD, YD, fp='Package_SO:MSOP-10_3x3mm_P0.5mm',
        nets={1: '+3V3_D', 10: 'GND', 2: 'SCL2', 3: 'SDA2', 4: 'LDAC', 5: '', 6: 'TH_A_DAC', 7: 'TH_B_DAC', 8: 'TH_C_DAC', 9: 'VREF1024'}, rp=(4.0, 13.0), vp=(4.0, 15.5))
    for dy, nm in ((-2.54, 'SCL2'), (0, 'SDA2'), (2.54, 'LDAC')):
        d.W((XD - 15.24, YD + dy), (XD - 20.32, YD + dy)); d.L(nm, XD - 20.32, YD + dy, 180)
    d.N(XD - 15.24, YD + 5.08)
    for dy, nm in ((-2.54, 'TH_A_DAC'), (0, 'TH_B_DAC'), (2.54, 'TH_C_DAC'), (5.08, 'VREF1024')):
        d.W((XD + 15.24, YD + dy), (XD + 20.32, YD + dy)); d.H(nm, XD + 20.32, YD + dy, 0, 'output')
    d.W((XD, YD - 7.62), (XD, YD - 20.32)); d.P('+3V3_D', XD, YD - 20.32)
    d.W((XD, YD - 20.32), (XD + 12.7, YD - 20.32))
    d.S(C, 'C605', '100n', XD + 12.7, YD - 16.51, fp=C0402, nets={1: '+3V3_D', 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', XD + 12.7, YD - 12.7)
    d.W((XD, YD + 10.16), (XD, YD + 12.7)); d.P('GND', XD, YD + 12.7)
    # ---------------- ADC
    d.T(182.88, 124.46, 'ADC ADS1115 0x48: AIN0..2 detektory A, B, C; AIN3 +5V4 / 2', 1.27, True)
    XA, YA = 254.0, 147.32
    d.S('Analog_ADC:ADS1115IDGS', 'U601', 'ADS1115IDGS', XA, YA, fp='Package_SO:TSSOP-10_3x3mm_P0.5mm',
        nets={1: 'GND', 2: 'ALERT', 3: 'GND', 4: 'AIN0', 5: 'AIN1', 6: 'AIN2', 7: 'AIN3', 8: '+3V3_D', 9: 'SDA2', 10: 'SCL2'})
    for i in range(4):
        d.W((XA - 10.16, YA - 2.54 + 2.54 * i), (XA - 12.7, YA - 2.54 + 2.54 * i)); d.L('AIN%d' % i, XA - 12.7, YA - 2.54 + 2.54 * i, 180)
    d.W((XA + 10.16, YA - 5.08), (XA + 12.7, YA - 5.08)); d.L('ALERT', XA + 12.7, YA - 5.08, 0)
    d.W((XA + 10.16, YA), (XA + 12.7, YA)); d.L('SCL2', XA + 12.7, YA, 0)
    d.W((XA + 10.16, YA + 2.54), (XA + 12.7, YA + 2.54)); d.L('SDA2', XA + 12.7, YA + 2.54, 0)
    d.W((XA + 10.16, YA + 5.08), (XA + 12.7, YA + 5.08), (XA + 12.7, YA + 7.62)); d.P('GND', XA + 12.7, YA + 7.62)
    d.W((XA, YA - 12.7), (XA, YA - 15.24)); d.P('+3V3_D', XA, YA - 15.24)
    d.W((XA, YA - 15.24), (XA - 10.16, YA - 15.24))
    d.S(C, 'C601', '100n', XA - 10.16, YA - 11.43, fp=C0402, nets={1: '+3V3_D', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', XA - 10.16, YA - 7.62)
    d.W((XA, YA + 10.16), (XA, YA + 12.7)); d.P('GND', XA, YA + 12.7)
    for i, (h, rr, cc) in enumerate((('DET_A', 'R641', 'C641'), ('DET_B', 'R642', 'C642'), ('DET_C', 'R643', 'C643'))):
        yy = 128.27 + i * 11.43
        d.H(h, 182.88, yy, 180, 'input'); d.W((182.88, yy), (186.69, yy))
        d.S(R, rr, '10k', 190.5, yy, rot=90, fp=R0402, nets={1: h, 2: 'AIN%d' % i}, rp=ABOVE[0], vp=ABOVE[1])
        d.W((194.31, yy), (205.74, yy)); d.L('AIN%d' % i, 205.74, yy, 0)
        d.S(C, cc, '100n', 198.12, yy + 3.81, fp=C0402, nets={1: 'AIN%d' % i, 2: 'GND'}); d.P('GND', 198.12, yy + 7.62)
    d.P('+5V4', 215.9, 137.16)
    d.S(R, 'R644', '100k', 215.9, 140.97, fp=R0402, nets={1: '+5V4', 2: 'AIN3'})
    d.S(R, 'R645', '100k', 215.9, 148.59, fp=R0402, nets={1: 'AIN3', 2: 'GND'}); d.P('GND', 215.9, 152.4)
    d.W((215.9, 144.78), (231.14, 144.78)); d.L('AIN3', 231.14, 144.78, 0)
    d.S(C, 'C644', '100n', 223.52, 148.59, fp=C0402, nets={1: 'AIN3', 2: 'GND'}); d.P('GND', 223.52, 152.4)
    # ---------------- teplota a EEPROM
    d.T(15.24, 121.92, 'TMP117 0x49, EEPROM 24LC256 0x50', 1.27, True)
    d.T(15.24, 124.46, 'TMP117 mezi U103 a U203; EEPROM = kalibrace modulu', 1.0)
    XT, YT = 45.72, 142.24
    d.S('Sensor_Temperature:TMP117xxDRV', 'U606', 'TMP117AIDRV', XT, YT, fp='Package_SON:WSON-6-1EP_2x2mm_P0.65mm_EP1x1.6mm',
        nets={1: 'SCL2', 2: 'GND', 3: '', 4: '+3V3_D', 5: '+3V3_D', 6: 'SDA2'}, note='ADD0 = V+ -> 0x49', rp=(12.0, 3.0), vp=(12.0, 5.5))
    d.W((XT - 10.16, YT - 5.08), (XT - 15.24, YT - 5.08)); d.L('SDA2', XT - 15.24, YT - 5.08, 180)
    d.W((XT - 10.16, YT - 2.54), (XT - 15.24, YT - 2.54)); d.L('SCL2', XT - 15.24, YT - 2.54, 180)
    d.W((XT - 10.16, YT + 2.54), (XT - 12.7, YT + 2.54)); d.P('+3V3_D', XT - 12.7, YT + 2.54, 90)
    d.N(XT + 10.16, YT - 5.08)
    d.W((XT, YT - 10.16), (XT, YT - 12.7)); d.P('+3V3_D', XT, YT - 12.7)
    d.W((XT, YT - 12.7), (XT + 15.24, YT - 12.7))
    d.S(C, 'C607', '100n', XT + 15.24, YT - 8.89, fp=C0402, nets={1: '+3V3_D', 2: 'GND'}); d.P('GND', XT + 15.24, YT - 5.08)
    d.W((XT, YT + 10.16), (XT, YT + 12.7)); d.P('GND', XT, YT + 12.7)
    XE, YE = 45.72, 177.8
    d.S('Memory_EEPROM:24LC256', 'U607', '24LC256-I/SN', XE, YE, fp='Package_SO:SOIC-8_3.9x4.9mm_P1.27mm',
        nets={1: 'GND', 2: 'GND', 3: 'GND', 4: 'GND', 5: 'SDA2', 6: 'SCL2', 7: 'GND', 8: '+3V3_D'}, rp=(2.54, -9.0, 'left'), vp=(2.54, 10.5, 'left'))
    for k in range(3):
        d.W((XE - 10.16, YE - 2.54 + 2.54 * k), (XE - 12.7, YE - 2.54 + 2.54 * k))
    d.W((XE - 12.7, YE - 2.54), (XE - 12.7, YE + 5.08)); d.P('GND', XE - 12.7, YE + 5.08)
    d.W((XE + 10.16, YE - 2.54), (XE + 15.24, YE - 2.54)); d.L('SDA2', XE + 15.24, YE - 2.54, 0)
    d.W((XE + 10.16, YE), (XE + 15.24, YE)); d.L('SCL2', XE + 15.24, YE, 0)
    d.W((XE + 10.16, YE + 2.54), (XE + 12.7, YE + 2.54), (XE + 12.7, YE + 5.08)); d.P('GND', XE + 12.7, YE + 5.08)
    d.W((XE, YE - 7.62), (XE, YE - 10.16)); d.P('+3V3_D', XE, YE - 10.16)
    d.W((XE, YE - 10.16), (XE - 20.32, YE - 10.16))
    d.S(C, 'C608', '100n', XE - 20.32, YE - 6.35, fp=C0402, nets={1: '+3V3_D', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', XE - 20.32, YE - 2.54)
    d.W((XE, YE + 7.62), (XE, YE + 10.16)); d.P('GND', XE, YE + 10.16)
    # ---------------- blokovani expanderu a budicu
    d.T(124.46, 147.32, 'Blokovani U602, U603 (+3V3_D), U604, U609 (+5V4)', 1.0)
    for i, (ref, net) in enumerate((('C602', '+3V3_D'), ('C603', '+3V3_D'), ('C604', '+5V4'), ('C609', '+5V4'))):
        x = 129.54 + i * 10.16
        d.P(net, x, 152.4); d.S(C, ref, '100n', x, 156.21, fp=C0402, nets={1: net, 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', x, 160.02)
    return d
