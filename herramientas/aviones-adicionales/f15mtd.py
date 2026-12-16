"""F-15 S/MTD (avión 17 del mod): diseño sobre el F-15E de AC6 (entrada 378), con piezas propias hechas por código.

El S/MTD (USAF 71-0290) era un F-15B biplaza con:
  - canards sobre las tomas, derivados de los estabilizadores del F/A-18 (unos 20° de diedro hacia arriba);
  - toberas 2D rectangulares con vectorización de ±20° y reversa;
  - sin los depósitos conformes (CFT) del F-15E.
Aquí solo se monta y se mira (vistas de Blender); el paquete del juego viene después.

    python f15mtd.py CARPETA [--blender RUTA]
"""
import argparse
import json
import struct
import subprocess
import sys
import time
from pathlib import Path

import numpy as np
from PIL import Image

AQUI = Path(__file__).resolve().parent
sys.path[:0] = [str(AQUI), str(AQUI.parent / 'modelos'), str(AQUI.parent / 'traduccion')]

from disco import Disco  # noqa: E402
from ac6_formatos import fhm_get  # noqa: E402
import ndxr  # noqa: E402
import ntxr  # noqa: E402
import animaciones as an  # noqa: E402
import vista_blender as vb  # noqa: E402

F15E = 378
PINTURAS = (379, 380, 381)
EXTERIOR, SOMBRA, TEXTURAS = 14, 18, 20


class Malla:
    def __init__(self, pos, nrm, uv, tris):
        self.pos, self.nrm, self.uv, self.tris = (np.asarray(pos, float), np.asarray(nrm, float),
                                                  np.asarray(uv, float), np.asarray(tris, int).reshape(-1, 3))


def unir(mallas):
    pos, nrm, uv, tris, n = [], [], [], [], 0
    for m in mallas:
        pos.append(m.pos); nrm.append(m.nrm); uv.append(m.uv); tris.append(m.tris + n); n += len(m.pos)
    return Malla(np.vstack(pos), np.vstack(nrm), np.vstack(uv), np.vstack(tris))


def mundo(esq: an.Esqueleto, h: int) -> np.ndarray:
    t = np.zeros(3)
    while 0 <= h < esq.n:
        t += esq.traslacion(h)
        h = esq.padre[h]
        if h == 0xFFFFFFFF:
            break
    return t


def f15e(d: Disco):
    """Exterior del F-15E en ejes de AC6 (x izquierda, y arriba, z morro): [(nombre del objeto, malla)] y la difusa."""
    ent = d.entry(F15E)
    ext = fhm_get(ent, (0, EXTERIOR))
    esq = an.Esqueleto(fhm_get(ent, (0, 2)), fhm_get(ent, (0, 3)))
    h, objs = ndxr.leer(ext)
    out = []
    for ob in objs:
        base = mundo(esq, ob.hueso) if ob.hueso >= 0 else np.zeros(3)
        for pl in ob.polis:
            if not pl.caras or not pl.uv:
                continue
            nrm = pl.nrm if len(pl.nrm) == len(pl.pos) else [(0, 1, 0)] * len(pl.pos)
            out.append((ob.nombre.split('_')[0], Malla(np.asarray(pl.pos) + base, nrm, pl.uv, pl.caras)))
    # Una sola difusa (la de la pintura, entrada 379, hijo (0, 3)) para todo el exterior.
    pin = fhm_get(d.entry(PINTURAS[0]), (0, 3))
    dif = ntxr.decodificar(pin, ntxr.listar(pin)[0])
    return out, dif


# ---- Piezas propias -----------------------------------------------------------------------------------------------
# Medidas del F-15E de AC6 (metros; x izquierda, y arriba, z morro): toberas redondas centradas en x = ±0,78, y = 0,
# radio ~0,62, de z = -2,45 a -2,9 (pétalos hasta -3,7); tomas de x = 0,5 a 1,9 y de y = -0,8 a 0,65 entre z = 4 y 7,5.
TOBERA_X, TOBERA_Y, TOBERA_R, TOBERA_Z0 = 0.78, 0.0, 0.66, -2.25
# Tobera 2D del S/MTD, medida en la guía del usuario (vistas del FS15MTD, 15/12/2026; escala 49,6 px/m):
#   - los carenados redondos de los motores se cuadran hacia atrás (CUADRA_Z0 -> TOBERA_Z0, deformando el cuerpo);
#   - de ahí sale una caja de techo plano, más angosta que el carenado (TOBERA_ANCHO x TOBERA_ALTO en TOBERA_Z1);
#   - a cada lado, una placa vertical oscura que sobresale arriba y abajo, hasta la boca (TOBERA_Z2);
#   - entre las placas, el flap de arriba y el de abajo, convergentes, con la abertura oscura en medio;
#   - en el techo y en la panza, antes de los flaps, el panel de rejillas de la reversa.
CABINA_FUERA = 16                    # hijo con lo que se ve desde la cabina (cuerpo, alas, pilones)
CUADRA_Z0 = -0.3                     # desde aquí el lomo redondo de cada motor se va aplanando hacia la caja
CUADRA_ALCANCE = 0.32                # hasta TOBERA_R + esto del eje del motor
# Fotos del avión real y de maquetas (usuario, 15/12, 20:40): las dos cajas casi se tocan, son tan anchas como los
# carenados de los motores y de metal oscuro sin pintar; la rejilla de la reversa ocupa casi todo el techo.
TOBERA_ANCHO, TOBERA_ALTO, TOBERA_SALIDA = 1.34, 0.92, 0.46
TOBERA_Z1, TOBERA_Z2 = -3.35, -4.1
# Rejilla de la reversa: REJ_N listones cada REJ_PASO desde REJ_Z0 hacia atrás, con dos largueros a lo largo.
REJ_Z0, REJ_N, REJ_PASO, REJ_ANCHO = TOBERA_Z1 + 0.98, 11, 0.085, 0.42
TOBERA_PLACA = 0.05                  # grosor de las placas de los lados
# Canards (estabilizadores del F/A-18 en el avión real): raíz en el hombro de la toma (borde de arriba y de fuera,
# y = 0,63..0,66 de z = 5,5 a 8,5), justo detrás del final de la cúpula (z = 6,86), con 20° de diedro. Hasta el 16/12
# nacían a media altura del costado, eran casi el doble de largos (raíz de 7,84 a 4,70, tocando el ala) y se veían
# planos; corregidos con la imagen de referencia del usuario (16/12/2026).
CANARD_RAIZ_X, CANARD_RAIZ_Y = 1.42, 0.66
CANARD_RAIZ_Z = (7.10, 5.30)         # borde de ataque y de salida en la raíz
CANARD_PUNTA_Z = (5.85, 5.00)        # ídem en la punta
CANARD_ENVERGADURA = 2.10            # a lo largo del canard, de la raíz a la punta
CANARD_DIEDRO = 20.0
# Pilones (pedido del usuario, 16/12/2026: «la ubicación de los pilones basada en el diseño del Harrier, con las armas
# de este F-15»): cuatro por ala, como el Harrier. El exterior lleva los misiles de serie; los dos del medio, la primera
# especial; el interior, la segunda (o la primera también, si se lleva una sola). El port reparte los puntos de armas
# del esqueleto del F-15E en ellos según la elección (ac6_aircraft16.cpp, kSmtdLoadout: los mismos números).
# x: (centro z, abajo y); el intradós del ala está en y = 0,21..0,23 de x = 2,1 hacia fuera (medido el 16/12).
PILONES = {2.45: 1.55, 3.25: 1.00, 4.05: 1.30, 4.85: 0.90}
PILON_ABAJO, PILON_ARRIBA, PILON_LARGO, PILON_ANCHO = -0.08, 0.30, 1.60, 0.09
PUNTO_BAJO, PUNTO_ADELANTE = 0.15, 0.40   # el arma cuelga algo por debajo y por delante del centro (como el Harrier)
MSL_VIEJO = (3.34, -0.10, 3.80)           # misiles de serie del F-15E (ids 65 y 66), en el pilón del ala que ya no está

def normales(pos, tris):
    n = np.zeros_like(pos)
    a, b, c = pos[tris[:, 0]], pos[tris[:, 1]], pos[tris[:, 2]]
    f = np.cross(b - a, c - a)
    for k in range(3):
        np.add.at(n, tris[:, k], f)
    return n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)


