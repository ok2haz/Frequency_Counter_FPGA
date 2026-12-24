# T5 ULOHY: vypis uloh FreeRTOS primo ze seznamu v pameti + volne misto na zasobniku
# (nedotceny vzor 0xA5). Cil musi byt zastaveny.
source common.gdb

# $arg0 = adresa seznamu (List_t 28 B), $arg1 = stav slovem
define t_seznam
  set $l = (unsigned int)$arg0
  set $k = *(unsigned int*)$l
  if $k > 32
    printf "[CHYBA] seznam 0x%08x ma %u polozek - poskozeny?\n", $l, $k
    set $k = 0
  end
  set $it = *(unsigned int*)($l+12)
  while $k > 0
    set $tcb = *(unsigned int*)($it+12)
    set $dno = *(unsigned int*)($tcb+48)
    # Linearne ode dna (jako uxTaskGetStackHighWaterMark). Puleni intervalu nejde: ve velkem
    # zasobniku zustavaji nedotcene diry (UiTask vychazel 6668 B misto 5376 B).
    set $lo = 0
    set $hi = (*(unsigned int*)$tcb - $dno) / 4
    while $lo + 1 < $hi && *(unsigned long long*)($dno + 4*$lo) == 0xA5A5A5A5A5A5A5A5
      set $lo = $lo + 2
    end
    printf "[ULOHA] %-12s prio %2u  %-9s volny zasobnik ~%5u B", (char*)($tcb+52), *(unsigned int*)($tcb+44), $arg1, 4*$lo
    if 4*$lo < 256
      printf "  <== MALO"
    end
    printf "\n"
    set $celkem = $celkem + 1
    set $it = *(unsigned int*)($it+4)
    set $k = $k - 1
  end
end

echo \n===== T5 ULOHY =====\n
t_obraz
set $celkem = 0
set $p = 0
while $p < 56
  if *(unsigned int*)((unsigned int)&pxReadyTasksLists + 28*$p) != 0
    t_seznam ((unsigned)&pxReadyTasksLists+28*$p) "pripravena"
  end
  set $p = $p + 1
end
t_seznam ((unsigned)&xDelayedTaskList1) "ceka"
t_seznam ((unsigned)&xDelayedTaskList2) "ceka"
t_seznam ((unsigned)&xSuspendedTaskList) "blokovana"
set $n = *(unsigned int*)&uxCurrentNumberOfTasks
if $celkem == $n
  printf "[OK]    nalezeno %u uloh, jadro jich eviduje %u\n", $celkem, $n
else
  printf "[POZOR] nalezeno %u uloh, jadro jich eviduje %u (uloha prave prechazi mezi seznamy?)\n", $celkem, $n
end
t_uloha
