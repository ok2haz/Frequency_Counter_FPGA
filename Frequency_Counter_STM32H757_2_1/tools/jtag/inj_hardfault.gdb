# ZKOUSKA NASTRAHY (deska se resetuje): skok do neexistujici pameti 0x00200000.
# Ceka se: T2 ohlasi HardFault (IBUSERR, FORCED); po resetu ma `status` zaznam HF@.
set pagination off
set confirm off
echo \n##### INJEKCE: HardFault #####\n
set $pc = 0x00200000
source t2_hlidac.gdb
