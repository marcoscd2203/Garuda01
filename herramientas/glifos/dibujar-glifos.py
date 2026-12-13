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
from PIL import Image, ImageDraw, ImageFont

RAIZ = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(RAIZ / "herramientas" / "remaster"))
import remasterizar as R  # noqa: E402  (leer/escribir DDS y comprimir BCn)

ESCALA = 3
SS = 4  # supermuestreo al dibujar
FUENTE = "C:/Windows/Fonts/segoeuib.ttf"

ESTILOS = ("xboxseries", "playstation", "switch")
CARA = {"A": "abajo", "B": "derecha", "X": "izquierda", "Y": "arriba"}

# Colores por estilo (RGB).
XBOX_LETRA = {"A": (108, 190, 69), "B": (232, 64, 52), "X": (52, 137, 232), "Y": (246, 190, 30)}
PS_SIMBOLO = {"abajo": (124, 168, 232), "derecha": (240, 96, 104), "izquierda": (222, 140, 196),
              "arriba": (64, 200, 170)}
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


def texto_centrado(d: ImageDraw.ImageDraw, cx, cy, txt, tam, color):
    f = fuente(tam)
    x0, y0, x1, y1 = d.textbbox((0, 0), txt, font=f)
    d.text((cx - (x0 + x1) / 2, cy - (y0 + y1) / 2), txt, font=f, fill=color)


def boton_redondo(d, w, h):
    r = min(w, h) * 0.43
    cx, cy = w / 2, h / 2
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=FONDO + (255,), outline=BORDE + (255,), width=max(1, int(r * 0.08)))
    return cx, cy, r


def simbolo_ps(d, cx, cy, r, pos):
    col = PS_SIMBOLO[pos] + (255,)
    g = max(2, int(r * 0.16))
    s = r * 0.5
    if pos == "abajo":  # cruz
        d.line((cx - s, cy - s, cx + s, cy + s), fill=col, width=g)
        d.line((cx - s, cy + s, cx + s, cy - s), fill=col, width=g)
    elif pos == "derecha":  # círculo
        d.ellipse((cx - s, cy - s, cx + s, cy + s), outline=col, width=g)
    elif pos == "izquierda":  # cuadrado
        q = s * 0.85
        d.rectangle((cx - q, cy - q, cx + q, cy + q), outline=col, width=g)
    else:  # triángulo
        a = s * 1.1
        pts = [(cx + a * math.cos(math.radians(t)), cy + 0.12 * r + a * math.sin(math.radians(t)))
               for t in (-90, 30, 150)]
        d.line(pts + [pts[0]], fill=col, width=g, joint="curve")


def icono(estilo: str, papel: str, w: int, h: int) -> Image.Image:
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    if papel in CARA:
        cx, cy, r = boton_redondo(d, w, h)
        pos = CARA[papel]
        if estilo == "xboxseries":
            texto_centrado(d, cx, cy, papel, r * 1.25, XBOX_LETRA[papel] + (255,))
        elif estilo == "playstation":
            simbolo_ps(d, cx, cy, r, pos)
        else:
            texto_centrado(d, cx, cy, SWITCH_LETRA[pos], r * 1.25, BLANCO + (255,))
    elif papel in ("BACK", "START"):
        cx, cy, r = boton_redondo(d, w, h)
        col = BLANCO + (255,)
        g = max(2, int(r * 0.11))
        if estilo == "switch":
            s = r * 0.5
            d.line((cx - s, cy, cx + s, cy), fill=col, width=int(g * 1.4))
            if papel == "START":
                d.line((cx, cy - s, cx, cy + s), fill=col, width=int(g * 1.4))
        elif papel == "START":  # menú / options: tres rayas
            s = r * 0.48
            for k in (-1, 0, 1):
                y = cy + k * r * 0.3
                d.line((cx - s, y, cx + s, y), fill=col, width=g)
        elif estilo == "xboxseries":  # vista: dos rectángulos solapados
            a = r * 0.36
            d.rounded_rectangle((cx - a * 1.25, cy - a * 1.05, cx + a * 0.55, cy + a * 0.45), radius=a * 0.2,
                                outline=col, width=g)
            d.rounded_rectangle((cx - a * 0.55, cy - a * 0.45, cx + a * 1.25, cy + a * 1.05), radius=a * 0.2,
                                fill=FONDO + (255,), outline=col, width=g)
        else:  # crear / share: tres rayos sobre un punto
            s = r * 0.5
            d.ellipse((cx - g, cy + s * 0.3 - g, cx + g, cy + s * 0.3 + g), fill=col)
            for t in (-90, -35, -145):
                x = cx + s * math.cos(math.radians(t))
                y = cy + s * 0.3 + s * 1.1 * math.sin(math.radians(t))
                d.line((cx + (x - cx) * 0.45, cy + s * 0.3 + (y - cy - s * 0.3) * 0.45, x, y), fill=col, width=g)
    else:  # gatillos, bumpers y sticks: placa con su nombre
        nombre = NOMBRES[estilo][papel]
        m = min(w, h) * 0.06
        rad = min(w, h) * (0.45 if papel in ("LS", "RS") else 0.22)
        d.rounded_rectangle((m, m + h * 0.1, w - m, h - m - h * 0.1), radius=rad, fill=FONDO + (255,),
                            outline=BORDE + (255,), width=max(1, int(min(w, h) * 0.04)))
        texto_centrado(d, w / 2, h / 2, nombre, min(h * 0.5, w / max(2, len(nombre)) * 1.1), BLANCO + (255,))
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
        t = 120
        hoja = Image.new("RGBA", (t * len(filas[0]), t * len(filas)), (90, 90, 90, 255))
        for i, fila in enumerate(filas):
            for j, im in enumerate(fila):
                p = Image.fromarray(im).resize((t, int(t * im.shape[0] / im.shape[1])))
                hoja.alpha_composite(p, (j * t, i * t))
        hoja.save(a.hoja)


if __name__ == "__main__":
    main()
