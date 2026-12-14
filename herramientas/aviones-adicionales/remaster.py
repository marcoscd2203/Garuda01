"""Remasterizado de las texturas de PW para AC6 (mod «Aviones adicionales»).

Las texturas de PW son de 4096 con fondo negro fuera de las islas UV; las de AC6 son de 1024 y llevan la
sombra pintada en la difusa. Aquí:
  - máscara de las islas UV (rasterizada desde la malla) y relleno del fondo por empuje y tirón (push-pull),
    para que el filtrado no meta negro en los bordes de las piezas;
  - reducción por áreas (4096 -> 1024) en luz lineal y máscara de enfoque suave, para conservar paneles y
    remaches;
  - normales reducidas como vectores y renormalizadas;
  - brillo y oclusión calibrados con los percentiles del F-2A de AC6 (brillo 32/59/87, oclusión media 230),
    con el metal más brillante;
  - acabado de AC6: color plano con poca oclusión pintada, líneas de panel finas sacadas del mapa de
    normales y grano con vetas en el brillo.
"""
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

TAM = 2048  # el doble que las pinturas de AC6 (el NTXR se agranda en construir.py)
# Percentiles 5/50/95 del brillo de la pintura del F-2A (entrada 367, textura 1) y media de su oclusión.
BRILLO_AC6 = (32.0, 59.0, 87.0)
OCLUSION_AC6 = 230.0


def mascara_uv(uv: np.ndarray, tris: np.ndarray, tam: int) -> np.ndarray:
    """Píxeles cubiertos por los triángulos UV (glTF: v hacia abajo, como la imagen)."""
    im = Image.new('L', (tam, tam), 0)
    dr = ImageDraw.Draw(im)
    p = uv * tam
    for t in tris:
        dr.polygon([tuple(p[t[0]]), tuple(p[t[1]]), tuple(p[t[2]])], fill=255)
    # Un poco de margen para que el borde de las islas tome el color de dentro.
    return np.array(im.filter(ImageFilter.MaxFilter(3))) > 0


def rellenar(img: np.ndarray, masc: np.ndarray) -> np.ndarray:
    """Rellena lo que queda fuera de la máscara con el color de las islas vecinas (push-pull)."""
    x = img.astype(np.float32) * masc[..., None]
    w = masc.astype(np.float32)
    pir = [(x, w)]
    while pir[-1][0].shape[0] > 1:
        a, b = pir[-1]
        h = a.shape[0] // 2
        a2 = a.reshape(h, 2, h, 2, -1).sum((1, 3))
        b2 = b.reshape(h, 2, h, 2).sum((1, 3))
        pir.append((a2, b2))
    a, b = pir[-1]
    col = a / np.maximum(b, 1e-6)[..., None]
    for a, b in reversed(pir[:-1]):
        col = np.repeat(np.repeat(col, 2, 0), 2, 1)
        own = a / np.maximum(b, 1e-6)[..., None]
        k = np.clip(b, 0, 1)[..., None]
        col = own * k + col * (1 - k)
    out = np.where(masc[..., None], img.astype(np.float32), col)
    return out


def reducir(img: np.ndarray, tam: int = TAM, lineal: bool = True) -> np.ndarray:
    """Reducción por áreas (en luz lineal para colores) con máscara de enfoque suave."""
    f = img.shape[0] // tam
    x = img.astype(np.float32) / 255.0
    if lineal:
        x = x ** 2.2
    x = x.reshape(tam, f, tam, f, -1).mean((1, 3))
    if lineal:
        x = x ** (1 / 2.2)
    x = np.clip(x * 255.0, 0, 255)
    suave = np.stack([np.array(Image.fromarray(x[..., c].astype(np.uint8)).filter(ImageFilter.GaussianBlur(1.0)),
                               np.float32) for c in range(x.shape[-1])], -1)
    return np.clip(x + 0.6 * (x - suave), 0, 255)


