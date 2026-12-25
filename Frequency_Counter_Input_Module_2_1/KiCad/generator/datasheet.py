# Datasheet vstupniho modulu v11: titulni strana, parametry, rozhrani + listy schematu z KiCadu.
# python datasheet.py   (vystup ../../DATASHEET_vstupni_modul_v11.pdf; schema bere z ../vstupni_modul_v11.pdf)
import os, sys
import pymupdf

sys.stdout.reconfigure(encoding='utf-8')
HERE = os.path.dirname(os.path.abspath(__file__))
MOD = os.path.normpath(os.path.join(HERE, '..', '..'))
SCH = os.path.join(MOD, 'KiCad', 'vstupni_modul_v11.pdf')
OUT = os.path.join(MOD, 'DATASHEET_vstupni_modul_v11.pdf')
TMP = os.path.join(HERE, 'out')
FONTS = r'C:/Windows/Fonts'
DATE = '14. 12. 2026'

# ---------------------------------------------------------------- blokove schema (SVG -> PNG)
def box(x, y, w, h, t, sub='', fill='#eef3f8', stroke='#3a5a7a'):
    s = '<rect x="%d" y="%d" width="%d" height="%d" rx="4" fill="%s" stroke="%s" stroke-width="1.4"/>' % (x, y, w, h, fill, stroke)
    if sub:
        s += '<text x="%d" y="%d" font-size="13" font-weight="bold" text-anchor="middle">%s</text>' % (x + w / 2, y + h / 2 - 2, t)
        s += '<text x="%d" y="%d" font-size="10.5" text-anchor="middle" fill="#444">%s</text>' % (x + w / 2, y + h / 2 + 12, sub)
    else:
        s += '<text x="%d" y="%d" font-size="13" font-weight="bold" text-anchor="middle">%s</text>' % (x + w / 2, y + h / 2 + 4, t)
    return s

def arrow(x1, y1, x2, y2, col='#333'):
    return ('<line x1="%d" y1="%d" x2="%d" y2="%d" stroke="%s" stroke-width="1.6" marker-end="url(#a)"/>' % (x1, y1, x2, y2, col))

def lbl(x, y, t, size=12, anchor='start', bold=False, col='#111'):
    return '<text x="%d" y="%d" font-size="%s" text-anchor="%s" fill="%s"%s>%s</text>' % (
        x, y, size, anchor, col, ' font-weight="bold"' if bold else '', t)

