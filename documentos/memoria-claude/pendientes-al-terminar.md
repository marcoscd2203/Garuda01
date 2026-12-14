---
name: pendientes-al-terminar
description: "AC6 — al terminar CADA trabajo (también commits, limpiezas o arreglos pequeños) actualizar PENDIENTES y RESUMEN, commitearlos y respaldar"
metadata:
  node_type: memory
  type: feedback
  originSessionId: c7d576e6-80e4-418d-9426-bb2e286ffaf3
  modified: 2026-12-09T22:21:19.744Z
---

Siempre que termine un trabajo, por pequeño que sea (un commit, una limpieza, un arreglo de una línea), sin esperar a que lo pida:
1. Actualizar `AC6Recomp-vulkan/PENDIENTES.md` (estado, qué falta, decisiones; borrar lo ya resuelto) y la entrada con fecha arriba de `AC6Recomp-vulkan/RESUMEN.md` (resumen general; antes era `AC6Recomp-desarrollo/PENDIENTES.md`, carpeta borrada el 09/12/2026).
2. Commit de `PENDIENTES.md` y `RESUMEN.md` en el repo del proyecto (rama `proyecto`; `git -c safe.directory=E:/AC6/AC6Recomp-vulkan`, identidad del último commit, `AC6 <ac6@local>`).
3. `AC6Recomp-vulkan/herramientas/respaldar.ps1` (respaldo en `AC6Recomp-vulkan/respaldo-conversacion`).

**Why:** el usuario lo ha pedido tres veces: el 28/11/2026 (el archivo pasaba de 1000 líneas de cosas resueltas) y repetido el 03/12/2026 porque tras unos commits no se actualizó PENDIENTES ni el resumen general; también pidió que PENDIENTES vaya en el commit. El 09/12/2026 lo repitió: «siempre que se termine un trabajo, se debe actualizar pendientes». Ese mismo día aprobó mudar todo a `AC6Recomp-vulkan` y borrar `AC6Recomp-desarrollo`.

**How to apply:** es el último paso de cada turno con cambios, antes de responder, sin preguntar y sin esperar a que lo pida. Vale también para trabajo que no toca el código (borrar carpetas, rehacer instaladores, publicar releases, cambios de memoria o de scripts). Ver también [[ac6-sin-basura-y-sin-cheats]].
