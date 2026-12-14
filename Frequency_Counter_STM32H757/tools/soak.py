#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
soak.py - skutecny zatezovy (soak) test GPSDO/citac desky.

Tlaci na VSECHNY ctyri osy NARAZ (soubeh = kde se schovavaji zavody a hladoveni):
  A) UART + planovac : jedno vlakno vlastni COM10 (port je exkluzivni!) a v tesne
     smycce strida lehke dotazy (status/stats/sensors/freq) s tezsimi blokujicimi
     prikazy (membench, selftest, fpgaraw, fpgaloop, sdramlog) -> tlak na UartTask,
     uartTxMutex, sdilene globaly, SPI mutex a planovac.
  B) FPGA/SPI        : fpgaloop/fpgaraw drzi SPI mutex -> FpgaTask musi zavodit;
     hlidac sleduje CRC err, SEQ diry (zmeskana mereni), roztrzena cteni.
  C) Pamet           : membench vsech cilu + sdramlog; hlidac cte chybne bity,
     retenci a LTDC podteceni. Membench je destruktivni JEN na vyhrazeny scratch.
  D) Sit / CM4       : nekolik vlaken bije na HTTP /api/* + SSE /api/stream + raw
     SCPI 5025 soucasne -> tlak na httpd, pool spojeni, 503 datalog transferu, CM4.

Hlidac kazdych --mon s vyzve `status` (+ obcas `stats`) a parsuje PORUCHOVE PODPISY,
rozlisuje OCEKAVANE od SKUTECNE VADY:
  - SKUTECNA VADA: reset za behu (vzroste pocet resetu / zmeni se pricina), crash
    black-box (stall:/stack:/hal_err), prazdny volny stack <256 B, nesoulad IPC bank,
    CM4 prejde alive->absent, LTDC podteceni zacne rust, novy NEZAMCENO/LOS_CLKIN.
  - OCEKAVANE pod zatezi: SEQ diry rostou behem fpgaloop (drzi SPI); 503 na /api/log
    pri soubeznem datalog transferu; obcasna I2C chyba (v rade < 20).

!!! Co se ZAMERNE NEDELA (shodilo by desku -> nelze monitorovat, a uzivatel zakazal
    power-cyklus behem mereni):
      - i2cspeed s velkym N nad 100 kHz  (RESET desky, TODO #244)
      - stacktest yes                    (zamerne pretece stack -> IWDG reset)
      - qspitest / storetest / datalog erase  (destruktivni HW / smaze log)
      - zadne SWD cteni za behu          (halt zabije I2C4)

Pouziti (deska MUSI bezet, konzole UART volna - zadne PuTTY na COM10):
  python -I soak.py --minutes 30 --ip 10.0.0.107 --out <abs cesta logu>
  python -I soak.py --minutes 5 --no-web            # jen UART osy (bez site)
  python -I soak.py --selftest                       # jen overeni parseru, bez HW
"""
import argparse, os, re, socket, subprocess, sys, threading, time, urllib.request
from datetime import datetime

STM_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# ---- sdilene citace (chranene zamkem) ------------------------------------
L = threading.Lock()
STATS = {
    "uart_cmds": 0, "uart_err": 0,
    "http_ok": 0, "http_err": 0, "http_503": 0,
    "sse_lines": 0, "sse_reconn": 0,
    "scpi_ok": 0, "scpi_err": 0,
}
STOP = threading.Event()
LOGF = None

def bump(k, n=1):
    with L:
        STATS[k] += n

def iso():
    return datetime.now().strftime("%F %T")

def log(msg):
    line = "%s %s" % (iso(), msg)
    with L:
        print(line, flush=True)
        if LOGF:
            LOGF.write(line + "\n"); LOGF.flush()

# ---- UART: jedno vlakno vlastni port, ostatni posilaji pres zamek ---------
UART_LOCK = threading.Lock()

def uart(cmds, idle=900, mx=15000, port="COM10"):
    """Posle ';'-oddelene prikazy pres uartq.ps1 a vrati stdout. Serializovane."""
    with UART_LOCK:
        try:
            p = subprocess.run(
                ["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass",
                 "-File", "tools\\uartq.ps1", "-Port", port, "-Quiet",
                 "-Idle", str(idle), "-Max", str(mx), "-Cmds", cmds],
                cwd=STM_DIR, capture_output=True, text=True,
                timeout=mx / 1000.0 + 20)
            bump("uart_cmds")
            return p.stdout or ""
        except Exception as e:
            bump("uart_err")
            log("!! UART chyba (%s): %r" % (cmds, e))
            return ""

# ---- parser status -> poruchove podpisy -----------------------------------
def snap(txt):
    """Vytahne ze `status` vektor hodnot, ktere hlidame."""
    d = {}
    def gi(pat, default=None):
        m = re.search(pat, txt, re.I)
        return int(m.group(1)) if m else default
    def gs(pat, default=""):
        m = re.search(pat, txt, re.I)
        return m.group(1).strip() if m else default
    d["reset_cause"] = gs(r"Reset:\s*([^\n\r]+)")
    d["heap_min"]    = gi(r"heap[^\n]*?min[^\d]*(\d+)")
    d["crc"]         = gi(r"CRC(?:\s*err|\s*chyb)?[:\s]+(\d+)")
    # 2026-12-14: drive r"diry\s+(\d+)" chytal PRVNI vyskyt = 1PPS diry (radek GPSDO je ve `status` driv nez SEQ FPGA)
    d["seq_diry"]    = gi(r"SEQ FPGA:\s*diry\s+(\d+)")
    d["pps_diry"]    = gi(r"1PPS prijato[^\n]*?diry\s+(\d+)")
    d["dl_err"]      = gi(r"DATALOG[^\n]*?err:(\d+)")
    d["gps_drop"]    = gi(r"GPS UART: fronta zahozeno\s+(\d+)")   # od CM7 v0.45.53
    d["gpsdo_lock"]  = bool(re.search(r"GPSDO: LOCK", txt))
    d["i2c_err"]     = gi(r"0x48\s+err\s+(\d+)")
    d["i2c_rade"]    = gi(r"v rade\s+(\d+)")
    d["ltdc"]        = gi(r"podteceni[^\d]*(\d+)")
    d["crash"]       = bool(re.search(r"stall:|stack:|hal_err|crash", txt, re.I))
    d["cm4_absent"]  = bool(re.search(r"CM4:\s*(ABSENT|off)", txt, re.I))
    d["ipc_mismatch"]= bool(re.search(r"IPC NESOULAD|IPCv\d+!=", txt, re.I))
    d["ref_lost"]    = bool(re.search(r"NEZAMCENO|LOS_CLKIN|PLL UNLOCK", txt, re.I))
    return d

KEY_RE = re.compile(r"RUNNING|Reset:|heap|CPU|stack|stall|FPGA|SPI |CRC|SEQ|"
                    r"I2C4|LTDC|CM4|REFERENCE|GPSDO:|WATCHDOG", re.I)

def keylines(txt):
    """Klicove radky status pro zpetny rozbor (bez polohy)."""
    out = []
    for ln in txt.splitlines():
        ln = ln.strip()
        if ln and KEY_RE.search(ln) and not re.search(r"lat|lon|poloha", ln, re.I):
            out.append(ln[:200])
    return out

def judge(b0, prev, cur, heap_floor):
    """Nalezy. b0=fixni baseline (stav/flagy), prev=minuly cyklus (delty), heap_floor=dosud nejnizsi heap_min.
       VADA = skutecna vada (pocita se do verdiktu). POZOR/INFO = neutralni."""
    out = []
    # --- VADA: skutecne vady ---
    if cur.get("crash"):
        out.append(("VADA", "crash black-box: " + cur.get("reset_cause", "?")))
    if b0.get("reset_cause") and cur.get("reset_cause") and \
       cur["reset_cause"] != b0["reset_cause"]:
        out.append(("VADA", "reset za behu: %s -> %s"
                    % (b0["reset_cause"], cur["reset_cause"])))
    if cur.get("ipc_mismatch"):
        out.append(("VADA", "IPC nesoulad bank"))
    if cur.get("cm4_absent") and not b0.get("cm4_absent"):
        out.append(("VADA", "CM4 -> ABSENT/off"))
    if cur.get("ref_lost") and not b0.get("ref_lost"):
        out.append(("VADA", "ztrata reference (NEZAMCENO/LOS_CLKIN)"))
    # LTDC: pozvolny rust = load-efekt membenche (INFO); jen ABNORMALNI skok = VADA
    if prev.get("ltdc") is not None and cur.get("ltdc") is not None:
        dl = cur["ltdc"] - prev["ltdc"]
        if dl > 5000:
            out.append(("VADA", "LTDC podteceni skok +%d (celkem %d) - abnormalni" % (dl, cur["ltdc"])))
        elif dl > 0:
            out.append(("INFO", "LTDC podteceni +%d (celkem %d, load membenche)" % (dl, cur["ltdc"])))
    # --- POZOR: sledovat ---
    if cur.get("heap_min") is not None and heap_floor < 10 ** 9 and cur["heap_min"] < heap_floor - 1024:
        out.append(("POZOR", "heap_min nove minimum %d (bylo %d) = mozny unik/fragmentace"
                    % (cur["heap_min"], heap_floor)))
    if cur.get("i2c_rade") and cur["i2c_rade"] > 20:
        out.append(("POZOR", "I2C4 err v rade %d (>20 = mrtva sbernice)" % cur["i2c_rade"]))
    # --- INFO: delty proti minulemu cyklu ---
    def chg(k, label):
        if prev.get(k) is not None and cur.get(k) is not None and cur[k] != prev[k]:
            out.append(("INFO", "%s %s -> %s" % (label, prev[k], cur[k])))
    chg("crc", "FPGA CRC err")
    chg("seq_diry", "SEQ FPGA diry (fpgaloop)")
    chg("pps_diry", "1PPS diry")
    # ztraty dat (2026-12-14, #412/#413): drive je verdikt nevidel
    for k, label in (("dl_err", "DATALOG err (zahozeny zaznam)"), ("gps_drop", "GPS fronta zahozeno B")):
        if prev.get(k) is not None and cur.get(k) is not None and cur[k] > prev[k]:
            out.append(("VADA", "%s %s -> %s" % (label, prev[k], cur[k])))
    if b0.get("gpsdo_lock") and prev.get("gpsdo_lock") and not cur.get("gpsdo_lock"):
        out.append(("POZOR", "GPSDO opustilo LOCK"))
    chg("i2c_err", "I2C4 err total")
    return out

# ---- vlakna osy D (sit / CM4) ---------------------------------------------
def http_worker(ip):
    paths = ["/api/state", "/api/sats", "/api/stab",
             "/api/raw?from=0&n=50", "/api/log?n=48"]
    i = 0
    while not STOP.is_set():
        path = paths[i % len(paths)]; i += 1
        try:
            r = urllib.request.urlopen("http://%s%s" % (ip, path), timeout=8)
            r.read();
            if r.status == 503:
                bump("http_503")
            else:
                bump("http_ok")
        except urllib.error.HTTPError as e:
            if e.code == 503:
                bump("http_503")
            else:
                bump("http_err")
        except Exception:
            bump("http_err")
        time.sleep(0.02)

def sse_worker(ip):
    while not STOP.is_set():
        try:
            req = urllib.request.urlopen("http://%s/api/stream" % ip, timeout=30)
            bump("sse_reconn")
            while not STOP.is_set():
                line = req.readline()
                if not line:
                    break
                bump("sse_lines")
        except Exception:
            time.sleep(1.0)

def scpi_worker(ip):
    cmds = [b"*IDN?\n", b"MEAS:FREQ?\n", b"SYST:TEMP:ALL?\n", b"MEAS:VOLT:ALL?\n"]
    i = 0
    while not STOP.is_set():
        try:
            s = socket.create_connection((ip, 5025), timeout=5)
            s.settimeout(5)
            while not STOP.is_set():
                s.sendall(cmds[i % len(cmds)]); i += 1
                data = s.recv(512)
                if not data:
                    break
                bump("scpi_ok")
                time.sleep(0.05)
            s.close()
        except Exception:
            bump("scpi_err")
            time.sleep(0.5)

# ---- vlakno osy A/B/C (UART load) -----------------------------------------
# (prikaz, idle_ms, max_ms) - tezke prikazy maji velky -Max
UART_LOAD = [
    ("stats",      900, 10000),
    ("sensors",   1500,  8000),
    ("freq",       900,  5000),
    ("sdramlog",  1200,  8000),
    ("fpgaraw",   1200,  9000),
    ("fpga diag", 1200,  8000),
    ("gpsdo",     1200,  8000),
    ("selftest",  2000, 20000),
    ("membench",  2500, 60000),   # osa C - dlouhy, chybne bity + retence
    ("fpgaloop",  2000, 12000),   # osa B - drzi SPI mutex -> SEQ diry
]

# brutal: membench zady k sobe (SDRAM saturace) + UI thrash + fpgaloop (SPI) tesne za sebou
UART_BRUTAL = [
    ("membench",  2000, 60000),
    ("tap 1",      300,  3000),
    ("view 23",    300,  3000),
    ("fpgaloop",  1500, 12000),
    ("tap 3",      300,  3000),
    ("view 6",     300,  3000),
    ("freq",       300,  4000),   # 2026-12-14: druhy membench pryc (opotrebeni W25Q scratch, ~1100 erase/2 h)
    ("screen main",300,  4000),
    ("sdramlog",   800,  6000),
    ("view 0",     300,  3000),
    ("fpgaloop",  1500, 12000),
    ("clear",      300,  3000),
    ("stats",      700,  8000),
    ("selftest",  1500, 20000),
]

def uart_load_worker(load, gap):
    i = 0
    while not STOP.is_set():
        cmd, idle, mx = load[i % len(load)]; i += 1
        uart(cmd, idle, mx)
        time.sleep(gap)

def log_hammer_worker(ip):
    """Vyhrazene b(na /api/log) = datalog transfer -> 503 bourka + churn spojeni."""
    while not STOP.is_set():
        try:
            r = urllib.request.urlopen("http://%s/api/log?n=48" % ip, timeout=8)
            r.read(); bump("http_ok" if r.status != 503 else "http_503")
        except urllib.error.HTTPError as e:
            bump("http_503" if e.code == 503 else "http_err")
        except Exception:
            bump("http_err")
        # zadna pauza - co nejvic soubeznych transferu

# ---- selftest parseru (bez HW) --------------------------------------------
def selftest():
    good = "FW v1 uptime 100s\nReset: POR\nheap free 20000 min 12000\n" \
           "SPI 6.00MHZ LINK:OK SEQ:42 CRC:0\nSEQ FPGA: diry 0\n" \
           "I2C4: SCL=1 SDA=1 idle | TMP117 0x48 err 0 (v rade 0)\n" \
           "LTDC: podteceni 0/1000\nCM4: alive\n"
    bad = good.replace("Reset: POR", "Reset: IWDG stall:UiTask") \
              .replace("CRC:0", "CRC:7").replace("diry 0", "diry 3") \
              .replace("podteceni 0", "podteceni 5").replace("CM4: alive", "CM4: off")
    b = snap(good); c = snap(bad)
    assert b["reset_cause"] == "POR", b["reset_cause"]
    assert b["heap_min"] == 12000
    assert b["crc"] == 0 and c["crc"] == 7
    assert c["crash"] and not b["crash"]
    assert c["cm4_absent"] and not b["cm4_absent"]
    assert keylines(good), "keylines prazdne"
    g2 = good + "DATALOG W25Q ON 10/20 rec seq:10 err:0 skip:0\nGPS UART: fronta zahozeno 0 B | ORE 0 FE 0 NE 0\n"
    b2 = snap(g2); c2 = snap(g2.replace("err:0", "err:3").replace("zahozeno 0 B", "zahozeno 9 B"))
    assert b2["dl_err"] == 0 and c2["dl_err"] == 3 and c2["gps_drop"] == 9, (b2, c2)
    assert sum(1 for k, _ in judge(b2, b2, c2, b2["heap_min"]) if k == "VADA") == 2
    assert snap(good)["seq_diry"] == 0
    j = judge(b, b, c, b["heap_min"])
    kinds = [k for k, _ in j]
    assert "VADA" in kinds, j
    txt = " ".join(t for _, t in j)
    assert "crash" in txt and "LTDC" in txt, txt
    print("selftest OK (parser + judge):")
    for k, t in j:
        print("   [%s] %s" % (k, t))
    return 0

# ---- hlavni ---------------------------------------------------------------
def main():
    global LOGF
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--minutes", type=float, default=30.0)
    ap.add_argument("--ip", default="10.0.0.107")
    ap.add_argument("--port", default="COM10")
    ap.add_argument("--web-threads", type=int, default=4)
    ap.add_argument("--sse", type=int, default=1, help="pocet soubeznych SSE spojeni")
    ap.add_argument("--log-hammer", type=int, default=0, help="pocet vlaken buchajicich jen na /api/log")
    ap.add_argument("--brutal", action="store_true", help="max kontence: 12 HTTP + 4 SSE + 3 log-hammer + UI thrash, mon 20 s")
    ap.add_argument("--mon", type=int, default=30, help="odstup hlidace [s]")
    ap.add_argument("--no-web", action="store_true")
    ap.add_argument("--no-uart", action="store_true")
    ap.add_argument("--out", default="")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()

    if a.selftest:
        return selftest()

    if a.brutal:
        a.web_threads = max(a.web_threads, 12)
        a.sse = max(a.sse, 4)
        a.log_hammer = max(a.log_hammer, 3)
        a.mon = min(a.mon, 20)

    if a.out:
        LOGF = open(a.out, "a", encoding="utf-8")

    log("== SOAK start, %.0f min, ip=%s port=%s, web=%s uart=%s"
        % (a.minutes, a.ip, a.port, not a.no_web, not a.no_uart))

    # baseline
    base = {}
    prev = {}
    heap_floor = 10 ** 9
    if not a.no_uart:
        # 2026-12-14: prvni dotaz obcas vrati prazdno (baseline = None, falesne [POZOR] heap) -> opakovat
        for _ in range(4):
            s0 = uart("status", 3000, 10000)
            base = snap(s0)
            if base.get("heap_min") is not None:
                break
            time.sleep(2)
        prev = dict(base)
        if base.get("heap_min") is not None:
            heap_floor = base["heap_min"]
        log("baseline: " + repr({k: base[k] for k in
             ("reset_cause", "heap_min", "crc", "seq_diry", "pps_diry", "dl_err", "gps_drop", "i2c_err", "ltdc")}))

    threads = []
    if not a.no_web:
        for _ in range(a.web_threads):
            threads.append(threading.Thread(target=http_worker, args=(a.ip,), daemon=True))
        for _ in range(a.sse):
            threads.append(threading.Thread(target=sse_worker, args=(a.ip,), daemon=True))
        for _ in range(a.log_hammer):
            threads.append(threading.Thread(target=log_hammer_worker, args=(a.ip,), daemon=True))
        threads.append(threading.Thread(target=scpi_worker, args=(a.ip,), daemon=True))
    if not a.no_uart:
        load = UART_BRUTAL if a.brutal else UART_LOAD
        gap = 0.05 if a.brutal else 0.2
        threads.append(threading.Thread(target=uart_load_worker, args=(load, gap), daemon=True))
    log("konfigurace: web_threads=%d sse=%d log_hammer=%d brutal=%s mon=%ds"
        % (a.web_threads, a.sse, a.log_hammer, a.brutal, a.mon))
    for t in threads:
        t.start()

    t_end = time.time() + a.minutes * 60
    vady = 0
    last_raw = 0.0
    try:
        while time.time() < t_end and not STOP.is_set():
            time.sleep(a.mon)
            with L:
                tally = dict(STATS)
            log("tally: UART ok=%d err=%d | HTTP ok=%d err=%d 503=%d | SSE lines=%d reconn=%d | SCPI ok=%d err=%d"
                % (tally["uart_cmds"], tally["uart_err"], tally["http_ok"],
                   tally["http_err"], tally["http_503"], tally["sse_lines"],
                   tally["sse_reconn"], tally["scpi_ok"], tally["scpi_err"]))
            if not a.no_uart:
                raw = uart("status", 3000, 10000)
                cur = snap(raw)
                if time.time() - last_raw >= 300:   # syrove klicove radky 1x/5 min
                    for ln in keylines(raw):
                        log("   | " + ln)
                    last_raw = time.time()
                for lvl, txt in judge(base, prev, cur, heap_floor):
                    log("   [%s] %s" % (lvl, txt))
                    if lvl == "VADA":
                        vady += 1
                if cur.get("heap_min") is not None:
                    heap_floor = min(heap_floor, cur["heap_min"])
                prev = cur
    except KeyboardInterrupt:
        log("== preruseno uzivatelem")
    finally:
        STOP.set()
        time.sleep(1.5)

    with L:
        tally = dict(STATS)
    log("== SOAK konec. SOUHRN:")
    log("   UART prikazu: %d (chyb %d)" % (tally["uart_cmds"], tally["uart_err"]))
    log("   HTTP: ok=%d err=%d 503=%d | SSE radku=%d (reconn %d) | SCPI ok=%d err=%d"
        % (tally["http_ok"], tally["http_err"], tally["http_503"],
           tally["sse_lines"], tally["sse_reconn"], tally["scpi_ok"], tally["scpi_err"]))
    if not a.no_uart:
        fin = snap(uart("status", 3000, 10000))
        final_judge = judge(base, prev, fin, heap_floor)
        log("   zaverecny status proti baseline:")
        for lvl, txt in (final_judge or [("OK", "zadna zmena hlidanych hodnot")]):
            log("      [%s] %s" % (lvl, txt))
        vady += sum(1 for lvl, _ in final_judge if lvl == "VADA")
    log("== VERDIKT: %s (%d skutecnych vad)"
        % ("PASS" if vady == 0 else "FAIL", vady))
    if LOGF:
        LOGF.close()
    return 1 if vady else 0

if __name__ == "__main__":
    sys.exit(main())
