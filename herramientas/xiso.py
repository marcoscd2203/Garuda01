"""Lector mínimo de imágenes de disco Xbox 360 (XDVDFS / XISO).

Uso:
  python xiso.py listar  <imagen.iso>
  python xiso.py sacar   <imagen.iso> <ruta/en/el/disco> <destino>
  python xiso.py todo    <imagen.iso> <carpeta destino>

Solo lee la imagen; no la modifica.
"""
import os
import struct
import sys

SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"
# Desplazamientos conocidos de la partición de juego (XGD3, XGD2, XGD1, imagen recortada).
PARTITIONS = (0x2080000, 0xFD90000, 0x18300000, 0)


class Xiso:
    def __init__(self, path):
        self.f = open(path, "rb")
        self.base = None
        for off in PARTITIONS:
            self.f.seek(off + 32 * SECTOR)
            if self.f.read(len(MAGIC)) == MAGIC:
                self.base = off
                break
        if self.base is None:
            raise SystemExit("No es una imagen XDVDFS reconocible")
        self.f.seek(self.base + 32 * SECTOR + 0x14)
        self.root_sector, self.root_size = struct.unpack("<II", self.f.read(8))

    def _read(self, sector, size, pos=0):
        self.f.seek(self.base + sector * SECTOR + pos)
        return self.f.read(size)

    def entries(self, sector, size):
        """Recorre el árbol binario de un directorio."""
        if size == 0:
            return
        data = self._read(sector, size)
        stack, seen = [0], set()
        while stack:
            off = stack.pop()
            if off in seen or off + 14 > len(data):
                continue
            seen.add(off)
            left, right, start, length, attr, nlen = struct.unpack_from("<HHIIBB", data, off)
            if left == 0xFFFF:  # relleno
                continue
            name = data[off + 14: off + 14 + nlen].decode("latin-1")
            yield name, start, length, bool(attr & 0x10)
            if left:
                stack.append(left * 4)
            if right:
                stack.append(right * 4)

    def abrir(self, ruta):
        """Archivo de la imagen como un archivo de solo lectura (seek/read/tell), sin copiarlo."""
        ruta = ruta.replace("\\", "/").lower()
        for path, start, length, is_dir in self.walk():
            if not is_dir and path.lower() == ruta:
                return Region(self.f.name, self.base + start * SECTOR, length)
        raise FileNotFoundError(f"No está en la imagen: {ruta}")

    def walk(self, sector=None, size=None, prefix=""):
        if sector is None:
            sector, size = self.root_sector, self.root_size
        for name, start, length, is_dir in sorted(self.entries(sector, size)):
            path = prefix + name
            if is_dir:
                yield path, start, length, True
                yield from self.walk(start, length, path + "/")
            else:
                yield path, start, length, False

    def copy(self, start, length, dest):
        os.makedirs(os.path.dirname(dest) or ".", exist_ok=True)
        self.f.seek(self.base + start * SECTOR)
        with open(dest, "wb") as out:
            left = length
            while left:
                chunk = self.f.read(min(left, 8 << 20))
                if not chunk:
                    raise SystemExit("Imagen truncada")
                out.write(chunk)
                left -= len(chunk)


class Region:
    """Trozo de la imagen visto como un archivo (cada uno con su propio descriptor)."""

    def __init__(self, path, start, length):
        self.f = open(path, "rb")
        self.start, self.length, self.pos = start, length, 0

    def seek(self, pos, whence=0):
        self.pos = pos if whence == 0 else self.pos + pos if whence == 1 else self.length + pos
        return self.pos

    def tell(self):
        return self.pos

    def read(self, n=-1):
        n = self.length - self.pos if n is None or n < 0 else min(n, self.length - self.pos)
        if n <= 0:
            return b""
        self.f.seek(self.start + self.pos)
        b = self.f.read(n)
        self.pos += len(b)
        return b

    def close(self):
        self.f.close()


def main(argv):
    if len(argv) < 3:
        raise SystemExit(__doc__)
    cmd, iso = argv[1], Xiso(argv[2])
    if cmd == "listar":
        for path, _, length, is_dir in iso.walk():
            print(("%12s  " % "<dir>" if is_dir else "%12d  " % length) + path)
    elif cmd == "sacar":
        want = argv[3].replace("\\", "/").lower()
        for path, start, length, is_dir in iso.walk():
            if not is_dir and path.lower() == want:
                iso.copy(start, length, argv[4])
                print("%s -> %s (%d bytes)" % (path, argv[4], length))
                return
        raise SystemExit("No está en el disco: " + argv[3])
    elif cmd == "todo":
        for path, start, length, is_dir in iso.walk():
            if not is_dir:
                iso.copy(start, length, os.path.join(argv[3], *path.split("/")))
        print("Extraído en", argv[3])
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main(sys.argv)
