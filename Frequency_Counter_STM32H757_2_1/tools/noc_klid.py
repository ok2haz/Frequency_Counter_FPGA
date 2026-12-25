"""Nocni beh BEZ zateze (STATUS #418): jen cte stav desky, nic nenastavuje.

Kazdych --every s posle po UART `status;gpsdo` a ulozi cely text + radek CSV. Na konci precte `errlog`, `flightrec`, `stats`,
jednou stahne surova mereni z desky (`raw_fetch.py`, deska je drzi ~18 h) a vypise verdikt.
Pouziti: python -I tools/noc_klid.py --out <adresar> --until 07:00 [--every 300] [--port COM4] [--ip 10.0.0.107]
         python -I tools/noc_klid.py --out <adresar> --eval        (jen verdikt z hotoveho CSV)
COM port je behem dotazu (~3 s) vyhradni, mezi dotazy volny.
"""
import argparse, csv, datetime as dt, os, re, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
N = r"(-?\d+(?:\.\d+)?)"
# nazev: (regex, kolikata skupina); hodnoty jsou cisla, neni-li uvedeno jinak
F = {
    "uptime": r"uptime " + N + "s", "cpu": r"CPU " + N + "%", "heap_min": r"min-ever " + N,
    "cm4_stall": r"stall x" + N, "crc": r"chyb CRC " + N + ", zar", "sym": r"symbolu celkem " + N, "linka": r"vypadku linky " + N,
    "ping_ok": r"ping brany " + N + "/", "ping_n": r"ping brany \d+/" + N,
    "st_def": r"stack default free " + N, "st_uart": r"stack Uart\s+free " + N, "st_i2c": r"stack I2C4\s+free " + N,
    "st_ui": r"stack Ui\s+free " + N, "st_fpga": r"stack Fpga\s+free " + N,
    "ltdc": r"podteceni FIFO " + N, "flip": r"podteceni FIFO \d+ / " + N, "u3_vynuc": r"plne fronte " + N,
    "dma_err": r"DMA2D: chyb " + N, "dma_to": r"DMA2D: chyb \d+, timeout " + N, "glyfy": r"preskocenych glyfu " + N,
    "diry": r"SEQ FPGA: diry " + N, "prerus": r"mereni\), preruseni " + N, "hodiny": r"HODINY 100M: OK, vypadku " + N,
    "fpga_crc": r"FPGA: link OK, CRC err " + N, "i2c4": r"TMP117 0x48 err " + N, "gpio": r"GPIO HLIDAC: " + N,
    "dl_seq": r"DATALOG.*rec seq:" + N, "dl_err": r"DATALOG.* err:" + N, "gps_zah": r"fronta zahozeno " + N,
    "ref_ok": r"(REFERENCE: bez vypadku)", "net": r"NET: (\w+ \d+ Mbit \w+)", "gpsdo": r"GPSDO: (\w+)",
    "y_ppb": r"GPSDO: .*?\| y ([+-]?[\d.]+) ppb", "faze": r"\| faze ([+-]?[\d.]+) ns", "tie": r"\| TIE ([+-]?[\d.]+) ns",
    "kod": r"TIE [^|]*\| kod " + N, "pps_ok": r"1PPS prijato " + N, "pps_rej": r"prijato \d+, odmitnuto " + N,
    "pps_diry": r"odmitnuto \d+, diry " + N, "gnss_pokl": r"poklesu " + N, "ref_ppb": r"nejistota reference " + N,
}
# smi se behem noci zvysit? (vse ostatni z techto sloupcu musi zustat stejne jako v prvnim radku)
STALE = ["cm4_stall", "crc", "sym", "linka", "ltdc", "u3_vynuc", "dma_err", "dma_to", "glyfy", "diry", "hodiny", "fpga_crc",
         "i2c4", "gpio", "dl_err", "gps_zah", "gnss_pokl", "pps_diry", "pps_rej"]


def uart(port, cmds, idle=900, mx=9000):
    r = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", os.path.join(HERE, "uartq.ps1"),
                        "-Port", port, "-Idle", str(idle), "-Max", str(mx), "-Cmds", cmds],
                       capture_output=True, timeout=120)
    return r.stdout.decode("utf-8", "replace")


def parse(t):
    o = {}
    for k, rx in F.items():
        m = re.search(rx, t)
        o[k] = m.group(1) if m else ""
    return o