def block_svg():
    W, H = 1100, 640
    o = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" font-family="Helvetica">' % (W, H),
         '<defs><marker id="a" markerWidth="8" markerHeight="8" refX="7" refY="4" orient="auto"><path d="M0,0 L8,4 L0,8 z" fill="#333"/></marker></defs>',
         '<rect x="0" y="0" width="%d" height="%d" fill="white"/>' % (W, H)]
    # kanaly A (nahore) a B (dole), vstupy C a D
    for k, (ya, yc, ch, chc, rel) in enumerate(((40, 135, 'A', 'C', 'K107'), (330, 425, 'B', 'D', 'K207'))):
        o.append(lbl(10, ya + 30, 'Vstup %s' % ch, 14, bold=True))
        o.append(lbl(10, ya + 46, 'SMA / BNC panel', 10))
        o.append(arrow(110, ya + 28, 130, ya + 28))
        o.append(box(130, ya, 170, 56, 'Relé', 'K_CAL, AC/DC, 50 Ω, ÷10'))
        o.append(arrow(300, ya + 28, 320, ya + 28))
        o.append(box(320, ya, 150, 56, 'BUF802 + OPA140', '1 MΩ, klamp ±1,16 V'))
        o.append(arrow(470, ya + 28, 490, ya + 28))
        o.append(box(490, ya, 120, 56, 'Filtr 97 kHz', 'relé, RC'))
        o.append(arrow(610, ya + 28, 630, ya + 28))
        o.append(box(630, ya, 130, 56, 'LMH7322', 'práh, hystereze'))
        o.append(arrow(760, ya + 28, 800, ya + 28))
        o.append(box(800, ya, 70, 145, rel, 'výběr', fill='#fff4e0', stroke='#a06a10'))
        o.append(arrow(870, ya + 72, 895, ya + 72))
        o.append(box(895, ya + 44, 110, 56, 'LMK00804B', '1:4 LVCMOS'))
        o.append(arrow(1005, ya + 72, 1030, ya + 72))
        o.append(lbl(1033, ya + 68, 'FPGA', 13, bold=True))
        o.append(lbl(1033, ya + 84, 'CH_%s' % ch, 11))
        # detektor A/B
        o.append('<line x1="395" y1="%d" x2="395" y2="%d" stroke="#888" stroke-width="1.2" stroke-dasharray="4,3"/>' % (ya + 56, ya + 75))
        o.append(box(330, ya + 75, 130, 32, 'AD8307', fill='#f3f3f3', stroke='#888'))
        # vstup C/D
        o.append(lbl(10, yc + 30, 'Vstup %s' % chc, 14, bold=True))
        o.append(lbl(10, yc + 46, 'SMA 50 Ω', 10))
        o.append(arrow(110, yc + 28, 130, yc + 28))
        o.append(box(130, yc, 170, 56, 'Ochrana', 'MADL-011021 + BAT15'))
        o.append(arrow(300, yc + 28, 490, yc + 28))
        o.append(box(490, yc, 120, 56, 'LMH7322', '2. polovina'))
        o.append(arrow(610, yc + 28, 630, yc + 28))
        o.append(box(630, yc, 130, 56, 'SY89874U', '÷2 / 4 / 8 / 16'))
        o.append(arrow(760, yc + 28, 800, yc + 28))
        o.append('<line x1="215" y1="%d" x2="215" y2="%d" stroke="#888" stroke-width="1.2" stroke-dasharray="4,3"/>' % (yc + 56, yc + 75))
        o.append(box(150, yc + 75, 130, 32, 'AD8317', fill='#f3f3f3', stroke='#888'))
    # rizeni a napajeni (dole)
    y = 590
    o.append(lbl(10, y - 28, 'Řízení (I2C2 z desky STM32, FPC 20 pin): MCP23017 ×2, MCP4728 (prahy), ADS1115 (detektory), TMP117, 24LC256, TBD62083 ×2 (relé), TMUX6112 ×2 (hystereze)', 11.5))
    o.append(lbl(10, y - 8, 'Napájení: VBUS 12 V → LMR33630 ×2 (+5V3, +3V3) → LM27762 ×2 (±5 V kanál A / B), větve +3V3_ECL a +3V3_D', 11.5))
    o.append(lbl(10, y + 16, 'K_CAL: Si5356 z desky FPGA (J105) přes relé K106 / K206 na vstupy A a B', 11.5))
    o.append('</svg>')
    return '\n'.join(o)

def block_png():
    os.makedirs(TMP, exist_ok=True)
    svg = os.path.join(TMP, 'ds_blok.svg')
    open(svg, 'w', encoding='utf-8').write(block_svg())
    d = pymupdf.open(svg)
    png = os.path.join(TMP, 'ds_blok.png')
    d[0].get_pixmap(dpi=220).save(png)
    return png

# ---------------------------------------------------------------- obsah
def tbl(head, rows, widths=None):
    h = '<table><tr>' + ''.join('<th%s>%s</th>' % ((' style="width:%s"' % widths[i]) if widths else '', c) for i, c in enumerate(head)) + '</tr>'
    for r in rows:
        h += '<tr>' + ''.join('<td>%s</td>' % c for c in r) + '</tr>'
    return h + '</table>'

CSS = '''
@font-face {font-family: dj; src: url(DejaVuSans.ttf);}
@font-face {font-family: dj; src: url(DejaVuSans-Bold.ttf); font-weight: bold;}
* {font-family: dj; font-size: 8.6pt; color: #1a1a1a;}
h1 {font-size: 19pt; color: #1f3d5c; margin: 0 0 2pt 0;}
h2 {font-size: 11.5pt; color: #1f3d5c; margin: 10pt 0 4pt 0; border-bottom: 1px solid #9fb3c8;}
p {margin: 2pt 0 4pt 0; line-height: 1.3;}
.sub {font-size: 10pt; color: #44546a; margin-bottom: 6pt;}
.note {font-size: 7.6pt; color: #555;}
ul {margin: 2pt 0 4pt 14pt; padding: 0;}
li {margin: 1pt 0; line-height: 1.3;}
table {border-collapse: collapse; width: 100%; margin: 3pt 0 6pt 0;}
th {background-color: #dfe8f1; font-weight: bold; text-align: left; padding: 2.5pt 4pt; border: 1px solid #9fb3c8;}
td {padding: 2.5pt 4pt; border: 1px solid #c3d0dd; vertical-align: top;}
'''

