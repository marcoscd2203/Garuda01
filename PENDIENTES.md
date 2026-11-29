# AC6Recomp-vulkan: pendientes

Solo el estado actual y lo que falta. Lo ya hecho está en git (`Source`, rama `vulkan-propio`; proyecto, rama
`proyecto`) y el historial completo de este archivo hasta el 28/11/2026 en `respaldos\PENDIENTES-historial-20261128.md`.
Plan del motor: `documentos/PLAN-VULKAN.md` (E1-E5 terminadas).

## Estado (29/11/2026, 00:30)

- **Motor:** renderer Vulkan propio sobre plume, sin D3D12 (`ac6_sin_d3d12`, activo; si la tarjeta no tiene Vulkan
  1.2 arranca el motor D3D12 de reserva, que sigue compilado). Composición final, FSR 3.1.6, generación de cuadros,
  DLSS, XeSS y NIS en Vulkan. Misión 3: 59 FPS en vuelo; hilo de grabación ~5,5 ms por cuadro (constantes ALU por
  bloques de 64 bytes cambiados).
- **Instalado:** `Garuda-Vulkan\juego` (Garuda.exe A43DC95F67B5) y `Garuda-Vulkan\AC6 Vulkan.exe`; junto al launcher,
  `herramientas-compilador` es un enlace (junction) a las del proyecto, que crea `instalar.ps1`.
- **Revisión de la disposición del launcher:** `AC6 Vulkan.exe --revisar <carpeta> [ancho x alto]` abre cada página
  con las opciones avanzadas desplegadas, la guarda entera como PNG y escribe `solapes.txt` (controles que se pisan o
  se salen de su contenedor). 0 problemas a 900x560, 1060x720, 1400x900 y 1920x1040 (28/11). Arreglado: los
  desplegables de «Reasignar botones del mando» se iban de dos en dos encima de otras filas (al crearse ocultos,
  Windows los reordenaba en la tabla; ahora cada control tiene su celda fija, `PinCells`); «Ver en Steam» se salía
  por la derecha con la ventana estrecha; «Cambiar… / Por defecto» de la carpeta de partidas salían sueltos en «En
  partida» (ahora en la fila de la carpeta). Ejecutarla tras tocar el launcher.
- **Idioma (28/11):** launcher, setup, menú F4 y avisos del juego en español o inglés. Textos en español en el código
  pasan por `L.T()` (`config/Idioma.cs`); el inglés está en `config/ingles.json` (fuente única: las traducciones
  nuevas se añaden ahí). Regla: «Español (neutro)» o el texto español del disco = español; el resto, inglés. El setup
  pregunta el idioma en su primera página (por defecto el de Windows) y lo pasa con `--fijar-iso <iso> --idioma es|en`:
  español = traducción propia neutra. La versión zip (sin `Desinstalar.exe` al lado) usa en español el texto de
  España de la ISO. Cambiar el idioma en el launcher lo reabre en el nuevo. Valores de primera vez: mods y munición
  apagados/originales (+0 %, créditos 0), texturas HD activadas.
- **Créditos (28/11):** Mods > Créditos de la campaña (`ac6_credits`, `src/ac6_credits.cpp`). 0 = los del juego. Con
  otro valor, la cuenta [ACCOUNT] del hangar pasa a tenerlo al cargar la partida o empezar campaña (comprar/vender
  la siguen cambiando). Dos copias: bloque de la partida (`*(0x8265F548) - 0x60`, créditos +0x61B0) y la del juego
  (`*(0x82765B08)`: bloque +0x27B84, créditos +0x2DD34); firma 6, 1. La carga vuelve a copiar los datos: si una
  copia vuelve al valor sustituido, se aplica otra vez. Probado: 16.702.730 -> 1.234.567 en el hangar.
  `herramientas/re_creditos.ps1` busca los créditos en memoria (el escáner lee memoria física: virtual = física + 0xA0000000).
- **Launcher (`AC6 Vulkan.exe`):** 5 páginas (Juego, Gráficos, Pantalla, Controles, Mods; Munición dentro de Mods).
  Juego > Accesos directos: «En el escritorio» y «En el menú Inicio» crean «Ace Combat 6 Vulkan.lnk» al launcher
  (mismo nombre y carpeta que el instalador, así que lo actualizan en vez de duplicarlo). Los accesos apuntan a
  `Ace Combat 6 Vulkan.ico` (16-256 px, con el arte) junto al launcher y se refresca la caché de iconos.
  **Sin cheats** (retirados: al guardar se quitan `ac6_cheats_file`, `cheats.txt` y `cheats-activos.txt`). Lleva
  dentro todo el código y las herramientas de contenido (nada del juego). Primer arranque: sin `Garuda.exe` propone
  compilar; con él, genera desde la ISO el contenido que falte (texturas HD, traducción). Lo que existe se omite.
