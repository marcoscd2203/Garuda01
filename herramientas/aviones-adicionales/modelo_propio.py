"""Modelo propio del AV-8B Harrier II: geometría generada por código, sin recursos de ningún otro juego.

Parte de las medidas públicas del AV-8B (largo 14,12 m, envergadura 9,25 m, alto 3,55 m) y de las charnelas
y huecos que usa harrier.montar (flaps, alerones, estabilizadores, timón, toberas, pozos del tren). Todo en
ejes de AC6: x hacia el ala izquierda, y arriba, z hacia el morro.

avion() devuelve el cuerpo (una malla con todas las piezas y sus UV en un atlas propio), el grupo de cada
vértice (dom, índices en nombres), la cúpula y las zonas del atlas para pintar la textura.
"""
from dataclasses import dataclass, field

import numpy as np

import ndxr_escribir as nw
import piezas as pz

# ------------------------------------------------------------------ medidas de referencia

ALA_Y = lambda x: 0.77 - 0.175 * x                       # noqa: E731  plano medio del ala (anhedral)
ALA_LE = lambda x: np.where(x < 1.2, 3.2 + (1.2 - x) * 0.5, 3.2 - 0.718 * (x - 1.2))   # noqa: E731
ALA_TE = lambda x: 0.20 - 0.075 * (x - 0.8)              # noqa: E731
ALA_PUNTA = 4.565
FLAP = (np.array([0.942, 0.609, 1.443]), np.array([2.442, 0.369, 0.919]))
ALERON = (np.array([2.659, 0.322, 0.758]), np.array([4.164, 0.031, 0.28]))
COLA_Y = lambda x: 0.586 - 0.2974 * x                    # noqa: E731
COLA_LE = lambda x: -2.46 - 0.676 * (x - 0.07)           # noqa: E731
COLA_TE = lambda x: -4.20 - 0.03 * x                     # noqa: E731
DERIVA_PUNTA = 2.80
DERIVA_LE = lambda y: (-2.17 - 0.680 * (y - 0.75) + 0.62 * np.exp(-np.clip(y - 0.70, 0, 9) / 0.20)      # noqa: E731
                       - 0.36 * np.clip((y - 2.28) / 0.52, 0, 1) ** 2.4)
DERIVA_TE = lambda y: -4.16 + 0.02 * (y - 0.7)           # noqa: E731
TIMON = lambda y: -3.707 - 0.247 * (y - 1.527)           # noqa: E731  charnela del timón (z en cada altura)
APOYO_X = 2.53
PILONES = {1.88: (-0.14, 1.98), 2.55: (-0.17, 2.24), 3.19: (-0.36, 1.63), 3.94: (-0.22, 1.14)}

# Fuselaje: z, techo, suelo, medio ancho, exponente de la superelipse.
FUSELAJE = np.array([
    [9.10, 0.000, -0.080, 0.030, 2.0],
    [9.07, 0.060, -0.150, 0.100, 2.0],
    [8.97, 0.125, -0.215, 0.172, 2.0],
    [8.70, 0.215, -0.290, 0.258, 2.05],
    [8.35, 0.300, -0.350, 0.326, 2.1],
    [7.95, 0.395, -0.395, 0.382, 2.2],
    [7.45, 0.500, -0.430, 0.425, 2.35],
    [6.95, 0.550, -0.460, 0.455, 2.45],
    [6.45, 0.570, -0.490, 0.480, 2.5],
    [5.95, 0.590, -0.525, 0.510, 2.5],
    [5.45, 0.655, -0.560, 0.545, 2.5],
    [4.95, 0.905, -0.600, 0.590, 2.45],
    [4.45, 1.020, -0.630, 0.650, 2.4],
    [3.95, 1.065, -0.650, 0.710, 2.4],
    [3.30, 1.065, -0.660, 0.745, 2.4],
    [2.50, 1.030, -0.660, 0.740, 2.4],
    [1.50, 0.985, -0.665, 0.700, 2.45],
    [0.50, 0.945, -0.675, 0.640, 2.45],
    [-0.50, 0.900, -0.635, 0.585, 2.4],
    [-1.50, 0.855, -0.540, 0.510, 2.4],
    [-2.00, 0.825, -0.440, 0.455, 2.35],
    [-2.60, 0.795, -0.250, 0.380, 2.3],
    [-3.30, 0.755, -0.030, 0.295, 2.2],
    [-4.00, 0.710, 0.160, 0.215, 2.1],
    [-4.45, 0.675, 0.255, 0.165, 2.0],
    [-4.75, 0.645, 0.320, 0.135, 2.0],
    [-4.87, 0.615, 0.365, 0.108, 2.0],
    [-4.90, 0.500, 0.480, 0.004, 2.0]])
# Panza: entre las tomas y hasta detrás de las toberas el cuerpo es ancho y de fondo plano (z, ensanche de la mitad de
# abajo, exponente de abajo), como en las capturas de referencia.
PANZA = np.array([
    [9.10, 0.0, 2.0], [7.45, 0.0, 2.4], [5.45, 0.0, 2.6], [5.20, 0.04, 2.8], [4.90, 0.17, 3.2], [4.45, 0.27, 3.5], [3.80, 0.25, 3.6],
    [3.20, 0.15, 3.6], [2.50, 0.07, 3.5], [1.50, 0.06, 3.4], [0.60, 0.05, 3.2], [-0.30, 0.02, 2.8], [-1.50, 0.0, 2.5], [-4.90, 0.0, 2.0]])
HUNDIDO = (0.335, 1.66, 3.72, 0.055)  # panel hundido entre las góndolas: medio ancho, z, z, fondo
# Carlinga (z, techo, medio ancho), con la forma de las capturas de referencia: parabrisas casi recto que sale de una base
# ancha sobre el morro, lo más alto justo detrás del arco y una cola que se afina y baja hasta el lomo.
CUPULA = np.array([
    [7.34, 0.520, 0.235],
    [7.20, 0.630, 0.290],
    [7.00, 0.785, 0.338],
    [6.80, 0.935, 0.370],
    [6.56, 1.105, 0.395],
    [6.35, 1.190, 0.406],
    [6.10, 1.228, 0.410],
    [5.85, 1.228, 0.406],
    [5.55, 1.195, 0.388],
    [5.25, 1.135, 0.350],
    [4.95, 1.062, 0.285],
    [4.72, 1.012, 0.190]])
