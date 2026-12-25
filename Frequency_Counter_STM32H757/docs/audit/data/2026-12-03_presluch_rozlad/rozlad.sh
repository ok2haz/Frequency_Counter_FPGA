cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# Rozladeni A-B (#403, hypoteza z roviny 2026-12-03): kdyz A a B lezi daleko od sebe, odstup A->B projde v okne
# mnoho hodnot a presluch by se mel zprumerovat. A = 10 MHz + 41 mHz vzdy (nesoudelne s taktem), B = A + dF.
# Podlahy: A sam, B sam. Kazda konfigurace 30 min, bez flashe a bez power-cyklu (TDC cal #2 jako rovina).
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-2500} -Cmds "$1"; }
OUT=noc_logs/ab_20261203_rozlad
mkdir -p $OUT
U "fpga lin" | grep -E "plati"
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
run stejne  10000000.041 10000000.041
run jenA    10000000.041 off
run jenB    off          10000000.041
run d1Hz    10000000.041 10000001.041
run d10Hz   10000000.041 10000010.041
run d1kHz   10000000.041 10001000.041
run d100kHz 10000000.041 10100000.041
U "gen 2 10000000.041" > /dev/null
U "gen 4 10000000.041" > /dev/null
U "gen" | grep -E "GEN CLK[24]"
U "status" | grep -E "teplot. rekal|TDC KAL|SEQ FPGA"
date +%H:%M
