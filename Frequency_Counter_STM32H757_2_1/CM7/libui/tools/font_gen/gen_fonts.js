/*
 * gen_fonts.js — generate native libprim font tables (bpp4) from TTF.
 *
 * Rasterizes each glyph with opentype.js using 4x supersampling and a nonzero
 * scanline fill, then quantizes coverage to 4 bits and packs MSB-first, row-
 * major, continuous (matching prim text.c glyph_cov / font_data.h). Emits one
 * C file per font into ../../src/fonts/.
 *
 * Od 2026-12-26 se hotove obrazky jeste BEZZTRATOVE zhusti (`pack()` nize): tesne
 * ramecky, slozene znaky (C s hackem = C + hacek) a sdileni stejnych bajtu. Rastrovani
 * se nemeni, vysledny obraz je bit za bitem stejny -- overuje `tools/font_check.py`.
 *
 * Run from this directory (node.exe a opentype.js jsou v .gitignore a lezi jen
 * v projektu desky 2.0, skript si je najde i tam):
 *   <repo>\tools\node-v20.18.1-win-x64\node.exe gen_fonts.js [vystupni adresar]
 * Po regeneraci VZDY: python tools/font_check.py   (porovna pixely s posledni verzi v gitu)
 */
'use strict';

const path = require('path');
const fs = require('fs');

// opentype.js bundled inside lv_font_conv's node_modules.
const REPO = path.resolve(__dirname, '..', '..', '..', '..');
const OPENTYPE = path.join('tools', 'node-v20.18.1-win-x64', 'node_modules',
    'lv_font_conv', 'node_modules', 'opentype.js');
const NODE_REPO = [REPO, path.resolve(REPO, '..', 'Frequency_Counter_STM32H757')]
    .find((r) => fs.existsSync(path.join(r, OPENTYPE)));
if (!NODE_REPO) throw new Error('opentype.js nenalezen (' + OPENTYPE + ')');
const opentype = require(path.join(NODE_REPO, OPENTYPE));

const TTF_DIR = path.join(REPO, 'tools', 'ttf');
const OUT_DIR = process.argv[2] ? path.resolve(process.argv[2])
                                : path.resolve(__dirname, '..', '..', 'src', 'fonts');

const MONO = 'JetBrainsMono-Medium.ttf';
const SANS = 'Inter-Regular.ttf';
const SS = 4;          // supersample factor
const BPP = 4;

// Descriptory dle libui/include/ui/fonts.h (drz synchronni!).
const FONTS = [
    ['ui_font_mono_14', MONO, 14], ['ui_font_mono_16', MONO, 16],
    ['ui_font_mono_18', MONO, 18],
    // ⚠️ `ui_font_mono_20` ZRUSEN 2026-08-29: plny charset stal 39,5 KB (5 % obrazu),
    // ale pouzival se jen na 9 mistech -> slouceno do mono_22 (ten uz v obrazu je
    // kvuli tlacitkum). Stejny krok jako drivejsi sans_17->sans_16 / sans_20->sans_18.
    ['ui_font_mono_22', MONO, 22],   // tlacitka + stavovy radek hl. obrazovky
    // mono_25 = oddelovac tisicu "." (velke cislo) + cas "14:32:07" + NADPISY OKEN
    // (window_chrome) + par dialogovych retezcu.
    // ⚠️ MALA PISMENA a "()=?Δ" DOPLNENA 2026-08-29: bez nich se 15 realnych
    //   retezcu vykreslovalo jen zcasti nebo VUBEC (prim_draw_text chybejici glyf
    //   TISE preskoci — `if (g == NULL) continue;`). Napr. "CITAC  detail mereni"
    //   ukazoval jen "CITAC" a modal "Opravdu restartovat?" jen "O".
    //   Pri dalsim orezu fontu tenhle charset NEZUZOVAT zpet na velka pismena.
    ['ui_font_mono_25', MONO, 25,
     '0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz :.,-/()=?ΔÁČĎÉĚÍŇÓŘŠŤÚŮÝŽáčďéěíňóřšťúůýž'],
    // mono_30 = decimal_font velkeho cisla ("," ) + velky kmitocet v okne Dvojkanal
    // + velke znamenkove cislo v okne Odchylka xN -> cislice, ",", ".", "+", "-".
    // (Jednotka "Hz" se u obou kresli zvlast mensim sans_18 — sem se nedava.)
    ['ui_font_mono_30', MONO, 30, '0123456789,.+-'],
    // 75px (and the 52px fade for invalid digits) are used only for the main
    // number's digits → restrict to 0-9 to save flash.
    // ⚠️ mono_75 = cislice velkeho kmitoctu + nazev "GPSDO" na boot splashi.
    // Bez DGOPS se splash logo NEVYKRESLILO vubec (chybejici glyf se tise preskoci).
    ['ui_font_mono_75', MONO, 75, '0123456789DGOPS'],
    ['ui_font_mono_52', MONO, 52, '0123456789'],
    ['ui_font_sans_14', SANS, 14], ['ui_font_sans_16', SANS, 16],
    ['ui_font_sans_18', SANS, 18],   // tlacitka + nadpisy karet (sans_17 i sans_20 slouceny sem)
    // unit_font velkeho cisla: "Hz" (kmitocet) + "s"/"ms"/"us"/"ns"/"ps" (perioda,
    // footer FREQ<->PERIOD toggle) -> unikatni znaky: H z s m u n p
    // + "%" (strida) a "°" (faze A-B) od v0.44.5 -- okno FUNKCE MERENI.
    ['ui_font_sans_32', SANS, 32, 'Hzsmunp%°'],
];