CUPULA_LADO, CUPULA_TECHO = 2.0, 2.35                 # exponentes de la sección: costados que caen hacia dentro, techo algo plano
PARABRISAS = 6.56                 # arco del parabrisas (z): delante va el cristal blindado
# Hueco de la cabina en el lomo (lo tapa la cúpula, que es algo mayor).
HUECO = (0.37, 6.25, 1.02)


# ------------------------------------------------------------------ utilidades

def suave(tabla, t):
    """Catmull-Rom de cada columna de la tabla (fila = estación ordenada por la primera columna) en t."""
    k = np.asarray(tabla, float)
    if k[0, 0] > k[-1, 0]:
        k = k[::-1]
    x = k[:, 0]
    t = np.atleast_1d(np.asarray(t, float))
    i = np.clip(np.searchsorted(x, t) - 1, 0, len(x) - 2)
    f = (t - x[i]) / (x[i + 1] - x[i])
    p0, p1, p2, p3 = (k[np.clip(i + d, 0, len(x) - 1)] for d in (-1, 0, 1, 2))
    # Tangentes con el paso real (las estaciones no están igual de separadas).
    h = (x[i + 1] - x[i])[:, None]
    m1 = (p2 - p0) / np.maximum((x[np.clip(i + 1, 0, len(x) - 1)] - x[np.clip(i - 1, 0, len(x) - 1)])[:, None], 1e-9) * h
    m2 = (p3 - p1) / np.maximum((x[np.clip(i + 2, 0, len(x) - 1)] - x[i])[:, None], 1e-9) * h
    f = f[:, None]
    f2, f3 = f * f, f * f * f
    return (2 * f3 - 3 * f2 + 1) * p1 + (f3 - 2 * f2 + f) * m1 + (-2 * f3 + 3 * f2) * p2 + (f3 - f2) * m2


def rejilla(P, normales=None):
    """Malla de una rejilla de puntos P[estación, anillo] (el anillo repite el primer punto al final).
    Normales: media de las caras de cada vértice (los puntos repetidos hacen aristas vivas); se orientan hacia
    fuera del conjunto. UV locales 0..1 (u por estaciones, v por el anillo) y tamaño (largo, perímetro) en m."""
    P = np.asarray(P, float)
    n, m, _ = P.shape
    idx = np.arange(n * m).reshape(n, m)
    a, b, c, d = idx[:-1, :-1], idx[1:, :-1], idx[1:, 1:], idx[:-1, 1:]
    tris = np.concatenate([np.stack([a, b, c], -1).reshape(-1, 3), np.stack([a, c, d], -1).reshape(-1, 3)])
    pos = P.reshape(-1, 3)
    cara = np.cross(pos[tris[:, 1]] - pos[tris[:, 0]], pos[tris[:, 2]] - pos[tris[:, 0]])
    centro = pos.mean(0)
    if (cara * (pos[tris].mean(1) - centro)).sum() < 0:
        cara = -cara
    nrm = np.zeros_like(pos)
    for k in range(3):
        np.add.at(nrm, tris[:, k], cara)
    cero = np.linalg.norm(nrm, axis=1) < 1e-12
    if cero.any():
        nrm[cero] = (pos[cero] - centro)
    if normales is not None:
        nrm = normales(pos, nrm)
    # UV: u por la distancia media entre estaciones, v por el anillo de la estación más larga.
    du = np.linalg.norm(np.diff(P, axis=0), axis=2).mean(1)
    u = np.concatenate([[0], np.cumsum(du)])
    dv = np.linalg.norm(np.diff(P, axis=1), axis=2)
    fila = dv.sum(1).argmax()
    v = np.concatenate([[0], np.cumsum(dv[fila])])
    L, C = max(u[-1], 1e-3), max(v[-1], 1e-3)
    U, V = np.meshgrid(u / L, v / C, indexing='ij')
    uv = np.stack([U.reshape(-1), V.reshape(-1)], 1)
    malla = pz.hacer(pos, nrm, uv, tris)
    return malla, (L, C)


def tapa(anillo, normal):
    """Abanico que cierra un anillo (casi plano) con la normal dada; UV a un punto (zona lisa)."""
    a = np.asarray(anillo, float)[:-1]
    c = a.mean(0)
    pos = np.concatenate([[c], a])
    k = np.arange(len(a))
    tris = np.stack([0 * k, 1 + k, 1 + (k + 1) % len(a)], 1)
    return pz.hacer(pos, np.tile(normal, (len(pos), 1)), np.full((len(pos), 2), 0.5), tris)


def naca(s, t):
    """Medio espesor (fracción de cuerda) de un perfil de espesor relativo t en la fracción de cuerda s."""
    s = np.clip(s, 0, 1)
    return 5 * t * (0.2969 * np.sqrt(s) - 0.126 * s - 0.3516 * s ** 2 + 0.2843 * s ** 3 - 0.1036 * s ** 4)


def anillo_perfil(s0, s1, t, n=18, abajo=0.85):
    """Perfil cerrado entre las fracciones s0 y s1 de la cuerda: lista de (s, h) en fracciones de cuerda.
    Con s0 = 0 el borde de ataque es redondo; las otras esquinas son vivas (puntos repetidos)."""
    s = s0 + (s1 - s0) * (1 - np.cos(np.linspace(0, np.pi, n))) / 2
    arr = [(q, naca(q, t)) for q in s[::-1]]                 # de s1 a s0 por arriba
    aba = [(q, -naca(q, t) * abajo) for q in s]               # de s0 a s1 por abajo
    if s0 <= 0:
        ani = arr + aba[1:]
    else:
        ani = arr + [arr[-1], aba[0]] + aba
    return ani + [aba[-1], arr[0]]


