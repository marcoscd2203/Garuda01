"""Glifos sintetizados para las fuentes de AC6 que no traen tildes, ñ o signos de apertura.

Orden de búsqueda: glifo real del disco (cualquier idioma, misma fuente y tamaño);
compuesto (letra base + acento recortado de otra letra acentuada de la misma fuente);
invertido (¡ ¿ desde ! ?); escalado desde otro tamaño de la misma fuente.
"""
from __future__ import annotations

import pickle

from ac6_formatos import Glyph, GlyphLibrary

_ACCENT_SRC = {  # acento -> (letra acentuada que lo aporta, su letra base), por preferencia
    "acute": [("É", "E"), ("Á", "A"), ("Ó", "O"), ("Í", "I"), ("Ú", "U"),
              ("é", "e"), ("á", "a"), ("ó", "o"), ("ú", "u")],
    "tilde": [("Ñ", "N"), ("ñ", "n"), ("Õ", "O"), ("õ", "o"), ("ã", "a")],
    "diaer": [("Ü", "U"), ("Ö", "O"), ("Ä", "A"), ("ü", "u"), ("ö", "o"), ("ä", "a"), ("ë", "e")],
    "grave": [("È", "E"), ("À", "A"), ("è", "e"), ("à", "a"), ("ù", "u")],
    "circ": [("Ê", "E"), ("Â", "A"), ("ê", "e"), ("â", "a"), ("ô", "o"), ("î", "i")],
}

_KIND = {}
for _chars, _kind in (("ÁÉÍÓÚáéóú", "acute"), ("ÀÈÌÒÙàèòù", "grave"), ("ÂÊÎÔÛâêôû", "circ"),
                      ("ÄËÏÖÜäëöü", "diaer"), ("Ññ", "tilde")):
    for _c in _chars:
        _KIND[_c] = _kind
_BASE = {"Á": "A", "À": "A", "Â": "A", "Ä": "A", "É": "E", "È": "E", "Ê": "E", "Ë": "E",
         "Í": "I", "Ì": "I", "Î": "I", "Ï": "I", "Ó": "O", "Ò": "O", "Ô": "O", "Ö": "O",
         "Ú": "U", "Ù": "U", "Û": "U", "Ü": "U", "Ñ": "N",
         "á": "a", "à": "a", "â": "a", "ä": "a", "é": "e", "è": "e", "ê": "e", "ë": "e",
         "ó": "o", "ò": "o", "ô": "o", "ö": "o", "ú": "u", "ù": "u", "û": "u", "ü": "u",
         "ñ": "n"}
COMPOSE = {c: (_BASE[c], _KIND[c]) for c in _BASE}
COMPOSE["í"] = ("ı", "acute")  # acento sobre la i sin punto


def _blank(w, h):
    return [[(0, 0, 0, 0)] * w for _ in range(h)]


