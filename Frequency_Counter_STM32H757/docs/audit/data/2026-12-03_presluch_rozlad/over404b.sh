cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# Opakovani kroku 2-6 overeni #404 (over404.sh selhal: uartq.ps1 ma tvrdy strop -Max 15000 ms na prikaz, `fpga lin cal`
# bezi ~10 min -> skript jel dal a dalsi prikazy sly do zaneprazdneneho UartTasku, fronta RX 64 B).
# Krok 1 (bez korekce) z over404.sh plati: noc_logs/ab_20261205_over404/pred.
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-3000} -Max ${3:-15000} -Cmds "$1"; }
K() { U "status" 4000 | grep -E "KOREKCE FAZE|TDC KALIBRACE"; U "fpga lin" | grep -E "linearita|plati A"; }
LC() { U "$1" 45000 1200000 | grep -vE "^\s*$|s: znacek"; }   # sber: ticho az 30 s mezi vypisy, celkem az ~11 min
OUT=noc_logs/ab_20261205_over404
echo "== 0) cekam, az UartTask odpovida $(date +%H:%M:%S)"
for i in $(seq 1 60); do
  if U "version" 2000 3000 | grep -q "gpsdo-ui"; then break; fi
  sleep 20
done
sleep 15                                  # dobehnou prikazy z fronty (tdc cal ~1 s)
U " " 1500 > /dev/null                    # prazdny radek: smaze pripadny useknuty zbytek ve vstupnim bufferu
U "version" 2000 | grep gpsdo-ui
echo "== stav po frontě $(date +%H:%M:%S)"; U "gen" | grep -E "GEN CLK[246]"; K
U "gen 2 10000000.041;gen 4 10000000.041;scpi SENS:FREQ:DUAL ON;scpi SENS:FREQ:CHAN 0" > /dev/null; sleep 5
U "gen" | grep -E "GEN CLK[246]"
echo "== 2) fpga lin cal $(date +%H:%M:%S)"; LC "fpga lin cal"; K
echo "== 3) s korekci $(date +%H:%M:%S)"
rm -rf $OUT/po
python -I tools/ab_night.py --hours 0.1 --warmup 0 --ip 10.0.0.107 --outdir $OUT/po > /dev/null 2>&1
echo "== 4) tdc cal $(date +%H:%M:%S)"; U "tdc cal" 5000 20000 | tail -3; K
echo "== 5) L-0325: CLK4 vyp, sber jen A (keep) $(date +%H:%M:%S)"
U "gen 4 off" > /dev/null; sleep 4
LC "fpga lin cal 300 keep"; K
echo "== 6) CLK4 zpet, zaverecny sber $(date +%H:%M:%S)"
U "gen 4 10000000.041" > /dev/null; sleep 4
LC "fpga lin cal"; K
U "gen" | grep -E "GEN CLK[246]"
echo "== hotovo $(date +%H:%M:%S)"
