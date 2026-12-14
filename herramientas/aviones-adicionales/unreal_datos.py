"""Lectura propia de los recursos de Unreal 4.27 que usan las recetas: texturas, mallas con esqueleto,
tablas de datos y sonidos OGG, directamente del .pak del juego instalado (unreal_pak.py). Solo lee.

Las mallas salen con los ejes X morro, Y arriba, Z derecha, en metros.
"""
import io
import struct

import numpy as np
from PIL import Image

from unreal_pak import Pak, _Lector


class Paquete:
    """Un .uasset ya cocinado: nombres, importaciones y propiedades del objeto principal (el mayor)."""

    def __init__(self, pak: Pak, ruta: str):
        self.pak, self.ruta = pak, ruta
        r = _Lector(pak.leer(ruta + '.uasset'))
        if r.u('I') != 0x9E2A83C1:
            raise ValueError(f'{ruta}: no es un paquete de Unreal')
        r.p += 16                                   # versiones (sin versión en los juegos cocinados)
        r.salta(20 * r.u('I'))                        # versiones propias
        self.cabecera = r.u('I')
        r.cadena()                                  # carpeta
        r.u('I')                                    # banderas
        nn, no = r.u('II')
        r.u('II')                                   # textos
        ne, eo, ni, io_ = r.u('IIII')
        r.p = no
        self.nombres = []
        for _ in range(nn):
            self.nombres.append(r.cadena())
            r.p += 4
        r.p = io_
        self.imp = []
        for _ in range(ni):
            r.p += 20
            self.imp.append(self.nombre(r))
        r.p = eo
        self.exp = []
        for _ in range(ne):
            clase = r.u('iiii')[0]
            nombre = self.nombre(r)
            r.u('I')
            tam, pos = r.u('QQ')
            r.p += 12 + 16 + 4 + 8 + 20
            self.exp.append((nombre, self.imp[-clase - 1] if clase < 0 else '', tam, pos))
        self.datos = pak.leer(ruta + '.uexp')

    def nombre(self, r) -> str:
        i, n = r.u('ii')
        return self.nombres[i] + (f'_{n - 1}' if n else '')

    def objeto(self, clase: str) -> _Lector:
        for _, c, _, pos in self.exp:
            if c == clase:
                return _Lector(self.datos, pos - self.cabecera)
        raise ValueError(f'{self.ruta}: sin {clase}')

    def propiedades(self, r) -> dict:
        d = {}
        while (n := self.nombre(r)) != 'None':
            t = self.nombre(r)
            tam, _ = r.u('ii')
            extra = None
            if t == 'StructProperty':
                extra = self.nombre(r)
                r.p += 16
            elif t == 'BoolProperty':
                extra = bool(r.u('B'))
            elif t in ('ByteProperty', 'EnumProperty', 'ArrayProperty', 'SetProperty'):
                extra = self.nombre(r)
            elif t == 'MapProperty':
                extra = (self.nombre(r), self.nombre(r))
            if r.u('B'):
                r.p += 16
            fin = r.p + tam
            d[n] = self._valor(r, t, extra, tam)
            r.p = fin
        return d

    def _valor(self, r, t, extra, tam):
        simples = {'FloatProperty': 'f', 'IntProperty': 'i', 'ObjectProperty': 'i', 'UInt32Property': 'I',
                   'DoubleProperty': 'd', 'Int64Property': 'q'}
        if t in simples:
            return r.u(simples[t])
        if t == 'BoolProperty':
            return extra
        if t == 'NameProperty' or t == 'EnumProperty' or (t == 'ByteProperty' and tam == 8):
            return self.nombre(r)
        if t == 'ByteProperty':
            return r.u('B')
        if t == 'StrProperty':
            return r.cadena()
        if t == 'StructProperty' and extra.startswith(('S_', 'F_', 'ST_', 'Struct')):
            return self.propiedades(r)
        return r.b[r.p:r.p + tam]


def _juego(ruta: str, proyecto='ProjectWingman') -> str:
    """Game/Assets/X -> ProjectWingman/Content/Assets/X (sin extensión)."""
    ruta = ruta.replace('\\', '/')
    for ext in ('.png', '.gltf', '.ogg', '.uasset'):
        if ruta.lower().endswith(ext):
            ruta = ruta[:-len(ext)]
    return f'{proyecto}/Content/' + ruta.removeprefix('Game/') if ruta.startswith('Game/') else ruta


# ------------------------------------------------------------------ texturas

_DDS = {'PF_DXT1': (b'DXT1', 8), 'PF_DXT3': (b'DXT3', 16), 'PF_DXT5': (b'DXT5', 16), 'PF_BC4': (b'ATI1', 8),
        'PF_BC5': (b'ATI2', 16), 'PF_BC7': (b'DX10', 16)}


