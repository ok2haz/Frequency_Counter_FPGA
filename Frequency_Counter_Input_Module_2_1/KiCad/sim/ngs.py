"""Minimalni obal ngspice.dll z KiCadu 10: run(netlist_text) -> dict vektoru posledniho planu (complex/float)."""
import ctypes as C, os, math

KB = r'C:\Program Files\KiCad\10.0\bin'
os.add_dll_directory(KB)
_dll = C.CDLL(os.path.join(KB, 'ngspice.dll'))
_out = []
SEND_CHAR = C.CFUNCTYPE(C.c_int, C.c_char_p, C.c_int, C.c_void_p)
SEND_STAT = C.CFUNCTYPE(C.c_int, C.c_char_p, C.c_int, C.c_void_p)
CTRL_EXIT = C.CFUNCTYPE(C.c_int, C.c_int, C.c_bool, C.c_bool, C.c_int, C.c_void_p)
SEND_DATA = C.c_void_p
_cb = (SEND_CHAR(lambda s, i, p: _out.append(s.decode(errors='replace')) or 0),
       SEND_STAT(lambda s, i, p: 0),
       CTRL_EXIT(lambda st, unl, q, i, p: 0))
_dll.ngSpice_Init(_cb[0], _cb[1], _cb[2], None, None, None, None)


class VI(C.Structure):
    _fields_ = [('v_name', C.c_char_p), ('v_type', C.c_int), ('v_flags', C.c_short),
                ('v_realdata', C.POINTER(C.c_double)), ('v_compdata', C.POINTER(C.c_double)), ('v_length', C.c_int)]


_dll.ngGet_Vec_Info.restype = C.POINTER(VI)
_dll.ngSpice_CurPlot.restype = C.c_char_p
_dll.ngSpice_AllVecs.restype = C.POINTER(C.c_char_p)


def cmd(s):
    _dll.ngSpice_Command(s.encode())


def run(net, analysis):
    """net = text bez .end a bez analyzy; analysis = napr. '.ac dec 50 1 1e9'"""
    _out.clear()
    lines = ['* sim'] + [l for l in net.strip().split('\n')] + [analysis, '.end']
    arr = (C.c_char_p * (len(lines) + 1))(*[l.encode() for l in lines], None)
    cmd('destroy all')
    _dll.ngSpice_Circ(arr)
    cmd('run')
    plot = _dll.ngSpice_CurPlot().decode()
    names = []
    p = _dll.ngSpice_AllVecs(plot.encode())
    i = 0
    while p[i]:
        names.append(p[i].decode()); i += 1
    res = {}
    for n in names:
        vi = _dll.ngGet_Vec_Info(('%s.%s' % (plot, n)).encode()).contents
        L = vi.v_length
        if vi.v_realdata:
            res[n.lower()] = [vi.v_realdata[k] for k in range(L)]
        else:
            res[n.lower()] = [complex(vi.v_compdata[2 * k], vi.v_compdata[2 * k + 1]) for k in range(L)]
    errs = [o for o in _out if 'rror' in o]
    if errs:
        print('NGSPICE:', '\n'.join(errs[:10]))
    return res


def db(x):
    return 20 * math.log10(abs(x)) if abs(x) > 0 else -400
