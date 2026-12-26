"""Mutacni zkouska testu t_kronika.c a t_denik.c: kazda umela chyba musi test shodit.
CC="<prekladac>" python tests/host/mut_kronika.py <vystupni adresar>"""
import concurrent.futures as cf, os, shlex, shutil, subprocess, sys
ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
OUT = os.path.abspath(sys.argv[1]); CC = shlex.split(os.environ.get('CC', 'cc'))
FILES = ['CM7/Core/Inc/kronika.h', 'CM7/Core/Inc/denik.h', 'CM7/Core/Inc/zaloha.h', 'CM7/Core/Src/w25q_store.c',
         'CM7/Core/Inc/w25q_store.h', 'CM7/Core/Inc/w25q.h', 'tests/host/t_kronika.c', 'tests/host/t_denik.c']
K, D, Z, R = FILES[0], FILES[1], FILES[2], FILES[3]
M = [('t_kronika', *m) for m in [
    (R, 'if (st != SLOT_BLANK) {      ', 'if (0) {      '), (R, 'for (int k = 0; k < 3 && st == SLOT_BAD; k++)', 'for (int k = 0; k < 1 && st == SLOT_BAD; k++)'),
    (R, 'if (r->count > r->cap - per) r->count = r->cap - per;', ''), (R, 'if (n > r->cap - slot) n = r->cap - slot;', ''),
    (R, 'r->count = (used - 1u) * per + k;', 'r->count = used * per;'), (R, 'if (st == SLOT_OK && get32(b) > r->seq) r->seq = get32(b);', 'r->seq = best;'),
    (R, 'if (!w25q_ring_ok(r, b)) continue;', ''), (R, 'r->bad++; r->count++;', 'r->bad++;'),
    (K, 'b[10] = (uint8_t)(d >> 16);', ''), (K, 'if (!(v >= 0.0)) return max;', 'if (!(v >= 0.0)) return 0u;'),
    (K, '(a->w[KRON_M_DACL] > 0.0) ? kron_mean(a, KRON_M_DACL) : kron_mean(a, KRON_M_DACA)', 'kron_mean(a, KRON_M_DACA)'),
    (K, 'else if (far) kron_acc_reset(a);', ''), (K, 'if (a->cover_s >= KRON_MIN_COVER_S)', 'if (1)'), (K, 'gap > 3600 || ', ''),
    (K, 'gap < -(int32_t)p->dt_s', '0'), (K, 'if (p->t_unix == 0u) return 0;', ''), (K, 'if (brk) { s->t_por = beg; s->seg++;', 'if (brk) { s->t_por = beg; s->seg = 1u;'),
    (K, '- s->t_por < KRON_FIT_SETTLE_S) return 0;', '- s->t_por < 0u) return 0;'), (K, '| KRON_F_HOLD | KRON_F_REFERR))) return 0;', '| KRON_F_REFERR))) return 0;'),
    (K, 'KRON_F_HOLD | KRON_F_REFERR)', 'KRON_F_HOLD)'), (K, '#define KRON_FIT_CLIP      3.5', '#define KRON_FIT_CLIP      1e9'), (K, 'if (brk) { s->t_por = beg;', 'if (r->flags & KRON_F_POR) s->t_por = beg; if (brk) {'), (K, 'c[s.seg - 1u] = em;', ''),
    (K, 'r->lock_pct >= 90u', '1'), (K, '(1.0 - r1) / (1.0 + r1)', '1.0'), (K, '- Szy * Sxz) / det', ') / det'),
    (K, 'if (t_unix > t_end || t_end - t_unix >= win_s) return -1;', '')]]
M += [('t_denik', *m) for m in [
    (D, '(v < 0.0 && q > 0.0) ? "-" : ""', '(v < 0.0) ? "-" : ""'), (D, '"%s%lu%06lu"', '"%s%lu%lu"'), (D, '".%0*lu"', '".%*lu"'),
    (D, '|| !denik_same(have, v, w->have_cand, w->cand)', ''), (D, '{ w->wait = 0u; return 0; }', 'return 0;'), (D, '>= DENIK_SETTLE_S', '>= 0u'),
    (D, 'yoe + era * 400u + (m <= 2u ? 1u : 0u)', 'yoe + era * 400u'), (D, 'w->have_rec = w->have_cand;', 'w->have_rec = 1u;'),
    (D, 'dn_p(b + 40, &r->n, 4);', ''), (Z, 'c != zal_crc(0u, b, 60u)', '0'), (Z, 'if (memcmp(have_uid, my_uid, 12) != 0) return 0;', ''), (Z, 'have_len <= 2u * hist + 16384u', '1'), (Z, 'h->ver == ZAL_VER && ', ''), (Z, '    c = ~c;\n', '')]]

def one(i):
    t, f, a, b = M[i] if i >= 0 else (('t_kronika', 't_denik')[i + 2], None, '', '')
    d = os.path.join(OUT, f'm{i}'); shutil.rmtree(d, ignore_errors=True)
    for x in FILES:
        os.makedirs(os.path.dirname(os.path.join(d, x)), exist_ok=True)
        s = open(os.path.join(ROOT, x), encoding='utf-8').read()
        if x == f:
            if s.count(a) < 1: return i, 'KOTVA', a
            s = s.replace(a, b, 1)
        open(os.path.join(d, x), 'w', encoding='utf-8', newline='\n').write(s)
    e = os.path.join(d, 't.exe')
    r = subprocess.run(CC + ['-std=c11', '-O2', '-w', '-ICM7/Core/Inc', f'tests/host/{t}.c', '-lm', '-o', e], cwd=d, capture_output=True, text=True)
    if r.returncode: return i, 'PREKLAD', r.stderr[:300]
    try: ok = subprocess.run([e], capture_output=True, timeout=60).returncode == 0
    except subprocess.TimeoutExpired: ok = False
    return i, 'prosel' if ok else 'spadl', a

with cf.ThreadPoolExecutor(4) as ex: res = list(ex.map(one, range(-2, len(M))))
bad = [r for r in res if r[1] != ('prosel' if r[0] < 0 else 'spadl')]
for r in bad: print('NEZACHYCENO' if r[1] == 'prosel' else r[1], r[0], r[2])
print(f'{len(M)} mutaci, {len(bad)} problemu' if bad else f'vsechny mutace zachyceny ({len(M)})'); sys.exit(bool(bad))
