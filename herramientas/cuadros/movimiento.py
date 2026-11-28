# Movimiento cuadro a cuadro de cuadros.exe: repetidos, saltos y cadencia por tramos.
import sys, numpy as np
W,H=int(sys.argv[2]),int(sys.argv[3]); rec=8+W*H
raw=np.fromfile(sys.argv[1],dtype=np.uint8); n=len(raw)//rec; raw=raw[:n*rec].reshape(n,rec)
t=raw[:,:8].copy().view(np.float64)[:,0]; v=raw[:,8:].reshape(n,H,W).astype(np.float32)
d=np.abs(np.diff(v,axis=0)).mean((1,2)); dt=np.diff(t)
seg=float(sys.argv[4]) if len(sys.argv)>4 else 5
print(f'{n} cuadros, {t[0]:.2f}-{t[-1]:.2f} s; intervalo medio {dt.mean()*1000:.2f} ms, >25 ms: {(dt>0.025).sum()}')
for s in np.arange(t[0],t[-1],seg):
    m=(t[1:]>=s)&(t[1:]<s+seg)
    if m.sum()<10: continue
    x=d[m]; mv=x>0.15   # cuadros con movimiento
    rep=((x<0.02)).sum()
    # alternancia: cuadro con cambio seguido de cuadro casi igual (30 Hz dentro de 60)
    alt=np.mean(np.abs(np.diff(x)))/max(x.mean(),1e-6)
    print(f'{s:6.1f}s: dif media {x.mean():5.2f} máx {x.max():5.1f}; repetidos {rep:3d}/{m.sum()}; irregularidad {alt:4.2f}; dt máx {dt[m].max()*1000:5.1f} ms')
np.save(sys.argv[1]+'.dif.npy',np.stack([t[1:],d,dt]))
