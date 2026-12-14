"""Sonido propio del motor del Harrier, sintetizado aquí (sin grabaciones ni recursos de otros juegos).

Un turbofán Pegasus suena a dos cosas: el chorro de las cuatro toberas (ruido ancho, grave y algo a ráfagas) y el
aullido del ventilador de 23 álabes, muy agudo y con bandas a los lados. Todo se construye en frecuencia sobre la
duración exacta del bucle, así que el final enlaza con el principio sin costura."""
import numpy as np

from sonido import FRECUENCIA

ALABES = 23
EJE = 82.0            # vueltas/s del eje de baja con gas de crucero; el juego sube y baja el tono con el régimen


def _ruido(n, curva, rng):
    """Ruido periódico de n muestras con la curva de nivel dada [(Hz, dB)], interpolada en octavas."""
    f = np.fft.rfftfreq(n, 1 / FRECUENCIA)
    hz, db = np.array(curva, float).T
    g = 10 ** (np.interp(np.log2(np.maximum(f, 1)), np.log2(hz), db) / 20)
    y = np.fft.irfft(g * np.exp(2j * np.pi * rng.random(len(f))) * np.sqrt(-np.log(1 - rng.random(len(f)))), n)
    return y / y.std()


def _tono(n, hz, ancho, rng):
    """Silbido periódico: una raya de `ancho` Hz (un compresor real nunca es un seno limpio)."""
    f = np.fft.rfftfreq(n, 1 / FRECUENCIA)
    g = np.exp(-0.5 * ((f - hz) / ancho) ** 2)
    y = np.fft.irfft(g * np.exp(2j * np.pi * rng.random(len(f))), n)
    return y / y.std()


def _rafagas(n, hz, fondo, rng):
    """Envolvente lenta y periódica alrededor de 1."""
    f = np.fft.rfftfreq(n, 1 / FRECUENCIA)
    g = np.where((f > 0) & (f < hz), 1.0, 0.0)
    y = np.fft.irfft(g * np.exp(2j * np.pi * rng.random(len(f))), n)
    return np.clip(1 + fondo * y / y.std(), 0.2, 2)


CHORRO = [(1, -60), (25, -24), (60, -5), (120, 0), (250, -2), (500, -7), (1000, -13), (2500, -20), (6000, -29), (11000, -42)]
SISEO = [(1, -80), (600, -30), (1800, -6), (4000, 0), (7000, -6), (11000, -18)]


def _pcm(y, rms):
    y = np.tanh(y / y.std() * 0.42) / 0.42                # satura suave los picos, como una grabación de cerca
    y *= rms / np.sqrt((y ** 2).mean())
    return np.clip(np.round(y), -32768, 32767).astype('>i2').tobytes()


def motor(segundos=6.0, rms=5000) -> bytes:
    rng, n = np.random.default_rng(8), int(segundos * FRECUENCIA)
    y = 1.00 * _ruido(n, CHORRO, rng) * _rafagas(n, 5, 0.10, rng) + 0.20 * _ruido(n, SISEO, rng)
    paso = ALABES * EJE                                   # paso de álabes: ~1 890 Hz
    for hz, ancho, nivel in ((paso, 2.5, 0.46), (paso - EJE, 4, 0.10), (paso + EJE, 4, 0.12), (2 * paso, 6, 0.16),
                             (paso * 1.437, 4, 0.22), (paso * 2.874, 9, 0.06), (EJE * 5, 2, 0.09), (EJE * 8, 2, 0.06)):
        y += nivel * _tono(n, hz, ancho, rng) * _rafagas(n, 3, 0.18, rng)
    return _pcm(y, rms)


def empuje(segundos=6.0, rms=6800) -> bytes:
    """Gas a fondo (hueco del postquemador, que el Pegasus no tiene): más chorro, con crepitar, y el aullido detrás."""
    rng, n = np.random.default_rng(9), int(segundos * FRECUENCIA)
    chorro = _ruido(n, CHORRO, rng)
    y = chorro * _rafagas(n, 9, 0.16, rng) + 0.25 * np.maximum(chorro, 0) ** 2 + 0.28 * _ruido(n, SISEO, rng) * _rafagas(n, 14, 0.2, rng)
    y -= y.mean()
    paso = ALABES * EJE * 1.06
    for hz, ancho, nivel in ((paso, 4, 0.22), (2 * paso, 8, 0.08), (paso * 1.437, 6, 0.10)):
        y += nivel * _tono(n, hz, ancho, rng)
    return _pcm(y, rms)
