"""Mide la pérdida de velocidad en los tirones de alta G de vuelo-avion.ps1.

Lee las líneas [AC6-FLY] (ac6_flight_probe) de un ac6recomp.log. El guion de vuelo-avion.ps1 da un tirón
LB+RB con el stick atrás de 5 s cada 25 s desde el segundo 110 (contado desde la línea «guion de mando»), tras
8 s de acelerador a fondo, y después 4 s de piloto automático (LB+RB sin stick). Por tirón: velocidad al empezar,
mínima hasta 1 s después, pérdida en %, segundos en el límite de ángulo de ataque ([340] = 1), si entró en pérdida
(más de 0,5 s en el límite) y cómo queda tras el piloto automático (velocidad y carga de G). También compara el módulo del vector [24..32] (m24) con [32] (v).

    python herramientas/medir-tirones.py registros/prueba-XXXX/ac6recomp.log [...]
"""
from __future__ import annotations

import re
import sys
from datetime import datetime

TS = re.compile(r"^\[(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d\.\d+)\]")
FLY = re.compile(r"\[AC6-FLY\] v=(-?[\d.]+)(?: m24=(-?[\d.]+))? g348=(-?[\d.]+).*?a340=(-?[\d.]+)")
INICIO, CADA, DURA, PILOTO = 110.0, 25.0, 5.0, 4.5


def tiempo(linea: str) -> float | None:
    m = TS.match(linea)
    return datetime.strptime(m.group(1), "%Y-%m-%d %H:%M:%S.%f").timestamp() if m else None


def medir(ruta: str) -> None:
    cero, muestras, avion = None, [], "?"
    with open(ruta, encoding="utf-8", errors="replace") as f:
        for linea in f:
            if cero is None and "guion de mando" in linea:
                cero = tiempo(linea)
            elif "AC6 estabilidad: mod activo para el" in linea:
                avion = linea.rsplit(" ", 1)[1].strip() + " (mod)"
            elif "[AC6-FLY] v=" in linea and cero is not None:
                m = FLY.search(linea)
                if m:
                    v, m24, g, a = (float(x) if x else None for x in m.groups())
                    muestras.append((tiempo(linea) - cero, v, m24, g, a))
    print(f"{ruta}: {avion}, {len(muestras)} muestras")
    if not muestras:
        return
    difs = [abs(m24 - v) / max(v, 1.0) for _, v, m24, _, _ in muestras if m24 is not None]
    if difs:
        print(f"  m24 frente a v: diferencia media {100 * sum(difs) / len(difs):.1f} %, máxima {100 * max(difs):.1f} %")
    perdidas = []
    en_perdida = 0
    k = 0
    while True:
        t0 = INICIO + CADA * k
        if t0 > muestras[-1][0]:
            break
        antes = [s for s in muestras if t0 - 1.0 <= s[0] <= t0]
        durante = [s for s in muestras if t0 <= s[0] <= t0 + DURA + 1.0]
        k += 1
        if not antes or len(durante) < 5:
            continue
        v0 = antes[-1][1]
        vmin = min(s[1] for s in durante)
        limite = 0.0
        for a, b in zip(durante, durante[1:]):
            if a[4] >= 0.999:
                limite += b[0] - a[0]
        perdida = 100.0 * (1.0 - vmin / v0) if v0 > 0 else 0.0
        perdidas.append(perdida)
        tras = [s for s in muestras if t0 + DURA + PILOTO - 0.5 <= s[0] <= t0 + DURA + PILOTO + 0.5]
        piloto = ""
        if tras:
            vt, gt = tras[-1][1], abs(tras[-1][3])
            piloto = f"; tras el piloto automático {vt:.0f}, G {gt:.2f} ({'nivelado' if gt < 0.1 else 'aún girando'})"
        estado = "EN PÉRDIDA" if limite > 0.5 else "sin pérdida"
        print(f"  tirón {k}: {v0:.0f} -> {vmin:.0f} ({perdida:.0f} %), {limite:.1f} s en el límite, {estado}{piloto}")
        if limite > 0.5:
            en_perdida += 1
    if perdidas:
        print(f"  media: {sum(perdidas) / len(perdidas):.0f} %, en pérdida {en_perdida} de {len(perdidas)}")


if __name__ == "__main__":
    for r in sys.argv[1:]:
        medir(r)
