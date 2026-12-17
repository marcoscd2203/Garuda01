---
name: pruebas-saltar-intro
description: En las pruebas del juego, saltar la intro (ac6_skip_intro=true) para ir directo a «Pulsa Start»
metadata:
  type: feedback
---
Las pruebas arrancan con `ac6_skip_intro = true` (puesto por defecto en `herramientas/probar.ps1` el 14/12/2026); solo los guiones que miden la intro/cinemáticas pasan `--ac6_skip_intro=false`.

**Why:** el usuario no quiere esperar la intro en cada prueba; pidió ir directo a la pantalla «Pulsa Start».
**How to apply:** no quitarlo de probar.ps1; si un guion de mando depende de los tiempos de la intro, ajustar sus tiempos en vez de volver a ponerla. Relacionado: [[pruebas-minimas]].
Ojo (15/12/2026): `probar.ps1 -Mision` seguía con los tiempos de la intro y caía siempre en la misma pista sin vuelo
(el recorrido de la mañana del 15/12 no valió); corregido con los tiempos de `vuelo-avion.ps1`. Tras cambiar tiempos
de menú, comprobar en las capturas que la sesión informativa nombra la misión pedida.
