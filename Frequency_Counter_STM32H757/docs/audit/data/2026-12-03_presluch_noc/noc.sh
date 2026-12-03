cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# Nocni mapa presluchu podle odstupu A-B: B o 1 mHz vys nez A -> odstup se posouva ~0,1 ns/s,
# cela perioda 100 ns za ~1000 s; 10 x 1 h, mezi hodinami kotva odstupu `fpga ab`.
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-2500} -Cmds "$1"; }
OUT=noc_logs/ab_20261202_v43_noc
mkdir -p $OUT
ABD() { U "fpga ab on" > /dev/null; sleep 8; echo "kotva $(date +%s.%N) $(U 'fpga ab' 3000 | grep -E '^  intervalu')"; U "fpga ab off" > /dev/null; }
U "gen 2 10000000.041" > /dev/null
U "gen 4 10000000.042" > /dev/null
sleep 5
U "gen" | grep -E "GEN CLK|MS:"
U "fpga lin" | grep -E "plati"
for k in 1 2 3 4 5 6 7 8 9 10; do
  ABD; sleep 10; ABD
  echo "== hodina $k start $(date +%H:%M:%S) $(date +%s)"
  python -I tools/ab_night.py --hours 1.0 --warmup 0 --ip 10.0.0.107 --outdir $OUT/h$k > /dev/null 2>&1
  echo "== hodina $k hotovo $(date +%H:%M:%S)"
done
ABD
U "gen 4 10000000.041" > /dev/null
U "status" | grep -E "teplot. rekal|TDC KAL|SEQ FPGA"
U "fpga lin" | grep -E "plati"
date +%H:%M
