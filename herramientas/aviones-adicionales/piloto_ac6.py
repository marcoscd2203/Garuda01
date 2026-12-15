"""Piloto del exterior: el mismo que llevan los aviones de AC6 (polígono 2 del cuerpo del F-2A, entrada 366, hijo 14), con su
textura, que está en un rincón de cada pintura (la del F-2A, entrada 367). Se lee del disco del usuario al construir,
como el resto de la plantilla: no se guarda en el repositorio.

Hasta el 14/12/2026 el Harrier llevaba un piloto propio hecho de elipsoides, que al usuario le parecía horrible.

15/12/2026: el usuario pidió primero un piloto más detallado y después «el mismo modelo de piloto que se usa en los otros
aviones». El de este polígono ES el de todos los aviones de AC6 por fuera (130 triángulos; el disco no trae otro con más
detalle), así que va tal cual: SUBDIVISIONES = 0 y ESCALA_TEX = 1. subdividir() y agrandar() quedan por si se quiere
volver a la versión suavizada (2 080 triángulos y textura x4 con Real-ESRGAN).
"""
import shutil
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

import ndxr
import ntxr
import ndxr_escribir as nw
import piezas as pz
from ac6_formatos import fhm_get

ENT_MODELO, ENT_PINTURA = 366, 367
CASCO = np.array([0, 0.965, 5.915])     # centro del casco del piloto propio, que encaja en el asiento y bajo la cúpula
ORIGEN = (600, 600)                     # píxel de la mitad libre (derecha) de la textura mecánica (1024) donde va su recorte
MARGEN = 4
ESCALA_TEX = 1                          # 4 = recorte de la textura agrandado (92x84 -> 368x336; cabe desde ORIGEN)
SUBDIVISIONES = 0                       # cada una multiplica los triángulos por 4
REALESRGAN = Path(__file__).resolve().parents[1] / 'remaster' / 'realesrgan' / 'realesrgan-ncnn-vulkan.exe'


def subdividir(pos, nrm, uv, tris):
    """Un paso de subdivisión con aristas curvas (triángulos PN): el punto medio de cada arista es el de la curva
    cúbica que sale de sus dos vértices tangente a sus normales. Las aristas se identifican por la posición, así que
    los vértices repetidos en las costuras de las UV reciben el mismo punto medio (sin grietas)."""
    pos, nrm, uv = (np.asarray(a, np.float64) for a in (pos, nrm, uv))
    tris = np.asarray(tris, np.int64).reshape(-1, 3)
    nrm = nrm / np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-9)
    clave = {tuple(np.round(p, 6)) for p in pos}
    ident = {c: i for i, c in enumerate(sorted(clave))}
    pid = np.array([ident[tuple(np.round(p, 6))] for p in pos])
    P, N, U = list(pos), list(nrm), list(uv)
    medio = {}

    def mitad(a, b):
        k = (a, b) if a < b else (b, a)
        if k in medio:
            return medio[k]
        p0, p1, n0, n1 = pos[a], pos[b], nrm[a], nrm[b]
        w01, w10 = np.dot(p1 - p0, n0), np.dot(p0 - p1, n1)
        # Misma posición para las dos copias de una costura: se calcula siempre desde el par ordenado por posición.
        if (pid[a], a) > (pid[b], b):
            p0, p1, n0, n1, w01, w10 = p1, p0, n1, n0, w10, w01
        p = (p0 + p1) / 2 - (w01 * n0 + w10 * n1) / 8
        n = n0 + n1
        P.append(p)
        N.append(n / max(np.linalg.norm(n), 1e-9))
        U.append((uv[a] + uv[b]) / 2)
        medio[k] = len(P) - 1
        return medio[k]

    nuevos = []
    for a, b, c in tris:
        ab, bc, ca = mitad(a, b), mitad(b, c), mitad(c, a)
        nuevos += [(a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca)]
    return np.array(P), np.array(N), np.array(U), np.array(nuevos, np.int64)


def agrandar(img, escala=ESCALA_TEX):
    """RGBA agrandado escala veces: Real-ESRGAN para el color (x4 y, si hace falta, reducido) y Lanczos para el alfa."""
    h, w = img.shape[:2]
    destino = (w * escala, h * escala)
    rgb = None
    if REALESRGAN.exists():
        tmp = Path(tempfile.mkdtemp(prefix='piloto-'))
        try:
            Image.fromarray(img[..., :3]).save(tmp / 'in.png')
            r = subprocess.run([str(REALESRGAN), '-i', str(tmp / 'in.png'), '-o', str(tmp / 'out.png'),
                                '-n', 'realesrgan-x4plus', '-s', '4'], cwd=REALESRGAN.parent, capture_output=True)
            if r.returncode == 0 and (tmp / 'out.png').exists():
                rgb = Image.open(tmp / 'out.png').convert('RGB').resize(destino, Image.LANCZOS)
        finally:
            shutil.rmtree(tmp, ignore_errors=True)
    if rgb is None:
        print('  piloto: sin Real-ESRGAN, textura agrandada con Lanczos')
        rgb = Image.fromarray(img[..., :3]).resize(destino, Image.LANCZOS)
    out = np.array(rgb)
    if img.shape[2] == 4:
        a = np.array(Image.fromarray(img[..., 3]).resize(destino, Image.LANCZOS))
        out = np.dstack([out, a])
    return out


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
    if ESCALA_TEX > 1:
        recorte = agrandar(recorte)
    # A su sitio: el casco donde estaba el del piloto propio.
    casco = pos[pos[:, 1] > pos[:, 1].max() - 0.15].mean(0)
    casco[0] = 0
    pos = pos + (CASCO - casco)
    for _ in range(SUBDIVISIONES):
        pos, nrm, uv, tris = subdividir(pos, nrm, uv, tris)
    # UV en la textura mecánica (1024 de ancho y alto): el recorte agrandado ESCALA_TEX veces desde ORIGEN.
    u = ((uv[:, 0] * W - x0) * ESCALA_TEX + ORIGEN[0]) / 1024
    v = ((uv[:, 1] * H - y0) * ESCALA_TEX + ORIGEN[1]) / 1024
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
