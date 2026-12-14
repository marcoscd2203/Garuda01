"""Montaje del Harrier sobre las piezas móviles del F-2A de AC6.

Parte del modelo de Project Wingman (fuselaje, cúpula y asiento) y le pone lo que AC6 anima en sus aviones:
flaps, alerones, estabilizadores y timón con las charnelas del Harrier, aerofreno de la panza, las cuatro
toberas giratorias, y el tren de bicicleta de PW (AV8Gear: morro, principal doble y apoyos de ala) partido en
patas y ruedas, con sus pozos y compuertas. Cada pieza va en un objeto del exterior del F-2A (que ya cuelga de un hueso animado)
con su animación reescrita; los huesos de armas, luces y contactos se llevan a su sitio en el Harrier.

Fotogramas del juego: tren 0 = recogido, 50 = fuera y sin peso, 100 = con la suspensión apretada (en tierra);
flaps y aerofreno 50 = dentro, 100 = fuera; alerones, estabilizadores y timón 50 = neutro; toberas 50 = atrás,
100 = abajo (VTOL).
"""
from dataclasses import dataclass, field

import numpy as np

import animaciones as an
import mecanica as me
import modelo_propio as mp
import ndxr_escribir as nw
import piezas as pz

X = np.array([1.0, 0, 0])
# Suelo del hangar y de la pista respecto al avión: el mismo plano en el que se apoya el F-2A.
SUELO = lambda z: -1.57 - 0.0529 * (z - 1.09)  # noqa: E731

# Charnelas: lo alto de cada pata de AV8Gear (PW); los pozos guardan la pata recogida.
MORRO, MORRO_X, MORRO_Z = np.array([0, -0.48, 4.89]), 0.15, (4.78, 6.55)
PRINCIPAL, PRINCIPAL_X, PRINCIPAL_Z = np.array([0, -0.52, 1.30]), 0.33, (0.20, 1.50)
APOYO = np.array([2.53, 0.05, 0.80])
FRENO_X, FRENO_Z = 0.25, (-1.80, -0.78)
PILONES = {1.88: (-0.14, 1.98), 2.55: (-0.17, 2.24), 3.19: (-0.36, 1.63), 3.94: (-0.22, 1.14)}    # x: (y mín, z media)


@dataclass
class Montaje:
    cuerpo: nw.Malla = None                      # textura de la pintura
    mecanica: nw.Malla = None                    # fijo, textura «mecánica» (pozos, piloto, asiento, ventilador)
    cristal: nw.Malla = None                     # cúpula
    luces: nw.Malla = None                       # lentes de las luces de posición (también cristal)
    piezas: dict = field(default_factory=dict)   # objeto del exterior -> (textura, Malla en ejes del avión)
    huesos: dict = field(default_factory=dict)   # objeto -> posición del hueso con la que se restó la malla
    animadas: dict = field(default_factory=dict)  # hueso -> (traslación(f), giro(f) o None para conservarlo)
    fijos: dict = field(default_factory=dict)    # hueso -> traslación respecto a su padre


Z = {}


def _z(n):
    """Zona de la textura mecánica (mitad izquierda; la derecha es el asiento)."""
    x, y, w, h = me.zona(n)
    return (x / 2, y, w / 2, h)


def separar(m: nw.Malla, dom, nombres, *quien):
    s = np.isin(np.array(nombres)[dom][m.tris[:, 0]], quien)
    return pz.parte(m, s), s


