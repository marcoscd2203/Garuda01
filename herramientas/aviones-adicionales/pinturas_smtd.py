"""Pinturas propias del F-15 S/MTD (fase 2 del plan): se repinta la difusa del F-15E de AC6 por zonas del avión.

1. `mapa_texeles` rasteriza el exterior del F-15E en el espacio de la textura: para cada texel, el punto del avión
   (x izquierda, y arriba, z morro, metros) y su normal, y si es piel pintada (no cabina, tren ni ruedas).
2. Cada esquema da el color de cada punto de piel según su posición y su normal.
3. El color nuevo se multiplica por el sombreado de la pintura gris del F-15E (su luminancia frente a la mediana de la
   piel, acotada): así se conservan líneas de paneles, suciedad y desgaste, y las letras y escarapelas del F-15E
   quedan muy tenues.

Esquemas (los tres huecos de pintura del F-15E en el paquete de pruebas; la nocturna, para cuando haya filas propias):
  - «GARUDA»: la pintura de serie del F-15E tal cual (gris con «GM 028», la de Garuda 1);
  - «S/MTD»: gris de superioridad aérea en dos tonos (el F-15B 71-0290 de las pruebas de 1988-1991 era un F-15 de la
    USAF, en gris);
  - «ACTIVE»: blanco con rojo y azul, como el NF-15B de la NASA (programa ACTIVE, 1993-1999);
  - «NOCHE»: gris muy oscuro azulado con el lomo un poco más claro.
"""
import numpy as np

# Objetos del exterior que no son piel pintada.
NO_PIEL = ('canp', 'ldg', 'tire', 'lsus', 'rsus', 'fsus', 'cover', 'nigt', 'lubf', 'lubr', 'panl')


def mapa_texeles(objetos, n: int = 1024):
    """(pos [n,n,3], nrm [n,n,3], piel [n,n] bool, cubierto [n,n] bool) de la difusa del F-15E."""
    pos = np.zeros((n, n, 3), np.float32)
    nrm = np.zeros((n, n, 3), np.float32)
    piel = np.zeros((n, n), bool)
    cub = np.zeros((n, n), bool)
    for nombre, m in objetos:
        es_piel = not nombre.startswith(NO_PIEL)
        uv = np.asarray(m.uv, float) * n - 0.5
        p = np.asarray(m.pos, float)
        q = np.asarray(m.nrm, float)[:, :3]
        for t in np.asarray(m.tris, int):
            a, b, c = uv[t]
            x0, y0 = np.floor(np.minimum(np.minimum(a, b), c)).astype(int)
            x1, y1 = np.ceil(np.maximum(np.maximum(a, b), c)).astype(int)
            x0, y0, x1, y1 = max(x0, 0), max(y0, 0), min(x1, n - 1), min(y1, n - 1)
            if x1 < x0 or y1 < y0:
                continue
            det = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
            if abs(det) < 1e-9:
                continue
            yy, xx = np.mgrid[y0:y1 + 1, x0:x1 + 1]
            l1 = ((b[1] - c[1]) * (xx - c[0]) + (c[0] - b[0]) * (yy - c[1])) / det
            l2 = ((c[1] - a[1]) * (xx - c[0]) + (a[0] - c[0]) * (yy - c[1])) / det
            l3 = 1 - l1 - l2
            dentro = (l1 >= -0.02) & (l2 >= -0.02) & (l3 >= -0.02)
            if not dentro.any():
                continue
            w = np.stack([l1, l2, l3], -1)[dentro]
            ys, xs = yy[dentro], xx[dentro]
            pos[ys, xs] = w @ p[t]
            nn = w @ q[t]
            nrm[ys, xs] = nn / np.maximum(np.linalg.norm(nn, axis=1, keepdims=True), 1e-9)
            piel[ys, xs] = es_piel
            cub[ys, xs] = True
    return pos, nrm, piel, cub


def _ruido(x, z, escala, semilla):
    """Manchas suaves y deterministas en el plano xz (camuflaje)."""
    rng = np.random.default_rng(semilla)
    v = np.zeros_like(x)
    for k in range(4):
        f = escala * (2 ** k)
        fx, fz, ph = rng.uniform(0.6, 1.4), rng.uniform(0.6, 1.4), rng.uniform(0, 6.28, 2)
        v += (np.sin(x * f * fx + ph[0]) * np.cos(z * f * fz + ph[1])) / (2 ** k)
    return v


def _rgb(h):
    return np.array([int(h[i:i + 2], 16) for i in (1, 3, 5)], float)


