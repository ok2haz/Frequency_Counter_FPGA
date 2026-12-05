cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# 2026-12-05 vecer: kontrola po vymene modulu Tang Nano za jiny kus (flash = TEST_FW_0x050D_v3_raw5_20261129-1941.fs,
# User Code 0x59B6). SPI, koherence, TDC retezy, 1PPS/GPSDO, selftesty.
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-3000} -Max ${3:-15000} -Cmds "$1"; }
echo "== cekam na konzoli $(date +%H:%M:%S)"
for i in $(seq 1 60); do U "version" 2000 3000 | grep -q "gpsdo-ui" && break; sleep 10; done
sleep 30
echo "== status $(date +%H:%M:%S)"
U "status" 4000 | grep -aE "RUNNING|Reset:|FPGA:|FPGA BUILD|FW:|SPI ERR|SEQ FPGA|TDC|KOREKCE|GPSDO|DISPLEJ|I2C4:|CM4|VAROVANI|SAMOKONTROLA|HODINY"
U "selftest" 6000 | grep -aE "SELFTEST"
U "fpga v3 test" 4000 | grep -aiE "selftest"
U "fpga diag" 3000 | grep -aiE "koherence|build"
U "tdc" 3000 | grep -aE "TDC"
U "spi err" 3000 | grep -avE "^\s*$" | head -8
echo "== 1PPS po 60 s $(date +%H:%M:%S)"
sleep 60
U "gpsdo pps 16" 4000 | grep -avE "^\s*$" | tail -18
echo "== hotovo $(date +%H:%M:%S)"
