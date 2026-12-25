"""Jeden radek tabulky studeneho startu z vystupu `version` + `tdc` + `sensors` (uartq). Sirka koncoveho binu =
hrany za koncem / vsechny hrany kalibrace (2^20) x 10 000 ps. Pouziti: python r_cold.py <soubor> <stitek>"""
import re, sys

t = open(sys.argv[1], encoding='utf-8', errors='replace').read()
lbl = sys.argv[2]
NTOT = 1048576.0


def g(pat, d='?'):
    m = re.search(pat, t)
    return m.group(1) if m else d


up = g(r'uptime (\d+)s')
t4a = g(r'TMP117 0x4A\s+([\d.]+)')
t48 = g(r'TMP117 0x48\s+([\d.]+)')
t49 = g(r'TMP117 0x49\s+([\d.]+)')
out = []
for ch in 'AB':
    m = re.search(r'TDC %s: kodu (\d+)/512 \(nejvyssi (\d+)\), nejvetsi bin \d+ = (\d+) ps.*?za koncem retezu (\d+)' % ch, t)
    if m:
        n = int(m.group(4))
        out.append('%s kodu %s max %s ps konec %6d = %6.1f ps' % (ch, m.group(1), m.group(3), n, n / NTOT * 1e4))
    else:
        out.append('%s ?' % ch)
rez = g(r'rezerva retezu (A \d+ tapu, B \d+ tapu)')
print('%-8s up %6ss | 0x4A %s C 0x48 %s C 0x49 %s C | %s | %s | rezerva %s' % (lbl, up, t4a, t48, t49, out[0], out[1], rez), flush=True)
