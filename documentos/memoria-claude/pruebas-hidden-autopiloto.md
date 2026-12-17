---
name: pruebas-hidden-autopiloto
description: Pruebas de vuelo en segundo plano con --hidden; en vuelo, tirones del stick (LB+RB del juego no nivela con el mando de prueba)
metadata:
  node_type: memory
  type: feedback
  originSessionId: 35bf45f0-4045-42a9-bb3b-d8b3ae5e9756
  modified: 2026-12-09T23:24:42.258Z
---

Las pruebas se lanzan en segundo plano con `--hidden` (lo pone `probar.ps1` salvo con `-Visible`/`-FueraDePantalla`/`-Minimizada`). El usuario pidió el 01/12/2026 volar con el piloto automático del juego (LB+RB), pero ese mismo día se comprobó que LB+RB no nivela con el mando de prueba: el avión se estrella a los 35 s igual que sin tocar nada. Desde entonces `probar.ps1 -Mision` usa por defecto `-Autopiloto '!0s-3600s/12s:LY=-40*1s'` (tirón del stick; -20 cae en la zona muerta), que vuela ~166 s hasta que lo derriban.

**Why:** el usuario quiere vuelos largos sin intervención; LB+RB solo parecía funcionar porque todas las pruebas acababan a los 35 s.

**How to apply:** en guiones propios de vuelo, usar los tirones del stick, no LB+RB. Las capturas (`ac6_screenshot_dir`) salen vacías con `--hidden`: para ver imágenes del vuelo hace falta `-FueraDePantalla`, que solo se usa si el usuario lo pide (regla del 09/12/2026: pruebas siempre sin mostrar ventana ni sonido). Ver [[pruebas-minimas]] y [[pruebas-mando-propio]].

Aclaración del usuario (13/12/2026): en el juego, LB+RB mantenidos + stick hacia atrás es el **giro de alta G** (no un autopiloto). Para medir pérdida en giros cerrados, el guion usa `LB+RB+LY=-100*5s` (ver `herramientas/vuelo-avion.ps1`).

Pasos con `!` (14/12): el tiempo es el TOTAL de la prueba, no el de vuelo; solo se ejecutan si en ese momento se está en vuelo. En `vuelo-avion.ps1` el despegue llega hacia los 90 s y el giro de alta G de los 110 s estrella al Harrier hacia los 128 s: disparos y SELECT entre 93 y 109 s.
