"""Rozbor nocniho behu: A = cizi OCXO (~+2,98 Hz), B = nas gen (+3,041 Hz).
e = (f/median - 1)*0,25 s [ps]. Pro kazdy kanal:
  1) sigma okna (rms, robust MAD, diff/sqrt2) celkove + po hodinach (stabilita);
  2) spektrum chyby okna - 5 nejsilnejsich car;
  3) chyba okna binovana podle rekonstruovane faze zaznej (integral f-f0),
     tvar A vs B + korelace okno-po-okne (spolecny klic faze taktu?).
"""
import csv, numpy as np

P = r"C:\GitHub\Frequency_Counter_FPGA\Frequency_Counter_STM32H757\noc_logs\ab_20261204_extocxo_noc\ab.csv"
t, fa, fb = [], [], []
for x in csv.DictReader(open(P)):
    if x['signal_lost'] == 'True':
        continue
    a = float(x['f_primary'] or 'nan')
    b = float(x['f_secondary'] or 'nan')
    if not (np.isfinite(a) and np.isfinite(b) and a > 1e6 and b > 1e6):
        continue
    t.append(float(x['t_unix'])); fa.append(a); fb.append(b)
t = np.array(t); fa = np.array(fa); fb = np.array(fb)
N = len(t)
print("vzorku %d, trvani %.2f h, kadence %.3f Hz" % (N, (t[-1]-t[0])/3600, N/(t[-1]-t[0])))

def err_ps(f):
    return (f/np.median(f) - 1)*0.25e12

def sig(e):
    mad = 1.4826*np.median(abs(e-np.median(e)))
    m = abs(e-np.median(e)) < 6*mad
    d = np.diff(e[m])
    return np.sqrt(np.mean((e[m]-e[m].mean())**2)), mad, np.std(d)/np.sqrt(2), m.sum()

print("\n=== sigma okna (ps) ===")
print("%-3s %8s %8s %8s %7s %16s" % ("kan","rms","robust","diff/v2","n","median Hz"))
for ch, f in (('A', fa), ('B', fb)):
    e = err_ps(f); rms, mad, dv2, n = sig(e)
    print("%-3s %8.1f %8.1f %8.1f %7d %16.6f" % (ch, rms, mad, dv2, n, np.median(f)))

print("\n=== stabilita po hodinach (diff/v2 ps) ===")
hrs = ((t-t[0])/3600).astype(int)
print("%-4s %6s | %8s %8s" % ("hod","n","A","B"))
for h in range(hrs.max()+1):
    sel = hrs == h
    if sel.sum() < 50: continue
    _,_,da,_ = sig(err_ps(fa[sel])); _,_,db,_ = sig(err_ps(fb[sel]))
    print("%-4d %6d | %8.1f %8.1f" % (h, sel.sum(), da, db))

print("\n=== spektrum chyby okna ===")
for ch, f in (('A', fa), ('B', fb)):
    e = err_ps(f); e = e - np.median(e)
    mad = 1.4826*np.median(abs(e))
    e = np.where(abs(e) < 6*mad, e, 0.0); e = e - e.mean()
    n = len(e)
    Pw = abs(np.fft.rfft(e*np.hanning(n)))**2; Pw[0]=0
    fr = np.fft.rfftfreq(n, 0.25)
    idx = np.argsort(Pw)[::-1]; lines=[]; used=set()
    for i in idx:
        if i in used: continue
        lines.append(i); used.update(range(i-2,i+3))
        if len(lines)==5: break
    tot = Pw.sum()
    s = ' '.join('%.4fHz:%2.0f%%' % (fr[i], 100*Pw[max(i-2,0):i+3].sum()/tot) for i in lines)
    print("%-3s sigma %6.1f ps | %s" % (ch, e.std(), s))

# dF kazdeho kanalu vuci 10 MHz referenci (median - 10e6)
dFa = np.median(fa)-10e6; dFb = np.median(fb)-10e6
print("\ndF(A)=%.4f Hz  dF(B)=%.4f Hz  alias dF*Tw: A=%.4f B=%.4f" %
      (dFa, dFb, (dFa*0.25)%1, (dFb*0.25)%1))

print("\n=== faze zaznej: chyba binovana podle fáze (integral f-f0) ===")
dt = np.diff(t, prepend=t[0])
def phasebin(f, dF):
    e = err_ps(f)
    ph = (np.cumsum((f-np.median(f))*dt)) % 1.0   # faze zaznej 0..1 (cykly)
    nb = 24
    b = (ph*nb).astype(int) % nb
    prof = np.array([e[b==k].mean() if (b==k).sum() else np.nan for k in range(nb)])
    return prof, e, ph
pa, ea, pha = phasebin(fa, dFa)
pb, eb, phb = phasebin(fb, dFb)
print("bin:   " + " ".join("%5d" % k for k in range(0,24,2)))
print("A[ps]: " + " ".join("%5.0f" % pa[k] for k in range(0,24,2)))
print("B[ps]: " + " ".join("%5.0f" % pb[k] for k in range(0,24,2)))
print("A profil p-p = %.0f ps, B profil p-p = %.0f ps" %
      (np.nanmax(pa)-np.nanmin(pa), np.nanmax(pb)-np.nanmin(pb)))

# korelace okno-po-okne mezi chybou A a B (spolecny klic taktu?)
L = min(len(ea), len(eb))
r = np.corrcoef(ea[:L], eb[:L])[0,1]
print("\nkorelace chyby okna A<->B (okno po okne): r = %.3f" % r)
