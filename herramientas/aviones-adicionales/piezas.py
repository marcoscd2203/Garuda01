"""Geometría para los aviones adicionales: primitivas con UV, corte de mallas por planos y piezas sueltas.

Todo en ejes de AC6 (x lateral, y arriba, z morro) y con nw.Malla. Las UV de las primitivas caen en una
zona (x, y, ancho, alto) de la textura que se les pase, en fracciones 0..1.
"""
import numpy as np

import ndxr_escribir as nw


def hacer(pos, nrm, uv, tris) -> nw.Malla:
    """Malla con tangentes sacadas de las UV (las del mapa de normales)."""
    pos, nrm, uv = (np.asarray(a, np.float64) for a in (pos, nrm, uv))
    tris = np.asarray(tris, np.int64).reshape(-1, 3)
    nrm = nrm / np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-9)
    e1, e2 = pos[tris[:, 1]] - pos[tris[:, 0]], pos[tris[:, 2]] - pos[tris[:, 0]]
    d1, d2 = uv[tris[:, 1]] - uv[tris[:, 0]], uv[tris[:, 2]] - uv[tris[:, 0]]
    det = d1[:, 0] * d2[:, 1] - d2[:, 0] * d1[:, 1]
    r = np.where(np.abs(det) > 1e-12, 1 / np.where(det == 0, 1, det), 0)[:, None]
    t = (e1 * d2[:, 1:2] - e2 * d1[:, 1:2]) * r
    tan = np.zeros_like(pos)
    for k in range(3):
        np.add.at(tan, tris[:, k], t)
    tan -= nrm * (tan * nrm).sum(1, keepdims=True)
    corto = np.linalg.norm(tan, axis=1) < 1e-9
    otro = np.cross(nrm, np.where(np.abs(nrm[:, :1]) < 0.9, [[1.0, 0, 0]], [[0, 1.0, 0]]))
    tan[corto] = otro[corto]
    tan /= np.maximum(np.linalg.norm(tan, axis=1, keepdims=True), 1e-9)
    # Bitangente: hacia donde crece v (las UV pueden ir en espejo).
    b = (e2 * d1[:, :1] - e1 * d2[:, :1]) * r
    bv = np.zeros_like(pos)
    for k in range(3):
        np.add.at(bv, tris[:, k], b)
    bit = np.cross(nrm, tan)
    bit *= np.where((bit * bv).sum(1, keepdims=True) < 0, -1.0, 1.0)
    return nw.orientar(nw.Malla(pos, nrm, tan, bit, uv, tris))


def unir(*ms) -> nw.Malla:
    ms = [m for m in ms if m is not None and len(m.tris)]
    n = np.cumsum([0] + [len(m.pos) for m in ms])
    return nw.Malla(*(np.concatenate([getattr(m, k) for m in ms]) for k in ('pos', 'nrm', 'tan', 'bit', 'uv')),
                    np.concatenate([m.tris + s for m, s in zip(ms, n)]))


def parte(m: nw.Malla, sel) -> nw.Malla:
    """Los triángulos elegidos, con solo sus vértices."""
    t = m.tris[sel]
    u, loc = np.unique(t, return_inverse=True)
    return nw.Malla(m.pos[u], m.nrm[u], m.tan[u], m.bit[u], m.uv[u], loc.reshape(-1, 3))


def mover(m: nw.Malla, R=None, d=(0, 0, 0), centro=(0, 0, 0)) -> nw.Malla:
    R = np.eye(3) if R is None else R
    c = np.asarray(centro, float)
    return nw.Malla((m.pos - c) @ R.T + c + np.asarray(d, float), m.nrm @ R.T, m.tan @ R.T, m.bit @ R.T, m.uv, m.tris)


def espejo(m: nw.Malla) -> nw.Malla:
    s = np.array([-1.0, 1, 1])
    return nw.orientar(nw.Malla(m.pos * s, m.nrm * s, m.tan * s, m.bit * s, m.uv, m.tris))


