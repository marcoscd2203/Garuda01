"""Texturas de Xenos (Xbox 360) en Python: diseño en memoria, destileado y DDS del volcado.

Reproduce lo que hace el port (rexglue-sdk, pipeline/texture/util.cpp y la caché de texturas de
D3D12) para obtener, a partir de los bytes del disco, la misma clave de contenido
(XXH3 de la memoria del invitado) y el mismo DDS que escribe --ac6_remaster_dump.
Solo cubre lo que usa la remasterización: texturas 2D, tileadas o lineales, con o sin mips.
"""
from __future__ import annotations

import struct
from dataclasses import dataclass, field

import numpy as np

# Formato de Xenos -> (bytes por bloque, ancho de bloque, alto de bloque, formato DXGI del volcado)
FORMATOS = {
    2: (1, 1, 1, 61),     # k_8 -> R8_UNORM
    6: (4, 1, 1, 28),     # k_8_8_8_8 -> R8G8B8A8_UNORM
    18: (8, 4, 4, 71),    # k_DXT1 -> BC1
    19: (16, 4, 4, 74),   # k_DXT2_3 -> BC2
    20: (16, 4, 4, 77),   # k_DXT4_5 -> BC3
    23: (4, 1, 1, 41),    # k_32_FLOAT? (R32) -> R32_FLOAT
}
TILE = 32


def log2_ceil(v: int) -> int:
    return 0 if v <= 1 else (v - 1).bit_length()


def log2_floor(v: int) -> int:
    return v.bit_length() - 1


def next_pow2(v: int) -> int:
    return 1 if v <= 1 else 1 << (v - 1).bit_length()


def align(v: int, a: int) -> int:
    return (v + a - 1) // a * a


def tiled_offset_2d(x, y, pitch: int, log2_bpb: int):
    """GetTiledOffset2D (vale con enteros o arrays de numpy)."""
    pitch = align(pitch, TILE)
    macro = ((x >> 5) + (y >> 5) * (pitch >> 5)) << (log2_bpb + 7)
    micro = ((x & 7) + ((y & 0xE) << 2)) << log2_bpb
    offset = macro + ((micro & ~0xF) << 1) + (micro & 0xF) + ((y & 1) << 4)
    return (((offset & ~0x1FF) << 3) + ((y & 16) << 7) + ((offset & 0x1C0) << 2)
            + (((((y & 8) >> 2) + (x >> 3)) & 3) << 6) + (offset & 0x3F))


def tiled_upper_bound_2d(right: int, bottom: int, pitch: int, log2_bpb: int) -> int:
    if not right or not bottom:
        return 0
    ub = int(tiled_offset_2d((right - 1) & ~(TILE - 1), (bottom - 1) & ~(TILE - 1), pitch, log2_bpb))
    if log2_bpb == 0:
        return ub + 0xA00
    if log2_bpb == 1:
        return ub + 0xC00
    return ub + (0x400 << log2_bpb)


def packed_mip_level(width: int, height: int) -> int:
    s = log2_ceil(min(width, height))
    return s - 4 if s > 4 else 0


def packed_mip_offset(width: int, height: int, fmt: int, mip: int):
    """GetPackedMipOffset para 2D: (x_bloques, y_bloques) o None si el nivel no va empaquetado."""
    lw, lh = log2_ceil(width), log2_ceil(height)
    ls = min(lw, lh)
    if ls > 4 + mip:
        return None
    base = ls - 4 if ls > 4 else 0
    pm = mip - base
    if pm < 3:
        if lw > lh:
            x, y = 0, 16 >> pm
        else:
            x, y = 16 >> pm, 0
    else:
        if lw > lh:
            x, y = (1 << (lw - base)) >> (pm - 2), 0
        else:
            x, y = 0, (1 << (lh - base)) >> (pm - 2)
    _, bw, bh, _ = FORMATOS[fmt]
    return x // bw, y // bh


@dataclass
class Nivel:
    row_pitch_blocks: int = 0      # pitch alineado a 32 bloques
    extent: int = 0                 # bytes que ocupa (level_data_extent_bytes)
    offset: int = 0                 # desde base_address (base) o mip_address (mips)


@dataclass
class Diseno:
    base: Nivel = field(default_factory=Nivel)
    mips: dict = field(default_factory=dict)  # nivel -> Nivel
    packed_level: int = 1 << 30
    mips_extent: int = 0


