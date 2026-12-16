"""Constructor del mod «Aviones adicionales»: aviones propios como aviones nuevos del hangar de AC6.

Cada avión es una receta (recetas/*.json): su modelo (generado por código, sin recursos de ningún otro
juego), sus esquemas de pintura, las proporciones de sus estadísticas y qué avión de AC6 le sirve de
plantilla (entrada del modelo y de las tres pinturas). Para añadir otro avión basta con escribir su receta.

Solo se lee, sin modificarlo, el disco de AC6 del usuario (carpeta extraída o ISO): no hace falta ningún
programa externo ni ningún otro juego.

Por receta:
  - modelo: modelo_propio.py (AV-8B con medidas públicas) y el montaje (harrier.py), que reparte el avión en
    los objetos móviles del exterior de AC6, con sus animaciones reescritas (animaciones.py), piezas
    mecánicas propias (piezas.py, mecanica.py) y cristal. La vista de cabina (hijo 16) lleva solo las alas;
    las sombras, una versión simplificada. La cabina (hijo 15) es propia (cabina_propia.py); el sonido
    sigue siendo el de la plantilla.
  - texturas (textura_propia.py, pintura propia con el diseño de los skins de PW): cada esquema de pintura va a la textura 0 de una pintura de AC6 y el brillo a
    la 1; oclusión y mapa de normales a las texturas del modelo.
  - estadísticas: las de Project Wingman (números copiados en la receta) frente a su avión de referencia,
    aplicadas a los parámetros de ese avión en AC6, para que vuele como en PW.

El avión va en filas nuevas de la tabla de datos, detrás de las 926 del disco (926 = modelo, 927-929 =
pinturas): es el 16.º de la lista del hangar (Source/src/ac6_aircraft16.cpp) y el avión plantilla queda
intacto. --prueba-en-hueco lo escribe encima de la plantilla, solo para pruebas locales.

Salida: un paquete AC6AV002 (con la lista de aviones: plantilla y filas de cada uno) que el port sirve sin tocar el disco (Source/src/ac6_aircraft_mods.cpp). Lleva
datos del disco de AC6 del usuario: se genera en su equipo y nunca va al repositorio ni al instalador.

    python construir.py [--iso AC6.iso | --disco CARPETA] --salida RUTA [--vista CARPETA]
"""
import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

AQUI = Path(__file__).resolve().parent
sys.path[:0] = [str(AQUI), str(AQUI.parent / 'modelos'), str(AQUI.parent / 'traduccion')]

from disco import DISCO, Disco  # noqa: E402
from ac6_formatos import fhm_get, fhm_replace, pac_compress  # noqa: E402
import ndxr  # noqa: E402
import animaciones as an  # noqa: E402
import cabina_propia  # noqa: E402
import ficha  # noqa: E402
import motor_propio  # noqa: E402
import sonido  # noqa: E402
import harrier  # noqa: E402
import modelo_propio  # noqa: E402
import textura_propia as tp  # noqa: E402
import mecanica as me  # noqa: E402
import piezas as pz  # noqa: E402
import silueta_hud  # noqa: E402
import ndxr_escribir as nw  # noqa: E402
import volumen_sombra as vs  # noqa: E402
import piloto_ac6  # noqa: E402
import ntxr_escribir as tw  # noqa: E402

# Hijos de la entrada del modelo (FHM (0, k)).
EXTERIOR, CABINA, LOD, PIERNAS, SOMBRA, SOMBRA_SEL, TEXTURAS, MATE = 14, 15, 16, 17, 18, 19, 20, 21
# Texturas del NTXR del modelo que usa el cuerpo: 1 = oclusión (DXT1), 2 = normales (DXT5: X en alfa, Y en verde).
TEX_OCLUSION, TEX_NORMALES = 1, 2


# ------------------------------------------------------------------ malla

