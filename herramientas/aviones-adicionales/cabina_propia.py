"""Cabina propia del Harrier en primera persona (hijo 15 del modelo y su MATE, hijo 21): todo por código.

Geometría y texturas propias con la disposición pública de la cabina del AV-8B: bañera, consolas laterales,
panel inclinado con dos pantallas, teclado central (UFC), visera, HUD, palanca, gases y palanca de toberas,
pedales, arco del parabrisas con espejos, asiento eyectable y cúpula.

Ejes de AC6 (x izquierda, y arriba, z morro); el ojo del piloto está en OJO. El NDXR de la plantilla no admite
polígonos nuevos: el puesto entero va en el polígono 0 (tangentes, difusa + normales + brillo), las pantallas en
el 4 (sin luz: brillan solas), los 1-3 quedan degenerados y la cúpula va en el objeto 1 (cristal).
"""
import struct

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

import mecanica as me
import modelo_propio as mp
import ndxr
import ndxr_escribir as nw
import piezas as pz

H_CABINA = (0x1000FA08, 0x1000FA09, 0x1000FA0A)   # difusa (DXT1), normales (DXT5), brillo (DXT1)
TAM = 2048
OJO = np.array([0.0, 0.94, 6.0])
ARCO_Z = 6.56                                      # arco del parabrisas, por delante y por encima del ojo
CON_LUZ, SIN_LUZ = 2, 0                            # byte 3 del material

# Zonas del atlas en píxeles (x, y, ancho, alto).
PIX = dict(panel=(0, 0, 1024, 800), consola_i=(1032, 0, 320, 1016), consola_d=(1360, 0, 320, 1016),
           ufc=(1688, 0, 352, 416), mfd_i=(0, 808, 512, 512), mfd_d=(520, 808, 512, 512), gris=(1688, 424, 160, 160),
           negro=(1856, 424, 160, 160), metal=(1688, 592, 160, 160), suelo=(1856, 592, 160, 160),
           tela=(1688, 760, 160, 160), arnes=(1856, 760, 160, 160), aviso=(1688, 928, 160, 80),
           espejo=(1856, 928, 160, 80), pared=(1040, 1024, 1000, 400), goma=(0, 1328, 128, 128),
           marco=(136, 1328, 128, 128), rojo=(272, 1328, 64, 64))
# Teclas del teclado central, por filas de abajo arriba: cada una con su zona.
TECLAS = (('CLR', '0', 'ENT'), ('7', '8', '9'), ('4', '5', '6'), ('1', '2', '3'))
PIX.update({f'tecla{f}{c}': (136 * (3 * f + c), 1472, 128, 112) for f in range(4) for c in range(3)})


def zona(n, margen=3):
    x, y, w, h = PIX[n]
    return ((x + margen) / TAM, (y + margen) / TAM, (w - 2 * margen) / TAM, (h - 2 * margen) / TAM)


# ------------------------------------------------------------------ geometría

def cuadro(esquinas, z) -> nw.Malla:
    """Rectángulo en el espacio: esquinas en el orden sup. izq., sup. der., inf. der., inf. izq. vistas de
    frente; la zona de la textura se ve al derecho."""
    p = np.asarray(esquinas, float)
    n = np.cross(p[3] - p[0], p[1] - p[0])
    return pz.hacer(p, np.tile(n, (4, 1)), pz.en_zona(np.array([[0, 0], [1, 0], [1, 1], [0, 1]], float), z),
                    [(0, 1, 2), (0, 2, 3)])


class _Panel:
    """Plano del panel de instrumentos: (u, v) en metros, u hacia la derecha del piloto (x negativa), v hacia
    arriba, y d hacia el piloto."""
    BAJO, ALTO = np.array([0.0, 0.25, 6.75]), np.array([0.0, 0.72, 6.92])

    def __init__(self):
        self.v = (self.ALTO - self.BAJO) / np.linalg.norm(self.ALTO - self.BAJO)
        self.u = np.array([-1.0, 0, 0])
        self.n = np.cross(self.u, self.v)
        if self.n[2] > 0:
            self.n = -self.n
        self.largo = np.linalg.norm(self.ALTO - self.BAJO)

    def p(self, u, v, d=0.0):
        return self.BAJO + self.u * u + self.v * v + self.n * d

    def rect(self, u0, v0, u1, v1, d, z):
        return cuadro([self.p(u0, v1, d), self.p(u1, v1, d), self.p(u1, v0, d), self.p(u0, v0, d)], z)

    def bloque(self, u0, v0, u1, v1, d0, d1, z_frente, z_lado):
        """Caja pegada al panel: frente con su imagen y cuatro lados."""
        a = [self.p(u0, v1, d1), self.p(u1, v1, d1), self.p(u1, v0, d1), self.p(u0, v0, d1)]
        b = [self.p(u0, v1, d0), self.p(u1, v1, d0), self.p(u1, v0, d0), self.p(u0, v0, d0)]
        ms = [cuadro(a, z_frente)]
        for i in range(4):
            j = (i + 1) % 4
            ms.append(cuadro([b[i], b[j], a[j], a[i]], z_lado))
        return pz.unir(*ms)

    def marco(self, u0, v0, u1, v1, g, d0, d1, z):
        """Bisel de grosor g alrededor del rectángulo."""
        return pz.unir(self.bloque(u0 - g, v1, u1 + g, v1 + g, d0, d1, z, z), self.bloque(u0 - g, v0 - g, u1 + g, v0, d0, d1, z, z),
                       self.bloque(u0 - g, v0, u0, v1, d0, d1, z, z), self.bloque(u1, v0, u1 + g, v1, d0, d1, z, z))