def reverso(m: nw.Malla, zona, grosor=0.012) -> nw.Malla:
    """Cara interior de una chapa: la misma malla del revés, algo hacia dentro y con las UV de `zona`
    proyectadas según su caja."""
    a, b = m.pos.min(0), m.pos.max(0)
    ejes = np.argsort(b - a)[::-1][:2]
    f = (m.pos[:, ejes] - a[ejes]) / np.maximum(b - a, 1e-6)[ejes]
    return hacer(m.pos - m.nrm * grosor, -m.nrm, en_zona(f[:, ::-1], zona), m.tris)


def en_zona(f, zona):
    x, y, w, h = zona
    return np.stack([x + np.asarray(f)[:, 0] * w, y + np.asarray(f)[:, 1] * h], 1)


def giro(eje, grados) -> np.ndarray:
    e = np.asarray(eje, float)
    e = e / np.linalg.norm(e)
    a = np.radians(grados)
    K = np.array([[0, -e[2], e[1]], [e[2], 0, -e[0]], [-e[1], e[0], 0]])
    return np.eye(3) + np.sin(a) * K + (1 - np.cos(a)) * K @ K


def _base(d):
    d = d / np.linalg.norm(d)
    u = np.cross(d, [0, 0, 1.0] if abs(d[2]) < 0.9 else [0, 1.0, 0])
    u /= np.linalg.norm(u)
    return d, u, np.cross(d, u)


def revolucion(a, b, perfil, zona, lados=20) -> nw.Malla:
    """Cuerpo de revolución entre a y b. perfil: [(fracción a lo largo, radio)], v de la zona según el perfil."""
    a, b = np.asarray(a, float), np.asarray(b, float)
    L = np.linalg.norm(b - a)
    d, u, v = _base(b - a)
    ang = np.linspace(0, 2 * np.pi, lados + 1)
    cs = np.cos(ang)[:, None] * u + np.sin(ang)[:, None] * v
    p = np.array(perfil, float)
    largo = np.concatenate([[0], np.cumsum(np.hypot(np.diff(p[:, 0]) * L, np.diff(p[:, 1])))])
    largo /= max(largo[-1], 1e-9)
    pos, nrm, uv, tris = [], [], [], []
    # Un anillo doble por tramo: aristas marcadas donde el perfil cambia de dirección.
    for i in range(len(p) - 1):
        (f0, r0), (f1, r1) = p[i], p[i + 1]
        s = np.array([(f1 - f0) * L, r1 - r0])
        if np.hypot(*s) < 1e-7:
            continue
        s /= np.hypot(*s)
        n = cs * s[0] - d * s[1]
        o = sum(len(x) for x in pos)
        for f, r, w in ((f0, r0, largo[i]), (f1, r1, largo[i + 1])):
            pos.append(a + d * f * L + cs * r)
            nrm.append(n)
            uv.append(en_zona(np.stack([ang / (2 * np.pi), np.full(lados + 1, w)], 1), zona))
        k = np.arange(lados)
        q = lados + 1
        tris += [np.stack([o + k, o + k + 1, o + q + k], 1), np.stack([o + k + 1, o + q + k + 1, o + q + k], 1)]
    return hacer(np.concatenate(pos), np.concatenate(nrm), np.concatenate(uv), np.concatenate(tris))


def tubo(a, b, r, zona, r2=None, lados=14) -> nw.Malla:
    """Cilindro cerrado."""
    return revolucion(a, b, [(0, 0), (0, r), (1, r if r2 is None else r2), (1, 0)], zona, lados)


def disco(c, n, r, zona, lados=32, r_int=0.0, hueco=0.0) -> nw.Malla:
    """Disco plano (o cónico: el centro se hunde `hueco` hacia -n) con la imagen de la zona de frente."""
    c = np.asarray(c, float)
    d, u, v = _base(np.asarray(n, float))
    ang = np.linspace(0, 2 * np.pi, lados + 1)[:-1]
    cs = np.cos(ang)[:, None] * u + np.sin(ang)[:, None] * v
    uva = np.stack([0.5 + 0.5 * np.cos(ang), 0.5 - 0.5 * np.sin(ang)], 1)
    pos = np.concatenate([[c - d * hueco], c + cs * r])
    uv = en_zona(np.concatenate([[[0.5, 0.5]], uva]), zona)
    k = np.arange(lados)
    return hacer(pos, np.tile(d, (len(pos), 1)), uv, np.stack([0 * k, 1 + k, 1 + (k + 1) % lados], 1))


