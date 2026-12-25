"""Porovnani dvou tabulek `fpga lin tab` (64 dilu, ps, z UART vypisu) -- tataz fazova souradnice (T0 mod takt), bez posunu.

Vypise pro kazdy kanal rms obou tabulek, korelaci, pomer amplitud (nova / stara, nejmensi ctverce) a rms rozdilu.
Rozdil = cast chyby, kterou by stara tabulka po zmene uz neopravila.
Pouziti:  python -I tdc_tabtab.py <stara.txt> <nova.txt>
"""
import re, sys
import numpy as np


def load(path):
    txt = open(path, encoding='utf-8', errors='replace').read()
    rows = re.findall(r'^\s+\d+:((?:\s+[+-]\d+)+)\s*$', txt, re.M)
    vals = [int(v) for r in rows for v in r.split()]
    assert len(vals) == 128, '%s: cekam 2 x 64 hodnot, mam %d' % (path, len(vals))
    return {'A': np.array(vals[:64], float), 'B': np.array(vals[64:], float)}


old, new = load(sys.argv[1]), load(sys.argv[2])
for ch in 'AB':
    a = old[ch] - old[ch].mean()
    b = new[ch] - new[ch].mean()
    c = np.corrcoef(a, b)[0, 1]
    k = np.dot(a, b) / np.dot(a, a)
    d = b - a
    print('%s: stara rms %.1f ps, nova rms %.1f ps | korelace %.3f | nova = %.2f x stara | rozdil rms %.1f ps, '
          'spicka-spicka %.0f ps' % (ch, a.std(), b.std(), c, k, d.std(), d.max() - d.min()))