def montar(cuerpo: nw.Malla, dom, nombres, cabina: nw.Malla, asiento: nw.Malla = None, tren_pw=None,
           propio=False) -> Montaje:
    """propio=True: cuerpo de modelo_propio (sin las limpiezas que necesitaba la malla de PW)."""
    mo = Montaje()
    quita = np.zeros(len(cuerpo.tris), bool)
    grupo = {}
    for g in ('Flaps_L', 'Flaps_R', 'Aileron_L', 'Aileron_R', 'Elevator_L', 'Elevator_R', 'Rudder',
              'EngineFront', 'EngineRear'):
        quien = [n for n in nombres if n.startswith(g)]
        grupo[g], s = separar(cuerpo, dom, nombres, *quien)
        if not len(grupo[g].tris):
            raise SystemExit(f'el glTF no tiene la pieza {g}: {nombres}')
        quita |= s
    # Rueda de apoyo de ala de PW (recogida dentro del carenado): sale del cuerpo (la pata lleva la suya).
    k = pz.componentes(cuerpo) if not propio else np.zeros(len(cuerpo.tris), int)
    c = cuerpo.pos[cuerpo.tris]
    for lado in (() if propio else (1, -1)):
        rueda = np.zeros(len(quita), bool)
        for u in np.unique(k[(c[:, :, 0] * lado > 2.40).all(1) & (c[:, :, 0] * lado < 2.66).all(1)]):
            s = k == u
            a, b = c[s].reshape(-1, 3).min(0), c[s].reshape(-1, 3).max(0)
            if a[2] > -0.86 and b[2] < -0.38 and b[1] < 0.22 and (np.abs(c[s][..., 0]) > 2.40).all() and not quita[s].any():
                rueda |= s
        quita |= rueda
    # Cordón detonante de la cúpula: muchísimos triángulos para un hilo.
    cordon = np.zeros(len(quita), bool)
    for u in (() if propio else np.unique(k)):
        s = k == u
        a, b = c[s].reshape(-1, 3).min(0), c[s].reshape(-1, 3).max(0)
        if s.sum() > 2000 and a[1] > 1.0 and b[1] < 1.3 and a[2] > 5 and b[2] < 6.6:
            cordon |= s
    hilo = nw.simplificar(pz.parte(cuerpo, cordon), 0.012) if cordon.any() else None
    quita |= cordon
    casco = pz.parte(cuerpo, ~quita)

    # ------------------------------------------------ panza: pozos, compuertas y aerofreno
    def panza(m):
        t = m.tris
        return (m.pos[t][:, :, 1].mean(1) < -0.28) & (m.nrm[t][:, :, 1].mean(1) < -0.25) & \
            (np.abs(m.pos[t][:, :, 0]).min(1) < 0.5)

    def corte(m, x, z):
        return pz.recortar(m, [((1, 0, 0), -x), ((-1, 0, 0), -x), ((0, 0, 1), z[0]), ((0, 0, -1), -z[1])], panza)

    mec = []
    for nombre, x, z, techo, obs in (('morro', MORRO_X, MORRO_Z, -0.12, (101, 104)),
                                     ('principal', PRINCIPAL_X, PRINCIPAL_Z, 0.16, (102, 103))):
        puerta, casco = corte(casco, x, z)
        mec.append(pz.pozo(puerta, (-x, x), z, techo, _z('pozo'), _z('pozo')))
        izq, der = pz.cortar(puerta, (1, 0, 0), 0.0)       # x >= 0 y x <= 0
        for ob, h, m in ((obs[0], 1, izq), (obs[1], -1, der)):
            borde = m.pos[np.abs(m.pos[:, 0] * h - x) < 0.02]
            eje = np.array([h * x, borde[:, 1].mean() + 0.01, z[0]])
            hoja = m
            # La cara interior lleva otra textura: va en otro objeto, con un hueso del tren que sobra.
            ob2, hueso2 = {101: (121, 177), 104: (123, 179), 102: (132, 190), 103: (134, 192)}[ob]
            mo.piezas[ob] = [('pintura', hoja)]
            mo.piezas[ob2] = [('mecanica', pz.reverso(m, _z('puerta'), 0.014))]
            mo.huesos[ob] = mo.huesos[ob2] = eje
            g = h * 92.0
            HUESO = {101: 153, 104: 157, 102: 155, 103: 156}[ob]
            mo.animadas[HUESO] = mo.animadas[hueso2] = (lambda f, e=eje: e, lambda f, g=g: an.cuaternion((0, 0, 1), g * an.entre(f, 0, 13)))
    freno, casco = corte(casco, FRENO_X, FRENO_Z)
    mec.append(pz.pozo(freno, (-FRENO_X, FRENO_X), FRENO_Z, -0.18, _z('pozo'), _z('pozo')))
    borde = freno.pos[freno.pos[:, 2] > FRENO_Z[1] - 0.03]
    eje = np.array([0, borde[:, 1].min() + 0.02, FRENO_Z[1]])
    martillo = pz.tubo(eje + [0, 0.04, -0.75], eje + [0, 0.02, -0.40], 0.022, _z('cromo'))
    mo.piezas[78] = [('pintura', freno)]
    mo.piezas[71] = [('mecanica', pz.unir(pz.reverso(freno, _z('puerta'), 0.016), martillo))]
    mo.huesos[78] = mo.huesos[71] = eje
    mo.animadas[91] = mo.animadas[84] = (lambda f, e=eje: e, lambda f: an.cuaternion(X, -62 * np.clip((f - 50) / 50, 0, 1)))

    # ------------------------------------------------ superficies de mando
    def superficie(ob, hueso, m, a, b, ley):
        a, b = np.array(a, float), np.array(b, float)
        eje = b - a
        eje = eje if eje[0] >= 0 else -eje
        centro = (a + b) / 2
        mo.piezas[ob] = [('pintura', m)]
        mo.huesos[ob] = centro
        mo.animadas[hueso] = (lambda f, c=centro: c, lambda f, e=eje, l=ley: an.cuaternion(e, l(f)))

    flap = lambda f: -50 * np.clip((f - 50) / 50, 0, 1)          # noqa: E731
    mando = lambda f: 0.5 * (f - 50)                             # noqa: E731
    cola = lambda f: 0.36 * (f - 50)                              # noqa: E731
    e = np.array([-1.0, 1, 1])
    f0, f1 = np.array([0.942, 0.609, 1.443]), np.array([2.442, 0.369, 0.919])
    a0, a1 = np.array([2.659, 0.322, 0.758]), np.array([4.164, 0.031, 0.28])
    q0, q1 = np.array([0.104, 0.556, -3.518]), np.array([2.054, -0.024, -3.518])
    superficie(62, 75, grupo['Flaps_L'], f0, f1, flap)
    superficie(63, 76, grupo['Flaps_R'], f0 * e, f1 * e, flap)
    superficie(64, 77, grupo['Aileron_L'], a0, a1, mando)
    superficie(65, 78, grupo['Aileron_R'], a0 * e, a1 * e, mando)
    superficie(66, 79, grupo['Elevator_L'], q0, q1, cola)
    superficie(67, 80, grupo['Elevator_R'], q0 * e, q1 * e, cola)
    t = np.array([0, 1.527, -3.707])
    mo.piezas[68] = [('pintura', grupo['Rudder'])]
    mo.huesos[68] = t
    mo.animadas[81] = (lambda f: t, lambda f: an.cuaternion((0, 0.97, -0.24), -0.5 * (f - 50)))

    # ------------------------------------------------ toberas Pegasus (delanteras frías, traseras calientes)
    for ob, hueso, g, c_ in ((1, 3, 'EngineFront', (0, 0.102, 3.509)), (4, 6, 'EngineRear', (0, -0.004, 1.741))):
        c_ = np.array(c_, float)
        mo.piezas[ob] = [('pintura', grupo[g])]
        mo.huesos[ob] = c_
        mo.animadas[hueso] = (lambda f, c=c_: c - [0, 0.034, 0],
                              lambda f: an.cuaternion(X, -98 * np.clip((f - 50) / 50, 0, 1)))

    if tren_pw:
        tren_de_pw(mo, tren_pw)
    else:
        tren(mo)

    # ------------------------------------------------ cabina y ventilador
    mec.append(piloto())
    mec.append(ventilador())
    mec.append(tablero())
    if asiento is None:
        asi = asiento_propio()
    else:
        asi = nw.Malla(asiento.pos, asiento.nrm, asiento.tan, asiento.bit,
                       np.stack([0.5 + (asiento.uv[:, 0] % 1.0) / 2, (asiento.uv[:, 1] % 1.0) / 2], 1), asiento.tris)
    mo.mecanica = pz.unir(asi, *mec)
    mo.cuerpo = pz.unir(casco, hilo)

    # ------------------------------------------------ cristal: cúpula y lentes de las luces
    luces = []
    for lado in (1, -1):
        luces.append(pz.elipsoide((lado * 4.535, -0.045, 0.45), (0.035, 0.026, 0.085), me.zona_cristal(LUZ[lado]), n=(12, 8)))
    luces.append(pz.elipsoide((0, 0.52, -4.86), (0.028, 0.028, 0.05), me.zona_cristal('blanco'), n=(10, 8)))
    caj = cabina.pos
    f = np.stack([(caj[:, 0] - caj[:, 0].min()) / np.ptp(caj[:, 0]), (caj[:, 2] - caj[:, 2].min()) / np.ptp(caj[:, 2])], 1)
    cab = nw.Malla(cabina.pos, cabina.nrm, cabina.tan, cabina.bit, pz.en_zona(f, me.zona_cristal('cupula')), cabina.tris)
    mo.cristal, mo.luces = cab, pz.unir(*luces)

    # ------------------------------------------------ huesos de armas, contactos y luces
    mo.fijos.update(puntos())
    return mo