def uv_pintura(dz_arriba=0.0, dx_abajo=0.0, dz_abajo=0.0, solo_arriba=False, espejo_z=None):
    """UV de la pintura del F-15E para una pieza propia, con el mismo texturizado que el avión (paneles, desgaste):
    la difusa lleva el avión visto desde arriba en un mapa plano (u = 0,5669 - 0,0508·x, v = 0,7301 - 0,0508·z, medido
    en el ala y el techo) y visto desde abajo (u = 0,9898 - 0,0508·|x|, v = 0,2699 + 0,0508·z, en el ala). Las caras
    de arriba y de abajo se proyectan; los costados se despliegan desde el borde. Los desplazamientos (metros) llevan
    la proyección a una zona de pintura limpia: donde irían las toberas redondas, la difusa tiene su metal y hollín.
    espejo_z: por detrás de ese z la proyección se refleja hacia delante (z' = 2·espejo_z - z): la pieza sigue sin
    corte la chapa del carenado que tiene delante (toberas, 15/12: antes, con dz_arriba = 2,8, la caja empezaba con
    una banda de otro tono y parecía una pieza ajena al avión)."""
    def f(pos, nrm):
        p = np.asarray(pos, float)
        n = np.asarray(nrm, float)[:, :3]
        x, y, z = p[:, 0], p[:, 1], p[:, 2]
        if espejo_z is not None:
            z = np.where(z < espejo_z, 2 * espejo_z - z, z)
        costado = np.abs(n[:, 0]) > np.abs(n[:, 1])
        xd = np.where(costado, x + np.sign(n[:, 0]) * np.abs(y - TOBERA_Y) * 0.5, x)
        arriba = np.where(costado, y >= TOBERA_Y, n[:, 1] >= 0) | solo_arriba
        u = np.where(arriba, 0.5669 - 0.0508 * xd, 0.9898 - 0.0508 * (np.abs(xd) + dx_abajo))
        v = np.where(arriba, 0.7301 - 0.0508 * (z + dz_arriba), 0.2699 + 0.0508 * (z + dz_abajo))
        return np.column_stack([u, v])
    return f


UV_PILON = uv_pintura()                 # la chapa de abajo del ala en su sitio
UV_TOBERA = uv_pintura(espejo_z=-2.2)   # TOBERA_Z0 + 0,05: donde la caja sale del carenado


def lofting(anillos, uv, cerrar_ultimo=False, al_reves=False):
    """Malla que une anillos de igual número de puntos (cada uno, cerrado). uv: un solo punto de la difusa."""
    A = np.asarray(anillos, float)
    n, m = A.shape[:2]
    pos = A.reshape(-1, 3)
    tris = []
    for i in range(n - 1):
        for j in range(m):
            a, b = i * m + j, i * m + (j + 1) % m
            c, e = a + m, b + m
            tris += [(a, c, b), (b, c, e)]
    if cerrar_ultimo:
        centro = len(pos)
        pos = np.vstack([pos, A[-1].mean(0)])
        tris += [((n - 1) * m + j, centro, (n - 1) * m + (j + 1) % m) for j in range(m)]
    tris = np.array(tris)
    if al_reves:
        tris = tris[:, ::-1]
    nrm = normales(pos, tris)
    uvs = uv(pos, nrm) if callable(uv) else np.tile(uv, (len(pos), 1))
    return Malla(pos, nrm, uvs, tris)


def rect_redondo(cx, cy, ancho, alto, radio, n=24):
    """Contorno de un rectángulo de esquinas redondas (n puntos, sentido antihorario visto desde atrás)."""
    t = np.linspace(0, 2 * np.pi, n, endpoint=False)
    c, s = np.cos(t), np.sin(t)
    # superelipse: exponente alto = casi rectángulo
    e = 2.0 / max(radio, 1e-3)
    x = np.sign(c) * np.abs(c) ** (2 / e) * ancho / 2
    y = np.sign(s) * np.abs(s) ** (2 / e) * alto / 2
    return np.stack([cx + x, cy + y], 1)


def caja(x0, x1, y0, y1, z0, z1, uv):
    """Prisma recto (para placas y listones)."""
    def anillo(z):
        return [(x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z)]
    m = lofting([anillo(z0), anillo(z1)], uv, cerrar_ultimo=True)
    m2 = lofting([anillo(z1), anillo(z0)], uv, cerrar_ultimo=True)
    return unir([m, m2])


def prisma(r0, r1, uv):
    """Sólido entre dos anillos de 4 puntos, con caras por los dos lados."""
    return unir([lofting([r0, r1], uv, cerrar_ultimo=True), lofting([r1, r0], uv, cerrar_ultimo=True)])


# Flaps móviles: cada uno gira sobre su bisagra (en el techo o la panza de la caja, en TOBERA_Z1). Fuentes: NASA
# TP-2253 y TP-1890 (tobera 2D convergente-divergente: flaps de arriba y de abajo; la reversa sale por puertos arriba
# y abajo antes de la garganta) y la guía del usuario. Abiertos (como se modelan) a toda potencia, cerrados en
# ralentí (pedido del usuario, 15/12/2026): FLAP_CERRADO grados hacia el eje.
FLAP_GROSOR, FLAP_CERRADO = 0.08, 20.0
# Fuego del postquemador que asoma por las rejillas de la reversa (pedido del usuario): una placa de color fuego bajo
# los listones, en el hueso del flap contrario; al cerrarse en ralentí, ese hueso la mete dentro de la caja. El color
# es un parche propio en un hueco de la difusa de cada pintura que ninguna cara usa (FUEGO_PARCHE, en texeles de 1024).
# Estadísticas adaptadas al juego (pedido del usuario, 15/12): proporciones sobre el F-15E de AC6 que mezclan el S/MTD
# real con el F-15SMTD de Project Wingman (DB_Aircraft -> BaseStats, solo números: 3200/120/190/110/15 frente a su
# F-15E 2500/75/200/100/12,5; además CanUseAoA).
# Real (Wikipedia «F-15 STOL/MTD», AFTC 31/1/1989, SAE 901843): F-15B con F100-PW-220 (menos empuje que los -229 del
# F-15E, pero sin tanques conformados ni equipo de ataque), canards de estabilizadores del F/A-18 y toberas 2D de ±20°
# con reversa: carrera de despegue -25 %, rotación a ~68 km/h, aterrizaje en ~500 m frente a ~2300 m. No era más rápido
# que un F-15: lo suyo era el cabeceo a baja velocidad y el campo corto.
# Criterio del usuario: jugable y parecido a PW, tomando de ambos lo que sirva. Mismo orden que PW (más rápido, más
# aceleración, algo menos de alabeo, más giro y guiñada), con los dos primeros recortados para que se pueda pilotar:
# - velocidad punta ×1,12 (PW ×1,28; el real no era más rápido que un F-15): con ×1,28 llegaba a ~2500 y se estrellaba
#   en el guion de prueba, donde el F-15E llega a ~1770;
# - aceleración ×1,20 (PW ×1,6, inmanejable: de ~1700 a ~3000 en 5 s);
# - alabeo ×0,95, giro ×1,10 y guiñada ×1,20, los de PW (el giro, además, coincide con los canards y la vectorización).
# 16/12, 05:30 (pedido del usuario: giros de alta G más cerrados): giro ×1,30 y alabeo ×1,00.
AJUSTE_SMTD = {"MaxSpeed": 1.12, "Acceleration": 1.20, "RollSpeed": 1.00, "TurnSpeed": 1.30, "YawSpeed": 1.20}
BRILLO_PINTURA = (1.25, 6)    # leve: media 47 -> 65 (con 2,5 y 30 ya se ve claramente que es este mapa)   # (escala, suma) del mapa de brillo de las pinturas
FUEGO_PARCHE = (770, 16, 12)
def uv_fuego(t):
    """UV del parche de fuego: t = 0 rojo (base de la lengua) ... 1 amarillo (punta)."""
    x0, y0, n = FUEGO_PARCHE
    return ((x0 + 1.5 + (n - 3) * np.clip(t, 0, 1)) / 1024, (y0 + n / 2) / 1024)


def UV_FUEGO(pos, nrm):
    """Resplandor de las rejillas: del borde (rojo brasa, delante y detrás) al centro (naranja) a lo largo de z."""
    z = np.asarray(pos)[:, 2]
    za, zb = REJ_Z0 - 0.005, REJ_Z0 - REJ_PASO * (REJ_N - 1) - 0.035
    u, v = uv_fuego(1 - np.abs(z - (za + zb) / 2) / ((za - zb) / 2))
    return np.column_stack([np.broadcast_to(u, z.shape), np.full(z.shape, v)])


MOTOR_R = (0.30, 0.21, 0.12)   # anillo de brasa (fuera, medio, dentro) y cubo, al fondo de cada conducto


def motor_al_fondo(cx, cy, z, uv_oscuro):
    """Anillo del motor que se ve por la boca: tres anillos planos de brasa (UV del parche de fuego según el radio) y
    el cubo oscuro, de doble cara (el juego descarta las de atrás)."""
    t = np.linspace(0, 2 * np.pi, 24, endpoint=False)
    def aro(r, dz=0.0):
        return np.column_stack([cx + r * np.cos(t), cy + r * np.sin(t), np.full(24, z + dz)])
    def uv_brasa(pos, nrm):
        r = np.hypot(pos[:, 0] - cx, pos[:, 1] - cy)
        f = np.interp(r, [MOTOR_R[2], MOTOR_R[1], MOTOR_R[0]], [0.45, 0.85, 0.10])
        return np.column_stack([np.array(uv_fuego(f)[0]), np.full(len(r), uv_fuego(0)[1])])
    brasa = [aro(MOTOR_R[0]), aro(MOTOR_R[1]), aro(MOTOR_R[2])]
    cubo = [aro(MOTOR_R[2], -0.005), aro(0.07, -0.06), aro(0.02, -0.09)]
    out = []
    for atras in (False, True):
        out += [lofting(brasa, uv_brasa, al_reves=atras), lofting(cubo, uv_oscuro, cerrar_ultimo=True, al_reves=atras)]
    return out


def bisagra(lado: int, sy: int):
    return np.array([lado * TOBERA_X, TOBERA_Y + sy * (TOBERA_ALTO / 2 - FLAP_GROSOR / 2), TOBERA_Z1])


