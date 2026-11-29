# List "Vstup C / D": SMA 50 Ohm, klamp, detektor AD8317, komparator (druha polovina cipu U103 / U203), /4 /4 -> rele K107 / K207.
# Jeden kod, dva soubory: kanal C se napojuje do kanalu A (komparator U103B, rele K107), kanal D do kanalu B (U203B, K207).
# Rozvrzeni (stabni kultura, revize 2026-11-28):
#   radek signalu (y0): SMA -> 59R, klamp, odbocka detektoru -> komparator -> zakonceni Y -> /4 -> zakonceni Y -> /4 -> X16_P/N
#   pod vstupem detektor AD8317, vlevo dole prah, vpravo nahore blokovani.
from kdraw import Doc
import s_common
from s_common import R, C, R0402, R0603, C0402, C0603

# n = cislice referenci kanalu, k = cislo cipu komparatoru (1 = U103, 2 = U203), host = kanal A / B, do ktereho se vstup napojuje
CTX = {'C': dict(n='3', k='1', ch='C', host='A'), 'D': dict(n='4', k='2', ch='D', host='B')}
RIGHT = (2.0, -0.9, 'left'), (2.0, 1.6, 'left')
LEFT = (-2.0, -0.9, 'right'), (-2.0, 1.6, 'right')
ABOVE = (0, -4.6, None), (0, -2.3, None)
BELOW = (0, 3.0, None), (0, 5.3, None)


def hier(ch):
    """nazvy pinu listu = nazvy siti (stejne jmeno na obou stranach spoje)"""
    return ['DET_%s' % ch, 'TH_CD_DAC', 'VREF1024', 'RST_%s16' % ch, 'DIV_%s0' % ch, 'DIV_%s1' % ch, '%s_RHYS' % ch, '%s_H4' % ch, '%s16_P' % ch, '%s16_N' % ch]


def yterm(d, xc, xg, rp, rn, rg, vg, p, n, yn, note=''):
    """Zakonceni Y mezi vodici p (nahore) a n (dole): svisle rp, rn na x = xc, odpor k zemi vodorovne vlevo (zem v x = xg)."""
    d.S(R, rp, '49R9', xc, 54.61, fp=R0603, nets={1: p, 2: yn}, rp=RIGHT[0], vp=RIGHT[1])
    d.S(R, rn, '49R9', xc, 62.23, fp=R0603, nets={1: yn, 2: n}, rp=RIGHT[0], vp=RIGHT[1])
    d.S(R, rg, vg, (xg + xc) / 2, 58.42, rot=270, fp=R0603, nets={1: yn, 2: 'GND'}, note=note, rp=ABOVE[0], vp=ABOVE[1])
    d.P('GND', xg, 58.42)


