"""Geometrie retezu TDC z histogramu `tdc hist` (k;A;B): sirka binu podle polohy ALU v dlazdici CFU a podle sloupce.
Retez GW1NR-9: radek C2..C46, 6 ALU na dlazdici, slot 0 v C2 = hlava -> tap t lezi v ALU (t+1): sloupec 2 + (t+1)//6, slot (t+1)%6.
Kod k = pocet jednicek teplomeru = hrana dosla za tap k-1 (bin k ~ zpozdeni tapu k-1 -> k). Kod 511 = za koncem retezu (vynechan).
Pouziti: python r_tapgeo.py <stitek>=<soubor> ..."""
import sys

for a in sys.argv[1:]:
    lbl, p = a.split('=', 1)
    rows = []
    for ln in open(p, encoding='utf-8', errors='replace'):
        q = ln.strip().split(';')
        if len(q) == 3 and q[0].isdigit():
            rows.append((int(q[0]), int(q[1]), int(q[2])))
    for ci, ch in ((1, 'A'), (2, 'B')):
        tot = sum(r[ci] for r in rows)
        w = {r[0]: r[ci] / tot * 10000.0 for r in rows if r[0] < 300}
        kmax = max(k for k, v in w.items() if v > 0)
        # sirka "tapu" = soucet binu kodu k (vcetne prazdnych kodu mezi) -- kody bez hran se pricitaji k sousedum
        slot = [0.0] * 6; nslot = [0] * 6
        col = {}
        for k in range(1, kmax + 1):
            t = k - 1
            s = (t + 1) % 6; c = 2 + (t + 1) // 6
            slot[s] += w.get(k, 0.0); nslot[s] += 1
            col[c] = col.get(c, 0.0) + w.get(k, 0.0)
        print('%s %s: kmax %d, prumer na tap %.1f ps, podle slotu v dlazdici: %s' % (
            lbl, ch, kmax, sum(w.values()) / kmax,
            ' '.join('s%d %.1f' % (i, slot[i] / nslot[i]) for i in range(6) if nslot[i])))
        cols = sorted(col.items())
        mean_c = sum(v for _, v in cols[1:-1]) / max(1, len(cols) - 2)
        dev = [(c, v) for c, v in cols[1:-1] if abs(v / mean_c - 1.0) > 0.25]
        print('   na dlazdici (6 tapu) prumer %.0f ps; odchylka > 25 %%: %s' % (
            mean_c, ' '.join('C%d %.0f' % (c, v) for c, v in dev) or 'zadna'))
