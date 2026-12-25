"""screenshot_uart.py - stahne snimek obrazovky pristroje pres USB CDC (prikaz `screenshot`) a ulozi ho jako BMP/PNG.

Pouziti:  python tools/screenshot_uart.py [--port COM10] [--out snimek.bmp]
Snima se AKTUALNI front buffer; u animovane obrazovky muze snimek nest pruhy ze dvou framu (viz screenshot.c). Pristroj dava
BMP 800x480, 24 bit, bez paddingu: hlavicka 54 B + 1 152 000 B. Pred BMP pristroj vypise echo prikazu; hledame prvni "BM"
s platnou hlavickou. Do pristroje se nic nezapisuje, jen se posle prikaz `screenshot`. Port nesmi byt otevreny jinde.
"""
import argparse
import struct
import sys
import time

import serial


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--port', default='COM10')
    ap.add_argument('--out', default='screenshot.bmp')
    ap.add_argument('--timeout', type=float, default=90.0)
    a = ap.parse_args()
    total = 54 + 800 * 480 * 3
    with serial.Serial(a.port, 115200, timeout=0.5) as s:
        s.reset_input_buffer()
        s.write(b'screenshot\r\n')
        buf = bytearray()
        t0 = time.time()
        pos = -1
        while time.time() - t0 < a.timeout:
            chunk = s.read(65536)
            if chunk:
                buf += chunk
            if pos < 0:
                # hlavicka BMP: 'BM', velikost souboru (LE) = total, ofset dat = 54
                i = buf.find(b'BM')
                while i >= 0 and i + 14 <= len(buf):
                    if struct.unpack_from('<I', buf, i + 2)[0] == total and struct.unpack_from('<I', buf, i + 10)[0] == 54:
                        pos = i
                        break
                    i = buf.find(b'BM', i + 1)
            if pos >= 0 and len(buf) - pos >= total:
                break
        if pos < 0 or len(buf) - pos < total:
            print('snimek se nestahl (prijato %d B, hlavicka %s)' % (len(buf), 'nalezena' if pos >= 0 else 'nenalezena'), file=sys.stderr)
            sys.exit(1)
        open(a.out, 'wb').write(bytes(buf[pos:pos + total]))
        print('ulozeno %s (%d B)' % (a.out, total))


if __name__ == '__main__':
    main()
