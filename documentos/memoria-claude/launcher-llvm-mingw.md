---
name: launcher-llvm-mingw
description: "el launcher compila con llvm-mingw (no MSVC): cada cambio del port debe compilar también así; cómo probarlo"
metadata:
  node_type: memory
  type: project
  originSessionId: 1de10792-3f77-41e1-b955-79a385d27164
  modified: 2026-12-12T06:04:10.147Z
---

`compilar.ps1` usa la STL de Microsoft, pero el launcher (`AC6 Vulkan.exe`, y por tanto el setup) compila el código incrustado con llvm-mingw (`herramientas-compilador\mingw`). Un cambio que compila con `compilar.ps1` puede romper el launcher: el 12/12/2026 un diagnóstico del 10/12 que leía `_Mtx_internal_imp_t` cortó la compilación del usuario en el paso 566/703.

**Why:** el usuario compila desde el launcher; `compilar.ps1` no detecta código exclusivo de MSVC.

**How to apply:** nada de internos de la STL de Microsoft sin `#if defined(_MSVC_STL_VERSION)`. Para probar: `build-config.ps1 -Vulkan -Destino pruebas\compilar-launcher`, crear `juego\herramientas-compilador` (junction al kit del proyecto), `AC6 Vulkan.exe --fijar-iso "<iso>"` y `AC6 Vulkan.exe --compilar` (código 0 = bien; registro en `juego\registro-compilacion`). Un archivo suelto: `x86_64-w64-mingw32-clang++ -fsyntax-only` con las opciones del registro. Ver [[pruebas-minimas]].
- 14/12/2026: el setup empaqueta las herramientas desde `AC6Recomp-vulkan/paquete/herramientas` (copia); `empaquetar.ps1` la sincroniza solo. Tras cada setup que toque el contenido, comprobar con `--compilar` que aparece `mods/aviones-adicionales/aviones.pak`: un código 0 no basta, los aviones fallan sin detener la instalación.
