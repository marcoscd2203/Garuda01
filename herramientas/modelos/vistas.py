"""Dibuja tres vistas en alambre (arriba, lado, frente) de una lista de piezas [(nombre, pos Nx3, caras)]."""
import numpy as np
from PIL import Image, ImageDraw

def dibujar(piezas, ruta, ancho=600, destacar=()):
    todos = np.vstack([np.asarray(p, float) for _, p, _ in piezas if len(p)])
    lo, hi = todos.min(0), todos.max(0)
    esc = (ancho - 20) / max(hi - lo)
    vistas = [(0, 2), (0, 1), (2, 1)]
    img = Image.new('RGB', (ancho * 3, ancho), 'white'); d = ImageDraw.Draw(img)
    for n, (i, j) in enumerate(vistas):
        for nom, P, caras in piezas:
            P = np.asarray(P, float)
            if not len(P): continue
            col = (200, 0, 0) if nom.startswith(destacar) else (0, 0, 0)
            x = n * ancho + 10 + (P[:, i] - lo[i]) * esc
            y = ancho - 10 - (P[:, j] - lo[j]) * esc
            for c in caras:
                pts = [(x[k], y[k]) for k in c]
                d.line(pts + [pts[0]], fill=col)
    img.save(ruta)
    return lo, hi
