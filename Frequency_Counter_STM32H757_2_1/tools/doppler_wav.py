#!/usr/bin/env python3
"""Ionosfericky monitor (STATUS #467), 1. krok bez noveho HW: Dopplerovsky posun nosne z nahravky z prijimace.

Prijimac v SSB nalazeny ~1 kHz pod nosnou, nahravka WAV (16 bit). Pro kazde okno najde nejsilnejsi spektralni caru
v zadanem pasmu (parabolicka interpolace) a zapise cas, kmitocet tonu a odstup od sumu.

  doppler_wav.py nahravka.wav [--fmin 900 --fmax 1100 --window 10 --csv out.csv]
  doppler_wav.py --selftest

⚠️ Vysledek obsahuje i chybu ladeni a hodin prijimace a zvukove karty; bez referencniho kmitoctu z GPSDO jde o
relativni zmeny, ne o absolutni Doppler.
"""
import argparse, math, sys, wave

import numpy as np


def track(x, fs, fmin, fmax, win_s):
    n = int(fs * win_s)
    w = np.hanning(n)
    nfft = 1 << (n.bit_length() + 1)
    lo, hi = int(fmin * nfft / fs), int(math.ceil(fmax * nfft / fs))
    for k in range(0, len(x) - n + 1, n):
        s = np.abs(np.fft.rfft(x[k:k + n] * w, nfft))
        i = lo + int(np.argmax(s[lo:hi + 1]))
        a, b, c = (math.log(max(v, 1e-30)) for v in s[i - 1:i + 2])
        d = 0.5 * (a - c) / (a - 2 * b + c) if (a - 2 * b + c) != 0 else 0.0
        floor = float(np.median(s[lo:hi + 1])) or 1e-30
        yield k / fs, (i + d) * fs / nfft, 20 * math.log10(s[i] / floor)


def read_wav(path):
    with wave.open(path, "rb") as f:
        if f.getsampwidth() != 2:
            raise SystemExit("cekam 16bit WAV")
        data = np.frombuffer(f.readframes(f.getnframes()), dtype="<i2")
        return data[::f.getnchannels()].astype(float), f.getframerate()


def selftest():
    fs, rng = 8000, np.random.default_rng(3)
    t = np.arange(fs * 120) / fs
    f = 1000.0 + 0.8 * np.sin(2 * math.pi * t / 120.0)                  # pomaly posun +-0,8 Hz
    x = np.sin(2 * math.pi * np.cumsum(f) / fs) + 0.5 * rng.standard_normal(len(t))
    err = [abs(fx - (1000.0 + 0.8 * math.sin(2 * math.pi * (tm + 5) / 120.0))) for tm, fx, _ in track(x, fs, 900, 1100, 10)]
    ok = len(err) == 12 and max(err) < 0.05
    print("oken %d, nejvetsi chyba %.4f Hz -> %s" % (len(err), max(err), "PASS" if ok else "FAIL"))
    return 0 if ok else 1


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("wav", nargs="?")
    p.add_argument("--fmin", type=float, default=900.0)
    p.add_argument("--fmax", type=float, default=1100.0)
    p.add_argument("--window", type=float, default=10.0)
    p.add_argument("--csv")
    p.add_argument("--selftest", action="store_true")
    a = p.parse_args()
    if a.selftest:
        return selftest()
    if not a.wav:
        p.error("chybi WAV")
    x, fs = read_wav(a.wav)
    out = open(a.csv, "w") if a.csv else sys.stdout
    out.write("t_s;f_hz;snr_db\n")
    for t, f, snr in track(x, fs, a.fmin, a.fmax, a.window):
        out.write("%.1f;%.4f;%.1f\n" % (t, f, snr))
    return 0


if __name__ == "__main__":
    sys.exit(main())
