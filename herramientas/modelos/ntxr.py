"""Contenedor de texturas NTXR de AC6 (NUT de Namco para Xbox 360).

Cabecera 0x10: 'NTXR', version u16 (0x020c), n u16, relleno.
Cada textura: cabecera (tam_cab, normalmente 0x50) y datos en mosaico de Xbox 360:
  +0 tam_total u32, +4 0, +8 tam_datos u32, +0xC tam_cab u16, +0xE 0,
  +0x10 ? u16, n_mips u16? (byte), formato u8, ..., ancho u16 (+0x14), alto u16 (+0x16),
  +0x20 desplazamiento de datos u32 desde el principio de esta cabecera (los datos quedan en múltiplos de 4096),
  'eXt', 'GIDX' + hash u32.
Formatos vistos: 0 = DXT1, 2 = DXT5, 0x13 = ARGB 8888.
"""
import struct, sys
from pathlib import Path
import numpy as np
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'traduccion'))
from ac6_formatos import _tiled, _align

def u16(b, o): return struct.unpack_from('>H', b, o)[0]
def u32(b, o): return struct.unpack_from('>I', b, o)[0]

BPB = {0: 8, 1: 16, 2: 16, 0x13: 4}  # bytes por bloque (DXT) o por pixel (ARGB)

def listar(b):
    assert b[:4] == b'NTXR'
    n = u16(b, 6)
    cab = []
    o = 0x10
    for i in range(n):
        tot, datos, tcab = u32(b, o), u32(b, o + 8), u16(b, o + 0xC)
        mips = b[o + 0x11]; fmt = b[o + 0x13]
        w, h = u16(b, o + 0x14), u16(b, o + 0x16)
        rel = u32(b, o + 0x20)
        g = b.find(b'GIDX', o, o + tcab)
        hsh = u32(b, g + 8) if g >= 0 else None
        cab.append(dict(i=i, cab=o, tot=tot, datos=datos, tcab=tcab, mips=mips, fmt=fmt, w=w, h=h, rel=rel, hash=hsh))
        o += tcab
    # 'rel' es relativo al principio de la cabecera. Hasta el 14/12/2026 se sumaban 32 bytes de más y cada textura
    # escrita salía con los bloques de 4x4 corridos (grano en la pintura y rótulos ilegibles).
    for c in cab:
        c['p'] = c['cab'] + c['rel']
    return cab

def _swap16(a): return a.reshape(-1, 2)[:, ::-1].reshape(-1)

def _c565(v):
    r = ((v >> 11) & 31) * 255 // 31; g = ((v >> 5) & 63) * 255 // 63; b = (v & 31) * 255 // 31
    return np.stack([r, g, b], -1)

def _dxt_color(blk, img, bx, by, punch=True):
    c0 = int(blk[0]) | int(blk[1]) << 8; c1 = int(blk[2]) | int(blk[3]) << 8
    p = [_c565(np.array(c0)), _c565(np.array(c1))]
    if c0 > c1 or not punch:
        p += [(2 * p[0] + p[1]) // 3, (p[0] + 2 * p[1]) // 3]
    else:
        p += [(p[0] + p[1]) // 2, np.array([0, 0, 0])]
    bits = int.from_bytes(bytes(blk[4:8]), 'little')
    for i in range(16):
        img[by * 4 + i // 4, bx * 4 + i % 4, :3] = p[(bits >> (2 * i)) & 3]

def _dxt5_alpha(blk, img, bx, by):
    a0, a1 = int(blk[0]), int(blk[1])
    if a0 > a1: pal = [a0, a1] + [((7 - k) * a0 + k * a1) // 7 for k in range(1, 7)]
    else: pal = [a0, a1] + [((5 - k) * a0 + k * a1) // 5 for k in range(1, 5)] + [0, 255]
    bits = int.from_bytes(bytes(blk[2:8]), 'little')
    for i in range(16):
        img[by * 4 + i // 4, bx * 4 + i % 4, 3] = pal[(bits >> (3 * i)) & 7]

def decodificar(b, c):
    """Mip 0 de la textura como RGBA uint8 (alto, ancho, 4)."""
    w, h, f = c['w'], c['h'], c['fmt']
    raw = np.frombuffer(b, np.uint8, offset=c['p'])[:c['datos']]
    if len(raw) < c['datos']: raw = np.concatenate([raw, np.zeros(c['datos'] - len(raw), np.uint8)])
    img = np.zeros((h, w, 4), np.uint8); img[..., 3] = 255
    if f == 0x13:
        aw, ah = _align(w, 32), _align(h, 32)
        px = raw[:aw * ah * 4].reshape(-1, 4)
        for y in range(h):
            for x in range(w):
                a, r, g, bb = px[_tiled(x, y, aw, 2)]
                img[y, x] = (r, g, bb, a)
        return img
    bpb = BPB[f]; bw, bh = w // 4, h // 4; sbw = _align(bw, 32)
    data = _swap16(raw.copy())
    lb = 3 if bpb == 8 else 4
    for by in range(bh):
        for bx in range(bw):
            o = _tiled(bx, by, sbw, lb) * bpb
            blk = data[o:o + bpb]
            if f == 0: _dxt_color(blk, img, bx, by)
            else:
                _dxt5_alpha(blk[:8], img, bx, by); _dxt_color(blk[8:], img, bx, by, punch=False)
    return img
