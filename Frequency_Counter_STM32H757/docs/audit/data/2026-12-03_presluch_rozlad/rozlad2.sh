cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# Doplnek rozlad.sh (2026-12-04): je dF = 1 Hz nejhorsi pripad stroboskop (odstup A->B obehne 100 ns za 1 s = 4 okna 0,25 s)?
# Kdyz ano, chyba okna zavisi na dF mod 4 Hz: 2 Hz = obeh za 2 okna (strida jako 1 Hz), 3 Hz ~ 1 Hz zrcadlove,
# 1,1 Hz = faze driftuje -> strida se zprumeruje. d1Hz znovu jako kontrola opakovatelnosti. Kazda konfigurace 30 min.
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-2500} -Cmds "$1"; }
OUT=noc_logs/ab_20261204_rozlad2
mkdir -p $OUT
U "scpi SENS:FREQ:CHAN?" | tail -2
U "status" | grep -E "teplot. rekal|TDC KAL"
run() {  # $1 jmeno, $2 povel CLK2, $3 povel CLK4
  U "gen 2 $2" > /dev/null
  U "gen 4 $3" > /dev/null
  sleep 8
  echo "== $1 start $(date +%H:%M:%S) $(date +%s)"
  U "gen" | grep -E "GEN CLK[24]"
  python -I tools/ab_night.py --hours 0.5 --warmup 0 --ip 10.0.0.107 --outdir $OUT/$1 > /dev/null 2>&1
  echo "== $1 hotovo $(date +%H:%M:%S) $(date +%s)"
}
run d1Hz    10000000.041 10000001.041
run d1_1Hz  10000000.041 10000001.141
run d2Hz    10000000.041 10000002.041
run d3Hz    10000000.041 10000003.041
U "gen 2 10000000.041" > /dev/null
U "gen 4 10000000.041" > /dev/null
U "gen" | grep -E "GEN CLK[24]"
U "status" | grep -E "teplot. rekal|TDC KAL|SEQ FPGA"
date +%H:%M
