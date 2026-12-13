"""Texturas propias de las piezas que Project Wingman no trae (tren, pozos, piloto, interior de compuertas,
cristal): se pintan aquí, sin recursos de nadie, y van al NTXR del modelo con identificadores nuevos."""
import struct

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

TAM = 1024
# Zonas (x, y, ancho, alto) en píxeles de TAM.
PIX = dict(cara=(0, 0, 320, 320), banda=(328, 0, 320, 64), pintura=(328, 72, 152, 152), cromo=(488, 72, 64, 152),
           metal=(560, 72, 88, 152), pozo=(656, 0, 368, 368), manguera=(328, 232, 64, 88), casco=(400, 232, 64, 64),
           visor=(472, 232, 64, 64), traje=(544, 232, 104, 104), arnes=(0, 328, 128, 128), goma=(136, 328, 64, 64),
           faro=(208, 328, 96, 96), alabes=(0, 464, 400, 400), tobera=(408, 464, 256, 256), aviso=(312, 344, 80, 80),
           guante=(400, 304, 64, 32), puerta=(672, 376, 352, 352))


def zona(n, margen=3):
    x, y, w, h = PIX[n]
    return ((x + margen) / TAM, (y + margen) / TAM, (w - 2 * margen) / TAM, (h - 2 * margen) / TAM)


class _Lienzo:
    """Difusa, brillo y relieve a la vez."""

    def __init__(self):
        self.dif = Image.new('RGB', (TAM, TAM), (70, 74, 78))
        self.bri = Image.new('L', (TAM, TAM), 40)
        self.rel = Image.new('L', (TAM, TAM), 128)
        self.d, self.b, self.r = (ImageDraw.Draw(i) for i in (self.dif, self.bri, self.rel))
        self.az = np.random.default_rng(8)

    def fondo(self, n, color, brillo, ruido=5, relieve=0):
        x, y, w, h = PIX[n]
        r = self.az.normal(0, 1, (h, w))
        g = np.array(Image.fromarray(((r * 20) + 128).clip(0, 255).astype(np.uint8)).filter(
            ImageFilter.GaussianBlur(6))).astype(float) - 128
        f = r * ruido * 0.5 + g * ruido * 0.6
        self.dif.paste(Image.fromarray((np.array(color, float) + f[..., None]).clip(0, 255).astype(np.uint8)), (x, y))
        self.bri.paste(Image.fromarray((brillo + f).clip(0, 255).astype(np.uint8)), (x, y))
        if relieve:
            self.rel.paste(Image.fromarray((128 + r * relieve).clip(0, 255).astype(np.uint8)), (x, y))

    def linea(self, p, color, brillo, ancho=2, relieve=None):
        self.d.line(p, fill=color, width=ancho)
        self.b.line(p, fill=brillo, width=ancho)
        if relieve is not None:
            self.r.line(p, fill=relieve, width=ancho)

    def elipse(self, c, r, color, brillo, relieve=None):
        k = (c[0] - r, c[1] - r, c[0] + r, c[1] + r)
        self.d.ellipse(k, fill=color)
        self.b.ellipse(k, fill=brillo)
        if relieve is not None:
            self.r.ellipse(k, fill=relieve)

    def rect(self, k, color, brillo, relieve=None):
        self.d.rectangle(k, fill=color)
        self.b.rectangle(k, fill=brillo)
        if relieve is not None:
            self.r.rectangle(k, fill=relieve)


