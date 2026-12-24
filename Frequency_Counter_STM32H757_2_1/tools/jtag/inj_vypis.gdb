# ZKOUSKA VYPISU bez spusteni: PC se na okamzik nastavi na vstup nastrahy a vrati zpet.
source common.gdb
echo \n##### ZKOUSKA VYPISU: Error_Handler, bootled_fail #####\n
set $pc0 = $pc
set $pc = (unsigned int)&Error_Handler
t_je_porucha
set $pc = (unsigned int)&bootled_fail
t_je_porucha
set $pc = $pc0
t_je_porucha
printf "[ZKOUSKA] po navratu PC porucha=%d (cekam 0)\n", $porucha
