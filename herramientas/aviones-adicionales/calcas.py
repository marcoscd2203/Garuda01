"""Pintura «Garuda 1» del Harrier: repintado de la difusa de PW y calcas puestas por proyección sobre el
modelo (estrellas de Emmeria, GM/028 y números del morro), todo dibujado aquí."""
import os

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

# Gris azulado de la pintura predeterminada de Garuda 1 (difusa del F-2A, entrada 367: dominante 64/72/80).
GARUDA = (68, 78, 88)
OSCURO = (52, 55, 64)        # manchas oscuras de las alas y el lomo del F-2A de Garuda
CLARO = (182, 188, 190)


def mapa_uv(m, tam):
    """Posición y normal del modelo en cada píxel de la textura (nan fuera de las islas)."""
    P = np.full((tam, tam, 3), np.nan, np.float32)
    N = np.zeros((tam, tam, 3), np.float32)
    uv = m.uv * tam
    for t in m.tris:
        x, y = uv[t, 0], uv[t, 1]
        x0, x1 = max(int(x.min()) - 1, 0), min(int(x.max()) + 2, tam)
        y0, y1 = max(int(y.min()) - 1, 0), min(int(y.max()) + 2, tam)
        d = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0])
        if x0 >= x1 or y0 >= y1 or abs(d) < 1e-9:
            continue
        gx, gy = np.arange(x0, x1) + 0.5, (np.arange(y0, y1) + 0.5)[:, None]
        a = ((gx - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (gy - y[0])) / d
        b = ((x[1] - x[0]) * (gy - y[0]) - (gx - x[0]) * (y[1] - y[0])) / d
        e = 0.75 / max(np.sqrt(abs(d)), 1.0)          # margen de medio píxel para no dejar costuras
        k = (a >= -e) & (b >= -e) & (a + b <= 1 + e)
        if not k.any():
            continue
        a, b = a[k][:, None], b[k][:, None]
        c = 1 - a - b
        P[y0:y1, x0:x1][k] = c * m.pos[t[0]] + a * m.pos[t[1]] + b * m.pos[t[2]]
        N[y0:y1, x0:x1][k] = c * m.nrm[t[0]] + a * m.nrm[t[1]] + b * m.nrm[t[2]]
    return P, N


def proyectar(img, mapa, calca, centro, eu, ev, ancho, prof=0.6):
    """Pega la calca (RGBA) mirando contra eu x ev: solo en lo que da la cara a esa dirección."""
    P, N = mapa
    eu, ev = np.array(eu, np.float32), np.array(ev, np.float32)
    n = np.cross(eu, ev)
    h, w = calca.shape[:2]
    d = P - np.array(centro, np.float32)
    u, v = d @ eu / ancho + 0.5, 0.5 - d @ ev / (ancho * h / w)
    with np.errstate(invalid='ignore'):
        k = (u > 0) & (u < 1) & (v > 0) & (v < 1) & (N @ n > 0.25) & (np.abs(d @ n) < prof)
    c = calca[(v[k] * h).astype(int), (u[k] * w).astype(int)].astype(np.float32)
    a = c[:, 3:] / 255.0
    img[k] = img[k] * (1 - a) + c[:, :3] * a


def estrella(color=(118, 126, 134), tam=512):
    """Escarapela de Garuda: estrella de ocho puntas dentro de un aro, en gris de baja visibilidad. Antes era la estrella
    sola y clara, que en vuelo parecía el destello de una luz (14/12)."""
    im = Image.new('L', (tam * 2, tam * 2), 0)
    d = ImageDraw.Draw(im)
    c = tam
    d.ellipse((c * 0.04, c * 0.04, c * 1.96, c * 1.96), fill=255)
    d.ellipse((c * 0.16, c * 0.16, c * 1.84, c * 1.84), fill=0)
    for largo, giro, medio in ((0.80, 0, 0.11), (0.45, 45, 0.11)):
        p = []
        for k in range(8):
            r = largo if k % 2 == 0 else medio
            g = np.radians(giro + k * 45)
            p.append((c + c * r * np.sin(g), c - c * r * np.cos(g)))
        d.polygon(p, fill=255)
    a = np.array(im.resize((tam, tam), Image.LANCZOS))
    out = np.zeros((tam, tam, 4), np.uint8)
    out[..., :3], out[..., 3] = color, a
    return out


def _recorte(dibuja, color, tam=512):
    """Silueta de un dibujo en coordenadas 0..1 (suavizada) del color dado."""
    k = 3
    im = Image.new('L', (tam * k, tam * k), 0)
    dibuja(ImageDraw.Draw(im), tam * k)
    a = np.array(im.resize((tam, tam), Image.LANCZOS))
    out = np.zeros((tam, tam, 4), np.uint8)
    out[..., :3], out[..., 3] = color, a
    return out


def _estrella5(c, r, giro=0.0):
    return [(c[0] + (r if k % 2 == 0 else r * 0.382) * np.sin(giro + k * np.pi / 5),
             c[1] - (r if k % 2 == 0 else r * 0.382) * np.cos(giro + k * np.pi / 5)) for k in range(10)]


def barras(color, tam=512):
    """Escarapela de baja visibilidad: estrella en un círculo con dos barras, en un solo tono."""
    def d(g, t):
        g.rectangle((0.02 * t, 0.42 * t, 0.98 * t, 0.62 * t), fill=255)
        g.rectangle((0.05 * t, 0.485 * t, 0.95 * t, 0.555 * t), fill=0)
        g.ellipse((0.26 * t, 0.26 * t, 0.74 * t, 0.74 * t), fill=255)
        g.polygon([(x * t, y * t) for x, y in _estrella5((0.5, 0.5), 0.235)], fill=0)
    return _recorte(d, color, tam)


def estrella5(color, tam=256):
    return _recorte(lambda g, t: g.polygon([(x * t, y * t) for x, y in _estrella5((0.5, 0.52), 0.49)], fill=255), color, tam)


def pica(color, tam=512):
    def d(g, t):
        u = np.linspace(0, np.pi, 60)
        g.ellipse((0.06 * t, 0.34 * t, 0.52 * t, 0.78 * t), fill=255)
        g.ellipse((0.48 * t, 0.34 * t, 0.94 * t, 0.78 * t), fill=255)
        izq = [(0.5 - 0.42 * np.sin(q / 2) ** 1.6, 0.02 + 0.50 * (q / np.pi)) for q in u]
        g.polygon([(x * t, y * t) for x, y in izq + [(1 - x, y) for x, y in izq[::-1]]], fill=255)
        g.polygon([(x * t, y * t) for x, y in ((0.47, 0.60), (0.53, 0.60), (0.57, 0.84), (0.68, 0.97), (0.32, 0.97), (0.43, 0.84))], fill=255)
    return _recorte(d, color, tam)


def carnero(color, tam=512):
    """Cabeza de carnero de frente, con los cuernos en espiral."""
    def d(g, t):
        for s in (1, -1):
            q = np.linspace(0, 1.7 * np.pi, 90)
            r = 0.235 * (1 - 0.62 * q / q[-1])
            x, y = 0.5 + s * (0.27 + r * np.sin(q - 0.9)), 0.40 - r * np.cos(q - 0.9)
            for a, b, w in zip(x, y, np.linspace(0.062, 0.020, 90)):
                g.ellipse(((a - w) * t, (b - w) * t, (a + w) * t, (b + w) * t), fill=255)
        g.polygon([(x * t, y * t) for x, y in ((0.36, 0.26), (0.64, 0.26), (0.66, 0.42), (0.60, 0.74), (0.55, 0.88), (0.45, 0.88), (0.40, 0.74),
                                               (0.34, 0.42))], fill=255)
        for s in (1, -1):
            g.polygon([((0.5 + s * x) * t, y * t) for x, y in ((0.045, 0.49), (0.125, 0.43), (0.115, 0.50))], fill=0)
            g.ellipse(((0.5 + s * 0.028 - 0.014) * t, 0.80 * t, (0.5 + s * 0.028 + 0.014) * t, 0.83 * t), fill=0)
    return _recorte(d, color, tam)


def ave(color, tam=512):
    """Emblema del mercenario: ave de presa que sube con las alas abiertas (dibujo propio)."""
    def d(g, t):
        for s in (1, -1):
            p = lambda q: [((0.5 + s * x) * t, y * t) for x, y in q]                      # noqa: E731
            # Cinco plumas por ala, cada una más corta y más abierta.
            for k in range(5):
                a = np.radians(34 + 16 * k)
                L = 0.50 - 0.050 * k
                b = np.array([0.035 + 0.022 * k, 0.50 + 0.035 * k])
                e = b + L * np.array([np.sin(a), -np.cos(a)])
                n = np.array([np.cos(a), np.sin(a)]) * 0.040
                m = (b + e) / 2
                g.polygon(p([b - n * 0.7, m - n, e, m + n * 0.8, b + n * 0.9]), fill=255)
            g.polygon(p([(0, 0.42), (0.075, 0.50), (0.070, 0.66), (0, 0.80)]), fill=255)
            g.polygon(p([(0.00, 0.74), (0.045, 0.78), (0.13, 0.97), (0.035, 0.90)]), fill=255)
        g.polygon([(x * t, y * t) for x, y in ((0.46, 0.46), (0.47, 0.36), (0.53, 0.32), (0.60, 0.345), (0.555, 0.385), (0.545, 0.46))], fill=255)
    return _recorte(d, color, tam)


def escarapela(color, tam=512):
    """Escarapela de baja visibilidad: aro y punto."""
    def d(g, t):
        g.ellipse((0.04 * t, 0.04 * t, 0.96 * t, 0.96 * t), fill=255)
        g.ellipse((0.16 * t, 0.16 * t, 0.84 * t, 0.84 * t), fill=0)
        g.ellipse((0.34 * t, 0.34 * t, 0.66 * t, 0.66 * t), fill=255)
    return _recorte(d, color, tam)


def escarapela_rayos(color, tam=512):
    """Escarapela oscura de aro fino y sol de rayos (la de la pintura MERCENARY)."""
    def d(g, t):
        g.ellipse((0.04 * t, 0.04 * t, 0.96 * t, 0.96 * t), fill=255)
        g.ellipse((0.10 * t, 0.10 * t, 0.90 * t, 0.90 * t), fill=0)
        for k in range(16):
            a = k * np.pi / 8
            p = [(0.5 + q * np.cos(a + e), 0.5 + q * np.sin(a + e)) for q, e in ((0.13, -0.17), (0.35, -0.055), (0.35, 0.055), (0.13, 0.17))]
            g.polygon([(x * t, y * t) for x, y in p], fill=255)
        g.ellipse((0.41 * t, 0.41 * t, 0.59 * t, 0.59 * t), fill=0)
        g.ellipse((0.45 * t, 0.45 * t, 0.55 * t, 0.55 * t), fill=255)
    return _recorte(d, color, tam)


def fuente_letrero(alto):
    """Bahnschrift (Windows 10/11) o, si falta, la primera de reserva que haya."""
    for f in ('bahnschrift.ttf', 'arialbd.ttf', 'segoeuib.ttf'):
        try:
            return ImageFont.truetype(os.path.join(os.environ.get('WINDIR', 'C:/Windows'), 'Fonts', f), alto)
        except OSError:
            pass
    return ImageFont.load_default(alto)


def letrero(txt, color, alto=256):
    f = fuente_letrero(alto)
    x0, y0, x1, y1 = f.getbbox(txt)
    im = Image.new('L', (x1 - x0 + 8, y1 - y0 + 8), 0)
    ImageDraw.Draw(im).text((4 - x0, 4 - y0), txt, fill=255, font=f)
    a = np.array(im)
    out = np.zeros(a.shape + (4,), np.uint8)
    out[..., :3], out[..., 3] = color, a
    return out


def _ampliar(a, tam):
    return np.array(Image.fromarray(a.astype(np.float32)).resize((tam, tam), Image.BILINEAR))


def garuda(img: np.ndarray, mapa) -> np.ndarray:
    """Difusa de PW (tamaño de fuente) con los colores de Garuda 1. Conserva desgaste y paneles (luminancia
    relativa); el óxido pasa a hollín, y las escarapelas amarillas pasan a estrellas de Emmeria. Como el diseño de PW, conserva los paneles blancos y el
    ave blanca de las tomas de aire y la deriva."""
    tam = img.shape[0]
    a = img[..., :3].astype(np.float32)
    P, N = mapa
    L, mx, mn = a.mean(-1), a.max(-1), a.min(-1)
    sat = (mx - mn) / np.maximum(mx, 1)
    rojo = (a[..., 0] > 1.6 * a[..., 1]) & (a[..., 0] > 90) & (a[..., 1] < 70) & (a[..., 2] > 0.6 * a[..., 1])
    amarillo = (a[..., 0] > 120) & (a[..., 1] > 90) & (a[..., 2] < 0.55 * a[..., 1])
    pardo = (sat >= 0.28) & (a[..., 0] > a[..., 1]) & (a[..., 1] > a[..., 2]) & ~rojo & (mx < 125) & (L > 14)
    # Lo que se tapa: escarapelas (con su aro negro) y emblema de la deriva.
    b = Image.fromarray((amarillo * 255).astype(np.uint8)).resize((1024, 1024), Image.BOX)
    b = np.array(b) > 60
    b = np.array(Image.fromarray((b * 255).astype(np.uint8)).filter(ImageFilter.MaxFilter(9)).filter(ImageFilter.MaxFilter(9)))
    esc = np.array(Image.fromarray(b).resize((tam, tam), Image.NEAREST)) > 0
    with np.errstate(invalid='ignore'):
        deriva = (np.abs(P[..., 0]) < 0.16) & (P[..., 1] > 0.72) & (P[..., 2] < -2.4)
        piel = np.abs(N[..., 0]) > 0.8
        emblema = deriva & piel & (P[..., 1] < 2.05)
    ref = np.array(GARUDA, np.float32)
    blanco = (L > 140) & (sat < 0.22) & ~esc
    # Zona blanca entera (el desgaste de dentro también), no solo los píxeles claros.
    zb = Image.fromarray(np.clip(L, 0, 255).astype(np.uint8)).resize((512, 512), Image.BOX).filter(ImageFilter.MedianFilter(7))
    zb = _ampliar(np.array(zb, np.float32), tam) > 118
    blanco = (blanco | (zb & (sat < 0.3) & ~rojo)) & ~esc
    pintura = ((sat < 0.5) & (L > 22) & (L < 235) & ~rojo & ~amarillo) | pardo
    limpia = pintura & ~esc & ~emblema & ~pardo & (L < 110)
    media = np.median(L[limpia])
    r = L / media
    # Paneles claros de PW (junto al fuselaje, tomas de aire): chapa apenas más clara; rótulos, gris claro.
    r = np.where(r > 1, np.minimum(1 + 0.10 * (r - 1), 1.035), r ** 0.85)
    out = a.copy()
    out[pintura] = ref * r[pintura][:, None]
    # Rótulos finos y remaches blancos: mucho más claros que su alrededor.
    Lb = np.array(Image.fromarray(np.clip(L, 0, 255).astype(np.uint8)).resize((256, 256), Image.BOX).filter(ImageFilter.MedianFilter(5)), np.float32)
    Lb = _ampliar(Lb, tam)
    rot = np.clip((L - Lb - 55) / 70, 0, 1) * (Lb < 115) * pintura
    out = out * (1 - 0.42 * rot[..., None]) + np.array(CLARO, np.float32) * 0.42 * rot[..., None]
    # Óxido -> hollín suave detrás de las toberas.
    q = np.clip((sat - 0.28) / 0.3, 0, 1) * pardo
    q = _ampliar(np.array(Image.fromarray((q * 255).astype(np.uint8)).resize((1024, 1024), Image.BOX).filter(ImageFilter.GaussianBlur(3)), np.float32) / 255, tam)
    out *= 1 - 0.38 * q[..., None]
    # Tapado: gris liso con el desgaste de alrededor.
    tapa = esc
    k = Image.fromarray((tapa * 255).astype(np.uint8)).resize((1024, 1024), Image.BOX).filter(ImageFilter.MaxFilter(5)).filter(ImageFilter.GaussianBlur(1))
    k = _ampliar(np.array(k, np.float32) / 255, tam)
    az = np.random.default_rng(3).normal(0, 1, (256, 256)) * 40 + 128
    az = _ampliar(np.array(Image.fromarray(np.clip(az, 0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(4)), np.float32) / 128, tam)
    out = out * (1 - k[..., None]) + (ref * az[..., None] ** 0.5) * k[..., None]

    # Manchas oscuras sobre alas y lomo, como el F-2A de Garuda.
    with np.errstate(invalid='ignore', over='ignore'):
        x, y, z, ny = np.abs(P[..., 0]), P[..., 1], P[..., 2], N[..., 1]
        onda = 0.10 * np.sin(2.3 * x + 1.1) + 0.06 * np.sin(5.1 * x) + 0.05 * np.sin(4.0 * z)
        ala = np.minimum((x - 1.25 + onda) / 0.10, (4.25 - x + onda) / 0.10)
        borde = 2.45 - 0.50 * (x - 1.0)                   # borde de ataque aproximado del ala
        ala = np.minimum(ala, (borde - 0.42 + onda - z) / 0.10)
        ala = np.minimum(ala, (z - (0.95 - 0.28 * (x - 0.9)) + onda) / 0.10)
        ala = np.clip(ala, 0, 1) * (ny > 0.45) * (y > -0.2)
        lomo = np.clip(np.minimum((0.26 + onda * 0.6 - x) / 0.06, np.minimum((4.4 - z) / 0.2, (z + 2.2) / 0.2)), 0, 1) * (ny > 0.35) * (y > 0.6)
        cola = np.clip(np.minimum((x - 0.75 + onda) / 0.08, np.minimum((1.95 - x + onda) / 0.08, np.minimum((-2.95 - 0.35 * (x - 0.6) + onda - z) / 0.08, (z + 3.62 + 0.15 * x + onda) / 0.08))), 0, 1) * (z < -2.2) * (ny > 0.45) * (y < 0.8)
        m = np.nan_to_num(np.maximum(np.maximum(ala, lomo), cola)) * (pintura | esc) * ~blanco
    rel = np.array(OSCURO, np.float32) / ref
    out *= 1 - m[..., None] * (1 - rel)
    # Lo blanco del diseño de PW (paneles del lomo y de las raíces del ala, emblema del ave en tomas y deriva)
    # se queda blanco, apenas enfriado hacia el gris azulado de Garuda.
    out[blanco] = a[blanco] * np.array([0.95, 0.98, 1.02], np.float32)

    out = np.clip(out, 0, 255)
    I, D = ((0, 0, -1), (0, 1, 0)), ((0, 0, 1), (0, 1, 0))      # costado izquierdo (x > 0) y derecho
    s = estrella()
    peq = letrero('028', (34, 38, 44))
    for lado, (eu, ev) in ((1, I), (-1, D)):
        proyectar(out, mapa, peq, (lado * 0.45, 0.22, 6.95), eu, ev, 0.36, 0.6)
        proyectar(out, mapa, s, (lado * 0.55, 0.28, -1.55), eu, ev, 0.46, 0.6)
        proyectar(out, mapa, s, (lado * 3.02, 0.25, 1.02), (-1, 0, 0), (0, 0, 1), 0.72, 0.6)
        proyectar(out, mapa, s, (lado * 3.55, 0.10, 0.85), (1, 0, 0), (0, 0, 1), 0.62, 0.6)
    return np.concatenate([np.clip(out, 0, 255).astype(np.uint8), img[..., 3:]], 2)
