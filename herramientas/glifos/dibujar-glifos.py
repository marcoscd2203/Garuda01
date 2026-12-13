"""Dibuja los iconos de botones propios (Xbox Series, PlayStation y Switch) para ac6_pad_glyphs.

Lee herramientas/glifos/iconos.json: clave de contenido de cada textura de botón del juego -> papel del botón
(A, B, X, Y, BACK, START, LB, RB, LT, RT, LS, RS). Para cada estilo escribe glifos/<estilo>/<clave>.dds con el
mismo formato y número de niveles que la textura original y 3 veces su tamaño (el juego la escala al dibujarla).

Los botones van por posición, como los entrega SDL: el de abajo es siempre la A de Xbox (cruz en PlayStation,
B en Switch), el de la derecha la B (círculo, A), el de la izquierda la X (cuadrado, Y) y el de arriba la Y
(triángulo, X). Todo el dibujo es propio: formas simples con Pillow, sin imágenes de nadie.

    python herramientas/glifos/dibujar-glifos.py            (escribe en glifos/)
    python herramientas/glifos/dibujar-glifos.py --hoja X.png  (además, una hoja de muestra)
"""
from __future__ import annotations

import argparse
import json
import math
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

RAIZ = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(RAIZ / "herramientas" / "remaster"))
import remasterizar as R  # noqa: E402  (leer/escribir DDS y comprimir BCn)

ESCALA = 6  # 40x40 -> 240x240
RADIO = 0.33  # radio del botón respecto al lado (el original ocupa 26 de 40 px)
SS = 4  # supermuestreo al dibujar
FUENTE = "C:/Windows/Fonts/segoeuib.ttf"

ESTILOS = ("xboxseries", "playstation", "switch")
CARA = {"A": "abajo", "B": "derecha", "X": "izquierda", "Y": "arriba"}

# Colores por estilo (RGB).
XBOX_LETRA = {"A": (120, 214, 72), "B": (250, 76, 62), "X": (66, 156, 255), "Y": (255, 204, 40)}
PS_SIMBOLO = {"abajo": (130, 178, 255), "derecha": (255, 98, 110), "izquierda": (240, 140, 214),
              "arriba": (60, 224, 186)}
SWITCH_LETRA = {"abajo": "B", "derecha": "A", "izquierda": "Y", "arriba": "X"}
NOMBRES = {
    "xboxseries": {"LB": "LB", "RB": "RB", "LT": "LT", "RT": "RT", "LS": "LS", "RS": "RS"},
    "playstation": {"LB": "L1", "RB": "R1", "LT": "L2", "RT": "R2", "LS": "L3", "RS": "R3"},
    "switch": {"LB": "L", "RB": "R", "LT": "ZL", "RT": "ZR", "LS": "LS", "RS": "RS"},
}
FONDO = (34, 34, 38)
BORDE = (120, 120, 128)
BLANCO = (238, 238, 242)


def fuente(px: float) -> ImageFont.FreeTypeFont:
    return ImageFont.truetype(FUENTE, max(4, int(px)))


def mascara(w, h, dibujo) -> Image.Image:
    m = Image.new("L", (w, h), 0)
    dibujo(ImageDraw.Draw(m))
    return m


def degradado(w, h, arriba, abajo, y0=0.0, y1=1.0) -> Image.Image:
    """Degradado vertical RGB entre y0 y y1 (fracciones de la altura)."""
    t = np.clip((np.arange(h, dtype=np.float32) / max(1, h - 1) - y0) / max(1e-6, y1 - y0), 0, 1)[:, None, None]
    a, b = np.array(arriba, np.float32), np.array(abajo, np.float32)
    col = np.broadcast_to(a + (b - a) * t, (h, w, 3))
    return Image.fromarray(col.astype(np.uint8), "RGB")


def pintar(base: Image.Image, color, m: Image.Image, opacidad=1.0):
    """Compone sobre base un color (tupla o imagen RGB) con la máscara m."""
    w, h = base.size
    capa = Image.new("RGB", (w, h), color) if isinstance(color, tuple) else color
    alfa = m if opacidad >= 1 else m.point(lambda v: int(v * opacidad))
    capa = capa.convert("RGBA")
    capa.putalpha(alfa)
    base.alpha_composite(capa)


