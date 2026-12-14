"""Cabina (hijo 15 del modelo, más su MATE, hijo 21) con la cabina de Project Wingman (StaticMesh *Cockpit).

La cabina de la plantilla no se conserva: su geometría queda degenerada y la de PW ocupa los polígonos del
objeto 0 (el puesto entero, quieto) y la cúpula el objeto 1 (el cristal, con mezcla). El NDXR no admite
polígonos nuevos, así que se reparte por los que hay:
    polígono 0 (vértices con tangente, difusa + normales + brillo): lo del puesto más cerca del ojo;
    polígonos 2 y 3 (difusa + brillo) y 1 (difusa): el resto, por cercanía al ojo;
    polígono 4 (difusa, sin luz): las pantallas de los MFD, que brillan solas.
Los materiales de esos polígonos se apuntan a un atlas propio de 4096 (H_CABINA) en el NDXR y en el MATE:
cuatro cuadrantes de 2048 con las texturas de PW del puesto, los paneles (interruptores y diales), el asiento
y la pantalla del radar.

Los recursos de PW se leen en el equipo del jugador; nada de esto va al repositorio ni al instalador.
"""
import struct

import numpy as np
from PIL import Image

import mecanica as me
import ndxr
import ndxr_escribir as nw
import piezas as pz
import unreal_datos as ue
from remaster import mascara_uv, rellenar

H_CABINA = (0x1000FA08, 0x1000FA09, 0x1000FA0A)   # difusa (DXT1), normales (DXT5), brillo (DXT1)
ATLAS, CUARTO = 4096, 2048
# Material de la StaticMesh -> qué es.
PUESTO, PANELES, ASIENTO, CUPULA, MFD = 3, 4, 0, 1, (2, 5)
TEX_PUESTO = 'Game/Assets/Objects/Aircraft/AV8/Textures/Cockpit/T_AV8_B_Cockpit'
TEX_PANELES = 'Game/Assets/Materials/AircraftMaterials/Cockpit/T_Cockpit_PanelElements'
TEX_RADAR = 'Game/Assets/Materials/AircraftMaterials/MFD/T_F16C_RadarNSight_E'
# Cuadrante del atlas (columna, fila) de cada grupo.
CUADRANTE = {'puesto': (0, 0), 'paneles': (1, 0), 'asiento': (0, 1), 'mfd': (1, 1)}
# Ojo del piloto en ejes de AC6 (hueso 129 de la plantilla): el reparto por polígonos va por cercanía.
OJO = np.array([0.0, 0.94, 6.0])
# Byte de luz del material (byte 3): 2 = con luz, como el polígono 0; 0 = sin luz (pantallas).
CON_LUZ, SIN_LUZ = 2, 0


def _lee(pak, ruta, tam=CUARTO) -> np.ndarray:
    return np.array(ue.textura(pak, ruta).convert('RGB').resize((tam, tam), Image.LANCZOS), np.float32)


def _juego_de_texturas(pak, bc, n, orm, emisiva=None):
    """Difusa (con la oclusión de PW, que AC6 no tiene aparte), normales de AC6 (Y en verde, X en alfa) y
    brillo, todo a 2048."""
    col, nor, o = _lee(pak, bc), _lee(pak, n), _lee(pak, orm)
    dif = col * (0.4 + 0.6 * o[..., :1] / 255)
    if emisiva is not None:
        dif = dif + _lee(pak, emisiva)
    nm = np.zeros((CUARTO, CUARTO, 4), np.float32)
    nm[..., 1], nm[..., 3] = nor[..., 1], nor[..., 0]
    bri = np.repeat(((255 - o[..., 1]) * 0.6)[..., None], 3, 2)
    return dif, nm, bri


def atlas(pak, receta, mallas: dict):
    """Las tres texturas del atlas (uint8): mallas = {grupo: Malla con las UV de PW} para rellenar bordes."""
    s = receta['asiento']
    fuentes = {
        'puesto': _juego_de_texturas(pak, f'{TEX_PUESTO}_BC', f'{TEX_PUESTO}_N', f'{TEX_PUESTO}_ORM'),
        'paneles': _juego_de_texturas(pak, f'{TEX_PANELES}_BC', f'{TEX_PANELES}_N', f'{TEX_PANELES}_ORM',
                                      f'{TEX_PANELES}_E'),
        'asiento': _juego_de_texturas(pak, f'{s}_BaseColor', f'{s}_Normal', f'{s}_OcclusionRoughnessMetallic'),
    }
    radar = _lee(pak, TEX_RADAR)
    plano = np.zeros((CUARTO, CUARTO, 4), np.float32)
    plano[..., 1] = plano[..., 3] = 128
    fuentes['mfd'] = (radar * 0.8 + np.array([4, 10, 8], np.float32), plano, np.full((CUARTO, CUARTO, 3), 140, np.float32))
    out = [np.zeros((ATLAS, ATLAS, c), np.float32) for c in (3, 4, 3)]
    out[1][..., 1] = out[1][..., 3] = 128
    for g, texs in fuentes.items():
        cx, cy = CUADRANTE[g]
        m = mallas[g]
        masc = mascara_uv(m.uv, m.tris, CUARTO) if g != 'mfd' else np.ones((CUARTO, CUARTO), bool)
        for o, t in zip(out, texs):
            o[cy * CUARTO:(cy + 1) * CUARTO, cx * CUARTO:(cx + 1) * CUARTO] = rellenar(t, masc)
    out[1][..., 0] = out[1][..., 2] = 255
    return [np.clip(o + 0.5, 0, 255).astype(np.uint8) for o in out]


