"""Obsah zalohy pristroje ZALOHA.BIN (format CM7/Core/Inc/zaloha.h, STATUS #506).

python tools/zaloha_info.py ZALOHA.BIN [--kronika kronika.csv]
Overi hlavicku a vsechny kontrolni soucty. Polohu anteny ani jina nastaveni nevypisuje.
"""
import argparse, datetime, struct, sys, zlib

NAMES = {1: 'kalibrace', 2: 'nastaveni (bez hesel)', 3: 'sestavy', 4: 'uceni holdoveru', 5: 'denik kalibraci', 6: 'kronika'}
REC = {5: 64, 6: 32}


def crc16(d):
    c = 0xFFFF
    for x in d:
        c ^= x << 8
        for _ in range(8):
            c = ((c << 1) ^ 0x1021 if c & 0x8000 else c << 1) & 0xFFFF
    return c


def parse(b):
    if len(b) < 64 or b[:8] != b'GPSDOZAL' or struct.unpack_from('<I', b, 60)[0] != zlib.crc32(b[:60]):
        raise ValueError('neni to zaloha, nebo je poskozena hlavicka')
    ver, nsec, total, t = struct.unpack_from('<HHII', b, 8)
    if ver != 1 or total != len(b):
        raise ValueError(f'verze {ver}, delka {len(b)} misto {total}')
    p, sec = 64, {}
    for _ in range(nsec):
        i, n = struct.unpack_from('<II', b, p)
        if p + 12 + n > len(b) or struct.unpack_from('<I', b, p + 8 + n)[0] != zlib.crc32(b[p:p + 8 + n]):
            raise ValueError(f'cast {i} je poskozena')
        sec[i] = b[p + 8:p + 8 + n]
        p += 12 + n
    if p != len(b):
        raise ValueError('nesedi delka casti')
    return t, b[20:36].rstrip(b'\0').decode('ascii', 'replace'), sec


def valid(data, rec):
    for k in range(0, len(data), rec):
        r = data[k:k + rec]
        if crc16(r[:-2]) == struct.unpack_from('<H', r, rec - 2)[0] and r[:4] not in (b'\0' * 4, b'\xff' * 4):
            yield r


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('soubor')
    ap.add_argument('--kronika', help='ulozit kroniku do CSV')
    a = ap.parse_args()
    try:
        t, fw, sec = parse(open(a.soubor, 'rb').read())
    except ValueError as e:
        sys.exit(f'CHYBA: {e}')
    utc = lambda x: datetime.datetime.fromtimestamp(x, datetime.timezone.utc).strftime('%Y-%m-%d %H:%M') if x else 'neznamy cas'
    print(f'zaloha z {utc(t)} UTC, firmware {fw}')
    for i, d in sorted(sec.items()):
        n = f', {len(list(valid(d, REC[i])))} z {len(d) // REC[i]} zaznamu platnych' if i in REC else ''
        print(f'  {NAMES.get(i, "neznama cast " + str(i)):24s} {len(d):8d} B{n}')
    kr = list(valid(sec.get(6, b''), 32))
    if kr:
        print(f'  kronika od {utc(struct.unpack_from("<I", kr[0], 4)[0])} do {utc(struct.unpack_from("<I", kr[-1], 4)[0])}')
    if a.kronika:
        with open(a.kronika, 'w', newline='') as f:
            f.write('unix_utc;min;dac;lock_pct;t_ocxo_C;t_deska_C\n')
            for r in kr:
                dac = r[8] | r[9] << 8 | r[10] << 16
                to, tb = struct.unpack_from('<hh', r, 12)
                f.write(f'{struct.unpack_from("<I", r, 4)[0]};{r[28]};{"" if dac == 0xFFFFFF else round(dac / 256, 2)};'
                        f'{"" if r[11] == 255 else r[11]};{"" if to == -32768 else to / 100};{"" if tb == -32768 else tb / 100}\n')


if __name__ == '__main__':
    main()