def textura(pak: Pak, ruta: str) -> Image.Image:
    """El nivel mayor, en RGBA. En los mapas de normales (BC5) el azul se reconstruye."""
    q = Paquete(pak, _juego(ruta))
    r = q.objeto('Texture2D')
    q.propiedades(r)
    r.u('I')
    r.p += 4                                        # banderas de recorte de UTexture y UTexture2D
    r.u('I')
    q.nombre(r)
    r.u('q')
    r.u('II')
    r.u('I')
    fmt = r.cadena()
    _, n = r.u('ii')
    for _ in range(n):
        r.u('I')
        fl, _, tam = r.u('Iii')
        pos = r.u('q')
        if fl & 0x100:
            fuente = q.pak.leer(q.ruta + '.ubulk')[pos:pos + tam]
        elif fl & 0x40:
            fuente = r.b[r.p:r.p + tam]
            r.p += tam
        else:
            fuente = r.b[pos - q.cabecera:pos - q.cabecera + tam]
        w, h, _ = r.u('iii')
        if tam:
            break
    if fmt == 'PF_B8G8R8A8':
        return Image.frombytes('RGBA', (w, h), fuente, 'raw', 'BGRA')
    if fmt == 'PF_G8':
        return Image.frombytes('L', (w, h), fuente).convert('RGBA')
    cc, _ = _DDS[fmt]
    cab = struct.pack('<4sIIIIIII44x', b'DDS ', 124, 0x81007, h, w, tam, 0, 1)
    cab += struct.pack('<II4sIIIII', 32, 4, cc, 0, 0, 0, 0, 0) + struct.pack('<IIIII', 0x1000, 0, 0, 0, 0)
    if cc == b'DX10':
        cab += struct.pack('<IIIII', 98, 3, 0, 1, 0)
    im = Image.open(io.BytesIO(cab + fuente))
    im.load()
    if fmt == 'PF_BC5':
        a = np.array(im.convert('RGB'), np.float32)[..., :2] / 127.5 - 1
        z = np.sqrt(np.clip(1 - (a ** 2).sum(-1), 0, 1))
        a = np.concatenate([a, z[..., None]], -1)
        return Image.fromarray(np.clip((a + 1) * 127.5 + 0.5, 0, 255).astype(np.uint8)).convert('RGBA')
    return im.convert('RGBA')


# ------------------------------------------------------------------ mallas

def _lista(r, dt) -> np.ndarray:
    """TResourceArray/BulkSerialize: tamaño del elemento, cuenta y datos."""
    t, n = r.u('ii')
    a = np.frombuffer(r.b, np.uint8, t * n, r.p)
    r.p += t * n
    return a.reshape(n, t) if dt is None else a.view(dt)


def _ejes(v):
    return np.asarray(v, np.float64)[:, [0, 2, 1]]


def _normales(t: np.ndarray, alta: bool):
    """Base tangente empaquetada: tangente y normal (con el signo en w)."""
    if alta:
        a = t.view('<i2').reshape(-1, 2, 4) / 32767.0
    else:
        a = t.view(np.int8).reshape(-1, 2, 4) / 127.0
    a = np.clip(a.astype(np.float64), -1, 1)

    def uno(v):
        return v / np.maximum(np.linalg.norm(v, axis=1, keepdims=True), 1e-9)
    tan, nrm, signo = uno(a[:, 0, :3]), uno(a[:, 1, :3]), np.where(a[:, 1, 3] < 0, -1.0, 1.0)
    return _ejes(nrm), np.concatenate([_ejes(tan), signo[:, None]], 1)


def _vertices(r):
    """Posiciones, normales, tangentes y UV (FPositionVertexBuffer + FStaticMeshVertexBuffer)."""
    r.u('II')
    pos = _lista(r, '<f4').reshape(-1, 3)
    recorte = r.u('BB')
    nuv, _, completas, alta = r.u('IIII')
    if recorte[0] & 2:
        raise ValueError('malla recortada')
    nrm, tan = _normales(_lista(r, None).copy().reshape(-1), bool(alta))
    uv = _lista(r, None).copy().reshape(-1).view('<f4' if completas else '<f2').reshape(len(pos), nuv, 2)
    return _ejes(pos) * 0.01, nrm, tan, uv.astype(np.float64)


def _partes(secciones, indices, pos, nrm, tan, uv, hueso=None):
    """Una malla por material, con los vértices que usa, en el orden de los materiales."""
    prims = []
    for mat in sorted({s[0] for s in secciones}):
        tris = np.concatenate([indices[b:b + 3 * n] for m, b, n in secciones if m == mat]).reshape(-1, 3)
        us, inv = np.unique(tris, return_inverse=True)
        prims.append(dict(material=mat, hueso=None if hueso is None else hueso[us], pos=pos[us], nrm=nrm[us],
                          tan=tan[us], uv=uv[us, 0], tris=inv.reshape(-1, 3).astype(np.int64)))
    return prims