def _al_atlas(m: nw.Malla, grupo: str) -> nw.Malla:
    cx, cy = CUADRANTE[grupo]
    uv = (np.clip(m.uv, 0.0005, 0.9995) + (cx, cy)) / 2
    return nw.Malla(m.pos, m.nrm, m.tan, m.bit, uv, m.tris)


def _por_cercania(m: nw.Malla) -> nw.Malla:
    d = np.linalg.norm(m.pos[m.tris].mean(1) - OJO, axis=1)
    return nw.Malla(m.pos, m.nrm, m.tan, m.bit, m.uv, m.tris[np.argsort(d, kind='stable')])


def _cortar(m: nw.Malla, a: int, b: int) -> nw.Malla:
    return pz.parte(m, np.isin(np.arange(len(m.tris)), np.arange(a, b)))


def _material(b: bytes, mat: int, hashes, luz: int) -> bytes:
    b = bytearray(me.cambiar_texturas(b, mat, hashes))
    b[mat + 3] = luz
    return bytes(b)


def montar(pak, receta, convertir, cristal_uv, cristal_hashes, nd: bytes, mate: bytes):
    """Devuelve (hijo 15, hijo 21, [(hash, formato, imagen)] para el NTXR, resumen)."""
    partes = ue.malla_estatica(pak, receta['cabina'])
    por_mat = {}
    for p in partes:
        por_mat.setdefault(p['material'], []).append(convertir(p))
    uno = {k: pz.unir(*v) if len(v) > 1 else v[0] for k, v in por_mat.items()}
    grupos = {'puesto': uno[PUESTO], 'paneles': uno[PANELES], 'asiento': uno[ASIENTO],
              'mfd': pz.unir(*(uno[k] for k in MFD))}
    texturas = atlas(pak, receta, grupos)
    g = {k: _al_atlas(v, k) for k, v in grupos.items()}

    puesto = _por_cercania(g['puesto'])
    n0 = min(nw.MAX_TRIS, len(puesto.tris))
    resto = _por_cercania(pz.unir(_cortar(puesto, n0, len(puesto.tris)), g['paneles'], g['asiento']))
    _, objs = ndxr.leer(nd, geometria=False)
    pol = objs[0].polis
    if pol[0].tipo_vert != 7 or any(pol[k].tipo_vert != 6 for k in (1, 2, 3, 4)):
        raise SystemExit('la cabina de la plantilla no tiene los polígonos esperados')
    nuevos = {(0, 0): _cortar(puesto, 0, n0)}
    k = 0
    for p in (2, 3, 1):
        if k < len(resto.tris):
            nuevos[(0, p)] = _cortar(resto, k, min(k + nw.MAX_TRIS, len(resto.tris)))
            k += nw.MAX_TRIS
    if k < len(resto.tris):
        raise SystemExit(f'la cabina de PW tiene {len(resto.tris) - k} triángulos de más')
    nuevos[(0, 4)] = g['mfd']
    cup = uno[CUPULA]
    nuevos[(1, 0)] = nw.Malla(cup.pos, cup.nrm, cup.tan, cup.bit,
                              np.tile(np.array(cristal_uv, float), (len(cup.pos), 1)), cup.tris)

    # Materiales: los mismos polígonos en el NDXR (cabecera de polígono) y en el MATE (tabla propia).
    _, nm_, npl, _ = struct.unpack_from('>4s3H', mate, 0)
    om, op, _ = struct.unpack_from('>3I', mate, 12)

    def mat_mate(i_pol):
        return struct.unpack_from('>I', mate, om + 16 * struct.unpack_from('>H', mate, op + 16 * i_pol + 2)[0])[0]
    dif, nor, bri = H_CABINA
    cambios = {0: ((dif, nor, bri), CON_LUZ), 2: ((dif, bri), CON_LUZ), 3: ((dif, bri), CON_LUZ),
               1: ((dif,), CON_LUZ), 4: ((dif,), SIN_LUZ)}
    for p, (hs, luz) in cambios.items():
        nd = _material(nd, pol[p].mats[0], hs, luz)
        mate = _material(mate, mat_mate(p), hs, luz)
    # La cúpula, con el cristal del exterior (difusa y brillo), en el NDXR y en el MATE.
    nd = me.cambiar_texturas(nd, objs[1].polis[0].mats[0], cristal_hashes)
    mate = me.cambiar_texturas(mate, mat_mate(len(objs[0].polis)), cristal_hashes)

    hijo = nw.reconstruir(nd, nuevos)
    extra = [(H_CABINA[0], 0, texturas[0]), (H_CABINA[1], 2, texturas[1]), (H_CABINA[2], 0, texturas[2])]
    resumen = (f'cabina {sum(len(m.tris) for m in nuevos.values())} triángulos '
               f'(puesto {len(grupos["puesto"].tris)}, paneles {len(grupos["paneles"].tris)}, '
               f'asiento {len(grupos["asiento"].tris)}, cúpula {len(cup.tris)})')
    return hijo, mate, extra, resumen

