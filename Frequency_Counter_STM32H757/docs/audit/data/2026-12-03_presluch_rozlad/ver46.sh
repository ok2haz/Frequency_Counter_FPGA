cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# #408 (v0.45.46): overeni doplneni dilu (A z udalosti mela dil 20 prazdny po kazde kalibraci TDC) + 6 min mereni s korekci.
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-3000} -Max ${3:-15000} -Cmds "$1"; }
K() { U "status" 4000 | grep -E "KOREKCE FAZE|TDC KALIBRACE"; }
LC() { U "$1" 45000 1200000 | grep -vE "^\s*$|s: znacek"; }
OUT=noc_logs/ab_20261205_ver46
echo "== 0) cekam na UartTask $(date +%H:%M:%S)"
for i in $(seq 1 60); do
  if U "version" 2000 3000 | grep -q "v0.45.46"; then break; fi
  sleep 10
done
sleep 20
U " " 1500 > /dev/null
U "version" 2000 | grep gpsdo-ui
U "gen 2 10000000.041;gen 4 10000000.041;scpi SENS:FREQ:DUAL ON;scpi SENS:FREQ:CHAN 0" > /dev/null; sleep 5
U "gen" | grep -E "GEN CLK[246]"; K
echo "== 1) fpga lin cal $(date +%H:%M:%S)"; LC "fpga lin cal"; K
echo "== 2) mereni s korekci 6 min $(date +%H:%M:%S)"
rm -rf $OUT/po
python -I tools/ab_night.py --hours 0.1 --warmup 0 --ip 10.0.0.107 --outdir $OUT/po > /dev/null 2>&1
K
U "gen" | grep -E "GEN CLK[246]"
echo "== hotovo $(date +%H:%M:%S)"
