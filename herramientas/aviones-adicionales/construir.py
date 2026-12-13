"""Constructor del mod «Aviones adicionales»: aviones de Project Wingman en huecos del hangar de AC6.

Cada avión es una receta (recetas/*.json): de dónde salen su modelo glTF (exportado con UE Viewer),
sus pinturas y sus estadísticas de Project Wingman, y qué hueco de AC6 ocupa (entrada del modelo y
de las tres pinturas). Para añadir otro avión basta con exportarlo y escribir su receta.

Por receta:
  - modelo: el fuselaje entra en los polígonos del cuerpo del avión de AC6 (con su material de
    cuatro texturas), la cabina en el polígono de cristal; el resto de piezas quedan degeneradas.
    LOD lejano y sombra reciben una versión simplificada. Ejes: AC6 (x, y, z) = glTF (Z, Y, X),
    con la cabina en el sitio de la del avión de AC6 (la cámara de cabina no se mueve).
  - texturas (remaster.py: bordes rellenos, reducción nítida, brillo y oclusión calibrados con el F-2A):
    cada pintura de PW (difusa; {"garuda": ruta} la repinta con los colores de Garuda 1) va a la textura 0 de una pintura de AC6 y el brillo a la 1;
    oclusión y mapa de normales a las texturas del modelo.
  - estadísticas: proporciones de PW frente a su avión de referencia (F-16C) aplicadas a los
    parámetros del F-16C de AC6.

Hoy el avión solo se puede probar en local sobre el hueco de la receta (--prueba-en-hueco); el destino
es un avión nuevo (16.º) en la lista del hangar, con el F-2A intacto.

Salida: un paquete AC6AV001 que el port sirve sin tocar el disco (Source/src/ac6_aircraft_mods.cpp).
Los recursos de PW son del usuario: el paquete se queda en su equipo, nunca en el repositorio.

    python construir.py [--salida RUTA] [--vista CARPETA]
"""
import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

AQUI = Path(__file__).resolve().parent
sys.path[:0] = [str(AQUI), str(AQUI.parent / 'modelos'), str(AQUI.parent / 'traduccion')]

from disco import Disco  # noqa: E402
from ac6_formatos import fhm_get, fhm_replace, pac_compress  # noqa: E402
import ndxr  # noqa: E402
import ndxr_escribir as nw  # noqa: E402
import ntxr_escribir as tw  # noqa: E402
from remaster import Remaster  # noqa: E402

SALIDA = Path('E:/AC6/mods-locales/aviones-adicionales/aviones.pak')
# Hijos de la entrada del modelo (FHM (0, k)).
EXTERIOR, CABINA, LOD, TREN, SOMBRA, SOMBRA_SEL, TEXTURAS = 14, 15, 16, 17, 18, 19, 20
# Texturas del NTXR del modelo que usa el cuerpo: 1 = oclusión (DXT1), 2 = normales (DXT5: X en alfa, Y en verde).
TEX_OCLUSION, TEX_NORMALES = 1, 2


# ------------------------------------------------------------------ glTF

def leer_gltf(ruta: Path):
    g = json.loads(ruta.read_text())
    buf = (ruta.parent / g['buffers'][0]['uri']).read_bytes()

    def acc(i):
        a = g['accessors'][i]
        bv = g['bufferViews'][a['bufferView']]
        dt = {5126: np.float32, 5123: np.uint16, 5125: np.uint32, 5121: np.uint8}[a['componentType']]
        n = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}[a['type']]
        off = bv.get('byteOffset', 0) + a.get('byteOffset', 0)
        return np.frombuffer(buf, dt, a['count'] * n, off).reshape(a['count'], n)

    prims = []
    for p in g['meshes'][0]['primitives']:
        at = p['attributes']
        prims.append(dict(pos=acc(at['POSITION']).astype(np.float64), nrm=acc(at['NORMAL']).astype(np.float64),
                          tan=acc(at['TANGENT']).astype(np.float64), uv=acc(at['TEXCOORD_0']).astype(np.float64),
                          tris=acc(p['indices']).reshape(-1, 3).astype(np.int64)))
    return prims


def a_ac6(v):
    """glTF (X morro, Y arriba, Z derecha) -> AC6 (x lateral, y arriba, z morro)."""
    return v[:, [2, 1, 0]]