def superficie(tramos, le, te, medio, t, s0=lambda e: 0.0, s1=lambda e: 1.0, vertical=False, n=18,
               tapas=True, abajo=0.85):
    """Superficie con perfil a lo largo de las estaciones `tramos` (x de un ala o y de una deriva).
    le/te: z de los bordes; medio: y del plano medio (o x si es vertical); t: espesor relativo; s0/s1: parte de
    la cuerda. Devuelve [(malla, tamaño)] con las tapas de los extremos."""
    filas = []
    for e in tramos:
        a, b = float(le(e)), float(te(e))
        c = a - b
        ani = anillo_perfil(float(s0(e)), float(s1(e)), float(t(e)) if callable(t) else t, n, abajo)
        fila = []
        for s, h in ani:
            z = a - s * c
            if vertical:
                fila.append((float(medio(e)) + h * c, e, z))
            else:
                fila.append((e, float(medio(e)) + h * c, z))
        filas.append(fila)
    P = np.array(filas)
    out = [rejilla(P)]
    if tapas:
        eje = 1 if vertical else 0
        for k, sg in ((0, -1), (-1, 1)):
            nrm = np.zeros(3)
            nrm[eje] = sg if tramos[-1] > tramos[0] else -sg
            out.append((tapa(P[k], nrm), None))
    return out


def tramos(a, b, paso=0.12):
    return np.linspace(a, b, max(2, int(np.ceil(abs(b - a) / paso)) + 1))


def fraccion(le, te, linea):
    """Fracción de cuerda de una charnela (recta entre dos puntos 3D) en cada estación x."""
    p, q = linea

    def f(x):
        z = p[2] + (q[2] - p[2]) * (x - p[0]) / (q[0] - p[0])
        return float((le(x) - z) / (le(x) - te(x)))
    return f


def conducto(filas, lados=40):
    """Toma o tobera abierta: filas (z, cx, cy, a, b) de elipses; la primera va por dentro y la rejilla da la
    vuelta por el labio hacia fuera. Devuelve (malla, tamaño)."""
    ang = np.linspace(-np.pi / 2, 3 * np.pi / 2, lados + 1)
    P = [np.stack([cx + a * np.cos(ang), cy + b * np.sin(ang), np.full_like(ang, z)], 1) for z, cx, cy, a, b in filas]
    return rejilla(np.array(P))


def elipse(c, a, b, normal, lados=40):
    """Disco elíptico en el plano xy con la normal ±z, UV 0..1 de su caja."""
    ang = np.linspace(0, 2 * np.pi, lados + 1)[:-1]
    c = np.asarray(c, float)
    pos = np.concatenate([[c], c + np.stack([a * np.cos(ang), b * np.sin(ang), 0 * ang], 1)])
    uv = np.concatenate([[[0.5, 0.5]], np.stack([0.5 + 0.5 * np.cos(ang), 0.5 - 0.5 * np.sin(ang)], 1)])
    k = np.arange(lados)
    return pz.hacer(pos, np.tile(normal, (len(pos), 1)), uv, np.stack([0 * k, 1 + k, 1 + (k + 1) % lados], 1))


# ------------------------------------------------------------------ atlas

@dataclass
class Parte:
    nombre: str          # zona del atlas (para pintar)
    grupo: str           # grupo de montar (Flaps_L, Rudder…)
    malla: nw.Malla
    tam: tuple = None    # (ancho, alto) en metros de sus UV locales; None = zona lisa


def empaquetar(partes, margen=0.004):
    """Coloca las UV locales de cada parte en un atlas por estantes con la misma densidad en todas.
    Las partes sin tamaño van a un cuadrito liso. Devuelve {nombre: (x, y, w, h)}."""
    con = [p for p in partes if p.tam is not None]
    orden = sorted(con, key=lambda p: -min(p.tam))
    giros = {id(p): p.tam[1] > p.tam[0] for p in con}
    dims = {id(p): (max(p.tam), min(p.tam)) for p in con}

    def colocar(esc):
        x = y = alto = 0.0
        pos = {}
        for p in orden:
            w, h = dims[id(p)][0] * esc, dims[id(p)][1] * esc
            if x + w > 1:
                x, y, alto = 0.0, y + alto + margen, 0.0
            pos[id(p)] = (x, y, w, h)
            x += w + margen
            alto = max(alto, h)
        return pos, y + alto

    lo, hi = 0.0, 1.0
    for _ in range(40):
        mid = (lo + hi) / 2
        _, fin = colocar(mid)
        (lo, hi) = (mid, hi) if fin <= 0.97 else (lo, mid)
    pos, fin = colocar(lo)
    liso = (1 - 0.02, fin + margen if fin + 0.02 + margen < 1 else 0.98, 0.016, 0.016)
    zonas = {'liso': liso}
    for p in partes:
        uv = p.malla.uv
        if p.tam is None:
            nuevo = np.tile([liso[0] + liso[2] / 2, liso[1] + liso[3] / 2], (len(uv), 1))
            zonas.setdefault(p.nombre, liso)
        else:
            x, y, w, h = pos[id(p)]
            q = uv[:, ::-1] if giros[id(p)] else uv
            nuevo = np.stack([x + q[:, 0] * w, y + q[:, 1] * h], 1)
            zonas[p.nombre] = (x, y, w, h)
        p.malla = nw.Malla(p.malla.pos, p.malla.nrm, p.malla.tan, p.malla.bit, nuevo, p.malla.tris)
    return zonas


# ------------------------------------------------------------------ piezas

def lomo_y(z, x):
    """Altura del fuselaje (parte de arriba) en la estación z a la distancia x del eje."""
    _, arr, aba, hw, p = suave(FUSELAJE, np.array([z]))[0]
    yc = aba + 0.45 * (arr - aba)
    u = np.clip(np.abs(x) / hw, 0, 1)
    return yc + (arr - yc) * (1 - u ** p) ** (1 / p)


def cupula():
    """Carlinga: arcos de superelipse apoyados en el lomo, del parabrisas a la cola afinada."""
    zs = np.linspace(CUPULA[0, 0], CUPULA[-1, 0], 44)
    k = suave(CUPULA, zs)
    ang = np.linspace(0, np.pi, 33)
    filas = []
    for z, arr, hw in k:
        base = float(lomo_y(z, hw)) - 0.03
        c, s_ = np.cos(ang), np.sin(ang)
        x = hw * np.sign(c) * np.abs(c) ** (2 / CUPULA_LADO)
        y = base + max(arr - base, 0.02) * np.abs(s_) ** (2 / CUPULA_TECHO)
        filas.append(np.stack([x, y, np.full_like(x, z)], 1))
    m, _ = rejilla(np.array(filas))
    return m


