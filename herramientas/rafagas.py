# Mide el parpadeo en las ráfagas de capturas (r*.png): python rafagas.py <registro> [<registro>...]
# Por ráfaga: brillo medio, salto de brillo entre cuadros y oscilación |2f(t)-f(t-1)-f(t+1)| por bloques.
import sys,glob,os,re
import numpy as np
from PIL import Image
for d in sys.argv[1:]:
    fs=sorted(glob.glob(os.path.join(d,'capturas','r*.png'))); t=[float(re.search(r'r(\d+\.\d+)',f).group(1)) for f in fs]
    groups=[];
    for f,x in zip(fs,t):
        if not groups or x-groups[-1][-1][1]>0.6: groups.append([])
        groups[-1].append((f,x))
    print(os.path.basename(d))
    for g in groups:
        ims=[]; names=[]
        for f,x in g:
            a=np.asarray(Image.open(f).convert('L').resize((192,108),Image.BOX),dtype=np.float32)
            if ims and np.abs(a-ims[-1]).max()==0: continue   # mismo cuadro
            ims.append(a); names.append(x)
        if len(ims)<3: print(f'  {g[0][1]:.1f}s: {len(g)} capturas, {len(ims)} distintas'); continue
        v=np.stack(ims); m=v.mean((1,2)); j=np.abs(np.diff(m)); o=np.abs(2*v[1:-1]-v[:-2]-v[2:]).mean((1,2)); om=np.abs(2*m[1:-1]-m[:-2]-m[2:])
        k=int(om.argmax())
        print(f'  {g[0][1]:.1f}s: {len(g)} capturas, {len(ims)} distintas; brillo {m.mean():.1f}; salto medio {j.mean():.3f} max {j.max():.2f}; oscilacion media {o.mean():.3f} max {o.max():.2f}; osc. brillo max {om.max():.2f} en {names[k+1]:.3f}')
