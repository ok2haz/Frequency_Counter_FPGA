# Emulace holdoveru ze zaznamu LOCK: x_hold = (x - x0) - K * integral(kod - kod_hold)
import csv, datetime, numpy as np
K = 3.85e-11
R = "C:/GitHub/Frequency_Counter_FPGA/"
def num(v):
    try: return float(v)
    except Exception: return np.nan
def a(p, d, f):
    rows = [r for r in csv.DictReader(open(R + p, encoding="utf-8", errors="replace"), delimiter=d) if "LOCK" in (r.get("state") or r.get("gpsdo") or r.get("gpsdo_state") or "")]
    return np.array([f(r) for r in rows], float)
D = {
 "13.11.": a("Frequency_Counter_STM32H757/noc_logs/20261113_lock/overnight_lock.csv", ";", lambda r: (num(r["unix"]), num(r["code"]), num(r["phase_ns"]), num(r["t_ocxo_c"]))),
 "16.11.": a("Frequency_Counter_STM32H757/noc_logs/20261116_lock/overnight_lock.csv", ";", lambda r: (num(r["unix"]), num(r["code"]), num(r["phase_ns"]), num(r["t_ocxo_c"]))),
}
for n, d in (("22.12.", "noc_klid_20261222"), ("23.12.", "noc_klid_20261223")):
    D[n] = a("Frequency_Counter_STM32H757_2_1/noc_logs/%s/noc.csv" % d, ",", lambda r: (datetime.datetime.fromisoformat(r["cas"]).timestamp(), num(r["kod"]), num(r["faze"]), np.nan))
out = {}
for n, m in D.items():
    m = m[np.isfinite(m[:, :3]).all(1)]; t = m[:, 0]
    # vynech rozbeh: prvnich 90 min zaznamu (dosedani po LOCK)
    m = m[t > t[0] + 5400]; t, c, x, T = m.T
    p = np.polyfit((t - t[0]) / 3600, c, 1)
    print("%s N=%d %.1f h, krok %.0f s, kod p-p %.2f LSB (%.2f ppb), trend %+.3f LSB/h = %+.3f ppb/den, T p-p %.2f C" % (n, len(t), (t[-1]-t[0])/3600, np.median(np.diff(t)), np.ptp(c), np.ptp(c)*K*1e9, p[0], p[0]*K*1e9*24, np.ptp(T) if np.isfinite(T).any() else -1))
    for H in (1, 2, 4):
        for L in (2,):
            for i in range(len(t)):
                if t[i] - t[0] < L*3600 or t[i] + H*3600 > t[-1]: continue
                w = (t >= t[i] - L*3600) & (t <= t[i]); f = (t >= t[i]) & (t <= t[i] + H*3600)
                if np.max(np.diff(t[f])) > 900 or w.sum() < 8: continue
                q = np.polyfit(t[w] - t[i], c[w], 1)
                for nm, hc in (("posledni kod", np.full(f.sum(), c[i])), ("prumer 30 min", np.full(f.sum(), c[(t >= t[i]-1800) & (t <= t[i])].mean())), ("primka 2 h", np.polyval(q, t[f] - t[i]))):
                    e = c[f] - hc; I = np.sum((e[1:] + e[:-1]) / 2 * np.diff(t[f]))
                    out.setdefault((n, H, nm), []).append((x[f][-1] - x[f][0]) - K * I * 1e9)
print("\nemulovany holdover: |chyba casu| ns  (rms / max), prekryvajici se starty")
for n in D:
    for H in (1, 2, 4):
        s = "%s %d h: " % (n, H)
        for nm in ("posledni kod", "prumer 30 min", "primka 2 h"):
            v = np.array(out.get((n, H, nm), [np.nan])); s += " %s %4.0f/%4.0f |" % (nm, np.sqrt(np.mean(v**2)), np.max(np.abs(v)))
        print(s, len(out.get((n, H, "primka 2 h"), [])))