def tobera_piezas(lado: int, uv_pint, uv_oscuro):
    """Tobera 2D de un motor (lado 1 = izquierda, x > 0) en coordenadas del avión, abierta: {'fijo': caja, placas,
    reversa e interior; 1: flap de arriba; -1: flap de abajo}."""
    cx, cy = lado * TOBERA_X, TOBERA_Y
    w, h = TOBERA_ANCHO, TOBERA_ALTO
    # Caja fija: del carenado ya cuadrado a la bisagra de los flaps.
    anillos = []
    # el primer anillo, algo más chico y dentro del carenado ya cuadrado: la unión queda tapada por la chapa del cuerpo
    for z, k in ((TOBERA_Z0 + 0.3, 0.88), (TOBERA_Z0 + 0.02, 1.0), (TOBERA_Z0 - 0.45, 1.0), (TOBERA_Z1, 1.0)):
        xy = rect_redondo(cx, cy, w * k, h * k, 0.1, n=32)
        anillos.append(np.column_stack([xy, np.full(len(xy), z)]))
    fijo = [lofting(anillos, uv_pint)]
    # Interior oscuro: del borde de la caja hacia dentro, cerrado al fondo.
    xy = rect_redondo(cx, cy, w - 0.02, h - 0.02, 0.1, n=32)
    fondo = rect_redondo(cx, cy, w - 0.24, h - 0.3, 0.1, n=32)
    conducto = [np.column_stack([xy, np.full(32, TOBERA_Z1)]), np.column_stack([fondo, np.full(32, TOBERA_Z1 + 0.45)])]
    # de doble cara: el juego descarta las caras traseras y, sin las de dentro, se veía el paisaje por la tobera
    fijo += [lofting(conducto, uv_oscuro, cerrar_ultimo=True), lofting(conducto, uv_oscuro, cerrar_ultimo=True, al_reves=True)]
    # Motor encendido al fondo del conducto (imágenes de referencia del usuario, 16/12/2026: por la boca se ve un
    # anillo rojo anaranjado): anillo color brasa, rojo fuera y naranja dentro, con el cubo de la turbina oscuro.
    fijo += motor_al_fondo(cx, cy, TOBERA_Z1 + 0.43, uv_oscuro)
    # Placas de los lados, de la misma chapa que el fuselaje: al ras de la caja por delante (rampa desde 0,45 m antes
    # de la bisagra) y apenas más altas que los flaps en la boca. Antes eran rectángulos que sobresalían 5 cm arriba y
    # abajo desde la bisagra y parecían piezas agregadas (pedido del usuario, 15/12).
    for sx in (-1, 1):
        xa, xb = cx + sx * (w / 2 - 0.01), cx + sx * (w / 2 + TOBERA_PLACA)
        x0_, x1_ = min(xa, xb), max(xa, xb)
        def placa(z, alto):
            return [(x0_, cy - alto, z), (x1_, cy - alto, z), (x1_, cy + alto, z), (x0_, cy + alto, z)]
        fijo.append(prisma(placa(TOBERA_Z1 + 0.45, h / 2 - 0.01), placa(TOBERA_Z1, h / 2 + 0.01), uv_pint))
        fijo.append(prisma(placa(TOBERA_Z1, h / 2 + 0.01), placa(TOBERA_Z2 - 0.04, h / 2 + 0.015), uv_pint))
    out = {}
    x0, x1 = cx - w / 2 + 0.005, cx + w / 2 - 0.005
    for sy in (1, -1):
        # rejillas de la reversa: listones oscuros sobre el techo (y la panza) de la caja, antes de la bisagra
        yy = cy + sy * (h / 2 - 0.005)
        y_a, y_b = min(yy, yy + sy * 0.03), max(yy, yy + sy * 0.03)
        zf = REJ_Z0 - REJ_PASO * (REJ_N - 1) - 0.05
        for k in range(REJ_N):
            z = REJ_Z0 - REJ_PASO * k
            fijo.append(caja(cx - w * REJ_ANCHO, cx + w * REJ_ANCHO, y_a, y_b, z, z - 0.04, uv_oscuro))
        # marco y largueros: la rejilla de las fotos es una cuadrícula, no listones sueltos
        for xm in (-REJ_ANCHO, -REJ_ANCHO / 3, REJ_ANCHO / 3, REJ_ANCHO):
            fijo.append(caja(cx + w * xm - 0.015, cx + w * xm + 0.015, y_a, y_b, REJ_Z0 + 0.03, zf, uv_oscuro))

        def anillo(z, y_fuera, grosor):
            ya, yb = cy + sy * y_fuera, cy + sy * (y_fuera - grosor)
            return [(x0, ya, z), (x1, ya, z), (x1, yb, z), (x0, yb, z)]
        flap = [prisma(anillo(TOBERA_Z1, h / 2, FLAP_GROSOR), anillo(TOBERA_Z2, TOBERA_SALIDA / 2 + 0.05, 0.05), uv_pint)]
        # borde de salida: barra a lo ancho, de la misma chapa
        flap.append(prisma(anillo(TOBERA_Z2 + 0.05, TOBERA_SALIDA / 2 + 0.07, 0.08),
                           anillo(TOBERA_Z2 - 0.04, TOBERA_SALIDA / 2 + 0.07, 0.08), uv_pint))
        out[sy] = unir(flap)
        # resplandor por las rejillas (pedido del usuario: que se iluminen, no fuego): una losa fina color brasa casi
        # al alto de los listones; se ve por las ranuras. En el juego va en el hijo del pétalo (animacion_brillo).
        y0, y1 = cy + sy * (h / 2 - 0.012), cy + sy * (h / 2 + 0.006)  # bajo el alto de los listones (0,03): con 0,017 su canto asomaba como rayas rojas
        # dentro del marco: de la cara de delante del primer listón a la de atrás del último (antes asomaba 1 cm detrás
        # del marco y su canto se veía como una raya roja sobre la caja con el postquemador; capturas del 16/12)
        za, zb = REJ_Z0 - 0.005, REJ_Z0 - REJ_PASO * (REJ_N - 1) - 0.035
        losa = [(cx - w * (REJ_ANCHO - 0.01), y0, za), (cx + w * (REJ_ANCHO - 0.01), y0, za),
                (cx + w * (REJ_ANCHO - 0.01), y0, zb), (cx - w * (REJ_ANCHO - 0.01), y0, zb)]
        lenguas = [prisma(losa, [(a, y1, c) for a, _, c in losa], UV_FUEGO)]
        out[('fuego', sy)] = unir(lenguas)
    out['fijo'] = unir(fijo)
    return out


def tobera(lado: int, uv_pint, uv_oscuro):
    """La tobera entera (abierta), para las vistas y la sombra."""
    p = tobera_piezas(lado, uv_pint, uv_oscuro)
    return unir([p['fijo'], p[1], p[-1], p[('fuego', 1)], p[('fuego', -1)]])


def canard(lado: int, uv):
    """Canard de un lado, con las medidas de la guía: trapecio con flecha, perfil delgado y diedro."""
    perfil = np.array([[0.5, 0], [0.3, 0.45], [0.0, 0.6], [-0.3, 0.45], [-0.5, 0.0], [-0.3, -0.3], [0.0, -0.4],
                       [0.3, -0.3]])  # (cuerda, grosor relativo): borde de ataque en +0,5
    secciones = []
    for f in np.linspace(0, 1, 5):
        ba = CANARD_RAIZ_Z[0] * (1 - f) + CANARD_PUNTA_Z[0] * f
        bs = CANARD_RAIZ_Z[1] * (1 - f) + CANARD_PUNTA_Z[1] * f
        cuerda, zc = ba - bs, (ba + bs) / 2
        grosor = 0.08 * (1 - f) + 0.03 * f
        s_ = f * CANARD_ENVERGADURA / np.cos(np.radians(CANARD_DIEDRO))
        secciones.append(np.column_stack([np.full(8, s_), perfil[:, 1] * grosor, zc + perfil[:, 0] * cuerda]))
    S = np.array(secciones)
    d = np.radians(CANARD_DIEDRO)
    x = S[..., 0] * np.cos(d) - S[..., 1] * np.sin(d)
    y = S[..., 0] * np.sin(d) + S[..., 1] * np.cos(d)
    S = np.stack([CANARD_RAIZ_X + x, CANARD_RAIZ_Y + y, S[..., 2]], -1)
    S[..., 0] *= lado
    if not callable(uv) or not getattr(uv, 'canard', False):
        return lofting(S, uv, cerrar_ultimo=True, al_reves=lado < 0)
    # Con la chapa del estabilizador: cada punto del canard (fracción de envergadura y de cuerda) va al mismo punto del
    # estabilizador. Antes se proyectaba el mapa de arriba en su sitio y del lado izquierdo caía en la zona oscura de
    # las rampas de la toma: una mancha negra en un canard (16/12/2026).
    m = lofting(S, (0, 0), cerrar_ultimo=True, al_reves=lado < 0)
    f = np.repeat(np.linspace(0, 1, 5), 8)
    c = np.tile(0.5 - perfil[:, 0], 5)            # 0 borde de ataque, 1 borde de salida
    m.uv = uv(np.append(f, 1.0), np.append(c, 0.5))
    return m

