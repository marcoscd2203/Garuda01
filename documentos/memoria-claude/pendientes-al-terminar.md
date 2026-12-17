---
name: pendientes-al-terminar
description: "AC6 — al terminar CADA trabajo y CADA TANTO durante trabajos largos: actualizar docs (PENDIENTES, RESUMEN, TRASPASO), commits de las dos ramas, memoria y su copia en el repo, y respaldar"
metadata:
  node_type: memory
  type: feedback
  originSessionId: c7d576e6-80e4-418d-9426-bb2e286ffaf3
  modified: 2026-12-09T22:21:19.744Z
---

Siempre que termine un trabajo, por pequeño que sea (un commit, una limpieza, un arreglo de una línea), sin esperar a que lo pida:
1. Actualizar `AC6Recomp-vulkan/PENDIENTES.md` (estado, qué falta, decisiones; borrar lo ya resuelto) y la entrada con fecha arriba de `AC6Recomp-vulkan/RESUMEN.md` (resumen general; antes era `AC6Recomp-desarrollo/PENDIENTES.md`, carpeta borrada el 09/12/2026).
2. Commit de `PENDIENTES.md` y `RESUMEN.md` en el repo del proyecto (rama `proyecto`; `git -c safe.directory=E:/AC6/AC6Recomp-vulkan`, identidad del último commit, `AC6 <ac6@local>`).
3. Commit del código en `Source` (rama `vulkan-propio`) si cambió, y de `documentos/TRASPASO.md` (y el plan en curso) en `proyecto`.
4. Memoria: actualizar la nota del tema (y `MEMORY.md`), copiarla a `AC6Recomp-vulkan/documentos/memoria-claude/` (debe quedar igual: `diff -rq`) y commitear esa copia; `respaldar.ps1` NO la copia ahí.
5. `AC6Recomp-vulkan/herramientas/respaldar.ps1` (respaldo en `AC6Recomp-vulkan/respaldo-conversacion`).
6. GitHub solo si el usuario lo pide (al responder, decir si quedan commits sin subir).

**Why:** el usuario lo ha pedido tres veces: el 28/11/2026 (el archivo pasaba de 1000 líneas de cosas resueltas) y repetido el 03/12/2026 porque tras unos commits no se actualizó PENDIENTES ni el resumen general; también pidió que PENDIENTES vaya en el commit. El 09/12/2026 lo repitió: «siempre que se termine un trabajo, se debe actualizar pendientes». Ese mismo día aprobó mudar todo a `AC6Recomp-vulkan` y borrar `AC6Recomp-desarrollo`.

El 16/12/2026 lo pidió otra vez y amplió: «actualizar docs y commits y memoria cada tanto en el proyecto» (la copia de la memoria en el repo había quedado atrasada).

**How to apply:** no solo al final: también cada tanto en trabajos largos (tras cada avance probado, antes de pruebas largas o de un cambio de tema), para no perder nada si la sesión se corta. Es el último paso de cada turno con cambios, antes de responder, sin preguntar y sin esperar a que lo pida. Vale también para trabajo que no toca el código (borrar carpetas, rehacer instaladores, publicar releases, cambios de memoria o de scripts). Ver también [[ac6-sin-basura-y-sin-cheats]].
