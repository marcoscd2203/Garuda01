"""F-15 S/MTD (avión 17 del mod): diseño sobre el F-15E de AC6 (entrada 378), con piezas propias hechas por código.

El S/MTD (USAF 71-0290) era un F-15B biplaza con:
  - canards sobre las tomas, derivados de los estabilizadores del F/A-18 (unos 20° de diedro hacia arriba);
  - toberas 2D rectangulares con vectorización de ±20° y reversa;
  - sin los depósitos conformes (CFT) del F-15E.
Aquí solo se monta y se mira (vistas de Blender); el paquete del juego viene después.

    python f15mtd.py CARPETA [--blender RUTA]
"""
import argparse
import json
import struct
import subprocess
import sys
import time
from pathlib import Path

import numpy as np
from PIL import Image

AQUI = Path(__file__).resolve().parent
sys.path[:0] = [str(AQUI), str(AQUI.parent / 'modelos'), str(AQUI.parent / 'traduccion')]

from disco import Disco  # noqa: E402
from ac6_formatos import fhm_get  # noqa: E402
import ndxr  # noqa: E402
import ntxr  # noqa: E402
import animaciones as an  # noqa: E402
import vista_blender as vb  # noqa: E402

F15E = 378
PINTURAS = (379, 380, 381)
EXTERIOR, TEXTURAS = 14, 20


class Malla:
    def __init__(self, pos, nrm, uv, tris):
        self.pos, self.nrm, self.uv, self.tris = (np.asarray(pos, float), np.asarray(nrm, float),
                                                  np.asarray(uv, float), np.asarray(tris, int).reshape(-1, 3))


def unir(mallas):
    pos, nrm, uv, tris, n = [], [], [], [], 0
    for m in mallas:
        pos.append(m.pos); nrm.append(m.nrm); uv.append(m.uv); tris.append(m.tris + n); n += len(m.pos)
    return Malla(np.vstack(pos), np.vstack(nrm), np.vstack(uv), np.vstack(tris))


def mundo(esq: an.Esqueleto, h: int) -> np.ndarray:
    t = np.zeros(3)
    while 0 <= h < esq.n:
        t += esq.traslacion(h)
        h = esq.padre[h]
        if h == 0xFFFFFFFF:
            break
    return t


def f15e(d: Disco):
    """Exterior del F-15E en ejes de AC6 (x izquierda, y arriba, z morro): [(nombre del objeto, malla)] y la difusa."""
    ent = d.entry(F15E)
    ext = fhm_get(ent, (0, EXTERIOR))
    esq = an.Esqueleto(fhm_get(ent, (0, 2)), fhm_get(ent, (0, 3)))
    h, objs = ndxr.leer(ext)
    out = []
    for ob in objs:
        base = mundo(esq, ob.hueso) if ob.hueso >= 0 else np.zeros(3)
        for pl in ob.polis:
            if not pl.caras or not pl.uv:
                continue
            nrm = pl.nrm if len(pl.nrm) == len(pl.pos) else [(0, 1, 0)] * len(pl.pos)
            out.append((ob.nombre.split('_')[0], Malla(np.asarray(pl.pos) + base, nrm, pl.uv, pl.caras)))
    # Una sola difusa (la de la pintura, entrada 379, hijo (0, 3)) para todo el exterior.
    pin = fhm_get(d.entry(PINTURAS[0]), (0, 3))
    dif = ntxr.decodificar(pin, ntxr.listar(pin)[0])
    return out, dif


