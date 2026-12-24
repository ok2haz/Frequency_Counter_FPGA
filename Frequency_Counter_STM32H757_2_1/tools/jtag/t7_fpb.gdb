# T7 FPB: zbyle hardwarove breakpointy v jadre. Zbytek po ladicce umi zpusobit falesny
# HardFault (HF@24000000), proto po ladeni spustit, dokud nejsou vsechny vypnute.
source common.gdb
echo \n===== T7 ZBYLE BREAKPOINTY =====\n
printf "[FPB] CTRL=0x%08x REMAP=0x%08x\n", *(unsigned int*)0xE0002000, *(unsigned int*)0xE0002004
set $i = 0
set $zb = 0
while $i < 8
  set $c = *(unsigned int*)(0xE0002008 + 4*$i)
  if $c & 1
    printf "[FPB] komparator %d zapnuty: 0x%08x\n", $i, $c
    set $zb = $zb + 1
  end
  set $i = $i + 1
end
if $zb == 0
  echo [OK]    zadny zbyly breakpoint\n
else
  printf "[POZOR] zbylo %d breakpointu - vypnout a zapnout desku\n", $zb
end
