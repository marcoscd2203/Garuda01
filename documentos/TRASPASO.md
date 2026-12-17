# Traspaso del proyecto AC6Recomp (port Vulkan de Ace Combat 6)

Estado al **16/12/2026, 20:05**. Documento para seguir el trabajo desde otra cuenta u otra sesión de Claude sin
perder nada. Léelo entero antes de tocar algo; después, `PENDIENTES.md` (estado detallado y plan) y
`RESUMEN.md` (historia con fechas, la más nueva arriba).

## 0. ÚLTIMO (17/12/2026, madrugada): VTOL helicóptero, íconos por arma, acompasado y motor más liviano

Instalado `68112B76FB52` (`vulkan-propio` `add5831b`, `proyecto` `80d5a122`; sin subir a GitHub). Verificados en vuelo
el VTOL tipo helicóptero, los íconos del indicador por arma (todos los aviones del mod) y la presentación acompasada
con el monitor (0 refrescos repetidos). Esperas del kernel sin memoria dinámica. Modo rendimiento (sin tocar la imagen,
decisión del usuario): en disco mecánico arranca sin esperar la lectura del disco (2,2 s hasta «Pulsa Start») y el
comprobador en segundo plano repasa menos lo que no cambia. Pruebas: guion por pantallas del menú
(`herramientas/guion-menus.ps1`, autotest `@pantalla`/`!+t`) y, con `-Rendimiento`, las cifras de la página Rendimiento
del F4 en `menu-rendimiento.csv` (el usuario pide medir siempre con ellas). Detalle en PENDIENTES.md (17/12).

## 0. Anterior (16/12/2026, 20:05): las dos especiales a la vista en los pilones

- `src/ac6_aircraft16.cpp`, «La otra especial a la vista»: ganchos de `8209E180` y `822247F0` que dibujan la especial
  sin montar con su modelo del actor (`actor+6480+288·casilla`) en sus pilones. Harrier y S/MTD comprobados con BACK.
  Falta comprobar en vuelo que se esconden las disparadas de la casilla sin montar.
- VTOL medido con atrás 25 y lados 30 m/s. El DLC no trae aviones nuevos: las 15 siluetas HD cubren todos.
- Subido a GitHub (autorizado por el usuario, 16/12 20:30): `proyecto` `f781e5a0`, `vulkan-propio` `e748fe03`.
  Setup y zip rehechos (16/12 20:40): `Ace Combat 6 Port Setup.exe` y `Garuda01-20261216-portable-sin-datos.zip`.

## 0x. (16/12/2026, 14:15): apertura remasterizada y siluetas HD

- Apertura HD: `src/ac6_movie_hd.cpp` (volcado, codificación y reproducción), `herramientas/remaster/video.py`, paso
  `videos` de `generar.py`. MP4 en `remaster/videos/<posición en moviepack.bin>.mp4` (apertura `09D07800`).
- Siluetas del HUD de los 15 aviones del juego en `receta-texturas.json` (entradas 346-402, hijo 5).
- VTOL: atrás 25 m/s y lados 30 m/s. Guion de `vuelo-vtol.ps1` con los mandos actuales.
- Armas fijas en los pilones: el juego solo dibuja las de la casilla montada (ver PENDIENTES, 14:45); resuelto a
  las 20:05 sin tocar el modelo.

## 0y. (16/12/2026, 06:40): HUD nítido

- Silueta HD de los aviones del mod: imagen dinámica por contenido (`remaster::SetDynamic` / `FindDynamic`,
  `DrawStores`, `silueta_hud.con_hd`). Letras e indicadores del HUD en el remaster (`receta-texturas.json`).
- Calor al ralentí: imposible con los efectos del juego; haría falta un pase de distorsión en el renderer.
- Siguiente: adornos de armas fijos en los pilones (lo último del plan). Detalle en `PENDIENTES.md`.

## 0z. (16/12/2026, 05:15): toberas del S/MTD arregladas

- Toberas: `f15mtd.TABLA_TOBERA` + `animaciones.reordenar_hijos` + `Vectoring` (canales 7/8 izquierda, 11/12 derecha
  en escala 0..1). Detalle en `PENDIENTES.md` (16/12 05:15).
- Orden pedido por el usuario: resto del plan primero (canards, maniobrabilidad, AC7, ralentí y llama, indicador,
  HUD nítido); los adornos de armas al final.