// Unicode subset (libprim text.h §9).
function codepoints() {
    const set = new Set();
    const range = (a, b) => { for (let c = a; c <= b; c++) set.add(c); };
    range(0x20, 0x7E);          // ASCII
    range(0xA0, 0xFF);          // Latin-1 Supplement (·±×°÷ a ceske carky)
    // Latin Ext-A JEN cestina (v0.45.36, optimalizace flash 2026-11-28, docs/audit/2026-11-28_optimalizace.md):
    // C c D d E e N n R r S s T t U u Z z s hacky/krouzkem. Zbytek Ext-A (U+0100..U+017F) zadny retezec nepouziva.
    // ⚠️ Recina, horni indexy a sipky NEORIZAT (uzivatel zakazal "krok 4", viz pamet font-reduction).
    [0x10C, 0x10D, 0x10E, 0x10F, 0x11A, 0x11B, 0x147, 0x148, 0x158, 0x159, 0x160, 0x161, 0x164, 0x165, 0x16E, 0x16F, 0x17D, 0x17E]
        .forEach((c) => set.add(c));
    range(0x0391, 0x03C9);      // Greek (Δ Ω α β π σ τ μ …)
    range(0x2070, 0x209F);      // super/subscripts
    range(0x2190, 0x2199);      // arrows ← ↑ → ↓ …
    [0x2022, 0x2261, 0x25B6, 0x25B7, 0x25CF].forEach((c) => set.add(c));
    return [...set].sort((a, b) => a - b);
}

// Flatten path commands into contours (arrays of {x,y}) in pixel space.
function flatten(commands) {
    const contours = [];
    let cur = null, sx = 0, sy = 0, cx = 0, cy = 0;
    const quad = (x1, y1, x, y, steps) => {
        for (let i = 1; i <= steps; i++) {
            const t = i / steps, u = 1 - t;
            cur.push({
                x: u * u * cx + 2 * u * t * x1 + t * t * x,
                y: u * u * cy + 2 * u * t * y1 + t * t * y,
            });
        }
    };
    const cubic = (x1, y1, x2, y2, x, y, steps) => {
        for (let i = 1; i <= steps; i++) {
            const t = i / steps, u = 1 - t;
            cur.push({
                x: u*u*u*cx + 3*u*u*t*x1 + 3*u*t*t*x2 + t*t*t*x,
                y: u*u*u*cy + 3*u*u*t*y1 + 3*u*t*t*y2 + t*t*t*y,
            });
        }
    };
    for (const c of commands) {
        if (c.type === 'M') { cur = [{ x: c.x, y: c.y }]; contours.push(cur);
                              sx = cx = c.x; sy = cy = c.y; }
        else if (c.type === 'L') { cur.push({ x: c.x, y: c.y }); cx = c.x; cy = c.y; }
        else if (c.type === 'Q') { quad(c.x1, c.y1, c.x, c.y, 8); cx = c.x; cy = c.y; }
        else if (c.type === 'C') { cubic(c.x1, c.y1, c.x2, c.y2, c.x, c.y, 12);
                                   cx = c.x; cy = c.y; }
        else if (c.type === 'Z') { if (cur) { cur.push({ x: sx, y: sy }); }
                                   cx = sx; cy = sy; }
    }
    return contours;
}

