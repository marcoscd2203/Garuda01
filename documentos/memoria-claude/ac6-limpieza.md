---
name: ac6-limpieza
description: AC6 — «limpia la carpeta del proyecto» = herramientas/limpiar.ps1 (acordado el 03/12/2026); lo grande que no es basura solo con permiso
metadata:
  node_type: memory
  type: feedback
  originSessionId: 7d05e37e-078c-4b43-b404-1c53f23bf4bb
  modified: 2026-12-11T15:07:33.488Z
---

Cuando el usuario pide limpiar la carpeta del proyecto (`E:\AC6\AC6Recomp-vulkan`), se usa `herramientas\limpiar.ps1`: primero sin parámetros (solo muestra) y luego `-Borrar`. Es la limpieza acordada con él el 03/12/2026; borra definitivamente versiones viejas de `respaldos` (quedan 2), registros de pruebas anteriores a ayer, `pruebas\bin`, pruebas antiguas, notas sueltas y `__pycache__`. Conserva el código, `extraido`, los kits, el historial y lo citado en PENDIENTES o RESUMEN.

**Why:** el 11/12/2026 pidió «Limpia la carpeta del proyecto» y se hizo así (1,6 GB fuera); el script ya recoge sus criterios.

**How to apply:** no borrar a mano otras carpetas grandes que no son basura evidente (p. ej. `pruebas\cache-respaldo-2330`, `pruebas\capturas`, `pruebas\config-vk`, `pruebas\videos`, `respaldos\juego-antes-menu-integrado-*`): listarlas y borrarlas solo si lo pide. Después, como siempre, [[pendientes-al-terminar]]. Relacionado: [[ac6-sin-basura-y-sin-cheats]].