def pintar():
    """(difusa, brillo, normales, oclusión) de las piezas mecánicas, TAM x TAM (RGBA)."""
    L = _Lienzo()
    # Cara de la rueda: flanco, aro de la llanta, disco con taladros, buje y tornillos.
    L.fondo('cara', (26, 26, 27), 16, 3)
    x, y, w, h = PIX['cara']
    c, R = (x + w / 2, y + h / 2), w / 2
    for f, g in ((0.93, 34), (0.80, 20), (0.66, 32), (0.55, 18)):
        k = (c[0] - R * f, c[1] - R * f, c[0] + R * f, c[1] + R * f)
        L.d.ellipse(k, outline=(g, g, g + 1), width=2)
        L.r.ellipse(k, outline=165, width=3)
    L.elipse(c, R * 0.535, (14, 14, 15), 10, 60)
    L.elipse(c, R * 0.515, (186, 190, 192), 120, 170)
    L.elipse(c, R * 0.46, (140, 144, 147), 95, 110)
    for a in np.arange(9) * 2 * np.pi / 9:
        q = (c[0] + np.cos(a) * R * 0.345, c[1] + np.sin(a) * R * 0.345)
        L.elipse(q, R * 0.066, (30, 31, 33), 15, 50)
    for a in (np.arange(9) + 0.5) * 2 * np.pi / 9:
        q = (c[0] + np.cos(a) * R * 0.42, c[1] + np.sin(a) * R * 0.42)
        L.elipse(q, R * 0.016, (90, 92, 94), 140, 190)
    L.elipse(c, R * 0.22, (172, 176, 178), 120, 180)
    L.elipse(c, R * 0.15, (96, 99, 102), 90, 120)
    L.elipse(c, R * 0.09, (188, 190, 190), 150, 200)
    # Banda de rodadura: surcos longitudinales (v a lo ancho de la rueda).
    L.fondo('banda', (30, 30, 31), 14, 4, 8)
    x, y, w, h = PIX['banda']
    for f in (0.30, 0.43, 0.57, 0.70):
        L.rect((x, y + h * f - 2, x + w, y + h * f + 1), (9, 9, 9), 4, 40)
    # Pintura blanca del tren, con roces y abrazaderas.
    L.fondo('pintura', (196, 199, 198), 70, 5)
    x, y, w, h = PIX['pintura']
    for k in range(40):
        a, b = L.az.integers(0, w - 8), L.az.integers(0, h - 4)
        s = int(L.az.integers(120, 180))
        L.rect((x + a, y + b, x + a + int(L.az.integers(1, 7)), y + b + 1), (s, s, s - 4), 50)
    for f in (0.10, 0.62, 0.90):
        L.rect((x, y + h * f, x + w, y + h * f + 6), (120, 124, 126), 100, 185)
        L.rect((x, y + h * f + 7, x + w, y + h * f + 8), (60, 62, 64), 30, 80)
    L.fondo('cromo', (205, 210, 214), 235, 2)
    L.fondo('metal', (98, 102, 106), 110, 6)
    L.fondo('manguera', (22, 23, 24), 30, 3)
    x, y, w, h = PIX['manguera']
    for k in range(0, h, 5):
        L.rect((x, y + k, x + w, y + k + 1), (44, 46, 48), 50, 170)
    L.fondo('goma', (24, 24, 25), 12, 3)
    # Pozo del tren: chapa blanca sucia con cuadernas, larguerillos, tuberías y remaches.
    for n, base in (('pozo', (150, 153, 150)), ('puerta', (186, 189, 186))):
        L.fondo(n, base, 40, 7)
        x, y, w, h = PIX[n]
        nv = 7 if n == 'pozo' else 5
        for k in range(1, nv):
            q = x + w * k / nv
            L.rect((q - 5, y, q + 5, y + h), tuple(int(v * 1.12) for v in base), 55, 190)
            L.rect((q + 6, y, q + 9, y + h), tuple(int(v * 0.45) for v in base), 15, 60)
            for j in range(6, h, 14):
                L.elipse((q, y + j), 1.6, tuple(int(v * 0.6) for v in base), 90, 160)
        for k in range(1, 4):
            q = y + h * k / 4
            L.rect((x, q - 4, x + w, q + 4), tuple(int(v * 1.05) for v in base), 50, 180)
            L.rect((x, q + 5, x + w, q + 8), tuple(int(v * 0.5) for v in base), 15, 70)
        if n == 'pozo':
            for q, col in ((0.12, (60, 62, 64)), (0.17, (170, 172, 172)), (0.61, (150, 60, 45)), (0.66, (60, 62, 64)),
                           (0.71, (96, 98, 92))):
                p = [(x, y + h * q), (x + w * 0.3, y + h * q), (x + w * 0.36, y + h * (q + 0.06)), (x + w, y + h * (q + 0.06))]
                L.linea(p, tuple(int(v * 0.4) for v in col), 10, 9, 90)
                L.linea(p, col, 90, 5, 210)
            for q in ((0.2, 0.32, 0.36, 0.48), (0.70, 0.04, 0.9, 0.12), (0.52, 0.80, 0.72, 0.94)):
                k = (x + w * q[0], y + h * q[1], x + w * q[2], y + h * q[3])
                L.rect(k, (70, 74, 74), 60, 200)
                L.rect((k[0] + 4, k[1] + 4, k[2] - 4, k[3] - 4), (88, 92, 92), 70, 215)
        # Suciedad hacia los bordes.
        t = np.array(L.dif.crop((x, y, x + w, y + h))).astype(float)
        u, v = np.meshgrid(np.linspace(-1, 1, w), np.linspace(-1, 1, h))
        m = 1 - (0.35 if n == 'pozo' else 0.18) * np.maximum(np.abs(u), np.abs(v)) ** 4
        L.dif.paste(Image.fromarray((t * m[..., None]).clip(0, 255).astype(np.uint8)), (x, y))
    # Piloto.
    L.fondo('casco', (150, 154, 156), 120, 2)
    L.fondo('visor', (12, 14, 20), 240, 0)
    L.fondo('traje', (72, 78, 58), 10, 9, 6)
    x, y, w, h = PIX['traje']
    for k in range(5):
        L.linea([(x + w * k / 5, y), (x + w * (k + 0.6) / 5, y + h)], (56, 61, 45), 6, 2, 90)
    L.fondo('arnes', (64, 70, 52), 12, 8, 6)
    x, y, w, h = PIX['arnes']
    for q in (0.22, 0.70):
        L.rect((x + w * q, y, x + w * q + 12, y + h), (36, 40, 34), 18, 170)
        L.rect((x + w * q - 1, y + h * 0.45, x + w * q + 13, y + h * 0.45 + 9), (150, 152, 150), 150, 200)
    L.rect((x, y + h * 0.80, x + w, y + h * 0.80 + 10), (36, 40, 34), 18, 170)
    for q in ((0.40, 0.18, 0.62, 0.38), (0.36, 0.52, 0.64, 0.74)):
        L.rect((x + w * q[0], y + h * q[1], x + w * q[2], y + h * q[3]), (52, 57, 43), 10, 165)
    L.fondo('guante', (58, 60, 48), 10, 5)
    # Faro de aterrizaje.
    L.fondo('faro', (120, 124, 126), 150, 3)
    x, y, w, h = PIX['faro']
    c = (x + w / 2, y + h / 2)
    L.elipse(c, w * 0.44, (214, 218, 222), 220, 150)
    for f in (0.36, 0.24, 0.12):
        L.elipse(c, w * f, tuple(int(230 + 25 * (0.4 - f)) for _ in range(3)), 240, 170)
    # Primer escalón del compresor.
    L.fondo('alabes', (14, 15, 16), 10, 1)
    x, y, w, h = PIX['alabes']
    c, R = np.array((x + w / 2, y + h / 2)), w / 2
    N = 23
    for a in np.arange(N) * 2 * np.pi / N:
        p = []
        for f in np.linspace(0.24, 0.97, 9):
            p.append(c + R * f * np.array([np.cos(a + 0.28 * f), np.sin(a + 0.28 * f)]))
        for f in np.linspace(0.97, 0.24, 9):
            an = a + 0.28 * f + 0.155 + 0.03 / f
            p.append(c + R * f * np.array([np.cos(an), np.sin(an)]))
        L.d.polygon([tuple(q) for q in p], fill=(112, 117, 122))
        L.b.polygon([tuple(q) for q in p], fill=150)
        L.r.polygon([tuple(q) for q in p], fill=150)
        L.linea([tuple(q) for q in p[:9]], (186, 191, 196), 210, 3, 210)
    L.elipse(tuple(c), R * 0.25, (72, 75, 78), 120, 150)
    L.elipse(tuple(c), R * 0.21, (92, 96, 99), 130, 190)
    for k in range(60):     # espiral del cono
        a = k / 60 * 2 * np.pi * 1.2
        r = R * 0.19 * k / 60
        L.elipse((c[0] + np.cos(a) * r, c[1] + np.sin(a) * r), 2.5, (220, 222, 222), 120)
    L.fondo('tobera', (58, 52, 47), 60, 8)
    L.fondo('aviso', (150, 30, 26), 60, 4)

    dif = np.array(L.dif)
    # Relieve -> mapa de normales de AC6 (X en alfa, Y en verde).
    z = np.array(L.rel.filter(ImageFilter.GaussianBlur(0.8))).astype(float) / 255
    gy, gx = np.gradient(z)
    k = 3.0
    nx, ny, nz = -gx * k, -gy * k, np.ones_like(z)
    m = np.sqrt(nx * nx + ny * ny + nz * nz)
    a, g = ((nx / m * 0.5 + 0.5) * 255), ((ny / m * 0.5 + 0.5) * 255)
    nor = np.stack([g, g, g, a], -1).clip(0, 255).astype(np.uint8)
    op = np.full((TAM, TAM, 1), 255, np.uint8)
    bri = np.repeat(np.array(L.bri)[..., None], 3, 2)
    # Oclusión: el relieve hundido, algo más oscuro.
    oc = np.repeat((255 - np.clip(128 - np.array(L.rel).astype(float), 0, 128) * 0.9)[..., None], 3, 2).astype(np.uint8)
    return tuple(np.concatenate([i, op], 2) for i in (dif, bri)) + (nor, np.concatenate([oc, op], 2))