def desenfocar(m: Image.Image, radio) -> Image.Image:
    return m.filter(ImageFilter.GaussianBlur(radio))


def desplazar(m: Image.Image, dx, dy) -> Image.Image:
    out = Image.new("L", m.size, 0)
    out.paste(m, (int(dx), int(dy)))
    return out


def texto(d: ImageDraw.ImageDraw, cx, cy, txt, tam, fill=255):
    f = fuente(tam)
    x0, y0, x1, y1 = d.textbbox((0, 0), txt, font=f)
    d.text((cx - (x0 + x1) / 2, cy - (y0 + y1) / 2), txt, font=f, fill=fill)


def trazo(d, pts, g):
    """Línea con extremos redondeados."""
    d.line(pts, fill=255, width=int(g), joint="curve")
    for x, y in (pts[0], pts[-1]):
        d.ellipse((x - g / 2, y - g / 2, x + g / 2, y + g / 2), fill=255)


def simbolo(estilo, papel, cx, cy, r):
    """Devuelve (dibujo de la máscara del símbolo, color)."""
    pos = CARA.get(papel)
    if papel in CARA:
        if estilo == "xboxseries":
            return (lambda d: texto(d, cx, cy + r * 0.02, papel, r * 1.42)), XBOX_LETRA[papel]
        if estilo == "switch":
            return (lambda d: texto(d, cx, cy + r * 0.02, SWITCH_LETRA[pos], r * 1.42)), BLANCO
        g = r * 0.22
        s = r * 0.5

        def ps(d):
            if pos == "abajo":
                trazo(d, [(cx - s, cy - s), (cx + s, cy + s)], g)
                trazo(d, [(cx - s, cy + s), (cx + s, cy - s)], g)
            elif pos == "derecha":
                d.ellipse((cx - s, cy - s, cx + s, cy + s), outline=255, width=int(g))
            elif pos == "izquierda":
                q = s * 0.86
                d.rounded_rectangle((cx - q, cy - q, cx + q, cy + q), radius=g * 0.35, outline=255, width=int(g))
            else:
                a = s * 1.12
                pts = [(cx + a * math.cos(math.radians(t)), cy + r * 0.1 + a * math.sin(math.radians(t)))
                       for t in (-90, 30, 150)]
                d.line(pts + [pts[0], pts[1]], fill=255, width=int(g), joint="curve")
        return ps, PS_SIMBOLO[pos]
    g = r * 0.14
    if estilo == "switch":  # botón −
        s = r * 0.32
        return (lambda d: trazo(d, [(cx - s, cy), (cx + s, cy)], g * 1.5)), BLANCO
    if estilo == "xboxseries":  # vista: dos ventanas solapadas
        a = r * 0.42

        def vista(d):
            d.rounded_rectangle((cx - a * 1.3, cy - a * 1.1, cx + a * 0.5, cy + a * 0.4), radius=a * 0.25,
                                outline=255, width=int(g))
            d.rounded_rectangle((cx - a * 0.5, cy - a * 0.4, cx + a * 1.3, cy + a * 1.1), radius=a * 0.25,
                                fill=255)
        return vista, BLANCO
    s = r * 0.6  # crear: tres rayos sobre un punto

    def crear(d):
        y0 = cy + s * 0.45
        d.ellipse((cx - g * 0.9, y0 - g * 0.9, cx + g * 0.9, y0 + g * 0.9), fill=255)
        for t in (-90, -40, -140):
            x, y = cx + s * math.cos(math.radians(t)), y0 + s * 1.15 * math.sin(math.radians(t))
            trazo(d, [(cx + (x - cx) * 0.42, y0 + (y - y0) * 0.42), (x, y)], g)
    return crear, BLANCO


