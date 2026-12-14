"""Silueta del avión en el indicador de daños del HUD (hijo 5 de la entrada del modelo: 128x128 ARGB, blanco, y el
dibujo en el alfa). Se saca del modelo propio visto desde arriba: relleno tenue, contorno y las líneas de sus piezas.

    python silueta_hud.py SALIDA.png       (vista ampliada)
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

AQUI = Path(__file__).resolve().parent
sys.path[:0] = [str(AQUI), str(AQUI.parent / 'modelos')]

LADO, SS = 128, 8
CENTRO_X, ALTO, LARGO = 53.0, 1.5, 104.0       # como las del juego: el avión en los primeros 106 píxeles
RELLENO, CONTORNO, LINEA = 77, 205, 165
# Piezas que se distinguen (principio del nombre -> número); lo que no sale aquí no se dibuja.
PIEZAS = (('fuselaje', 1), ('toma_dorsal', 9), ('toma_', 2), ('ala_', 3), ('lerx', 3), ('lengua_flap', 3), ('lengua_aleron', 3),
          ('flap', 4), ('aleron', 5), ('estabilizador', 6), ('tobera', 7), ('marco_cupula', 8), ('cupula', 8),
          ('carenado', 3), ('deriva', 9), ('timon', 9), ('lengua_timon', 9), ('sonda', 1))


def _linea(m, ancho):
    """Borde de una máscara (SS por píxel) de `ancho` píxeles finales, reducido a LADO."""
    k = int(ancho * SS) | 1
    im = Image.fromarray(m.astype(np.uint8) * 255)
    dentro = np.array(im) > 0
    borde = dentro & ~(np.array(im.filter(ImageFilter.MinFilter(k))) > 0)
    return np.array(Image.fromarray(borde.astype(np.uint8) * 255).resize((LADO, LADO), Image.BOX), float) / 255


def silueta(av) -> np.ndarray:
    """RGBA de 128x128 del avión (modelo_propio.Avion)."""
    tri, num = [], []
    for nombre, m in [(p.nombre, p.malla) for p in av.partes] + [('cupula', av.cupula)]:
        n = next((k for pre, k in PIEZAS if nombre.startswith(pre)), 0)
        if n:
            tri.append(m.pos[m.tris])
            num.append(np.full(len(m.tris), n))
    tri, num = np.concatenate(tri), np.concatenate(num)
    z1, z0 = tri[..., 2].max(), tri[..., 2].min()
    e = LARGO / (z1 - z0) * SS
    xy = np.stack([CENTRO_X * SS - tri[..., 0] * e, ALTO * SS + (z1 - tri[..., 2]) * e], -1)
    ids = Image.new('L', (LADO * SS, LADO * SS), 0)
    d = ImageDraw.Draw(ids)
    for k in np.argsort(tri[..., 1].mean(1), kind='stable'):      # de abajo arriba
        d.polygon([tuple(q) for q in xy[k]], fill=int(num[k]))
    ids = np.array(ids.filter(ImageFilter.MedianFilter(5)))
    todo = ids > 0
    a = np.array(Image.fromarray(todo.astype(np.uint8) * 255).resize((LADO, LADO), Image.BOX), float) / 255 * RELLENO
    for n in sorted({k for _, k in PIEZAS}):
        a = np.maximum(a, np.clip(_linea(ids == n, 1.0) * 2, 0, 1) * (CONTORNO if n in (8, 9) else LINEA))
    a = np.maximum(a, np.clip(_linea(todo, 1.1) * 1.6, 0, 1) * CONTORNO)
    return np.concatenate([np.full((LADO, LADO, 3), 255, np.uint8), a.round().clip(0, 255).astype(np.uint8)[..., None]], -1)


if __name__ == '__main__':
    import modelo_propio
    Image.fromarray(silueta(modelo_propio.avion())[..., 3]).resize((768, 768), Image.NEAREST).save(sys.argv[1])
