#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
stress21.py - nocni zatezovy test desky STM rev. 2.1 (vsechny komponenty a funkce naraz) do zadaneho casu.

Vychazi z tools/soak.py (rev. 2.0), rozsireno o veci desky rev. 2.1:
  - UART + planovac: jedno vlakno vlastni COM port (exkluzivni!) a v tesne smycce strida lehke dotazy s tezkymi
    blokujicimi prikazy: membench, selftest, fpgaloop/fpgaraw (SPI mutex), sdramlog/seglog/shist (SDRAM U2+U3),
    bgcheck, qspispeed (W25Q cteni), scanner/scan1/si5356/sensors (I2C4 + I2C1), usbc/usbc regs (FUSB302),
    fpga v3 test, tdc, view/tap (prekreslovani displeje), stats.
  - Periodicky tezke: `sd test` (zapis + cteni SD) 1x/10 min, `screenshot sd` 1x/30 min, `datalog verify`
    (cela W25Q) 1x/60 min, `sdram banks` 1x/2 h (od v1.5.1 uklada a vraci zive logy, STATUS #427) a
    `net tdr` 1x/3 h (linka spadne na ~3 s a vrati se; kontrola, ze se sit sama obnovi).
  - Pameti: U2 (32 MB, framebuffery + scratch + cache + GPSDO/RAW) a U3 (32 MB: 16 MB okenni zaznam + 16 MB kruh
    segmentu v3) se zatezuji zivymi logy + `membench`, `bgcheck`, `sdram banks` (po 30 min, 256 kB z kazde z 8 bank = jen ~0,8 %
    kapacity!), `seglog` (po 30 min, celkem musi rust). Hlidac: U2/U3 nesmi prestat byt hlaseny jako OK/osazeny.
  - Zalozni baterie CR2032 (VBAT): `sensors` 1x/10 min (vada pod 2,70 V, tj. vybita nebo chybi) + hlaska
    `BATERIE CHYBI` ze `status` (vada, objevi-li se behem testu). Posledni VBAT je v souhrnu.
  - Sit / CM4 (autonegociace, od v1.5.x 100 Mbit po vymene TR1, STATUS #426): HTTP vlakna na /api/*, SSE,
    buchani /api/log (datalog transfer), SCPI 5025, ping 1x/s. Nic se nevynucuje; pri chybach prijmu (CRC, chybne
    symboly, vypadky linky z okna SIT > DIAGNOSTIKA) hlasi vadu, ping brany z CM4 hlida `ETH DIAG`.
  - Hlidac 1x/--mon s: `status` -> poruchove podpisy (reset, crash, CM4, IPC, reference, datalog, I2C4, LTDC,
    SD, USB-C, MAC/PHY citace). Po resetu desky jen zkontroluje, ze se linka vratila (PHY se od v1.5.2 sam vraci do autonegociace).
  - Na konci: `status full`, `sd export` (CSV datalogu z W25Q na SD), `screenshot sd`, souhrn.

Logy (PC): <out>/stress.log (prubeh + nalezy), <out>/status_raw.log (status full 1x/10 min, bez polohy),
<out>/souhrn.txt. Na desce: datalog + errlog ve W25Q (bezi samy), SD: SDTEST, SHOTnnn.BMP, GPSDO.CSV.

ZAMERNE SE NEDELA (shodilo by desku nebo smazalo data): i2cspeed, stacktest, qspitest, storetest,
datalog erase, si5356 init, sd format, SWD cteni za behu (halt zabije I2C4), tap 0/1/2 (RUN/STOP, hradlo,
kanal by trvale zmenily nastaveni mereni).

Pouziti:  python -I tools/stress21.py --until 08:00 --ip 10.0.0.106 --port COM4 --out <adresar>
          python -I tools/stress21.py --selftest
"""
import argparse, os, re, socket, subprocess, sys, threading, time, urllib.request, urllib.error
from datetime import datetime, timedelta

STM_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
L = threading.Lock()
UART_LOCK = threading.Lock()
STOP = threading.Event()
STATS = {k: 0 for k in ("uart_cmds", "uart_err", "uart_empty", "http_ok", "http_err", "http_503", "sse_lines",
                        "sse_reconn", "scpi_ok", "scpi_err", "ping_ok", "ping_lost", "sdtest", "sdtest_bad",
                        "shot", "dlverify", "dlverify_bad", "sdtest_bad2", "banks", "banks_bad", "tdr", "tdr_bad", "vbat", "vbat_bad", "seglog", "seglog_bad", "sfull", "sfull_bad", "fbd", "fbd_bad")}
SEG = {"n": 0, "first": None, "last": None, "gaps0": None, "gaps": None}   # `seglog`: celkem zapsanych segmentu do U3, mezery
VBAT_LAST = [None]   # posledni VBAT [mV] ze `sensors` (jen informativne do souhrnu)
OUT = {"log": None, "raw": None}
LAST_TDR = [0.0]   # cas posledniho `net tdr` (linka pri nem zamerne na ~3 s spadne)
PORT = ["COM4"]
POS_RE = re.compile(r"lat|lon|poloha|lokator|locator|alt\b", re.I)


def bump(k, n=1):
    with L:
        STATS[k] += n


def iso():
    return datetime.now().strftime("%F %T")


def log(msg):
    line = "%s %s" % (iso(), msg)
    with L:
        print(line, flush=True)
        if OUT["log"]:
            OUT["log"].write(line + "\n"); OUT["log"].flush()


def raw(title, txt):
    with L:
        if OUT["raw"]:
            OUT["raw"].write("===== %s %s\n" % (iso(), title))
            for ln in txt.splitlines():
                if not POS_RE.search(ln):
                    OUT["raw"].write(ln.rstrip() + "\n")
            OUT["raw"].flush()


def uart(cmds, idle=900, mx=15000):
    with UART_LOCK:
        try:
            p = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                                os.path.join("tools", "uartq.ps1"), "-Port", PORT[0], "-Quiet",
                                "-Idle", str(idle), "-Max", str(mx), "-Cmds", cmds],
                               cwd=STM_DIR, capture_output=True, text=True, encoding="utf-8", errors="replace",
                               timeout=mx / 1000.0 + 30)
            bump("uart_cmds")
            out = p.stdout or ""
            if not out.strip():
                bump("uart_empty")
            return out
        except Exception as e:
            bump("uart_err")
            log("!! UART chyba (%s): %r" % (cmds, e))
            return ""


# ---- parser status ---------------------------------------------------------
def snap(txt):
    d = {}
    def gi(pat):
        m = re.search(pat, txt, re.I)
        return int(m.group(1)) if m else None
    def gs(pat):
        m = re.search(pat, txt, re.I)
        return m.group(1).strip() if m else ""
    d["uptime"] = gi(r"uptime\s+(\d+)s")
    d["reset_cause"] = gs(r"Reset:\s*([^\n\r]+)")
    d["heap_min"] = gi(r"min-ever\s+(\d+)")
    d["crc"] = gi(r"FPGA: link \w+, CRC err\s+(\d+)")
    d["seq_diry"] = gi(r"SEQ FPGA:\s*diry\s+(\d+)")
    d["pps_diry"] = gi(r"1PPS prijato[^\n]*?diry\s+(\d+)")
    d["dl_err"] = gi(r"DATALOG[^\n]*?err:(\d+)")
    d["gps_drop"] = gi(r"GPS UART: fronta zahozeno\s+(\d+)")
    d["gpsdo_lock"] = bool(re.search(r"GPSDO: LOCK", txt))
    d["i2c_err"] = gi(r"0x48\s+err\s+(\d+)")
    d["i2c_rade"] = gi(r"0x48\s+err\s+\d+\s+\(v rade\s+(\d+)")
    d["ltdc"] = gi(r"LTDC: podteceni FIFO\s+(\d+)")
    d["crash"] = bool(re.search(r"stall:|stack:|hal_err", txt))
    d["cm4_bad"] = bool(re.search(r"CM4:\s*(ABSENT|SILENT|off)", txt))
    d["ipc_mismatch"] = bool(re.search(r"IPC NESOULAD|IPCv\d+!=", txt))
    d["ref_lost"] = bool(re.search(r"NEZAMCENO|LOS_CLKIN|PLL UNLOCK", txt))
    d["net_ip"] = gs(r"NET: [^\n]*?IP (\d+\.\d+\.\d+\.\d+)")
    d["net_10"] = bool(re.search(r"NET: UP 10 Mbit", txt))
    d["mac_good"] = gi(r"MAC RX: dobrych unicast\s+(\d+)")
    d["mac_crc"] = gi(r"MAC RX: [^\n]*?chyb CRC\s+(\d+)")
    d["phy_sym"] = gi(r"PHY: chybnych symbolu\s+(\d+)")
    d["usbc"] = gs(r"USB-C: (\w+)")
    d["mac_fifo"] = gi(r"ETH MAC: fifo\s+(\d+)")
    d["mac_oth"] = gi(r"ETH MAC: fifo[^\n]*?ostatni\s+(\d+)")

    d["vbat_missing"] = bool(re.search(r"VBAT: BATERIE CHYBI", txt))
    d["net_up"] = bool(re.search(r"NET: UP", txt))
    d["net_100"] = bool(re.search(r"NET: UP 100 Mbit", txt))
    d["eth_drops"] = gi(r"ETH DIAG: vypadku linky\s+(\d+)")
    d["eth_sym"] = gi(r"ETH DIAG:[^\n]*?chybnych symbolu celkem\s+(\d+)")
    d["ping_ok"] = gi(r"ETH DIAG:[^\n]*?ping brany\s+(\d+)/")
    d["ping_sent"] = gi(r"ETH DIAG:[^\n]*?ping brany\s+\d+/(\d+)")
    d["u3_forced"] = gi(r"U3 zapisy mimo DMA2D: odlozeno \d+, vynuceno pri plne fronte\s+(\d+)")
    d["stack_min"] = min([int(x) for x in re.findall(r"stack \w+\s+free\s+(\d+) B", txt)] or [99999])
    d["gpio_fix"] = gi(r"GPIO HLIDAC:\s*(\d+)")
    d["dma2d_err"] = gi(r"DMA2D: chyb\s+(\d+)")
    d["fpga_clk_out"] = gi(r"FPGA HODINY 100M: \w+, vypadku\s+(\d+)")
    d["ltdc_flips"] = gi(r"LTDC: podteceni FIFO\s+\d+\s*/\s*(\d+)")
    d["fpga_epoch"] = gi(r"chybnych epoch\s+(\d+)")
    d["u2_ok"] = bool(re.search(r"SDRAM: U2 32 MB @C0000000 OK", txt))
    d["u3_present"] = bool(re.search(r"U3 \(SDNE1\) osazen", txt))
    d["seg_count"] = gi(r"segmenty\s+(\d+)/")
    return d


def judge(b0, prev, cur, heap_floor):
    out = []
    if not cur.get("uptime"):
        return [("POZOR", "status bez odpovedi / neuplny")]
    if prev.get("uptime") and cur["uptime"] + 5 < prev["uptime"]:
        out.append(("VADA", "RESET DESKY: uptime %s -> %s, pricina: %s" % (prev["uptime"], cur["uptime"], cur["reset_cause"])))
    if cur["crash"]:
        out.append(("VADA", "crash black-box: " + cur["reset_cause"]))
    if cur["ipc_mismatch"]:
        out.append(("VADA", "IPC nesoulad bank"))
    if cur["cm4_bad"] and not b0.get("cm4_bad"):
        out.append(("VADA", "CM4 neodpovida"))
    if cur["ref_lost"] and not b0.get("ref_lost"):
        out.append(("VADA", "ztrata reference (LOS_CLKIN/PLL)"))
    if cur["stack_min"] < 256:
        out.append(("VADA", "volny stack nektereho tasku %d B < 256" % cur["stack_min"]))
    for k, label in (("dl_err", "DATALOG err"), ("gps_drop", "GPS fronta zahozeno"), ("dma2d_err", "DMA2D chyby"),
                     ("gpio_fix", "GPIO hlidac opravil pin")):
        if prev.get(k) is not None and cur.get(k) is not None and cur[k] > prev[k]:
            out.append(("VADA", "%s %s -> %s" % (label, prev[k], cur[k])))
    if prev.get("ltdc") is not None and cur.get("ltdc") is not None:
        dl = cur["ltdc"] - prev["ltdc"]
        if dl > 5000:
            out.append(("VADA", "LTDC podteceni skok +%d" % dl))
        elif dl > 0:
            out.append(("INFO", "LTDC podteceni +%d (celkem %d)" % (dl, cur["ltdc"])))
    if cur.get("heap_min") is not None and heap_floor < 10 ** 9 and cur["heap_min"] < heap_floor - 1024:
        out.append(("POZOR", "heap min-ever klesl %d -> %d" % (heap_floor, cur["heap_min"])))
    if cur.get("i2c_rade") and cur["i2c_rade"] > 20:
        out.append(("POZOR", "I2C4 chyb v rade %d (mrtva sbernice?)" % cur["i2c_rade"]))
    if b0.get("gpsdo_lock") and prev.get("gpsdo_lock") and not cur["gpsdo_lock"]:
        out.append(("POZOR", "GPSDO opustilo LOCK"))
    if prev.get("usbc") and cur["usbc"] != prev["usbc"]:
        out.append(("POZOR", "USB-C stav %s -> %s" % (prev["usbc"], cur["usbc"])))
    if prev.get("net_ip") and cur["net_ip"] != prev["net_ip"]:
        out.append(("POZOR", "IP %s -> %s" % (prev["net_ip"], cur["net_ip"] or "zadna")))
    if prev.get("fpga_clk_out") is not None and cur.get("fpga_clk_out") is not None and cur["fpga_clk_out"] > prev["fpga_clk_out"]:
        out.append(("POZOR", "vypadek hodin FPGA %s -> %s" % (prev["fpga_clk_out"], cur["fpga_clk_out"])))
    if cur.get("vbat_missing") and not b0.get("vbat_missing") and not prev.get("vbat_missing"):
        out.append(("VADA", "zalozni baterie CHYBI (VBAT pod 1500 mV)"))
    if prev.get("net_up") and not cur.get("net_up"):
        out.append(("VADA", "linka DOWN (kabel/switch/PHY)"))
    if cur.get("net_up") and not cur.get("net_ip"):
        out.append(("POZOR", "linka UP, ale bez IP"))
    if prev.get("net_100") and cur.get("net_up") and not cur.get("net_100"):
        out.append(("VADA", "linka spadla z 100 Mbit na nizsi rychlost"))
    if prev.get("mac_fifo") is not None and cur.get("mac_fifo") is not None and cur["mac_fifo"] > prev["mac_fifo"]:
        out.append(("POZOR", "MAC RX FIFO preteklo +%d (DMA nestihl odebirat = firmware pomaly)" % (cur["mac_fifo"] - prev["mac_fifo"])))
    if prev.get("mac_oth") is not None and cur.get("mac_oth") is not None and cur["mac_oth"] > prev["mac_oth"]:
        out.append(("POZOR", "MAC jine chyby (runt/jabber/delka/wdog/rxerr/TX podteceni) +%d" % (cur["mac_oth"] - prev["mac_oth"])))
    for k, label in (("eth_drops", "vypadku linky (ETH DIAG)"), ("u3_forced", "U3 vynucene zapisy (fronta mala)")):
        if prev.get(k) is not None and cur.get(k) is not None and cur[k] > prev[k]:
            out.append(("VADA", "%s %s -> %s" % (label, prev[k], cur[k])))
    if prev.get("eth_sym") is not None and cur.get("eth_sym") is not None and cur["eth_sym"] > prev["eth_sym"] + 20:
        out.append(("VADA", "chybne symboly PHY +%d za interval" % (cur["eth_sym"] - prev["eth_sym"])))
    if prev.get("mac_crc") is not None and cur.get("mac_crc") is not None and cur["mac_crc"] > prev["mac_crc"] + 5:
        out.append(("VADA", "MAC RX CRC +%d za interval" % (cur["mac_crc"] - prev["mac_crc"])))
    if prev.get("ping_sent") is not None and cur.get("ping_sent") is not None:
        ds = cur["ping_sent"] - prev["ping_sent"]; dok = (cur.get("ping_ok") or 0) - (prev.get("ping_ok") or 0)
        if ds >= 2 and dok < ds - 1:
            out.append(("POZOR", "ping brany z CM4: %d z %d odpovedi" % (dok, ds)))
    if b0.get("u2_ok") and not cur.get("u2_ok"):
        out.append(("VADA", "SDRAM U2 uz neni OK (test pri startu prosel)"))
    if b0.get("u3_present") and not cur.get("u3_present"):
        out.append(("VADA", "SDRAM U3 uz neni hlasen jako osazeny (detekce pri startu prosla)"))
    if prev.get("fpga_epoch") is not None and cur.get("fpga_epoch") is not None and cur["fpga_epoch"] > prev["fpga_epoch"]:
        out.append(("POZOR", "FPGA chybne epochy koherence 100/10 MHz %s -> %s" % (prev["fpga_epoch"], cur["fpga_epoch"])))
    for k, label in (("crc", "FPGA CRC err"), ("seq_diry", "SEQ diry (fpgaloop)"), ("pps_diry", "1PPS diry"),
                     ("i2c_err", "I2C4 err"), ("mac_crc", "MAC RX CRC"), ("phy_sym", "PHY symboly")):
        if prev.get(k) is not None and cur.get(k) is not None and cur[k] != prev[k]:
            out.append(("INFO", "%s %s -> %s" % (label, prev[k], cur[k])))
    return out


# ---- sit ------------------------------------------------------------------
def http_worker(ip):
    paths = ["/api/state", "/api/sats", "/api/stab", "/api/raw?from=0&n=50", "/api/sys", "/api/errlog?n=10", "/"]
    i = 0
    while not STOP.is_set():
        path = paths[i % len(paths)]; i += 1
        try:
            r = urllib.request.urlopen("http://%s%s" % (ip, path), timeout=8)
            r.read(); bump("http_503" if r.status == 503 else "http_ok")
        except urllib.error.HTTPError as e:
            bump("http_503" if e.code == 503 else "http_err")
        except Exception:
            bump("http_err"); time.sleep(0.5)
        time.sleep(0.03)


def log_hammer(ip):
    while not STOP.is_set():
        try:
            r = urllib.request.urlopen("http://%s/api/log?n=48" % ip, timeout=8)
            r.read(); bump("http_503" if r.status == 503 else "http_ok")
        except urllib.error.HTTPError as e:
            bump("http_503" if e.code == 503 else "http_err")
        except Exception:
            bump("http_err"); time.sleep(0.5)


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
    cmds = [b"*IDN?\n", b"MEAS:FREQ?\n", b"SYST:TEMP:ALL?\n", b"MEAS:VOLT:ALL?\n", b"SYST:ERR?\n", b"SENS:FREQ:GATE?\n"]
    i = 0
    while not STOP.is_set():
        try:
            s = socket.create_connection((ip, 5025), timeout=5); s.settimeout(5)
            while not STOP.is_set():
                s.sendall(cmds[i % len(cmds)]); i += 1
                if not s.recv(512):
                    break
                bump("scpi_ok"); time.sleep(0.05)
            s.close()
        except Exception:
            bump("scpi_err"); time.sleep(0.5)


def ping_worker(ip):
    while not STOP.is_set():
        try:
            r = subprocess.run(["ping", "-n", "1", "-w", "1000", ip], capture_output=True, text=True, timeout=5)
            bump("ping_ok" if ("TTL=" in r.stdout or "ttl=" in r.stdout) else "ping_lost")
        except Exception:
            bump("ping_lost")
        time.sleep(1.0)


# ---- UART zatez ------------------------------------------------------------
UART_CYCLE = [
    ("membench", 2500, 60000), ("tap 3", 300, 3000), ("view 23", 300, 3000), ("fpgaloop", 1500, 12000),
    ("tap 3", 300, 3000), ("view 6", 300, 3000), ("usbc", 800, 5000), ("usbc regs", 800, 5000),
    ("sensors", 1200, 8000), ("scanner", 1500, 15000), ("scan1", 1500, 15000), ("si5356", 800, 5000),
    ("view 45", 300, 3000), ("qspispeed", 1500, 15000), ("screen main", 300, 4000), ("sdramlog", 800, 6000),
    ("seglog", 800, 6000), ("shist", 800, 6000), ("rawbuf", 800, 6000), ("fpgaraw", 1200, 9000),
    ("view 47", 300, 3000), ("bgcheck", 1500, 10000), ("fpga v3 test", 1500, 10000), ("tdc", 1200, 8000),
    ("fpga diag", 1200, 8000), ("gpsdo", 1200, 8000), ("view 3", 300, 3000), ("stats", 900, 10000),
    ("selftest", 2000, 20000), ("sd diag", 1500, 10000), ("net", 1200, 8000), ("view 0", 300, 3000),
    ("fpgaloop", 1500, 12000), ("freq", 500, 4000), ("clear", 300, 3000), ("screen main", 300, 4000),
]
PERIODIC = [  # (prikaz, perioda s, idle, max, klic statistiky, regex vady)
    ("sd test", 300, 3000, 60000, "sdtest", r"CHYB|chyba|FAIL|selhal"),
    ("screenshot sd", 900, 3000, 60000, "shot", None),
    ("datalog verify", 3600, 6000, 60000, "dlverify", r"vadne CRC [1-9]|selhalo [1-9]"),
    # od v1.5.1 uklada a vraci obsah zivych logu a zapisy do U3 pozastavi (STATUS #427); kolize = "vynucene zapsalo"
    ("sdram banks", 1800, 6000, 90000, "banks", r"chyb [1-9]|vynucene zapsalo"),
    # od v1.5.6: plny test volnych 12 MB U2 (4 vzory); FAIL nebo jakakoli chyba slov = vada
    ("sdram full", 1200, 8000, 90000, "sfull", r"FAIL|chyb [1-9]"),
    # rozklad podteceni LTDC po fazich (kresleni | cekani | flip | COPY-FORWARD), kumulativne; nic se nevyhodnocuje, jen se loguje
    ("fbdiff", 1800, 1500, 8000, "fbd", None),
    # kruh segmentu v3 v U3 (D1000000, 16 MB): musi nepretrzite rust (celkem) a mezery se jen hlasi
    ("seglog", 1800, 1500, 10000, "seglog", r"nedostupne"),
    # linka na ~3 s spadne; po testu musi byt UP a s IP (kontroluje i hlidac `status`)
    ("net tdr", 10800, 6000, 20000, "tdr", r"selhal|nedobehl|neodpovedela|chyba MDIO"),
    # prvni cislo radku VBAT = posledni mereni [mV]; vada pod 2700 mV (vybita/chybi). Meri se jen 1x/600 s.
    ("sensors", 600, 1500, 10000, "vbat", r"(?m)^VBAT\s+(?:\d{1,3}|1\d{3}|2[0-6]\d\d)\.\d"),
]


def uart_worker(gap):
    i = 0
    last = {p[0]: time.time() - p[1] + 120 for p in PERIODIC}   # prvni periodicke za ~2 min
    while not STOP.is_set():
        now = time.time()
        for cmd, per, idle, mx, key, bad in PERIODIC:
            if now - last[cmd] >= per and not STOP.is_set():
                last[cmd] = now
                if cmd == "net tdr":
                    LAST_TDR[0] = time.time()
                out = uart(cmd, idle, mx)
                if cmd == "net tdr":
                    LAST_TDR[0] = time.time()
                bump(key)
                raw(cmd, out)
                if cmd == "sensors":
                    m = re.search(r"(?m)^VBAT\s+(\d+(?:\.\d+)?)", out)
                    if m:
                        VBAT_LAST[0] = float(m.group(1))
                if cmd == "seglog":
                    m = re.search(r"celkem\s+(\d+),\s*mezer\s+(\d+)", out)
                    if m:
                        tot, gp = int(m.group(1)), int(m.group(2))
                        with L:
                            SEG["n"] += 1; SEG["last"] = tot; SEG["gaps"] = gp
                            if SEG["first"] is None:
                                SEG["first"] = tot; SEG["gaps0"] = gp
                short = " | ".join(l.strip() for l in out.splitlines() if l.strip() and cmd not in l)[:300]
                if bad and re.search(bad, out):
                    bump(key + "_bad") if key + "_bad" in STATS else None
                    log("[VADA] %s: %s" % (cmd, short))
                else:
                    log("[INFO] %s: %s" % (cmd, short))
        cmd, idle, mx = UART_CYCLE[i % len(UART_CYCLE)]; i += 1
        uart(cmd, idle, mx)
        time.sleep(gap)


# ---- selftest parseru --------------------------------------------------------
def selftest():
    s = ("RUNNING gpsdo-ui v1.5.3 HW 2.1  uptime 97s\nReset: power-on\nHeap: free 19312 B, min-ever 19312 B   CPU 23%\n"
         "CM4: alive (IPC heartbeat), stall x0\n  NET: UP 10 Mbit full, IP 10.0.0.106\n"
         "  MAC RX: dobrych unicast 20371, chyb CRC 381, zarovnani 269\n  PHY: chybnych symbolu 44768 | BMCR 0x0100\n"
         "  stack default free 1704 B\n  stack I2C4    free 948 B\nLTDC: podteceni FIFO 21 / 1355 flipu\n"
         "DMA2D: chyb 0, timeout 0\nSEQ FPGA: diry 0 (zmeskano 0 mereni)\nUSB-C: ZARIZENI (protistrana)\n"
         "GPS UART: fronta zahozeno 0 B\nGPIO HLIDAC: 0 oprav\nI2C4: SCL=1 SDA=1 idle | TMP117 0x48 err 0 (v rade 0)\n"
         "FPGA: link OK, CRC err 0\n  FPGA HODINY 100M: OK, vypadku 0\nGPSDO: 1PPS prijato 59, odmitnuto 0, diry 0\n"
         "DATALOG W25Q ON 743/696960 rec seq:743 err:0 skip:0\n"
         "  ETH DIAG: vypadku linky 0 (posledni pred -1 s), chybnych symbolu celkem 3, ping brany 40/41 rtt 1 ms, kabel CBLN 4\n"
         "  U3 zapisy mimo DMA2D: odlozeno 957, vynuceno pri plne fronte 0\n"
         "  ETH MAC: fifo 0, ostatni 0 (runt 0 jabber 0 delka 0 wdog 0 rxerr 0 txunder 0), pauzy 0\n"
         "SDRAM: U2 32 MB @C0000000 OK | U3 (SDNE1) osazen, 32 MB @D0000000 | segmenty 13614/524288, GPSDO 1 s 127/262144, RAW 0\n")
    assert not snap(s)["vbat_missing"]
    assert snap(s + "VBAT: BATERIE CHYBI (809 mV < 1500 mV) -> x\n")["vbat_missing"]
    vb = PERIODIC[-1][5]
    assert re.search(vb, "VBAT          809.00/739.00/820.00/789.29 mV  OK") and re.search(vb, "VBAT  2650.0/1/2/3 mV")
    assert not re.search(vb, "VBAT          3294.00/739.00/3294.00/1017.00 mV") and not re.search(vb, "VBAT 2700.0/1/2/3")
    assert not re.search(vb, "VREF          2518.00/2512.00 mV")
    b = snap(s)
    exp = {"uptime": 97, "heap_min": 19312, "net_ip": "10.0.0.106", "net_10": True, "mac_good": 20371, "mac_crc": 381,
           "phy_sym": 44768, "stack_min": 948, "ltdc": 21, "dma2d_err": 0, "seq_diry": 0, "usbc": "ZARIZENI",
           "gps_drop": 0, "gpio_fix": 0, "i2c_err": 0, "i2c_rade": 0, "crc": 0, "fpga_clk_out": 0, "pps_diry": 0, "dl_err": 0,
           "ltdc_flips": 1355, "u2_ok": True, "u3_present": True, "seg_count": 13614, "mac_fifo": 0, "mac_oth": 0, "net_up": True, "net_100": False, "eth_drops": 0, "eth_sym": 3, "ping_ok": 40, "ping_sent": 41, "u3_forced": 0}
    for k, v in exp.items():
        assert b[k] == v, (k, b[k], v)
    assert verdict(b, b, {k: 0 for k in STATS}, 0, 0) == []
    z = {k: 0 for k in STATS}; z["http_ok"] = 90; z["http_err"] = 20
    assert len(verdict(b, b, z, 1, 1)) == 3, verdict(b, b, z, 1, 1)
    e = snap(s.replace("U3 (SDNE1) osazen", "U3 (SDNE1) neosazen"))
    assert [m for k, m in judge(b, b, e, b["heap_min"]) if k == "VADA"], "ztrata U3 se nepozna"
    c = snap(s.replace("uptime 97s", "uptime 12s").replace("err:0", "err:2").replace("IP 10.0.0.106", "IP 0.0.0.0"))
    j = judge(b, b, c, b["heap_min"])
    kinds = [k for k, _ in j]
    assert kinds.count("VADA") == 2, j
    d = snap(s.replace("vypadku linky 0", "vypadku linky 1").replace("symbolu celkem 3", "symbolu celkem 90")
              .replace("vynuceno pri plne fronte 0", "vynuceno pri plne fronte 2"))
    jd = [m for k, m in judge(b, b, d, b["heap_min"]) if k == "VADA"]
    assert len(jd) == 3, jd
    assert not [k for k, _ in judge(b, b, b, b["heap_min"]) if k != "INFO"]
    print("selftest OK"); [print("  ", x) for x in j]
    return 0


def verdict(base, end, ta, vady, resets):
    """Prisne limity na konci testu; vraci seznam poruseni (prazdny = PASS)."""
    f = []
    if vady:
        f.append("VADY %d" % vady)
    if resets:
        f.append("resety desky %d" % resets)
    def rate(bad, good, lim, label, minn=100):
        tot = bad + good
        if tot >= minn and bad * 1.0 / tot > lim:
            f.append("%s %.1f %% (%d z %d) > %.1f %%" % (label, 100.0 * bad / tot, bad, tot, 100 * lim))
    rate(ta["http_err"], ta["http_ok"] + ta["http_503"], 0.05, "HTTP chyby")
    rate(ta["scpi_err"], ta["scpi_ok"], 0.01, "SCPI chyby")
    rate(ta["ping_lost"], ta["ping_ok"], 0.01, "ping ztraty", 30)
    rate(ta["uart_empty"] + ta["uart_err"], ta["uart_cmds"], 0.01, "UART prazdne/chyby", 50)
    for k, label in (("sfull_bad", "sdram full"), ("sdtest_bad", "SD test"), ("sdtest_bad2", "SD test2"), ("dlverify_bad", "datalog verify"),
                     ("banks_bad", "sdram banks"), ("tdr_bad", "net tdr"), ("vbat_bad", "VBAT")):
        if ta.get(k):
            f.append("%s: %d x vada" % (label, ta[k]))
    if base.get("ltdc_flips") is not None and end.get("ltdc_flips") is not None and end.get("ltdc") is not None:
        fl = end["ltdc_flips"] - base["ltdc_flips"]; dl = end["ltdc"] - (base.get("ltdc") or 0)
        if fl >= 500 and dl * 1000.0 / fl > 10:
            f.append("LTDC podteceni %.1f na 1000 flipu > 10" % (dl * 1000.0 / fl))
    for k, label in (("mac_fifo", "MAC RX FIFO"), ("mac_oth", "MAC jine chyby"), ("eth_drops", "vypadky linky")):
        # kazdy `net tdr` zamerne shodi linku: u vypadku se odecita jejich pocet (jinak by verdikt padal na vlastnim testu)
        ev = (end[k] - ta.get("tdr", 0)) if (k == "eth_drops" and end.get(k) is not None) else end.get(k)
        if ev is not None and base.get(k) is not None and ev > base[k]:
            f.append("%s %s -> %s" % (label, base[k], ev))
    if end.get("mac_crc") is not None and base.get("mac_crc") is not None and end["mac_crc"] > base["mac_crc"] + 10:
        f.append("MAC CRC +%d" % (end["mac_crc"] - base["mac_crc"]))
    if end.get("stack_min") is not None and end["stack_min"] < 256:
        f.append("volny stack %d B" % end["stack_min"])
    if end.get("heap_min") is not None and base.get("heap_min") and end["heap_min"] < base["heap_min"] - 2048:
        f.append("heap min-ever %d -> %d" % (base["heap_min"], end["heap_min"]))
    if SEG["n"] >= 2 and SEG["last"] <= SEG["first"]:
        f.append("kruh segmentu v U3 neroste (celkem %d -> %d)" % (SEG["first"], SEG["last"]))
    return f


def until_ts(hhmm):
    h, m = [int(x) for x in hhmm.split(":")]
    t = datetime.now().replace(hour=h, minute=m, second=0, microsecond=0)
    if t <= datetime.now():
        t += timedelta(days=1)
    return t


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--until", default="08:00")
    ap.add_argument("--ip", default="10.0.0.106")
    ap.add_argument("--port", default="COM4")
    ap.add_argument("--out", default="")
    ap.add_argument("--mon", type=int, default=30)
    ap.add_argument("--web-threads", type=int, default=4, help="HTTPD_MAX_CONN = 5 slotu a zadne spojeni se nesmi souborne zahltit: 4 vlakna + 1 slot rezerva (SSE prohlizece), STATUS #437")
    ap.add_argument("--sse-threads", type=int, default=2)
    ap.add_argument("--log-threads", type=int, default=1)
    ap.add_argument("--no-heavy", action="store_true", help="bez zateze SDRAM z CPU (membench, bgcheck, sdram full/banks, screenshot sd): meri jen bezny provoz")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if a.no_heavy:
        heavy = ("membench", "bgcheck", "sdram full", "sdram banks", "screenshot sd")
        UART_CYCLE[:] = [c for c in UART_CYCLE if c[0] not in heavy]
        PERIODIC[:] = [p for p in PERIODIC if p[0] not in heavy]
    PORT[0] = a.port
    os.makedirs(a.out, exist_ok=True)
    OUT["log"] = open(os.path.join(a.out, "stress.log"), "a", encoding="utf-8")
    OUT["raw"] = open(os.path.join(a.out, "status_raw.log"), "a", encoding="utf-8")
    with open(os.path.join(a.out, "pid.txt"), "w") as f:
        f.write(str(os.getpid()))
    t_end = until_ts(a.until)
    log("== STRESS21 start, konec %s, ip=%s port=%s, pid %d" % (t_end.strftime("%F %H:%M"), a.ip, a.port, os.getpid()))

    s0 = ""
    for _ in range(5):
        s0 = uart("status full", 3000, 15000)
        if snap(s0).get("uptime"):
            break
        time.sleep(3)
    raw("status full (start)", s0)
    base = snap(s0)
    if not base.get("net_up") or not base.get("net_ip") or base.get("net_ip") == "0.0.0.0":
        log("POZOR: na startu neni linka s IP (net_up=%s ip=%s), test pobezi a hlasi vadu linky" % (base.get("net_up"), base.get("net_ip")))
    log("sit: %s" % ("100 Mbit" if base.get("net_100") else "10 Mbit / jina rychlost (zkontroluj kabel a switch)"))
    log("baseline: " + repr({k: base.get(k) for k in ("uptime", "reset_cause", "heap_min", "ltdc", "dl_err", "net_ip",
                                                        "mac_good", "mac_crc", "phy_sym", "usbc", "stack_min", "net_100", "eth_drops", "eth_sym", "mac_fifo", "mac_oth")}))
    prev = dict(base); heap_floor = base.get("heap_min") or 10 ** 9
    th = [threading.Thread(target=http_worker, args=(a.ip,), daemon=True) for _ in range(a.web_threads)]
    th += [threading.Thread(target=sse_worker, args=(a.ip,), daemon=True) for _ in range(a.sse_threads)]
    th += [threading.Thread(target=log_hammer, args=(a.ip,), daemon=True) for _ in range(a.log_threads)]
    th += [threading.Thread(target=scpi_worker, args=(a.ip,), daemon=True) for _ in range(2)]
    th += [threading.Thread(target=ping_worker, args=(a.ip,), daemon=True)]
    th += [threading.Thread(target=uart_worker, args=(0.1,), daemon=True)]
    for t in th:
        t.start()
    vady = 0; resets = 0; last_raw = time.time()
    try:
        while datetime.now() < t_end:
            time.sleep(a.mon)
            with L:
                ta = dict(STATS)
            log("tally: UART %d (prazdnych %d, chyb %d) | HTTP ok %d err %d 503 %d | SSE %d/%d | SCPI ok %d err %d | "
                "ping ok %d ztrat %d | SD test %d, shot %d, dlverify %d"
                % (ta["uart_cmds"], ta["uart_empty"], ta["uart_err"], ta["http_ok"], ta["http_err"], ta["http_503"],
                   ta["sse_lines"], ta["sse_reconn"], ta["scpi_ok"], ta["scpi_err"], ta["ping_ok"], ta["ping_lost"],
                   ta["sdtest"], ta["shot"], ta["dlverify"]))
            full = time.time() - last_raw >= 600
            txt = uart("status full" if full else "status", 3000, 15000)
            if full:
                raw("status full", txt); last_raw = time.time()
            cur = snap(txt)
            with L:
                ntdr = STATS["tdr"]
            if cur.get("eth_drops") is not None:        # kazdy `net tdr` zamerne shodi linku: nepocitat jako vypadek
                cur["eth_drops"] = max(0, cur["eth_drops"] - ntdr)
            tdr_recent = (time.time() - LAST_TDR[0]) < 25
            for kind, msg in judge(base, prev, cur, heap_floor):
                if tdr_recent and msg.startswith(("linka DOWN", "linka UP, ale bez IP", "linka spadla")):
                    continue                              # probihajici / prave dokonceny TDR
                log("[%s] %s" % (kind, msg))
                if kind == "VADA":
                    vady += 1
                    if msg.startswith("RESET"):
                        resets += 1
                        raw("status full po resetu", uart("status full", 3000, 15000))
                        log("po resetu: PHY se vraci do autonegociace sam (v1.5.2), kontrola v dalsim cyklu")
            if cur.get("uptime"):
                if cur.get("heap_min") is not None:
                    heap_floor = min(heap_floor, cur["heap_min"])
                prev = cur
    except KeyboardInterrupt:
        log("preruseno uzivatelem")
    STOP.set()
    time.sleep(3)
    log("== zaver: status full, sd export, screenshot sd")
    fin = uart("status full", 3000, 15000); raw("status full (konec)", fin)
    out = uart("sd export", 3000, 120000); raw("sd export", out)
    log("sd export: " + " | ".join(l.strip() for l in out.splitlines() if l.strip())[:300])
    raw("screenshot sd (konec)", uart("screenshot sd", 3000, 60000))
    end = snap(fin)
    with L:
        ta = dict(STATS)
    lines = ["STRESS21 souhrn %s" % iso(), "konec planovan %s" % t_end.strftime("%F %H:%M"),
             "VADY: %d (z toho resetu desky %d)" % (vady, resets),
             "start: %r" % {k: base.get(k) for k in ("uptime", "heap_min", "ltdc", "mac_good", "mac_crc", "phy_sym")},
             "konec: %r" % {k: end.get(k) for k in ("uptime", "reset_cause", "heap_min", "ltdc", "mac_good", "mac_crc",
                                                     "phy_sym", "dl_err", "seq_diry", "pps_diry", "i2c_err", "usbc", "stack_min", "net_100", "eth_drops",
                                                     "eth_sym", "ping_ok", "ping_sent", "u3_forced", "mac_fifo", "mac_oth")},
             "tally: %r" % ta]
    with open(os.path.join(a.out, "souhrn.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    lines.append("VBAT posledni: %s mV" % (VBAT_LAST[0] if VBAT_LAST[0] is not None else "nezmereno"))
    with open(os.path.join(a.out, "souhrn.txt"), "a", encoding="utf-8") as f:
        f.write(lines[-1] + "\n")
    fails = verdict(base, end, ta, vady, resets)
    lines.append("VERDIKT: " + ("FAIL - " + "; ".join(fails) if fails else "PASS (vsechny prisne limity splneny)"))
    with open(os.path.join(a.out, "souhrn.txt"), "a", encoding="utf-8") as f:
        f.write(lines[-1] + "\n")
    for ln in lines:
        log(ln)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