## 0a. (16/12/2026, 04:10): pulido de armas y del S/MTD en curso

- Plan de trabajo: `documentos/PLAN-SMTD-PULIDO.md` (pedidos del usuario del 16/12, un punto por vez). Estado
  detallado en `PENDIENTES.md` (entrada 16/12 04:10).
- Hecho: regla de carga por papel (`Loadout::points`), silueta por tipo, NASA ACTIVE del DLC (`dlc.py`).
- Siguiente: indicador del juego junto a la silueta, especiales fijas al cambiar con BACK, HUD nítido, estudio del
  S/MTD de AC7 (solo referencia), toberas, canards y maniobrabilidad.

## 0b. Anterior (16/12/2026, 01:00): F-15 S/MTD casi terminado

`struct Loadout` por invitado en `src/ac6_aircraft16.cpp`, con dos cosas más:
- contadores propios (ranura + 1252, gancho 822CC520, líneas «e» de `avion17.txt`);
- tabla de efectos propia del S/MTD.

En `src/ac6_harrier_fx.cpp`:
- `Vectoring`: canales 7/8 de los flaps, 11/12 de su resplandor y 9 de los canards;
- motor al ralentí (`g_idle`);
- color del penacho (`PlumeDef`).

La tabla de nombres de hueso a canal del juego está en 0x82671418. El modelo (`f15mtd.py`) renombra huesos
(`NOMBRES_TOBERA`) y monta los canards en `nzln20`. Hay 7 pinturas (`pinturas_smtd.py`).

Las «letras cambiadas» de las capturas son la animación de texto del juego (se fijan de izquierda a derecha), no un
fallo: no buscarlo otra vez. Falta la cinemática con el S/MTD.

## 0. Anterior (15/12/2026, 21:35): F-15 S/MTD como avión 17

`src/ac6_aircraft16.cpp` admite varios aviones invitados (`struct Guest`, `kKinds[]`, `Use`): Harrier = menú 15
(anfitrión F-2A), S/MTD = menú 16 (anfitrión F-15E). Paquete AC6AV002 con la lista de aviones (`construir.py` +
`recetas/f15mtd.json`). Prueba: `vuelo-avion.ps1 -Pasos 8` (S/MTD), `-Pasos 7` (Harrier). Instalado `8FABD18B…` con el
paquete de dos aviones. Falta: especiales propias, contadores propios, animaciones, postquemador en la boca, setup.
Detalle en `PENDIENTES.md` (21:35).

## 0. Anterior (15/12/2026, 21:00): destellos y postquemador

`ac6_destellos_luces` (×2 sobre def+12/+16 de los generadores tipo 5) y `ac6_postquemador_nucleo` (copia interior de
cada llama + titileo) en `src/ac6_harrier_fx.cpp`; `--ac6_fx_log` registra los generadores. Instalado `046F974A…`.
Siguiente: fase 4 del S/MTD. Detalle en `PENDIENTES.md` (21:00).

## 0. Anterior (15/12/2026, 20:45): F-15 S/MTD, Garuda, toberas y piloto de crucero

Pintura Garuda (la del F-15E) en el primer hueco; toberas rehechas con las fotos del usuario (metal oscuro, juntas,
rejilla en cuadrícula, cola de castor); `ac6_autotest_crucero` y `vuelo-avion.ps1 -Crucero/-Pintura/-Maniobras`.
Instalado `A8D5B5BC…`. Faltan destellos de luces y postquemador detallado; después, fase 4 (avión 17 en el código).
Detalle en `PENDIENTES.md` (20:45).

## 0. Anterior (15/12/2026, 17:50): F-15 S/MTD, fase 2 (pinturas)

Tres pinturas propias (`pinturas_smtd.py`: S/MTD gris, NASA ACTIVE, nocturna) en el paquete de pruebas. Siguiente:
fase 4, el avión 17 en `ac6_aircraft16.cpp` (varios invitados). Detalle en `PENDIENTES.md` (17:50).

## 0. Anterior (15/12/2026, 17:35): F-15 S/MTD, rejillas iluminadas y estadísticas de PW

Rejillas que se iluminan al acelerar (hueso hijo del flap con animación propia), toberas con la pintura del avión,
reflejo leve (mapa de brillo de las pinturas) y estadísticas adaptadas al juego (`AJUSTE_SMTD`: PW y avión real, 17:40). Sin hacer: destellos de
las luces de los aviones (no es el VS 9081DE69) y postquemador más detallado. Detalle en `PENDIENTES.md` (17:35).