def uvs(objetos, dif):
    """Puntos de la difusa del F-15E para las piezas propias: metal de las toberas, gris de los estabilizadores y el
    texel más oscuro (conductos)."""
    uv_de = lambda nombre: np.mean(np.vstack([m.uv for n, m in objetos if n == nombre]), 0)  # noqa: E731
    rgb = dif[..., :3].astype(float)
    g = rgb.sum(-1)
    iy, ix = np.unravel_index(np.argmin(g), g.shape)
    oscuro = np.array([(ix + 0.5) / dif.shape[1], (iy + 0.5) / dif.shape[0]])
    # Metal de las toberas: gris oscuro y sin color (el de los pétalos del F-15E es casi blanco y en el juego las
    # toberas salían blancas, prueba-20261215-134724). Se busca en un entorno de 3x3 parejo para no caer en un borde.
    lum = rgb.mean(-1)
    sat = rgb.max(-1) - rgb.min(-1)
    pareja = np.zeros_like(lum)
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            pareja = np.maximum(pareja, np.abs(np.roll(np.roll(lum, dy, 0), dx, 1) - lum))
    coste = np.abs(lum - 62) + 2 * sat + 4 * pareja
    iy, ix = np.unravel_index(np.argmin(coste), coste.shape)
    metal = np.array([(ix + 0.5) / dif.shape[1], (iy + 0.5) / dif.shape[0]])
    return metal, uv_estabilizador(objetos), oscuro


def uv_estabilizador(objetos):
    """UV para los canards: la cara de arriba del estabilizador izquierdo (elvl01) como un trapecio (raíz y punta,
    bordes de ataque y de salida), ajustado con mínimos cuadrados a sus vértices. Devuelve f(envergadura, cuerda)."""
    m = [mm for n, mm in objetos if n == 'elvl01'][0]
    arriba = m.nrm[:, 1] > 0.3
    P, U = m.pos[arriba], m.uv[arriba]
    x0, x1 = P[:, 0].min(), P[:, 0].max()
    A = np.column_stack([P[:, 0], P[:, 2], np.ones(len(P))])
    coef, *_ = np.linalg.lstsq(A, U, rcond=None)
    banda = lambda a, b: P[(P[:, 0] >= a) & (P[:, 0] <= b)]  # noqa: E731
    raiz, punta = banda(x0, x0 + 0.15 * (x1 - x0)), banda(x1 - 0.15 * (x1 - x0), x1)
    # Un poco hacia dentro de los bordes, para no tomar el canto oscuro.
    ba = (raiz[:, 2].max() - 0.1, punta[:, 2].max() - 0.1)
    bs = (raiz[:, 2].min() + 0.1, punta[:, 2].min() + 0.1)

    def f(env, cuerda):
        x = x0 + 0.1 + env * (x1 - x0 - 0.2)
        a = ba[0] * (1 - env) + ba[1] * env
        b = bs[0] * (1 - env) + bs[1] * env
        z = a + cuerda * (b - a)
        return np.column_stack([x, z, np.ones_like(x)]) @ coef
    f.canard = True
    return f


# Tanques conformados (CFT) del F-15E: son los lóbulos de abajo de los costados, de |x| = 1,45 a 2,05 bajo el ala, de
# z = -1,5 a 5,8 (cortes del 15/12/2026). El S/MTD no los llevaba: se desinflan hacia el costado del F-15C.
CFT_X0, CFT_ENCOGE = 1.45, 0.38
CFT_Z = (-1.9, -0.9, 5.0, 6.1)      # rampa de entrada, tramo entero, rampa de salida
CFT_Y = (-0.05, 0.15)               # entero por debajo de y = -0,05; nada por encima de 0,15 (ala)


