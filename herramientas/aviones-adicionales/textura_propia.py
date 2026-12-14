"""Texturas exteriores propias del Harrier (modelo_propio): todo pintado aquí a partir de la geometría.

Se rasteriza la posición y la normal del modelo en cada píxel del atlas (calcas.mapa_uv) y con eso se pinta:
  - pintura por esquema (Garuda 1, gris táctico, camuflaje de dos tonos), con paneles de tono apenas distinto;
  - líneas de panel y remaches procedurales en estaciones del fuselaje y cuerdas de alas, cola y deriva, que
    van a la difusa, al brillo, a la oclusión y al mapa de normales (ranuras);
  - interior de las tomas, toberas de metal (las traseras quemadas) y hollín detrás de las toberas calientes;
  - calcas propias (estrellas, 028) proyectadas sobre el modelo.
Mismo acabado y calibrado que las pinturas de AC6 (remaster.py: brillo 32/59/87, oclusión media 230).
"""
import numpy as np
from PIL import Image, ImageFilter

import calcas
import modelo_propio as mp
from remaster import BRILLO_AC6, OCLUSION_AC6, grano, igualar, rellenar

TAM = 4096
ESC = TAM / 2048            # los desenfoques se pensaron a 2048
ESQUEMAS = ('garuda', 'usmc', 'noche', 'carneros', 'picas', 'desierto', 'pw', 'blanco')