def esquema_smtd(pos, nrm):
    """Gris de superioridad aérea en dos tonos: claro de base, manchas más oscuras por arriba."""
    claro, oscuro = _rgb('#838c94'), _rgb('#616a73')   # más oscuros: en el juego #9ea7ae salía casi blanco
    x, y, z = pos[..., 0], pos[..., 1], pos[..., 2]
    arriba = nrm[..., 1] > -0.15
    mancha = (_ruido(x, z, 0.55, 7) > 0.25) & arriba
    return np.where(mancha[..., None], oscuro, claro)


def esquema_active(pos, nrm):
    """NASA ACTIVE: blanco; derivas con la mitad de arriba roja y una banda azul debajo; puntas de ala y de
    estabilizadores rojas; una franja azul por el lomo; panza gris clara."""
    blanco, rojo, azul, gris = _rgb('#d8dbde'), _rgb('#b3202a'), _rgb('#1d3f8f'), _rgb('#c9cdd1')
    x, y, z = pos[..., 0], pos[..., 1], pos[..., 2]
    ax = np.abs(x)
    c = np.broadcast_to(blanco, pos.shape).copy()
    c[nrm[..., 1] < -0.5] = gris
    deriva = (y > 1.25) & (ax > 1.2) & (ax < 2.6) & (z < -0.5)
    c[deriva & (y > 2.3)] = rojo
    c[deriva & (y > 1.85) & (y <= 2.3)] = azul
    punta_ala = (ax > 5.4) & (y < 1.0)
    c[punta_ala] = rojo
    estab = (z < -3.2) & (ax > 3.4) & (y < 1.0)    # desde 3,4: la panza de las toberas usa |x| + 2 en este mapa
    c[estab] = rojo
    lomo = (ax < 0.1) & (nrm[..., 1] > 0.5) & (z > 0.8) & (z < 4.0)   # línea fina; no llega a las toberas (sus UV caen ahí)
    c[lomo] = azul
    return c


def esquema_noche(pos, nrm):
    """Gris muy oscuro azulado, con el lomo algo más claro."""
    base, lomo = _rgb('#2f353d'), _rgb('#3d444d')
    arriba = nrm[..., 1] > 0.6
    return np.where(arriba[..., None], lomo, base)


def _cuerda_envergadura(pos, zona, eje_env, eje_cuerda=2, bins=40):
    """En una superficie (ala, estabilizador, deriva): para cada texel de `zona`, la fracción de envergadura s (0 raíz,
    1 punta) y la de cuerda c (0 borde de salida, 1 borde de ataque), con los bordes medidos por franjas."""
    env = np.abs(pos[..., eje_env]) if eje_env == 0 else pos[..., eje_env]
    cu = pos[..., eje_cuerda]
    s = np.zeros(env.shape)
    c = np.zeros(env.shape)
    if not zona.any():
        return s, c
    e0, e1 = env[zona].min(), env[zona].max()
    s[zona] = (env[zona] - e0) / max(e1 - e0, 1e-6)
    k = np.minimum((s * bins).astype(int), bins - 1)
    for b in range(bins):
        m = zona & (k == b)
        if m.sum() < 4:
            continue
        lo, hi = np.percentile(cu[m], [1, 99])
        c[m] = np.clip((cu[m] - lo) / max(hi - lo, 1e-6), 0, 1)
    return s, c


def _bandas_nasa(c, s, zona, out, rojo, azul):
    """Las franjas de la NASA: rojo en el borde de salida hacia la punta, una línea blanca y una banda azul delante,
    en diagonal desde la raíz hasta la punta (fotos del NF-15B 837)."""
    b = 0.12 + 0.80 * s
    out[zona & (c < b)] = rojo
    out[zona & (c >= b + 0.06) & (c < b + 0.26)] = azul


def esquema_nasa(pos, nrm):
    """NF-15B 837 de la NASA (fotos del usuario, 16/12): blanco; alas, estabilizadores, canards (comparten los texeles
    de los estabilizadores) y derivas con las franjas diagonales roja y azul; el lomo rojo de la cabina hacia atrás
    con un filete azul; el radomo negro."""
    blanco, rojo, azul, gris = _rgb('#e3e5e7'), _rgb('#c0242c'), _rgb('#1c3478'), _rgb('#cfd3d6')
    negro = _rgb('#202326')
    x, y, z = pos[..., 0], pos[..., 1], pos[..., 2]
    ax = np.abs(x)
    c = np.broadcast_to(blanco, pos.shape).copy()
    c[nrm[..., 1] < -0.6] = gris
    ala = (ax > 2.15) & (y < 0.9) & (z > -1.6)       # el borde de salida del ala llega a -1,2
    estab = (ax > 1.9) & (y < 0.9) & (z <= -1.6)
    deriva = (y > 1.25) & (ax > 1.2) & (ax < 2.6) & (z < -0.5)
    for zona, eje in ((ala, 0), (estab, 0), (deriva, 1)):
        sv, cv = _cuerda_envergadura(pos, zona, eje)
        _bandas_nasa(cv, sv, zona, c, rojo, azul)
    lomo = (ax < 0.85) & (y > 0.75) & (nrm[..., 1] > 0.3) & (z > 0.5) & (z < 6.5)    # la cabina empieza en 6,86
    c[lomo] = rojo
    c[(ax >= 0.85) & (ax < 0.97) & (y > 0.7) & (nrm[..., 1] > 0.2) & (z > 0.5) & (z < 6.5)] = azul
    c[z > 12.6] = negro
    return c


