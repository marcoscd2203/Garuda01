# Instalación de Garuda01 (Ace Combat 6 · Vulkan)

*[English below](#installing-garuda01-ace-combat-6--vulkan)*

Garuda01 es un port no oficial de **Ace Combat 6: Fires of Liberation** para PC con motor Vulkan propio. **No trae
nada del juego**: necesitas tu propia ISO de Xbox 360. El juego se compila en tu PC la primera vez, **sin internet**:
el compilador libre y todas las herramientas vienen en la descarga.

## 1. Lo que necesitas

| | |
|---|---|
| Sistema | Windows 10 u 11 de 64 bits |
| Procesador | Con **AVX2** (Intel Core de 4.ª generación o posterior, AMD Ryzen o posterior) |
| Tarjeta gráfica | Compatible con **Vulkan 1.2** y con el controlador al día |
| Disco | **~9 GB libres** durante la primera compilación; después ocupa ~1,5 GB |
| Juego | Tu ISO de *Ace Combat 6: Fires of Liberation* de **EE. UU.** (Xbox 360). Las de Europa y Japón no sirven |
| Internet | **No hace falta** (ni Visual Studio, ni instalar nada más) |

## 2. Descargar

En [Releases](https://github.com/marcoscd2203/Garuda01/releases/latest) hay dos opciones con lo mismo dentro:

- **`Garuda-Vulkan-Setup-<fecha>-sin-datos.exe`**: instalador (recomendado).
- **`Garuda-Vulkan-<fecha>-portable-sin-datos.zip`**: versión portátil, sin instalar.

Los dos se pueden copiar a un pendrive o a un disco externo e instalar en una PC sin conexión.

> El programa no está firmado, así que Windows SmartScreen puede avisar al abrirlo. Pulsa **«Más información» →
> «Ejecutar de todas formas»**.

## 3a. Con el instalador

1. **Abre el setup.**
2. **Idioma.** Elige español o inglés. Vale para el instalador, el launcher, el menú F4 y el juego:
   - **Español**: el juego usa una traducción propia al español neutro, que se genera desde tu ISO al compilar.
   - **Inglés**: los textos en inglés de la ISO.
3. **ISO.** El instalador busca la ISO en Descargas, el Escritorio, Documentos y la raíz de cada disco. Si no la
   encuentra, pulsa **«Elegir…»**. Comprueba que sea una ISO de Ace Combat 6. **La ISO no se copia ni se
   modifica**: el juego la lee desde donde está, así que no la borres ni la muevas.
4. **Carpeta.** Por defecto `<disco con más espacio>:\Juegos\Ace Combat 6 Vulkan`. Usa una **ruta corta**, en una
   carpeta vacía (por ejemplo `D:\Juegos\AC6`). Si eliges una carpeta donde ya está instalado, se actualiza el
   launcher y se conservan el juego y la configuración.
5. **Opciones.** Puedes crear un acceso directo en el escritorio y otro en el menú Inicio (con el icono HD), y abrir
   el launcher al terminar.
6. **Instalar.** Copia el launcher y las herramientas para compilar (~400 MB) y queda registrado en *Configuración >
   Aplicaciones*.

## 3b. Con el zip (portátil)

1. **Descomprime** el zip donde quieras, en una ruta corta (por ejemplo `D:\Garuda01`). Queda una carpeta
   `Garuda01` con `AC6 Vulkan.exe`, `herramientas-compilador` y `LEEME.txt`.
2. **Abre `AC6 Vulkan.exe`.** La primera vez busca tu ISO y, si no la encuentra, te pide elegirla.
3. **Idioma.** Al principio es el de Windows. En la versión zip, en español se usa el texto en español de España
   que trae la ISO. Se cambia en el launcher (**Juego > Idioma del juego**) o en el menú **F4**.

## 4. Primer arranque: compilar el juego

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

## 5. Jugar

- Pulsa **JUGAR** en el launcher.
- Pestañas del launcher: **Juego** (idioma, versión, compilar, accesos directos), **Gráficos** (resolución interna,
  reescalado FSR 3.1 / DLSS / XeSS / NIS, generación de cuadros), **Pantalla**, **Controles** (mando o teclado y
  ratón) y **Mods**. Los mods vienen apagados, salvo las texturas HD. Hay munición extra y créditos de la campaña
  (0 = los del juego).
- Dentro del juego: **F4** abre los ajustes, **F3** muestra los FPS y **F11** cambia a pantalla completa.
- Las partidas se guardan en `Documentos\ac6recomp`.

## 6. Actualizar y desinstalar

- **Actualizar**: instala el setup nuevo en la misma carpeta (o descomprime el zip nuevo encima). Se conservan el
  juego y la configuración. Si la versión nueva cambia el código, el launcher propone volver a compilar.
- **Desinstalar (setup)**: *Configuración > Aplicaciones > Garuda Vulkan - Ace Combat 6*, o `Desinstalar.exe` en la
  carpeta o en el menú Inicio. Borra el juego compilado y lo generado desde tu ISO. **Tus partidas y la ISO no se
  tocan.**
- **Desinstalar (zip)**: borra la carpeta.

## 7. Problemas frecuentes

| Problema | Qué hacer |
|---|---|
| SmartScreen no deja abrirlo | «Más información» → «Ejecutar de todas formas» |
| «Ese archivo no es una ISO de Ace Combat 6» | Usa la ISO de Xbox 360 de EE. UU., no una de otra región ni un archivo comprimido |
| «Elige una ruta más corta» | Instala en algo como `D:\Juegos\AC6` |
| Falta espacio | Libera ~9 GB para la primera compilación |
| El juego no abre o va mal | Actualiza el controlador de la tarjeta; comprueba que tu procesador tenga AVX2 |
| Falla la compilación | Mira `juego\registro-compilacion\` y repite con **Juego > Compilar e instalar para esta PC** |

---

# Installing Garuda01 (Ace Combat 6 · Vulkan)

Garuda01 is an unofficial PC port of **Ace Combat 6: Fires of Liberation** with its own Vulkan engine. **It contains
no game data**: you need your own Xbox 360 ISO. The game is compiled on your PC the first time, **with no internet**:
the free compiler and every tool come in the download.

## 1. Requirements

| | |
|---|---|
| OS | 64-bit Windows 10 or 11 |
| CPU | With **AVX2** (Intel Core 4th gen or newer, AMD Ryzen or newer) |
| GPU | **Vulkan 1.2** capable, with an up-to-date driver |
| Disk | **~9 GB free** during the first build; ~1.5 GB afterwards |
| Game | Your **US** *Ace Combat 6: Fires of Liberation* ISO (Xbox 360). European and Japanese ISOs do not work |
| Internet | **Not needed** (no Visual Studio, nothing else to install) |

## 2. Download

[Releases](https://github.com/marcoscd2203/Garuda01/releases/latest) has two options with the same contents:

- **`Garuda-Vulkan-Setup-<date>-sin-datos.exe`**: installer (recommended).
- **`Garuda-Vulkan-<date>-portable-sin-datos.zip`**: portable version, no installation.

Both can be copied to a USB stick or external drive and installed on an offline PC.

> The program is unsigned, so Windows SmartScreen may warn you. Click **"More info" → "Run anyway"**.

## 3a. Using the installer

1. **Run the setup.**
2. **Language.** Pick English or Spanish. It applies to the installer, the launcher, the F4 menu and the game:
   - **English**: the ISO's English text.
   - **Spanish**: an original neutral-Spanish translation, generated from your ISO at build time.
3. **ISO.** The installer searches Downloads, the Desktop, Documents and each drive's root. If it doesn't find it,
   click **"Choose…"**. It checks that the file is an Ace Combat 6 ISO. **The ISO is never copied or modified**: the
   game reads it where it is, so don't delete or move it.
4. **Folder.** Default: `<drive with most space>:\Games\Ace Combat 6 Vulkan`. Use a **short path** to an empty
   folder (e.g. `D:\Games\AC6`). If you pick a folder where it's already installed, the launcher is updated and the
   game and settings are kept.
5. **Options.** You can add a desktop shortcut and a Start menu shortcut (with the HD icon), and open the launcher
   when the setup finishes.
6. **Install.** It copies the launcher and the build tools (~400 MB) and registers itself in *Settings > Apps*.

## 3b. Using the zip (portable)

1. **Unzip** it anywhere, on a short path (e.g. `D:\Garuda01`). You get a `Garuda01` folder with `AC6 Vulkan.exe`,
   `herramientas-compilador` and `LEEME.txt`.
2. **Run `AC6 Vulkan.exe`.** The first time it looks for your ISO and asks you to pick it if it can't find it.
3. **Language.** At first it follows Windows. Change it in the launcher (**Game > Game language**) or in the
   **F4** menu.

## 4. First run: building the game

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

## 5. Playing

- Click **PLAY** in the launcher.
- Launcher tabs: **Game** (language, version, build, shortcuts), **Graphics** (internal resolution, FSR 3.1 / DLSS /
  XeSS / NIS upscaling, frame generation), **Display**, **Controls** (gamepad or keyboard and mouse) and **Mods**.
  Mods are off by default except HD textures. There are extra-ammo options and campaign credits (0 = vanilla).
- In game: **F4** opens the settings, **F3** shows the FPS and **F11** toggles fullscreen.
- Saves go to `Documents\ac6recomp`.

## 6. Updating and uninstalling

- **Update**: install the new setup into the same folder (or unzip the new zip over the old one). The game and
  settings are kept. If the new version changes the code, the launcher offers to rebuild.
- **Uninstall (setup)**: *Settings > Apps > Garuda Vulkan - Ace Combat 6*, or `Desinstalar.exe` in the folder or the
  Start menu. It deletes the compiled game and what was generated from your ISO. **Your saves and the ISO are left
  untouched.**
- **Uninstall (zip)**: delete the folder.

## 7. Troubleshooting

| Problem | What to do |
|---|---|
| SmartScreen blocks it | "More info" → "Run anyway" |
| "That file is not an Ace Combat 6 ISO" | Use the US Xbox 360 ISO, not another region or a compressed archive |
| "Choose a shorter path" | Install somewhere like `D:\Games\AC6` |
| Not enough space | Free ~9 GB for the first build |
| The game won't start or runs badly | Update your GPU driver; check that your CPU supports AVX2 |
| The build fails | Check `juego\registro-compilacion\` and retry with **Game > Build and install for this PC** |