def html(png):
    h = []
    h.append('<h1>Vstupní modul čítače v11</h1>')
    h.append('<p class="sub">Datasheet návrhu · OK2HAZ GPSDO čítač s FPGA · %s · schéma KiCad 10, revize v11</p>' % DATE)
    h.append('<p class="note">Modul zatím nebyl vyroben. Značky: [D] údaj z datasheetu součástky, [O] výpočet nebo odhad, [M] změřeno. '
             'Hodnoty bez značky vycházejí ze zapojení. Podrobnosti: ZAPOJENI.md, FIRMWARE.md, ROZHODNUTI.md, BOM_CENA_2026-11-28.md.</p>')
    h.append('<h2>Hlavní vlastnosti</h2><ul>'
             '<li><b>Vstupy A, B:</b> DC–200 MHz, 1 MΩ / 50 Ω, AC / DC, ×1 / ÷10, filtr 97 kHz, kalibrační signál K_CAL</li>'
             '<li><b>Vstupy C, D:</b> 50 Ω do ≈ 2 GHz, dělení ÷2 / 4 / 8 / 16, C do kanálu A, D do kanálu B</li>'
             '<li><b>Citlivost</b> ≈ −38 dBm (8 mV š-š) [O]; práh ±0,512 V (×1) / ±5,12 V (÷10) po 0,25 mV; hystereze 0–55 mV v pěti stupních</li>'
             '<li><b>Měření úrovně:</b> AD8307 (A, B, 92 dB) a AD8317 (C, D, 1 MHz–10 GHz) přes ADS1115</li>'
             '<li><b>Osciloskopická sonda</b> 10:1 nebo 100:1 na vstupech A, B: firmware přepočítá práh a úrovně na hrot (práh až ±51 V se sondou 10:1)</li>'
             '<li><b>Ochrana vstupů C, D</b> do +30 dBm (omezovač PIN + Schottky a klamp; abs. max. omezovače +33 dBm); A, B 50 Ω do +27 dBm a ±5 V DC, 1 MΩ ±50 V</li>'
             '<li><b>Výstupy do FPGA</b> LVCMOS 3,3 V (LMK00804B) přes SMA; jitter komparátoru 0,57 ps ef. [D]</li>'
             '<li><b>Řízení</b> po I2C (400 kHz) z desky STM32, 12 relé s bezpečným klidovým stavem (DC, 1 MΩ, ÷10)</li>'
             '<li><b>Napájení</b> VBUS 12 V (do 15 V), ≈ 3,2 W typicky [O]; cena součástek 304 USD (autorizovaní) / 209 USD (nejlevnější)</li></ul>')
    h.append('<h2>Blokové schéma</h2><img src="%s" width="515"/>' % os.path.basename(png))
    h.append('<!--PAGE-->')
    h.append('<h2>Vstupy A a B</h2>' + tbl(['Parametr', 'Hodnota', 'Poznámka'], [
        ['Konektor', 'SMA na desce, BNC na panelu (koax 50 Ω)', ''],
        ['Kmitočet', 'DC–200 MHz', 'strop pinu FPGA (pracovní předpoklad); vstupní obvody jdou výš'],
        ['Impedance', '1 MΩ ∥ ≈ 8 pF / 50 Ω', 'PSV ≈ 1,5–1,6 při 200 MHz [O]; 50 Ω = 2× 100 Ω 1 W'],
        ['Vazba', 'DC / AC', 'AC: 0,16 Hz (1 MΩ), 3,2 kHz (50 Ω); v 50 Ω výchozí AC, DC jen na volbu'],
        ['Útlum', '×1 / ÷10', 'kompenzovaný dělič 909 k / 113 k (÷9,947, kalibrace), trimr'],
        ['Filtr', 'dolní propust ≈ 97 kHz', 'relé K105 / K205, RC 49,9 Ω × 33 nF'],
        ['Citlivost (sinus)', '≈ 8 mV š-š ≈ −38 dBm; s filtrem 3–4 mV š-š', 'hystereze 3,5 mV [O]; šum LMH7322 datasheet neudává'],
        ['Nezkreslený rozkmit', '×1 do +11,5 dBm (0,84 V ef.); ÷10 do +30,7 dBm', 'klamp bufferu ±1,16 V'],
        ['Max. vstup', '50 Ω: +27 dBm (÷10, 0,5 W), ±5 V DC jen ve vazbě DC; 1 MΩ: ±50 V DC', 'přebuzení 50 Ω hlídá firmware (uvolní K102 do ≈ 5 ms); ve vazbě AC drží DC C101'],
        ['Sonda', 'pasivní 1:1 / 10:1 / 100:1 na 1 MΩ', 'firmware přepočítá práh a úrovně na hrot; s 10:1 a ÷10 práh ±51 V'],
        ['Práh', '±0,512 V (×1) / ±5,12 V (÷10), krok 0,25 mV', 'MCP4728 + OPA2277; ±1 mV po kalibraci [O]'],
        ['Hystereze', '0 / 3,5 / 16 / 21 / 55 mV', 'TMUX6112; skutečnou změří samokalibrace'],
        ['Úroveň (AD8307)', '×1: −55,8 … +11,5 dBm; ÷10: −36,6 … +30,7 dBm', '25 mV/dB, odbočka −18 dB z bufferu'],
        ['Komparátor', 'LMH7322: zpoždění 700 ps, jitter 0,57 ps ef.', '[D]; každý kanál vlastní pouzdro'],
        ['Výchozí stav', 'BNC, DC, 1 MΩ, ÷10, bez filtru, bez K_CAL', 'relé v klidu = bezpečný stav'],
    ], ['22%', '40%', '38%']))
    h.append('<h2>Vstupy C a D</h2>' + tbl(['Parametr', 'Hodnota', 'Poznámka'], [
        ['Konektor', 'SMA 50 Ω, vazba AC (C301 / C401 10 nF)', 'C do kanálu A (K107), D do kanálu B (K207)'],
        ['Kmitočet', '≈ 1 MHz až ≈ 2 GHz', 'vazba −3 dB ≈ 160 kHz; LMH7322 3,9 Gb/s [D]; dělička SY89874U do 3,2 GHz [D]'],
        ['Dělení', '÷2 / ÷4 / ÷8 / ÷16 (po resetu ÷16)', 'firmware volí, aby výstup byl ≤ 200 MHz'],
        ['Citlivost', '≈ −38 dBm do stovek MHz [O], ≈ −16 dBm při 2 GHz', ''],
        ['Max. vstup', '+30 dBm CW (1 W)', 'MADL-011021 (abs. max. +33 dBm, DS 10 MHz–6 GHz; 1–10 MHz ověřit) + klamp 2× BAT15-04W'],
        ['Práh, hystereze', '±0,512 V (společný pro C a D), hystereze 0 / 3,5 mV', ''],
        ['Úroveň (AD8317)', '−39 … ≈ +3 dBm', 'výš komprimuje klamp BAT15 (bez něj ≈ +5 dBm, P1dB omezovače); firmware hlásí přebuzení'],
        ['Měření', 'jen kmitočet', 'pulsní RF (bursty) až s výkonnějším FPGA'],
    ], ['22%', '40%', '38%']))
    h.append('<!--PAGE-->')
    h.append('<h2>Rozhraní J601 (FPC 20 pin, 1 mm, k J4 desky STM32)</h2>' + tbl(['Pin', 'Signál', 'Směr', 'Popis'], [
        ['1, 2, 10', 'GND', '', ''],
        ['19, 20', 'VBUS', 'vstup', '12 V (do 15 V), pojistka 1 A, TVS SMAJ18A'],
        ['14 / 15', 'SDA2 / SCL2', 'I2C', 'pull-up 2,2 kΩ na modulu (vnitřní kabel, bez ESD pole)'],
        ['7', 'EXP_RST̅', 'vstup', 'reset obou MCP23017, sériově 1 kΩ'],
        ['8', 'EXP_INT', 'výstup', 'přerušení U603 (změna PG), otevřený kolektor, 1 kΩ'],
        ['11', 'ALERT / RDY', 'výstup', 'ADS1115 převod hotov, 1 kΩ'],
        ['3–6, 9, 12, 13, 16–18', 'NC', '', 'nezapojeno'],
    ], ['18%', '18%', '12%', '52%']))
    h.append('<h2>I2C2 (400 kHz)</h2>' + tbl(['Adresa', 'Obvod', 'Funkce'], [
        ['0x20', 'MCP23017 (U602)', 'relé A, B (U604), hystereze A, B, C, D'],
        ['0x21', 'MCP23017 (U603)', 'filtry, výběr C/D, dělení, reset děličů, OE výstupů, PG zdrojů, stavová LED'],
        ['0x48', 'ADS1115', 'detektory DET_A … DET_D, 128 SPS'],
        ['0x49', 'TMP117', 'teplota modulu'],
        ['0x50', '24LC256', 'kalibrace a výrobní data'],
        ['0x60', 'MCP4728', 'prahy A, B, C+D, reference 1,024 V'],
    ], ['14%', '26%', '60%']))
    h.append('<h2>Napájení</h2>' + tbl(['Větev', 'Napětí', 'Zdroj', 'Napájí'], [
        ['+5V3', '5,31 V', 'LMR33630', 'relé, LM27762, TMUX6112'],
        ['+3V3', '3,31 V', 'LMR33630', '+3V3_ECL (komparátory, děličky, LMK00804B), +3V3_D (logika, AD8317)'],
        ['±5V_A / ±5V_B', '+4,99 / −4,72 V', 'LM27762 ×2', 'kanál A + C / kanál B + D (oddělené)'],
        ['Příkon', '≈ 3,6 W typ., ≈ 5,3 W max. [O]', 'ze VBUS', '0,105 W na sepnuté relé'],
    ], ['20%', '22%', '18%', '40%']))
    h.append('<h2>Konstrukce a součástky</h2><ul>'
             '<li>Osazeno 368 součástek (pasivní 0603), 29 testovacích bodů, 7 LED (napájení a stav modulu)</li>'
             '<li>Neosazuje se (DNP): U806 +2V5 (volba VDDO 2,5 V), měřicí výstupy U.FL J103 / J203</li>'
             '<li>Cena součástek: 304 USD (autorizovaní distributoři) / 209 USD (nejlevnější nalezené), bez DPS a osazení</li></ul>')
    h.append('<h2>Omezení a co ověřit na prototypu</h2><ul>'
             '<li>Strop pinu FPGA 200 MHz je pracovní předpoklad, změřit</li>'
             '<li>Citlivost a šum LMH7322 (datasheet šum neuvádí), PSV vstupů, chování relé G6K do 200 MHz</li>'
             '<li>Ochrana C, D: PSV do 2 GHz s omezovačem, přežití +30 dBm</li>'
             '<li>Automatický práh a hystereze, kompenzace hystereze: firmware (FIRMWARE.md)</li></ul>')
    h.append('<h2>Schéma zapojení</h2><p>Následuje 10 listů schématu (KiCad 10, revize v11): přehled, vstup A, vstup B, vstup C, vstup D, '
             'komparátor A, komparátor B, kalibrace, řízení, napájení.</p>')
    return '\n'.join(h)

