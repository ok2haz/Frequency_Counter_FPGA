#!/usr/bin/env python3
"""Porovnani hodin dvou pristroju na dalku (STATUS #466), 1. krok: zaznam na PC a rozdil fazi.

  record  --host 10.0.0.107 --out a.csv          kazdou sekundu cas GPS, faze OCXO-GPS a stav smycky (Ctrl+C konci)
  compare a.csv b.csv                            rozdil rad ve spolecnych sekundach, kde jsou oba v LOCK
  selftest                                       kontrola vypoctu na umelych datech

Spolecna chyba GPS se v rozdilu rusi, zustane rozdil obou OCXO (a nespolecny sum prijimacu). Uklada se JEN cas, faze,
stav a teplota -- nikdy poloha anteny.
"""
import argparse, csv, datetime as dt, json, math, random, sys, time, urllib.request


def record(host, out):
    url = "http://%s/api/state" % host
    last = None
    with open(out, "a", newline="") as f:
        w = csv.writer(f)
        if f.tell() == 0:
            w.writerow(["utc", "x_ns", "state", "temp_ocxo_c"])
        while True:
            try:
                s = json.load(urllib.request.urlopen(url, timeout=3))
                t = s.get("gps", {}).get("time")
                g = s.get("gpsdo", {})
                if t and t != last:
                    last = t
                    now = dt.datetime.now(dt.timezone.utc)
                    stamp = dt.datetime.combine(now.date(), dt.time.fromisoformat(t), dt.timezone.utc)
                    if stamp - now > dt.timedelta(hours=12):
                        stamp -= dt.timedelta(days=1)
                    elif now - stamp > dt.timedelta(hours=12):
                        stamp += dt.timedelta(days=1)
                    w.writerow([stamp.strftime("%Y-%m-%dT%H:%M:%SZ"), g.get("xr_ns"), g.get("state"), s.get("temp_ocxo_c")])
                    f.flush()
            except (OSError, ValueError) as e:
                print("cteni selhalo: %s" % e, file=sys.stderr)
            time.sleep(0.3)


def load(path):
    out = {}
    with open(path, newline="") as f:
        for r in csv.DictReader(f):
            if r["state"] == "LOCK" and r["x_ns"] not in ("", "None"):
                t = int(dt.datetime.strptime(r["utc"], "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=dt.timezone.utc).timestamp())
                out[t] = float(r["x_ns"])
    return out


def segments(a, b, max_gap=2):
    """Souvisle useky spolecnych sekund. Faze se po navratu do LOCK kotvi znovu, takze pres diru nelze navazovat."""
    seg, prev = [], None
    for t in sorted(set(a) & set(b)):
        if prev is not None and t - prev > max_gap:
            yield seg
            seg = []
        while seg and t - seg[-1][0] > 1:                      # kratkou diru dopln linearne
            seg.append((seg[-1][0] + 1, seg[-1][1]))
        seg.append((t, a[t] - b[t]))
        prev = t
    if seg:
        yield seg


def analyse(seg):
    n = len(seg)
    x = [v for _, v in seg]
    tm, xm = (n - 1) / 2.0, sum(x) / n
    sxx = sum((i - tm) ** 2 for i in range(n))
    k = sum((i - tm) * (x[i] - xm) for i in range(n)) / sxx    # ns/s = 1e-9
    res = [x[i] - xm - k * (i - tm) for i in range(n)]
    rows = []
    tau = 1
    while 3 * tau < n:
        d2 = [x[i + 2 * tau] - 2 * x[i + tau] + x[i] for i in range(n - 2 * tau)]
        adev = math.sqrt(sum(d * d for d in d2) / (2.0 * len(d2))) / tau * 1e-9
        pre = [0.0]
        for d in d2:
            pre.append(pre[-1] + d)
        m = [(pre[j + tau] - pre[j]) / tau for j in range(len(d2) - tau + 1)]
        tdev = math.sqrt(sum(v * v for v in m) / (6.0 * len(m)))          # ns
        rows.append((tau, adev, tdev))
        tau *= 10
    return k * 1e-9, math.sqrt(sum(r * r for r in res) / n), rows


def compare(pa, pb):
    a, b = load(pa), load(pb)
    segs = [s for s in segments(a, b) if len(s) >= 60]
    if not segs:
        print("zadny spolecny usek alespon 60 s ve stavu LOCK (A %d s, B %d s)" % (len(a), len(b)))
        return 1
    s = max(segs, key=len)
    y, rms, rows = analyse(s)
    print("nejdelsi spolecny usek: %d s (useku %d)" % (len(s), len(segs)))
    print("rozdil kmitoctu A-B: %+.3e" % y)
    print("rozdil faze po odecteni primky: %.2f ns ef." % rms)
    print("%8s %12s %12s" % ("tau [s]", "ADEV", "TDEV [ns]"))
    for tau, ad, td in rows:
        print("%8d %12.2e %12.3f" % (tau, ad, td))
    return 0


def selftest():
    random.seed(5)
    common = [random.gauss(0, 20) for _ in range(5000)]        # spolecna chyba GPS 20 ns
    a = {t: common[t] + random.gauss(0, 1) + 0.002 * t for t in range(5000)}
    b = {t: common[t] + random.gauss(0, 1) for t in range(5000)}
    del a[2000]
    segs = list(segments(a, b))
    y, rms, rows = analyse(segs[0])
    ok = len(segs) == 1 and abs(y - 2e-12) < 5e-14 and 1.2 < rms < 1.7 and abs(rows[0][2] - 1.41) < 0.15
    print("usek %d s, y %.3e, rms %.2f ns, TDEV(1) %.2f ns -> %s" % (len(segs[0]), y, rms, rows[0][2], "PASS" if ok else "FAIL"))
    return 0 if ok else 1


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    s = p.add_subparsers(dest="cmd", required=True)
    r = s.add_parser("record")
    r.add_argument("--host", required=True)
    r.add_argument("--out", required=True)
    c = s.add_parser("compare")
    c.add_argument("a")
    c.add_argument("b")
    s.add_parser("selftest")
    args = p.parse_args()
    if args.cmd == "record":
        try:
            record(args.host, args.out)
        except KeyboardInterrupt:
            return 0
    return compare(args.a, args.b) if args.cmd == "compare" else selftest()


if __name__ == "__main__":
    sys.exit(main())
