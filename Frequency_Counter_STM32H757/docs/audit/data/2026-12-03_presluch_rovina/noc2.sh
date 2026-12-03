cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# Noc 2: rovina (faze A vuci taktu x odstup A-B). Krok mHz + okno 0,25 s => vsechny stavy lezi na mrizce 0,025 ns
# a jedna dvojice kmitoctu da nejvys 4000 stavu (cara v rovine). Proto 5 dvojic s ruznym sklonem (kA = 41,43,47,53,37 mHz,
# kB = kA + 1 -> odstup vzdy -0,1 ns/s pres celych 100 ns), kazda 2x po 1 h (hodiny 1-5 a 6-10 = opakovatelnost).
# Kotvy: `fpga ab` (odstup) a `fpga ev` (cas hran na ose FPGA -> faze A vuci taktu).
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-2500} -Cmds "$1"; }
OUT=noc_logs/ab_20261203_rovina
mkdir -p $OUT
ABD() { U "fpga ab on" > /dev/null; sleep 8; echo "kotva $(date +%s.%N) $(U 'fpga ab' 3000 | grep -E '^  intervalu')"; U "fpga ab off" > /dev/null; }
EVD() { U "fpga ev on" > /dev/null; sleep 3; echo "ev $(date +%s.%N)"; U "fpga ev 40" 4000 | sed 's/^/  ev| /'; U "fpga ev off" > /dev/null; }
U "fpga lin" | grep -E "plati"
for k in 1 2 3 4 5 6 7 8 9 10; do
  case $(( (k - 1) % 5 )) in 0) KA=41;; 1) KA=43;; 2) KA=47;; 3) KA=53;; 4) KA=37;; esac
  KB=$((KA + 1))
  U "gen 2 10000000.0$KA" > /dev/null
  U "gen 4 10000000.0$KB" > /dev/null
  sleep 5
  echo "== konfig $k kA $KA kB $KB"
  U "gen" | grep -E "GEN CLK[24]"
  ABD; EVD; ABD
  echo "== hodina $k start $(date +%H:%M:%S) $(date +%s)"
  python -I tools/ab_night.py --hours 1.0 --warmup 0 --ip 10.0.0.107 --outdir $OUT/h$k > /dev/null 2>&1
  echo "== hodina $k hotovo $(date +%H:%M:%S) $(date +%s)"
  ABD; EVD
done
U "gen 2 10000000.041" > /dev/null
U "gen 4 10000000.041" > /dev/null
U "status" | grep -E "teplot. rekal|TDC KAL|SEQ FPGA"
U "fpga lin" | grep -E "plati"
date +%H:%M
