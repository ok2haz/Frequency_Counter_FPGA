"""K_CAL: Si5356 LVCMOS 3,3 V (Ro ~20 Ohm) + R18 33R na desce FPGA -> koax 50 Ohm 1 ns -> J105 -> C150 10n -> pi 6 dB -> hvezda 3x16R5 -> CAL_A, CAL_B.
Zatez: vstup v 50 Ohm (K102) nebo 1 MOhm (~6 pF kapacita uzlu)."""
import ngs
def net(za, zb):
    L = ['Vs s 0 pulse(0 3.3 0 0.5n 0.5n 49.5n 100n)', 'Ro s s1 53', 'T1 s1 0 j 0 Z0=50 TD=1n',
         'C150 j p1 10n', 'R153 p1 0 150', 'R154 p1 p2 37.4', 'R155 p2 0 150', 'R150 p2 h 16.5',
         'R151 h a 16.5', 'R152 h b 16.5']
    for n, z in (('a', za), ('b', zb)):
        L.append('R%s %s 0 %s' % (n, n, '50' if z == 50 else '1Meg')); L.append('C%s %s 0 6p' % (n, n))
    return '\n'.join(L)
for za, zb in ((50, 50), (1e6, 1e6), (50, 1e6)):
    r = ngs.run(net(za, zb), '.tran 0.05n 2u 1.5u 0.05n')
    a = r['a']
    print('A %-6s B %-6s: CAL_A %+.2f..%+.2f V (%.2f V s-s)' % ('50R' if za == 50 else '1M', '50R' if zb == 50 else '1M', min(a), max(a), max(a) - min(a)))