## 0. Anterior (15/12/2026, 14:55): F-15 S/MTD, fuego por las rejillas

Fuego del postquemador por las rejillas de la reversa (solo a toda potencia). Instalado `5021B220…` (volcado de la
tabla de efectos con `--ac6_aircraft16_log`). Siguiente: pinturas y el avión 17 en el código. Detalle en
`PENDIENTES.md` (14:55).

## 0. Anterior (15/12/2026, 14:35): F-15 S/MTD, fase 1 casi terminada

`f15mtd.py --prueba-en-hueco` hace el exterior completo del S/MTD sobre el F-15E: canards y toberas 2D medidos en
la guía del usuario, con la pintura del avión, flaps móviles en los pétalos (cerrados en ralentí, abiertos a toda
potencia), sombra, vista de cabina y silueta del HUD. Repertorio decidido: QAAM, XMA6, FAEB y GPB. Siguiente:
pinturas y el avión 17 en el código (`ac6_aircraft16.cpp` a varios invitados). Detalle en `PENDIENTES.md` (14:35).

## 0. Anterior (15/12/2026, 13:55): F-15 S/MTD en marcha

Plan completo en `documentos/PLAN-F15MTD.md` (seis fases; anfitrión F-15E; cuatro decisiones del usuario con
propuesta por defecto). Fase 1 empezada: `f15mtd.py --prueba-en-hueco` ya pone el exterior del S/MTD en el juego
(encima del F-15E, solo pruebas). Siguiente: tanques conformados, lejano, sombra y silueta; después, pinturas y el
código del avión 17.

## 0. Anterior (15/12/2026, 13:20): icono UGB, pasada baja, tirón del vuelo

Icono de la UGB resuelto; `probar.ps1 -Mision` corregido (no entraba en la misión pedida desde el 14/12: repetir el
recorrido de rendimiento); piloto de pasada baja `--ac6_autotest_low_pass=1500` (el acelerador es RB); reservas de
memoria de vídeo con bloques fijos de 256 MB. Queda: el cuadro de ~250 ms al empezar a volar en la misión 4 (texturas
nuevas + un draw de 131 ms), ruedas de los apoyos de ala sin giro y el F-15 S/MTD (avión 17, `f15mtd.py`, sin
integrar). Detalle en `PENDIENTES.md` (entrada de las 13:20). Instalado `F3BF15EA…`; setup y zip de las 04:48.

## 0. Anterior (15/12/2026, 08:25): plan de mejoras en curso

Plan completo del usuario en `documentos/PLAN-MEJORAS-20261215.md` (Harrier A1-A7, F-15 MTD como avión 17,
texturas, rendimiento como prioridad, otros errores). Hecho e instalado: compuertas y ruedas recogidas de los apoyos de
ala, tomas más angostas, piloto de serie, F-2A del hangar con números propios (compañero con el Harrier), opciones de
texturas simplificadas y recorrido de rendimiento por las 15 misiones. Estado y lo que falta en `PENDIENTES.md`
(entrada de las 08:25). El setup y el zip son todavía los de las 04:48.

## 0. Anterior (15/12/2026, 04:48): setup y zip rehechos

Instalador y zip de `E:\AC6\instaladores` regenerados con el código `e658f5eb`: ya llevan la sexta vuelta del Harrier y
el aterrizaje en VTOL. Las dos ramas subidas a GitHub el 15/12 (autorizado por el usuario).

## 0. Anterior (15/12/2026, 04:30): aterrizaje en VTOL fuera de la pista sin daño

Los contactos con el suelo del avión del jugador (`rex_sub_82233208`) piden el daño con el bit 1 de actor+548 (cantidad
en +556): casco contra el terreno (`8222FC00` -> `82227100`) y aterrizaje con el tren fuera de una pista (`8222EB88`,
daño entero o roce por paso). En VTOL el port anula esa petición (`ac6::vtol::AfterContacts`, llamado desde el gancho
de `82233208` en `ac6_fps_physics_fix.cpp`) y el avión se apoya donde tocó; con RB despega. Probado en la misión 1
sobre la ciudad (`prueba-20261215-041504` y `-042023`; antes de los 112 s de vuelo debajo está el mar). Instalado
(`5358B39A75E5`), commits `e658f5eb` (`vulkan-propio`) y `72eda896` (`proyecto`), sin subir a GitHub. **Por decidir
con el usuario:** si en el mar también puede posarse (sin probar; hoy no se distingue el material). Siguen pendientes
el icono de la UGB y la vista previa de la carga en el hangar.