def caja(a, b, zona, R=None, dentro=False, sin=()) -> nw.Malla:
    """Caja entre dos esquinas; dentro=True para verla por dentro; sin: caras que no van ('+y', '-x'…)."""
    a, b = np.minimum(a, b).astype(float), np.maximum(a, b).astype(float)
    c, h = (a + b) / 2, (b - a) / 2
    pos, nrm, uv, tris = [], [], [], []
    for e in range(3):
        for s in (1, -1):
            if f"{'+' if s > 0 else '-'}{'xyz'[e]}" in sin:
                continue
            n = np.zeros(3)
            n[e] = s
            i, j = [k for k in range(3) if k != e]
            o = len(pos)
            for p, q in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                w = n.copy()
                w[i], w[j] = p, q
                pos.append(w * h)
                nrm.append(-n if dentro else n)
                f = (np.array([p, q]) + 1) / 2
                uv.append(f[::-1] if h[j] > h[i] else f)
            tris += [(o, o + 1, o + 2), (o, o + 2, o + 3)]
    pos, nrm = np.array(pos), np.array(nrm)
    if R is not None:
        pos, nrm = pos @ R.T, nrm @ R.T
    return hacer(pos + c, nrm, en_zona(np.array(uv), zona), tris)


def rueda(c, r, ancho, z_banda, z_cara, lados=30) -> nw.Malla:
    """Rueda con eje en x: banda redondeada y dos caras (flanco y llanta, pintados en z_cara)."""
    c = np.asarray(c, float)
    h = ancho / 2
    perfil = [(0.0, r * 0.80), (0.03, r * 0.90), (0.12, r * 0.965), (0.28, r), (0.72, r), (0.88, r * 0.965),
              (0.97, r * 0.90), (1.0, r * 0.80)]
    m = [revolucion(c - [h, 0, 0], c + [h, 0, 0], perfil, z_banda, lados)]
    for s in (1, -1):
        m.append(_cara_rueda(c + [s * h, 0, 0], s, r * 0.80, r * 0.42, 0.28 * ancho, z_cara, lados))
    return suavizar(unir(*m), 35)


def _cara_rueda(c, s, r, r_llanta, fondo, zona, lados):
    """Flanco del neumático hasta la llanta y llanta hundida; la zona es una foto frontal de la cara."""
    ang = np.linspace(0, 2 * np.pi, lados + 1)[:-1]
    pos, uv, nrm, tris = [], [], [], []
    anillos = [(r, 0.0, 0.2), (r_llanta * 1.12, -0.10 * fondo, 0.0), (r_llanta, -0.45 * fondo, -0.6),
               (r_llanta * 0.9, -fondo, 0.0), (r_llanta * 0.35, -fondo * 0.6, 0.5), (0.0, -fondo * 0.35, 0.0)]
    for rr, x, inc in anillos:
        cs = np.stack([0 * ang, np.sin(ang), np.cos(ang)], 1)
        pos.append(np.array(c) + cs * rr + np.array([s * x, 0, 0]))
        n = cs * inc + np.array([s, 0, 0])
        nrm.append(n)
        uv.append(en_zona(np.stack([0.5 + 0.5 * np.cos(ang) * rr / r, 0.5 - 0.5 * np.sin(ang) * rr / r], 1), zona))
    k = np.arange(lados)
    for i in range(len(anillos) - 1):
        a, b = i * lados, (i + 1) * lados
        k2 = (k + 1) % lados
        tris += [np.stack([a + k, a + k2, b + k], 1), np.stack([a + k2, b + k2, b + k], 1)]
    return hacer(np.concatenate(pos), np.concatenate(nrm), np.concatenate(uv), np.concatenate(tris))