# Cristal (ARGB): cúpula ahumada y lentes de las luces de posición. Zonas en una textura de 64 x 64.
CRISTAL = dict(cupula=(0, 0, 32, 32), rojo=(32, 0, 16, 16), verde=(48, 0, 16, 16), blanco=(32, 16, 16, 16),
               parabrisas=(0, 32, 32, 32))


def zona_cristal(n):
    x, y, w, h = CRISTAL[n]
    return ((x + 4) / 64, (y + 4) / 64, (w - 8) / 64, (h - 8) / 64)


def pintar_cristal():
    dif = np.zeros((64, 64, 4), np.uint8)
    bri = np.full((64, 64, 4), 255, np.uint8)
    # Vidrio como el de los aviones de AC6: tinte gris azulado claro, muy transparente (alfa ~15 %) y
    # brillo especular al máximo para los reflejos.
    for n, (col, al, br) in dict(cupula=((86, 104, 118), 38, 255), parabrisas=((80, 98, 112), 34, 255),
                                 rojo=((200, 16, 10), 235, 255), verde=((8, 150, 60), 235, 255),
                                 blanco=((210, 214, 216), 235, 255)).items():
        x, y, w, h = CRISTAL[n]
        dif[y:y + h, x:x + w] = (*col, al)
        bri[y:y + h, x:x + w, :3] = br
    return dif, bri


