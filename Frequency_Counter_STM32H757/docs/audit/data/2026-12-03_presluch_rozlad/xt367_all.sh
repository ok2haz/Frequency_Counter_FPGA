cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# #367: tri obrazy FPGA za sebou (flash = R27, B9, B20), na konci rekonfigurace z flash. Souhlas uzivatele 2026-12-05 (jen SRAM).
D=docs/audit/data/2026-12-03_presluch_rozlad
F=../Frequency_Counter_FPGA_Module/abl
bash $D/xt367.sh R27 flash
bash $D/xt367.sh B9 "$F/raw5+tdcB9@1/v3/impl/pnr/Counter_FPGA_v3.fs"
bash $D/xt367.sh B20 "$F/raw5+tdcB20@2/v3/impl/pnr/Counter_FPGA_v3.fs"
echo "== zpet na flash $(date +%H:%M:%S)"
env -u PYTHONIOENCODING -u PYTHONUTF8 'C:\Gowin\Gowin_V1.9.12_x64\Programmer\bin\programmer_cli.exe' --device GW1NR-9C --run 1 2>&1 | tail -2
sleep 45
powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle 4000 -Cmds "status" | grep -E "FPGA BUILD|SPI ERR|GPSDO:"
echo "== vse hotovo $(date +%H:%M:%S)"
