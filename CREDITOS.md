# Créditos — Garuda01

Garuda01 es un port no oficial y sin ánimo de lucro de *Ace Combat 6: Fires of Liberation* (Xbox 360) con un
renderer Vulkan propio. Se apoya en el trabajo de mucha gente; gracias a todos.

## Proyecto original

- **AC6Recomp** — [sal063/AC6_recomp](https://github.com/sal063/AC6_recomp): la recompilación de AC6 sobre ReXGlue
  de la que parte este port (60 FPS, terreno HD, escalado, ultrapanorámico, teclado y ratón, correcciones).
  Autores en el historial de git: sal063 / salh, Dipshet / Danshet, rapidsamphire, Gregory Munro, Schryzon,
  ggmini y demás colaboradores.
- **ReXGlue SDK** — [rexglue/rexglue-sdk](https://github.com/rexglue/rexglue-sdk) (BSD 3-Clause): recompilación
  estática de PowerPC a x86-64 y el entorno del Xbox 360, basado en **[Xenia](https://github.com/xenia-project/xenia)**
  (BSD 3-Clause, Ben Vanik y colaboradores).

## Motor Vulkan

- **plume** — [renderbag/plume](https://github.com/renderbag/plume) (MIT, renderbag y colaboradores), la capa de
  render de [RT64](https://github.com/rt64/rt64).
- **XenosRecomp** — [hedge-dev/XenosRecomp](https://github.com/hedge-dev/XenosRecomp) (MIT, hedge-dev y
  colaboradores): traducción de shaders Xenos a HLSL/SPIR-V.
- **DirectX Shader Compiler**, **Vulkan-Headers**, **volk**, **Vulkan Memory Allocator**, **glslang**,
  **SPIRV-Tools/Headers** (Microsoft, Khronos Group, AMD y colaboradores).

## Reescalado y generación de cuadros

- **AMD FidelityFX SDK** (FSR 3.1, generación de cuadros) — © Advanced Micro Devices, Inc.
- **NVIDIA DLSS** y **NVIDIA Image Scaling (NIS)** — © NVIDIA Corporation.
- **Intel XeSS** — © Intel Corporation.

Las bibliotecas de estos SDK se usan bajo sus propias licencias; no se incluyen en el repositorio cuando su
licencia no lo permite.

## Herramientas y bibliotecas

- **Real-ESRGAN** (Xintao Wang y colaboradores, BSD 3-Clause): texturas HD generadas en la PC del jugador.
- SDL3, FFmpeg, Dear ImGui, fmt, spdlog, toml++, CLI11, inja, xxHash, snappy, libmspack, picosha2, tiny-AES-c,
  utfcpp, SIMDe, o1heap, disruptorplus, Catch2 y RenderDoc (API), cada una bajo su licencia
  (ver `thirdparty/`).
- **llvm-mingw** — [mstorsjo/llvm-mingw](https://github.com/mstorsjo/llvm-mingw) (Martin Storsjö; LLVM/Clang,
  libc++ y compiler-rt bajo Apache 2.0 con excepción LLVM, mingw-w64 bajo sus licencias libres): el compilador
  incluido, con el que el juego se compila sin internet ni bibliotecas de Microsoft.
- CMake, Ninja y Python (con numpy y Pillow) para compilar el juego en la PC del jugador.

## Aviso

Sin relación con Bandai Namco Entertainment, Project Aces ni Microsoft. *Ace Combat 6* y sus marcas pertenecen
a sus dueños. Este repositorio no contiene datos del juego: hace falta tu propia copia legal; todo lo que el
port usa se genera desde tu disco.
