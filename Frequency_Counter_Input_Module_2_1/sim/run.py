# Simulace vstupniho modulu v9 (LTspice, davkove). Vystup: vysledky.json + vypis.
import os, re, json, struct, subprocess
import numpy as np

D = os.path.dirname(os.path.abspath(__file__))
LT = os.path.join(os.environ['LOCALAPPDATA'], 'Programs', 'ADI', 'LTspice', 'LTspice.exe')
RES = {}

def run(name, body):
    p = os.path.join(D, name + '.net')
    open(p, 'w', encoding='ascii').write('* ' + name + '\n' + body + '\n.end\n')
    subprocess.run([LT, '-b', p], cwd=D, timeout=300)
    log = open(os.path.join(D, name + '.log'), 'rb').read()
    try:
        txt = log.decode('utf-16-le')
    except Exception:
        txt = log.decode('latin-1')
    if '\x00' in txt or 'Files loaded' not in txt:
        txt = log.replace(b'\x00', b'').decode('latin-1')
    return txt

def meas(txt):
    out = {}
    for m in re.finditer(r'^(\w+):.*?=\s*\(?([-+0-9.eE]+)(?:dB,([-+0-9.eE]+).)?\)?(?:\s+(?:AT|at)\s+([-+0-9.eE]+))?', txt, re.M):
        name = m.group(1).lower()
        if m.group(2) is None:
            continue
        v = float(m.group(2))
        at = m.group(4)
        out[name] = {'v': v, 'at': float(at) if at else None}
    return out

def raw(name):
    b = open(os.path.join(D, name + '.raw'), 'rb').read()
    key = 'Binary:\n'.encode('utf-16-le')
    i = b.index(key)
    hdr = b[:i].decode('utf-16-le')
    data = b[i + len(key):]
    nv = int(re.search(r'No\. Variables:\s*(\d+)', hdr).group(1))
    npnt = int(re.search(r'No\. Points:\s*(\d+)', hdr).group(1))
    names = re.findall(r'^\s*\d+\s+(\S+)\s+\S+\s*$', hdr.split('Variables:' + chr(10))[-1], re.M)
    if len(data) >= npnt * nv * 8:
        arr = np.frombuffer(data[:npnt * nv * 8], dtype='<f8').reshape(npnt, nv).copy()
    else:
        rec = np.dtype([('t', '<f8')] + [('v%d' % k, '<f4') for k in range(nv - 1)])
        a = np.frombuffer(data[:npnt * rec.itemsize], dtype=rec)
        arr = np.column_stack([a['t']] + [a['v%d' % k].astype(float) for k in range(nv - 1)])
    arr[:, 0] = np.abs(arr[:, 0])
    return {n.lower(): arr[:, k] for k, n in enumerate(names)}

# ---------- S1: vstup 1 MOhm, delic /10, vyrovnani trimrem ----------
# Parazity [O]: Cn uzel za rele (BNC, 4 kontakty, spoje) 6 pF; Cb vstup BUF802 + klamp + spoj 5 pF.
s1 = '''V1 in 0 AC 1
R106 in n2 900k
C106 in n2 {Ct}
R107 n2 0 111k
C107 n2 0 33p
Ra n2 0 1Meg
Cb n2 0 5p
.param Ct=4.4p
.step param Ct list 3.2p 4.44p 7.2p
.ac dec 40 1 1G
.meas AC g1k FIND mag(V(n2)) AT=1k
.meas AC g10m FIND mag(V(n2)) AT=10Meg
.meas AC g350m FIND mag(V(n2)) AT=350Meg
'''
t = run('s1_delic', s1)
RES['s1'] = t