// Nonzero scanline fill into a coverage grid (w x h, values 0..SS*SS).
function rasterize(contours, x0, y0, w, h) {
    const cov = new Uint16Array(w * h);
    const edges = [];
    for (const ct of contours) {
        for (let i = 0; i + 1 < ct.length; i++) {
            let a = ct[i], b = ct[i + 1];
            if (a.y === b.y) continue;
            const dir = a.y < b.y ? 1 : -1;
            if (a.y > b.y) { const t = a; a = b; b = t; }
            edges.push({ y0: a.y, y1: b.y, x: a.x, dxdy: (b.x - a.x) / (b.y - a.y), dir });
        }
    }
    const subH = h * SS, subW = w * SS;
    for (let sy = 0; sy < subH; sy++) {
        const yPix = y0 + (sy + 0.5) / SS;       // sample center in glyph space
        const xs = [];
        for (const e of edges) {
            if (yPix >= e.y0 && yPix < e.y1) {
                xs.push({ x: (e.x + (yPix - e.y0) * e.dxdy - x0) * SS, dir: e.dir });
            }
        }
        if (xs.length < 2) continue;
        xs.sort((p, q) => p.x - q.x);
        let wind = 0;
        for (let k = 0; k + 1 < xs.length; k++) {
            wind += xs[k].dir;
            if (wind === 0) continue;
            let xa = xs[k].x, xb = xs[k + 1].x;
            let start = Math.ceil(xa - 0.5), end = Math.ceil(xb - 0.5);
            if (start < 0) start = 0;
            if (end > subW) end = subW;
            const py = (sy / SS) | 0;
            for (let sx = start; sx < end; sx++) cov[py * w + ((sx / SS) | 0)]++;
        }
    }
    return cov;
}

/* ── Bezztratove zhusteni obrazku (2026-12-26, docs/audit/2026-12-26_vyuziti-flash.md) ──────────
 * Vstup i vystup popisuji TYTEZ pixely; setri se jen to, co se ukladalo dvakrat:
 *   1. tesny ramecek   -- krajni radky a sloupce samych nul se neukladaji (posune se ox/oy),
 *   2. slozeny znak    -- kdyz jsou VSECHNY nenulove pixely znaku B presne obsazene ve znaku G na temze
 *                         miste vuci peru a ucari, ulozi se u G jen zbytek G - B a odkaz `base` na B.
 *                         Kresli se B a pak zbytek; nenulove pixely se NIKDY neprekryvaji, takze zadny
 *                         pixel se nemicha dvakrat (jinak by okraje pismen ztmavly),
 *   3. spolecny bazen  -- stejny nebo vnoreny usek bajtu je ve flash jen jednou.
 * ⚠️ Dusledek bodu 3: ukazatel na obrazek uz NENI jedinecny pro znak -- dva znaky mohou zacinat na temze
 * bajtu s jinou sirkou. Kdokoli si obrazky pamatuje podle ukazatele (atlas DMA2D), musi mit v klici i w a h. */
const BASE_MAX = 255;        // `base` je uint8_t: 1..255 = poradi zakladniho znaku + 1, 0 = zadny
const CHAIN_MAX = 3;         // nejvys tolik dilu na znak (kresleni jde po retezu)
const MIN_BASE_PX = 6;       // zaklad s mene pixely nema smysl hledat
const MIN_GAIN = 4;          // slozeny znak musi usetrit aspon tolik bajtu

const pxKey = (x, y) => (y + 512) * 1024 + (x + 512);   // x od pera, y od ucari dolu

function inkOf(g) {
    const m = new Map();
    for (let y = 0; y < g.h; y++)
        for (let x = 0; x < g.w; x++) {
            const v = g.px[y * g.w + x];
            if (v) m.set(pxKey(g.ox + x, y - g.oy), v);
        }
    return m;
}

function boxOf(ink) {
    if (ink.size === 0) return { x0: 0, y0: 0, w: 0, h: 0 };
    let x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
    for (const k of ink.keys()) {
        const x = (k % 1024) - 512, y = Math.floor(k / 1024) - 512;
        if (x < x0) x0 = x; if (x > x1) x1 = x;
        if (y < y0) y0 = y; if (y > y1) y1 = y;
    }
    return { x0, y0, w: x1 - x0 + 1, h: y1 - y0 + 1 };
}

const boxBytes = (b) => (b.w * b.h + 1) >> 1;

