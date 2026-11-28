"""Formatos de datos de Ace Combat 6 usados por la traducción (trabajo propio).

- PAC/TBL: DATA.TBL (entradas de 16 bytes) y DATA00/01.PAC; las entradas comprimidas van
  con XOR (bloque de 8 bytes sacado de los decimales de pi según el índice) y DEFLATE crudo.
- FHM: contenedor «FHM », u32 n en 0x10, n desplazamientos y n tamaños (big endian).
- Bloque de texto: FHM con [0] cabecera de 52 bytes, [1] registros de 32 bytes,
  [2] mapa de caracteres (código, fuente, glifo, 0x2F00), [3] tiempos, [4] ?, [5] texto
  (u16: índice en el mapa; 0xFFFF = salto de línea; 0xFFxx = pausa entre páginas),
  [6..] fuentes NFH y después sus atlas NTXR.
- NFH: cabecera de 0x50, tabla de 256 enteros (búsqueda por byte alto del código),
  registros de glifo de 32 bytes ordenados por código.
- NTXR de fuente: 8 bits por píxel en DXT5 (RGB = relleno, A = forma con borde),
  en mosaico de Xbox 360 y con palabras de 16 bits invertidas; datos en 0x1000.
"""
from __future__ import annotations

import re
import struct
import zlib
from dataclasses import dataclass, field, replace
from functools import lru_cache

# ---------------------------------------------------------------- PAC / TBL

_PI_WORDS = 2 * 255 + 3


