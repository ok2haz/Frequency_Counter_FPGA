cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# 2026-12-05: diferencialni test novy modul Tang Nano proti staremu (stary = xt367.out R27, tdchist_v0.45.47.out, tdchist_pc47.out,
# jenB408.out). Tentyz bitstream (raw5@6), tytez generatory, tentyz skript xt367.sh (FPGA se nenahrava = skip).
D=docs/audit/data/2026-12-03_presluch_rozlad
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-3000} -Max ${3:-15000} -Cmds "$1"; }
U "tdc hist" 4000 60000 > $D/tdchist_novy.out
python -I $D/r_tdccmp.py stary1=$D/tdchist_v0.45.47.out stary2=$D/tdchist_pc47.out novy=$D/tdchist_novy.out
bash $D/xt367.sh NOVY skip
U "gpsdo pps 64" 4000 > $D/pps_novy.out
echo "== diff hotovo $(date +%H:%M:%S)"