def igualar(v: np.ndarray, masc: np.ndarray, objetivo) -> np.ndarray:
    """Lleva los percentiles 5/50/95 de v (dentro de la máscara) a los del objetivo, por tramos."""
    p = np.percentile(v[masc], [5, 50, 95])
    p = np.maximum.accumulate(p + np.array([0, 1e-3, 2e-3]))
    return np.clip(np.interp(v, p, objetivo, left=None, right=None) +
                   np.where(v > p[2], (v - p[2]) * (objetivo[2] - objetivo[1]) / max(p[2] - p[1], 1), 0)
                   + np.where(v < p[0], (v - p[0]) * (objetivo[1] - objetivo[0]) / max(p[1] - p[0], 1), 0), 0, 255)


def grano(tam: int, semilla: int = 0) -> np.ndarray:
    """Ruido de media cero con vetas verticales finas (como el de los mapas de brillo de AC6)."""
    r = np.random.default_rng(semilla)
    a = r.normal(0, 1, (tam, tam)).astype(np.float32)
    im = Image.fromarray(np.clip(a * 40 + 128, 0, 255).astype(np.uint8))
    vetas = np.array(im.resize((tam, tam // 8), Image.BOX).resize((tam, tam), Image.BILINEAR),
                     np.float32)
    fino = np.array(im.filter(ImageFilter.GaussianBlur(0.6)), np.float32)
    g = 0.6 * (vetas - vetas.mean()) + 0.4 * (fino - fino.mean())
    return g / max(g.std(), 1e-6)


def limpiar(x: np.ndarray, masc: np.ndarray) -> np.ndarray:
    """Pintura de AC6 a partir de la de PW: quita los remaches blancos, los arañazos y las motas del
    desgaste y aplana las manchas de suciedad en la pintura lisa, sin tocar calcas, luces ni piezas con
    detalle (donde el color medio a 512 ya cambia). Las líneas de panel salen luego del mapa de normales."""
    tam = x.shape[0]
    s, f = 512, tam // 512
    x = rellenar(x[..., :3], masc)
    small = x.reshape(s, f, s, f, 3).mean((1, 3))

    def filtro(a, *fs):
        out = []
        for c in range(a.shape[-1]):
            im = Image.fromarray(np.clip(a[..., c], 0, 255).astype(np.uint8))
            for fl in fs:
                im = im.filter(fl)
            out.append(np.array(im, np.float32))
        return np.stack(out, -1)
    m = filtro(small, ImageFilter.MedianFilter(3), ImageFilter.GaussianBlur(0.7))
    # Bordes de verdad: cambio del color medio o color saturado (calcas, luces, marcas).
    L = m.mean(-1)
    e = np.abs(np.diff(L, axis=1, append=L[:, -1:])) + np.abs(np.diff(L, axis=0, append=L[-1:]))
    sat = (m.max(-1) - m.min(-1)) / np.maximum(m.max(-1), 1)
    e = np.maximum(e, 60 * np.clip(sat - 0.25, 0, 1))
    e = filtro(np.clip(e * 8, 0, 255)[..., None], ImageFilter.MaxFilter(3), ImageFilter.GaussianBlur(1))[..., 0] / 8
    w = np.clip((e - 5) / 8, 0, 1)
    # Suciedad: en lo liso, la mitad de la variación de tamaño medio.
    grande = filtro(m, ImageFilter.GaussianBlur(6))
    plano = grande + 0.45 * (m - grande)
    m = m * w[..., None] + plano * (1 - w[..., None])

    def subir(a):
        return np.array(Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)).resize((tam, tam), Image.BILINEAR),
                        np.float32)
    up = subir(m)
    wu = subir(w * 255)[..., None] / 255
    limpio = up + np.clip(x - up, -14, 4)          # oscuro fino (ranuras) sí; claro fino (remaches) no
    return np.clip(wu * x + (1 - wu) * limpio, 0, 255)


