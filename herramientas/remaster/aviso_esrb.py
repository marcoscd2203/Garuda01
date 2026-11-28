"""Aviso ESRB en español: la pantalla de arranque es una imagen (no texto del juego), así que
se pinta de nuevo a 3x y se deja en remaster/texturas/es-419, que el port solo usa con la
traducción propia activa.

Uso: python herramientas/remaster/aviso_esrb.py
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
import remasterizar as R  # noqa: E402

CLAVE = "cBBF49BCB364E49E9_1280x720_m1_f20"
TEXTO_EN = "ESRB Notice: Game experience may change during online play."
TEXTO_ES = "Aviso de la ESRB: La experiencia de juego puede cambiar en línea."
FUENTE = r"C:\Windows\Fonts\arialbd.ttf"
SALIDA = R.SALIDA / "es-419"


def main():
    fmt, w, h, _, data = R.leer_dds(R.VOLCADO / f"{CLAVE}.dds")
    orig = R.decodificar(fmt, w, h, data)
    ys, xs = np.nonzero(orig[..., 3] > 8)
    x0, x1, y0, y1 = xs.min(), xs.max(), ys.min(), ys.max()
    # Tamaño de letra: el que da al texto inglés el mismo ancho que en la imagen original
    # (descontando unos píxeles de sombra).
    ancho_en = (x1 - x0) - 3
    tam = 10
    while ImageFont.truetype(FUENTE, tam + 1).getlength(TEXTO_EN) <= ancho_en:
        tam += 1
    E = R.ESCALA
    fuente = ImageFont.truetype(FUENTE, tam * E)
    W, H = w * E, h * E
    ancho = fuente.getlength(TEXTO_ES)
    cx = (x0 + x1) / 2 * E
    asc, desc = fuente.getmetrics()
    cy = (y0 + y1) / 2 * E
    pos = (cx - ancho / 2, cy - (asc + desc) / 2 - E)

    texto = Image.new("L", (W, H), 0)
    ImageDraw.Draw(texto).text(pos, TEXTO_ES, font=fuente, fill=255)
    sombra = Image.new("L", (W, H), 0)
    ImageDraw.Draw(sombra).text((pos[0] + 2 * E, pos[1] + 2 * E), TEXTO_ES, font=fuente, fill=255)
    sombra = sombra.filter(ImageFilter.GaussianBlur(1.5 * E))

    t = np.asarray(texto, np.float32) / 255
    s = np.asarray(sombra, np.float32) / 255 * 0.85
    alfa = t + s * (1 - t)
    color = np.where(alfa > 0, t / np.maximum(alfa, 1e-6), 0) * 255
    img = np.dstack([color, color, color, alfa * 255]).astype(np.float32)
    # Fuera del texto, color neutro gris claro para que el BC3 no meta franjas en los bordes.
    img[..., :3] = np.where(alfa[..., None] > 0.01, img[..., :3], 128)

    SALIDA.mkdir(parents=True, exist_ok=True)
    R.escribir_dds(SALIDA / f"{CLAVE}.dds", fmt, W, H, [R.codificar(fmt, img)])
    print(f"tamaño {tam}px (x{E}), ancho {ancho / E:.0f}px de {w}; -> {SALIDA / (CLAVE + '.dds')}")
    vista = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8), "RGBA")
    fondo = Image.new("RGBA", vista.size, (0, 0, 0, 255))
    Image.alpha_composite(fondo, vista).convert("RGB").save(Path(sys.argv[1]) if len(sys.argv) > 1
                                                            else SALIDA / "vista.png")


if __name__ == "__main__":
    main()
