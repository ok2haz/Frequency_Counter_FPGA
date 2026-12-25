# -*- coding: utf-8 -*-
"""Sestavi SPA pro CM4: web/index.html -> gzip -> CM4/LWIP/App/spa_data.h.

    python tools/spa/build_spa.py [--check]

--check nic nezapisuje, jen overi, ze spa_data.h odpovida web/index.html
(pouziva ho check.py, aby nikdo nezapomnel po editaci HTML spustit sestaveni).

Gzip je deterministicky (mtime = 0, nejvyssi komprese), takze stejny vstup da
bajt po bajtu stejny vystup a ETag (prvnich 16 hex znaku SHA-256 puvodniho
HTML) se meni prave tehdy, kdyz se zmenil obsah stranky.
"""
import gzip
import hashlib
import io
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
SRC = os.path.join(ROOT, 'web', 'index.html')
DST = os.path.join(ROOT, 'CM4', 'LWIP', 'App', 'spa_data.h')


def render():
    raw = open(SRC, 'rb').read()
    gz = gzip.compress(raw, compresslevel=9, mtime=0)
    etag = hashlib.sha256(raw).hexdigest()[:16]
    rows = []
    for i in range(0, len(gz), 16):
        rows.append('    ' + ', '.join('0x%02X' % b for b in gz[i:i + 16]) + ',')
    out = [
        '/* GENEROVANO nastrojem tools/spa/build_spa.py z web/index.html -- NEEDITOVAT RUCNE.',
        ' * Po editaci web/index.html spust `python tools/spa/build_spa.py` (nebo `check.py --build`). */',
        '#ifndef SPA_DATA_H',
        '#define SPA_DATA_H',
        '',
        '#define SPA_RAW_LEN  %du   /* delka puvodniho HTML [B] */' % len(raw),
        '#define SPA_GZ_LEN   %du   /* delka gzip toku [B] */' % len(gz),
        '#define SPA_ETAG_STR "\\"%s\\""' % etag,
        '',
        'static const unsigned char SPA_GZ[SPA_GZ_LEN] = {',
    ] + rows + ['};', '', '#endif', '']
    return '\n'.join(out), len(raw), len(gz)


def main():
    text, n_raw, n_gz = render()
    if '--check' in sys.argv:
        cur = io.open(DST, encoding='utf-8', newline='').read() if os.path.exists(DST) else ''
        if cur.replace('\r\n', '\n') != text:
            print('!! spa_data.h NEODPOVIDA web/index.html -- spust build_spa.py')
            return 1
        print('spa_data.h odpovida web/index.html (%d B -> gzip %d B)' % (n_raw, n_gz))
        return 0
    io.open(DST, 'w', encoding='utf-8', newline='\n').write(text)
    print('zapsano %s: %d B -> gzip %d B (%.1f %%)' % (DST, n_raw, n_gz, 100.0 * n_gz / n_raw))
    return 0


if __name__ == '__main__':
    sys.exit(main())
