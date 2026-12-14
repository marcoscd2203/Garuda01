"""Lector propio de paquetes .pak de Unreal (versiones 10 y 11, sin cifrar ni comprimir con Oodle). Solo lee."""
import struct
import zlib
from pathlib import Path

MAGIA = 0x5A6F12E1


class _Lector:
    def __init__(self, b: bytes, p: int = 0):
        self.b, self.p = b, p

    def u(self, f: str):
        v = struct.unpack_from('<' + f, self.b, self.p)
        self.p += struct.calcsize('<' + f)
        return v[0] if len(v) == 1 else v

    def salta(self, n: int):
        self.p += n

    def cadena(self) -> str:
        n = self.u('i')
        if n < 0:
            s = self.b[self.p:self.p - 2 * n - 2].decode('utf-16-le')
            self.p -= 2 * n
        else:
            s = self.b[self.p:self.p + max(n - 1, 0)].decode('latin-1')
            self.p += n
        return s


class Pak:
    """Índice de un .pak: `in`, `leer(ruta)` y `rutas()`. Rutas sin distinguir mayúsculas."""

    def __init__(self, ruta: Path):
        self.ruta = Path(ruta)
        self.f = open(ruta, 'rb')
        self.f.seek(0, 2)
        fin = self.f.tell()
        self.f.seek(max(0, fin - 4096))
        cola = self.f.read()
        i = cola.rfind(struct.pack('<I', MAGIA))
        if i < 17:
            raise ValueError(f'{ruta}: no es un .pak de Unreal')
        _, version, pos, tam = struct.unpack_from('<IIQQ', cola, i)
        if version not in (10, 11) or cola[i - 1]:
            raise ValueError(f'{ruta}: versión {version} o cifrado sin soporte')
        m = cola[i + 44:]
        self.metodos = [''] + [m[k * 32:k * 32 + 32].split(b'\0')[0].decode('latin-1') for k in range(5)]
        ind = _Lector(self._trozo(pos, tam))
        self.raiz = ind.cadena()
        ind.u('I')                                  # número de entradas
        ind.u('Q')                                  # semilla de los hashes
        if ind.u('I'):                              # índice de hashes (no se usa)
            ind.u('QQ')
            ind.p += 20
        if not ind.u('I'):
            raise ValueError(f'{ruta}: sin índice de carpetas')
        dp, dt = ind.u('QQ')
        ind.p += 20
        n = ind.u('I')
        self.cod = ind.b[ind.p:ind.p + n]
        d = _Lector(self._trozo(dp, dt))
        self.ent = {}
        for _ in range(d.u('I')):
            carpeta = d.cadena()
            for _ in range(d.u('I')):
                nombre = d.cadena()
                self.ent[(carpeta.lstrip('/') + nombre).lower()] = d.u('i')

    def _trozo(self, pos, tam):
        self.f.seek(pos)
        return self.f.read(tam)

    def _clave(self, ruta):
        return ruta.replace('\\', '/').lstrip('/').lower()

    def __contains__(self, ruta):
        return self._clave(ruta) in self.ent

    def rutas(self):
        return self.ent.keys()

    def leer(self, ruta: str) -> bytes:
        o = self.ent[self._clave(ruta)]
        if o < 0:
            raise ValueError(f'{ruta}: entrada sin codificar')
        r = _Lector(self.cod, o)
        fl = r.u('I')
        bloque = (fl & 0x3F) << 11
        if fl & 0x3F == 0x3F:
            bloque = r.u('I')
        pos = r.u('I' if fl >> 31 & 1 else 'Q')
        real = r.u('I' if fl >> 30 & 1 else 'Q')
        metodo = fl >> 23 & 0x3F
        tam = r.u('I' if fl >> 29 & 1 else 'Q') if metodo else real
        if fl >> 22 & 1:
            raise ValueError(f'{ruta}: cifrado')
        bloques = fl >> 6 & 0xFFFF
        cab = 53 + (4 + 16 * bloques if metodo else 0)  # la entrada se repite delante de los datos
        if not metodo:
            return self._trozo(pos + cab, real)
        if self.metodos[metodo].lower() != 'zlib':
            raise ValueError(f'{ruta}: compresión {self.metodos[metodo]} sin soporte')
        tams = [tam] if bloques == 1 else [r.u('I') for _ in range(bloques)]
        datos, p, out = self._trozo(pos + cab, tam), 0, []
        for t in tams:
            out.append(zlib.decompress(datos[p:p + t]))
            p += t
        return b''.join(out)
