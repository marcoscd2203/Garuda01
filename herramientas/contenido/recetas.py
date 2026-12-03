"""Recetas del contenido generado: dónde está, dentro del disco, cada textura y shader que usamos.

Las recetas no contienen nada del juego (solo números de entrada, desplazamientos, tamaños y
hashes) y van en el repositorio. Con ellas, generar.py reconstruye desde la ISO el volcado de
texturas que se remasteriza y el microcódigo del pack de pipelines.

Se crean en la PC que ya tiene el contenido (una vez, o cuando se añadan texturas o shaders):
    python herramientas/contenido/recetas.py texturas   # remaster/texturas + volcado -> receta-texturas.json
    python herramientas/contenido/recetas.py shaders    # pack-pipelines/*.xsh -> receta-shaders.json
    python herramientas/contenido/recetas.py comprobar  # regenera desde extraido/disco y compara
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
import time
from pathlib import Path

import xxhash

AQUI = Path(__file__).resolve().parent
RAIZ = AQUI.parents[1]
sys.path.insert(0, str(AQUI))
sys.path.insert(0, str(RAIZ / "herramientas" / "traduccion"))
import xenos  # noqa: E402
from ac6_formatos import pac_decompress, read_tbl, xor_pad  # noqa: E402

DISCO = RAIZ / "extraido" / "disco"
VOLCADO = RAIZ / "remaster" / "volcado"
TEXTURAS = RAIZ / "remaster" / "texturas"
PACK = RAIZ / "pack-pipelines"
RECETA_TEX = AQUI / "receta-texturas.json"
RECETA_SH = AQUI / "receta-shaders.json"
CLAVES_EXTRA = ["cBBF49BCB364E49E9_1280x720_m1_f20"]  # aviso ESRB (aviso_esrb.py)


PAK = RAIZ / "traduccion" / "es-419" / "ac6_es419.pak"


class Disco:
    """Entradas de DATA00/01.PAC. Con `pak`, también las que cambia la traducción propia (sus
    fuentes llevan letras añadidas): se numeran como entrada + 100000."""
    PAK_BASE = 100000

    def __init__(self, carpeta: Path, pak: Path | None = None, iso=None):
        # Sin los datos copiados a la carpeta, se leen directamente de la ISO (sin escribir 2,8 GB).
        if iso and not all((carpeta / n).exists() for n in ("DATA.TBL", "DATA00.PAC", "DATA01.PAC")):
            from xiso import Xiso
            x = Xiso(str(iso))
            raw = x.abrir("DATA.TBL").read()
            self.fh = {False: x.abrir("DATA00.PAC"), True: x.abrir("DATA01.PAC")}
        else:
            raw = (carpeta / "DATA.TBL").read_bytes()
            self.fh = {False: open(carpeta / "DATA00.PAC", "rb"), True: open(carpeta / "DATA01.PAC", "rb")}
        self.packs, self.entries = read_tbl(raw)
        self.pak = {}
        if pak and pak.exists():
            b = pak.read_bytes()
            ltbl, nnew, base, lblob = struct.unpack_from("<IIQQ", b, 8)
            head = 8 + 24 + 32
            tbl_off = head + (-head) % 16
            data_off = tbl_off + ltbl
            data_off += (-data_off) % 0x1000
            _, ents = read_tbl(b[tbl_off:tbl_off + ltbl])
            for e in ents:
                if e.group & 0x01000000:
                    s = data_off + e.offset - base
                    self.pak[e.index] = b[s:s + e.csize]

    def entry(self, i: int) -> bytes:
        if i >= self.PAK_BASE:
            j = i - self.PAK_BASE
            return pac_decompress(self.pak[j], j)
        e = self.entries[i]
        f = self.fh[e.data01]
        f.seek(e.offset)
        blob = f.read(e.csize)
        return xor_pad(blob, i) if e.raw else pac_decompress(blob, i)

    def todas(self):
        for i in [e.index for e in self.entries] + [self.PAK_BASE + j for j in sorted(self.pak)]:
            try:
                yield i, self.entry(i)
            except Exception:
                continue


def clave_partes(clave: str):
    # c<hash>_<w>x<h>_m<mips>_f<fmt>
    h, wh, m, f = clave.split("_")
    w, hh = wh.split("x")
    return int(h[1:], 16), int(w), int(hh), int(m[1:]), int(f[1:])


def hash_textura(d: bytes, pos: int, base_extent: int, mip_rel: int | None, mips_extent: int) -> int:
    h = xxhash.xxh3_64_intdigest(d[pos:pos + base_extent])
    if mip_rel is not None and mips_extent:
        h = xxhash.xxh3_64_intdigest(d[pos + mip_rel:pos + mip_rel + mips_extent], seed=h)
    return h


def info_textura(clave: str):
    meta = json.loads((VOLCADO / f"{clave}.json").read_text())
    content, w, h, m, f = clave_partes(clave)
    lay = xenos.diseno(w, h, f, m, meta["tiled"], meta["packed_mips"])
    bp, mp = int(meta["base_page"], 16), int(meta["mip_page"], 16)
    mip_rel = (mp - bp) * 4096 if mp else None
    return meta, content, lay, mip_rel


FIRMA_OFFS = (0, 0x40, 0x100, 0x400, 0x1000, 0x4000)
FIRMA_LEN = 16


def base_cruda(clave: str, meta, lay):
    """Nivel base tal como está en la memoria del invitado (tileado, bytes del invitado), a partir
    del DDS del volcado; `cubierto` marca los bytes que salen de bloques reales."""
    import numpy as np
    dds = (VOLCADO / f"{clave}.dds").read_bytes()
    _, w, h, _, f = clave_partes(clave)
    bpb, bw, bh, _ = xenos.FORMATOS[f]
    wb, hb = xenos.align(w, bw) // bw, xenos.align(h, bh) // bh
    data = np.frombuffer(xenos._swap(dds[148:148 + wb * hb * bpb], meta["endianness"]), dtype=np.uint8)
    ys, xs = np.mgrid[0:hb, 0:wb]
    if meta["tiled"]:
        off = xenos.tiled_offset_2d(xs.astype(np.int64), ys.astype(np.int64), lay.base.row_pitch_blocks,
                                    xenos.log2_floor(bpb))
    else:
        off = (ys.astype(np.int64) * lay.base.row_pitch_blocks + xs) * bpb
    idx = (off.reshape(-1, 1) + np.arange(bpb)).reshape(-1)
    raw = np.zeros(max(lay.base.extent, int(idx.max()) + 1), dtype=np.uint8)
    cub = np.zeros(len(raw), dtype=bool)
    raw[idx] = data
    cub[idx] = True
    return raw.tobytes(), cub


def firma_textura(clave: str, meta, lay):
    """(desplazamiento dentro de la textura, 16 bytes) de un trozo distintivo del nivel base."""
    raw, cub = base_cruda(clave, meta, lay)
    mejor = None
    for off in FIRMA_OFFS:
        if off + FIRMA_LEN > len(raw) or not cub[off:off + FIRMA_LEN].all():
            continue
        s = raw[off:off + FIRMA_LEN]
        variedad = len(set(s))
        if mejor is None or variedad > mejor[0]:
            mejor = (variedad, off, s)
        if variedad >= 6:
            break
    return mejor[1], mejor[2]


def completar(clave: str, r: dict) -> dict:
    """Datos del volcado que necesita generar.py (los de la clave van en su nombre)."""
    meta, content, lay, mip_rel = info_textura(clave)
    r.update({"tileada": bool(meta["tiled"]), "mips_empaquetados": bool(meta["packed_mips"]),
              "endian": int(meta["endianness"]), "mips_rel": mip_rel})
    return r


def crear_texturas(args):
    claves = sorted({p.stem for p in TEXTURAS.rglob("*.dds")} | set(CLAVES_EXTRA))
    claves = [c for c in claves if (VOLCADO / f"{c}.json").exists()]
    info = {}
    por_firma: dict[tuple, list] = {}
    for c in claves:
        meta, content, lay, mip_rel = info_textura(c)
        off, sig = firma_textura(c, meta, lay)
        info[c] = (meta, content, lay, mip_rel, off)
        por_firma.setdefault((off, sig), []).append(c)
    offs = sorted({k[0] for k in por_firma})
    lens = [FIRMA_LEN]
    print(f"{len(claves)} texturas, {len(por_firma)} firmas distintas")
    receta, t0 = {}, time.time()
    disco = Disco(DISCO, PAK)
    for paso in (4096, 256):
        faltan = [c for c in claves if c not in receta]
        if not faltan:
            break
        print(f"pasada con alineación {paso}: faltan {len(faltan)}")
        buscadas = {k: v for k, v in por_firma.items() if any(c in faltan for c in v)}
        for idx, d in disco.todas():
            n = len(d)
            for off in offs:
                for ln in lens:
                    for s in range(0, max(0, n - off - ln) + 1, paso):
                        cand = buscadas.get((off, d[s + off:s + off + ln]))
                        if not cand:
                            continue
                        for c in cand:
                            if c in receta:
                                continue
                            meta, content, lay, mip_rel, _ = info[c]
                            if hash_textura(d, s, lay.base.extent, mip_rel, lay.mips_extent) == content:
                                receta[c] = completar(c, {"entrada": idx, "pos": s})
        print(f"  {len(receta)} de {len(claves)} ({time.time() - t0:.0f} s)")
    faltan = [c for c in claves if c not in receta]
    for c in faltan:
        print("sin encontrar:", c)
    salida = {"version": 1, "texturas": {c: receta[c] for c in sorted(receta)}, "sin_receta": faltan}
    RECETA_TEX.write_text(json.dumps(salida, indent=1), encoding="utf-8")
    print("->", RECETA_TEX)


def leer_xsh(p: Path):
    b = p.read_bytes()
    pos, regs = 8, []
    while pos + 12 <= len(b):
        h, n = struct.unpack_from("<QI", b, pos)
        fin = pos + 12 + 4 * (n & 0x7FFFFFFF)
        if fin > len(b):
            break
        regs.append((h, n, b[pos + 12:fin]))
        pos = fin
    return b[:8], regs


def crear_shaders(args):
    cab, regs = leer_xsh(PACK / "4E4D07D1.xsh")
    print(f"{len(regs)} shaders")
    receta, t0 = {}, time.time()
    disco = Disco(DISCO)
    orden = [163] + [i for i in range(len(disco.entries)) if i != 163]
    for idx in orden:
        try:
            d = disco.entry(idx)
        except Exception:
            continue
        for h, n, code in regs:
            if f"{h:016X}" in receta:
                continue
            p = d.find(code[:32])
            while p >= 0:
                if d[p:p + len(code)] == code:
                    receta[f"{h:016X}"] = {"entrada": idx, "pos": p, "dwords": len(code) // 4, "tipo": n >> 31}
                    break
                p = d.find(code[:32], p + 1)
        if len(receta) == len(regs):
            break
    print(f"{len(receta)} de {len(regs)} tal cual ({time.time() - t0:.0f} s)")
    # Vertex shaders: D3D parchea en memoria las vfetch (formato, desplazamiento y zancada según la
    # declaración de vértices), así que no están tal cual. Se busca el sitio por votación de
    # trozos de 16 bytes y se guardan solo las palabras que cambian.
    pend = [(h, n, code) for h, n, code in regs if f"{h:016X}" not in receta]
    for idx in orden:
        if not pend:
            break
        try:
            d = disco.entry(idx)
        except Exception:
            continue
        resto = []
        for h, n, code in pend:
            votos: dict[int, int] = {}
            trozos = range(0, len(code) - 16 + 1, 12)
            # Filtro rápido: dos trozos sueltos antes de votar con todos.
            if idx != 163 and all(d.find(code[k:k + 16]) < 0 for k in (trozos[len(trozos) // 2], trozos[-1])):
                resto.append((h, n, code))
                continue
            for k in trozos:
                p = d.find(code[k:k + 16])
                if p >= 0:
                    votos[p - k] = votos.get(p - k, 0) + 1
            hecho = False
            if votos:
                s, v = max(votos.items(), key=lambda x: x[1])
                orig = d[s:s + len(code)] if s >= 0 else b""
                if len(orig) == len(code) and v * 2 >= len(trozos):
                    a = struct.unpack(f"<{len(code) // 4}I", code)
                    b = struct.unpack(f"<{len(code) // 4}I", orig)
                    dif = [[i, a[i]] for i in range(len(a)) if a[i] != b[i]]
                    if len(dif) * 4 <= len(a):
                        receta[f"{h:016X}"] = {"entrada": idx, "pos": s, "dwords": len(a), "tipo": n >> 31,
                                               "parches": dif}
                        hecho = True
            if not hecho:
                resto.append((h, n, code))
        pend = resto
    faltan = [f"{h:016X}" for h, n, c in regs if f"{h:016X}" not in receta]
    print(f"{len(receta)} de {len(regs)} en el disco ({time.time() - t0:.0f} s); sin encontrar {len(faltan)}")
    orden_pack = [f"{h:016X}" for h, n, c in regs]
    salida = {"version": 1, "cabecera": cab.hex(), "orden": orden_pack,
              "shaders": receta, "sin_receta": faltan}
    RECETA_SH.write_text(json.dumps(salida, indent=1), encoding="utf-8")
    print("->", RECETA_SH)


def comprobar(args):
    sys.path.insert(0, str(AQUI))
    import generar
    import tempfile
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        n, malos = generar.volcado_desde_disco(Disco(DISCO, PAK), tmp / "volcado")
        iguales = 0
        for p in sorted((tmp / "volcado").glob("*.dds")):
            orig = VOLCADO / p.name
            if orig.read_bytes()[148:] == p.read_bytes()[148:]:
                iguales += 1
            else:
                print("DDS distinto:", p.stem)
        print(f"texturas: {n} generadas, {iguales} iguales al volcado, {malos} con hash distinto")
        generar.pack_desde_disco(Disco(DISCO), tmp / "pack")
        cab_o, regs_o = leer_xsh(PACK / "4E4D07D1.xsh")
        cab_n, regs_n = leer_xsh(tmp / "pack" / "4E4D07D1.xsh")
        orig = {h: (n, c) for h, n, c in regs_o}
        iguales = sum(1 for h, n, c in regs_n if orig.get(h) == (n, c))
        print(f"pack: {len(regs_n)} shaders generados de {len(regs_o)} instalados, {iguales} iguales; "
              f"cabecera {'igual' if cab_o == cab_n else 'distinta'}")


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="orden", required=True)
    sub.add_parser("texturas").set_defaults(fn=crear_texturas)
    sub.add_parser("shaders").set_defaults(fn=crear_shaders)
    sub.add_parser("comprobar").set_defaults(fn=comprobar)
    a = ap.parse_args()
    a.fn(a)


if __name__ == "__main__":
    main()
