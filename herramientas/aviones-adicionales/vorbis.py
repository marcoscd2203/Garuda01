"""Descodificador propio de OGG Vorbis (numpy), para los sonidos de las recetas sin depender de ffmpeg.

`mono(datos, frecuencia, segundos)` da los primeros segundos en mono a la frecuencia pedida.
"""
import math
import struct

import numpy as np

_DB = 10.0 ** ((np.arange(256) - 255) * 0.546875 / 20)
_PASO_DIRECTO = 10


class _Fin(Exception):
    pass


class _Bits:
    def __init__(self, b: bytes):
        self.v, self.p, self.n = int.from_bytes(b, 'little'), 0, len(b) * 8

    def __call__(self, n: int) -> int:
        if self.p + n > self.n:
            raise _Fin
        r = self.v >> self.p & (1 << n) - 1
        self.p += n
        return r


def _ilog(x):
    return int(x).bit_length() if x > 0 else 0


def _f32(x):
    m = (x & 0x1FFFFF) * (-1.0 if x >> 31 else 1.0)
    return math.ldexp(m, (x >> 21 & 0x3FF) - 788)


class _Libro:
    def __init__(self, b: _Bits):
        if b(24) != 0x564342:
            raise ValueError('libro de códigos Vorbis no válido')
        self.dim, n = b(16), b(24)
        largos = [0] * n
        if b(1):
            i, l = 0, b(5) + 1
            while i < n:
                k = b(_ilog(n - i))
                largos[i:i + k] = [l] * k
                i, l = i + k, l + 1
        else:
            disperso = b(1)
            for i in range(n):
                if not disperso or b(1):
                    largos[i] = b(5) + 1
        self._huffman(largos)
        self.vec = None
        tipo = b(4)
        if tipo:
            base, delta, bits, suma = _f32(b(32)), _f32(b(32)), b(4) + 1, b(1)
            if tipo == 1:
                q = int(round(n ** (1 / self.dim)))
                while q ** self.dim > n:
                    q -= 1
                while (q + 1) ** self.dim <= n:
                    q += 1
                m = np.array([b(bits) for _ in range(q)], float)
                e = np.arange(n)
                v = np.stack([m[e // q ** j % q] for j in range(self.dim)], 1)
            else:
                v = np.array([b(bits) for _ in range(n * self.dim)], float).reshape(n, self.dim)
            v = v * delta + base
            self.vec = np.cumsum(v, 1) if suma else v

    def _huffman(self, largos):
        """Códigos asignados en orden, cada uno en la hoja libre más baja; invertidos (se leen del bit bajo)."""
        self.corto, self.largo, self.maximo = [None] * (1 << _PASO_DIRECTO), {}, max(largos, default=0)
        usados = [(i, l) for i, l in enumerate(largos) if l]
        if len(usados) == 1:                        # libro de una sola palabra: un bit
            i, l = usados[0]
            for k in range(1 << _PASO_DIRECTO):
                self.corto[k] = (i, l)
            return
        libre = {0: 0}                              # largo -> código (a 32 bits) libre
        for i, l in usados:
            z = max((k for k in libre if k <= l), default=None)
            if z is None:
                raise ValueError('códigos Vorbis no válidos')
            c = libre.pop(z)
            for k in range(l, z, -1):
                libre[k] = c + (1 << 32 - k)
            r = int(f'{c >> 32 - l:0{l}b}'[::-1], 2)
            if l <= _PASO_DIRECTO:
                for k in range(r, 1 << _PASO_DIRECTO, 1 << l):
                    self.corto[k] = (i, l)
            else:
                self.largo[l, r] = i

    def lee(self, b: _Bits) -> int:
        w = b.v >> b.p & 0xFFFFFFFF
        e = self.corto[w & (1 << _PASO_DIRECTO) - 1]
        if e is None:
            for l in range(_PASO_DIRECTO + 1, self.maximo + 1):
                i = self.largo.get((l, w & (1 << l) - 1))
                if i is not None:
                    e = i, l
                    break
            else:
                raise _Fin
        b.p += e[1]
        if b.p > b.n:
            raise _Fin
        return e[0]


class _Suelo:
    """Curva espectral (tipo 1)."""

    def __init__(self, b: _Bits):
        if b(16) != 1:
            raise ValueError('suelo Vorbis de tipo 0 sin soporte')
        self.partes = [b(4) for _ in range(b(5))]
        self.clases = []
        for _ in range(max(self.partes, default=-1) + 1):
            dim, sub = b(3) + 1, b(2)
            maestro = b(8) if sub else -1
            self.clases.append((dim, sub, maestro, [b(8) - 1 for _ in range(1 << sub)]))
        self.mult = b(2) + 1
        r = b(4)
        self.x = [0, 1 << r]
        for c in self.partes:
            self.x += [b(r) for _ in range(self.clases[c][0])]
        self.orden = sorted(range(len(self.x)), key=self.x.__getitem__)
        self.vecinos = []
        for i in range(2, len(self.x)):
            ant = range(i)
            self.vecinos.append((max((j for j in ant if self.x[j] < self.x[i]), key=self.x.__getitem__),
                                 min((j for j in ant if self.x[j] > self.x[i]), key=self.x.__getitem__)))

    def lee(self, b: _Bits, libros):
        if not b(1):
            return None
        rango = (256, 128, 86, 64)[self.mult - 1]
        k = _ilog(rango - 1)
        y = [b(k), b(k)]
        for c in self.partes:
            dim, sub, maestro, subs = self.clases[c]
            v = libros[maestro].lee(b) if sub else 0
            for _ in range(dim):
                s = subs[v & (1 << sub) - 1]
                v >>= sub
                y.append(libros[s].lee(b) if s >= 0 else 0)
        usa = [True, True] + [False] * (len(y) - 2)
        for i, (lo, hi) in enumerate(self.vecinos, 2):
            p = self._punto(self.x[lo], y[lo], self.x[hi], y[hi], self.x[i])
            v, alto, bajo = y[i], rango - p, p
            if not v:
                y[i] = p
                continue
            usa[lo] = usa[hi] = usa[i] = True
            if v >= 2 * min(alto, bajo):
                y[i] = v - bajo + p if alto > bajo else p - v + alto - 1
            else:
                y[i] = p - (v + 1) // 2 if v & 1 else p + v // 2
        return [(self.x[i], y[i] * self.mult) for i in self.orden if usa[i]]

    @staticmethod
    def _punto(x0, y0, x1, y1, x):
        d = abs(y1 - y0) * (x - x0) // (x1 - x0)
        return y0 - d if y1 < y0 else y0 + d

    @staticmethod
    def curva(puntos, n):
        out = np.full(n, puntos[-1][1])
        for (x0, y0), (x1, y1) in zip(puntos, puntos[1:]):
            if x0 >= n:
                break
            k = np.arange(min(x1, n) - x0)
            out[x0:x0 + len(k)] = y0 + (1 if y1 >= y0 else -1) * (abs(y1 - y0) * k // (x1 - x0))
        return _DB[np.clip(out, 0, 255)]


class _Residuo:
    def __init__(self, b: _Bits):
        self.tipo, self.ini, self.fin, self.tam, n, self.libro = b(16), b(24), b(24), b(24) + 1, b(6) + 1, b(8)
        casc = []
        for _ in range(n):
            bajo = b(3)
            casc.append(bajo | (b(5) << 3 if b(1) else 0))
        self.libros = [[b(8) if c >> k & 1 else -1 for k in range(8)] for c in casc]

    def lee(self, b: _Bits, libros, activos, n):
        """activos: si cada canal lleva datos. Devuelve un vector de n por canal."""
        ch = len(activos)
        if self.tipo == 2:
            v = np.zeros((1, n * ch))
            if any(activos):
                self._lee(b, libros, v, [0])
            return v.reshape(n, ch).T
        v = np.zeros((ch, n))
        self._lee(b, libros, v, [i for i in range(ch) if activos[i]])
        return v

    def _lee(self, b, libros, v, canales):
        ini, fin = min(self.ini, v.shape[1]), min(self.fin, v.shape[1])
        partes, cl = (fin - ini) // self.tam, libros[self.libro]
        clases = {c: [] for c in canales}
        try:
            for paso in range(8):
                for p in range(partes):
                    if not paso and p % cl.dim == 0:
                        for c in canales:
                            t, g = cl.lee(b), []
                            for _ in range(cl.dim):
                                t, r = divmod(t, len(self.libros))
                                g.append(r)
                            clases[c] += g[::-1]
                    for c in canales:
                        k = self.libros[clases[c][p]][paso]
                        if k < 0:
                            continue
                        li, o = libros[k], ini + p * self.tam
                        e = [li.lee(b) for _ in range(self.tam // li.dim)]
                        d = li.vec[e]
                        v[c, o:o + d.size] += d.T.ravel() if self.tipo == 0 else d.ravel()
        except _Fin:
            pass


def _paquetes(d: bytes):
    p, resto = 0, b''
    while d[p:p + 4] == b'OggS':
        tabla = d[p + 27:p + 27 + d[p + 26]]
        p += 27 + len(tabla)
        for t in tabla:
            resto += d[p:p + t]
            p += t
            if t < 255:
                yield resto
                resto = b''


def _imdct(x: np.ndarray) -> np.ndarray:
    n = 2 * len(x)
    w, n0 = 2j * math.pi / n, 0.5 + n / 4
    s = np.fft.ifft(x * np.exp(w * n0 * np.arange(n // 2)), n) * n
    return (s * np.exp(w * (np.arange(n) + n0) / 2)).real


def _ventana(n, izq, der):
    def rampa(m):
        return np.sin(math.pi / 2 * np.sin((np.arange(m // 2) + 0.5) / m * math.pi) ** 2)
    v = np.zeros(n)
    v[n // 4 + izq // 4:3 * n // 4 - der // 4] = 1
    v[n // 4 - izq // 4:n // 4 + izq // 4] = rampa(izq)
    v[3 * n // 4 - der // 4:3 * n // 4 + der // 4] = rampa(der)[::-1]
    return v


def descodificar(datos: bytes, segundos: float = 1e9):
    """(frecuencia, muestras [canal, n]) de los primeros segundos."""
    paq = _paquetes(datos)
    ident = next(paq)
    if ident[:7] != b'\x01vorbis':
        raise ValueError('no es OGG Vorbis')
    ch, frec = ident[11], struct.unpack_from('<I', ident, 12)[0]
    tams = 1 << (ident[28] & 15), 1 << (ident[28] >> 4)
    next(paq)
    b = _Bits(next(paq)[7:])
    libros = [_Libro(b) for _ in range(b(8) + 1)]
    for _ in range(b(6) + 1):
        b(16)
    suelos = [_Suelo(b) for _ in range(b(6) + 1)]
    residuos = [_Residuo(b) for _ in range(b(6) + 1)]
    mapas = []
    for _ in range(b(6) + 1):
        b(16)
        sub = b(4) + 1 if b(1) else 1
        k = _ilog(ch - 1)
        pares = [(b(k), b(k)) for _ in range(b(8) + 1)] if b(1) else []
        b(2)
        mux = [b(4) for _ in range(ch)] if sub > 1 else [0] * ch
        mapas.append((pares, mux, [(b(8), b(8), b(8))[1:] for _ in range(sub)]))
    modos = [(b(1), b(16), b(16), b(8)) for _ in range(b(6) + 1)]

    hasta, trozos, centro, antes = int(segundos * frec), [], 0, 0
    for p in paq:
        b = _Bits(p)
        try:
            if b(1):
                continue
            grande, _, _, m = modos[b(_ilog(len(modos) - 1))]
            n = tams[grande]
            izq, der = (tams[b(1)], tams[b(1)]) if grande else (n, n)
            pares, mux, subs = mapas[m]
            ptos = []
            for c in range(ch):
                try:
                    ptos.append(suelos[subs[mux[c]][0]].lee(b, libros))
                except _Fin:
                    ptos.append(None)
        except _Fin:
            continue
        activo = [q is not None for q in ptos]
        for mag, ang in pares:
            if activo[mag] or activo[ang]:
                activo[mag] = activo[ang] = True
        x = np.zeros((ch, n // 2))
        for s, (_, res) in enumerate(subs):
            cs = [c for c in range(ch) if mux[c] == s]
            x[cs] = residuos[res].lee(b, libros, [activo[c] for c in cs], n // 2)
        for mag, ang in reversed(pares):
            mm, a = x[mag].copy(), x[ang].copy()
            pm, pa = mm > 0, a > 0
            x[mag] = np.where(pa, mm, np.where(pm, mm + a, mm - a))
            x[ang] = np.where(pa, np.where(pm, mm - a, mm + a), mm)
        v = _ventana(n, izq, der)
        y = np.stack([_imdct(x[c] * _Suelo.curva(ptos[c], n // 2)) * v if ptos[c] else np.zeros(n)
                      for c in range(ch)])
        if antes:
            centro += antes // 4 + n // 4
        antes = n
        trozos.append((centro - n // 2, y))
        if centro >= hasta:
            break
    out = np.zeros((ch, max(centro, 1)))
    for ini, y in trozos:
        a, z = max(ini, 0), min(ini + y.shape[1], out.shape[1])
        if z > a:
            out[:, a:z] += y[:, a - ini:z - ini]
    return frec, out[:, :hasta]


def mono(datos: bytes, frecuencia: int, segundos: float) -> np.ndarray:
    """Los primeros segundos, en mono y a otra frecuencia (filtro ideal, por FFT)."""
    frec, x = descodificar(datos, segundos + 0.5)
    x = x.mean(0)
    if frec == frecuencia:
        return x[:int(segundos * frec)]
    n = len(x)
    m = round(n * frecuencia / frec)
    s = np.fft.rfft(x)
    t = np.zeros(m // 2 + 1, complex)
    k = min(len(s), len(t))
    t[:k] = s[:k]
    return (np.fft.irfft(t, m) * m / n)[:int(segundos * frecuencia)]
