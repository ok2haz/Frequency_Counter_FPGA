"""Host fuzz sitovych parseru CM4 (audit 2026-11-21, F-0316..F-0323). NEMENI repo ani desku; vse generuje do TEMP/fcf_fuzz.

  python tests/host/fuzz/run_fuzz.py http [N] [seed] [mut]    parser HTTP (httpd_parse_request, b64_decode, qparam, path_is)
  python tests/host/fuzz/run_fuzz.py scpi [N] [seed] [ctrl]   SCPI (scpi.c + meas_math.c ve variante CORE_CM4 = ta sitova)

Predpoklady: Windows (guard.h pouziva VirtualAlloc: ochranna stranka ZA bufferem; zig cc nema ASan), prekladac `zig cc` s UBSan:
  python -m venv V && V/Scripts/pip install ziglang   a   set FCF_ZIG=V/Scripts/python.exe -m ziglang cc   (nebo ziglang v aktualnim pythonu)
Parser se NEKOPIRUJE rucne: `http` ho vyjme primo z httpd_min.c (retezec zacatek/konec), `scpi` prelozi primo scpi.c.
NEGATIVNI KONTROLY (musi spadnout, jinak nic nedokazuji): `http ... mut` (odstrani orezani cesty), `scpi ... ctrl` (lze o velikosti vystupu).
Zname UB v scpi.c (F-0323): pocitaji se jako nalez a pro dalsi beh se nahrazuji saturujicim pretypovanim (chovani ARM) v KOPII.
"""
import os, re, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
R = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
OUT = os.path.join(tempfile.gettempdir(), "fcf_fuzz")
os.makedirs(OUT, exist_ok=True)
ZIG = os.environ.get("FCF_ZIG", "").split() or [sys.executable, "-m", "ziglang", "cc"]


def build(sources, extra, exe):
    cmd = ZIG + ["-std=gnu11", "-O1", "-g", "-I" + HERE, "-I" + OUT, "-fno-sanitize-recover=all"] + extra + sources + ["-o", exe]
    cc = subprocess.run(cmd, capture_output=True, text=True, cwd=OUT)
    print("kompilace rc=%d" % cc.returncode)
    if cc.returncode:
        print(cc.stderr[:3000]); sys.exit(1)


def run(exe, args):
    r = subprocess.run([exe] + args, capture_output=True, text=True, cwd=OUT)
    print("beh rc=%d" % r.returncode)
    print(r.stdout.strip()[-1200:]); print(r.stderr.strip()[-2500:])
    return r.returncode


def do_http(n, seed, mut):
    txt = open(os.path.join(R, "CM4", "LWIP", "App", "httpd_min.c"), encoding="utf-8").read()
    cut = lambda a, b: txt[txt.index(a):txt.index(b, txt.index(a))]
    seg1 = cut("static int ci_eq_n(", "/* ── Diagnostika POSLEDNIHO pokusu")
    seg2 = cut("/* Precte cele cislo z query stringu", "/* ── SPA: HTML+CSS+JS pohromade")
    if mut:
        pat = "if (plen >= sizeof out->path) plen = sizeof(out->path) - 1u;"
        assert pat in seg1
        seg1 = seg1.replace(pat, ""); print("MUTACE: odstraneno orezani cesty (musi spadnout)")
    open(os.path.join(OUT, "http_extract.inc"), "w", encoding="utf-8").write(seg1 + "\n" + seg2)
    exe = os.path.join(OUT, "fuzz_http.exe")
    build([os.path.join(HERE, "fuzz_http.c")], ["-Wall", "-fsanitize=undefined"], exe)
    return run(exe, [n, seed])


def do_scpi(n, seed, ctrl):
    src = open(os.path.join(R, "CM7", "Core", "Src", "scpi.c"), encoding="utf-8").read()
    lits = set(re.findall(r'"([A-Za-z*:\[\]?]{2,40})"', src))
    heads = sorted(l for l in lits if re.search(r"[A-Z]", l) and (":" in l or l.startswith("*") or l.isalpha()))
    heads += ["*IDN?", "*RST", "*CLS", "*ESE", "*ESR?", "*SRE", "*STB?", "*OPC", "*OPC?", "*TST?", "*WAI", "SYSTem:ERRor?", "SYST:ERR:ALL?",
              "STAT:PRES", "MEAS:FREQ?", "READ?", "FETC?", "INIT", "ABOR", "CALC:AVER:CLE", "CALC:MATH:M", "CALC:MATH:B", "SENS:FREQ:GATE",
              "SENS:FREQ:CHAN", "SENS:FREQ:DUAL", "INPut1:LEVel", "INP2:HYST", "SYST:DATE", "SYST:TIME", "MMEM:DATA?", "DISP:BRIG", "DIAG:SIM?"]
    heads = sorted(set(heads))
    with open(os.path.join(OUT, "scpi_dict.inc"), "w", encoding="utf-8") as f:
        f.write("static const char *const DICT[] = {\n" + "".join('    "%s",\n' % h.replace('"', '') for h in heads)
                + "};\n#define DICT_N (sizeof DICT / sizeof DICT[0])\n")
    print("slovnik: %d hlavicek" % len(heads))
    # F-0323: pretypovani double z PARAMETRU prikazu na uint8/16/32 (UB mimo rozsah; na Cortex-M saturuje). Kopie s saturaci.
    body = src
    for old, new in (("(uint32_t)scpi_num(arg, &ok)", "sat_u32(scpi_num(arg, &ok))"),
                     ("c->ese = (uint8_t)v;", "c->ese = (uint8_t)sat_u32(v);"), ("c->sre = (uint8_t)v;", "c->sre = (uint8_t)sat_u32(v);"),
                     ("c->oper_ena = (uint16_t)v;", "c->oper_ena = (uint16_t)sat_u32(v);"),
                     ("c->ques_ena = (uint16_t)v;", "c->ques_ena = (uint16_t)sat_u32(v);")):
        print("UB misto %-22s: %d x" % (old[:22], body.count(old)))
        body = body.replace(old, new)
    helper = ("#include <stdint.h>\nstatic uint32_t sat_u32(double d){ return d >= 4294967295.0 ? 4294967295u : "
              "(d > 0.0 ? (uint32_t)d : 0u); }\n")
    os.makedirs(os.path.join(OUT, "Src"), exist_ok=True)
    shutil.copytree(os.path.join(R, "CM7", "Core", "Inc"), os.path.join(OUT, "Inc"), dirs_exist_ok=True)   # scpi.c vkladuje "../Inc/..."
    open(os.path.join(OUT, "Src", "scpi_fz.c"), "w", encoding="utf-8").write(helper + body)
    exe = os.path.join(OUT, "fuzz_scpi.exe")
    build([os.path.join(HERE, "fuzz_scpi.c"), os.path.join(OUT, "Src", "scpi_fz.c"), os.path.join(R, "CM7", "Core", "Src", "meas_math.c")],
          ["-DCORE_CM4", "-I" + os.path.join(R, "CM7", "Core", "Inc"), "-fsanitize=undefined,float-cast-overflow,float-divide-by-zero"], exe)
    return run(exe, [n, seed] + (["ctrl"] if ctrl else []))


if __name__ == "__main__":
    what = sys.argv[1] if len(sys.argv) > 1 else ""
    n = sys.argv[2] if len(sys.argv) > 2 else "300000"
    seed = sys.argv[3] if len(sys.argv) > 3 else "1"
    flag = len(sys.argv) > 4
    if what == "http": sys.exit(do_http(n, seed, flag))
    if what == "scpi": sys.exit(do_scpi(n, seed, flag))
    print(__doc__); sys.exit(2)
