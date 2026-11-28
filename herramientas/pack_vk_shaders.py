"""Pack de shaders y pipelines del renderer Vulkan para incluir en el port (cache-seed).

    python pack_vk_shaders.py SALIDA_DIR VERSION CACHE [CACHE ...]

Cada CACHE es una carpeta cache/vk-shaders (de pruebas o de una instalación). En SALIDA_DIR deja:
  vk-shaders.pak    los SPIR-V de la VERSION del traductor (kTranslatorVersion), comprimidos con XPRESS
                    de Windows (Compression API, sin dependencias); el más nuevo de cada nombre.
  vk-pipelines.bin  la unión de las claves de pipelines (pipelines.bin) de todas las carpetas.

Formato del pack (lo lee ac6_vk_shaders.cpp): "AC6VKSP1", u32 versión, u32 entradas; índice
{u16 largo, nombre, u64 posición, u32 comprimido, u32 original}; luego los datos.
Los shaders salen del juego: el pack es para la instalación local, no para publicarlo.
"""
import ctypes
import os
import struct
import sys
from ctypes import wintypes
from pathlib import Path

MAGIC_PACK = b"AC6VKSP1"
MAGIC_PIPES = struct.pack("<Q", 0x31304B5650364341)  # "AC6PVK01"
PIPE_WORDS = 14

cab = ctypes.WinDLL("cabinet")
COMPRESS_ALGORITHM_XPRESS_HUFF, COMPRESS_RAW = 4, 0x20000000
cab.CreateCompressor.argtypes = [wintypes.DWORD, ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p)]
cab.Compress.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_size_t,
                         ctypes.POINTER(ctypes.c_size_t)]
handle = ctypes.c_void_p()
if not cab.CreateCompressor(COMPRESS_ALGORITHM_XPRESS_HUFF | COMPRESS_RAW, None, ctypes.byref(handle)):
    sys.exit("No se pudo crear el compresor XPRESS")


def compress(data: bytes) -> bytes:
    cap = len(data) + len(data) // 8 + 4096
    out = ctypes.create_string_buffer(cap)
    got = ctypes.c_size_t()
    if not cab.Compress(handle, data, len(data), out, cap, ctypes.byref(got)):
        raise RuntimeError("Compress falló")
    return out.raw[: got.value]


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    out, version, dirs = Path(sys.argv[1]), int(sys.argv[2]), [Path(d) for d in sys.argv[3:]]
    out.mkdir(parents=True, exist_ok=True)
    tag = f"-v{version}"
    newest = {}
    for d in dirs:
        for f in d.glob("*.spv"):
            name = f.name
            if tag + "." not in name and tag + "-" not in name:
                continue
            if name not in newest or f.stat().st_mtime > newest[name].stat().st_mtime:
                newest[name] = f
    names = sorted(newest)
    blobs = []
    raw_total = 0
    for n in names:
        data = newest[n].read_bytes()
        raw_total += len(data)
        blobs.append((n.encode(), compress(data), len(data)))
    index_size = 16 + sum(2 + len(n) + 16 for n, _, _ in blobs)
    with open(out / "vk-shaders.pak.tmp", "wb") as f:
        f.write(MAGIC_PACK + struct.pack("<II", version, len(blobs)))
        pos = index_size
        for n, c, size in blobs:
            f.write(struct.pack("<H", len(n)) + n + struct.pack("<QII", pos, len(c), size))
            pos += len(c)
        for _, c, _ in blobs:
            f.write(c)
    os.replace(out / "vk-shaders.pak.tmp", out / "vk-shaders.pak")
    packed = (out / "vk-shaders.pak").stat().st_size
    print(f"vk-shaders.pak: {len(blobs)} shaders v{version}, {raw_total / 2**20:.1f} MB -> {packed / 2**20:.1f} MB")

    keys, order = set(), []
    for d in dirs:
        p = d / "pipelines.bin"
        if not p.exists():
            continue
        b = p.read_bytes()
        if b[:8] != MAGIC_PIPES:
            print(f"  {p}: otra versión de claves, se ignora")
            continue
        rec = PIPE_WORDS * 8
        n0 = len(keys)
        for i in range(8, len(b) - rec + 1, rec):
            k = b[i : i + rec]
            if k not in keys:
                keys.add(k)
                order.append(k)
        print(f"  {p}: +{len(keys) - n0} claves")
    with open(out / "vk-pipelines.bin", "wb") as f:
        f.write(MAGIC_PIPES + b"".join(order))
    # Con shader en el pack (palabra 0 = VS, 1 = PS).
    have = {int(n[:16], 16) for n in names}
    full = sum(1 for k in order if all(h == 0 or h in have for h in struct.unpack_from("<QQ", k)))
    print(f"vk-pipelines.bin: {len(order)} pipelines, {full} con sus shaders en el pack")


main()
