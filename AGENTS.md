# AC6Recomp-vulkan

- **Empieza por `documentos/TRASPASO.md`**: estado general del port, dónde está cada cosa, reglas del usuario, comandos y qué sigue (después `PENDIENTES.md` y `RESUMEN.md`). La memoria de Claude del proyecto está copiada en `documentos/memoria-claude/`.

- Entorno aparte para el renderer Vulkan propio (`documentos/PLAN-VULKAN.md`). El código está en `Source` (rama git local `vulkan-propio`).
- Después de cada cambio: compila con `herramientas/compilar.ps1`, verifica en segundo plano e instala con `herramientas/instalar.ps1` en `E:/AC6/Garuda-Vulkan/juego`. Nunca instales en `E:/AC6/AC6Recomp` desde aquí.
- Pruebas sin ventana, sin sonido y sin modo de eficiencia (`herramientas/probar.ps1`), con partidas de prueba. Nunca escribas en `D:/Documentos/ac6recomp`.
- Actualiza `PENDIENTES.md` (estado) y la entrada con fecha de `RESUMEN.md` (resumen general) tras cada cambio, y ejecuta `herramientas/respaldar.ps1` (respaldo en `respaldo-conversacion`).
