#!/usr/bin/env python3
"""Traducción propia de Ace Combat 6 al español neutro (es-419).

El disco trae los textos en 7 variantes por bloque (japonés, inglés EE. UU., inglés Europa,
alemán, italiano, francés y español de España). El disco de EE. UU. muestra siempre el inglés,
sea cual sea el idioma de consola, así que la traducción propia sustituye cada variante inglesa
(cada una traducida desde su propio texto) y el port la sirve cuando se elige «Español»
(user_language = 5). El texto de España solo se usa como referencia de ancho de línea.

Uso (desde herramientas\\traduccion):
    python ac6_tr.py exportar  [--disco DIR]       # inglés con ids (no publicar)
    python ac6_tr.py pendientes [--n 200]          # siguiente lote sin traducir
    python ac6_tr.py comprobar [--disco DIR]       # fichas, glifos y anchos
    python ac6_tr.py construir [--disco DIR] [--salida ARCHIVO]

Rutas por defecto (relativas a la raíz del proyecto, dos carpetas por encima de este archivo):
    extraido\\disco            DATA.TBL, DATA00.PAC, DATA01.PAC (de la ISO con xiso.py)
    extraido\\glifos.pkl       biblioteca de glifos (se crea sola)
    localizacion\\es-419       fuente\\textos-en.json (generado) y traduccion\\*.json (propio)
    traduccion\\es-419\\ac6_es419.pak   paquete que lee el port
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import struct
import zlib
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from ac6_formatos import (MissingGlyph, TextBlock, TblEntry, fhm_get, fhm_replace,  # noqa: E402
                          find_text_blocks, pac_compress, pac_decompress, parse_nfh, read_tbl,
                          rebuild_text_block, tokenize, write_tbl, GlyphLibrary)
from ac6_glifos import SynthLibrary  # noqa: E402
import ac6_hud  # noqa: E402

RAIZ = Path(__file__).resolve().parents[2]
DISCO = RAIZ / "extraido" / "disco"
LOC = RAIZ / "localizacion" / "es-419"
FUENTE = LOC / "fuente" / "textos-en.json"
TRAD = LOC / "traduccion"
GLIFOS = RAIZ / "extraido" / "glifos.pkl"
SALIDA = RAIZ / "traduccion" / "es-419" / "ac6_es419.pak"
PAK_MAGIC = b"AC6TR001"
SUSTITUTOS = str.maketrans({"«": '"', "»": '"', "—": "-", "–": "-", "º": "o", "ª": "a", "…": "..."})
HUD = LOC / "hud.json"  # número de rótulo -> texto
AVISOS = RAIZ / "localizacion" / "es-419" / "fuente" / "avisos-ancho.txt"

# --------------------------------------------------------------------------- idioma

_RX = {
    "es": re.compile(r"[ñ¿¡]|\b(el|los|las|que|del|una|por|para|está|aquí|equipo|misil|enemigo|vamos)\b", re.I),
    "en": re.compile(r"\b(the|you|is|are|and|to|of|this|that|enemy|we|missile)\b", re.I),
    "de": re.compile(r"[äöüß]|\b(der|die|das|und|ist|nicht|wir|Sie)\b"),
    "it": re.compile(r"\b(il|che|della|sono|siamo|nemico|non|questo)\b", re.I),
    "fr": re.compile(r"\b(le|les|des|est|nous|vous|ennemi|pas|une)\b|[àèêç]", re.I),
}
_JP = re.compile(r"[぀-ヿ一-鿿]")


def detect_lang(texts) -> str:
    t = " ".join(texts)
    if len(_JP.findall(t)) > len(t) * 0.1:
        return "jp"
    sc = {k: len(r.findall(t)) for k, r in _RX.items()}
    best = max(sc, key=sc.get)
    return best if sc[best] else "?"


# --------------------------------------------------------------------------- disco

class Disco:
    def __init__(self, carpeta: Path):
        self.dir = carpeta
        self.tbl_raw = (carpeta / "DATA.TBL").read_bytes()
        self.packs, self.entries = read_tbl(self.tbl_raw)
        self._fh = {False: open(carpeta / "DATA00.PAC", "rb"), True: open(carpeta / "DATA01.PAC", "rb")}
        self.size01 = (carpeta / "DATA01.PAC").stat().st_size

    def entry(self, i: int) -> bytes:
        e = self.entries[i]
        f = self._fh[e.data01]
        f.seek(e.offset)
        blob = f.read(e.csize)
        if e.raw:
            from ac6_formatos import xor_pad
            return xor_pad(blob, i)
        return pac_decompress(blob, i)


def scan_groups(disco: Disco, cache: Path | None = None):
    """Busca los bloques de texto y los agrupa por variantes de idioma.

    Devuelve una lista de grupos {entry, paths[7], es, en} con los índices de la variante
    española y de su inglés (el que tiene el mismo número de registros)."""
    if cache and cache.exists():
        return json.loads(cache.read_text(encoding="utf-8"))
    found = []  # (entry, path, nstr, lang)
    fcache = cache.with_name("bloques-texto.json") if cache else None
    if fcache and fcache.exists():
        found = json.loads(fcache.read_text(encoding="utf-8"))
    for e in ([] if found else disco.entries):
        if e.raw or e.dsize < 4096:
            continue
        d = disco.entry(e.index)
        if d[:4] != b"FHM ":
            continue
        for path, b in find_text_blocks(d):
            tb = TextBlock.parse(b)
            found.append((e.index, list(path), len(tb.records), detect_lang(tb.texts())))
    if fcache and not fcache.exists():
        fcache.parent.mkdir(parents=True, exist_ok=True)
        fcache.write_text(json.dumps(found), encoding="utf-8")
    groups: dict = {}
    for ent, path, nstr, lang in found:
        if len(path) >= 3:  # escenas: ... [k, 2] con k = variante
            key = (ent, tuple(path[:-2]), path[-1])
        elif len(path) == 2 and path[0] != 0:
            key = (ent, (path[0],), "x")
        else:
            key = (ent, (), "top")
        groups.setdefault(json.dumps(key), []).append(dict(entry=ent, path=path, nstr=nstr, lang=lang))
    # Menús (entradas 2..8) y epílogo (466..472): una variante por entrada.
    def ent_of(k):
        return json.loads(k)[0] if k.startswith("[") else None

    def merge(rng, tag):
        keys = [k for k in groups if ent_of(k) in rng]
        if len(keys) == 7 and all(len(groups[k]) == 1 for k in keys):
            groups[tag] = [groups.pop(k)[0] for k in keys]
    merge(range(2, 9), "menus")
    merge(range(466, 473), "epilogo")
    out = []
    for k, g in groups.items():
        g.sort(key=lambda m: (m["entry"], m["path"]))
        if len(g) == 7 and (len(g[0]["path"]) >= 3 or k == "epilogo"):
            es_i = 6  # JP EN-US EN-EU DE IT FR ES
        else:
            ess = [i for i, m in enumerate(g) if m["lang"] == "es"]
            es_i = ess[0] if len(ess) == 1 else None  # solo referencia de ancho
        if len(g[0]["path"]) < 3 and k != "epilogo" and not any(m["lang"] == "en" for m in g):
            continue
        out.append(dict(key=k, members=g, es=es_i))
    if cache:
        cache.parent.mkdir(parents=True, exist_ok=True)
        cache.write_text(json.dumps(out, ensure_ascii=False, indent=1), encoding="utf-8")
    return out


def objetivos(g) -> list[int]:
    """Variantes inglesas del grupo: las que se sustituyen por la traducción."""
    m = g["members"]
    if len(m) == 7 and (len(m[0]["path"]) >= 3 or g["key"] == "epilogo"):
        return [1, 2]  # JP EN-US EN-EU DE IT FR ES
    if len(m) == 7 and g["key"].endswith('"top"]'):
        return [1, 6]  # radio: JP EN DE IT ES FR EN
    return [i for i, x in enumerate(m) if x["lang"] == "en"]


class EntryCache:
    def __init__(self, disco):
        self.disco = disco
        self.i = None
        self.d = None

    def get(self, i):
        if self.i != i:
            self.i, self.d = i, self.disco.entry(i)
        return self.d


def block_texts(ec: EntryCache, m) -> TextBlock:
    return TextBlock.parse(fhm_get(ec.get(m["entry"]), m["path"]))


# --------------------------------------------------------------------------- textos

def categoria(g) -> str:
    k = g["key"]
    if k == "menus":
        return "menus"
    if k == "epilogo":
        return "epilogo"
    ent = g["members"][0]["entry"]
    if len(g["members"][0]["path"]) >= 3:
        return "escena-%04d" % ent
    return "radio-%04d" % ent


def exportar(args):
    disco = Disco(Path(args.disco))
    groups = scan_groups(disco, RAIZ / "extraido" / "grupos-texto.json")
    ec = EntryCache(disco)
    textos, ids = [], {}
    pares = 0
    dst = [(g, g["members"][i]) for g in groups for i in objetivos(g)]
    for g, m in sorted(dst, key=lambda t: (t[1]["entry"], t[1]["path"])):
        cat = categoria(g)
        for t in block_texts(ec, m).texts():
            pares += 1
            if t.strip() and t not in ids:
                ids[t] = "t%05d" % (len(ids) + 1)
                textos.append({"id": ids[t], "cat": cat, "en": t})
    FUENTE.parent.mkdir(parents=True, exist_ok=True)
    FUENTE.write_text(json.dumps(textos, ensure_ascii=False, indent=1), encoding="utf-8")
    print(f"{len(textos)} textos únicos ({pares} registros, {len(dst)} bloques de {len(groups)} grupos)")
    print("->", FUENTE)


def cargar_traduccion() -> dict[str, str]:
    tr = {}
    if TRAD.exists():
        for p in sorted(TRAD.glob("*.json")):
            d = json.loads(p.read_text(encoding="utf-8"))
            for k, v in d.items():
                if k in tr and tr[k] != v:
                    print(f"aviso: {k} repetido con otro texto en {p.name}")
                tr[k] = v
    return tr


def pendientes(args):
    src = json.loads(FUENTE.read_text(encoding="utf-8"))
    tr = cargar_traduccion()
    faltan = [t for t in src if t["id"] not in tr]
    print(f"traducidos {len(src) - len(faltan)} de {len(src)}")
    lote = faltan[args.desde:args.desde + args.n]
    out = {t["id"]: t["en"] for t in lote}
    if args.archivo:
        Path(args.archivo).write_text(json.dumps(out, ensure_ascii=False, indent=1), encoding="utf-8")
    else:
        print(json.dumps(out, ensure_ascii=False, indent=1))


# --------------------------------------------------------------------------- ajuste de líneas

def _width(adv, s):
    return sum(adv.get(ord(c), adv.get(ord("n"), 0)) for c in s) / 64.0


def ajustar(texto: str, adv: dict, limite: float, max_lineas: int | None = None) -> str:
    """Rehace los saltos de una página si alguna línea pasa del límite."""
    pag = re.split(r"(\{[0-9a-f]{4}\})", texto)
    out = []
    # «Apodo: …» va siempre solo en su línea.
    m = re.match(r"Apodo: [^\n]+\n", texto)
    if m:
        return m.group() + ajustar(texto[m.end():], adv, limite, max_lineas)
    for p in pag:
        if re.fullmatch(r"\{[0-9a-f]{4}\}", p) or not p:
            out.append(p)
            continue
        # Cada párrafo (separado por líneas en blanco) se reajusta por su cuenta, para no
        # mezclar encabezados (p. ej. la unidad en las fichas de pilotos) con el cuerpo.
        for parr in re.split(r"(\n[ \t]*\n+)", p):
            lines = parr.split("\n")
            if parr.startswith("\n") or all(_width(adv, l) <= limite for l in lines):
                out.append(parr)
                continue
            words = " ".join(l.strip() for l in lines).split(" ")
            res, cur = [], ""
            for w in words:
                cand = (cur + " " + w).strip()
                if cur and _width(adv, cand) > limite:
                    res.append(cur)
                    cur = w
                else:
                    cur = cand
            res.append(cur)
            out.append("\n".join(res))
    return "".join(out)


def preparar_textos(tb: TextBlock, tb_ref: TextBlock | None, tr_by_en: dict, cat: str, avisos: list):
    """Textos finales de un bloque inglés: traducción con saltos ajustados (o inglés si falta).

    tb_ref (el bloque de España, si tiene los mismos registros) solo amplía el ancho admitido."""
    nfhs = [parse_nfh(tb.kids[tb.nfh_at + fi]) for fi in range(tb.nfont)]
    advs = [{g.code: g.adv for g in f.glyphs} for f in nfhs]
    en_t = tb.texts()
    ref_t = tb_ref.texts() if tb_ref is not None and len(tb_ref.records) == len(tb.records) else en_t
    # Límite de ancho por fuente: la línea más ancha del bloque en inglés o en la referencia.
    lim = {}
    for i in range(len(en_t)):
        fi = tb.rec_main_font(i)
        for t in (en_t[i], ref_t[i]):
            for l in re.split(r"\n|\{[0-9a-f]{4}\}", t):
                lim[fi] = max(lim.get(fi, 0), _width(advs[fi], l))
    out = []
    n_tr = 0
    for i in range(len(en_t)):
        src = en_t[i]
        t = tr_by_en.get(src)
        if t is None:
            out.append(src)
            continue
        n_tr += 1
        fi = tb.rec_main_font(i)
        multilinea = "\n" in src or cat.startswith(("radio", "escena", "epilogo"))
        if multilinea:
            limite = lim.get(fi, 9999)
            if cat in ("menus", "epilogo"):
                # Cuadros de menú: el ancho de la línea más larga de este mismo texto.
                limite = max(_width(advs[fi], l) for t0 in (en_t[i], ref_t[i])
                             for l in re.split(r"\n|\{[0-9a-f]{4}\}", t0))
            t2 = ajustar(t, advs[fi], limite)
        else:
            t2 = t
            # Elementos de menú de una línea: avisar si es más ancho que inglés y referencia.
            w = max(_width(advs[fi], l) for l in t.split("\n"))
            ref = max(max((_width(advs[fi], l) for l in en_t[i].split("\n")), default=0),
                      max((_width(advs[fi], l) for l in ref_t[i].split("\n")), default=0))
            if w > ref * 1.08 + 4:
                avisos.append((cat, src, t, round(w), round(ref)))
        out.append(t2)
    return out, n_tr


def comprobar_fichas(src_en: str, es: str) -> list[str]:
    errs = []
    a = re.findall(r"\{[0-9a-f]{4}\}", src_en)
    b = re.findall(r"\{[0-9a-f]{4}\}", es)
    if a != b:
        errs.append(f"fichas distintas {a} != {b}")
    if src_en.startswith("§") != es.startswith("§"):
        errs.append("falta § inicial")
    return errs


# --------------------------------------------------------------------------- construir

def lib_glifos(disco: Disco) -> SynthLibrary:
    if GLIFOS.exists():
        return SynthLibrary.load(GLIFOS)
    print("creando biblioteca de glifos…")
    lib = GlyphLibrary()
    ec = EntryCache(disco)
    groups = scan_groups(disco, RAIZ / "extraido" / "grupos-texto.json")
    want = set(range(0x20, 0x250)) | {0x2026, 0x2019, 0x201C, 0x201D, 0x2014, 0x2013, 0x25A0}
    for g in groups:
        for m in g["members"]:
            lib.harvest_block(block_texts(ec, m), only_codes=want)
    lib.save(GLIFOS)
    return SynthLibrary.load(GLIFOS)


# Bloques que no están en los grupos: el aviso de descargas (entrada 184) y las fichas de los aviones
# del hangar. Estas van en las entradas 346-405 (4 por avión: modelo y 3 bandos), en el hijo 1,
# comprimido: «ACC\1», u32 0, u32 tamaño, u32 comprimido y deflate sin cabecera.
EXTRAS = {"No new download contents available.": "No hay contenido descargable nuevo."}
AVISO_DESCARGAS, AVIONES = 184, range(346, 406)


def acc_abrir(c: bytes) -> bytes:
    _, n, k = struct.unpack(">III", c[4:16])
    d = zlib.decompress(c[16:16 + k], -15)
    if len(d) != n:
        raise ValueError("ACC: tamaño inesperado")
    return d


def acc_cerrar(d: bytes) -> bytes:
    z = zlib.compressobj(9, zlib.DEFLATED, -15, 9)
    k = z.compress(d) + z.flush()
    return b"ACC\1" + struct.pack(">III", 0, len(d), len(k)) + k


def construir_extras(ec, nuevos, tr_by_en, lib, avisos, errores) -> int:
    def norm(t):
        return " ".join(t.split())

    por_norma = {norm(k): v for k, v in tr_by_en.items()}
    por_norma.update(EXTRAS)
    total = 0

    def bloque(d, path, donde):
        nonlocal total
        tb = TextBlock.parse(fhm_get(d, path))
        tr = {t: por_norma[norm(t)].rstrip("\n") for t in tb.texts() if norm(t) in por_norma}
        for t in tb.texts():
            if t.strip() and t not in tr:
                errores.append(f"{donde}: sin traducir {t[:60]!r}")
        textos, n = preparar_textos(tb, None, tr, "menus", avisos)
        total += n
        try:
            nb = rebuild_text_block(tb, textos, lib)
        except MissingGlyph:
            nb = rebuild_text_block(tb, [t.translate(SUSTITUTOS) for t in textos], lib)
        for fuente, letras in getattr(rebuild_text_block, "degradados", {}).items():
            print(f"aviso: {donde}: {fuente} sin sitio, sin tilde: {letras}")
        rebuild_text_block.degradados = {}
        return fhm_replace(d, path, nb)

    d = ec.get(AVISO_DESCARGAS)
    for i in (1, 2):
        d = bloque(d, (1, i), f"entrada {AVISO_DESCARGAS}")
    nuevos[AVISO_DESCARGAS] = d
    for ent in AVIONES:
        d = ec.get(ent)
        c = fhm_get(d, (1,))
        if c[:4] != b"ACC\1":
            continue
        t = acc_abrir(c)
        for i in (1, 2):
            t = bloque(t, (i,), f"avión {ent}")
        nuevos[ent] = fhm_replace(d, (1,), acc_cerrar(t))
    return total


def construir(args, solo_comprobar=False):
    t0 = time.time()
    disco = Disco(Path(args.disco))
    groups = scan_groups(disco, RAIZ / "extraido" / "grupos-texto.json")
    src = json.loads(FUENTE.read_text(encoding="utf-8"))
    tr = cargar_traduccion()
    by_id = {t["id"]: t for t in src}
    errores = []
    for k, v in tr.items():
        if k not in by_id:
            errores.append(f"{k}: id desconocido")
            continue
        errores += [f"{k}: {e}" for e in comprobar_fichas(by_id[k]["en"], v)]
    tr_by_en = {by_id[k]["en"]: v for k, v in tr.items() if k in by_id}
    lib = lib_glifos(disco)
    ec = EntryCache(disco)
    por_entrada: dict[int, list] = {}
    for g in groups:
        for i in objetivos(g):
            por_entrada.setdefault(g["members"][i]["entry"], []).append((g, i))
    avisos = []
    nuevos: dict[int, bytes] = {}
    total_tr = 0
    for ent in sorted(por_entrada):
        d = ec.get(ent)
        d_new = d
        for g, i in por_entrada[ent]:
            m = g["members"][i]
            es = g["members"][g["es"]] if g["es"] is not None else None
            tb = TextBlock.parse(fhm_get(d, m["path"]))
            tb_ref = TextBlock.parse(fhm_get(d, es["path"])) if es and es["entry"] == ent else None
            textos, n = preparar_textos(tb, tb_ref, tr_by_en, categoria(g), avisos)
            if n == 0:
                continue
            total_tr += n
            try:
                try:
                    nb = rebuild_text_block(tb, textos, lib)
                except MissingGlyph:
                    # Fuentes sin comillas latinas ni rayas: equivalentes ASCII en ese bloque.
                    nb = rebuild_text_block(tb, [t.translate(SUSTITUTOS) for t in textos], lib)
            except (MissingGlyph, KeyError) as ex:
                errores.append(f"entrada {ent} {m['path']}: {ex}")
                continue
            for fuente, letras in getattr(rebuild_text_block, "degradados", {}).items():
                print(f"aviso: entrada {ent} {m['path']}: {fuente} sin sitio, sin tilde: {letras}")
            rebuild_text_block.degradados = {}
            d_new = fhm_replace(d_new, tuple(m["path"]), nb)
        if d_new is not d:
            nuevos[ent] = d_new
    total_tr += construir_extras(ec, nuevos, tr_by_en, lib, avisos, errores)
    if HUD.exists():
        d = ec.get(ac6_hud.ENTRADA)
        d_new = ac6_hud.aplicar(nuevos.get(ac6_hud.ENTRADA, d), HUD, errores)
        if d_new != d:
            nuevos[ac6_hud.ENTRADA] = d_new
    vistos = set()
    with open(AVISOS, "w", encoding="utf-8") as f:
        for cat, en, t, w, ref in avisos:
            if (en, t) not in vistos:
                vistos.add((en, t))
                f.write(f"{w:5d} {ref:5d} {w / max(ref, 1):4.2f}  {cat:10s} {en!r} -> {t!r}\n")
    print(f"avisos de ancho en {AVISOS} ({len(vistos)} textos)")
    for e in errores[:200]:
        print("ERROR:", e)
    print(f"traducidos {len(tr)} de {len(src)} textos; {total_tr} registros en {len(nuevos)} entradas; "
          f"{len(errores)} errores, {len(avisos)} avisos de ancho ({time.time() - t0:.0f} s)")
    if solo_comprobar or errores and not args.forzar:
        return 1 if errores else 0
    # Paquete: tabla parcheada + datos nuevos que el port sirve tras el final de DATA01.PAC.
    entries = [TblEntry(e.index, e.group, e.offset, e.csize, e.dsize) for e in disco.entries]
    base = (disco.size01 + 0xFFFF) & ~0xFFFF
    blob = bytearray()
    for ent in sorted(nuevos):
        c = pac_compress(nuevos[ent], ent)
        off = base + len(blob)
        e = entries[ent]
        e.group = (e.group | 0x01000000) & ~0x00020000
        e.offset, e.csize, e.dsize = off, len(c), len(nuevos[ent])
        blob += c
        blob += b"\0" * ((-len(blob)) % 0x800)
    tbl = write_tbl(disco.packs, entries)
    out = Path(args.salida)
    out.parent.mkdir(parents=True, exist_ok=True)
    head = PAK_MAGIC + struct.pack("<IIQQ", len(tbl), len(nuevos), base, len(blob))
    head += hashlib.sha256(disco.tbl_raw).digest()
    data = head + b"\0" * ((-len(head)) % 16) + tbl
    data += b"\0" * ((-len(data)) % 0x1000)
    out.write_bytes(data + bytes(blob))
    print(f"-> {out} ({(len(data) + len(blob)) / 1048576:.1f} MB, base 0x{base:x})")
    return 0


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name in ("exportar", "comprobar", "construir", "pendientes"):
        p = sub.add_parser(name)
        p.add_argument("--disco", default=str(DISCO))
        if name == "construir":
            p.add_argument("--salida", default=str(SALIDA))
            p.add_argument("--forzar", action="store_true", help="construir aunque haya errores")
        if name == "pendientes":
            p.add_argument("--n", type=int, default=200)
            p.add_argument("--desde", type=int, default=0)
            p.add_argument("--archivo")
    args = ap.parse_args()
    if args.cmd == "exportar":
        exportar(args)
    elif args.cmd == "pendientes":
        pendientes(args)
    elif args.cmd == "comprobar":
        args.forzar = False
        sys.exit(construir(args, solo_comprobar=True))
    else:
        sys.exit(construir(args))


if __name__ == "__main__":
    main()
