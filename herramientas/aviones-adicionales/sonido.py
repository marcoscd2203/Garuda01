"""Banco de sonidos del avión (hijo 7 del modelo: nub de Namco, versión 2.1, 19 sonidos).

Huecos del banco de cada avión de AC6 (comparando los 15 aviones):
  3, 4, 7, 8, 11, 12  motor: bucle PCM propio de cada avión (comparten datos)
  6, 10, 14           postquemador: bucle XMA (enlazado con 16, 17 y 18 en +0x30)
  resto               comunes a todos los aviones (se dejan)

Cabecera de cada sonido: 0xBC bytes + extensión + relleno a 16. Campos (big-endian):
  +0x00 tipo ('wav'/'xma'), +0x08 índice, +0x0C variante (wav 1, xma 0/4), +0x14 tamaño, +0x18 posición
  (desde el inicio de los datos), +0x1C tamaño de la extensión, +0x20 inicio del bucle, +0x24 largo del bucle
  (bytes), +0x28 en bucle, +0x2C con enlace, +0x30 sonido enlazado.
Extensión wav (0x12): formato 1, canales, frecuencia, bytes/s, alineación, bits, 0. Muestras PCM big-endian.

Los sonidos salen de los OGG exportados de Project Wingman (solo locales) y se decodifican con ffmpeg.
"""
import shutil
import struct
import subprocess
from pathlib import Path

import numpy as np

MOTOR = (3, 4, 7, 8, 11, 12)
POSTQUEMADOR = (6, 10, 14)
BASE = 0xBC
FRECUENCIA = 22050
FFMPEG_CANDIDATOS = (r'C:/Program Files/Softdeluxe/Free Download Manager/ffmpeg.exe',)


def ffmpeg() -> str:
    for c in (shutil.which('ffmpeg'), *FFMPEG_CANDIDATOS):
        if c and Path(c).exists():
            return c
    raise SystemExit('falta ffmpeg para decodificar los sonidos de PW')


def leer(ruta: Path, frecuencia=FRECUENCIA) -> np.ndarray:
    r = subprocess.run([ffmpeg(), '-v', 'error', '-i', str(ruta), '-ac', '1', '-ar', str(frecuencia),
                        '-f', 'f32le', '-'], capture_output=True, check=True)
    return np.frombuffer(r.stdout, '<f4').astype(np.float64)


def bucle(x: np.ndarray, segundos: float, fundido: float, inicio: float = 0.5) -> np.ndarray:
    """Bucle sin costura: el final se funde con lo que sigue al principio (potencia constante)."""
    a, n, f = int(inicio * FRECUENCIA), int(segundos * FRECUENCIA), int(fundido * FRECUENCIA)
    if a + n + f > len(x):
        raise SystemExit(f'sonido demasiado corto para un bucle de {segundos} s')
    y = x[a:a + n].copy()
    t = np.linspace(0, np.pi / 2, f)
    y[:f] = x[a:a + f] * np.sin(t) + x[a + n:a + n + f] * np.cos(t)
    return y


def mezcla(raiz: Path, capas: list, segundos: float, rms: float) -> bytes:
    """capas: [[ruta, volumen], ...] del cue de PW. Devuelve PCM de 16 bits big-endian con el RMS pedido."""
    pistas = [leer(raiz / r) * v for r, v in capas]
    n = min(len(p) for p in pistas)
    x = sum(p[:n] for p in pistas)
    y = bucle(x, segundos, 0.35)
    y *= rms / max(np.sqrt((y ** 2).mean()), 1e-9)
    pico = np.abs(y).max()
    if pico > 32000:
        y *= 32000 / pico
    return np.clip(np.round(y), -32768, 32767).astype('>i2').tobytes()


def _cabeceras(b: bytes):
    n, so, _, ho = struct.unpack_from('>4I', b, 0x0C)
    offs = struct.unpack_from(f'>{n}I', b, ho)
    cab = []
    for o in offs:
        ext = struct.unpack_from('>I', b, o + 0x1C)[0]
        cab.append(bytearray(b[o:o + BASE + ext]))
    return so, cab


def _wav(h: bytearray, pcm: bytes, enlace: bool) -> bytearray:
    """Convierte una cabecera (wav o xma) en un bucle PCM mono de 16 bits."""
    ext = struct.unpack_from('>I', h, 0x1C)[0] if h[:3] == b'wav' else 0x12
    w = bytearray(h[:BASE])
    w[0:4] = b'wav\0'
    struct.pack_into('>I', w, 0x0C, 1)
    struct.pack_into('>I', w, 0x1C, ext)
    struct.pack_into('>3I', w, 0x20, 0, len(pcm), 1)
    if not enlace:
        struct.pack_into('>I', w, 0x2C, 0)
    w += struct.pack('>HHIIHHH', 1, 1, FRECUENCIA, FRECUENCIA * 2, 2, 16, 0)[:ext]
    return w


def banco(orig: bytes, motor: bytes, postquemador: bytes | None) -> bytes:
    """Rehace el nub con el motor (y el postquemador) nuevos; el resto de sonidos sin cambios."""
    so, cab = _cabeceras(orig)
    datos = []  # (bytes) por sonido
    for h in cab:
        sz, of = struct.unpack_from('>2I', h, 0x14)
        datos.append(orig[so + of:so + of + sz])
    for i in MOTOR:
        cab[i] = _wav(cab[i], motor, enlace=bool(struct.unpack_from('>I', cab[i], 0x2C)[0]))
        datos[i] = motor
    if postquemador is not None:
        for i in POSTQUEMADOR:
            cab[i] = _wav(cab[i], postquemador, enlace=True)
            datos[i] = postquemador
    # Datos: cada bloque distinto una vez, alineado a 0x800 (como el original).
    zona, pos = bytearray(), {}
    for i, dd in enumerate(datos):
        if dd not in pos:
            zona += b'\0' * ((-len(zona)) % 0x800)
            pos[dd] = len(zona)
            zona += dd
        struct.pack_into('>2I', cab[i], 0x14, len(dd), pos[dd])
    zona += b'\0' * ((-len(zona)) % 0x800)
    n = len(cab)
    out = bytearray(orig[:0x20])
    out += b'\0' * (4 * n)
    out += b'\0' * ((-len(out)) % 16)
    for i, h in enumerate(cab):
        struct.pack_into('>I', out, 0x20 + 4 * i, len(out))
        out += h + b'\0' * ((-len(h)) % 16)
    so_n = len(out) + ((-len(out)) % 0x800)
    out += b'\0' * (so_n - len(out))
    struct.pack_into('>3I', out, 0x10, so_n, len(zona), 0x20)
    return bytes(out + zona)


def leer_banco(b: bytes):
    """[(tipo, tamaño, posición, frecuencia o None)] para comprobar un banco."""
    so, cab = _cabeceras(b)
    r = []
    for h in cab:
        sz, of = struct.unpack_from('>2I', h, 0x14)
        fr = struct.unpack_from('>I', h, BASE + 4)[0] if h[:3] == b'wav' else None
        r.append((bytes(h[:3]).decode(), sz, of, fr))
    return so, r
