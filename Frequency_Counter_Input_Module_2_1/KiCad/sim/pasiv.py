import math, ngs, vstup
def resp(p, node='bin'):
    f, r = vstup.ac(p, 10, 2e9)
    v=[abs(x) for x in r[node]]
    return f, v, r
def at(f,v,fx): i=min(range(len(f)),key=lambda k:abs(math.log(f[k]/fx))); return v[i]
print('== /10, 1 MOhm, zdroj 50 Ohm: V(bin)/Vs normovano na 1 kHz; -3 dB')
for ct in (2.0,3.0,3.5,4.0,4.5,5.0,6.0):
    f,v,_=resp({'CT':ct*1e-12})
    v0=at(f,v,1e3)
    pts=[at(f,v,x)/v0 for x in (1e5,1e6,1e7,5e7,1e8)]
    f3=next((f[i] for i in range(len(f)) if f[i]>1e4 and v[i]/v0<0.7071),None)
    print('CT %.1f pF: 100k %.3f 1M %.3f 10M %.3f 50M %.3f 100M %.3f  f-3dB %.0f MHz' % (ct,*pts,(f3 or 0)/1e6))
print('== x1')
f,v,_=resp({'x1':1}); v0=at(f,v,1e3); f3=next((f[i] for i in range(len(f)) if f[i]>1e4 and v[i]/v0<0.7071),None)
print('x1: 10M %.3f 100M %.3f 300M %.3f f-3dB %.0f MHz'%(at(f,v,1e7)/v0,at(f,v,1e8)/v0,at(f,v,3e8)/v0,(f3 or 0)/1e6))
print('== 50 Ohm (x1 i /10), S11 a S21 do bin')
for x1 in (1,0):
  f,v,r=resp({'r50':1,'x1':x1})
  out=[]
  for fx in (1e6,1e7,1e8,3e8,5e8,1e9):
    i=min(range(len(f)),key=lambda k:abs(math.log(f[k]/fx)))
    zin=r['j'][i]/((r['s'][i]-r['j'][i])/50)
    s11=(zin-50)/(zin+50)
    out.append('%gMHz S11 %.1f dB'%(fx/1e6,ngs.db(s11)))
  print('x1' if x1 else '/10',' | '.join(out))
