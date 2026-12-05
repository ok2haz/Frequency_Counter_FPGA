cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# #367 (2026-12-05): presluch A <-> B podle polohy retezu B na cipu. Pouziti: bash xt367.sh <stitek> <bitstream.fs | flash>
#   flash = rekonfigurace z flash FPGA (op 1, beze zmeny flash), jinak jen do SRAM (op 2) -- po power-cyklu se vrati obraz z flash.
# Etapy (po `fpga lin cal`, korekce ZAP, DUAL ON): AB (A,B 10 MHz +0,041 Hz, pevny odstup), ROT (B +0,113 Hz = vzajemna faze
# se toci), Aoff (CLK2 vyp, B samotne), Boff (CLK4 vyp, A samotne). Kazda 5 min, sigma okna r_sigma.py.
LBL=$1; FS=$2
D=docs/audit/data/2026-12-03_presluch_rozlad
OUT=noc_logs/xt367_$LBL
PROG='C:\Gowin\Gowin_V1.9.12_x64\Programmer\bin\programmer_cli.exe'
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-3000} -Max ${3:-15000} -Cmds "$1"; }
ST() { U "status" 4000 | grep -E "FPGA BUILD|SPI ERR|KOREKCE FAZE|GPSDO:|1PPS"; }
M() { rm -rf $OUT/$1; python -I tools/ab_night.py --hours 0.083 --warmup 0 --ip 10.0.0.107 --outdir $OUT/$1 > /dev/null 2>&1
      echo "-- $1"; python -I $D/r_sigma.py $OUT/$1; }
echo "== $LBL: nahrani $(date +%H:%M:%S)"
# POZOR: programmer_cli z ulohy na pozadi kabel neotevre (skonci za ~0,2 s bez nahrani) -> nahrat v popredi, pak FS=skip
if [ "$FS" = "skip" ]; then
  echo "nahrani preskoceno (provedeno v popredi)"
elif [ "$FS" = "flash" ]; then
  env -u PYTHONIOENCODING -u PYTHONUTF8 "$PROG" --device GW1NR-9C --run 1 2>&1 | tail -2
else
  env -u PYTHONIOENCODING -u PYTHONUTF8 "$PROG" --device GW1NR-9C --run 2 --fsFile "$(cygpath -w "$FS")" 2>&1 | tail -2
fi
sleep 45
U "fpga v3 test" 4000 | grep -iE "selftest"
U "fpga diag" 3000 | grep -iE "koherence|build"
U "tdc" 3000 | grep -E "TDC [AB]: kodu|rezerva"
ST
U "scpi SENS:FREQ:DUAL ON;scpi SENS:FREQ:CHAN 0;gen 2 10000000.041;gen 4 10000000.041" > /dev/null; sleep 5
echo "== lin cal $(date +%H:%M:%S)"
U "fpga lin cal" 45000 1200000 | grep -E "kanal [AB]( ze|:)|tabulek"
M AB
U "gen 4 10000000.113" > /dev/null; sleep 5; M ROT
U "scpi SENS:FREQ:CHAN 1;gen 4 10000000.041;gen 2 off" > /dev/null; sleep 8; M Aoff
U "scpi SENS:FREQ:CHAN 0" > /dev/null
U "gen 2 10000000.041;gen 4 off" > /dev/null; sleep 5; M Boff
U "gen 4 10000000.041" > /dev/null
ST
U "gen" | grep -E "GEN CLK[246]"
echo "== $LBL hotovo $(date +%H:%M:%S)"