def fuselaje():
    zs = np.concatenate([9.10 - 1.1 * np.linspace(0, 1, 26) ** 1.6, np.linspace(7.95, -4.80, 136), np.linspace(-4.84, -4.90, 4)])
    k = suave(FUSELAJE, zs)
    lados = 76
    ang = np.linspace(-np.pi / 2, 3 * np.pi / 2, lados + 1)        # costura por debajo
    filas = []
    ensanche, pa = np.interp(zs, PANZA[::-1, 0], PANZA[::-1, 1]), np.interp(zs, PANZA[::-1, 0], PANZA[::-1, 2])
    medio, z0, z1, fondo = HUNDIDO
    for z, (_, arr, aba, hw, p), e, q in zip(zs, k, ensanche, pa):
        yc = aba + 0.45 * (arr - aba)
        c, s = np.cos(ang), np.sin(ang)
        t = np.clip(-s / 0.75, 0, 1)
        t = t * t * (3 - 2 * t)
        ps = np.where(s > 0, p, p + (q - p) * t)
        x = (hw + e * t) * np.sign(c) * np.abs(c) ** (2 / ps)
        y = yc + np.where(s > 0, arr - yc, yc - aba) * np.sign(s) * np.abs(s) ** (2 / ps)
        dentro = np.clip((medio - np.abs(x)) / 0.05, 0, 1) * np.clip((z - z0) / 0.06, 0, 1) * np.clip((z1 - z) / 0.25, 0, 1)
        y = y + fondo * dentro * (s < 0)
        filas.append(np.stack([x, y, np.full_like(x, z)], 1))
    m, tam = rejilla(np.array(filas))
    # Hueco de la cabina: fuera los triángulos del lomo que tapa la cúpula.
    a, zc, b = HUECO
    planos = []
    for q in np.arange(24) * 2 * np.pi / 24:
        n = np.array([np.cos(q), 0, np.sin(q)])
        planos.append((tuple(-n), -(zc * n[2] + np.hypot(a * n[0], b * n[2]))))
    _, resto = pz.recortar(m, planos, lambda t: t.pos[t.tris][:, :, 1].mean(1) > 0.3)
    return resto, tam


def cabina_interior():
    """Bañera de la cabina (paredes y suelo vistos por dentro): zona lisa oscura. Las paredes llegan al borde del
    hueco del lomo. El tablero y su visera van con las piezas mecánicas (harrier.tablero)."""
    a, zc, b = HUECO
    ang = np.linspace(0, 2 * np.pi, 49)
    x_, z_ = a * 1.015 * np.cos(ang), zc + b * 1.015 * np.sin(ang)
    borde = np.array([float(lomo_y(w, u)) for u, w in zip(x_, z_)])
    filas = [np.stack([x_, y, z_], 1) for y in (borde, np.full_like(ang, 0.05))]
    m, _ = rejilla(np.array(filas), normales=lambda p, n: -(p - [0, p[:, 1].mean(), zc]) * [1, 0, 1])
    suelo = elipse((0, 0, 0), a, b, (0, 0, 1))
    suelo = pz.mover(suelo, pz.giro((1, 0, 0), -90), d=(0, 0.06, zc))
    return [m, suelo]


# Tomas: boca a la altura del final de la cúpula, en diagonal (el labio de fuera, más atrás que el de arriba).
# 15/12/2026 (fotos del usuario: AV-8B de los Marines): más angostas y pegadas al fuselaje (el borde de dentro queda
# donde estaba, el de fuera entra un 28 %), un poco más bajas y con el labio más grueso y redondeado.
TOMA_ANCHO, TOMA_ALTO, TOMA_LABIO = 0.72, 0.93, (0.88, 0.92)   # escala del ancho y del alto; conducto dentro del labio
TOMA_DENTRO = 0.795 - 0.62 * 0.490                 # |x| del borde de dentro (pegado al fuselaje), el de antes
TOMA_Z, TOMA_C = 5.46, (TOMA_DENTRO + 0.62 * 0.490 * TOMA_ANCHO, 0.17)   # labio (z) y centro de la boca (|x|, y)
TOMA_FUERA = TOMA_C[0] + 0.490 * TOMA_ANCHO        # |x| del borde de fuera


def tomas():
    """Tomas de aire a los lados de la cabina, como las capturas de frente del 14/12 (noche): boca en «D» alta, con el lado
    del fuselaje casi recto y el de fuera lleno, labio fino y conducto casi tan ancho como la boca, que se pierde enseguida
    en la sombra (textura_propia lo oscurece hasta el negro y el fondo lo tapa). Antes el labio era grueso y redondo."""
    filas = [(3.95, 0.735, 0.16, 0.400, 0.470), (4.60, 0.760, 0.165, 0.440, 0.520), (5.20, 0.790, 0.17, 0.468, 0.553),
             (5.40, 0.795, 0.17, 0.478, 0.563), (5.46, 0.795, 0.17, 0.490, 0.575), (5.43, 0.795, 0.17, 0.504, 0.589),
             (5.30, 0.794, 0.17, 0.511, 0.597), (5.00, 0.788, 0.167, 0.514, 0.601), (4.60, 0.768, 0.158, 0.511, 0.600),
             (4.20, 0.728, 0.143, 0.503, 0.592), (3.70, 0.676, 0.122, 0.463, 0.558), (3.20, 0.612, 0.100, 0.412, 0.514),
             (2.70, 0.545, 0.08, 0.350, 0.460), (2.20, 0.480, 0.06, 0.280, 0.400), (1.70, 0.420, 0.05, 0.200, 0.330)]
    # Más angostas: cada fila conserva su borde de dentro y se estrecha hacia fuera; el conducto (las cuatro primeras
    # filas, dentro del labio) se estrecha algo más, y así el labio queda más grueso.
    nuevas = []
    for k, (z, cx, cy, a, b) in enumerate(filas):
        ea, eb = (TOMA_ANCHO * TOMA_LABIO[0], TOMA_ALTO * TOMA_LABIO[1]) if k < 4 else (TOMA_ANCHO, TOMA_ALTO)
        if k == 4:                                   # el labio: entre el conducto y el carenado, redondeado
            ea, eb = TOMA_ANCHO * 0.96, TOMA_ALTO * 0.97
        nuevas.append((z, cx - 0.62 * a + 0.62 * a * ea, cy, a * ea, b * eb))
    filas = nuevas
    ang = np.linspace(-np.pi / 2, 3 * np.pi / 2, 57)
    c, sn = np.cos(ang), np.sin(ang)
    out = []
    for s in (1, -1):
        P = []
        for z, cx, cy, a, b in filas:
            # «D»: hacia el fuselaje (s·cos < 0) la boca se aplana; hacia fuera, superelipse más llena.
            fuera_c = np.sign(c) * np.abs(c) ** 0.8
            dx = np.where(s * c < 0, 0.62 * c, fuera_c)
            x, y = s * cx + a * dx, cy + b * np.sign(sn) * np.abs(sn) ** 0.9
            # Diagonal: lo de fuera se retrasa cerca del labio y nada atrás.
            fuera = np.clip((np.abs(x) - TOMA_DENTRO - 0.03) / (TOMA_FUERA - TOMA_DENTRO), 0, 1)
            P.append(np.stack([x, y, z - 0.30 * fuera * np.clip((z - 4.2) / 1.1, 0, 1)], 1))
        m, tam = rejilla(np.array(P))
        out.append((s, m, tam, elipse((s * (TOMA_DENTRO + 0.62 * 0.345 * TOMA_ANCHO * TOMA_LABIO[0] + 0.02), 0.16, 3.97),
                                         0.345 * TOMA_ANCHO * TOMA_LABIO[0], 0.475 * TOMA_ALTO * TOMA_LABIO[1], (0, 0, 1))))   # fondo: tapa la «D» del conducto
    return out