## 0. Anterior (15/12/2026, 03:55): sexta vuelta del Harrier instalada

WEAPON SELECT en dos pasos (el primero lo filtra el port en el mando: `PadHangar`; la misma dos veces = sola), carga
fija en los pilones según el hangar (`ArrangeSkeleton` reescribe los grupos `swp1-4` del esqueleto al cargar el
modelo), silueta del HUD con la carga (`DrawStores`), VTOL con un toque de L3 y sin entrada automática. Faltan el
icono de la UGB, aterrizar en el terreno sin daño (hecho a las 04:30) y la vista previa en el hangar: ver `PENDIENTES.md` (03:55).
Pruebas: `--ac6_pad_hangar_weapons=3 --ac6_pad_hangar_second=-1` elige XAGM y luego RCL. Sin subir a GitHub.

## 0. Anterior (15/12/2026, 01:50): quinta vuelta del Harrier instalada

Armas sueltas (hasta dos, a elegir), Garuda 2 con Harrier, toberas atrás en cinemáticas, VTOL con stick/RB/LB, tren a
200 m. Abierto: sombra clara en las cinemáticas (renderer, también el F-16C); ver en vuelo el HUD con una pareja libre
y las ruedas de ala de lado. Ver `PENDIENTES.md` (15/12).

## 0. ÚLTIMO (14/12/2026, 23:55): cuarta vuelta del Harrier instalada

Ver `PENDIENTES.md`, sección de las 23:55: volumen de sombra propio (`volumen_sombra.py`), piloto de AC6
(`piloto_ac6.py`), brillo calibrado con el F-2A, alerones con el cabeceo (canales 0-1 -> 4-5 en `ac6_harrier_fx.cpp`),
VTOL con LB/RB y gatillos, baja altura en `ac6_fps_physics_fix.cpp`. Pendiente: probar a mano RB/LT en VTOL y medir el
giro a baja altura.

## 0. ÚLTIMO (14/12/2026, 23:10): tercera vuelta del Harrier instalada

Ver `PENDIENTES.md`, sección de las 23:10: cambio de especial sin rearme (sin salto), VTOL en la cruceta derecha (L3
mantenido = tren, RS = cámara), luces con destello (tipos 1 y 2 del F-15E), texturas parejas en las 8 pinturas, sombra a
7 cm, tomas en «D». Pendiente: rayas finas de sombra vistas desde arriba; probar salir del VTOL en el aire con la cruceta;
probar los subtítulos en español. Lo de abajo es la segunda vuelta (ya hecha).

## 0. TRABAJO EN CURSO (14/12/2026, tarde): segunda vuelta del Harrier — empezar por aquí

Encargo del usuario (sobre 14 capturas de Project Wingman, guardadas en
`respaldo-conversacion\capturas-referencia-harrier\1..14.jpg`: 1-9 exterior con UGBL y cohetes, 10-13 cabina, 14 exterior
con AMRAAM y MLAG):

1. Refinar el modelo como en las capturas (pilones incluidos) y trabajar en Blender, mandando capturas al chat.
2. Quitar el selector de armas del stick LS. En el hangar, **una sola elección** de especial, con **dos conjuntos**:
   aire-tierra = UGBL + cohetes (RCL); aire-aire / aire-tierra = AMRAAM (XMA4) + MLAG (XAGM).
3. Segunda especial en el panel de armas del HUD original y cambio de arma con **SELECT (BACK)**.
4. Revisar los cierres del hangar al elegir el Harrier.
5. VTOL menos rígido, que el avión se incline y se mueva con naturalidad, con una combinación fácil.
6. Texturas como las de los demás aviones de AC6. Cabina en primera persona como las capturas.
7. Toma de aire como las capturas: **interior en sombra, sin motor a la vista** (se descartó hacer girar el ventilador).
8. Mantener este archivo al día mientras se trabaja.

