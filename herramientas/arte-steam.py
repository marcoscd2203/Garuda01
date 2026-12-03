"""Imágenes de la página del juego en la biblioteca de Steam (acceso de un juego que no es de Steam).

Sale todo del arte propio del launcher (fondo-config-4k.png, carga.jpg y garuda.ico) a Source/packaging/ac6/steam:
  portada.png  600x900    cápsula vertical de la biblioteca
  capsula.png  920x430    cápsula horizontal (juegos recientes, Big Picture)
  hero.png     3840x1240  cabecera de la página del juego (sin texto: Steam pone el logo encima)
  logo.png     1280x400   logo con fondo transparente
  icono.png    256x256    icono

    python arte-steam.py
"""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

AQUI = Path(__file__).resolve().parent
CFG = AQUI.parent / "Source" / "packaging" / "ac6" / "config"
SALIDA = AQUI.parent / "Source" / "packaging" / "ac6" / "steam"
FUENTES = Path("C:/Windows/Fonts")


def fuente(tam, negrita=True):
    for n in (("bahnschrift.ttf", "Bahnschrift Bold") if negrita else ("bahnschrift.ttf", "Bahnschrift SemiLight"),):
        try:
            f = ImageFont.truetype(str(FUENTES / n[0]), tam)
            try:
                f.set_variation_by_name(n[1].split(" ", 1)[1])
            except Exception:
                pass
            return f
        except OSError:
            pass
    for n in ("segoeuib.ttf" if negrita else "segoeui.ttf", "arialbd.ttf", "arial.ttf"):
        try:
            return ImageFont.truetype(str(FUENTES / n), tam)
        except OSError:
            pass
    return ImageFont.load_default()


def recortar(img, x0, y0, x1, y1, tam):
    return img.crop((x0, y0, x1, y1)).resize(tam, Image.LANCZOS)


def degradado(tam, de_alfa, a_alfa, vertical=True, color=(6, 12, 24)):
    w, h = tam
    g = Image.new("L", (1, 256) if vertical else (256, 1))
    for i in range(256):
        g.putpixel((0, i) if vertical else (i, 0), int(de_alfa + (a_alfa - de_alfa) * i / 255))
    g = g.resize(tam)
    capa = Image.new("RGBA", tam, color + (0,))
    capa.putalpha(g)
    return capa


def logo(ancho, alto):
    """ACE COMBAT 6 con el subtítulo, blanco con sombra, sobre transparente."""
    img = Image.new("RGBA", (ancho, alto), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    t1, t2 = "ACE COMBAT 6", "FIRES OF LIBERATION"
    f1 = fuente(int(alto * 0.50))
    while d.textlength(t1, font=f1) > ancho * 0.96:
        f1 = fuente(int(f1.size * 0.95))
    f2 = fuente(int(f1.size * 0.30), negrita=False)
    while d.textlength(t2, font=f2) > d.textlength(t1, font=f1):
        f2 = fuente(int(f2.size * 0.95), negrita=False)
    w1 = d.textlength(t1, font=f1)
    b1 = d.textbbox((0, 0), t1, font=f1)
    b2 = d.textbbox((0, 0), t2, font=f2)
    h1, h2 = b1[3] - b1[1], b2[3] - b2[1]
    hueco = int(h1 * 0.22)
    y = (alto - (h1 + hueco + h2)) // 2
    x = (ancho - w1) // 2
    sombra = Image.new("RGBA", img.size, (0, 0, 0, 0))
    ds = ImageDraw.Draw(sombra)
    ds.text((x, y - b1[1]), t1, font=f1, fill=(0, 0, 0, 220))
    ds.text((x + (w1 - d.textlength(t2, font=f2)) / 2, y + h1 + hueco - b2[1]), t2, font=f2, fill=(0, 0, 0, 220))
    sombra = sombra.filter(ImageFilter.GaussianBlur(max(2, alto // 60)))
    img = Image.alpha_composite(img, sombra)
    d = ImageDraw.Draw(img)
    d.text((x, y - b1[1]), t1, font=f1, fill=(245, 247, 250, 255))
    d.text((x + (w1 - d.textlength(t2, font=f2)) / 2, y + h1 + hueco - b2[1]), t2, font=f2, fill=(255, 196, 92, 255))
    # Recorta lo transparente para que Steam lo coloque bien.
    return img.crop(img.getbbox())


def pegar_logo(fondo, ancho_logo, centro_x, centro_y):
    lg = logo(1600, 500)
    k = ancho_logo / lg.width
    lg = lg.resize((int(lg.width * k), int(lg.height * k)), Image.LANCZOS)
    fondo.alpha_composite(lg, (int(centro_x - lg.width / 2), int(centro_y - lg.height / 2)))


def main():
    SALIDA.mkdir(parents=True, exist_ok=True)
    fondo = Image.open(CFG / "fondo-config-4k.png").convert("RGBA")   # 3840x2610, cazas a la derecha
    carga = Image.open(CFG / "carga.jpg").convert("RGBA")             # 1672x941

    # Cabecera: la franja de los cazas, sin texto (el lado izquierdo oscuro deja sitio al logo de Steam).
    hero = recortar(fondo, 0, 520, 3840, 1760, (3840, 1240))
    hero.convert("RGB").save(SALIDA / "hero.png", optimize=True)

    # Portada vertical: los dos cazas del fondo con el logo arriba.
    w = int(2610 * 2 / 3)
    portada = recortar(fondo, 3840 - w - 60, 0, 3840 - 60, 2610, (600, 900))
    portada.alpha_composite(degradado((600, 380), 235, 0), (0, 0))
    portada.alpha_composite(degradado((600, 200), 0, 200), (0, 700))
    pegar_logo(portada, 540, 300, 150)
    portada.convert("RGB").save(SALIDA / "portada.png", optimize=True)

    # Cápsula horizontal: el arte de carga con el logo abajo a la izquierda.
    h = int(1672 * 430 / 920)
    capsula = recortar(carga, 0, (941 - h) // 2, 1672, (941 - h) // 2 + h, (920, 430))
    capsula.alpha_composite(degradado((920, 220), 0, 215), (0, 210))
    pegar_logo(capsula, 430, 250, 345)
    capsula.convert("RGB").save(SALIDA / "capsula.png", optimize=True)

    lg = logo(1600, 500)
    k = 1280 / lg.width
    lg.resize((1280, int(lg.height * k)), Image.LANCZOS).save(SALIDA / "logo.png", optimize=True)

    ico = Image.open(CFG.parent / "garuda.ico")
    ico.size = max(ico.ico.sizes())
    ico.convert("RGBA").resize((256, 256), Image.LANCZOS).save(SALIDA / "icono.png", optimize=True)
    for f in sorted(SALIDA.glob("*.png")):
        im = Image.open(f)
        print(f"{f.name}: {im.size[0]}x{im.size[1]}, {f.stat().st_size // 1024} KB")


if __name__ == "__main__":
    main()
