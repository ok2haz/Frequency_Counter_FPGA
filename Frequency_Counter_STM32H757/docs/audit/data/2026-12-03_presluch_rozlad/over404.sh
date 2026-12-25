cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# Overeni #404 / L-0325 na desce (v0.45.43, po power-cyklu). Zapojeni CLK_2 -> A, CLK_4 -> B, oba 10 000 000,041 Hz.
# 1) 6 min bez korekce  2) fpga lin cal (zapne sam)  3) 6 min s korekci  4) tdc cal -> NEPLATNA
# 5) L-0325: CLK4 vyp, sber jen A (keep) -> A plati, B musi zustat NEPLATNA  6) CLK4 zpet, zaverecny plny sber.
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-3000} -Cmds "$1"; }
K() { U "status" 4000 | grep -E "KOREKCE FAZE|TDC KALIBRACE"; U "fpga lin" | grep -E "linearita|plati A"; }
OUT=noc_logs/ab_20261205_over404
rm -rf $OUT
U "scpi SENS:FREQ:DUAL ON;scpi SENS:FREQ:CHAN 0" > /dev/null
echo "== 1) bez korekce $(date +%H:%M:%S)"; K
python -I tools/ab_night.py --hours 0.1 --warmup 0 --ip 10.0.0.107 --outdir $OUT/pred > /dev/null 2>&1
echo "== 2) fpga lin cal $(date +%H:%M:%S)"
U "fpga lin cal" 45000 | grep -vE "^\s*$|s: znacek"
K
echo "== 3) s korekci $(date +%H:%M:%S)"
python -I tools/ab_night.py --hours 0.1 --warmup 0 --ip 10.0.0.107 --outdir $OUT/po > /dev/null 2>&1
echo "== 4) tdc cal $(date +%H:%M:%S)"
U "tdc cal" 5000 | tail -2
K
echo "== 5) L-0325: CLK4 vyp, sber jen A (keep) $(date +%H:%M:%S)"
U "gen 4 off" > /dev/null; sleep 4
U "fpga lin cal 300 keep" 45000 | grep -vE "^\s*$|s: znacek"
K
echo "== 6) CLK4 zpet, zaverecny sber $(date +%H:%M:%S)"
U "gen 4 10000000.041" > /dev/null; sleep 4
U "fpga lin cal" 45000 | grep -vE "^\s*$|s: znacek"
K
U "gen" | grep -E "GEN CLK[246]"
echo "== hotovo $(date +%H:%M:%S)"