def _blur(a, r):
    lo, hi = float(a.min()), float(a.max())
    k = 255.0 / max(hi - lo, 1e-6)
    im = Image.fromarray(np.clip((a - lo) * k, 0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(r * ESC))
    return np.array(im, np.float32) / k + lo


def _franja(c, paso, ancho, fase=0.0):
    """1 en las líneas c = fase + n·paso (ancho en metros), 0 lejos."""
    d = np.abs(((c - fase) / paso + 0.5) % 1.0 - 0.5) * paso
    return np.clip(1.0 - d / ancho, 0, 1)


class Texturas:
    def __init__(self, av):
        P, N = calcas.mapa_uv(av.cuerpo, TAM)
        self.mapa = (P, N)
        self.masc = ~np.isnan(P[..., 0])
        P = np.nan_to_num(P)
        self.P, self.N = P, N
        # Qué parte hay en cada píxel (por las zonas del atlas).
        nombres = [''] + list(av.zonas)
        self.parte = np.zeros((TAM, TAM), np.int32)
        for k, n in enumerate(nombres[1:], 1):
            x, y, w, h = av.zonas[n]
            x0, y0 = int(x * TAM), int(y * TAM)
            self.parte[y0:int((y + h) * TAM) + 1, x0:int((x + w) * TAM) + 1] = k

        def empieza(_, *pre):
            return np.isin(self.parte, [k for k, n in enumerate(nombres) if n and n.startswith(pre)])
        nom = None
        self.liso = empieza(nom, 'liso')
        self.fondo_toma = empieza(nom, 'fondo_toma', 'fondo_tobera')
        self.metal_del = empieza(nom, 'tobera_del_L', 'tobera_del_R')
        self.metal_tra = empieza(nom, 'tobera_tra_L', 'tobera_tra_R')
        self.ala_sola = empieza(nom, 'ala_', 'flap', 'aleron')
        self.estab = empieza(nom, 'estabilizador')
        self.toma = empieza(nom, 'toma_')
        ala = self.ala_sola | self.estab
        deriva = empieza(nom, 'deriva', 'timon')
        self.deriva = deriva
        self.pintura = self.masc & ~self.liso & ~self.fondo_toma & ~self.metal_del & ~self.metal_tra

        # Tamaño del píxel en metros (para que las líneas no salgan más finas que un píxel).
        g = np.linalg.norm(np.gradient(P, axis=1), axis=-1) + np.linalg.norm(np.gradient(P, axis=0), axis=-1)
        px = np.clip(np.where(g < 0.2, g, 0.01), 0.002, 0.03)
        w = np.maximum(0.006, 0.7 * px)
        x, y, z = np.abs(P[..., 0]), P[..., 1], P[..., 2]
        # Líneas de panel: estaciones del fuselaje (z), cuerdas y largueros en alas y cola, costillas en la deriva.
        fus = ~ala & ~deriva
        est = np.array([8.55, 7.55, 7.02, 6.25, 4.85, 4.30, 3.75, 2.95, 2.20, 1.45, 0.20, -0.95, -1.85, -2.75, -3.65])
        l_fus = np.clip(1 - np.min(np.abs(z[..., None] - est), -1) / w, 0, 1)
        l_fus = np.maximum(l_fus, _franja(np.arctan2(y - 0.45, x) * 0.85, 0.42, w) * (z < 6.3) * (z > -3.9))
        l_ala = np.maximum(_franja(x, 0.78, w, 0.35), _franja(z, 0.62, w, 0.12))
        l_der = np.maximum(_franja(y, 0.55, w, 0.30), _franja(z, 0.70, w, 0.25))
        lineas = np.where(fus, l_fus, np.where(ala, l_ala, l_der)) * self.pintura
        # Remaches a lo largo de las líneas.
        rem = np.where(fus, _franja(np.arctan2(y - 0.45, x) * 0.85, 0.045, w * 0.8), _franja(x, 0.045, w * 0.8))
        rem = rem * np.clip(np.where(fus, 1 - np.min(np.abs(z[..., None] - est), -1) / (w * 3 + 0.012), 0), 0, 1)
        rem = rem * self.pintura
        self.riel = empieza(nom, 'riel', 'antena', 'veleta')
        self._detalles(x, y, z, N, fus & ~self.riel & ~self.toma, px)
        lineas = np.maximum(lineas * ~self.riel, self.registro_borde)
        rem = np.maximum(rem * ~self.riel, self.registro_rem) * (1 - self.compuerta)
        self.lineas, self.remaches = lineas, rem
        # Tono de cada panel (hash de su celda) para que la chapa no salga de un solo color.
        cel = np.floor(np.where(fus, z / 0.9, z / 0.62)) * 7.3 + np.floor(np.where(fus, np.arctan2(y - 0.45, x) * 2.0,
                                                                                   x / 0.78)) * 13.1
        self.tono = 1.0 + 0.035 * np.sin(cel * 12.9898) * self.pintura

        # Oclusión aproximada: abajo y en las uniones más oscuro, ranuras hundidas.
        ny = N[..., 1]
        ao = 0.80 + 0.20 * (0.5 + 0.5 * ny)
        raiz = np.exp(-((x - 1.05) / 0.25) ** 2) * ala * (z > -1.5)
        ao *= 1 - 0.18 * raiz
        ao *= 1 - 0.30 * lineas - 0.10 * rem
        ao *= 1 - 0.45 * self.rejilla
        ao = np.where(self.fondo_toma, 0.42, ao)
        ao = np.where(self.liso, 0.70, ao)
        ao = _blur(ao, 1.0)
        self.ao = ao
        # Hollín detrás de las toberas calientes (costados y panza).
        h = np.exp(-((z - 0.2) / 1.25) ** 2) * np.exp(-((x - 0.85) / 0.35) ** 2) * (y < 0.45) * fus
        self.hollin = np.clip(h, 0, 1) * self.pintura

    def _detalles(self, x, y, z, N, fus, px):
        """Registros, compuertas auxiliares de las tomas, rejillas, chapa térmica y bandas de formación."""
        w = np.maximum(0.005, 0.7 * px)
        cero = np.zeros_like(x)
        self.registro_borde, self.registro_rem, self.compuerta, self.rejilla = cero, cero.copy(), cero.copy(), cero.copy()

        def placa(donde, a, b, a0, b0, ra, rb, remaches=True):
            """Registro rectangular de esquinas redondas en las coordenadas (a, b)."""
            r = min(ra, rb) * 0.30
            q = np.hypot(np.maximum(np.abs(a - a0) - ra + r, 0), np.maximum(np.abs(b - b0) - rb + r, 0)) - r
            q = np.maximum(q, np.maximum(np.abs(a - a0) - ra, np.abs(b - b0) - rb))
            self.registro_borde = np.maximum(self.registro_borde, np.clip(1 - np.abs(q) / w, 0, 1) * donde)
            if remaches:
                anillo = np.clip(1 - np.abs(q + 0.018) / (w * 0.9), 0, 1)
                paso = np.maximum(_franja(a, 0.035, w * 0.9), _franja(b, 0.035, w * 0.9))
                self.registro_rem = np.maximum(self.registro_rem, anillo * paso * donde)
            return (q < 0) & donde

        lado = np.abs(N[..., 0]) > 0.55
        for z0, y0, rz, ry in ((8.05, -0.02, 0.17, 0.10), (7.45, -0.10, 0.20, 0.12), (6.60, -0.18, 0.26, 0.13), (-0.55, 0.45, 0.28, 0.15),
                               (-1.30, 0.10, 0.22, 0.14), (-2.10, 0.42, 0.26, 0.13), (-2.95, 0.40, 0.20, 0.10), (-3.60, 0.45, 0.16, 0.08)):
            placa(fus & lado, z, y, z0, y0, rz, ry)
        for z0, x0, rz, rx in ((3.35, 0.0, 0.30, 0.22), (2.30, 0.0, 0.42, 0.24), (1.10, 0.0, 0.36, 0.22), (-0.30, 0.0, 0.30, 0.20),
                               (-2.30, 0.17, 0.18, 0.08)):
            placa(fus & (N[..., 1] > 0.5), z, x, z0, x0, rz, rx)
        arriba = self.ala_sola & (np.abs(N[..., 1]) > 0.6)
        for x0, z0, rx, rz in ((1.45, 2.15, 0.22, 0.16), (2.05, 1.75, 0.18, 0.14), (3.05, 1.20, 0.22, 0.11), (3.75, 0.85, 0.16, 0.10),
                               (1.55, 1.70, 0.12, 0.08)):
            placa(arriba, x, z, x0, z0, rx, rz)
        # Compuertas auxiliares: una fila de hojas alrededor de cada toma, justo detrás del labio.
        a = np.arctan2(y - 0.17, x - 0.74)
        for k in range(8):
            g = np.radians(-68 + 22.5 * k)
            d = np.abs((a - g + np.pi) % (2 * np.pi) - np.pi) * 0.46
            dentro = placa(self.toma & (z > 4.6), z, d, 5.12, 0.0, 0.17, 0.078, False)
            self.compuerta = np.maximum(self.compuerta, dentro.astype(np.float32))
        # Rejillas: salida de aire del lomo y de los equipos de la cola.
        for z0, y0, rz, ry in ((3.98, 0.78, 0.16, 0.07), (-2.55, 0.16, 0.13, 0.06)):
            dentro = placa(fus & lado, z, y, z0, y0, rz, ry, False)
            self.rejilla = np.maximum(self.rejilla, dentro * (0.35 + 0.65 * _franja(z, 0.035, 0.012)))
        # Chapa térmica detrás de las toberas calientes, con su borde remachado.
        self.termica = placa(fus & (x > 0.2), z, y, 0.42, 0.02, 0.92, 0.36)
        # Bandas de formación (verdosas) y salidas del mando de reacción.
        self.banda = (fus & lado & (np.abs(z - 7.72) < 0.26) & (np.abs(y - 0.20) < 0.032)) | \
            (fus & lado & (np.abs(z + 1.95) < 0.30) & (np.abs(y - 0.63) < 0.032)) | \
            (self.deriva & (np.abs(N[..., 0]) > 0.6) & (np.abs(y - 2.00) < 0.035) & (np.abs(z + 3.40) < 0.20))
        self.reaccion = (self.ala_sola & (N[..., 1] < -0.4) & (np.abs(x - 4.36) < 0.07) & (np.abs(z - 0.42) < 0.11)) | \
            (fus & (N[..., 1] < -0.3) & (x < 0.06) & (np.abs(z - 8.05) < 0.09)) | (fus & (z < -4.70) & (N[..., 1] < 0.2))

    # ------------------------------------------------------------------ salidas

    def _base(self, esquema):
        P, N = self.P, self.N
        x, y, z, ny = np.abs(P[..., 0]), P[..., 1], P[..., 2], N[..., 1]
        abajo = np.clip((0.15 - ny) / 0.5, 0, 1) * (y < 0.6)
        if esquema == 'garuda':
            col = np.broadcast_to(np.array(calcas.GARUDA, np.float32), P.shape).copy()
            onda = 0.10 * np.sin(2.3 * x + 1.1) + 0.06 * np.sin(5.1 * x) + 0.05 * np.sin(4.0 * z)
            ala = np.clip(np.minimum((x - 1.25 + onda) / 0.10, (4.25 - x + onda) / 0.10), 0, 1)
            ala *= np.clip((2.85 - 0.55 * (x - 1.0) + onda - z) / 0.10, 0, 1) * np.clip((z - 0.35 + 0.1 * x + onda) / 0.10, 0, 1)
            lomo = np.clip(np.minimum((0.28 + onda * 0.6 - x) / 0.06, np.minimum((4.4 - z) / 0.2, (z + 2.2) / 0.2)), 0, 1)
            m = np.maximum(ala * (ny > 0.45) * (y > -0.2), lomo * (ny > 0.35) * (y > 0.6))
            col *= 1 - m[..., None] * (1 - np.array(calcas.OSCURO, np.float32) / np.array(calcas.GARUDA, np.float32))
            col = col * (1 - 0.25 * abajo[..., None]) + np.array((150, 156, 160), np.float32) * 0.25 * abajo[..., None]
        elif esquema == 'pw':
            # Diseño de la pintura de serie del Harrier de Project Wingman: gris oscuro verdoso, panza algo
            # parda, franja amarilla de aviso junto al borde de salida del ala y triángulos blancos en la deriva.
            col = np.broadcast_to(np.array((76, 77, 73), np.float32), P.shape).copy()
            col = col * (1 - 0.5 * abajo[..., None]) + np.array((86, 81, 72), np.float32) * 0.5 * abajo[..., None]
            borde_s = z - mp.ALA_TE(x)
            franja = self.ala_sola & (borde_s > 0.28) & (borde_s < 0.36) & (x > 1.0) & (x < 4.0)
            col[franja] = (150, 128, 40)
            raiz = self.ala_sola & (x > 0.95) & (x < 1.45) & (ny > 0.3)
            col[raiz] = (58, 59, 57)
            tri = self.deriva & (y > 1.55) & (z - mp.DERIVA_TE(y) < (y - 1.55) * 0.9) & (z - mp.DERIVA_TE(y) > 0.05)
            col[tri] = (205, 206, 200)
        elif esquema == 'blanco':
            # Diseño de la pintura «Merc» blanca de Project Wingman: blanco, bordes de ataque y tomas en
            # verde, y rayas negras en abanico sobre el ala derecha.
            col = np.broadcast_to(np.array((214, 216, 214), np.float32), P.shape).copy()
            col = col * (1 - 0.35 * abajo[..., None]) + np.array((178, 180, 180), np.float32) * 0.35 * abajo[..., None]
            verde = np.array((22, 146, 92), np.float32)
            ba = (self.ala_sola & (mp.ALA_LE(x) - z < 0.30)) | (self.estab & (mp.COLA_LE(x) - z < 0.25)) | \
                 (self.deriva & (mp.DERIVA_LE(y) - z < 0.28) & (y > 0.9))
            ba |= self.toma & (z > 4.2) & (y > -0.2)
            col[ba] = verde
            fil = self.ala_sola & (ny > 0.3) & (P[..., 0] < -1.0)
            ang = np.arctan2(-P[..., 0] - 0.9, z - 1.7)
            col[fil & (np.sin(ang * 14) > 0.35) & (z < mp.ALA_LE(x) - 0.30)] = (24, 24, 26)
        elif esquema in ('usmc', 'carneros', 'picas'):
            # Gris táctico de dos tonos: lomo y alas por arriba oscuros, costados y panza claros, con borde difuso.
            col = self._dos_tonos((104, 112, 120), (138, 146, 152), x, y, z, ny)
            if esquema != 'usmc':
                negro = np.array((24, 25, 28), np.float32)
                col[self.deriva & (y > 0.98)] = negro
                if esquema == 'carneros':        # antifaz negro delante de la cabina
                    col[self.pintura & ~self.ala_sola & (z > 7.02) & (z < 8.30) & (y > 0.30 - 0.10 * (8.3 - z)) & (ny > 0.12)] = negro
        elif esquema == 'noche':
            # Dos verdes y gris muy oscuro en manchas envolventes, como los primeros Harrier II de ataque nocturno.
            m = np.sin(1.35 * z + 0.9 * np.sin(1.7 * x + 0.6)) + 0.55 * np.sin(2.6 * x - 0.8 * z + 1.3) + 0.35 * np.sin(1.9 * y + z)
            t = np.clip((m - 0.10) / 0.10, 0, 1)[..., None]
            col = np.array((55, 66, 50), np.float32) * (1 - t) + np.array((66, 70, 70), np.float32) * t
            col = col * (1 - 0.6 * abajo[..., None]) + np.array((78, 84, 82), np.float32) * 0.6 * abajo[..., None]
        elif esquema == 'desierto':
            m = np.sin(1.15 * z + 1.1 * np.sin(1.5 * x) + 0.4) + 0.6 * np.sin(2.2 * x + 0.9 * z) + 0.3 * np.sin(2.4 * y - z)
            t = np.clip((m - 0.35) / 0.12, 0, 1)[..., None]
            col = np.array((172, 148, 112), np.float32) * (1 - t) + np.array((122, 96, 70), np.float32) * t
            col = col * (1 - 0.75 * abajo[..., None]) + np.array((150, 156, 158), np.float32) * 0.75 * abajo[..., None]
        else:
            raise ValueError(f'esquema desconocido: {esquema}')
        col *= self.tono[..., None]
        # Piezas que no son pintura.
        radomo = self.pintura & (z > 8.55) & (y < 0.4)
        col[radomo] *= 0.90
        col[self.riel] = col[self.riel] * 0.45 + np.array((118, 122, 124), np.float32) * 0.55
        col *= 1 - (0.10 * self.compuerta + 0.62 * self.rejilla)[..., None]
        col[self.termica] = np.array((104, 98, 90), np.float32) * self.tono[self.termica][:, None]
        col[self.banda] = (126, 138, 104)
        col[self.reaccion] = (46, 44, 43)
        col[self.fondo_toma] = (34, 36, 39)
        col[self.liso] = (40, 42, 46)
        col[self.metal_del] = (96, 98, 100)
        col[self.metal_tra] = (84, 74, 66)
        col *= 1 - 0.40 * self.hollin[..., None]
        return col

    def _dos_tonos(self, oscuro, claro, x, y, z, ny):
        onda = 0.05 * np.sin(1.8 * z) + 0.03 * np.sin(4.1 * z + 1.0)
        arriba = np.where(self.ala_sola | self.estab, np.clip((ny + 0.05) / 0.15, 0, 1), np.clip((y - 0.40 - onda) / 0.16, 0, 1))
        arriba = np.where(self.deriva & (y > 0.9), 0.35, arriba)[..., None]
        return (np.array(oscuro, np.float32) * arriba + np.array(claro, np.float32) * (1 - arriba)).astype(np.float32)

    # Marcas de cada pintura: color de los rótulos, código de cola, número, rótulo del costado, emblema de la deriva y su color.
    MARCAS = {'usmc': ((62, 68, 76), 'CG', '07', 'MARINES', None, None),
              'noche': ((20, 24, 20), 'WL', '12', 'MARINES', None, None),
              'carneros': ((46, 50, 56), 'WE', '01', 'MARINES', calcas.carnero, (222, 222, 214)),
              'picas': ((46, 50, 56), 'CG', '31', 'MARINES', calcas.pica, (222, 222, 214)),
              'desierto': ((70, 54, 40), 'VL', '21', 'MARINES', None, None)}

    def _marcas(self, col, esquema):
        tinta, codigo, numero, rotulo, emblema, color = self.MARCAS[esquema]
        esc = calcas.barras(tinta)
        en_cola = color or tinta
        for lado, (eu, ev) in ((1, ((0, 0, -1), (0, 1, 0))), (-1, ((0, 0, 1), (0, 1, 0)))):
            def pon(c, p, ancho, prof=0.6, e=(eu, ev)):
                calcas.proyectar(col, self.mapa, c, p, e[0], e[1], ancho, prof)
            pon(calcas.letrero(numero, tinta), (lado * 0.45, 0.13, 7.00), 0.30)
            pon(esc, (lado * 0.62, 0.28, -1.45), 0.62)
            pon(calcas.letrero(rotulo, tinta, 128), (lado * 0.5, 0.62, -0.55), 0.80)
            pon(calcas.letrero('RESCUE', tinta, 128), (lado * 0.5, 0.38, 6.05), 0.24)
            pon(calcas.letrero('DANGER  JET INTAKE', tinta, 128), (lado * 1.2, 0.10, 4.35), 0.62, 0.7)
            pon(esc, (lado * 3.02, 0.25, 1.02), 0.80, 0.6, ((-1, 0, 0), (0, 0, 1)))
            pon(esc, (lado * 3.55, 0.10, 0.85), 0.70, 0.6, ((1, 0, 0), (0, 0, 1)))
            if emblema:
                pon(emblema(color), (0, 1.80, -3.52), 0.44, 0.3)
                pon(calcas.letrero(codigo, color), (0, 1.36, -3.30), 0.42, 0.3)
                for k in range(4):                                            # fila de estrellas bajo la punta
                    pon(calcas.estrella5(color), (0, 2.22, -3.52 - 0.15 * k), 0.10, 0.3)
            else:
                pon(calcas.letrero(codigo, en_cola), (0, 1.66, -3.20), 0.50, 0.3)
            pon(calcas.letrero(f'AV-8B  {numero}', en_cola, 128), (0, 1.12, -3.05), 0.44, 0.3)

    def difusa(self, esquema='garuda') -> np.ndarray:
        col = self._base(esquema)
        if esquema in self.MARCAS:
            self._marcas(col, esquema)
        if esquema == 'garuda':
            I, D = ((0, 0, -1), (0, 1, 0)), ((0, 0, 1), (0, 1, 0))
            s = calcas.estrella()
            peq = calcas.letrero('028', (34, 38, 44))
            claro = (134, 142, 148)
            for lado, (eu, ev) in ((1, I), (-1, D)):
                for t, p_, an_ in (('EMMERIA AIR FORCE', (lado * 0.5, 0.60, -0.55), 1.15), ('RESCUE', (lado * 0.5, 0.38, 6.05), 0.26),
                                   ('DANGER  JET INTAKE', (lado * 1.2, 0.10, 4.35), 0.62), ('NO STEP', (lado * 0.5, 0.44, 4.95), 0.20)):
                    calcas.proyectar(col, self.mapa, calcas.letrero(t, claro, 128), p_, eu, ev, an_, 0.7)
                calcas.proyectar(col, self.mapa, calcas.letrero('GM', claro), (0, 1.62, -3.20), eu, ev, 0.46, 0.3)
                calcas.proyectar(col, self.mapa, calcas.letrero('AV-8B  028', claro, 128), (0, 1.18, -3.10), eu, ev, 0.50, 0.3)
                for x_ in (1.35, 3.6):
                    calcas.proyectar(col, self.mapa, calcas.letrero('NO STEP', claro, 128), (lado * x_, 0.3, 0.45), (-1, 0, 0), (0, 0, 1), 0.26, 0.8)
                calcas.proyectar(col, self.mapa, peq, (lado * 0.45, 0.22, 6.95), eu, ev, 0.36, 0.6)
                calcas.proyectar(col, self.mapa, s, (lado * 0.62, 0.30, -1.55), eu, ev, 0.46, 0.6)
                calcas.proyectar(col, self.mapa, s, (lado * 3.02, 0.25, 1.02), (-1, 0, 0), (0, 0, 1), 0.72, 0.6)
                calcas.proyectar(col, self.mapa, s, (lado * 3.55, 0.10, 0.85), (1, 0, 0), (0, 0, 1), 0.62, 0.6)
        sombra = 0.86 + 0.14 * self.ao
        col = col * sombra[..., None] * (1 - 0.24 * self.lineas[..., None]) * (1 - 0.10 * self.remaches[..., None])
        col = rellenar(col, self.masc)
        return np.concatenate([np.clip(col, 0, 255).astype(np.uint8), np.full((TAM, TAM, 1), 255, np.uint8)], 2)

    def textura_brillo(self) -> np.ndarray:
        liso = 150.0 + grano(TAM, semilla=6) * 7.0
        liso += 60 * (self.metal_del | self.metal_tra) + 45 * self.termica - 70 * self.fondo_toma - 40 * self.lineas - 25 * self.hollin
        b = igualar(liso, self.masc, BRILLO_AC6)
        b = rellenar(b[..., None], self.masc)[..., 0].astype(np.uint8)[..., None]
        return np.concatenate([np.repeat(b, 3, 2), np.full((TAM, TAM, 1), 255, np.uint8)], 2)

    def textura_oclusion(self) -> np.ndarray:
        o = self.ao * 255.0
        o = np.clip(o * (OCLUSION_AC6 / max(o[self.masc].mean(), 1)), 0, 255)
        o = rellenar(o[..., None], self.masc)[..., 0].astype(np.uint8)[..., None]
        return np.concatenate([np.repeat(o, 3, 2), np.full((TAM, TAM, 1), 255, np.uint8)], 2)

    def textura_normales(self) -> np.ndarray:
        """DXT5 de AC6: X en alfa, Y en verde. Ranuras de panel y cabezas de remache como relieve."""
        h = -1.0 * self.lineas + 0.5 * self.remaches - 0.9 * self.rejilla - 0.5 * self.compuerta
        h = _blur(h, 0.8)
        nx = -np.gradient(h, axis=1) * 2.2 * ESC
        ny = -np.gradient(h, axis=0) * 2.2 * ESC
        n = np.stack([nx, ny, np.ones_like(nx)], -1)
        n /= np.linalg.norm(n, axis=-1, keepdims=True)
        nm = np.zeros((TAM, TAM, 4), np.uint8)
        nm[..., 1] = np.clip(n[..., 1] * 127.5 + 127.5, 0, 255)
        nm[..., 3] = np.clip(n[..., 0] * 127.5 + 127.5, 0, 255)
        return nm


if __name__ == '__main__':
    import sys
    import modelo_propio
    t = Texturas(modelo_propio.avion())
    out = sys.argv[1] if len(sys.argv) > 1 else '.'
    for e in ESQUEMAS:
        Image.fromarray(t.difusa(e)).save(f'{out}/difusa_{e}.png')
    Image.fromarray(t.textura_brillo()).save(f'{out}/brillo.png')
    Image.fromarray(t.textura_oclusion()).save(f'{out}/oclusion.png')
