#!/usr/bin/env python3
"""Spickovy zdvih rychle FM ze zaznamu 512 po sobe jdoucich hran (STATUS #470), bez zmeny firmwaru.

  fm_raw.py --port COM4 --carrier 10e6 [--channel a] [--captures 20] [--window 20e-6]
  fm_raw.py --file vypis.txt --carrier 10e6      (ulozeny vystup `fpga raw a dump`)
  fm_raw.py --selftest

Kanal musi byt prave mereny (nebo zapnute mereni obou), jinak FPGA neznackuje. Kazdy zaznam pokryje u 10 MHz a
predelicky 16 asi 0,8 ms; ze vice zaznamu s nahodnou fazi se odhadne spicka. NENI to prubeh: mezi zaznamy je mezera,
takze hlas ani dlouhy prubeh z toho nevznikne. Okno prumerovani tlumi modulaci s kmitoctem fm jako sinc(fm * okno).
"""
import argparse, math, random, re, sys, time

ROW = re.compile(r"^\s*(\d+)\s+(-?\d+\.\d+) s\s+d ")


def parse(text):
    """Vypis `fpga raw .. dump` -> seznam zaznamu (kazdy = casy znacek [s])."""
    caps, cur = [], []
    for line in text.splitlines():
        m = ROW.match(line)
        if not m:
            continue
        if int(m.group(1)) == 0 and cur:
            caps.append(cur)
            cur = []
        cur.append(float(m.group(2)))
    if cur:
        caps.append(cur)
    return caps


def divider(marks, carrier):
    """Predelicka z pomeru nosne a kmitoctu znacek (mocnina 2, nejvys 16)."""
    fm = (len(marks) - 1) / (marks[-1] - marks[0])
    p = min((1, 2, 4, 8, 16), key=lambda v: abs(math.log(carrier / (fm * v))))
    if abs(carrier / (fm * p) - 1.0) > 0.2:
        raise SystemExit("nosna %.6g Hz neodpovida znackam (%.6g Hz x 1..16)" % (carrier, fm))
    return p


def freqs(marks, p, window_s):
    """Kmitocet v posuvnych oknech: sklon primky index-hrany proti casu (nejmensi ctverce)."""
    step = (marks[-1] - marks[0]) / (len(marks) - 1)
    w = max(4, int(round(window_s / step)) + 1)
    if w > len(marks):
        w = len(marks)
    out = []
    for k in range(0, len(marks) - w + 1, max(1, w // 4)):
        t = [v - marks[k] for v in marks[k:k + w]]
        tm, nm = sum(t) / w, (w - 1) / 2.0
        num = sum((i - nm) * (t[i] - tm) for i in range(w))
        den = sum((i - nm) ** 2 for i in range(w))
        out.append(p * den / num)
    return out, (w - 1) * step


def analyse(caps, carrier, window_s):
    p = divider(caps[0], carrier)
    f, used = [], 0.0
    for c in caps:
        v, used = freqs(c, p, window_s)
        f += v
    mean = sum(f) / len(f)
    rms = math.sqrt(sum((x - mean) ** 2 for x in f) / len(f))
    return {"p": p, "n": len(caps), "window": used, "mean": mean, "up": max(f) - mean, "down": mean - min(f),
            "peak": (max(f) - min(f)) / 2.0, "rms": rms,
            "floor": carrier * 29e-12 / used}                       # rozptyl rozdilu dvou znacek / okno


def report(r, carrier):
    print("zaznamu %d, predelicka %d, okno %.1f us" % (r["n"], r["p"], r["window"] * 1e6))
    print("stredni kmitocet %.3f Hz (odchylka od zadane nosne %+.3f Hz)" % (r["mean"], r["mean"] - carrier))
    print("zdvih: spicka (+-) %.1f Hz | nahoru %.1f Hz, dolu %.1f Hz | efektivni %.1f Hz (sinus: spicka = %.1f Hz)"
          % (r["peak"], r["up"], r["down"], r["rms"], r["rms"] * math.sqrt(2)))
    print("mez sumu jednoho okna asi %.1f Hz; zdvih pod trojnasobkem meze neni prukazny" % r["floor"])


def capture(port, ch, count):
    import serial
    s = serial.Serial(port, 115200, timeout=0.3)
    text = ""
    for i in range(count):
        s.reset_input_buffer()
        s.write(("fpga raw %s dump\r\n" % ch).encode())
        buf, t0, last = b"", time.time(), time.time()
        while time.time() - t0 < 20:
            d = s.read(4096)
            if d:
                buf += d
                last = time.time()
            elif b"prvni..posledni" in buf or time.time() - last > 7:
                break
        part = buf.decode("utf-8", "replace")
        if "znacek 0 " in part:
            raise SystemExit("zadne znacky: kanal %s se prave nemeri (zvolte ho nebo zapnete mereni obou)" % ch.upper())
        text += part
        time.sleep(random.uniform(0.0, 0.05))                       # rozhodit fazi vuci modulaci
        print("zaznam %d/%d" % (i + 1, count), file=sys.stderr)
    s.close()
    return text


def selftest():
    random.seed(11)
    carrier, dev, fm, p = 10e6, 50e3, 1000.0, 16
    caps = []
    for _ in range(20):
        t0, marks, t = random.random(), [], 0.0
        ph0 = 2 * math.pi * fm * t0
        for n in range(512):
            want = n * p
            for _ in range(8):                                       # faze: carrier*t + dev/(2 pi fm) * (...) = want
                phase = carrier * t + dev / (2 * math.pi * fm) * (math.cos(ph0) - math.cos(2 * math.pi * fm * t + ph0))
                t += (want - phase) / (carrier + dev * math.sin(2 * math.pi * fm * t + ph0))
            marks.append(t + random.gauss(0, 20e-12))
        caps.append(marks)
    r = analyse(caps, carrier, 20e-6)
    quiet = analyse([[n * p / carrier + random.gauss(0, 20e-12) for n in range(512)]], carrier, 20e-6)
    text = "".join("  %3d  %.15f s  d 0.000001600000 s\n" % (i, v) for i, v in enumerate(caps[0]))
    ok = r["p"] == 16 and abs(r["peak"] / dev - 1) < 0.02 and abs(r["rms"] * math.sqrt(2) / dev - 1) < 0.05 \
        and quiet["peak"] < 3 * quiet["floor"] and len(parse(text + text)) == 2
    print("FM 50 kHz / 1 kHz: spicka %.0f Hz, z efektivni %.0f Hz; klid %.1f Hz (mez %.1f Hz) -> %s"
          % (r["peak"], r["rms"] * math.sqrt(2), quiet["peak"], quiet["floor"], "PASS" if ok else "FAIL"))
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port")
    ap.add_argument("--file")
    ap.add_argument("--carrier", type=float)
    ap.add_argument("--channel", choices="ab", default="a")
    ap.add_argument("--captures", type=int, default=20)
    ap.add_argument("--window", type=float, default=20e-6)
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if not a.carrier or not (a.port or a.file):
        ap.error("je treba --carrier a --port nebo --file")
    text = open(a.file, encoding="utf-8", errors="replace").read() if a.file else capture(a.port, a.channel, a.captures)
    caps = [c for c in parse(text) if len(c) >= 16]
    if not caps:
        raise SystemExit("ve vypisu nejsou znacky")
    report(analyse(caps, a.carrier, a.window), a.carrier)
    return 0


if __name__ == "__main__":
    sys.exit(main())
