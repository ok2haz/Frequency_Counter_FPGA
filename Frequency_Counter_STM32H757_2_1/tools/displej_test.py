"""Test kresleni na displeji bez sporice (UART): strida hlavni obrazovku a vsechna okna, meri podteceni LTDC a chyby DMA2D.

Sporic se NEVYPINA v nastaveni: na zacatku kazdeho kola `view 0` + `tap 4` (MENU) + `view 0` vynuluje cas necinnosti (`s_last_activity`).
Kolo = 14 oken po --okno s, pak hlavni obrazovka --hlavni s, pak `fbdiff` (skutecny pocet prekresleni + podteceni po fazich) a `status`.
Pouziti: python -I tools/displej_test.py --out <adresar> --minutes 120 [--port COM4]
COM port je po celou dobu testu obsazeny. Nic neuklada do nastaveni desky; na konci zustane hlavni obrazovka.
"""
import argparse, csv, os, re, sys, time
import serial
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import noc_klid as nk

OKNA = [v for v in range(1, 60) if v not in (4, 8, 11, 13)]   # 4 zruseno, 8 sporic, 11 splash, 13 potvrzeni restartu
HLID = ["cm4_stall", "crc", "sym", "linka", "ltdc", "u3_vynuc", "dma_err", "dma_to", "glyfy", "diry", "hodiny", "fpga_crc", "i2c4",
        "gpio", "dl_err", "gps_zah"]


class Uart:
    def __init__(self, port):
        self.p = serial.Serial(port, 115200, timeout=0.05)      # DTR = 1 (konzole CDC vysila jen pro otevreny port)
        time.sleep(0.3); self.p.reset_input_buffer()

    def cmd(self, c, idle=0.5, mx=9.0, until=None):
        """Cte do ticha `idle` s; s `until` (regex) ceka az na tento text (okno 26 se kresli ~0,55 s, ticho 0,3 s nestaci)."""
        self.p.reset_input_buffer(); self.p.write((c + "\r\n").encode())
        b, t0, last = b"", time.time(), time.time()
        while time.time() - t0 < mx and (not re.search(until, b) if until else time.time() - last < idle):
            d = self.p.read(4096)
            if d:
                b += d; last = time.time()
        return b.decode("utf-8", "replace")


