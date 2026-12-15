"""Volumen de sombra (los objetos *_SVM del hijo 18) como los de AC6.

El juego estira en el sombreador de vértices, en la dirección de la luz, los vértices cuya normal no mira al sol. Por eso
el F-2A trae una malla cerrada de pocas caras planas, cada una con sus tres vértices y la normal de la cara, y en cada
arista dos triángulos de grosor cero que unen los vértices de las dos caras: al estirar, se abren y hacen de pared.
Hasta el 14/12/2026 el Harrier llevaba su malla simplificada con normales suavizadas y sin esas aristas: al estirarse
salían rayas translúcidas desde todo el avión (captura del usuario del 14/12).

Aquí: cada pieza conexa del modelo (las largas, en tramos) se cambia por su envolvente convexa, que es cerrada; un
poco metida hacia dentro para que el avión no se haga sombra a sí mismo en la superficie.
"""
import numpy as np

import ndxr_escribir as nw

# Direcciones para quedarse con los puntos extremos de cada tramo (las caras de la envolvente salen de ellos).
_g = (1 + 5 ** 0.5) / 2
_k = np.arange(20) + 0.5
_DIRS = np.stack([np.cos(2 * np.pi * _k / _g) * np.sqrt(1 - (1 - 2 * _k / 20) ** 2),
                  1 - 2 * _k / 20, np.sin(2 * np.pi * _k / _g) * np.sqrt(1 - (1 - 2 * _k / 20) ** 2)], 1)
_DIRS = np.concatenate([_DIRS, np.eye(3), -np.eye(3)])


def _piezas(m: nw.Malla):
    """Grupos de vértices conexos (por triángulos y por posición repetida en las costuras)."""
    n = len(m.pos)
    padre = np.arange(n)

    def raiz(i):
        while padre[i] != i:
            padre[i] = padre[padre[i]]
            i = padre[i]
        return i
    _, igual = np.unique(m.pos.round(4), axis=0, return_inverse=True)
    igual = igual.reshape(-1)
    primero = {}
    pares = [(t[0], t[1]) for t in m.tris] + [(t[1], t[2]) for t in m.tris]
    for i, g in enumerate(igual):
        if g in primero:
            pares.append((primero[g], i))
        else:
            primero[g] = i
    for a, b in pares:
        ra, rb = raiz(a), raiz(b)
        if ra != rb:
            padre[ra] = rb
    r = np.array([raiz(i) for i in range(n)])
    usados = np.unique(m.tris)
    return [usados[r[usados] == g] for g in np.unique(r[usados])]


def _envolvente(p: np.ndarray):
    """Envolvente convexa de pocos puntos por fuerza bruta (sirve para unas decenas): triángulos hacia fuera."""
    p = p + np.random.default_rng(len(p)).normal(0, 1e-5, p.shape)      # sin cuatro puntos en un plano
    n = len(p)
    i, j, k = np.array([(a, b, c) for a in range(n) for b in range(a + 1, n) for c in range(b + 1, n)]).T
    nr = np.cross(p[j] - p[i], p[k] - p[i])
    d = np.einsum('tnc,tc->tn', p[None] - p[i][:, None], nr)
    d[np.arange(len(i)), i] = d[np.arange(len(i)), j] = d[np.arange(len(i)), k] = 0
    fuera = (d <= 1e-12).all(1)        # todos detrás: la normal (j-i)x(k-i) ya mira hacia fuera
    dentro = (d >= -1e-12).all(1)      # todos delante: se da la vuelta
    t = np.concatenate([np.stack([i, j, k], 1)[fuera], np.stack([i, k, j], 1)[dentro & ~fuera]])
    return p, t


def _cerrada(t):
    aristas = {}
    for f in t:
        for a, b in ((f[0], f[1]), (f[1], f[2]), (f[2], f[0])):
            aristas[(a, b)] = aristas.get((a, b), 0) + 1
    return all(v == 1 and aristas.get((b, a)) == 1 for (a, b), v in aristas.items())


def _tramos(p: np.ndarray, largo: float):
    """Parte una pieza larga en tramos a lo largo de su eje mayor (con un poco de solape)."""
    caja = p.max(0) - p.min(0)
    eje = int(np.argmax(caja))
    n = max(1, int(np.ceil(caja[eje] / largo)))
    cortes = np.linspace(p[:, eje].min(), p[:, eje].max(), n + 1)
    return [p[(p[:, eje] >= a - 0.02) & (p[:, eje] <= b + 0.02)] for a, b in zip(cortes[:-1], cortes[1:])]


def volumen(m: nw.Malla, largo=1.2, minimo=0.25, dentro=0.012) -> nw.Malla:
    """Volumen de sombra de la malla: envolventes convexas de sus piezas, caras planas y aristas de grosor cero."""
    caras = []
    for idx in _piezas(m):
        p = np.unique(m.pos[idx].round(4), axis=0)
        if (p.max(0) - p.min(0)).max() < minimo or len(p) < 4:
            continue                                     # antenas, tubos finos: no dan sombra que se vea
        for q in _tramos(p, largo):
            if len(q) < 4:
                continue
            q = q[np.unique(np.argmax(q @ _DIRS.T, axis=0))]
            if len(q) < 4:
                continue
            q, t = _envolvente(q)
            if len(t) < 4 or not _cerrada(t):
                continue
            # Hacia dentro: cada vértice, por la media de las normales de sus caras (sin pasar del centro).
            nf = np.cross(q[t[:, 1]] - q[t[:, 0]], q[t[:, 2]] - q[t[:, 0]])
            nf /= np.maximum(np.linalg.norm(nf, axis=1, keepdims=True), 1e-12)
            nv = np.zeros_like(q)
            np.add.at(nv, t.ravel(), np.repeat(nf, 3, 0))
            nv /= np.maximum(np.linalg.norm(nv, axis=1, keepdims=True), 1e-12)
            espesor = (q.max(0) - q.min(0)).min()
            q = q - nv * min(dentro, espesor * 0.2)
            caras.append((q, t))
    return montar(caras)


def montar(caras) -> nw.Malla:
    """Malla del formato *_SVM a partir de mallas cerradas (posiciones, triángulos hacia fuera)."""
    pos, nrm, tris = [], [], []
    base = 0
    for q, t in caras:
        nf = np.cross(q[t[:, 1]] - q[t[:, 0]], q[t[:, 2]] - q[t[:, 0]])
        nf /= np.maximum(np.linalg.norm(nf, axis=1, keepdims=True), 1e-12)
        pos.append(q[t].reshape(-1, 3))
        nrm.append(np.repeat(nf, 3, 0))
        propio = base + np.arange(len(t) * 3).reshape(-1, 3)        # vértice k de la cara f = propio[f, k]
        tris.append(propio)
        donde = {}
        for f, c in enumerate(t):
            for e in range(3):
                donde[(c[e], c[(e + 1) % 3])] = (propio[f, e], propio[f, (e + 1) % 3])
        for (a, b), (a0, a1) in donde.items():
            if a < b:                                     # cada arista una vez: la cara de enfrente la recorre al revés
                b0, b1 = donde[(b, a)]                    # b0 en la posición de b (= a1), b1 en la de a (= a0)
                tris.append(np.array([[a1, a0, b1], [a1, b1, b0]]))
        base += len(t) * 3
    pos, nrm = np.concatenate(pos), np.concatenate(nrm)
    cero = np.zeros_like(pos)
    return nw.Malla(pos, nrm, cero, cero, np.zeros((len(pos), 2)), np.concatenate(tris).astype(np.int64))