// Balici format prim: bpp4, MSB prvni, radek za radkem bez zarovnani; cely obrazek doplnen na bajt.
function packInk(ink, b) {
    const out = Buffer.alloc(boxBytes(b));
    for (let i = 0; i < b.w * b.h; i++) {
        const v = ink.get(pxKey(b.x0 + (i % b.w), b.y0 + Math.floor(i / b.w))) || 0;
        out[i >> 1] |= (i & 1) ? v : (v << 4);
    }
    return out;
}

// Kratky spolecny retezec: vynecha useky obsazene v jinem a navazuje konec na zacatek (hladove).
function poolBytes(parts) {
    const uniq = [...new Map(parts.filter((p) => p.length).map((p) => [p.toString('hex'), p])).values()]
        .sort((a, b) => b.length - a.length || Buffer.compare(a, b));
    const keep = [];
    for (const u of uniq) if (!keep.some((k) => k.indexOf(u) >= 0)) keep.push(u);
    let pool = keep.length ? Buffer.from(keep.shift()) : Buffer.alloc(0);
    while (keep.length) {
        let best = 0, bi = 0;
        keep.forEach((u, i) => {
            for (let k = Math.min(u.length - 1, 64); k > best; k--)
                if (pool.subarray(pool.length - k).equals(u.subarray(0, k))) { best = k; bi = i; break; }
        });
        const u = keep.splice(bi, 1)[0];
        pool = Buffer.concat([pool, u.subarray(best)]);
    }
    return pool;
}

function pack(glyphs) {
    const ink = glyphs.map(inkOf);
    const order = glyphs.map((_, i) => i).sort((a, b) => ink[a].size - ink[b].size || a - b);
    const depth = new Array(glyphs.length).fill(1);
    const parts = new Array(glyphs.length);
    for (const i of order) {                             // zaklad ma vzdy mene pixelu -> zadny cyklus
        const full = boxOf(ink[i]);
        let best = { cost: boxBytes(full), base: -1, ink: ink[i], box: full };
        for (let j = 0; j < Math.min(glyphs.length, BASE_MAX); j++) {
            if (j === i || ink[j].size < MIN_BASE_PX || ink[j].size >= ink[i].size || depth[j] >= CHAIN_MAX) continue;
            let inside = true;
            for (const [k, v] of ink[j]) if (ink[i].get(k) !== v) { inside = false; break; }
            if (!inside) continue;
            const rest = new Map([...ink[i]].filter(([k]) => !ink[j].has(k)));
            const box = boxOf(rest), cost = boxBytes(box);
            if (cost < best.cost && cost + MIN_GAIN <= boxBytes(full)) best = { cost, base: j, ink: rest, box };
        }
        if (best.base >= 0) depth[i] = depth[best.base] + 1;
        parts[i] = best;
    }
    const data = parts.map((p) => packInk(p.ink, p.box));
    const pool = poolBytes(data);
    return {
        bytes: [...pool],
        glyphs: glyphs.map((g, i) => ({
            cp: g.cp, adv: g.adv, base: parts[i].base + 1,
            off: data[i].length ? pool.indexOf(data[i]) : 0,
            w: parts[i].box.w, h: parts[i].box.h, ox: parts[i].box.x0, oy: -parts[i].box.y0 + 0,
        })),
    };
}

const inRange = (v, lo, hi, what) => { if (!(v >= lo && v <= hi)) throw new Error(`${what} = ${v} mimo ${lo}..${hi}`); };

// Fallback TTFs tried (in order) when the primary font lacks a glyph — e.g.
// JetBrains Mono has no superscript-minus (U+207B), Inter has no ≡ (U+2261).
const FALLBACK_TTF = [MONO, SANS];