def suavizar(m: nw.Malla, grados=40) -> nw.Malla:
    """Promedia normales de vértices en el mismo sitio si forman menos de `grados`."""
    q = np.unique(np.round(m.pos * 5000).astype(np.int64), axis=0, return_inverse=True)[1].reshape(-1)
    orden = np.argsort(q, kind='stable')
    cortes = np.flatnonzero(np.diff(q[orden])) + 1
    n = m.nrm.copy()
    cmin = np.cos(np.radians(grados))
    for g in np.split(orden, cortes):
        if len(g) > 1:
            k = (m.nrm[g] @ m.nrm[g].T) > cmin
            n[g] = k.astype(float) @ m.nrm[g]
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    return nw.Malla(m.pos, n, m.tan, m.bit, m.uv, m.tris)


def elipsoide(c, r, zona, R=None, n=(18, 12), lat=(-90, 90)) -> nw.Malla:
    """Elipsoide de radios r (x, y, z) girado por R; lat: banda de latitudes sobre el eje y."""
    u = np.linspace(0, 2 * np.pi, n[0] + 1)
    v = np.radians(np.linspace(*lat, n[1] + 1))
    U, V = np.meshgrid(u, v)
    e = np.stack([np.cos(V) * np.sin(U), np.sin(V), np.cos(V) * np.cos(U)], -1).reshape(-1, 3)
    r = np.asarray(r, float)
    pos, nrm = e * r, e / r
    if R is not None:
        pos, nrm = pos @ R.T, nrm @ R.T
    uv = en_zona(np.stack([U.reshape(-1) / (2 * np.pi), 1 - (np.arange(len(e)) // (n[0] + 1)) / n[1]], 1), zona)
    w = n[0] + 1
    k = (np.arange(n[1])[:, None] * w + np.arange(n[0])).reshape(-1)
    t = np.concatenate([np.stack([k, k + 1, k + w], 1), np.stack([k + 1, k + w + 1, k + w], 1)])
    return hacer(pos + np.asarray(c, float), nrm, uv, t)


def alturas(m: nw.Malla, x, z) -> np.ndarray:
    """Altura más baja de la malla en cada (x, z); nan donde no hay."""
    a, b, c = (m.pos[m.tris[:, k]] for k in range(3))
    det = (b[:, 0] - a[:, 0]) * (c[:, 2] - a[:, 2]) - (c[:, 0] - a[:, 0]) * (b[:, 2] - a[:, 2])
    ok = np.abs(det) > 1e-12
    a, b, c, det = a[ok], b[ok], c[ok], det[ok]
    out = []
    for px, pz in zip(np.ravel(x), np.ravel(z)):
        u = ((px - a[:, 0]) * (c[:, 2] - a[:, 2]) - (c[:, 0] - a[:, 0]) * (pz - a[:, 2])) / det
        v = ((b[:, 0] - a[:, 0]) * (pz - a[:, 2]) - (px - a[:, 0]) * (b[:, 2] - a[:, 2])) / det
        k = (u >= -1e-4) & (v >= -1e-4) & (u + v <= 1.0001)
        y = a[k, 1] + u[k] * (b[k, 1] - a[k, 1]) + v[k] * (c[k, 1] - a[k, 1])
        out.append(y.min() if len(y) else np.nan)
    return np.array(out)


def pozo(piel: nw.Malla, x, z, techo, z_pared, z_techo, n=12) -> nw.Malla:
    """Hueco por dentro: paredes desde el borde recortado de la piel hasta `techo` y el propio techo."""
    (x0, x1), (z0, z1) = x, z
    f = np.linspace(0, 1, n + 1)
    ms = []
    e = 2e-3
    for px, pz, nn in ((np.full(n + 1, x0 + e), z0 + e + f * (z1 - z0 - 2 * e), (1, 0, 0)), (np.full(n + 1, x1 - e), z0 + e + f * (z1 - z0 - 2 * e), (-1, 0, 0)),
                       (x0 + e + f * (x1 - x0 - 2 * e), np.full(n + 1, z0 + e), (0, 0, 1)), (x0 + e + f * (x1 - x0 - 2 * e), np.full(n + 1, z1 - e), (0, 0, -1))):
        y = alturas(piel, px, pz)
        y = np.interp(f, f[~np.isnan(y)], y[~np.isnan(y)]) if (~np.isnan(y)).any() else np.full(n + 1, techo - 0.3)
        pos = np.concatenate([np.stack([px, y, pz], 1), np.stack([px, np.full(n + 1, techo), pz], 1)])
        uv = en_zona(np.concatenate([np.stack([f, 0 * f + 1], 1), np.stack([f, 0 * f], 1)]), z_pared)
        k = np.arange(n)
        ms.append(hacer(pos, np.tile(nn, (len(pos), 1)), uv,
                        np.concatenate([np.stack([k, k + 1, k + n + 1], 1), np.stack([k + 1, k + n + 2, k + n + 1], 1)])))
    t = np.array([[x0, techo, z0], [x1, techo, z0], [x1, techo, z1], [x0, techo, z1]], float)
    ms.append(hacer(t, np.tile((0, -1, 0), (4, 1)), en_zona(np.array([[0, 0], [0, 1], [1, 1], [1, 0]], float), z_techo),
                    [(0, 1, 2), (0, 2, 3)]))
    return unir(*ms)


def componentes(m: nw.Malla) -> np.ndarray:
    """Pieza conexa (por posición) de cada triángulo."""
    q = np.unique(np.round(m.pos * 2000).astype(np.int64), axis=0, return_inverse=True)[1].reshape(-1)
    t = q[m.tris]
    L = np.arange(q.max() + 1)
    while True:
        mn = L[t].min(1)
        N = L.copy()
        for k in range(3):
            np.minimum.at(N, t[:, k], mn)
        N = N[N]
        if (N == L).all():
            return L[t[:, 0]]
        L = N


def cortar(m: nw.Malla, n, d):
    """Parte la malla por el plano n·p = d: (lado n·p >= d, resto), con los triángulos cruzados recortados."""
    n = np.asarray(n, float)
    s = m.pos @ n - d
    s[np.abs(s) < 1e-7] = 0
    e = s[m.tris]
    dentro, fuera = (e >= 0).all(1), (e <= 0).all(1)
    fuera &= ~dentro
    cruz = np.flatnonzero(~dentro & ~fuera)
    campos = ['pos', 'nrm', 'tan', 'bit', 'uv']
    A = {k: getattr(m, k) for k in campos}
    nuevos = {k: [] for k in campos}
    base = len(m.pos)
    td, tf = [m.tris[dentro]], [m.tris[fuera]]
    cnt = 0
    for i in cruz:
        t = m.tris[i]
        pd, pf = [], []
        for k in range(3):
            a, b = t[k], t[(k + 1) % 3]
            (pd if s[a] >= 0 else pf).append(a)
            if s[a] == 0:
                pf.append(a)
            if s[a] * s[b] < 0:
                f = s[a] / (s[a] - s[b])
                for c in campos:
                    nuevos[c].append(A[c][a] * (1 - f) + A[c][b] * f)
                pd.append(base + cnt)
                pf.append(base + cnt)
                cnt += 1
        for pol, tt in ((pd, td), (pf, tf)):
            for k in range(1, len(pol) - 1):
                tt.append(np.array([[pol[0], pol[k], pol[k + 1]]]))
    if cnt:
        A = {k: np.concatenate([A[k], np.array(nuevos[k])]) for k in campos}
        for k in ('nrm', 'tan', 'bit'):
            A[k] = A[k] / np.maximum(np.linalg.norm(A[k], axis=1, keepdims=True), 1e-9)
    todo = nw.Malla(*(A[k] for k in campos), np.zeros((0, 3), np.int64))
    out = []
    for tt in (td, tf):
        todo.tris = np.concatenate(tt)
        out.append(parte(todo, np.arange(len(todo.tris))))
    return out


def recortar(m: nw.Malla, planos, filtro):
    """Saca de la malla lo que cumple `filtro` (por triángulo) y está dentro de todos los planos (n, d):
    devuelve (trozo, resto)."""
    sel = filtro(m)
    resto = [parte(m, ~sel)]
    t = parte(m, sel)
    for n, d in planos:
        if not len(t.tris):
            break
        t, f = cortar(t, n, d)
        resto.append(f)
    return t, unir(*resto)