# ---- Piezas propias -----------------------------------------------------------------------------------------------
# Medidas del F-15E de AC6 (metros; x izquierda, y arriba, z morro): toberas redondas centradas en x = ±0,78, y = 0,
# radio ~0,62, de z = -2,45 a -2,9 (pétalos hasta -3,7); tomas de x = 0,5 a 1,9 y de y = -0,8 a 0,65 entre z = 4 y 7,5.
TOBERA_X, TOBERA_Y, TOBERA_R, TOBERA_Z0 = 0.78, 0.0, 0.66, -2.25
# Tobera 2D del S/MTD: tramo de transición redondo -> rectángulo y caja con los flaps de arriba y abajo, que
# convergen hacia la salida (vectorización ±20° y reversa en el avión de verdad).
TOBERA_ANCHO, TOBERA_ALTO, TOBERA_SALIDA = 1.22, 0.92, 0.56
TOBERA_Z1, TOBERA_Z2 = -2.95, -3.95
# Canards (estabilizadores del F/A-18 adaptados): eje de giro sobre la toma, diedro de 20°.
CANARD_RAIZ = np.array([1.72, 0.42, 6.05])          # punto medio de la cuerda en la raíz
CANARD_CUERDA_RAIZ, CANARD_CUERDA_PUNTA, CANARD_ENVERGADURA = 2.05, 0.78, 1.95
CANARD_FLECHA, CANARD_DIEDRO = 40.0, 20.0


def normales(pos, tris):
    n = np.zeros_like(pos)
    a, b, c = pos[tris[:, 0]], pos[tris[:, 1]], pos[tris[:, 2]]
    f = np.cross(b - a, c - a)
    for k in range(3):
        np.add.at(n, tris[:, k], f)
    return n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)


def lofting(anillos, uv, cerrar_ultimo=False, al_reves=False):
    """Malla que une anillos de igual número de puntos (cada uno, cerrado). uv: un solo punto de la difusa."""
    A = np.asarray(anillos, float)
    n, m = A.shape[:2]
    pos = A.reshape(-1, 3)
    tris = []
    for i in range(n - 1):
        for j in range(m):
            a, b = i * m + j, i * m + (j + 1) % m
            c, e = a + m, b + m
            tris += [(a, c, b), (b, c, e)]
    if cerrar_ultimo:
        centro = len(pos)
        pos = np.vstack([pos, A[-1].mean(0)])
        tris += [((n - 1) * m + j, centro, (n - 1) * m + (j + 1) % m) for j in range(m)]
    tris = np.array(tris)
    if al_reves:
        tris = tris[:, ::-1]
    return Malla(pos, normales(pos, tris), np.tile(uv, (len(pos), 1)), tris)


def rect_redondo(cx, cy, ancho, alto, radio, n=24):
    """Contorno de un rectángulo de esquinas redondas (n puntos, sentido antihorario visto desde atrás)."""
    t = np.linspace(0, 2 * np.pi, n, endpoint=False)
    c, s = np.cos(t), np.sin(t)
    # superelipse: exponente alto = casi rectángulo
    e = 2.0 / max(radio, 1e-3)
    x = np.sign(c) * np.abs(c) ** (2 / e) * ancho / 2
    y = np.sign(s) * np.abs(s) ** (2 / e) * alto / 2
    return np.stack([cx + x, cy + y], 1)