class Remaster:
    """Texturas de un avión de PW ya preparadas para AC6 (1024, sin fondo negro, calibradas)."""

    def __init__(self, uv: np.ndarray, tris: np.ndarray, orm: Image.Image, normal: Image.Image, tam_fuente: int = 4096):
        self.tam_fuente = tam_fuente
        self.masc = mascara_uv(uv, tris, tam_fuente)
        self.masc_c = reducir(self.masc[..., None].astype(np.uint8) * 255, TAM, lineal=False)[..., 0] > 127
        orm = self._cargar(orm)
        orm = rellenar(orm, self.masc)
        self.ao = reducir(orm[..., :1], TAM, lineal=False)[..., 0]
        rough = reducir(orm[..., 1:2], TAM, lineal=False)[..., 0]
        # Sin los brillos sueltos de remaches y arañazos (en AC6 la chapa brilla pareja).
        rough = np.array(Image.fromarray(np.clip(rough, 0, 255).astype(np.uint8)).filter(ImageFilter.MedianFilter(5)),
                         np.float32)
        metal = reducir(orm[..., 2:3], TAM, lineal=False)[..., 0] / 255.0
        # Oclusión: media del F-2A (230) sin perder el contraste de PW.
        ao = self.ao * (OCLUSION_AC6 / max(self.ao[self.masc_c].mean(), 1))
        self.oclusion = np.clip(ao, 0, 255)
        # Brillo: lisura (1 - rugosidad) con el metal realzado, a los percentiles del F-2A.
        liso = (255.0 - rough) * (1.0 + 0.35 * metal)
        # Grano fino y vetas como en los mapas de brillo de AC6 (desgaste del metal pintado).
        liso = liso + grano(TAM, semilla=6) * 7.0
        self.brillo = igualar(liso, self.masc_c, BRILLO_AC6)
        n = self._cargar(normal)[..., :3].astype(np.float32) / 127.5 - 1.0
        n = rellenar(n * 127.5 + 127.5, self.masc) / 127.5 - 1.0
        f = tam_fuente // TAM
        n = n.reshape(TAM, f, TAM, f, 3).mean((1, 3))
        n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-6)
        self.normal = np.clip(n * 127.5 + 127.5, 0, 255)
        # Líneas de panel: donde la normal cambia bruscamente (ranuras y remaches) se oscurece la difusa.
        gx = np.abs(np.diff(n[..., 0], axis=1, append=n[:, -1:, 0]))
        gy = np.abs(np.diff(n[..., 1], axis=0, append=n[-1:, :, 1]))
        borde = np.clip((gx + gy - 0.04) * 4.0, 0, 1)
        self.lineas = 1.0 - 0.22 * borde

    def _cargar(self, im: Image.Image) -> np.ndarray:
        im = im.convert('RGBA')
        if im.size != (self.tam_fuente, self.tam_fuente):
            im = im.resize((self.tam_fuente, self.tam_fuente), Image.LANCZOS)
        return np.array(im)

    def fuente(self, im: Image.Image) -> np.ndarray:
        """Difusa de PW a tamaño de fuente (RGBA uint8), ya limpia al estilo de AC6, para repintarla antes
        de remasterizar."""
        img = self._cargar(im)
        img[..., :3] = limpiar(img, self.masc).astype(np.uint8)
        return img

    def difusa(self, img: np.ndarray) -> np.ndarray:
        """Difusa de PW (tamaño de fuente) -> RGBA de 1024 con bordes rellenos y oclusión suave pintada."""
        x = rellenar(img[..., :3], self.masc)
        x = reducir(x, TAM)
        # Acabado de AC6: color plano, poca sombra pintada y líneas de panel finas y nítidas.
        sombra = 0.88 + 0.12 * (self.ao / 255.0)
        x = np.clip(x * sombra[..., None] * self.lineas[..., None], 0, 255)
        return np.concatenate([x.astype(np.uint8), np.full((TAM, TAM, 1), 255, np.uint8)], 2)

    def textura_brillo(self) -> np.ndarray:
        b = self.brillo.astype(np.uint8)[..., None]
        return np.concatenate([np.repeat(b, 3, 2), np.full((TAM, TAM, 1), 255, np.uint8)], 2)

    def textura_oclusion(self) -> np.ndarray:
        o = self.oclusion.astype(np.uint8)[..., None]
        return np.concatenate([np.repeat(o, 3, 2), np.full((TAM, TAM, 1), 255, np.uint8)], 2)

    def textura_normales(self) -> np.ndarray:
        """DXT5 de AC6: X en alfa, Y en verde."""
        nm = np.zeros((TAM, TAM, 4), np.uint8)
        nm[..., 1] = self.normal[..., 1].astype(np.uint8)
        nm[..., 3] = self.normal[..., 0].astype(np.uint8)
        return nm
