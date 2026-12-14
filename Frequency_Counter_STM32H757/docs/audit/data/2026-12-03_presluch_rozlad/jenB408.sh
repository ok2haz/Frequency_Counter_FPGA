cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# #367/#404: zbytek chyby okna kanalu B s korekci (72-86 ps) = presluch z A? 6 min B samotneho (CLK2 vyp, CHAN B, tytez
# tabulky v0.45.46, CLK4 se NEPREPISUJE). Pak CLK2 zpet a CHAN A. Vypnuty vystup CLK2 nic nemeni na tabulkach (po kanalech).
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-2500} -Max ${3:-15000} -Cmds "$1"; }
OUT=noc_logs/ab_20261205_ver46
rm -rf $OUT/jenB
U "scpi SENS:FREQ:CHAN 1" > /dev/null
U "gen 2 off" > /dev/null
sleep 8
U "gen" | grep -E "GEN CLK[24]"
U "status" 4000 | grep -E "KOREKCE FAZE"
echo "== jenB start $(date +%H:%M:%S)"
python -I tools/ab_night.py --hours 0.1 --warmup 0 --ip 10.0.0.107 --outdir $OUT/jenB > /dev/null 2>&1
echo "== jenB hotovo $(date +%H:%M:%S)"
U "gen 2 10000000.041" > /dev/null
U "scpi SENS:FREQ:CHAN 0" > /dev/null
sleep 5
U "gen" | grep -E "GEN CLK[24]"
U "status" 4000 | grep -E "KOREKCE FAZE"
python -I docs/audit/data/2026-12-03_presluch_rozlad/r_sigma.py $OUT/jenB
echo "== hotovo $(date +%H:%M:%S)"