def diseno(width: int, height: int, fmt: int, mip_count: int, tiled: bool, packed: bool,
           pitch_texels: int | None = None) -> Diseno:
    """GetGuestTextureLayout para una textura 2D sin arrays (has_base = True)."""
    bpb, bw, bh, _ = FORMATOS[fmt]
    log2_bpb = log2_floor(bpb)
    max_level = min(mip_count - 1, log2_floor(max(width, height)))
    d = Diseno()
    d.packed_level = packed_mip_level(width, height) if packed else 1 << 30
    max_stored = min(max_level, d.packed_level)
    if pitch_texels is None:
        pitch_texels = align(width, TILE * bw)
    if d.packed_level == 0:
        loop_last = 1 if max_level != 0 else 0
    else:
        loop_last = max_stored
    mip_offset = 0
    for loop_level in range(0, loop_last + 1):
        is_base = loop_level == 0
        level = 0 if d.packed_level == 0 else loop_level
        if is_base:
            row_texels = pitch_texels
            rows_texels = height
        else:
            row_texels = max(next_pow2(width) >> level, 1)
            rows_texels = max(next_pow2(height) >> level, 1)
        pitch_blocks = align(align(row_texels, bw) // bw, TILE)
        row_pitch_bytes = pitch_blocks * bpb
        if not tiled and not is_base:
            row_pitch_bytes = align(row_pitch_bytes, 256)
        z_rows = align(align(rows_texels, bh) // bh, TILE)
        slice_stride = align(row_pitch_bytes * z_rows, 4096)
        if level == d.packed_level:
            xe = ye = 0
            last = 0 if is_base else max_level
            for sub in range(d.packed_level, last + 1):
                px, py = packed_mip_offset(width, height, fmt, sub)
                xe = max(xe, px + align(max(width >> sub, 1), bw) // bw)
                ye = max(ye, py + align(max(height >> sub, 1), bh) // bh)
        else:
            xe = align(max(width >> level, 1), bw) // bw
            ye = align(max(height >> level, 1), bh) // bh
        if tiled:
            extent = tiled_upper_bound_2d(xe, ye, pitch_blocks, log2_bpb)
        else:
            extent = row_pitch_bytes * (ye - 1) + bpb * xe
        n = Nivel(pitch_blocks if tiled else row_pitch_bytes // bpb, extent, 0)
        if is_base:
            d.base = n
        else:
            n.offset = mip_offset
            d.mips[level] = n
            d.mips_extent = max(d.mips_extent, mip_offset + extent)
            mip_offset += slice_stride
    return d


def _swap(data: bytes, endian: int) -> bytes:
    a = np.frombuffer(data, dtype=np.uint8)
    if endian == 1:
        n = len(a) & ~1
        return a[:n].reshape(-1, 2)[:, ::-1].tobytes() + a[n:].tobytes()
    if endian == 2:
        n = len(a) & ~3
        return a[:n].reshape(-1, 4)[:, ::-1].tobytes() + a[n:].tobytes()
    if endian == 3:
        n = len(a) & ~3
        return a[:n].reshape(-1, 2, 2)[:, ::-1, :].reshape(-1).tobytes() + a[n:].tobytes()
    return bytes(data)


def destilar(src: bytes, wb: int, hb: int, pitch_blocks: int, bpb: int, tiled: bool,
             x0: int = 0, y0: int = 0) -> bytes:
    """Bloques [x0, x0 + wb) x [y0, y0 + hb) de un nivel guardado en `src`, en orden lineal."""
    a = np.frombuffer(src, dtype=np.uint8)
    ys, xs = np.mgrid[0:hb, 0:wb]
    xs = xs + x0
    ys = ys + y0
    if tiled:
        off = tiled_offset_2d(xs.astype(np.int64), ys.astype(np.int64), pitch_blocks, log2_floor(bpb))
    else:
        off = (ys.astype(np.int64) * pitch_blocks + xs) * bpb
    idx = off.reshape(-1, 1) + np.arange(bpb)
    idx = np.clip(idx, 0, len(a) - 1)
    return a[idx].tobytes()


def niveles_host(base: bytes, mips: bytes, width: int, height: int, fmt: int, mip_count: int,
                 endian: int, tiled: bool, packed: bool, d: Diseno | None = None) -> list[bytes]:
    """Datos de cada nivel como los deja el port en el DDS del volcado (bloques en orden lineal,
    bytes en el orden del PC)."""
    bpb, bw, bh, _ = FORMATOS[fmt]
    d = d or diseno(width, height, fmt, mip_count, tiled, packed)
    out = []
    for level in range(mip_count):
        w, h = max(width >> level, 1), max(height >> level, 1)
        wb, hb = align(w, bw) // bw, align(h, bh) // bh
        x0 = y0 = 0
        if level == 0:
            src, pitch = base, d.base.row_pitch_blocks
            if d.packed_level == 0:
                x0, y0 = packed_mip_offset(width, height, fmt, 0)
        else:
            stored = min(level, d.packed_level)
            n = d.mips[stored]
            src, pitch = mips[n.offset:n.offset + n.extent], n.row_pitch_blocks
            if level >= d.packed_level:
                x0, y0 = packed_mip_offset(width, height, fmt, level)
        out.append(_swap(destilar(src, wb, hb, pitch, bpb, tiled, x0, y0), endian))
    return out


def dds_volcado(width: int, height: int, fmt: int, niveles: list[bytes]) -> bytes:
    """DDS con cabecera DX10, igual que WriteDdsToFile del port."""
    bpb, bw, bh, dxgi = FORMATOS[fmt]
    wb, hb = align(width, bw) // bw, align(height, bh) // bh
    mip_count = len(niveles)
    flags = 0x1 | 0x2 | 0x4 | 0x1000  # caps, height, width, pixelformat
    caps = 0x1000
    if mip_count > 1:
        flags |= 0x20000
        caps |= 0x8 | 0x400000
    if bw > 1:
        flags |= 0x80000
        pitch = wb * hb * bpb
    else:
        flags |= 0x8
        pitch = wb * bpb
    pf = struct.pack("<II4sIIIII", 32, 0x4, b"DX10", 0, 0, 0, 0, 0)
    head = struct.pack("<IIIIIII", 124, flags, height, width, pitch, 0, mip_count)
    head += b"\0" * 44 + pf + struct.pack("<IIIII", caps, 0, 0, 0, 0)
    dx10 = struct.pack("<IIIII", dxgi, 3, 0, 1, 0)
    return b"DDS " + head + dx10 + b"".join(niveles)