- **Compilar desde el launcher:** solo con las herramientas incluidas (`herramientas-compilador`): **nunca pide Visual
  Studio** ni instala nada con winget; sin el kit avisa de reinstalar. Las bibliotecas de Microsoft se bajan solas
  (sin preguntar). Sin caché de ThinLTO en el launcher: su ruta se partía con espacios en la carpeta (fallo en otra PC,
  «D:\Ace Combat 6»). Al terminar (bien, mal o cancelada) **no deja nada que no haga falta para jugar**:
  borra `comp` (código, compilación y datos del disco), no instala el pdb, borra el registro si salió bien y las
  bibliotecas de Microsoft si las bajó esa compilación. Por eso cada compilación empieza de cero (~10 min en un
  Ryzen 5 5600X; recompilar con la carpeta conservada era 40 s, pero el usuario prefiere no dejar basura).
  `-gline-tables-only` sigue. Procesos según la memoria libre. El paquete de código excluye lo que no se compila
  (binutils de PowerPC, pruebas, docs, partes de FFmpeg/SDL3): setup 482 -> 413 MB, zip 475 -> 408 MB.
  En la PC de desarrollo (`compilar.ps1`) la carpeta se conserva y el enlace incremental tarda ~10 s.
- **Instalador sin datos:** `Source\packaging\ac6\setup` (`crear-setup.ps1` -> `E:\AC6\instaladores\
  Garuda-Vulkan-Setup-<fecha>-sin-datos.exe`, ~480 MB), como el de Blaze (AC5): elige la ISO (la busca y comprueba
  que es AC6) y la carpeta (avisa si faltan 9 GB), instala el launcher, las herramientas para compilar (clang, CMake,
  ninja, Python con numpy/Pillow, DXC; sin las bibliotecas de Microsoft, que se bajan al compilar), guarda la ISO
  (`AC6 Vulkan.exe --fijar-iso`), accesos en escritorio e Inicio, entrada en Programas y `Desinstalar.exe` (borra la
  instalación, no las partidas ni la ISO). `--prueba <carpeta> <iso>`: instala sin ventana ni registro.
  `-Zip` crea además la versión portátil (`Garuda-Vulkan-<fecha>-portable-sin-datos.zip`, ~408 MB: carpeta
  `Garuda01` con el launcher, `herramientas-compilador` y LEEME.txt). Ambos probados el 28/11 (setup con
  `--prueba`, zip descomprimido + `--fijar-iso`). Zip probado desde cero en «E:\AC6\prueba con espacios»:
  `--compilar` código 0 en 1.460 s (compilación + contenido) y el Garuda.exe arranca. El setup falla con rutas de más de 260 caracteres (.NET 4).
