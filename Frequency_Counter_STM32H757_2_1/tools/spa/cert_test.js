/* Kalibracni list (#462): vypocet certEval nad znamymi daty. */
const fs = require('fs');
const src = fs.readFileSync(process.argv[2], 'utf8');
let bad = 0;
function check(cond, msg) { if (cond) console.log('  ok     ' + msg); else { console.log('  CHYBA  ' + msg); bad++; } }
function grab(name) {
  const i = src.indexOf('function ' + name + '(');
  if (i < 0) return '';
  let d = 0, j = src.indexOf('{', i);
  for (; j < src.length; j++) { if (src[j] === '{') d++; else if (src[j] === '}') { d--; if (!d) break; } }
  return src.slice(i, j + 1);
}
eval(['mGrid', 'adev', 'mdev', 'certEval', 'certFlags'].map(grab).join('\n'));
let seed = 1; const rnd = () => { let s = 0; for (let i = 0; i < 12; i++) { seed = (seed * 16807) % 2147483647; s += seed / 2147483647; } return s - 6; };
const N = 2400, f = [];
for (let i = 0; i < N; i++) f.push(1e7 * (1 + 2e-9 + 1e-10 * rnd()));
let r = certEval({ f: f, t0: 1000, t1: 1000 + (N - 1) * 0.25, miss: 0, nom: 0, uref_ppb: 0.1, tdc_ps: 105 });
check(r.nom === 1e7 && Math.abs(r.off - 2e-9) < 2e-11, 'odchylka 2e-9 od zaokrouhlene jmenovite hodnoty');
check(Math.abs(r.tau0 - 0.25) < 1e-6 && Math.abs(r.T - 600) < 1e-3, 'tau0 a doba');
check(Math.abs(r.adev[0].sig - 1e-10) < 1e-11, 'ADEV(tau0) bileho FM = sigma vzorku');
check(!r.drift_ok, 'bez driftu neni prukazny');
check(Math.abs(r.uref - 1e-10) < 1e-16 && Math.abs(r.U - 2 * r.uc) < 1e-20 && r.uc >= r.uref, 'rozpocet nejistoty');
const g = f.map((v, i) => v + 1e7 * 2e-12 * i);
r = certEval({ f: g, t0: 0, t1: (N - 1) * 0.25, miss: 0, nom: 1e7, uref_ppb: 0.1 });
check(r.drift_ok && Math.abs(r.drift_h - 2e-12 * 4 * 3600) < 3e-9, 'linearni drift nalezen');
const F = {};
certFlags({ gpsdo: { state: 'HOLD' }, selftest: 1, ref_meas: 1 }, F);
check(Object.keys(F).length === 1, 'HOLD = vyhrada');
check(certEval({ f: f.slice(0, 5), t0: 0, t1: 1, miss: 0 }) === null, 'malo dat = zadny list');
process.exit(bad ? 1 : 0);
