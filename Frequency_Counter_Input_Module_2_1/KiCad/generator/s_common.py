# Spolecne bloky listu
R, C = 'Device:R', 'Device:C'
R0402, R0603 = 'Resistor_SMD:R_0402_1005Metric', 'Resistor_SMD:R_0603_1608Metric'
C0402, C0603 = 'Capacitor_SMD:C_0402_1005Metric', 'Capacitor_SMD:C_0603_1608Metric'
LEFT = (-1.8, -0.9, 'right'), (-1.8, 1.6, 'right')
RIGHT = (2.0, -0.9, 'left'), (2.0, 1.6, 'left')
ABOVE = (0, -4.6, None), (0, -2.3, None)
BELOW = (0, 3.0, None), (0, 5.3, None)

def threshold(d, x0, y0, u, r, c, dac, vref, out, vp, vn, unit=1, power=True):
    """Rozdilovy zesilovac prahu V_TH = (DAC - REF) / 2 (OPA277). x0, y0 = levy horni roh bloku.
    u = reference OZ, r/c = predpona referenci (napr. 'R{n}6' -> R{n}60..64), dac/vref = vstupni site (hierarchicka navesti),
    out = jmeno globalniho navesti vystupu, vp/vn = napajeni (napajeci symboly).
    OPA2277: unit 1 = polovina A, 2 = polovina B; napajeci jednotka (3) a blokovani jen u power=True."""
    X = lambda v: x0 + v
    Y = lambda v: y0 + v
    d.T(X(0), Y(0), 'Prah: V_TH = (DAC - REF) / 2, +-0,512 V po 0,25 mV', 1.27, True)
    pm = {2: 'THM', 3: 'THP', 1: 'THO'} if unit == 1 else {6: 'THM', 5: 'THP', 7: 'THO'}
    d.S('vstup:OPA2277', u, 'OPA2277UA', X(33.02), Y(26.67), unit=unit, nets=pm, rp=(2.0, -6.0), vp=(2.0, 6.5))
    d.H(vref, X(5.08), Y(24.13), 180); d.H(dac, X(5.08), Y(29.21), 180)
    d.W((X(5.08), Y(24.13)), (X(8.89), Y(24.13)))
    d.S(R, r + '2', '100k', X(12.7), Y(24.13), rot=90, fp=R0603, nets={1: vref, 2: 'THM'}, rp=ABOVE[0], vp=ABOVE[1])
    d.W((X(16.51), Y(24.13)), (X(25.4), Y(24.13)))
    d.W((X(20.32), Y(24.13)), (X(20.32), Y(6.35)), (X(26.67), Y(6.35))); d.W((X(20.32), Y(13.97)), (X(26.67), Y(13.97)))
    d.S(R, r + '3', '49k9', X(30.48), Y(13.97), rot=90, fp=R0603, nets={1: 'THM', 2: 'THO'})
    d.S(C, c + '3', '33n', X(30.48), Y(6.35), rot=90, fp=C0603, nets={1: 'THM', 2: 'THO'})
    d.W((X(34.29), Y(6.35)), (X(45.72), Y(6.35)), (X(45.72), Y(26.67))); d.W((X(34.29), Y(13.97)), (X(45.72), Y(13.97)))
    d.W((X(40.64), Y(26.67)), (X(48.26), Y(26.67)))
    d.W((X(5.08), Y(29.21)), (X(8.89), Y(29.21)))
    d.S(R, r + '0', '100k', X(12.7), Y(29.21), rot=90, fp=R0603, nets={1: dac, 2: 'THP'}, rp=BELOW[0], vp=BELOW[1])
    d.W((X(16.51), Y(29.21)), (X(25.4), Y(29.21)))
    d.W((X(20.32), Y(29.21)), (X(20.32), Y(31.75)), (X(30.48), Y(31.75)), (X(30.48), Y(33.02)))
    d.S(R, r + '1', '49k9', X(20.32), Y(35.56), fp=R0603, nets={1: 'THP', 2: 'GND'}); d.P('GND', X(20.32), Y(39.37))
    d.S(C, c + '1', '33n', X(30.48), Y(36.83), fp=C0603, nets={1: 'THP', 2: 'GND'}); d.P('GND', X(30.48), Y(40.64))
    d.S(R, r + '4', '100R', X(52.07), Y(26.67), rot=90, fp=R0603, nets={1: 'THO', 2: out}, rp=ABOVE[0], vp=ABOVE[1])
    d.W((X(55.88), Y(26.67)), (X(68.58), Y(26.67))); d.G(out, X(68.58), Y(26.67), 0)
    d.S(C, c + '4', '100n', X(58.42), Y(30.48), fp=C0603, nets={1: out, 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', X(58.42), Y(34.29))
    d.S(C, c + '5', '100p', X(63.5), Y(30.48), fp=C0603, nets={1: out, 2: 'GND'}, note='C0G'); d.P('GND', X(63.5), Y(34.29))
    if not power:
        return
    # napajeni OZ: jednotka C, vedle ni dvojice blokovani +5V_X / GND / -5V_X (zem odbockou, kladne nahoru, zaporne dolu)
    d.S('vstup:OPA2277', u, 'OPA2277UA', X(76.2), Y(31.75), unit=3, nets={8: vp, 4: vn}, rp=(-3.5, 0.3, 'right'), vp=(0, 0, None), hv=True)
    d.W((X(76.2), Y(25.4)), (X(76.2), Y(21.59)), (X(86.36), Y(21.59))); d.W((X(76.2), Y(38.1)), (X(76.2), Y(41.91)), (X(86.36), Y(41.91)))
    d.P(vp, X(76.2), Y(21.59)); d.P(vn, X(76.2), Y(41.91), 180)
    d.W((X(86.36), Y(21.59)), (X(86.36), Y(22.86)))
    d.S(C, c + '6', '100n', X(86.36), Y(26.67), fp=C0603, nets={1: vp, 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1])
    d.W((X(86.36), Y(30.48)), (X(86.36), Y(33.02))); d.W((X(86.36), Y(31.75)), (X(91.44), Y(31.75))); d.P('GND', X(91.44), Y(31.75))
    d.S(C, c + '7', '100n', X(86.36), Y(36.83), fp=C0603, nets={1: 'GND', 2: vn}, rp=RIGHT[0], vp=RIGHT[1])
    d.W((X(86.36), Y(40.64)), (X(86.36), Y(41.91)))