MFD = ((-0.262, 0.215, -0.122, 0.365), (0.122, 0.215, 0.262, 0.365))     # (u0, v0, u1, v1): izquierda y derecha


def _tubo_curvo(p, r, z, lados=10):
    return pz.unir(*(pz.tubo(a, b, r, z, lados=lados) for a, b in zip(p[:-1], p[1:])),
                   *(pz.elipsoide(q, (r, r, r), z, n=(lados, 6)) for q in p[1:-1]))


def _arco(z, escala=0.965, n=15):
    """Puntos de la sección de la cúpula en la estación z (algo por dentro)."""
    arr, hw = mp.suave(mp.CUPULA, np.array([z]))[0][1:]
    base = float(mp.lomo_y(z, hw)) - 0.03
    a = np.linspace(0, np.pi, n)
    c, s = np.cos(a), np.sin(a)
    return np.stack([hw * escala * np.sign(c) * np.abs(c) ** (2 / 2.4),
                     base + (arr - base) * escala * np.abs(s) ** (2 / 2.4), np.full(n, z)], 1)


def _palanca(p, z_cuerpo, z_mando):
    """Palanca con empuñadura anatómica y botones."""
    a, b = np.asarray(p[0], float), np.asarray(p[1], float)
    ms = [pz.tubo(a, b, 0.016, z_cuerpo, lados=14), pz.elipsoide(a, (0.055, 0.035, 0.055), zona('goma'), n=(16, 8))]
    d = (b - a) / np.linalg.norm(b - a)
    ms.append(pz.revolucion(b - d * 0.01, b + d * 0.125,
                            [(0, 0), (0, .020), (.10, .024), (.35, .021), (.60, .024), (.85, .029), (1, .022), (1, 0)], z_mando, 18))
    c = b + d * 0.125
    ms += [pz.tubo(c - [0, 0, 0.012], c + [0, 0.012, -0.018], 0.008, zona('rojo'), lados=10),
           pz.tubo(c + [0.014, -0.006, -0.008], c + [0.018, 0.006, -0.020], 0.006, zona('metal'), lados=8),
           pz.tubo(c + [-0.014, -0.006, -0.008], c + [-0.018, 0.006, -0.020], 0.006, zona('metal'), lados=8)]
    return ms


