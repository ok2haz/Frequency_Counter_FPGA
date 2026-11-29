# List "Rizeni": J601, I2C2, expandery, pull-down, budice rele, DAC, ADC, TMP117, EEPROM
from kdraw import Doc
from s_common import R, C, R0402, R0603, C0402, C0603, LEFT, RIGHT, ABOVE, BELOW

DRV = ['K106_D', 'K101_D', 'K102_D', 'K104_D', 'K206_D', 'K201_D', 'K202_D', 'K204_D', 'K105_D', 'K205_D', 'K107_D', 'K207_D']
HYS = ['HYS_A1', 'HYS_A2', 'HYS_A3', 'HYS_C', 'HYS_B1', 'HYS_B2', 'HYS_B3', 'HYS_D']
HIER = DRV + HYS + ['TH_A_DAC', 'TH_B_DAC', 'TH_CD_DAC', 'VREF1024', 'DET_A', 'DET_B', 'DET_C', 'DET_D', 'OE_OUT', 'RST_C16', 'RST_D16', 'DIV_C0', 'DIV_C1', 'DIV_D0', 'DIV_D1', 'PG_5V3', 'PG_3V3', 'PG_A', 'PG_B', 'VBUS']
REL = ['REL_CAL_A', 'REL_AC_A', 'REL_50_A', 'REL_X1_A', 'REL_CAL_B', 'REL_AC_B', 'REL_50_B', 'REL_X1_B']

