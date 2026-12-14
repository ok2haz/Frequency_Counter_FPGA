cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# Doplnek rozlad.sh: konfigurace jenB dala prazdny ab.csv - pri vypnutem A (= kanal CHAN) zaznam nevznikne.
# Proto jenB znovu s CHAN B (primarni kanal je pak fyzicky B, `channel` = 1), pak CHAN zpet na A.
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-2500} -Cmds "$1"; }
OUT=noc_logs/ab_20261203_rozlad
rm -rf $OUT/jenB
U "scpi SENS:FREQ:CHAN 1" | tail -2
U "gen 2 off" > /dev/null
U "gen 4 10000000.041" > /dev/null
sleep 8
echo "== jenB start $(date +%H:%M:%S) $(date +%s)"
U "gen" | grep -E "GEN CLK[24]"
python -I tools/ab_night.py --hours 0.5 --warmup 0 --ip 10.0.0.107 --outdir $OUT/jenB > /dev/null 2>&1
echo "== jenB hotovo $(date +%H:%M:%S) $(date +%s)"
U "gen 2 10000000.041" > /dev/null
U "scpi SENS:FREQ:CHAN 0" | tail -2
U "scpi SENS:FREQ:CHAN?" | tail -2
U "gen" | grep -E "GEN CLK[24]"
date +%H:%M
