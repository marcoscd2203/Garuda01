"""Piloto del exterior: el mismo que llevan los aviones de AC6 (polígono 2 del cuerpo del F-2A, entrada 366, hijo 14), con su
textura, que está en un rincón de cada pintura (la del F-2A, entrada 367). Se lee del disco del usuario al construir,
como el resto de la plantilla: no se guarda en el repositorio.

Hasta el 14/12/2026 el Harrier llevaba un piloto propio hecho de elipsoides, que al usuario le parecía horrible.
"""
import numpy as np

import ndxr
import ntxr
import ndxr_escribir as nw
import piezas as pz
from ac6_formatos import fhm_get

ENT_MODELO, ENT_PINTURA = 366, 367
CASCO = np.array([0, 0.965, 5.915])     # centro del casco del piloto propio, que encaja en el asiento y bajo la cúpula
ORIGEN = (600, 600)                     # píxel de la mitad libre (derecha) de la textura mecánica (1024) donde va su recorte
MARGEN = 4


def extraer(d):
    """(malla del piloto en su sitio del Harrier con UV en la textura mecánica, recorte RGBA de su textura)."""
    _, objs = ndxr.leer(fhm_get(d.entry(ENT_MODELO), (0, 14)))
    p = objs[0].polis[2]
    pos, nrm, uv = np.array(p.pos, float), np.array(p.nrm, float), np.array(p.uv, float) % 1.0
    tris = np.array(p.caras, np.int64)
    nt = fhm_get(d.entry(ENT_PINTURA), (0, 3))
    c = ntxr.listar(nt)[0]
    img = ntxr.decodificar(nt, c)
    W, H = c['w'], c['h']
    x0, y0 = int(uv[:, 0].min() * W) - MARGEN, int(uv[:, 1].min() * H) - MARGEN
    x1, y1 = int(np.ceil(uv[:, 0].max() * W)) + MARGEN, int(np.ceil(uv[:, 1].max() * H)) + MARGEN
    recorte = img[y0:y1, x0:x1].copy()
    # A su sitio: el casco donde estaba el del piloto propio.
    casco = pos[pos[:, 1] > pos[:, 1].max() - 0.15].mean(0)
    casco[0] = 0
    pos = pos + (CASCO - casco)
    # UV en la textura mecánica (1024 de ancho y alto, a la misma escala que la pintura del F-2A, que es de 1024).
    u = (uv[:, 0] * W - x0 + ORIGEN[0]) / 1024
    v = (uv[:, 1] * H - y0 + ORIGEN[1]) / 1024
    return pz.hacer(pos, nrm, np.stack([u, v], 1), tris), recorte


def pegar(texturas, recorte):
    """Pone el recorte en la difusa (la primera) y, en las demás, el valor mediano de cada una (tela lisa)."""
    h, w = recorte.shape[:2]
    out = []
    for k, t in enumerate(texturas):
        t = t.copy()
        e = t.shape[1] / 1024
        y0, x0, y1, x1 = (int(round(a * e)) for a in (ORIGEN[1], ORIGEN[0], ORIGEN[1] + h, ORIGEN[0] + w))
        if k == 0:
            t[y0:y1, x0:x1, :recorte.shape[2]] = recorte[:y1 - y0, :x1 - x0]
            if t.shape[2] == 4 and recorte.shape[2] == 4:
                t[y0:y1, x0:x1, 3] = 255
        else:
            izq = t[:, :t.shape[1] // 2].reshape(-1, t.shape[2])
            t[y0:y1, x0:x1] = np.median(izq, axis=0).astype(t.dtype)
        out.append(t)
    return out
