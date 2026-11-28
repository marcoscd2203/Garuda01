# AC6Recomp-vulkan: pendientes

Entorno aparte para el renderer Vulkan propio. Plan en `documentos/PLAN-VULKAN.md`. El estado del
port principal sigue en `E:\AC6\AC6Recomp-desarrollo\PENDIENTES.md`.

## 28/11/2026, 09:30: compilación rápida en el launcher, primer arranque, constantes por bloques y GitHub

- **Compilar desde el launcher:** antes borraba `juego\comp` al terminar y cada compilación empezaba de cero
  (extraer, generar el código, configurar dos veces, compilar todo). Ahora la carpeta se conserva: el paquete se
  extrae con la fecha de cada archivo y solo se reescribe lo que cambia (lista `.ac6-comp-archivos`; lo que el
  paquete ya no trae se borra), así ninja solo recompila lo distinto. Caché de ThinLTO (`/lldltocache`) y solo
  tablas de líneas en el pdb (`-gline-tables-only`, `CMAKE_MSVC_DEBUG_INFORMATION_FORMAT` vacío). Procesos a la vez
  según la memoria libre (1,5 GB cada uno; clang se quedaba sin memoria). Medido en esta PC (Ryzen 5 5600X):
  compilación limpia 244 -> 223 s; recompilar un archivo 38 -> 10 s. Botón «Borrar archivos de compilación» en
  Juego > Versión. Lo sacado del disco (3 GB de `extraido`, volcado y texturas ya instaladas) sí se borra.
  `compilar.ps1` también usa la caché de ThinLTO. **Probado con el launcher nuevo** (`--compilar` en una carpeta de
  prueba con texturas y traducción ya puestas): primera vez 606 s (contenido omitido, «ya está»; 9 procesos;
  instala las DLL `_vk`; precarga hecha), segunda 40 s. `comp` queda en ~2 GB (sin `extraido`).
- **Errores arreglados:** el launcher no instalaba las DLL de FSR 3.1 Vulkan ni la de la generación de cuadros
  (ni iban en el paquete): ahora copia todas las DLL de la compilación y `empaquetar.ps1` lleva las `_vk`.
  `herramientas\remaster\remasterizar.py` (copia de desarrollo) no tenía `--solo-lista`, que usa `generar.py`.
  `generar.py` sin `--solo` fallaba en el paso «pack» (receta D3D12, que el motor Vulkan ya no lleva): se salta.
- **Primer arranque:** sin `Garuda.exe`, el launcher propone compilar (con todo el contenido); con él, si faltan
  las texturas HD o la traducción elegida, las genera desde la ISO sin compilar (`BuildForm` en modo contenido).
  Lo que ya existe se omite (pasos de `generar.py` con `--instalado`). Marca `ac6_contenido.stamp`. Los mods son
  del código y los cheats los crea el usuario: no hay nada que generar de ellos. El pack de shaders Vulkan sigue
  saliendo de la caché del juego (la precarga los traduce al llegar al título); generarlo desde el disco necesita
  una receta por hash de contenedor (pendiente).
- **Launcher más compacto:** 6 páginas (Munición entra en Mods), cabecera 112 -> 88 px sin subtítulo, pie y filas
  más bajos. **Menú F4:** ventana máx. 1240x800, cabecera 56, barra lateral 210, título y descripción en una línea.
- **Motor: constantes por bloques.** Cada draw con constantes nuevas (1620 de 1820 por cuadro en misión 3) copiaba
  los 8 KB enteros al payload y el hilo de grabación los intercambiaba enteros. Ahora viajan una máscara de 128
  bloques de 64 bytes y solo los bloques cambiados. Los arreglos sobre las constantes (exposición, interfaz en
  pantalla ancha) ya no pasan al draw siguiente (`consts_game`). Si la cola descarta un draw, el siguiente lleva
  todas. Capturas: versión 11. Misión 3: «estado» del hilo de grabación 0,86 -> 0,20 ms por cuadro (0,47 -> 0,14 µs
  por draw), 59,0 FPS en vuelo; captura de la ventana en vuelo correcta (avión, HUD, nubes, radio).
  Instalado 8BF950CDFD49 (commit 0790c360) y launcher nuevo en `Garuda-Vulkan` (352 MB: ahora lleva las DLL de FSR
  Vulkan; el anterior queda en `respaldos\AC6 Vulkan.anterior.exe`).
- **GitHub:** repositorio local del proyecto en `AC6Recomp-vulkan` (rama `proyecto`, lista blanca en `.gitignore`:
  sin nada del juego ni del motor D3D12). Subida pendiente de iniciar sesión.

## 28/11/2026, 02:30: compilación más ligera (instalado 38C45908EAD3, commit 6ebfa079)

- **Sin el backend Vulkan de Xenia:** `REXGLUE_XENIA_VULKAN` (OFF) deja fuera `src/graphics/vulkan`, `src/ui/vulkan` y
  el traductor a SPIR-V, que el renderer propio no usa. Con ellos salen glslang y SPIRV-Tools (y su generación con
  Python): 795 objetos en vez de 1176, `Garuda.exe` 34,2 MB (antes 38,2). Compilación limpia sin Python en el PATH:
  configura y compila. La implementación de VMA la pone ahora plume (`AC6_PLUME_OWN_VMA`). `compilar.ps1` ya no pide
  Python. Rendimiento igual (A/B misión 3: 58,3/59,0 antes, 59,0/58,9 después; a 90 s 58,5 frente a 58,7).
- **Kit portátil:** 1,1 GB -> 720 MB. clang++/llvm-lib/llvm-ranlib ya no se llevan (son clang y llvm-ar con otro
  nombre): `compilar.ps1` y el lanzador los crean como enlaces duros. Microsoft 577 -> ~316 MB: fuera los `.idl`, las
  proyecciones WinRT que no alcanzan wrl/inspectable ni `windows.gaming.input.h`, las estáticas de publicación y las
  de C++/CLI (`preparar-herramientas.ps1` y `MsKit.Prune`, la misma regla). **Cuidado:** las de importación de
  depuración (msvcrtd...) se quedan (sin ellas CMake desactiva LTO) y `windows.gaming.input.h` también (sin ella SDL3
  desactiva Windows.Gaming.Input sin avisar en una configuración limpia: pasó en la primera prueba).
- **Queda:** Python (con numpy y Pillow) sigue haciendo falta para sacar el contenido del disco
  (`herramientas/contenido`, texturas, traducción). Sin probar: MsKit recortando una descarga real en otro PC.

## 28/11/2026, 00:35: E5 terminada: el motor ya no crea D3D12 (instalado 233FAF239508, commit db095cb4)

- **E5.3:** `Ac6VkGraphicsSystem` (`rexglue-sdk/src/graphics/d3d12/ac6_vk_graphics.cpp`) sustituye al CP D3D12: lee el
  anillo (registros, vallas, interrupciones), avisa al renderer de draws y copias y, en cada intercambio, entrega el
  número de cuadro con el plan del reescalado, el ritmo de la generación de cuadros y Reflex (lo que hacía
  `IssueSwapInternal` en E1/E2). Sin camino D3D12: si la composición no sabe reescalar, va sin reescalar; FXAA del SDK
  no existe en este modo. Consultas de oclusión: las del CP base (1000 muestras falsas), no las de D3D12.
- **E5.4:** `Ac6VkPresenter` + `Ac6VkProvider`: swapchain en el dispositivo de plume con búferes Vulkan propios (se crea
  al pintar: el dispositivo llega después que la ventana), composición e ImGui solo en plume (dibujador doble sin
  interior), negro con la interfaz antes del primer cuadro. `ac6_vk_present` y la composición usan semáforos de línea
  de tiempo propios en este modo (`present::SetNative`).
- **Variable `ac6_sin_d3d12`** (activa, requiere reinicio). Se usa solo con `ac6_vk_renderer=todo` y si hay una tarjeta
  con Vulkan 1.2 (`ac6::vk::VulkanUsable`); si no, el motor D3D12 como antes. Si el renderer no arranca en este modo
  no hay imagen: el registro pide poner la variable a `false`. El código D3D12 sigue compilado como reserva.
- **Pruebas:** misión 3 58,3-58,7 FPS en vuelo; captura de la ventana real correcta (juego, HUD y contador ImGui);
  batería 12/12 sin errores, todas cierran ordenadamente, 57,6-59,6 FPS en vuelo (como la de las 22:00); reserva
  (`ac6_sin_d3d12=false`) funciona. Sin probar: menú F4 abierto, pantalla completa real, cambio de tamaño de ventana,
  grabación de video desde el menú, otras tarjetas.

## 27/11/2026, 22:30: E5.1 y E5.2 hechas: presentación en el dispositivo del juego y grabación por Vulkan (instalado 4B403DE3C636)

- **E5.1 (commit 77f6e5a3):** `Ac6VkSwapchain` crea el swapchain en el dispositivo de plume
  (`compose::GetPresentVulkan`: instancia, tarjeta, dispositivo y una cola propia de la familia de gráficos). Ya no
  hay tercer dispositivo Vulkan ni relevo por la cola D3D12: el cuadro que compone Vulkan se presenta esperando a la
  barrera de la composición en la GPU. El camino de reserva (cuadros que pinta D3D12) sigue con la barrera compartida.
  Reflex: `VK_NV_low_latency2` y semáforos de línea de tiempo se piden al crear el dispositivo de plume. Variable
  `ac6_present_shared` (activa; `false`: dispositivo propio como antes). El swapchain se suelta antes de que se
  destruya el dispositivo (`compose::SetBeforeDeviceDestroyed`).
- **Validación:** aparecía un fallo de hilos (antes invisible: el dispositivo propio no tenía validación): Reflex
  (vkLatencySleepNV/marcadores, hilo del juego) y vkAcquireNextImageKHR/vkQueuePresentKHR usaban el swapchain a la
  vez. Corregido con el cerrojo de Reflex. Quedan los avisos conocidos (FidelityFX, NGX, READ_RACING_WRITE de E1).
- **E5.2 (commit 4d947951):** la grabación de video y `ac6_frame_dump` reciben la imagen del juego desde la
  composición (`ac6_tap::Push`, copia a un búfer de lectura por hueco, en orden; 8 o 10 bits). E1/E2 ya no se apartan
  mientras se graba. Volcado probado: 62 cuadros/s, 0 descartados, en orden.
- **Cierre:** marcas «AC6 cierre: ...» en el registro (composición, swapchain, FidelityFX, DLSS/XeSS) para localizar
  cuelgues. En la batería xess-fg y 4k-reflex no cerraron en 15 s una vez; repetidas 4 veces, cierran bien.
- **Batería (22:00, 12/12 sin errores):** más tirones que a las 18:30 en todas (m11 11, 4k-reflex 14), pero las
  comparaciones directas en la misma tanda no muestran diferencia de E5: 4k-reflex 6 tirones (nuevo) frente a 10
  (antiguo); xess-fg 12 (nuevo) frente a 14 y 8 (antiguo). La variación entre tandas del equipo es grande.
- **Queda de E5:** E5.3 (CP sin D3D12: vallas, interrupciones e intercambio sin el CP D3D12 de 6700 líneas) y E5.4
  (ventana, menú F4/ImGui y camino de reserva sin el presentador D3D12). Hoy D3D12 ya no hace trabajo de GPU por
  cuadro; lo que queda es su dispositivo creado (memoria, arranque) y el código.

## 27/11/2026, 18:30: E2, E3 y E4 terminadas: FSR 3.1.6, generación de cuadros, DLSS, XeSS y NIS en Vulkan (instalado 640196781834, commit 380e0e69)

- **Qué hace:** con cualquier reescalador (FSR 3.1, DLSS, XeSS, NIS) y con la generación de cuadros, la imagen se
  reescala y compone en la composición Vulkan; D3D12 no hace trabajo de GPU. Reflex ya iba por Vulkan. Variable
  `ac6_vk_upscale` (activa; `false` vuelve a D3D12). Diseño en `documentos/PLAN-VULKAN.md` (E2-E4).
- **FSR 3.1.6 también en Vulkan** (antes 3.1.4): DLL Vulkan del SDK 2.4 de AMD descargadas con permiso del usuario de
  GitHub (`Kits/FidelityFX/signedbin`, firma de AMD válida, compilación 4555 como las de DX12) en
  `paquete/sdk/FSR`; cabeceras en `Source/thirdparty/ffx-sdk-2.4`. Necesita `VK_KHR_compute_shader_derivatives`.
- **Tirones de FSR por Vulkan:** el contexto se creaba al entrar en vuelo (2,1 s bloqueando el presentador) y los
  menús iban por D3D12, que creaba otro contexto. Ahora: contexto y carga de la DLL en segundo plano (15-50 ms; mientras,
  bilineal con gamma), menús por Vulkan y sin contexto D3D12 al arrancar. NGX (DLSS) también se inicia en segundo
  plano (1,4-10 s).
- **E3:** contexto de generación sin swapchain (a textura), como D3D12. Forzado (`ac6_frame_generation_only`):
  todos los cuadros presentados son intermedios; 45,5 FPS en vuelo frente a 46,3 por D3D12 (coste del modo forzado).
- **E4:** `src/vk/ac6_vk_dlss_xess.cpp`; ganchos nuevos en plume para extensiones, características e instancia 1.3 (XeSS).
- **Batería (`pruebas/bateria/resumen.txt`, capturas `*.png`), ya con ventana real fuera de pantalla:** 12/12 sin
  errores. Vuelo, FPS / peor / tirones: fsr3-m9 60,0 / 30 ms / 0; m11 59,7 / 140 / 4; m12 59,8 / 107 / 3; pausa 60,0 /
  44 / 0; dlss 59,5 / 118 / 3; xess 60,1 / 25 / 0; nis 59,8 / 106 / 3; fsr3-fg 59,8 / 106 / 3; dlss-fg 59,8 / 111 / 2;
  xess-fg 59,7 / 108 / 3; 4k-reflex 59,5 / 111 / 1; sinprehud 59,6 / 112 / 3 (el 26/11, oculta: m11 10 tirones, m12 8,
  dlss 23, nis 10). dlss-m1 no cerró en 15 s y se mató (los demás, código 0).
- **Validación (`ac6_vk_validation`):** corregidos derivadas en cómputo, `VK_EXT_buffer_device_address` duplicada por
  NGX, viewports del pase de vectores y objetos retirados que se soltaban con la lista en grabación. Quedan: escritura
  de 3 componentes y una vista destruida una vez al empezar la generación (internos de FidelityFX), un borrado de NGX
  y READ_RACING_WRITE en la copia de la imagen entre colas (ya en E1; probable falso positivo por la barrera D3D12).
- **Pruebas:** `probar.ps1` por `pwsh -File` con varios `-Extra` solo aplica el primero: llamarlo con `&`. La batería
  usa ahora `-FueraDePantalla` (oculta no presenta y no ejercita la composición); `-Oculta` para lo de antes.