# En AC6 la x positiva es el ala izquierda: luz roja.
LUZ = {1: 'rojo', -1: 'verde'}


def _uv_tren(m: nw.Malla) -> nw.Malla:
    """UV de AV8Gear (se repiten) dentro del cuarto inferior derecho de la textura mecánica, triángulo a triángulo."""
    t = m.tris.reshape(-1)
    uv = m.uv[t].reshape(-1, 3, 2)
    uv = np.clip(uv - np.floor(uv.mean(1, keepdims=True)), 0, 1).reshape(-1, 2)
    return nw.Malla(m.pos[t], m.nrm[t], m.tan[t], m.bit[t], np.stack([0.5 + uv[:, 0] / 2, 0.5 + uv[:, 1] / 2], 1),
                    np.arange(len(t)).reshape(-1, 3))


def tren_de_pw(mo: Montaje, partes):
    """El tren de PW (AV8Gear, una malla estática desplegada) en las piezas del tren del F-2A.

    partes: [(material, Malla)] en ejes de AC6; el material 0 es el tren (textura propia). Las compuertas (material
    1, pintadas, y las hojas largas del 0) no se montan: girarían con la pata. Cada pata se alarga lo justo para que
    sus ruedas pisen SUELO, y su charnela es lo alto de la pata.
    """
    m = _uv_tren(pz.unir(*[p for mat, p in partes if mat == 0]))
    comp = pz.componentes(m)
    grupos = {}
    for c in np.unique(comp):
        sel = comp == c
        v = m.pos[np.unique(m.tris[sel])]
        lo, hi = v.min(0), v.max(0)
        cx, cz = (lo[0] + hi[0]) / 2, (lo[2] + hi[2]) / 2
        plana = (hi - lo).min() < 0.06 and (hi - lo).max() > 0.3   # hoja fina y larga
        if sel.sum() < 300 and (plana or lo[1] > -0.45 and abs(cx) < 1.5):
            continue                                                    # compuerta
        g = ('apoyo', 1 if cx > 0 else -1) if abs(cx) > 1.5 else ('morro',) if cz > 3 else ('principal',)
        grupos.setdefault(g, ([], []))[0 if sel.sum() >= 300 else 1].append(sel)

    def pieza(sel):
        return pz.parte(m, np.any(sel, 0))

    def ruedas(g):
        out = []
        for sel in grupos[g][0]:
            w = pieza([sel])
            lo, hi = w.pos.min(0), w.pos.max(0)
            out.append((w, (lo + hi) / 2, (hi[1] - lo[1]) / 2))
        return out

    def estirar(pata: nw.Malla, ws, P):
        """Baja las ruedas hasta el suelo y estira la pata entre la charnela y el eje."""
        _, c, r = ws[0]
        dy = SUELO(c[2]) + r - c[1]
        f = np.clip((P[1] - pata.pos[:, 1]) / max(P[1] - c[1], 0.1), 0, 1)
        pata = nw.Malla(pata.pos + np.outer(f, [0, dy, 0]), pata.nrm, pata.tan, pata.bit, pata.uv, pata.tris)
        ws = [(nw.Malla(w.pos + [0, dy, 0], w.nrm, w.tan, w.bit, w.uv, w.tris), c + [0, dy, 0], r) for w, c, r in ws]
        return pata, ws

    def susp(f, d):
        return -d * an.entre(f, 30, 48) * (1 - an.entre(f, 50, 100))

    # --- Morro: recoge hacia delante.
    P = MORRO
    pata, ws = estirar(pieza(grupos[('morro',)][1]), ruedas(('morro',)), P)
    (w, eje, r), = ws
    mo.piezas[111] = [('mecanica', pata)]
    mo.huesos[111] = P
    mo.piezas[113] = [('mecanica', w)]
    mo.huesos[113] = eje
    mo.animadas[159] = (lambda f, P=P: P, lambda f: an.cuaternion(X, 0))
    mo.animadas[164] = (lambda f: np.array([0, susp(f, 0.09), 0]), lambda f: an.cuaternion(X, -96 * (1 - an.entre(f, 11, 42))))
    mo.animadas[166] = (lambda f, d=eje - P: d, None)
    mo.fijos[167] = eje - P + [0, -r, 0]

    # --- Principal: dos ruedas; recoge hacia atrás.
    P = PRINCIPAL
    pata, ws = estirar(pieza(grupos[('principal',)][1]), ruedas(('principal',)), P)
    mo.piezas[116] = [('mecanica', pata)]
    mo.huesos[116] = P
    giro = lambda f: an.cuaternion(X, 98 * (1 - an.entre(f, 11, 42)))   # noqa: E731
    baja = lambda f, P=P: P + np.array([0, susp(f, 0.08), 0])              # noqa: E731
    for s, ob, pata_h, sin, medio, rueda_h, cont in ((1, 118, 170, 171, 172, 173, 174), (-1, 129, 183, 184, 185, 186, 187)):
        w, c, r = next(x for x in ws if np.sign(x[1][0]) == s)
        mo.piezas[ob] = [('mecanica', w)]
        mo.huesos[ob] = c
        mo.animadas[pata_h] = (baja, giro)
        mo.fijos[sin] = np.zeros(3)
        mo.animadas[medio] = (lambda f: np.zeros(3), lambda f: an.cuaternion(X, 0))
        mo.animadas[rueda_h] = (lambda f, d=c - P: d, None)
        mo.fijos[cont] = c - P + [0, -r, 0]

    # --- Apoyos de ala: pata y rueda juntas; recogen hacia atrás, dentro de su carenado.
    for s, ob, h in ((1, 114, 168), (-1, 125, 181)):
        P = APOYO * [s, 1, 1]
        pata, ws = estirar(pieza(grupos[('apoyo', s)][1]), ruedas(('apoyo', s)), P)
        mo.piezas[ob] = [('mecanica', pz.unir(pata, ws[0][0]))]
        mo.huesos[ob] = P
        mo.animadas[h] = (lambda f, P=P: P + np.array([0, susp(f, 0.05), 0]), lambda f: an.cuaternion(X, 90 * (1 - an.entre(f, 8, 42))))


