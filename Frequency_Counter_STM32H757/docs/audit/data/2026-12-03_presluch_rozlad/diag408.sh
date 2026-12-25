cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# #408: diagnostika sberu `fpga lin cal` (v0.45.44) -- skoky odchylky a obsazeni dilu u odmitnute tabulky.
# 1) sber po startu (TDC z bootu), 2) `tdc cal` + sber (2026-12-05: tabulka A ze segmentu po tdc cal 2x "nejmene v dilu 0").
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-3000} -Max ${3:-15000} -Cmds "$1"; }
K() { U "status" 4000 | grep -E "KOREKCE FAZE|TDC KALIBRACE"; }
LC() { U "$1" 45000 1200000 | grep -vE "^\s*$|s: znacek"; }
echo "== 0) cekam na UartTask $(date +%H:%M:%S)"
for i in $(seq 1 60); do
  if U "version" 2000 3000 | grep -q "v0.45.44"; then break; fi
  sleep 10
done
sleep 20
U " " 1500 > /dev/null
U "version" 2000 | grep gpsdo-ui
U "scpi SENS:FREQ:DUAL ON;scpi SENS:FREQ:CHAN 0" > /dev/null
U "gen" | grep -E "GEN CLK[246]"; K
U "fpga v3" | grep -E "X0 proti|mezer"
echo "== 1) fpga lin cal po startu $(date +%H:%M:%S)"; LC "fpga lin cal"; K
echo "== 2) tdc cal $(date +%H:%M:%S)"; U "tdc cal" 5000 20000 | tail -2; K
echo "== 3) fpga lin cal po tdc cal $(date +%H:%M:%S)"; LC "fpga lin cal"; K
U "fpga v3" | grep -E "X0 proti|mezer"
U "gen 2 10000000.041;gen 4 10000000.041" > /dev/null; sleep 5
U "gen" | grep -E "GEN CLK[246]"
echo "== hotovo $(date +%H:%M:%S)"
