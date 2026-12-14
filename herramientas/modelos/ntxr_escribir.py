"""Escritura de texturas en un NTXR de AC6: ARGB8888 (0x13), DXT1 (0) y DXT5 (2) con el mosaico de Xbox 360.

Es el inverso de ntxr.decodificar: solo se sustituyen los datos del mip 0 de una textura que ya existe
(cabecera, hash y tamaños se conservan). La imagen debe tener el ancho y alto de la textura.
"""
import struct
import numpy as np

from ntxr import listar, decodificar  # noqa: F401  (decodificar se usa en las comprobaciones)


def _tiled(x, y, width, log_bpp):
    """Igual que ac6_formatos._tiled, pero sobre matrices de numpy."""
    aw = (width + 31) & ~31
    macro = ((x >> 5) + (y >> 5) * (aw >> 5)) << (log_bpp + 7)
    micro = ((x & 7) + ((y & 0xE) << 2)) << log_bpp
    off = macro + ((micro & ~0xF) << 1) + (micro & 0xF) + ((y & 1) << 4)
    return (((off & ~0x1FF) << 3) + ((y & 16) << 7) + ((off & 0x1C0) << 2)
            + (((((y & 8) >> 2) + (x >> 3)) & 3) << 6) + (off & 0x3F)) >> log_bpp


def _align(v, a):
    return (v + a - 1) // a * a


def _swap16(a: np.ndarray) -> np.ndarray:
    return a.reshape(-1, 2)[:, ::-1].reshape(-1)


