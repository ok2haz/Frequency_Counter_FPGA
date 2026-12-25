# T2 HLIDAC: nastavi nastrahy na poruchy a pusti program. Mlci = vse v poradku.
# Pri poruse vypise druh, misto, ulohu a backtrace. Ukonceni: tlacitko Suspend.
source common.gdb

echo \n===== T2 HLIDAC PORUCH (Suspend = konec) =====\n
delete
t_nastrahy
continue
t_je_porucha
if $porucha == 0
  echo [HLIDAC] zastaveno rucne, zadna porucha\n
  t_uloha
end
delete
