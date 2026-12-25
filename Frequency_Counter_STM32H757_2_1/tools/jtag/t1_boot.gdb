# T1 BOOT: reset a pruchod bootem po milnicich; kazdy milnik se ohlasi.
# Zastavi-li se vystup u nektereho "cekam na ...", tam boot uvazl (tlacitko Suspend + bt).
source common.gdb

define t_milnik
  if $porucha == 0
    printf "[BOOT] cekam na %s ...\n", $arg1
    thbreak *$arg0
    continue
    t_je_porucha
    if $porucha == 0
      if (unsigned int)$pc == (unsigned int)&$arg0
        printf "[BOOT] OK   %s\n", $arg1
      else
        echo [BOOT] zastaveno jinde:\n
        bt 4
        set $porucha = 1
      end
    end
  end
end

echo \n===== T1 BOOT =====\n
delete
monitor reset
t_obraz
t_nastrahy
set $porucha = 0
t_milnik main "main()"
t_milnik SystemClock_Config "nastaveni hodin (SystemClock_Config)"
t_milnik MX_FMC_Init "SDRAM (MX_FMC_Init)"
t_milnik osKernelStart "start scheduleru (osKernelStart)"
if $porucha == 0
  set $d = *(unsigned char*)&g_display_init_step
  if $d == 0
    echo [BOOT] displej: bring-up OK\n
  else
    printf "[BOOT] displej: SELHAL v kroku %d (cisla v bootled.h)\n", $d
  end
  if *(unsigned char*)&g_cm4_absent
    echo [BOOT] CM4: nenabehla - s pripojenou ladickou je to OCEKAVANE\n
  else
    echo [BOOT] CM4: nabehla\n
  end
end
t_milnik StartDefaultTask "uloha defaultTask"
if $porucha == 0
  t_reset_pricina
  echo \n===== T1 BOOT: PROSEL =====\n
else
  echo \n===== T1 BOOT: SELHAL (viz vyse) =====\n
end
delete