def tren(mo: Montaje):
    blanco, cromo, metal, goma = _z('pintura'), _z('cromo'), _z('metal'), _z('manguera')
    t = pz.tubo

    def susp(f, d):        # la rueda cuelga d más abajo cuando no hay peso
        return -d * an.entre(f, 30, 48) * (1 - an.entre(f, 50, 100))

    # --- Morro: pata con horquilla, tijera, martillo, faro; recoge hacia delante.
    P = MORRO
    r = 0.27
    cz = P[2] + 0.06
    cy = SUELO(cz) + r
    eje = np.array([0, cy, cz])
    pata = [pz.revolucion(P + [0, 0.02, 0], [0, cy + 0.52, P[2] + 0.01], [(0, 0), (0, .062), (.08, .062), (.10, .052), (.9, .052), (.92, .064), (1, .064), (1, 0)], blanco, 18),
            t([0, cy + 0.54, P[2] + 0.01], [0, cy + 0.36, P[2] + 0.02], 0.036, cromo, lados=16),
            t([0, cy + 0.40, P[2] + 0.015], [0, cy + 0.32, P[2] + 0.025], 0.056, blanco, lados=16),
            pz.caja([-0.125, cy + 0.315, P[2] - 0.035], [0.125, cy + 0.365, P[2] + 0.085], blanco),
            t(P + [-0.13, 0, 0], P + [0.13, 0, 0], 0.045, metal, lados=14),
            t([-0.14, cy, cz], [0.14, cy, cz], 0.030, metal, lados=14)]
    for s in (1, -1):
        pata += [pz.caja([s * 0.102, cy - 0.04, cz - 0.045], [s * 0.126, cy + 0.34, cz + 0.045], blanco),
                 t([s * 0.02, cy + 0.50, P[2] - 0.06], [s * 0.012, cy + 0.43, P[2] - 0.17], 0.012, blanco),      # tijera
                 t([s * 0.02, cy + 0.345, P[2] - 0.04], [s * 0.012, cy + 0.43, P[2] - 0.17], 0.012, blanco),
                 t([s * 0.05, cy + 0.95, P[2] + 0.03], [s * 0.05, cy + 0.56, P[2] + 0.05], 0.009, goma, lados=6)]
    pata += [t([0.0, P[1] - 0.02, P[2] - 0.0], [0.0, P[1] - 0.0, P[2] + 0.02], 0.03, metal),
             t([0.085, cy + 0.74, P[2] + 0.03], [0.085, cy + 0.74, P[2] + 0.13], 0.062, metal, r2=0.070, lados=20),
             pz.disco([0.085, cy + 0.74, P[2] + 0.1305], (0, 0, 1), 0.066, _z('faro'), 20, hueco=-0.012),
             pz.caja([-0.10, cy + 0.70, P[2] + 0.0], [-0.045, cy + 0.80, P[2] + 0.07], metal)]
    mo.piezas[111] = [('mecanica', pz.suavizar(pz.unir(*pata), 30))]
    mo.huesos[111] = P
    mo.piezas[113] = [('mecanica', pz.rueda(eje, r, 0.17, _z('banda'), _z('cara')))]
    mo.huesos[113] = eje
    mo.animadas[159] = (lambda f, P=P: P, lambda f: an.cuaternion(X, 0))
    mo.animadas[164] = (lambda f: np.array([0, susp(f, 0.09), 0]), lambda f: an.cuaternion(X, -96 * (1 - an.entre(f, 11, 42))))
    mo.animadas[166] = (lambda f, d=eje - P: d, None)
    mo.fijos[167] = eje - P + [0, -r, 0]

    # --- Principal: viga con dos ruedas, martillo y tijera; recoge hacia atrás.
    P = PRINCIPAL
    r, xr = 0.335, 0.205
    cz = P[2]
    cy = SUELO(cz) + r
    pata = [pz.revolucion(P + [0, 0.06, 0], [0, cy + 0.36, cz], [(0, 0), (0, .085), (.06, .085), (.08, .072), (.88, .072), (.90, .088), (1, .088), (1, 0)], blanco, 20),
            t([0, cy + 0.38, cz], [0, cy + 0.06, cz], 0.055, cromo, lados=18),
            pz.revolucion([0, cy + 0.12, cz], [0, cy - 0.075, cz], [(0, 0), (0, .062), (.25, .075), (.8, .075), (1, .05), (1, 0)], blanco, 18),
            t([-xr - 0.02, cy, cz], [xr + 0.02, cy, cz], 0.042, metal, lados=16),
            t(P + [-0.27, 0, 0], P + [0.27, 0, 0], 0.058, metal, lados=16),
            t([0, P[1] - 0.10, cz + 0.02], [0, P[1] + 0.02, cz + 0.20], 0.03, cromo)]
    for s in (1, -1):
        pata += [t([s * 0.03, cy + 0.40, cz + 0.08], [s * 0.018, cy + 0.25, cz + 0.22], 0.016, blanco),
                 t([s * 0.03, cy + 0.07, cz + 0.06], [s * 0.018, cy + 0.25, cz + 0.22], 0.016, blanco),
                 t([s * 0.23, P[1], cz], [s * 0.05, cy + 0.50, cz], 0.026, blanco),                     # tornapuntas
                 t([s * 0.075, P[1] - 0.05, cz - 0.05], [s * 0.075, cy + 0.10, cz - 0.07], 0.010, goma, lados=6),
                 t([s * (xr - 0.11), cy, cz], [s * (xr - 0.05), cy, cz], 0.15, metal, lados=22)]          # frenos
    mo.piezas[116] = [('mecanica', pz.suavizar(pz.unir(*pata), 30))]
    mo.huesos[116] = P
    giro = lambda f: an.cuaternion(X, 98 * (1 - an.entre(f, 11, 42)))   # noqa: E731
    baja = lambda f, P=P: P + np.array([0, susp(f, 0.08), 0])              # noqa: E731
    for s, ob, pata_h, sin, medio, rueda_h, cont in ((1, 118, 170, 171, 172, 173, 174), (-1, 129, 183, 184, 185, 186, 187)):
        c = np.array([s * xr, cy, cz])
        mo.piezas[ob] = [('mecanica', pz.rueda(c, r, 0.185, _z('banda'), _z('cara'), 34))]
        mo.huesos[ob] = c
        mo.animadas[pata_h] = (baja, giro)
        mo.fijos[sin] = np.zeros(3)
        mo.animadas[medio] = (lambda f: np.zeros(3), lambda f: an.cuaternion(X, 0))
        mo.animadas[rueda_h] = (lambda f, d=c - P: d, None)
        mo.fijos[cont] = c - P + [0, -r, 0]

    # --- Apoyos de ala: pata larga con horquilla; recogen hacia atrás, dentro de su carenado.
    for s, ob, h in ((1, 114, 168), (-1, 125, 181)):
        P = APOYO * [s, 1, 1]
        y = SUELO(P[2]) + 0.17
        pata = [pz.revolucion(P + [0, 0.03, 0], P * [1, 0, 1] + [0, y + 0.55, 0], [(0, 0), (0, .050), (.07, .050), (.08, .040), (.93, .034), (.94, .044), (1, .044), (1, 0)], blanco, 14),
                t(P * [1, 0, 1] + [0, y + 0.57, 0], P * [1, 0, 1] + [0, y + 0.25, 0], 0.024, cromo, lados=12),
                t(P + [-0.06, 0, 0], P + [0.06, 0, 0], 0.036, metal, lados=12),
                t(P * [1, 0, 1] + [0, y + 0.27, 0], P * [1, 0, 1] + [0, y + 0.20, 0], 0.036, blanco, lados=12),
                t(P * [1, 0, 1] + [0.035, y + 1.2, -0.03], P * [1, 0, 1] + [0.035, y + 0.3, -0.03], 0.007, goma, lados=6)]
        for q in (1, -1):
            pata += [pz.caja(P * [1, 0, 1] + [q * 0.088, y - 0.03, -0.03], P * [1, 0, 1] + [q * 0.104, y + 0.22, 0.03], blanco),
                     t(P * [1, 0, 1] + [q * 0.01, y + 0.56, -0.04], P * [1, 0, 1] + [q * 0.008, y + 0.41, -0.11], 0.008, blanco, lados=8),
                     t(P * [1, 0, 1] + [q * 0.01, y + 0.24, -0.035], P * [1, 0, 1] + [q * 0.008, y + 0.41, -0.11], 0.008, blanco, lados=8)]
        pata += [pz.caja(P * [1, 0, 1] + [-0.104, y + 0.20, -0.035], P * [1, 0, 1] + [0.104, y + 0.225, 0.035], blanco),
                 t(P * [1, 0, 1] + [-0.105, y, 0], P * [1, 0, 1] + [0.105, y, 0], 0.02, metal, lados=12)]
        pata.append(pz.rueda(P * [1, 0, 1] + [0, y, 0], 0.17, 0.12, _z('banda'), _z('cara'), 26))
        mo.piezas[ob] = [('mecanica', pz.suavizar(pz.unir(*pata), 30))]
        mo.huesos[ob] = P
        mo.animadas[h] = (lambda f, P=P: P + np.array([0, susp(f, 0.05), 0]), lambda f: an.cuaternion(X, 90 * (1 - an.entre(f, 8, 42))))