- **Sin probar:** generación real en monitor de 120 Hz o más; DLSS/XeSS con generación forzada; otras GPU; el cierre
  lento de dlss-m1 (¿NGX al apagar?). Sobra `paquete/sdk/FSR/include` (cabeceras copiadas por error; borrar).
- **Siguiente:** E5 (quitar el dispositivo D3D12 y la copia entre API).

## 27/11/2026, 11:15: E1 terminada, composición final en Vulkan (instalado 9001EE532C9F)

- **Qué hace:** sin reescalador temporal (bilineal, CAS o FSR 1), la imagen final se compone en plume: imagen del
  juego con gamma (E1.1), efecto espacial, barras e interfaz ImGui (menú F4, contador, avisos), pintada en el búfer
  trasero compartido de `Ac6VkSwapchain`. D3D12 no hace trabajo de GPU en la presentación: el CP se salta su pase de
  gamma y el presentador no ejecuta listas; la cola D3D12 solo espera a la barrera de la composición. Variable
  `ac6_vk_compose` (activa). Plan y diseño en `documentos/PLAN-VULKAN.md` (E1).
- **Código:** `src/vk/ac6_vk_compose.cpp` (nuevo), `native/ui/ac6_vk_compose.h`,
  `d3d12/ac6_dual_immediate_drawer.cpp` y `ac6_record_ui_draw_context.h` (nuevos), rama E1 en `d3d12_presenter.cpp`
  (`PresentPainted()` separado), marca del cuadro en `presenter.cpp` (`ac6_vk_token`), CP, `ac6_vk_present.cpp`
  (`FindSource`, `LockImages`), `rex_app.cpp` (envuelve el ImmediateDrawer).
- **Fallos encontrados por el camino (todos arreglados):**
  - Imagen negra o al azar: el framebuffer del búfer trasero importado no tenía vista de imagen (plume no la crea
    para imágenes ajenas). Lo encontró la capa de validación (**Vulkan SDK 1.4.363 instalado**; `--ac6_vk_validation=true`).
  - Con el VS SPIR-V del SDK (`guest_output_triangle_strip_rect_vs`) no se pintaba nada en plume: VS propio en HLSL.
  - Las imágenes del anillo de `present` no tenían uso `SAMPLED` ni `TRANSFER_SRC`; añadido. La composición copia
    la imagen del cuadro a una textura propia antes de muestrearla.
  - Cierre con 0xC0000409 en `vulkan-1.dll`: un pipeline de diagnóstico sin liberar (y lo anterior). Ahora código 0.
  - La grabación de video lee la imagen del buzón D3D12: mientras se graba, E1 se aparta (camino D3D12).
- **Verificado** (ventana real fuera de pantalla, capturas de la ventana; guiones en el scratchpad de la sesión):
  - Pausa en vuelo, Vulkan frente a D3D12: bilineal y CAS sin diferencias de más de 1 nivel fuera de la casilla
    animada de RETRY; FSR 1 (EASU + RCAS) igual, salvo 1 píxel con 2 niveles. El ±1 viene de que D3D12 filtra su
    textura interna de 10 bits.
  - Menú F4 abierto (`ac6_menu_test_open`): panel con diferencia máxima de 1 nivel (0,28 % de los píxeles).
  - Cambio de tamaño de la ventana en marcha (1280x701 -> 964x561): sigue componiendo, con barras.
  - Grabación de video con E1 activo: 896 cuadros a 59,7/s, contenido que cambia.
  - Rendimiento, misión 1 en vuelo: 57,9 FPS con E1 y 57,8 sin él; con los ajustes del usuario (FSR 3.1, camino
    D3D12) 58,9 FPS. Todas las pruebas cierran con código 0.
- **Sin probar:** pantalla completa real, VRR y monitores de más de 60 Hz, otras GPU (AMD/Intel), FXAA del CP (E1 se
  aparta con FXAA). El usuario juega con FSR 3.1: E1 solo le afecta si elige bilineal, CAS o FSR 1.
- **Siguiente:** E2 (FSR 3.1 en Vulkan con `amd_fidelityfx_vk.dll`), que llevaría a E1 también los reescaladores
  temporales.

## 27/11/2026, 09:15: E1.1 hecho, gamma del juego en Vulkan

- **Qué hace:** el renderer propio aplica la rampa de gamma del juego en un pase propio antes de entregar la imagen;
  D3D12 aplica entonces la identidad exacta, así que la gamma no se aplica dos veces. Variable `ac6_vk_gamma`
  (activa). Con FSR 3.1, DLSS, XeSS o NIS no actúa y sigue el camino de antes, porque componen antes de la gamma.
- **Código:**
  - `present::SetGammaRamp` / `GammaRamp`: copia de la rampa entre el hilo del CP y el de grabación, con mutex y
    generación.
  - `ApplyGamma` y `PrepareGammaPass` en `ac6_vk.cpp`: misma cuenta que `apply_gamma_table/pwl` del SDK (sacada del
    desensamblado DXBC: tabla R10G10B10, PWL `(base + delta·(x&7)/8) / 65472`). La rampa va en un búfer de
    almacenamiento con 8 copias por cuadro; la imagen se lee por su índice de `sets[0]`.
  - En el CP, la marca de «gamma aplicada» llega con `Acquire` y cambia la rampa subida por la identidad.
  - Variable de prueba `ac6_gamma_test_ramp`: rampa sintética distinta por canal.
- **Rampa real de AC6:** primero la identidad y luego la del juego (`1CE739CE`: 128 → 462 en lugar de 513, algo más
  oscura). Presenta en 8_8_8_8, así que la PWL no se usa ni se ha podido probar.
- **Verificado (`registros/prueba-20261127-085723`):** rampa sintética, misión 1 en pausa, `ac6_vk_gamma` alternada.
  Fuera de un icono animado de 14×15 píxeles (que también cambia entre capturas del mismo estado), la diferencia
  máxima entre Vulkan y D3D12 es de 1 nivel (9412 píxeles, el redondeo a 8 bits que la especificación permite).
- **Fallo encontrado y arreglado:** el pase no se liberaba en `Destroy()` antes que el dispositivo y el cierre daba
  0xC0000409; ahora cierra con código 0.
- `compilar.ps1`: la comprobación de la caché de CMake fallaba cuando ya estaba hecha con el kit; arreglada.
- **Siguiente:** E1.2 (bilineal, CAS y FSR 1 en plume).

## 27/11/2026, 07:30: fantasmas de FSR en cinemáticas, compilación sin Visual Studio y plan de E1 (instalado C02A7F520902, commit 2c3662c0)

- **Dependencias (07:40, autorizado por el usuario):** git 2.56.1 instalado con winget (`C:\Program Files\Git`), con
  `safe.directory` para los repositorios de `E:\AC6` (el disco viene de otra PC, otro usuario de Windows). Pillow,
  numpy y xxhash en el Python del sistema. Los commits usan la identidad de siempre (`AC6 <ac6@local>`).
  `AC6Recomp-vulkan` (herramientas, PENDIENTES) no es un repositorio; `AC6Recomp-desarrollo` (rama `proyecto`) tiene
  muchos cambios sin commit de sesiones anteriores, sin tocar.