def malla_esqueleto(pak: Pak, ruta: str):
    """LOD 0 de una SkeletalMesh: lista de partes (pos, nrm, tan, uv, tris, hueso) y nombres de los huesos."""
    q = Paquete(pak, _juego(ruta))
    r = q.objeto('SkeletalMesh')
    q.propiedades(r)
    r.u('I')
    r.p += 2 + 28                                   # recorte y límites
    for _ in range(r.u('i')):                       # materiales
        r.p += 4 + 8
        if r.u('I'):
            r.p += 8
        r.p += 24
    huesos = []
    for _ in range(r.u('i')):
        huesos.append(q.nombre(r))
        r.u('i')
    r.salta(40 * r.u('i'))                            # pose de referencia
    r.salta(12 * r.u('i'))                            # nombre -> índice
    if not r.u('I') or r.u('i') < 1:
        raise ValueError(f'{ruta}: malla sin cocinar')
    r.p += 2
    fuera, dentro = r.u('II')
    r.salta(2 * r.u('i'))
    if fuera:
        raise ValueError(f'{ruta}: el LOD 0 no está')
    secciones, mapas = [], []
    for _ in range(r.u('i')):
        r.p += 2
        mat, base, n = r.u('H'), *r.u('II')
        r.u('I')
        r.u('B')
        r.u('I')
        vbase = r.u('I')
        r.salta(64 * r.u('i'))                        # tela
        k = r.u('i')
        mapa = np.frombuffer(r.b, '<u2', k, r.p)
        r.p += 2 * k
        nv, _ = r.u('ii')
        r.p += 2 + 20
        r.salta(4 * r.u('i'))                       # vértices repetidos y su índice
        r.salta(8 * r.u('i'))
        if not r.u('I'):
            secciones.append((mat, base, n))
        mapas.append((vbase, nv, mapa))
    r.salta(2 * r.u('i'))
    r.u('I')
    if not dentro:
        fl, _, tam = r.u('Iii')
        pos = r.u('q')
        r = _Lector(pak.leer(q.ruta + '.ubulk')[pos:pos + tam])
    r.p += 2
    ancho = r.u('B')
    ind = _lista(r, '<u2' if ancho == 2 else '<u4').astype(np.int64)
    pos, nrm, tan, uv = _vertices(r)
    r.p += 2
    variable, infl, _, nv, ancho16 = r.u('IIIII')
    pesos = _lista(r, None).reshape(-1)
    if variable:
        raise ValueError(f'{ruta}: pesos variables sin soporte')
    b = infl * (2 if ancho16 else 1)
    pesos = pesos.reshape(nv, -1)
    idx = pesos[:, :b].copy().view('<u2' if ancho16 else np.uint8)
    mayor = idx[np.arange(nv), pesos[:, b:b + infl].argmax(1)]
    hueso = np.zeros(nv, np.int64)
    for v0, n, mapa in mapas:
        hueso[v0:v0 + n] = mapa[mayor[v0:v0 + n]]
    return _partes(secciones, ind, pos, nrm, tan, uv, hueso), huesos


def malla_estatica(pak: Pak, ruta: str):
    """LOD 0 de una StaticMesh: lista de partes como las de malla_esqueleto (sin huesos)."""
    q = Paquete(pak, _juego(ruta))
    r = q.objeto('StaticMesh')
    q.propiedades(r)
    r.u('I')
    r.p += 2
    if not r.u('I'):
        raise ValueError(f'{ruta}: malla sin cocinar')
    r.p += 8 + 16                                   # colisión, navegación e identificador
    if r.u('i') or r.u('i') < 1:
        raise ValueError(f'{ruta}: puntos de anclaje sin soporte')
    r.p += 2
    secciones = []
    for _ in range(r.u('i')):
        mat, base, n = r.u('9i')[:3]
        secciones.append((mat, base, n))
    r.u('f')
    fuera, dentro = r.u('II')
    if fuera or not dentro:
        raise ValueError(f'{ruta}: el LOD 0 no está en el archivo')
    r.p += 2
    pos, nrm, tan, uv = _vertices(r)
    r.p += 2
    _, n = r.u('II')                                # colores de vértice
    if n:
        _lista(r, None)
    grande = r.u('I')
    ind = _lista(r, None).reshape(-1).view('<u4' if grande else '<u2').astype(np.int64)
    return _partes(secciones, ind, pos, nrm, tan, uv)


# ------------------------------------------------------------------ tablas y sonidos

def tabla(pak: Pak, ruta: str) -> dict:
    """Filas de una DataTable como diccionarios (los nombres de campo, sin el sufijo con su número)."""
    q = Paquete(pak, _juego(ruta))
    r = q.objeto('DataTable')
    q.propiedades(r)
    r.u('I')

    def limpia(v):
        if isinstance(v, dict):
            return {k.split('_')[0] if len(k) > 33 else k: limpia(x) for k, x in v.items()}
        return v
    return {q.nombre(r): limpia(q.propiedades(r)) for _ in range(r.u('i'))}


def ogg(pak: Pak, ruta: str) -> bytes:
    """El OGG de una SoundWave cocinada (páginas seguidas desde la primera hasta la última)."""
    base = _juego(ruta)
    d = pak.leer(base + '.uexp')
    if base + '.ubulk' in pak:
        d += pak.leer(base + '.ubulk')
    p = ini = d.find(b'OggS')
    if ini < 0:
        raise ValueError(f'{ruta}: sin OGG')
    while d[p:p + 4] == b'OggS':
        fin, n = d[p + 5] & 4, d[p + 26]
        p += 27 + n + sum(d[p + 27:p + 27 + n])
        if fin:
            break
    return d[ini:p]