**Hecho (en disco; ver «Estado» para lo verificado):**
- C++ (`Source/src`): `ac6_aircraft16.cpp/.h` (repertorio por casilla {UGB, XMA4, RCL, XAGM}, munición {40, 52, 24, 32};
  conjunto c = casillas c y c^2; `PadWeapon` = SELECT corto; `BeforeWeaponUpdate`/`AfterWeaponUpdate`/`OnRearm`; `Mount`
  guarda y repone munición y recargas; gancho `82223C50` para ver los dos modelos; panel del HUD con ganchos de `82238948`,
  `8224F010` (cifras), `8224EBD0` (rótulos) y `8224E590` (recuadro); aviso de memoria en `82222D80`), `ac6_ammo.cpp/.h`
  (llamadas y `ExtraSpecial`), `ac6_native_graphics_overlay.cpp` (fuera los avisos «SP L3»), `ac6_vtol.cpp/.h` (toque de L3 =
  entrar y salir; L3 mantenido 0,5 s = tren; actitud con muelle, empuje según la inclinación). BACK mantenido 3 s sigue
  cerrando el juego.
- Causa de los cierres del hangar: **memoria**. El modelo ocupaba 36 MB y cada pintura 24 MB (los de AC6, 8 y 5). Arreglo:
  `ntxr_escribir.compactar`, difusa en DXT1 2048, oclusión y brillo a 1024, relieve y brillo de la cabina a 1024.
- Modelo (`modelo_propio.py`, `harrier.py`): cuerpo más ancho, tomas grandes en diagonal con sombra, deriva alta y curva, toberas
  en codo, góndolas integradas, pilones con volumen y brazos, visor sobre el morro, sondas en L.
- Pintura (`textura_propia.py`, `calcas.py`): estilo AC6 (líneas tenues, suciedad en el brillo, rótulos chicos, franjas de
  formación); la pintura `pw` (MERCENARY) copia la de las capturas con emblema propio (`calcas.ave`).
- Cabina (`cabina_propia.py`) rehecha según las capturas 10-13.

**Estado:** hechos y vistos en Blender: carlinga nueva y **panza rehecha** (pedida el 14/12 a la tarde: `PANZA`, `HUNDIDO`, `gondola`, `detalles_panza`, `carenado`). Probado en el juego: las 7 primeras pinturas en el hangar sin cierres (antes 60 MB, ahora 24,5), SELECT, HUD, MLAG y VTOL. Corregida la lista WEAPONS del hangar (falta verla). Sin instalar.

**Añadido sin anotar (encontrado el 14/12 por la noche, sin commit ni prueba):**
- Luces, estelas y efectos en su sitio: `ac6_aircraft16.cpp` reemplaza `822AC800` y da al Harrier una copia propia de la tabla
  `0x82765B30` (antes llevaba las del F-2A); lentes `LENTES` y puntos `LUZ_*`/`BALIZA_*` en `harrier.py`;
  `Esqueleto.copiar_puntos` lleva los puntos a los esqueletos de menos detalle (`construir.py`).
- Panel del tren recogido (objeto «ldgf», pieza 95) y menos polígonos en `fuselaje` y `gondola`.

**Hecho el 14/12 a las 21:15:** compilado, paquete construido (`e393eecb0fc8`), probado en el hangar y en vuelo con XMA4/XAGM,
instalado (`29F25E55D1B7`), paquete y huella copiados, setup y zip rehechos, commits subidos a GitHub (autorizado por el usuario).

**Falta:** probar en vuelo el disparo de UGBL y RCL y el cambio con SELECT (la prueba se canceló). Las letras al azar bajo «XMA4+XAGM» eran la animación del juego, no un fallo.

Vistas en Blender: `python -X utf8 vista_blender.py CARPETA --pintura N` (6 = `pw`). Paquete: `construir.py --salida ...`.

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
| GitHub | `https://github.com/marcoscd2203/Garuda01` (público): ramas `proyecto` y `vulkan-propio`, `proyecto` al día el 14/12; código del Harrier subido el 14/12, incluido el renglón 16 del hangar (`77c76802`), autorizado por el usuario |
| Instalación de prueba | `E:\AC6\Garuda-Vulkan\juego` (port instalado `5358B39A75E5`); launcher `E:\AC6\Garuda-Vulkan\AC6 Vulkan.exe` |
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
    toberas giratorias (toque de L3 / H desde el 15/12; se posa en el terreno sin daño), llamas, nombre y textos en el hangar;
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
