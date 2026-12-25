# -*- coding: utf-8 -*-
"""Povinny overovaci retezec pro SPA (`SPA_HTML[]` v CM4/LWIP/App/httpd_min.c).

SPA nema build krok — je to jeden obri C retezcovy literal — takze **prekladac
sam neodhali skoro nic** z toho, co se na ni da pokazit. Tenhle skript spoji
vsechny kontroly do jednoho behu, aby se retezec nedal provest jen napul.

    python tools/spa/check.py            # kontroly nad zdrojem (rychle)
    python tools/spa/check.py --build    # + build CM4 + kontrola `nm` (definitivni)

⚠️ Krok `nm` je JEDINA kontrola, ktera utnuty literal chytne definitivne
(merí, co se doopravdy slinkovalo, ne mezistav). Utnuti se stalo 3x — STATUS #151/#153.
"""
import glob
import io
import shutil
import os
import re
import subprocess
import sys

try:                       # konzole je casto cp1252 -> nesmi shodit skript
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
except Exception:
    pass

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
SRC = os.path.join(ROOT, 'CM4', 'LWIP', 'App', 'httpd_min.c')
WEBSRC = os.path.join(ROOT, 'web', 'index.html')
SPA_H = os.path.join(ROOT, 'CM4', 'LWIP', 'App', 'spa_data.h')
NODE = os.path.join(ROOT, 'tools', 'node-v20.18.1-win-x64', 'node.exe')
if not os.path.exists(NODE):   # kopie projektu pro desku 2.1 Node nema: vzit z puvodniho projektu vedle
    NODE = os.path.join(ROOT, '..', 'Frequency_Counter_STM32H757', 'tools', 'node-v20.18.1-win-x64', 'node.exe')
OUT = os.path.join(HERE, '_out')
HTML = os.path.join(OUT, 'spa.html')
JS = os.path.join(OUT, 'spa.js')
TESTS = ['spa_test', 'hov_test', 'unc_test', 'pwr_test',
         'mdev_test', 'pn_test', 'alarm_test', 'pref_test', 'axis_test', 'sys_test',
         'cert_test',   # #462: vypocet kalibracniho listu
         'mod_test',    # #461: analyzator modulace
         'stat_test',   # F-0170: estimatory proti SP1065 + t-test = firmware
         'allan_detail_test',   # detail Allanu: krivka, prepinace v overlayi, rídka data z pristroje, vysvetleni prazdneho detailu, legenda
         'zoom_test',   # detail histogramu a spektrogramu Df (klik na kartu)
         'ser_test',    # selektivni zapinani/vypinani krivek (legenda, jen web)
         'vcaxes_test', # osy grafu Vc: vlevo kod DAC, vpravo napeti (poloha car = hodnota)
         'gp_test',
         'health_test',
         'hold_test',
         'big_test']     # graf GPSDO: TIE / y / kod, osa z bodu LOCK

fail = []


def step(n, name):
    """`n` smi byt i retezec (`'5b'`) — krok pribyl mezi zabehla cisla."""
    print('\n== %s) %s %s' % (n, name, '=' * max(0, 58 - len(name))))


def run(cmd, must_pass=True, label=None):
    r = subprocess.run(cmd, capture_output=True, text=True,
                       encoding='utf-8', errors='replace', cwd=ROOT)
    out = (r.stdout or '') + (r.stderr or '')
    print(out.rstrip())
    if must_pass and r.returncode != 0:
        fail.append(label or ' '.join(map(str, cmd[:2])))
    return r.returncode, out


