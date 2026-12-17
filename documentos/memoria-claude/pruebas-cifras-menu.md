---
name: pruebas-cifras-menu
description: AC6 — medir el rendimiento SIEMPRE con las cifras de la página Rendimiento del menú F4 (probar.ps1 -Rendimiento -> menu-rendimiento.csv), también en misiones y sesiones largas
metadata:
  type: feedback
---

El usuario pidió (17/12/2026): «tomar los datos del menú de rendimiento que le agregamos al port y medir ahí cómo se
comporta el juego en las misiones y a largo plazo» (microtirones que bajan los FPS y suben los ms y la latencia).

**Why:** son las cifras que ve el jugador (FPS, media, 1 % más lento y peor de cada imagen mostrada, GPU por cuadro,
cargas, RAM y VRAM), no las del limitador del juego.

**How to apply:** `probar.ps1 -Rendimiento` pone `ac6_perf_sysmon`: cada 5 s «AC6 menú rendimiento:» en el registro,
`menu-rendimiento.csv` en la carpeta de la prueba y un resumen al final. Solo hay imágenes con `-FueraDePantalla`
(minimizada no presenta nada); para sesiones largas, `-Crucero 3000 -Segundos 600`. Ver [[pruebas-minimas]] y
[[pruebas-guion-pantallas]].