def ventilador() -> nw.Malla:
    """Primera etapa del Pegasus vista por cada toma: 23 palas torcidas con su nervadura, el cono y el aro. El eje
    del motor queda en el plano central, así que cada toma enseña su media cara, recortada por el conducto."""
    R0, R1, N, z = 0.17, 0.80, 23, 4.42
    metal, oscuro, cromo = _z('metal'), _z('goma'), _z('cromo')
    ms = []
    for s in (1, -1):
        eje = np.array([s * 0.30, 0.16])
        dentro = lambda p, s=s: ((p[..., 0] - s * 0.715) / 0.350) ** 2 + ((p[..., 1] - 0.16) / 0.415) ** 2 < 1   # noqa: E731
        radios = np.linspace(R0, R1, 15)
        for k in range(N):
            a0 = 2 * np.pi * k / N
            filas = []
            for r in radios:
                f = (r - R0) / (R1 - R0)
                a = a0 + 0.32 * f ** 1.4                       # barrido
                c = (0.10 + 0.075 * f)                          # cuerda
                paso = np.radians(38 + 26 * f)                  # la punta casi tumbada
                t = np.array([-np.sin(a), np.cos(a)])
                q = eje + r * np.array([np.cos(a), np.sin(a)])
                fila = []
                for u in (-0.5, 0.0, 0.5):
                    d = t * u * c * np.sin(paso)
                    fila.append([q[0] + d[0], q[1] + d[1], z - u * c * np.cos(paso) + 0.012 * (1 - 4 * u * u)])
                filas.append(fila)
            G = np.array(filas)
            n_, m_ = G.shape[:2]
            idx = np.arange(n_ * m_).reshape(n_, m_)
            a_, b_, c_, d_ = idx[:-1, :-1].ravel(), idx[1:, :-1].ravel(), idx[1:, 1:].ravel(), idx[:-1, 1:].ravel()
            tris = np.concatenate([np.stack([a_, b_, c_], 1), np.stack([a_, c_, d_], 1)])
            pos = G.reshape(-1, 3)
            tris = tris[dentro(pos[tris]).all(1)]
            if not len(tris):
                continue
            nrm = np.zeros_like(pos)
            cara = np.cross(pos[tris[:, 1]] - pos[tris[:, 0]], pos[tris[:, 2]] - pos[tris[:, 0]])
            cara *= np.where(cara[:, 2:] < 0, -1, 1)            # se ven desde delante
            for j in range(3):
                np.add.at(nrm, tris[:, j], cara)
            uv = np.stack([np.tile([0.0, 0.5, 1.0], n_), np.repeat(np.linspace(0, 1, n_), m_)], 1)
            ms.append(pz.parte(pz.hacer(pos, nrm, pz.en_zona(uv, metal), tris), slice(None)))
        # Cono central (la parte que asoma) y aro de la carcasa.
        cono = pz.revolucion((eje[0], eje[1], z - 0.02), (eje[0], eje[1], z + 0.26), [(0, R0), (0.35, R0 * 0.92), (0.75, R0 * 0.55), (1, 0.01)],
                             metal, 28)
        ms.append(pz.parte(cono, dentro(cono.pos[cono.tris]).all(1)))
        ang = np.linspace(0, 2 * np.pi, 41)
        aro = [np.array([s * 0.715 + 0.342 * np.cos(q), 0.16 + 0.407 * np.sin(q), 4.50]) for q in ang]
        ms += [pz.tubo(a, b, 0.010, cromo, lados=6) for a, b in zip(aro[:-1], aro[1:])]
    return pz.unir(*ms)


