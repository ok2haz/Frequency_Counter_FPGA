cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# Pockej 30 min na ustaleni externiho OCXO, pak pres noc (~9,6 h, konec pred 9:00) zaznamenej
# oba kanaly: A = cizi OCXO (~+3 Hz, nezavisly), B = nas generator +3 Hz (sdileny OCXO).
# Cil: ma nezavisly zdroj tyz deterministicky tvar chyby podle faze taktu jako nas gen (korekce #367/#369)?
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-2500} -Cmds "$1"; }
echo "== cekam 30 min na ustaleni $(date +%H:%M:%S)"
sleep 1800
echo "== konec cekani $(date +%H:%M:%S) - freq pred behem:"
for i in 1 2 3; do U "freq" 1500 | grep -iE "hz" | head -1; done
U "scpi SENS:FREQ:DUAL ON" > /dev/null
U "gen 2 off" > /dev/null                 # A = externi OCXO (fyzicky na vstupu)
U "gen 4 10000003.041" > /dev/null         # B = nas generator, +3 Hz
U "scpi SENS:FREQ:CHAN 0" > /dev/null
sleep 8
U "gen" | grep -E "GEN CLK[24]"
OUT=noc_logs/ab_20261204_extocxo_noc
rm -rf $OUT
echo "== zaznam start $(date +%H:%M:%S)"
python -I tools/ab_night.py --hours 9.6 --warmup 0 --ip 10.0.0.107 --outdir $OUT > /dev/null 2>&1
echo "== zaznam hotovo $(date +%H:%M:%S)"
U "status" | grep -E "teplot. rekal|TDC KAL|spike"
U "freq" 1500 | grep -iE "hz" | head -1
date +%H:%M