def tobera(cx, cy, cz, r, x0, x1, z_fin, a, b):
    """Tobera Pegasus de un lado: anillo del cojinete, codo que sale del costado (eje x, sobre el que gira) y dobla hacia
    atrás, y boca con dos álabes. Al girar el codo apunta hacia abajo, como el de verdad."""
    cojinete = pz.revolucion((x0, cy, cz), (x0 + 0.10, cy, cz), [(0, r * 0.9), (0, r * 1.16), (0.55, r * 1.16), (1, r * 1.04), (1, r * 0.8)], (0, 0, 1, 1), 32)
    R = cx - x0 - 0.02
    ang = np.linspace(0, 2 * np.pi, 33)
    filas = []

    def anillo(q, atras, ea, eb):
        c = np.array([x0 + 0.02 + R * np.sin(q), cy, cz - R * (1 - np.cos(q)) - atras])
        u = np.array([np.sin(q), 0, np.cos(q)])
        filas.append(c + ea * np.cos(ang)[:, None] * u + eb * np.sin(ang)[:, None] * np.array([0, 1.0, 0]))
    for q in np.linspace(0, np.pi / 2, 10):
        f = q / (np.pi / 2)
        anillo(q, 0.0, r * 1.02 * (1 - f) + a * 1.02 * f, r * 1.02 * (1 - f) + b * 1.04 * f)
    recto = cz - R - z_fin
    for t, e in ((0.5, 1.01), (0.93, 1.0), (1.0, 0.965), (1.0, 0.93), (0.8, 0.88), (0.2, 0.84)):
        anillo(np.pi / 2, recto * t, a * e, b * e)
    boca, tam = rejilla(np.array(filas))
    alabes = [pz.caja((cx - a * 0.85, cy + h - 0.007, z_fin + 0.015), (cx + a * 0.85, cy + h + 0.007, z_fin + 0.15), (0, 0, 1, 1))
              for h in (-b * 0.33, b * 0.33)]
    # Fondo del codo: sin él se veía el paisaje a través de la tobera.
    fondo = elipse((cx, cy, z_fin + recto * 0.75), a * 0.86, b * 0.86, (0, 0, -1), 32)
    return cojinete, (boca, tam), alabes, fondo


def gondola():
    """Góndola ventral izquierda (cañón; la otra lleva la munición): tubo angosto y alto en el borde de la panza, de frente romo y
    cola que se mete hacia el eje."""
    ang = np.linspace(np.pi / 2, 5 * np.pi / 2, 29)
    filas = []
    for z, x, a, b, y in ((3.80, 0.515, 0.004, 0.004, -0.670), (3.785, 0.515, 0.065, 0.060, -0.670), (3.72, 0.515, 0.112, 0.110, -0.672), (3.55, 0.515, 0.142, 0.152, -0.676),
                          (3.20, 0.510, 0.150, 0.170, -0.680), (2.60, 0.500, 0.146, 0.165, -0.680), (2.10, 0.482, 0.136, 0.152, -0.678), (1.75, 0.450, 0.122, 0.132, -0.674),
                          (1.48, 0.405, 0.100, 0.106, -0.668), (1.28, 0.365, 0.066, 0.068, -0.662), (1.20, 0.350, 0.004, 0.004, -0.660)):
        c, s_ = np.cos(ang), np.sin(ang)
        filas.append(np.stack([x + a * np.sign(c) * np.abs(c) ** (2 / 2.5), y + b * np.sign(s_) * np.abs(s_) ** (2 / 2.5), np.full_like(c, z)], 1))
    return rejilla(suavizar_filas(np.array(filas), 4))[0]


def detalles_panza():
    """Travesaño entre las colas de las góndolas y el bulto de la rueda de morro."""
    ang = np.linspace(0, 2 * np.pi, 25)
    filas = []
    for x, f in ((-0.43, 0.02), (-0.42, 0.7), (-0.38, 1.0), (0.0, 1.0), (0.38, 1.0), (0.42, 0.7), (0.43, 0.02)):
        filas.append(np.stack([np.full_like(ang, x), -0.665 + 0.062 * f * np.sin(ang), 1.60 + 0.10 * f * np.cos(ang)], 1))
    barra = rejilla(np.array(filas))
    bulto = pz.elipsoide((0, -0.612, 4.56), (0.30, 0.062, 0.19), (0, 0, 1, 1), n=(28, 12))
    return barra, (bulto, (0.9, 0.4))


def suavizar_filas(F, n=5):
    """Más estaciones entre las dadas (spline por z) para que la pieza no se vea facetada."""
    z = F[:, 0, 2]
    t = np.concatenate([np.linspace(a, b, n, endpoint=False) for a, b in zip(z[:-1], z[1:])] + [z[-1:]])
    k = suave(np.concatenate([z[:, None], F[:, :, :2].reshape(len(F), -1)], 1), t)
    xy = k[:, 1:].reshape(len(t), F.shape[1], 2)
    return np.concatenate([xy, np.broadcast_to(t[:, None, None], xy.shape[:2] + (1,))], 2)