def malla(p, desplazamiento) -> nw.Malla:
    bit = np.cross(p['nrm'], p['tan'][:, :3]) * p['tan'][:, 3:4]
    m = nw.Malla(a_ac6(p['pos']) + desplazamiento, a_ac6(p['nrm']), a_ac6(p['tan'][:, :3]), a_ac6(bit),
                 p['uv'].copy(), p['tris'])
    return nw.orientar(m)


def unir(a: nw.Malla, b: nw.Malla) -> nw.Malla:
    return nw.Malla(*(np.concatenate([x, y]) for x, y in zip(
        (a.pos, a.nrm, a.tan, a.bit, a.uv), (b.pos, b.nrm, b.tan, b.bit, b.uv))), np.concatenate([a.tris, b.tris + len(a.pos)]))


# ------------------------------------------------------------------ texturas

def imagen(ruta: Path, tam: int) -> np.ndarray:
    im = Image.open(ruta).convert('RGB').resize((tam, tam), Image.LANCZOS)
    a = np.array(im)
    return np.concatenate([a, np.full(a.shape[:2] + (1,), 255, np.uint8)], 2)


# Gris azulado de la pintura predeterminada de Garuda 1 (difusa del F-2A, entrada 367: dominante 64/72/80).
GARUDA = (68, 78, 88)


def pintura_garuda(img: np.ndarray, ref=GARUDA) -> np.ndarray:
    """Repinta una difusa de PW con el gris azulado de Garuda 1: conserva desgaste y paneles (luminancia
    relativa), quita el óxido y tapa las escarapelas amarillas; rojos, blancos y piezas oscuras se quedan."""
    a = img[..., :3].astype(np.float32)
    L = a.mean(-1)
    mx, mn = a.max(-1), a.min(-1)
    sat = (mx - mn) / np.maximum(mx, 1)
    rojo = (a[..., 0] > 1.6 * a[..., 1]) & (a[..., 0] > 90)
    pintura = (sat < 0.5) & (L > 25) & (L < 150) & ~rojo
    amarillo = (a[..., 0] > 120) & (a[..., 1] > 90) & (a[..., 2] < 0.55 * a[..., 1])
    m = Image.fromarray((amarillo * 255).astype(np.uint8))
    esc = np.array(m.filter(ImageFilter.MaxFilter(9)).filter(ImageFilter.MaxFilter(9))) > 0
    ref = np.array(ref, np.float32)
    media = np.median(L[pintura])
    out = a.copy()
    # Luminancia relativa comprimida por arriba: los paneles claros de PW (tomas de aire) quedan como chapa algo
    # más clara, no blanca; con el brillo del juego se quemaban.
    r = L / media
    r = np.where(r > 1, np.minimum(r ** 0.4, 1.18), r ** 0.85)
    out[pintura] = np.clip(ref * r[pintura][:, None], 0, 255)
    lp = np.where(pintura & ~esc, L, media).astype(np.uint8)
    lr = np.array(Image.fromarray(lp).filter(ImageFilter.GaussianBlur(20))).astype(np.float32)
    out[esc] = np.clip(ref * (lr / media)[esc][:, None], 0, 255)
    return np.concatenate([out.astype(np.uint8), img[..., 3:]], 2)


def difusa(rm: Remaster, raiz: Path, p) -> np.ndarray:
    """Una pintura de la receta (remasterizada): ruta de PW, o {"garuda": ruta} para repintarla con los
    colores de Garuda 1."""
    if isinstance(p, dict):
        return pintura_garuda(rm.difusa(rm.fuente(raiz / p['garuda'])))
    return rm.difusa(rm.fuente(raiz / p))


