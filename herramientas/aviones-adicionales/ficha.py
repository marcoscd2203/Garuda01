"""Ficha de texto del avión en el hangar: nombre de la pintura y descripción.

Van en cada entrada de pintura (hijo 1, «ACC», comprimido), en dos tamaños de letra y con su propia tabla de letras
recortada a las que usa ese texto. Las letras que faltan se toman de los textos en inglés de los menús (entrada 2) y de las
fichas de los demás aviones del disco."""
import struct
import zlib

from ac6_formatos import GlyphLibrary, TextBlock, fhm_get, fhm_replace, parse_nfh, rebuild_text_block

PINTURAS_DEL_DISCO = [e for e in range(346, 406) if (e - 346) % 4]
TEXTOS_DE_MENUS = 2
_letras = None


def _cosechar(tb: TextBlock) -> None:
    """Letras de un bloque, espacios incluidos (no tienen dibujo y harvest_block se los salta)."""
    _letras.harvest_block(tb)
    for k in range(tb.nfont):
        f = parse_nfh(tb.kids[tb.nfh_at + k])
        for g in f.glyphs:
            if not (g.w and g.h):
                _letras.g.setdefault((f.fontname, f.size_a, g.code), (g, []))


def abrir(c: bytes) -> bytes:
    _, n, k = struct.unpack('>III', c[4:16])
    d = zlib.decompress(c[16:16 + k], -15)
    if len(d) != n:
        raise ValueError('ACC: tamaño inesperado')
    return d


def cerrar(d: bytes) -> bytes:
    z = zlib.compressobj(9, zlib.DEFLATED, -15, 9)
    k = z.compress(d) + z.flush()
    return b'ACC\1' + struct.pack('>III', 0, len(d), len(k)) + k


def letras(disco) -> GlyphLibrary:
    global _letras
    if _letras is None:
        _letras = GlyphLibrary()
        _cosechar(TextBlock.parse(fhm_get(disco.entry(TEXTOS_DE_MENUS), (0, 0))))
        for e in PINTURAS_DEL_DISCO:
            c = fhm_get(disco.entry(e), (1,))
            if c[:4] == b'ACC\1':
                t = abrir(c)
                for i in (1, 2):
                    _cosechar(TextBlock.parse(fhm_get(t, (i,))))
    return _letras


def poner(entrada: bytes, disco, pintura: str, descripcion: str) -> bytes:
    """Devuelve la entrada de pintura con la ficha (textos 0 = pintura, 1 = descripción) cambiada."""
    t = abrir(fhm_get(entrada, (1,)))
    for i in (1, 2):
        tb = TextBlock.parse(fhm_get(t, (i,)))
        viejos = tb.texts()
        fin = '\n' if viejos[1].endswith('\n') else ''
        nuevos = [pintura, descripcion.rstrip('\n') + fin] + viejos[2:]
        t = fhm_replace(t, (i,), rebuild_text_block(tb, nuevos, letras(disco)))
    return fhm_replace(entrada, (1,), cerrar(t))