def build(ch):
    d = Doc('vstup_%s.kicad_sch' % ch.lower(), 'Vstup %s (/16) do kanalu %s' % (ch, CTX[ch]['host']),
            comment='Vstup %s: SMA 50 Ohm, jen kmitocet (/16 SY89874U do kanalu %s pres K%s07)' % (ch, CTX[ch]['host'], CTX[ch]['k']), ctx=CTX[ch])
    y0 = 58.42
    d.T(15.24, 15.24, d.fmt('Vstup {ch}: SMA 50 Ohm, klamp, detektor AD8317, komparator, /16 (SY89874U) -> K{k}07 (kanal {host})'), 1.8, True)

    # ---------------- vstup: SMA, omezovac MADL-011021 (1. stupen), 59R, klamp BAT15 (2. stupen), odbocka detektoru
    # SMA a omezovac nad radkem signalu (y1), vystup omezovace svisle dolu do uzlu C_IN v x = 40,64
    y1 = 45.72
    d.S('Connector:Conn_Coaxial', 'J{n}01', 'SMA %s 50R' % ch, 20.32, y1, mirror=True, nets={1: 'C_SMA', 2: 'GND'}, rp=(-1.3, -4.6, None), vp=(-1.3, -2.3, None))
    d.P('GND', 20.32, y1 + 5.08)
    d.S('vstup:MADL-011021', 'D{n}03', 'MADL-011021', 38.1, y1, nets={2: 'C_SMA', 5: 'C_IN', 7: 'GND', 1: 'GND', 3: 'GND', 4: 'GND', 6: 'GND'},
        note='omezovac 1. stupen: +33 dBm CW, propusti <= +18 dBm', rp=(0, -6.9, None), vp=(0, -4.6, None))
    d.P('GND', 38.1, y1 + 5.08)
    d.W((50.8, y1), (50.8, y0))
    d.W((30.48, y0), (116.84, y0))
    d.S(R, 'R{n}01', '59R', 30.48, 62.23, fp=R0603, nets={1: 'C_IN', 2: 'GND'}, note='0,5 %; s odbockou uzel 50 Ohm', rp=LEFT[0], vp=LEFT[1])
    d.P('GND', 30.48, 66.04)
    # D{n}01 rot 270: A nahore (C_IN), K dole (GND), COM vlevo; D{n}02 rot 90: K nahore (C_IN), A dole (GND), COM vpravo
    # BAT15-04W (Infineon DS v1.0): 1 = A (D1), 2 = K (D2), 3 = K1/A2 - shodne s BAT54S
    d.S('Diode:BAT54S', 'D{n}01', 'BAT15-04W', 58.42, 66.04, rot=270, fp='Package_TO_SOT_SMD:SOT-323_SC-70', nets={1: 'C_IN', 2: 'GND'},
        note='2. stupen omezeni, vyvody jako BAT54S (DS)', rp=RIGHT[0], vp=RIGHT[1])
    d.N(53.34, 66.04); d.P('GND', 58.42, 73.66)
    d.S('Diode:BAT54S', 'D{n}02', 'BAT15-04W', 71.12, 66.04, rot=90, fp='Package_TO_SOT_SMD:SOT-323_SC-70', nets={2: 'C_IN', 1: 'GND'},
        note='2. stupen omezeni', rp=(6.5, -0.9, 'left'), vp=(6.5, 1.6, 'left'))
    d.N(76.2, 66.04); d.P('GND', 71.12, 73.66)
    d.T(22.86, 33.02, 'Ochrana: MADL-011021 (+33 dBm CW, 10 MHz-6 GHz) -> klamp 2x BAT15-04W (+-1,3..1,6 V)', 1.0)
    d.T(33.02, 83.82, 'Klamp: 2x 2 diody v serii, +-1,0..1,3 V', 1.0)
    d.S(R, 'R{n}31', '267R', 81.28, 62.23, fp=R0603, nets={1: 'C_IN', 2: 'C_TAP'}, rp=RIGHT[0], vp=RIGHT[1])
    d.S(R, 'R{n}32', '49R9', 81.28, 69.85, fp=R0603, nets={1: 'C_TAP', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 81.28, 73.66)
    d.W((81.28, 66.04), (86.36, 66.04), (86.36, 69.85))
    d.S(C, 'C{n}31', '47n', 86.36, 73.66, fp=C0603, nets={1: 'C_TAP', 2: 'C_DIN'}, rp=RIGHT[0], vp=RIGHT[1])
    d.W((86.36, 77.47), (86.36, 91.44))

    # ---------------- detektor: AD8317
    d.S('vstup:AD8317', 'U70{n}', 'AD8317ACPZ', 101.6, 93.98, nets={1: 'C_DIN', 8: 'C_LO', 7: '+3V3_D', 5: 'DET_{ch}', 4: 'DET_{ch}', 2: 'GND', 9: 'GND',
        3: 'C_LPF', 6: 'C_TADJ'}, rp=(-15.8, -6.0, 'right'), vp=(-15.8, -3.5, 'right'))
    d.W((86.36, 96.52), (81.28, 96.52))
    d.S(C, 'C{n}32', '47n', 81.28, 100.33, fp=C0603, nets={1: 'C_LO', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1]); d.P('GND', 81.28, 104.14)
    d.W((101.6, 81.28), (101.6, 71.12), (106.68, 71.12)); d.P('+3V3_D', 101.6, 71.12)
    d.S(C, 'C{n}34', '100n', 106.68, 74.93, fp=C0603, nets={1: '+3V3_D', 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 106.68, 78.74)
    d.W((106.68, 71.12), (114.3, 71.12))
    d.S(C, 'C{n}35', '100p', 114.3, 74.93, fp=C0603, nets={1: '+3V3_D', 2: 'GND'}, note='C0G; DS AD8317: VPOS 100 pF u pinu + 0,1 uF', rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 114.3, 78.74)
    d.W((116.84, 91.44), (119.38, 91.44)); d.W((116.84, 96.52), (119.38, 96.52)); d.W((119.38, 91.44), (119.38, 101.6))
    d.H('DET_{ch}', 119.38, 101.6, 270, 'output')
    d.P('GND', 96.52, 106.68)
    d.W((101.6, 106.68), (101.6, 109.22)); d.W((106.68, 106.68), (106.68, 109.22))
    d.S(C, 'C{n}33', '1n', 101.6, 113.03, fp=C0603, nets={1: 'C_LPF', 2: 'GND'}, note='CLPF 1000 pF (DS)', rp=LEFT[0], vp=LEFT[1]); d.P('GND', 101.6, 116.84)
    d.S(R, 'R{n}33', '18k', 106.68, 113.03, fp=R0603, nets={1: 'C_TADJ', 2: 'GND'}, note='RTADJ: DS tab. 4 18k pro 50-900 MHz (od 1,8 GHz 8k)', rp=RIGHT[0], vp=RIGHT[1])
    d.P('GND', 106.68, 116.84)
    d.T(17.78, 104.14, 'AD8317: VSET = VOUT (mereni), RTADJ 18k (DS tab. 4);', 1.0)
    d.T(17.78, 106.68, 'DET_%s -> ADS1115 na listu Rizeni' % ch, 1.0)

    # ---------------- komparator (druha polovina cipu U{k}03)
    d.S('vstup:LMH7322', 'U{k}03', 'LMH7322SQ', 127.0, 60.96, unit=2, nets={11: 'C_IN', 12: 'TH_{ch}', 20: 'C_QP', 19: 'C_QN', 14: '+5V_{host}', 18: '+3V3_ECL',
        21: '+3V3_ECL', 16: 'C_LEN', 15: '-5V_{host}', 17: 'C_LE', 13: '{ch}_RHYS', 10: 'C_RHREF'}, rp=(5.0, -12.0, 'left'), vp=(5.0, -9.5, 'left'))
    d.W((116.84, 63.5), (111.76, 63.5)); d.G('TH_{ch}', 111.76, 63.5, 180)
    d.W((121.92, 48.26), (121.92, 45.72), (116.84, 45.72)); d.P('+5V_{host}', 116.84, 45.72)
    d.W((124.46, 48.26), (124.46, 38.1), (127.0, 38.1)); d.P('+3V3_ECL', 124.46, 38.1)
    d.W((127.0, 48.26), (127.0, 45.72))
    d.S(R, 'R{k}13', '10k', 127.0, 41.91, fp=R0603, nets={1: '+3V3_ECL', 2: 'C_LEN'}, rp=RIGHT[0], vp=RIGHT[1])
    d.W((121.92, 73.66), (121.92, 81.28)); d.W((124.46, 81.28), (121.92, 81.28)); d.P('-5V_{host}', 121.92, 81.28, 180)
    d.S(R, 'R{k}12', '10k', 124.46, 77.47, fp=R0603, nets={1: 'C_LE', 2: '-5V_{host}'}, rp=(-4.5, -0.9, 'right'), vp=(-4.5, 1.6, 'right'))
    d.W((127.0, 73.66), (127.0, 83.82)); d.H('{ch}_RHYS', 127.0, 83.82, 270, 'passive')
    d.W((129.54, 73.66), (129.54, 76.2), (132.08, 76.2))
    d.S(R, 'R{k}23', '22k1', 135.89, 76.2, rot=90, fp=R0603, nets={1: 'C_RHREF', 2: '{ch}_H4'}, note='hystereze 3,5 mV (S4 na listu komparatoru)', rp=BELOW[0], vp=BELOW[1])
    d.W((139.7, 76.2), (144.78, 76.2)); d.H('{ch}_H4', 144.78, 76.2, 0, 'passive')
    d.T(124.46, 96.52, d.fmt('Hystereze: RHYS - S4 (list komparatoru) - R{k}23 - RHREF'), 1.0)

    # ---------------- /16 (SY89874U, plosky shodne se SY89871U): vnitrni zakonceni 100 Ohm, VT pres 49,9 Ohm k zemi a 10 nF k VCC (DS obr. 7-3, 3,3 V)
    d.W((139.7, 59.69), (144.78, 59.69), (144.78, 55.88), (167.64, 55.88))
    d.W((139.7, 62.23), (144.78, 62.23), (144.78, 60.96), (167.64, 60.96))
    d.S('vstup:SY89874U', 'U{n}03', 'SY89874UMG', 177.8, y0, nets={12: 'C_QP', 9: 'C_QN', 14: '+3V3_ECL', 7: '+3V3_ECL', 15: 'DIV_{ch}1', 16: 'DIV_{ch}0',
        1: 'C_OP', 2: 'C_ON', 11: 'C_VT', 13: 'GND', 17: 'GND', 8: 'RST_{ch}16'}, rp=(14.0, 9.0, 'left'), vp=(14.0, 11.5, 'left'))
    d.W((175.26, 40.64), (175.26, 38.1)); d.P('+3V3_ECL', 175.26, 38.1)
    d.W((180.34, 40.64), (180.34, 19.05), (196.85, 19.05)); d.H('DIV_{ch}1', 196.85, 19.05, 0)
    d.W((182.88, 40.64), (182.88, 21.59), (196.85, 21.59)); d.H('DIV_{ch}0', 196.85, 21.59, 0)
    d.P('GND', 180.34, 76.2); d.N(175.26, 76.2)
    d.W((172.72, 76.2), (172.72, 81.28)); d.W((172.72, 78.74), (165.1, 78.74))
    d.S(R, 'R{n}44', '49R9', 172.72, 85.09, fp=R0603, nets={1: 'C_VT', 2: 'GND'}, note='Rpd 50 Ohm pro 3,3 V (DS obr. 3c)', rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 172.72, 88.9)
    d.P('+3V3_ECL', 165.1, 71.12)
    d.S(C, 'C{n}44', '10n', 165.1, 74.93, fp=C0603, nets={1: '+3V3_ECL', 2: 'C_VT'}, rp=LEFT[0], vp=LEFT[1])
    d.W((182.88, 76.2), (190.5, 76.2)); d.W((190.5, 76.2), (196.85, 76.2)); d.H('RST_{ch}16', 196.85, 76.2, 0)
    d.S(R, 'R{n}45', '4k7', 190.5, 80.01, fp=R0603, nets={1: 'RST_{ch}16', 2: 'GND'}, note='pull-down proti vnitrnim 25k: /RESET = 0,52 V', rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', 190.5, 83.82)
    # seriove 22R1 u vystupu: s Y zakoncenim u LMK00804B VIH max 2,03 V (VICM = VIH, max VDD - 0,85 V = 2,46 V): rezerva 0,43 V
    d.W((187.96, 55.88), (194.31, 55.88)); d.W((201.93, 55.88), (210.82, 55.88)); d.H('{ch}16_P', 210.82, 55.88, 0, 'output')
    d.W((187.96, 60.96), (194.31, 60.96)); d.W((201.93, 60.96), (210.82, 60.96)); d.H('{ch}16_N', 210.82, 60.96, 0, 'output')
    d.S(R, 'R{n}46', '22R1', 198.12, 55.88, rot=90, fp=R0603, nets={1: 'C_OP', 2: '{ch}16_P'}, note='rezerva VIH LMK00804B (audit bod 5)', rp=ABOVE[0], vp=ABOVE[1])
    d.S(R, 'R{n}47', '22R1', 198.12, 60.96, rot=90, fp=R0603, nets={1: 'C_ON', 2: '{ch}16_N'}, rp=BELOW[0], vp=BELOW[1])
    d.T(205.74, 83.82, d.fmt('{ch}/16 jednim obvodem SY89874U (QFN-16, S2 volny = 1);'), 1.0)
    d.T(205.74, 86.36, d.fmt('{ch}/16 -> K{k}07 NO (list komparatoru {host});'), 1.0)
    d.T(205.74, 88.9, d.fmt('RST_{ch}16 = 0 drzi delicku v klidu (/RESET)'), 1.0)
    d.T(205.74, 91.44, d.fmt('DIV_{ch}1 DIV_{ch}0 = S1 S0: 11 /16 (vychozi), 10 /8, 01 /4, 00 /2'), 1.0)

    # ---------------- prah (spolecny vystup DAC TH_CD_DAC pro C i D, vlastni zesilovac v kazdem kanalu)
    s_common.threshold(d, 22.86, 119.38, 'U{k}13', 'R{n}6', 'C{n}6', 'TH_CD_DAC', 'VREF1024', 'TH_{ch}', '+5V_{host}', '-5V_{host}', unit=2, power=False)
    d.T(99.06, 144.78, d.fmt('U{k}13B: 2. polovina OPA2277'), 1.0)
    d.T(99.06, 147.32, d.fmt('napajeni na listu komparatoru {host}'), 1.0)

    # ---------------- blokovani U{k}03 (druha polovina), U{n}03, U{n}04
    d.T(190.5, 17.78, d.fmt('Blokovani U{k}03 (polovina {ch}), U{n}03 (100n + 10n)'), 1.0)
    for x, ref, net in ((190.5, 'C{n}03', '+3V3_ECL'), (203.2, 'C{n}04', '+3V3_ECL'), (215.9, 'C{k}17', '+3V3_ECL')):
        d.P(net, x, 25.4); d.S(C, ref, '10n' if ref == 'C{n}04' else '100n', x, 29.21, fp=C0603, nets={1: net, 2: 'GND'}, rp=RIGHT[0], vp=RIGHT[1]); d.P('GND', x, 33.02)
    x = 233.68
    d.P('+5V_{host}', x, 25.4)
    d.S(C, 'C{k}15', '100n', x, 29.21, fp=C0603, nets={1: '+5V_{host}', 2: 'GND'}, rp=LEFT[0], vp=LEFT[1])
    d.W((x, 33.02), (x, 34.29)); d.W((x, 33.02), (x + 5.08, 33.02)); d.P('GND', x + 5.08, 33.02)
    d.S(C, 'C{k}16', '100n', x, 38.1, fp=C0603, nets={1: 'GND', 2: '-5V_{host}'}, rp=LEFT[0], vp=LEFT[1])
    d.P('-5V_{host}', x, 41.91, 180)
    return d