def punto_oscuro(img: np.ndarray):
    """UV del bloque más oscuro y liso de la difusa (para el cristal de la cabina)."""
    h, w = img.shape[:2]
    b = img[..., :3].astype(np.float32).reshape(h // 16, 16, w // 16, 16, 3).mean((1, 3)).sum(-1)
    y, x = np.unravel_index(b.argmin(), b.shape)
    return (x * 16 + 8) / w, (y * 16 + 8) / h


# ------------------------------------------------------------------ estadísticas

def parametros(ref: bytes, pw: dict, pw_ref: dict, receta: dict) -> bytes:
    """Bloque de parámetros de AC6 (campos 544-1295) con las proporciones de PW."""
    b = bytearray(ref)

    def esc(campos, k):
        for c in campos:
            o = c - 544
            struct.pack_into('>f', b, o, struct.unpack_from('>f', b, o)[0] * k)

    r = {k: pw[k] / pw_ref[k] for k in ('MaxSpeed', 'Acceleration', 'RollSpeed', 'TurnSpeed', 'YawSpeed')}
    esc([928, 932], r['MaxSpeed'])                 # velocidades máximas
    esc([968], r['Acceleration'])                  # empuje
    esc(range(544, 556, 4), r['RollSpeed'])        # alabeo
    esc(range(1036, 1076, 4), r['TurnSpeed'])      # tabla de giro por velocidad
    esc(range(592, 604, 4), r['YawSpeed'])         # guiñada
    if receta.get('velocidad_minima'):
        struct.pack_into('>f', b, 1280 - 544, receta['velocidad_minima'])
    return bytes(b), r


# ------------------------------------------------------------------ receta

def construir(receta: dict, d: Disco, vista: Path | None):
    raiz = Path(receta['raiz'])
    hueco = receta['hueco']
    prims = leer_gltf(raiz / receta['gltf'])
    pf, pc = prims[receta['primitivas']['fuselaje']], prims[receta['primitivas']['cabina']]
    centro_cabina = a_ac6(pc['pos']).mean(0)
    desp = np.array(hueco['cabina_ac6']) - centro_cabina
    desp[0] = 0.0
    cuerpo = malla(pf, desp)
    cabina = malla(pc, desp)
    print(f"  {receta['nombre']}: {len(cuerpo.tris)} triángulos de fuselaje, {len(cabina.tris)} de cabina; "
          f"desplazamiento {np.round(desp, 2).tolist()}")

    rm = Remaster(pf['uv'], pf['tris'], raiz / receta['orm'], raiz / receta['normal'])
    difusas = [difusa(rm, raiz, p) for p in receta['pinturas']]
    u, v = punto_oscuro(difusas[1 if isinstance(receta['pinturas'][0], dict) else 0])
    cabina.uv[:] = (u, v)

    modelo = d.entry(hueco['modelo'])
    # Exterior: cuerpo en los polígonos de cuatro texturas del objeto 0, cabina en el de cristal.
    ext = fhm_get(modelo, (0, EXTERIOR))
    h, objs = ndxr.leer(ext, geometria=False)
    cuatro = [i for i, p in enumerate(objs[0].polis) if p.tipo_vert == 7 and sum(1 for m in p.mats if m) >= 1]
    cristal = [i for i, p in enumerate(objs[0].polis) if p.tipo_vert == 6][-1]
    partes = nw.trozos(cuerpo)
    huecos = [i for i in (0, 2, 3) if i in cuatro]
    if len(partes) > len(huecos):
        raise SystemExit(f'el fuselaje necesita {len(partes)} polígonos y el hueco tiene {len(huecos)}')
    nuevos = {(0, i): m for i, m in zip(huecos, partes)}
    nuevos[(0, cristal)] = cabina
    ext2 = nw.reconstruir(ext, nuevos)

    lejano = nw.simplificar(unir(cuerpo, cabina), 0.10)
    sombra = nw.simplificar(cuerpo, 0.18)
    print(f'  LOD {len(lejano.tris)} triángulos, sombra {len(sombra.tris)}')
    hijos = {EXTERIOR: ext2}
    for k, m in ((LOD, lejano), (SOMBRA, sombra), (TREN, None), (SOMBRA_SEL, None)):
        nd = fhm_get(modelo, (0, k))
        nuevos = {}
        if m is not None:
            _, ob = ndxr.leer(nd, geometria=False)
            if len(m.tris) > nw.MAX_TRIS:
                m = nw.Malla(m.pos, m.nrm, m.tan, m.bit, m.uv, m.tris[:nw.MAX_TRIS])
            nuevos[(0, 0)] = nw.trozos(m)[0] if ob[0].polis[0].tipo_vert in (6, 7) else None
            nuevos = {k2: v2 for k2, v2 in nuevos.items() if v2 is not None}
        hijos[k] = nw.reconstruir(nd, nuevos)

    # Oclusión y normales del cuerpo.
    tex = fhm_get(modelo, (0, TEXTURAS))
    tex = tw.poner(tex, TEX_OCLUSION, rm.textura_oclusion())
    tex = tw.poner(tex, TEX_NORMALES, rm.textura_normales())
    hijos[TEXTURAS] = tex
    for k, nd in hijos.items():
        modelo = fhm_replace(modelo, (0, k), nd)
    entradas = {hueco['modelo']: modelo}

    # Pinturas: difusa y brillo; parámetros de vuelo con las proporciones de PW.
    pw = json.loads((raiz / receta['estadisticas_pw']).read_text())
    st, st_ref = pw[receta['fila_pw']]['BaseStats'], pw[receta['referencia']['pw']]['BaseStats']
    brillo = rm.textura_brillo()
    for k, ent in enumerate(hueco['pinturas']):
        p = d.entry(ent)
        nt = fhm_get(p, (0, 3))
        nt = tw.poner(nt, 0, difusas[k % len(difusas)])
        nt = tw.poner(nt, 1, brillo)
        p = fhm_replace(p, (0, 3), nt)
        ref = fhm_get(d.entry(receta['referencia']['ac6_parametros'][k]), (3,))
        par, r = parametros(ref, st, st_ref, receta)
        p = fhm_replace(p, (3,), par)
        entradas[ent] = p
    huella = struct.unpack_from('>4f', par, 968 - 544)
    print(f"  proporciones PW/{receta['referencia']['pw']}: " + ', '.join(f'{k} {v:.3f}' for k, v in r.items()))
    print(f'  huella de parámetros [968..980] = {[round(x, 4) for x in huella]}')

    if vista:
        vista.mkdir(parents=True, exist_ok=True)
        _, ob = ndxr.leer(ext2, geometria=True)
        ndxr.a_obj(ob, str(vista / 'exterior.obj'))
        for k, dfs in enumerate(difusas):
            Image.fromarray(dfs).save(vista / f'pintura{k}.png')
        Image.fromarray(brillo).save(vista / 'brillo.png')
    return entradas


def empaquetar(entradas: dict, d: Disco, salida: Path):
    filas, blob = [], bytearray()
    for i in sorted(entradas):
        c = pac_compress(entradas[i], i)
        e = d.entries[i]
        grupo = (e.group | 0x01000000) & ~0x00020000
        filas.append(struct.pack('<4IQ', i, grupo, len(c), len(entradas[i]), len(blob)))
        blob += c
        blob += b'\0' * ((-len(blob)) % 0x800)
    cab = b'AC6AV001' + struct.pack('<II', len(filas), 0) + hashlib.sha256(d.tbl_raw).digest() + b''.join(filas)
    cab += b'\0' * ((-len(cab)) % 0x1000)
    salida.parent.mkdir(parents=True, exist_ok=True)
    salida.write_bytes(cab + bytes(blob))
    print(f'-> {salida} ({len(filas)} entradas, {(len(cab) + len(blob)) / 1048576:.1f} MB)')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--salida', type=Path, default=SALIDA)
    ap.add_argument('--vista', type=Path, help='carpeta para un .obj y la pintura de comprobación')
    ap.add_argument('--prueba-en-hueco', action='store_true',
                    help='solo pruebas locales: escribe el avión sobre el hueco de la receta (p. ej. el F-2A)')
    ap.add_argument('recetas', nargs='*', type=Path)
    a = ap.parse_args()
    if not a.prueba_en_hueco:
        raise SystemExit('Los aviones del mod van como avión nuevo de la lista (16.º), que todavía no existe en el port; '
                         'el F-2A no se reemplaza. Para una prueba local sobre el hueco usa --prueba-en-hueco '
                         '(nunca se instala).')
    recetas = a.recetas or sorted((AQUI / 'recetas').glob('*.json'))
    d = Disco()
    entradas = {}
    for r in recetas:
        receta = json.loads(r.read_text(encoding='utf-8'))
        print(f'{r.name}:')
        nuevas = construir(receta, d, a.vista)
        choque = set(nuevas) & set(entradas)
        if choque:
            raise SystemExit(f'{r.name} usa entradas que ya ocupa otra receta: {sorted(choque)}')
        entradas.update(nuevas)
    empaquetar(entradas, d, a.salida)


if __name__ == '__main__':
    main()
