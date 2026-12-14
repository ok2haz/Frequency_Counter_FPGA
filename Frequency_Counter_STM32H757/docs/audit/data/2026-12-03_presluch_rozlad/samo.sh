cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# Kontrola k rozlad2: B samo na +2 Hz od 10 MHz melo sigma 176 ps (pri +0,041 Hz 15 ps). Je cast "presluchu A-B"
# ve skutecnosti zaznej signalu s referenci (100 MHz FPGA, stejny Si5356)? Kanal sam na +1/+3 Hz (B) a +1/+2 Hz (A), 6 min.
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-2500} -Cmds "$1"; }
OUT=noc_logs/ab_20261204_rozlad2
run() {  # $1 jmeno, $2 CHAN, $3 povel CLK2, $4 povel CLK4
  rm -rf $OUT/$1
  U "scpi SENS:FREQ:CHAN $2" > /dev/null
  U "gen 2 $3" > /dev/null
  U "gen 4 $4" > /dev/null
  sleep 8
  echo "== $1 start $(date +%H:%M:%S)"
  U "gen" | grep -E "GEN CLK[24]"
  python -I tools/ab_night.py --hours 0.1 --warmup 0 --ip 10.0.0.107 --outdir $OUT/$1 > /dev/null 2>&1
  echo "== $1 hotovo $(date +%H:%M:%S)"
}
run jenB1Hz 1 off          10000001.041
run jenB3Hz 1 off          10000003.041
run jenA1Hz 0 10000001.041 off
run jenA2Hz 0 10000002.041 off
U "gen 2 10000000.041" > /dev/null
U "gen 4 10000000.041" > /dev/null
U "scpi SENS:FREQ:CHAN 0" > /dev/null
U "scpi SENS:FREQ:CHAN?" | tail -2
U "gen" | grep -E "GEN CLK[24]"
U "status" | grep -E "teplot. rekal|TDC KAL"
date +%H:%M
