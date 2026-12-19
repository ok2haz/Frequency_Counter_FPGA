/* Velky kmitocet a dvoukanal (karta MERENI, 2026-12-15) */
const harness = require('./spa_harness.js');
let bad = 0;
function check(c, m) { if (c) console.log('  ok     ' + m); else { console.log('  CHYBA  ' + m); bad++; } }
const o = harness(process.argv[2], `
  var r={};
  var s={freq_hz:10000000.0001,freq16_hz:9999999.9,channel:0,dual:1,running:true,signal_lost:false};
  window.bigDraw(s);
  r.a1=byId['bfA'].innerHTML; r.d1=byId['bDiff'].textContent;
  document.body.setAttribute('data-bm','2');
  var b=byId['segBig']; 
  window.bigDraw(s);
  r.d2=byId['bDiff'].textContent; r.b2=byId['bfB'].innerHTML;
  window.bigDraw({freq_hz:null,freq16_hz:null,channel:0,dual:0,running:true});
  r.na=byId['bfA'].getAttribute('data-na');
  return r;`);
check(/10/.test(o.a1) && o.a1.indexOf('Hz') >= 0, 'velke cislo kanalu A s jednotkou');
check(o.b2.indexOf('Hz') >= 0, 'kanal B vykreslen');
check(o.na === '1', 'bez dat -> data-na');
process.exit(bad ? 1 : 0);