def esquema_europa(pos, nrm):
    """«Europe I» (foto del usuario del F-15B S/MTD de 1988): dos verdes oscuros y gris oscuro en manchas grandes por
    todo el avión, arriba y abajo."""
    verde, verde2, gris = _rgb('#3a4636'), _rgb('#55604b'), _rgb('#4b5055')
    x, y, z = pos[..., 0], pos[..., 1], pos[..., 2]
    n1 = _ruido(x + 0.3 * y, z, 0.42, 11)
    n2 = _ruido(z, x - 0.3 * y, 0.38, 23)
    c = np.broadcast_to(verde, pos.shape).copy()
    c[n1 > 0.35] = verde2
    c[(n2 > 0.45) & (n1 <= 0.35)] = gris
    return c


def esquema_desierto(pos, nrm):
    """Desierto (la maqueta de la foto del usuario): gris muy claro con manchas grandes azul grisáceo y beige; el radomo
    gris."""
    base, azul, beige, nariz = _rgb('#c6cacd'), _rgb('#8c98a8'), _rgb('#c2b393'), _rgb('#a3a8ad')
    x, y, z = pos[..., 0], pos[..., 1], pos[..., 2]
    n1 = _ruido(x, z + 0.2 * y, 0.36, 5)
    n2 = _ruido(z + 1.7, x + 0.4 * y, 0.33, 31)
    c = np.broadcast_to(base, pos.shape).copy()
    c[n1 > 0.42] = azul
    c[(n2 > 0.5) & (n1 <= 0.42)] = beige
    c[z > 12.6] = nariz
    return c


def esquema_garuda(pos, nrm):
    """Garuda: la pintura de serie del F-15E (entrada 379, gris con «GM 028», la de Garuda 1), sin repintar
    (pedido del usuario, 15/12: «tomá el diseño del F-15E»). `repintar` la devuelve tal cual."""
    return None


esquema_garuda.original = True

# Los tres huecos de pintura del F-15E: Garuda primero (es la pintura de la campaña). La nocturna espera filas
# propias (fase 4).
ESQUEMAS = (esquema_garuda, esquema_smtd, esquema_active)
NOMBRES = ('GARUDA', 'S/MTD', 'NASA ACTIVE')
ESQUEMAS_EXTRA = (esquema_noche, esquema_nasa, esquema_europa, esquema_desierto)
NOMBRES_EXTRA = ('NIGHT', 'NASA 837', 'EUROPE I', 'DESERT')


def repintar(dif_gris: np.ndarray, mapa, esquema) -> np.ndarray:
    """Difusa nueva (RGBA uint8) con el esquema en la piel y el sombreado de la pintura gris del F-15E."""
    if getattr(esquema, 'original', False):
        return dif_gris.copy()
    pos, nrm, piel, _ = mapa
    rgb = dif_gris[..., :3].astype(float)
    lum = rgb @ np.array([0.299, 0.587, 0.114])
    sat = rgb.max(-1) - rgb.min(-1)
    med = np.median(lum[piel])
    # piel con pintura (no letras de colores ni piezas oscuras que caen dentro de la piel)
    pintable = piel & (sat < 40) & (lum > med * 0.45) & (lum < med * 1.8)
    sombra = np.clip(lum / med, 0.8, 1.12)    # 0,8: las letras del F-15E quedan muy tenues
    color = esquema(pos, nrm) * sombra[..., None]
    out = dif_gris.copy()
    out[..., :3][pintable] = np.clip(color[pintable], 0, 255).astype(np.uint8)
    # Bordes de las islas de UV: los texeles sin triángulo toman el color de la piel vecina (si no, el filtrado mezcla
    # el gris viejo en las uniones).
    hecho = pintable.copy()
    libre = ~mapa[3]
    for _ in range(4):
        suma = np.zeros(out.shape[:2] + (3,))
        cuenta = np.zeros(out.shape[:2])
        for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)):
            h = np.roll(np.roll(hecho, dy, 0), dx, 1)
            c = np.roll(np.roll(out[..., :3], dy, 0), dx, 1).astype(float)
            suma += c * h[..., None]
            cuenta += h
        nuevo = libre & ~hecho & (cuenta > 0)
        out[..., :3][nuevo] = (suma[nuevo] / cuenta[nuevo][:, None]).astype(np.uint8)
        hecho |= nuevo
    return out