def tobera(lado: int, uv_metal, uv_oscuro):
    """Tobera 2D de un motor (lado 1 = izquierda, x > 0)."""
    cx = lado * TOBERA_X
    anillos = []
    pasos = [(TOBERA_Z0, 0.0, TOBERA_R * 2, TOBERA_R * 2), (TOBERA_Z0 - 0.18, 0.35, None, None),
             (TOBERA_Z1, 1.0, TOBERA_ANCHO, TOBERA_ALTO), (TOBERA_Z1 - 0.35, 1.0, TOBERA_ANCHO, TOBERA_ALTO * 0.96),
             (TOBERA_Z2, 1.0, TOBERA_ANCHO * 0.98, TOBERA_SALIDA)]
    for z, f, w, h in pasos:
        w = w or TOBERA_R * 2 * (1 - f) + TOBERA_ANCHO * f
        h = h or TOBERA_R * 2 * (1 - f) + TOBERA_ALTO * f
        radio = 1.0 - 0.85 * f            # 1 = círculo; 0,15 = esquinas casi rectas
        xy = rect_redondo(cx, TOBERA_Y, w, h, radio)
        anillos.append(np.column_stack([xy, np.full(len(xy), z)]))
    fuera = lofting(anillos, uv_metal, al_reves=lado < 0)
    # Conducto oscuro: el mismo contorno de la salida un poco hacia dentro, hasta el fondo.
    dentro_an = []
    for z, w, h in ((TOBERA_Z2, TOBERA_ANCHO * 0.98 - 0.08, TOBERA_SALIDA - 0.08), (TOBERA_Z1, TOBERA_ANCHO - 0.1,
                                                                                    TOBERA_ALTO - 0.12)):
        xy = rect_redondo(cx, TOBERA_Y, w, h, 0.15)
        dentro_an.append(np.column_stack([xy, np.full(len(xy), z)]))
    dentro = lofting(dentro_an, uv_oscuro, cerrar_ultimo=True, al_reves=lado < 0)
    labio = lofting([anillos[-1], dentro_an[0]], uv_metal, al_reves=lado < 0)
    # Rejillas de la reversa: tres listones arriba y tres abajo sobre la caja.
    listones = []
    for k in range(3):
        z = TOBERA_Z1 - 0.06 - 0.11 * k
        for sy in (1, -1):
            y = TOBERA_Y + sy * (TOBERA_ALTO / 2 + 0.012)
            xy = rect_redondo(cx, y, TOBERA_ANCHO * 0.7, 0.025, 0.2, n=8)
            listones.append(lofting([np.column_stack([xy, np.full(8, z)]), np.column_stack([xy, np.full(8, z - 0.05)])],
                                    uv_oscuro, al_reves=lado < 0))
    return unir([fuera, dentro, labio] + listones)


def canard(lado: int, uv):
    """Canard de un lado: perfil delgado con flecha en el borde de ataque y diedro, desde la toma hacia fuera."""
    perfil = np.array([[0.5, 0], [0.3, 0.45], [0.0, 0.6], [-0.3, 0.45], [-0.5, 0.0], [-0.3, -0.3], [0.0, -0.4],
                       [0.3, -0.3]])  # (cuerda, grosor relativo): borde de ataque en +0,5
    secciones = []
    for f in np.linspace(0, 1, 5):
        cuerda = CANARD_CUERDA_RAIZ * (1 - f) + CANARD_CUERDA_PUNTA * f
        grosor = 0.07 * (1 - f) + 0.03 * f
        s = f * CANARD_ENVERGADURA
        # borde de ataque con flecha: el centro de la cuerda se retrasa
        z_ba = CANARD_CUERDA_RAIZ / 2 - s * np.tan(np.radians(CANARD_FLECHA))
        zc = z_ba - cuerda / 2
        pts = np.column_stack([np.full(8, s), perfil[:, 1] * grosor, zc + perfil[:, 0] * cuerda])
        secciones.append(pts)
    S = np.array(secciones)
    d = np.radians(CANARD_DIEDRO)
    x = S[..., 0] * np.cos(d) - S[..., 1] * np.sin(d)
    y = S[..., 0] * np.sin(d) + S[..., 1] * np.cos(d)
    S = np.stack([CANARD_RAIZ[0] + x, CANARD_RAIZ[1] + y, CANARD_RAIZ[2] + S[..., 2]], -1)
    S[..., 0] *= lado
    return lofting(S, uv, cerrar_ultimo=True, al_reves=lado < 0)


