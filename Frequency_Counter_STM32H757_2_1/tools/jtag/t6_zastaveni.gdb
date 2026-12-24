# T6 ZASTAVENI: 300x zastavi a pusti jadro v tiku SysTick (nahodna mista behu).
# Overuje, zda zastavovani shodi I2C4: pred i po precti `status` pres UART (radek I2C4).
source common.gdb
echo \n===== T6 ZASTAVENI =====\n
delete
set $t0 = *(unsigned int*)&xTickCount
hbreak *SysTick_Handler
ignore $bpnum 300
continue
printf "[ZASTAVENI] hotovo, tick %u -> %u\n", $t0, *(unsigned int*)&xTickCount
t_uloha
t_fault_regs
delete
