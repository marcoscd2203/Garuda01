"""Rótulos del HUD en español (entrada 1 de DATA.TBL, contenedor FHM).

- Hijo 17: nombres de los blancos {u32 100, u32 473, ...} y 473 registros ASCII de 32 bytes (uno
  solo para todos los idiomas).
- Hijo 50: las fuentes del HUD, una tras otra: {u32 0, u32 n, float espacio, float alto} y n glifos
  de 20 bytes {u16 código, u16 0, float x, y, ancho, alto} en el atlas del hijo 52.
- Hijo 51: 7 idiomas (JP EN-US EN-EU FR IT DE ES) x 195 rótulos de 64 caracteres UTF-16BE, tras una
  cabecera de 16 bytes {u32 64, u32 195}.
- Hijo 52: atlas NTXR de 512x512, 4 bytes por píxel (ARGB) en mosaico, datos en 0x1000.

Las fuentes no traen tildes: se componen con la letra base encogida y el signo encima, en la parte
vacía del atlas. El HUD solo pinta con el alfa (RGB blanco).
"""
from __future__ import annotations

import json
import struct
from pathlib import Path

from PIL import Image, ImageDraw

from ac6_formatos import _tiled, fhm_get, fhm_replace

ENTRADA, FUENTES, ROTULOS, ATLAS = 1, 50, 51, 52
NOMBRES, N_NOMBRES, LARGO_NOMBRE = 17, 473, 32
N_ROTULOS, LARGO, LADO, DATOS = 195, 128, 512, 0x1000
LIBRE = (0, 352, 480, 480)  # zona vacía del atlas
MAYUS, MINUS, SIGNOS = "ÁÉÍÓÚÑÜ", "áéíóúñü", "¡°ª"
BASE = dict(zip(MAYUS + MINUS, "AEIOUNUaeiounu"))
# El juego lee los nombres de blancos como char con signo: una letra Latin-1 daría 0xFFxx y leería
# fuera de la tabla de glifos (cierre). Estas letras usan códigos ASCII que nadie más usa.
NOMBRE_ASCII = dict(zip("ÁÉÍÓÚÑÜ", "#$&@_^`"))
MAX_GLIFOS = 98  # sitio en el objeto de fuente del juego
SS = 8  # sobremuestreo al componer


def _leer_fuentes(d: bytes):
    out, o = [], 0
    while o + 16 <= len(d):
        z, n = struct.unpack_from(">II", d, o)
        if z or not 0 < n < 256 or o + 16 + 20 * n > len(d):
            break
        gl = [struct.unpack_from(">HH4f", d, o + 16 + 20 * i) for i in range(n)]
        out.append((d[o + 8:o + 16], gl))
        o += 16 + 20 * n
    return out, d[o:]


def _escribir_fuentes(fuentes, cola: bytes) -> bytes:
    b = bytearray()
    for cab, gl in fuentes:
        b += struct.pack(">II", 0, len(gl)) + cab
        for g in gl:
            b += struct.pack(">HH4f", *g)
    return bytes(b) + cola


class _Atlas:
    def __init__(self, ntxr: bytes):
        self.raw = bytearray(ntxr)
        self.alfa = Image.new("L", (LADO, LADO))
        px = self.alfa.load()
        for y in range(LADO):
            for x in range(LADO):
                px[x, y] = ntxr[DATOS + _tiled(x, y, LADO, 2) * 4]
        self.x, self.y = LIBRE[0] + 2, LIBRE[1]
        self.alto = 0
        for y in range(LIBRE[1], LIBRE[3]):
            for x in range(LIBRE[0], LIBRE[2]):
                if px[x, y]:
                    raise ValueError("HUD: la zona libre del atlas no está vacía")

    def poner(self, im: Image.Image) -> tuple[int, int]:
        w, h = im.size
        if self.x + w + 1 > LIBRE[2]:
            self.x, self.y, self.alto = LIBRE[0] + 2, self.y + self.alto + 2, 0
        if self.y + h > LIBRE[3]:
            raise ValueError("HUD: el atlas no tiene sitio")
        x0, y0 = self.x, self.y
        px = im.load()
        for y in range(h):
            for x in range(w):
                o = DATOS + _tiled(x0 + x, y0 + y, LADO, 2) * 4
                self.raw[o:o + 4] = bytes([px[x, y], 255, 255, 255])
        self.x, self.alto = self.x + w + 1, max(self.alto, h)
        return x0, y0


