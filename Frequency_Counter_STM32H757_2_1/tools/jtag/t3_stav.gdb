# T3 STAV: co prave ted pristroj dela. Cil musi byt zastaveny (Suspend).
source common.gdb

echo \n===== T3 STAV =====\n
t_obraz
printf "[CAS]  uptime %u s, tick %u ms\n", *(unsigned int*)&g_uptime_s, *(unsigned int*)&xTickCount
printf "[CPU]  zatez %u %% (s ladickou zkreslene)\n", *(unsigned int*)&g_rtos_cpu_pct
printf "[PC]   "
info symbol $pc
t_uloha
t_reset_pricina
t_fault_regs
set $s = *(unsigned char*)&g_selftest_res
if $s == 1
  echo [TEST] selftest pri bootu: PASS\n
end
if $s == 2
  echo [TEST] selftest pri bootu: FAIL\n
end
if $s == 0
  echo [TEST] selftest jeste nedobehl\n
end
printf "[DISP] krok bring-upu %d (0 = OK), podteceni LTDC %u\n", *(unsigned char*)&g_display_init_step, *(unsigned int*)&g_ltdc_underrun
printf "[FPGA] link %d, platne mereni %d\n", *(unsigned char*)&g_spi_ok, *(unsigned char*)&g_freq_valid
printf "[FPGA] %s\n", (char*)&g_spi_text
printf "[FPGA] kmitocet %s\n", (char*)&g_freq_text
printf "[REF]  Si5356 cteni %d, status 0x%02x (bit3 ztrata 10 MHz, bit4 PLL)\n", *(unsigned char*)&g_si5356_ok, *(unsigned char*)&g_si5356_status
printf "[CM4]  absent %d, alive %d\n", *(unsigned char*)&g_cm4_absent, *(unsigned char*)&g_cm4_alive
