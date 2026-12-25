"""Je chyba okna funkci JEN odstupu d (jemne, po oknech 0.025 ns), nezavisle na fazi vuci taktu?
Tabulka T_h[i] = prumer chyby oken s indexem i = (seq - seq0) mod 4000 (d = d0_h - 0.025 i).
Mezi hodinami kruhova korelace -> nejlepsi posun (v oknech = 0.025 ns v d) vs posun z kotev.
Pouziti: r_dfine.py <adresar> <d0.npy>"""
import csv, sys
import numpy as np
DIR = sys.argv[1]; D0 = np.load(sys.argv[2])
KA = [41, 43, 47, 53, 37] * 2
T = {'A': {}, 'B': {}}; E = {'A': {}, 'B': {}}
for h in range(1, 11):
    sq, fa, fb = [], [], []
    for x in csv.DictReader(open('%s/h%d/ab.csv' % (DIR, h))):
        sq.append(int(x['seq'])); fa.append(float(x['f_primary'])); fb.append(float(x['f_secondary']))
    sq = np.array(sq) ; ka = KA[h - 1]
    for ch, f, k in (('A', np.array(fa), ka), ('B', np.array(fb), ka + 1)):
        e = (f / (1e7 + k * 1e-3) - 1) * 0.25e12; e -= np.median(e)
        m = abs(e) < 6 * 1.4826 * np.median(abs(e)); i = (sq - sq[0]) % 4000
        S = np.bincount(i[m], e[m], 4000); N = np.bincount(i[m], None, 4000)
        T[ch][h] = np.where(N > 0, S / np.maximum(N, 1), 0.0); E[ch][h] = (i[m], e[m])

def xc(a, b):
    # c[s] = sum_i a[i] b[i+s]
    return np.real(np.fft.ifft(np.conj(np.fft.fft(a)) * np.fft.fft(b)))

for ch in 'AB':
    print('\n=== kanal %s ===' % ch)
    print('cil zdroj   posun z dat [okna]  z kotev  rozdil[ns]  korel(max)  korel(2.nejvyssi)  sigma cile -> s tabulkou zdroje [ps]')
    for h in range(1, 11):
        for g in range(1, 11):
            if g == h: continue
            if not (g % 5 == h % 5 or g == (h % 10) + 1): continue   # stejny par + jeden sousedni par
            a = T[ch][g] - T[ch][g].mean(); b = T[ch][h] - T[ch][h].mean()
            c = xc(b, a) / np.sqrt((a ** 2).sum() * (b ** 2).sum())
            # tabulka g posunuta o s: T_g[(i + s) % 4000] odpovida T_h[i], kdyz d_h(i) = d_g(i+s)
            s = int(np.argmax(c)); c2 = np.sort(c)[-30]
            # z kotev: d_h0 - 0.025 i = d_g0 - 0.025 (i+s) -> s = (d_g0 - d_h0)/0.025
            sp = int(round(((D0[g - 1] - D0[h - 1]) % 100) / 0.025)) % 4000
            dd = ((s - sp + 2000) % 4000 - 2000) * 0.025
            i, e = E[ch][h]; r = e - T[ch][g][(i + s) % 4000]
            print('h%-2d h%-2d %s  %5d          %5d   %+7.3f     %.3f       %.3f            %5.1f -> %5.1f' % (
                h, g, 'stejny par' if g % 5 == h % 5 else 'jiny par  ', s, sp, dd, c.max(), c2,
                np.sqrt(np.mean(e ** 2)), np.sqrt(np.mean(r ** 2))))
