#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
ltdc_bisect.py - ktery prikaz / zatez zpusobuje podteceni LTDC (poskozene snimky) a kolik HTTP chyb dava web.

Noc 2026-12-20/21 (STATUS #431): podteceni 125 na 1000 flipu, 80 % z toho ve fazi COPY-FORWARD (`fbdiff`), a HTTP chyby
43,8 % pri 12 vlaknech. Tento nastroj pousti kazdou zatez SAMOSTATNE (stejne dlouho, mezi nimi klid) a pro kazdou zmeri:
  - prirustek podteceni LTDC a flipu (`status`) -> podteceni na 1000 flipu,
  - rozklad po fazich `present()` z `fbdiff` (kresleni | cekani | flip | COPY-FORWARD),
  - u webovych zatezi pomer HTTP ok / chyba / 503 a SCPI chyby.
Vysledek je tabulka (konzole + <out>/ltdc_bisect.md). Radky nad limitem jsou oznaceny `<== VADA`; prvni a posledni faze je klid
(kontrola, ze cisla nerostou sama od sebe).

Pouziti:  python -I tools/ltdc_bisect.py --ip 10.0.0.107 --port COM4 --out <adresar> [--sec 40] [--only view,tap,http5]
          python -I tools/ltdc_bisect.py --selftest
COM port je EXKLUZIVNI (nepousti zaroven stress21 ani uartq). Nic z toho nemeni nastaveni mereni ani nemaze data.
"""
import argparse, importlib.util, os, re, sys, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
_spec = importlib.util.spec_from_file_location("s21", os.path.join(HERE, "stress21.py"))
s21 = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(s21)

LIM_PER_1000 = 10.0

LTDC_RE = re.compile(r"LTDC: podteceni FIFO\s+(\d+)\s*/\s*(\d+)")
PH_RE = re.compile(r"kresleni\s+(\d+)\s*\|\s*cekani\s+(\d+)\s*\|\s*flip\s+(\d+)\s*\|\s*COPY-FORWARD\s+(\d+)")

# (jmeno, prikaz nebo None pro webovou zatez, idle ms, max ms)
CMD_PHASES = [
    ("klid", None, 0, 0),
    ("PREPINANI OKEN (view cyklus)", ("view 23", "view 0", "view 45", "view 0", "view 47", "view 6", "view 3", "view 0"), 300, 3000),
    ("hlavni + clear", ("screen main", "clear"), 300, 4000),
    ("tap 3 + hlavni", ("tap 3", "view 0"), 300, 3000),
    ("view 23 (Allan)", "view 23", 300, 3000), ("view 6 (histogram)", "view 6", 300, 3000),
    ("view 45 (GPSDO TIE)", "view 45", 300, 3000), ("view 47 (odchylka)", "view 47", 300, 3000),
    ("view 3 (health)", "view 3", 300, 3000), ("view 0 (hlavni)", "view 0", 300, 3000),
    ("tap 3 (cyklus)", "tap 3", 300, 3000), ("screen main", "screen main", 300, 4000), ("clear", "clear", 300, 3000),
    ("membench", "membench", 2500, 60000), ("selftest", "selftest", 2000, 20000), ("fpgaloop", "fpgaloop", 1500, 12000),
    ("fpgaraw", "fpgaraw", 1200, 9000), ("bgcheck", "bgcheck", 1500, 10000), ("qspispeed", "qspispeed", 1500, 15000),
    ("sdramlog", "sdramlog", 800, 6000), ("seglog", "seglog", 800, 6000), ("sensors", "sensors", 1200, 8000),
    ("scanner (I2C4)", "scanner", 1500, 15000), ("scan1 (I2C1)", "scan1", 1500, 15000), ("si5356", "si5356", 800, 5000),
    ("usbc regs", "usbc regs", 800, 5000), ("fpga v3 test", "fpga v3 test", 1500, 10000), ("tdc", "tdc", 1200, 8000),
    ("stats", "stats", 900, 10000), ("sd test", "sd test", 3000, 60000), ("screenshot sd", "screenshot sd", 3000, 60000),
    ("sdram banks", "sdram banks", 6000, 90000), ("sdram full", "sdram full", 8000, 90000),
    ("datalog verify", "datalog verify", 6000, 60000),
]
WEB_PHASES = [  # (jmeno, vlakna HTTP, SSE, SCPI, log_hammer)
    ("web: HTTP 5 vlaken", 5, 0, 0, 0), ("web: HTTP 12 vlaken", 12, 0, 0, 0), ("web: SSE 2", 0, 2, 0, 0),
    ("web: SCPI 2", 0, 0, 2, 0), ("web: /api/log", 0, 0, 0, 1), ("web: vse (5 HTTP + 2 SSE + 2 SCPI + log)", 5, 2, 2, 1),
]


def parse_ltdc(txt):
    m = LTDC_RE.search(txt)
    return (int(m.group(1)), int(m.group(2))) if m else None


def parse_phases(txt):
    m = PH_RE.search(txt)
    return tuple(int(x) for x in m.groups()) if m else None


def snapshot():
    for _ in range(3):
        st = s21.uart("status", 3000, 15000)
        lt = parse_ltdc(st)
        if lt:
            break
        time.sleep(2)
    fb = s21.uart("fbdiff", 1500, 8000)
    return lt, parse_phases(fb)


def run_cmd_phase(cmd, idle, mx, sec):
    t_end = time.time() + sec
    n = 0
    cmds = cmd if isinstance(cmd, tuple) else (cmd,)
    while time.time() < t_end:
        s21.uart(cmds[n % len(cmds)], idle, mx)
        n += 1
        time.sleep(0.1)
    return n


def run_web_phase(ip, nh, nsse, nscpi, nlog, sec):
    s21.STOP.clear()
    th = [threading.Thread(target=s21.http_worker, args=(ip,), daemon=True) for _ in range(nh)]
    th += [threading.Thread(target=s21.sse_worker, args=(ip,), daemon=True) for _ in range(nsse)]
    th += [threading.Thread(target=s21.scpi_worker, args=(ip,), daemon=True) for _ in range(nscpi)]
    th += [threading.Thread(target=s21.log_hammer, args=(ip,), daemon=True) for _ in range(nlog)]
    for t in th:
        t.start()
    time.sleep(sec)
    s21.STOP.set()
    for t in th:
        t.join(timeout=40)     # vlakna se MUSI ukoncit, jinak by bezela do dalsi faze
    if any(t.is_alive() for t in th):
        print('POZOR: webova vlakna se neukoncila do 40 s', flush=True)
    s21.STOP.clear()


def idle(sec):
    time.sleep(sec)


def fmt_row(r):
    flips = r["dflips"]
    per = (r["dltdc"] * 1000.0 / flips) if flips >= 20 else None
    ph = r.get("dph") or (0, 0, 0, 0)
    extra = ""
    if r.get("web"):
        w = r["web"]
        tot = w["http_ok"] + w["http_err"] + w["http_503"]
        if tot:
            extra = "HTTP ok %d err %d (%.0f %%) 503 %d" % (w["http_ok"], w["http_err"], 100.0 * w["http_err"] / tot, w["http_503"])
        if w["scpi_ok"] + w["scpi_err"]:
            extra += " SCPI ok %d err %d" % (w["scpi_ok"], w["scpi_err"])
    flag = ""
    if r["dltdc"] >= 5 or (per is not None and per > LIM_PER_1000):
        flag = "<== VADA"
    return ("| %-38s | %5d | %6d | %6d | %8s | %5d %5d %4d %5d | %s %s |" %
            (r["name"], r.get("runs", 0), flips, r["dltdc"], ("%.1f" % per) if per is not None else "-",
             ph[0], ph[1], ph[2], ph[3], extra, flag))


HEADER = ("| %-38s | %5s | %6s | %6s | %8s | %-26s | %s |" %
          ("faze", "spust.", "flipu", "podt.", "na 1000", "kresl cek flip COPYFWD", "web / verdikt"))


def selftest():
    assert parse_ltdc("LTDC: podteceni FIFO 17062 / 144611 flipu = 117 na 1000") == (17062, 144611)
    assert parse_phases("  podteceni po fazich: kresleni 3442 | cekani 0 | flip 0 | COPY-FORWARD 13623") == (3442, 0, 0, 13623)
    r = {"name": "x", "runs": 3, "dflips": 100, "dltdc": 20, "dph": (1, 0, 0, 19)}
    assert "<== VADA" in fmt_row(r)
    r2 = dict(r, dltdc=0, dph=(0, 0, 0, 0))
    assert "VADA" not in fmt_row(r2)
    print("selftest OK")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ip", default="10.0.0.107")
    ap.add_argument("--port", default="COM4")
    ap.add_argument("--out", default="")
    ap.add_argument("--sec", type=int, default=40, help="delka jedne faze [s]")
    ap.add_argument("--only", default="", help="jen faze, jejichz jmeno obsahuje nektery z podretezcu (carkou)")
    ap.add_argument("--pre", default="", help="prikazy UART pred merenim, oddelene strednikem (napr. 'qos ltdc 15')")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    s21.PORT[0] = a.port
    os.makedirs(a.out or ".", exist_ok=True)
    only = [x.strip().lower() for x in a.only.split(",") if x.strip()]
    sel = lambda name: (not only) or name.lower() == "klid" or any(o in name.lower() for o in only)

    plan = []
    for name, cmd, idl, mx in CMD_PHASES:
        if sel(name):
            plan.append(("cmd", name, cmd, idl, mx))
    for name, nh, nsse, nscpi, nlog in WEB_PHASES:
        if sel(name):
            plan.append(("web", name, (nh, nsse, nscpi, nlog)))
    plan.append(("cmd", "klid (na konci)", None, 0, 0))
    print("faz:", len(plan), "x", a.sec, "s + klid mezi nimi 8 s -> asi %d min" % (len(plan) * (a.sec + 20) // 60), flush=True)

    for pc in [x.strip() for x in a.pre.split(";") if x.strip()]:
        s21.uart(pc, 600, 4000)
        print("pre:", pc, flush=True)
    rows = []
    prev = snapshot()
    if not prev[0]:
        print("status bez LTDC radku - konec"); return 2
    for ph in plan:
        name = ph[1]
        s21.uart("screen main", 300, 4000)
        time.sleep(3)
        prev = snapshot()
        w0 = dict(s21.STATS)
        t0 = time.time()
        runs = 0
        if ph[0] == "web":
            run_web_phase(a.ip, *ph[2], a.sec)
            runs = 0
        elif ph[2] is None:
            idle(a.sec)
        else:
            runs = run_cmd_phase(ph[2], ph[3], ph[4], a.sec)
        cur = snapshot()
        if not cur[0]:
            print("%s: status bez odpovedi, preskakuji" % name); continue
        (l0, f0), (l1, f1) = prev[0], cur[0]
        r = {"name": name, "runs": runs, "dflips": f1 - f0, "dltdc": l1 - l0}
        if prev[1] and cur[1]:
            r["dph"] = tuple(c - p for c, p in zip(cur[1], prev[1]))
        if ph[0] == "web":
            w1 = dict(s21.STATS)
            r["web"] = {k: w1[k] - w0[k] for k in ("http_ok", "http_err", "http_503", "scpi_ok", "scpi_err")}
        rows.append(r)
        print(fmt_row(r), flush=True)
        time.sleep(8)       # klid mezi fazemi: dobehne fronta, LTDC se ustali
        prev = snapshot()

    lines = ["# LTDC bisect %s (faze %d s, limit %.0f na 1000 flipu)" % (s21.iso(), a.sec, LIM_PER_1000), "", HEADER,
             "|" + "|".join("-" * n for n in (40, 7, 8, 8, 10, 28, 40)) + "|"]
    lines += [fmt_row(r) for r in rows]
    bad = [r["name"] for r in rows if "<== VADA" in fmt_row(r)]
    lines += ["", "VADY: %d %s" % (len(bad), ("- " + "; ".join(bad)) if bad else "(zadna faze nad limitem)")]
    with open(os.path.join(a.out or ".", "ltdc_bisect.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    print("\n".join(lines))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
