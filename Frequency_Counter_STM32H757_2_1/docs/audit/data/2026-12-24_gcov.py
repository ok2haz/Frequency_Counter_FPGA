import csv, sys, math, statistics as st
B = "C:/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757/noc_logs/"
def load(d):
    seen = {}
    for r in csv.DictReader(open(B + d + "/ab.csv")):
        try:
            a, b, s = float(r["f_primary"]), float(r["f_secondary"]), int(r["seq"])
        except (ValueError, TypeError): continue
        if r["signal_lost"] == "1" or a <= 0 or b <= 0: continue
        seen[s] = (a, b)
    return seen
for d in sys.argv[1:]:
    m = load(d); k = sorted(m)
    f0a = st.median(m[s][0] for s in k); f0b = st.median(m[s][1] for s in k)
    ya = {s: m[s][0] / f0a - 1 for s in k}; yb = {s: m[s][1] / f0b - 1 for s in k}
    lo, hi = k[0], k[-1]
    print("\n%s: %d oken, der %d, f0 %.4f / %.4f" % (d, len(k), hi - lo + 1 - len(k), f0a, f0b))
    print("  tau[s]    ADEV A     ADEV B     sqrt|cov|  znam   chyba~     zisk A")
    PA = [0.0]; PB = [0.0]; OK = [0]
    for s in range(lo, hi + 1):
        ok = s in ya
        PA.append(PA[-1] + (ya[s] if ok else 0)); PB.append(PB[-1] + (yb[s] if ok else 0)); OK.append(OK[-1] + (1 if ok else 0))
    n = hi - lo + 1; mm = 1
    while mm * 8 < n:
        va = vb = c = c2 = 0.0; q = 0
        for i in range(0, n - 2 * mm + 1, max(1, mm // 2)):
            if OK[i + 2 * mm] - OK[i] != 2 * mm: continue
            da = (PA[i + 2 * mm] - 2 * PA[i + mm] + PA[i]) / mm; db = (PB[i + 2 * mm] - 2 * PB[i + mm] + PB[i]) / mm
            va += da * da; vb += db * db; c += da * db; c2 += (da * db) ** 2; q += 1
        if q >= 8:
            va /= 2 * q; vb /= 2 * q; cc = c / (2 * q)
            err = math.sqrt(max(c2 / q - (c / q) ** 2, 0) / (q / (1 if mm == 1 else 2))) / 2
            g = math.sqrt(abs(cc))
            print("  %7.2f  %.2e  %.2e  %.2e   %s   %.1e   %5.1fx" % (mm * .25, math.sqrt(va), math.sqrt(vb), g, "+" if cc > 0 else "-", math.sqrt(err), math.sqrt(va) / g if g else 0))
        mm *= 4
