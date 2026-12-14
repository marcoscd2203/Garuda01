---
name: ac6-datos-aviones
description: Los parámetros de vuelo de cada avión se leen de DATA00.PAC (entradas 347-405); preferir los archivos del juego a pruebas largas
metadata:
  type: project
---

Los parámetros de vuelo por avión están en DATA00.PAC, entradas 347-405 de DATA.TBL (4 por avión, en el orden del hangar de FREE MISSION: F-16C=347 … F-2A=367 … F-15E=379 … CFA-44=403). Se descomprimen con `pac_decompress` de `herramientas/traduccion/ac6_formatos.py`; el bloque equivale al modelo de vuelo en memoria desde el campo 900 (buscar la secuencia de floats 12000,13000,250 = campos 984-992).

**Why:** el 13/12/2026 el usuario pidió analizar desde los archivos del juego / estadísticas del avión «sin tanta prueba, así avanzamos más rápido».

**How to apply:** para cambios de aviones o del modelo de vuelo, sacar los datos del disco primero y usar el vuelo de prueba (`vuelo-avion.ps1`, misión libre 01) solo para confirmar. Ver [[pruebas-hidden-autopiloto]].

Mod de estabilidad (`ac6_flight_stability`, F-2A y CFA-44), terminado e instalado el 13/12/2026.
- En el modelo de vuelo (`rex_sub_823046A0`), el estado de velocidad es el vector [1312..1320] en ejes del avión
  ([1320] = −adelante). El paso lo gira y escribe [24..32]; [32] es la `v` de la sonda. Tocar [24..32] no sirve,
  y [192..200] vale 0 en vuelo.
- Factores k (fracción de la pérdida por paso con G): reforzados el 13/12/2026 a F-2A 0,10 y CFA-44 0,04 (−33/34 %,
  sin pérdida); antes 0,20/0,10 (−51 %, como el F-15E). Se prueban sin compilar con `--ac6_flight_stability_k`. La respuesta no es lineal: hay que medirlo volando con `herramientas/medir-tirones.py`.

**Why:** se probaron [1320] y [24..32] y ninguno cambió nada; el k = 0 sobre [1312..1320] confirmó la palanca.
**How to apply:** para cambiar el vuelo de un avión, actuar sobre [1312..1320] y medir con medir-tirones.py.
