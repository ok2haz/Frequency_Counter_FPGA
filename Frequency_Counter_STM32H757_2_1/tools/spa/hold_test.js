/* Kalkulator holdoveru + filtr chyb (2026-12-15): matematika x(t) = x0 + y0 t + D t^2 / 2 proti rucnimu vypoctu. */
const harness = require('./spa_harness.js');
let bad = 0;
function check(c, m) { if (c) console.log('  ok     ' + m); else { console.log('  CHYBA  ' + m); bad++; } }
const o = harness(process.argv[2], `
  var h=window.holdCalc, r={};
  r.a=h(1,0,0,1000);            /* 1 ppb, bez starnuti: 1 us za 1000 s */
  r.b=h(0,1,0,1000);            /* jen starnuti 1 ppb/den: t = sqrt(2 L / D) */
  r.c=h(0,0,0,1000);            /* nic se nerozbiha */
  r.d=h(1,0,2000,1000);         /* faze uz nad limitem */
  r.e=h(1,1,0,1000);            /* soucet obou clenu */
  return r;`);
check(Math.abs(o.a - 1000) < 1e-6, '1 ppb -> 1 us za 1000 s (je ' + o.a + ')');
const b = Math.sqrt(2 * 1e-6 / (1e-9 / 86400));
check(Math.abs(o.b - b) / b < 1e-9, 'jen starnuti (je ' + o.b + ', ma byt ' + b + ')');
check(o.c === Infinity, 'nulova odchylka i starnuti = bez omezeni');
check(o.d === 0, 'faze nad limitem = 0 s');
const D = 1e-9 / 86400, e = (-1e-9 + Math.sqrt(1e-18 + 2 * D * 1e-6)) / D;
check(Math.abs(o.e - e) / e < 1e-9 && o.e < o.a && o.e < o.b, 'soucet je kratsi nez kazdy clen zvlast');
process.exit(bad ? 1 : 0);
