"""Remasterización de las texturas de menús de AC6 (3x, para 4K).

Lee las texturas volcadas por el port con su clave de contenido (remaster/volcado/<clave>.dds,
--ac6_remaster_dump), las agranda con Real-ESRGAN (color y transparencia por separado), las
reduce a exactamente ESCALA veces el original y las vuelve a codificar en el mismo formato.
El port carga remaster/<clave>.dds en lugar de la textura original (ac6_remaster).

    python remasterizar.py                    # todas las del volcado que falten
    python remasterizar.py --forzar           # rehace todas
    python remasterizar.py --solo CLAVE ...   # solo esas
    python remasterizar.py --lista            # resumen del volcado (formatos, tamaños)
    python remasterizar.py --modelos remaster/aviones.txt   # texturas de modelos 3D (con mips)

Por defecto solo se tratan texturas sin mips (la interfaz). Con --modelos LISTA se tratan las
claves de LISTA (texturas de modelos 3D, p. ej. los aviones): a ESCALA_MODELOS veces y con la
misma cantidad de mips (cada nivel sale del nivel base agrandado), sin los mapas de normales.
"""
from __future__ import annotations

import argparse
import json
import os
from concurrent.futures import ProcessPoolExecutor
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

RAIZ = Path(__file__).resolve().parents[2]
VOLCADO = RAIZ / "remaster" / "volcado"
SALIDA = RAIZ / "remaster" / "texturas"
ESRGAN = Path(__file__).resolve().parent / "realesrgan" / "realesrgan-ncnn-vulkan.exe"
ESCALA = 3
ESCALA_MODELOS = 2    # modelos 3D: memoria de vídeo x4 por textura
MIN_LADO = 8          # texturas más pequeñas no merecen la pena
MAX_LADO_SALIDA = 8192

# Formatos DXGI soportados.
BC1, BC2, BC3 = 71, 74, 77
RGBA8, BGRA8, BGRX8 = 28, 87, 88
R8, A8, R8G8 = 61, 65, 49
BLOQUE = {BC1: 8, BC2: 16, BC3: 16}
PIXEL = {RGBA8: 4, BGRA8: 4, BGRX8: 4, R8: 1, A8: 1, R8G8: 2}
NOMBRE = {BC1: "BC1", BC2: "BC2", BC3: "BC3", RGBA8: "RGBA8", BGRA8: "BGRA8", BGRX8: "BGRX8",
          R8: "R8", A8: "A8", R8G8: "R8G8"}

# ---------------------------------------------------------------- DDS


def leer_dds(path: Path):
    b = path.read_bytes()
    if b[:4] != b"DDS ":
        raise ValueError("no es DDS")
    h, w = struct.unpack_from("<II", b, 12)
    mips = max(1, struct.unpack_from("<I", b, 28)[0])
    fourcc = b[84:88]
    off = 128
    if fourcc == b"DX10":
        fmt = struct.unpack_from("<I", b, 128)[0]
        off = 148
    else:
        fmt = {b"DXT1": BC1, b"DXT3": BC2, b"DXT5": BC3}.get(fourcc)
        if fmt is None:
            raise ValueError("formato DDS antiguo no soportado: %r" % fourcc)
    return fmt, w, h, mips, b[off:]


