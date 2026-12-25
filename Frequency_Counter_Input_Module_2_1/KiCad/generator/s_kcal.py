# List "Kalibrace": kalibracni signal K_CAL pro vstupy A a B (J105 -> pi clanek 6 dB -> delic 3x 16R5).
# CAL_A a CAL_B jsou globalni navesti: jeden zdroj, dva ruzne listy, nazvy jsou v cele navrhu jedinecne.
from kdraw import Doc
from s_common import R, C, R0603, C0603

HIER = []
RIGHT = (2.0, -0.9, 'left'), (2.0, 1.6, 'left')
LEFT = (-2.0, -0.9, 'right'), (-2.0, 1.6, 'right')
ABOVE = (0, -4.6, None), (0, -2.3, None)
BELOW = (0, 3.0, None), (0, 5.3, None)


def build():
    d = Doc('kalibrace.kicad_sch', 'Kalibrace: signal K_CAL pro vstupy A a B', comment='J105 SMA -> 10n -> pi 6 dB -> delic 3x 16R5 -> CAL_A, CAL_B')
    d.T(15.24, 15.24, 'K_CAL: J105 <- J6 desky FPGA (Si5356 CLK4/5, UART gen 4); pi 6 dB; delic 3x 16R5', 1.8, True)
    d.T(15.24, 20.32, 'vedeni k K106 (kanal A) a K206 (kanal B) stejne dlouhe; 0,44 V s-s v 50 Ohm', 1.0)
    yk = 60.96
    d.S('Connector:Conn_Coaxial', 'J105', 'SMA K_CAL', 40.64, yk, mirror=True, nets={1: 'KC_IN', 2: 'GND'}, rp=(-1.3, -4.6, None), vp=(-1.3, -2.3, None))
    d.P('GND', 40.64, yk + 5.08)
    d.W((45.72, yk), (48.26, yk))
    d.S(C, 'C150', '10n', 52.07, yk, rot=90, fp=C0603, nets={1: 'KC_IN', 2: 'KC_1'}, rp=ABOVE[0], vp=ABOVE[1])
    d.W((55.88, yk), (63.5, yk))
    d.S(R, 'R153', '150R', 59.69, yk + 3.81, fp=R0603, nets={1: 'KC_1', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 59.69, yk + 7.62)
    d.S(R, 'R154', '37R4', 67.31, yk, rot=90, fp=R0603, nets={1: 'KC_1', 2: 'KC_2'}, rp=ABOVE[0], vp=ABOVE[1])
    d.W((71.12, yk), (82.55, yk))
    d.S(R, 'R155', '150R', 76.2, yk + 3.81, fp=R0603, nets={1: 'KC_2', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 76.2, yk + 7.62)
    d.S(R, 'R150', '16R5', 86.36, yk, rot=90, fp=R0603, nets={1: 'KC_2', 2: 'KC_S'}, rp=ABOVE[0], vp=ABOVE[1])
    d.W((90.17, yk), (92.71, yk)); d.W((92.71, yk - 5.08), (92.71, yk + 5.08))
    d.W((92.71, yk - 5.08), (96.52, yk - 5.08)); d.W((92.71, yk + 5.08), (96.52, yk + 5.08))
    d.S(R, 'R151', '16R5', 100.33, yk - 5.08, rot=90, fp=R0603, nets={1: 'KC_S', 2: 'CAL_A'}, rp=ABOVE[0], vp=ABOVE[1])
    d.S(R, 'R152', '16R5', 100.33, yk + 5.08, rot=90, fp=R0603, nets={1: 'KC_S', 2: 'CAL_B'}, rp=BELOW[0], vp=BELOW[1])
    d.W((104.14, yk - 5.08), (109.22, yk - 5.08)); d.G('CAL_A', 109.22, yk - 5.08, 0)
    d.W((104.14, yk + 5.08), (109.22, yk + 5.08)); d.G('CAL_B', 109.22, yk + 5.08, 0)
    return d
