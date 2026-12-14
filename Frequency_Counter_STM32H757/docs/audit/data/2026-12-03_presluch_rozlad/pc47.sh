cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# Overeni v0.45.44-47 PO POWER-CYKLU (pravidlo 4b): status, selftest, `fpga lin cal` (#408), KOREKCE FAZE (#404), ZAZNEJ (#406),
# 6 min mereni s korekci (sigma okna A/B).
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-3000} -Max ${3:-15000} -Cmds "$1"; }
K() { U "status" 4000 | grep -E "KOREKCE FAZE|ZAZNEJ|TDC KALIBRACE|VAROVANI"; }
LC() { U "$1" 45000 1200000 | grep -vE "^\s*$|s: znacek"; }
OUT=noc_logs/ab_20261205_pc47
echo "== 0) po power-cyklu $(date +%H:%M:%S)"
U "status" 4000 | grep -E "RUNNING|Reset:|CM4|DISPLEJ|I2C4:|FPGA BUILD|KOREKCE FAZE|ZAZNEJ|VAROVANI"
U "selftest" 6000 | grep -E "SELFTEST"
U "fpga v3 test" 4000 | grep -iE "selftest"
U "gen" | grep -E "GEN CLK[246]"
U "gen 2 10000000.041;gen 4 10000000.041;scpi SENS:FREQ:DUAL ON;scpi SENS:FREQ:CHAN 0" > /dev/null; sleep 5
echo "== 1) fpga lin cal $(date +%H:%M:%S)"; LC "fpga lin cal"; K
echo "== 2) mereni s korekci 6 min $(date +%H:%M:%S)"
rm -rf $OUT/po
python -I tools/ab_night.py --hours 0.1 --warmup 0 --ip 10.0.0.107 --outdir $OUT/po > /dev/null 2>&1
python -I docs/audit/data/2026-12-03_presluch_rozlad/r_sigma.py $OUT/po
K
U "gen" | grep -E "GEN CLK[246]"
echo "== hotovo $(date +%H:%M:%S)"