def tam_nivel(fmt, w, h):
    if fmt in BLOQUE:
        return max(1, (w + 3) // 4) * max(1, (h + 3) // 4) * BLOQUE[fmt]
    return w * h * PIXEL[fmt]


def escribir_dds(path: Path, fmt, w, h, niveles: list[bytes]):
    flags = 0x1007 | 0x80000 | (0x20000 if len(niveles) > 1 else 0)
    caps = 0x1000 | ((0x400008) if len(niveles) > 1 else 0)
    hdr = struct.pack("<4sIIIIIII44s", b"DDS ", 124, flags, h, w, len(niveles[0]), 0,
                      len(niveles), b"\0" * 44)
    pf = struct.pack("<II4s5I", 32, 4, b"DX10", 0, 0, 0, 0, 0)
    tail = struct.pack("<5I", caps, 0, 0, 0, 0)
    dx10 = struct.pack("<5I", fmt, 3, 0, 1, 0)
    path.write_bytes(hdr + pf + tail + dx10 + b"".join(niveles))

# ---------------------------------------------------------------- BCn (vectorizado)


def _565(c):
    c = c.astype(np.uint32)
    r = ((c >> 11) & 31) * 255 // 31
    g = ((c >> 5) & 63) * 255 // 63
    b = (c & 31) * 255 // 31
    return np.stack([r, g, b], -1).astype(np.float32)


def _bloques_a_imagen(px, w, h):
    """px: (by, bx, 16, C) -> (h, w, C)."""
    by, bx = px.shape[:2]
    img = px.reshape(by, bx, 4, 4, -1).transpose(0, 2, 1, 3, 4).reshape(by * 4, bx * 4, -1)
    return img[:h, :w]


def _imagen_a_bloques(img):
    h, w, c = img.shape
    H, W = (h + 3) // 4 * 4, (w + 3) // 4 * 4
    if (H, W) != (h, w):
        img = np.pad(img, ((0, H - h), (0, W - w), (0, 0)), mode="edge")
    return img.reshape(H // 4, 4, W // 4, 4, c).transpose(0, 2, 1, 3, 4).reshape(H // 4, W // 4, 16, c)


def _decod_color(blk, modo_bc1):
    c0 = blk[..., 0].astype(np.uint32) | (blk[..., 1].astype(np.uint32) << 8)
    c1 = blk[..., 2].astype(np.uint32) | (blk[..., 3].astype(np.uint32) << 8)
    idx = (blk[..., 4].astype(np.uint32) | (blk[..., 5].astype(np.uint32) << 8) |
           (blk[..., 6].astype(np.uint32) << 16) | (blk[..., 7].astype(np.uint32) << 24))
    e0, e1 = _565(c0), _565(c1)
    cuatro = (c0 > c1) | (not modo_bc1)
    p2 = np.where(cuatro[..., None], (2 * e0 + e1) / 3, (e0 + e1) / 2)
    p3 = np.where(cuatro[..., None], (e0 + 2 * e1) / 3, 0)
    pal = np.stack([e0, e1, p2, p3], -2)                      # (..., 4, 3)
    a3 = np.where(cuatro, 255, 0)
    pal_a = np.stack([np.full_like(a3, 255)] * 3 + [a3], -1)  # (..., 4)
    sel = (idx[..., None] >> (2 * np.arange(16, dtype=np.uint32))) & 3   # (..., 16)
    rgb = np.take_along_axis(pal, sel[..., None].astype(np.int64).repeat(3, -1), -2)
    a = np.take_along_axis(pal_a, sel.astype(np.int64), -1)
    return rgb, a


def _decod_alfa_bc3(blk):
    a0 = blk[..., 0].astype(np.float32)
    a1 = blk[..., 1].astype(np.float32)
    bits = np.zeros(blk.shape[:-1], np.uint64)
    for i in range(6):
        bits |= blk[..., 2 + i].astype(np.uint64) << np.uint64(8 * i)
    ocho = a0 > a1
    pal = [a0, a1]
    for i in range(1, 7):
        pal.append(np.where(ocho, ((7 - i) * a0 + i * a1) / 7, 0))
    for i in range(1, 5):
        pal[1 + i] = np.where(ocho, pal[1 + i], ((5 - i) * a0 + i * a1) / 5)
    pal[6] = np.where(ocho, pal[6], 0)
    pal[7] = np.where(ocho, pal[7], 255)
    pal = np.stack(pal, -1)
    sel = (bits[..., None] >> (np.uint64(3) * np.arange(16, dtype=np.uint64))) & np.uint64(7)
    return np.take_along_axis(pal, sel.astype(np.int64), -1)


def decodificar(fmt, w, h, data) -> np.ndarray:
    """Devuelve una imagen RGBA float32 (h, w, 4) en 0..255."""
    if fmt in BLOQUE:
        bx, by = max(1, (w + 3) // 4), max(1, (h + 3) // 4)
        blk = np.frombuffer(data[:bx * by * BLOQUE[fmt]], np.uint8).reshape(by, bx, BLOQUE[fmt])
        if fmt == BC1:
            rgb, a = _decod_color(blk, True)
        else:
            rgb, _ = _decod_color(blk[..., 8:], False)
            if fmt == BC3:
                a = _decod_alfa_bc3(blk[..., :8])
            else:
                nib = np.unpackbits(blk[..., :8], axis=-1, bitorder="little").reshape(by, bx, 16, 4)
                a = (nib * np.array([1, 2, 4, 8])).sum(-1) * 17
        px = np.concatenate([rgb, a[..., None].astype(np.float32)], -1)
        return _bloques_a_imagen(px, w, h).astype(np.float32)
    n = PIXEL[fmt]
    p = np.frombuffer(data[:w * h * n], np.uint8).reshape(h, w, n).astype(np.float32)
    if fmt == RGBA8:
        return p
    if fmt in (BGRA8, BGRX8):
        out = p[..., [2, 1, 0, 3]]
        if fmt == BGRX8:
            out[..., 3] = 255
        return out
    if fmt == R8:
        return np.concatenate([p, p, p, np.full_like(p, 255)], -1)
    if fmt == A8:
        return np.concatenate([np.full((h, w, 3), 255, np.float32), p], -1)
    if fmt == R8G8:
        return np.concatenate([p, np.zeros((h, w, 1), np.float32), np.full((h, w, 1), 255, np.float32)], -1)
    raise ValueError(fmt)


def _cuant565(c):
    r = np.clip(np.rint(c[..., 0] * 31 / 255), 0, 31).astype(np.uint32)
    g = np.clip(np.rint(c[..., 1] * 63 / 255), 0, 63).astype(np.uint32)
    b = np.clip(np.rint(c[..., 2] * 31 / 255), 0, 31).astype(np.uint32)
    return (r << 11) | (g << 5) | b


def _cod_color(rgb, transp=None):
    """rgb: (N, 16, 3) float; transp: (N, 16) bool (modo BC1 de 3 colores) o None."""
    N = rgb.shape[0]
    peso = np.ones(rgb.shape[:2], np.float32) if transp is None else (~transp).astype(np.float32)
    n = np.maximum(peso.sum(1, keepdims=True), 1)
    media = (rgb * peso[..., None]).sum(1) / n
    d = (rgb - media[:, None]) * peso[..., None]
    cov = np.einsum("nki,nkj->nij", d, d)
    eje = np.ones((N, 3), np.float32)
    for _ in range(8):
        eje = np.einsum("nij,nj->ni", cov, eje)
        eje /= np.maximum(np.linalg.norm(eje, axis=1, keepdims=True), 1e-6)
    t = np.einsum("nki,ni->nk", rgb - media[:, None], eje)
    t_min = np.where(peso > 0, t, np.inf).min(1)
    t_max = np.where(peso > 0, t, -np.inf).max(1)
    t_min = np.where(np.isfinite(t_min), t_min, 0)
    t_max = np.where(np.isfinite(t_max), t_max, 0)
    e0 = np.clip(media + eje * t_max[:, None], 0, 255)
    e1 = np.clip(media + eje * t_min[:, None], 0, 255)
    c0, c1 = _cuant565(e0), _cuant565(e1)
    if transp is None:
        # Modo de 4 colores: c0 > c1.
        cambia = c0 < c1
        c0, c1 = np.where(cambia, c1, c0), np.where(cambia, c0, c1)
        igual = c0 == c1
        c0 = np.where(igual & (c0 < 0xFFFF), c0 + 1, c0)
        c1 = np.where(igual & (c0 == c1), np.maximum(c1, 1) - 1, c1)
        q0, q1 = _565(c0), _565(c1)
        pal = np.stack([q0, q1, (2 * q0 + q1) / 3, (q0 + 2 * q1) / 3], 1)
        dist = ((rgb[:, :, None, :] - pal[:, None, :, :]) ** 2).sum(-1)
        sel = dist.argmin(-1).astype(np.uint32)
    else:
        # Modo de 3 colores + transparente: c0 <= c1.
        cambia = c0 > c1
        c0, c1 = np.where(cambia, c1, c0), np.where(cambia, c0, c1)
        q0, q1 = _565(c0), _565(c1)
        pal = np.stack([q0, q1, (q0 + q1) / 2], 1)
        dist = ((rgb[:, :, None, :] - pal[:, None, :, :]) ** 2).sum(-1)
        sel = dist.argmin(-1).astype(np.uint32)
        sel = np.where(transp, 3, sel).astype(np.uint32)
    idx = (sel << (2 * np.arange(16, dtype=np.uint32))).sum(1).astype(np.uint32)
    out = np.zeros((N, 8), np.uint8)
    out[:, 0], out[:, 1] = c0 & 255, c0 >> 8
    out[:, 2], out[:, 3] = c1 & 255, c1 >> 8
    for i in range(4):
        out[:, 4 + i] = (idx >> (8 * i)) & 255
    return out


def _cod_alfa_bc3(a):
    N = a.shape[0]
    a0 = np.rint(a.max(1)).astype(np.int32)
    a1 = np.rint(a.min(1)).astype(np.int32)
    a1 = np.where(a0 == a1, np.maximum(a0 - 1, 0), a1)
    a0 = np.where(a0 == a1, a1 + 1, a0)
    pal = np.stack([a0, a1] + [((7 - i) * a0 + i * a1) / 7 for i in range(1, 7)], 1).astype(np.float32)
    sel = np.abs(a[:, :, None] - pal[:, None, :]).argmin(-1).astype(np.uint64)
    bits = (sel << (np.uint64(3) * np.arange(16, dtype=np.uint64))).sum(1)
    out = np.zeros((N, 8), np.uint8)
    out[:, 0], out[:, 1] = a0, a1
    for i in range(6):
        out[:, 2 + i] = ((bits >> np.uint64(8 * i)) & np.uint64(255)).astype(np.uint8)
    return out


def codificar(fmt, img: np.ndarray) -> bytes:
    h, w = img.shape[:2]
    img = np.clip(img, 0, 255)
    if fmt in BLOQUE:
        blk = _imagen_a_bloques(img)
        by, bx = blk.shape[:2]
        flat = blk.reshape(-1, 16, 4)
        if fmt == BC1:
            transp = flat[..., 3] < 128
            con = transp.any(1)
            out = np.zeros((flat.shape[0], 8), np.uint8)
            if (~con).any():
                out[~con] = _cod_color(flat[~con, :, :3])
            if con.any():
                out[con] = _cod_color(flat[con, :, :3], transp[con])
        else:
            col = _cod_color(flat[..., :3])
            if fmt == BC3:
                al = _cod_alfa_bc3(flat[..., 3])
            else:
                q = np.clip(np.rint(flat[..., 3] / 17), 0, 15).astype(np.uint8)
                al = (q[:, 0::2] | (q[:, 1::2] << 4)).astype(np.uint8)
            out = np.concatenate([al, col], 1)
        return out.reshape(by, bx, -1).tobytes()
    p = np.rint(img).astype(np.uint8)
    if fmt == RGBA8:
        return p.tobytes()
    if fmt in (BGRA8, BGRX8):
        return p[..., [2, 1, 0, 3]].tobytes()
    if fmt == R8:
        return p[..., 0].tobytes()
    if fmt == A8:
        return p[..., 3].tobytes()
    if fmt == R8G8:
        return p[..., :2].tobytes()
    raise ValueError(fmt)

# ---------------------------------------------------------------- agrandado


def rellenar_transparente(img):
    """Da a los píxeles transparentes el color de sus vecinos opacos (evita halos oscuros)."""
    rgb = img[..., :3].copy()
    opaco = img[..., 3] > 8
    if opaco.all() or not opaco.any():
        return rgb
    acum = np.where(opaco[..., None], rgb, 0)
    peso = opaco.astype(np.float32)
    hecho = opaco.copy()
    for _ in range(16):
        s = np.zeros_like(acum)
        n = np.zeros_like(peso)
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            s += np.roll(acum, (dy, dx), (0, 1))
            n += np.roll(peso, (dy, dx), (0, 1))
        nuevo = (~hecho) & (n > 0)
        if not nuevo.any():
            break
        acum[nuevo] = s[nuevo] / n[nuevo][:, None]
        peso[nuevo] = 1
        hecho |= nuevo
    rgb[~opaco] = acum[~opaco]
    return rgb


def esrgan(entradas: dict[str, np.ndarray], modelo: str) -> dict[str, np.ndarray]:
    """Agranda 4x con Real-ESRGAN un lote de imágenes RGB uint8."""
    if not entradas:
        return {}
    with tempfile.TemporaryDirectory() as tmp:
        ent, sal = Path(tmp, "in"), Path(tmp, "out")
        ent.mkdir()
        sal.mkdir()
        for k, im in entradas.items():
            Image.fromarray(im).save(ent / f"{k}.png", compress_level=1)
        hilos = max(2, min(8, (os.cpu_count() or 4) // 2))
        r = subprocess.run([str(ESRGAN), "-i", str(ent), "-o", str(sal), "-n", modelo, "-s", "4",
                            "-f", "png", "-j", f"{hilos}:2:{hilos}"], capture_output=True, text=True)
        out = {}
        for k in entradas:
            p = sal / f"{k}.png"
            if not p.exists():
                raise RuntimeError(f"Real-ESRGAN no generó {k}: {r.stderr[-500:]}")
            out[k] = np.asarray(Image.open(p).convert("RGB"))
        return out


def reducir(im: np.ndarray, w, h) -> np.ndarray:
    """De 4x a ESCALA x con Lanczos (por canal, en float)."""
    canales = []
    for c in range(im.shape[2]):
        ch = Image.fromarray(im[..., c].astype(np.float32), mode="F")
        canales.append(np.asarray(ch.resize((w, h), Image.LANCZOS)))
    return np.stack(canales, -1)


MEZCLA_FOTO = 0.65
UMBRAL_BASURA = 10.0


def es_basura(img):
    """Texturas creadas sobre memoria aún sin cargar (streaming): ruido de color píxel a píxel.
    Se mide el residuo de croma frente a una mediana 3x3; las imágenes reales quedan bajo ~8."""
    from PIL import ImageFilter
    op = img[..., 3] > 32
    if not op.any():
        return False
    rgb = np.clip(img[..., :3], 0, 255).astype(np.uint8)
    med = np.asarray(Image.fromarray(rgb).filter(ImageFilter.MedianFilter(3)), np.float32)
    d = np.abs(rgb.astype(np.float32) - med)
    return float((d.max(-1) - d.min(-1))[op].mean()) > UMBRAL_BASURA


def es_foto(img):
    """Imágenes con mucho color y degradado (fotos, mapas) usan el modelo general;
    la interfaz plana (texto, iconos, marcos) el de dibujos, que deja bordes más limpios."""
    rgb = img[..., :3][img[..., 3] > 32]
    if len(rgb) < 64:
        return False
    sat = rgb.max(1) - rgb.min(1)
    # densidad de detalle: proporción de píxeles opacos con gradiente notable
    g = img[..., :3].astype(np.float32).mean(-1)
    op = (img[..., 3] > 32)[:-1, :-1]
    gx = np.abs(np.diff(g, axis=1))[:-1, :]
    gy = np.abs(np.diff(g, axis=0))[:, :-1]
    detalle = float((((gx > 6) | (gy > 6)) & op).sum()) / max(1, int(op.sum()))
    if detalle > 0.6:  # textura fina en toda la imagen (relieve, fotos en gris)
        return True
    # degradados suaves (cielos, nubes): el modelo de dibujos los aplana en manchas
    m = np.maximum(gx, gy)[op]
    if len(m) and float(((m >= 0.5) & (m <= 6)).sum()) / len(m) > 0.25:
        return True
    return detalle > 0.25 and float(np.std(rgb)) > 40 and float(np.mean(sat)) > 25


def es_mapa_normales(img):
    """Mapas de normales (azulados, centrados en 128/128/255): no son imagen y no se agrandan."""
    rgb = img[..., :3].reshape(-1, 3)
    m = rgb.mean(0)
    return abs(m[0] - 128) < 20 and abs(m[1] - 128) < 20 and m[2] > 200


def procesar_lote(lote: list[tuple[str, int, int, int, np.ndarray]], escala=ESCALA):
    """lote: (clave, fmt, w, h, img). Devuelve {clave: img a escala x}."""
    grandes, fotos = ampliar_lote(lote)
    return {k: terminar(img, w, h, grandes.get(("c", k)), grandes.get(("a", k)), k in fotos, escala)
            for k, fmt, w, h, img in lote}


def ampliar_lote(lote):
    """Parte de GPU: Real-ESRGAN 4x del color y del alfa. Devuelve ({("c"|"a", clave): img 4x}, fotos)."""
    color = {"realesrgan-x4plus": {}, "realesrgan-x4plus-anime": {}}
    alfa = {}
    for k, fmt, w, h, img in lote:
        modelo = "realesrgan-x4plus" if es_foto(img) else "realesrgan-x4plus-anime"
        rgb = rellenar_transparente(img)
        if np.ptp(rgb) > 0:
            color[modelo][k] = np.clip(np.rint(rgb), 0, 255).astype(np.uint8)
        a = img[..., 3]
        if np.ptp(a) > 0:
            alfa[k] = np.repeat(np.clip(np.rint(a), 0, 255).astype(np.uint8)[..., None], 3, -1)
    grandes = {}
    for modelo, ims in color.items():
        grandes.update({("c", k): v for k, v in esrgan(ims, modelo).items()})
    grandes.update({("a", k): v for k, v in esrgan(alfa, "realesrgan-x4plus-anime").items()})
    return grandes, set(color["realesrgan-x4plus"])


def terminar(img, w, h, gc, ga, foto, escala):
    """Parte de CPU: de 4x a la escala final, mezcla de las fotos y alfa."""
    W, H = w * escala, h * escala
    if gc is not None:
        rgb = reducir(gc.astype(np.float32), W, H)
        if foto:
            # El modelo general sobreafila las fotos (mapas satelitales): se mezcla con
            # un Lanczos del original para conservar tonos y textura fina.
            base = reducir(rellenar_transparente(img)[..., :3].astype(np.float32), W, H)
            rgb = MEZCLA_FOTO * rgb + (1 - MEZCLA_FOTO) * base
    else:
        rgb = np.broadcast_to(img[0, 0, :3], (H, W, 3)).astype(np.float32)
    if ga is not None:
        a = reducir(ga.astype(np.float32).mean(-1, keepdims=True), W, H)
    else:
        a = np.full((H, W, 1), img[0, 0, 3], np.float32)
    return np.concatenate([rgb, a], -1)


def memoria_libre_gb() -> float:
    """Memoria física disponible (Windows); 4 GB si no se puede saber."""
    try:
        import ctypes

        class Estado(ctypes.Structure):
            _fields_ = [("dwLength", ctypes.c_ulong), ("dwMemoryLoad", ctypes.c_ulong),
                        ("ullTotalPhys", ctypes.c_ulonglong), ("ullAvailPhys", ctypes.c_ulonglong),
                        ("ullTotalPageFile", ctypes.c_ulonglong), ("ullAvailPageFile", ctypes.c_ulonglong),
                        ("ullTotalVirtual", ctypes.c_ulonglong), ("ullAvailVirtual", ctypes.c_ulonglong),
                        ("ullAvailExtendedVirtual", ctypes.c_ulonglong)]
        e = Estado()
        e.dwLength = ctypes.sizeof(Estado)
        if ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(e)):
            return e.ullAvailPhys / 2**30
    except Exception:
        pass
    return 4.0


def terminar_y_escribir(clave, fmt, w, h, img, gc, ga, foto):
    """En un proceso aparte: termina la textura, la codifica y la escribe."""
    escribir_dds(SALIDA / f"{clave}.dds", fmt, w * ESCALA, h * ESCALA,
                 [codificar(fmt, terminar(img, w, h, gc, ga, foto, ESCALA))])
    return clave


def candidatas(forzar, solo):
    for js in sorted(VOLCADO.glob("c*.json")):
        clave = js.stem
        if solo and clave not in solo:
            continue
        dds = js.with_suffix(".dds")
        if not dds.exists():
            continue
        if not forzar and (SALIDA / f"{clave}.dds").exists():
            continue
        yield clave, dds


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--forzar", action="store_true")
    ap.add_argument("--solo", nargs="*")
    ap.add_argument("--solo-lista", help="archivo con las claves (como --solo)")
    ap.add_argument("--lista", action="store_true")
    ap.add_argument("--lote", type=int, default=64)
    ap.add_argument("--modelos", help="archivo con las claves de texturas de modelos 3D")
    a = ap.parse_args()
    if a.modelos:
        return modelos(Path(a.modelos), a.forzar, a.lote)
    if a.solo_lista:
        a.solo = Path(a.solo_lista).read_text().split()
    SALIDA.mkdir(parents=True, exist_ok=True)
    if a.lista:
        resumen = {}
        for js in sorted(VOLCADO.glob("c*.json")):
            fmt, w, h, mips, _ = leer_dds(js.with_suffix(".dds"))
            clave = (NOMBRE.get(fmt, str(fmt)), mips > 1)
            resumen.setdefault(clave, []).append((w, h))
        for (f, conmips), tams in sorted(resumen.items()):
            print(f"{f:6} {'con mips' if conmips else 'sin mips'}: {len(tams)} texturas, "
                  f"{sum(w * h for w, h in tams) / 1e6:.1f} Mpx")
        return
    pend, saltadas = [], {}
    lista_vuelo = RAIZ / "remaster" / "en-vuelo.txt"
    en_vuelo = set(lista_vuelo.read_text().split()) if lista_vuelo.exists() else set()
    for clave, dds in candidatas(a.forzar, set(a.solo or ())):
        fmt, w, h, mips, data = leer_dds(dds)
        motivo = None
        if clave in en_vuelo:
            # Texturas del mundo 3D, HUD, etc.: la remasterización es solo de menús.
            motivo = "usada en vuelo"
        elif fmt not in NOMBRE:
            motivo = f"formato {fmt}"
        elif mips > 1:
            motivo = "con mips (modelo 3D)"
        elif fmt == R8:
            # Planos de luminancia/croma de los vídeos: cambian a cada cuadro.
            motivo = "plano de vídeo (R8)"
        elif min(w, h) < MIN_LADO:
            motivo = "muy pequeña"
        elif max(w, h) * ESCALA > MAX_LADO_SALIDA:
            motivo = "muy grande"
        if not motivo:
            img = decodificar(fmt, w, h, data)
            if es_mapa_normales(img):
                motivo = "mapa de normales"
            elif es_basura(img):
                motivo = "memoria sin cargar"
        if motivo:
            saltadas[motivo] = saltadas.get(motivo, 0) + 1
            continue
        pend.append((clave, fmt, w, h, mips, data))
    print(f"{len(pend)} texturas por remasterizar; saltadas: {saltadas}")
    hechas = 0
    # Lo de CPU (reducir, mezclar, codificar en BC y escribir) va en otros procesos mientras la GPU amplía el
    # lote siguiente: antes iban en serie y la GPU esperaba ~40 % del tiempo.
    # Una textura grande pide hasta ~1,5 GB al codificarse en BC (float32 por bloque): sin pasar de la memoria libre
    # (02/12/2026: con 8 procesos y poca RAM libre, MemoryError).
    procesos = max(1, min(6, (os.cpu_count() or 2) - 1, int(memoria_libre_gb() / 1.5)))
    print(f"{procesos} procesos para terminar las texturas", flush=True)
    with ProcessPoolExecutor(procesos) as pool:
        pendientes = []
        for i in range(0, len(pend), a.lote):
            trozo = pend[i:i + a.lote]
            lote = [(k, fmt, w, h, decodificar(fmt, w, h, data)) for k, fmt, w, h, _, data in trozo]
            grandes, fotos = ampliar_lote(lote)
            for k, fmt, w, h, img in lote:
                # Sin acumular más de dos por proceso (cada una lleva sus imágenes 4x en memoria).
                while len(pendientes) >= procesos * 2:
                    pendientes.pop(0).result()
                    hechas += 1
                pendientes.append(pool.submit(terminar_y_escribir, k, fmt, w, h, img, grandes.get(("c", k)),
                                              grandes.get(("a", k)), k in fotos))
            del grandes
            listas = [f for f in pendientes if f.done()]
            for f in listas:
                f.result()
                pendientes.remove(f)
                hechas += 1
            print(f"  {hechas}/{len(pend)}", flush=True)
        for f in pendientes:
            f.result()
            hechas += 1
            if hechas % 16 == 0 or hechas == len(pend):
                print(f"  {hechas}/{len(pend)}", flush=True)
    print(f"listo: {hechas} texturas en {SALIDA}")


def niveles_mip(img: np.ndarray, mips: int) -> list[np.ndarray]:
    """Cadena de mips desde el nivel base ya agrandado (Lanczos en float)."""
    h, w = img.shape[:2]
    out = [img]
    for i in range(1, mips):
        out.append(reducir(img, max(1, w >> i), max(1, h >> i)))
    return out


def modelos(lista: Path, forzar: bool, tam_lote: int):
    claves = [l.strip() for l in lista.read_text().split() if l.strip()]
    pend, saltadas = [], {}
    for clave in claves:
        dds = VOLCADO / f"{clave}.dds"
        if not dds.exists():
            saltadas["sin volcado"] = saltadas.get("sin volcado", 0) + 1
            continue
        if not forzar and (SALIDA / f"{clave}.dds").exists():
            continue
        fmt, w, h, mips, data = leer_dds(dds)
        motivo = None
        if fmt not in NOMBRE or fmt == R8:
            motivo = f"formato {NOMBRE.get(fmt, fmt)}"
        elif min(w, h) < MIN_LADO:
            motivo = "muy pequeña"
        elif max(w, h) * ESCALA_MODELOS > MAX_LADO_SALIDA:
            motivo = "muy grande"
        else:
            img = decodificar(fmt, w, h, data[:tam_nivel(fmt, w, h)])
            if es_mapa_normales(img):
                motivo = "mapa de normales"
            elif es_basura(img):
                motivo = "memoria sin cargar"
        if motivo:
            saltadas[motivo] = saltadas.get(motivo, 0) + 1
            continue
        pend.append((clave, fmt, w, h, mips, img))
    print(f"{len(pend)} texturas de modelos por remasterizar a {ESCALA_MODELOS}x; saltadas: {saltadas}")
    hechas = 0
    for i in range(0, len(pend), tam_lote):
        trozo = pend[i:i + tam_lote]
        res = procesar_lote([(k, fmt, w, h, img) for k, fmt, w, h, _, img in trozo], ESCALA_MODELOS)
        for k, fmt, w, h, mips, _ in trozo:
            niveles = [codificar(fmt, n) for n in niveles_mip(res[k], mips)]
            escribir_dds(SALIDA / f"{k}.dds", fmt, w * ESCALA_MODELOS, h * ESCALA_MODELOS, niveles)
            hechas += 1
        print(f"  {hechas}/{len(pend)}", flush=True)
    print(f"listo: {hechas} texturas de modelos en {SALIDA}")


if __name__ == "__main__":
    main()