def build():
    d = Doc('rizeni.kicad_sch', 'Rizeni: J601, I2C2, expandery, rele, DAC, ADC', paper='A3',
            comment='I2C2: 0x48 ADC, 0x20/0x21 expandery, 0x60 DAC, 0x49 TMP117, 0x50 EEPROM')
    d.T(15.24, 22.86, 'Rizeni modulu (I2C2 z desky STM)', 1.8, True)
    # ---------------- J601 (o 10,16 mm vpravo: misto pro globalni navesti vlevo od konektoru)
    d.xf = lambda x: x + 10.16
    nets = {k: '' for k in range(1, 21)}
    nets.update({1: 'GND', 2: 'GND', 10: 'GND', 19: 'VBUS', 20: 'VBUS', 14: 'SDA2', 15: 'SCL2', 7: 'EXP_RST_J', 8: 'EXP_INT_J', 11: 'ALERT_J'})
    d.S('Connector_Generic:Conn_01x20', 'J601', 'FPC 20p 1mm', 35.56, 78.74, nets=nets, note='J4 desky STM: AFA11-S20GLA-00, 0,5 A/kontakt',
        rp=(0, -26.0, None), vp=(0, 28.5, None))
    y = lambda k: 55.88 + 2.54 * (k - 1)
    for k in (3, 4, 5, 6, 9, 12, 13, 16, 17, 18):
        d.N(30.48, y(k))
    d.W((30.48, y(1)), (25.4, y(1))); d.W((30.48, y(2)), (25.4, y(2))); d.W((25.4, y(1)), (25.4, y(2))); d.P('GND', 25.4, y(2) + 0.0)
    d.W((30.48, y(10)), (27.94, y(10))); d.P('GND', 27.94, y(10), 270)
    d.W((30.48, y(19)), (20.32, y(19))); d.W((30.48, y(20)), (25.4, y(20))); d.W((25.4, y(19)), (25.4, y(20))); d.P('VBUS', 25.4, y(19)); d.H('VBUS', 20.32, y(19), 180, 'passive')
    for k, nm in ((7, 'EXP_RST_J'), (8, 'EXP_INT_J'), (11, 'ALERT_J'), (14, 'SDA2'), (15, 'SCL2')):
        d.W((30.48, y(k)), (20.32, y(k))); d.G(nm, 20.32, y(k), 180)
    d.T(15.24, 111.76, 'J601 <-> J4 "Board 2" desky STM: GND 1, 2, 10;', 1.0)
    d.T(15.24, 114.3, 'VBUS 19, 20; I2C2 14, 15; RESET 7; INT U603 8; ALERT 11; ostatni NC', 1.0)
    d.xf = lambda x: x
    # pull-upy
    d.T(40.64, 25.4, 'Pull-upy, nikdy General Call 0x06 na I2C2', 1.0)
    d.P('+3V3_D', 35.56, 30.48); d.W((35.56, 30.48), (35.56, 33.02)); d.W((35.56, 33.02), (71.12, 33.02))
    for i, (ref, val, nm) in enumerate((('R601', '2k2', 'SDA2'), ('R602', '2k2', 'SCL2'), ('R603', '10k', 'EXP_RST'),
                                        ('R605', '10k', 'ALERT'), ('R606', '10k', 'EXP_INT'))):
        x = 35.56 + i * 8.89
        d.S(R, ref, val, x, 36.83, fp=R0603, nets={1: '+3V3_D', 2: nm}, rp=(1.6, -0.9, 'left'), vp=(1.6, 1.6, 'left'))
        if nm in ('EXP_RST', 'ALERT', 'EXP_INT'):
            # seriovy 1k k J601 (ochrana vstupu STM, stejne jako u PG)
            xs = x + 4.445
            d.W((x, 40.64), (x, 41.91)); d.W((x, 41.91), (x, 43.18)); d.G(nm, x, 43.18, 270)
            d.W((x, 41.91), (xs, 41.91)); d.W((xs, 41.91), (xs, 53.34))
            d.S(R, {'EXP_RST': 'R624', 'ALERT': 'R625', 'EXP_INT': 'R626'}[nm], '1k', xs, 57.15, fp=R0603, nets={1: nm, 2: nm + '_J'}, rp=(1.6, -0.9, 'left'), vp=(1.6, 1.6, 'left'))
            d.W((xs, 60.96), (xs, 63.5)); d.G(nm + '_J', xs, 63.5, 270)
        else:
            d.W((x, 40.64), (x, 43.18))
            d.G(nm, x, 43.18, 270)
    # pull-upy PG zdroju (otevreny kolektor), jednotlive signaly na J601 3 az 6
    d.T(40.64, 195.58, 'Pull-upy PG zdroju (otevreny kolektor); cteni v U603 GPB0-3', 1.0)
    d.P('+3V3_D', 48.26, 198.12); d.W((48.26, 198.12), (48.26, 200.66), (74.93, 200.66))
    for i, (ref, nm) in enumerate((('R604', 'PG_5V3'), ('R607', 'PG_3V3'), ('R608', 'PG_A'), ('R609', 'PG_B'))):
        x = 48.26 + i * 8.89
        d.S(R, ref, '10k', x, 204.47, fp=R0603, nets={1: '+3V3_D', 2: nm}, rp=(1.6, -0.9, 'left'), vp=(1.6, 1.6, 'left'))
        d.W((x, 208.28), (x, 210.82)); d.H(nm, x, 210.82, 270, 'input')
    # ---------------- expander 0x20
    d.T(88.9, 27.94, 'U602 I2C 0x20 (A2 A1 A0 = 000): rele kanalu A, B; hystereze', 1.27, True)
    u = {9: '+3V3_D', 10: 'GND', 12: 'SCL2', 13: 'SDA2', 15: 'GND', 16: 'GND', 17: 'GND', 18: 'EXP_RST', 19: '', 20: ''}
    for i in range(8):
        u[21 + i] = REL[i]; u[1 + i] = HYS[i]
    d.S('Interface_Expansion:MCP23017x-x-SS', 'U602', 'MCP23017-E/SS', 104.14, 68.58, fp='Package_SO:SSOP-28_5.3x10.2mm_P0.65mm', nets=u)
    X0, Y0 = 104.14, 68.58
    d.W((X0 - 12.7, Y0 - 20.32), (X0 - 17.78, Y0 - 20.32)); d.G('SCL2', X0 - 17.78, Y0 - 20.32, 180)
    d.W((X0 - 12.7, Y0 - 17.78), (X0 - 17.78, Y0 - 17.78)); d.G('SDA2', X0 - 17.78, Y0 - 17.78, 180)
    d.N(X0 - 12.7, Y0 - 5.08); d.N(X0 - 12.7, Y0 - 2.54)
    d.W((X0 - 12.7, Y0 + 2.54), (X0 - 17.78, Y0 + 2.54)); d.G('EXP_RST', X0 - 17.78, Y0 + 2.54, 180)
    for k in range(3):
        d.W((X0 - 12.7, Y0 + 15.24 + 2.54 * k), (X0 - 15.24, Y0 + 15.24 + 2.54 * k))
    d.W((X0 - 15.24, Y0 + 15.24), (X0 - 15.24, Y0 + 22.86)); d.P('GND', X0 - 15.24, Y0 + 22.86)
    for i in range(8):
        yy = Y0 - 20.32 + 2.54 * i
        d.W((X0 + 12.7, yy), (X0 + 17.78, yy)); d.G(REL[i], X0 + 17.78, yy, 0)
        yy = Y0 + 2.54 + 2.54 * i
        d.W((X0 + 12.7, yy), (X0 + 17.78, yy)); d.H(HYS[i], X0 + 17.78, yy, 0, 'output')
    d.W((X0, Y0 - 25.4), (X0, Y0 - 27.94)); d.P('+3V3_D', X0, Y0 - 27.94)
    d.W((X0, Y0 + 25.4), (X0, Y0 + 27.94)); d.P('GND', X0, Y0 + 27.94)
    # ---------------- expander 0x21
    d.T(83.82, 111.76, 'U603 I2C 0x21 (A2 A1 A0 = 001): U609, C, D, OE, PG', 1.27, True)
    X1, Y1 = 104.14, 144.78
    # Razeni pro DPS (28. 11.): GPA0-3 = U609 IN1-4 ve stejnem poradi, GPA4-6 = kanal C, GPA7 = OE (jen vystup),
    # GPB0-3 = PG (vstupy, jeden nibble), GPB4-6 = kanal D (zrcadlove ke C: RST bit 4, DIV0 bit 5, DIV1 bit 6), GPB7 volny (jen vystup)
    GPA_U603 = ['REL_FLT_A', 'REL_FLT_B', 'C_SEL', 'D_SEL', 'RST_C16', 'DIV_C0', 'DIV_C1', 'OE_OUT']
    GPB_U603 = ['PG_5V3', 'PG_3V3', 'PG_A', 'PG_B', 'RST_D16', 'DIV_D0', 'DIV_D1', 'LED_STAT']
    u = {9: '+3V3_D', 10: 'GND', 12: 'SCL2', 13: 'SDA2', 15: '+3V3_D', 16: 'GND', 17: 'GND', 18: 'EXP_RST', 19: 'EXP_INT', 20: ''}
    for i in range(8):
        u[21 + i] = GPA_U603[i]; u[1 + i] = GPB_U603[i]
    d.S('Interface_Expansion:MCP23017x-x-SS', 'U603', 'MCP23017-E/SS', X1, Y1, fp='Package_SO:SSOP-28_5.3x10.2mm_P0.65mm', nets=u, note='A0 = 1 -> 0x21')
    d.W((X1 - 12.7, Y1 - 20.32), (X1 - 17.78, Y1 - 20.32)); d.G('SCL2', X1 - 17.78, Y1 - 20.32, 180)
    d.W((X1 - 12.7, Y1 - 17.78), (X1 - 17.78, Y1 - 17.78)); d.G('SDA2', X1 - 17.78, Y1 - 17.78, 180)
    d.N(X1 - 12.7, Y1 - 5.08)
    d.W((X1 - 12.7, Y1 - 2.54), (X1 - 17.78, Y1 - 2.54)); d.G('EXP_INT', X1 - 17.78, Y1 - 2.54, 180)
    d.W((X1 - 12.7, Y1 + 2.54), (X1 - 17.78, Y1 + 2.54)); d.G('EXP_RST', X1 - 17.78, Y1 + 2.54, 180)
    d.W((X1 - 12.7, Y1 + 15.24), (X1 - 17.78, Y1 + 15.24)); d.P('+3V3_D', X1 - 17.78, Y1 + 15.24, 90)
    d.W((X1 - 12.7, Y1 + 17.78), (X1 - 15.24, Y1 + 17.78)); d.W((X1 - 12.7, Y1 + 20.32), (X1 - 15.24, Y1 + 20.32))
    d.W((X1 - 15.24, Y1 + 17.78), (X1 - 15.24, Y1 + 22.86)); d.P('GND', X1 - 15.24, Y1 + 22.86)
    for names, y00 in ((GPA_U603, Y1 - 20.32), (GPB_U603, Y1 + 2.54)):
        for i, nm in enumerate(names):
            yy = y00 + 2.54 * i
            if not nm:
                d.N(X1 + 12.7, yy); continue
            d.W((X1 + 12.7, yy), (X1 + 17.78, yy))
            if nm.startswith('PG_'):
                d.H(nm, X1 + 17.78, yy, 0, 'input')
            elif nm in ('C_SEL', 'D_SEL', 'REL_FLT_A', 'REL_FLT_B', 'LED_STAT'):
                d.G(nm, X1 + 17.78, yy, 0)
            else:
                d.H(nm, X1 + 17.78, yy, 0, 'output')
    d.W((X1, Y1 - 25.4), (X1, Y1 - 27.94)); d.P('+3V3_D', X1, Y1 - 27.94)
    d.W((X1, Y1 + 25.4), (X1, Y1 + 27.94)); d.P('GND', X1, Y1 + 27.94)
    d.T(142.24, 127.0, 'Po zapnuti (vystupy expanderu = vstupy):', 1.0)
    d.T(142.24, 129.54, 'rele bez proudu, hystereze 0, OE = Hi-Z', 1.0)
    # ---------------- pull-down site
    d.T(142.24, 91.44, 'Pull-down 100k (4x 0603 v siti)', 1.27, True)
    # jen pro TMUX6112 (vnitrni pull-down SELx 6 MOhm je proti svodu vstupu expanderu malo); vstupy TBD62083A maji vnitrni pull-down (DS ekviv. obvod)
    packs = [('RN601', HYS[:4]), ('RN602', HYS[4:])]
    for i, (ref, nn) in enumerate(packs):
        x = 147.32 + i * 17.78
        pins = {8: nn[0], 7: nn[1], 6: nn[2], 5: nn[3], 1: 'GND', 2: 'GND', 3: 'GND', 4: 'GND'}
        d.S('Device:R_Pack04', ref, '4x100k', x, 111.76, fp='Resistor_SMD:R_Array_Convex_4x0603', nets=pins, rp=(4.0, 3.0), vp=(4.0, 5.3))
        for k, nm in enumerate(nn):
            xp = x - 5.08 + 2.54 * k
            if not nm:
                d.N(xp, 106.68); continue
            d.W((xp, 106.68), (xp, 104.14))
            if nm in HYS or nm in ('RST_C16', 'RST_D16', 'OE_OUT'):
                d.H(nm, xp, 104.14, 90, 'output')
            else:
                d.G(nm, xp, 104.14, 90)
        d.W((x - 5.08, 116.84), (x + 2.54, 116.84)); d.W((x - 5.08, 116.84), (x - 5.08, 119.38)); d.P('GND', x - 5.08, 119.38)
    # ---------------- budice rele
    d.T(142.24, 30.48, 'Budice civek TBD62083AFNG (vyvody = ULN2803A), COM na +5V3', 1.27, True)
    for (ref, x0, ins, outs, note) in (('U604', 162.56, REL, DRV[:8], 'rele kanalu A a B'),
                                        ('U609', 220.98, ['REL_FLT_A', 'REL_FLT_B', 'C_SEL', 'D_SEL', 'GND', 'GND', 'GND', 'GND'], DRV[8:] + ['', '', '', ''], 'filtr A, B; K107, K207')):
        yc = 58.42
        u = {9: 'GND', 10: '+5V3'}
        for i in range(8):
            u[1 + i] = ins[i]; u[18 - i] = outs[i]
        d.S('Transistor_Array:ULN2803A', ref, 'TBD62083AFNG', x0, yc, fp='Package_SO:SOIC-18W_7.5x11.6mm_P1.27mm', nets=u, note=note, rp=(4.0, 15.5), vp=(4.0, 18.0))
        for i in range(8):
            yy = yc - 5.08 + 2.54 * i
            if ins[i] == 'GND':
                d.W((x0 - 10.16, yy), (x0 - 12.7, yy))
            else:
                d.W((x0 - 10.16, yy), (x0 - 15.24, yy)); d.G(ins[i], x0 - 15.24, yy, 180)
            if outs[i]:
                d.W((x0 + 10.16, yy), (x0 + 15.24, yy)); d.H(outs[i], x0 + 15.24, yy, 0, 'output')
            else:
                d.N(x0 + 10.16, yy)
        if 'GND' in ins:
            d.W((x0 - 12.7, yc + 5.08), (x0 - 12.7, yc + 15.24)); d.P('GND', x0 - 12.7, yc + 15.24)
        d.W((x0 + 10.16, yc - 7.62), (x0 + 12.7, yc - 7.62), (x0 + 12.7, yc - 10.16)); d.P('+5V3', x0 + 12.7, yc - 10.16)
        d.W((x0, yc + 17.78), (x0, yc + 20.32)); d.P('GND', x0, yc + 20.32)
    d.T(142.24, 86.36, 'Civky rele 237 Ohm mezi +5V3 a vystupem budice; diody budice ke COM', 1.0)
    # ---------------- DAC
    d.T(259.08, 83.82, 'U605 DAC prahu MCP4728 I2C 0x60 (adresa z EEPROM DAC, vychozi 000)', 1.27, True)
    d.T(259.08, 86.36, 'EEPROM: A = B = C 4048 (+0,5 V), D 2048; C vystup spolecny pro kanaly C a D', 1.0)
    d.T(259.08, 88.9, 'LDAC = GND', 1.0)
    XD, YD = 276.86, 109.22
    d.S('Analog_DAC:MCP4728', 'U605', 'MCP4728-E/UN', XD, YD, fp='Package_SO:MSOP-10_3x3mm_P0.5mm',
        nets={1: '+3V3_D', 10: 'GND', 2: 'SCL2', 3: 'SDA2', 4: 'GND', 5: '', 6: 'TH_A_DAC', 7: 'TH_B_DAC', 8: 'TH_CD_DAC', 9: 'VREF1024'}, rp=(4.0, 13.0), vp=(4.0, 15.5))
    for dy, nm in ((-2.54, 'SCL2'), (0, 'SDA2')):
        d.W((XD - 15.24, YD + dy), (XD - 20.32, YD + dy)); d.G(nm, XD - 20.32, YD + dy, 180)
    d.W((XD - 15.24, YD + 2.54), (XD - 17.78, YD + 2.54)); d.P('GND', XD - 17.78, YD + 2.54, 90)
    d.N(XD - 15.24, YD + 5.08)
    for dy, nm in ((-2.54, 'TH_A_DAC'), (0, 'TH_B_DAC'), (2.54, 'TH_CD_DAC'), (5.08, 'VREF1024')):
        d.W((XD + 15.24, YD + dy), (XD + 20.32, YD + dy)); d.H(nm, XD + 20.32, YD + dy, 0, 'output')
    d.W((XD, YD - 7.62), (XD, YD - 20.32)); d.P('+3V3_D', XD, YD - 20.32)
    d.W((XD, YD - 20.32), (XD + 12.7, YD - 20.32))
    d.S(C, 'C605', '100n', XD + 12.7, YD - 16.51, fp=C0603, nets={1: '+3V3_D', 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', XD + 12.7, YD - 12.7)
    d.W((XD, YD + 10.16), (XD, YD + 12.7)); d.P('GND', XD, YD + 12.7)
    # ---------------- ADC
    d.T(182.88, 124.46, 'U601 ADC ADS1115 I2C 0x48 (ADDR = GND): AIN0..3 detektory A, B, C, D', 1.27, True)
    XA, YA = 279.4, 147.32
    d.S('Analog_ADC:ADS1115IDGS', 'U601', 'ADS1115IDGS', XA, YA, fp='Package_SO:TSSOP-10_3x3mm_P0.5mm',
        nets={1: 'GND', 2: 'ALERT', 3: 'GND', 4: 'DET_A', 5: 'DET_B', 6: 'AIN2', 7: 'AIN3', 8: '+3V3_D', 9: 'SDA2', 10: 'SCL2'})
    for i in range(4):
        d.W((XA - 10.16, YA - 2.54 + 2.54 * i), (XA - 12.7, YA - 2.54 + 2.54 * i))
        if i < 2:
            d.L(('DET_A', 'DET_B')[i], XA - 12.7, YA - 2.54 + 2.54 * i, 180)
        else:
            d.G('AIN%d' % i, XA - 12.7, YA - 2.54 + 2.54 * i, 180)
    d.W((XA + 10.16, YA - 5.08), (XA + 12.7, YA - 5.08)); d.G('ALERT', XA + 12.7, YA - 5.08, 0)
    d.W((XA + 10.16, YA), (XA + 12.7, YA)); d.G('SCL2', XA + 12.7, YA, 0)
    d.W((XA + 10.16, YA + 2.54), (XA + 12.7, YA + 2.54)); d.G('SDA2', XA + 12.7, YA + 2.54, 0)
    d.W((XA + 10.16, YA + 5.08), (XA + 12.7, YA + 5.08), (XA + 12.7, YA + 7.62)); d.P('GND', XA + 12.7, YA + 7.62)
    d.W((XA, YA - 12.7), (XA, YA - 15.24)); d.P('+3V3_D', XA, YA - 15.24)
    d.W((XA, YA - 15.24), (XA - 10.16, YA - 15.24))
    d.S(C, 'C601', '100n', XA - 10.16, YA - 11.43, fp=C0603, nets={1: '+3V3_D', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', XA - 10.16, YA - 7.62)
    d.W((XA, YA + 10.16), (XA, YA + 12.7)); d.P('GND', XA, YA + 12.7)
    for i, (h, rr, cc) in enumerate((('DET_A', 'R641', 'C641'), ('DET_B', 'R642', 'C642'), ('DET_C', 'R643', 'C643'), ('DET_D', 'R644', 'C644'))):
        yy = 128.27 + i * 11.43
        d.H(h, 182.88, yy, 180, 'input'); d.W((182.88, yy), (186.69, yy))
        if i < 2:   # AD8307: vystup 12,5 kOhm s C64x 10n = jediny pol 1,3 kHz (audit 2026-11-29 bod 9)
            d.W((186.69, yy), (205.74, yy)); d.L(h, 205.74, yy, 0)
            d.S(C, cc, '10n', 198.12, yy + 3.81, fp=C0603, nets={1: h, 2: 'GND'}, note='s 12,5 kOhm vystupu AD8307 pol 1,3 kHz'); d.P('GND', 198.12, yy + 7.62)
            continue
        d.S(R, rr, '10k', 190.5, yy, rot=90, fp=R0603, nets={1: h, 2: 'AIN%d' % i}, rp=ABOVE[0], vp=ABOVE[1])
        d.W((194.31, yy), (205.74, yy)); d.G('AIN%d' % i, 205.74, yy, 0)
        d.S(C, cc, '100n', 198.12, yy + 3.81, fp=C0603, nets={1: 'AIN%d' % i, 2: 'GND'}); d.P('GND', 198.12, yy + 7.62)
    # ---------------- teplota a EEPROM
    d.T(15.24, 121.92, 'U606 TMP117 I2C 0x49 (ADD0 = V+)', 1.27, True)
    d.T(15.24, 127.0, 'U607 EEPROM 24LC256 I2C 0x50 (A2 A1 A0 = 000)', 1.0)
    d.T(15.24, 124.46, 'TMP117 mezi U103 a U203; EEPROM = kalibrace modulu', 1.0)
    XT, YT = 45.72, 142.24
    d.S('Sensor_Temperature:TMP117xxDRV', 'U606', 'TMP117AIDRV', XT, YT, fp='Package_SON:WSON-6-1EP_2x2mm_P0.65mm_EP1x1.6mm',
        nets={1: 'SCL2', 2: 'GND', 3: '', 4: '+3V3_D', 5: '+3V3_D', 6: 'SDA2'}, note='ADD0 = V+ -> 0x49', rp=(12.0, 3.0), vp=(12.0, 5.5))
    d.W((XT - 10.16, YT - 5.08), (XT - 15.24, YT - 5.08)); d.G('SDA2', XT - 15.24, YT - 5.08, 180)
    d.W((XT - 10.16, YT - 2.54), (XT - 15.24, YT - 2.54)); d.G('SCL2', XT - 15.24, YT - 2.54, 180)
    d.W((XT - 10.16, YT + 2.54), (XT - 12.7, YT + 2.54)); d.P('+3V3_D', XT - 12.7, YT + 2.54, 90)
    d.N(XT + 10.16, YT - 5.08)
    d.W((XT, YT - 10.16), (XT, YT - 12.7)); d.P('+3V3_D', XT, YT - 12.7)
    d.W((XT, YT - 12.7), (XT + 15.24, YT - 12.7))
    d.S(C, 'C607', '100n', XT + 15.24, YT - 8.89, fp=C0603, nets={1: '+3V3_D', 2: 'GND'}); d.P('GND', XT + 15.24, YT - 5.08)
    d.W((XT, YT + 10.16), (XT, YT + 12.7)); d.P('GND', XT, YT + 12.7)
    XE, YE = 45.72, 177.8
    d.S('Memory_EEPROM:24LC256', 'U607', '24LC256-I/SN', XE, YE, fp='Package_SO:SOIC-8_3.9x4.9mm_P1.27mm',
        nets={1: 'GND', 2: 'GND', 3: 'GND', 4: 'GND', 5: 'SDA2', 6: 'SCL2', 7: 'EE_WP', 8: '+3V3_D'}, rp=(2.54, -9.0, 'left'), vp=(2.54, 10.5, 'left'))
    for k in range(3):
        d.W((XE - 10.16, YE - 2.54 + 2.54 * k), (XE - 12.7, YE - 2.54 + 2.54 * k))
    d.W((XE - 12.7, YE - 2.54), (XE - 12.7, YE + 5.08)); d.P('GND', XE - 12.7, YE + 5.08)
    d.W((XE + 10.16, YE - 2.54), (XE + 15.24, YE - 2.54)); d.G('SDA2', XE + 15.24, YE - 2.54, 0)
    d.W((XE + 10.16, YE), (XE + 15.24, YE)); d.G('SCL2', XE + 15.24, YE, 0)
    # WP: pull-up = zapis zakazany; JP601 zkratovat jen pri kalibraci (WP = GND -> zapis povolen, DS 24LC256)
    d.W((XE + 10.16, YE + 2.54), (XE + 24.13, YE + 2.54))
    d.S('Jumper:SolderJumper_2_Open', 'JP601', 'WP kalib.', XE + 20.32, YE + 7.62, rot=270, fp='Jumper:SolderJumper-2_P1.3mm_Open_RoundedPad1.0x1.5mm',
        nets={1: 'EE_WP', 2: 'GND'}, note='zkratovat jen pri zapisu kalibrace', rp=(2.0, -0.9, 'left'), vp=(2.0, 1.6, 'left'))
    d.P('GND', XE + 20.32, YE + 12.7)
    d.S(R, 'R615', '10k', XE + 27.94, YE + 2.54, rot=90, fp=R0603, nets={1: 'EE_WP', 2: '+3V3_D'}, rp=(0, 3.0, None), vp=(0, 5.3, None))
    d.W((XE + 31.75, YE + 2.54), (XE + 34.29, YE + 2.54)); d.P('+3V3_D', XE + 34.29, YE + 2.54, 270)
    d.T(XE + 24.13, YE + 11.43, 'WP = 1: zapis zakazan; JP601 jen pro kalibraci', 1.0)
    d.W((XE, YE - 7.62), (XE, YE - 10.16)); d.P('+3V3_D', XE, YE - 10.16)
    d.W((XE, YE - 10.16), (XE - 20.32, YE - 10.16))
    d.S(C, 'C608', '100n', XE - 20.32, YE - 6.35, fp=C0603, nets={1: '+3V3_D', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', XE - 20.32, YE - 2.54)
    d.W((XE, YE + 7.62), (XE, YE + 10.16)); d.P('GND', XE, YE + 10.16)
    # ---------------- blokovani expanderu a budicu
    d.T(147.32, 147.32, 'Blokovani U602, U603 (+3V3_D), U604, U609 (+5V3)', 1.0)
    for i, (ref, net) in enumerate((('C602', '+3V3_D'), ('C603', '+3V3_D'), ('C604', '+5V3'), ('C609', '+5V3'))):
        x = 152.4 + i * 10.16
        d.P(net, x, 152.4); d.S(C, ref, '100n', x, 156.21, fp=C0603, nets={1: net, 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', x, 160.02)
    d.T(147.32, 205.74, 'Mapa adres I2C2 (7 bit): 0x20 U602, 0x21 U603 (MCP23017), 0x48 U601 (ADS1115),', 1.0)
    d.T(147.32, 208.28, '0x49 U606 (TMP117), 0x50 U607 (24LC256), 0x60 U605 (MCP4728); bez kolize', 1.0)
    # ---------------- ESD ochrana linek J601 (USBLC6-4SC6, 3,5 pF/linku; VBUS pin na +3V3_D)
    XU, YU = 71.12, 91.44
    d.T(76.2, 104.14, 'ESD linek J601', 1.0)
    d.S('Power_Protection:USBLC6-4SC6', 'U608', 'USBLC6-4SC6', XU, YU, fp='Package_TO_SOT_SMD:SOT-23-6',
        nets={1: 'SDA2', 3: 'SCL2', 4: 'EXP_RST_J', 6: 'ALERT_J', 5: '+3V3_D', 2: 'GND'}, rp=(4.0, -6.0, 'left'), vp=(4.0, 6.5, 'left'))
    for dy, nm in ((-2.54, 'SDA2'), (0, 'SCL2'), (2.54, 'EXP_RST_J'), (5.08, 'ALERT_J')):
        d.W((XU - 7.62, YU + dy), (XU - 10.16, YU + dy)); d.G(nm, XU - 10.16, YU + dy, 180)
    d.W((XU, YU - 7.62), (XU, YU - 10.16)); d.P('+3V3_D', XU, YU - 10.16)
    d.W((XU, YU + 10.16), (XU, YU + 12.7)); d.P('GND', XU, YU + 12.7)
    # ---------------- ESD pro J601 pin 8 (INT U603): USBLC6-2SC6, I/O1 (1 = 6 uvnitr), I/O2 nevyuzity
    XV, YV = 358.14, 203.2
    d.T(340.36, 190.5, 'ESD J601 8 (EXP_INT)', 1.0)
    d.S('Power_Protection:USBLC6-2P6', 'U610', 'USBLC6-2SC6', XV, YV, fp='Package_TO_SOT_SMD:SOT-23-6',
        nets={1: 'EXP_INT_J', 5: '+3V3_D', 2: 'GND'}, rp=(6.5, -3.0, 'left'), vp=(6.5, 4.5, 'left'))
    d.W((XV - 5.08, YV), (XV - 7.62, YV)); d.G('EXP_INT_J', XV - 7.62, YV, 180)
    d.W((XV, YV - 5.08), (XV, YV - 7.62)); d.P('+3V3_D', XV, YV - 7.62)
    d.W((XV, YV + 7.62), (XV, YV + 10.16)); d.P('GND', XV, YV + 10.16)
    # ---------------- indikace napajeni a stav modulu (LED 0603, ~0,9 mA; vodorovne: zdroj vlevo, zem / zaporna vetev vpravo)
    LED, TP = 'Device:LED', 'Connector:TestPoint'
    FLED, FTP = 'LED_SMD:LED_0603_1608Metric', 'TestPoint:TestPoint_Pad_D1.5mm'
    d.T(241.3, 172.72, 'Indikace (LED 0603, ~0,9 mA)', 1.27, True)
    leds = (('+5V3', '3k3'), ('+3V3', '1k5'), ('+5V_A', '3k3'), ('-5V_A', '3k3'), ('+5V_B', '3k3'), ('-5V_B', '3k3'), ('LED_STAT', '1k5'))
    for i, (rail, rv) in enumerate(leds):
        y = 182.88 + i * 10.16
        x0 = 246.38
        rr, dd, mid = 'R%d' % (630 + i), 'D%d' % (601 + i), 'LED%d' % (601 + i)
        neg = rail.startswith('-')
        d.W((x0, y), (x0 + 2.54, y)); d.W((x0 + 10.16, y), (x0 + 12.7, y)); d.W((x0 + 20.32, y), (x0 + 22.86, y))
        if neg:
            # GND -> LED (A vlevo) -> R -> zaporna vetev
            d.P('GND', x0, y)
            d.S(LED, dd, 'zelena', x0 + 6.35, y, rot=180, fp=FLED, nets={2: 'GND', 1: mid}, rp=ABOVE[0], vp=ABOVE[1])
            d.S(R, rr, rv, x0 + 16.51, y, rot=90, fp=R0603, nets={1: mid, 2: rail}, rp=ABOVE[0], vp=ABOVE[1])
            d.P(rail, x0 + 22.86, y, 180)
        else:
            if rail == 'LED_STAT':
                d.G(rail, x0, y, 180)
            else:
                d.P(rail, x0, y)
            d.S(R, rr, rv, x0 + 6.35, y, rot=90, fp=R0603, nets={1: rail, 2: mid}, rp=ABOVE[0], vp=ABOVE[1])
            d.S(LED, dd, 'zelena', x0 + 16.51, y, rot=180, fp=FLED, nets={2: mid, 1: 'GND'}, rp=ABOVE[0], vp=ABOVE[1])
            d.P('GND', x0 + 22.86, y)
    d.T(241.3, 252.73, 'D607 = stav modulu z U603 GPB7 (jen vystup), firmware: blikani = OK, trvale = porucha', 1.0)
    # ---------------- testovaci body (TestPoint_Pad_D1.5mm)
    d.T(287.02, 172.72, 'Testovaci body', 1.27, True)
    k = [601]
    def tp(net, x, y, kind):
        ref = 'TP%d' % k[0]; k[0] += 1
        if kind == 'pos':                     # napajeci symbol nahore, TP pod nim (otoceny)
            d.P(net, x, y); d.W((x, y), (x, y + 2.54))
            d.S(TP, ref, '', x, y + 2.54, rot=180, fp=FTP, nets={1: net}, rp=(1.3, 3.2, 'left'), vp=(1.3, 5.5, 'left'))
        elif kind == 'neg':                   # TP nahore, zaporna vetev / zem dole
            d.S(TP, ref, '', x, y, fp=FTP, nets={1: net}, rp=(1.3, -3.6, 'left'), vp=(1.3, -1.3, 'left'))
            d.W((x, y), (x, y + 2.54)); d.P(net, x, y + 2.54, 180 if net.startswith('-') else 0)
        else:                                 # signal: TP nahore, navesti dolu
            d.S(TP, ref, '', x, y, fp=FTP, nets={1: net}, rp=(1.3, -3.6, 'left'), vp=(1.3, -1.3, 'left'))
            d.W((x, y), (x, y + 2.54))
            if kind == 'g':
                d.G(net, x, y + 2.54, 270)
            else:
                d.H(net, x, y + 2.54, 270, kind)
    for i, net in enumerate(('VBUS', '+5V3', '+3V3', '+3V3_ECL', '+3V3_D', '+2V5', '+5V_A', '+5V_B')):
        tp(net, 292.1 + i * 10.16, 180.34, 'pos')
    for i, net in enumerate(('-5V_A', '-5V_B', 'GND', 'GND', 'GND')):
        tp(net, 292.1 + i * 10.16, 200.66, 'neg')
    sig = [('SDA2', 'g'), ('SCL2', 'g'), ('DET_A', 'input'), ('DET_B', 'input'), ('DET_C', 'input'), ('DET_D', 'input'),
           ('TH_A', 'g'), ('TH_B', 'g'), ('TH_C', 'g'), ('TH_D', 'g'), ('VREF1024', 'output'),
           ('PG_5V3', 'input'), ('PG_3V3', 'input'), ('PG_A', 'input'), ('PG_B', 'input')]
    for i, (net, kind) in enumerate(sig):
        tp(net, 292.1 + i * 7.62, 220.98, kind)
    return d