def evaluate(out):
    R = list(csv.DictReader(open(os.path.join(out, "noc.csv"), encoding="utf-8")))
    G = [r for r in R if r["uptime"]]
    L = ["vzorku %d, bez odpovedi %d" % (len(R), len(R) - len(G))]
    if len(G) < 2:
        L.append("MALO DAT")
        return "\n".join(L)
    vady = []
    if len(G) < len(R):
        vady.append("deska %dx neodpovedela" % (len(R) - len(G)))
    for a, b in zip(G, G[1:]):
        if float(b["uptime"]) < float(a["uptime"]):
            vady.append("RESTART mezi %s a %s" % (a["cas"], b["cas"]))
    f = lambda r, k: float(r[k]) if r[k] not in ("", None) else None
    for k in STALE:
        v = [f(r, k) for r in G]
        if None in v:
            vady.append("%s: hodnota chybi v %d radcich" % (k, v.count(None)))
            v = [x for x in v if x is not None]
        if v and max(v) > v[0]:
            t = next(r["cas"] for r in G if f(r, k) is not None and f(r, k) > v[0])
            vady.append("%s: %g -> %g (poprve %s)" % (k, v[0], max(v), t))
    if any(not r["ref_ok"] for r in G):
        vady.append("reference hlasi vypadek")
    if len({r["net"] for r in G}) > 1:
        vady.append("rezim site se menil: %s" % sorted({r["net"] for r in G}))
    st = {}
    for r in G:
        st[r["gpsdo"]] = st.get(r["gpsdo"], 0) + 1
    if set(st) != {"LOCK"}:
        vady.append("GPSDO nebylo stale LOCK: %s" % st)
    L.append("od %s do %s, uptime %s -> %s s" % (G[0]["cas"], G[-1]["cas"], G[0]["uptime"], G[-1]["uptime"]))
    for k in ("cpu", "heap_min", "st_def", "st_uart", "st_i2c", "st_ui", "st_fpga", "y_ppb", "faze", "tie", "kod", "ref_ppb"):
        v = [f(r, k) for r in G if f(r, k) is not None]
        if v:
            L.append("  %-9s prvni %10g  min %10g  max %10g  posledni %10g" % (k, v[0], min(v), max(v), v[-1]))
    L.append("  ping brany: ztraceno %g z %g" % (
        (f(G[-1], "ping_n") - f(G[-1], "ping_ok")) - (f(G[0], "ping_n") - f(G[0], "ping_ok")), f(G[-1], "ping_n") - f(G[0], "ping_n"))
        if G[-1]["ping_n"] and G[0]["ping_n"] else "  ping brany: bez dat")
    L.append("  datalog: +%g zaznamu, GPSDO 1PPS +%g" % (f(G[-1], "dl_seq") - f(G[0], "dl_seq"), f(G[-1], "pps_ok") - f(G[0], "pps_ok")))
    L.append("VERDIKT: " + ("BEZ VADY" if not vady else "NALEZY %d" % len(vady)))
    L += ["  - " + x for x in vady]
    return "\n".join(L)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--until", default="07:00", help="konec HH:MM (nejblizsi pristi)")
    ap.add_argument("--every", type=float, default=300.0)
    ap.add_argument("--port", default="COM4")
    ap.add_argument("--ip", default="10.0.0.107")
    ap.add_argument("--eval", action="store_true")
    a = ap.parse_args()
    if a.eval:
        print(evaluate(a.out))
        return
    os.makedirs(a.out, exist_ok=True)
    now = dt.datetime.now()
    h, m = map(int, a.until.split(":"))
    end = now.replace(hour=h, minute=m, second=0, microsecond=0)
    if end <= now:
        end += dt.timedelta(days=1)
    full = open(os.path.join(a.out, "status.log"), "a", encoding="utf-8")
    cf = open(os.path.join(a.out, "noc.csv"), "a", encoding="utf-8", newline="")
    w = csv.DictWriter(cf, ["cas"] + list(F))
    if cf.tell() == 0:
        w.writeheader()
    while True:
        t0 = time.time()
        cas = dt.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
        try:
            t = uart(a.port, "status;gpsdo")
        except Exception as e:                      # vypadek USB / PC nesmi ukoncit celou noc
            t = "CHYBA UART: %r" % e
        full.write("\n######## %s\n%s\n" % (cas, t)); full.flush()
        w.writerow(dict(parse(t), cas=cas)); cf.flush()
        if dt.datetime.now() + dt.timedelta(seconds=a.every) > end:
            break
        time.sleep(max(1.0, a.every - (time.time() - t0)))
    s = evaluate(a.out)
    for name, fn in (("konec.log", lambda: uart(a.port, "stats;errlog;flightrec;usbc;tdc;net;allan log", 2500, 15000)),
                     ("raw.log", lambda: subprocess.run([sys.executable, "-I", os.path.join(HERE, "raw_fetch.py"), "--ip", a.ip, "--out",
                                                         os.path.join(a.out, "raw.csv")], capture_output=True, timeout=1500).stdout.decode("utf-8", "replace"))):
        try:
            r = fn()
        except Exception as e:
            r = "CHYBA: %r" % e
        open(os.path.join(a.out, name), "w", encoding="utf-8").write(r)
    open(os.path.join(a.out, "verdikt.txt"), "w", encoding="utf-8").write(s + "\n")
    print(s)


if __name__ == "__main__":
    main()
