import ngs, math
def net(Lcab=300e-9, Rcab=0.15, tr=1e-6, esr801=0.4, Vb=12, c801=1):
    return '\n'.join([
     'Vb src 0 pwl(0 0 %g %g)' % (tr, Vb),
     'Rcab src c1 %g' % Rcab, 'Lcab c1 vbus %g' % Lcab,
     'Rf vbus dk 0.1',
     '.model tvs d(bv=20 ibv=1m rs=0.5 cjo=3n)', 'D801 0 dk tvs',
     'Lfb dk fb1 0.8u', 'Rfbp dk fb1 600', 'Rfb fb1 vf 0.06',
     ('Rc801 vf c801a %g\nLc801 c801a c801b 3n\nC801 c801b 0 47u' % esr801) if c801 else '',
     'C811 vf 0 4.5u', 'C821 vf 0 4.5u', 'C802 vf 0 0.1u', 'C812 vf 0 0.2u', 'C822 vf 0 0.2u',
     'Rload vf 0 100'])
def tran(**k):
    r = ngs.run(net(**k), '.tran 5n 300u 0 5n')
    t=r['time']; i=[-x for x in r['vb#branch']]; vf=r['vf']; dk=r['dk']
    i2t=sum(i[n]**2*(t[n+1]-t[n]) for n in range(len(t)-1))
    return max(i), i2t, max(vf), max(dk)
for k in ({}, {'Lcab':1e-6}, {'Lcab':100e-9,'Rcab':0.05}, {'tr':100e-9,'Lcab':100e-9,'Rcab':0.05}, {'Vb':15}, {'esr801':0.1}, {'c801':0}):
    ip,i2t,vmax,dkmax=tran(**k)
    print(k, 'Ipk %.2f A  I2t %.4f A2s  VBUS_F max %.1f V  pred FB max %.1f V'%(ip,i2t,vmax,dkmax))
# Middlebrook: vystupni impedance filtru (pohled z LMR) vs |Zin| = V^2/P
txt=net(tr=1e-6).replace('Vb src 0 pwl(0 0 1e-06 12)','Vb src 0 dc 12').replace('Rload vf 0 100','Iinj 0 vf dc 0 ac 1')
r=ngs.run(txt,'.ac dec 40 100 1e8'); f=[x.real for x in r['frequency']]; z=[abs(x) for x in r['vf']]
i=max(range(len(z)),key=lambda k:z[k]); print('Zout filtru max %.2f Ohm pri %.0f kHz; |Zin LMR| = 12^2/6.2 W = %.0f Ohm' % (z[i], f[i]/1e3, 144/6.2))