# ---------- S2: 50 ohm a 1 MOhm, x1, prizpusobeni a rovinatost do 350 MHz ----------
for mode, term in (('50', 'Rt n0 0 50'), ('1M', '* bez zakonceni')):
    for L in ('0.1n', '5n'):
        s2 = '''V1 src 0 AC 2
Rs src bnc 50
Cbnc bnc 0 1.5p
Lk bnc n0 {L}
%s
Cn n0 0 6p
Cb n0 0 5p
Ra n0 0 1Meg
.param L=%s
.ac dec 100 1Meg 1G
.meas AC g10 FIND mag(V(n0)) AT=10Meg
.meas AC g200 FIND mag(V(n0)) AT=200Meg
.meas AC g350 FIND mag(V(n0)) AT=350Meg
.meas AC rl200 FIND mag(V(bnc)-1) AT=200Meg
.meas AC rl350 FIND mag(V(bnc)-1) AT=350Meg
''' % (term, L)
        t = run('s2_%s_%s' % (mode, L.replace('.', 'p')), s2)
        RES['s2_%s_%s' % (mode, L)] = meas(t)

# ---------- S3: filtr 97 kHz a AC vazba ----------
s3 = '''V1 a 0 AC 1
R108 a b 49.9
C108 b 0 33n
V2 s 0 AC 1
C101 s n 1u
Rl n 0 1Meg
V3 s3 0 AC 2
Rs3 s3 x 50
C101b x n3 1u
Rt n3 0 50
.ac dec 100 0.01 100Meg
.meas AC f_filtr WHEN mag(V(b))=0.70711 FALL=1
.meas AC f_ac1M WHEN mag(V(n))=0.70711 RISE=1
.meas AC f_ac50 WHEN mag(V(n3))=0.70711 RISE=1
'''
RES['s3'] = meas(run('s3_filtry', s3))

# ---------- S4: vystup LMK00804B -> koax -> deska FPGA (120 ohm k GND, ~5 pF) ----------
def s4(tag, f, vdd, ro, rs, rload, cab_ns, tr=0.3e-9):
    T = 1.0 / f
    th = T / 2 - tr
    body = '''Vd a 0 PULSE(0 %g 0 %g %g %g %g)
Ro a b %g
Rs b c %g
T1 c 0 d 0 Z0=50 Td=%gn
Rl d 0 %s
Cf d 0 5p
.options plotwinsize=0 numdgt=15
.tran 0 %g 0 2p
''' % (vdd, tr, tr, th, T, ro, rs, cab_ns, rload, 40 * T)
    run('s4_' + tag, body)
    w = raw('s4_' + tag)
    tt, v = w['time'], w['v(d)']
    sel = tt > 20 * T
    tt, v = tt[sel], v[sel]
    vih = 2.0 if vdd > 3 else 1.7
    vil = 0.8 if vdd > 3 else 0.7
    mid = (vih + vil) / 2
    # krizeni stredni urovne: pocet na periodu (2 = bez zakmitu pres prah)
    s = np.sign(v - mid)
    ncross = int(np.sum(s[1:] != s[:-1]))
    periods = (tt[-1] - tt[0]) / T
    # minimum v H a maximum v L mimo hrany: vezmeme 70 % kazde pulperiody za prechodem
    up = np.where((s[1:] > 0) & (s[:-1] < 0))[0]
    dn = np.where((s[1:] < 0) & (s[:-1] > 0))[0]
    hmin, lmax = 9, -9
    for u in up:
        tu = tt[u]
        m = (tt > tu + 0.15 * T) & (tt < tu + 0.45 * T)
        if m.any():
            hmin = min(hmin, v[m].min())
    for d_ in dn:
        td = tt[d_]
        m = (tt > td + 0.15 * T) & (tt < td + 0.45 * T)
        if m.any():
            lmax = max(lmax, v[m].max())
    # strida
    duty = None
    if len(up) > 2 and len(dn) > 2:
        tu, tdn = tt[up], tt[dn]
        k = tdn[tdn > tu[0]][0] - tu[0]
        duty = k / T
    RES['s4_' + tag] = dict(f=f, vdd=vdd, ro=ro, rs=rs, rload=rload, cab_ns=cab_ns,
                            vmax=float(v.max()), vmin=float(v.min()), hmin=float(hmin), lmax=float(lmax),
                            cross_per_period=ncross / periods, duty=duty, vih=vih, vil=vil)

