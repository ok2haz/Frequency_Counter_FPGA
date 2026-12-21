#!/usr/bin/env python3
"""templog.py - prubezny zaznam teplot desky (hlavne jadro MCU) pres HTTP /api/state do CSV.

Nepouziva COM port, takze bezi soubezne s UART testy. Jedna radka za --period s (vychozi 60):
cas,uptime_s,temp_mcu_c,temp_ocxo_c,temp_board_c,temp_fpga_c. Soubor se pripisuje (append), hlavicka se zapise jen do noveho.
Sloupec temp_board_c = TMP117 0x48 na desce STM (okolni teplota u MCU, presny senzor 0,0078 C/LSB): rozdil temp_mcu_c - temp_board_c
vyradi zmeny okolni teploty a je hlavni ukazatel ucinku chladice. Ucel: teplota jadra MCU bez chladice (2026-12-21); po nasazeni chladice porovnat. Poznamku o zmene (napr. "chladic nasazen") pridat
parametrem --note, zapise se jako radek s textem ve sloupci note.

Pouziti: python -I tools/templog.py [--ip 10.0.0.107] [--period 60] [--out data/teplota_mcu.csv] [--note "text"]
"""
import argparse, csv, json, os, time, urllib.request

KEYS = ("uptime_s", "temp_mcu_c", "temp_ocxo_c", "temp_board_c", "temp_fpga_c")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ip", default="10.0.0.107")
    ap.add_argument("--period", type=int, default=60)
    ap.add_argument("--out", default="data/teplota_mcu.csv")
    ap.add_argument("--note", default="")
    a = ap.parse_args()
    new = not os.path.exists(a.out)
    f = open(a.out, "a", newline="", encoding="utf-8")
    w = csv.writer(f)
    if new:
        w.writerow(("cas",) + KEYS + ("note",))
    if a.note:
        w.writerow((time.strftime("%Y-%m-%d %H:%M:%S"),) + ("",) * len(KEYS) + (a.note,)); f.flush()
    while True:
        try:
            d = json.loads(urllib.request.urlopen("http://%s/api/state" % a.ip, timeout=8).read())
            row = [d.get(k, "") for k in KEYS]
        except Exception:
            row = [""] * len(KEYS)          # vypadek spojeni = prazdne hodnoty, zaznam pokracuje
        w.writerow([time.strftime("%Y-%m-%d %H:%M:%S")] + row + [""]); f.flush()
        time.sleep(a.period)


if __name__ == "__main__":
    main()