def icono(estilo: str, papel: str, w: int, h: int) -> Image.Image:
    """Botón con relieve: sombra, cuerpo con degradado, bisel, brillo y símbolo con halo."""
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    u = min(w, h)
    r = u * RADIO
    cx, cy = w / 2, h / 2 - u * 0.01
    disco = lambda k: mascara(w, h, lambda d: d.ellipse((cx - r * k, cy - r * k, cx + r * k, cy + r * k), fill=255))
    exterior, interior = disco(1.0), disco(0.90)
    # Sombra proyectada hacia abajo, como la de los originales.
    pintar(im, (0, 0, 0), desenfocar(desplazar(exterior, 0, u * 0.03), u * 0.025), 0.75)
    # Aro: claro arriba, oscuro abajo (bisel).
    pintar(im, degradado(w, h, (196, 198, 208), (60, 60, 70), 0.2, 0.8), exterior)
    # Cuerpo: plástico oscuro con algo de luz arriba.
    pintar(im, degradado(w, h, (84, 86, 96), (22, 22, 28), 0.2, 0.8), interior)
    # Brillo: media luna en la parte de arriba que se desvanece hacia el centro.
    brillo = mascara(w, h, lambda d: d.ellipse((cx - r * 0.74, cy - r * 0.86, cx + r * 0.74, cy + r * 0.2), fill=255))
    brillo = Image.fromarray((np.asarray(brillo, np.float32) * np.clip(
        1 - (np.arange(h, dtype=np.float32)[:, None] - (cy - r * 0.86)) / (r * 1.0), 0, 1)).astype(np.uint8))
    pintar(im, (255, 255, 255), desenfocar(brillo, u * 0.01), 0.16)
    # Símbolo: sombra, halo de su color y relleno con degradado.
    dibujo, color = simbolo(estilo, papel, cx, cy, r)
    sm = mascara(w, h, dibujo)
    pintar(im, (0, 0, 0), desenfocar(desplazar(sm, 0, u * 0.012), u * 0.008), 0.8)
    pintar(im, color, desenfocar(sm, u * 0.03), 0.45)
    claro = tuple(min(255, int(c + (255 - c) * 0.55)) for c in color)
    oscuro = tuple(min(255, int(c * 1.0)) for c in color)
    pintar(im, degradado(w, h, claro, oscuro, (cy - r * 0.6) / h, (cy + r * 0.6) / h), sm)
    return im


def dibujar(estilo, papel, w, h) -> np.ndarray:
    grande = icono(estilo, papel, w * SS, h * SS)
    return np.asarray(grande.resize((w, h), Image.LANCZOS)).astype(np.float32)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--hoja", help="PNG de muestra con todos los iconos")
    ap.add_argument("--salida", default=str(RAIZ / "glifos"))
    a = ap.parse_args()
    iconos = json.loads((Path(__file__).with_name("iconos.json")).read_text(encoding="utf-8"))
    salida = Path(a.salida)
    filas = []
    for estilo in ESTILOS:
        carpeta = salida / estilo
        carpeta.mkdir(parents=True, exist_ok=True)
        for f in carpeta.glob("*.dds"):
            f.unlink()
        fila = []
        for clave, info in iconos.items():
            papel, fmt, mips = info["papel"], info["dxgi"], info.get("niveles", 1)
            w0, h0 = (int(x) for x in clave.split("_")[1].split("x"))
            w, h = w0 * ESCALA, h0 * ESCALA
            niveles = []
            img = dibujar(estilo, papel, w, h)
            for n in range(mips):
                lw, lh = max(1, w >> n), max(1, h >> n)
                lvl = img if n == 0 else np.asarray(
                    Image.fromarray(img.astype(np.uint8)).resize((lw, lh), Image.LANCZOS)).astype(np.float32)
                niveles.append(R.codificar(fmt, lvl))
            R.escribir_dds(carpeta / f"{clave}.dds", fmt, w, h, niveles)
            fila.append(img.astype(np.uint8))
        filas.append(fila)
    print(f"{len(iconos)} iconos x {len(ESTILOS)} estilos en {salida}")
    if a.hoja and filas and filas[0]:
        t = 240
        hoja = Image.new("RGBA", (t * len(filas[0]), t * len(filas)), (90, 90, 90, 255))
        for i, fila in enumerate(filas):
            for j, im in enumerate(fila):
                p = Image.fromarray(im).resize((t, int(t * im.shape[0] / im.shape[1])))
                hoja.alpha_composite(p, (j * t, i * t))
        hoja.save(a.hoja)


if __name__ == "__main__":
    main()