@lru_cache(maxsize=1)
def _pi_words() -> tuple[int, ...]:
    bits = 32 * _PI_WORDS + 64

    def arctan_inv(x: int) -> int:
        total, term, k, sign = 0, (1 << bits) // x, 0, 1
        x2 = x * x
        while term // (2 * k + 1):
            total += sign * (term // (2 * k + 1))
            term //= x2
            k += 1
            sign = -sign
        return total

    frac = 16 * arctan_inv(5) - 4 * arctan_inv(239) - (3 << bits)
    return tuple((frac >> (bits - 32 * (i + 1))) & 0xFFFFFFFF for i in range(_PI_WORDS))


def _pad(index: int) -> bytes:
    w = _pi_words()
    k = 2 * (index & 0xFF) + 1
    return struct.pack(">II", w[k], w[k + 1])


def xor_pad(data: bytes, index: int) -> bytes:
    pad = _pad(index) * ((len(data) + 7) // 8)
    return bytes(a ^ b for a, b in zip(data, pad))


def pac_decompress(blob: bytes, index: int) -> bytes:
    return zlib.decompress(xor_pad(blob, index), wbits=-15)


def pac_compress(data: bytes, index: int) -> bytes:
    co = zlib.compressobj(9, zlib.DEFLATED, -15, 9)
    return xor_pad(co.compress(data) + co.flush(), index)


@dataclass
class TblEntry:
    index: int
    group: int
    offset: int
    csize: int
    dsize: int

    @property
    def data01(self) -> bool:
        return bool(self.group & 0x01000000)

    @property
    def raw(self) -> bool:
        return bool(self.group & 0x00020000)


def read_tbl(data: bytes) -> tuple[int, list[TblEntry]]:
    n, packs = struct.unpack_from(">II", data, 0)
    out = []
    for i in range(n):
        g, o, c, d = struct.unpack_from(">4I", data, 8 + 16 * i)
        out.append(TblEntry(i, g, o, c, d))
    return packs, out


def write_tbl(packs: int, entries: list[TblEntry]) -> bytes:
    b = bytearray(struct.pack(">II", len(entries), packs))
    for e in entries:
        b += struct.pack(">4I", e.group, e.offset, e.csize, e.dsize)
    return bytes(b)


# ---------------------------------------------------------------- FHM

def fhm_children(d: bytes):
    if d[:4] != b"FHM " or len(d) < 0x14:
        return None
    n = struct.unpack_from(">I", d, 0x10)[0]
    if n == 0 or 0x14 + 8 * n > len(d):
        return []
    offs = struct.unpack_from(">%dI" % n, d, 0x14)
    sizes = struct.unpack_from(">%dI" % n, d, 0x14 + 4 * n)
    return list(zip(offs, sizes))


def fhm_kids(d: bytes) -> list[bytes]:
    return [d[o:o + s] for o, s in fhm_children(d)]


def _pow2_align(v: int, cap: int = 0x10000) -> int:
    if v == 0:
        return cap
    a = v & -v
    return min(a, cap)


def _align(v: int, a: int) -> int:
    return (v + a - 1) // a * a


def _fill(out: bytearray, orig: bytes, upto: int):
    """Relleno de alineación: copia el del original en la misma posición (el disco no trae ceros)."""
    if upto > len(out):
        seg = orig[len(out):upto]
        out += seg + b"\0" * (upto - len(out) - len(seg))


def fhm_build(orig: bytes, kids: list[bytes], force: bool = False) -> bytes:
    """Rehace un FHM con hijos nuevos conservando cabecera y alineaciones originales."""
    ch = fhm_children(orig)
    assert ch is not None and len(ch) == len(kids)
    n = len(ch)
    if not force and all(orig[o:o + s] == k for (o, s), k in zip(ch, kids)):
        return orig
    first = min((o for o, s in ch), default=len(orig))
    out = bytearray(orig[:first])
    offs = []
    for (o, s), k in zip(ch, kids):
        _fill(out, orig, _align(len(out), _pow2_align(o)))
        offs.append(len(out))
        out += k
    end_orig = max((o + s for o, s in ch), default=first)
    tail_a = _pow2_align(len(orig)) if len(orig) > end_orig else 1
    _fill(out, orig, _align(len(out), tail_a))
    struct.pack_into(">%dI" % n, out, 0x14, *offs)
    struct.pack_into(">%dI" % n, out, 0x14 + 4 * n, *[len(k) for k in kids])
    return bytes(out)


def fhm_replace(d: bytes, path: tuple[int, ...], new: bytes) -> bytes:
    if not path:
        return new
    kids = fhm_kids(d)
    kids[path[0]] = fhm_replace(kids[path[0]], path[1:], new)
    return fhm_build(d, kids)


def fhm_get(d: bytes, path) -> bytes:
    for i in path:
        o, s = fhm_children(d)[i]
        d = d[o:o + s]
    return d


# ---------------------------------------------------------------- Xbox 360 mosaico / DXT5

def _tiled(x, y, width, log_bpp):
    aw = (width + 31) & ~31
    macro = ((x >> 5) + (y >> 5) * (aw >> 5)) << (log_bpp + 7)
    micro = ((x & 7) + ((y & 0xE) << 2)) << log_bpp
    off = macro + ((micro & ~0xF) << 1) + (micro & 0xF) + ((y & 1) << 4)
    return (((off & ~0x1FF) << 3) + ((y & 16) << 7) + ((off & 0x1C0) << 2)
            + (((((y & 8) >> 2) + (x >> 3)) & 3) << 6) + (off & 0x3F)) >> log_bpp


def _swap16(b: bytes) -> bytes:
    a = bytearray(b)
    a[0::2], a[1::2] = b[1::2], b[0::2]
    return bytes(a)


def untile_blocks(data: bytes, bw: int, bh: int) -> bytes:
    data = _swap16(data)
    out = bytearray(bw * bh * 16)
    for y in range(bh):
        for x in range(bw):
            o = _tiled(x, y, bw, 4) * 16
            out[(y * bw + x) * 16:(y * bw + x + 1) * 16] = data[o:o + 16]
    return bytes(out)


def tile_blocks(lin: bytes, bw: int, bh: int, size: int) -> bytes:
    out = bytearray(size)
    for y in range(bh):
        for x in range(bw):
            o = _tiled(x, y, bw, 4) * 16
            out[o:o + 16] = lin[(y * bw + x) * 16:(y * bw + x + 1) * 16]
    return _swap16(bytes(out))


def _alpha_pal(a0, a1):
    if a0 > a1:
        return [a0, a1] + [((7 - i) * a0 + i * a1) // 7 for i in range(1, 7)]
    return [a0, a1] + [((5 - i) * a0 + i * a1) // 5 for i in range(1, 5)] + [0, 255]


def _c565(c):
    return ((c >> 11) & 31) * 255 // 31, ((c >> 5) & 63) * 255 // 63, (c & 31) * 255 // 31


def decode_block(blk: bytes) -> list[tuple[int, int, int, int]]:
    pal = _alpha_pal(blk[0], blk[1])
    abits = int.from_bytes(blk[2:8], "little")
    alpha = [pal[(abits >> (3 * i)) & 7] for i in range(16)]
    c0, c1 = struct.unpack_from("<HH", blk, 8)
    bits = struct.unpack_from("<I", blk, 12)[0]
    p0, p1 = _c565(c0), _c565(c1)
    if c0 > c1:
        cp = [p0, p1, tuple((2 * a + b) // 3 for a, b in zip(p0, p1)),
              tuple((a + 2 * b) // 3 for a, b in zip(p0, p1))]
    else:
        cp = [p0, p1, tuple((a + b) // 2 for a, b in zip(p0, p1)), (0, 0, 0)]
    return [cp[(bits >> (2 * i)) & 3] + (alpha[i],) for i in range(16)]


def encode_block(px: list[tuple[int, int, int, int]]) -> bytes:
    """DXT5 sencillo: alfa con 8 niveles entre mín y máx; color blanco-negro por luminancia."""
    al = [p[3] for p in px]
    hi, lo = max(al), min(al)
    if hi == lo:
        a0, a1 = (hi, lo) if hi else (0, 1)
        idx = [0] * 16
    else:
        a0, a1 = hi, lo
        pal = _alpha_pal(a0, a1)
        idx = [min(range(8), key=lambda k: abs(pal[k] - a)) for a in al]
    abits = 0
    for i, k in enumerate(idx):
        abits |= k << (3 * i)
    lum = [(p[0] * 3 + p[1] * 6 + p[2]) // 10 for p in px]
    if max(lum) == min(lum) and max(lum) in (0, 255):
        c0, c1 = (0xFFFF, 0x0000)
        cidx = [0 if lum[0] == 255 else 1] * 16
    else:
        c0, c1 = 0xFFFF, 0x0000
        levels = [255, 0, 170, 85]
        cidx = [min(range(4), key=lambda k: abs(levels[k] - v)) for v in lum]
    cbits = 0
    for i, k in enumerate(cidx):
        cbits |= k << (2 * i)
    return bytes([a0, a1]) + abits.to_bytes(6, "little") + struct.pack("<HHI", c0, c1, cbits)


class Atlas:
    """Atlas NTXR de una fuente: decodifica a RGBA y recodifica solo los bloques tocados."""

    def __init__(self, ntxr: bytes):
        assert ntxr[:4] == b"NTXR"
        self.raw = ntxr
        self.w, self.h = struct.unpack_from(">HH", ntxr, 0x24)
        self.size = struct.unpack_from(">I", ntxr, 0x18)[0]
        self.data_off = len(ntxr) - self.size
        # DXT5 en mosaico: el almacenamiento va alineado a 32 bloques por eje.
        self.bw, self.bh = self.w // 4, self.h // 4
        self.sbw, self.sbh = _align(self.bw, 32), _align(self.bh, 32)
        assert self.size == self.sbw * self.sbh * 16, "atlas no DXT5"
        full = untile_blocks(ntxr[self.data_off:], self.sbw, self.sbh)
        self.lin = bytearray(b"".join(full[(y * self.sbw) * 16:(y * self.sbw + self.bw) * 16]
                                      for y in range(self.bh)))
        self.dirty = False
        self._px = None

    def pixels(self):
        if self._px is None:
            w = self.w
            px = [None] * (w * self.h)
            for by in range(self.bh):
                for bx in range(self.bw):
                    o = (by * self.bw + bx) * 16
                    blk = decode_block(bytes(self.lin[o:o + 16]))
                    for i in range(16):
                        px[(by * 4 + i // 4) * w + bx * 4 + i % 4] = blk[i]
            self._px = px
        return self._px

    def block_empty(self, bx, by) -> bool:
        o = (by * self.bw + bx) * 16
        b = self.lin[o:o + 8]
        pal = _alpha_pal(b[0], b[1])
        bits = int.from_bytes(b[2:8], "little")
        return all(pal[(bits >> (3 * i)) & 7] == 0 for i in range(16))

    def cut(self, x, y, w, h):
        px = self.pixels()
        return [[px[(y + j) * self.w + x + i] for i in range(w)] for j in range(h)]

    def find_free(self, w, h, used_rects):
        """Busca un hueco alineado a 4 px cuyos bloques estén vacíos y no pisen glifos."""
        bw, bh = (w + 4 + 3) // 4, (h + 4 + 3) // 4  # 2 px de margen
        for by in range(0, self.bh - bh + 1):
            for bx in range(0, self.bw - bw + 1):
                ok = True
                for j in range(bh):
                    for i in range(bw):
                        if not self.block_empty(bx + i, by + j):
                            ok = False
                            break
                    if not ok:
                        break
                if not ok:
                    continue
                x0, y0, x1, y1 = bx * 4, by * 4, (bx + bw) * 4, (by + bh) * 4
                if any(not (x1 <= rx or rx + rw <= x0 or y1 <= ry or ry + rh <= y0)
                       for rx, ry, rw, rh in used_rects):
                    continue
                return x0 + 2, y0 + 2
        return None

    def paste(self, x, y, glyph):
        h, w = len(glyph), len(glyph[0]) if glyph else 0
        px = self.pixels()
        for j in range(h):
            for i in range(w):
                px[(y + j) * self.w + x + i] = glyph[j][i]
        for by in range((y - 2) // 4, (y + h + 2 + 3) // 4):
            for bx in range((x - 2) // 4, (x + w + 2 + 3) // 4):
                if 0 <= bx < self.bw and 0 <= by < self.bh:
                    blk = [px[(by * 4 + k // 4) * self.w + bx * 4 + k % 4] for k in range(16)]
                    o = (by * self.bw + bx) * 16
                    self.lin[o:o + 16] = encode_block(blk)
        self.dirty = True

    def repaint(self, items):
        """Vacía el atlas y pinta cada (x, y, bitmap); recodifica todos los bloques."""
        px = self.pixels()
        for i in range(len(px)):
            px[i] = (0, 0, 0, 0)
        for x, y, bmp in items:
            for j, row in enumerate(bmp):
                o = (y + j) * self.w + x
                px[o:o + len(row)] = row
        for by in range(self.bh):
            for bx in range(self.bw):
                blk = [px[(by * 4 + k // 4) * self.w + bx * 4 + k % 4] for k in range(16)]
                o = (by * self.bw + bx) * 16
                self.lin[o:o + 16] = encode_block(blk)
        self.dirty = True

    def to_bytes(self) -> bytes:
        if not self.dirty:
            return self.raw
        full = bytearray(untile_blocks(self.raw[self.data_off:], self.sbw, self.sbh))
        for y in range(self.bh):
            full[(y * self.sbw) * 16:(y * self.sbw + self.bw) * 16] =                 self.lin[y * self.bw * 16:(y + 1) * self.bw * 16]
        return self.raw[:self.data_off] + tile_blocks(bytes(full), self.sbw, self.sbh, self.size)


# ---------------------------------------------------------------- NFH

@dataclass
class Glyph:
    code: int
    x: int
    y: int
    bx: int
    by: int
    adv: int
    w: int
    h: int
    extra: bytes = b""   # palabras 0, 4 y 7 del registro (siempre cero en el disco)
    adv_lo: int = 0


@dataclass
class Nfh:
    size_a: int
    name: bytes
    style: bytes
    tail: bytes
    glyphs: list[Glyph] = field(default_factory=list)

    @property
    def fontname(self) -> str:
        return self.name.split(b"\0")[0].decode("latin1")


def parse_nfh(n: bytes) -> Nfh:
    magic, a, count, z = struct.unpack_from(">4sIII", n, 0)
    assert magic == b"NFH\0"
    gl = []
    for i in range(count):
        o = 0x450 + 32 * i
        x, y = struct.unpack_from(">HH", n, o + 4)
        bx, by, adv, adv_lo = struct.unpack_from(">hhhh", n, o + 8)
        w, h, code = n[o + 20], n[o + 21], struct.unpack_from(">H", n, o + 22)[0]
        gl.append(Glyph(code, x, y, bx, by, adv, w, h, n[o:o + 4] + n[o + 16:o + 20] + n[o + 28:o + 32], adv_lo))
    tail = n[0x450 + 32 * count:]
    return Nfh(a, n[16:48], n[48:80], tail, gl)


def build_nfh(f: Nfh) -> bytes:
    gl = sorted(f.glyphs, key=lambda g: g.code)
    count = len(gl)
    # Tabla por byte alto: índice del primer glifo del grupo menos su byte bajo.
    # Cada glifo lleva (posición en su grupo, glifos que le siguen en el grupo).
    tab = [-0x7FFFFFFF] * 256
    groups: dict[int, list[int]] = {}
    for i, g in enumerate(gl):
        groups.setdefault(g.code >> 8, []).append(i)
    for hi, idxs in groups.items():
        tab[hi] = idxs[0] - (gl[idxs[0]].code & 0xFF)
    rank = {}
    for hi, idxs in groups.items():
        for r, i in enumerate(idxs):
            rank[i] = (r, len(idxs) - 1 - r)
    b = bytearray(struct.pack(">4sIII", b"NFH\0", f.size_a, count, 0))
    b += f.name + f.style
    b += struct.pack(">256i", *tab)
    for i, g in enumerate(gl):
        e = g.extra or b"\0" * 12
        b += e[0:4] + struct.pack(">HHhhhh", g.x, g.y, g.bx, g.by, g.adv, g.adv_lo) + e[4:8]
        b += bytes([g.w, g.h]) + struct.pack(">H", g.code)
        r = rank[i]
        b += bytes([min(r[0], 255), min(r[1], 255), 0, 0])
        b += e[8:12]
    b += f.tail
    return bytes(b)


# ---------------------------------------------------------------- bloque de texto

CTRL = re.compile(r"\{([0-9a-f]{4})\}")


def is_text_block(d: bytes) -> bool:
    ch = fhm_children(d)
    if not ch or len(ch) < 8:
        return False
    if ch[0][1] != 52:
        return False
    o6 = ch[6][0]
    return d[o6:o6 + 4] == b"NFH\0"


def find_text_blocks(d: bytes, path=()):
    if is_text_block(d):
        yield path, d
        return
    ch = fhm_children(d)
    if ch:
        for i, (o, s) in enumerate(ch):
            yield from find_text_blocks(d[o:o + s], path + (i,))


@dataclass
class TextBlock:
    raw: bytes
    kids: list[bytes]
    nstr: int
    nfont: int
    nfh_at: int
    ntxr_at: int
    charmap: list[tuple[int, int, int, int]]
    records: list[bytes]
    units: list[list[int]]

    @staticmethod
    def parse(d: bytes) -> "TextBlock":
        k = fhm_kids(d)
        hdr = struct.unpack_from(">13H", k[0], 0)
        nstr, nch, nfont = hdr[1], hdr[2], hdr[3]
        nfh_at, ntxr_at = hdr[8], hdr[9]
        cm = [struct.unpack_from(">HHHH", k[2], i) for i in range(0, len(k[2]) - 7, 8)]
        recs = [k[1][i:i + 32] for i in range(0, len(k[1]), 32)]
        txt = k[5]
        u = list(struct.unpack(">%dH" % (len(txt) // 2), txt[:len(txt) // 2 * 2]))
        units = []
        for r in recs:
            ln, off = struct.unpack_from(">H2xI", r, 0)
            units.append(u[off:off + ln])
        return TextBlock(d, k, nstr, nfont, nfh_at, ntxr_at, cm, recs, units)

    def rec_font(self, i):
        return struct.unpack_from(">H", self.records[i], 18)[0]

    def rec_main_font(self, i):
        fonts = [self.charmap[x][1] for x in self.units[i] if x < len(self.charmap)]
        if not fonts:
            f = self.rec_font(i)
            return f if f < self.nfont else 0
        return max(set(fonts), key=fonts.count)

    def rec_lines(self, i):
        return struct.unpack_from(">H", self.records[i], 12)[0]

    def text(self, i) -> str:
        out = []
        for x in self.units[i]:
            if x == 0xFFFF:
                out.append("\n")
            elif x >= 0xFF00:
                out.append("{%04x}" % x)
            elif x < len(self.charmap):
                out.append(chr(self.charmap[x][0]))
            else:
                out.append("{%04x}" % x)
        return "".join(out)

    def texts(self):
        return [self.text(i) for i in range(len(self.records))]


def tokenize(s: str):
    """Devuelve una lista de códigos: int (carácter) o ('ctl', valor)."""
    out = []
    i = 0
    while i < len(s):
        m = CTRL.match(s, i)
        if m:
            out.append(("ctl", int(m.group(1), 16)))
            i = m.end()
            continue
        c = s[i]
        out.append(("ctl", 0xFFFF) if c == "\n" else ord(c))
        i += 1
    return out


# ---------------------------------------------------------------- biblioteca de glifos

class GlyphLibrary:
    """Glifos (métricas + RGBA) por (fuente, tamaño, código), sacados de todos los idiomas."""

    def __init__(self):
        self.g: dict[tuple[str, int, int], tuple[Glyph, list]] = {}

    def harvest_block(self, tb: "TextBlock", only_codes=None):
        for fi in range(tb.nfont):
            nfh = parse_nfh(tb.kids[tb.nfh_at + fi])
            want = [g for g in nfh.glyphs
                    if (nfh.fontname, nfh.size_a, g.code) not in self.g and g.w and g.h
                    and (only_codes is None or g.code in only_codes)]
            if not want:
                continue
            atlas = Atlas(tb.kids[tb.ntxr_at + fi])
            for g in want:
                self.g[(nfh.fontname, nfh.size_a, g.code)] = (g, atlas.cut(g.x, g.y, g.w, g.h))

    def get(self, font, size, code):
        return self.g.get((font, size, code))

    def save(self, path):
        import pickle
        with open(path, "wb") as f:
            pickle.dump(self.g, f)

    @staticmethod
    def load(path) -> "GlyphLibrary":
        import pickle
        lib = GlyphLibrary()
        with open(path, "rb") as f:
            lib.g = pickle.load(f)
        return lib


def text_width(nfh: Nfh, s: str) -> float:
    adv = {g.code: g.adv for g in nfh.glyphs}
    return sum(adv.get(ord(c), 0) for c in s) / 64.0


# ---------------------------------------------------------------- reconstrucción

class MissingGlyph(Exception):
    pass


# código -> (orden de colocación, sustituto sin tilde). Las mayúsculas van últimas, así que
# son las primeras en quedarse sin tilde si el atlas no tiene sitio.
DEGRADABLES = {ord(a): (1, ord(b)) for a, b in zip("áéíóúü", "aeiouu")}
DEGRADABLES.update({ord(a): (2, ord(b)) for a, b in zip("ÁÉÍÓÚÜ", "AEIOUU")})


def _shelf_pack(sizes, aw, ah, gap=2):
    """Coloca rectángulos (w, h) por estantes, de más alto a más bajo. None si no caben."""
    orden = sorted(range(len(sizes)), key=lambda i: (-sizes[i][1], -sizes[i][0]))
    pos = [None] * len(sizes)
    x, y, alto = 1, 1, 0
    for i in orden:
        w, h = sizes[i]
        if x + w + 1 > aw:
            x, y, alto = 1, y + alto + gap, 0
        if y + h + 1 > ah or x + w + 1 > aw:
            return None
        pos[i] = (x, y)
        x += w + gap
        alto = max(alto, h)
    return pos


def _repack_font(f: "Nfh", atlas: "Atlas", original: "Atlas", vivos: set, nuevos: list,
                 lib: "GlyphLibrary"):
    """Rehace el atlas de una fuente subconjunto: conserva los glifos en uso (y los que no son
    letras ni cifras) y añade `nuevos`; deja fuera primero las mayúsculas con tilde y luego las
    minúsculas. Devuelve los códigos que no cupieron, o None si ni sin tildes cabe."""
    viejos = [g for g in f.glyphs if g.w and g.h and
              (g.code in vivos or not (g.code < 0x80 and chr(g.code).isalnum()))]
    nuevos = sorted(nuevos, key=lambda c: (DEGRADABLES.get(c, (0, 0))[0], c))
    for corte in range(len(nuevos), -1, -1):
        quitados = nuevos[corte:]
        if any(c not in DEGRADABLES for c in quitados):
            return None
        meter = nuevos[:corte]
        srcs = [lib.get(f.fontname, f.size_a, c) for c in meter]
        sizes = [(g.w, g.h) for g in viejos] + [(s[0].w, s[0].h) for s in srcs]
        pos = _shelf_pack(sizes, atlas.w, atlas.h)
        if pos is None:
            continue
        items, glyphs = [], []
        idx = {id(g): i for i, g in enumerate(viejos)}
        for g in f.glyphs:
            if id(g) in idx:
                x, y = pos[idx[id(g)]]
                items.append((x, y, original.cut(g.x, g.y, g.w, g.h)))
                g = replace(g, x=x, y=y)
            glyphs.append(g)
        for k, (c, (sg, bmp)) in enumerate(zip(meter, srcs)):
            x, y = pos[len(viejos) + k]
            items.append((x, y, bmp))
            glyphs.append(Glyph(c, x, y, sg.bx, sg.by, sg.adv, sg.w, sg.h, sg.extra, sg.adv_lo))
        atlas.repaint(items)
        f.glyphs = sorted(glyphs, key=lambda g: g.code)
        return quitados
    return None


def rebuild_text_block(tb: TextBlock, texts: list[str], lib: GlyphLibrary | None = None) -> bytes:
    """Escribe los textos nuevos en el bloque; añade a cada fuente los glifos que falten.

    Un registro puede mezclar fuentes (cada entrada del mapa elige la suya); el texto nuevo
    usa la fuente más frecuente del registro original. Los registros sin cambios conservan
    sus unidades tal cual.
    """
    assert len(texts) == len(tb.records)
    n = len(tb.records)
    same = [texts[i] == tb.text(i) for i in range(n)]
    toks = [None if same[i] else tokenize(texts[i]) for i in range(n)]
    main_font = [tb.rec_main_font(i) for i in range(n)]
    nfhs = [parse_nfh(tb.kids[tb.nfh_at + fi]) for fi in range(tb.nfont)]
    atlases: dict[int, Atlas] = {}
    need: dict[int, set[int]] = {fi: set() for fi in range(tb.nfont)}
    for i in range(n):
        if toks[i] is None:
            continue
        for t in toks[i]:
            if isinstance(t, int):
                need[main_font[i]].add(t)
    nfh_changed = set()
    degradados: dict[int, dict[int, int]] = {}
    for fi, codes in need.items():
        have = {g.code for g in nfhs[fi].glyphs}
        # Las letras que pueden perder la tilde se colocan al final: si el atlas se llena,
        # esas (primero mayúsculas, luego minúsculas) se escriben sin tilde en esta fuente.
        missing = sorted(codes - have, key=lambda c: (DEGRADABLES.get(c, (0, 0))[0], c))
        if not missing:
            continue
        f = nfhs[fi]
        if lib is None:
            raise MissingGlyph("%s %d: faltan %s" % (f.fontname, f.size_a, "".join(map(chr, missing))))
        for code in missing:
            if lib.get(f.fontname, f.size_a, code) is None:
                raise MissingGlyph("%s %d: sin glifo para %r" % (f.fontname, f.size_a, chr(code)))
        glifos_orig = list(f.glyphs)
        atlas = atlases[fi] = Atlas(tb.kids[tb.ntxr_at + fi])
        used = [(g.x - 1, g.y - 1, g.w + 2, g.h + 2) for g in f.glyphs]
        fallidos = []
        for code in missing:
            sg, bmp = lib.get(f.fontname, f.size_a, code)
            pos = atlas.find_free(sg.w, sg.h, used)
            if pos is None:
                fallidos.append(code)
                continue
            x, y = pos
            atlas.paste(x, y, bmp)
            used.append((x - 1, y - 1, sg.w + 2, sg.h + 2))
            f.glyphs.append(Glyph(code, x, y, sg.bx, sg.by, sg.adv, sg.w, sg.h, sg.extra, sg.adv_lo))
        # Solo en fuentes subconjunto (les falta alguna mayúscula) se rehace el atlas: una
        # fuente completa puede pintar texto dinámico (nombres, etc.) y no se le quita nada.
        subconjunto = not set(range(0x41, 0x5B)) <= have
        rehecho = bool(fallidos and subconjunto)
        if rehecho:
            # Las fuentes de radio son subconjuntos hechos a medida con el atlas fragmentado:
            # se recolocan todos los glifos que siguen en uso más los nuevos.
            vivos = set(codes)
            for i in range(n):
                if toks[i] is None:
                    vivos |= {tb.charmap[x][0] for x in tb.units[i]
                              if x < len(tb.charmap) and tb.charmap[x][1] == fi}
            f.glyphs = glifos_orig
            original = Atlas(tb.kids[tb.ntxr_at + fi])
            atlas = atlases[fi] = Atlas(tb.kids[tb.ntxr_at + fi])
            fallidos = _repack_font(f, atlas, original, vivos, missing, lib)
            if fallidos is None:
                raise MissingGlyph("%s %d: atlas lleno al rehacerlo" % (f.fontname, f.size_a))
        for code in fallidos:
            if code in DEGRADABLES and DEGRADABLES[code][1] in (codes if rehecho else codes | have):
                degradados.setdefault(fi, {})[code] = DEGRADABLES[code][1]
            else:
                raise MissingGlyph("%s %d: atlas lleno al añadir %r" % (f.fontname, f.size_a, chr(code)))
        f.glyphs.sort(key=lambda g: g.code)
        nfh_changed.add(fi)
    for fi, sub in degradados.items():
        need[fi] = {sub.get(c, c) for c in need[fi]}
        for i in range(n):
            if toks[i] is not None and main_font[i] == fi:
                toks[i] = [sub.get(t, t) if isinstance(t, int) else t for t in toks[i]]
    if degradados:
        rebuild_text_block.degradados = {nfhs[fi].fontname + " %d" % nfhs[fi].size_a:
                                         "".join(map(chr, s)) for fi, s in degradados.items()}

    # Mapa de caracteres: originales + nuevos, ordenados por (fuente, código).
    old_pairs = [(c[1], c[0]) for c in tb.charmap]
    pairs = set(old_pairs)
    for fi, codes in need.items():
        pairs |= {(fi, c) for c in codes}
    if pairs == set(old_pairs) and not nfh_changed:
        cm = list(tb.charmap)
    else:
        flag = tb.charmap[0][3] if tb.charmap else 0x2F00
        orig = {(c[1], c[0]): c for c in tb.charmap}
        gidx = [{g.code: i for i, g in enumerate(f.glyphs)} for f in nfhs]
        cm = []
        for fi, code in sorted(pairs):
            o = orig.get((fi, code))
            gi = gidx[fi].get(code, o[2] if o else 0)
            cm.append((code, fi, gi, o[3] if o else flag))
    where = {(c[1], c[0]): i for i, c in enumerate(cm)}
    remap = {i: where[p] for i, p in enumerate(old_pairs)}

    units_all = []
    recs = []
    for i in range(n):
        if toks[i] is None:
            u = [remap.get(x, x) if x < len(tb.charmap) else x for x in tb.units[i]]
        else:
            fi = main_font[i]
            u = [t[1] if isinstance(t, tuple) else where[(fi, t)] for t in toks[i]]
        r = bytearray(tb.records[i])
        struct.pack_into(">H", r, 0, len(u))
        struct.pack_into(">I", r, 4, len(units_all))
        # El campo vale nº de líneas en subtítulos; en menús a veces es otra cosa: solo se
        # actualiza cuando en el original coincidía con el nº de líneas.
        if toks[i] is not None and tb.rec_lines(i) == tb.units[i].count(0xFFFF) + 1:
            struct.pack_into(">H", r, 12, u.count(0xFFFF) + 1)
        units_all += u
        recs.append(bytes(r))

    kids = list(tb.kids)
    hdr = bytearray(kids[0])
    struct.pack_into(">H", hdr, 4, len(cm))
    kids[0] = bytes(hdr)
    kids[1] = b"".join(recs) + tb.kids[1][len(tb.records) * 32:]
    kids[2] = b"".join(struct.pack(">HHHH", *c) for c in cm) + tb.kids[2][len(tb.charmap) * 8:]
    old_units = max((struct.unpack_from(">H2xI", r, 0)[1] + struct.unpack_from(">H", r, 0)[0]
                     for r in tb.records), default=0)
    kids[5] = struct.pack(">%dH" % len(units_all), *units_all) + tb.kids[5][old_units * 2:]
    for fi in nfh_changed:
        kids[tb.nfh_at + fi] = build_nfh(nfhs[fi])
    for fi, a in atlases.items():
        kids[tb.ntxr_at + fi] = a.to_bytes()
    return fhm_build(tb.raw, kids)
