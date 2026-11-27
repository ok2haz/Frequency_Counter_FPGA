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