- **Release en GitHub:** `v2026.11.29` (la última: compila sin internet con llvm-mingw; commit 5be898ac; verificado descargando: idénticos) y las
  anteriores `v2026.11.28.2` y `v2026.11.28` (https://github.com/marcoscd2203/Garuda01/releases). Notas en español e
  inglés, con los pasos de instalación; para el siguiente, `crear-setup.ps1 -Zip` y subir los dos archivos.
- **Guía de instalación (29/11):** `Source/INSTALACION.md` (español e inglés: requisitos, setup, zip, primera
  compilación, jugar, actualizar/desinstalar, problemas). El README la lleva entera al principio (portada de GitHub, con enlace a la última
  descarga) y ya no habla de D3D12; al cambiar una, cambiar la otra. `.gitignore`
  ignora `*.md`: cada .md nuevo necesita su excepción (`!/INSTALACION.md`).
- **Compilar sin internet (29/11):** el kit lleva llvm-mingw (clang 23 + libc++ + mingw-w64, libre) en
  `herramientas-compilador\mingw` (`herramientas\preparar-mingw.ps1` lo recorta y lo prueba; incluye los `.cfg` de
  clang: sin ellos busca «ld» y libstdc++). Con esa carpeta el launcher compila con mingw (sin MsKit ni INCLUDE/LIB,
  sin depuración) y `crear-setup.ps1` deja fuera `microsoft\` y `llvm\`: setup 423 MB, zip 418 MB. Probado desde
  cero (zip en «E:\AC6\prueba libre»): 1.188 s sin descargar nada (con MSVC eran 1.460 s), vuela la misión 1 a
  58,2 FPS, FSR 3.1 y DLSS como antes. El clang de MSVC (`llvm\` + `microsoft\`) sigue para `compilar.ps1` en este PC;
  los cambios para mingw solo actúan con MINGW/libc++ (compilado también con MSVC: 58,7 FPS).
  Piezas: `include/rex/mingw_compat.h` (move_only_function, clock_cast), FFmpeg HAVE_LIBC_MSVCRT 0, `__try` ->
  `ac6_safe_access_mingw.cpp` (clang mingw acepta `__try` pero no atrapa), `src/mingw/ac6_msvc_runtime.cpp` (runtime
  de MSVC para `nvsdk_ngx_d.lib`/FidelityFX, con `libmsvcprt.a`/`libOLDNAMES.a` vacías), `ac6_mingw_runtime.cpp`
  (GUID de DXC), `-municode -static`, `cmake/mingw/include/DXProgrammableCapture.h`. Pendiente: probarlo en otra PC
  de verdad sin conexión.
- **GitHub:** público en https://github.com/marcoscd2203/Garuda01 (antes `shana2203/GarudaRecomp`, que redirige),
  rama principal `vulkan-propio` (código, subida con los créditos). Créditos en `CREDITOS.md` (en `Source` y en el
  proyecto): AC6Recomp de sal063 y colaboradores, ReXGlue/Xenia, plume, XenosRecomp, FidelityFX, DLSS/NIS, XeSS,
  Real-ESRGAN y bibliotecas de `thirdparty`. Solo dos ramas: `vulkan-propio` y `proyecto` (este repositorio). Lo del
  port D3D12 (`desarrollo` y el `proyecto` antiguo) se borró el 28/11; copia en `respaldos/github-d3d12-20261128.bundle`.

## Falta

- **Aviso visto en las pruebas (también en la versión normal):** `DeliverAPCs: normal_routine FEFEFEFE not found` al
  entrar en la misión; no impide jugar.
- **GitHub:** los remotos locales aún apuntan a `shana2203/GarudaRecomp` (GitHub redirige); usar
  `https://github.com/marcoscd2203/Garuda01.git` al subir.
- **Instalador:** probarlo en otra PC sin Visual Studio ni Python (descarga real de MsKit con el recorte; compilación
  completa desde cero). Sin firma de código: SmartScreen avisará.
- **Shaders desde el disco:** el pack de shaders Vulkan sale de la caché del juego; en una PC nueva se traducen en la
  precarga y al usarse. Generarlo desde la ISO necesita una receta por hash de contenedor (microcódigo en los PAC).
- **Sin probar en el motor sin D3D12:** menú F4 abierto (compactado el 28/11, sin verlo), pantalla completa real,
  cambio de tamaño de la ventana, grabación de video desde el menú, otras tarjetas (AMD/Intel).
- **Consultas de oclusión:** devuelven 1000 muestras fijas (CP base); mirar si afecta a los destellos del sol.
- **Quitar el motor D3D12 de reserva** cuando no haga falta para tarjetas sin Vulkan 1.2 (exe y compilación más
  pequeños, 64 MB menos de DLL `_dx12`).
- **CPU:** el estado por draw (registros y constantes de fetch) aún se copia entero; podría ir por diferencias como
  las constantes.
- **Validación antes de publicar:** misiones 1-15, cinemáticas y vídeos, sesiones largas, generación de cuadros en
  monitor de 120 Hz o más, tirones de 200-350 ms en vuelo en las misiones 11 y 12 (DLSS/NIS), XeSS + generación a
  41 FPS, aviso «formato 23 (k_24_8_FLOAT) sin soportar».
- **Licencias:** revisar las de los SDK que van con el exe (DLSS, XeSS, FidelityFX).
- **Python** sigue haciendo falta para sacar el contenido del disco (va en las herramientas del instalador).

## Decisiones vigentes

- Pruebas sin ventana, sin sonido y sin modo de eficiencia (`herramientas/probar.ps1`); para composición y
  reescaladores, `-FueraDePantalla -ComoUsuario`; con varios `-Extra`, llamar con `&` y un array.
- Nunca escribir en `D:/Documentos/ac6recomp`. Nunca instalar en `E:/AC6/AC6Recomp`.
- Nada del juego en git ni en el instalador: se genera desde la ISO del jugador.
- Al terminar cada trabajo: actualizar este archivo (estado y lo que falta, quitando lo hecho) y el resumen de
  `AC6Recomp-desarrollo/PENDIENTES.md`, y ejecutar `herramientas/respaldar.ps1` desde `AC6Recomp-desarrollo`.
