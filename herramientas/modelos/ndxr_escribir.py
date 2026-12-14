"""Escritura de mallas NDXR de AC6: sustituye la geometría de polígonos que ya existen.

Se conserva todo lo que no es geometría (objetos, huesos, materiales y nombres). Los polígonos que
reciben malla nueva llevan sus vértices al final de la zona de vértices; el resto se queda con un
triángulo degenerado (0, 0, 0), así que no se dibuja. Índices en tiras con 0xFFFF como corte, como en
todo el disco: las mallas se recorren en tiras largas (tiras()), así que un polígono admite hasta 65535
índices (en una rejilla, unos 60 000 triángulos; si todo fuera suelto, 16383).
"""
import struct
from dataclasses import dataclass

import numpy as np

import ndxr

MAX_TRIS = 16383        # triángulos sueltos por polígono (cabina.py reparte con esto)
MAX_IND = 65535         # índices por polígono (campo de 16 bits)
MAX_VERT = 65535


@dataclass
class Malla:
    pos: np.ndarray   # (n, 3) en ejes de AC6 (x lateral, y arriba, z morro)
    nrm: np.ndarray   # (n, 3)
    tan: np.ndarray   # (n, 3)
    bit: np.ndarray   # (n, 3)
    uv: np.ndarray    # (n, 2)
    tris: np.ndarray  # (m, 3) índices locales

    def esfera(self):
        c = (self.pos.min(0) + self.pos.max(0)) / 2
        r = float(np.linalg.norm(self.pos - c, axis=1).max())
        return c, r


def orientar(m: Malla) -> Malla:
    """Ordena cada triángulo para que su cara mire hacia fuera (como el F-2A: cruz(b-a, c-a)·n > 0)."""
    a, b, c = (m.pos[m.tris[:, k]] for k in range(3))
    cara = np.cross(b - a, c - a)
    n = m.nrm[m.tris].sum(1)
    mal = (cara * n).sum(1) < 0
    t = m.tris.copy()
    t[mal, 1], t[mal, 2] = m.tris[mal, 2], m.tris[mal, 1]
    return Malla(m.pos, m.nrm, m.tan, m.bit, m.uv, t)


def tiras(tris) -> list:
    """Tiras de triángulos (codicioso) con la orientación de cada triángulo intacta: en la tira s, el
    triángulo i es (s[i], s[i+1], s[i+2]) si i es par y (s[i+1], s[i], s[i+2]) si es impar."""
    t = np.asarray(tris, np.int64).reshape(-1, 3)
    arista = {}
    vivo = np.ones(len(t), bool)
    for k, (a, b, c) in enumerate(t.tolist()):
        if a == b or b == c or a == c:
            vivo[k] = False
            continue
        for e, x in (((a, b), c), ((b, c), a), ((c, a), b)):
            arista.setdefault(e, []).append((k, x))

    def siguiente(u, v):
        for k, x in arista.get((u, v), ()):
            if vivo[k]:
                return k, x
        return None

    def crecer(s, usados):
        while True:
            i = len(s) - 2                          # índice del triángulo que se añadiría
            u, v = (s[-1], s[-2]) if i % 2 else (s[-2], s[-1])
            r = siguiente(u, v)
            if r is None or r[0] in usados:
                return s
            usados.add(r[0])
            vivo[r[0]] = False
            s.append(r[1])

    out = []
    for k in range(len(t)):
        if not vivo[k]:
            continue
        a, b, c = t[k].tolist()
        mejor = None
        for s0 in ((a, b, c), (b, c, a), (c, a, b)):
            vivo[k] = False
            usados = {k}
            s = crecer(list(s0), usados)
            for q in usados:
                vivo[q] = True
            if mejor is None or len(s) > len(mejor[0]):
                mejor = (s, usados)
        for q in mejor[1]:
            vivo[q] = False
        out.append(mejor[0])
    return out


def _de_tiras(ts) -> np.ndarray:
    out = []
    for s in ts:
        for i in range(len(s) - 2):
            out.append((s[i], s[i + 1], s[i + 2]) if i % 2 == 0 else (s[i + 1], s[i], s[i + 2]))
    return np.array(out, np.int64).reshape(-1, 3)


def trozos(m: Malla, n=None):
    """Parte la malla en trozos que caben en un polígono (65535 índices en tiras y 65535 vértices), cada
    uno con sus vértices. n: como mucho n triángulos por trozo (opcional)."""
    out, grupo, ind, vs, nt = [], [], 0, set(), 0

    def cerrar():
        t = _de_tiras(grupo)
        usados, local = np.unique(t, return_inverse=True)
        out.append(Malla(m.pos[usados], m.nrm[usados], m.tan[usados], m.bit[usados], m.uv[usados],
                         local.reshape(-1, 3)))
    for s in tiras(m.tris):
        nuevo = set(s) - vs
        if grupo and (ind + len(s) + 1 > MAX_IND - 64 or len(vs) + len(nuevo) > MAX_VERT
                      or (n and nt + len(s) - 2 > n)):
            cerrar()
            grupo, ind, vs, nt = [], 0, set(), 0
            nuevo = set(s)
        grupo.append(s)
        ind += len(s) + 1
        vs |= nuevo
        nt += len(s) - 2
    if grupo:
        cerrar()
    return out


