---
name: probar-extra-args
description: AC6 Vulkan tests — call probar.ps1 with & (not pwsh -File) when passing several -Extra cvars; offscreen window needed for composition
metadata:
  node_type: memory
  type: project
  originSessionId: 492c0650-27e8-438c-a89a-7cd6f4c7aa83
  modified: 2026-12-09T23:24:45.262Z
---

When running `AC6Recomp-vulkan/herramientas/probar.ps1` with several `-Extra` cvars, call it with `& probar.ps1 -Extra @('--a=1','--b=2')` from the PowerShell tool. Through `pwsh -File ... -Extra 'a','b'` the array arrives as one string, and only the first cvar takes effect (silently).

No `-Extra` value may contain spaces either: probar hands the array to `Start-Process -ArgumentList` without quoting, so `--ac6_cvar_script=44s:a=1; 45s:b=1` splits at the space and the second step is silently lost. Write such values without spaces (`44s:a=1;45s:b=1`); seen on 2026-12-02.

**Why:** on 2026-11-27 this made several E2 tests run without `present_effect` or the frame-generation flags, so the results looked like regressions and wasted test runs.

**How to apply:** for upscaler, composition or frame-generation tests, also pass `-FueraDePantalla (solo si el usuario lo pide: las pruebas van sin ventana ni sonido, ver [[pruebas-minimas]]) -ComoUsuario`. With the default hidden window nothing is presented, so the Vulkan composition (E1-E4) never runs. On the 60 Hz test monitor, frame generation only runs with `--ac6_frame_generation_only=true`. See [[ac6-vulkan-e2-e4]].