def _bloques(img: np.ndarray) -> np.ndarray:
    """(alto, ancho, c) -> (bh, bw, 16, c) en el orden de los píxeles del bloque."""
    h, w, c = img.shape
    return img.reshape(h // 4, 4, w // 4, 4, c).transpose(0, 2, 1, 3, 4).reshape(h // 4, w // 4, 16, c)


def _a565(rgb):
    rgb = rgb.astype(np.int32)
    return ((rgb[..., 0] * 31 + 127) // 255 << 11) | ((rgb[..., 1] * 63 + 127) // 255 << 5) | ((rgb[..., 2] * 31 + 127) // 255)


def _dxt_color(px: np.ndarray) -> np.ndarray:
    """Bloques de color DXT (bh, bw, 8 bytes) en cuatro colores, extremos por luminancia."""
    rgb = px[..., :3].astype(np.float32)
    lum = rgb @ np.array([0.3, 0.59, 0.11], np.float32)
    imax = lum.argmax(-1)
    imin = lum.argmin(-1)
    cmax = np.take_along_axis(rgb, imax[..., None, None], -2)[..., 0, :]
    cmin = np.take_along_axis(rgb, imin[..., None, None], -2)[..., 0, :]
    c0 = _a565(cmax)
    c1 = _a565(cmin)
    swap = c0 < c1
    c0, c1 = np.where(swap, c1, c0), np.where(swap, c0, c1)
    cmax, cmin = np.where(swap[..., None], cmin, cmax), np.where(swap[..., None], cmax, cmin)
    d = cmin - cmax
    dd = (d * d).sum(-1)
    t = ((rgb - cmax[..., None, :]) * d[..., None, :]).sum(-1) / np.maximum(dd, 1e-6)[..., None]
    idx = np.where(t < 1 / 6, 0, np.where(t < 0.5, 2, np.where(t < 5 / 6, 3, 1)))
    idx = np.where((c0 == c1)[..., None], 0, idx).astype(np.uint32)
    bits = (idx << (2 * np.arange(16, dtype=np.uint32))).sum(-1).astype(np.uint32)
    out = np.zeros(c0.shape + (8,), np.uint8)
    out[..., 0] = c0 & 0xFF
    out[..., 1] = c0 >> 8
    out[..., 2] = c1 & 0xFF
    out[..., 3] = c1 >> 8
    for k in range(4):
        out[..., 4 + k] = (bits >> (8 * k)) & 0xFF
    return out


def _dxt5_alpha(a: np.ndarray) -> np.ndarray:
    a = a.astype(np.int32)
    a0 = a.max(-1)
    a1 = a.min(-1)
    t = (a0[..., None] - a) / np.maximum(a0 - a1, 1)[..., None]
    k = np.rint(t * 7).astype(np.int64)
    idx = np.where(k == 0, 0, np.where(k == 7, 1, k + 1))
    idx = np.where((a0 == a1)[..., None], 0, idx).astype(np.uint64)
    bits = (idx << (3 * np.arange(16, dtype=np.uint64))).sum(-1)
    out = np.zeros(a0.shape + (8,), np.uint8)
    out[..., 0] = a0
    out[..., 1] = a1
    for k in range(6):
        out[..., 2 + k] = (bits >> np.uint64(8 * k)) & np.uint64(0xFF)
    return out


def codificar(img: np.ndarray, fmt: int) -> bytes:
    """Imagen RGBA uint8 (alto, ancho, 4) -> datos del mip 0 en mosaico, como los lee el juego."""
    h, w = img.shape[:2]
    if fmt == 0x13:
        aw, ah = _align(w, 32), _align(h, 32)
        out = np.zeros((ah * aw, 4), np.uint8)
        y, x = np.mgrid[0:h, 0:w]
        idx = _tiled(x, y, aw, 2)
        out[idx.reshape(-1)] = img[..., [3, 0, 1, 2]].reshape(-1, 4)
        return out.tobytes()
    px = _bloques(img)
    if fmt == 0:
        blk = _dxt_color(px)
        bpb, lb = 8, 3
    elif fmt == 2:
        blk = np.concatenate([_dxt5_alpha(px[..., 3]), _dxt_color(px)], -1)
        bpb, lb = 16, 4
    else:
        raise ValueError(f'formato {fmt:x}')
    bh, bw = blk.shape[:2]
    sbw = _align(bw, 32)
    by, bx = np.mgrid[0:bh, 0:bw]
    o = _tiled(bx, by, sbw, lb)
    n = max(int(o.max()) + 1, _align(bh, 32) * sbw)
    out = np.zeros((n, bpb), np.uint8)
    out[o.reshape(-1)] = blk.reshape(-1, bpb)
    return _swap16(out.reshape(-1)).tobytes()


def poner(ntxr: bytes, i: int, img: np.ndarray) -> bytes:
    """Sustituye los datos de la textura i del NTXR por la imagen (ya del tamaño de la textura)."""
    c = listar(ntxr)[i]
    assert img.shape[:2] == (c['h'], c['w']), (img.shape, c['w'], c['h'])
    datos = codificar(img, c['fmt'])[:c['datos']]
    datos += b'\0' * (c['datos'] - len(datos))
    b = bytearray(ntxr)
    b[c['p']:c['p'] + c['datos']] = datos
    return bytes(b)


def redimensionar(ntxr: bytes, i: int, w: int, h: int, fmt: int | None = None) -> bytes:
    """NTXR con la textura i de otro tamaño (y de otro formato si se da; un solo nivel): sus datos pasan a un bloque nuevo
    al final (alineado como los de mecanica.anadir) y la cabecera apunta allí. Los datos viejos se quedan sin
    usar: compactar() los quita."""
    c = listar(ntxr)[i]
    fmt = c['fmt'] if fmt is None else fmt
    if (c['w'], c['h'], c['fmt']) == (w, h, fmt):
        return ntxr
    aw, ah = (max(w, 32), max(h, 32)) if fmt == 0x13 else (max(w, 128), max(h, 128))
    datos = {0: aw * ah // 2, 2: aw * ah, 0x13: aw * ah * 4}[fmt]
    datos = (datos + 4095) & ~4095
    out = bytearray(ntxr)
    out += b'\0' * (-len(out) % 4096)
    p = len(out)
    o = c['cab']
    struct.pack_into('>I', out, o, datos + c['tcab'])
    struct.pack_into('>I', out, o + 8, datos)
    out[o + 0x11], out[o + 0x13] = 1, fmt
    struct.pack_into('>HH', out, o + 0x14, w, h)
    struct.pack_into('>I', out, o + 0x20, p - o)
    return bytes(out + b'\0' * datos)


def compactar(ntxr: bytes) -> bytes:
    """El mismo NTXR sin los bloques de datos que ya no usa ninguna textura, cada una alineada a 4096. Importa: todo lo
    que sobra ocupa la memoria que el juego reserva al avión en el hangar."""
    cs = listar(ntxr)
    fin = max(c['cab'] + c['tcab'] for c in cs)
    primera = min(c['p'] for c in cs)
    out = bytearray(ntxr[:primera])
    assert primera >= fin
    sitios = {}
    for c in sorted(cs, key=lambda c: c['p']):
        if c['p'] not in sitios:
            out += b'\0' * (-len(out) % 4096)
            sitios[c['p']] = len(out)
            out += ntxr[c['p']:c['p'] + c['datos']]
        struct.pack_into('>I', out, c['cab'] + 0x20, sitios[c['p']] - c['cab'])
    return bytes(out)
