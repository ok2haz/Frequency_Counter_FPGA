cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# Kanal A sam na ruznych nosnych, vsude rozladeni 0,1 ppm (konstantni zlomek nosne).
# Faze vuci 10 MHz referenci obiha u vsech ~1 Hz, faze vuci taktu 100 MHz ruzne.
# Chyba jen u nasobku/podilu 10 MHz (5/10/20) = vazba s 10 MHz referenci; vsude = generator/nosna.
# 6 min na bod, korekce #369 ZAP (nema vliv, overeno sweep1).
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-2500} -Cmds "$1"; }
OUT=noc_logs/ab_20261204_rozlad2
run() {  # $1 jmeno, $2 kmitocet CLK2
  rm -rf $OUT/$1
  U "scpi SENS:FREQ:CHAN 0" > /dev/null
  U "gen 4 off" > /dev/null
  U "gen 2 $2" > /dev/null
  sleep 8
  echo "== $1 start $(date +%H:%M:%S)"
  U "gen" | grep -E "GEN CLK[24]"
  python -I tools/ab_night.py --hours 0.1 --warmup 0 --ip 10.0.0.107 --outdir $OUT/$1 > /dev/null 2>&1
  echo "== $1 hotovo $(date +%H:%M:%S)"
}
run cA_5M     5000000.5
run cA_10M    10000001.0
run cA_12M5   12500001.25
run cA_20M    20000002.0
U "gen 2 10000000.041" > /dev/null
U "gen 4 10000000.041" > /dev/null
U "scpi SENS:FREQ:CHAN 0" > /dev/null
U "gen" | grep -E "GEN CLK[24]"
U "status" | grep -E "teplot. rekal|TDC KAL"
date +%H:%M