def punto_oscuro(img: np.ndarray):
    """UV del bloque más oscuro y liso de la difusa (para el cristal de la cabina)."""
    h, w = img.shape[:2]
    b = img[..., :3].astype(np.float32).reshape(h // 16, 16, w // 16, 16, 3).mean((1, 3)).sum(-1)
    y, x = np.unravel_index(b.argmin(), b.shape)
    return (x * 16 + 8) / w, (y * 16 + 8) / h


# ------------------------------------------------------------------ estadísticas

def parametros(ref: bytes, pw: dict, pw_ref: dict):
    """Bloque de parámetros de AC6 (campos 544-1295) con las proporciones de las estadísticas de PW del avión
    frente a las de su avión de referencia (copiadas en la receta), para que se comporte como en PW."""
    b = bytearray(ref)
    r = {k: pw[k] / pw_ref[k] for k in ('MaxSpeed', 'Acceleration', 'RollSpeed', 'TurnSpeed', 'YawSpeed')}

    def esc(campos, k):
        for c in campos:
            o = c - 544
            struct.pack_into('>f', b, o, struct.unpack_from('>f', b, o)[0] * k)

    esc([928, 932], r['MaxSpeed'])                 # velocidades máximas
    esc([964, 968], r['Acceleration'])             # aceleración y frenado
    esc(range(544, 556, 4), r['RollSpeed'])        # alabeo
    esc(range(1036, 1076, 4), r['TurnSpeed'])      # tabla de giro por velocidad
    esc(range(592, 604, 4), r['YawSpeed'])         # guiñada
    return bytes(b), r


# ------------------------------------------------------------------ receta

# Texturas que se añaden al NTXR del modelo: piezas mecánicas (4), cristal (2) y sombra de la elección.
H_MEC, H_CRISTAL, H_SOMBRA = (0x1000FA01, 0x1000FA02, 0x1000FA03, 0x1000FA04), (0x1000FA05, 0x1000FA06), 0x1000FA07
# Sombra y piezas (hueso del objeto -> objeto del exterior cuya malla proyecta).
SOMBRA_PIEZAS = {75: 62, 76: 63, 77: 64, 78: 65, 79: 66, 80: 67, 81: 68, 164: 111, 166: 113, 168: 114, 170: 116,
                 173: 118, 181: 125, 186: 129}


def textura_mecanica():
    """Las cuatro texturas de las piezas mecánicas (difusa, normales, brillo, oclusión), 1024: lo pintado en
    mecanica.py en la mitad izquierda (harrier._z); la derecha queda libre (copia)."""
    out = []
    for k, izq in enumerate((lambda t: (t[0], t[2], t[1], t[3]))(me.pintar())):
        im = Image.fromarray(izq)
        if k in (1, 2):        # sin niveles reducidos, el relieve y el brillo finos centellean de lejos
            im = im.resize((256, 512), Image.BOX)
        else:
            im = im.resize((512, 1024), Image.BOX)
        izq = np.array(im)
        out.append(np.concatenate([izq, izq], 1))
    return out


def silueta(m: nw.Malla) -> np.ndarray:
    """Sombra borrosa del avión en el suelo de la elección (256, negro con alfa), en las UV de ese plano."""
    s = 4
    im = Image.new('L', (256 * s, 256 * s), 0)
    dr = ImageDraw.Draw(im)
    p = np.stack([0.5 + m.pos[:, 0] * 0.038, 0.2 + (m.pos[:, 2] + 3.16) * 0.0397], 1) * 256 * s
    for t in m.tris:
        dr.polygon([tuple(p[i]) for i in t], fill=255)
    a = np.array(im.resize((256, 256), Image.BOX), np.float32)
    k = np.maximum(a, np.array(Image.fromarray(a.astype(np.uint8)).filter(ImageFilter.GaussianBlur(4)), np.float32))
    k = np.array(Image.fromarray(k.astype(np.uint8)).filter(ImageFilter.GaussianBlur(2.5)))
    return np.stack([np.zeros_like(k)] * 3 + [k], -1)


# Materiales del exterior: el juego no usa los del NDXR sino los de una tabla (MATE) que va en cada entrada de pintura
# (hijo (0, 1)), con una fila por polígono del exterior en orden. De los siete de la plantilla se aprovechan tres.
MAT_PINTURA, MAT_MECANICA, MAT_CRISTAL = 0, 3, 5
CUPULA_OBJ = 61                                   # objeto «canp» de la plantilla: polígono 1 = cristal


def materiales_exterior(mate: bytes, objs, mecanicos) -> bytes:
    """MATE del exterior con cada polígono en su material: los de `mecanicos` {(objeto, polígono)} con las texturas
    mecánicas, los de cristal con las del cristal y los demás opacos con la pintura."""
    b = bytearray(mate)
    n_pol, (om, op) = struct.unpack_from('>H', b, 6)[0], struct.unpack_from('>2I', b, 12)
    if n_pol != sum(len(o.polis) for o in objs):
        raise SystemExit('la tabla de materiales de la pintura no es la del exterior')
    k = 0
    for i, o in enumerate(objs):
        for q, pol in enumerate(o.polis):
            if pol.tipo_vert == 7:
                struct.pack_into('>H', b, op + 16 * k + 2, MAT_MECANICA if (i, q) in mecanicos else MAT_PINTURA)
            k += 1
    for mat, hs in ((MAT_MECANICA, H_MEC), (MAT_CRISTAL, H_CRISTAL)):
        o = struct.unpack_from('>I', b, om + 16 * mat)[0]
        for j, h in enumerate(hs):
            struct.pack_into('>I', b, o + 0x20 + 24 * j, h)
    return bytes(b)


def mover(m: nw.Malla, d) -> nw.Malla:
    return nw.Malla(m.pos - d, m.nrm, m.tan, m.bit, m.uv, m.tris)


# Alas que se ven desde la cabina: triángulos del cuerpo con todos los vértices fuera del fuselaje (|x|) y a la
# altura del ala (z), más flaps y alerones (objetos 62-65 del exterior), quietos.
ALAS_X, ALAS_Z = 0.95, (-1.6, 2.7)


def alas(mo) -> nw.Malla:
    """Hijo 16: lo único que el juego dibuja del avión en la vista de cabina, además de la cabina (el F-2A
    solo lleva ahí las alas y los pilones). Si llevara el fuselaje, rodearía el ojo del piloto."""
    c = mo.cuerpo.pos[mo.cuerpo.tris]
    s = (np.abs(c[..., 0]) > ALAS_X).all(1) & (c[..., 2] > ALAS_Z[0]).all(1) & (c[..., 2] < ALAS_Z[1]).all(1)
    return pz.unir(pz.parte(mo.cuerpo, s), *(mo.piezas[ob][0][1] for ob in (62, 63, 64, 65)))


def construir(receta: dict, d: Disco, vista: Path | None):
    hueco = receta['hueco']
    av = modelo_propio.avion()
    pil, pil_tex = piloto_ac6.extraer(d)
    mo = harrier.montar(av.cuerpo, av.dom, av.nombres, av.cupula, propio=True, piloto_ac6=pil)
    rm = tp.Texturas(av)
    difusas = [rm.difusa(e) for e in receta['pinturas']]
    oscuro = punto_oscuro(difusas[0])

    modelo = d.entry(hueco['modelo'])
    hijos = {}
    # ---- Exterior: fuselaje, mecánica y cristal en el objeto 0; cada pieza móvil en el suyo.
    ext = fhm_get(modelo, (0, EXTERIOR))
    _, objs = ndxr.leer(ext, geometria=False)
    partes = nw.trozos(mo.cuerpo)
    if len(partes) > 2:
        raise SystemExit(f'el fuselaje necesita {len(partes)} polígonos y el hueco tiene 2')
    nuevos = {(0, i): m for i, m in zip((0, 2), partes)}
    (nuevos[(0, 3)],) = nw.trozos(mo.mecanica)
    nuevos[(0, 5)] = mo.luces
    nuevos[(CUPULA_OBJ, 1)] = mo.cristal
    mecanicos = {(0, 3)}
    ext = me.cambiar_texturas(ext, objs[0].polis[3].mats[0], H_MEC)
    for ob, q in ((0, 5), (CUPULA_OBJ, 1)):
        ext = me.cambiar_texturas(ext, objs[ob].polis[q].mats[0], H_CRISTAL)
    if mo.rehuesos:     # objetos enganchados a otro hueso (cabecera del objeto: hueso único s16 en +0x28)
        ext = bytearray(ext)
        for ob, h in mo.rehuesos.items():
            struct.pack_into('>h', ext, objs[ob].cab + 0x28, h)
        ext = bytes(ext)
    for ob, ((tex, m),) in mo.piezas.items():
        pol = objs[ob].polis[0]
        if pol.tipo_vert != 7:
            raise SystemExit(f'el objeto {ob} no admite una pieza con cuatro texturas')
        nuevos[(ob, 0)] = mover(m, mo.huesos[ob])
        if tex == 'mecanica':
            ext = me.cambiar_texturas(ext, pol.mats[0], H_MEC)
            mecanicos.add((ob, 0))
    hijos[EXTERIOR] = nw.reconstruir(ext, nuevos)
    print(f"  {receta['nombre']}: {sum(len(m.tris) for m in nuevos.values())} triángulos en {len(mo.piezas) + 1} objetos")

    # ---- Animaciones y esqueleto.
    esq = an.Esqueleto(fhm_get(modelo, (0, 2)), fhm_get(modelo, (0, 3)))
    for h, (t, g) in mo.animadas.items():
        ruta = (0, 1, esq.fichero[h])
        b = fhm_get(modelo, ruta)
        hijos[ruta[1:]] = an.escribir(b, t, g or an.giro_original(b))
    esq2 = an.Esqueleto(fhm_get(modelo, (0, 10)), fhm_get(modelo, (0, 3)))
    puntos = {h: t for h, t in mo.fijos.items() if h < 157}
    for h in (4, 6, 8, 12):
        hijos[h] = esq.copiar_puntos(fhm_get(modelo, (0, h)), puntos)
    original, original2 = (an.Esqueleto(fhm_get(modelo, (0, k)), fhm_get(modelo, (0, 3))) for k in (2, 10))

    def igual(h):
        """El mismo punto en el segundo esqueleto, que lleva en otro orden los de los pilones y las balizas."""
        grupo = next((g for g in (range(132, 136), range(137, 143), range(144, 148), range(149, 153), range(116, 118)) if h in g), [h])
        return min(grupo, key=lambda k: np.abs(original2.traslacion(k) - original.traslacion(h))[:2].sum())
    for e, donde in ((esq, lambda h: h), (esq2, igual)):
        for h, t in mo.fijos.items():
            e.poner(donde(h), t, (0, 0, 0) if h in (167, 171, 174, 184, 187) else None)
    hijos[2], hijos[10] = bytes(esq.b), bytes(esq2.b)

    # ---- Lejano (una textura, todo en el cuerpo y sin tren) y sombras.
    movil = [m for ob, ((tex, m),) in mo.piezas.items() if tex == 'pintura']
    cup = nw.Malla(mo.cristal.pos, mo.cristal.nrm, mo.cristal.tan, mo.cristal.bit,
                   np.tile(np.array(oscuro, float), (len(mo.cristal.pos), 1)), mo.cristal.tris)
    entero = pz.unir(mo.cuerpo, cup, *movil)
    # Sombra: volumen de sombra como el del F-2A (volumen_sombra.py). Antes era la malla simplificada, con normales
    # suaves y sin aristas de grosor cero: el juego la estiraba en rayas translúcidas (captura del usuario del 14/12).
    sombra = vs.volumen(pz.unir(mo.cuerpo, cup, mo.piezas[1][0][1], mo.piezas[4][0][1]))
    vista_alas = alas(mo)
    trozo = nw.trozos(vista_alas)
    if len(trozo) > 1:
        raise SystemExit(f'las alas de la vista de cabina necesitan {len(trozo)} polígonos y hay 1')
    hijos[LOD] = nw.reconstruir(fhm_get(modelo, (0, LOD)), {(0, 0): trozo[0]})
    nd = fhm_get(modelo, (0, SOMBRA))
    _, ob_s = ndxr.leer(nd, geometria=False)
    t_sombra = nw.trozos(sombra)
    if len(t_sombra) > 1:
        raise SystemExit(f'la sombra necesita {len(t_sombra)} polígonos y hay 1')
    nuevos = {(0, 0): t_sombra[0]}
    for i, o in enumerate(ob_s):
        if i and o.hueso in SOMBRA_PIEZAS:
            ob = SOMBRA_PIEZAS[o.hueso]
            nuevos[(i, 0)] = vs.volumen(mover(mo.piezas[ob][0][1], mo.huesos[ob]), largo=9.0, minimo=0.0, dentro=0.004)
    hijos[SOMBRA] = nw.reconstruir(nd, nuevos)
    print(f'  alas de la cabina {len(vista_alas.tris)} triángulos, sombra {sum(len(m.tris) for m in nuevos.values())}')
    nd = fhm_get(modelo, (0, SOMBRA_SEL))
    _, ob_s = ndxr.leer(nd, geometria=False)
    mat = ob_s[0].polis[0].mats[0]
    hs = [struct.unpack_from('>I', nd, mat + 0x20 + 24 * k)[0] for k in range(struct.unpack_from('>H', nd, mat + 10)[0])]
    hijos[SOMBRA_SEL] = me.cambiar_texturas(nd, mat, [H_SOMBRA] + hs[1:])

    # ---- Cabina propia de primera persona (hijo 15 y su MATE, hijo 21).
    u, v, w, h = me.zona_cristal('cupula')
    hijos[CABINA], hijos[MATE], extra_cabina, resumen = cabina_propia.montar(
        (u + w / 2, v + h / 2), H_CRISTAL, fhm_get(modelo, (0, CABINA)), fhm_get(modelo, (0, MATE)))
    print(f'  {resumen}')

    # ---- Texturas del modelo: oclusión y normales del cuerpo, y las añadidas.
    tex = fhm_get(modelo, (0, TEXTURAS))
    # El F-2A ocupa 8 MB y el hangar reserva poco más por avión: la oclusión, que es suave, va a 1024.
    for i, im in ((TEX_OCLUSION, a_tam(rm.textura_oclusion(), 1024)), (TEX_NORMALES, a_tam(rm.textura_normales()))):
        tex = tw.redimensionar(tex, i, im.shape[1], im.shape[0])
        tex = tw.poner(tex, i, im)
    extra = list(zip(H_MEC, (0, 2, 0, 0), piloto_ac6.pegar(textura_mecanica(), pil_tex)))
    cd, cb = me.pintar_cristal()
    extra += [(H_CRISTAL[0], 2, cd), (H_CRISTAL[1], 0, cb), (H_SOMBRA, 2, silueta(entero))] + extra_cabina
    for hs_, fmt, im in extra:
        tex = me.anadir(tex, hs_, fmt, im.shape[1], im.shape[0])
        tex = tw.poner(tex, len(tw.listar(tex)) - 1, im)
    hijos[TEXTURAS] = tw.compactar(tex)
    print(f'  texturas del modelo {len(hijos[TEXTURAS]) / 1048576:.1f} MB')
    for k, nd in hijos.items():
        modelo = fhm_replace(modelo, (0, *k) if isinstance(k, tuple) else (0, k), nd)
    # ---- Armas especiales: los hijos 1-4 de la entrada son los modelos de las especiales por casilla. Los de la
    # plantilla son los suyos (LASM, QAAM...), así que se cambian por los del repertorio de la receta.
    for k, (arma, ent, hijo) in enumerate(receta.get('armas', {}).get('modelos', []), 1):
        modelo = fhm_replace(modelo, (k,), fhm_get(d.entry(ent), (hijo,)))
        print(f'  especial {k}: {arma} (entrada {ent}, hijo {hijo})')
    # ---- Silueta del indicador de daños del HUD (hijo 5).
    modelo = fhm_replace(modelo, (5,), silueta_hud.con_hd(tw.poner(fhm_get(modelo, (5,)), 0, silueta_hud.silueta(av)),
                                                          silueta_hud.silueta(av, 128 * silueta_hud.HD)[..., 3]))
    # ---- Sonido: motor y empuje a fondo propios en el banco de la plantilla (hijo 7); los comunes se quedan.
    if receta.get('sonido') == 'motor_propio':
        orig = fhm_get(modelo, (7,))
        nub = sonido.banco(orig, motor_propio.motor(), motor_propio.empuje())
        modelo = fhm_replace(modelo, (7,), nub)
        print(f'  sonido: motor propio, banco {len(orig) // 1024} -> {len(nub) // 1024} KB')
    entradas = [(hueco['modelo'], modelo)]
    ext2 = hijos[EXTERIOR]

    # Pinturas: difusa y brillo; parámetros de vuelo con las proporciones de la receta.
    brillo = a_tam(rm.textura_brillo(), 1024)
    # Se pinta a 4096 y se entrega a 2048: con 4096 la pintura no cabe en la memoria que el juego reserva al avión
    # en el hangar, el recurso llega nulo y el juego se cierra (prueba-20261214-045032).
    # Va en DXT1 (2 MB): en ARGB, como la del juego pero a 2048, eran 16 MB por pintura y con el modelo de 36 MB el
    # hangar se quedaba sin memoria al pasar de una a otra (cierres del 14/12/2026).
    difusas = [a_tam(x) for x in difusas]
    # Las pinturas de más repiten la última plantilla: el juego admite hasta 35 por avión.
    for k in range(len(difusas)):
        j = min(k, len(hueco['pinturas']) - 1)
        ent = hueco['pinturas'][j]
        p = d.entry(ent)
        nt = fhm_get(p, (0, 3))
        for i, im in ((0, difusas[k]), (1, brillo)):
            nt = tw.redimensionar(nt, i, im.shape[1], im.shape[0], 0)
            nt = tw.poner(nt, i, im)
        p = fhm_replace(p, (0, 3), tw.compactar(nt))
        p = fhm_replace(p, (0, 1), materiales_exterior(fhm_get(p, (0, 1)), objs, mecanicos))
        if 'ficha' in receta:
            p = ficha.poner(p, d, receta['ficha']['pinturas'][k], receta['ficha']['descripcion'])
        ref = fhm_get(d.entry(receta['referencia']['ac6_parametros'][j]), (3,))
        par, r = parametros(ref, receta['estadisticas_pw'], receta['referencia']['estadisticas_pw'])
        p = fhm_replace(p, (3,), par)
        entradas.append((ent, p))
    huella = struct.unpack_from('>4f', par, 968 - 544)
    print(f"  proporciones: " + ', '.join(f'{k} {v:.3f}' for k, v in r.items()))
    print(f'  huella de parámetros [968..980] = {[round(x, 4) for x in huella]}')

    if vista:
        vista.mkdir(parents=True, exist_ok=True)
        _, ob = ndxr.leer(ext2, geometria=True)
        ndxr.a_obj(ob, str(vista / 'exterior.obj'))
        for k, dfs in enumerate(difusas):
            Image.fromarray(dfs).save(vista / f'pintura{k}.png')
        Image.fromarray(brillo).save(vista / 'brillo.png')
    return entradas


def a_tam(im, lado=2048):
    """Reduce una textura al lado dado promediando bloques (nunca agranda)."""
    if im.shape[1] <= lado:
        return im
    return np.array(Image.fromarray(im).resize((lado, im.shape[0] * lado // im.shape[1]), Image.BOX))


def empaquetar(entradas: list, d: Disco, salida: Path, en_hueco=False, aviones=None):
    """entradas: [(fila de la plantilla, datos)], de cada avión el modelo y detrás sus pinturas. Cada una va en una fila
    nueva tras las del disco, en orden. aviones: [(plantilla, número de entradas)] en ese mismo orden (AC6AV002); sin
    ella, un paquete AC6AV001 de un solo avión."""
    filas, blob = [], bytearray()
    if en_hueco:
        entradas = list({p: (p, x) for p, x in reversed(entradas)}.values())[::-1]   # la primera de cada fila
    for n, (plantilla, datos) in enumerate(entradas):
        i = plantilla if en_hueco else len(d.entries) + n
        c = pac_compress(datos, i)
        print(f'  entrada {i}: {len(datos) / 1048576:.1f} MB en memoria')
        e = d.entries[plantilla]
        grupo = (e.group | 0x01000000) & ~0x00020000
        filas.append(struct.pack('<4IQ', i, grupo, len(c), len(datos), len(blob)))
        blob += c
        blob += b'\0' * ((-len(blob)) % 0x800)
    lista = b''
    if aviones and not en_hueco:
        primera = len(d.entries)
        for plantilla, n in aviones:
            lista += struct.pack('<4I', plantilla, primera, n, 0)
            primera += n
    magia, extra = (b'AC6AV002', len(aviones)) if lista else (b'AC6AV001', 0)
    cab = magia + struct.pack('<II', len(filas), extra) + hashlib.sha256(d.tbl_raw).digest() + lista + b''.join(filas)
    cab += b'\0' * ((-len(cab)) % 0x1000)
    salida.parent.mkdir(parents=True, exist_ok=True)
    salida.write_bytes(cab + bytes(blob))
    print(f'-> {salida} ({len(filas)} entradas, {(len(cab) + len(blob)) / 1048576:.1f} MB)')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--disco', type=Path, default=DISCO, help='carpeta con DATA.TBL y DATA00/01.PAC')
    ap.add_argument('--iso', type=Path, help='ISO de AC6, si no hay carpeta con los datos')
    ap.add_argument('--salida', type=Path, required=True)
    ap.add_argument('--vista', type=Path, help='carpeta para un .obj y la pintura de comprobación')
    ap.add_argument('--prueba-en-hueco', action='store_true',
                    help='solo pruebas locales: escribe el avión sobre su plantilla (p. ej. el F-2A); nunca se instala')
    ap.add_argument('--dlc', type=Path, help='carpeta dlc del juego (pinturas DLC que usan los aviones; opcional)')
    ap.add_argument('recetas', nargs='*', type=Path)
    a = ap.parse_args()
    recetas = [(r, json.loads(r.read_text(encoding='utf-8')))
               for r in (a.recetas or sorted((AQUI / 'recetas').glob('*.json')))]
    recetas.sort(key=lambda x: x[1].get('orden', 99))     # orden del hangar: Harrier 16.º, S/MTD 17.º
    d = Disco(a.disco, a.iso)
    entradas, aviones = [], []
    for r, receta in recetas:
        print(f'{r.name}:')
        if receta.get('constructor') == 'f15mtd':          # diseño sobre un avión de AC6 (f15mtd.py)
            import f15mtd
            nuevas = f15mtd.entradas(d, receta, a.dlc)
        else:
            nuevas = construir(receta, d, a.vista)
        entradas += nuevas
        aviones.append((receta.get('plantilla', 5), len(nuevas)))
    empaquetar(entradas, d, a.salida, a.prueba_en_hueco, aviones)


if __name__ == '__main__':
    main()
