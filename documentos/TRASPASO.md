# Traspaso del proyecto AC6Recomp (port Vulkan de Ace Combat 6)

Estado al **14/12/2026, 04:44** (commit `7974c6f1` de `proyecto`; port `555857b7` de `vulkan-propio`). Documento para seguir el trabajo desde otra cuenta u otra sesión de Claude sin
perder nada. Léelo entero antes de tocar algo; después, `PENDIENTES.md` (estado detallado y plan) y
`RESUMEN.md` (historia con fechas, la más nueva arriba).

## 1. Qué es

Port recompilado de *Ace Combat 6: Fires of Liberation* (Xbox 360) a PC (Windows) con ReXGlue y un **motor
Vulkan propio** (sin D3D12), composición final con FSR 3.1 / DLSS / XeSS y generación de cuadros, launcher
propio (se compila como `AC6 Vulkan.exe` y se instala como **`Garuda01.exe`**) e instalador sin datos del juego
(`Garuda01-Setup-<fecha>-sin-datos.exe` y `Garuda01-<fecha>-portable-sin-datos.zip` en las versiones públicas;
«Ace Combat 6 Port Setup.exe» solo cuando se pasa `-Nombre`). Todo el contenido
(texturas HD, traducción al español neutro, shaders, aviones adicionales) se genera desde la ISO del jugador.

## 2. Dónde está cada cosa