# ------------------------------------------------------------------ NTXR y materiales

def anadir(ntxr: bytes, hash_: int, fmt: int, w: int, h: int) -> bytes:
    """NTXR con una textura vacía más (un solo nivel) al final, lista para ntxr_escribir.poner."""
    n = struct.unpack_from('>H', ntxr, 6)[0]
    cabs = []
    o = 0x10
    for _ in range(n):
        cabs.append(o)
        o += struct.unpack_from('>H', ntxr, o + 0xC)[0]
    primera = min(c + 0x20 + struct.unpack_from('>I', ntxr, c + 0x20)[0] for c in cabs)
    if o + 0x50 > primera - 0x20:
        raise ValueError('no cabe otra cabecera de textura')
    aw, ah = max(w, 128) if fmt != 0x13 else max(w, 32), max(h, 128) if fmt != 0x13 else max(h, 32)
    datos = {0: aw * ah // 2, 2: aw * ah, 0x13: aw * ah * 4}[fmt]
    datos = (datos + 4095) & ~4095
    out = bytearray(ntxr)
    out += b'\0' * ((32 - len(out)) % 4096)     # los datos empiezan en múltiplos de 4096 más 32
    p = len(out)
    cab = bytearray(0x50)
    struct.pack_into('>4I', cab, 0, datos + 0x50, 0, datos, 0x00500000)
    struct.pack_into('>2I', cab, 0x10, 0x00010000 | fmt, (w << 16) | h)
    struct.pack_into('>I', cab, 0x20, p - (o + 0x20))
    cab[0x30:0x50] = struct.pack('>4s3I4s3I', b'eXt\0', 0x20, 0x10, 0, b'GIDX', 0x10, hash_, 0)
    out[o:o + 0x50] = cab
    struct.pack_into('>H', out, 6, n + 1)
    return bytes(out + b'\0' * datos)


def cambiar_texturas(ndxr_: bytes, mat: int, hashes) -> bytes:
    """Material de un polígono con otras texturas (mismo orden: difusa, normales, brillo, oclusión)."""
    b = bytearray(ndxr_)
    n = struct.unpack_from('>H', b, mat + 10)[0]
    assert n == len(hashes), (n, hashes)
    for k, h in enumerate(hashes):
        struct.pack_into('>I', b, mat + 0x20 + 24 * k, h)
    return bytes(b)
