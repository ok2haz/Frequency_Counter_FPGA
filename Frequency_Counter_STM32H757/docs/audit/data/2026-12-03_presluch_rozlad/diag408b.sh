cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# #408 (v0.45.45): 1) overeni opravy -- tabulka B z udalosti ma projit; 2) zopakovani ranni sekvence over404b.sh
# (mereni ab_night, tdc cal, sber `keep` s CLK4 vyp, sber), ve ktere tabulka A ze segmentu 2x skoncila "nejmene v dilu 0".
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-3000} -Max ${3:-15000} -Cmds "$1"; }
K() { U "status" 4000 | grep -E "KOREKCE FAZE|TDC KALIBRACE"; }
LC() { U "$1" 45000 1200000 | grep -vE "^\s*$|s: znacek"; }
OUT=noc_logs/ab_20261205_diag408
echo "== 0) cekam na UartTask $(date +%H:%M:%S)"
for i in $(seq 1 60); do
  if U "version" 2000 3000 | grep -q "v0.45.45"; then break; fi
  sleep 10
done
sleep 20
U " " 1500 > /dev/null
U "version" 2000 | grep gpsdo-ui
U "gen 2 10000000.041;gen 4 10000000.041;scpi SENS:FREQ:DUAL ON;scpi SENS:FREQ:CHAN 0" > /dev/null; sleep 5
U "gen" | grep -E "GEN CLK[246]"; K
echo "== 1) fpga lin cal (overeni B z udalosti) $(date +%H:%M:%S)"; LC "fpga lin cal"; K
echo "== 2) mereni ab_night 6 min $(date +%H:%M:%S)"
rm -rf $OUT/po
python -I tools/ab_night.py --hours 0.1 --warmup 0 --ip 10.0.0.107 --outdir $OUT/po > /dev/null 2>&1
echo "== 3) tdc cal $(date +%H:%M:%S)"; U "tdc cal" 5000 20000 | tail -1; K
echo "== 4) CLK4 vyp, sber jen A (keep) $(date +%H:%M:%S)"
U "gen 4 off" > /dev/null; sleep 4
LC "fpga lin cal 300 keep"; K
echo "== 5) CLK4 zpet, sber $(date +%H:%M:%S)"
U "gen 4 10000000.041" > /dev/null; sleep 4
LC "fpga lin cal"; K
U "fpga v3" | grep -E "X0 proti|mezer"
U "gen" | grep -E "GEN CLK[246]"
echo "== hotovo $(date +%H:%M:%S)"