def sensor_morro():
    """Visor infrarrojo sobre el morro: lomo bajo con la ventana plana delante."""
    ang = np.linspace(0, np.pi, 21)
    filas = []
    for z, a, h in ((8.80, 0.004, 0.0), (8.79, 0.095, 0.070), (8.74, 0.118, 0.105), (8.50, 0.130, 0.120), (8.20, 0.126, 0.100), (7.90, 0.100, 0.062), (7.55, 0.050, 0.012)):
        base = float(lomo_y(z, a)) - 0.03
        c, s_ = np.cos(ang), np.sin(ang)
        filas.append(np.stack([a * np.sign(c) * np.abs(c) ** 0.75, base + (h + 0.03) * np.abs(s_) ** 0.75, np.full_like(c, z)], 1))
    return rejilla(np.array(filas))


def carenado(x):
    """Tubo del apoyo de ala: fino, de debajo del ala a detrás del borde de salida; la rueda recogida asoma por la cola."""
    return pz.revolucion((x, 0.055, -0.60), (x, 0.11, 1.75),
                         [(0, 0), (0, 0.092), (0.012, 0.108), (0.10, 0.118), (0.45, 0.122), (0.70, 0.112), (0.88, 0.078), (0.97, 0.034), (1, 0.008), (1, 0)],
                         (0, 0, 1, 1), 28)


def marco_cupula():
    """Arco del parabrisas, marco trasero y cerco de la cúpula, pegados al cristal por fuera."""
    ms = []
    ang = np.linspace(0, np.pi, 33)
    for z, r in ((PARABRISAS, 0.027), (PARABRISAS - 0.045, 0.020), (5.02, 0.013)):
        k = suave(CUPULA, np.array([z]))[0]
        base = float(lomo_y(z, k[2])) - 0.03
        c, s_ = np.cos(ang), np.sin(ang)
        p = np.stack([k[2] * np.sign(c) * np.abs(c) ** (2 / CUPULA_LADO), base + (k[1] - base) * np.abs(s_) ** (2 / CUPULA_TECHO), np.full_like(c, z)], 1)
        ms += [pz.tubo(a, b, r, (0, 0, 1, 1), lados=8) for a, b in zip(p[:-1], p[1:])]
    zs = np.linspace(7.33, 4.74, 40)
    k = suave(CUPULA, zs)
    for s in (1, -1):
        p = [np.array([s * hw * 1.005, float(lomo_y(z, hw)) + 0.006, z]) for z, (_, _, hw) in zip(zs, k)]
        ms += [pz.tubo(a, b, 0.019, (0, 0, 1, 1), lados=8) for a, b in zip(p[:-1], p[1:])]
    return pz.unir(*ms)


def lerx():
    """Extensión del borde de ataque en la raíz (LERX): lámina curva delante del ala, sobre la tobera fría."""
    filas = []
    for z in np.linspace(4.25, 2.9, 16):
        f = (4.25 - z) / 1.35
        x0, x1 = 0.50, 0.50 + 0.72 * np.sin(min(f, 1.0) * np.pi / 2) ** 1.5 + 0.02
        g = 0.012 + 0.030 * f
        y = lambda x: float(ALA_Y(x)) - 0.02                                     # noqa: E731
        filas.append([(x0, y(x0) + g, z), ((x0 + x1) / 2, y((x0 + x1) / 2) + g, z), (x1, y(x1), z), (x1, y(x1), z),
                      ((x0 + x1) / 2, y((x0 + x1) / 2) - g, z), (x0, y(x0) - g, z), (x0, y(x0) + g, z)])
    return rejilla(np.array(filas))


def lengua(le, te, s_char, tramos_, medio, vertical=False):
    """Chapa oscura dentro de la ranura de una superficie móvil: tapa la luz que pasaría entre las dos."""
    filas = []
    for e in tramos_:
        a, c = float(le(e)), float(le(e) - te(e))
        z0, z1 = a - (s_char(e) - 0.03) * c, a - (s_char(e) + 0.05) * c
        m = float(medio(e))
        filas.append([(m, e, z0), (m, e, z1)] if vertical else [(e, m, z0), (e, m, z1)])
    arr, _ = rejilla(np.array(filas))
    return pz.unir(arr, nw.Malla(arr.pos, -arr.nrm, arr.tan, arr.bit, arr.uv, arr.tris[:, ::-1]))


def riel(x, y_min, z_med):
    """Lanzador bajo el pilón: viga con punta y cola en pico, los ganchos y los brazos que sujetan el arma a los lados."""
    y = y_min - 0.035
    ms = [pz.caja((x - 0.052, y - 0.030, z_med - 0.60), (x + 0.052, y + 0.050, z_med + 0.62), (0, 0, 1, 1)),
          pz.revolucion((x, y + 0.010, z_med + 0.62), (x, y + 0.010, z_med + 0.82), [(0, 0), (0, 0.052), (0.5, 0.038), (1, 0.005), (1, 0)], (0, 0, 1, 1), 14),
          pz.revolucion((x, y + 0.010, z_med - 0.60), (x, y + 0.010, z_med - 0.76), [(0, 0), (0, 0.050), (0.6, 0.032), (1, 0.005), (1, 0)], (0, 0, 1, 1), 14)]
    for d in (-0.35, 0.35):
        ms.append(pz.caja((x - 0.024, y - 0.050, z_med + d - 0.04), (x + 0.024, y - 0.028, z_med + d + 0.04), (0, 0, 1, 1)))
        for s in (1, -1):
            ms.append(pz.tubo((x + s * 0.045, y + 0.005, z_med + d * 0.6), (x + s * 0.105, y - 0.045, z_med + d * 0.6), 0.013, (0, 0, 1, 1), lados=8))
            ms.append(pz.tubo((x + s * 0.105, y - 0.030, z_med + d * 0.6), (x + s * 0.105, y - 0.066, z_med + d * 0.6), 0.020, (0, 0, 1, 1), lados=8))
    return pz.unir(*ms)


