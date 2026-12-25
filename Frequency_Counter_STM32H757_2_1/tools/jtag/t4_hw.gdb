# T4 HW: registry periferii, ktere v projektu uz delaly potize. Cil zastaveny.
source common.gdb

echo \n===== T4 HW REGISTRY =====\n

# SYSCLK z PLL1
set $sws = (*(unsigned int*)0x58024410 >> 3) & 7
if $sws == 3
  echo [OK]    SYSCLK bezi z PLL1\n
else
  printf "[CHYBA] SYSCLK zdroj %d (cekam 3 = PLL1)\n", $sws
end

# PG8 = FMC_SDCLK musi byt AF12, jinak SDRAM nema hodiny
set $mode = (*(unsigned int*)0x58021800 >> 16) & 3
set $af = *(unsigned int*)0x58021824 & 15
if $mode == 2 && $af == 12
  echo [OK]    PG8 (SDRAM hodiny) je AF12\n
else
  printf "[CHYBA] PG8 MODER=%d AF=%d (cekam 2 a 12)\n", $mode, $af
end

# obnova SDRAM
printf "[INFO]  SDRAM refresh COUNT=%u\n", (*(unsigned int*)0x52004154 >> 1) & 0x1FFF

# I2C4: PH11 SCL, PH12 SDA; obe v klidu nahore
set $idr = *(unsigned int*)0x58021C10
set $isr = *(unsigned int*)0x58001C18
printf "[INFO]  I2C4 SCL=%d SDA=%d ISR=0x%08x\n", ($idr>>11)&1, ($idr>>12)&1, $isr
if $isr & 0x8000
  echo [POZOR] I2C4 BUSY - zastaveni mohlo padnout doprostred prenosu\n
end

# IWDG1
printf "[INFO]  IWDG1 PR=%u RLR=%u (cekam 4 a 2000)\n", *(unsigned int*)0x58004804 & 7, *(unsigned int*)0x58004808 & 0xFFF
t_fault_regs