def simplificar(m: Malla, celda: float) -> Malla:
    """Agrupa vértices en una rejilla (para LOD y sombras): basta para verlo de lejos."""
    q = np.floor(m.pos / celda).astype(np.int64)
    _, grupo, cuenta = np.unique(q, axis=0, return_inverse=True, return_counts=True)
    grupo = grupo.reshape(-1)
    k = len(cuenta)

    def media(a):
        s = np.zeros((k, a.shape[1]))
        np.add.at(s, grupo, a)
        return s / cuenta[:, None]

    pos = media(m.pos)
    nrm = media(m.nrm)
    nrm /= np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-6)
    tan = media(m.tan)
    tan /= np.maximum(np.linalg.norm(tan, axis=1, keepdims=True), 1e-6)
    bit = media(m.bit)
    bit /= np.maximum(np.linalg.norm(bit, axis=1, keepdims=True), 1e-6)
    uv = np.zeros((k, 2))
    uv[grupo] = m.uv
    t = grupo[m.tris]
    t = t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])]
    t = t[np.sort(np.unique(np.sort(t, 1), axis=0, return_index=True)[1])]
    return orientar(Malla(pos, nrm, tan, bit, uv, t))


def _halves(v: np.ndarray) -> np.ndarray:
    """(n, 3) -> (n, 4) halves big-endian con w = 1."""
    h = np.concatenate([v, np.ones((len(v), 1))], 1).astype('>f2')
    return h


def vertices(m: Malla, tipo_vert: int, tipo_uv: int) -> bytes:
    if tipo_uv != 0x11 or tipo_vert not in (6, 7):
        raise ValueError(f'tipo de vértice {tipo_vert:x}/{tipo_uv:x} no soportado')
    n = len(m.pos)
    campos = [('pos', '>f4', (3,))]
    if tipo_vert == 7:
        campos += [('n', '>f2', (4,)), ('t', '>f2', (4,)), ('b', '>f2', (4,))]
    else:
        campos += [('n', '>f2', (4,))]
    campos += [('uv', '>f4', (2,))]
    a = np.zeros(n, np.dtype(campos))
    a['pos'] = m.pos
    a['n'] = _halves(m.nrm)
    if tipo_vert == 7:
        a['t'] = _halves(m.tan)
        a['b'] = _halves(m.bit)
    a['uv'] = m.uv
    return a.tobytes()


def indices(tris: np.ndarray) -> list:
    out = []
    for s in tiras(tris):
        if out:
            out.append(0xFFFF)
        out += s
    if len(out) > MAX_IND:
        raise ValueError(f'{len(out)} índices en un polígono (máximo {MAX_IND})')
    return out


def reconstruir(b: bytes, nuevos: dict, conservar=()) -> bytes:
    """nuevos: {(objeto, polígono): Malla}. Devuelve el NDXR con esa geometría, los objetos de `conservar`
    tal como estaban y el resto degenerado."""
    h, objs = ndxr.leer(b, geometria=False)
    out = bytearray(b[:h['p_ind']])
    ind = bytearray()
    vert = bytearray(b[h['p_vert']:h['p_extra']])
    vert += b'\0' * ((-len(vert)) % 16)
    for oi, ob in enumerate(objs):
        mallas = [m for (o, p), m in nuevos.items() if o == oi]
        if mallas:
            pos = np.concatenate([m.pos for m in mallas])
            c = (pos.min(0) + pos.max(0)) / 2
            r = float(np.linalg.norm(pos - c, axis=1).max())
            struct.pack_into('>8f', out, ob.cab, *c, r, *c, 0.0)
        for pi, pl in enumerate(ob.polis):
            m = nuevos.get((oi, pi))
            if m is None and oi in conservar:
                ini = struct.unpack_from('>I', b, pl.cab)[0]
                cuenta = struct.unpack_from('>H', b, pl.cab + 32)[0]
                lista = list(struct.unpack_from(f'>{cuenta}H', b, h['p_ind'] + ini))
                n_vert, ofs_vert = pl.n_vert, pl.ofs_vert
            elif m is None:
                lista = [0, 0, 0]
                n_vert, ofs_vert = pl.n_vert, pl.ofs_vert
            else:
                lista = indices(m.tris)
                n_vert, ofs_vert = len(m.pos), len(vert)
                vert += vertices(m, pl.tipo_vert, pl.tipo_uv)
                vert += b'\0' * ((-len(vert)) % 16)
            struct.pack_into('>I', out, pl.cab, len(ind))
            struct.pack_into('>I', out, pl.cab + 4, ofs_vert)
            struct.pack_into('>H', out, pl.cab + 12, n_vert)
            struct.pack_into('>H', out, pl.cab + 32, len(lista))
            ind += struct.pack(f'>{len(lista)}H', *lista)
    ind += b'\0' * ((-len(ind)) % 16)
    out += ind + vert + b[h['p_extra']:]
    struct.pack_into('>I', out, 4, len(out))
    struct.pack_into('>3I', out, 20, len(ind), len(vert), h['extra'])
    return bytes(out)