def tablero() -> nw.Malla:
    """Tablero y visera antirreflejos vistos desde fuera, con el bloque del HUD y su cristal de apoyo."""
    G, M = _z('goma'), _z('metal')
    ang = np.linspace(0, np.pi, 17)
    filas = []
    for z, alto, medio in ((6.66, 0.755, 0.335), (6.72, 0.765, 0.335), (6.90, 0.745, 0.315), (7.08, 0.680, 0.260), (7.20, 0.600, 0.200), (7.26, 0.540, 0.120)):
        base = min(float(mp.lomo_y(z, medio)), alto) - 0.10
        c, s = np.cos(ang), np.sin(ang)
        filas.append(np.stack([medio * np.sign(c) * np.abs(c) ** 0.6, base + (alto - base) * np.abs(s) ** 0.6, np.full_like(c, z)], 1))
    visera, _ = mp.rejilla(np.array(filas))
    visera = nw.Malla(visera.pos, visera.nrm, visera.tan, visera.bit, pz.en_zona(visera.uv, G), visera.tris)
    ms = [visera, pz.caja((-0.31, 0.12, 6.70), (0.31, 0.70, 6.74), G),
          pz.caja((-0.085, 0.73, 6.70), (0.085, 0.80, 6.90), G),                                    # HUD
          pz.caja((-0.15, 0.52, 6.692), (-0.04, 0.63, 6.702), M), pz.caja((0.04, 0.52, 6.692), (0.15, 0.63, 6.702), M)]
    ms += [pz.tubo((s * 0.08, 0.79, 6.74), (s * 0.08, 0.95, 6.80), 0.006, G, lados=6) for s in (1, -1)]
    ms += [pz.caja((min(s * 0.24, s * 0.335), 0.18, 5.80), (max(s * 0.24, s * 0.335), 0.46, 6.68), G) for s in (1, -1)]   # consolas
    return pz.unir(*ms)