def main():
    do_build = '--build' in sys.argv
    if not os.path.isdir(OUT):
        os.makedirs(OUT)

    # Od faze 1 (2026-12-15) je zdroj SPA web/index.html (ne C literal): extraktor, find_odd a ascii_clean padly.
    step(0, 'build_spa.py --check (spa_data.h odpovida web/index.html?)')
    run([sys.executable, os.path.join(HERE, 'build_spa.py')] + (['--check'] if '--fix' not in sys.argv else []),
        label='build_spa')

    step(3, 'kopie web/index.html')
    shutil.copyfile(WEBSRC, HTML)
    n_html = os.path.getsize(HTML)
    print('bajtu HTML=%d' % n_html)

    html = io.open(HTML, encoding='utf-8').read()
    bad = sorted({c for c in html if ord(c) > 126})
    print('ne-ASCII v servirovanem HTML: %d %s' % (len(bad), bad[:8]))
    # L-0173: v innerHTML je '/' v NEKVOTOVANE hodnote atributu soucasti hodnoty (`height=100/>` = "100/" -> SVG delka
    # neplatna -> obdelnik nulove vysky; nahled spektrogramu a histogramu byl proto prazdny). Spravne `height=100 />`.
    sc = re.findall(r"=[^\s'\"<>]+/>", html) + re.findall(r"\+'/>", html)
    print('nekvotovany atribut zakonceny `/>` bez mezery: %d' % len(sc))
    if sc:
        print('!! pridej mezeru pred `/>` (L-0173): %s' % sc[:4])
        fail.append('`/>` bez mezery za nekvotovanym atributem')

    ms = re.search(r'<script>(.*)</script>', html, re.S)
    if not ms:
        fail.append('nenalezen <script> v HTML')
        return done()
    io.open(JS, 'w', encoding='utf-8').write(ms.group(1))
    print('JS bajtu: %d' % len(ms.group(1)))

    step(4, 'node --check (syntaxe JS)')
    if not os.path.exists(NODE):
        print('!! node nenalezen: %s  -> KROK PRESKOCEN' % NODE)
        fail.append('node chybi (kroky 4 a 6 neprobehly)')
    else:
        rc, _ = run([NODE, '--check', JS], label='node --check')
        if rc == 0:
            print('JS syntaxe OK')

    step(5, 'dom_check.py (chybejici/duplicitni id, kotvy, <div>)')
    run([sys.executable, os.path.join(HERE, 'dom_check.py'), HTML], label='dom_check')

    # 5b, ne 6: cislovani zbytku je zabehle (CLAUDE.md na nej odkazuje) a poradi
    # ma vecny duvod — meritko prvni, definitivni `nm` posledni. Tahle kontrola
    # patri sem, mezi strukturu DOM a chovani JS: uz vi, ze stranka drzi pohromade,
    # a jeste nezacala testovat vypocty.
    step('5b', 'json_kontrakt.py (cte SPA pole, ktera server emituje?)')
    run([sys.executable, os.path.join(HERE, 'json_kontrakt.py'), SRC], label='json_kontrakt')

    step(6, 'JS testy')
    if os.path.exists(NODE):
        for t in TESTS:
            path = os.path.join(HERE, t + '.js')
            if not os.path.exists(path):
                print('  -- %s: CHYBI SOUBOR' % t)
                fail.append(t + ' chybi')
                continue
            r = subprocess.run([NODE, path, JS], capture_output=True, text=True,
                               encoding='utf-8', errors='replace')
            out = (r.stdout or '') + (r.stderr or '')
            n_bad = out.count('CHYBA')
            print('  %-11s %s' % (t, 'OK' if r.returncode == 0 else
                                  'SELHAL (%d kontrol)' % n_bad))
            if r.returncode != 0:
                print(out.rstrip())
                fail.append(t)

    if not do_build:
        print('\n(krok 7-8 preskocen — spust s --build pro definitivni kontrolu `nm`)')
        return done()

    step(7, 'build CM4 Release')
    sh = os.path.join(ROOT, 'scripts', 'build.sh')
    rc, _ = run(['bash', sh, 'Release', 'CM4'], label='build CM4')
    if rc != 0:
        return done()

    step(8, 'nm: velikost SPA_GZ v ELF musi sedet se spa_data.h')
    nms = glob.glob(r'C:\ST\STM32CubeIDE*\STM32CubeIDE\plugins'
                    r'\*gnu-tools*\tools\bin\arm-none-eabi-nm.exe')
    elf = os.path.join(ROOT, 'CM4', 'Release', 'H757_21_CM4.elf')
    want = int(re.search(r'SPA_GZ_LEN\s+(\d+)u', io.open(SPA_H, encoding='utf-8').read()).group(1))
    if not nms or not os.path.exists(elf):
        print('!! nm nebo ELF nenalezen -> KROK PRESKOCEN')
        fail.append('nm neprobehl')
    else:
        r = subprocess.run([sorted(nms)[-1], '--print-size', '--radix=d', elf],
                           capture_output=True, text=True, errors='replace')
        ln = [l for l in r.stdout.splitlines() if l.endswith(' SPA_GZ')]
        if not ln:
            print('!! SPA_GZ v ELF nenalezen')
            fail.append('SPA_GZ chybi v ELF')
        else:
            n_elf = int(ln[0].split()[1])
            ok = (n_elf == want)
            print('  spa_data.h %d B   ELF %d   -> %s' % (want, n_elf, 'OK' if ok else 'NESEDI!'))
            if not ok:
                fail.append('nm: velikost SPA_GZ nesedi')
    return done()


def done():
    print('\n' + '=' * 66)
    if fail:
        print('SELHALO: ' + ', '.join(fail))
        return 1
    print('SPA: vsechny kontroly OK')
    return 0


if __name__ == '__main__':
    sys.exit(main())
