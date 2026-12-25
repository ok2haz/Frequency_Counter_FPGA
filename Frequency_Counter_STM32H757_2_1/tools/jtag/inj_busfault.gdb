# ZKOUSKA NASTRAHY (deska se resetuje): BusFault. Za behu ho nikdo nepovoluje, proto ho
# ladicka zapne (SHCSR bit17) a skoci do neexistujici pameti 0x00200000.
# Ceka se: T2 ohlasi BusFault; po resetu ma `status` zaznam BusFlt@00200000 + CFSR a LR.
set pagination off
set confirm off
echo \n##### INJEKCE: BusFault #####\n
set *(unsigned int*)0xE000ED24 = *(unsigned int*)0xE000ED24 | (1<<17)
set $pc = 0x00200000
source t2_hlidac.gdb
