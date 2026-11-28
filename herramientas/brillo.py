# Saltos globales de brillo por cuadro (CSV de ac6_brightness_log): caídas que se recuperan.
import sys, numpy as np
d=np.genfromtxt(sys.argv[1],delimiter=',',invalid_raise=False); d=d[~np.isnan(d).any(1)]
t,f,c=d[:,0],d[:,1]>0,d[:,2:]
m=c.mean(1); n=len(m)
print('cuadros',n,'vuelo',f.sum(),'t %.1f-%.1f'%(t[0],t[-1]))
# caída: brillo global respecto a la mediana de +-0,5 s
hits=[]
for i in range(40,n-40):
    if not f[i]: continue
    med=np.median(m[i-30:i+31])
    up=(c[i]<np.median(c[i-30:i+31],axis=0)*0.95).mean()
    if med>3 and m[i]<0.95*med and up>.6: hits.append((t[i],m[i],med,up))
print('cuadros oscurecidos',len(hits))
last=-9
for h in hits:
    if h[0]-last>.3: print('t=%.2f brillo %.1f mediana %.1f celdas %.0f%%'%(h[0],h[1],h[2],100*h[3]))
    last=h[0]
v=m[f]
if len(v)>1:
    r=np.abs(np.diff(v))/np.maximum(v[:-1],1); print('cambio cuadro a cuadro: medio %.2f%% p99 %.2f%% max %.1f%%'%(100*r.mean(),100*np.percentile(r,99),100*r.max()))