for f in (100e6, 350e6):
    for ro in (7, 28):
        for rs in (10, 43.2):
            s4('%dM_ro%d_rs%s' % (f / 1e6, ro, str(rs).replace('.', 'p')), f, 3.135, ro, rs, '120', 1.5)
s4('350M_ro28_rs10_kab5n', 350e6, 3.135, 28, 10, '120', 5.0)
s4('350M_ro7_rs43_bezR19', 350e6, 3.135, 7, 43.2, '100Meg', 1.5)
s4('350M_ro28_rs10_vddo25', 350e6, 2.375, 28, 10, '120', 1.5)
s4('350M_ro7_rs10_vddo25', 350e6, 2.375, 7, 10, '120', 1.5)

# ---------- S5: K_CAL ze Si5356 CLK_4 na vstupy A a B (50 ohm) ----------
s5 = '''Vg g 0 PULSE(0 3.3 0 0.4n 0.4n {T/2-0.4n} {T})
Rg g g1 20
R70 g1 j6 33
C51 j6 0 3.3p
T1 j6 0 j105 0 Z0=50 Td=1.5n
C150 j105 p1 10n
R153 p1 0 150
R154 p1 p2 37.4
R155 p2 0 150
R150 p2 st 16.5
R151 st ca 16.5
R152 st cb 16.5
* vstupy A a B v rezimu 50 ohm: K106 -> uzel se zakoncenim 50 ohm a kapacitou
Lka ca na 5n
Rta na 0 50
Cna na 0 11p
Lkb cb nb 5n
Rtb nb 0 50
Cnb nb 0 11p
.param T={1/11.603104Meg}
.options plotwinsize=0 numdgt=15
.tran 0 {40*T} {20*T} 20p
.meas TRAN apk_a PP V(na)
.meas TRAN apk_b PP V(nb)
.meas TRAN ta WHEN V(na)=0 RISE=5
.meas TRAN tb WHEN V(nb)=0 RISE=5
'''
RES['s5'] = meas(run('s5_kcal', s5))
s5b = s5.replace('11.603104Meg', '100Meg')
RES['s5_100M'] = meas(run('s5_kcal100', s5b))

# ---------- S6: vstup C, prizpusobeni a odbocka k detektoru ----------
s6 = '''V1 src 0 AC 2
Rs src j 50
Lj j n 1n
R301 n 0 59
Cd n 0 0.5p
Ccmp n 0 1.5p
Ctr n 0 0.8p
R331 n t 267
R332 t 0 49.9
Cdet t 0 1p
.ac dec 100 1Meg 3G
.meas AC rl100 FIND mag(V(j)-1) AT=100Meg
.meas AC rl1g FIND mag(V(j)-1) AT=1G
.meas AC rl15g FIND mag(V(j)-1) AT=1.5G
.meas AC rl2g FIND mag(V(j)-1) AT=2G
.meas AC tap100 FIND mag(V(t)/V(n)) AT=100Meg
.meas AC tap15g FIND mag(V(t)/V(n)) AT=1.5G
'''
RES['s6'] = meas(run('s6_vstupC', s6))

# ---------- S7: prah, rozdilovy zesilovac (idealni OZ, odpory 0,1 %) ----------
s7 = '''Va a 0 {VA}
Vd dref 0 1.024
R110 a p 20k
R111 p 0 10k
R112 dref m 20k
R113 m o 10k
E1 o 0 p m 1e7
.param VA=0
.step param VA list 0 0.512 1.024 1.536 2.024 2.0475
.op
.meas OP vth FIND V(o)
'''
RES['s7'] = run('s7_prah', s7)

json.dump({k: v for k, v in RES.items() if not isinstance(v, str)}, open(os.path.join(D, 'vysledky.json'), 'w'), indent=1, default=str)
for k, v in RES.items():
    if isinstance(v, str):
        print('==', k)
        print('\n'.join(l for l in v.splitlines() if re.match(r'^\s*(\d|Measurement|step|g1k|g10m|g350m|vth)', l))[:3000])
    else:
        print('==', k, v)
