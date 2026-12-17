---
name: pruebas-guion-pantallas
description: AC6 — guiones de prueba por pantallas del menú (guion-menus.ps1, @pantalla) y pasos de vuelo desde el despegue (!+t); arranque rápido en pruebas
metadata:
  type: project
---

Desde el 17/12/2026 (pedido del usuario: pruebas más rápidas, con skip intro, y menús más rápidos hasta la misión):
`herramientas/guion-menus.ps1` (`Get-PasosMenus -Mision -Nivel`) da los pasos de probar, vuelo-avion y vuelo-vtol. El
autotest acepta `@82064E4C+3s:A` (desde que entra esa pantalla, mientras sigue en ella), `@>82063C0C+6s-900s/1.2s:A`
(desde su primera aparición) y `!+25s:RB*5s` (desde el despegue). Pantallas: 820654F4 «Pulsa Start», 82063B5C cargar
FILE, 82064E4C menú principal, 82063C0C elección de misión, 8206341C hangar.

**Why:** los tiempos fijos dejaban 15 s parado en el menú principal y, si una pantalla llegaba tarde, la prueba se iba a
otro menú. Del arranque al vuelo bajó de ~104 s a ~62 s (con el arranque rápido del modo rendimiento).

**How to apply:** guiones nuevos con `@pantalla` y `!+t`; los `!Ns` absolutos siguen valiendo pero esperan de más. El
primer inicio tras compilar hace la preparación completa (~20 s): el exe cambió. Ver [[pruebas-cifras-menu]].