def uvs(objetos, dif):
    """Puntos de la difusa del F-15E para las piezas propias: metal de las toberas, gris de los estabilizadores y el
    texel más oscuro (conductos)."""
    uv_de = lambda nombre: np.mean(np.vstack([m.uv for n, m in objetos if n == nombre]), 0)  # noqa: E731
    rgb = dif[..., :3].astype(float)
    g = rgb.sum(-1)
    iy, ix = np.unravel_index(np.argmin(g), g.shape)
    oscuro = np.array([(ix + 0.5) / dif.shape[1], (iy + 0.5) / dif.shape[0]])
    # Metal de las toberas: gris oscuro y sin color (el de los pétalos del F-15E es casi blanco y en el juego las
    # toberas salían blancas, prueba-20261215-134724). Se busca en un entorno de 3x3 parejo para no caer en un borde.
    lum = rgb.mean(-1)
    sat = rgb.max(-1) - rgb.min(-1)
    pareja = np.zeros_like(lum)
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            pareja = np.maximum(pareja, np.abs(np.roll(np.roll(lum, dy, 0), dx, 1) - lum))
    coste = np.abs(lum - 62) + 2 * sat + 4 * pareja
    iy, ix = np.unravel_index(np.argmin(coste), coste.shape)
    metal = np.array([(ix + 0.5) / dif.shape[1], (iy + 0.5) / dif.shape[0]])
    return metal, uv_de('elvl01'), oscuro


def tobera_redonda(pos, tris):
    """Triángulos del cuerpo que son la tobera redonda de un motor (detrás de z = -2,25)."""
    c = pos[tris].mean(1)
    r = np.hypot(np.abs(c[:, 0]) - TOBERA_X, c[:, 1] - TOBERA_Y)
    return (c[:, 2] < TOBERA_Z0 + 0.02) & (r < TOBERA_R + 0.16)


def piezas_propias(uv_metal, uv_gris, uv_oscuro):
    out = []
    for lado in (1, -1):
        out += [tobera(lado, uv_metal, uv_oscuro), canard(lado, uv_gris)]
    return unir(out)


def s_mtd(objetos, dif):
    """Del F-15E de AC6 al F-15 S/MTD: fuera las toberas redondas, toberas 2D y canards propios."""
    piezas = []
    for n, m in objetos:
        if n.startswith(('nzln', 'swp')):   # pétalos redondos y pilones de armas (el S/MTD no los llevaba)
            continue
        if n == 'p':        # cuerpo: sin la tobera redonda de cada motor
            m = Malla(m.pos, m.nrm, m.uv, m.tris[~tobera_redonda(m.pos, m.tris)])
        piezas.append(m)
    piezas.append(piezas_propias(*uvs(objetos, dif)))
    return unir(piezas)


# ---- Para el juego -------------------------------------------------------------------------------------------------
def _tangentes(nrm):
    """Tangente y bitangente de relleno para las piezas propias (el mapa de normales del F-15E no las cubre)."""
    eje = np.where(np.abs(nrm[:, 1:2]) < 0.9, [[0.0, 1.0, 0.0]], [[1.0, 0.0, 0.0]])
    t = np.cross(eje, nrm)
    t /= np.maximum(np.linalg.norm(t, axis=1, keepdims=True), 1e-9)
    return t, np.cross(nrm, t)


