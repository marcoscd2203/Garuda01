"""Lector mínimo de paquetes STFS de Xbox 360 (CON / LIVE / PIRS), p. ej. partidas.

Uso:
  python stfs.py info   <paquete>
  python stfs.py sacar  <paquete> <carpeta destino>

Solo lee. Comprueba el SHA-1 de cada bloque contra su tabla de hashes y avisa si
alguno no coincide (paquete dañado o tabla mal elegida).
"""
import hashlib
import os
import struct
import sys

BLOCK = 0x1000
PER_LEVEL = (0xAA, 0xAA * 0xAA, 0xAA * 0xAA * 0xAA)


def u24le(b, o):
    return b[o] | (b[o + 1] << 8) | (b[o + 2] << 16)


def u24be(b, o):
    return (b[o] << 16) | (b[o + 1] << 8) | b[o + 2]


class Stfs:
    def __init__(self, path):
        self.data = open(path, "rb").read()
        d = self.data
        self.magic = d[0:4].decode("latin-1")
        if self.magic not in ("CON ", "LIVE", "PIRS"):
            raise SystemExit("No es un paquete STFS (magic %r)" % self.magic)
        self.header_size = struct.unpack_from(">I", d, 0x340)[0]
        self.content_type = struct.unpack_from(">I", d, 0x344)[0]
        self.title_id = struct.unpack_from(">I", d, 0x360)[0]
        self.profile_id = d[0x371:0x379].hex().upper()
        self.console_id = d[0x36C:0x371].hex().upper()
        vd = 0x379
        self.vd_flags = d[vd + 2]
        self.ft_blocks = struct.unpack_from("<H", d, vd + 3)[0]
        self.ft_start = u24le(d, vd + 5)
        self.total_blocks = struct.unpack_from(">I", d, vd + 0x1C)[0]
        self.display_name = d[0x411:0x411 + 0x80].decode("utf-16-be", "ignore").split("\0")[0]
        self.title_name = d[0x1691:0x1691 + 0x80].decode("utf-16-be", "ignore").split("\0")[0]
        # Tablas de hash por nivel: 1 o 2 copias según el tipo de paquete.
        aligned = (self.header_size + 0xFFF) & ~0xFFF
        if (aligned & 0xB000) == 0xB000 or (self.vd_flags & 1) == 0:
            self.shift = 1 if self.magic == "CON " else 0
        else:
            self.shift = 0 if self.magic == "CON " else 1
        self.base = aligned
        self.bad_hashes = 0

    def backing(self, block):
        out = block
        base = PER_LEVEL[0]
        for _ in range(3):
            out += ((block + base) // base) << self.shift
            if block < base:
                break
            base *= PER_LEVEL[0]
        return out

    def offset(self, block):
        return self.base + self.backing(block) * BLOCK

    def hash_table_offset(self, block):
        """Tabla de hashes de nivel 0 de un bloque (justo antes del primer bloque del grupo)."""
        first = (block // 0xAA) * 0xAA
        off = self.offset(first) - (BLOCK << self.shift)
        if self.shift:
            # Dos copias: se elige la que tenga el hash correcto de este bloque.
            rec = (block % 0xAA) * 0x18
            want = hashlib.sha1(self.block_bytes(block)).digest()
            for cand in (off, off + BLOCK):
                if self.data[cand + rec: cand + rec + 0x14] == want:
                    return cand
            self.bad_hashes += 1
        return off

    def block_bytes(self, block):
        o = self.offset(block)
        return self.data[o:o + BLOCK]

    def hash_entry(self, block):
        t = self.hash_table_offset(block)
        rec = t + (block % 0xAA) * 0x18
        return self.data[rec:rec + 0x14], self.data[rec + 0x14], u24be(self.data, rec + 0x15)

    def chain(self, start, count, contiguous):
        blocks, b = [], start
        for _ in range(count):
            blocks.append(b)
            if contiguous:
                b += 1
            else:
                sha, _, nxt = self.hash_entry(b)
                if hashlib.sha1(self.block_bytes(b)).digest() != sha:
                    self.bad_hashes += 1
                b = nxt
        return blocks

    def files(self):
        table = b"".join(self.block_bytes(b) for b in self.chain(self.ft_start, self.ft_blocks, False))
        entries = []
        for i in range(0, len(table), 0x40):
            e = table[i:i + 0x40]
            flags = e[0x28]
            nlen = flags & 0x3F
            if nlen == 0:
                continue
            entries.append({
                "index": i // 0x40,
                "name": e[:nlen].decode("latin-1"),
                "dir": bool(flags & 0x80),
                "contiguous": bool(flags & 0x40),
                "blocks": u24le(e, 0x29),
                "start": u24le(e, 0x2F),
                "parent": struct.unpack_from(">h", e, 0x32)[0],
                "size": struct.unpack_from(">I", e, 0x34)[0],
            })
        return entries

    def path_of(self, entry, by_index):
        parts, e = [entry["name"]], entry
        while e["parent"] not in (-1, 0xFFFF) and e["parent"] in by_index:
            e = by_index[e["parent"]]
            parts.append(e["name"])
        return "/".join(reversed(parts))

    def read(self, entry):
        data = b"".join(self.block_bytes(b) for b in self.chain(entry["start"], entry["blocks"], entry["contiguous"]))
        return data[:entry["size"]]


def main(argv):
    if len(argv) < 3:
        raise SystemExit(__doc__)
    pkg = Stfs(argv[2])
    entries = pkg.files()
    by_index = {e["index"]: e for e in entries}
    if argv[1] == "info":
        print("Tipo: %s  contenido 0x%08X  título 0x%08X (%s)" % (pkg.magic, pkg.content_type, pkg.title_id, pkg.title_name))
        print("Nombre: %s" % pkg.display_name)
        print("Perfil: %s  consola: %s" % (pkg.profile_id, pkg.console_id))
        print("Cabecera 0x%X, tablas de hash x%d, tabla de archivos: bloque %d (%d bloques)" %
              (pkg.header_size, 1 << pkg.shift, pkg.ft_start, pkg.ft_blocks))
        for e in entries:
            print("  %s %10d  %s%s" % ("D" if e["dir"] else "-", e["size"], pkg.path_of(e, by_index),
                                       "  (contiguo)" if e["contiguous"] else ""))
    elif argv[1] == "sacar":
        dest = argv[3]
        for e in entries:
            p = os.path.join(dest, *pkg.path_of(e, by_index).split("/"))
            if e["dir"]:
                os.makedirs(p, exist_ok=True)
                continue
            os.makedirs(os.path.dirname(p) or ".", exist_ok=True)
            with open(p, "wb") as f:
                f.write(pkg.read(e))
            print("%s (%d bytes)" % (p, e["size"]))
    else:
        raise SystemExit(__doc__)
    if pkg.bad_hashes:
        print("AVISO: %d bloque(s) no coinciden con su hash" % pkg.bad_hashes)
    else:
        print("Hashes de bloques: correctos")


if __name__ == "__main__":
    main(sys.argv)
