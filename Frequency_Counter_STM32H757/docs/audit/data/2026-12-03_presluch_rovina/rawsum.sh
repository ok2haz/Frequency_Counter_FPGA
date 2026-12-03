cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-3000} -Cmds "$1"; }
R() { for i in $(seq 1 $2); do U "fpga raw $1" | grep -oE "sigma [0-9.]+ ps" | sed "s/^/$3 $1 /"; done; }
# 1) oba vystupy zap (B = A = .041)
R a 12 oba; R b 12 oba
# 2) jen A (CLK4 vyp)
U "gen 4 off" > /dev/null; sleep 3; R a 12 jenA
U "gen 4 10000000.041" > /dev/null
# 3) jen B (CLK2 vyp)
U "gen 2 off" > /dev/null; sleep 3; R b 12 jenB
U "gen 2 10000000.041" > /dev/null; sleep 2
U "gen" | grep -E "GEN CLK[24]"
