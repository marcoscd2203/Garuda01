"""Constructor del mod «Aviones adicionales»: aviones de Project Wingman como aviones nuevos del hangar de AC6.

Cada avión es una receta (recetas/*.json): de dónde salen su modelo glTF (exportado con UE Viewer),
sus pinturas y sus estadísticas de Project Wingman, y qué avión de AC6 le sirve de plantilla (entrada del
modelo y de las tres pinturas). Para añadir otro avión basta con exportarlo y escribir su receta.

Por receta:
  - modelo: el montaje (harrier.py) reparte el avión en los objetos móviles del exterior de AC6, con sus
    animaciones reescritas (animaciones.py), piezas mecánicas propias (piezas.py, mecanica.py) y cristal.
    LOD lejano y sombras reciben una versión simplificada. Ejes: AC6 (x, y, z) = glTF (-Z, Y, X).
  - texturas (remaster.py: bordes rellenos, reducción nítida, brillo y oclusión calibrados con el F-2A):
    cada pintura de PW (difusa; {"garuda": ruta} la repinta de Garuda 1, calcas.py) va a la textura 0 de una pintura de AC6 y el brillo a la 1;
    oclusión y mapa de normales a las texturas del modelo.
  - estadísticas: proporciones de PW frente a su avión de referencia (F-16C) aplicadas a los
    parámetros del F-16C de AC6.

El avión va en filas nuevas de la tabla de datos, detrás de las 926 del disco (926 = modelo, 927-929 =
pinturas): es el 16.º de la lista del hangar (Source/src/ac6_aircraft16.cpp) y el avión plantilla queda
intacto. --prueba-en-hueco lo escribe encima de la plantilla, solo para pruebas locales.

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
from PIL import Image, ImageDraw, ImageFilter

AQUI = Path(__file__).resolve().parent
sys.path[:0] = [str(AQUI), str(AQUI.parent / 'modelos'), str(AQUI.parent / 'traduccion')]

from disco import Disco  # noqa: E402
from ac6_formatos import fhm_get, fhm_replace, pac_compress  # noqa: E402
import ndxr  # noqa: E402
import animaciones as an  # noqa: E402
import calcas  # noqa: E402
import harrier  # noqa: E402
import sonido  # noqa: E402
import mecanica as me  # noqa: E402
import piezas as pz  # noqa: E402
import ndxr_escribir as nw  # noqa: E402
import ntxr_escribir as tw  # noqa: E402
from remaster import Remaster  # noqa: E402

SALIDA = Path('E:/AC6/mods-locales/aviones-adicionales/aviones.pak')
# Hijos de la entrada del modelo (FHM (0, k)).
EXTERIOR, CABINA, LOD, PIERNAS, SOMBRA, SOMBRA_SEL, TEXTURAS = 14, 15, 16, 17, 18, 19, 20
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
        hueso = None
        if 'JOINTS_0' in at:
            j, w = acc(at['JOINTS_0']), acc(at['WEIGHTS_0']).astype(float)
            hueso = j[np.arange(len(j)), w.argmax(1)]
        prims.append(dict(hueso=hueso, pos=acc(at['POSITION']).astype(np.float64), nrm=acc(at['NORMAL']).astype(np.float64),
                          tan=acc(at['TANGENT']).astype(np.float64), uv=acc(at['TEXCOORD_0']).astype(np.float64),
                          tris=acc(p['indices']).reshape(-1, 3).astype(np.int64)))
    nombres = [g['nodes'][j]['name'] for j in g['skins'][0]['joints']] if g.get('skins') else []
    return prims, nombres


def a_ac6(v):
    """glTF (X morro, Y arriba, Z derecha) -> AC6 (x IZQUIERDA, y arriba, z morro): un giro, sin espejo (con
    el eje x al revés los letreros salían invertidos y el cañón en el lado contrario)."""
    return v[:, [2, 1, 0]] * (-1.0, 1.0, 1.0)


def malla(p, desplazamiento) -> nw.Malla:
    bit = np.cross(p['nrm'], p['tan'][:, :3]) * p['tan'][:, 3:4]
    m = nw.Malla(a_ac6(p['pos']) + desplazamiento, a_ac6(p['nrm']), a_ac6(p['tan'][:, :3]), a_ac6(bit),
                 p['uv'].copy(), p['tris'])
    return nw.orientar(m)


# ------------------------------------------------------------------ texturas

def imagen(ruta: Path, tam: int) -> np.ndarray:
    im = Image.open(ruta).convert('RGB').resize((tam, tam), Image.LANCZOS)
    a = np.array(im)
    return np.concatenate([a, np.full(a.shape[:2] + (1,), 255, np.uint8)], 2)


def difusa(rm: Remaster, raiz: Path, p, mapa) -> np.ndarray:
    """Una pintura de la receta (remasterizada): ruta de PW, o {"garuda": ruta} para repintarla con los
    colores y las insignias de Garuda 1."""
    if isinstance(p, dict):
        return rm.difusa(calcas.garuda(rm.fuente(raiz / p['garuda']), mapa()))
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

# Texturas que se añaden al NTXR del modelo: piezas mecánicas (4), cristal (2) y sombra de la elección.
H_MEC, H_CRISTAL, H_SOMBRA = (0x1000FA01, 0x1000FA02, 0x1000FA03, 0x1000FA04), (0x1000FA05, 0x1000FA06), 0x1000FA07
# Sombra y piezas (hueso del objeto -> objeto del exterior cuya malla proyecta).
SOMBRA_PIEZAS = {75: 62, 76: 63, 77: 64, 78: 65, 79: 66, 80: 67, 81: 68, 164: 111, 166: 113, 168: 114, 170: 116,
                 173: 118, 181: 125, 186: 129}


def textura_mecanica(asiento: Path):
    """Las cuatro texturas de las piezas mecánicas, 1024: mitad izquierda lo pintado en mecanica.py, mitad
    derecha el asiento de PW."""
    def lee(q):
        f = next(asiento.parent.glob(f'*_{q}.png'))
        return np.array(Image.open(f).convert('RGB').resize((512, 1024), Image.LANCZOS))
    col, n, orm = lee('BaseColor'), lee('Normal'), lee('OcclusionRoughnessMetallic')

    def gris(x):
        return np.repeat(x[..., None], 3, 2).astype(np.uint8)
    nor = np.zeros((1024, 512, 4), np.uint8)
    nor[..., 1], nor[..., 3] = n[..., 1], n[..., 0]
    der = [col, nor, gris((255 - orm[..., 1]) * 0.6), gris(orm[..., 0])]
    dif, bri, nm, oc = me.pintar()
    out = []
    for izq, d in zip((dif, nm, bri, oc), der):
        izq = np.array(Image.fromarray(izq).resize((512, 1024), Image.BOX))
        if d.shape[2] == 3:
            d = np.concatenate([d, np.full(d.shape[:2] + (1,), 255, np.uint8)], 2)
        out.append(np.concatenate([izq, d], 1))
    return out


def silueta(m: nw.Malla) -> np.ndarray:
    """Sombra borrosa del avión en el suelo de la elección (256, negro con alfa), en las UV de ese plano."""
    s = 4
    im = Image.new('L', (256 * s, 256 * s), 0)
    dr = ImageDraw.Draw(im)
    p = np.stack([0.5 + m.pos[:, 0] * 0.038, 0.2 + (m.pos[:, 2] + 3.16) * 0.0397], 1) * 256 * s
    for t in m.tris:
        dr.polygon([tuple(p[i]) for i in t], fill=255)
    a = np.array(im.resize((256, 256), Image.BOX), np.float32)
    k = np.maximum(a, np.array(Image.fromarray(a.astype(np.uint8)).filter(ImageFilter.GaussianBlur(4)), np.float32))
    k = np.array(Image.fromarray(k.astype(np.uint8)).filter(ImageFilter.GaussianBlur(2.5)))
    return np.stack([np.zeros_like(k)] * 3 + [k], -1)


def mover(m: nw.Malla, d) -> nw.Malla:
    return nw.Malla(m.pos - d, m.nrm, m.tan, m.bit, m.uv, m.tris)


def construir(receta: dict, d: Disco, vista: Path | None):
    raiz = Path(receta['raiz'])
    hueco = receta['hueco']
    prims, nombres = leer_gltf(raiz / receta['gltf'])
    pf, pc, pa = (prims[receta['primitivas'][k]] for k in ('fuselaje', 'cabina', 'asiento'))
    desp = np.array(receta['desplazamiento'], float)
    cuerpo = malla(pf, desp)
    mo = harrier.montar(cuerpo, pf['hueso'], nombres, malla(pc, desp), malla(pa, desp))

    rm = Remaster(pf['uv'], pf['tris'], raiz / receta['orm'], raiz / receta['normal'])
    cache = []

    def mapa():
        if not cache:
            cache.append(calcas.mapa_uv(cuerpo, 4096))
        return cache[0]
    difusas = [difusa(rm, raiz, p, mapa) for p in receta['pinturas']]
    oscuro = punto_oscuro(difusas[-2])

    modelo = d.entry(hueco['modelo'])
    hijos = {}
    # ---- Exterior: fuselaje, mecánica y cristal en el objeto 0; cada pieza móvil en el suyo.
    ext = fhm_get(modelo, (0, EXTERIOR))
    _, objs = ndxr.leer(ext, geometria=False)
    partes = nw.trozos(mo.cuerpo)
    if len(partes) > 2:
        raise SystemExit(f'el fuselaje necesita {len(partes)} polígonos y el hueco tiene 2')
    nuevos = {(0, i): m for i, m in zip((0, 2), partes)}
    (nuevos[(0, 3)],) = nw.trozos(mo.mecanica)
    nuevos[(0, 5)] = mo.cristal
    ext = me.cambiar_texturas(ext, objs[0].polis[3].mats[0], H_MEC)
    ext = me.cambiar_texturas(ext, objs[0].polis[5].mats[0], H_CRISTAL)
    for ob, ((tex, m),) in mo.piezas.items():
        pol = objs[ob].polis[0]
        if pol.tipo_vert != 7:
            raise SystemExit(f'el objeto {ob} no admite una pieza con cuatro texturas')
        nuevos[(ob, 0)] = mover(m, mo.huesos[ob])
        if tex == 'mecanica':
            ext = me.cambiar_texturas(ext, pol.mats[0], H_MEC)
    hijos[EXTERIOR] = nw.reconstruir(ext, nuevos)
    print(f"  {receta['nombre']}: {sum(len(m.tris) for m in nuevos.values())} triángulos en {len(mo.piezas) + 1} objetos")

    # ---- Animaciones y esqueleto.
    esq = an.Esqueleto(fhm_get(modelo, (0, 2)), fhm_get(modelo, (0, 3)))
    for h, (t, g) in mo.animadas.items():
        ruta = (0, 1, esq.fichero[h])
        b = fhm_get(modelo, ruta)
        hijos[ruta[1:]] = an.escribir(b, t, g or an.giro_original(b))
    esq2 = an.Esqueleto(fhm_get(modelo, (0, 10)), fhm_get(modelo, (0, 3)))
    for e in (esq, esq2):
        for h, t in mo.fijos.items():
            e.poner(h, t, (0, 0, 0) if h in (167, 171, 174, 184, 187) else None)
    hijos[2], hijos[10] = bytes(esq.b), bytes(esq2.b)

    # ---- Lejano (una textura, todo en el cuerpo y sin tren) y sombras.
    movil = [m for ob, ((tex, m),) in mo.piezas.items() if tex == 'pintura']
    cup = nw.Malla(mo.cristal.pos, mo.cristal.nrm, mo.cristal.tan, mo.cristal.bit,
                   np.tile(np.array(oscuro, float), (len(mo.cristal.pos), 1)), mo.cristal.tris)
    entero = pz.unir(mo.cuerpo, cup, *movil)
    lejano, sombra = nw.simplificar(entero, 0.10), nw.simplificar(pz.unir(mo.cuerpo, cup, mo.piezas[1][0][1], mo.piezas[4][0][1]), 0.14)
    hijos[LOD] = nw.reconstruir(fhm_get(modelo, (0, LOD)), {(0, 0): nw.trozos(lejano)[0]})
    nd = fhm_get(modelo, (0, SOMBRA))
    _, ob_s = ndxr.leer(nd, geometria=False)
    nuevos = {(0, 0): nw.trozos(sombra)[0]}
    for i, o in enumerate(ob_s):
        if i and o.hueso in SOMBRA_PIEZAS:
            ob = SOMBRA_PIEZAS[o.hueso]
            nuevos[(i, 0)] = nw.simplificar(mover(mo.piezas[ob][0][1], mo.huesos[ob]), 0.04)
    hijos[SOMBRA] = nw.reconstruir(nd, nuevos)
    print(f'  LOD {len(lejano.tris)} triángulos, sombra {sum(len(m.tris) for m in nuevos.values())}')
    nd = fhm_get(modelo, (0, SOMBRA_SEL))
    _, ob_s = ndxr.leer(nd, geometria=False)
    mat = ob_s[0].polis[0].mats[0]
    hs = [struct.unpack_from('>I', nd, mat + 0x20 + 24 * k)[0] for k in range(struct.unpack_from('>H', nd, mat + 10)[0])]
    hijos[SOMBRA_SEL] = me.cambiar_texturas(nd, mat, [H_SOMBRA] + hs[1:])

    # ---- Texturas del modelo: oclusión y normales del cuerpo, y las añadidas.
    tex = fhm_get(modelo, (0, TEXTURAS))
    for i, im in ((TEX_OCLUSION, rm.textura_oclusion()), (TEX_NORMALES, rm.textura_normales())):
        tex = tw.redimensionar(tex, i, im.shape[1], im.shape[0])
        tex = tw.poner(tex, i, im)
    asiento = raiz / receta['asiento']
    extra = list(zip(H_MEC, (0, 2, 0, 0), textura_mecanica(asiento)))
    cd, cb = me.pintar_cristal()
    extra += [(H_CRISTAL[0], 2, cd), (H_CRISTAL[1], 0, cb), (H_SOMBRA, 2, silueta(entero))]
    for hs_, fmt, im in extra:
        tex = me.anadir(tex, hs_, fmt, im.shape[1], im.shape[0])
        tex = tw.poner(tex, len(tw.listar(tex)) - 1, im)
    hijos[TEXTURAS] = tex
    for k, nd in hijos.items():
        modelo = fhm_replace(modelo, (0, *k) if isinstance(k, tuple) else (0, k), nd)
    # ---- Sonido del motor (y del postquemador) de PW en el banco del avión (hijo 7).
    if 'sonido' in receta:
        so = receta['sonido']
        rs = raiz / so['carpeta']
        orig = fhm_get(modelo, (7,))
        motor = sonido.mezcla(rs, so['motor'], so['segundos'], so['rms_motor'])
        pq = sonido.mezcla(rs, so['postquemador'], so['segundos'], so['rms_postquemador']) if 'postquemador' in so else None
        nub = sonido.banco(orig, motor, pq)
        modelo = fhm_replace(modelo, (7,), nub)
        print(f'  sonido: motor {len(motor) / 2 / sonido.FRECUENCIA:.1f} s, banco {len(orig) // 1024} -> {len(nub) // 1024} KB')
    entradas = {hueco['modelo']: modelo}
    ext2 = hijos[EXTERIOR]

    # Pinturas: difusa y brillo; parámetros de vuelo con las proporciones de PW.
    pw = json.loads((raiz / receta['estadisticas_pw']).read_text())
    st, st_ref = pw[receta['fila_pw']]['BaseStats'], pw[receta['referencia']['pw']]['BaseStats']
    brillo = rm.textura_brillo()
    for k, ent in enumerate(hueco['pinturas']):
        p = d.entry(ent)
        nt = fhm_get(p, (0, 3))
        for i, im in ((0, difusas[k % len(difusas)]), (1, brillo)):
            nt = tw.redimensionar(nt, i, im.shape[1], im.shape[0])
            nt = tw.poner(nt, i, im)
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


def empaquetar(entradas: dict, d: Disco, salida: Path, en_hueco=False):
    """entradas: {fila de la plantilla: datos}. Cada una va en una fila nueva tras las del disco, en orden."""
    filas, blob = [], bytearray()
    for n, plantilla in enumerate(sorted(entradas)):
        i = plantilla if en_hueco else len(d.entries) + n
        c = pac_compress(entradas[plantilla], i)
        e = d.entries[plantilla]
        grupo = (e.group | 0x01000000) & ~0x00020000
        filas.append(struct.pack('<4IQ', i, grupo, len(c), len(entradas[plantilla]), len(blob)))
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
                    help='solo pruebas locales: escribe el avión sobre su plantilla (p. ej. el F-2A); nunca se instala')
    ap.add_argument('recetas', nargs='*', type=Path)
    a = ap.parse_args()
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
    empaquetar(entradas, d, a.salida, a.prueba_en_hueco)


if __name__ == '__main__':
    main()
