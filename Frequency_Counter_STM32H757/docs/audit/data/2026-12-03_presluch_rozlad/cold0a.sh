cd /c/GitHub/Frequency_Counter_FPGA/Frequency_Counter_STM32H757
# TODO 0a (2026-12-06): studeny start modulu II -- sirka koncoveho binu TDC (hrany za koncem retezu) podle teploty.
# Spustit PRED zapnutim desky (ceka na konzoli), nebo hned po nem. Krok 0 = kalibrace FPGA po zapnuti (studena, ~0,2 s po
# nabehu, NIC se nekalibruje znovu); pak 12x po 5 min `tdc cal` + `tdc` + teploty (60 min). Bez sondy, bez flashe.
D=docs/audit/data/2026-12-03_presluch_rozlad
O=$D/cold0a_$(date +%Y%m%d)
mkdir -p $O
U() { powershell -NoProfile -ExecutionPolicy Bypass -File tools/uartq.ps1 -Port COM10 -Idle ${2:-3000} -Max ${3:-15000} -Cmds "$1"; }
S() { { U "version" 2000; U "status" 4000 | grep -aE "RUNNING|TDC"; U "tdc" 3000; U "sensors" 3000; } > $O/$1.txt 2>&1
      U "tdc hist" 4000 60000 > $O/$1_hist.txt 2>&1
      python -I $D/r_cold.py $O/$1.txt $1 | tee -a $O/souhrn.txt; }
echo "== cekam na konzoli $(date +%H:%M:%S)" | tee -a $O/souhrn.txt
# 2026-12-06: cekat az na hotovy CAL report kalibrace po zapnuti, ne jen na `version` -- 8 s po startu `tdc` jeste
# hlasil "CAL report nedorazil" a USB konzole se vzapeti znovu pripojila (k00 bez dat). `tdc` nekalibruje, jen cte.
until U "tdc" 3000 8000 2>/dev/null | grep -aq "TDC A: kodu"; do sleep 3; done
echo "== konzole zije, CAL report hotovy $(date +%H:%M:%S)" | tee -a $O/souhrn.txt
S k00
for k in 01 02 03 04 05 06 07 08 09 10 11 12; do
  sleep 270
  U "tdc cal" 8000 60000 > /dev/null 2>&1
  S k$k
done
echo "== hotovo $(date +%H:%M:%S); korekce faze po rekalibraci TDC NEPLATI -> \`fpga lin cal\`" | tee -a $O/souhrn.txt