function buildFont([name, ttf, size, subset]) {
    const font = opentype.loadSync(path.join(TTF_DIR, ttf));
    const fallbacks = FALLBACK_TTF.filter((t) => t !== ttf)
        .map((t) => opentype.loadSync(path.join(TTF_DIR, t)));
    const chain = [font, ...fallbacks];
    const scale = size / font.unitsPerEm;
    const ascent = Math.round(font.ascender * scale);     // metrics from primary
    const descent = Math.round(-font.descender * scale);
    const lineHeight = ascent + descent;

    const cps = subset
        ? [...new Set([...subset].map((ch) => ch.codePointAt(0)))].sort((a, b) => a - b)
        : codepoints();
    const glyphs = [];
    for (const cp of cps) {
        // Resolve the glyph from the primary font, else a fallback TTF.
        let src = null, g = null;
        for (const cand of chain) {
            const cg = cand.charToGlyph(String.fromCodePoint(cp));
            if (cg && (cg.index !== 0 || cp === 0x20)) { src = cand; g = cg; break; }
        }
        if (!g) continue;
        const gScale = size / src.unitsPerEm;
        const adv = Math.round((g.advanceWidth || 0) * gScale);
        const gp = g.getPath(0, 0, size);
        const bb = gp.getBoundingBox();
        let w = 0, h = 0, ox = 0, oy = 0;
        const px = [];                                 // 4bitova kryti, radek za radkem
        const hasInk = isFinite(bb.x1) && (bb.x2 > bb.x1) && (bb.y2 > bb.y1);
        if (hasInk) {
            const gx0 = Math.floor(bb.x1), gy0 = Math.floor(bb.y1);
            const gx1 = Math.ceil(bb.x2), gy1 = Math.ceil(bb.y2);
            w = gx1 - gx0; h = gy1 - gy0; ox = gx0; oy = -gy0;
            const cov = rasterize(flatten(gp.commands), gx0, gy0, w, h);
            const maxv = SS * SS;
            for (let i = 0; i < w * h; i++) px.push(Math.round(cov[i] * 15 / maxv));
        }
        glyphs.push({ cp, w, h, ox, oy, adv, px });
    }
    const p = pack(glyphs);
    inRange(p.bytes.length, 0, 65536, name + ': bajtu obrazku (bitmap_offset je uint16_t)');
    for (const g of p.glyphs) {
        const id = `${name} U+${g.cp.toString(16)}`;
        inRange(g.cp, 0, 0xFFFF, id + ' codepoint'); inRange(g.off, 0, 65535, id + ' offset');
        inRange(g.w, 0, 255, id + ' w'); inRange(g.h, 0, 255, id + ' h');
        inRange(g.ox, -128, 127, id + ' ox'); inRange(g.oy, -128, 127, id + ' oy'); inRange(g.adv, 0, 255, id + ' advance');
    }
    return { name, glyphs: p.glyphs, bytes: p.bytes, lineHeight, ascent, descent };
}

function emit(f) {
    const sym = f.name;
    let s = `/* Auto-generated by tools/font_gen/gen_fonts.js. Do not edit. */\n`;
    s += `#include <prim/text.h>\n`;
    s += `#include <ui/fonts.h>   /* UI_API extern decl -> correct visibility */\n\n`;
    s += `static const uint8_t ${sym}_bmp[] = {\n`;
    for (let i = 0; i < f.bytes.length; i += 16) {
        s += '    ' + f.bytes.slice(i, i + 16).map((b) => '0x' + b.toString(16).padStart(2, '0')).join(', ') + ',\n';
    }
    if (f.bytes.length === 0) s += '    0x00\n';
    s += `};\n`;
    s += `_Static_assert(sizeof ${sym}_bmp <= 65536u, "bitmap_offset je uint16_t");\n\n`;
    s += `static const prim_glyph_t ${sym}_glyphs[] = {\n`;
    for (const g of f.glyphs) {
        s += `    {${g.cp}, ${g.off}, ${g.w}, ${g.h}, ${g.ox}, ${g.oy}, ${g.adv}, ${g.base}},\n`;
    }
    s += `};\n\n`;
    s += `const prim_font_t ${sym} = {\n`;
    s += `    .bitmap_data = ${sym}_bmp,\n`;
    s += `    .glyphs = ${sym}_glyphs,\n`;
    s += `    .glyph_count = ${f.glyphs.length},\n`;
    s += `    .line_height = ${f.lineHeight},\n`;
    s += `    .baseline = ${f.ascent},\n`;
    s += `    .ascent = ${f.ascent},\n`;
    s += `    .descent = ${f.descent},\n`;
    s += `    .bpp = ${BPP},\n`;
    s += `};\n`;
    return s;
}

fs.mkdirSync(OUT_DIR, { recursive: true });
let total = 0;
for (const spec of FONTS) {
    const f = buildFont(spec);
    fs.writeFileSync(path.join(OUT_DIR, spec[0] + '.c'), emit(f));
    const comp = f.glyphs.filter((g) => g.base).length;
    console.log(`${spec[0]}: ${f.glyphs.length} glyphs (${comp} slozenych), ${f.bytes.length} B obrazky + ${f.glyphs.length * 10} B tabulka`);
    total += f.bytes.length + f.glyphs.length * 10;
}
console.log(`celkem ${total} B`);
console.log('done.');
