# Traspaso del proyecto AC6Recomp (port Vulkan de Ace Combat 6)

Estado al **14/12/2026, 08:00**. Documento para seguir el trabajo desde otra cuenta u otra sesión de Claude sin
perder nada. Léelo entero antes de tocar algo; después, `PENDIENTES.md` (estado detallado y plan) y
`RESUMEN.md` (historia con fechas, la más nueva arriba).

## 1. Qué es

Port recompilado de *Ace Combat 6: Fires of Liberation* (Xbox 360) a PC (Windows) con ReXGlue y un **motor
Vulkan propio** (sin D3D12), composición final con FSR 3.1 / DLSS / XeSS y generación de cuadros, launcher
propio (`AC6 Vulkan.exe`) e instalador sin datos del juego («Ace Combat 6 Port Setup.exe»). Todo el contenido
(texturas HD, traducción al español neutro, shaders, aviones adicionales) se genera desde la ISO del jugador.

## 2. Dónde está cada cosa

| Qué | Dónde |
|---|---|
| Proyecto | `E:\AC6\AC6Recomp-vulkan` (repo git, rama **`proyecto`**: herramientas, documentos, notas) |
| Código del port | `E:\AC6\AC6Recomp-vulkan\Source` (repo git, rama **`vulkan-propio`**) |
| GitHub | `https://github.com/marcoscd2203/Garuda01` (público): ramas `proyecto` y `vulkan-propio`, `proyecto` al día el 14/12; código del Harrier subido el 14/12 (hasta `acea2d8a`); el renglón 16 del hangar (`77c76802`) está solo en local, falta permiso |
| Instalación de prueba | `E:\AC6\Garuda-Vulkan\juego` (port instalado `A780C920A131`); launcher `E:\AC6\Garuda-Vulkan\AC6 Vulkan.exe` |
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
- **No subir nada a GitHub sin que el usuario lo diga.**
- Pruebas: con `herramientas\probar.ps1`, **minimizadas y sin sonido** (desde el 13/12), pocas y cortas,
  partidas temporales, el juego solo ve el mando virtual del guion. **Saltar intro** activado por defecto
  (`ac6_skip_intro = true` en probar.ps1, desde el 14/12). `-FueraDePantalla` cuando hacen falta capturas.
  Varios `-Extra`: `& probar.ps1 -Extra @('--a=1','--b=2')`, sin espacios dentro de cada valor.
- Sin cheats, sin basura (el compilador del launcher borra todo lo que no hace falta para jugar). Limpieza
  de carpeta: `herramientas\limpiar.ps1` (primero sin parámetros, luego `-Borrar`).
- El launcher/setup compila con **llvm-mingw**: nada de internos de la STL de Microsoft.
- Instalador: `crear-setup.ps1 -Nombre 'Ace Combat 6 Port Setup' -Zip`; en `instaladores\` solo el setup y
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
  - cabina propia, ventilador, tren y mandos animados, sonido de motor propio (`cabina_propia.py`, `motor_propio.py`);
  - ocho pinturas propias (`textura_propia.py`, `calcas.py`; nombres en la receta), también en misión;
  - estadísticas de PW en la receta (`estadisticas_pw`), aplicadas a los parámetros del F-16C de AC6;
  - tres especiales (XMA4, XAGM, UGBL; dos por misión, selector en vuelo con L3 + cruceta), modo VTOL con
    toberas giratorias (LT + L3 / H), llamas, nombre y textos en el hangar;
  - jugable y probado en FREE MISSION (14/12, `prueba-20261214-035656`).
  - Código del port: `Source\src\ac6_aircraft16.cpp` (avión 16, hangar, textos, especiales, VTOL) y
    `Source\src\ac6_aircraft_mods.cpp` (sirve el paquete sin tocar el disco).

## 6. Lo último que se hizo (14/12/2026)

- **Harrier terminado** e instalado, con setup y zip nuevos (detalle en PENDIENTES, primera sección). Datos que costó
  averiguar y sirven para el próximo avión:
  - materiales del exterior: tabla MATE de cada pintura, hijo (0,1), no los del NDXR;
  - pinturas 0-2: recurso 346+4·avión+1+p; 3 en adelante: 923+32·avión+p (vía de contenido descargable);
  - ficha de texto del avión: hijo 1 «ACC» de cada pintura (`ficha.py`);
  - lista del hangar: menú «SWG» del recurso 227, 15 renglones fijos; el 16 se añade en memoria (`AddMenuRow`). Cada avión
    nuevo necesita su renglón (formato en PENDIENTES, primera sección);
  - tren: actor+10108; sonido: banco nub en el hijo 7 del modelo (`sonido.py`);
  - velocidad de fm+1320 en km/h; el HUD la enseña en nudos.
- Pruebas: `vuelo-vtol.ps1` y `--ac6_pad_hangar_paint=N`; los pasos con `!` solo cuentan en vuelo; en pista, RB acelera.

## 7. Qué sigue

- Que el usuario juegue y opine, sobre todo del **sonido** (nadie lo ha oído en el juego).
- Más aviones para el mismo mod: el usuario tiene ideas y las dirá.
- Menores: mipmaps de las texturas del paquete. Los rótulos de la cabina y la silueta de daños del HUD quedaron hechos el
  14/12 a las 11:30 (paquete `60a8be9a5315`), junto con un error de 32 bytes que desordenaba todas las texturas escritas.

Otros pendientes generales del port: ver el resto de `PENDIENTES.md`.

## 8. Memoria de Claude

Copia de la memoria del proyecto en `documentos\memoria-claude\` (índice `MEMORY.md`). En una cuenta nueva
en este mismo PC la memoria sigue en `C:\Users\MARCOS\.claude\projects\E--AC6\memory\`; si no aparece, copiar
esa carpeta desde `documentos\memoria-claude\`.