def _rampa(v, a, b):
    t = np.clip((v - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def sin_cft(pos):
    """Vértices del cuerpo con los tanques conformados metidos hacia dentro."""
    p = np.array(pos, float)
    ax = np.abs(p[:, 0])
    w = (_rampa(p[:, 2], CFT_Z[0], CFT_Z[1]) * (1 - _rampa(p[:, 2], CFT_Z[2], CFT_Z[3])) *
         (1 - _rampa(p[:, 1], CFT_Y[0], CFT_Y[1])) * (ax > CFT_X0) * (ax < 2.2))
    nuevo = CFT_X0 + (ax - CFT_X0) * CFT_ENCOGE
    p[:, 0] = np.sign(p[:, 0]) * (ax + (nuevo - ax) * w)
    return p


def carenado_cuadrado(pos, nrm=None):
    """Los carenados redondos de los motores pasan, hacia atrás, a la sección exacta de la caja de la tobera (ancho
    TOBERA_ANCHO, alto TOBERA_ALTO, esquinas casi vivas): de nada en CUADRA_Z0 a todo en TOBERA_Z0, donde empieza
    la caja. Así no queda escalón entre el cuerpo y la tobera (guía del usuario, vista posterior)."""
    p = np.array(pos, float)
    n = None if nrm is None else np.array(nrm, float)[:, :3].copy()
    t = _rampa(-p[:, 2], -CUADRA_Z0, -TOBERA_Z0)
    a, b = TOBERA_ANCHO / 2, TOBERA_ALTO / 2
    for lado in (1, -1):
        dx, dy = p[:, 0] - lado * TOBERA_X, p[:, 1] - TOBERA_Y
        r = np.hypot(dx, dy)
        cerca = (t > 0) & (r > 1e-6) & (r < TOBERA_R + CUADRA_ALCANCE) & (np.sign(p[:, 0]) == lado)
        c, s_ = np.abs(dx) / np.maximum(r, 1e-6), np.abs(dy) / np.maximum(r, 1e-6)
        # distancia del centro al borde del rectángulo en esa dirección
        borde = 1 / np.maximum(c / a, s_ / b)
        # el vértice conserva su distancia relativa al carenado (los de dentro, dentro)
        objetivo = r * borde / TOBERA_R
        f = np.where(cerca, 1 + (objetivo / np.maximum(r, 1e-6) - 1) * t, 1.0)
        p[:, 0] = lado * TOBERA_X + dx * f
        p[:, 1] = TOBERA_Y + dy * f
        if n is not None:
            # normales de caja: hacia el lado de la caja que mira el vértice (las del F-15E son de carenado redondo)
            costado = (c / a) > (s_ / b)
            caja_n = np.zeros_like(n)
            caja_n[:, 0] = np.where(costado, np.sign(dx), 0)
            caja_n[:, 1] = np.where(costado, 0, np.sign(dy))
            w = np.where(cerca, t, 0)[:, None]
            n = n * (1 - w) + caja_n * w
            n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    return p if n is None else (p, n)


def tobera_redonda(pos, tris):
    """Triángulos del cuerpo que son la tobera redonda de un motor (detrás de z = -2,25)."""
    c = pos[tris].mean(1)
    r = np.hypot(np.abs(c[:, 0]) - TOBERA_X, c[:, 1] - TOBERA_Y)
    return (c[:, 2] < TOBERA_Z0 + 0.02) & (r < TOBERA_R + 0.16)


def cola_castor(uv):
    """Carenado central entre las dos toberas (la «cola de castor» de los F-15): cierra el hueco entre las cajas, donde
    se veían el fondo y piezas sueltas del F-15E, y hace que las dos toberas salgan de un mismo cuerpo. Arranca
    dentro del fuselaje, toca las dos cajas por los costados y termina en punta roma antes de la bisagra."""
    ancho = 2 * (TOBERA_X - TOBERA_ANCHO / 2) + 0.06          # se mete 3 cm en cada caja
    secciones = ((-1.4, ancho, 0.70), (TOBERA_Z0, ancho, 0.66), (TOBERA_Z1 + 0.3, ancho, 0.50),
                 (TOBERA_Z1 - 0.1, ancho * 0.8, 0.34), (TOBERA_Z1 - 0.35, ancho * 0.45, 0.16))
    anillos = [np.column_stack([rect_redondo(0.0, TOBERA_Y, a_, h_, 0.25, n=24), np.full(24, z)])
               for z, a_, h_ in secciones]
    return lofting(anillos, uv, cerrar_ultimo=True)


def pilon(x: float, uv):
    """Pilón de ala: losa de cantos redondos del intradós hacia abajo, afinada por delante y por detrás."""
    z = PILONES[abs(x)]
    alto = PILON_ARRIBA - PILON_ABAJO
    secciones = []
    for dz, f in ((0.80, 0.25), (0.62, 0.85), (0.45, 1.0), (-0.55, 1.0), (-0.72, 0.7), (-0.80, 0.2)):
        h = alto * f
        secciones.append(np.column_stack([rect_redondo(x, PILON_ARRIBA - h / 2, PILON_ANCHO * (0.5 + 0.5 * f), h, 0.6, n=16),
                                          np.full(16, z + dz * PILON_LARGO / 1.6)]))
    return lofting(secciones, uv, cerrar_ultimo=True, al_reves=x < 0)


def punto_pilon(x: float) -> tuple:
    """Punto del arma de un pilón (el port usa los mismos)."""
    return (x, PILON_ABAJO - PUNTO_BAJO, PILONES[abs(x)] + PUNTO_ADELANTE)


def piezas_propias(uv_metal, uv_gris, uv_oscuro, con_flaps=True, con_canards=True):
    """Toberas y canards. Sin flaps para el juego: allí van en los huesos de los pétalos (flaps_juego)."""
    # Caja, placas y flaps de metal oscuro sin pintar, como el avión real (fotos del usuario, 15/12); la cola de
    # castor, con la pintura del fuselaje del que sale.
    out = [cola_castor(UV_TOBERA)]
    for lado in (1, -1):
        out += [tobera(lado, uv_metal, uv_oscuro) if con_flaps else tobera_piezas(lado, uv_metal, uv_oscuro)['fijo']]
        if con_canards:
            out.append(canard(lado, uv_gris))
        out += [pilon(lado * x, UV_PILON) for x in PILONES]
    return unir(out)


# Pétalos del F-15E que llevan los flaps: (objeto del exterior, flap 1 arriba / -1 abajo). Cada uno cuelga de un
# soporte en el eje del motor (x = ±0,663) girado 0° (arriba) o 180° (abajo) en z; su animación (FHM (0, 1, 50) para
# los nzln0, (0, 1, 52) para los nzln10) gira el pétalo sobre su x local, el canal de la tobera del F-15E.
PETALOS = {1: 1, 76: 1, 45: -1, 120: -1}
ANIM_FLAP = {1: 50, -1: 52}


def flaps_juego(d: Disco, objs, esq, uv_oscuro, uv_metal):
    """{(objeto, 0): Malla} con cada flap en las coordenadas de su pétalo (bisagra en el origen)."""
    import ndxr_escribir as nw
    nuevos = {}
    for oi, sy in PETALOS.items():
        ob = objs[oi]
        sop = esq.padre[ob.hueso]
        hx = esq.traslacion(sop)[0]
        ang = struct.unpack_from('>3f', esq.b, esq.trans + 48 * sop + 16)[2]
        giro = 1.0 if abs(ang) < 0.1 else -1.0           # 0° o 180° en z
        if (sy == 1) != (giro > 0) or not ob.nombre.startswith(('nzln0', 'nzln10')):
            raise SystemExit(f'el pétalo {oi} del F-15E no es el esperado')
        lado = 1 if hx > 0 else -1
        tp = tobera_piezas(lado, uv_metal, uv_oscuro)
        # el resplandor de las rejillas de este lado va en el hijo del pétalo (nzln1 / nzln11), con su animación
        # (animacion_brillo): quieto respecto de la caja y asomando solo con el acelerador alto
        hijos = [j for j, o in enumerate(objs) if esq.padre[o.hueso] == ob.hueso and o.nombre.startswith(('nzln1', 'nzln11'))
                 and not o.nombre.startswith(('nzln10',))]
        if len(hijos) != 1:
            raise SystemExit(f'el pétalo {oi} del F-15E no tiene un hijo nzln1 único: {hijos}')
        for j, m in ((oi, tp[sy]), (hijos[0], tp[('fuego', sy)])):
            q = m.pos - [hx, 0, 0]
            q[:, :2] *= giro
            q -= [0, TOBERA_ALTO / 2 - FLAP_GROSOR / 2, TOBERA_Z1]
            n = np.asarray(m.nrm, float).copy()
            n[:, :2] *= giro
            t, b = _tangentes(n)
            partes = nw.trozos(nw.Malla(q, n, t, b, np.asarray(m.uv, float), m.tris))
            if len(partes) != 1:
                raise SystemExit(f'el objeto {j} necesita {len(partes)} trozos')
            nuevos[(j, 0)] = partes[0]
    return nuevos


# Toberas vectoriales (16/12/2026, pedido del usuario con los videos de referencia): cada flap va en un canal propio
# del juego y el port (ac6_harrier_fx.cpp, rex_sub_8229D868) le da cada cuadro su ángulo: cerrado al ralentí, abierto
# a toda potencia y desviado como el estabilizador de su lado (cabeceo y alabeo), los dos flaps de cada tobera hacia
# el mismo lado. Los canales salen de la tabla de nombres del juego (0x82671418, por las 4 primeras letras: nombre ->
# canal + 1): elvl 0, elvr 1, alrl 4, alrr 5, vctl 7, vctr 8, cndn 9, cndr 10, spll 11, splr 12, nzln 13 (acelerador),
# abkn 14, rmpn 15, lefn 16, vwgn 17, glvn 19, fdwg 20, canp 21. El fotograma es 50 + 50 x valor del canal.
FLAP_MAX = 40.0                       # grados de los fotogramas 0 y 100 (50 = recto)
# Resplandor de las rejillas: escondido BRILLO_ESCONDIDO (y, z en el sistema de la caja: hacia dentro y hacia delante)
# bajo el techo con el acelerador bajo. Antes colgaba del pétalo y deshacía su giro con un ángulo fijo: con el flap
# desviado quedaba torcido y por la boca se veía como una placa naranja, y su canto asomaba como rayas rojas
# (capturas del usuario, 16/12/2026). Ahora cuelga de la caja (soporte del pétalo) y no gira nunca.
BRILLO_ESCONDIDO = (-0.10, 0.42)   # dentro de la caja, detrás del fondo cerrado del conducto (con 1,5 quedaba sobre el fuselaje)


# Canards móviles (16/12/2026): van en los objetos de los pétalos nzln20 de abajo (ocultos en el S/MTD; su soporte,
# quieto en el eje del motor, x = ±0,663, está girado 180° en z: x e y del hueso van al revés), uno por lado. El hueso
# pasa a llamarse cndn20 y lee el canal 9 (canard), que el port llena con el cabeceo (tirando, el borde de ataque
# sube). Gira sobre el eje x por (CANARD_RAIZ_Y, CANARD_PIVOTE_Z), el mismo para los dos lados.
ANIM_CANARD = 54                      # fichero (0, 1, 54) = nzln20
CANARD_MAX = 30.0                     # grados en los fotogramas 0 y 100
CANARD_PIVOTE_Z = 6.35


def canards_juego(objs, esq, uv_gris):
    """{(objeto, 0): Malla} con cada canard en el objeto del pétalo nzln20 de abajo de su lado, en coordenadas de su
    hueso (pivote en el origen)."""
    import ndxr_escribir as nw
    nuevos, lados = {}, set()
    for oi, ob in enumerate(objs):
        if not ob.nombre.startswith('nzln20'):
            continue
        sop = esq.padre[ob.hueso]
        hx = esq.traslacion(sop)[0]
        ang = struct.unpack_from('>3f', esq.b, esq.trans + 48 * sop + 16)[2]
        lado = 1 if hx > 0 else -1
        if abs(ang - np.pi) > 0.05 or lado in lados:
            continue
        lados.add(lado)
        m = canard(lado, uv_gris)
        q = m.pos - [hx, 0, 0]
        q[:, :2] *= -1                                  # soporte girado 180° en z
        q -= [0, -CANARD_RAIZ_Y, CANARD_PIVOTE_Z]
        n = np.asarray(m.nrm, float).copy()
        n[:, :2] *= -1
        t, b = _tangentes(n)
        partes = nw.trozos(nw.Malla(q, n, t, b, np.asarray(m.uv, float), m.tris))
        if len(partes) != 1:
            raise SystemExit(f'el canard del objeto {oi} necesita {len(partes)} trozos')
        nuevos[(oi, 0)] = partes[0]
    if lados != {1, -1}:
        raise SystemExit(f'no hay pétalos nzln20 de arriba para los dos canards: {lados}')
    return nuevos


def animacion_canard(original: bytes) -> bytes:
    """Hueso de los canards: el pivote y el giro sobre x, ±CANARD_MAX en los fotogramas 0 y 100 (fotograma alto = borde
    de ataque abajo; el x del hueso apunta al revés que el del avión)."""
    piv = np.array([0.0, -CANARD_RAIZ_Y, CANARD_PIVOTE_Z])
    return an.escribir(original, lambda f: piv, lambda f: an.cuaternion((1, 0, 0), -CANARD_MAX * (f - 50) / 50))


def animacion_vector(original: bytes) -> bytes:
    """Pétalo con la bisagra del flap: el ángulo lineal en el fotograma, ±FLAP_MAX en 0 y 100 (negativo = cerrando)."""
    bis = np.array([0.0, TOBERA_ALTO / 2 - FLAP_GROSOR / 2, TOBERA_Z1])
    return an.escribir(original, lambda f: bis,
                       lambda f: an.cuaternion((1, 0, 0), FLAP_MAX * (f - 50) / 50))


def animacion_brillo_caja(original: bytes) -> bytes:
    """Resplandor de las rejillas, colgado de la caja (soporte del pétalo): en la bisagra, sin giro, y escondido
    salvo con el acelerador alto. Lee el canal del acelerador (nzln, fotograma 50 + 50 x acelerador)."""
    bis = np.array([0.0, TOBERA_ALTO / 2 - FLAP_GROSOR / 2, TOBERA_Z1])
    def tras(f):
        k = 1 - an.entre(f, *BRILLO_DESDE)
        return bis + k * np.array([0.0, *BRILLO_ESCONDIDO])
    return an.escribir(original, tras, lambda f: an.cuaternion((1, 0, 0), 0.0))


# Cada hueso animado apunta a una entrada de nombre de la tabla (0, 3) y el canal sale del nombre. El F-15E usa la
# misma entrada para los dos motores; el S/MTD reparte (16/12/2026, alabeo diferencial como el F-22):
#   entrada nzln0  -> vctl0  (canal 7):  flap de arriba izquierdo   (huesos del motor izquierdo, fichero 50)
#   entrada nzln10 -> vctr10 (canal 8):  flap de abajo izquierdo    (fichero 52)
#   entrada nzln1  -> spll1  (canal 11): flap de arriba derecho     (los huesos del motor derecho; fichero 50)
#   entrada nzln11 -> splr11 (canal 12): flap de abajo derecho      (fichero 52)
#   entrada nzln20 -> cndn20 (canal 9):  canard izquierdo
#   entrada rmpn01 (sin huesos) -> cndr01 (canal 10): canard derecho (16/12, 05:30: cada canard como su estabilizador)
#   entrada rmpn30 (sin huesos en el F-15E) -> nzln30 (canal 13, acelerador): resplandor de las 4 rejillas, que
#   pasa a colgar de la caja (fichero ANIM_BRILLO_CAJA).
ANIM_BRILLO_CAJA = 51
TABLA_TOBERA = {'nzln0': ('vctl0', 50), 'nzln10': ('vctr10', 52), 'nzln1': ('spll1', 50), 'nzln11': ('splr11', 52),
                'nzln20': ('cndn20', 54), 'rmpn01': ('cndr01', 54), 'rmpn30': ('nzln30', ANIM_BRILLO_CAJA)}


def _tabla(t):
    """[(índice de la entrada, nombre, fichero, offset del texto)] y [(índice de la entrada, hueso, nombre)]."""
    nombres, uniones = [], []
    for i in range(0xc9):
        a, b, c, _ = struct.unpack_from('>4I', t, 0x10 + 16 * i)
        if a == 0x10010:
            nombres.append((i, t[c:t.index(b'\0', c)].decode(), b, c))
        elif a == 0x20010:
            uniones.append((i, b >> 16, b & 0xFFFF))
    return nombres, uniones


def nombres_tobera(t: bytes, esq: bytes):
    """Tabla (0, 3) y esqueleto (0, 2) del S/MTD: TABLA_TOBERA, los pétalos del motor derecho (x < 0) en las entradas
    de los resplandores y los resplandores (hijos de los pétalos) en la caja, todos en la entrada del acelerador."""
    b, e = bytearray(t), bytearray(esq)
    nombres, uniones = _tabla(t)
    idx = {n: k for k, (_, n, _, _) in enumerate(nombres)}
    if any(n not in idx for n in TABLA_TOBERA):
        raise SystemExit('la tabla de huesos del F-15E no tiene las entradas esperadas')
    for viejo, (nuevo, fich) in TABLA_TOBERA.items():
        i, _, _, c = nombres[idx[viejo]]
        if len(nuevo) != len(viejo):
            raise SystemExit(f'{nuevo}: otro largo que {viejo}')
        b[c:c + len(nuevo)] = nuevo.encode()
        struct.pack_into('>I', b, 0x10 + 16 * i + 4, fich)
    nodos = struct.unpack_from('>I', esq, 12)[0] + 4
    padre = lambda h: struct.unpack_from('>I', e, nodos + 48 * h + 16)[0]
    tr = struct.unpack_from('>I', esq, 0x30)[0]
    x_de = lambda h: struct.unpack_from('>f', e, tr + 48 * h + 32)[0]
    nuevo_de = {idx['nzln0']: idx['nzln1'], idx['nzln10']: idx['nzln11']}       # motor derecho
    brillo = idx['rmpn30']
    cuenta = {'der': 0, 'brillo': 0, 'canard': 0}
    nuevos_padres = {}
    for i, h, k in uniones:
        if k in (idx['nzln1'], idx['nzln11']):          # resplandores: a la caja, entrada del acelerador
            nuevos_padres[h] = padre(padre(h))
            struct.pack_into('>I', b, 0x10 + 16 * i + 4, (h << 16) | brillo)
            cuenta['brillo'] += 1
        elif k == idx['nzln20'] and x_de(padre(h)) < 0:  # canard derecho
            struct.pack_into('>I', b, 0x10 + 16 * i + 4, (h << 16) | idx['rmpn01'])
            cuenta['canard'] += 1
        elif k in nuevo_de and x_de(padre(h)) < 0:      # pétalo del motor derecho
            struct.pack_into('>I', b, 0x10 + 16 * i + 4, (h << 16) | nuevo_de[k])
            cuenta['der'] += 1
    if cuenta['der'] != 30 or cuenta['brillo'] != 60 or not cuenta['canard']:
        raise SystemExit(f'reparto de toberas inesperado: {cuenta}')
    # el padre solo no basta: el juego recorre las listas de hijos y las cadenas de hermanos (prueba-20261216-045438)
    return bytes(b), an.reordenar_hijos(bytes(e), nuevos_padres)


def animacion_flap(original: bytes) -> bytes:
    """Animación del pétalo con la bisagra del flap: cerrado FLAP_CERRADO grados del ralentí a media potencia
    (fotogramas 0-50) y abriéndose hasta toda potencia (100); cerrado, el fuego de las rejillas queda dentro. El F-15E abre en 0 y en 100 y cierra en 50 (tobera del F100); el S/MTD, como pidió el
    usuario, se abre al acelerar y se cierra en ralentí."""
    bis = np.array([0.0, TOBERA_ALTO / 2 - FLAP_GROSOR / 2, TOBERA_Z1])
    return an.escribir(original, lambda f: bis,
                       lambda f: an.cuaternion((1, 0, 0), -FLAP_CERRADO * (1 - an.entre(f, 50, 100))))


ANIM_BRILLO = {1: 51, -1: 53}        # nzln1 / nzln11, hijos de los pétalos de los flaps
BRILLO_DESDE = (62, 80)               # fotogramas de la animación del motor: del todo dentro -> del todo fuera


def animacion_brillo(original: bytes) -> bytes:
    """Hijo del pétalo con el resplandor de las rejillas: deshace el giro del flap (así queda quieto respecto de la
    caja, con su origen en la bisagra) y lo esconde 0,3 m dentro de la caja salvo con el acelerador alto (pedido del
    usuario: las rejillas se iluminan al acelerar)."""
    def angulo(f):                    # el de animacion_flap
        return -FLAP_CERRADO * (1 - an.entre(f, 50, 100))

    def tras(f):
        a = np.radians(-angulo(f))
        y = -0.3 * (1 - an.entre(f, *BRILLO_DESDE))
        return np.array([0.0, y * np.cos(a), y * np.sin(a)])
    return an.escribir(original, tras, lambda f: an.cuaternion((1, 0, 0), -angulo(f)))


def s_mtd(objetos, dif):
    """Del F-15E de AC6 al F-15 S/MTD: fuera las toberas redondas, toberas 2D y canards propios."""
    piezas = []
    for n, m in objetos:
        if n.startswith(('nzln', 'swp')):   # pétalos redondos y pilones de armas (el S/MTD no los llevaba)
            continue
        if n == 'p':        # cuerpo: sin la tobera redonda de cada motor ni los tanques conformados
            q, nq = carenado_cuadrado(sin_cft(m.pos), m.nrm)
            m = Malla(q, nq, m.uv, m.tris[~tobera_redonda(m.pos, m.tris)])
        piezas.append(m)
    piezas.append(piezas_propias(*uvs(objetos, dif)))
    return unir(piezas)


# ---- Para el juego -------------------------------------------------------------------------------------------------
def _tangentes(nrm):
    """Tangente y bitangente de relleno para las piezas propias (el mapa de normales del F-15E no las cubre)."""
    eje = np.where(np.abs(nrm[:, 1:2]) < 0.9, [[0.0, 1.0, 0.0]], [[1.0, 0.0, 0.0]])
    t = np.cross(eje, nrm)
    t /= np.maximum(np.linalg.norm(t, axis=1, keepdims=True), 1e-9)
    return t, np.cross(nrm, t)


def exterior_juego(d: Disco, hijo: int = EXTERIOR, cuerpo: str = 'p_f15e_body') -> bytes:
    """Hijo (0, 14) del F-15E convertido en S/MTD: el cuerpo (objeto 0, en el hueso raíz) sin las toberas redondas y
    con las piezas propias en su polígono 0; los pétalos (nzln*) y los pilones (swp*) quedan degenerados (ocultos).
    Con hijo = 16 (lo que se ve desde la cabina, cuerpo «p_f15e_c2»), lo mismo."""
    import ndxr_escribir as nw
    ent = d.entry(F15E)
    ext = fhm_get(ent, (0, hijo))
    h, objs = ndxr.leer(ext)
    if objs[0].hueso != 0 or not objs[0].nombre.startswith(cuerpo):
        raise SystemExit(f'el objeto 0 del hijo {hijo} del F-15E no es el cuerpo en el hueso raíz')
    nuevos = {}
    for pi, pl in enumerate(objs[0].polis):
        if pl.tipo_uv != 0x11 or pl.tipo_vert not in (6, 7):
            raise SystemExit(f'polígono {pi} del cuerpo con vértices {pl.tipo_vert:x}/{pl.tipo_uv:x}')
        campos = [('pos', '>f4', (3,)), ('n', '>f2', (4,))]
        if pl.tipo_vert == 7:
            campos += [('t', '>f2', (4,)), ('b', '>f2', (4,))]
        campos += [('uv', '>f4', (2,))]
        a = np.frombuffer(ext, np.dtype(campos), pl.n_vert, h['p_vert'] + pl.ofs_vert)
        pos = a['pos'].astype(float)
        nrm = a['n'][:, :3].astype(float)
        tan = a['t'][:, :3].astype(float) if pl.tipo_vert == 7 else np.zeros_like(nrm)
        bit = a['b'][:, :3].astype(float) if pl.tipo_vert == 7 else np.zeros_like(nrm)
        tris = np.asarray(pl.caras, int).reshape(-1, 3)
        tris = tris[~tobera_redonda(pos, tris)]
        pos, nrm = carenado_cuadrado(sin_cft(pos), nrm)
        if pi == 0:
            objetos, dif = f15e(d)
            pz = piezas_propias(*uvs(objetos, dif), con_flaps=hijo != EXTERIOR, con_canards=hijo != EXTERIOR)
            t, b = _tangentes(pz.nrm)
            tris = np.vstack([tris, pz.tris + len(pos)])
            pos, nrm = np.vstack([pos, pz.pos]), np.vstack([nrm, pz.nrm])
            tan, bit = np.vstack([tan, t]), np.vstack([bit, b])
            uv = np.vstack([a['uv'].astype(float), pz.uv])
        else:
            uv = a['uv'].astype(float)
        partes = nw.trozos(nw.Malla(pos, nrm, tan, bit, uv, tris))
        if len(partes) != 1:
            raise SystemExit(f'el polígono {pi} del cuerpo necesita {len(partes)} trozos')
        nuevos[(0, pi)] = partes[0]
    if hijo == EXTERIOR:
        esq = an.Esqueleto(fhm_get(ent, (0, 2)), fhm_get(ent, (0, 3)))
        u_ = uvs(*f15e(d))
        nuevos.update(flaps_juego(d, objs, esq, u_[2], u_[0]))
        nuevos.update(canards_juego(objs, esq, u_[1]))
    fuera = {i for i, o in enumerate(objs) if o.nombre.startswith(('nzln', 'swp'))}
    conservar = [i for i in range(len(objs)) if i and i not in fuera]
    print(f'  hijo {hijo}: {sum(len(m.tris) for m in nuevos.values())} triángulos en el cuerpo; {len(fuera)} objetos ocultos')
    return nw.reconstruir(ext, nuevos, conservar)


def sombra_juego(d: Disco) -> bytes:
    """Hijo (0, 18), el volumen de sombra: el del cuerpo del F-15E (sin los tanques conformados) más los volúmenes
    de los canards y de las toberas 2D (volumen_sombra.py, como el Harrier)."""
    import ndxr_escribir as nw
    import volumen_sombra as vs
    nd = fhm_get(d.entry(F15E), (0, SOMBRA))
    h, objs = ndxr.leer(nd)
    pl = objs[0].polis[0]
    if not objs[0].nombre.startswith('p_f15e_shadow') or pl.tipo_vert != 6 or len(objs[0].polis) != 1:
        raise SystemExit('el objeto 0 de la sombra del F-15E no es el cuerpo')
    a = np.frombuffer(nd, np.dtype([('pos', '>f4', (3,)), ('n', '>f2', (4,)), ('uv', '>f4', (2,))]), pl.n_vert,
                      h['p_vert'] + pl.ofs_vert)
    pos, nrm = carenado_cuadrado(sin_cft(a['pos'].astype(float)), a['n'][:, :3].astype(float))
    cero = np.zeros_like(nrm)
    cuerpo = nw.Malla(pos, nrm, cero, cero, a['uv'].astype(float), np.asarray(pl.caras, int).reshape(-1, 3))
    extra = []
    for lado in (1, -1):
        for m in (canard(lado, (0, 0)), tobera(lado, (0, 0), (0, 0))):
            z = np.zeros_like(m.pos)
            extra.append(nw.Malla(m.pos, m.nrm, z, z, m.uv, m.tris))
    vol = vs.volumen(nw.Malla(*[np.vstack([x.__getattribute__(c) for x in extra]) for c in ('pos', 'nrm', 'tan', 'bit', 'uv')],
                              np.vstack([x.tris + sum(len(y.pos) for y in extra[:i]) for i, x in enumerate(extra)])),
                     largo=9.0, minimo=0.3, dentro=0.004)   # sin listones ni barras: no se verían
    vol = nw.Malla(vol.pos, vol.nrm, np.zeros_like(vol.pos), np.zeros_like(vol.pos),
                   np.zeros((len(vol.pos), 2)), vol.tris)
    todo = nw.Malla(np.vstack([cuerpo.pos, vol.pos]), np.vstack([cuerpo.nrm, vol.nrm]), np.zeros((len(cuerpo.pos) + len(vol.pos), 3)),
                    np.zeros((len(cuerpo.pos) + len(vol.pos), 3)), np.vstack([cuerpo.uv, np.zeros((len(vol.pos), 2))]),
                    np.vstack([cuerpo.tris, vol.tris + len(cuerpo.pos)]))
    partes = nw.trozos(todo)
    if len(partes) != 1:
        raise SystemExit(f'la sombra necesita {len(partes)} polígonos y hay 1')
    print(f'  sombra: {len(cuerpo.tris)} + {len(vol.tris)} triángulos')
    return nw.reconstruir(nd, {(0, 0): partes[0]}, list(range(1, len(objs))))


def silueta_hud(d: Disco) -> bytes:
    """Hijo 5 (silueta del indicador de daños, 128x128, dibujo en el alfa): la del F-15E con los canards y las
    toberas 2D vistos desde arriba. Escala medida en la del F-15E: morro (z = 14,2) en y = 0, cola (z = -5,2) en
    y = 105, alas (x = ±6,5) de x = 17 a 87."""
    from PIL import ImageDraw, ImageFilter
    import ntxr_escribir as tw
    import silueta_hud as silueta_hud_mod
    b = fhm_get(d.entry(F15E), (5,))
    im = ntxr.decodificar(b, ntxr.listar(b)[0]).copy()
    ss = 8
    esc = 105 / (14.2 + 5.2)
    a = lambda x, z: ((52.0 - x * esc) * ss, (14.2 - z) * esc * ss)  # noqa: E731
    capa = Image.new('L', (128 * ss, 128 * ss), 0)
    dr = ImageDraw.Draw(capa)
    contornos = []
    for lado in (1, -1):
        c = canard(lado, (0, 0))
        # planta: borde de ataque de la raíz a la punta y vuelta por el de salida (5 secciones de 8 puntos)
        sec = c.pos[:40, [0, 2]].reshape(5, 8, 2)
        ataque = [s_[np.argmax(s_[:, 1])] for s_ in sec]
        salida = [s_[np.argmin(s_[:, 1])] for s_ in sec]
        contornos.append([a(*p_) for p_ in ataque + salida[::-1]])
        x0, x1 = lado * TOBERA_X - TOBERA_ANCHO / 2, lado * TOBERA_X + TOBERA_ANCHO / 2
        contornos.append([a(x0, TOBERA_Z1), a(x1, TOBERA_Z1), a(x1, TOBERA_Z2), a(x0, TOBERA_Z2)])
    for pts in contornos:
        dr.polygon(pts, fill=77)
    borde = Image.new('L', (128 * ss, 128 * ss), 0)
    db = ImageDraw.Draw(borde)
    for pts in contornos:
        db.line(pts + [pts[0]], fill=255, width=ss + 2)

    def alfa(lado, base):
        relleno = np.array(capa.resize((lado, lado), Image.BOX), float)
        linea = np.array(borde.resize((lado, lado), Image.BOX), float) / 255 * 205
        return np.clip(np.maximum(base, np.maximum(relleno, linea)), 0, 255).astype(np.uint8)
    im[..., 3] = alfa(128, im[..., 3].astype(float))
    # La versión nítida del port: la del F-15E agrandada (Real-ESRGAN) con lo propio dibujado a 512.
    hd = silueta_hud_mod.agrandar_x4(ntxr.decodificar(b, ntxr.listar(b)[0])[..., 3].copy())
    return silueta_hud_mod.con_hd(tw.poner(b, 0, im), alfa(512, hd.astype(float)))


def pintura_con_fuego(d: Disco, entrada: int, difusa=None) -> bytes:
    """La entrada de una pintura del F-15E con el parche de color fuego en su difusa (hijo (0, 3), textura 0)."""
    from ac6_formatos import fhm_replace
    import ntxr_escribir as tw
    ent = d.entry(entrada)
    b = fhm_get(ent, (0, 3))
    t = ntxr.listar(b)[0]
    im = (ntxr.decodificar(b, t) if difusa is None else difusa).copy()
    k = im.shape[1] / 1024
    x0, y0, n = (int(round(v * k)) for v in FUEGO_PARCHE)
    t = np.clip((np.arange(n) - 1.5) / (n - 3), 0, 1)[None, :, None] * np.ones((n, 1, 1))
    # brasa: rojo oscuro -> naranja -> naranja claro (uv_fuego); resplandor, no llama
    color = np.where(t < 0.5, np.array([200, 55, 5]) + (np.array([255, 120, 20]) - [200, 55, 5]) * (t / 0.5),
                     np.array([255, 120, 20]) + (np.array([255, 190, 90]) - [255, 120, 20]) * ((t - 0.5) / 0.5))
    im[y0:y0 + n, x0:x0 + n, :3] = color.astype(np.uint8)
    im[y0:y0 + n, x0:x0 + n, 3] = 255
    b = tw.poner(b, 0, im)
    # Reflejo leve de la pintura (pedido del usuario): la textura 1 de la pintura es el mapa de brillo especular que el
    # sombreador del juego aplica según el sol y las luces; se sube un poco por igual (media 47 -> ~BRILLO).
    t1 = ntxr.listar(b)[1]
    br = ntxr.decodificar(b, t1).copy()
    k_esc, k_suma = BRILLO_PINTURA
    br[..., :3] = np.clip(br[..., :3].astype(float) * k_esc + k_suma, 0, 255).astype(np.uint8)
    ent = fhm_replace(ent, (0, 3), tw.poner(b, 1, br))
    import construir
    par, r = construir.parametros(fhm_get(ent, (3,)), AJUSTE_SMTD, {k: 1.0 for k in AJUSTE_SMTD})
    print(f'  entrada {entrada}: estadísticas ' + ', '.join(f'{k} ×{v:.2f}' for k, v in r.items()))
    return fhm_replace(ent, (3,), par)


def misiles_al_pilon(modelo: bytes) -> bytes:
    """Los misiles de serie del F-15E colgaban del pilón de ala, que el S/MTD no lleva: van al pilón exterior. Se
    busca el punto por su sitio en todos los esqueletos del modelo (cada uno los numera a su manera)."""
    from ac6_formatos import fhm_replace
    nuevo = punto_pilon(max(PILONES))
    for k in (2, 4, 6, 8, 10, 12):
        b = bytearray(fhm_get(modelo, (0, k)))
        if struct.unpack_from('>I', b, 0)[0] != 0x91:
            continue
        n, tr = struct.unpack_from('>I', b, 8)[0], struct.unpack_from('>I', b, 0x30)[0]
        movidos = 0
        for i in range(n):
            p = np.array(struct.unpack_from('>3f', b, tr + 48 * i + 32))
            for s_ in (1, -1):
                if np.abs(p - np.array(MSL_VIEJO) * [s_, 1, 1]).max() < 0.02:
                    struct.pack_into('>3f', b, tr + 48 * i + 32, s_ * nuevo[0], nuevo[1], nuevo[2])
                    movidos += 1
        if movidos:
            modelo = fhm_replace(modelo, (0, k), bytes(b))
            print(f'  esqueleto {k}: {movidos} puntos de misiles al pilón exterior')
    return modelo


def modelo_smtd(d: Disco) -> bytes:
    """La entrada del modelo: la del F-15E con exterior, cabina por fuera, sombra, silueta y animaciones propios."""
    from ac6_formatos import fhm_replace
    modelo = fhm_replace(d.entry(F15E), (0, EXTERIOR), exterior_juego(d))
    modelo = fhm_replace(modelo, (0, CABINA_FUERA), exterior_juego(d, CABINA_FUERA, 'p_f15e_c2'))
    modelo = fhm_replace(modelo, (0, SOMBRA), sombra_juego(d))
    modelo = fhm_replace(modelo, (5,), silueta_hud(d))
    modelo = misiles_al_pilon(modelo)
    for f in set(ANIM_FLAP.values()):
        modelo = fhm_replace(modelo, (0, 1, f), animacion_vector(fhm_get(d.entry(F15E), (0, 1, f))))
    modelo = fhm_replace(modelo, (0, 1, ANIM_BRILLO_CAJA),
                         animacion_brillo_caja(fhm_get(d.entry(F15E), (0, 1, ANIM_BRILLO_CAJA))))
    modelo = fhm_replace(modelo, (0, 1, ANIM_CANARD), animacion_canard(fhm_get(d.entry(F15E), (0, 1, ANIM_CANARD))))
    tabla, esq = nombres_tobera(fhm_get(modelo, (0, 3)), fhm_get(modelo, (0, 2)))
    modelo = fhm_replace(fhm_replace(modelo, (0, 3), tabla), (0, 2), esq)
    return modelo


def entradas(d: Disco, receta: dict, carpeta_dlc=None) -> list:
    """Avión 17 del mod (construir.py, recetas/f15mtd.json): el modelo y una entrada por pintura, todas las de
    pinturas_smtd (las del disco y las de más), con su ficha. [(fila de la plantilla, datos)].
    NASA ACTIVE: si el usuario tiene el DLC «ACTIVE STRIPES <PACK01>» del F-15E en carpeta_dlc, su difusa tal cual
    (pedido del usuario, 16/12/2026: es el NF-15B ACTIVE, el mismo avión); si no, la repintada de esquema_active."""
    import dlc
    import ficha
    import ntxr
    import pinturas_smtd as ps
    modelo = modelo_smtd(d)
    objetos, gris = f15e(d)
    mapa = ps.mapa_texeles(objetos, gris.shape[0])
    nombres = receta['ficha']['pinturas']
    esquemas = ps.ESQUEMAS + ps.ESQUEMAS_EXTRA
    if len(nombres) != len(esquemas):
        raise SystemExit(f'f15mtd.json: {len(nombres)} nombres de pintura para {len(esquemas)} esquemas')
    out = [(F15E, modelo)]
    activa = dlc.pintura(carpeta_dlc, 8, 'ACTIVE STRIPES', d.entry(PINTURAS[0]))
    if activa is not None:
        t = fhm_get(activa, (0, 3))
        activa = ntxr.decodificar(t, ntxr.listar(t)[0])
        if activa.shape != gris.shape:
            activa = np.asarray(Image.fromarray(activa).resize(gris.shape[1::-1], Image.LANCZOS))
    print(f"  NASA ACTIVE: {'la ACTIVE STRIPES del DLC del F-15E' if activa is not None else 'repintada (sin el DLC)'}")
    for k, esq in enumerate(esquemas):
        e = PINTURAS[min(k, len(PINTURAS) - 1)]     # las de más repiten la última plantilla
        dif = activa.copy() if esq is ps.esquema_active and activa is not None else ps.repintar(gris, mapa, esq)
        p = pintura_con_fuego(d, e, dif)
        out.append((e, ficha.poner(p, d, nombres[k], receta['ficha']['descripcion'])))
        print(f'  pintura {k + 1}: {nombres[k]} (plantilla {e})')
    return out


def paquete_prueba(d: Disco, salida: Path):
    """Solo pruebas locales: el S/MTD escrito encima del F-15E (fila 378), en un paquete AC6AV001."""
    import construir
    modelo = modelo_smtd(d)
    # Pinturas propias (fase 2, pinturas_smtd): repintadas sobre la gris del F-15E, una por hueco de pintura.
    import pinturas_smtd as ps
    objetos, gris = f15e(d)
    mapa = ps.mapa_texeles(objetos, gris.shape[0])
    pinturas = [(e, pintura_con_fuego(d, e, ps.repintar(gris, mapa, esq))) for e, esq in zip(PINTURAS, ps.ESQUEMAS)]
    construir.empaquetar([(F15E, modelo)] + pinturas, d, salida, en_hueco=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('carpeta', type=Path)
    ap.add_argument('--blender')
    ap.add_argument('--sin-render', action='store_true')
    ap.add_argument('--prueba-en-hueco', type=Path, metavar='PAQUETE',
                    help='solo pruebas locales: paquete con el S/MTD encima del F-15E; nunca se instala')
    a = ap.parse_args()
    if a.prueba_en_hueco:
        paquete_prueba(Disco(), a.prueba_en_hueco)
        return
    out = a.carpeta.resolve()
    out.mkdir(parents=True, exist_ok=True)
    (out / 'listo.txt').unlink(missing_ok=True)
    objetos, dif = f15e(Disco())
    cuerpo = s_mtd(objetos, dif)
    print(len(objetos), 'mallas;', len(cuerpo.pos), 'vértices; caja', cuerpo.pos.min(0), cuerpo.pos.max(0))
    if a.sin_render:
        return
    Image.fromarray(dif).save(out / 'difusa.png')
    vb.a_obj(cuerpo, out / 'cuerpo.obj')
    esc = [{'obj': 'cuerpo.obj', 'textura': 'difusa.png'}]
    # Las mismas vistas que la guía del usuario (ejes de AC6: x izquierda, y arriba, z morro).
    vistas = {'arriba': [[0, 40, 4.5], [0, 0, 4.5], None, 36], 'lado': [[-40, 0.6, 4.5], [0, 0.6, 4.5], None, 21],
              'frente': [[0, 0.6, 40], [0, 0.6, 0], None, 15], 'tres_cuartos': [[-13, 7, 20], [0, 0, 4], 50, None],
              'toberas': [[0.0, 5.5, -13.5], [0, -0.2, -3.0], 50, None],
              'toberas_lado': [[-5.5, 1.5, -8.0], [0, 0, -3.0], 50, None],
              'detalle': [[4.0, 6.5, -11.0], [0, 0, -2.2], 50, None],
              'guia_posterior': [[1.5, -2.6, -11.5], [0, 0.2, -2.6], 50, None],
              'persecucion': [[0, 3.2, -17], [0, 0.6, 0], 40, None]}
    (out / 'escena.json').write_text(json.dumps({'mallas': esc, 'vistas': vistas}), encoding='utf-8')
    subprocess.Popen(vb.blender(a.blender) + ['-b', '--factory-startup', '--python', str(AQUI / 'blender_escena.py'),
                                              '--', str(out)])
    for _ in range(600):
        if (out / 'listo.txt').exists():
            print(f'vistas en {out}')
            return
        time.sleep(1)
    raise SystemExit('Blender no terminó en 10 minutos')


if __name__ == '__main__':
    main()