| Qué | Dónde |
|---|---|
| Proyecto | `E:\AC6\AC6Recomp-vulkan` (repo git, rama **`proyecto`**: herramientas, documentos, notas) |
| Código del port | `E:\AC6\AC6Recomp-vulkan\Source` (repo git, rama **`vulkan-propio`**) |
| GitHub | `https://github.com/marcoscd2203/Garuda01` (público): ramas `proyecto` y `vulkan-propio`, al día el 14/12 04:44 en `proyecto`; en `vulkan-propio` falta subir lo que haya en local después de `555857b7` (p. ej. `--ac6_pad_hangar_weapons`) |
| Instalación de prueba | `E:\AC6\Garuda-Vulkan\juego` (port instalado `8FEE81F4B561`); launcher `E:\AC6\Garuda-Vulkan\AC6 Vulkan.exe` |
| Instaladores | `E:\AC6\instaladores` (solo «Ace Combat 6 Port Setup.exe» y el zip más reciente) |
| Mod de aviones (pruebas) | `E:\AC6\mods-locales\aviones-adicionales\aviones.pak` y `E:\AC6\Garuda-Vulkan\juego\mods\aviones-adicionales\aviones.pak` |
| Python del proyecto | `E:\AC6\AC6Recomp-vulkan\herramientas-compilador\python\python.exe` |
| Blender | 5.3.1 de la Microsoft Store; se lanza con `%LOCALAPPDATA%\Microsoft\WindowsApps\blender-launcher.exe -b ...` |
| Project Wingman (solo referencia local) | `F:\STEAM\steamapps\common\Project Wingman` — **nunca** copiar sus archivos al repo, setup, zip ni GitHub |
| Partidas del usuario | `D:\Documentos\ac6recomp` — **nunca escribir ahí** |
| Historial de conversaciones | `respaldo-conversacion\conversacion-*.jsonl` (fuera de git; la última: `conversacion-01a3f44d.jsonl`) |
| Memoria de Claude | `C:\Users\MARCOS\.claude\projects\E--AC6\memory\` y copia en `documentos\memoria-claude\` (esta carpeta) |

Ya no existen: `E:\AC6\AC6Recomp` (no instalar ahí) ni `AC6Recomp-desarrollo` (port D3D12, borrado el 09/12;
historial en `respaldos\desarrollo-*-20261209.bundle`).

## 3. Reglas de trabajo (del usuario, obligatorias)

- Chat y todo texto al usuario **en español**.
- Al empezar cada sesión: comprobar y contar en pocas líneas las conexiones local, GitHub (`gh auth status`,
  commits sin subir en las dos ramas) y nube (Remote Control encendido). Hay un hook que corre
  `herramientas\comprobar-conexiones.ps1`.
- Tras cada cambio del port: compilar con `herramientas\compilar.ps1` (desde PowerShell con
  `pwsh -NoProfile -File ...`; desde bash falla), verificar en segundo plano e instalar con
  `herramientas\instalar.ps1` en `E:\AC6\Garuda-Vulkan\juego`.
- **Al terminar cada trabajo, sin que lo pida:** actualizar `PENDIENTES.md` y la entrada con fecha de
  `RESUMEN.md`, commit en la rama `proyecto` (`Co-Authored-By: Claude …`), `herramientas\respaldar.ps1`
  (copia conversación, PENDIENTES, RESUMEN y memoria a `respaldo-conversacion`).
- **GitHub:** desde el 14/12 (madrugada) el usuario pidió tener los registros (PENDIENTES, RESUMEN, TRASPASO,
  memoria) al día **en local y en GitHub** mientras se trabaja en el Harrier. Para el resto, no subir nada sin
  que el usuario lo diga.
- Pruebas: con `herramientas\probar.ps1`, **minimizadas y sin sonido** (desde el 13/12), pocas y cortas,
  partidas temporales, el juego solo ve el mando virtual del guion. **Saltar intro** activado por defecto
  (`ac6_skip_intro = true` en probar.ps1, desde el 14/12). `-FueraDePantalla` cuando hacen falta capturas.
  Varios `-Extra`: `& probar.ps1 -Extra @('--a=1','--b=2')`, sin espacios dentro de cada valor.
- Sin cheats, sin basura (el compilador del launcher borra todo lo que no hace falta para jugar). Limpieza
  de carpeta: `herramientas\limpiar.ps1` (primero sin parámetros, luego `-Borrar`).
- El launcher/setup compila con **llvm-mingw**: nada de internos de la STL de Microsoft.
- Instalador: `Source\packaging\ac6\setup\crear-setup.ps1 -Nombre 'Ace Combat 6 Port Setup' -Zip` (sin `-Nombre`
  sale `Garuda01-Setup-<fecha>-<sufijo>.exe`, el nombre de las versiones públicas); en `instaladores\` solo el setup y
  el zip más reciente.
- Atajos o soluciones provisionales: decirlo siempre. Solo detener procesos propios. `Garuda01.exe`
  (`C:\Garuda01`) es del usuario: no tocarlo. No borrar `E:\T`.

## 4. Comandos de uso diario

```powershell
pwsh -NoProfile -File E:/AC6/AC6Recomp-vulkan/herramientas/compilar.ps1
pwsh -NoProfile -File E:/AC6/AC6Recomp-vulkan/herramientas/instalar.ps1
& E:/AC6/AC6Recomp-vulkan/herramientas/probar.ps1 -Mision 1 -HastaVuelo 120 -Segundos 300 -Minimizada
& E:/AC6/AC6Recomp-vulkan/herramientas/vuelo-avion.ps1 -Pasos 7 -Segundos 170 -FueraDePantalla   # Harrier (7 = avión 16)
& E:/AC6/AC6Recomp-vulkan/herramientas/vuelo-vtol.ps1
pwsh -NoProfile -File E:/AC6/AC6Recomp-vulkan/herramientas/respaldar.ps1
```

Mod de aviones (desde `herramientas\aviones-adicionales`, con `PYTHONPATH="../modelos;../traduccion"`):

```
python -X utf8 construir.py --salida <carpeta>/aviones.pak --vista <carpeta>/vista
python -X utf8 vista_blender.py <carpeta>          # vistas renderizadas en Blender + escena.blend
python -X utf8 textura_propia.py <carpeta>         # PNG de las pinturas
```

Cierres del juego: informe `registros\<prueba>\crash-*.txt`; traducir la pila con
`Source\tools\symbolize_crash.py <crash.txt>`.

## 5. Qué funciona (resumen; detalle y fechas en RESUMEN.md)

- **Motor:** Vulkan propio completo (sin D3D12), composición final con FSR 3.1, DLSS, XeSS y generación de
  cuadros, HDR10, campo de visión ajustable, cinemáticas y videos a 60 FPS sincronizados con la voz,
  precarga de shaders/pipelines (pack y caché inicial), pantalla de preparación al iniciar, guardado y
  reintento rápidos, sin tirones conocidos en las misiones probadas.
- **Contenido desde la ISO:** texturas HD (Real-ESRGAN), traducción propia al español neutro, shaders del disco
  para el traductor (`herramientas\contenido\generar.py`).
- **Launcher y setup:** compilación incremental para el procesador del jugador, búsqueda de la ISO,
  integración con Steam, menú F4 dentro del juego con el aspecto de AC6 y sincronizado con el launcher,
  iconos de botones elegibles (Automático, Xbox 360, Xbox Series, PlayStation, Switch), mandos SDL.
  Quitados: cheats, «Fin cierra el juego» y la sección de Project Wingman.
- **Mod de estabilidad de vuelo** (`ac6_flight_stability`): F-2A k 0,10 y CFA-44 k 0,04.
- **Mod «Aviones adicionales»** (un solo paquete `aviones.pak` para todos los aviones que se agreguen; una receta
  por avión en `herramientas\aviones-adicionales\recetas`; cada avión en filas nuevas de DATA, 926+, sin pisar
  a otro): **AV-8B Harrier II** como 16.º avión del hangar:
  - modelo **propio** por código (`modelo_propio.py`, medidas públicas del AV-8B, densidad original), montado
    en los objetos móviles de AC6 (`harrier.py`, `animaciones.py`, `piezas.py`, `mecanica.py`);
  - tres pinturas propias con el diseño de los skins de PW (`textura_propia.py`: garuda, pw gris, blanco);
  - estadísticas de PW en la receta (`estadisticas_pw`), aplicadas a los parámetros del F-16C de AC6;
  - tres especiales (XMA4, XAGM, UGBL; dos por misión, selector en vuelo con L3 + cruceta), modo VTOL con
    toberas giratorias (LT + L3 / H), llamas, nombre y textos en el hangar;
  - jugable y probado en FREE MISSION (14/12, `prueba-20261214-035656`);
  - **en curso (sin instalar):** cabina propia (`cabina_propia.py`) y detalles exteriores con texturas a 4096,
    ver sección 6.
  - Código del port: `Source\src\ac6_aircraft16.cpp` (avión 16, hangar, textos, especiales, VTOL) y
    `Source\src\ac6_aircraft_mods.cpp` (sirve el paquete sin tocar el disco).

## 6. Lo último que se hizo (14/12/2026)

- Arreglado el **cierre al arrancar con el mod de aviones**: los textos propios iban a memoria por debajo del
  bloque de textos y el juego leía fuera de su memoria; ahora `TextAlloc` reserva en la vista física
  0xE0000000 (commit `555857b7`, instalado `8FEE81F4B561`).
- `herramientas\modelos\ndxr_escribir.py` escribe índices en **tiras largas** (hasta 65 535 índices por polígono).
- `vista_blender.py` + `blender_escena.py`: revisión del avión en Blender.
- Pruebas sin intro y guiones de menú adelantados 24 s.

Desde las 04:20 (commit `7974c6f1`, **en curso, nada instalado todavía**):

- **Cabina propia** (paso A): `herramientas\aviones-adicionales\cabina_propia.py` (puesto, dos MFD, cúpula,
  atlas de 2048), enganchada en `construir.py` y en `vista_blender.py` (vistas `piloto*`). Probada en vuelo con
  R3 (`prueba-20261214-043924`): forma y HUD bien, pero **sale demasiado oscura** en el juego.
- **Exterior** (paso C): morro y cola nuevos, LERX, rieles, marco de la cúpula, toma dorsal, aletas, antenas;
  texturas a 4096 con paneles, compuertas de las tomas, chapa térmica y rótulos. **Visto solo en Blender**.
- **Fallo abierto en WEAPON SELECT:** el Harrier muestra en el suelo la sombra de las cuatro armas pero no las
  armas, y salen nombre, descripción, icono y dibujo del F-2A (LASM, QAAM, XMA4); estadísticas y cuentas sí son
  del Harrier. El F-16C enseña las suyas bien. Mientras carga, la ficha del avión dice «Viper Zero».
- **Herramientas de prueba nuevas:** `--ac6_pad_hangar_weapons=N` (N segundos en cada especial; en el port
  local, no está en GitHub en `555857b7`) y `vuelo-avion.ps1 -Mas` (pasos extra, p. ej. `'!126s:RS*0.2s'`) y
  `-Capturas`.

## 7. Qué sigue (plan guardado; detalle completo en PENDIENTES.md, «PLAN FINAL GUARDADO»)

El usuario quiere el Harrier **terminado cuanto antes** y **capturas de Blender de cada avance**:

- A. Cabina propia de primera persona: **hecha la geometría**; falta corregir que sale demasiado oscura en el
  juego e instalarla.
- B. Paquete, prueba en juego de la vista de cabina, instalar.
- C. Detalles exteriores y texturas HD: **empezados**, vistos en Blender; falta llevarlos al juego.
- Nuevo: arreglar WEAPON SELECT (armas invisibles, datos del F-2A y «Viper Zero»).
- D. VTOL, despegue en pista, modelo de vuelo y sonido propio.
- E. Textos del hangar (armas XMA4, XAGM y UGBL), setup y zip nuevos.

Otros pendientes generales del port: ver el resto de `PENDIENTES.md`.

## 8. Memoria de Claude

Copia de la memoria del proyecto en `documentos\memoria-claude\` (índice `MEMORY.md`). En una cuenta nueva
en este mismo PC la memoria sigue en `C:\Users\MARCOS\.claude\projects\E--AC6\memory\`; si no aparece, copiar
esa carpeta desde `documentos\memoria-claude\`.