def fb(t):
    m = re.search(r"FB0 (\d+)x FB1 (\d+)x FB2 (\d+)x.*?plnych (\d+), slouceni (\d+)", t)
    f = re.search(r"kresleni (\d+) \| cekani (\d+) \| flip (\d+) \| COPY-FORWARD (\d+)", t)
    return (sum(map(int, m.groups()[:3])), [int(x) for x in f.groups()], int(m.group(4)), int(m.group(5))) if m and f else None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True); ap.add_argument("--minutes", type=float, default=120.0)
    ap.add_argument("--port", default="COM4"); ap.add_argument("--okno", type=float, default=3.0); ap.add_argument("--hlavni", type=float, default=45.0)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    log = open(os.path.join(a.out, "uart.log"), "a", encoding="utf-8")
    cf = open(os.path.join(a.out, "displej.csv"), "a", encoding="utf-8", newline="")
    K = ["cas", "kolo", "prekresleni", "za_s_hlavni", "p_kresleni", "p_cekani", "p_flip", "p_copy", "slouceni", "flip_to", "max_cek"] + list(nk.F)
    w = csv.DictWriter(cf, K); w.writeheader()
    u = Uart(a.port)

    def ask(c, **k):
        for _ in range(3):
            t = u.cmd(c, **k)
            log.write("\n#### %s %s\n%s" % (time.strftime("%H:%M:%S"), c, t)); log.flush()
            if len(t.strip()) > len(c) + 2:
                return t
            time.sleep(1.0)
        return ""

    def stav():
        s = ask("status", idle=0.9); r = nk.parse(s)
        m = re.search(r"flip timeout (\d+) \| max cekani ([\d.]+)", s)
        r["flip_to"], r["max_cek"] = m.groups() if m else ("", "")
        return r

    s0, f0 = stav(), fb(ask("fbdiff", idle=0.9))
    if not f0 or not s0["uptime"]:
        sys.exit("deska neodpovida: %r %r" % (s0, f0))
    end, kolo, i, vady, okna_ok, spatne = time.time() + a.minutes * 60, 0, 0, [], {}, []
    mer, t_start, up = [], time.time(), float(s0["uptime"])
    fprev = f0
    while time.time() < end:
        kolo += 1
        ask("view 0", idle=0.3); ask("tap 4", idle=0.3)
        for _ in range(14):
            if time.time() >= end:
                break
            v = OKNA[i % len(OKNA)]; i += 1
            t0 = time.time(); t = ask("view %d" % v, mx=3.0, until=rb"VIEW \d+: [^\n]*\n")
            if "VIEW %d: vykresleno okno %d" % (v, v) in t:
                okna_ok[v] = okna_ok.get(v, 0) + 1
            else:
                spatne.append((time.strftime("%H:%M:%S"), v, t.strip()[-60:]))
            time.sleep(max(0.0, a.okno - (time.time() - t0)))
        ask("view 0", idle=0.3)
        fa, ta = fb(ask("fbdiff", idle=0.7)), time.time()
        time.sleep(a.hlavni)
        fz, tz = fb(ask("fbdiff", idle=0.7)), time.time()
        r = stav()
        r.update(cas=time.strftime("%Y-%m-%d %H:%M:%S"), kolo=kolo)
        if fa and fz:
            rate = (fz[0] - fa[0]) / (tz - ta); mer.append(rate)
            r.update(prekresleni=fz[0] - f0[0], za_s_hlavni="%.1f" % rate, slouceni=fz[3] - f0[3],
                     **dict(zip(("p_kresleni", "p_cekani", "p_flip", "p_copy"), (x - y for x, y in zip(fz[1], f0[1])))))
            fprev = fz
        w.writerow({k: r.get(k, "") for k in K}); cf.flush()
        if r["uptime"]:
            if float(r["uptime"]) < up:
                vady.append("RESTART pred %s" % r["cas"])
            up = float(r["uptime"])
            for k in HLID + ["flip_to"]:
                if r[k] != s0[k] and not any(x.startswith(k + ":") for x in vady):
                    vady.append("%s: %s -> %s (poprve %s, kolo %d)" % (k, s0[k], r[k], r["cas"], kolo))
        else:
            vady.append("status bez odpovedi %s" % r["cas"])
        last = r
    ask("view 0", idle=0.3)
    n = fprev[0] - f0[0]; ur = [x - y for x, y in zip(fprev[1], f0[1])]
    L = ["trvani %.1f min, kol %d, prekresleni %d (%.1f/s prumer)" % ((time.time() - t_start) / 60, kolo, n, n / (time.time() - t_start)),
         "hlavni obrazovka: prekresleni/s min %.1f max %.1f" % (min(mer), max(mer)) if mer else "hlavni obrazovka: bez dat",
         "okna: ruznych %d z %d, vykresleni %d, neuspesnych %d %s" % (len(okna_ok), len(OKNA), sum(okna_ok.values()), len(spatne), spatne[:6]),
         "podteceni LTDC: kresleni %d, cekani %d, flip %d, copy-forward %d = %.2f na 1000 prekresleni" % (*ur, 1000.0 * sum(ur) / max(1, n)),
         "max cekani DMA2D %s -> %s ms, UiTask zasobnik min %s B, CPU %s %%" % (s0["max_cek"], last["max_cek"], last["st_ui"], last["cpu"])]
    if mer and min(mer) < 5.0:
        vady.append("displej nejspis usnul (hlavni obrazovka %.1f prekresleni/s)" % min(mer))
    if spatne:
        vady.append("okna nevykreslena: %d" % len(spatne))
    L.append("VERDIKT: " + ("BEZ VADY" if not vady else "NALEZY %d" % len(vady))); L += ["  - " + x for x in vady]
    s = "\n".join(L); print(s)
    open(os.path.join(a.out, "verdikt.txt"), "w", encoding="utf-8").write(s + "\n")


if __name__ == "__main__":
    main()
