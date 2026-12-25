cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# #406 (v0.45.47): varovani ZAZNEJ S REFERENCI. CLK2 (kanal A) postupne 10 MHz + 0,041 / 1 / 5 / 20 Hz, pak 5 MHz + 0,5 Hz
# (2f = 10 MHz + 1 Hz), pak 12,5 MHz (nevazany) a zpet 10 000 000,041 Hz. Ocekavano: POZOR jen u 1, 5 Hz a 5 MHz + 0,5 Hz.
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-2500} -Max ${3:-15000} -Cmds "$1"; }
echo "== 0) cekam na UartTask $(date +%H:%M:%S)"
for i in $(seq 1 60); do
  if U "version" 2000 3000 | grep -q "v0.45.47"; then break; fi
  sleep 10
done
sleep 20
U " " 1500 > /dev/null
U "version" 2000 | grep gpsdo-ui
U "scpi SENS:FREQ:DUAL ON;scpi SENS:FREQ:CHAN 0;gen 4 10000000.041" > /dev/null
for F in 10000000.041 10000001 10000005 10000020 5000000.5 12500000 10000000.041; do
  U "gen 2 $F" > /dev/null; sleep 8
  echo "== CLK2 $F Hz $(date +%H:%M:%S)"
  U "status" 4000 | grep -E "ZAZNEJ S REFERENCI|VAROVANI"
done
U "gen" | grep -E "GEN CLK[246]"
echo "== hotovo $(date +%H:%M:%S)"
