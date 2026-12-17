---
name: pruebas-crucero
description: vuelo-avion.ps1 usa por defecto el piloto de crucero (ac6_autotest_crucero) que no se estrella; -Maniobras es el ciclo viejo
metadata:
  node_type: memory
  type: project
  originSessionId: 72d19f9c-4b6f-4980-967c-8b15024f6be9
  modified: 2026-12-15T23:30:05.948Z
---

Desde el 15/12/2026 `herramientas/vuelo-avion.ps1` vuela con el piloto de crucero de lazo cerrado (`-Crucero 3000`,
cvar `ac6_autotest_crucero`): mantiene altura, vira a 60° y vuelve si se aleja 6 km. `-Pintura N` elige pintura en el
hangar (vale con `-Pasos 0`). `-Maniobras` vuelve a los tirones y giros de alta G (allí RT es timón, no acelerador).

**Why:** el usuario pidió que el guion de pruebas no se estrelle; con tirones el S/MTD chocaba y con viraje abierto la
misión 1 se perdía por salir del área.

**How to apply:** para pruebas visuales en vuelo usar el crucero; el vuelo empieza ~77-91 s, dar `-Segundos` ≥ 200.
Ver [[ac6-mandos-acelerador]] y [[pruebas-hidden-autopiloto]].
