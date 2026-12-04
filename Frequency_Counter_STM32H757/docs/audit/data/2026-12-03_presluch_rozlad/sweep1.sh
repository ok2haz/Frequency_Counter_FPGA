cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# Kanal A sam (B vypnute), rozladeni od reference 0,2 / 0,5 / 5 / 10 Hz s korekci #369 (fpga lin ZAP),
# pak 0,5 / 2 / 5 Hz s korekci vypnutou. Rozhoduje: nelinearita TDC vuci fazi taktu (roste a nasyti se),
# chyba korekce (zavisi na lin), nebo vazba (klesa ~1/dF). 6 min na bod.
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-2500} -Cmds "$1"; }
OUT=noc_logs/ab_20261204_rozlad2
run() {  # $1 jmeno, $2 kmitocet CLK2, $3 lin on|off
  rm -rf $OUT/$1
  U "scpi SENS:FREQ:CHAN 0" > /dev/null
  U "fpga lin $3" > /dev/null
  U "gen 4 off" > /dev/null
  U "gen 2 $2" > /dev/null
  sleep 8
  echo "== $1 start $(date +%H:%M:%S)"
  U "gen" | grep -E "GEN CLK[24]"
  U "fpga lin" | grep -E "korekce"
  python -I tools/ab_night.py --hours 0.1 --warmup 0 --ip 10.0.0.107 --outdir $OUT/$1 > /dev/null 2>&1
  echo "== $1 hotovo $(date +%H:%M:%S)"
}
run jenA0_2Hz  10000000.241 on
run jenA0_5Hz  10000000.541 on
run jenA5Hz    10000005.041 on
run jenA10Hz   10000010.041 on
run jenA0_5Hz_lo 10000000.541 off
run jenA2Hz_lo   10000002.041 off
run jenA5Hz_lo   10000005.041 off
U "fpga lin on" > /dev/null
U "gen 2 10000000.041" > /dev/null
U "gen 4 10000000.041" > /dev/null
U "scpi SENS:FREQ:CHAN 0" > /dev/null
U "scpi SENS:FREQ:CHAN?" | tail -2
U "gen" | grep -E "GEN CLK[24]"
U "fpga lin" | grep -E "korekce"
U "status" | grep -E "teplot. rekal|TDC KAL"
date +%H:%M
