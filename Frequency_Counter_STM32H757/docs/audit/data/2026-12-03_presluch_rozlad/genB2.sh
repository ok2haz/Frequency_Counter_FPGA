cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# Kontrola k rozlad2: v d2Hz ma B stredni odchylku -14,6 mHz. Je to presluch, nebo generator neumi 10000002,041 Hz presne?
# B samo (A vypnute, CHAN B) na 10000002,041 Hz, 6 min; pak A zpet a CHAN A.
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-2500} -Cmds "$1"; }
OUT=noc_logs/ab_20261204_rozlad2
rm -rf $OUT/jenB2Hz
U "scpi SENS:FREQ:CHAN 1" | tail -2
U "gen 2 off" > /dev/null
U "gen 4 10000002.041" > /dev/null
sleep 8
echo "== jenB2Hz start $(date +%H:%M:%S)"
U "gen" | grep -E "GEN CLK[24]"
python -I tools/ab_night.py --hours 0.1 --warmup 0 --ip 10.0.0.107 --outdir $OUT/jenB2Hz > /dev/null 2>&1
echo "== jenB2Hz hotovo $(date +%H:%M:%S)"
U "gen 2 10000000.041" > /dev/null
U "gen 4 10000000.041" > /dev/null
U "scpi SENS:FREQ:CHAN 0" | tail -2
U "scpi SENS:FREQ:CHAN?" | tail -2
U "gen" | grep -E "GEN CLK[24]"
date +%H:%M
