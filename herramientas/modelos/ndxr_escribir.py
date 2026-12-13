"""Escritura de mallas NDXR de AC6: sustituye la geometría de polígonos que ya existen.

Se conserva todo lo que no es geometría (objetos, huesos, materiales y nombres). Los polígonos que
reciben malla nueva llevan sus vértices al final de la zona de vértices; el resto se queda con un
triángulo degenerado (0, 0, 0), así que no se dibuja. Índices en tiras con 0xFFFF como corte, como en
todo el disco: cada triángulo va suelto ("a b c FFFF"), hasta 16383 por polígono.
"""
import struct
from dataclasses import dataclass

import numpy as np

import ndxr

MAX_TRIS = 16383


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


def trozos(m: Malla, n=MAX_TRIS):
    """Parte la malla en trozos de hasta n triángulos, cada uno con sus vértices."""
    out = []
    for s in range(0, len(m.tris), n):
        t = m.tris[s:s + n]
        usados, local = np.unique(t, return_inverse=True)
        out.append(Malla(m.pos[usados], m.nrm[usados], m.tan[usados], m.bit[usados], m.uv[usados],
                         local.reshape(-1, 3)))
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
    if len(tris) > MAX_TRIS:
        raise ValueError(f'{len(tris)} triángulos en un polígono (máximo {MAX_TRIS})')
    out = []
    for t in tris.tolist():
        if out:
            out.append(0xFFFF)
        out += t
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
