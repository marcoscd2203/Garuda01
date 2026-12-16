"""Genera desde la ISO del juego todo el contenido que el repositorio no lleva.

    python herramientas/contenido/generar.py --iso "E:/AC6/Ace Combat 6 ... .iso"
    python herramientas/contenido/generar.py --iso ... --solo disco texturas
    python herramientas/contenido/generar.py --iso ... --forzar        # rehace lo que ya exista

Con --instalado <carpeta del juego> también cuenta como hecho lo que ya está instalado allí.
Pasos (en este orden; cada uno se salta si su resultado ya está, salvo con --forzar):
  disco       default.xex -> disco/ y DATA.TBL, DATA00.PAC, DATA01.PAC -> extraido/disco
  traduccion  textos en inglés del disco + localizacion/es-419/traduccion -> ac6_es419.pak
  texturas    volcado de las texturas de la receta (receta-texturas.json) -> remaster/volcado
              (del disco y del pak: sus fuentes llevan las letras añadidas)
  remaster    Real-ESRGAN: menús 3x y aviso ESRB en español
  pack        microcódigo de los shaders (receta-shaders.json) + pipelines -> pack-pipelines
  shaders     shaders del motor Vulkan: todos los contenedores de shader de DATA00/01.PAC (los mismos hashes
              que calcula el juego) -> extraido/vk-shaders.blobs; la precarga del compilador los traduce y crea
              los pipelines sin arrancar el juego. Se salta si el juego instalado ya los tradujo con esta
              versión del traductor (cache/vk-shaders/desde-disco-v<N>.txt)
  videos      la apertura remasterizada (herramientas/remaster/video.py): el Garuda.exe instalado la reproduce y
              vuelca sus cuadros, Real-ESRGAN los agranda x2 y queda en remaster/videos/<posición>.mp4. Necesita
              --instalado (o el Garuda.exe compilado en Source) y la ISO; si falla, el juego usa el video original
  aviones     mod «Aviones adicionales» (herramientas/aviones-adicionales): todos los aviones de recetas/ (por
              ahora el Harrier), con modelos y texturas propios y los datos de la ISO, en un solo paquete
              -> extraido/aviones-adicionales/aviones.pak. Si falla, el juego funciona igual, sin ellos

La traducción nativa del disco (textos europeos, ac6_disc_text_language) no necesita nada
generado: el port la lee del disco al arrancar.
Solo lee la ISO. Nada de lo generado va al repositorio (.gitignore).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import xxhash

AQUI = Path(__file__).resolve().parent
RAIZ = AQUI.parents[1]
HERR = RAIZ / "herramientas"
sys.path.insert(0, str(AQUI))
sys.path.insert(0, str(HERR))
sys.path.insert(0, str(HERR / "traduccion"))
import xenos  # noqa: E402

DISCO = RAIZ / "extraido" / "disco"
XEX = RAIZ / "disco" / "default.xex"
XEX_FUENTE = RAIZ / "Source" / "assets" / "default.xex"
VOLCADO = RAIZ / "remaster" / "volcado"
TEXTURAS = RAIZ / "remaster" / "texturas"
PACK = RAIZ / "pack-pipelines"
PAK = RAIZ / "traduccion" / "es-419" / "ac6_es419.pak"
MARCA_PAK = PAK.with_name("ac6_es419.fuentes")
TRAD = RAIZ / "localizacion" / "es-419"
TEXTOS_EN = TRAD / "fuente" / "textos-en.json"
RECETA_TEX = AQUI / "receta-texturas.json"
RECETA_SH = AQUI / "receta-shaders.json"
PIPELINES = AQUI / "4E4D07D1.rtv.d3d12.xpso"
ARCHIVOS_DISCO = ("DATA.TBL", "DATA00.PAC", "DATA01.PAC")
AVISO = "cBBF49BCB364E49E9_1280x720_m1_f20"   # aviso ESRB (remaster/aviso_esrb.py)
INSTALADO: Path | None = None
ISO: str | None = None  # --iso: texturas, pack y shaders leen sus entradas de aquí si los datos no están copiados


def abrir_disco(pak=None):
    from recetas import Disco
    return Disco(DISCO, pak, ISO)
PASOS = ("disco", "traduccion", "texturas", "remaster", "pack", "shaders", "videos", "aviones")
PAK_AV = RAIZ / "extraido" / "aviones-adicionales" / "aviones.pak"
MARCA_AV = "aviones.huella"
SHADERS_VK = RAIZ / "extraido" / "vk-shaders.blobs"
RECETA_VK = AQUI / "receta-shaders-vk.json"   # solo números de entrada de DATA.TBL que llevan shaders


def paso(nombre: str):
    print(f"== {nombre}", flush=True)


# ------------------------------------------------------------------------------- lo que ya existe

def existe(propio: Path, *instalado: str) -> bool:
    """El resultado está en la carpeta de desarrollo o en la del juego (--instalado)."""
    return propio.exists() or (INSTALADO is not None and INSTALADO.joinpath(*instalado).exists())


def texturas_pendientes(forzar: bool):
    """(claves de la receta sin versión HD, falta el aviso ESRB en español)."""
    claves = json.loads(RECETA_TEX.read_text(encoding="utf-8"))["texturas"]
    pend = [c for c in claves if forzar or not existe(TEXTURAS / f"{c}.dds", "remaster", f"{c}.dds")]
    aviso = forzar or not existe(TEXTURAS / "es-419" / f"{AVISO}.dds", "remaster", "es-419", f"{AVISO}.dds")
    return pend, aviso


def volcados_que_faltan(forzar: bool) -> set:
    pend, aviso = texturas_pendientes(forzar)
    return {c for c in pend + ([AVISO] if aviso else []) if forzar or not (VOLCADO / f"{c}.dds").exists()}


def fuentes_traduccion():
    return sorted(p for d in (TRAD, HERR / "traduccion") for p in d.rglob("*")
                  if p.is_file() and p.suffix in (".json", ".py", ".txt"))


def huella_traduccion() -> str:
    h = hashlib.sha256()
    for p in fuentes_traduccion():
        if p != TEXTOS_EN:
            h.update(p.relative_to(RAIZ).as_posix().encode() + p.read_bytes().replace(b"\r\n", b"\n"))
    return h.hexdigest()


def marcar_traduccion():
    MARCA_PAK.parent.mkdir(parents=True, exist_ok=True)
    MARCA_PAK.write_text(huella_traduccion())


def traduccion_pendiente(forzar: bool):
    """Motivo para construir el pak, o None si el que hay vale."""
    if forzar:
        return "--forzar"
    if not existe(PAK, "traduccion", "es-419", PAK.name):
        return "no existe"
    if MARCA_PAK.exists():
        return None if MARCA_PAK.read_text().strip() == huella_traduccion() else "tu traducción cambió"
    if PAK.exists() and any(p.stat().st_mtime > PAK.stat().st_mtime for p in fuentes_traduccion()):
        return "tu traducción cambió"
    marcar_traduccion()   # el pak que ya había vale: se recuerda con qué textos
    return None


def pack_completo(carpeta: Path) -> bool:
    """La carpeta tiene los dos archivos del pack y todo lo de la receta."""
    from pack_pipelines import PIPELINES as PSO, SHADERS, leer_xpso, leer_xsh
    if not (carpeta / SHADERS).is_file() or not (carpeta / PSO).is_file():
        return False
    hay = {k[0] for k, _ in leer_xsh(carpeta / SHADERS)[1]}
    pso = {k for k, _ in leer_xpso(carpeta / PSO)[1]}
    receta = {k for k, _ in leer_xpso(PIPELINES)[1]}
    nombres = json.loads(RECETA_SH.read_text(encoding="utf-8"))["shaders"]
    return all(int(h, 16) in hay for h in nombres) and receta <= pso


def pack_pendiente(forzar: bool) -> bool:
    if forzar:
        return True
    return not (pack_completo(PACK) or (INSTALADO is not None and pack_completo(INSTALADO / "cache-seed")))


# ------------------------------------------------------------------------------------------ disco

def sacar_disco(iso, forzar: bool, con_datos: bool):
    """con_datos: hacen falta DATA.TBL/PAC (algún paso posterior tiene algo que generar)."""
    quiero = {}
    if forzar or not (XEX.exists() or XEX_FUENTE.exists()):
        quiero["default.xex"] = XEX
    if con_datos:
        quiero.update({n.lower(): DISCO / n for n in ARCHIVOS_DISCO if forzar or not (DISCO / n).exists()})
    if not quiero:
        print("ya está")
        return
    if not iso:
        raise SystemExit("Falta --iso para sacar los datos del disco")
    from xiso import Xiso
    x = Xiso(str(iso))
    encontrados = [(path, start, length) for path, start, length, is_dir in x.walk()
                   if not is_dir and path.lower() in quiero]
    for path, start, length in sorted(encontrados, key=lambda e: e[0].lower() != "default.xex"):
        dest = quiero[path.lower()]
        t0 = time.time()
        x.copy(start, length, str(dest))
        print(f"{path} -> {dest} ({length / 1048576:.0f} MB, {time.time() - t0:.0f} s)", flush=True)
    for d in quiero.values():
        if not d.exists():
            raise SystemExit(f"No está en la ISO: {d.name} (¿es la ISO de Ace Combat 6?)")
    # La copia que lee la compilación (Source/assets) se hace en compilar.ps1.


# --------------------------------------------------------------------------------------- texturas

def volcado_desde_disco(disco, salida: Path, forzar: bool = True, solo=None):
    """Escribe <clave>.dds y <clave>.json para cada textura de la receta. Devuelve (hechas, malas)."""
    from recetas import clave_partes
    receta = json.loads(RECETA_TEX.read_text(encoding="utf-8"))
    salida.mkdir(parents=True, exist_ok=True)
    por_entrada: dict[int, list] = {}
    for clave, r in receta["texturas"].items():
        if solo is not None and clave not in solo:
            continue
        if not forzar and (salida / f"{clave}.dds").exists():
            continue
        por_entrada.setdefault(r["entrada"], []).append((clave, r))
    hechas = malas = 0
    for ent in sorted(por_entrada):
        # Las fuentes que amplía la traducción propia (entradas del pak) solo existen con «Español (neutro)»:
        # sin el pak se omiten (con inglés el launcher no genera la traducción y esto hacía fallar el primer
        # arranque en una PC nueva). Se sacan cuando se genere el pak (volcados_que_faltan las sigue pidiendo).
        if ent >= disco.PAK_BASE and ent - disco.PAK_BASE not in disco.pak:
            continue
        d = disco.entry(ent)
        for clave, r in por_entrada[ent]:
            content, w, h, m, f = clave_partes(clave)
            lay = xenos.diseno(w, h, f, m, r["tileada"], r["mips_empaquetados"])
            s = r["pos"]
            base = d[s:s + lay.base.extent]
            hs = xxhash.xxh3_64_intdigest(base)
            mips = b""
            if r.get("mips_rel") is not None and lay.mips_extent:
                mips = d[s + r["mips_rel"]:s + r["mips_rel"] + lay.mips_extent]
                hs = xxhash.xxh3_64_intdigest(mips, seed=hs)
            if hs != content:
                print(f"aviso: {clave}: el disco no coincide con la receta (¿otra versión del juego?)")
                malas += 1
                continue
            niveles = xenos.niveles_host(base, mips, w, h, f, m, r["endian"], r["tileada"],
                                         r["mips_empaquetados"], lay)
            (salida / f"{clave}.dds").write_bytes(xenos.dds_volcado(w, h, f, niveles))
            meta = {"stable_key": clave, "width": w, "height": h, "mip_count": m, "guest_format": f,
                    "endianness": r["endian"], "tiled": r["tileada"],
                    "packed_mips": r["mips_empaquetados"], "dxgi_format": xenos.FORMATOS[f][3],
                    "origen": f"disco: entrada {ent}, 0x{s:X}"}
            (salida / f"{clave}.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")
            hechas += 1
    return hechas, malas


def generar_texturas(forzar: bool):
    solo = volcados_que_faltan(forzar)
    if not solo:
        print("ya está")
        return
    from recetas import Disco
    # Con el pak: las fuentes que amplía la traducción también se remasterizan.
    pak = PAK if PAK.exists() or INSTALADO is None else INSTALADO / "traduccion" / "es-419" / PAK.name
    hechas, malas = volcado_desde_disco(abrir_disco(pak), VOLCADO, forzar, solo)
    print(f"{hechas} texturas sacadas del disco (faltaban {len(solo)}, {malas} no coinciden)")


def generar_remaster(forzar: bool):
    # Solo las claves de la receta que faltan: el volcado puede tener otras texturas (de pruebas
    # o quitadas a propósito) que no forman parte del pack.
    pend, aviso = texturas_pendientes(forzar)
    if not pend and not aviso:
        print("ya está")
        return
    py = [sys.executable, "-u", "-X", "utf8"]
    extra = ["--forzar"] if forzar else []
    script = HERR / "remaster" / "remasterizar.py"
    if pend:
        print(f"faltan {len(pend)} texturas HD")
        lista = RAIZ / "remaster" / "aviones.txt"  # pack de aviones retirado (25/11/2026)
        de_modelos = set(lista.read_text().split()) if lista.exists() else set()
        menus = [c for c in pend if c not in de_modelos]
        modelos = [c for c in pend if c in de_modelos]
        with tempfile.TemporaryDirectory() as tmp:
            for claves, opcion in ((menus, "--solo-lista"), (modelos, "--modelos")):
                if not claves:
                    continue
                lista = Path(tmp) / "claves.txt"
                lista.write_text("\n".join(claves))
                subprocess.run(py + [str(script), opcion, str(lista)] + extra, check=True, cwd=RAIZ)
    if aviso:
        subprocess.run(py + [str(HERR / "remaster" / "aviso_esrb.py")], check=True, cwd=RAIZ)


# ------------------------------------------------------------------------------------- traducción

def generar_traduccion(forzar: bool):
    # Se rehace si cambia la traducción del usuario (localizacion/es-419) o sus herramientas.
    motivo = traduccion_pendiente(forzar)
    if not motivo:
        print("ya está")
        return
    print(f"se construye ({motivo})")
    tr = HERR / "traduccion" / "ac6_tr.py"
    py = [sys.executable, "-X", "utf8", str(tr)]
    if forzar or not TEXTOS_EN.exists():
        # El texto inglés solo se exporta si falta: exportar de nuevo puede mover los ids.
        subprocess.run(py + ["exportar", "--disco", str(DISCO)], check=True, cwd=HERR / "traduccion")
    subprocess.run(py + ["construir", "--disco", str(DISCO)], check=True, cwd=HERR / "traduccion")
    marcar_traduccion()


# ------------------------------------------------------------------------------------------- pack

def pack_desde_disco(disco, salida: Path):
    receta = json.loads(RECETA_SH.read_text(encoding="utf-8"))
    salida.mkdir(parents=True, exist_ok=True)
    datos = bytearray(bytes.fromhex(receta["cabecera"]))
    cache: dict[int, bytes] = {}
    puestos = malos = 0
    for h in receta["orden"]:
        r = receta["shaders"].get(h)
        if not r:
            continue
        if r["entrada"] not in cache:
            cache[r["entrada"]] = disco.entry(r["entrada"])
        code = cache[r["entrada"]][r["pos"]:r["pos"] + 4 * r["dwords"]]
        if r.get("parches"):
            w = list(struct.unpack(f"<{r['dwords']}I", code))
            for i, v in r["parches"]:
                w[i] = v
            code = struct.pack(f"<{r['dwords']}I", *w)
        if xxhash.xxh3_64_intdigest(code) != int(h, 16):
            malos += 1
            continue
        datos += struct.pack("<QI", int(h, 16), r["dwords"] | (r["tipo"] << 31)) + code
        puestos += 1
    (salida / "4E4D07D1.xsh").write_bytes(bytes(datos))
    shutil.copyfile(PIPELINES, salida / PIPELINES.name)
    return puestos, malos, len(receta["sin_receta"])


def generar_pack(forzar: bool):
    if not pack_pendiente(forzar):
        print("ya está")
        return
    from recetas import Disco
    if (PACK / "4E4D07D1.xsh").exists() and not forzar:
        # Ya hay pack (quizá con shaders grabados jugando): solo se completa con la receta.
        tmp = PACK / "_receta"
        pack_desde_disco(abrir_disco(), tmp)
        subprocess.run([sys.executable, str(HERR / "pack_pipelines.py"), str(PACK), str(PACK), str(tmp)],
                       check=True)
        shutil.rmtree(tmp, ignore_errors=True)
        print("pack completado con la receta")
        return
    puestos, malos, sin = pack_desde_disco(abrir_disco(), PACK)
    print(f"{puestos} shaders sacados del disco, {malos} no coinciden, {sin} sin receta "
          f"(se compilarán al usarse por primera vez)")


# ------------------------------------------------------------------------------- shaders del motor Vulkan

def version_traductor() -> int:
    """kTranslatorVersion del código incluido (Source/src/vk/ac6_vk_shaders.cpp)."""
    import re
    f = RAIZ / "Source" / "src" / "vk" / "ac6_vk_shaders.cpp"
    m = re.search(r"kTranslatorVersion\s*=\s*(\d+)", f.read_text(encoding="utf-8", errors="ignore")) if f.exists() else None
    return int(m.group(1)) if m else 0


def shaders_vk_pendiente(forzar: bool) -> bool:
    if forzar:
        return True
    v = version_traductor()
    if INSTALADO is not None and (INSTALADO / "cache" / "vk-shaders" / f"desde-disco-v{v}.txt").exists():
        return False
    return not SHADERS_VK.exists()


def generar_shaders_vk(forzar: bool):
    """Contenedores de shader de Xbox 360 tal cual en los datos del disco: cabecera 0x102A110x (big endian),
    parte virtual de virtual_size bytes y detrás el microcódigo (physical_size). El juego calcula su hash con
    XXH3 de las dos partes al crear el shader (ac6_vk_shaders.cpp, Submit): 2778 de los 2787 shaders vistos
    jugando están así en el disco (02/12/2026). Salida: "AC6VKBL1", u32 número; por shader u64 hash, u32
    banderas (bit 0: píxel), u32 tamaño y el contenedor."""
    if not shaders_vk_pendiente(forzar):
        print("ya está")
        return
    import re
    from recetas import Disco
    disco = abrir_disco()
    receta = json.loads(RECETA_VK.read_text(encoding="utf-8")) if RECETA_VK.exists() else None
    entradas = receta["entradas"] if receta else list(range(len(disco.entries)))
    pat = re.compile(rb"\x10\x2A\x11[\x00\x01]")
    vistos, salida, con_shaders = set(), [], []
    for n, idx in enumerate(entradas, 1):
        if n % 25 == 0 or n == len(entradas):
            print(f"  {n}/{len(entradas)}", flush=True)
        try:
            d = disco.entry(idx)
        except Exception:
            continue
        antes = len(salida)
        for m in pat.finditer(d):
            p = m.start()
            if p % 4 or p + 28 > len(d):
                continue
            flags, vsize, psize, _, ctab, defs, sh = struct.unpack_from(">7I", d, p)
            if not (36 <= vsize <= 0x10000 and 0 < psize <= 0x40000 and 0 < ctab < vsize and defs < vsize and
                    0 < sh < vsize) or p + vsize + psize > len(d):
                continue
            blob = d[p:p + vsize + psize]
            h = xxhash.xxh3_64_intdigest(blob)
            if h in vistos:
                continue
            vistos.add(h)
            salida.append(struct.pack("<QII", h, 1 if (flags & 1) == 0 else 0, len(blob)) + blob)
        if len(salida) > antes:
            con_shaders.append(idx)
    SHADERS_VK.parent.mkdir(parents=True, exist_ok=True)
    tmp = SHADERS_VK.with_suffix(".tmp")
    with open(tmp, "wb") as f:
        f.write(b"AC6VKBL1" + struct.pack("<I", len(salida)))
        for b in salida:
            f.write(b)
    tmp.replace(SHADERS_VK)
    if receta is None:
        RECETA_VK.write_text(json.dumps({"version": 1, "entradas": con_shaders}, indent=0), encoding="utf-8")
        print(f"receta: {len(con_shaders)} entradas con shaders -> {RECETA_VK.name}")
    print(f"{len(salida)} shaders del disco para el traductor ({SHADERS_VK.stat().st_size >> 20} MB, se borra al "
          f"terminar de compilar)")


# ------------------------------------------------------------------------------------------ videos

VIDEOS = RAIZ / "remaster" / "videos"
VIDEOS_HD = ("09D07800",)  # posición en moviepack.bin: la apertura (herramientas/remaster/video.py)


def generar_videos(forzar: bool):
    """La apertura a 2560x1440. Nunca detiene la instalación: si algo falla, el juego muestra el video original."""
    pend = [v for v in VIDEOS_HD if forzar or not existe(VIDEOS / f"{v}.mp4", "remaster", "videos", f"{v}.mp4")]
    if not pend:
        print("ya está")
        return
    exe = INSTALADO / "Garuda.exe" if INSTALADO else None
    if exe is None or not exe.exists():
        exe = RAIZ / "Source" / "out" / "build" / "win-amd64-relwithdebinfo" / "Garuda.exe"
    if not exe.exists() or not ISO:
        print("aviso: sin Garuda.exe o sin la ISO: la apertura remasterizada se hace en la próxima compilación")
        return
    r = subprocess.run([sys.executable, "-u", "-X", "utf8", str(HERR / "remaster" / "video.py"), "--exe", str(exe),
                        "--iso", ISO, "--salida", str(VIDEOS.parent)] + (["--forzar"] if forzar else []), cwd=RAIZ)
    if r.returncode:
        print("aviso: no se pudo remasterizar la apertura; el juego usa el video original")


# ------------------------------------------------------------------------------- aviones adicionales

def huella_aviones() -> str:
    h = hashlib.sha256()
    for d in ("aviones-adicionales", "modelos"):
        for p in sorted((HERR / d).rglob("*")):
            if p.suffix in (".py", ".json"):
                h.update(p.relative_to(HERR).as_posix().encode() + p.read_bytes().replace(b"\r\n", b"\n"))
    return h.hexdigest()


def generar_aviones(forzar: bool):
    """Mod «Aviones adicionales»: todos los aviones de recetas/ en un solo paquete, con modelos y texturas
    propios (sin ningún otro juego). Nunca detiene la instalación: si algo falla, el juego queda sin ellos."""
    huella = huella_aviones()
    carpetas = [PAK_AV.parent] + ([INSTALADO / "mods" / "aviones-adicionales"] if INSTALADO else [])
    for c in carpetas:
        if not forzar and (c / PAK_AV.name).exists() and (c / MARCA_AV).exists() \
                and (c / MARCA_AV).read_text().strip() == huella:
            print("ya está")
            return
    PAK_AV.parent.mkdir(parents=True, exist_ok=True)
    r = subprocess.run([sys.executable, "-u", "-X", "utf8", str(HERR / "aviones-adicionales" / "construir.py"),
                        "--disco", str(DISCO), "--salida", str(PAK_AV)] + (["--iso", ISO] if ISO else [])
                       + (["--dlc", str(INSTALADO / "dlc")] if INSTALADO and (INSTALADO / "dlc").is_dir() else []),
                       cwd=RAIZ)
    if r.returncode or not PAK_AV.exists():
        PAK_AV.unlink(missing_ok=True)
        print("aviso: no se pudieron crear los aviones adicionales; el resto del juego no cambia")
        return
    (PAK_AV.parent / MARCA_AV).write_text(huella)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--iso", help="imagen del disco de Ace Combat 6 (necesaria para el paso disco)")
    ap.add_argument("--solo", nargs="*", choices=PASOS)
    ap.add_argument("--forzar", action="store_true")
    ap.add_argument("--sin-datos", action="store_true",
                    help="con el paso disco, solo el xex (lo que necesita la compilación antes que nada)")
    ap.add_argument("--instalado", help="carpeta del juego: lo que ya esté allí no se genera")
    a = ap.parse_args()
    global INSTALADO, ISO
    if a.instalado:
        INSTALADO = Path(a.instalado)
    ISO = a.iso
    # El pack de shaders es del motor D3D12: sin su receta (motor Vulkan) no se genera.
    pasos = a.solo or [p for p in PASOS if p != "pack" or RECETA_SH.exists()]
    t0 = time.time()
    if "disco" in pasos:
        paso("Disco: xex y datos")
        # Los datos (2,8 GB) solo se copian para la traducción, cuyas herramientas leen la carpeta: texturas, pack y
        # shaders leen sus entradas directamente de la ISO (copiarlos costaba ~110 s en un disco duro).
        con_datos = not a.sin_datos and (a.solo == ["disco"] or
                     ("traduccion" in pasos and traduccion_pendiente(a.forzar) is not None) or
                     (not a.iso and (("texturas" in pasos and bool(volcados_que_faltan(a.forzar))) or
                                     ("pack" in pasos and pack_pendiente(a.forzar)) or
                                     ("shaders" in pasos and shaders_vk_pendiente(a.forzar)))))
        sacar_disco(a.iso, a.forzar, con_datos)
    if "traduccion" in pasos:
        paso("Traducción es-419")
        generar_traduccion(a.forzar)
    if "texturas" in pasos:
        paso("Texturas del disco (receta)")
        generar_texturas(a.forzar)
    if "remaster" in pasos:
        paso("Remasterización (Real-ESRGAN)")
        generar_remaster(a.forzar)
    if "pack" in pasos:
        paso("Pack de shaders y pipelines")
        generar_pack(a.forzar)
    if "shaders" in pasos:
        paso("Shaders del motor Vulkan")
        generar_shaders_vk(a.forzar)
    if "videos" in pasos:
        paso("Videos remasterizados")
        generar_videos(a.forzar)
    if "aviones" in pasos:
        paso("Aviones adicionales")
        generar_aviones(a.forzar)
    print(f"Contenido generado en {time.time() - t0:.0f} s")


if __name__ == "__main__":
    main()