def asiento_propio() -> nw.Malla:
    """Asiento eyectable sencillo detrás del piloto: bastidor, respaldo, cojines, reposacabezas y tirador."""
    M, A, K = _z('goma'), _z('arnes'), _z('aviso')
    ms = [pz.caja((-0.21, 0.22, 5.60), (0.21, 1.12, 5.70), M),          # bastidor
          pz.caja((-0.19, 0.30, 5.70), (0.19, 0.98, 5.76), A),          # respaldo
          pz.caja((-0.20, 0.22, 5.70), (0.20, 0.31, 6.18), A),          # cojín
          pz.caja((-0.15, 1.02, 5.70), (0.15, 1.20, 5.80), A),          # reposacabezas
          pz.caja((-0.22, 0.20, 5.62), (-0.18, 0.92, 6.14), M), pz.caja((0.18, 0.20, 5.62), (0.22, 0.92, 6.14), M)]
    ms += [pz.tubo((s * 0.06, 0.30, 6.18), (s * 0.06, 0.24, 6.23), 0.012, K, lados=8) for s in (1, -1)]
    ms += [pz.tubo((s * 0.17, 1.12, 5.63), (s * 0.17, 1.22, 5.63), 0.03, M, lados=10) for s in (1, -1)]
    return pz.unir(*ms)


