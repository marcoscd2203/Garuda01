"""Animaciones y esqueletos de los aviones de AC6: reescritura de las pistas de una pieza.

FHM (0, 1): un fichero por pieza móvil. Cabecera de 0x40 (tamaño del bloque en 0x20) y bloque «GYZ»: hash
de la animación, fotogramas (101) y dos pistas de 0x30 (traslación y giro en cuaternión x, y, z, w). El
juego elige el fotograma (0..100) según el canal: tren (0 recogido, 50 fuera, 100 con la suspensión
apretada), flaps (50 neutro, 100 fuera), alerones y timones (50 neutro)…
FHM (0, 3): qué fichero mueve cada hueso (por nombre). FHM (0, 2): esqueleto (padre y traslación).
"""
import struct

import numpy as np


def _u32(b, o):
    return struct.unpack_from('>I', b, o)[0]


class Esqueleto:
    """Huesos del exterior (0, 2) y el fichero de animación de cada uno (0, 3)."""

    def __init__(self, esq: bytes, tabla: bytes):
        self.b = bytearray(esq)
        self.n = _u32(esq, 8)
        nodos = _u32(esq, 12) + 4
        self.padre = [_u32(esq, nodos + 48 * i + 16) for i in range(self.n)]
        self.trans = _u32(esq, 0x30)
        nombres, self.fichero, self.nombre = [], {}, {}
        for i in range(0xc9):
            a, b, c, _ = struct.unpack_from('>4I', tabla, 0x10 + 16 * i)
            if a == 0x10010:
                nombres.append((tabla[c:tabla.index(b'\0', c)].decode(), b))
            elif a == 0x20010:
                self.nombre[b >> 16], self.fichero[b >> 16] = nombres[b & 0xFFFF]

    def copiar_puntos(self, otro: bytes, fijos: dict) -> bytes:
        """Otro esqueleto del avión (los de menos detalle repiten los puntos de armas y luces con otros números): cada hueso que está donde
        estaba uno de `fijos` en este (sin cambiar) se lleva al mismo sitio nuevo."""
        b = bytearray(otro)
        t = _u32(otro, 0x30)
        viejos = [(self.traslacion(h), p) for h, p in fijos.items() if np.abs(self.traslacion(h)).max() > 0.3]
        for i in range(_u32(otro, 8)):
            o = t + 48 * i + 32
            p = np.array(struct.unpack_from('>3f', otro, o))
            for v, nuevo in viejos:
                if np.abs(p - v).max() < 0.0015:
                    struct.pack_into('>3f', b, o, *map(float, nuevo))
                    break
        return bytes(b)

    def traslacion(self, h):
        return np.array(struct.unpack_from('>3f', self.b, self.trans + 48 * h + 32))

    def poner(self, h, t, r=None):
        """Traslación (y giro de Euler) fija de un hueso sin animación, respecto a su padre."""
        struct.pack_into('>3f', self.b, self.trans + 48 * h + 32, *map(float, t))
        if r is not None:
            struct.pack_into('>3f', self.b, self.trans + 48 * h + 16, *map(float, r))


def cuaternion(eje, grados):
    e = np.asarray(eje, float)
    e = e / np.linalg.norm(e)
    a = np.radians(grados) / 2
    return np.array([*(e * np.sin(a)), np.cos(a)])


def giro_original(original: bytes):
    """giro(f) de la pista de giro que ya trae el fichero (una clave por fotograma): las ruedas."""
    g = 0x40
    o = g + _u32(original, g + 0x30) + 0x30
    n, val, fot = struct.unpack_from('>3I', original, o + 16)
    Q = np.frombuffer(original, '>f4', n * 4, g + val).reshape(-1, 4).astype(float)
    F = np.frombuffer(original, '>u2', n, g + fot).tolist()
    return lambda f: Q[F.index(f)]


def escribir(original: bytes, traslacion, giro) -> bytes:
    """Fichero de animación con las mismas identidades que `original` y pistas nuevas. traslacion(f) -> xyz y
    giro(f) -> cuaternión, para cada fotograma 0..100."""
    g = 0x40
    nf, p = _u32(original, g + 0x28), _u32(original, g + 0x30)
    fr = range(nf + 1)
    T = np.array([np.append(traslacion(min(f, nf - 1)), 1.0) for f in fr])
    Q = np.array([giro(min(f, nf - 1)) for f in fr])
    for i in range(1, len(Q)):      # mismo hemisferio: la interpolación no da la vuelta larga
        if Q[i] @ Q[i - 1] < 0:
            Q[i] = -Q[i]
    ini = bytearray(original[g:g + p + 0x60])
    datos = bytearray()
    base = len(ini)
    for k, V in enumerate((T, Q)):
        o = p + 0x30 * k
        fija = np.allclose(V, V[0])
        V = V[:1] if fija else V
        datos += b'\0' * ((-(base + len(datos))) % 16)
        struct.pack_into('>HHII', ini, o + 12, 2 if fija else 1, 1, len(V), base + len(datos))
        datos += V.astype('>f4').tobytes()
        struct.pack_into('>I', ini, o + 24, base + len(datos))
        datos += np.arange(len(V), dtype='>u2').tobytes()
    datos += b'\0' * ((-(base + len(datos))) % 16)
    blq = ini + datos
    struct.pack_into('>I', blq, 8, len(blq))
    cab = bytearray(original[:g])
    struct.pack_into('>I', cab, 0x20, len(blq))
    return bytes(cab + blq)


def entre(f, a, b):
    """0 antes de a, 1 después de b, suave en medio."""
    x = np.clip((f - a) / (b - a), 0, 1)
    return float(x * x * (3 - 2 * x))


def reordenar_hijos(esq: bytes, padres: dict) -> bytes:
    """Esqueleto (0, 2) con otros padres ({hueso: padre nuevo}). Cada nodo (48 B desde u32(+12) + 4): índice, hash,
    cantidad de hijos, offset de su lista de hijos (u32 en el mismo bloque), padre, siguiente hermano (-1 = último).
    Rehace las listas (mismo lugar, en el orden de los nodos) y las cadenas de hermanos; antes comprueba que con los
    padres de siempre sale lo mismo que trae el fichero."""
    b = bytearray(esq)
    n = _u32(esq, 8)
    nodos = _u32(esq, 12) + 4
    padre = [_u32(esq, nodos + 48 * i + 16) for i in range(n)]

    def rehacer(padre):
        hijos = {i: [] for i in range(n)}
        for i in range(n):
            if padre[i] != 0xFFFFFFFF:
                hijos[padre[i]].append(i)
        offs = [_u32(esq, nodos + 48 * i + 12) for i in range(n) if _u32(esq, nodos + 48 * i + 8)]
        o = min(offs)
        out = bytearray(b)
        for i in range(n):
            h = sorted(hijos[i])
            struct.pack_into('>II', out, nodos + 48 * i + 8, len(h), o if h else 0)
            for k, c in enumerate(h):
                struct.pack_into('>I', out, o + 4 * k, c)
                struct.pack_into('>I', out, nodos + 48 * c + 20, h[k + 1] if k + 1 < len(h) else 0xFFFFFFFF)
            o += 4 * len(h)
        return out

    if bytes(rehacer(padre)) != bytes(esq):
        raise SystemExit('no sé rehacer las listas de hijos de este esqueleto')
    for h, p in padres.items():
        padre[h] = p
        struct.pack_into('>I', b, nodos + 48 * h + 16, p)
    return bytes(rehacer(padre))