- **AGENTS.md de `E:\AC6`** corregido: solo la versión Vulkan; instala en `Garuda-Vulkan/juego`; `E:\AC6\AC6Recomp` ya no existe.
- **Esta PC no tiene Visual Studio, LLVM ni git.** `compilar.ps1` usa ahora el kit `herramientas-compilador\`
  si no hay Visual Studio (o con `AC6_HERRAMIENTAS_INCLUIDAS=1`). Si la caché de CMake se hizo con otras herramientas,
  la rehace (la primera vez es una compilación completa, ~12 min; luego, incremental ~2 min). **Sin git no se pudo
  hacer commit**: los cambios están solo en la copia de trabajo.
- **Fantasmas de FSR 3.1/DLSS/XeSS en cinemáticas (`ac6_fsr.cpp`, variable `ac6_fsr_cinematics`, activa):**
  - Medido en la cinemática previa a la misión 1 (`ac6_fsr3_log`): sí hay referencias de cámara (~96), pero
    (1) los objetos con matriz propia topaban en 255 con 350-500 draws móviles, y (2) el avión al que sigue la cámara
    se desplaza respecto al fondo más de 0,5 NDC por cuadro: se descartaba como objeto y recibía el vector del fondo.
  - Arreglo: en cinemática se aceptan parejas hasta 2,0 NDC; tope de objetos 255 → 1023 (también en `ac6_vk.cpp`,
    pasada de números hasta 2048 draws); sin la zona «quieta» del avión propio (`ac6_fsr3_near_static`); sin
    referencia de cámara se toma la cámara quieta y todo lo que se mueve pasa a objeto; reinicio al entrar y salir
    de la cinemática y cuando las referencias no se ponen de acuerdo. El vuelo no cambia.
  - Probado un detector de cortes por «saltos» de objetos y retirado: 157-192 falsos reinicios por cada 300 cuadros.
  - Pruebas `registros/prueba-20261127-071655` (sin) y `-072137` (con): hasta 264 objetos (antes 255), reinicios
    0-10 cada 5 s, sin errores.
  - **Falta:** verlo en pantalla (las pruebas ocultas no presentan y las capturas son anteriores a FSR). Quedan planos
    con muchos draws móviles y casi ningún número (p. ej. «objetos 2/201»): mirar si es la condición de la pasada de
    números (destino de 1280×escala de ancho) en esos planos.
- **E1 (compositor Vulkan):** plan detallado en `documentos/PLAN-VULKAN.md` (E1.1 gamma, E1.2 efectos espaciales,
  E1.3 ImGui sobre plume, E1.4 entrega al swapchain sin D3D12, E1.5 capturas y pruebas). Hallado: el CP elige la tabla
  de 256 (8888) o la PWL (2_10_10_10) por formato del front buffer; la rampa se escribe en el hilo del CP y la
  imagen la graba otro hilo, así que la composición E1 se hará al intercambio, con una copia de la rampa. Sin código aún.

## 26/11/2026, 01:10: limpieza, ringbuffer, profundidad 24_8 y entrada al vuelo (instalado C7443B6ADEA9, commit 52d69278)

- **Decisión del usuario:** desde hoy solo se trabaja en la versión Vulkan (no en el port D3D12 ni en `E:\AC6\AC6Recomp`).
- **Limpieza (35,3 GB liberados, elegida por el usuario):** registros, capturas, vídeos, volcados y kits viejos de
  `pruebas`; compilaciones portatil2/3/5 y garuda-pc; respaldos de exe salvo los 3 últimos; restos D3D12 de
  `AC6Recomp-desarrollo` (extraido, volcados de remaster, registros, Source\out, pruebas, respaldos); la instalación D3D12
  `E:\AC6\AC6Recomp` entera. El DLC de la versión Vulkan ahora es `E:\AC6\Garuda-Vulkan\dlc` (`dlc_dir` cambiado; era
  idéntico). Se conservan `pruebas\bin`, `config-vk`, `cache-respaldo-2330`, Gracemeria y `Garuda-Vulkan-otraPC`.
  - Error mío: también se fue `pruebas\partidas`. `misiones` se rehízo como copia de la partida personal (el save
    descargado; solo lectura, no se tocó `D:\Documentos\ac6recomp`). `campaña` y `descargada` no se rehicieron.
  - `registros` se volvió a crear (los scripts la necesitan).
- **INDIRECT RINGBUFFER: Failed to execute packet:** no es un paquete malo. Al cerrar, `WAIT_REG_MEM` corta la espera
  (`!worker_running_`) y devuelve false; el error se registraba antes de mirar si se estaba cerrando. Ahora solo es error
  mientras el juego corre (al cerrar, nivel debug). En las pruebas largas de hoy no salió ninguno en marcha.
- **Formato 23 (k_24_8_FLOAT) y 22 (k_24_8):** texturas de profundidad leídas de memoria. Se suben como R32_FLOAT
  (Z de los 24 bits altos, 20e4 o unorm), el mismo valor que deja el resolve de profundidad propio.
- **Entrada al vuelo (misión 1): 102 -> 42 ms** el lote con ~125 texturas nuevas (132 MB). Medido por fases en el aviso
  «lote lento, texturas»: huella 12, remasterización 6, destilado 24 -> 16, copia 12 -> 0. Destilado con tiling: una
  dirección por tramo de 16 bytes (verificado contra bloque a bloque, sin diferencias) y filas armadas en un búfer local;
  se escribe directo en la memoria de subida (la copia intermedia solo queda para profundidad y volcados).
  - Misión 3: el lote de entrada tenía 62 pipelines fuera del pack (37 ms); la compilación instalada ya los lleva.
  - Queda: la huella XXH3 (12 ms, no se puede partir sin cambiar la clave de la remasterización) y el destilado.
- Parón suelto de 833 ms en un draw (sin texturas ni pipelines) en una prueba; no se repitió en otras tres.
- `herramientas/bateria-reescalado.ps1`: FSR 3.1.6 (misiones 9, 11, 12, pausa, sin prehud), DLSS, XeSS, NIS, generación
  de cuadros con los tres, Reflex + generación a 4K. Resumen en `pruebas\bateria\resumen.txt`.
- **Batería de 01:06 (compilación C7443B6ADEA9):** las 12 pruebas sin errores y cerradas en orden (código 0); el modo
  pedido quedó activo en todas («reescalado activo» con FSR 3.1.6, DLSS, XeSS y NIS). Pausa (START/START) sin fallos.
  FPS en vuelo, media (mín) / peor cuadro / tirones: fsr3-m9 60,0 / 19,5 ms / 0; fsr3-m11 58,4 (50,3) / 305 / 10;
  fsr3-m12 58,7 (49,1) / 358 / 8; fsr3-pausa 59,9 / 40 / 0; dlss-m1 56,3 (50,1) / 239 / 23; xess-m1 59,4 / 111 / 6;
  nis-m1 58,5 (50,2) / 313 / 10; fsr3-fg 59,9 / 104 / 2; dlss-fg 58,6 / 328 / 6; xess-fg 59,5 / 122 / 5;
  fsr3-fg-4k-reflex 58,9 (51,3) / 218 / 9; fsr3-sinprehud 59,3 / 116 / 5.
  - **Pendiente de mirar:** tirones de 200–350 ms en vuelo en las misiones 11 y 12, con DLSS y con NIS (¿texturas o
    pipelines nuevos a mitad de vuelo?); la prueba 4K + Reflex solo duró 93 s, con 1 vuelo y sin la línea «reescalado
    activo»; XeSS + generación dejó el juego a 41 FPS.
  - **La generación de cuadros no se ejercita en las pruebas:** el monitor oculto es de 60 Hz y se pone en pausa sola
    («el monitor no llega al doble de FPS»). Hay que probarla en un monitor de 120 Hz o más, o forzarla para pruebas.

### Tirones en vuelo (26/11, 01:50): temporizador de 1 ms (instalado 1FF41197FD95, sin probar)

- En los tirones de la batería (m11, m12, DLSS, NIS) el aviso «cuadro lento» casi siempre dice: el hilo de render
  usó ~0 ms de CPU, esperó ~0 ms a la grabación y a la GPU, y el proceso entero apenas gastó CPU. Es decir, el juego
  estaba **dormido**, no calculando. tirones.csv tampoco ve texturas ni pipelines nuevos. No dependen del reescalador:
  con la ventana oculta no hay presentaciones, así que la diferencia entre FSR (0 tirones) y DLSS (23) es variación
  entre partidas.
- Causa probable: el proceso nunca pedía resolución de temporizador. Las esperas del juego (KeDelayExecutionThread y
  las esperas con límite) van a `Sleep`/`WaitFor*` en ms, y Windows las redondea a 15,6 ms. Desde Windows 11 además
  ignora la petición si la ventana está oculta o minimizada (justo las pruebas).
- **Cambio:** `Ac6RaiseTimerResolution()` (`ac6_optimizations.cpp`, desde `LogAc6ConfigPresetSummary`):
  `timeBeginPeriod(1)` y `PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION`. Variable `ac6_timer_1ms` (activa por
  defecto). Registro: «AC6 temporizador: 1 ms activo (también con la ventana oculta: sí)».
- **Lo prueba el usuario** (pidió no lanzar pruebas yo). Comparar «cuadro lento» y tirones en vuelo en m11/m12.
- Aparte, en la entrada al vuelo la creación de texturas costó 33–51 ms (35–57 texturas, 130–140 MB): son reservas
  de VMA, posiblemente memoria dedicada por textura. Idea: un pool VMA con bloques grandes reservados al arrancar.
- El tirón de 650 ms de dlss-m1 (01:20:18) sí fue espera a la GPU (589 ms), una sola vez.

### Plan: composición y reescaladores en Vulkan (quitar D3D12)

Hoy D3D12 compone la imagen final, el menú F4 (ImGui) y todos los reescaladores (`d3d12/ac6_fsr.cpp`, 1639 líneas;
`d3d12_presenter.cpp`, 1744), y el swapchain Vulkan presenta una textura compartida. Etapas, cada una instalable sola:
1. **E1:** compositor Vulkan propio para bilineal, FSR 1 (EASU+RCAS) y CAS (los SPIR-V ya están en
   `ui/shaders/vulkan_spirv`) y para ImGui; D3D12 solo si se elige un reescalador temporal.
2. **E2:** FSR 3.1 con `amd_fidelityfx_vk.dll` (ya en `PrebuiltSignedDLL`): sus entradas ya son imágenes Vulkan.
3. **E3:** generación de cuadros de FSR en Vulkan (cambia el swapchain por el de FidelityFX).
4. **E4:** DLSS (NGX Vulkan), XeSS (su API Vulkan) y Reflex (`VK_NV_low_latency2`).
5. **E5:** quitar el dispositivo D3D12 y la copia entre APIs.

## 25/11/2026, 23:45: precarga y pack de pipelines, intro a 60 real y hangar (instalado 400D337F64B7)

- **Precarga (commit d25595aa):** al arrancar, un hilo lee del pack (`cache-seed/vk-shaders.pak`, 2787 shaders v18,
  62 MB, de `pack-vulkan`) los shaders de las claves y precrea los 1173 pipelines. Misión 1 con caché vacía: 0 shaders
  traducidos durante el juego, 0 esperas de pipelines, vuelo a 60,0 FPS sin tirones. `--ac6_vk_pipelines_only` (lo usa el
  compilador si hay pack) crea los 1173 en 5,6 s (7 s con caché vacía) sin arrancar el juego.
- **Volcado sin pérdida (commit bc559429):** `--ac6_frame_dump=<archivo> --ac6_frame_dump_range=a-b`, cada cuadro presentado
  en 160x90 gris con marca de tiempo (análisis: scratchpad `cad60.py`, por mediana para no contar cortes de escena).
- **Intro de partida nueva (155 s, 9290 cuadros, 0 descartados): 60 FPS reales.** De 87 s con movimiento, ninguno con
  cuadros repetidos (30 Hz); lo de antes era ruido del video. Cuadros lentos: ~0,4 s a 30 en la pantalla negra antes de
  empezar, y tres sueltos (64, 34 y 34 ms). Cinemáticas: cerrado salvo que el usuario vea algo concreto.
- **Hangar:** sin tirón al entrar (solo 50 ms al salir). El cambio de brillo al cambiar de avión (47-51) es la transición
  del juego (primer plano de la cola y corte), no la exposición. Los tirones de 60-180 ms antes del hangar son del juego
  (hilo de render sin CPU, guardando partida).
- `compilar.ps1` hay que lanzarlo con pwsh (con PowerShell 5 se para en un aviso de cmake). `probar.ps1` llamado con
  `pwsh -File` junta todos los `-Extra` en uno: llamarlo directamente.
- Caché de pruebas respaldada en `pruebas/cache-respaldo-2330` (fuente del pack); `pruebas/bin/cache` es nueva.

## 25/11/2026, 23:15: compilador sin Visual Studio y versión para otra PC (commit b934e099)

- **Error de la otra PC arreglado:** faltaba `src/ac6_cutscene.cpp` en el paquete (archivo sin `git add`).
  `empaquetar.ps1` ahora mete el código nuevo sin seguimiento (solo extensiones de código) y falla si falta alguna
  fuente que nombre el CMakeLists.
- **`herramientas-compilador\`** (junto al exe): LLVM 23 (clang, lld-link, llvm-ar/rc/mt), CMake, Ninja, Python con
  numpy/Pillow/xxhash, `dxc\dxcompiler.dll` (en lugar del Vulkan SDK) y `microsoft\` (MSVC 14.44 + Windows SDK 10.0.26100,
  577 MB). Lo arma `herramientas/preparar-herramientas.ps1`. `microsoft\` tiene licencia de Microsoft: no se publica.
- **`MsKit.cs`:** si falta `microsoft\`, la baja de los servidores de Microsoft (~260 MB, sin instalar ni pedir
  administrador): paquetes CRT de MSVC y 9 MSI del SDK. Las cabeceras comunes (windows.h, winapifamily.h, d3d9.h…) están en
  los MSI «x86»: Desktop Headers x86, OnecoreUap Headers x86 y Store Apps Headers OnecoreUap.
- **Decisión:** el kit se usa solo si falta alguna herramienta instalada (o con `AC6_HERRAMIENTAS_INCLUIDAS=1`); el PC
  de desarrollo sigue con VS + LLVM instalados.
- **Verificado:** `herramientas/compilar-portatil.ps1` (out/build/portatil5) enlaza Garuda.exe sin VS y con ThinLTO en
  379 s. Prueba completa en `E:\AC6\prueba-otraPC` con el kit: extraer código, contenido desde la ISO, compilar, instalar y
  precarga de pipelines, OK en ~20 min.
- **Versión para otra PC:** `E:\AC6\Garuda-Vulkan-otraPC` (exe + kit + LEEME, ~1,7 GB). El mismo exe instalado en
  `E:\AC6\Garuda-Vulkan` (anterior en `AC6 Vulkan.anterior.exe`).
- Ojo: las compilaciones portátiles comparten `thirdparty/rexglue-sdk/out/win-amd64` con la normal (se recompila).
- Pendiente: cinemáticas, comparar ráfagas sin pérdida con Gracemeria (hoja de escenas en
  `gracemeria-estudio/salida/intro/hoja-gracemeria.png`; la intro empieza en el cuadro 3081).

## 25/11/2026, 19:50: segunda ronda (CPU por draw, medición por pase, tirones)

- **Texturas en el hilo de grabación: 1,9 -> 0,5 ms por cuadro.** La comprobación entera de las estables (12 texturas
  grandes por cuadro, 0,7 ms) va a un hilo propio (`Checker`): si ve un cambio, el cuadro siguiente la mira entera.
  Lo mismo con los búferes de vértices grandes. Huella única por textura (la de la remasterización): una nueva se recorre
  una vez, no dos.
- **Terreno HD:** índices ampliados sin vectores, directos al anillo: 0,65 -> 0,4 ms.
- **Búsquedas:** `Reg()` con tabla, superficies en `unordered_map` con hash propio, caché directa de `FindShader`.
- **Medido (misión 1, 1080p, FSR):** grabación 6,3 -> 5,9-6,2 ms por cuadro (texturas 0,5, vértices 1,5, grabación 1,8);
  GPU 2,0-4,2 ms; misiones 1, 3 y 8 a 59,1-59,9 FPS en vuelo; sin pérdida de dispositivo.
- **Tarea 1 hecha:** `--ac6_vk_pass_times=true` registra la GPU por pase. Lo más caro: escena principal 0,69 ms, mapa de
  entorno 400x384 (8 resolves y sus draws) 0,58, cadena de 1280x720 0,45. La GPU no limita.
- **Tarea 11 descartada:** los 5 resolves «sin leer» por cuadro son escrituras parciales o el que se presenta; quitarlos
  rompería la imagen por ~0,1 ms de GPU.
- **Tarea 12 descartada por ahora** (shaders más baratos): la GPU va a 2-4 ms de 16,7.
- **Tirones:** el cuadro lento dice ahora si la grabación esperó a la GPU. El de entrar en vuelo (60-120 ms) son ~100
  texturas nuevas (130 MB) en un cuadro; el resto, en estas pruebas, con el proceso sin CPU (un `find` mío olvidado y un
  vídeo en Chrome). Pendiente: crear las texturas nuevas en paralelo.
- **Falsa alarma:** letras al azar en los menús durante 1-2 s = animación de descifrado del juego (igual esperando a la
  grabación en cada cuadro).
- **Oclusión ambiental:** Gracemeria usa XeGTAO (MIT), apagada por defecto, solo en vuelo, con el terreno redibujado en
  profundidad. Proyecto aparte.
- Instalado SHA 7A79ADBBE20E. Script `herramientas/m1.ps1` (misión con los ajustes del usuario a 1080p).

## 25/11/2026, 18:40: GPU emulada reducida, cinemáticas a 60, brillo y comparativa con Gracemeria

- **Punto 14:** `ac6_light_cp`: el procesador de órdenes ya no dibuja (vallas, interrupciones y presentación); 2,5-3,0 ->
  0,9 ms por cuadro. D3D12 sigue para componer y FSR (punto 13). Las esperas del juego a la GPU ya miden 0,0.
- **Cinemáticas del motor a 60 FPS** (`ac6_cutscene_60`, `src/ac6_cutscene.cpp`) y desenfoque sin rayas a 1,5x.
- **Brillo:** la luminancia se medía mal a más de 1x; ahora igual que a 1x (`AC6_LUM`). `ac6_exposure_speed` la suaviza.
- **Punto 10:** draws extra de FSR agrupados; medición por draw solo 1 de cada 16 cuadros.
- **Opciones:** todas con descripción en F4 y configurador (`ac6_cutscene_60` y «Adaptación del brillo» son nuevas).
- **Medido (1080p, FSR, ajustes del usuario):** misiones 1, 3 y 8 a 59,9 FPS; GPU 2,3-4,1 y grabación 5,9-6,3 ms.
- **Probado y descartado:** caché de texturas por constantes de fetch (1,9 ms con y sin ella).
- Instalado SHA 346E0B9E91AC; `AC6 Vulkan.exe` rehecho (su `--compilar`, sin probar). Comparativa y plan en
  `documentos/COMPARATIVA-GRACEMERIA.md`. Escenas y comparaciones con Gracemeria: capturas propias en segundo plano.
- **Pendiente:** 6, 11, 7, 8, 12 y 13; 1 (GPU por pase); tirones de 100 ms al entrar en vuelo; oclusión ambiental propia;
  ver en pantalla brillo y cinemáticas (usuario). Las demás cinemáticas (vídeo) son pregrabadas a 30 FPS.
- `probar.ps1 -ComoUsuario -Mision` necesita `--ac6_skip_intro=false`; si no, cae en el vuelo de entrenamiento.

## 25/11/2026, 15:20: pack HD de aviones retirado y plan de optimización

- **Pack HD de aviones retirado** (decisión del usuario): 35 texturas (55 MB por copia) borradas de desarrollo, AC6Recomp,
  Garuda-Vulkan y la copia de prueba; fuera de la receta (431 -> 397) y de `aviones*.txt`. Quedan menús y HUD.
  `AC6 Vulkan.exe` rehecho (recompilar con él, sin probar). Quedan los volcados `remaster/volcado-hangar` y `volcado-vuelo`.
- **Sin hacer, comprobado en el código:** 1 (dos marcas de tiempo por cuadro), 6 (push constants en cada draw, relojes por
  tramo), 8, 10 (cada objeto y draw de HUD cambia de destino) y del 7 los hilos de preparación y la cola de transferencia
  (solo está `AllocStaging`). Tampoco 11-14; 9, a medias.
- **Medido:** misión 1 (2560x1440, 1092 draws): GPU del motor 7,6 ms y grabación 7,2 ms, 76 cambios de destino y 87 resolves.
  Hangar: GPU 4,4 y grabación 2,7 ms.
- **Orden propuesto:** 1 -> 10 -> 6 -> 11 -> 7 y 8 -> 12 -> 13; 14 al final.

## 25/11/2026, 15:05: grabación, registro de rendimiento, traducción completa y pruebas

- **F8** graba video (`videos/`, MP4) y **F12** captura (`capturas/`, PNG): `src/ac6_media.*` y las tomas `ac6_frame_tap*`
  y `ac6_audio_tap.h` del SDK. 2560x1440, 59,7 FPS, 3 cuadros perdidos de 1794; cerrar grabando deja el MP4 sano.
  Limitación: en pantalla ancha salen en 16:9 (comprimidos).
- **Registro de rendimiento** al cerrar: `rendimiento/historial.csv` y `resumen.txt` (`src/ac6_session_log.*`).
- **Traducción:** HUD (`ac6_hud.py`), aviso de descargas (entrada 184) y fichas de los 15 aviones del hangar (entradas
  346-405, hijo 1 «ACC\1» = deflate de un FHM con 7 idiomas; `construir_extras`). «Apodo: X» va en su propia línea.
  Pak de 260 MB, 112 entradas, 0 errores. Sigue sin tilde una «Ú» en la fuente Ace6 20 de los menús.
- **Arreglos:** cierre en la misión 3 (nombres de blancos con tilde: el juego lee char con signo), cierre al salir con
  panorámica (hilo sin parar) y repetición del último cuadro en cada vblank (contador 120 -> 60).
- **Medido:** 15 misiones sin cierres a 59-60 FPS; todos los escaladores a 59,4-59,8 FPS (misión 3); 21:9 y 32:9 bien;
  sesión de 21,8 min estable (RAM máx 3516 MB); brillo p99 0,72 % por cuadro, 14 cuadros negros solo en el fundido
  inicial; 17 escenas de la galería y hangar bien. Generación de cuadros a 30 FPS bien; a 60 se pausa sola (monitor 60 Hz).
- Semilla de pipelines: 514 -> 1004 (las escenas daban tirones de 1,1-1,7 s la primera vez; sin volver a medir con la
  caché vacía).
- Compilación final instalada (SHA 5A768258D347), misión 3: 59,4 FPS en vuelo, sin cierres. `AC6 Vulkan.exe` rehecho;
  su `--compilar` no se ha vuelto a probar.
- **Requiere al usuario:** jugar; tirones ocasionales, STANDBY, F4/configurador a la vista, ventana, mando y audio
  reales, otras GPU, generación a 120 Hz, repeticiones guardadas (no hay ninguna). Nada subido a GitHub.

## 25/11/2026: cinemáticas de campaña y x2

- **Media imagen (arreglado):** esas escenas resuelven por bloques con borrado (flags 0x300) y el motor borraba la
  superficie entera con el primer bloque, antes de resolver el segundo. Ahora se borra con el último bloque.
- **Piel arcoíris y personajes deformes (arreglado):** con dos flujos de vértices D3D reordena las vfetch al enlazar la declaración; el
  motor suponía el orden del contenedor. `PrepareVertices` busca cada una por el registro y máscara que escribe
  (`Translated::fetch_dst`, calculado del contenedor: no cambia la caché de shaders).
- **x2 (2560x1440 interno; FSR3 y DLSS nativos y bilinear), misiones 1, 7 y 11:** 58,4-59,9 FPS de media, GPU 3-7,6 ms, grabación 3-7 ms; 1 %
  lento estable 17-18 ms. Pipelines de las pasadas extra (HUD aparte e identificadores) en un hilo (`AsyncPipelines`; antes un tirón de
  85 ms en vuelo) y 144 MB de subida reservados al arrancar (entrada en escena: misión 11 de 124 a 72 ms).
  Queda el tirón de entrada en escena (~80-105 ms: CPU del propio juego + 130 MB de texturas).
- Con ac6_upscale_quality distinta de manual, la escala la fija el escalador y la salida: x2 sale con salida 1440p
  (o calidad manual); `ac6_vk_scale=2` sola no cambia nada con «native» a 1080p (es 1,5x).
- Nuevo aviso «AC6 VK cuadro lento» (CPU, espera y disco por cuadro de más de 50 ms) y cvar `ac6_vk_trace_at`. Algunas pasadas dieron
  6-15 tirones con el proceso parado (0 CPU): no se repitieron en otras iguales y no se ha aislado la causa; probable carga o disco ajenos.
- Para probar misiones con -ComoUsuario hay que añadir --ac6_skip_intro=false (si no, entra en el entrenamiento).

## 25/11/2026: iluminación, bloques 1 y 2, menús y configuración

- **Oscurecimientos (causa y arreglo):** con escala 1,5x la luminancia 1x1 de la exposición automática se resolvía
  a una textura de 2x2 (`lround(1,5)`) con tres píxeles de basura de la EDRAM que el juego mezclaba al leerla.
  `ScaledTexels` redondea como el rasterizado (el empate, hacia abajo). Medido con `ac6_vk_exposure_log`: antes
  saltaba 0,4 -> 2,0 -> 0,35 en el hangar y apagaba la escena en vuelo; ahora es suave. Además `k` (5,79 x dt) se
  limita a 0,4: tras un tirón pasaba de 1.
- **Luces y destellos** (`ac6_fix_flare_flicker`): el VS 9081DE69D68F03C3 decidía con un texel de profundidad; ahora
  49 muestras. Parpadeo de STANDBY: de saltos de 5-8 niveles a 1-1,5 (incluye luces que sí se mueven).
- **Jitter** limitado a vistas de cámara 16:9.
- **Bloque 1:** constantes por bloques de 64 B, caché de pipelines del controlador (`vk-driver.bin`), barreras por
  disposición, vértices persistentes en VRAM con Resizable BAR (`ac6_vk_vram_vertices`).
- **Bloque 2:** subida de texturas con trozos reutilizables (`AllocStaging`), menos XXH3 en texturas y vértices
  estables, liberación en un hilo aparte (`g_trash`; antes hasta 554 ms), pases propios en disco y creados al arrancar
  (antes 1,3 s al entrar en el hangar).
- **Medido (misión 1, 1080p, 1,5x):** hilo de grabación 11-13 -> ~7 ms por cuadro; vuelo sin escalador 52,5 -> 59,9 FPS,
  29 -> 0 tirones en las pruebas sin carga ajena; con otros programas trabajando (Codex/ISCC) hay tirones con y sin escalador, así que no es comparación limpia. La cuenta de GPU es 3-5 ms, así que
  los bloques 3 (pases) y 4 (PM4) no se tocan: no son el límite a 1080p.
- **Escaladores:** sin, lanczos, cas, fsr, nis, fsr3 (1,5x y 1x), dlss (1,5x y 1x), xess: mismo brillo, sin apagones.
- **Generación de cuadros:** se pausa sola si el monitor no llega a 1,9 veces los FPS; forzada a 60 Hz, 22 FPS.
  Falta probarla con un monitor de 120 Hz o más.
- **F4 y config:** cinco perfiles gráficos, opciones avanzadas plegables, descripciones; config sin transparencias
  (parpadeo al desplazarse y compilar). F4 sin ver en pantalla.
- **Validación de Vulkan (misión 7, FSR 3):** 0 errores, 1 aviso distinto. Sin validación de sincronización.
- **Herramientas:** `matriz-escaladores.ps1`, `brillo.py`, `rafagas.py`; el reloj de la ruta de mando ya no se desfasa
  con un arranque lento.

## 24/11/2026, 14:30: escalado, 1.5x, mods y pipelines precreados

- **Resolución:** 1x, 1.25x, 1.5x, 2x, 2.5x, 3x y 4x en F4 y en el configurador. Las fraccionarias usan
  `ac6_vk_scale` (Vulkan; en D3D12 queda el entero inferior). `Scale()` es fija durante la ejecución.
- **Escalado:** FSR 3.1 hace de antialiasing nativo si no hay nada que ampliar; `ac6_upscale_quality`
  (manual, native, quality 1.5, balanced 1.7, performance 2, ultra 3) fija la resolución según la salida;
  filtro propio Lanczos (`present_effect=lanczos`; HLSL en `src/ui/shaders`). El configurador elige también el motor.
  Sin verificar en pantalla: Lanczos (las capturas son anteriores al presentador; el pipeline se crea sin errores).
  DLSS, XeSS y NIS no están: exigen descargar sus SDK (permiso del usuario).
- **Mods:** reemplazo y volcado de texturas en Vulkan (`ac6_vk_remaster.*`), mismas carpetas, claves y DDS que
  D3D12; además se acepta la clave de contenido y múltiplos enteros del tamaño, y un mod manda sobre la
  remasterización. Volcado idéntico byte a byte a D3D12 en 111 de 113 (las otras 2, vídeo). Reemplazo probado.
  Munición y barras de vida y velocidad, vistas funcionando. Solo texturas 2D.
- **Optimización:** las claves de pipeline se guardan en `cache/vk-shaders/pipelines.bin` (semilla
  `cache-seed/vk-pipelines.bin`, 359 de las 15 misiones) y se precrean al arrancar; antes un pipeline nuevo paraba
  hasta 113 ms en vuelo. En modo todo D3D12 no precarga pipelines ni crea recursos ampliados (-80 MB RAM, -30 MB VRAM).
- **Pruebas:** 15 misiones a 1.5x con los ajustes del usuario (1 % más lento: 11,6-14,1 ms),
  vuelo de 200 s, validación a 1.5x sin errores. Ojo: `-ComoUsuario` copia `ac6_skip_intro`, que desfasa `-Mision`;
  `comparar-usuario.ps1` ya lo apaga.
- **Queda:** ~120 ms al crear las imágenes al cargar la misión; ventana 21:9 real; guardado rápido en Vulkan;
  subida de 100-150 MB de texturas al entrar en vuelo (45-79 ms).

- **DLSS, XeSS y NIS (24/11/2026):** `present_effect` = dlss | xess | nis (launcher y F4), con calidad `ac6_upscale_quality` y `ac6_nis_sharpness`. En `ac6_fsr.cpp`, con las mismas entradas que FSR 3.1; si DLSS o XeSS no están, FSR 3.1. SDK en `Garuda-Vulkan\sdk` (DLSS 310.9.16, XeSS 3.0.2, NIS 1.0.3; fuera de git, CMake `AC6_UPSCALER_SDK_DIR`). M6 960p->1440p probada con los tres, sin ventana. Signo del jitter (`ac6_upscale_jitter_scale`): XeSS coherente con +1; DLSS no concluyente. Pruebas con ruido de FPS por la PC en uso.
- **Pendiente:** RTSS rotula D3D12 porque la entrega a pantalla es D3D12; presentar por Vulkan si el usuario lo pide.
- **Carpeta del recomp (24/11/2026):** `E:\AC6\Garuda-Vulkan` = launcher único `AC6 Vulkan.exe` (configura y JUGAR, fuerza Vulkan) + `juego` (la instalación, movida desde aquí) + `Source` (clon local de `vulkan-propio`: tras cada commit, `git pull` ahí) + `herramientas`, `localizacion`, `remaster`, `.gitignore`, `LEEME.md`. Sin GitHub como remoto; no subir todavía. `instalar.ps1` instala en su `juego`. Launcher: `build-config.ps1 -Vulkan -Destino E:\AC6\Garuda-Vulkan`. Compilado desde cero con `--compilar` (9 min). Los exe anteriores, en `respaldos\launcher-anterior`.
- **Accesos del escritorio:** «Ace Combat 6 - Vulkan» y «Ace Combat 6 - D3D12 (motor anterior)».
- **Motor visible:** rótulo 8 s al arrancar (30 s en rojo si Vulkan falla), título de la ventana y línea de nivel error en el registro. `ac6_vk_renderer` ahora es `todo` por defecto y se quitó del F4. La presentación final sigue pasando por D3D12: Afterburner/RTSS puede rotularlo D3D12.
- **Corregido:** sin `ac6_graphics_backend=d3d12` el juego usaba el backend Vulkan del SDK y el vuelo salía negro a 58 FPS; ahora el renderer propio lo fuerza.
- **Permiso de Windows:** es el firewall (sockets del juego), una vez por ruta de exe; Defender está detenido y Smart App Control apagado. La ruta nueva ya tiene regla. JUGAR crea la regla (entrada, solo Garuda.exe, solo red local) si no hay ninguna para esa ruta, con un aviso UAC; si se rechaza deja `juego\firewall-omitido.txt` y no insiste. Consulta: `--firewall-regla <exe>`. Creación real con UAC sin probar. Sin exclusiones de Defender.
- **Después:** entorno de trabajo más limpio, instalador (setup) y GitHub.
- **Presentación por Vulkan (24/11/2026):** `ac6_vk_swapchain.cpp` (dispositivo Vulkan propio en la misma tarjeta, texturas D3D12 compartidas, swapchain). El reescalado y los menús siguen componiéndose en D3D12. `ac6_present_api` = vulkan (defecto) | d3d12; si Vulkan falla, DXGI. Probado fuera de pantalla a 1280x720 (`probar.ps1 -FueraDePantalla -CapturaVentana N`): inmediato, mailbox, fifo y adaptativo, 84-87 FPS con tope de 90, igual que D3D12 (86); cambios de tamaño, ocultar/mostrar y capa de validación sin mensajes. Sin probar: pantalla completa real, VRR, Alt+Tab, AMD/Intel, rótulo de Afterburner. `--hidden` no presenta nada: no sirve para probar esto.
- **FSR 3.1 (24/11/2026):** se quitó el interruptor `ac6_fsr3_temporal` (F4 y código): FSR 3.1 es siempre temporal. La opción sigue.
- **FSR 3.1.6, Reflex y generación de cuadros (24/11/2026):** «FSR 3.1» pasa a «AMD FSR 3.1.6» (DLL de AMD en `sdk\FSR`): reescala antes del HUD (`ac6_fsr_prehud`) con vectores por objeto (`ac6_fsr_objects`); HUD nítido, visto en misiones 1, 6 y tutorial. `ac6_reflex` = off | on | boost (solo NVIDIA, presentación Vulkan) y `ac6_frame_generation`, en F4 y configurador, apagados por defecto. Ids de Reflex: 16 por cuadro (`ac6_reflex.h`); con Reflex o generación se presenta al momento (`PresentAtOnce`).
  - Medido en misión 6: generación, 60 FPS -> 120 imágenes/s a 1440p. Reflex: con carga normal apenas cambia (boost 33 -> 20 ms); GPU saturada (8K) 71 -> 33 ms. Con generación a 8K no ayuda (106 ms, 28 imágenes/s): sin resolver. A 8K con Reflex salen 36 imágenes/s de 45 FPS.
  - **Pipelines (25/11/2026):** `packaging/ac6/vk-pipelines.bin` ampliada de 359 a 514 (caché del usuario + pruebas); en juego, 513 precreados y 0 en espera (misión 6).
  - **Virus retirado (25/11/2026):** procesos y arranque quitados, 108 exes restaurados desde el original incrustado, cuarentena en `E:\Cuarentena-Mofksys`; nueva búsqueda en C/D/E/F/G/J sin infectados. Reinicio comprobado, sin rastro; cuarentena borrada. Falta que el usuario haga un examen sin conexión. Nota anterior (ya superada):
  - **PARADO (25/11/2026): virus Mofksys en el PC** (firma TJprojMain.exe; original oculto con nombre terminado en U+00A0). No compilar, instalar ni ejecutar hasta que el usuario limpie. Infectados: `Garuda-Vulkan\AC6 Vulkan.exe`, `AC6Recomp\Garuda.exe`, `AC6Recomp\Configurar AC6.exe`, `AC6Recomp-desarrollo\respaldos\version-20261123-045713\Garuda.exe`, Escritorio `Blaze-Setup-20261121-sin-datos.exe`; copia oculta en `ACX\build`. Después: volver a revisar y recompilar.
  - **Versión definitiva: la Vulkan** (decisión del usuario, 25/11/2026).
  - **Limpieza (25/11/2026):** en `Garuda-Vulkan` solo quedan `AC6 Vulkan.exe`, `juego`, `LEEME.md` y `.gitignore`; el clon Source y los SDK completos se borraron. El desarrollo usa `paquete\sdk`. Instalar: `build-config.ps1 -Vulkan` y `--compilar` (ya sin git pull).
  - **Compilador autónomo (25/11/2026, hecho):** `AC6 Vulkan.exe` (286 MB) lleva dentro código, herramientas y SDK (`empaquetar.ps1`; base en `AC6Recomp-vulkan\paquete`); extrae en `juego\comp`, compila y lo borra. Probado aislado desde cero: 13 min, misión 6 a 58,6 FPS. Sin probar: remasterización y traducción desde cero, y otra PC. D3D12 (receta, xsh, xpso) en `AC6Recomp-vulkan\d3d12-separado`; el código D3D12 sigue porque Vulkan lo usa para ventana y composición. El exe lleva SDK de AMD/NVIDIA/Intel: no publicarlo sin revisar licencias.
  - Sin probar tras el último cambio (se cortó a petición del usuario): misiones 1, 9, 11 y 12 con FSR 3.1.6, pausa, DLSS/XeSS/NIS (también con generación), Reflex + generación a 4K, prehud apagado. Instalado verificado (misión 6, 1440p, generación + Reflex): 55,5 FPS de juego, 113 imágenes/s, latencia 49 ms. Monitor de 60 Hz: la generación a 60 FPS no se aprecia.
- **Corregido:** al cerrar, acceso inválido en D3D12Core (se descargaba d3d12.dll con objetos globales vivos); se veía casi siempre con DLSS y XeSS.

- **Compilar para esta PC (Vulkan):** `Builder.cs` con `/define:AC6_VULKAN`: código en `AC6Recomp-vulkan\Source` (o `source` junto al exe), Vulkan SDK por winget si falta dxcompiler.dll, semilla `packaging/ac6/vk-pipelines.bin`, contenido desde la ISO (`herramientas/contenido`, `localizacion`) y precarga Vulkan (`ac6_precache_only`, partidas temporales). Probado en carpeta vacía y sin VULKAN_SDK: 9 min, 2788 shaders, M6 a 88,3 FPS. `Configurar AC6.exe --compilar` lo hace sin ventana. Sin probar: otra PC real y la instalación de herramientas con winget.

## Hoja de ruta hasta el motor 100 % funcional (revisada el 23/11/2026, 14:40)

Estado: ✅ hecho · 🔶 en curso · ⬜ pendiente. Cada paso se cierra con compilación, prueba oculta e
instalación en `juego`.

**Fase A: base y herramientas** (lo que más acelera todo lo demás)
1. ✅ Entorno aparte, rama `vulkan-propio`, Vulkan activado en el SDK (V0).
2. ✅ Esqueleto `ac6::vk`: cola, hilo de grabación, una imagen por D3DSurface, borrados (V1).
3. ✅ **Base del renderer: plume + XenosRecomp** (decidido por el usuario el 23/11/2026; integrado
   14:35).
3b. ✅ Rehacer `ac6::vk` sobre plume: dispositivo y cola de plume, imágenes por D3DSurface, borrados,
   envío por cuadro (sustituye al Vulkan directo de V1).
4. ✅ **Captura y reproducción de cuadros:** grabar las llamadas del renderer de N cuadros más una
   foto de la memoria del invitado, y reproducirlas sin el juego (cada cambio se prueba en segundos).
5. ✅ Validación Vulkan (`vulkan_validation_enabled` y validación de sincronización) en las
   pruebas cortas; RenderDoc con su API dentro de la aplicación (el SDK ya lo trae en `thirdparty/renderdoc`)
   y nombres de objetos y pases (VK_EXT_debug_utils).
6. ✅ Marcas de GPU por pase («breadcrumbs», VK_AMD_buffer_marker, también en NVIDIA) para saber en
   qué draw se pierde el dispositivo.

**Fase B: ganchos del juego completos**
7. ✅ Enganchar lo que falta: el draw en línea de quads 0x821DEED0 (vértices en el anillo: son los
   menús), BeginTiling/EndTiling 0x821E4630/0x821E4AD0, Swap 0x821F03B0, la espera a la GPU 0x821E64A8,
   rampas de gamma 0x821EB8B8/0x821EB998, creación de shaders 0x821DE508/0x821DE2D0 y carga del VS
   parcheado 0x821ECEB0/0x821ED0D0 (marca en 0x821ED594).
8. ✅ Valores de borrado de Resolve (pClearColor r10, ClearZ f1, ClearStencil 1.er argumento de la pila)
   y de BeginTiling.
9. ✅ Instantánea del estado del dispositivo por llamada (ya verificado al 99,995 % en 4a/4b) en la
   cola, en vez de leerlo en el hilo de grabación.

**Fase C: dibujar (sombra, sin presentar)**
10. ✅ Shaders: microcódigo → SPIR-V, caché por hash, traducción en segundo plano al crear el objeto
    shader (no en el primer draw).
11. ✅ Constantes: búferes uniformes desde el dispositivo (256 VS + 224 PS registros, banco de bool y
    loop, constantes de fetch), solo lo marcado como sucio (máscaras del dispositivo +0/+8).
12. ✅ Vértices e índices: lectura de la memoria del invitado con el intercambio de bytes de 32 bits
    (8in32), declaración de vértices desde las instrucciones vfetch ya parcheadas por D3D.
13. ✅ Texturas: destileado y conversión (BC, formatos de 16 y 32 bits), caché por dirección y hash
    de contenido, conversión de filas en varios hilos; los formatos 8_8_8_8 en BGRA.
14. ✅ Pipelines: estado de blend, profundidad, stencil (con máscara de escritura), cull, MSAA;
    renderizado dinámico y estado dinámico ampliado para tener pocos pipelines; compilación en
    hilos aparte; lista de pipelines guardada entre ejecuciones y construida al arrancar.
15. ✅ Resolves: copia de la superficie a una imagen por dirección de destino (a escala); las texturas
    que apuntan ahí la muestrean directamente; escritura a la memoria del invitado solo si la CPU la lee.
16. ✅ Copias entre superficies que el modelo exige (~31 por cuadro en vuelo), saltando las que tapa
    un quad entero; profundidad entre MSAA con un pase de remuestreo.
17. 🔶 Comparar contra el camino emulado: volcar superficies y resolves del título y los menús y
    compararlos con las capturas (con la reproducción del paso 4).

**Fase D: presentar y quitar la GPU emulada**
18. ⬜ Presentar la imagen del front buffer (escalada a la ventana) con el presentador Vulkan.
19. ⬜ Modo `menus`, luego hangar, luego vuelo (tiling predicado dibujado una sola vez a tamaño
    completo; MSAA 2x/4x; borrados de 4 muestras).
20. ⬜ **Sin GPU emulada:** el CP deja de ejecutar PM4; las esperas de D3D a la GPU se contestan
    vaciando nuestra cola (la función «¿seguir esperando?» 0x821E6AC8 devuelve 0); las copias de
    constantes al anillo (0x821EC478/0x821EC0D8) se saltan. Esto libera el hilo del CP y la CPU.
21. ⬜ Ritmo de presentación: intervalo de presentación del dispositivo (+13580: UNO en menús, DOS en
    misiones) y vblank.
22. ⬜ Las 15 misiones, cinemáticas, vídeos, hangar y menús sin diferencias visibles; sin errores de
    validación; sin tirones de compilación con la lista de pipelines.

**Fase E: mejoras sobre la consola**
23. ⬜ Escala decimal (1,5x = 1080p nativo) y resolución interna libre.
24. ⬜ FSR 3.1 en Vulkan (FidelityFX tiene backend Vulkan): vectores por objeto, máscara reactiva,
    jitter en el offset de clip, reinicio en cortes de cámara.
25. ⬜ Llevar a este renderer lo que ya tiene el port D3D12: pack HD de texturas, 16:9 y HUD,
    ajustes de efectos a resolución completa, menú F4, capturas, FPS sin límite.
26. ⬜ Pasar a ser el renderer por defecto e integrarlo en `AC6Recomp-desarrollo`.

## 23/11/2026, 14:40: estudio de GracemeriaRecomp y de la web

Hechos de su repositorio (solo hechos y arquitectura; su código es GPL-3 y no se copia):
- Su renderer está hecho sobre **plume** (renderbag, **MIT**), una capa de render sobre Vulkan y D3D12
  con librerías de pipelines; su traductor de shaders parte de **XenosRecomp** (hedge-dev, **MIT**),
  microcódigo Xenos → HLSL → DXC → SPIR-V, y luego añadieron un traductor directo a SPIR-V propio.
  Ambas licencias nos permiten usar esas bibliotecas con atribución: es el mayor atajo posible.
- No ejecutan la GPU emulada: D3D sigue llevando su estado y los ganchos leen el dispositivo; las
  esperas a la GPU pasan por 0x821E6AC8 y se contestan vaciando su cola.
- Dos hilos: cola de llamadas (instantánea del estado, ejecutada en orden por un hilo; se vacía donde
  el juego espera a la GPU) y grabación diferida de órdenes Vulkan en otro hilo.
- Shaders traducidos al crearse el objeto shader, no en el primer draw; lista de pipelines incluida
  en el ejecutable y construida al arrancar.
- Herramientas: captura y reproducción de cuadros sin el juego; marcas de GPU por pase; registro de
  cuadros de más de 50 ms con su causa.
- Datos del juego: banderas de Clear 1 << n color n, **0x10 profundidad, 0x20 stencil** (lo teníamos
  al revés en V1; corregido); D3DSurface +0x24: ancho = (v >> 18) + 1, alto = ((v & 0xFFFF) >> 3) + 1;
  Resolve: fuente en los bits 0-2 (0-3 color, 4 profundidad), 0x100 borra color, 0x200 profundidad;
  declaración de vértices: número de elementos en +24, elementos de 12 bytes desde +52; búfer de
  índices +0 bit 31 = índices de 32 bits.

De la web (Khronos, emuladores):
- Estado dinámico ampliado y renderizado dinámico reducen las variantes de pipeline (Ryujinx);
  VK_EXT_graphics_pipeline_library como alternativa contra los tirones de compilación (Dolphin);
  VK_EXT_shader_object como opción más radical (solo con renderizado dinámico, depende del driver).
- Capas de validación durante el desarrollo; RenderDoc con su API dentro de la aplicación para
  capturar justo un cuadro o un trozo.

## 23/11/2026: entorno creado

- Copia de `AC6Recomp-desarrollo` (Source sin `out`, herramientas, documentos, disco y partidas de
  prueba) en `E:\AC6\AC6Recomp-vulkan`.
- Git: rama local `vulkan-propio`, commit base `f0bba6f2`.
- `CMakePresets.json`: `REXGLUE_USE_VULKAN=ON` (con eso `ac6_graphics_backend` vale `vulkan` por
  defecto).
- `instalar.ps1` instala en `E:\AC6\AC6Recomp-vulkan\juego`, nunca en `E:\AC6\AC6Recomp`.

## 23/11/2026, 14:10: V0 y V1 hechos

- **V0 (base Vulkan):** compila a la primera con `REXGLUE_USE_VULKAN=ON` (configurar 64 s, compilar 281 s).
  El backend Vulkan del SDK arranca y dibuja la intro (`registros/prueba-20261123-135419`, 40 FPS de media
  en menús y cinemáticas) y llega al vuelo de la misión 1 (53 FPS de media en vuelo; con la capa en sombra).
  - Fallo al cerrar en esa primera prueba: el hilo VSync llama a `GraphicsSystem::MarkVblank`
    (`graphics_system.cpp:568`) cuando el procesador de comandos ya está apagado, tras
    «INDIRECT RINGBUFFER: Failed to execute packet». En la segunda prueba no salió. Pendiente.
  - Aviso del SDK: «Skipping Vulkan frame presentation due to async placeholder draw usage» (compilación
    asíncrona de pipelines).
- **V1 (esqueleto de la capa `ac6::vk`):** `Source/src/vk/ac6_vk.h/.cpp`, cvars `ac6_vk_renderer`
  (`off` | `sombra`) y `ac6_vk_scale`.
  - Hilo del juego → cola de registros (enlaces de superficies, Clear con color/Z/stencil del juego,
    Resolve, fin de cuadro) → hilo de grabación propio sobre el dispositivo Vulkan del SDK (cola
    compartida con su mutex, VMA propio, 3 cuadros en vuelo, marcas de tiempo).
  - Una VkImage real por clave de D3DSurface (a `ac6_vk_scale`); borrados reales con el valor del juego;
    modelo de copias entre superficies.
  - Funciones que el cargador del SDK no trae (vkCmdClearDepthStencilImage, vkCmdWriteTimestamp,
    vkGetQueryPoolResults, vkCmdCopyImage) se cargan con vkGetDeviceProcAddr.
  - Prueba (`registros/prueba-20261123-140052`, misión 1, 40 s de vuelo): en vuelo 26 imágenes (54,8 MB),
    ~1250 draws, 77 enlaces, 85 resolves (3 con borrado), **~31 copias entre superficies por cuadro**
    (igual que el modelo de 4c.2 paso 1), 1 borrado de Z/stencil por D3DDevice_Clear; GPU de la capa
    0,007 ms. Sin fallo al cerrar.
  - Instalado en `juego` (Garuda.exe 1850025CCCBF). Commit `01a7fbe0` (rama `vulkan-propio`).
- **Hallazgos para V2:**
  - En menús la capa solo ve 2-40 draws por cuadro: los menús 2D deben de usar llamadas de dibujo que no
    enganchamos (probablemente DrawVerticesUP / DrawIndexedVerticesUP). Hay que engancharlas: V2 son
    justo los menús.
  - Casi todos los borrados de profundidad del vuelo no pasan por D3DDevice_Clear (1 por cuadro): vienen
    de Resolve con borrado (0x200/0x300, 3 por cuadro) y de quads de borrado. Para el valor: argumentos de
    Resolve (pClearColor r10, ClearZ f1, ClearStencil en la pila; por confirmar con una sonda).
  - Las banderas de D3DDevice_Clear deducidas: 0x1-0x8 TARGET0-3, 0x10 STENCIL, 0x20 ZBUFFER (en vuelo
    se ve 0x30; en menús 0x1).
- **Siguiente (V2):** enganchar las llamadas UP, valores de borrado de Resolve, traducción de shaders a
  SPIR-V y texturas para dibujar en sombra el título y los menús; volcar las superficies y compararlas
  con las capturas.

## 23/11/2026, 14:45: corrección de las banderas de Clear

- `ac6_vk.cpp`: 0x10 = profundidad y 0x20 = stencil (antes al revés). Compilado, probado
  (`registros/prueba-20261123-140635`: en vuelo 26 imágenes, ~1330 draws, 31 copias, 1 borrado Z/stencil
  por cuadro) e instalado en `juego` (Garuda.exe CB95531B614D).
- El fallo al cerrar del hilo VSync (`GraphicsSystem::MarkVblank` con el procesador de comandos ya apagado)
  volvió a salir: 2 de 3 pruebas con el backend Vulkan del SDK. Es del SDK, no de la capa; se resolverá
  cuando dejemos de usar su GPU emulada (paso 20) o con un arreglo en el orden de cierre.

## 23/11/2026, 14:40: paso 3 hecho (plume + XenosRecomp) y cierre sin fallos

- **Bibliotecas** (descargadas con permiso del usuario, MIT, créditos en `documentos/ATTRIBUTION.txt` y
  licencias en `juego/licencias`):
  - `thirdparty/plume` (renderbag, commit 230c502). Target propio `ac6_plume`: solo `plume_vulkan.cpp`,
    con el volk y el VMA que ya compila el SDK (`AC6_PLUME_SHARED_LOADERS`; el SDK no usa el estado
    global de volk y su VMA acepta punteros externos). Parche mínimo: sin VMA_IMPLEMENTATION ni
    VOLK_IMPLEMENTATION en ese modo, y carga propia de `vkCreateWin32SurfaceKHR` (el volk del SDK se
    compila sin la plataforma Win32). NOMINMAX y WIN32_LEAN_AND_MEAN.
  - `thirdparty/xenosrecomp` (hedge-dev, commit 70a084c). Target `ac6_xenosrecomp`:
    `shader_recompiler.cpp` como biblioteca, con `src/vk/xenos_pch.h` (su pch sin smol-v, zstd ni DXC).
    DXC aún no: llegará con el paso 10 (cargar `dxcompiler.dll` en tiempo de ejecución).
  - Sonda `ac6_vk_probe` (`src/vk/ac6_vk_base.cpp`): plume crea su instancia y dispositivo en la
    RTX 3070 Ti junto al del SDK (8017 MB, raytracing, posiciones de muestra, indexado de descriptores
    y dirección de búfer sí; modos de resolve no) y XenosRecomp enlaza.
- **Fallo al cerrar, resuelto:** la causa era nuestro `gpu_progress` (espera con WaitOnAddress).
  `TerminateTitle` mata con TerminateThread hilos del juego dormidos en WaitOnAddress; Windows deja su
  nodo (en la pila liberada) en la lista de espera y el siguiente `WakeByAddressAll` fallaba en ntdll,
  desde el hilo VSync o desde el del CP. Arreglo en el SDK:
  - `gpu_progress::stopping`: desde TerminateTitle nadie se registra ni se despierta; TerminateTitle
    espera (hasta 100 ms) a que no quede nadie dormido antes de matar hilos.
  - `KernelState::title_terminating()`: el hilo VSync deja de lanzar interrupciones y el CP deja de
    ejecutar PM4 durante el cierre. `GraphicsSystem::Shutdown` para el hilo VSync antes del CP.
  - Resultado: 4 de 4 cierres limpios (código 0), antes 3 de 4 con fallo. Vuelo de la misión 1 a 55 FPS,
    0 tirones (`registros/prueba-20261123-143447`).
  - **El mismo fallo debe de estar en `AC6Recomp-desarrollo`** (mismo `gpu_progress`): sus pruebas
    D3D12 también fallan al cerrar. Pendiente portar el arreglo allí.
- Instalado en `juego` (Garuda.exe 5FBE788277F6). Commit `ef930aa7`.
- **Siguiente:** 3b (rehacer `ac6::vk` sobre plume) y 4 (captura y reproducción de cuadros).

## 24/11/2026, 05:15: paso 17, la hipótesis de las constantes era falsa (instalado EC913245B022)

- Implementado `ScanPm4` en `OnDraw` (cvar `ac6_vk_pm4_consts`, **desactivada por defecto**): lee
  paquetes PM4 desde el cursor de device+48. No es fiable: el búfer tiene restos viejos tras el
  cursor y el análisis se desalinea (~1,4 M cabeceras malas cada 5 s; casi no hay SET_CONSTANT ALU,
  solo de registros).
- **Sonda en el CP emulado** (`command_processor.cpp`, con `--ac6_cp_literal_probe=true`): en cada
  draw de rect list registra VS c0/c1 y PS c0/c1 y el paquete que los escribió por última vez.
  Resultado: **el camino D3D12, que pinta bien, ve las mismas constantes** que nosotros (VS c0
  -0.817, 2.52…; PS c0 = 0; escritas por registros tipo 0). Las constantes no son la causa.
- Quitado el experimento `ac6_vk_debug_rect_nodepth`.
- **Siguiente:** buscar por qué el pase C0C7 no escribe píxeles con otras causas: lectura de las
  constantes en el shader traducido (¿el VS usa c0 realmente?, literales, bool/loop), la textura que
  lee (¿resolve 1B290000 enlazado a su fetch?), formato o máscara del destino, y el estado del
  blend. Comparar con el volcado del CP draw a draw.

## 24/11/2026, 04:30: paso 17, depuración de la imagen (sin instalar, sin commit)

- Hecho en `ac6_vk.cpp` (compilado y probado, aún sin instalar):
  - **Listas de rectángulos (prim 8):** `ExpandRects`. Cada 3 vértices pasan a 2 triángulos; el
    cuarto vértice es a + b - esquina en los atributos float, y la esquina es la opuesta a la arista
    más larga de la posición. Van sin culling.
  - **Resolve de profundidad:** `ResolveDepth`, un pase propio (HLSL compilado con DXC al usarlo por
    primera vez, `shaders::CompileHlsl`) que lee la muestra 0 (`Texture2D`/`Texture2DMS`) y la
    escribe en R32_FLOAT como destino del resolve.
  - **Borrados entre superficies:** si el origen está recién borrado y sin dibujar, el destino se
    borra con el mismo valor en vez de copiarse. El borrado del tiling se anota en la superficie
    original.
  - Se respeta `PA_CL_CLIP_CNTL` CLIP_DISABLE y `PrepareTextures` usa `FindShader`.
  - Depuración: traza con el detalle de cada rectángulo (estado, entradas, posiciones, viewport,
    scissor, constantes, hash del PS y texturas), volcados `vk-paso-NNN-*` tras cada resolve y
    cada rectángulo, `vk-res-*` de todos los destinos y la cvar
    `ac6_vk_debug_rect_nodepth` (experimento).
- Resultado: la escena 3D ya se dibuja (resolve 1B290000: avión y suelo, con texturas y colores
  todavía mal), pero no llega a la imagen final.
- **Causa encontrada:** todos los rectángulos de posproceso ven las mismas constantes ALU (el VS, la
  matriz de un draw 3D anterior; el PS, c0 = 0). Esos pases escriben sus constantes **directamente
  en el búfer de comandos** con paquetes PM4 `SET_CONSTANT` (cabecera ...2D01, emitida en
  0x821DA698, 0x821E2BB8, 0x821EBD40 y 0x821ED210 de D3D, y en el código del juego 0x8215E068 y
  0x82183DB8), sin pasar por la sombra del dispositivo (`device+0x780`) que leemos en `OnDraw`. Por
  eso el pase de restauración C0C7 no escribe ningún píxel (posición × constantes viejas) y el
  bloom sale amarillo.
- **Siguiente:** en `OnDraw`, recorrer el búfer de comandos escrito desde el draw anterior (puntero
  de escritura en device+48) y aplicar los `SET_CONSTANT` de 0x4000-0x47FF sobre la copia de
  constantes. También servirá para el paso 20 (sin GPU emulada). Referencia: Xenia,
  `command_processor.cc` (`PM4_SET_CONSTANT`/`LOAD_ALU_CONSTANT`).

## 24/11/2026, 03:05: hilo de grabación a 5,9 ms por cuadro en vuelo (instalado 55D812DE9708)

- **60 cuadros/s confirmados en vuelo** (misión 1, ~1030 draws por cuadro, 0 registros descartados).
  Hilo de grabación: 13-15 ms (solo con el arreglo de texturas) → **5,9 ms**.
- Arreglos (`ac6_vk.cpp`):
  - **Índices de los quads:** se leían del anillo de índices, que está en memoria de subida
    (combinación de escritura, sin caché). Ahora se leen de la memoria del juego
    (`draw_index_guest`). La grabación baja de ~7 a 0,8 ms. **Regla: nunca leer de un búfer de subida
    mapeado.**
  - `FindShader`: caché de `shaders::FindObject` (mutex) por objeto, que se vacía con cada `kShader`.
    Los vértices bajan de 3,0 a 2,45 ms.
  - `NeededVertices` (recorre los índices) solo se calcula para los búferes que se rellenan durante
    el cuadro.
  - Ya no se repite en cada draw lo que no cambia: framebuffer (en plume, `setFramebuffer` cierra
    el render pass), conjuntos de descriptores, búfer de índices, viewport y scissor.
  - `ModelWrite`: atajo `owns_all` si la superficie ya es dueña de todos sus bloques de EDRAM.
  - **Corrección:** `RB_STENCILREFMASK` (referencia y máscaras de stencil) entra ahora en la clave
    del pipeline; antes, dos draws con distinto stencil podían compartir pipeline.
- Medidas nuevas en el registro: «hilo por partes» y «grabación por tramos».
- Ahora, por cuadro: vértices 2,5, texturas 1,5, grabación 0,8, estado 0,4, resto 0,5 ms. Hay margen;
  lo siguiente es la imagen (paso 17), no más rendimiento.
- Lista de pasos corregida: del 12 al 16 hechos y el 17 en curso.

## 24/11/2026, 02:00: comprobación de texturas escalonada (instalado 646AE137D30B)

- Las texturas ya se comprobaban una vez por cuadro: los 118 MB eran ~220 texturas distintas, y lo
  que costaba era el propio XXH3. Ahora (`GetTexture`), una textura sin cambios en 60 cuadros solo
  se comprueba entera uno de cada 8 cuadros (escalonado por su clave). En los demás se usa
  `SampleHash` (3 trozos de 1 KB: principio, centro y final), y si la muestra cambia se comprueba
  entera en el acto. Riesgo: un cambio en una textura estable que no toque la muestra tarda hasta
  8 cuadros en verse.
- Prueba (`registros/prueba-20261124-015453`): coste por uso de textura 4,9 → 1,4 µs; hilo
  9-10 ms por cuadro y 0 registros descartados. **La escena no es comparable:** ~470 draws por
  cuadro a 30 cuadros/s, frente a ~1600 antes (la captura de las 149 s ya dice «vuelo»). Hay que
  medir en el mismo punto del vuelo que la prueba anterior para confirmar los 60.
- Primera prueba descartada (`prueba-20261124-015158`): la ruta se desvió al menú de guardar partida
  (copia de prueba).
- Ahora, por draw: grabación ~8 µs y vértices ~6 µs. Son lo siguiente que hay que atacar.

## 24/11/2026, 01:30: hilo de grabación medido por partes (sin instalar)

- `ac6_vk.cpp`: `ProcessDraw` acumula el tiempo por fase y `MaybeReport` escribe
  «AC6 VK hilo por partes (ms por cuadro)».
- Vuelo de la misión 1 (`registros/prueba-20261124-012634`, ~1600 draws por cuadro, 28-32 cuadros/s,
  hilo ocupado 31-36 ms por cuadro, otra vez con registros descartados):
  - **grabación del draw 15-18 ms** (lo más caro; ~10 µs por draw en plume/Vulkan);
  - **texturas 10-11 ms**: 2200 usos y **118 MB comprobados con XXH3 por cuadro** con 0 MB
    subidos. Se comprueban en cada uso, no una vez por cuadro;
  - vértices 4,5 ms (1 ms de XXH3; el anillo de dinámicos se queda sin sitio 1567 veces);
  - estado 0,9, constantes 0,4 y resto de órdenes 0,9 ms.
- Esta vez el juego iba a ~30 cuadros/s, frente a ~45 en la prueba anterior: puede ser la carga de
  la máquina o el propio temporizador. Hay que repetir la medida después de cada arreglo.
- **Siguiente, por orden:** (1) comprobar cada textura una vez por cuadro (`checked_frame`, como
  los vértices), con lo que deberían bajar ~10 ms; (2) ver qué cuesta en `RecordDraw` (enlaces de
  descriptores y pipeline repetidos, barreras) y evitar lo que se repite; (3) agrandar el anillo
  de dinámicos.

## 24/11/2026, 00:15: tiling a tamaño completo y hilo de grabación más rápido (instalado 8FC9905130D2, commit eb07634d)

- **Tiling:** entre `kTilingBegin` y `kTilingEnd`, las superficies enlazadas al empezar se tratan a
  tamaño completo (unión de los bloques: `(0,0)-(640,720)` + `(640,0)-(1280,720)` → 1280×720 2x).
  Bind, borrados, resolves y draws usan la clave ampliada (`Expand`), y el borrado de los resolves
  dentro del tiling es a superficie completa. Esas imágenes no entran en el modelo de la EDRAM.
  Comprobado en la traza: los resolves `0x14`/`0x200` salen ya de `C p1280 h720 2x`.
- **Hallazgo grave:** en vuelo, el hilo de grabación no daba abasto: 8-11 cuadros/s y millones de
  registros descartados en la cola. Con la cola desbordada se pierden binds, resolves y tilings
  sueltos, así que la imagen no puede salir bien hasta resolverlo.
  - Causa 1: en cada draw se recorría la caché entera de búferes de vértices (6356) para saber el
    tamaño. Ahora el tamaño va en el enlace.
  - Causa 2: el juego tiene búferes de vértices comunes (1,8-3 MB) y en cada draw enlaza la misma
    zona empezando en su primer vértice (base +0x60…). Cada draw era un búfer nuevo, copiado entero.
    Ahora la caché va por **dirección final**: un búfer por zona y enlace con desplazamiento. Los que
    se rellenan durante el cuadro (≥3 comienzos) se copian enteros al anillo del cuadro una vez y
    luego cada draw copia solo los bytes que lee (máximo índice + 1). Los que cambian sin rellenarse
    también van al anillo (64 MB por ranura), sin crear búferes de Vulkan.
  - Resultado (`registros/prueba-20261124-000754`): 9 → ~45 cuadros/s; hilo 21-23 ms por cuadro;
    búferes en caché 6356 → 328; XXH3 de vértices 4,5 → 0,7 ms. **Sigue habiendo registros
    descartados (~1 M):** falta otro factor ×2 para llegar a 60.
- La imagen propia sigue sin escena (solo HUD con líneas estiradas).
- **Siguiente:** medir por partes el hilo de grabación (texturas: ~118 MB comprobados por cuadro;
  constantes: 5 MB por cuadro; grabación de draws) hasta que no se descarte nada; después, volver
  a comparar la imagen.
- **Decidido (24/11):** primero llevar el hilo de grabación a 60 cuadros/s sin registros
  descartados (mientras se descarten, ninguna comparación de imagen ni prueba con aserciones es
  fiable); justo después, adoptar el plan «x360_renderer» adaptado. Medir antes de reestructurar
  evita mover a la biblioteca estática un cuello de botella sin entender. Plan adoptado:
  - `ac6::vk` como biblioteca estática y un ejecutable de prueba fuera de pantalla con aserciones de
    píxel y validación;
  - SPIR-V de los 2787 shaders generado al compilar;
  - catálogo fijo de pipelines creado al iniciar, con diagnóstico de las combinaciones que falten
    y sin crear pipelines al dibujar;
  - casos acotados comparados por píxel con D3D12.

## 23/11/2026, 23:45: depuración de la imagen (parado a petición del usuario)

- Nueva traza de un cuadro (automática en el primer volcado en vuelo pasados 120 s, con
  `--ac6_vk_dump_seconds`): superficies, draws, borrados, tiling y resolves en orden, en
  `ac6recomp.log` («traza de un cuadro»). Ejemplo: `registros/prueba-20261123-234152`.
- **Causa principal de que falte la escena:** se dibuja con **tiling predicado**. `TILING inicio 2
  bloques` en `C p640 h720 2x + Z b720 p640 h720 2x`, 744 draws, y resolves `0x14` (profundidad) y
  `0x200` (color + borrado de Z). La pantalla 1280×720 2xMSAA se parte en 2 bloques de 640 de ancho;
  la GPU repite los draws por bloque con desplazamiento de ventana, pero al renderer propio le llegan
  una sola vez. Dibujamos en una imagen de 640 con coordenadas de 1280 y el Resolve copia media
  escena.
- **Siguiente (sin empezar):** mientras dure el tiling, tratar la superficie a tamaño completo (unión
  de los rectángulos de bloque de `kTilingBegin`, `c.rects`): ajustar pitch/alto de las claves en
  bind, borrado, resolve y draw entre `kTilingBegin` y `kTilingEnd`. Después, volver a comparar con
  `--ac6_graphics_backend=d3d12 --ac6_vk_dump_seconds=10`. Luego rectángulos/puntos y las líneas
  estiradas del HUD.
- Otras pasadas vistas en el cuadro: ~30 draws sueltos en `C p400 h384` con un resolve cada uno
  (pantallas pequeñas/radar), pasada 4xMSAA `C p640 h360 4x` (126 draws), `C p240 h144 4x`
  (160 draws), `C p320 h180` y la final `C p1280 h720 1x`.

## 23/11/2026, 23:10: pasos 16 y 17 hechos (instalado FA359E6ADF01, commits 43192176 y a83272c7)

- **Paso 16:** al dibujar en una superficie cuyos bloques de EDRAM escribió otra del mismo formato,
  pitch y MSAA, se copian las filas comunes (~3 por cuadro). Sin hacer (~26 por cuadro): las que
  necesitan reinterpretar la EDRAM entre formatos/MSAA (compute). Combinaciones vistas:
  `Z p240 4x <- C p1280 1x`, `C p640 2x <- C p1280 1x`, `C p640 2x <- C p240 4x`,
  `Z p640 2x <- Z p1280 1x`, `C p640 h1440 1x <- C p640 h720 2x`, `C p320 h180 <- C p640 h1440`.
- **Paso 17:** `--ac6_vk_dump_seconds=N` vuelca la imagen del renderer propio (copia del Resolve del
  front buffer leída de vuelta) como `vk-t*.bmp` junto a las capturas del motor actual, con el mismo
  reloj. **La referencia debe ser `--ac6_graphics_backend=d3d12`**: con el backend Vulkan del SDK las
  capturas del motor actual salen negras salvo el HUD.
- Arreglado: búferes de vértices de hasta 64 KB se comprueban en cada uso (el juego los reescribe
  varias veces por cuadro); los grandes, una vez por cuadro.
- **Primera comparación** (`registros/prueba-20261123-230241`, t130 vuelo): el motor propio solo
  muestra parte del HUD (marcos, radar, mira) en su sitio, con muchas líneas estiradas hacia la
  esquina superior izquierda. Faltan el mundo, el avión, el texto y los sprites. Sospechas, por orden:
  1. La cadena de posproceso: la escena se pinta en superficies MSAA (p640 2x, p240 4x) y pasa por
     copias de EDRAM entre formatos que aún no hacemos (paso 16 incompleto) antes del Resolve final.
  2. Rectángulos (prim 8, ~34 por cuadro) y puntos sin dibujar: texto y sprites.
  3. Las líneas estiradas: vértices a cero (entradas sin parche) o índices; revisar un draw de HUD
     con la captura del paso 4 y RenderDoc.
- Paso 18 (presentar en la ventana) pendiente: no tiene sentido hasta que la imagen se parezca.
- Siguiente: depurar la imagen (sospechas 1-3) con capturas y RenderDoc; luego paso 18.

## 23/11/2026, 22:50: paso 15 hecho, primera versión (instalado 2DACF42E0DF5, commit 40570c23)

- El Resolve de color copia la imagen de la superficie (o la resuelve si es MSAA) a una textura
  propia, a la escala del renderer. Clave: dirección **física** de la textura de destino (la
  constante de fetch del objeto D3DTexture está en +0x1C y guarda la dirección virtual, 0xBAB6…; la
  GPU usa la física). `GetTexture` mira primero esas copias.
- Vuelo de la misión 1 (`registros/prueba-20261123-224747`): ~45 resolves por cuadro, 33 destinos,
  ~139 lecturas de textura desde ellos, 0 errores de validación.
- Sin hacer: resolves de profundidad (~2 por cuadro; las texturas k_24_8), rectángulo de origen y
  punto de destino (se copia la imagen entera), destinos de tamaño distinto del origen.
- Siguiente: paso 16 (copias entre superficies que comparten EDRAM).

## 23/11/2026, 22:45: paso 14 hecho, primera versión (instalado F1E1441403AF, commit d123b5bd)

- Layout: constantes push (direcciones VS, PS y compartidas, 24 B) y los 4 conjuntos del paso 13.
- Pipelines cacheados por VS, PS, primitiva, vértices (formato, offset, zancada), destinos, MSAA y
  estado: RB_DEPTHCONTROL (Z y stencil por cara), RB_BLENDCONTROL0, RB_COLOR_MASK,
  PA_SU_SC_MODE_CNTL (cull y cara delantera), prueba alfa (RB_COLORCONTROL ≥/> con
  `SPEC_CONSTANT_ALPHA_TEST`) y normales R11G11B10.
- Viewport desde PA_CL_VPORT_* (el VS ya invierte Y con `-fvk-invert-y`: altura = -2·yscale),
  scissor de ventana (PA_SC_WINDOW_SCISSOR), todo a la escala de la imagen.
- Solo RT0 y profundidad (la profundidad se descarta si su tamaño no coincide). Listas de quads a
  triángulos con índices de 32 bits en el anillo.
- plume: faltaban R32G32_UINT/SINT en `toVk`; añadidos R8G8B8A8/R16G16/R16G16B16A16 USCALED y
  SSCALED (vértices enteros que el shader lee como float); `DEVICE_ADDRESSABLE` no ponía
  `SHADER_DEVICE_ADDRESS` (error de validación desde el paso 11: el dispositivo se perdía al dibujar).
- Arreglado: los borrados cambian el framebuffer; ahora se fija en cada draw.
- Validación: con `--ac6_graphics_backend=d3d12 --ac6_vk_validation=true` (con el backend Vulkan del
  SDK su swapchain aborta). Vuelo de la misión 1 (`registros/prueba-20261123-223918`): **~1120 draws
  grabados por cuadro, 0 errores de validación**. Sin hacer: puntos (~28), rectángulos (~34),
  ~29 sin VS/PS; MRT (RT1-3); coordenadas de pantalla (VTE).
- 177 pipelines en el vuelo, creados en el hilo del renderer (tirones de 10-50 ms la primera vez):
  falta la caché en disco de pipelines del renderer propio.
- Siguiente: paso 15 (resolves).

## 23/11/2026, 22:20: paso 13 hecho, primera versión (instalado D22D9B155CD6, commit 5a3cbd28)

- XenosRecomp anota qué constantes de fetch de textura (0-31) y con qué dimensión usa cada shader
  (caché de shaders v7).
- Caché de texturas por (dirección, formato, tamaño, pitch/tiling, swizzle, dimensión), comprobada
  con XXH3 una vez por cuadro. 2D y cubo, **solo el nivel base** (faltan mips y 3D). Sin tiling con
  `texture_util::GetTiledOffset2D` del SDK; intercambio de bytes según el endian de la constante.
  Swizzle de Xenos en la vista. Formatos: 8, 8_8, 8888, 2_10_10_10, DXT1/3/5, DXN, DXT5A, 16 y 32
  (float y unorm). Signo de componentes sin aplicar todavía.
- Samplers desde la constante (bordes, filtros, anisotropía), cacheados (~30).
- 4 conjuntos de descriptores sin límite (2D, 3D, cubo: 8192; samplers: 1024), índice 0 = textura
  negra. Los índices van al bloque compartido (32 por dimensión y samplers en +384); se resube solo si
  cambian.
- Vuelo de la misión 1 (`registros/prueba-20261123-221136`): ~1600 usos por cuadro, 290 texturas,
  0 no válidas; sin soportar solo k_24_8 y k_24_8_FLOAT (profundidad resuelta: paso 15).
- Arreglado: `Destroy` soltaba el dispositivo antes que búferes y texturas (0xC0000409 al cerrar).
- Ojo: con `--ac6_vk_validation=true` el SDK aborta al crear su swapchain con la ventana oculta
  (`VulkanPresenter::CreateSwapchainForVulkanSurface`); no es del renderer propio.
- Siguiente: paso 14 (pipelines y draws).

## 23/11/2026, 22:00: paso 12 hecho (instalado 2312B20CFCD1, commit df02857c)

- **Clave:** el microcódigo que traducimos (el del contenedor) trae las vfetch con formato, offset y
  zancada a 0: D3D los parchea al enlazar la declaración de vértices. XenosRecomp guarda ahora la
  posición de cada vfetch (y de la última completa) y en cada draw se leen ya parcheadas del
  microcódigo del VS (dirección virtual de `object+kVsLiteralBase` + `physicalOffset` de la tabla
  Shader). Las ranuras de fetch van desde la 95 hacia abajo, como en todo D3D de 360.
- Caché de shaders v6 (8 palabras por entrada de vértice).
- Búferes de vértices por (dirección, tamaño), comprobados con XXH3 una vez por cuadro y con copia
  nueva si cambian (el viejo se retira tras `kFrameSlots` cuadros); sin uso 10 s, fuera. Índices en
  un anillo de 32 MB por cuadro (8in16 o 8in32 según el bit 31 del objeto).
- Vfetch con formato 0 (la declaración no trae ese elemento): búfer de ceros con zancada 0, ~93 por
  cuadro. Formatos 31 y 32 leídos como uint4: R32 y R32G32.
- Vuelo de la misión 1 (`registros/prueba-20261123-215855`): **100 % de los draws listos** (~1250 por
  cuadro), 0 fetch no válidas, 0 formatos sin soportar.
- **Coste a vigilar:** ~210 MB comprobados y ~25 MB subidos por cuadro, 4-5 ms de XXH3 en el hilo
  del renderer. Mejoras posibles: búferes dinámicos del juego a un anillo sin caché, comprobar solo
  el rango usado por el draw, o vigilar escrituras de página.
- Siguiente: paso 13 (texturas).

## 23/11/2026, 20:45: paso 11 hecho (instalado 12C1B9414027, commit 09223e88)

- Constantes bool y loop del dispositivo: **+0x2780** (8 palabras de bool y 32 de loop desde +0x27A0).
  Sonda en `ac6_native_verify` (quitada después): el registro 0x4927 estaba en +0x281C en 106 563 de
  106 568 muestras. En la misión 1 los bools valen siempre 0: hay que confirmar su orden de bits
  cuando aparezcan.
- Instantánea por draw ampliada con esas 40 palabras (formato de captura v5).
- Por cada ranura de cuadro, un anillo de 16 MB en memoria de subida con dirección de dispositivo.
  Por draw: VS c0-c255 (4 KB) y PS c0-c223 (3,5 KB), cada mitad solo si cambió (comparando con
  una copia en la CPU), y el bloque compartido (1 KB: índices de textura y sampler a 0 hasta el
  paso 13; g_Booleans en +512 = bools 0-15 del VS | bools 0-15 del PS << 16). Las direcciones
  quedan en `Renderer::draw_consts` para las constantes push del paso 14.
- Vuelo de la misión 1: 58,8 FPS, 4,3 MB de constantes por cuadro, 0 desbordes, compartidas 3
  veces por cuadro.
- Arreglado: los contadores «sin constantes» y «sin shader» no se reiniciaban (el ~300 000 de antes).
  Quedan 29 draws por cuadro sin VS o PS: revisarlos en el paso 14.
- Raro: con `--ac6_graphics_backend=d3d12 --ac6_native_verify=true`, en vuelo la coincidencia baja
  del 100 % al 5 % y aparecen bandas de tiling (antes: 99,995 % y sin tiling). Por investigar.
- Siguiente: paso 12 (vértices e índices).

## 23/11/2026, 16:55: pasos 8, 9 y 10 hechos (instalado C9C566B13600)

- Paso 10: los 12 shaders que fallaban, arreglados en nuestra copia de XenosRecomp (traductor v4):
  - Texturas del shader de vértices (s16-s31) sin nombre en la tabla: macros `sN_*DescriptorIndex`
    para las 32 ranuras. **Nueva disposición de SharedConstants:** 32 ranuras por dimensión (128 B),
    samplers en +384, `g_Booleans` y demás desde +512 (el paso 11 debe rellenarlo así).
  - Entradas de vértice sin ubicación (NORMAL1…): tabla ampliada (16-22) y el resto desde 23 en
    orden de aparición (el paso 12 debe usar la misma tabla).
  - Exportación a un interpolador que no existe (iterador inválido: «bad allocation» y bytes nulos):
    va a una variable local `oUnused`.
  - En el VS no hay LOD implícito: `AC6_VERTEX_STAGE` → `SampleLevel(…, 0)`.
  - Resultado: 2787 de 2787 traducidos, 0 fallos (`registros/prueba-20261123-165043`).
- Pasos 8 y 9 probados en vuelo (misión 1, `--ac6_vk_renderer=sombra`): 58,9 FPS de media, 1124
  draws, 123 pares VS/PS, 85 resolves (3 con borrado), 32 copias por cuadro; cierre limpio.
- `instalar.ps1` copia `dxcompiler.dll` (y `dxil.dll` si existe) desde `%VULKAN_SDK%\Bin`.
- Dato raro para el paso 11: el contador «sin shader» del estado por draw da ~300 000 (acumulado,
  no por cuadro); revisarlo.
- Siguiente: paso 11 (constantes). Encargos del usuario en cola, por orden: pack HD de aviones
  (modelos 3D, sin empezar) y precargador de shaders y pipelines en el compilador.

## 23/11/2026, 16:45: pasos 5, 6 y 7 hechos; 8, 9 y 10 escritos (cortado a petición, sin instalar)

- Paso 5: `ac6_vk_debug.cpp`: validación (`ac6_vk_validation`, con validación de sincronización),
  nombres y etiquetas VK_EXT_debug_utils, RenderDoc por su API (`ac6_vk_renderdoc`; RenderDoc no está
  instalado en este equipo). Reproducción con validación: 0 errores; en el juego, 0 errores con
  `--ac6_graphics_backend=d3d12`. Límite: con el backend Vulkan del SDK la capa de validación aborta
  («VkDevice dispatch handle was not found»): validar con la reproducción o con el SDK en D3D12.
- Paso 6: marcas de GPU (VK_AMD_buffer_marker, `ac6_vk_breadcrumbs`); si se pierde el dispositivo,
  el informe dice en qué operación de qué cuadro.
- Paso 7: ganchos de Swap, BeginTiling/EndTiling, espera a la GPU, gamma, creación de VS/PS y quads
  en línea. Swap marca el cuadro (1,00 por cuadro). AC6 no usa tiling (0 por cuadro). Falta la carga
  del VS parcheado 0x821ECEB0/0x821ED0D0.
  Bisección de una supuesta regresión: era ruido. La ruta `-Mision 1` llega a volar ~1 de cada 2 veces
  con cualquier exe (también el viejo); un proceso ajeno (`hookshot`, 7 GB) carga la máquina.
  Regla: no compilar durante las pruebas con guion; repetir antes de culpar al código.
- Paso 8 (escrito, compilado, sin probar a fondo): Resolve borra con sus valores (color D3DVECTOR4 en
  r10, Z en f1, stencil en la pila r1+0x5C, rectángulo r5); BeginTiling con el color de r7 y Z de f1
  (BeginTiling no recibe el stencil: r8 se pisa al entrar).
- Paso 9 (escrito, compilado): cada draw encola `kDraw` con una instantánea (VS, PS, índices,
  registros de contexto y constantes de fetch en big-endian, copiados con memcpy) en un payload
  paralelo a la cola; las constantes ALU (con los literales del shader) solo cuando cambian. Formato
  de captura versión 4 (las capturas anteriores ya no valen).
- Paso 10 (escrito, en marcha): `ac6_vk_shaders.cpp`. Al crear el objeto, el contenedor (parte
  virtual en objeto+872 VS / +40 PS, microcódigo en [objeto+32] / [objeto+24]) se traduce con
  XenosRecomp y DXC (`dxcompiler.dll` del SDK de Vulkan; habrá que copiarla junto al exe al instalar)
  en 3 hilos, con caché en `cache/vk-shaders` junto al exe (`<hash>-v2.spv`).
  Arreglos en nuestra copia de XenosRecomp: corte de bucles sin fin (excepción a los 16 MB de
  salida), interpolantes NORMAL/FOG/TANGENT/BINORMAL/BLENDWEIGHT/POSITION1/DEPTH, entradas de vértice
  sin repetir y 64 registros. Resultado en menús: 2787 shaders distintos, 2775 traducidos, 12 fallan
  (volcados en `cache/vk-shaders/fallos`).
- Sin commit ni instalación de los pasos 8-10. Siguiente: revisar los 12 fallos, probar el paso 9 en
  vuelo (coste en el hilo del juego), commit, instalar (con dxcompiler.dll) y seguir con el paso 11.

## 23/11/2026, 15:15: pasos 3b y 4 hechos (ac6::vk sobre plume; captura y reproducción)

- **3b:** `ac6::vk` ya no usa el Vulkan del SDK. Crea su propio dispositivo plume (independiente del
  backend gráfico: también funcionaría con D3D12 en el SDK), una `RenderTexture` + framebuffer por
  superficie, borrados con `clearColor`/`clearDepthStencil` (ahora también los de rectángulos: el gancho
  pasa r5 = pRects), vallas y marcas de tiempo de plume.
  - Parche local de plume: formatos `R10G10B10A2_UNORM` y `D24_UNORM_S8_UINT` (no los traía; D24S8 es
    la profundidad normal del juego). Si la GPU no admite D24S8, D32S8.
  - Vuelo de la misión 1 con sombra: 58,6 FPS, 26 imágenes (50,8 MB), ~630 draws, 38 enlaces, 42
    resolves y 15,6 copias por cuadro; cierre limpio.
  - Ojo: la frontera de cuadro del SDK salta ~2 veces por cuadro del juego (118/s en vuelo a 58 FPS).
    Para el renderer propio el cuadro real será Swap 0x821F03B0 (paso 7).
- **4, captura y reproducción:**
  - `ac6_vk_capture=<archivo .ac6vk>`, `ac6_vk_capture_start=<segundos>` (60), `ac6_vk_capture_frames`
    (3), `ac6_vk_capture_memory` (sí): graba los registros de la cola y la memoria física del invitado
    (512 MB, reservada al iniciar para que la copia no dé tirón; el primer intento sin reservar
    desincronizó el guion de menús).
  - `ac6_vk_replay=<archivo>` (+ `ac6_vk_replay_loops`): en OnPostSetup, antes de arrancar el juego,
    carga la memoria, reproduce, escribe `<archivo>.informe.txt` (tiempos, contadores y huella FNV de
    cada superficie de color; MSAA resuelto antes) y sale.
  - `herramientas/reproducir.ps1 <captura> [-Vueltas N] [-Comparar <informe>]`: usa `pruebasin`
    (necesita un probar.ps1 previo), oculto y sin modo de eficiencia; compara huellas entre informes.
  - Capturas de prueba: `pruebas/capturas/titulo.ac6vk` y `vuelo.ac6vk` (vuelo misión 1, 130 s);
    informe de referencia `vuelo.base.txt`. Reproducción: 1,3 s en total, 0,06 ms de CPU por cuadro,
    huellas idénticas entre ejecuciones.
  - Límites: la memoria es la del primer cuadro capturado; cuando los draws lean vértices y texturas
    habrá que guardar también lo que cambie entre cuadros. La profundidad aún no tiene huella.
- Desarrollo: arreglo del cierre portado y verificado (3 de 3 cierres limpios, misión 1 incluida),
  instalado en `E:\AC6\AC6Recomp` (828CA015ABD6).
- Instalado en `juego` (CA09BBA8E959). Commit `13394574`. `pwsh` para compilar aquí (PowerShell 5 se
  corta con las advertencias de CMake por stderr).
- **Siguiente:** paso 5 (validación Vulkan, RenderDoc y nombres de objetos) y 6 (marcas de GPU).



## 24/11/2026: misiones 2-15 en modo "todo" comparadas con D3D12

- Misiones 2-15 sin cierres ni errores; 6, 11, 12 y 15 iguales a D3D12 en las capturas comparadas (arcos blancos del radar, líneas
  discontinuas del cielo, radar rojo/verde de la 12 y brillos de los motores también salen en D3D12).
- Los FPS bajos de 9-15 eran la primera traducción de shaders: con la caché caliente 59,8 FPS en 12 y 15
  (D3D12: 59,7 y 59,6); peor cuadro 106-113 ms, al entrar en vuelo (D3D12: 130-165 ms). Queda tirón al cargar.
- Shaders pedidos por un draw con prioridad; espera de hasta 1 s en "todo"; mitad de núcleos, prioridad baja.
- Instalado en `juego`, con la caché vk-shaders v14 de las pruebas.
- Activar: `ac6_vk_renderer="todo"` y `ac6_graphics_backend="d3d12"` en `juego/ac6recomp.toml`.
- **Falta:** aviso "formato 23 (k_24_8_FLOAT) sin soportar" (una vez, a los ~115-121 s, 4 misiones; causa sin
  confirmar, sin relación con "la CPU reescribió"); parches de shader que solo existen en D3D12 (DoF, línea de
  agua, estelas, terreno HD, destellos, efectos a resolución completa); FSR 3.1 temporal; MRT RT1-3; stencil en
  copias de EDRAM; VTE distinto de 0x3F; más de 32 vfetch; variante de VS solo-profundidad; caché de pipelines;
  español, 90 FPS y cinemáticas con los ajustes reales a escala 2 sin comprobar.

## 24/11/2026 (tarde): paridad con D3D12 y funciones del port principal

- **Nubes oscuras del tutorial, resueltas:** las listas de quads se partían por la diagonal 0-2 y D3D12 (Xenia) usa la 1-3;
  cambia la luz por vértice. Medido: diferencia ≤ 0,6 de 255.
- Arreglos portados: DoF, línea de agua, estelas, terreno HD, destello, reductor de efectos a resolución completa, ritmo
  dinámico de 90 FPS.
- **Panorámica** portada (interfaz, recuadros, marcadores y presentación). `ac6_widescreen_test_aspect` la fuerza en pruebas.
  Comparada con D3D12 en la misión 3: igual. Con ventana real 21:9, sin probar.
- **FSR 3.1 temporal:** lo aplica D3D12 al presentar, con profundidad, imagen sin HUD, jitter y matrices compartidos desde
  Vulkan. Misiones 2 y 3: 0 reinicios, referencias y movimiento de cámara como en D3D12, imagen igual.
- Del port principal: guardado rápido F5/F9/F7 (`ac6_quick`), precarga y pack de pipelines, menú F4, configurador. Selector
  «Motor gráfico» en F4 (Gráficos). Guardado rápido sin probar en este entorno.
- Destileado y subida de texturas en paralelo: el cuadro de entrada en vuelo baja de 106-127 a 65 ms (misión 3, escala 1). «lote lento»
  en el registro avisa de los cuadros de más de 30 ms.
- Con los ajustes del usuario (escala 2, 90 FPS, español): Vulkan 88,2 FPS, 1 % 11,8 ms, 0 de 9 ventanas con tirones, peor
  cuadro 117 ms; D3D12 88,1 / 11,7 / 0 de 9 / 204 ms (`registros/prueba-20261124-122907` y `-123038`).
- Misiones 2-15 en modo todo sin errores ni cierres (la 11 hubo que repetirla: el guion se equivocó de menú; con D3D12 y Vulkan
  llega al vuelo). Validación de Vulkan: 0 errores (eran 3 distintos).
- `juego` lleva los ajustes del usuario, la traducción, la remasterización, el configurador y `ac6_vk_renderer="todo"`.
- **Sin comprobar o sin hacer:** DoF y agua a 2x en cinemáticas, estelas y destello en combate (a la vista); MRT RT1-3, VTE
  distinto de 0x3F, más de 32 vfetch y stencil en copias de EDRAM (no se han visto en las misiones probadas); aviso único de formato
  23; partidas largas (más de 2 min de vuelo). Al ejecutar `juego` a mano se usan las partidas personales.

## 25/11/2026 23:59 — ISO al compilar (error en la otra PC: "Falta --iso")
- Causa: el compilador solo buscaba la ISO junto a `juego` y una carpeta arriba, y el botón de compilar no guardaba antes la ruta del configurador.
- Ahora (commit 67bdde8e): usa la ISO de «Imagen del disco» aunque no se pulse Guardar; si no hay, la busca (junto al juego hasta 3 carpetas arriba, Descargas —carpeta real del sistema—, Escritorio, Documentos, Vídeos y discos fijos a 3 niveles, máx. 8 s por sitio) e identifica cada .iso por su `default.xex` (XDVDFS; título 4E4D07D1, media 531C30BE = disco del port, región en security info +0x178). Prefiere el disco del port; otra región se acepta con aviso. Si no aparece, la pide. El registro dice qué ISO y región usó.
- Probado: ISO falsa con nombre de AC6 ignorada; real encontrada en 4 s; caso del registro de la otra PC (ISO dos carpetas arriba) encontrado.
- Instalado `AC6 Vulkan.exe` 196FE4B84726 en Garuda-Vulkan y Garuda-Vulkan-otraPC (anterior como `AC6 Vulkan.anterior.exe`); LEEME de otraPC actualizado. Carpetas de prueba borradas.

## 26/11/2026 00:20 — traducción solo con «Español (neutro)»
- Commit a10d88d3: el compilador pasa `traduccion` a generar.py solo si `user_language = 5` sin `ac6_disc_text_language` (opción «Español (neutro, traducción propia)»). Inglés, japonés y los idiomas del disco no generan el pak es-419 (el juego solo lo carga con user_language 5).
- Compilar guarda antes el idioma elegido. Si se elige español neutro y falta `juego\traduccion\es-419\ac6_es419.pak`, RebuildReason lo dice y Guardar avisa que hay que compilar.
- Probado con --compilar: inglés → `--solo disco texturas remaster`; español neutro → con `traduccion`. Instalado AC6 Vulkan.exe 4E43A3CBC215 en Garuda-Vulkan y Garuda-Vulkan-otraPC.

## 26/11/2026 00:00 — VIRUS Mofksys otra vez
- 25/11 23:42 se reinfectaron `E:\AC6\AC6Recomp\Configurar AC6.exe` y `Garuda.exe` (OriginalFilename TJprojMain.exe, stub VB6 de 138 KB delante del original). Sin proceso activo ni arranque automático (Run/RunOnce/tareas/servicios/Winlogon limpios); solo queda `C:\Windows\Resources\Themes\icsys.icn` (icono, 24/11). Coincide con la compilación en la otra PC (Ryzen 4600G/RTX 3060): posible contagio por USB/copia.
- Originales sacados del infectado (limpios): Garuda.exe D3D12 enlazado 24/11 06:02 (BF301C436F5A). Configurar: se repone el generado desde AC6Recomp-desarrollo (19C1DBBECB39).
- Escaneo completo (C, D, E, F, G externo «Marcos», J USB «Switch», 00:02-00:14): solo 4 infectados — los 2 de AC6Recomp y `AC6 Vulkan.anterior.exe` (30FC06430B48, el compilador de las 23:00) en Garuda-Vulkan y Garuda-Vulkan-otraPC. Movidos a `E:\Cuarentena-Mofksys-2` (*.virus). AC6Recomp repuesto (Garuda BF301C436F5A, Configurar 19C1DBBECB39). Revisión posterior sin infecciones nuevas.
- **La otra PC probablemente está infectada**: el AC6 Vulkan.exe que se copió allí era el 30FC06430B48 infectado. Origen de la reinfección aquí: desconocido (sin persistencia activa). Pendiente del usuario: borrar `C:\Windows\Resources\Themes\icsys.icn` (necesita administrador), análisis antivirus de la otra PC y de G:/J:, activar Defender.
- Configuradores dentro de E:\AC6 actualizados: Garuda-Vulkan, Garuda-Vulkan-otraPC y pruebas\* = 4E43A3CBC215; AC6Recomp = D3D12 19C1DBBECB39; respaldos\launcher-anterior sin tocar (es copia de respaldo).
