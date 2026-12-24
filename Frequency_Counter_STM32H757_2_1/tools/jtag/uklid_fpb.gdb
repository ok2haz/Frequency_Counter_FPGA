# UKLID: vypne vsechny hardwarove breakpointy v jadre (po nasilne ukoncenem ladeni).
set confirm off
set $i = 0
while $i < 8
  set *(unsigned int*)(0xE0002008 + 4*$i) = 0
  set $i = $i + 1
end
echo [UKLID] breakpointy v jadre vypnuty\n