def _componer(letra: Image.Image, ch: str, mayus: Image.Image) -> Image.Image:
    """Letra con su signo, en una celda del mismo tamaño que la base."""
    w, h = letra.size
    W, H = w * SS, h * SS
    out = Image.new("L", (W, H))
    grueso = max(1.2, h * 0.115) * SS
    dib = ImageDraw.Draw(out)
    tope = int(H * 0.25)
    if ch in "¡":
        return letra.transpose(Image.Transpose.ROTATE_180)
    if ch in "°ª":
        # Voladita: la letra base pequeña, arriba.
        peq = mayus.resize((int(W * 0.62), int(H * 0.55)), Image.Resampling.BICUBIC)
        out.paste(peq, ((W - peq.width) // 2, 0))
        return out.resize((w, h), Image.Resampling.LANCZOS)
    if ch in MAYUS:
        cuerpo = letra.resize((W, H - tope), Image.Resampling.BICUBIC)
        out.paste(cuerpo, (0, tope))
    else:
        # Las minúsculas ya dejan sitio arriba; a la í se le quita el punto.
        cuerpo = letra.resize((W, H), Image.Resampling.BICUBIC)
        if ch == "í":
            ImageDraw.Draw(cuerpo).rectangle([0, 0, W, int(H * 0.32)], fill=0)
        out.paste(cuerpo, (0, 0))
    cx, y0, y1 = W / 2, grueso * 0.5, tope - grueso * 0.75
    if ch in "ñÑ":
        dib.line([(W * 0.22, y1), (W * 0.42, y0), (W * 0.58, y1), (W * 0.78, y0)], fill=255,
                 width=int(grueso), joint="curve")
    elif ch in "üÜ":
        for f in (0.3, 0.7):
            dib.ellipse([W * f - grueso * .7, y0, W * f + grueso * .7, y0 + grueso * 1.4], fill=255)
    else:
        dib.line([(cx - W * 0.10, y1), (cx + W * 0.16, y0)], fill=255, width=int(grueso * 1.15))
    return out.resize((w, h), Image.Resampling.LANCZOS)


def _ampliar_fuentes(fuentes, atlas: _Atlas):
    grande = max((gl for _, gl in fuentes if len(gl) < 60), key=len)
    nuevas = []
    for cab, gl in fuentes:
        gl = list(gl)
        por = {chr(g[0]): g for g in gl}

        def recorte(c, por=por):
            _, _, x, y, w, h = por[c]
            return atlas.alfa.crop((int(x), int(y), int(x + w), int(y + h)))

        if len(gl) < 20:
            # Fuente de «REPLAY» y «DEMO»: solo trae esas letras; las demás salen de la mediana.
            alto, ancho = int(gl[0][5]), int(gl[0][4])
            mediana = {chr(g[0]): g for g in grande}
            extra = {}
            for c in "BCFGHIJKNQSTUVWXZ":
                if c in por or c not in mediana:
                    continue
                _, _, x, y, w, h = mediana[c]
                extra[c] = atlas.alfa.crop((int(x), int(y), int(x + w), int(y + h))).resize(
                    (max(2, round(w * ancho / mediana["R"][4])), alto), Image.Resampling.LANCZOS)
            for c, im in extra.items():
                x, y = atlas.poner(im)
                gl.append((ord(c), 0, float(x), float(y), float(im.width), float(im.height)))
            base = lambda c: extra[c] if c in extra else recorte(c)  # noqa: E731
        else:
            base = recorte
        for c in MAYUS + MINUS + SIGNOS:
            b = BASE.get(c) or {"¡": "!", "°": "O", "ª": "A"}[c]
            if c in por:
                continue
            try:
                letra = base(b)
            except KeyError:
                continue
            im = _componer(letra, c, letra)
            x, y = atlas.poner(im)
            gl.append((ord(c), 0, float(x), float(y), float(im.width), float(im.height)))
        por = {chr(g[0]): g for g in gl}
        for c, a in NOMBRE_ASCII.items():
            if c in por and a not in por:
                gl.append((ord(a),) + por[c][1:])
        if len(gl) > MAX_GLIFOS:
            raise ValueError("HUD: demasiadas letras en una fuente")
        nuevas.append((cab, gl))
    return nuevas


def aplicar(d: bytes, ruta: Path, errores: list) -> bytes:
    textos = json.loads(ruta.read_text(encoding="utf-8"))
    tabla = bytearray(fhm_get(d, (ROTULOS,)))
    if tabla[:8] != struct.pack(">II", LARGO // 2, N_ROTULOS) or len(tabla) < 16 + 7 * N_ROTULOS * LARGO:
        errores.append("HUD: la tabla de rótulos no es la esperada")
        return d
    fuentes, cola = _leer_fuentes(fhm_get(d, (FUENTES,)))
    try:
        atlas = _Atlas(fhm_get(d, (ATLAS,)))
        fuentes = _ampliar_fuentes(fuentes, atlas)
    except (ValueError, KeyError) as ex:
        errores.append(str(ex))
        return d
    # Todas las letras deben estar en la fuente principal del HUD o en las de minúsculas.
    letras = {chr(g[0]) for _, gl in fuentes for g in gl} | {" "}
    for k, t in textos.items():
        b = t.encode("utf-16-be")
        faltan = set(t) - letras
        if not 0 <= int(k) < N_ROTULOS or len(b) > LARGO - 2 or faltan:
            errores.append(f"HUD {k}: número, largo o letras no válidos {faltan or ''}")
            continue
        for idioma in (1, 2):
            o = 16 + (idioma * N_ROTULOS + int(k)) * LARGO
            tabla[o:o + LARGO] = b + b"\0" * (LARGO - len(b))
    nombres = bytearray(fhm_get(d, (NOMBRES,)))
    ruta_n = ruta.with_name("unidades.json")
    if struct.unpack_from(">I", nombres, 4)[0] != N_NOMBRES or nombres[16:23] != b"UNKNOWN":
        errores.append("HUD: la tabla de nombres de blancos no es la esperada")
    elif ruta_n.exists():
        for k, t in json.loads(ruta_n.read_text(encoding="utf-8")).items():
            b = "".join(NOMBRE_ASCII.get(c, c) for c in t).encode("ascii", "replace")
            if not 0 <= int(k) < N_NOMBRES or len(b) >= LARGO_NOMBRE or b"?" in b or set(t) - letras:
                errores.append(f"HUD nombre {k}: número, largo o letras no válidos")
                continue
            o = 16 + int(k) * LARGO_NOMBRE
            nombres[o:o + LARGO_NOMBRE] = b + b"\0" * (LARGO_NOMBRE - len(b))
        d = fhm_replace(d, (NOMBRES,), bytes(nombres))
    d = fhm_replace(d, (ROTULOS,), bytes(tabla))
    d = fhm_replace(d, (ATLAS,), bytes(atlas.raw))
    return fhm_replace(d, (FUENTES,), _escribir_fuentes(fuentes, cola))