def exterior_juego(d: Disco) -> bytes:
    """Hijo (0, 14) del F-15E convertido en S/MTD: el cuerpo (objeto 0, en el hueso raíz) sin las toberas redondas y
    con las piezas propias en su polígono 0; los pétalos (nzln*) y los pilones (swp*) quedan degenerados (ocultos)."""
    import ndxr_escribir as nw
    ent = d.entry(F15E)
    ext = fhm_get(ent, (0, EXTERIOR))
    h, objs = ndxr.leer(ext)
    if objs[0].hueso != 0 or not objs[0].nombre.startswith('p_f15e_body'):
        raise SystemExit('el objeto 0 del F-15E no es el cuerpo en el hueso raíz')
    nuevos = {}
    for pi, pl in enumerate(objs[0].polis):
        if pl.tipo_uv != 0x11 or pl.tipo_vert not in (6, 7):
            raise SystemExit(f'polígono {pi} del cuerpo con vértices {pl.tipo_vert:x}/{pl.tipo_uv:x}')
        campos = [('pos', '>f4', (3,)), ('n', '>f2', (4,))]
        if pl.tipo_vert == 7:
            campos += [('t', '>f2', (4,)), ('b', '>f2', (4,))]
        campos += [('uv', '>f4', (2,))]
        a = np.frombuffer(ext, np.dtype(campos), pl.n_vert, h['p_vert'] + pl.ofs_vert)
        pos = a['pos'].astype(float)
        nrm = a['n'][:, :3].astype(float)
        tan = a['t'][:, :3].astype(float) if pl.tipo_vert == 7 else np.zeros_like(nrm)
        bit = a['b'][:, :3].astype(float) if pl.tipo_vert == 7 else np.zeros_like(nrm)
        tris = np.asarray(pl.caras, int).reshape(-1, 3)
        tris = tris[~tobera_redonda(pos, tris)]
        if pi == 0:
            objetos, dif = f15e(d)
            pz = piezas_propias(*uvs(objetos, dif))
            t, b = _tangentes(pz.nrm)
            tris = np.vstack([tris, pz.tris + len(pos)])
            pos, nrm = np.vstack([pos, pz.pos]), np.vstack([nrm, pz.nrm])
            tan, bit = np.vstack([tan, t]), np.vstack([bit, b])
            uv = np.vstack([a['uv'].astype(float), pz.uv])
        else:
            uv = a['uv'].astype(float)
        partes = nw.trozos(nw.Malla(pos, nrm, tan, bit, uv, tris))
        if len(partes) != 1:
            raise SystemExit(f'el polígono {pi} del cuerpo necesita {len(partes)} trozos')
        nuevos[(0, pi)] = partes[0]
    fuera = {i for i, o in enumerate(objs) if o.nombre.startswith(('nzln', 'swp'))}
    conservar = [i for i in range(len(objs)) if i and i not in fuera]
    print(f'  exterior: {sum(len(m.tris) for m in nuevos.values())} triángulos en el cuerpo; {len(fuera)} objetos ocultos')
    return nw.reconstruir(ext, nuevos, conservar)


def paquete_prueba(d: Disco, salida: Path):
    """Solo pruebas locales: el S/MTD escrito encima del F-15E (fila 378), en un paquete AC6AV001."""
    from ac6_formatos import fhm_replace
    import construir
    modelo = fhm_replace(d.entry(F15E), (0, EXTERIOR), exterior_juego(d))
    construir.empaquetar([(F15E, modelo)], d, salida, en_hueco=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('carpeta', type=Path)
    ap.add_argument('--blender')
    ap.add_argument('--sin-render', action='store_true')
    ap.add_argument('--prueba-en-hueco', type=Path, metavar='PAQUETE',
                    help='solo pruebas locales: paquete con el S/MTD encima del F-15E; nunca se instala')
    a = ap.parse_args()
    if a.prueba_en_hueco:
        paquete_prueba(Disco(), a.prueba_en_hueco)
        return
    out = a.carpeta.resolve()
    out.mkdir(parents=True, exist_ok=True)
    (out / 'listo.txt').unlink(missing_ok=True)
    objetos, dif = f15e(Disco())
    cuerpo = s_mtd(objetos, dif)
    print(len(objetos), 'mallas;', len(cuerpo.pos), 'vértices; caja', cuerpo.pos.min(0), cuerpo.pos.max(0))
    if a.sin_render:
        return
    Image.fromarray(dif).save(out / 'difusa.png')
    vb.a_obj(cuerpo, out / 'cuerpo.obj')
    esc = [{'obj': 'cuerpo.obj', 'textura': 'difusa.png'}]
    (out / 'escena.json').write_text(json.dumps({'mallas': esc, 'ojo': [0.0, 1.2, 5.0]}), encoding='utf-8')
    subprocess.Popen(vb.blender(a.blender) + ['-b', '--factory-startup', '--python', str(AQUI / 'blender_escena.py'),
                                              '--', str(out)])
    for _ in range(600):
        if (out / 'listo.txt').exists():
            print(f'vistas en {out}')
            return
        time.sleep(1)
    raise SystemExit('Blender no terminó en 10 minutos')


if __name__ == '__main__':
    main()
