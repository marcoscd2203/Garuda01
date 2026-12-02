# Garuda01 (AC6Recomp con motor Vulkan)

> Rama `vulkan-propio`: renderer Vulkan propio, launcher `Garuda01.exe` y setup sin datos del juego.
> Créditos completos en [CREDITOS.md](CREDITOS.md). Basado en [AC6Recomp](https://github.com/sal063/AC6_recomp)
> y el [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk).

> [!CAUTION]
> This project is still work in progress. It can boot and run in-game, but bugs, crashes, and missing functionality should be expected.

**Garuda01** es un port nativo para PC de **Ace Combat 6: Fires of Liberation** (Xbox 360), hecho sobre el
[ReXGlue SDK](https://github.com/rexglue/rexglue-sdk). El código PowerPC del juego se recompila de forma estática a
x86-64, así que no es un emulador: el juego corre como un programa de Windows y se dibuja con su propio motor Vulkan.
Añade resolución interna mayor, pantalla panorámica, texturas HD generadas desde tu disco, reescalado con FSR 3.1,
DLSS, XeSS o NIS, generación de cuadros, 60 FPS, controles de teclado y ratón, traducción al español neutro y un
launcher para configurarlo todo. No incluye nada del juego: necesitas tu propia ISO.

A native PC port of **Ace Combat 6: Fires of Liberation** built on top of the [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk). The Xbox 360 PowerPC game code is statically recompiled to x86-64, and the game is drawn by its own Vulkan engine (no D3D12).

**[⬇ Descargar la última versión / Download the latest release](https://github.com/marcoscd2203/Garuda01/releases/latest)** · compila y se juega **sin internet** / builds and plays **offline**

---

## Instalación de Garuda01 (Ace Combat 6 · Vulkan)

*[English below](#installing-garuda01-ace-combat-6--vulkan)* · *Guía también en [INSTALACION.md](INSTALACION.md)*

Garuda01 es un port no oficial de **Ace Combat 6: Fires of Liberation** para PC con motor Vulkan propio. **No trae
nada del juego**: necesitas tu propia ISO de Xbox 360. El juego se compila en tu PC la primera vez, **sin internet**:
el compilador libre y todas las herramientas vienen en la descarga.

### 1. Lo que necesitas

| | |
|---|---|
| Sistema | Windows 10 u 11 de 64 bits |
| Procesador | Con **AVX2** (Intel Core de 4.ª generación o posterior, AMD Ryzen o posterior) |
| Tarjeta gráfica | Compatible con **Vulkan 1.2** y con el controlador al día |
| Disco | **~9 GB libres** durante la primera compilación; después ocupa ~1,5 GB |
| Juego | Tu ISO de *Ace Combat 6: Fires of Liberation* de **EE. UU.** (Xbox 360). Las de Europa y Japón no sirven |
| Internet | **No hace falta** (ni Visual Studio, ni instalar nada más) |

### 2. Descargar

En [Releases](https://github.com/marcoscd2203/Garuda01/releases/latest) hay dos opciones con lo mismo dentro:

- **`Garuda01-Setup-<fecha>-sin-datos.exe`**: instalador (recomendado).
- **`Garuda01-<fecha>-portable-sin-datos.zip`**: versión portátil, sin instalar.

Los dos se pueden copiar a un pendrive o a un disco externo e instalar en una PC sin conexión.

> El programa no está firmado, así que Windows SmartScreen puede avisar al abrirlo. Pulsa **«Más información» →
> «Ejecutar de todas formas»**.

### 3a. Con el instalador

1. **Abre el setup.**
2. **Idioma.** Elige español o inglés. Vale para el instalador, el launcher, el menú F4 y el juego:
   - **Español**: el juego usa una traducción propia al español neutro, que se genera desde tu ISO al compilar.
   - **Inglés**: los textos en inglés de la ISO.
3. **ISO.** El instalador busca la ISO en Descargas, el Escritorio, Documentos y la raíz de cada disco. Si no la
   encuentra, pulsa **«Elegir…»**. Comprueba que sea una ISO de Ace Combat 6. **La ISO no se copia ni se
   modifica**: el juego la lee desde donde está, así que no la borres ni la muevas.
4. **Carpeta.** Por defecto `<disco con más espacio>:\Juegos\Garuda01`. Usa una **ruta corta**, en una
   carpeta vacía (por ejemplo `D:\Juegos\AC6`). Si eliges una carpeta donde ya está instalado, se actualiza el
   launcher y se conservan el juego y la configuración.
5. **Opciones.** Puedes crear un acceso directo en el escritorio y otro en el menú Inicio (con el icono HD), y abrir
   el launcher al terminar.
6. **Instalar.** Copia el launcher y las herramientas para compilar (~400 MB) y queda registrado en *Configuración >
   Aplicaciones*.

### 3b. Con el zip (portátil)

1. **Descomprime** el zip donde quieras, en una ruta corta (por ejemplo `D:\Garuda01`). Queda una carpeta
   `Garuda01` con `Garuda01.exe`, `juego/herramientas-compilador` y `LEEME.txt`.
2. **Abre `Garuda01.exe`.** La primera vez busca tu ISO y, si no la encuentra, te pide elegirla.
3. **Idioma.** Al principio es el de Windows. En la versión zip, en español se usa el texto en español de España
   que trae la ISO. Se cambia en el launcher (**Juego > Idioma del juego**) o en el menú **F4**.

### 4. Primer arranque: compilar el juego

La primera vez, el launcher propone **preparar el juego desde tu ISO**. Acepta y espera; hay una barra de progreso.

1. Extrae del disco lo que necesita el port.
2. Genera la traducción (si elegiste español), las **texturas HD** y el pack de shaders.
3. **Compila `Garuda.exe`** para tu procesador con el compilador incluido
   ([llvm-mingw](https://github.com/mstorsjo/llvm-mingw)).
4. Al terminar **borra todo lo temporal** y deja solo lo necesario para jugar.

Tarda unos **20 minutos** en un Ryzen 5 5600X (más en procesadores con menos núcleos). No hace falta internet. Solo
se hace una vez: después el launcher abre directamente.

Si algo falla, el launcher dice en qué paso y guarda el detalle en `juego\registro-compilacion\` dentro de la carpeta
de instalación. Para repetirlo: **Juego > Compilar e instalar para esta PC**.

### 5. Jugar

- Pulsa **JUGAR** en el launcher.
- Pestañas del launcher: **Juego** (idioma, versión, compilar, accesos directos), **Gráficos** (resolución interna,
  reescalado FSR 3.1 / DLSS / XeSS / NIS, generación de cuadros), **Pantalla**, **Controles** (mando o teclado y
  ratón) y **Mods**. Los mods vienen apagados, salvo las texturas HD. Hay munición extra y créditos de la campaña
  (0 = los del juego).
- Dentro del juego: **F4** abre los ajustes, **F3** muestra los FPS y **F11** cambia a pantalla completa.
- Las partidas se guardan en `Documentos\ac6recomp`.

### 6. Actualizar y desinstalar

- **Actualizar**: instala el setup nuevo en la misma carpeta (o descomprime el zip nuevo encima). Se conservan el
  juego y la configuración. Si la versión nueva cambia el código, el launcher propone volver a compilar.
- **Desinstalar (setup)**: *Configuración > Aplicaciones > Garuda Vulkan - Ace Combat 6*, o `Desinstalar.exe` en la
  carpeta o en el menú Inicio. Borra el juego compilado y lo generado desde tu ISO. **Tus partidas y la ISO no se
  tocan.**
- **Desinstalar (zip)**: borra la carpeta.

### 7. Problemas frecuentes

| Problema | Qué hacer |
|---|---|
| SmartScreen no deja abrirlo | «Más información» → «Ejecutar de todas formas» |
| «Ese archivo no es una ISO de Ace Combat 6» | Usa la ISO de Xbox 360 de EE. UU., no una de otra región ni un archivo comprimido |
| «Elige una ruta más corta» | Instala en algo como `D:\Juegos\AC6` |
| Falta espacio | Libera ~9 GB para la primera compilación |
| El juego no abre o va mal | Actualiza el controlador de la tarjeta; comprueba que tu procesador tenga AVX2 |
| Falla la compilación | Mira `juego\registro-compilacion\` y repite con **Juego > Compilar e instalar para esta PC** |

### Requisitos y ajustes automáticos

Valores estimados con el modelo de rendimiento del launcher (calibrado con una RTX 3070 Ti y un Ryzen 5 5600X en vuelo):

| | Mínimos | Recomendados | Alta tasa de refresco |
|---|---|---|---|
| Tarjeta gráfica (Vulkan 1.2) | GTX 750 Ti / RX 460, 2 GB | GTX 1060 6 GB / RX 580 | RTX 3060 Ti / RX 6700 XT |
| Procesador (AVX2) | 4 núcleos: Ryzen 3 1200 / Core i5-4590 | Ryzen 5 3600 / Core i5-10400 | Ryzen 5 5600X / Core i5-12400 |
| RAM | 8 GB | 16 GB | 16 GB |
| Resultado a 1080p | 60 FPS, perfil Rendimiento o Consola | 60-75 FPS, Equilibrado o Calidad | 120 FPS, Calidad |

Al compilar (y la primera vez que se abre el launcher), los ajustes gráficos se eligen solos, **sin abrir el juego**: el
launcher lee la tarjeta y su memoria, el procesador, la RAM y la resolución y los Hz del monitor, calcula cuánto
tardaría la GPU en cada perfil y elige el mejor perfil con los FPS más altos que el monitor muestra (60, 75, 90 o 120;
30 en equipos por debajo de los mínimos). En tarjetas RTX usa DLSS. Si el monitor admite más Hz de los que tiene
puestos Windows, lo avisa. El perfil queda marcado como «tu PC» en el launcher y en el menú F4, y **Valores
recomendados** lo vuelve a calcular.

---

## Installing Garuda01 (Ace Combat 6 · Vulkan)

Garuda01 is an unofficial PC port of **Ace Combat 6: Fires of Liberation** with its own Vulkan engine. **It contains
no game data**: you need your own Xbox 360 ISO. The game is compiled on your PC the first time, **with no internet**:
the free compiler and every tool come in the download.

### 1. Requirements

| | |
|---|---|
| OS | 64-bit Windows 10 or 11 |
| CPU | With **AVX2** (Intel Core 4th gen or newer, AMD Ryzen or newer) |
| GPU | **Vulkan 1.2** capable, with an up-to-date driver |
| Disk | **~9 GB free** during the first build; ~1.5 GB afterwards |
| Game | Your **US** *Ace Combat 6: Fires of Liberation* ISO (Xbox 360). European and Japanese ISOs do not work |
| Internet | **Not needed** (no Visual Studio, nothing else to install) |

### 2. Download

[Releases](https://github.com/marcoscd2203/Garuda01/releases/latest) has two options with the same contents:

- **`Garuda01-Setup-<date>-sin-datos.exe`**: installer (recommended).
- **`Garuda01-<date>-portable-sin-datos.zip`**: portable version, no installation.

Both can be copied to a USB stick or external drive and installed on an offline PC.

> The program is unsigned, so Windows SmartScreen may warn you. Click **"More info" → "Run anyway"**.

### 3a. Using the installer

1. **Run the setup.**
2. **Language.** Pick English or Spanish. It applies to the installer, the launcher, the F4 menu and the game:
   - **English**: the ISO's English text.
   - **Spanish**: an original neutral-Spanish translation, generated from your ISO at build time.
3. **ISO.** The installer searches Downloads, the Desktop, Documents and each drive's root. If it doesn't find it,
   click **"Choose…"**. It checks that the file is an Ace Combat 6 ISO. **The ISO is never copied or modified**: the
   game reads it where it is, so don't delete or move it.
4. **Folder.** Default: `<drive with most space>:\Games\Garuda01`. Use a **short path** to an empty
   folder (e.g. `D:\Games\AC6`). If you pick a folder where it's already installed, the launcher is updated and the
   game and settings are kept.
5. **Options.** You can add a desktop shortcut and a Start menu shortcut (with the HD icon), and open the launcher
   when the setup finishes.
6. **Install.** It copies the launcher and the build tools (~400 MB) and registers itself in *Settings > Apps*.

### 3b. Using the zip (portable)

1. **Unzip** it anywhere, on a short path (e.g. `D:\Garuda01`). You get a `Garuda01` folder with `Garuda01.exe`,
   `juego/herramientas-compilador` and `LEEME.txt`.
2. **Run `Garuda01.exe`.** The first time it looks for your ISO and asks you to pick it if it can't find it.
3. **Language.** At first it follows Windows. Change it in the launcher (**Game > Game language**) or in the
   **F4** menu.

### 4. First run: building the game

The first time, the launcher offers to **prepare the game from your ISO**. Accept and wait; a progress bar is shown.

1. It extracts what the port needs from the disc.
2. It generates the translation (if Spanish), the **HD textures** and the shader pack.
3. It **compiles `Garuda.exe`** for your CPU with the bundled compiler
   ([llvm-mingw](https://github.com/mstorsjo/llvm-mingw)).
4. When it finishes it **deletes everything temporary**, keeping only what is needed to play.

It takes about **20 minutes** on a Ryzen 5 5600X (longer on CPUs with fewer cores). No internet needed. It only happens
once: afterwards the launcher opens straight away.

If something fails, the launcher says which step failed and saves the details in `juego\registro-compilacion\` inside
the install folder. To retry: **Game > Build and install for this PC**.

### 5. Playing

- Click **PLAY** in the launcher.
- Launcher tabs: **Game** (language, version, build, shortcuts), **Graphics** (internal resolution, FSR 3.1 / DLSS /
  XeSS / NIS upscaling, frame generation), **Display**, **Controls** (gamepad or keyboard and mouse) and **Mods**.
  Mods are off by default except HD textures. There are extra-ammo options and campaign credits (0 = vanilla).
- In game: **F4** opens the settings, **F3** shows the FPS and **F11** toggles fullscreen.
- Saves go to `Documents\ac6recomp`.

### 6. Updating and uninstalling

- **Update**: install the new setup into the same folder (or unzip the new zip over the old one). The game and
  settings are kept. If the new version changes the code, the launcher offers to rebuild.
- **Uninstall (setup)**: *Settings > Apps > Garuda Vulkan - Ace Combat 6*, or `Desinstalar.exe` in the folder or the
  Start menu. It deletes the compiled game and what was generated from your ISO. **Your saves and the ISO are left
  untouched.**
- **Uninstall (zip)**: delete the folder.

### 7. Troubleshooting

| Problem | What to do |
|---|---|
| SmartScreen blocks it | "More info" → "Run anyway" |
| "That file is not an Ace Combat 6 ISO" | Use the US Xbox 360 ISO, not another region or a compressed archive |
| "Choose a shorter path" | Install somewhere like `D:\Games\AC6` |
| Not enough space | Free ~9 GB for the first build |
| The game won't start or runs badly | Update your GPU driver; check that your CPU supports AVX2 |
| The build fails | Check `juego\registro-compilacion\` and retry with **Game > Build and install for this PC** |

### Requirements and automatic settings

Estimates from the launcher's performance model (calibrated in flight with an RTX 3070 Ti and a Ryzen 5 5600X):

| | Minimum | Recommended | High refresh rate |
|---|---|---|---|
| Graphics card (Vulkan 1.2) | GTX 750 Ti / RX 460, 2 GB | GTX 1060 6 GB / RX 580 | RTX 3060 Ti / RX 6700 XT |
| Processor (AVX2) | 4 cores: Ryzen 3 1200 / Core i5-4590 | Ryzen 5 3600 / Core i5-10400 | Ryzen 5 5600X / Core i5-12400 |
| RAM | 8 GB | 16 GB | 16 GB |
| Result at 1080p | 60 FPS, Performance or Console preset | 60-75 FPS, Balanced or Quality | 120 FPS, Quality |

When building (and the first time the launcher opens) the graphics settings are chosen automatically **without
opening the game**: the launcher reads the graphics card and its memory, the processor, the RAM and the monitor's
resolution and refresh rate, estimates the GPU time of each preset and picks the best preset at the highest frame
rate the monitor shows (60, 75, 90 or 120; 30 below the minimum). RTX cards use DLSS. If the monitor supports a higher
refresh rate than Windows is set to, it says so. The preset is marked "your PC" in the launcher and the F4 menu, and
**Recommended values** recalculates it.

---

## Teclas en el juego / In-game keys

- `F3`: FPS overlay
- `F4`: settings overlay (browse and change most options live)
- `F11`: toggle fullscreen

---

## Disclaimer

This project is an unofficial, non-commercial fan effort. It is **not affiliated with, endorsed by, or associated with** Bandai Namco Entertainment, Project Aces, or Microsoft. *Ace Combat 6: Fires of Liberation* and all related assets, characters, and trademarks are the property of their respective owners.

**This repository contains source code only. It does not contain, and will never contain, any game data.** To use this software you must supply your own legally obtained copy of the game. No game files, disc images, DLC packages, title updates, or console keys are distributed here, and none may be committed to this repository.

The software is provided as-is, without warranty of any kind. It is experimental: expect bugs, crashes, and visual or audio differences from the original console release. Do not redistribute builds bundled with game data.

---

## Features

Everything listed here is on by default unless noted, and each fix can be turned off individually.
See [Important console variables](#important-console-variables).

- **60 FPS.** The game can now run up to 60 FPS, with the flight model corrected.
- **High quality terrain.** Terrain is drawn at the full resolution shipped on the disc, twice what the console rendered. Cracks and seams that appear over mountains are also removed.
- **Resolution scaling.** Render internally at 2× (1440p) or 3× (2160p) and beyond for a much sharper image.
- **Ultrawide support.** Optional hor+ widescreen in missions and cutscenes.
- **AC7-like keyboard and mouse controls.** Mouse steering, remappable bindings, live-reloaded from a config file. Controllers work out of the box, including a virtual pad when none is connected.
- **Japanese language support.**
- **Texture replacement modding** — see [Modding docs](#modding-docs).

### Fixes

*Most of the known issues with the recomp have been fixed. Please report if you have found more issues.*

---

## Important console variables

Settings live in **`ac6recomp.toml`** next to the executable. Most can also be changed live in the `F4` overlay. Some only take effect after a restart.

> [!IMPORTANT]
> In `.toml`, **use forward slashes in paths**. A single backslash is an escape character and one bad line silently voids the entire file, sending every setting back to its default.

| cvar | default | what it does |
|---|---|---|
| `user_language` | `1` | Sets the language. `1` for English, `2` for Japanese. |
| `fullscreen` | `false` | Start in fullscreen (`F11` toggles at runtime) |
| `draw_resolution_scale_x` | `1` | Internal render scale on the x axis. `1` for 1280, `2` for 2560, `3` for 3840, etc. |
| `draw_resolution_scale_y` | `1` | Internal render scale on the y axis. `1` for 720, `2` for 1440, `3` for 2160, etc. |
| `ac6_unlock_fps` | `true` | Allow framerates above the stock 30 fps |
| `ac6_dynamic_vblank` | `true` | Keep menus and cutscenes at their native 60 Hz pacing while gameplay runs at your target |
| `ac6_performance_mode` | `true` | Reduces logging and diagnostic overhead |
| `ac6_widescreen` | `false` | Ultrawide support (hor+) in missions. Menus and hangar stay 16:9 |
| `ac6_widescreen_cinematics` | `true` | With ultrawide on, also widen in-engine cinematics. They are staged for 16:9, so this can expose set edges |
| `ac6_terrain_hd` | `true` | Draw terrain at the full shipped resolution (2× what the console drew), which also removes terrain cracks |
| `ac6_fullres_effects` | `false` | Draw clouds, smokes, trails, and afterburner effect at native resolution (2× what the console drew), slightly affects performance |
| `ac6_cursor_hide_seconds` | `3.0` | Hide the mouse cursor after this many idle seconds. `0` = never hide |
| `ac6_kbm_enabled` | `false` | **Enable keyboard and mouse controls.** Off by default — controllers work out of the box |
| `ac6_kbm_config` | `ac6_input.toml` | Path to the key bindings file. Edits are picked up live |
| `ac6_texture_swaps_enabled` | `false` | Enable texture replacement mods (see [Modding docs](#modding-docs)) |

For 1440p, set both `draw_resolution_scale_x` and `draw_resolution_scale_y` to `2`. For 2160p or 4K, set them to `3`.

For 1440p Ultrawide, it is recommended to set `draw_resolution_scale_x` to `3` and `draw_resolution_scale_y` to `2`.

### Fixes

These are on by default and exist so a problem can be isolated. Turning one off restores the original behavior, bugs included.

| cvar | default | what it fixes |
|---|---|---|
| `ac6_effect_mode_fix` | `false` | **IMPORTANT: If your clouds and afterburner effects are flickering, set this to `true`!** |
| `ac6_fix_scaling` | `true` | Upscaling mosaic on deferred passes (only active above 1× scale) |
| `ac6_fix_deswizzle` | `true` | Mosaic and streak artifacts from the game's manual texture de-swizzle |
| `ac6_fix_dof` | `true` | Cutscene depth-of-field striping and ghosting above 1× scale |
| `ac6_fix_trails` | `true` | Invisible missile and jet trails |
| `ac6_fix_water_line` | `true` |  Lines across open water seen at a grazing angle |
| `ac6_flare_drop_quad2` | `true` | Faint rectangle around the sun |
| `ac6_cutscene_resync` | `true` | Keeps cutscene video locked to its audio after a render hitch |

---

## Default keybinds

Controllers work with no configuration. **Keyboard and mouse are off by default**. Set `ac6_kbm_enabled = true` to enable them.

Bindings live in `ac6_input.toml`, created next to the executable on first run after `ac6_kbm_enabled` is enabled. By default, the keybinds are similar to Ace Combat 7.

### Flight

| action | keys | | action | keys |
|---|---|---|---|---|
| Pitch down / up | `1` / `3` | | Fire machine gun | `Mouse1`, `Left Ctrl` |
| Roll left / right | `A` / `D` | | Fire missile | `Mouse2`, `Space` |
| Yaw left / right | `Q` / `E` | | Change weapon | `Mouse wheel`, `C` |
| Accelerate | `W` | | Switch targets | `Tab` |
| Decelerate | `S` | | Change view | `V` |
| High-G turn | `2` | | Radar / map | `R` |
| Autopilot | `Z`, `X` | | Landing gear | `G` |
| Pause | `Escape` | | | |

**Mouse** steers the aircraft. Hold `Left Alt` (camera control) to look around with the mouse instead of steering.

**Camera:** `Numpad 8` / `2` / `4` / `6` — up / down / left / right.

**Wingman commands:** arrow keys.

### Menus

| action | keys |
|---|---|
| Navigate | `W` `A` `S` `D` or arrow keys |
| Confirm | `Space`, `Mouse1` |
| Cancel | `Escape`, `Backspace`, `Mouse2` |
| Start | `Enter` |
| Back | `Tab` |

---

## How to build

### Option A: Automatic setup (recommended)

The automated build script handles environment setup, ISO extraction, and the multi-step CMake build:

1. Place your legally obtained **Ace Combat 6 ISO** in the repository root directory.
2. Run `setup_and_build.bat`. The script locates Visual Studio, extracts the assets, runs codegen, and builds the runtime using the MSVC backend.
3. Copy the compiled executable and default config to the root directory to run:
   ```powershell
   Copy-Item out/build/win-amd64-relwithdebinfo/Garuda.exe . -Force
   Copy-Item out/build/win-amd64-relwithdebinfo/ac6recomp.toml . -Force
   ```
4. Run `Garuda.exe` directly from the root directory.
5. Optionally create a shortcut to the executable.

### Option B: Manual build

```bash
cmake --preset win-amd64-relwithdebinfo
cmake --build --preset win-amd64-relwithdebinfo --target ac6recomp_codegen
cmake --preset win-amd64-relwithdebinfo
cmake --build --preset win-amd64-relwithdebinfo
```

The executable is placed at `out/build/win-amd64-relwithdebinfo/Garuda.exe`.

On Windows, use the preset commands above rather than plain `cmake -L` in the repo root. If you previously configured from an `x86` Visual Studio prompt or with the wrong compiler on `PATH`, delete `out/build/win-amd64-relwithdebinfo` and re-run the preset from a normal 64-bit PowerShell/CMD window or an x64 Native Tools prompt.

---

## Repository policy

This repository contains source code only.

Do **not** commit or redistribute:

- retail game data
- `default.xex`
- disc images, packages, title updates, or firmware files
- console keys or any other proprietary Microsoft / publisher material

Users must supply their own legally obtained game files locally.

## Modding docs

- [Texture Swap Modding Guide](docs/TEXTURE_SWAP_MODDING_GUIDE.txt)
- [Texture Swap Reference](docs/TEXTURE_SWAPS.txt)

## Project layout

```text
AC6_recomp/
|- src/
|  |- ac6_backend_fixes/       AC6-specific backend diagnostics and fix routing
|  |- ac6_native_graphics.*    AC6 frame-boundary analysis and overlay status
|  |- ac6_native_renderer/     Experimental replay renderer and research tooling
|  |- d3d_hooks.*              Guest D3D capture and shadow-state hooks
|  `- render_hooks.*           Timing and frame pacing hooks
|- thirdparty/rexglue-sdk/     Vendored RexGlue SDK
|- generated/                  Generated recomp sources
|- assets/                     Local game files, not kept in repo
`- docs/RENDERER_ARCHITECTURE.txt
```

## License

See [LICENSE](LICENSE).
