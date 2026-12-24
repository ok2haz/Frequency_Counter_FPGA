# ZKOUSKA NASTRAHY (deska se resetuje): skok na nespustitelnou adresu 0xE0000000.
# Ceka se: T2 ohlasi MemManage s PC=0xE0000000; po resetu ma `status` zaznam MemMan@.
set pagination off
set confirm off
echo \n##### INJEKCE: MemManage #####\n
set $pc = 0xE0000000
source t2_hlidac.gdb
