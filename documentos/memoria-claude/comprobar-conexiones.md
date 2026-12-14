---
name: comprobar-conexiones
description: "AC6 — al empezar cada sesión (y cuando lo pida) comprobar que está conectada a la nube, a GitHub y a lo local, e informar"
metadata:
  node_type: memory
  type: feedback
  originSessionId: ee1e4dc9-d4ac-45b2-8312-dac8aad4546c
  modified: 2026-12-10T03:52:32.713Z
---

Al empezar una sesión nueva (en el primer turno, antes del trabajo) y siempre que el usuario lo pida, comprobar las tres conexiones y decir en pocas líneas cómo están:

1. **Local:** `E:\AC6\AC6Recomp-vulkan` existe; repos `AC6Recomp-vulkan` (rama `proyecto`) y `Source` (rama `vulkan-propio`) con `git -c safe.directory=*`: rama y cambios sin commit.
2. **GitHub:** `gh auth status` (cuenta `marcoscd2203`, gh instalado desde el 04/12/2026), `git fetch github` y `git rev-list --left-right --count <rama>...github/<rama>` en los dos repos: commits sin subir o por bajar.
3. **Nube:** `mcp__ccd_session_mgmt__get_session` con `self` → `remoteControlState` debe ser `on` (sesión visible desde claude.ai/code y el móvil); `mcp__ccd_session__list_start_targets` → si hay entorno cloud. Si Remote Control está apagado, ofrecer encenderlo con `set_remote_control` (lo aprueba el usuario).

Comprobado el 09/12/2026: local bien; GitHub bien (gh con sesión iniciada; `vulkan-propio` igual que GitHub y `proyecto` 4 commits por delante, sin subir); Remote Control encendido. Sesiones en la nube no disponibles («no_readable_git_checkout»: `E:\AC6` no es un repo git, los repos están en subcarpetas). No cambiar la carpeta del proyecto para arreglarlo: la memoria va ligada a `E:\AC6`. Para una sesión en la nube, nombrar el repositorio `marcoscd2203/Garuda01`.

**Why:** el usuario lo pidió el 09/12/2026: comprobar esta sesión y repetirlo al crear cada sesión nueva. Lo repitió el 10/12/2026 («verifica cada inicio de una sesión si está conectado a la nube, GitHub y entorno local»): es obligatorio en el primer mensaje de CADA sesión, informando siempre de las tres (local, GitHub, nube), aunque el usuario empiece preguntando otra cosa.

**Automático (09/12/2026):** hook SessionStart (`startup|resume`) en `E:\AC6\.claude\settings.local.json` que ejecuta `AC6Recomp-vulkan/herramientas/comprobar-conexiones.ps1`: comprueba local y GitHub y deja el informe como contexto. La nube (Remote Control) la comprueba Claude con `get_session`, porque un script no puede. Si el contexto del hook no aparece al empezar, hacer la comprobación a mano igualmente. A mano: `comprobar-conexiones.ps1 -Texto`.

**How to apply:** primer turno de cada sesión en E:\AC6; no subir (push) nada sin que el usuario lo diga, solo informar. Ver [[pendientes-al-terminar]].
