/* Analyzator modulace (#461): modEval nad znamymi prubehy. */
const fs = require('fs');
const src = fs.readFileSync(process.argv[2], 'utf8');
let bad = 0;
function check(cond, msg) { if (cond) console.log('  ok     ' + msg); else { console.log('  CHYBA  ' + msg); bad++; } }
const i0 = src.indexOf('function modEval(');
let d = 0, j = src.indexOf('{', i0);
for (; j < src.length; j++) { if (src[j] === '{') d++; else if (src[j] === '}') { d--; if (!d) break; } }
eval(src.slice(i0, j + 1));
let seed = 3; const rnd = () => { seed = (seed * 16807) % 2147483647; return seed / 2147483647 - 0.5; };
let v = []; for (let i = 0; i < 600; i++) v.push(500 * Math.sin(2 * Math.PI * 2 * i * 0.025) + rnd());
let r = modEval(v, 0.025);
check(r.peak && Math.abs(r.peak.f - 2) < 0.07 && Math.abs(r.peak.a - 500) < 5, 'ton 2 Hz, amplituda 500');
check(Math.abs(r.dev - 500) < 2 && Math.abs(r.sd - 500 / Math.SQRT2) < 2, 'zdvih a efektivni odchylka');
v = []; for (let i = 0; i < 600; i++) v.push((i < 200 ? 0 : 1000 * (1 - Math.exp(-(i - 200) / 20))) + rnd());
r = modEval(v, 0.025);
check(r.settle !== null && r.settle > 1.5 && r.settle < 2.5, 'ustaleni exponenciely (2 % za ~3,9 tau = 2 s)');
v = []; for (let i = 0; i < 600; i++) v.push(rnd());
r = modEval(v, 0.025);
check(r.peak === null && r.settle === null && r.step === 0, 'sum: zadny ton ani skok');
v = []; let prev = 0; for (let i = 0; i < 600; i++) { const x = rnd(); v.push(x - prev); prev = x; }
check(modEval(v, 0.025).peak === null, 'modry sum (rozdily bileho fazoveho) neni ton u horni meze');
check(modEval([1, 2, 3], 0.025) === null, 'malo dat');
process.exit(bad ? 1 : 0);
