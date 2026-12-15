/* Karta STAV PRISTROJE (faze 3, 2026-12-15): skore zdravi, duvody a udalosti. Spousti CELOU SPA nad atrapou DOM
 * (spa_harness.js) a vola healthDraw() se stavy jako z /api/state. */
const harness = require('./spa_harness.js');
let bad = 0;
function check(c, m) { if (c) console.log('  ok     ' + m); else { console.log('  CHYBA  ' + m); bad++; } }

const body = `
  var out={};
  var ok={spi_ok:true,signal_lost:false,running:true,sim:false,warmup:false,sys_level:0,selftest:1,tdc_lvl_a:0,tdc_lvl_b:0,
          gpsdo:{state:'LOCK',why:0},gps:{fix_mode:3,num_sat:9},ref_ppb_x100:40};
  window.healthDraw(ok);
  out.scOk=byId['hSc'].textContent; out.liOk=byId['hLi'].innerHTML;
  var bd=JSON.parse(JSON.stringify(ok)); bd.spi_ok=false; bd.gpsdo.state='HOLD'; bd.tdc_lvl_a=2; bd.gps.fix_mode=1;
  window.healthDraw(bd);
  out.scBad=byId['hSc'].textContent; out.lvBad=byId['hSc'].getAttribute('data-l'); out.liBad=byId['hLi'].innerHTML; out.ev=byId['hEv'].innerHTML;
  out.ageTxt=byId['hAge'].textContent;
  return out;
`;
const o = harness(process.argv[2], body);
check(String(o.scOk) === '100', 'zdravy stav = 100 (je ' + o.scOk + ')');
check(o.liOk.indexOf('Vse v poradku') >= 0, 'zdravy stav: "Vse v poradku"');
check(String(o.lvBad) === '2', 'chyby -> uroven 2 (je ' + o.lvBad + ')');
check(+o.scBad < 50, 'skore pri 3 zavaznych duvodech < 50 (je ' + o.scBad + ')');
check(o.liBad.indexOf('FPGA') >= 0 && o.liBad.indexOf('Holdover') >= 0 && o.liBad.indexOf('TDC') >= 0 && o.liBad.indexOf('3D') >= 0, 'duvody vyjmenovany');
check(o.ev.indexOf('FPGA linka DOWN') >= 0 && o.ev.indexOf('HOLD') >= 0, 'zmeny stavu zapsany jako udalosti');
check(o.ageTxt.indexOf('HOLD') >= 0 && o.ageTxt.indexOf('0.40 ppb') >= 0, 'zahlavi ukazuje stav smycky a nejistotu reference (' + o.ageTxt + ')');
process.exit(bad ? 1 : 0);