def aleta(p0, p1, alto, inclina, grosor=0.018):
    """Antena de hoja o aleta: base de p0 (delante) a p1 (detrás), con la punta más corta y retrasada."""
    p0, p1, n = np.asarray(p0, float), np.asarray(p1, float), np.asarray(alto, float)
    L = p1 - p0
    lado = np.cross(L, n)
    lado = lado / np.linalg.norm(lado) * grosor / 2
    a, b = p0 + n + L * inclina, p1 + n + L * 0.05
    m0, m1 = (p0 + p1) / 2, (a + b) / 2
    fil = [[p0, m0 + lado, p1, m0 - lado, p0], [a, m1 + lado * 0.6, b, m1 - lado * 0.6, a]]
    m, tam = rejilla(np.array(fil))
    return pz.unir(m, tapa(np.array(fil[1]), n / np.linalg.norm(n))), tam


def pilon(x, y_min, z_med):
    y0 = float(ALA_Y(x)) + 0.02
    f = lambda y: np.clip((y - y_min) / (y0 - y_min), 0, 1)                                   # noqa: E731  0 abajo, 1 en el ala
    return superficie(tramos(y0, y_min, 0.05), lambda y: z_med + 0.60 + 0.20 * f(y) ** 1.6, lambda y: z_med - 0.56 - 0.06 * f(y),
                      lambda y: x, lambda y: 0.115 - 0.015 * f(y), vertical=True, n=16, abajo=1.0)


# ------------------------------------------------------------------ avión

@dataclass
class Avion:
    cuerpo: nw.Malla
    dom: np.ndarray
    nombres: list
    cupula: nw.Malla
    zonas: dict
    partes: list = field(default_factory=list)

    def todas(self):
        return [self.cuerpo, self.cupula]


