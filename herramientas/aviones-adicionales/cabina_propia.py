"""Cabina propia del Harrier en primera persona (hijo 15 del modelo y su MATE, hijo 21): todo por código.

Geometría y texturas propias con la disposición de las capturas de referencia del usuario (14/12/2026): tablero negro de
hombros en ángulo con dos pantallas rodeadas de botones blancos, teclado central saliente, visera plana con la lente
redonda del HUD entre dos soportes en celosía, palanca grande con cabezal de tres botones, piernas del piloto, arco
grueso con luces blancas y placas, linternas y reloj en el costado izquierdo, consolas laterales, asiento y cúpula.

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
           marco=(136, 1328, 128, 128), rojo=(272, 1328, 64, 64),
           mono=(1040, 1432, 400, 400), luz=(1448, 1432, 160, 100), linterna=(1448, 1540, 100, 200), placa=(1616, 1432, 260, 100),
           reloj=(1616, 1540, 200, 200), pedestal=(424, 1472, 240, 400), naranja=(344, 1328, 64, 64), ambar=(416, 1328, 64, 64),
           mango=(488, 1328, 128, 128), verde=(624, 1328, 64, 64), blanco=(696, 1328, 64, 64))
MEDIO = 0.345                                      # medio ancho del tablero (m)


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


MFD = ((-0.262, 0.190, -0.126, 0.326), (0.126, 0.190, 0.262, 0.326))     # (u0, v0, u1, v1): izquierda y derecha


def _tubo_curvo(p, r, z, lados=10):
    """Tubo continuo por los puntos dados (una sola rejilla: el puesto entero tiene que caber en un polígono)."""
    p = np.asarray(p, float)
    d = np.gradient(p, axis=0)
    d /= np.linalg.norm(d, axis=1)[:, None]
    a = np.cross(d[0], (0, 0, 1.0) if abs(d[0][2]) < 0.9 else (1.0, 0, 0))
    ang = np.linspace(0, 2 * np.pi, lados + 1)
    filas = []
    for q, dd in zip(p, d):
        a = a - dd * (a @ dd)                       # el marco acompaña a la curva sin retorcerse
        a /= np.linalg.norm(a)
        filas.append(q + r * (np.cos(ang)[:, None] * a + np.sin(ang)[:, None] * np.cross(dd, a)))
    F = np.array(filas)
    m, _ = mp.rejilla(F)
    centro = np.repeat(p, lados + 1, 0)             # normales y caras hacia fuera del tubo, también en los arcos
    n = m.pos - centro
    t = m.tris
    c = np.cross(m.pos[t[:, 1]] - m.pos[t[:, 0]], m.pos[t[:, 2]] - m.pos[t[:, 0]])
    if (c * n[t[:, 0]]).sum() < 0:
        t = t[:, ::-1]
    return pz.hacer(m.pos, n, pz.en_zona(m.uv, z), t)


def _arco(z, escala=0.965, n=15):
    """Puntos de la sección de la cúpula en la estación z (algo por dentro)."""
    arr, hw = mp.suave(mp.CUPULA, np.array([z]))[0][1:]
    base = float(mp.lomo_y(z, hw)) - 0.03
    a = np.linspace(0, np.pi, n)
    c, s = np.cos(a), np.sin(a)
    return np.stack([hw * escala * np.sign(c) * np.abs(c) ** (2 / mp.CUPULA_LADO),
                     base + (arr - base) * escala * np.abs(s) ** (2 / mp.CUPULA_TECHO), np.full(n, z)], 1)


def _tramo(puntos, radios, z, lados=20, eje=(1.0, 0, 0)):
    """Cuerpo alargado de sección elíptica que cambia a lo largo de una línea: radios = [(lado, fondo)] en cada punto."""
    p = np.asarray(puntos, float)
    t = np.linspace(0, len(p) - 1, 6 * (len(p) - 1) + 1)
    k = mp.suave(np.concatenate([np.arange(len(p))[:, None], p, np.asarray(radios, float)], 1), t)[:, 1:]
    ang = np.linspace(0, 2 * np.pi, lados + 1)
    d = np.gradient(k[:, :3], axis=0)
    d /= np.linalg.norm(d, axis=1)[:, None]
    filas = []
    for q, dd in zip(k, d):
        a = np.asarray(eje, float) - dd * np.dot(dd, eje)
        a /= np.linalg.norm(a)
        b = np.cross(dd, a)
        filas.append(q[:3] + q[3] * np.cos(ang)[:, None] * a + q[4] * np.sin(ang)[:, None] * b)
    m, _ = mp.rejilla(np.array(filas))
    return pz.hacer(m.pos, m.nrm, pz.en_zona(m.uv[:, ::-1], z), m.tris)


def _palanca():
    """Palanca central: fuelle, columna que se afina, anillo claro y cabezal ancho con tres mandos y el gatillo rojo."""
    M, R = zona('mango'), zona('rojo')
    y = lambda q: np.array([0.0, *q])                                                       # noqa: E731
    ms = [_tramo([y((0.02, 6.44)), y((0.07, 6.445)), y((0.11, 6.45))], [(.060, .055), (.046, .042), (.034, .032)], zona('goma')),
          _tramo([y((0.09, 6.45)), y((0.17, 6.455)), y((0.235, 6.45))], [(.030, .030), (.027, .027), (.025, .025)], M),
          _tramo([y((0.230, 6.45)), y((0.238, 6.45)), y((0.246, 6.45))], [(.027, .027), (.028, .028), (.027, .027)], zona('blanco')),
          _tramo([y((0.245, 6.45)), y((0.30, 6.440)), y((0.36, 6.445)), y((0.405, 6.455))], [(.024, .028), (.030, .034), (.034, .036), (.040, .034)], M),
          pz.elipsoide((0, 0.422, 6.455), (0.078, 0.034, 0.038), M, n=(26, 14))]
    # Mandos del cabezal, de cara al piloto.
    for x, rad, col in ((0.050, 0.011, R), (0.0, 0.018, zona('negro')), (-0.048, 0.013, zona('negro'))):
        ms.append(pz.revolucion((x, 0.430, 6.425), (x, 0.440, 6.408), [(0, 0), (0, rad * 1.25), (0.5, rad * 1.2), (0.6, rad), (1, rad * 0.85), (1, 0)], col, 18))
    ms.append(pz.revolucion((0.034, 0.345, 6.425), (0.052, 0.350, 6.402), [(0, 0), (0, .013), (.7, .013), (1, .009), (1, 0)], R, 16))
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
    ms.append(pz.caja((-0.40, 0.0, 5.15), (0.40, 0.95, 5.20), N))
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

    # ---- Tablero: hombros en ángulo, pantallas, teclado central saliente y mandos.
    P = _Panel()
    c = np.array(CONTORNO)
    uv = pz.en_zona(np.stack([(c[:, 0] + MEDIO) / (2 * MEDIO), 1 - c[:, 1] / P.largo], 1), zona('panel'))
    pos = np.array([P.p(u, v) for u, v in c])
    k = np.arange(1, len(c) - 1)
    ms.append(pz.hacer(pos, np.tile(P.n, (len(c), 1)), uv, np.stack([0 * k, k, k + 1], 1)))
    ms.append(P.bloque(-MEDIO, -0.014, MEDIO, 0.0, -0.05, 0.006, N, N))
    for u0, v0, u1, v1 in MFD:
        ms.append(P.marco(u0, v0, u1, v1, 0.024, 0.0, 0.014, N))
        ms.append(P.marco(u0, v0, u1, v1, 0.004, 0.014, 0.018, N))
        um, vm = (u0 + u1) / 2, (v0 + v1) / 2       # botones blancos, 4 por lado
        for k in range(4):
            t = (k - 1.5) * 0.029
            for u, v in ((um + t, v1 + 0.014), (um + t, v0 - 0.014), (u0 - 0.014, vm + t), (u1 + 0.014, vm + t)):
                ms.append(P.bloque(u - 0.0065, v - 0.0065, u + 0.0065, v + 0.0065, 0.014, 0.0195, zona('blanco'), N))
                ms.append(P.bloque(u - 0.0042, v - 0.0042, u + 0.0042, v + 0.0042, 0.0195, 0.0205, N, N))
    # Teclado central, con las teclas en relieve (sus rótulos van en la imagen del frente).
    u0, v0, u1, v1 = UFC
    ms.append(P.bloque(u0, v0, u1, v1, 0.0, 0.034, zona('ufc'), N))
    fx, fy, fw, fh = zona('ufc')

    def relieve(a, b, sobre):
        """Pieza en relieve del teclado que conserva la imagen de debajo."""
        (a0, b0), (a1, b1) = a, b
        z = (fx + a0 * fw, fy + b0 * fh, (a1 - a0) * fw, (b1 - b0) * fh)
        m = lambda q, w: (u0 + q * (u1 - u0), v1 - w * (v1 - v0))                          # noqa: E731
        (ua, va), (ub, vb) = m(a0, b1), m(a1, b0)
        ms.append(P.bloque(ua, va, ub, vb, 0.034, 0.034 + sobre, z, N))
    for f in range(4):
        for c_ in range(5):
            relieve((0.035 + 0.19 * c_, 0.265 + 0.125 * f), (0.205 + 0.19 * c_, 0.370 + 0.125 * f), 0.005)
    relieve((0.25, 0.045), (0.75, 0.215), 0.006)
    for q, w, rad, col in ((0.87, 0.13, 0.013, 'negro'), (0.12, 0.13, 0.013, 'negro'), (0.13, 0.86, 0.016, 'verde'), (0.87, 0.86, 0.016, 'verde')):
        u, v = u0 + q * (u1 - u0), v1 - w * (v1 - v0)
        ms.append(pz.revolucion(P.p(u, v, 0.034), P.p(u, v, 0.050), [(0, rad * 1.2), (0.3, rad * 1.2), (0.35, rad), (0.9, rad * 0.95), (1, rad * 0.8), (1, 0)], zona(col), 22))
    for u, v, rad in RELOJES:
        ms.append(pz.revolucion(P.p(u, v, 0.0), P.p(u, v, 0.010), [(0, rad + 0.006), (1, rad + 0.004), (1, rad), (0, rad)], N, 28))
    for u, v in AROS:                               # pulsadores con aro blanco
        ms.append(pz.revolucion(P.p(u, v), P.p(u, v, 0.008), [(0, .0105), (.6, .0105), (.8, .0085), (1, .0085)], zona('blanco'), 18))
        ms.append(pz.revolucion(P.p(u, v), P.p(u, v, 0.009), [(0, .0075), (1, .0075), (1, 0)], N, 16))
    for k in range(7):                              # interruptores de las armas, bajo la pantalla izquierda
        u = -0.300 + 0.030 * k
        ms.append(pz.tubo(P.p(u, 0.112), P.p(u, 0.112, 0.006), 0.006, M, lados=8))
        ms.append(pz.tubo(P.p(u, 0.112, 0.004), P.p(u, 0.120, 0.022), 0.0026, M, 0.0036, lados=8))
    # Tirador naranja de emergencia, a la izquierda.
    ms.append(pz.tubo(P.p(-0.318, 0.085), P.p(-0.318, 0.085, 0.03), 0.007, M, lados=10))
    ms.append(_tramo([P.p(-0.326, 0.098, 0.03), P.p(-0.316, 0.070, 0.034), P.p(-0.306, 0.030, 0.036)], [(.010, .007), (.009, .007), (.012, .008)], zona('naranja'), 12))
    ms.append(P.bloque(-0.315, 0.008, -0.296, 0.030, 0.028, 0.040, zona('blanco'), N))

    # ---- Visera: chapa plana arriba y caídas en ángulo, con su canto hacia el piloto.
    borde = np.array([P.p(u, v, 0.0) for u, v in CONTORNO[1:-1]])
    fuera = borde + np.array([0, 0.012, 0])
    fuera[:, 0] *= 1.035
    labio = fuera + [0, 0.004, -0.030]
    fondo = np.array([[p[0] * 0.94, p[1] + 0.012 - 0.10 * (p[0] / MEDIO) ** 2, min(7.20, p[2] + 0.30)] for p in fuera])
    for a, b, arriba in ((labio, fondo, True), (labio - [0, 0.016, 0], borde, False)):
        for i in range(len(a) - 1):
            q = np.array([a[i], a[i + 1], b[i + 1], b[i]])
            n = np.cross(q[1] - q[0], q[3] - q[0])
            n = n if (n[1] > 0) == arriba else -n
            ms.append(pz.hacer(q, np.tile(n, (4, 1)), pz.en_zona(np.array([[0, 0], [1, 0], [1, 1], [0, 1]], float), zona('goma')), [(0, 1, 2), (0, 2, 3)]))
    ms.append(_tubo_curvo([p - [0, 0.008, 0] for p in labio], 0.0095, zona('goma')))

    # ---- HUD: bandeja con la lente redonda, dos soportes en celosía y el marco achaflanado del cristal (el juego
    # dibuja encima sus símbolos y un vidrio aquí los taparía).
    y0 = float(labio[:, 1].max())
    ms.append(pz.caja((-0.125, y0 - 0.03, 6.865), (0.125, y0 + 0.012, 7.10), N))
    ms.append(pz.revolucion((0, y0 + 0.012, 6.965), (0, y0 + 0.022, 6.965), [(0, .090), (.8, .088), (1, .082), (1, .076), (.3, .074)], zona('metal'), 36))
    ms.append(pz.disco((0, y0 + 0.016, 6.965), (0, 1, 0), 0.075, zona('espejo'), 32))
    for s in (1, -1):
        a0, a1 = np.array([s * 0.118, y0, 6.900]), np.array([s * 0.108, y0 + 0.150, 6.840])
        b0, b1 = np.array([s * 0.112, y0, 7.010]), np.array([s * 0.106, y0 + 0.150, 6.890])
        ms += [pz.tubo(a0, a1, 0.0055, N, lados=8), pz.tubo(b0, b1, 0.0055, N, lados=8)]
        for k in range(4):                          # travesaños en zigzag
            f0, f1 = k / 4, (k + 1) / 4
            ms.append(pz.tubo(a0 + (a1 - a0) * f0, b0 + (b1 - b0) * f1, 0.0032, N, lados=6))
            ms.append(pz.tubo(a0 + (a1 - a0) * f1, b0 + (b1 - b0) * f1, 0.0032, N, lados=6))
        punta = np.array([s * 0.060, y0 + 0.205, 6.830])
        ms += [pz.tubo(a1, punta, 0.0028, N, lados=6), pz.tubo(b1, a1, 0.005, N, lados=8),
               pz.elipsoide(a1, (0.009, 0.013, 0.009), N, n=(10, 8))]
    ms.append(pz.tubo((-0.060, y0 + 0.205, 6.830), (0.060, y0 + 0.205, 6.830), 0.0028, N, lados=6))
    ms.append(pz.elipsoide((0.070, y0 + 0.024, 6.90), (0.013, 0.013, 0.013), N, n=(14, 10)))

    # ---- Pedestal entre las piernas, palanca, gases con palanca de toberas y pedales.
    q = [(0.085, 0.262, 6.735), (-0.085, 0.262, 6.735), (-0.075, 0.03, 6.63), (0.075, 0.03, 6.63)]
    ms.append(cuadro(q, zona('pedestal')))
    for s in (1, -1):
        ms.append(cuadro([(s * 0.085, 0.262, 6.735), (s * 0.085, 0.262, 6.95), (s * 0.075, 0.03, 6.95), (s * 0.075, 0.03, 6.63)][::-1 if s < 0 else 1], G))
    ms += _palanca()
    ms.append(pz.caja((0.225, 0.405, 5.98), (0.335, 0.432, 6.38), N))
    for x, zc, al, rad, col in ((0.262, 6.12, 0.125, 0.020, N), (0.312, 6.20, 0.095, 0.012, zona('aviso'))):
        ms.append(pz.tubo((x, 0.42, zc), (x, 0.42 + al, zc + 0.045), 0.008, M, lados=10))
        ms.append(pz.tubo((x - 0.035, 0.42 + al, zc + 0.045), (x + 0.022, 0.42 + al + 0.004, zc + 0.045), rad, col, lados=16))
    for s in (1, -1):
        ms.append(pz.caja((s * 0.135 - 0.04, 0.10, 6.80), (s * 0.135 + 0.04, 0.205, 6.818), M, pz.giro((1, 0, 0), -18)))

    # ---- Piernas del piloto, con el mono verde: muslo, rodilla y caña hasta los pedales.
    for s in (1, -1):
        ms.append(_tramo([(s * 0.085, 0.330, 5.72), (s * 0.100, 0.365, 5.95), (s * 0.118, 0.375, 6.18), (s * 0.128, 0.365, 6.36), (s * 0.130, 0.300, 6.49),
                          (s * 0.132, 0.200, 6.60), (s * 0.134, 0.080, 6.72)],
                         [(.080, .080), (.080, .076), (.072, .068), (.066, .066), (.060, .062), (.054, .054), (.046, .048)], zona('mono'), 26))
        ms.append(pz.elipsoide((s * 0.135, 0.065, 6.78), (0.045, 0.040, 0.085), zona('goma'), n=(16, 10)))

    # ---- Arco del parabrisas: banda gruesa y negra con tres luces blancas y dos placas; marco trasero.
    arco = _arco(ARCO_Z, 0.960, 41)
    base = _arco(ARCO_Z, 0.860, 41)
    base[:, 1] = arco[0, 1] + (arco[:, 1] - arco[0, 1]) * 0.885
    base[:, 2] = ARCO_Z - 0.018
    for a, b, n in ((arco - [0, 0, 0.026], base, (0, 0, -1)), (base, base + [0, 0, 0.060], None)):
        m, _ = mp.rejilla(np.stack([a, b], 1))
        nr = np.tile(np.array(n, float), (len(m.pos), 1)) if n else -(m.pos - [0, 0.62, 0]) * [1, 1, 0]
        ms.append(pz.hacer(m.pos, nr, pz.en_zona(m.uv, zona('marco')), m.tris))
    ms.append(_tubo_curvo(list(arco - [0, 0, 0.018]), 0.013, zona('marco'), 8))
    ms.append(_tubo_curvo(list(base + [0, 0, 0.004]), 0.007, zona('marco'), 8))
    ms.append(_tubo_curvo(list(_arco(5.30, 0.97)), 0.018, zona('marco'), 10))

    def en_arco(k0, k1, f0, f1, z, sube=0.006):
        """Pieza plana sobre la cara del arco que mira al piloto, entre los puntos k0 y k1 (de izquierda a derecha del
        piloto); f = 0 borde de dentro, 1 de fuera."""
        ks = np.arange(k0, k1 + 1)
        a, b = base[ks], arco[ks]
        F = np.stack([a + (b - a) * f1, a + (b - a) * f0], 1)
        F[..., 2] = ARCO_Z - 0.030 - sube
        m, _ = mp.rejilla(F)
        ms.append(pz.hacer(m.pos, np.tile([0, 0, -1.0], (len(m.pos), 1)), pz.en_zona(m.uv, z), m.tris))
    for k0, k1 in ((16, 24), (4, 9), (31, 36)):
        en_arco(k0, k1, 0.18, 0.88, zona('luz'))
    for k0, k1 in ((11, 14), (26, 29)):
        en_arco(k0, k1, 0.10, 0.92, zona('placa'), 0.012)
    # Tubos de los costados, a la altura de la visera, y linternas, cable y reloj a la izquierda.
    h = float(mp.suave(mp.CUPULA, np.array([6.62]))[0, 2])
    for s in (1, -1):
        ms.append(pz.revolucion((s * (h - 0.01), 0.735, 6.66), (s * (h - 0.125), 0.722, 6.655),
                                [(0, .012), (0, .020), (.10, .020), (.12, .015), (.88, .015), (.90, .0125), (1, .0125), (1, 0)], N, 18))
    for yy, zz in ((0.645, 6.50), (0.535, 6.47)):
        ms.append(pz.caja((0.318, yy - 0.032, zz - 0.026), (0.366, yy + 0.032, zz + 0.026), zona('gris')))
        for q in (((0.366, zz - 0.0265), (0.318, zz - 0.0265)), ((0.3175, zz - 0.026), (0.3175, zz + 0.026))):      # caras que ve el piloto
            (xa, za), (xb, zb) = q
            ms.append(cuadro([(xa, yy + 0.032, za), (xb, yy + 0.032, zb), (xb, yy - 0.032, zb), (xa, yy - 0.032, za)], zona('linterna')))
        ms.append(pz.tubo((0.342, yy - 0.032, zz), (0.342, yy - 0.050, zz), 0.017, zona('rojo'), lados=14))
        ms.append(pz.tubo((0.342, yy - 0.050, zz), (0.342, yy - 0.060, zz), 0.013, N, lados=14))
    ms.append(_tubo_curvo([np.array(p_) for p_ in ((0.350, 0.47, 6.47), (0.345, 0.452, 6.49), (0.335, 0.445, 6.54), (0.345, 0.43, 6.60))], 0.004, N, 6))
    ms.append(pz.revolucion((0.362, 0.505, 6.30), (0.330, 0.515, 6.285), [(0, .040), (.9, .040), (1, .036)], N, 26))
    ms.append(pz.disco((0.3305, 0.515, 6.285), (-0.95, 0.30, -0.10), 0.036, zona('reloj'), 28))
    # Manija ámbar, palanquita y brújula del costado derecho.
    ms.append(_tramo([(-0.350, 0.470, 6.50), (-0.346, 0.530, 6.50), (-0.340, 0.585, 6.505)], [(.009, .009), (.010, .010), (.008, .008)], zona('ambar'), 12))
    ms.append(pz.tubo((-0.335, 0.50, 6.62), (-0.318, 0.60, 6.60), 0.004, M, lados=8))
    ms.append(pz.tubo((-0.318, 0.60, 6.60), (-0.315, 0.618, 6.596), 0.008, zona('rojo'), lados=10))
    ms.append(pz.revolucion((-0.345, 0.505, 6.62), (-0.322, 0.512, 6.600), [(0, .030), (.9, .030), (1, .026), (1, 0)], zona('reloj'), 22))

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

# Relojes del tablero: (u, v, radio) en metros.
RELOJES = ((0.262, 0.395, 0.022), (0.300, 0.060, 0.030), (0.125, 0.062, 0.028))
AROS = ((-0.205, 0.405), (-0.170, 0.428), (-0.170, 0.392), (-0.240, 0.385), (0.075, 0.470))
UFC = (-0.098, 0.190, 0.098, 0.440)                 # teclado central (u0, v0, u1, v1)
# Silueta del tablero (u, v) en el sentido de las agujas desde abajo a la izquierda: hombros en ángulo.
CONTORNO = ((-0.345, 0.0), (-0.345, 0.285), (-0.318, 0.372), (-0.262, 0.440), (-0.175, 0.482), (0.175, 0.482), (0.262, 0.440), (0.318, 0.372),
            (0.345, 0.285), (0.345, 0.0))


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


BLANCO = (206, 208, 204)


def _panel(L):
    L.fondo('panel', (15, 15, 16), 26)
    x0, y0, w, h = PIX['panel']
    largo = _Panel().largo
    # Mismo margen que zona(): de metros del panel a píxeles.
    ex, ey = (w - 6) / (2 * MEDIO), (h - 6) / largo
    px = lambda u, v: (x0 + 3 + (u + MEDIO) * ex, y0 + 3 + (largo - v) * ey)              # noqa: E731

    def modulo(u0, v0, u1, v1):
        a, b = px(u0, v1), px(u1, v0)
        L.rect((*a, *b), (19, 19, 20), 30, 136, (5, 5, 5))
        for q in ((a[0] + 10, a[1] + 10), (b[0] - 10, a[1] + 10), (a[0] + 10, b[1] - 10), (b[0] - 10, b[1] - 10)):
            L.tornillo(q, 4)

    def boton(u, v, texto, ancho=0.022, alto=0.015, tam=11, col=(30, 30, 32)):
        a, b = px(u - ancho / 2, v + alto / 2), px(u + ancho / 2, v - alto / 2)
        L.rect((*a, *b), col, 44, 150, (6, 6, 6))
        for k, t in enumerate(texto.split('|')):
            L.txt(((a[0] + b[0]) / 2, (a[1] + b[1]) / 2 + (k - texto.count('|') / 2) * tam * 1.05), t, tam, BLANCO)
    for m in ((-0.315, 0.140, -0.102, 0.372), (0.102, 0.140, 0.315, 0.372), (-0.262, 0.374, -0.102, 0.442), (0.102, 0.374, 0.262, 0.442),
              (-0.338, 0.008, -0.092, 0.134), (0.092, 0.008, 0.338, 0.134), (-0.088, 0.008, 0.088, 0.186)):
        modulo(*m)
    # Arriba a la izquierda: pulsadores de suelta; a la derecha, contadores y reloj.
    for u, v, t in ((-0.205, 0.428, 'STBD|STA 5'), (-0.240, 0.410, 'PORT|STA 3'), (-0.133, 0.428, 'OUTBD|JETT'), (-0.133, 0.403, 'INBD|JETT'), (-0.133, 0.382, 'TEST')):
        boton(u, v, t, 0.030, 0.018, 11)
    for k, t in enumerate(('08 04 06', '05 11 02', '07 04 03')):
        u, v = 0.170, 0.428 - 0.018 * k
        L.rect((*px(u - 0.026, v + 0.007), *px(u + 0.026, v - 0.007)), (7, 7, 7), 40, 110, (60, 60, 60))
        L.txt(px(u, v), t, 15, BLANCO)
    # Columnas de avisos a los lados de las pantallas.
    for s in (-1, 1):
        for k, t in enumerate(('LOCK', 'ARM', 'AUTO', 'MAN', 'OFF', 'BIT')):
            boton(s * 0.328, 0.270 - 0.026 * k, t, 0.018, 0.014, 9)
    # Debajo de la pantalla izquierda: interruptores 01-07 de las armas.
    for k in range(7):
        u = -0.300 + 0.030 * k
        L.txt(px(u, 0.129), 'ON', 11, BLANCO)
        L.txt(px(u, 0.090), 'OFF', 11, BLANCO)
        L.txt(px(u, 0.074), f'0{k + 1}', 14, BLANCO)
        L.circ(px(u, 0.060), 5, (60, 190, 90) if k < 4 else (190, 44, 34), 120, 150)
    L.txt(px(-0.200, 0.040), 'WEAPON  SELECT  /  STATION', 14, BLANCO)
    L.txt(px(-0.200, 0.022), 'SAFE  -  ARM', 13, (200, 120, 50))
    # Debajo de la derecha: números de serie y mandos.
    for k, t in enumerate(('04 00 00 00', '09 00 00 00', '05 00 00 00')):
        L.txt(px(0.212, 0.118 - 0.018 * k), t, 14, BLANCO)
    for k, t in enumerate(('PRES', 'TEMP', 'DUMP')):
        boton(0.185 + 0.030 * k, 0.045, t, 0.026, 0.018, 11)
    # Centro, bajo el teclado: rótulos del seguro de la cúpula.
    for u, v, t in ((-0.062, 0.172, 'OPEN'), (-0.062, 0.140, 'CLOSE'), (0.0, 0.172, 'CANOPY'), (0.0, 0.150, 'LOCK'), (0.062, 0.172, 'MAX'), (0.062, 0.140, 'MIN')):
        L.txt(px(u, v), t, 15, BLANCO)
    for (u, v, rad), (t, n, ag) in zip(RELOJES, (('ACCEL', 6, .42), ('BRAKE', 5, .7), ('', 0, 0))):
        q, R = px(u, v), int(rad * ex)
        if t:
            _reloj(L, q, R, t, n, ag)
        else:                                        # antena del alertador: cruz con círculos
            L.circ(q, R, (12, 12, 13), 70, 100)
            for f in (0.35, 0.65, 0.92):
                L.circ(q, R * f, None, 70, None, (150, 152, 148), 2)
            for a in range(0, 180, 30):
                d = R * 0.92 * np.array([np.cos(np.radians(a)), np.sin(np.radians(a))])
                L.d.line((*(np.array(q) - d), *(np.array(q) + d)), fill=(120, 122, 118), width=1)


def _teclado(L):
    """Frente del teclado central: escala doble arriba, columna de radio, cifras y la fila de modos."""
    L.fondo('ufc', (17, 17, 18), 28, 3, 3)
    x, y, w, h = PIX['ufc']
    q = lambda a, b: (x + 3 + a * (w - 6), y + 3 + b * (h - 6))                            # noqa: E731
    L.rect((*q(0.25, 0.045), *q(0.75, 0.215)), (206, 210, 206), 120, 120, (60, 60, 60))
    for k in range(25):
        a = 0.275 + 0.45 * k / 24
        largo = 0.055 if k % 4 == 0 else 0.032
        for b, s in ((0.130 - 0.012, -1), (0.130 + 0.012, 1)):
            L.d.line((*q(a, b), *q(a, b + s * largo)), fill=(16, 16, 16), width=2)
    L.d.line((*q(0.27, 0.130), *q(0.73, 0.130)), fill=(16, 16, 16), width=2)
    filas = (('RPM', '01', '02', '03', 'INT'), ('AM', '04', '05', '06', 'DEP'), ('FM', '07', '08', '09', 'SET'), ('SQL', 'CLR', '00', 'ENT', 'ON|OFF'))
    for f, ts in enumerate(filas):
        for c, t in enumerate(ts):
            a, b = q(0.035 + 0.19 * c, 0.265 + 0.125 * f), q(0.205 + 0.19 * c, 0.370 + 0.125 * f)
            L.rect((*a, *b), (30, 30, 32), 46, 140, (7, 7, 7))
            m = ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)
            for k, p in enumerate(t.split('|')):
                L.txt((m[0], m[1] + (k - t.count('|') / 2) * 16), p, 30 if p.isdigit() else 19 if '|' not in t else 15, (232, 234, 230))
    for k, (a, b) in enumerate((('VHF', 'AUTO'), ('HOT', 'COLD'), ('MAX', 'MIN'), ('AMP', 'PASS'))):
        for j, t in enumerate((a, b)):
            L.txt(q(0.28 + 0.147 * k, 0.83 + 0.085 * j), t, 14, BLANCO)
    for a in (0.03, 0.97):
        for b in (0.03, 0.97):
            L.tornillo(q(a, b), 4)


def _consola(L, n, titulos, semilla):
    L.fondo(n, (19, 19, 21), 26)
    x, y, w, h = PIX[n]
    az = np.random.default_rng(semilla)
    alto = h / len(titulos)
    for k, t in enumerate(titulos):
        a, b = y + k * alto + 5, y + (k + 1) * alto - 5
        L.rect((x + 8, a, x + w - 8, b), (24, 24, 26), 26, 136, (6, 6, 6))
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
    """Pantalla izquierda: situación alrededor del avión, con aros de distancia."""
    _bordes(d, w, h, ('RDR', 'ACM', 'TWS', '40', 'DCL'), ('EW', 'STRS', 'MENU', 'HSI', 'SYM'))
    c = (w / 2, h / 2)
    for k in (0.14, 0.27, 0.40):
        q = w * k
        d.ellipse((c[0] - q, c[1] - q, c[0] + q, c[1] + q), outline=(120, 132, 122), width=2)
    for a in range(0, 360, 30):
        q = np.radians(a)
        d.line((c[0] + w * 0.385 * np.cos(q), c[1] + w * 0.385 * np.sin(q), c[0] + w * 0.41 * np.cos(q), c[1] + w * 0.41 * np.sin(q)), fill=(170, 180, 170), width=3)
    d.polygon([(c[0], c[1] - 26), (c[0] - 17, c[1] + 18), (c[0] + 17, c[1] + 18)], fill=(232, 234, 230))
    for x, y in ((0.36, 0.30), (0.62, 0.24), (0.70, 0.60)):
        d.rectangle((w * x - 7, h * y - 7, w * x + 7, h * y + 7), outline=VERDE, width=3)


def _reticula(d, w, h):
    """Pantalla derecha: visor de puntería verde con cuadrícula y escalas en los bordes."""
    d.rectangle((0, 0, w, h), fill=(5, 34, 14))
    a, b = w * 0.08, w * 0.92
    for k in range(9):
        t = a + (b - a) * k / 8
        col = (24, 104, 46)
        d.line((t, a, t, b), fill=col, width=2)
        d.line((a, t, b, t), fill=col, width=2)
    d.rectangle((a, a, b, b), outline=VERDE, width=4)
    for k in range(33):
        t, q = a + (b - a) * k / 32, 22 if k % 4 == 0 else 12
        for p in ((t, a, t, a + q), (t, b, t, b - q), (a, t, a + q, t), (b, t, b - q, t)):
            d.line(p, fill=VERDE, width=3)
    c = w / 2
    d.ellipse((c - 90, c - 90, c + 90, c + 90), outline=(50, 170, 84), width=3)
    for s in (1, -1):
        d.line((c + s * 12, c, c + s * 46, c), fill=VERDE, width=4)
        d.line((c, c + s * 12, c, c + s * 46), fill=VERDE, width=4)


def atlas():
    """(difusa RGB, normales RGBA de AC6, brillo RGB) del puesto y las pantallas."""
    L = _Lienzo()
    _panel(L)
    _teclado(L)
    _consola(L, 'consola_i', ('OXYGEN', 'COMM / IFF', 'THROTTLE', 'NOZZLE', 'SAS / TRIM', 'FUEL PROB'), 21)
    _consola(L, 'consola_d', ('ECS', 'EXT LT', 'INT LT', 'INS', 'ELEC', 'ECM / DISP'), 22)
    for n, c, b, r in (('gris', (27, 28, 30), 30, 4), ('negro', (14, 14, 15), 24, 5), ('metal', (96, 98, 100), 96, 3),
                       ('suelo', (26, 27, 28), 20, 10), ('tela', (46, 48, 38), 10, 22), ('arnes', (78, 73, 54), 12, 26),
                       ('goma', (11, 11, 12), 14, 5), ('marco', (13, 13, 14), 34, 4), ('rojo', (132, 18, 14), 60, 0),
                       ('espejo', (178, 176, 150), 210, 0), ('aviso', (196, 158, 22), 40, 0), ('pared', (24, 25, 27), 24, 4),
                       ('mono', (33, 41, 33), 8, 16), ('luz', (216, 218, 214), 60, 0), ('linterna', (40, 41, 43), 40, 3), ('placa', (20, 20, 21), 40, 2),
                       ('reloj', (15, 15, 16), 60, 0), ('pedestal', (22, 23, 24), 28, 3), ('naranja', (190, 66, 14), 50, 2), ('ambar', (176, 108, 18), 50, 2),
                       ('mango', (40, 37, 35), 30, 6), ('verde', (14, 88, 46), 90, 0), ('blanco', (206, 208, 204), 60, 0)):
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
    # Mono de vuelo: pliegues cruzados y costura del costado.
    x, y, w, h = PIX['mono']
    g = np.mgrid[0:h, 0:w].astype(float)
    pl = (np.sin(g[0] / 17 + 2.2 * np.sin(g[1] / 45)) + 0.7 * np.sin(g[0] / 8.3 + 1.7 * np.sin(g[1] / 29 + 1)) + 0.5 * np.sin((g[0] + g[1]) / 23)) / 2.2
    pl = pl * (0.45 + 0.55 * np.abs(np.sin(g[0] / 92)))
    base = np.array(L.dif.crop((x, y, x + w, y + h)), float) * (1 + 0.22 * pl[..., None])
    L.dif.paste(Image.fromarray(base.clip(0, 255).astype(np.uint8)), (x, y))
    L.rel.paste(Image.fromarray((128 + 46 * pl).clip(0, 255).astype(np.uint8)), (x, y))
    for k in (0.25, 0.75):
        L.d.line((x + w * k, y, x + w * k, y + h), fill=(22, 27, 22), width=3)
    # Linterna, placas del arco, reloj del costado y pedestal.
    x, y, w, h = PIX['linterna']
    t = Image.new('RGB', (h, w), (40, 41, 43))
    ImageDraw.Draw(t).text((h / 2, w / 2), 'LIGHT', font=_letra(54), fill=(226, 228, 224), anchor='mm')
    L.dif.paste(t.rotate(90, expand=True), (x, y))
    x, y, w, h = PIX['placa']
    for k, t in enumerate(('INBD|STA 4', 'INBD|STA 1')):
        a = x + 8 + k * (w // 2)
        L.rect((a, y + 10, a + w // 2 - 16, y + h - 10), (34, 34, 36), 50, 150, (90, 90, 90))
        for j, p in enumerate(t.split('|')):
            L.txt((a + w // 4 - 8, y + 34 + 32 * j), p, 24, (226, 228, 224))
    x, y, w, h = PIX['reloj']
    _reloj(L, (x + w / 2, y + h / 2), w // 2 - 4, 'HOURS', 12, .3)
    x, y, w, h = PIX['pedestal']
    for cx, cy, t, n, ag in ((0.27, 0.16, 'NOZZLE', 4, .2), (0.73, 0.16, 'PRESS', 5, .6)):
        _reloj(L, (x + w * cx, y + h * cy), 48, t, n, ag)
    for f in range(5):
        for s_, t in ((0.22, ('FLOOD', 'INST', 'CONS', 'FORM', 'NAV')[f]), (0.78, ('PITOT', 'DE-ICE', 'WATER', 'JPTL', 'EFC')[f])):
            cy = y + h * (0.40 + 0.115 * f)
            L.rect((x + w * s_ - 38, cy - 14, x + w * s_ + 38, cy + 14), (32, 32, 34), 44, 145, (6, 6, 6))
            L.txt((x + w * s_, cy), t, 18, (220, 222, 218))
    # En el juego la cabina queda casi siempre a contraluz: se aclaran los tonos oscuros para que se lea.
    out = L.dif.point(lambda v: int(round(255 * (v / 255) ** 0.80)))
    for n, f in (('mfd_i', _radar), ('mfd_d', _reticula)):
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
    # Relieve y brillo a la mitad: la memoria que el juego reserva a cada avión en el hangar es justa.
    t[1:] = [np.array(Image.fromarray(q).resize((TAM // 2, TAM // 2), Image.BOX)) for q in t[1:]]
    extra = [(H_CABINA[0], 0, t[0]), (H_CABINA[1], 2, t[1]), (H_CABINA[2], 0, t[2])]
    resumen = f'cabina propia: puesto {len(g["puesto"].tris)} triángulos, cúpula {len(cup.tris)}'
    return nw.reconstruir(nd, nuevos), mate, extra, resumen