def mallas() -> dict:
    """{'puesto', 'mfd', 'cupula'} en ejes de AC6."""
    G, N, M, T, A = (zona(k) for k in ('gris', 'negro', 'metal', 'tela', 'arnes'))
    ms = []
    # ---- Bañera: paredes vistas por dentro, mamparo trasero y suelo, siguiendo el ancho del hueco del lomo.
    zs = np.linspace(5.15, 7.25, 22)
    hw = np.minimum(mp.suave(mp.FUSELAJE, zs)[:, 3] * 0.90, 0.375)
    for s in (1, -1):
        for i in range(len(zs) - 1):
            f0, f1 = i / (len(zs) - 1), (i + 1) / (len(zs) - 1)
            y0, y1 = (float(mp.lomo_y(zs[k], hw[k])) - 0.005 for k in (i, i + 1))
            q = np.array([[s * hw[i], y0, zs[i]], [s * hw[i + 1], y1, zs[i + 1]], [s * hw[i + 1], 0.0, zs[i + 1]], [s * hw[i], 0.0, zs[i]]])
            uv = pz.en_zona(np.array([[f0, 0], [f1, 0], [f1, 1], [f0, 1]]), zona('pared'))
            ms.append(pz.hacer(q, np.tile([-s, 0.0, 0], (4, 1)), uv, [(0, 1, 2), (0, 2, 3)]))
    ms.append(pz.caja((-0.37, -0.01, 5.15), (0.37, 0.0, 7.25), zona('suelo')))
    ms.append(pz.caja((-0.40, 0.0, 5.15), (0.40, 0.95, 5.20), G))
    # Rieles de la cúpula.
    for s in (1, -1):
        p = [np.array([s * (hw[i] - 0.012), float(mp.lomo_y(zs[i], hw[i])) + 0.005, zs[i]]) for i in range(0, len(zs), 3)]
        ms.append(_tubo_curvo(p, 0.014, N))

    # ---- Consolas laterales (tapa con interruptores pintados y mandos con volumen).
    for s, z in ((1, 'consola_i'), (-1, 'consola_d')):
        xi, xe = s * 0.185, s * 0.365
        # Tapa: la imagen va con su parte de arriba hacia el morro.
        izq, der = (xe, xi) if s > 0 else (xi, xe)
        ms.append(cuadro([(izq, 0.425, 6.62), (der, 0.425, 6.62), (der, 0.40, 5.50), (izq, 0.40, 5.50)], zona(z)))
        ms.append(cuadro([(xi, 0.425, 6.62), (xi, 0.40, 5.50), (xi, 0.0, 5.50), (xi, 0.0, 6.62)][::-1 if s < 0 else 1], G))
        ms.append(pz.caja((min(xi, xe), 0.0, 6.60), (max(xi, xe), 0.42, 6.62), G))
        az = np.random.default_rng(4 + s)
        for k in range(26):                         # interruptores de palanca y mandos giratorios
            x = s * (0.215 + 0.032 * (k % 4) + 0.004 * az.random())
            zc = 5.62 + 0.135 * (k // 4) + 0.02
            if s > 0 and 5.95 < zc < 6.40 and abs(x) > 0.24:
                continue                            # sitio de los gases
            y = 0.40 + 0.0223 * (zc - 5.5)
            if k % 5 == 0:
                ms.append(pz.tubo((x, y, zc), (x, y + 0.020, zc), 0.013, N, 0.011, lados=14))
            else:
                ms.append(pz.tubo((x, y, zc), (x, y + 0.006, zc), 0.006, M, lados=8))
                ms.append(pz.tubo((x, y + 0.004, zc), (x, y + 0.022, zc + 0.008), 0.0025, M, 0.0035, lados=8))

    # ---- Panel de instrumentos.
    P = _Panel()
    L = P.largo
    ms.append(P.rect(-0.315, 0.0, 0.315, L, 0.0, zona('panel')))
    ms.append(P.bloque(-0.325, -0.012, 0.325, 0.0, -0.05, 0.004, G, G))
    for u0, v0, u1, v1 in MFD:
        ms.append(P.marco(u0, v0, u1, v1, 0.020, 0.0, 0.016, N))
        um, vm = (u0 + u1) / 2, (v0 + v1) / 2       # 20 botones, 5 por lado
        for k in range(5):
            t = (k - 2) * 0.0245
            for u, v in ((um + t, v1 + 0.010), (um + t, v0 - 0.010), (u0 - 0.010, vm + t), (u1 + 0.010, vm + t)):
                ms.append(P.bloque(u - 0.0065, v - 0.0065, u + 0.0065, v + 0.0065, 0.016, 0.0205, G, G))
    # Teclado central (UFC), saliente, bajo el HUD.
    ms.append(P.bloque(-0.078, 0.245, 0.078, 0.430, 0.0, 0.040, zona('ufc'), N))
    for f in range(4):
        for c in range(3):
            u, v = -0.030 + 0.030 * c, 0.275 + 0.026 * f
            ms.append(P.bloque(u - 0.0125, v - 0.011, u + 0.0125, v + 0.011, 0.040, 0.0455, zona(f'tecla{f}{c}'), G))
    # Aros de los relojes analógicos (las esferas van pintadas en el panel).
    for u, v, r in RELOJES:
        ms.append(pz.revolucion(P.p(u, v, 0.0), P.p(u, v, 0.010), [(0, r + 0.006), (1, r + 0.004), (1, r), (0, r)], N, 28))
    ms.append(pz.tubo(P.p(0.292, 0.12, 0), P.p(0.292, 0.12, 0.03), 0.007, M, lados=10))
    ms.append(pz.elipsoide(P.p(-0.292, 0.12, 0.035), (0.016, 0.016, 0.016), zona('rojo'), n=(12, 8)))      # tren
    ms.append(pz.tubo(P.p(-0.292, 0.12, 0), P.p(-0.292, 0.12, 0.03), 0.005, M, lados=10))

    # ---- Visera: curva de lado a lado, con canto de goma.
    xs = np.linspace(-0.335, 0.335, 17)
    alto = lambda x: 0.775 - 0.55 * x * x                                           # noqa: E731
    fila = [[(x, alto(x) - 0.030, 6.775), (x, alto(x), 6.785), (x, alto(x) + 0.004, 6.95), (x, alto(x) - 0.06, 7.22)] for x in xs]
    v, _ = mp.rejilla(np.array(fila))
    nv = v.nrm * np.sign(v.nrm[:, 1:2] + 1e-6)
    ms.append(pz.hacer(v.pos, nv, pz.en_zona(v.uv, N), v.tris))
    bajo = [[(x, alto(x) - 0.030, 6.775), (x, min(alto(x) - 0.030, 0.72), 6.925)] for x in xs]
    v, _ = mp.rejilla(np.array(bajo))
    ms.append(pz.hacer(v.pos, np.tile([0, -1.0, 0], (len(v.pos), 1)), pz.en_zona(v.uv, N), v.tris))
    ms.append(_tubo_curvo([np.array([x, alto(x) - 0.015, 6.778]) for x in xs], 0.016, zona('goma')))

    # ---- HUD: base, lente y dos montantes; el cristal combinador solo se marca con su marco (el juego
    # dibuja encima sus símbolos y un vidrio aquí los taparía).
    ms.append(pz.caja((-0.085, 0.765, 6.80), (0.085, 0.800, 6.99), N))
    ms.append(pz.disco((0, 0.8015, 6.89), (0, 1, 0), 0.062, zona('espejo'), 28))
    for s in (1, -1):
        ms.append(pz.tubo((s * 0.088, 0.77, 6.90), (s * 0.084, 0.975, 6.80), 0.0045, N, 0.0035, lados=8))
        ms.append(pz.tubo((s * 0.088, 0.79, 6.97), (s * 0.084, 0.975, 6.80), 0.0035, N, 0.003, lados=8))
    ms.append(pz.tubo((-0.084, 0.975, 6.80), (0.084, 0.975, 6.80), 0.002, N, lados=6))
    ms.append(pz.caja((-0.018, 0.80, 6.80), (0.018, 0.822, 6.825), N))                                # cámara

    # ---- Palanca, gases con palanca de toberas y pedales.
    ms += _palanca([(0, 0.05, 6.30), (0, 0.36, 6.40)], M, N)
    ms.append(pz.caja((0.225, 0.405, 5.98), (0.335, 0.432, 6.38), N))
    for x, zc, al, r, col in ((0.262, 6.12, 0.125, 0.020, N), (0.312, 6.20, 0.095, 0.012, zona('aviso'))):
        ms.append(pz.tubo((x, 0.42, zc), (x, 0.42 + al, zc + 0.045), 0.008, M, lados=10))
        ms.append(pz.tubo((x - 0.035, 0.42 + al, zc + 0.045), (x + 0.022, 0.42 + al + 0.004, zc + 0.045), r, col, lados=16))
    for s in (1, -1):
        ms.append(pz.caja((s * 0.055, 0.10, 6.70), (s * 0.155, 0.205, 6.718), M, pz.giro((1, 0, 0), -18)))
        ms.append(pz.tubo((s * 0.105, 0.15, 6.71), (s * 0.105, 0.06, 6.95), 0.010, M, lados=8))

    # ---- Arco del parabrisas, marco trasero y espejos.
    ms.append(_tubo_curvo(list(_arco(ARCO_Z, n=25)), 0.017, zona('marco'), 12))
    ms.append(_tubo_curvo(list(_arco(5.30, 0.97)), 0.016, zona('marco'), 10))
    arco = _arco(ARCO_Z, 0.90, 25)
    for k in (6, 12, 18):
        c = arco[k] + [0, -0.012, -0.035]
        ms.append(pz.caja(c - [0.052, 0.018, 0.008], c + [0.052, 0.018, 0.010], N, sin=('-z',)))
        ms.append(cuadro([c + [0.052, 0.018, -0.008], c + [-0.052, 0.018, -0.008], c + [-0.052, -0.018, -0.008],
                          c + [0.052, -0.018, -0.008]], zona('espejo')))

    # ---- Asiento eyectable (sin piloto: es su vista).
    ms += [pz.caja((-0.185, 0.22, 5.62), (0.185, 0.335, 6.10), T), pz.caja((-0.185, 0.335, 5.50), (0.185, 1.02, 5.60), T),
           pz.caja((-0.21, 0.20, 5.36), (0.21, 1.06, 5.50), M), pz.caja((-0.14, 1.00, 5.46), (0.14, 1.17, 5.58), N)]
    for s in (1, -1):
        ms += [pz.caja((s * 0.185, 0.20, 5.50), (s * 0.212, 0.40, 6.08), M),
               pz.caja((s * 0.065, 0.40, 5.600), (s * 0.115, 1.00, 5.612), A),
               pz.tubo((s * 0.15, 1.02, 5.43), (s * 0.15, 1.20, 5.43), 0.026, M, lados=12)]
    asa = [np.array(q) for q in ((0.055, 0.31, 6.10), (0.052, 0.345, 6.135), (0.0, 0.355, 6.145), (-0.052, 0.345, 6.135), (-0.055, 0.31, 6.10))]
    ms.append(_tubo_curvo(asa, 0.010, zona('aviso'), 10))

    # ---- Pantallas (polígono sin luz).
    mfd = pz.unir(*(P.rect(*r, 0.006, zona(z)) for r, z in zip(MFD, ('mfd_i', 'mfd_d'))))
    # ---- Cúpula: por fuera y por dentro.
    cup = mp.cupula()
    dentro = nw.Malla(cup.pos, -cup.nrm, cup.tan, cup.bit, cup.uv, cup.tris[:, ::-1])
    return {'puesto': pz.unir(*ms), 'mfd': mfd, 'cupula': pz.unir(cup, dentro)}


# ------------------------------------------------------------------ texturas

# Relojes del panel: (u, v, radio) en metros.
RELOJES = ((-0.215, 0.085, 0.040), (-0.115, 0.085, 0.040), (0.115, 0.085, 0.040), (0.215, 0.085, 0.040),
           (0.0, 0.175, 0.036), (0.0, 0.070, 0.048))


def _letra(t):
    for n in ('bahnschrift.ttf', 'arialbd.ttf', 'arial.ttf'):
        try:
            return ImageFont.truetype(n, t)
        except OSError:
            pass
    return ImageFont.load_default()


class _Lienzo:
    def __init__(self):
        self.dif = Image.new('RGB', (TAM, TAM), (52, 55, 58))
        self.bri = Image.new('L', (TAM, TAM), 40)
        self.rel = Image.new('L', (TAM, TAM), 128)
        self.d, self.b, self.r = (ImageDraw.Draw(i) for i in (self.dif, self.bri, self.rel))
        self.az = np.random.default_rng(15)

    def fondo(self, n, color, brillo, ruido=4.0, relieve=3.0):
        x, y, w, h = PIX[n]
        r = self.az.normal(0, 1, (h, w))
        f = r * ruido * 0.6
        self.dif.paste(Image.fromarray((np.array(color, float) + f[..., None]).clip(0, 255).astype(np.uint8)), (x, y))
        self.bri.paste(Image.fromarray((brillo + f).clip(0, 255).astype(np.uint8)), (x, y))
        self.rel.paste(Image.fromarray((128 + r * relieve).clip(0, 255).astype(np.uint8)), (x, y))

    def rect(self, k, col, bri=30, rel=None, borde=None):
        self.d.rectangle(k, fill=col, outline=borde)
        self.b.rectangle(k, fill=bri)
        if rel is not None:
            self.r.rectangle(k, fill=rel)

    def circ(self, c, r, col, bri=30, rel=None, borde=None, ancho=1):
        k = (c[0] - r, c[1] - r, c[0] + r, c[1] + r)
        self.d.ellipse(k, fill=col, outline=borde, width=ancho)
        self.b.ellipse(k, fill=bri)
        if rel is not None:
            self.r.ellipse(k, fill=rel)

    def txt(self, c, s, t=14, col=(196, 200, 196), ancla='mm'):
        self.d.text(c, s, font=_letra(t), fill=col, anchor=ancla)

    def tornillo(self, c, r=5):
        self.circ(c, r, (92, 95, 98), 80, 150)
        self.d.line((c[0] - r + 2, c[1] - 2, c[0] + r - 2, c[1] + 2), fill=(28, 29, 30), width=2)


def _reloj(L, c, r, titulo, marcas, aguja, color=(222, 224, 218)):
    L.circ(c, r, (13, 13, 14), 70, 100)
    for k in range(marcas * 2 + 1):
        a = np.radians(-225 + 270 * k / (marcas * 2))
        q = r * (0.78 if k % 2 == 0 else 0.86)
        L.d.line((c[0] + q * np.cos(a), c[1] + q * np.sin(a), c[0] + r * 0.94 * np.cos(a), c[1] + r * 0.94 * np.sin(a)),
                 fill=color, width=3 if k % 2 == 0 else 2)
        if k % 2 == 0:
            L.txt((c[0] + r * 0.60 * np.cos(a), c[1] + r * 0.60 * np.sin(a)), str(k // 2), max(12, int(r * 0.27)), color)
    L.txt((c[0], c[1] + r * 0.36), titulo, max(12, int(r * (0.23 if len(titulo) < 5 else 0.18))), color)
    a = np.radians(-225 + 270 * aguja)
    n = np.array([-np.sin(a), np.cos(a)]) * r * 0.05
    p, q = np.array(c) + r * 0.84 * np.array([np.cos(a), np.sin(a)]), np.array(c) - r * 0.2 * np.array([np.cos(a), np.sin(a)])
    L.d.polygon([tuple(p), tuple(q + n), tuple(q - n)], fill=(236, 236, 230))
    L.circ(c, r * 0.10, (40, 41, 42), 60)


def _horizonte(L, c, r):
    im = Image.new('RGB', (2 * r, 2 * r), (58, 104, 150))
    d = ImageDraw.Draw(im)
    d.rectangle((0, r, 2 * r, 2 * r), fill=(84, 58, 36))
    d.line((0, r, 2 * r, r), fill=(240, 240, 236), width=3)
    for k in (-3, -2, -1, 1, 2, 3):
        y, a = r + k * r * 0.2, r * (0.30 if k % 2 == 0 else 0.18)
        d.line((r - a, y, r + a, y), fill=(230, 230, 226), width=2)
    m = Image.new('L', im.size, 0)
    ImageDraw.Draw(m).ellipse((0, 0, 2 * r, 2 * r), fill=255)
    L.dif.paste(im, (int(c[0] - r), int(c[1] - r)), m)
    L.d.line((c[0] - r * 0.6, c[1], c[0] - r * 0.2, c[1]), fill=(240, 170, 30), width=5)
    L.d.line((c[0] + r * 0.2, c[1], c[0] + r * 0.6, c[1]), fill=(240, 170, 30), width=5)
    L.circ(c, 4, (240, 170, 30), 60)


def _panel(L):
    L.fondo('panel', (54, 57, 60), 34)
    x0, y0, w, h = PIX['panel']
    largo = _Panel().largo
    # Mismo margen que zona(): de metros del panel a píxeles.
    ex, ey = (w - 6) / 0.63, (h - 6) / largo
    px = lambda u, v: (x0 + 3 + (u + 0.315) * ex, y0 + 3 + (largo - v) * ey)              # noqa: E731
    # Módulos atornillados.
    for u0, v0, u1, v1 in ((-0.307, 0.185, -0.092, 0.485), (0.092, 0.185, 0.307, 0.485), (-0.307, 0.012, -0.065, 0.160),
                           (0.065, 0.012, 0.307, 0.160), (-0.058, 0.012, 0.058, 0.232)):
        a, b = px(u0, v1), px(u1, v0)
        L.rect((*a, *b), (46, 49, 52), 32, 134, (26, 27, 29))
        for q in ((a[0] + 12, a[1] + 12), (b[0] - 12, a[1] + 12), (a[0] + 12, b[1] - 12), (b[0] - 12, b[1] - 12)):
            L.tornillo(q)
    for (u, v, r), (t, n, ag) in zip(RELOJES, (('FUEL', 6, .72), ('RPM', 10, .61), ('ALT', 9, .35), ('KNOTS', 8, .5),
                                               ('AOA', 6, .4), ('', 0, 0))):
        c, R = px(u, v), int(r * ex)
        if t:
            _reloj(L, c, R, t, n, ag)
        else:
            _horizonte(L, c, R)
    # Luces de aviso encima de las pantallas y rótulos.
    for s, ts in ((-1, ('MASTER', 'CAUTION', 'L FIRE', 'BINGO')), (1, ('R FIRE', 'APU', 'SAM', 'AAA'))):
        for k, t in enumerate(ts):
            u = s * 0.1995 + (k - 1.5) * 0.0515
            a, b = px(u - 0.0245, 0.450), px(u + 0.0245, 0.422)
            col = (86, 22, 16) if 'FIRE' in t or t in ('SAM', 'AAA') else (104, 72, 12)
            L.rect((*a, *b), col, 60, 140, (18, 18, 19))
            L.txt(((a[0] + b[0]) / 2, (a[1] + b[1]) / 2), t, 19, (250, 242, 220))
    L.txt(px(-0.1995, 0.404), 'WARNING / CAUTION', 22)
    L.txt(px(0.1995, 0.404), 'THREAT / FIRE', 22)
    L.txt(px(-0.262, 0.147), 'GEAR', 22)
    L.txt(px(0.258, 0.147), 'FLAPS', 22)
    L.txt(px(0.0, 0.455), 'AV-8B', 16)
    L.rect((*px(-0.085, 0.428), *px(0.085, 0.243)), (14, 14, 15), 12)


def _consola(L, n, titulos, semilla):
    L.fondo(n, (50, 53, 56), 30)
    x, y, w, h = PIX[n]
    az = np.random.default_rng(semilla)
    alto = h / len(titulos)
    for k, t in enumerate(titulos):
        a, b = y + k * alto + 5, y + (k + 1) * alto - 5
        L.rect((x + 8, a, x + w - 8, b), (42, 45, 48), 26, 136, (22, 23, 24))
        L.txt((x + w / 2, a + 14), t, 22, (222, 226, 222))
        L.d.line((x + 24, a + 27, x + w - 24, a + 27), fill=(150, 154, 150), width=1)
        for q in ((x + 18, a + 12), (x + w - 18, a + 12), (x + 18, b - 12), (x + w - 18, b - 12)):
            L.tornillo(q)
        cols = int(az.integers(3, 5))
        filas = max(1, int((alto - 50) // 48))
        for f in range(filas):
            for c in range(cols):
                cx, cy = x + w * (c + 0.5 + 0.12) / (cols + 0.24), a + 66 + f * 48
                tipo = az.integers(0, 4)
                if tipo == 0:
                    L.circ((cx, cy), 14, (20, 20, 21), 46, 150, (120, 122, 120), 1)
                    L.d.line((cx, cy, cx + 8, cy - 10), fill=(226, 226, 220), width=2)
                elif tipo == 1:
                    L.rect((cx - 12, cy - 10, cx + 12, cy + 10), (28, 46, 34), 60, 140, (16, 16, 17))
                    L.txt((cx, cy), 'ON', 14, (130, 220, 140))
                else:
                    L.circ((cx, cy), 8, (112, 115, 118), 90, 150, (30, 30, 31), 2)
                    L.circ((cx, cy), 3, (210, 212, 214), 130, 190)
                L.txt((cx, cy - 22), str(az.choice(['OFF', 'ARM', 'AUTO', 'TEST', 'BIT', 'NORM', 'HI', 'SEL'])), 15, (206, 210, 206))


def _pantalla(n, dibuja) -> None:
    x, y, w, h = PIX[n]
    im = Image.new('RGB', (w, h), (3, 9, 6))
    dibuja(ImageDraw.Draw(im), w, h)
    halo = np.array(im.filter(ImageFilter.GaussianBlur(5)), float)
    a = np.clip(np.array(im, float) + 0.45 * halo, 0, 255)
    a[::3] *= 0.88
    return Image.fromarray(a.astype(np.uint8)), (x, y)


VERDE = (70, 226, 110)


def _bordes(d, w, h, arriba, abajo):
    f = _letra(26)
    for k, (t, b) in enumerate(zip(arriba, abajo)):
        cx = w * (0.17 + 0.165 * k)
        d.text((cx, 18), t, font=f, fill=VERDE, anchor='mm')
        d.text((cx, h - 18), b, font=f, fill=VERDE, anchor='mm')


def _radar(d, w, h):
    _bordes(d, w, h, ('RDR', 'ACM', 'TWS', '40', 'DCL'), ('EW', 'STRS', 'MENU', 'HSI', 'SYM'))
    c = (w / 2, h * 0.86)
    for k in range(1, 5):
        r = w * 0.17 * k
        d.arc((c[0] - r, c[1] - r, c[0] + r, c[1] + r), 210, 330, fill=(34, 120, 62), width=2)
    for a in (210, 240, 270, 300, 330):
        q = np.radians(a)
        d.line((*c, c[0] + w * 0.68 * np.cos(q), c[1] + w * 0.68 * np.sin(q)), fill=(26, 92, 48), width=2)
    d.polygon([(c[0], c[1] - 16), (c[0] - 11, c[1] + 10), (c[0] + 11, c[1] + 10)], outline=VERDE)
    for x, y, r in ((0.40, 0.42, 1), (0.58, 0.33, 1), (0.66, 0.55, 0)):
        k = (w * x - 8, h * y - 8, w * x + 8, h * y + 8)
        d.rectangle(k, outline=(255, 96, 60) if r else VERDE, width=3)
        d.line((w * x, h * y - 8, w * x, h * y - 24), fill=(255, 96, 60) if r else VERDE, width=3)


def _cargas(d, w, h):
    _bordes(d, w, h, ('STRS', 'A/A', 'A/G', 'GUN', 'NAV'), ('SMS', 'FUEL', 'MENU', 'ENG', 'BIT'))
    f, cx, cy = _letra(28), w / 2, h * 0.36
    # Planta del avión con sus siete puntos de carga.
    d.polygon([(cx, cy - 96), (cx + 18, cy - 40), (cx + 24, cy - 8), (cx + 170, cy + 56), (cx + 170, cy + 74), (cx + 22, cy + 60),
               (cx + 14, cy + 104), (cx + 58, cy + 132), (cx - 58, cy + 132), (cx - 14, cy + 104), (cx - 22, cy + 60),
               (cx - 170, cy + 74), (cx - 170, cy + 56), (cx - 24, cy - 8), (cx - 18, cy - 40)], outline=VERDE)
    for k in (-3, -2, -1, 1, 2, 3):
        x = cx + k * 50
        d.ellipse((x - 8, cy + 70, x + 8, cy + 86), outline=VERDE, width=3)
    for k, t in enumerate(('XMA4   RDY', 'XAGM   RDY', 'UGBL   RDY', 'GUN    300')):
        d.text((w * 0.27, h * 0.68 + 33 * k), t, font=f, fill=VERDE, anchor='lm')


def atlas():
    """(difusa RGB, normales RGBA de AC6, brillo RGB) del puesto y las pantallas."""
    L = _Lienzo()
    _panel(L)
    _consola(L, 'consola_i', ('OXYGEN', 'COMM / IFF', 'THROTTLE', 'NOZZLE', 'SAS / TRIM', 'FUEL PROB'), 21)
    _consola(L, 'consola_d', ('ECS', 'EXT LT', 'INT LT', 'INS', 'ELEC', 'ECM / DISP'), 22)
    for n, c, b, r in (('gris', (58, 61, 64), 34, 4), ('negro', (20, 20, 21), 22, 6), ('metal', (112, 115, 117), 96, 3),
                       ('suelo', (40, 42, 44), 22, 10), ('tela', (64, 66, 52), 10, 22), ('arnes', (92, 86, 64), 12, 26),
                       ('goma', (15, 15, 16), 12, 4), ('marco', (44, 47, 50), 44, 3), ('rojo', (150, 22, 16), 60, 0),
                       ('espejo', (86, 104, 120), 190, 0), ('aviso', (196, 158, 22), 40, 0), ('pared', (52, 55, 58), 28, 4),
                       ('ufc', (38, 40, 42), 30, 3)):
        L.fondo(n, c, b, 4, r)
    x, y, w, h = PIX['aviso']
    im = L.dif.crop((x, y, x + w, y + h))             # aparte, para que las franjas no se salgan de su zona
    for k in range(-2, 8):
        ImageDraw.Draw(im).polygon([(26 * k, h), (26 * k + 13, h), (26 * k + 13 + h // 2, 0), (26 * k + h // 2, 0)], fill=(18, 18, 18))
    L.dif.paste(im, (x, y))
    # Costuras de la tela y del arnés.
    for n, paso in (('tela', 40), ('arnes', 26)):
        x, y, w, h = PIX[n]
        for k in range(paso, h, paso):
            L.d.line((x, y + k, x + w, y + k), fill=tuple(int(c * 0.72) for c in L.dif.getpixel((x + 4, y + 4))), width=2)
            L.r.line((x, y + k, x + w, y + k), fill=70, width=3)
    # Paredes: largueros, remaches, mazos de cables y cajas.
    x, y, w, h = PIX['pared']
    for k in range(0, w, 125):
        L.rect((x + k, y, x + k + 10, y + h), (62, 65, 68), 40, 170)
        for j in range(12, h, 26):
            L.circ((x + k + 5, y + j), 2, (88, 90, 92), 70, 190)
    for j, g in ((96, 5), (112, 4), (260, 6)):
        L.d.line((x, y + j, x + w, y + j), fill=(24, 24, 25), width=g)
        L.r.line((x, y + j, x + w, y + j), fill=180, width=g)
    # Teclado central: pantalla de la radio y casillas.
    x, y, w, h = PIX['ufc']
    L.rect((x + 40, y + 22, x + w - 40, y + 84), (6, 14, 8), 90, 100, (90, 92, 92))
    L.txt((x + w / 2, y + 53), '254.6', 50, (92, 236, 120))
    for k, t in enumerate(('COM1', 'TMR', 'ALT', 'COM2')):
        L.txt((x + 50 + 84 * k, y + 106), t, 24)
    for f, fila in enumerate(TECLAS):
        for c, t in enumerate(fila):
            n = f'tecla{f}{c}'
            L.fondo(n, (44, 47, 50), 34, 3, 2)
            x, y, w, h = PIX[n]
            L.txt((x + w / 2, y + h / 2), t, 76 if len(t) == 1 else 50, (236, 238, 232))
    # En el juego la cabina queda casi siempre a contraluz: se aclaran los tonos oscuros para que se lea.
    out = L.dif.point(lambda v: int(round(255 * (v / 255) ** 0.66)))
    for n, f in (('mfd_i', _radar), ('mfd_d', _cargas)):
        im, p = _pantalla(n, f)
        out.paste(im, p)
        L.b.rectangle((*p, p[0] + im.width, p[1] + im.height), fill=20)
    rel = np.array(L.rel.filter(ImageFilter.GaussianBlur(0.8)), np.float32) / 128
    nx, ny = -np.gradient(rel, axis=1) * 2.0, -np.gradient(rel, axis=0) * 2.0
    q = np.sqrt(nx ** 2 + ny ** 2 + 1)
    nm = np.full((TAM, TAM, 4), 255, np.uint8)
    nm[..., 1] = np.clip(ny / q * 127.5 + 127.5, 0, 255)
    nm[..., 3] = np.clip(nx / q * 127.5 + 127.5, 0, 255)
    return [np.array(out), nm, np.repeat(np.array(L.bri)[..., None], 3, 2)]


# ------------------------------------------------------------------ montaje

def _material(b: bytes, mat: int, hashes, luz: int) -> bytes:
    b = bytearray(me.cambiar_texturas(b, mat, hashes))
    b[mat + 3] = luz
    return bytes(b)


def montar(cristal_uv, cristal_hashes, nd: bytes, mate: bytes):
    """Devuelve (hijo 15, hijo 21, [(hash, formato, imagen)] para el NTXR, resumen)."""
    g = mallas()
    _, objs = ndxr.leer(nd, geometria=False)
    pol = objs[0].polis
    if pol[0].tipo_vert != 7 or any(pol[k].tipo_vert != 6 for k in (1, 2, 3, 4)):
        raise SystemExit('la cabina de la plantilla no tiene los polígonos esperados')
    trozo = nw.trozos(g['puesto'])
    if len(trozo) > 1:
        raise SystemExit(f'el puesto de la cabina necesita {len(trozo)} polígonos y hay 1')
    cup = g['cupula']
    uv = np.tile(np.array(cristal_uv, float), (len(cup.pos), 1))
    nuevos = {(0, 0): trozo[0], (0, 4): g['mfd'], (1, 0): nw.Malla(cup.pos, cup.nrm, cup.tan, cup.bit, uv, cup.tris)}

    om, op, _ = struct.unpack_from('>3I', mate, 12)

    def mat_mate(i_pol):
        return struct.unpack_from('>I', mate, om + 16 * struct.unpack_from('>H', mate, op + 16 * i_pol + 2)[0])[0]
    dif, nor, bri = H_CABINA
    for p, hs, luz in ((0, (dif, nor, bri), CON_LUZ), (2, (dif, bri), CON_LUZ), (3, (dif, bri), CON_LUZ),
                       (1, (dif,), CON_LUZ), (4, (dif,), SIN_LUZ)):
        nd = _material(nd, pol[p].mats[0], hs, luz)
        mate = _material(mate, mat_mate(p), hs, luz)
    nd = me.cambiar_texturas(nd, objs[1].polis[0].mats[0], cristal_hashes)
    mate = me.cambiar_texturas(mate, mat_mate(len(pol)), cristal_hashes)
    t = atlas()
    extra = [(H_CABINA[0], 0, t[0]), (H_CABINA[1], 2, t[1]), (H_CABINA[2], 0, t[2])]
    resumen = f'cabina propia: puesto {len(g["puesto"].tris)} triángulos, cúpula {len(cup.tris)}'
    return nw.reconstruir(nd, nuevos), mate, extra, resumen