def piloto() -> nw.Malla:
    """Piloto sentado: casco con visera, máscara, torso con arnés, brazos a los mandos y piernas."""
    T, A, G, C, V, N = (_z(k) for k in ('traje', 'arnes', 'guante', 'casco', 'visor', 'goma'))
    cab = np.array([0, 0.965, 5.915])
    R = pz.giro(X, 6)
    ms = [pz.elipsoide(cab, (0.118, 0.135, 0.142), C, R, (22, 16)),
          pz.elipsoide(cab + [0, 0.012, 0.018], (0.112, 0.085, 0.136), V, R, (22, 12), (-50, 62)),
          pz.tubo(cab + [0, 0.125, -0.06], cab + [0, 0.120, 0.095], 0.022, C, lados=10),
          pz.elipsoide(cab + [0, -0.075, 0.105], (0.052, 0.052, 0.062), N, None, (14, 10)),
          pz.tubo(cab + [0, -0.10, 0.145], cab + [0.05, -0.28, 0.12], 0.016, _z('manguera'), lados=8),
          pz.tubo(cab + [0.05, -0.28, 0.12], cab + [0.12, -0.42, 0.06], 0.016, _z('manguera'), lados=8),
          pz.tubo(cab + [0, -0.10, -0.01], cab + [0, -0.20, -0.02], 0.062, T, lados=12),
          pz.elipsoide((0, 0.60, 5.90), (0.195, 0.235, 0.125), A, pz.giro(X, -8), (22, 14)),
          pz.elipsoide((0, 0.40, 5.95), (0.165, 0.17, 0.135), T, None, (18, 10))]
    for s in (1, -1):
        h, c, m = np.array([s * 0.205, 0.725, 5.90]), np.array([s * 0.262, 0.46, 6.02]), np.array([s * 0.17, 0.44, 6.27])
        ms += [pz.elipsoide(h, (0.072, 0.072, 0.075), T, None, (12, 8)), pz.tubo(h, c, 0.060, T, 0.050, 12),
               pz.elipsoide(c, (0.052, 0.052, 0.052), T, None, (12, 8)), pz.tubo(c, m, 0.048, T, 0.036, 12),
               pz.elipsoide(m, (0.040, 0.044, 0.056), G, None, (12, 8)),
               pz.tubo((s * 0.09, 0.34, 6.00), (s * 0.12, 0.40, 6.42), 0.085, T, 0.068, 14),
               pz.elipsoide((s * 0.12, 0.40, 6.42), (0.070, 0.070, 0.070), T, None, (12, 8)),
               pz.tubo((s * 0.12, 0.40, 6.42), (s * 0.12, 0.08, 6.66), 0.062, T, 0.050, 12)]
    return pz.unir(*ms)


def puntos() -> dict:
    """Huesos sin animación en su sitio del Harrier (posición respecto a su padre, que está en el origen)."""
    P = {}
    sub, ade = 0.15, 0.40        # el arma cuelga algo por debajo y por delante del centro del pilón

    def punto(x, dy=0.0):
        y, z = PILONES[x]
        return np.array([x, y - sub + dy, z + ade])

    parejas = {(132, 133): 3.94, (134, 135): 3.19, (137, 138): 3.94, (139, 140): 3.19, (141, 142): 1.88,
               (144, 145): 3.19, (146, 147): 1.88, (149, 150): 3.94, (151, 152): 3.19}
    for (a, b), x in parejas.items():
        P[('par', a, b)] = punto(x)
    # Misiles de serie: en el pilón de delante de cada apoyo de ala, como los Sidewinder del AV-8B.
    P[('par', 111, 113)] = punto(2.55, 0.02)
    P[('par', 112, 114)] = punto(2.55, 0.02)
    P[('par', 125, 127)] = punto(3.94, 0.02)
    P[('par', 106, 107)] = np.array([4.54, -0.04, 0.28])       # estelas de la punta del ala
    P[('par', 122, 123)] = np.array([4.54, -0.04, 0.0])
    for k in [k for k in P if isinstance(k, tuple)]:
        v = P.pop(k)
        P[k[1]], P[k[2]] = v, v * [-1, 1, 1]
    P[115] = np.array([0.556, -0.632, 3.80])                      # boca del cañón
    P[116] = np.array([0, 1.22, 2.0])                           # balizas
    P[117] = np.array([0, -0.62, 2.6])
    return P
