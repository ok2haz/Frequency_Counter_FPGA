# ZKOUSKA NASTRAHY (deska se resetuje): UsageFault. Ladicka ho zapne (SHCSR bit18), do ITCM
# zapise instrukci UDF a skoci na ni.
# Ceka se: T2 ohlasi UsageFault; po resetu ma `status` zaznam UsgFlt@0000FF00 + CFSR a LR.
set pagination off
set confirm off
echo \n##### INJEKCE: UsageFault #####\n
set *(unsigned int*)0x0000FF00 = 0xDE00DE00
set *(unsigned int*)0xE000ED24 = *(unsigned int*)0xE000ED24 | (1<<18)
set $pc = 0x0000FF00
source t2_hlidac.gdb