def avion() -> Avion:
    P = []

    def add(nombre, grupo, piezas_):
        for k, (m, tam) in enumerate(piezas_):
            P.append(Parte(nombre if k == 0 else f'{nombre}_tapa{k}', grupo, m, tam))

    f, tam = fuselaje()
    add('fuselaje', 'Fuselaje', [(f, tam)])
    for k, m in enumerate(cabina_interior()):
        add(f'cabina{k}', 'Fuselaje', [(m, None)])
    for s, m, tam, fondo in tomas():
        lado = 'L' if s > 0 else 'R'
        add(f'toma_{lado}', 'Tomas', [(m, tam)])
        add(f'fondo_toma_{lado}', 'Tomas', [(fondo, (0.7, 0.8))])

    # Ala izquierda (x > 0) y su espejo.
    sf = fraccion(ALA_LE, ALA_TE, FLAP)
    sa = fraccion(ALA_LE, ALA_TE, ALERON)
    esp = lambda x: 0.105 - 0.008 * x                         # noqa: E731
    def ala():
        q = []
        q.append(('ala_raiz', 'Ala', superficie(tramos(0.20, 0.942), ALA_LE, ALA_TE, ALA_Y, esp)))
        q.append(('ala_flap', 'Ala', superficie(tramos(0.942, 2.442), ALA_LE, ALA_TE, ALA_Y, esp, s1=sf)))
        q.append(('ala_medio', 'Ala', superficie(tramos(2.442, 2.659), ALA_LE, ALA_TE, ALA_Y, esp)))
        q.append(('ala_aleron', 'Ala', superficie(tramos(2.659, 4.164), ALA_LE, ALA_TE, ALA_Y, esp, s1=sa)))
        q.append(('ala_punta', 'Ala', superficie(np.concatenate([tramos(4.164, ALA_PUNTA - 0.03), [ALA_PUNTA]]),
                                                 lambda x: ALA_LE(x) - np.clip(x - 4.50, 0, 1) * 1.5,
                                                 lambda x: ALA_TE(x) + np.clip(x - 4.50, 0, 1) * 1.2, ALA_Y,
                                                 lambda x: esp(x) * (0.55 if x > ALA_PUNTA - 0.01 else 1.0))))
        q.append(('flap', 'Flaps', superficie(tramos(0.9435, 2.4405), ALA_LE, ALA_TE, ALA_Y, esp, s0=lambda x: sf(x) + 0.006)))
        q.append(('aleron', 'Aileron', superficie(tramos(2.6605, 4.1625), ALA_LE, ALA_TE, ALA_Y, esp, s0=lambda x: sa(x) + 0.006)))
        q.append(('estabilizador', 'Elevator', superficie(np.concatenate([tramos(0.07, 2.16), [2.20]]),
                                                          lambda x: COLA_LE(x) - np.clip(x - 2.12, 0, 1) * 2.5,
                                                          lambda x: COLA_TE(x) + np.clip(x - 2.12, 0, 1) * 1.5,
                                                          COLA_Y, 0.075)))
        q.append(('carenado', 'Ala', [(carenado(APOYO_X), (2 * np.pi * 0.12, 2.35))]))
        for x, (ymin, zm) in PILONES.items():
            q.append((f'pilon_{x:.2f}', 'Pilones', pilon(x, ymin, zm)))
            q.append((f'riel_{x:.2f}', 'Pilones', [(riel(x, ymin, zm), (0.24, 1.42))]))
        q.append(('lerx', 'Ala', [lerx()]))
        q.append(('lengua_flap', 'Ala', [(lengua(ALA_LE, ALA_TE, sf, tramos(0.95, 2.435), ALA_Y), None)]))
        q.append(('lengua_aleron', 'Ala', [(lengua(ALA_LE, ALA_TE, sa, tramos(2.667, 4.156), ALA_Y), None)]))
        return q
    for nombre, grupo, pzs in ala():
        add(f'{nombre}_L', f'{grupo}_L' if grupo in ('Ala', 'Flaps', 'Aileron', 'Elevator') else grupo, pzs)
        add(f'{nombre}_R', f'{grupo}_R' if grupo in ('Ala', 'Flaps', 'Aileron', 'Elevator') else grupo,
            [(pz.espejo(m), tam) for m, tam in pzs])

    # Deriva y timón.
    sr = lambda y: float((DERIVA_LE(y) - TIMON(y)) / (DERIVA_LE(y) - DERIVA_TE(y)))   # noqa: E731
    cero = lambda y: 0.0                                                               # noqa: E731
    add('deriva_base', 'Deriva', superficie(tramos(0.55, 0.71), DERIVA_LE, DERIVA_TE, cero, 0.07, vertical=True))
    add('deriva', 'Deriva', superficie(tramos(0.71, 2.23, 0.07), DERIVA_LE, DERIVA_TE, cero, 0.07, s1=sr, vertical=True))
    add('deriva_punta', 'Deriva', superficie(np.concatenate([tramos(2.23, DERIVA_PUNTA - 0.04, 0.05), [DERIVA_PUNTA - 0.015, DERIVA_PUNTA]]),
                                             DERIVA_LE, lambda y: DERIVA_TE(y) + 0.10 * np.clip((y - 2.60) / 0.20, 0, 1) ** 2, cero,
                                             lambda y: 0.075 * (0.35 if y > DERIVA_PUNTA - 0.005 else 1), vertical=True))
    add('timon', 'Rudder', superficie(tramos(0.715, 2.225), DERIVA_LE, DERIVA_TE, cero, 0.07,
                                      s0=lambda y: sr(y) + 0.006, vertical=True))

    add('lengua_timon', 'Deriva', [(lengua(DERIVA_LE, DERIVA_TE, sr, tramos(0.715, 2.225), cero, vertical=True), None)])
    # Detalles: marco de la cúpula, toma dorsal y carenado de la deriva, aletas ventrales y antenas.
    add('marco_cupula', 'Fuselaje', [(marco_cupula(), None)])
    toma_d, tam_d = conducto([(-1.42, 0, 1.00, 0.050, 0.055), (-1.22, 0, 0.99, 0.060, 0.065), (-1.20, 0, 0.99, 0.070, 0.075),
                              (-1.24, 0, 0.985, 0.078, 0.085), (-1.70, 0, 0.93, 0.080, 0.110), (-2.45, 0, 0.83, 0.050, 0.100)], 24)
    add('toma_dorsal', 'Deriva', [(toma_d, tam_d)])
    for nombre, p0, p1, alto, inc in (('ventral', (0, -0.30, -2.35), (0, 0.06, -3.45), (0, -0.40, -0.12), 0.45),
                                      ('antena_lomo', (0, 1.07, 2.35), (0, 1.05, 2.10), (0, 0.20, -0.06), 0.30),
                                      ('antena_lomo2', (0, 0.92, 0.05), (0, 0.91, -0.12), (0, 0.13, -0.03), 0.30),
                                      ('antena_panza', (0, -0.42, 7.40), (0, -0.435, 7.15), (0, -0.15, -0.05), 0.30)):
        m, t = aleta(p0, p1, alto, inc, 0.035 if nombre == 'ventral' else 0.020)
        add(nombre, 'Fuselaje', [(m, t)])
    for s, lado in ((1, 'L'), (-1, 'R')):                      # sondas en L a los lados del morro
        add(f'pitot_{lado}', 'Fuselaje', [(pz.unir(pz.tubo((s * 0.36, -0.10, 7.72), (s * 0.47, -0.16, 7.74), 0.012, (0, 0, 1, 1), 0.009, 8),
                                                   pz.tubo((s * 0.47, -0.16, 7.70), (s * 0.47, -0.16, 7.90), 0.010, (0, 0, 1, 1), 0.005, 8)), None)])
    # Veleta de guiñada delante del parabrisas.
    add('veleta', 'Fuselaje', [(pz.tubo((0, 0.50, 7.62), (0, 0.60, 7.60), 0.004, (0, 0, 1, 1), 0.003, 6), None)])

    # Toberas: delanteras (frías) y traseras (calientes), cada par en su grupo.
    for nombre, grupo, args in (('tobera_del', 'EngineFront', (1.055, 0.10, 3.51, 0.245, 0.74, 1.25, 2.98, 0.190, 0.225)),
                                ('tobera_tra', 'EngineRear', (0.855, 0.0, 1.74, 0.235, 0.55, 1.04, 1.20, 0.180, 0.215))):
        for s in (1, -1):
            lado = 'L' if s > 0 else 'R'
            tambor, boca, alabes, fondo = tobera(*args)
            fl = (lambda m: m) if s > 0 else pz.espejo
            add(f'{nombre}_tambor_{lado}', grupo, [(fl(tambor), (2 * np.pi * args[3], 0.2))])
            add(f'{nombre}_{lado}', grupo, [(fl(boca[0]), boca[1])])
            add(f'fondo_{nombre}_{lado}', grupo, [(fl(fondo), (0.3, 0.3))])
            for k, a in enumerate(alabes):
                add(f'{nombre}_alabe{k}_{lado}', grupo, [(fl(a), None)])

    for s, nombre in ((1, 'canon'), (-1, 'municion')):
        add(f'gondola_{nombre}', 'Gondolas', [(gondola() if s > 0 else pz.espejo(gondola()), (3.1, 1.0))])
    for nombre, pieza in zip(('travesano', 'bulto_morro'), detalles_panza()):
        add(nombre, 'Gondolas', [pieza])
    sm, st = sensor_morro()
    add('sensor', 'Fuselaje', [(sm, st)])
    add('rwr_cola', 'Deriva', [(pz.revolucion((0, 2.62, -4.22), (0, 2.62, -3.80), [(0, 0), (0, 0.030), (0.2, 0.050), (0.7, 0.045), (1, 0.008), (1, 0)],
                                              (0, 0, 1, 1), 14), (0.4, 0.42))])
    for s in (1, -1):                                       # puntas de morro de las antenas, a los lados
        add(f"antena_morro_{'L' if s > 0 else 'R'}", 'Fuselaje', [(pz.elipsoide((s * 0.235, 0.02, 8.62), (0.045, 0.055, 0.20), (0, 0, 1, 1)), (0.4, 0.2))])
    add('sonda', 'Fuselaje', [(pz.tubo((0, -0.05, 9.05), (0, -0.05, 9.32), 0.011, (0, 0, 1, 1), 0.004, 8), None)])

    zonas = empaquetar(P)
    nombres = sorted({p.grupo for p in P})
    dom = np.concatenate([np.full(len(p.malla.pos), nombres.index(p.grupo)) for p in P])
    cuerpo = pz.unir(*(p.malla for p in P))
    return Avion(cuerpo, dom, nombres, cupula(), zonas, P)


if __name__ == '__main__':
    a = avion()
    p = a.cuerpo.pos
    print('triángulos', len(a.cuerpo.tris), 'vértices', len(p))
    print('caja', p.min(0).round(3), p.max(0).round(3))
    for g in a.nombres:
        s = a.dom == a.nombres.index(g)
        print(f'{g:12s}', p[s].min(0).round(2), p[s].max(0).round(2))
