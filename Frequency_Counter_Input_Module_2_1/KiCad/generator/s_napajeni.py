# List "Napajeni": VBUS -> +5V3, +3V3 (LMR33630B), +-5V_A/B (LM27762), +3V57_CO (TLV759P), vetve +3V3, +2V5
from kdraw import Doc
from s_common import R, C, R0402, R0603, C0402, C0603, LEFT, ABOVE, BELOW

C0805, C1206 = 'Capacitor_SMD:C_0805_2012Metric', 'Capacitor_SMD:C_1206_3216Metric'
FB_FP = 'Inductor_SMD:L_0805_2012Metric'
HIER = ['PG_5V3', 'PG_3V3', 'PG_A', 'PG_B', '+5V3', '+3V3', '+3V3_ECL', '+3V3_D', '+3V57_CO', '+2V5', '+5V_A', '-5V_A', '+5V_B', '-5V_B']


def buck(d, X, Y, u, out, rt, rb, rr, cc, lref, pg):
    """LMR33630B: vstup VBUS_F shora (svisly privod v x = X - 40.64), vystup vpravo."""
    t = u + '_'
    d.S('Regulator_Switching:LMR33630BDDA', u, 'LMR33630BDDA', X, Y, fp='Package_SO:Texas_HSOP-8-1EP_3.9x4.9mm_P1.27mm_ThermalVias',
        nets={1: 'GND', 9: 'GND', 2: 'VBUS_F', 3: 'VBUS_F', 4: pg, 5: t + 'FB', 6: t + 'VCC', 7: t + 'BOOT', 8: t + 'SW'},
        rp=(-3.0, -12.7, None), vp=(-3.0, -10.2, None))
    # vstup a EN
    d.W((X - 40.64, Y - 5.08), (X - 10.16, Y - 5.08))
    d.W((X - 10.16, Y), (X - 12.7, Y), (X - 12.7, Y - 5.08))
    d.S(C, 'C%s1' % cc, '10u 50V', X - 20.32, Y - 1.27, fp=C1206, nets={1: 'VBUS_F', 2: 'GND'}); d.P('GND', X - 20.32, Y + 2.54)
    d.S(C, 'C%s2' % cc, '220n 50V', X - 33.02, Y - 1.27, fp=C0603, nets={1: 'VBUS_F', 2: 'GND'}, note='CHF podle DS LMR33630 tab. 9-2'); d.P('GND', X - 33.02, Y + 2.54)
    # VCC
    d.W((X - 10.16, Y + 5.08), (X - 15.24, Y + 5.08))
    d.S(C, 'C%s4' % cc, '1u', X - 15.24, Y + 8.89, fp=C0603, nets={1: t + 'VCC', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', X - 15.24, Y + 12.7)
    d.W((X, Y + 10.16), (X, Y + 12.7)); d.P('GND', X, Y + 12.7)
    # BOOT a SW
    d.W((X + 10.16, Y - 5.08), (X + 12.7, Y - 5.08), (X + 12.7, Y - 10.16))
    d.S(C, 'C%s3' % cc, '100n', X + 16.51, Y - 10.16, rot=90, fp=C0603, nets={1: t + 'BOOT', 2: t + 'SW'}, rp=ABOVE[0], vp=ABOVE[1])
    d.W((X + 20.32, Y - 10.16), (X + 20.32, Y - 2.54))
    d.W((X + 10.16, Y - 2.54), (X + 22.86, Y - 2.54))
    d.S('Device:L', lref, '2u2', X + 26.67, Y - 2.54, rot=90, fp='Inductor_SMD:L_Abracon_ASPI-4030S', nets={1: t + 'SW', 2: out},
        note='tab. 9-2 DS LMR33630', rp=ABOVE[0], vp=ABOVE[1])
    d.W((X + 30.48, Y - 2.54), (X + 50.8, Y - 2.54)); d.P(out, X + 45.72, Y - 2.54); d.H(out, X + 38.1, Y - 2.54, 90, 'passive')
    d.S(C, 'C%s5' % cc, '22u', X + 35.56, Y + 1.27, fp=C1206, nets={1: out, 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', X + 35.56, Y + 5.08)
    d.S(C, 'C%s6' % cc, '22u', X + 40.64, Y + 1.27, fp=C1206, nets={1: out, 2: 'GND'}); d.P('GND', X + 40.64, Y + 5.08)
    # zpetna vazba
    d.S(R, rr[0], rt, X + 50.8, Y + 1.27, fp=R0603, nets={1: out, 2: t + 'FB'})
    d.S(R, rr[1], rb, X + 50.8, Y + 8.89, fp=R0603, nets={1: t + 'FB', 2: 'GND'}); d.P('GND', X + 50.8, Y + 12.7)
    d.W((X + 50.8, Y + 5.08), (X + 55.88, Y + 5.08), (X + 55.88, Y + 17.78), (X + 17.78, Y + 17.78), (X + 17.78, Y + 2.54), (X + 10.16, Y + 2.54))
    # PG
    d.W((X + 10.16, Y + 5.08), (X + 12.7, Y + 5.08), (X + 12.7, Y + 22.86), (X + 22.86, Y + 22.86)); d.H(pg, X + 22.86, Y + 22.86, 0, 'output')


def inverter(d, X, Y, u, pp, mm, cc, rr, pg):
    """LM27762: +5V3 -> pp / mm (+-4,99 V)."""
    t = u + '_'
    d.S('Regulator_SwitchedCapacitor:LM27762', u, 'LM27762DSS', X, Y, fp='Package_SON:WSON-12-1EP_3x2mm_P0.5mm_EP1x2.65_ThermalVias',
        nets={3: '+5V3', 12: '+5V3', 8: '+5V3', 4: 'GND', 13: 'GND', 1: pg, 10: t + 'C1P', 9: t + 'C1N', 5: t + 'CP',
              11: pp, 2: t + 'FBP', 6: mm, 7: t + 'FBN'}, rp=(-2.0, -12.7, None), vp=(-2.0, -10.2, None))
    # vstup
    d.W((X - 10.16, Y - 5.08), (X - 40.64, Y - 5.08)); d.P('+5V3', X - 40.64, Y - 5.08)
    d.S(C, 'C%s3' % cc, '4u7', X - 35.56, Y - 1.27, fp=C0603, nets={1: '+5V3', 2: 'GND'}, note='CIN')
    d.P('GND', X - 35.56, Y + 2.54)
    # PGOOD (otevreny kolektor) -> J601 pres Rizeni, pull-up na Rizeni
    d.W((X - 10.16, Y), (X - 20.32, Y)); d.H(pg, X - 20.32, Y, 180, 'output')
    # EN+, EN- na +5V3
    d.W((X - 10.16, Y + 2.54), (X - 15.24, Y + 2.54), (X - 15.24, Y + 5.08))
    d.W((X - 10.16, Y + 5.08), (X - 20.32, Y + 5.08)); d.P('+5V3', X - 20.32, Y + 5.08, 90)
    # letajici kondenzator
    d.W((X - 10.16, Y + 10.16), (X - 15.24, Y + 10.16))
    d.S(C, 'C%s1' % cc, '2u2', X - 15.24, Y + 13.97, fp=C0603, nets={1: t + 'C1P', 2: t + 'C1N'}, note='C1 letajici', rp=LEFT[0], vp=LEFT[1])
    d.W((X - 10.16, Y + 15.24), (X - 12.7, Y + 15.24), (X - 12.7, Y + 17.78), (X - 15.24, Y + 17.78))
    d.W((X, Y + 20.32), (X, Y + 22.86)); d.W((X + 2.54, Y + 20.32), (X + 2.54, Y + 22.86), (X, Y + 22.86)); d.P('GND', X, Y + 22.86)
    # CP
    d.W((X + 12.7, Y + 15.24), (X + 17.78, Y + 15.24))
    d.S(C, 'C%s2' % cc, '4u7', X + 17.78, Y + 19.05, fp=C0603, nets={1: t + 'CP', 2: 'GND'}, note='CCP'); d.P('GND', X + 17.78, Y + 22.86)
    # kladna vetev
    d.W((X + 12.7, Y - 5.08), (X + 15.24, Y - 5.08), (X + 15.24, Y - 10.16), (X + 45.72, Y - 10.16)); d.P(pp, X + 45.72, Y - 10.16); d.H(pp, X + 33.02, Y - 10.16, 90, 'passive')
    d.W((X + 12.7, Y), (X + 17.78, Y), (X + 17.78, Y - 2.54), (X + 26.67, Y - 2.54))
    d.S(R, rr[0], '316k', X + 25.4, Y - 6.35, fp=R0603, nets={1: pp, 2: t + 'FBP'}, rp=LEFT[0], vp=LEFT[1])
    d.S(R, rr[1], '100k', X + 30.48, Y - 2.54, rot=90, fp=R0603, nets={1: t + 'FBP', 2: 'GND'}, rp=ABOVE[0], vp=ABOVE[1])
    d.P('GND', X + 34.29, Y - 2.54, 90)
    d.S(C, 'C%s4' % cc, '2u2', X + 40.64, Y - 6.35, fp=C0603, nets={1: pp, 2: 'GND'}); d.P('GND', X + 40.64, Y - 2.54)
    # zaporna vetev
    d.W((X + 12.7, Y + 5.08), (X + 26.67, Y + 5.08))
    d.S(R, rr[2], '309k', X + 25.4, Y + 8.89, fp=R0603, nets={1: t + 'FBN', 2: mm}, rp=LEFT[0], vp=LEFT[1])
    d.S(R, rr[3], '100k', X + 30.48, Y + 5.08, rot=90, fp=R0603, nets={1: t + 'FBN', 2: 'GND'}, rp=BELOW[0], vp=BELOW[1])
    d.P('GND', X + 34.29, Y + 5.08, 90)
    d.W((X + 12.7, Y + 10.16), (X + 15.24, Y + 10.16), (X + 15.24, Y + 12.7), (X + 45.72, Y + 12.7)); d.P(mm, X + 45.72, Y + 12.7, 180); d.H(mm, X + 30.48, Y + 12.7, 270, 'passive')
    d.S(C, 'C%s5' % cc, '2u2', X + 40.64, Y + 16.51, fp=C0603, nets={1: mm, 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', X + 40.64, Y + 20.32)


def build():
    d = Doc('napajeni.kicad_sch', 'Napajeni: VBUS -> +5V3, +3V3, +-5V, +3V57_CO, vetve +3V3',
            comment='Prikon 5,0-6,2 W ze VBUS; +3V57_CO az po +3V3 (EN U805)')
    d.T(15.24, 22.86, 'Napajeni modulu z VBUS (J601 19, 20)', 1.8, True)
    # ---------------- vstup VBUS a sbernice VBUS_F
    YR = 33.02
    X1, X2, Y1 = 104.14, 205.74, 58.42
    d.P('VBUS', 15.24, YR); d.W((15.24, YR), (19.05, YR))
    d.S('Device:Fuse', 'F801', '1A', 22.86, YR, rot=90, fp='Fuse:Fuse_1206_3216Metric', nets={1: 'VBUS', 2: 'VBUS_FU'}, rp=ABOVE[0], vp=ABOVE[1])
    d.W((26.67, YR), (29.21, YR)); d.W((29.21, YR), (31.75, YR))
    d.S('Diode:SMAJ24A', 'D801', 'SMAJ24A', 29.21, YR + 3.81, rot=270, fp='Diode_SMD:D_SMA', nets={1: 'VBUS_FU', 2: 'GND'}, note='TVS za pojistkou: VRWM 24 V, Vc 38,9 V (LMR33630 VIN max 38 V)', rp=LEFT[0], vp=LEFT[1]); d.P('GND', 29.21, YR + 7.62)
    d.S('Device:FerriteBead_Small', 'FB801', '600R@100MHz', 34.29, YR, rot=90, fp=FB_FP, nets={1: 'VBUS_FU', 2: 'VBUS_F'}, rp=ABOVE[0], vp=ABOVE[1])
    d.W((36.83, YR), (X2 - 40.64, YR)); d.L('VBUS_F', 88.9, YR, 0)
    d.S(C, 'C801', '47u 35V', 41.91, YR + 3.81, fp=C1206, nets={1: 'VBUS_F', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 41.91, YR + 7.62)
    d.S(C, 'C802', '100n 50V', 50.8, YR + 3.81, fp=C0603, nets={1: 'VBUS_F', 2: 'GND'}); d.P('GND', 50.8, YR + 7.62)
    d.S('power:PWR_FLAG', '#FLG01', 'PWR_FLAG', 154.94, YR, nets={1: 'VBUS_F'})
    d.T(124.46, YR - 5.08, 'VBUS_F (za pojistkou a perlou)', 1.0)
    # ---------------- menice
    d.T(X1 - 40.64, 40.64, 'U801 -> +5V3 (5,31 V, ~0,6 A): LM27762, rele, TMUX, TLV759P', 1.27, True)
    d.T(X2 - 40.64, 40.64, 'U802 -> +3V3 (3,31 V, ~0,4 A): ECL, LMK, logika', 1.27, True)
    d.W((X1 - 40.64, YR), (X1 - 40.64, Y1 - 5.08)); d.W((X2 - 40.64, YR), (X2 - 40.64, Y1 - 5.08))
    buck(d, X1, Y1, 'U801', '+5V3', '100k', '23k2', ('R801', 'R802'), '81', 'L801', 'PG_5V3')
    buck(d, X2, Y1, 'U802', '+3V3', '100k', '43k2', ('R803', 'R804'), '82', 'L802', 'PG_3V3')
    d.T(X1 - 40.64, Y1 + 31.75, 'PG_5V3 -> J601 3, PG_3V3 -> J601 4, PG_A -> 5, PG_B -> 6 (otevreny kolektor, pull-up 10k na listu Rizeni)', 1.0)
    d.T(X1 - 40.64, Y1 + 27.94, 'Vout = 1,0 V (1 + Rh / Rd), VFB 0,985-1,015 V; +5V3 nejhur 5,15-5,48 V (LM27762 VIN max 5,5 V); L dle tab. 9-2 DS LMR33630', 1.0)
    # ---------------- invertory
    Y2 = 109.22
    XA, XB = 62.23, 167.64
    d.T(XA - 40.64, 93.98, 'U803 -> +-5V_A: U103, U101, U102, U113 (A + C)', 1.27, True)
    d.T(XB - 40.64, 93.98, 'U804 -> +-5V_B: U203, U201, U202, U213 (B + D)', 1.27, True)
    inverter(d, XA, Y2, 'U803', '+5V_A', '-5V_A', '83', ('R831', 'R832', 'R833', 'R834', 'R835'), 'PG_A')
    inverter(d, XB, Y2, 'U804', '+5V_B', '-5V_B', '84', ('R841', 'R842', 'R843', 'R844', 'R845'), 'PG_B')
    d.T(XA - 40.64, Y2 + 30.48, 'LM27762: V+ = 1,2 (R1 + R2) / R2 = +4,99 V; V- = -1,22 (R3 + R4) / R4 = -4,99 V (SNVSAF7C)', 1.0)
    # ---------------- TLV759P
    X5, Y5 = 243.84, Y2
    d.T(X5 - 27.94, 93.98, 'U805 -> +3V57_CO (VCCO komp. C)', 1.27, True)
    d.T(X5 - 27.94, 96.52, 'EN z +3V3: az po napajeni ECL', 1.0)
    d.S('vstup:TLV759P', 'U805', 'TLV75901PDRVR', X5, Y5, fp='Package_SON:WSON-6-1EP_2x2mm_P0.65mm_EP1x1.6mm',
        nets={6: '+5V3', 4: '+3V3', 1: '+3V57_CO', 2: 'U805_FB', 3: 'GND', 7: 'GND', 5: ''}, rp=(-7.62, -10.0, 'left'), vp=(1.27, -10.0, 'left'))
    d.W((X5 - 10.16, Y5 - 2.54), (X5 - 27.94, Y5 - 2.54)); d.P('+5V3', X5 - 27.94, Y5 - 2.54)
    d.S(C, 'C851', '1u', X5 - 22.86, Y5 + 1.27, fp=C0603, nets={1: '+5V3', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', X5 - 22.86, Y5 + 5.08)
    d.W((X5 - 10.16, Y5 + 2.54), (X5 - 12.7, Y5 + 2.54)); d.P('+3V3', X5 - 12.7, Y5 + 2.54, 90)
    d.P('GND', X5, Y5 + 7.62)
    d.W((X5 + 10.16, Y5 - 2.54), (X5 + 12.7, Y5 - 2.54), (X5 + 12.7, Y5 - 7.62), (X5 + 35.56, Y5 - 7.62)); d.P('+3V57_CO', X5 + 35.56, Y5 - 7.62); d.H('+3V57_CO', X5 + 25.4, Y5 - 7.62, 90, 'passive')
    d.S(R, 'R851', '54k9 1%', X5 + 17.78, Y5 - 3.81, fp=R0603, nets={1: '+3V57_CO', 2: 'U805_FB'})
    d.W((X5 + 10.16, Y5 + 2.54), (X5 + 17.78, Y5 + 2.54)); d.W((X5 + 17.78, Y5 + 2.54), (X5 + 17.78, Y5))
    d.S(R, 'R852', '10k', X5 + 17.78, Y5 + 6.35, fp=R0603, nets={1: 'U805_FB', 2: 'GND'}); d.P('GND', X5 + 17.78, Y5 + 10.16)
    d.S(C, 'C852', '1u', X5 + 30.48, Y5 - 3.81, fp=C0603, nets={1: '+3V57_CO', 2: 'GND'}); d.P('GND', X5 + 30.48, Y5)
    d.T(X5 - 27.94, Y5 + 15.24, 'Vout = 0,55 V (1 + R851 / R852) = 3,57 V', 1.0)
    # ---------------- PWR_FLAG (site bez vystupu regulatoru: konektor, perly, civky)
    d.T(210.82, 134.62, 'PWR_FLAG (ERC): site napajene pres konektor, perly a civky', 1.0)
    for i, net in enumerate(['VBUS', 'GND', '+5V3', '+3V3', '+3V3_ECL', '+3V3_D']):
        x = 215.9 + i * 12.7
        if net == 'GND':
            d.S('power:PWR_FLAG', '#FLG%02d' % (i + 2), 'PWR_FLAG', x, 139.7, nets={1: net})
            d.W((x, 139.7), (x, 144.78)); d.P('GND', x, 144.78)
        else:
            d.P(net, x, 139.7); d.W((x, 139.7), (x, 144.78))
            d.S('power:PWR_FLAG', '#FLG%02d' % (i + 2), 'PWR_FLAG', x, 144.78, rot=180, nets={1: net})
    # ---------------- vetve +3V3 a +2V5
    Y3 = 157.48
    d.T(12.7, 149.86, 'Vetve +3V3: +3V3_ECL (ECL, LMK, zakonceni Y), +3V3_D (logika, detektory); U806 +2V5 (volba VDDO)', 1.27, True)
    for (fb, net, caps, yy) in (('FB811', '+3V3_ECL', (('C871', '22u', C1206), ('C872', '100n', C0603)), Y3),
                                 ('FB812', '+3V3_D', (('C874', '10u', C0805), ('C875', '100n', C0603)), Y3 + 17.78)):
        d.P('+3V3', 17.78, yy); d.W((17.78, yy), (29.21, yy))
        d.S('Device:FerriteBead_Small', fb, '600R@100MHz', 31.75, yy, rot=90, fp=FB_FP, nets={1: '+3V3', 2: net}, rp=ABOVE[0], vp=ABOVE[1])
        d.W((34.29, yy), (62.23, yy)); d.P(net, 62.23, yy); d.H(net, 57.15, yy, 270, 'passive')
        for i, (ref, v, fp) in enumerate(caps):
            xx = 41.91 + i * 10.16
            d.S(C, ref, v, xx, yy + 3.81, fp=fp, nets={1: net, 2: 'GND'}); d.P('GND', xx, yy + 7.62)
    d.S(C, 'C873', '22u', 22.86, Y3 + 3.81, fp=C1206, nets={1: '+3V3', 2: 'GND'}); d.P('GND', 22.86, Y3 + 7.62)
    X6 = 101.6
    d.S('Regulator_Linear:TLV75525PDRV', 'U806', 'TLV75525PDRV', X6, Y3 + 2.54, fp='Package_SON:WSON-6-1EP_2x2mm_P0.65mm_EP1x1.6mm',
        nets={6: '+3V3', 4: '+3V3', 1: '+2V5', 3: 'GND', 7: 'GND', 2: '', 5: ''}, note='DNP, osadit s R175/R275', dnp=True,
        rp=(-7.62, -6.35, 'left'), vp=(-1.27, -6.35, 'left'))
    d.W((X6 - 7.62, Y3), (X6 - 20.32, Y3)); d.P('+3V3', X6 - 20.32, Y3)
    d.W((X6 - 7.62, Y3 + 2.54), (X6 - 10.16, Y3 + 2.54), (X6 - 10.16, Y3))
    d.S(C, 'C861', '1u', X6 - 15.24, Y3 + 3.81, fp=C0603, nets={1: '+3V3', 2: 'GND'}, dnp=True, rp=LEFT[0], vp=LEFT[1]); d.P('GND', X6 - 15.24, Y3 + 7.62)
    d.P('GND', X6, Y3 + 10.16)
    d.W((X6 + 7.62, Y3), (X6 + 20.32, Y3)); d.P('+2V5', X6 + 20.32, Y3); d.H('+2V5', X6 + 12.7, Y3, 90, 'passive')
    d.S(C, 'C862', '1u', X6 + 15.24, Y3 + 3.81, fp=C0603, nets={1: '+2V5', 2: 'GND'}, dnp=True); d.P('GND', X6 + 15.24, Y3 + 7.62)
    d.T(X6 - 22.86, Y3 + 20.32, '+2V5 = VDDO LMK00804B jen pri osazeni R175 / R275; U806, C861, C862 DNP do te doby', 1.0)
    return d