class SynthLibrary(GlyphLibrary):
    def get(self, font, size, code, _depth=0):
        g = self.g.get((font, size, code))
        if g is not None or _depth > 3:
            return g
        ch = chr(code)
        r = None
        if ch in ("¡", "¿"):
            r = self._flip(font, size, "!" if ch == "¡" else "?", _depth)
        elif ch == "ı":
            r = self._dotless_i(font, size, _depth)
        elif ch in COMPOSE:
            r = self._compose(font, size, ch, _depth)
        if r is None:
            r = self._scaled(font, size, code)
        if r is not None:
            self.g[(font, size, code)] = r
        return r

    def _flip(self, font, size, src, d):
        s = self.get(font, size, ord(src), d + 1)
        if s is None:
            return None
        x = self.get(font, size, ord("x"), d + 1) or self.get(font, size, ord("a"), d + 1)
        g, bmp = s
        nb = [list(reversed(row)) for row in reversed(bmp)]
        top = x[0].by if x else g.by * 2 // 3
        return Glyph(0, 0, 0, g.bx, top, g.adv, g.w, g.h, g.extra, g.adv_lo), nb

    def _dotless_i(self, font, size, d):
        s = self.get(font, size, ord("i"), d + 1)
        n = self.get(font, size, ord("n"), d + 1)
        if s is None or n is None:
            return None
        g, bmp = s
        cut = max(0, int(round((g.by - n[0].by) / 64.0)))
        nb = [row[:] for row in bmp[cut:]]
        if not nb:
            return None
        return Glyph(0, 0, 0, g.bx, g.by - cut * 64, g.adv, g.w, len(nb), g.extra, g.adv_lo), nb

    def _compose(self, font, size, ch, d):
        base_ch, kind = COMPOSE[ch]
        base = self.get(font, size, ord(base_ch), d + 1)
        if base is None:
            return None
        bg, bb = base
        for src, sbase in _ACCENT_SRC[kind]:
            s = self.g.get((font, size, ord(src)))
            sb = self.g.get((font, size, ord(sbase)))
            if s is None or sb is None:
                continue
            sg, sbmp = s
            rows = int(round((sg.by - sb[0].by) / 64.0))
            if rows <= 0 or rows >= sg.h:
                continue
            acc = sbmp[:rows]
            cols = [i for i in range(sg.w) if any(acc[j][i][3] for j in range(rows))]
            if not cols:
                continue
            acc = [row[cols[0]:cols[-1] + 1] for row in acc]
            aw = len(acc[0])
            # Altura: el acento queda a la misma distancia del tope de la base que en la fuente.
            # Posición horizontal: misma desviación respecto al centro que en la letra fuente.
            acc_center_src = cols[0] + aw / 2.0 + sg.bx / 64.0 - (sb[0].bx / 64.0 + sb[0].w / 2.0)
            acc_x = int(round(bg.w / 2.0 + acc_center_src - aw / 2.0))
            left = min(0, acc_x)
            w = max(bg.w, acc_x + aw) - left
            h = rows + bg.h
            nb = _blank(w, h)
            for j in range(bg.h):
                for i in range(bg.w):
                    nb[rows + j][i - left] = bb[j][i]
            for j in range(rows):
                for i in range(aw):
                    p = acc[j][i]
                    if p[3]:
                        q = nb[j][acc_x - left + i]
                        nb[j][acc_x - left + i] = p if p[3] >= q[3] else q
            return Glyph(0, 0, 0, bg.bx + left * 64, bg.by + rows * 64, bg.adv, w, h,
                         bg.extra, bg.adv_lo), nb
        return None

    def _scaled(self, font, size, code):
        cands = [(s, v) for (f, s, c), v in self.g.items()
                 if f == font and c == code and s != size]
        if not cands and font == "A-OTF Shin Go Pro R":  # misma familia, peso M
            cands = [(s, v) for (f, s, c), v in self.g.items()
                     if f == "A-OTF Shin Go Pro M" and c == code]
        if not cands:
            return None
        s, (g, bmp) = min(cands, key=lambda t: (t[0] < size, abs(t[0] - size)))
        k = size / float(s)
        from PIL import Image
        im = Image.new("RGBA", (g.w, g.h))
        im.putdata([p for row in bmp for p in row])
        w, h = max(1, int(round(g.w * k))), max(1, int(round(g.h * k)))
        im = im.resize((w, h), Image.LANCZOS)
        data = list(im.getdata())
        nb = [data[j * w:(j + 1) * w] for j in range(h)]
        return Glyph(0, 0, 0, int(g.bx * k), int(g.by * k), int(g.adv * k), w, h, g.extra,
                     int(g.adv_lo * k)), nb

    @staticmethod
    def load(path) -> "SynthLibrary":
        lib = SynthLibrary()
        with open(path, "rb") as f:
            lib.g = pickle.load(f)
        return lib


def render_sample(lib, font, size, text, out_path, scale=2):
    """Hoja de prueba: dibuja el texto con los glifos de la biblioteca."""
    from PIL import Image
    gs = [lib.get(font, size, ord(c)) for c in text]
    W = sum((g[0].adv // 64 + 2) if g else 12 for g in gs) + 20
    H = max((g[0].h for g in gs if g), default=20) + 40
    im = Image.new("RGBA", (W, H), (40, 60, 110, 255))
    x, base = 10, H - 14
    for g in gs:
        if not g:
            x += 12
            continue
        gg, b = g
        t = Image.new("RGBA", (gg.w, gg.h))
        t.putdata([p for r in b for p in r])
        im.alpha_composite(t, (max(0, x + gg.bx // 64), max(0, base - gg.by // 64)))
        x += gg.adv // 64 + 2
    im.resize((im.width * scale, im.height * scale), Image.NEAREST).save(out_path)