def main():
    png = block_png()
    arch = pymupdf.Archive()
    arch.add(FONTS)
    arch.add(TMP)
    tmp = os.path.join(TMP, 'ds_text.pdf')
    wr = pymupdf.DocumentWriter(tmp)
    mb = pymupdf.paper_rect('a4')
    where = mb + (42, 40, -42, -40)
    for part in html(png).split('<!--PAGE-->'):
        story = pymupdf.Story(html=part, user_css=CSS, archive=arch)
        more = True
        while more:
            dev = wr.begin_page(mb)
            more, _ = story.place(where)
            story.draw(dev)
            wr.end_page()
    wr.close()
    doc = pymupdf.open(tmp)
    ntext = len(doc)
    sch = pymupdf.open(SCH)
    doc.insert_pdf(sch)
    font = pymupdf.Font(fontfile=os.path.join(FONTS, 'DejaVuSans.ttf'))
    for i, p in enumerate(doc):
        p.wrap_contents()
        tw = pymupdf.TextWriter(p.rect)
        txt = 'Vstupní modul čítače v11 · datasheet · %s · strana %d / %d' % (DATE, i + 1, len(doc))
        tw.append((36, p.rect.height - 18), txt, font=font, fontsize=7)
        tw.write_text(p, color=(0.35, 0.35, 0.35))
    names = ['Přehled', 'Vstup A', 'Vstup B', 'Vstup C', 'Vstup D', 'Komparátor A', 'Komparátor B', 'Kalibrace', 'Řízení', 'Napájení']
    toc = [[1, 'Datasheet', 1], [1, 'Schéma zapojení', ntext + 1]] + [[2, n, ntext + 1 + k] for k, n in enumerate(names[:len(sch)])]
    doc.set_toc(toc)
    doc.set_metadata({'title': 'Vstupní modul čítače v11 – datasheet', 'author': 'OK2HAZ', 'subject': 'Datasheet a schéma vstupního modulu',
                      'creator': 'datasheet.py (PyMuPDF)'})
    doc.save(OUT, garbage=3, deflate=True)
    print('ulozeno', OUT, 'stran', len(doc), '(text %d + schema %d)' % (ntext, len(sch)))

if __name__ == '__main__':
    main()
