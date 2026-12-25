# Spolecne prikazy pro testy pres ladicku (JTAG/SWD). Nacita se: source common.gdb
# Release obraz nema typy promennych, proto vsude explicitni pretypovani.
set pagination off
set confirm off
set print demangle on

# Obraz v cipu musi byt tentyz jako nacteny .elf, jinak adresy globalu nesedi.
# compare-sections se tu NEDA pouzit: s ST-LINK_gdbserver hlasi MIS-MATCHED i u shodneho
# obrazu (overeno 2026-12-24 vyctenim cele flash). Proto vzorky slov: s trust-readonly
# cte GDB z .elf, bez nej z cipu.
define t_obraz
  set $ob = (unsigned int)0x08000000
  set $on = 0
  set $ochyb = 0
  while $on < 64
    if $on < 8
      set $oadr = $ob + 4*$on
    else
      set $oadr = 0x080002a0 + ($on-8)*0x3390
    end
    set trust-readonly-sections on
    set $oelf = *(unsigned int*)$oadr
    set trust-readonly-sections off
    set $ocip = *(unsigned int*)$oadr
    if $oelf != $ocip
      set $ochyb = $ochyb + 1
    end
    set $on = $on + 1
  end
  if $ochyb == 0
    echo [OBRAZ] OK, flash odpovida nactenemu .elf (64 vzorku)\n
  else
    printf "[OBRAZ] NESEDI %d z 64 vzorku - nacti spravny .elf, vysledky nize neplati\n", $ochyb
  end
end

define t_reset_pricina
  set $rsr = *(unsigned int*)&g_reset_rsr
  printf "[RESET] RSR=0x%08x:", $rsr
  if $rsr & (1<<23)
    echo  POR
  end
  if $rsr & (1<<21)
    echo  BOR
  end
  if $rsr & (1<<22)
    echo  NRST-pin
  end
  if $rsr & (1<<24)
    echo  SOFTWARE
  end
  if $rsr & (1<<26)
    echo  WATCHDOG-IWDG1
  end
  echo \n
  printf "[RESET] zaznam o padu (crash black-box): '%s'\n", (char*)&g_crash_text
end

define t_fault_regs
  printf "[FAULT] CFSR=0x%08x HFSR=0x%08x\n", *(unsigned int*)0xE000ED28, *(unsigned int*)0xE000ED2C
  printf "[FAULT] SHCSR=0x%08x (bit16 MemManage, bit17 BusFault, bit18 UsageFault povolen)\n", *(unsigned int*)0xE000ED24
  printf "[FAULT] MMFAR=0x%08x BFAR=0x%08x\n", *(unsigned int*)0xE000ED34, *(unsigned int*)0xE000ED38
  if *(unsigned int*)0xE000ED2C & 0x80000000
    echo [FAULT] HFSR bit31 (DEBUGEVT) = zpusobil to debugger, ne firmware\n
  end
end

define t_uloha
  if *(unsigned int*)&pxCurrentTCB != 0
    printf "[TASK] bezici uloha: %s\n", (char*)(*(unsigned int*)&pxCurrentTCB + 52)
  else
    echo [TASK] scheduler jeste nebezi\n
  end
end

# Kde se stalo: ramec vyjimky na zasobniku (volat jen na vstupu do fault handleru).
define t_ramec_vyjimky
  if $lr & 4
    set $f = $psp
  else
    set $f = $msp
  end
  printf "[FAULT] instrukce, ktera spadla: PC=0x%08x\n", *(unsigned int*)($f+24)
  info symbol *(unsigned int*)($f+24)
  printf "[FAULT] volano z: LR=0x%08x\n", *(unsigned int*)($f+20)
  info symbol *(unsigned int*)($f+20)
end

# Nastrahy na poruchy. FPB ma 8 HW breakpointu, tyhle zaberou 7 (1 zbyva pro milniky T1).
# MemManage je ZIVY: SHCSR.MEMFAULTENA zapina HAL_MPU_Enable (overeno injekci 2026-12-24).
define t_nastrahy
  hbreak *HardFault_Handler
  hbreak *MemManage_Handler
  hbreak *BusFault_Handler
  hbreak *UsageFault_Handler
  hbreak *Error_Handler
  hbreak *vApplicationStackOverflowHook
  hbreak *bootled_fail
end

# Kdyz stojime na nastraze, vypise co se stalo a nastavi $porucha = 1.
define t_je_porucha
  set $porucha = 0
  if (unsigned int)$pc == (unsigned int)&HardFault_Handler
    echo \n*** PORUCHA: HardFault ***\n
    t_fault_regs
    t_ramec_vyjimky
    set $porucha = 1
  end
  if (unsigned int)$pc == (unsigned int)&MemManage_Handler
    echo \n*** PORUCHA: MemManage (MPU / spusteni z nespustitelne adresy) ***\n
    t_fault_regs
    t_ramec_vyjimky
    set $porucha = 1
  end
  if (unsigned int)$pc == (unsigned int)&BusFault_Handler
    echo \n*** PORUCHA: BusFault ***\n
    t_fault_regs
    t_ramec_vyjimky
    set $porucha = 1
  end
  if (unsigned int)$pc == (unsigned int)&UsageFault_Handler
    echo \n*** PORUCHA: UsageFault ***\n
    t_fault_regs
    t_ramec_vyjimky
    set $porucha = 1
  end
  if (unsigned int)$pc == (unsigned int)&Error_Handler
    echo \n*** PORUCHA: Error_Handler (selhal init periferie) ***\n
    info symbol $lr
    set $porucha = 1
  end
  if (unsigned int)$pc == (unsigned int)&vApplicationStackOverflowHook
    printf "\n*** PORUCHA: preteceni zasobniku ulohy %s ***\n", (char*)$r1
    set $porucha = 1
  end
  if (unsigned int)$pc == (unsigned int)&bootled_fail
    echo \n*** PORUCHA: bootled_fail (LED a pipak hlasi chybu bootu) ***\n
    info symbol $lr
    set $porucha = 1
  end
  if $porucha
    t_uloha
    echo [BT]\n
    bt 8
  end
end
