---
name: ac6-sin-basura-y-sin-cheats
description: AC6 Vulkan — el compilador del launcher no deja archivos que no hagan falta para jugar; sin apartado de cheats; setup sin datos como el de AC5
metadata:
  node_type: memory
  type: project
  originSessionId: 89e7e8ca-8418-4844-87d1-1403f1b89d2e
  modified: 2026-11-28T12:12:49.884Z
---

Decisiones del usuario (28/11/2026) para el port Vulkan de AC6:
- El compilador del launcher, al terminar, borra todo lo que no hace falta para jugar (carpeta `comp` con código y compilación, datos sacados del disco, pdb, registros si salió bien, bibliotecas de Microsoft bajadas). Prefiere no dejar basura en otras PC a tener recompilaciones rápidas.
- Se quitó el apartado Cheats del launcher (no se usa). No volver a añadirlo.
- Debe existir un instalador sin datos del juego al estilo del de AC5 (`E:\GAMES\ac5us\AC5Recomp-desarrollo\VulkanSource\packaging\ac5\setup`, `Blaze-Setup-...-sin-datos.exe`): `Source/packaging/ac6/setup` (`crear-setup.ps1`), salida en `E:\AC6\instaladores`.
- Todo lo que usa el port (texturas, traducción neutra, shaders, código) se genera desde la ISO del jugador.

Nunca guardar ni usar credenciales que el usuario pegue en el chat; la sesión de GitHub la inicia él (Git Credential Manager). Relacionado: [[pendientes-al-terminar]].
