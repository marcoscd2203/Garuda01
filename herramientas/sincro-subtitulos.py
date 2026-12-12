# Compara, en una grabación del juego (F8 / ac6_media_action), cuándo aparece cada subtítulo con cuándo
# empieza la voz. El audio se graba aunque el juego esté silenciado.
#   python herramientas/sincro-subtitulos.py video.mp4 [--banda 0.78-0.96] [--desde 0] [--hasta 0]
# Salida: lista de cambios de subtítulo con el inicio de voz más cercano y una imagen de la línea de tiempo
# (junto al video, *-sincro.png). La voz se estima por energía en 300-3400 Hz relativa a la del resto.
import argparse, subprocess, sys, os
import numpy as np
from PIL import Image, ImageDraw
import imageio_ffmpeg

ap = argparse.ArgumentParser()
ap.add_argument('video')
ap.add_argument('--banda', default='0.80-0.97', help='franja vertical de los subtítulos (fracción de la altura)')
ap.add_argument('--fps', type=float, default=30.0)
ap.add_argument('--desde', type=float, default=0.0)
ap.add_argument('--hasta', type=float, default=0.0)
ap.add_argument('--umbral', type=float, default=0.006)
ap.add_argument('--muestras', default='', help='carpeta donde guardar recortes de cada subtítulo')
a = ap.parse_args()
ff = imageio_ffmpeg.get_ffmpeg_exe()
y0, y1 = (float(v) for v in a.banda.split('-'))
rango = ['-ss', str(a.desde)] + (['-t', str(a.hasta - a.desde)] if a.hasta > a.desde else [])

# Audio mono 16 kHz.
pcm = subprocess.run([ff, '-v', 'error', *rango, '-i', a.video, '-vn', '-ac', '1', '-ar', '16000', '-f', 's16le', '-'],
                     capture_output=True).stdout
au = np.frombuffer(pcm, np.int16).astype(np.float32) / 32768.0
hop = 160  # 10 ms
n = len(au) // hop
voz = np.zeros(n); tot = np.zeros(n)
win = np.hanning(512)
f = np.fft.rfftfreq(512, 1 / 16000)
bv = (f >= 300) & (f <= 3400)
for i in range(n):
    s = au[i * hop:i * hop + 512]
    if len(s) < 512: break
    sp = np.abs(np.fft.rfft(s * win)) ** 2
    voz[i] = sp[bv].sum(); tot[i] = sp.sum() + 1e-12
# Envolvente suavizada (100 ms) en dB.
k = np.ones(10) / 10
vdb = 10 * np.log10(np.convolve(voz, k, 'same') + 1e-10)

# Video: franja de subtítulos en gris, ancho 480.
probe = subprocess.run([ff, '-v', 'error', '-i', a.video], capture_output=True, text=True, errors='ignore').stderr
cmd = [ff, '-v', 'error', *rango, '-i', a.video, '-an', '-vf',
       f'fps={a.fps},crop=iw:ih*{y1 - y0:.3f}:0:ih*{y0:.3f},scale=480:-2,format=gray', '-f', 'rawvideo', '-']
p = subprocess.run(cmd, capture_output=True)
raw = np.frombuffer(p.stdout, np.uint8)
# Alto de la franja: deducido del tamaño.
frames_guess = None
for h in range(8, 400, 2):
    if len(raw) % (480 * h) == 0 and abs(len(raw) // (480 * h) - len(au) / 16000 * a.fps) < a.fps * 3:
        frames_guess = h; break
if not frames_guess:
    sys.exit('no se pudo deducir el alto de la franja')
H = frames_guess
fr = raw.reshape(-1, H, 480)
# Texto: píxeles claros con un borde oscuro a 1-2 px (las letras llevan contorno negro), en el centro.
c = fr[:, :, 60:420].astype(np.int16)
osc = np.zeros_like(c, bool)
for dx in (1, 2):
    osc[:, :, dx:] |= c[:, :, :-dx] < 80
    osc[:, :, :-dx] |= c[:, :, dx:] < 80
mask = (c > 190) & osc
brillo = mask.mean(axis=(1, 2))
hay = brillo > a.umbral
dif = np.zeros(len(fr))
dif[1:] = (mask[1:] ^ mask[:-1]).mean(axis=(1, 2))

eventos = []  # (t, tipo)
for i in range(1, len(fr)):
    t = a.desde + i / a.fps
    if hay[i] and not hay[i - 1]:
        eventos.append((t, 'aparece', i))
    elif not hay[i] and hay[i - 1]:
        eventos.append((t, 'desaparece', i))
    elif hay[i] and hay[i - 1] and dif[i] > 0.01 and (not eventos or t - eventos[-1][0] > 0.3):
        eventos.append((t, 'cambia', i))

# Inicios de voz: subida de la envolvente de >8 dB por encima del mínimo de los 400 ms previos.
ini = []
for i in range(40, len(vdb)):
    if vdb[i] - vdb[i - 40:i].min() > 10 and vdb[i] > -45 and (not ini or i / 100 - ini[-1] > 0.35):
        ini.append(a.desde + i / 100)
ini = np.array(ini)

if a.muestras: os.makedirs(a.muestras, exist_ok=True)
print(f'{len(fr)} cuadros de franja ({H}px), {len(au) / 16000:.1f} s de audio, {len(ini)} inicios de voz')
print('   t(s)  evento      voz más cercana  desfase(voz-subt)')
for t, tipo, i in eventos:
    if tipo == 'desaparece':
        print(f'{t:7.2f}  {tipo}'); continue
    d = ini - t
    j = np.argmin(np.abs(d)) if len(d) else None
    txt = f'{ini[j]:7.2f}  {d[j]:+.2f}' if j is not None else '-'
    print(f'{t:7.2f}  {tipo:10s}  {txt}')
    if a.muestras:
        Image.fromarray(fr[min(i + 3, len(fr) - 1)]).save(os.path.join(a.muestras, f'{t:07.2f}-{tipo}.png'))

# Imagen: arriba envolvente de voz, abajo presencia de subtítulo, marcas de inicios.
dur = len(au) / 16000
W, Hh = max(1200, int(dur * 40)), 220
img = Image.new('RGB', (W, Hh), 'white'); d = ImageDraw.Draw(img)
def x(t): return int((t - a.desde) / dur * (W - 1))
lo, hi = np.percentile(vdb, 5), vdb.max()
pts = [(x(a.desde + i / 100), 120 - int(100 * (v - lo) / max(hi - lo, 1e-6))) for i, v in enumerate(vdb[::2] if False else vdb)]
d.line(pts[::3], fill=(40, 90, 200))
for i in range(len(fr)):
    if hay[i]: d.line([(x(a.desde + i / a.fps), 140), (x(a.desde + i / a.fps), 170)], fill=(30, 30, 30))
for t in ini: d.line([(x(t), 0), (x(t), 135)], fill=(220, 40, 40))
for t, tipo, _ in eventos:
    if tipo != 'desaparece': d.line([(x(t), 135), (x(t), 200)], fill=(20, 150, 40))
for s in range(int(a.desde), int(a.desde + dur), 5):
    d.text((x(s) + 2, 202), str(s), fill='black'); d.line([(x(s), 195), (x(s), 220)], fill='gray')
out = os.path.splitext(a.video)[0] + '-sincro.png'
img.save(out); print(out)
