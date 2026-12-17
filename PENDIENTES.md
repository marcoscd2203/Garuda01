# AC6Recomp-vulkan: pendientes

Solo el estado actual y lo que falta. Lo ya hecho está en git (`Source`, rama `vulkan-propio`; proyecto, rama
`proyecto`) y el historial completo de este archivo hasta el 28/11/2026 en `respaldos\PENDIENTES-historial-20261128.md`.
Plan del motor: `documentos/PLAN-VULKAN.md` (E1-E5 terminadas).

## 17/12/2026 (madrugada): VTOL helicóptero, íconos por arma y acompasado verificados; motor, arranque y pruebas más livianos; instalado `68112B76FB52`

Pedidos del usuario: seguir el plan (íconos automáticos por arma, VTOL como helicóptero, acompasar con el monitor,
motor más liviano y modo rendimiento que se note **sin tocar la imagen** (elegido por el usuario), arranque más
rápido, menos trabajo en segundo plano), guion de pruebas más rápido por los menús y medir con las cifras de la página
Rendimiento del menú F4, en misiones y sesiones largas (microtirones y latencia que suben con el tiempo).

- [x] **VTOL como helicóptero** (`ac6_vtol.cpp`): verificado en vuelo (`prueba-20261217-013415`): al entrar volando
  frena ~11 m/s²; stick adelante: morro -24° y acelera (34 m/s en 6 s, máx. 60); atrás y lados 25 m/s en 5 s con
  alabeo 32°; al soltar se para y queda quieto; RB sube 35 y LB baja 32 m/s. Sin probar: el viraje con avance.
- [x] **Íconos del indicador por arma** (`ac6_aircraft16.cpp`, `DonorOf`): el dibujo sale del avión del juego que lleva
  esa arma (tabla `822275C0`), para todos los aviones del mod. Harrier XMA4 + XAGM (`prueba-20261217-013757`, con
  `ac6_aircraft16_log`): XMA4 con el dibujo del avión 2 casilla 2, XAGM con el del avión 0 casilla 0; 4 puntos cada
  una; cambia con BACK.
- [x] **Presentación acompasada con el monitor** (`ac6_vblank.h`, `ac6_present_phase_lock`): misión 1 con tus
  ajustes, ventana fuera de la pantalla (`prueba-20261217-014117`): 0 refrescos repetidos y 0 cuadros saltados en
  2 min de vuelo, desfase ±0,5 ms; p99 17,5-18,3 ms.
- [x] **Medición base del motor** (misma prueba, perfil `perfil-20261217-014340`): GPU 3,7 ms y grabación 4,1 ms por
  cuadro (estado 0,22, texturas 0,31, constantes 0,38, vértices 0,75, grabación 1,42, resto 1,0); ~900 draws, 87
  resolves y 23 copias por cuadro. Proceso ~1,3 núcleos: el juego (hilo principal 0,24, render 0,24, 3FCC 0,15) y el
  hilo de grabación 0,29.
- [x] **Esperas del kernel sin memoria dinámica** (`threading_win.cpp`, `xobject.cpp`, `xboxkrnl_threading.cpp`):
  `KeWaitForMultipleObjects`/`NtWaitForMultipleObjectsEx` creaban 3 vectores por llamada; en el hilo principal del
  juego era el 1,4 % de todas las muestras (~13 % de su CPU). Ahora arreglos en la pila (máx. 64, como el kernel).
- [x] **Modo rendimiento sin tocar la imagen:**
  - Arranque: en disco mecánico ya no espera la lectura del disco (~1,7 GB, 16-18 s antes de lanzar el juego) si nada
    cambió; la precarga sigue en segundo plano (cede a cada lectura del juego y se para en vuelo). La primera vez,
    con un exe nuevo o con otra tarjeta/controlador sigue la pantalla de preparación completa (pipelines + disco).
  - Comprobador en segundo plano: texturas sin cambios desde hace 1 min, comprobación entera 1 de cada 64 cuadros (antes
    16) y búferes de vértices estables 1 de cada 16 (antes 4). La muestra rápida de cada cuadro no cambia.
- [x] **Pruebas más rápidas:** pasos por pantalla del menú en el autotest (`@pantalla+t:acción`, `@>pantalla`) y desde
  el despegue (`!+t:acción`); secuencia común en `herramientas/guion-menus.ps1` (probar, vuelo-avion, vuelo-vtol). Del
  arranque al vuelo: 84 → 68 s (`prueba-20261217-015709`), sin contar el arranque rápido.
- [x] **Cifras del menú Rendimiento en las pruebas:** con `-Rendimiento` (`ac6_perf_sysmon`), cada 5 s «AC6 menú
  rendimiento:» con FPS, media, 1 % más lento y peor cuadro de cada imagen mostrada, GPU por cuadro y cargas;
  `probar.ps1` las deja en `menu-rendimiento.csv` y las resume. Solo con ventana que se presente (fuera de pantalla).
- [x] **Subido a GitHub y setup rehecho (02:45, pedido del usuario):** `proyecto` hasta `9092d3d8`, `vulkan-propio`
  hasta `add5831b`; en `E:\AC6\instaladores` solo `Ace Combat 6 Port Setup.exe` y
  `Garuda01-20261217-portable-sin-datos.zip` (zip comprobado íntegro; el setup no se probó con `--prueba`).
- [x] **Perfilador:** `perfilar.ps1 -Niveles 3` (tres llamadores en las muestras de DLL) y número de los hilos sin nombre.
- [x] **Sesión larga medida con el menú Rendimiento** (`prueba-20261217-020112`, misión 1, 10 min con el piloto de
  crucero, tus ajustes, fuera de la pantalla): 59,9 FPS de media; en vuelo 60 FPS fijos con el 1 % más lento entre 17,0
  y 18,5 ms durante los 10 min, sin empeorar con el tiempo; RAM del juego 4,64-4,65 GB y vídeo 2,78 GB planas; GPU
  3,5-3,8 ms por cuadro; núcleo más cargado 20-45 %. Picos solo al empezar la misión (50,9 ms) y dos sueltos de 20-21 ms.
  **No se reprodujeron los microtirones que crecen con el tiempo** en 10 min; la causa conocida (el desfase entre
  60,000 FPS y el refresco real del monitor, que da tramos de minutos con refrescos repetidos) es la que arregla el
  acompasado. Si vuelven: abrir F4 > Rendimiento en ese momento y probar con `ac6_present_phase_lock=false` para
  comparar; una sesión de 30-60 min sigue pendiente.
- [x] **Arranque rápido medido** (`prueba-20261217-021148`, segundo inicio con el mismo exe): de abrir el juego a «Pulsa
  Start» 2,2 s (antes ~22 s con la lectura del disco delante); del arranque al vuelo ~62 s (antes ~104 s en las
  pruebas). 0 lecturas lentas y 0 tirones del disco en vuelo, pero Windows ya tenía la ISO en caché por la prueba
  anterior: tras reiniciar el PC, la primera misión puede leer más del disco.
- [ ] Sin tocar (medido, poco margen sin cambiar la imagen): subida de constantes (0,38 ms, ya solo lo que cambia),
  grabación de Vulkan (1,4 ms, driver), resolves y copias (87 + 23 por cuadro, ~1 ms).

## 16/12/2026 (20:05): las dos especiales siempre a la vista en los pilones; VTOL medido; instalado `0E9FEF03E4E9`

- [x] **Armas fijas en los pilones con dos especiales (pedido del usuario, «hacé esto también» / «sí, con todo»).**
  Sin tocar el modelo: el juego (`8209E180`, dibujo del avión del jugador) cuelga solo la casilla montada, pero los
  modelos de las cuatro especiales ya viven en el actor (`actor+6480+288·casilla`). `src/ac6_aircraft16.cpp`
  («La otra especial a la vista»): busca una vez los puntos de la otra casilla (`82224630`, ids 786+12·casilla+k, ya
  puestos en los pilones interiores por `ArrangeSkeleton`) en un actor de mentira, calcula giro y posición como el
  paso del juego (`822299E8` + `82229D38`) y dibuja el modelo de esa casilla (`82224640` + `822247F0`) con la vista
  del avión, justo antes de la primera arma del juego (gancho de `822247F0`) o al final si no cuelga ninguna. Se
  esconden las ya disparadas sin recargar (recargas guardadas por `Mount`) y las que pasan la munición.
  - Visto: Harrier XAGM + XMA4 con MSL, XAGM, XMA4 (BACK) y MSL otra vez, los pilones no cambian
    (`prueba-20261216-194633`); S/MTD GPB + XMA6 igual (`195007`, registro: XMA6 en 2 pilones, GPB en 4).
  - **Sin verificar en vuelo:** que se escondan las disparadas de la casilla sin montar (el XAGM no sale sin blanco
    de tierra fijado; `195348`, `195728`).
  - `BeforeWeaponUpdate` olvida la misión al volar otro avión (la memoria del actor puede repetirse).
  - Las «copias de adorno» en el modelo ya no hacen falta.
- [x] **VTOL con atrás 25 y lados 30 m/s medido** (`prueba-20261216-200029`): adelante 45 (morro -17°), atrás 25
  (morro +14°), lados 30 (alabeo 24°), RB sube 35, LB baja 30, al soltar se queda quieto.
- [x] **Siluetas del DLC:** no hacen falta (ver abajo, 14:15).
- [x] **Subido a GitHub y setup rehecho (20:40, pedido del usuario):** `proyecto` hasta `f781e5a0`, `vulkan-propio`
  hasta `e748fe03`; en `E:\AC6\instaladores` solo `Ace Combat 6 Port Setup.exe` y
  `Garuda01-20261216-portable-sin-datos.zip`. Una PC nueva ya recibe el HUD HD y la apertura remasterizada.

## 16/12/2026 (14:15): apertura remasterizada, siluetas HD de todos los aviones y VTOL tipo helicóptero; instalado `F4E25EC86E2C`

- [x] **HUD HD en el pack del compilador:** las 4 texturas del HUD de esta mañana (atlas de letras e indicadores,
  íconos de armas, 2 fuentes de mensajes) salen idénticas de la ISO con `receta-texturas.json` (comprobado byte a
  byte): la primera compilación de una PC nueva las saca y las remasteriza. **Falta subir a GitHub** (`proyecto` va
  26 commits por delante y `vulkan-propio` 14): la PC nueva clona de ahí. No se subió nada (hace falta el permiso del
  usuario).
- [x] **Siluetas del HUD de los 15 aviones del juego en HD:** hijo (5,) de las entradas 346-402 (de 4 en 4), NTXR
  128x128 formato 0x13 = clave `_128x128_m1_f6`, endian 2, como el atlas. Van en la receta (411 -> 416 texturas
  con las de esta mañana) y se remasterizan x3 (384). Probado en vuelo con el F-15E a 1080p (`prueba-20261216-140524`).
  **No hay aviones del DLC aparte** (revisado 16/12 tarde: los 20 paquetes de `dlc/4E4D07D1` son pinturas de los aviones 0-14 y misiones), así que las 15 cubren todos.
- [x] **Apertura remasterizada** (`src/ac6_movie_hd.cpp`, `herramientas/remaster/video.py`):
  - `moviepack.bin` = 4 videos ASF/WMV con la cabecera retocada por Namco («BNK» en el tamaño); no se leen aparte.
    La apertura es el de la posición `0x9D07800`: 1280x720, 29,97 cuadros/s, 3177 cuadros (106 s). El reproductor
    del juego guarda esa posición en `player+8` y el último cuadro decodificado en `decodificador+16`.
  - La marca `(posición << 32) | cuadro` viaja del gancho `rex_sub_821D9140` (`ConsumeDiscMovieDraw`) por la orden
    Swap (`Cmd::movie`), `present::Copy`, `FsrShared`/`TemporalPlan::movie_tag` hasta la composición y la captura
    (`ac6_tap::Frame::movie_tag`).
  - Volcado (`ac6_movie_dump`): el juego reproduce la apertura y guarda cada cuadro (JPEG 4:4:4 calidad 0,97, la
    última imagen vista con cada número). **Solo funciona con la ventana visible o fuera de la pantalla**
    (`--ac6_test_offscreen`): oculta o minimizada no hay composición. 3176 cuadros en 143 s, sin huecos.
  - Real-ESRGAN `realesr-animevideov3` x2 (modelo ya en `realesrgan/models`, ~9 cuadros/s) por tandas de 120, y
    `Garuda.exe --ac6_movie_encode=carpeta|salida.mp4` (Media Foundation, H.264 High 2560x1440, ~17 Mb/s) los
    codifica mientras llegan y los borra. Total ~7,5 min; `remaster/videos/09D07800.mp4` de 225 MB.
  - Reproducción (`ac6_movie_hd`, activado): Media Foundation decodifica el MP4 en un hilo (6 cuadros por delante,
    salta si se adelanta o retrocede) y la composición sube el cuadro del mismo número a una textura RGBA en lugar
    de la del juego (sin el remaster por shader ni el reescalado). Sonido, tiempos y subtítulos, los del juego.
    Primero salió con rojo y azul cambiados en las capturas (textura BGRA): ahora el hilo pasa a RGBA.
  - Pruebas: `prueba-20261216-135905` (colores cambiados), `140324` (bien, capturas a 2560x1440).
  - Compilador: paso `videos` de `generar.py` (con el `Garuda.exe` instalado y la ISO; si falla, el juego usa el
    original), `Builder.cs` lo pide y copia `remaster/videos`, `instalar.ps1` copia los MP4 (y el `/MIR` del
    remaster excluye `videos`). **El setup no se rehízo.**
  - Los otros 3 videos del paquete (posición 0, `0x13A0C000` y `0x1E917800`) no se tocaron: basta añadirlos a
    `VIDEOS` de `video.py` y `VIDEOS_HD` de `generar.py`.
- [x] **VTOL como helicóptero** (pedido de hoy): el stick izquierdo ya movía adelante, atrás y a los lados; medido
  en `prueba-20261216-140805` (guion nuevo de `vuelo-vtol.ps1` con los mandos actuales): adelante 45 m/s con el morro
  17° abajo, atrás 16 m/s, lados 20 m/s con 24° de alabeo, RB sube 35 m/s, LB baja, al soltar se queda quieto. Atrás
  y lados más rápidos: **25 y 30 m/s** (sin volver a probar en vuelo; es solo la constante).
- [x] **Armas especiales fijas en los pilones con BACK (14:45): el juego no las dibuja solo** (resuelto a las 20:05
  dibujándolas desde el código, ver arriba). Pruebas con el Harrier XAGM + XMA4 (`--ac6_pad_hangar_weapons=1 --ac6_pad_hangar_second=-2`, BACK a los
  118 s; con `-Segundos 175`, porque la prueba corta unos 25 s antes): `prueba-20261216-142105`, `142822`, `143215`,
  `143656`, `144059`.
  - Con una sola especial (UGB) los pilones ya quedan fijos al pasar MSL <-> especial (`prueba-20261216-141737`).
  - Con dos, el pilón interior va **vacío** desde el despegue y al pulsar BACK desaparece el XAGM y aparece el XMA4.
  - Arreglado de paso: `Mount` pone la casilla nueva en la partida mientras monta el arma y `Pair` creía que la
    primera y la segunda eran la misma (sin compañera). Ahora `Pair` usa la elección guardada
    (`g_mount_saved_choice`).
  - **Los grupos 128-131 no deciden qué arma se ve:** forzar los cuatro a la vista en cada cuadro no cambia nada, y
    `82223C50` nunca se llama con los ids de los puntos (786-833). `822322E0` resuelve solo los 12 puntos de la
    casilla montada (`actor+9456`) en las fichas de 112 bytes desde `actor+8112` (+0 cargado, +96/+100 hueso) y el
    dibujo de las armas colgadas sale de ahí; el arreglo es de 12 fichas y justo detrás está la casilla: no hay sitio
    para una segunda arma.
  - Camino que se pensó (ya no hace falta): copias de adorno en el modelo (huesos nuevos en el formato 0x91 de los esqueletos 2, 6 y 10, mallas de cada
    especial, y un canal de animación para esconder la copia de la casilla montada y las que ya se dispararon). Es el
    siguiente trabajo. Instalado `6AA582B392ED`.

## 16/12/2026 (05:15): toberas del S/MTD sin el bug y con alabeo diferencial; instalado `06FB5E71403A`

- [x] **Bug de las toberas** (capturas del usuario: placas naranjas en la boca, rayitas rojas arriba): era la losa del
  resplandor de las rejillas, colgada del flap; «escondida» quedaba torcida dentro del conducto. Ahora cuelga de la
  caja (`animaciones.reordenar_hijos`: el juego recorre listas de hijos y cadenas de hermanos, no solo el padre),
  escondida detrás del fondo cerrado del conducto, más baja que los listones y sin cantos fuera del marco.
- [x] **Cada tobera con su canal** (como el F-22): `f15mtd.TABLA_TOBERA` reparte las entradas de nombre de la tabla
  (0, 3): flaps izquierdos vctl/vctr (7/8, -1..1), derechos spll/splr (11/12, **0..1**: fotograma = 100 × valor),
  canards cndn (9), resplandor nzln30 (13, acelerador; entrada rmpn30 sin huesos). El port (`Vectoring`) desvía cada
  tobera como el estabilizador de su lado (canales 0 y 1: cabeceo y alabeo). Tabla completa de canales en f15mtd.py.
- Pruebas: `prueba-20261216-043024` (antes), `044600`, `045438`, `050322` (bien: sin placas ni rayas, alabeo
  diferencial). Paquete `25F2915AA998`.
- [x] **Canards (05:30):** uno por lado: izquierdo cndn (9), derecho cndr01 (10, entrada rmpn01; escala -1..1),
  cada uno como el estabilizador de su lado (cabeceo y alabeo), ±22° de uso y ±30° de rango, más rápidos que las
  toberas. Pruebas `prueba-20261216-051316` (izquierda) y `051606` (derecha).
- [x] **Maniobrabilidad (05:30):** `AJUSTE_SMTD` giro ×1,30 (antes 1,10) y alabeo ×1,00 (antes 0,95).
- [x] **Estudio del S/MTD de AC7** (`documentos/ESTUDIO-AC7-SMTD.md`, solo nombres de los mods del usuario, nada
  copiado): 9 huesos por tobera y lado, canards por lado, animaciones close/afterburn y 4 puntos de llama (2 por motor
  a lo ancho).
- [x] **Llama 2D** (`ShapePlume`): el penacho del S/MTD se ensancha ×1,45 en x y se aplana ×0,55 en y (matriz del
  nodo, sin acumular). `prueba-20261216-052350`. Instalado `88402BAD98A0`.
- [ ] **Calor (distorsión) al ralentí: no se puede con los efectos del juego (16/12 06:40).** El juego no tiene
  efecto de distorsión, y con el motor al ralentí no dibuja el penacho: forzar su brillo (`gen+196`) antes o
  después de la actualización (`rex_sub_822B9FD0`) no lo enciende, ni con 0,5 (pruebas `prueba-20261216-062920`
  y `063603`; con la prueba de crucero, el ralentí va de los 100 a los 121 s y el postquemador desde los 122 s).
  Queda el brillo de dentro que late (`g_idle`, ya hecho). Lo único que falta es un pase de distorsión propio en el
  renderer: proyectar las bocas a la pantalla y desplazar la escena detrás. Es grande; queda pendiente.
- [x] **HUD nítido (16/12 06:20, instalado `A40313E1A1CB`):**
  - **Silueta** de los aviones del mod: el paquete deja detrás del NTXR de 128 una versión de 512 (solo el alfa,
    tras `SILHD512`; `silueta_hud.con_hd`). La del Harrier sale del modelo a 512 y la del S/MTD es la del F-15E
    agrandada con Real-ESRGAN anime (`agrandar_x4`), más los canards y las toberas dibujados a 512. `DrawStores`
    dibuja también las cargas a ×4 y la registra con la huella del contenido de 128 (`remaster::SetDynamic`,
    nuevo); `GetTexture` la usa como imagen HD (R8G8B8A8, blanco y el alfa). Paquete `4cabc6e60212`.
  - **Letras:** el atlas del HUD (`c93FC4C683E4720DD_512x512_m1_f6`: fuentes, círculos e indicadores), los íconos
    de armas (`c4802D9DC8DD3D338_512x512_m1_f6`) y las dos fuentes de los mensajes de vuelo (`c211851EE…`,
    `c774967EE…`) no tenían versión HD. Ya están en `receta-texturas.json` (entradas 1 y 9 del disco) y el
    compilador las remasteriza ×3 como el resto. Las cuatro HD ya están copiadas en la instalación.
  - Captura de antes y después a 1920x1080 con DLSS: `prueba-20261216-061601/hud-antes-despues.png`.
- [x] Siguiente del plan: los adornos de armas — hecho el 16/12 20:05 (dibujo de la otra especial desde el código).

## 16/12/2026 (04:10): armas de los aviones del mod y NASA ACTIVE del S/MTD; instalado `DB06C011A1E9`

Plan de trabajo completo: `documentos/PLAN-SMTD-PULIDO.md` (se hace un punto por vez).

- [x] **Regla de carga por papel** (`Loadout::points` {1.ª, 2.ª, sola}, `PointsOf`, `Places`): el juego dispara uno
  por punto, así que cada arma lleva los que dispara. QAAM 2 siempre; XMA4 4/2/4; XAGM y XMA6 6/2/6 (racks); bombas y
  cohetes 4/2/6. Si sobran pilones quedan vacíos; si faltan, racks de 2 o 3. Arregla «XAGM fija 6 y dispara 4».
- [x] **Silueta del HUD** (`DrawStores`): una carga por punto, en su pilón (o repartidas a lo ancho si hay racks), con
  dibujo por tipo: MSL, aire-aire, aire-tierra (`kStoreAgm`, nuevo), bomba y cohetes.
- [x] **S/MTD:** quitada NASA 837; NASA ACTIVE = la «ACTIVE STRIPES <PACK01>» del F-15E tal cual, leída del DLC del
  usuario (`aviones-adicionales/dlc.py`, `construir.py --dlc`, `generar.py` pasa `juego/dlc`); sin el DLC, la
  repintada. 6 pinturas. Vista en vuelo (`prueba-20261216-034109`). Paquete `7732E66A8BFA`.
- Pruebas: `prueba-20261216-033614` (XAGM + XMA4), `034457` (S/MTD GPB + XMA6), `035546` (cambio de arma en vuelo).
  En los guiones, los pasos `!` usan tiempo absoluto y solo valen en vuelo; el cambio de arma es **BACK**.
- [x] **Indicador del juego junto a la silueta (16/12, 05:55):** 82238948 dibuja un ícono por lanzador: MSL con los
  sprites 198+52·X (+0, +1); la especial, 6 íconos desde 202+52·X+12·S (X = 82090438, S = 82144B28) y detrás sus 6
  rellenos de recarga. Registro del sprite (8224E600, +20): x, y, u, v, ancho, alto (píxeles de 1280x720). El juego
  trae 2+2 para todas las especiales y los dos últimos vacíos. `IndicatorDraw` arma esos 12 registros mientras se
  dibuja (y los deja como estaban) con los puntos del arma puesta / 2 por lado: QAAM 1+1, XMA4 2+2, XAGM y XMA6 3+3,
  segunda 1+1. Visto en `prueba-20261216-055151` (Harrier: MSL 1+1, XAGM 3+3, XMA4 de segunda 1+1). Instalado
  `0B11B00E49FA`.
- [ ] **Las especiales cambian en los pilones al pasar de una a otra con BACK** (el juego muestra solo el modelo del
  arma elegida). Deben quedar fijas: las dos especiales a la vista siempre.
  - Plan elegido por el usuario (16/12): copias de adorno de cada arma en el modelo. **Comprobado
    (`prueba-20261216-040933` y `041300`, diagnóstico ya quitado): la tabla de huesos del modelo NO se relee en
    vuelo** (escala 0 en todos los huesos y el avión sigue igual): el juego copia el esqueleto al cargar. Para esconder
    un adorno en vuelo hay que usar un canal de animación (como toberas y canards). Además el esqueleto no tiene huesos
    libres suficientes (F-2A 18 puntos), así que hay que **agregar huesos** al formato 0x91 (cabecera: n en +8, nodos
    en +12, hashes ordenados en +0x14, tabla de 48 B (escala, giro, posición) en +0x30, índices en +0x18), en los
    esqueletos 2, 6 y 10, más las mallas de las armas en el exterior con sus texturas.
- [ ] HUD más nítido (silueta y textos): diagnóstico y camino en `documentos/PLAN-SMTD-PULIDO.md` (1c).

### Siguiente (pedido del usuario, 16/12/2026 03:50): S/MTD más maniobrable y mejores animaciones

**Plan completo y ordenado en `documentos/PLAN-SMTD-PULIDO.md`** (se hace un punto por vez; incluye el estudio del
S/MTD de Ace Combat 7 como referencia, sin copiar archivos).

- [ ] **Maniobrabilidad:** el S/MTD debe girar mucho más cerrado (más G y alabeo/cabeceo más rápidos que el F-15E):
  subir giro, cabeceo y alabeo en sus parámetros (`AJUSTE_SMTD` de `f15mtd.py`, campos 544-1295) y probar en vuelo
  con giros de alta G (LB+RB y stick atrás).
- [ ] **Toberas al acelerar y frenar:** abrir del todo al acelerar (RB / postquemador) y cerrar más al desacelerar
  (LB), con la transición suave (`Vectoring` en `ac6_harrier_fx.cpp`, canales 7/8, 11/12).
- [ ] **Toberas vectoriales como las del F-22** (video del usuario de hoy): se mueven con los mandos, al cabecear y al
  girar a los costados (alabeo: diferencial izquierda/derecha). Imitar ese movimiento.
- [ ] **Bug gráfico de las toberas:** al subir el morro y acelerar a la vez se ve un cuadradito rojo sobre las
  rejillas de las toberas (capturas del usuario). Sospecha: el parche de color fuego de la difusa (`FUEGO_PARCHE`,
  `pintura_con_fuego` en `f15mtd.py`) que usan las rejillas iluminadas. Revisar a fondo cómo funcionan las toberas
  y pulir su diseño para que se vean lo mejor posible. Capturas del usuario (16/12): con la tobera cerrada y el
  morro arriba, los pétalos se ven como placas naranjas planas con un aro encima (cubren toda la boca); con
  postquemador, rayitas rojas sobre el borde de arriba de cada tobera. Revisar qué caras usan el parche y el brillo
  de las rejillas (canales 11/12) y la forma de los pétalos.
- [ ] **Interior de las toberas en ralentí:** que se vea el motor funcionando (fondo de turbina con brillo tenue que
  late) y el calor que sale (distorsión o resplandor suave). En ralentí, toberas más cerradas; al acelerar se abren y
  la llama del postquemador toma la forma rectangular de las toberas 2D.
- [ ] **Canards:** mejor animación (recorrido, rapidez y seguimiento del cabeceo).
- [ ] Herramienta: GIMP instalado por el usuario para diseño gráfico y animaciones de los aviones (texturas,
  láminas de comprobación).

## 16/12/2026 (01:00): F-15 S/MTD terminado salvo cinemática

Sin subir a GitHub. Código en `src/ac6_aircraft16.cpp` y `src/ac6_harrier_fx.cpp`; modelo en
`herramientas/aviones-adicionales/f15mtd.py` y `pinturas_smtd.py`.
- **Carga por invitado** (`struct Loadout`, `kHarrierLoadout`, `kSmtdLoadout`): repertorio, cuentas, celdas del guion,
  iconos, armas en tierra, pilones y silueta de cada invitado. S/MTD: QAAM, XMA6, FAEB y GPB (24/48/24/32), con
  WEAPON SELECT en dos pasos como el Harrier (especial 1, especial 2, después el compañero) y SELECT en vuelo.
  Cuatro pilones por ala al estilo del Harrier (`PILONES`), misiles en el pilón de afuera (`misiles_al_pilon`).
  Visto: hangar con MSSL 180, QAAM 24, XMA6 48, FAEB 24, GPB 32 y HUD con QAAM 24 (`prueba-20261216-002957`).
- **Contadores propios** (SORTIE, DESTROYED y los otros dos de la partida): el juego los guarda por jugador, avión y
  pintura (16 bytes desde la ranura + 1252; `M231_select_GetParam` 16/17/18 en 8214DE20; los suma 822CC520 al acabar
  la misión). Cada invitado los lleva en su registro (`avion17.txt`, líneas «e»), se cambian con el resto en
  `SwapIn`/`SwapOut` y el gancho de 822CC520 pasa al registro del invitado lo que la misión sumó al anfitrión. Visto:
  S/MTD con 0/0 %/0 en la partida de prueba. **Sin ver** el traspaso al acabar una misión.
- **Canards** a la altura de la toma, detrás de la cabina (envergadura 2,1, diedro 20°) y con la chapa del
  estabilizador (`uv_estabilizador`): sin la mancha negra. **Móviles**: van en los objetos de los pétalos `nzln20` de
  abajo (soporte a 180°), el hueso pasa a `cndn20` (canal 9) y el port les da el cabeceo (±15°).
- **Toberas vectoriales** (videos del usuario): tabla de nombres -> canal del juego en 0x82671418 (vctl 7, vctr 8,
  cnd 9/10, spl 11/12, nzln 13). Los flaps de arriba/abajo pasan a `vctl0`/`vctr10` y su resplandor a `spll1`/`splr11`
  (`NOMBRES_TOBERA`); `Vectoring` (harrier_fx) les da el ángulo cada cuadro: cerrados 20° al ralentí, rectos a fondo y
  ±18° juntos con el cabeceo. Visto: boca casi cerrada al ralentí y abierta con postquemador
  (`prueba-20261216-004236`).
- **Motor a la vista** (pedido del usuario): anillo de brasa y cubo al fondo de cada tobera (`motor_al_fondo`) y la
  llama interior (puestos 0-1, def 8243BEEC) llevada a z = -300, más corta y con un latido lento (`g_idle`).
- **Postquemador** (videos): penacho de la boca rectangular (puestos 2-3 a z = -410) con copia propia de la
  definición 8243DCEC; +140..+156 son el color: penacho rosado-violeta y núcleo azul (`PlumeDef`). Visto
  (`prueba-20261216-002115`).
- **Pinturas nuevas** (fotos del usuario): NASA 837 (blanco con franjas diagonales roja y azul, lomo rojo, radomo
  negro), EUROPE I (dos verdes y gris) y DESERT (gris claro con manchas azul grisáceo y beige). Siete pinturas en total.
  Vistas NASA 837 y EUROPE I en vuelo.
- **Diagnóstico**: con `--ac6_aircraft16_log` el volcado de la imagen es ahora de 16 MB (código y datos).
- **Letras «cambiadas»: NO es un fallo** (aclarado a las 01:10). Es la animación de los textos del juego: al
  aparecer, cada letra sale al azar y se fija de izquierda a derecha (capturas seguidas de AIRCRAFT SELECT:
  «TTKC7TO1XODY» -> «18» -> «9» -> «U» -> «F-15 S/MTD Agile Eagle», `prueba-20261216-010004`; también en textos del
  juego, como «[STATISTIQC]»). Las pruebas cambian de pantalla rápido y las capturas caen en mitad de la animación.
  Descartado con datos: con un aviso en la caché de texturas (cambio de textura sin cambio de la muestra de 3 KB)
  no hubo ni uno en una corrida con «letras cambiadas». El aviso se quitó.
- **Vuelos de comprobación (01:30)**: toberas cerradas al ralentí y abiertas a fondo, postquemador rosado, canards
  visibles de frente y de costado, pintura DESERT bien (`prueba-20261216-012156`, `-012519` con `RX=100` = cámara de
  frente, `-012823` con `RX=55` = de costado; lámina `documentos/smtd-animaciones-20261216.jpg`). Lo blanco que se
  levanta detrás de la cabina al frenar es el aerofreno del F-15 (canal 14), no un fallo. El registro de
  `--ac6_harrier_canales` se escribe ANTES de `Vectoring`: enseña los valores del juego (que reescribe 7, 11 y 12 cada
  cuadro), no los del port. Con el stick atrás el cabeceo llega a 0,97 y el canard a -0,70. **Sin ver de cerca** la
  desviación de las toberas con el cabeceo (desde atrás no se distingue a esta resolución).
- **Aviones del mod en la campaña (01:15)**: el usuario pide que el avión elegido (S/MTD o Harrier) salga en las
  cinemáticas de las misiones y en el juego, para el jugador y para Garuda 2. Comprobado con la campaña FILE 01 de la
  partida «misiones» (misión 2): jugador S/MTD y Garuda 2 Harrier en STANDBY; el juego pide los modelos del F-15E
  (378/379) y del F-2A (366/367) y el port los cambia por los del S/MTD (935/936) y del Harrier (926/927)
  (`prueba-20261216-011222`). La misión 1 no deja elegir avión ni compañero, y la 2 empieza en la pista sin
  cinemática: **falta ver una cinemática del motor con los Garuda** en otra misión (preguntar al usuario cuál). Ruta:
  `probar.ps1 -Partida misiones -Guion '^6s-13s/2s:START; ^10s-13.5s/1.5s:A; ^9.6s-13.5s/1.5s:LEFT*0.2s; ^30s:A;
  ^34s-600s/1.5s:A'` con `--ac6_pad_hangar=8 --ac6_pad_hangar_wingman=15` (S/MTD y Harrier). contadores del Harrier en blanco en el hangar; ver el traspaso de
  contadores al acabar una misión.

## 15/12/2026 (21:35): F-15 S/MTD jugable como avión 17 (fase 4 y 5 hechas); instalado

Instalado (Garuda.exe SHA-256 8FABD18BFB3F…) con el paquete nuevo de dos aviones en `juego/mods/aviones-adicionales`
(y en `E:/AC6/mods-locales/aviones-adicionales`, `extraido/aviones-adicionales`). Sin subir a GitHub.
- **Código** (`src/ac6_aircraft16.cpp`, commit «Aviones invitados…»): el estado y las constantes del avión 16 pasan a
  `struct Guest` (anfitrión, número de menú, filas, recursos del hangar `virt`/`virt_host`, registro propio, nodo, fila,
  textos); `kKinds[]` describe cada uno: Harrier (anfitrión 5, menú 15, recursos 3000/3100, `avion16.txt`, textos
  993/2252) y S/MTD (anfitrión 8 = F-15E, menú 16, recursos 3200/3300, `avion17.txt`, textos 2268/2284). `Use` fija el
  invitado en curso (`t_g`); cada gancho elige el suyo (por número de recurso, por nodo de la lista, por elegido).
  Lo propio del Harrier (repertorio de especiales, dos especiales, pilones, luces, HUD) solo corre con el Harrier.
- **Lista del hangar:** `AddMenuRow` añade un renglón por invitado (nombres `txt_A_15`, `txt_A_16`; la película trae
  hasta `txt_A_23`), bucles hasta 14 + n, profundidades de 5 en 5 y de 1 en 1; `what 214` = 15 + n. Tabla de filas
  compartida (`g_rows_table`) con la fila de cada invitado en su número de menú; nodo del 2.º detrás del 1.º.
- **Textos:** registros libres comprobados como «----»; H50000_1xx/3xx de cada invitado redirigidos. Las letras se
  toman de la fuente del texto de referencia (antes, por cercanía, la «S» y la «T» salían de otra fuente:
  «F-15 C/MDD», `prueba-20261215-211912`). La ficha y los nombres de pintura van en cada entrada (`ficha.poner`).
- **Paquete AC6AV002** (`ac6_aircraft_mods.cpp`, `construir.py`): lista de aviones {plantilla, primera fila, filas}
  detrás de la cabecera; AC6AV001 sigue valiendo (= solo el Harrier). `construir.py` ordena las recetas por `orden` y
  construye `recetas/f15mtd.json` (`"constructor": "f15mtd"`, `f15mtd.entradas`): modelo + 4 pinturas (GARUDA, S/MTD,
  NASA ACTIVE, NIGHT; la 4.ª con la plantilla 381), estadísticas `AJUSTE_SMTD` y ficha propia. Filas: Harrier 926-934,
  S/MTD 935-939 (18,8 MB).
- **Pruebas:** Harrier con el paquete viejo (`prueba-20261215-211013`) y con el nuevo (`prueba-20261215-212637`):
  hangar, nombre, pilones y vuelo iguales. S/MTD (`vuelo-avion.ps1 -Pasos 8`): renglón 17 «F-15 S/MTD», ficha «F-15
  S/MTD Agile Eagle» y descripción, especiales del F-15E, misión volada con la pintura GARUDA
  (`prueba-20261215-211912`) y con la nocturna, 4.ª pintura (`prueba-20261215-212335`).
- **Falta (fase 3 y 6):** SORTIE/USAGE/DESTROYED del S/MTD muestran los del F-15E (comparten anfitrión); repertorio
  propio de especiales (QAAM/XMA6/FAEB/GPB del plan) sin hacer: lleva las del F-15E; animación de toberas y canards,
  postquemador en la boca rectangular (puestos 2-3 a z ≈ -410), cinemáticas, setup y zip. Después del avión: la
  optimización del motor desde su código (pedido del usuario).

## 15/12/2026 (21:00): destellos de las luces y postquemador con más detalle, en todos los aviones; instalado

Instalado (Garuda.exe SHA-256 046F974ADE49…). Sin subir a GitHub. Código en `src/ac6_harrier_fx.cpp`.
- **Cómo arma el juego los efectos del avión** (`--ac6_fx_log=true`, registro de generadores de cada efecto del
  jugador): el pedido lleva en +16 la entrada de la tabla de efectos del avión (F-15E: 0x8276A1B0 + 24·puesto).
  Puestos 0-1: llama tipo 9 (def 8243BEEC, largo 3,2 fijo: brillo de la tobera) + tres generadores tipo 8; puestos
  2-3: llama tipo 9 (def 8243DCEC, largo 2 a 8 según la potencia: el penacho del postquemador); 4-5 tipo 10; 6-7 tipo
  29; 9-14 luces de navegación, dos generadores tipo 5 cada una (defs 0x8241F8EC..0x824232EC, compartidas por todos los
  aviones; +12 = 3, +16 = 0,4-1).
- **Destellos de las luces** (`ac6_destellos_luces`, por defecto ×2, sobre los campos `ac6_destellos_campos` = 12,16):
  se agrandan las definiciones de tipo 5 la primera vez que se crea cada una; vale para todos los aviones (también el
  Harrier y los enemigos). Solo +16 no cambiaba nada; +12 y +16 ×3 daban destellos en estrella claramente más grandes
  (`prueba-20261215-204914`), y se dejó ×2. Harrier visto con sus luces (`prueba-20261215-205213`). El trazado de
  shaders (`--ac6_vk_dump_seconds=20 --ac6_vk_trace_at=105`) quedó sin uso: las luces no se distinguían por shader.
- **Postquemador** (`ac6_postquemador_nucleo`, encendido): a cada llama del avión del jugador (salvo el Harrier, que
  tiene sus cuatro toberas) se le crea una copia en el mismo nodo, ×0,62 de ancho, ×0,55 de largo y ×1,35 de brillo:
  núcleo amarillo-blanco dentro del penacho. Todas las llamas de todos los aviones titilan ±5 % de largo. Visto en el
  F-15E (`prueba-20261215-204207`), 60 FPS. Lámina `documentos/destellos-postquemador-20261215.png`.
- Fase 4 del S/MTD: hecha a las 21:35 (entrada de arriba).

## 15/12/2026 (20:45): F-15 S/MTD, pintura Garuda, toberas como el avión real y piloto de crucero; instalado

Instalado en `E:/AC6/Garuda-Vulkan/juego` (Garuda.exe SHA-256 A8D5B5BC7BEE…; solo cambia el código de pruebas). Sin
subir a GitHub.
- **Pintura Garuda** (pedido del usuario: «tomá el diseño del F-15E»): la pintura de serie del F-15E (379, gris con
  «GM 028», la de Garuda 1) sin repintar, en el primer hueco (`pinturas_smtd.esquema_garuda`, `original = True`).
  Huecos ahora: 379 GARUDA, 380 S/MTD, 381 NASA ACTIVE; la nocturna queda en `ESQUEMAS_EXTRA` para cuando el avión 17
  tenga filas propias. Visto en vuelo (`prueba-20261215-202446`).
- **Toberas unidas al fuselaje** (pedido del usuario con cinco fotos del avión real y de maquetas: «que no se vea como
  algo que no es del avión»): cajas de 1,34 x 0,92 m (antes 1,12 x 0,88), casi juntas como en las fotos, de metal oscuro
  sin pintar (caja, placas y flaps con `uv_metal`); la rejilla de la reversa es una cuadrícula de 11 listones con marco
  y dos largueros que ocupa casi todo el techo (`REJ_*`; el resplandor de las rejillas se ajusta solo); la caja empieza
  dentro del carenado (sin escalón); placas laterales al ras con el frente en rampa (antes sobresalían 5 cm); carenado
  central `cola_castor` entre las dos cajas (tapaba piezas sueltas del F-15E); `uv_pintura(espejo_z=...)` para piezas
  pintadas que siguen la chapa de delante. Visto en vuelo (`prueba-20261215-202446`) y en Blender. Lámina
  `documentos/f15mtd-toberas-unidas-20261215.png`.
- **Guion de vuelo que no se estrella** (pedido del usuario): `ac6_autotest_crucero=<metros>` (`ac6_autotest.cpp`), piloto
  de lazo cerrado con la posición y la actitud reales: cabeceo según el error de altura (±12°), viraje de 60° tirando
  del stick, vuelve si se aleja 6 km del punto de partida, RB a fondo 20 s de cada 40, por debajo de 800 m de lo pedido
  nivela y tira. `vuelo-avion.ps1` lo usa por defecto (`-Crucero 3000`; `-Maniobras` = ciclo de antes, donde «RT» es el
  timón) y gana `-Pintura N`; `probar.ps1 -Crucero N`. `ac6_pad_hangar_paint` ya sirve con 0 pasos (F-15E).
  Resultado: 150 s en vuelo entre 3040 y 3100 m, sin choque ni misión perdida, 59,9 FPS. (Con 25°/45° de alabeo sin
  tirar, el círculo medía ~30 km y la misión 1 se daba por perdida al salir del área: pruebas 201155 y 201631.)
- **Sin hacer todavía:** destellos de las luces de navegación (falta encontrar el draw de las luces de los aviones;
  el VS 9081DE69 es el del sol y las luces fijas) y fuego del postquemador más detallado (falta su textura).

## 15/12/2026 (17:50): F-15 S/MTD, fase 2: tres pinturas propias

`herramientas/aviones-adicionales/pinturas_smtd.py` (nuevo): rasteriza el exterior del F-15E en el espacio de la
difusa (para cada texel, punto del avión, normal y si es piel) y repinta la difusa gris del F-15E (379) por zonas; el
color nuevo se multiplica por el sombreado de la gris (luminancia frente a la mediana, acotada a 0,8-1,12), así quedan
paneles y suciedad y las letras del F-15E muy tenues. Los texeles de los bordes de las islas toman el color vecino.
`paquete_prueba` pone una pintura por hueco (379, 380, 381):
- **S/MTD:** gris de superioridad en dos tonos (#838c94 con manchas #616a73 por arriba; con #9ea7ae salía casi blanco).
  El avión real de 1988-1991 era un F-15B de la USAF en gris; no se encontró su esquema exacto.
- **NASA ACTIVE:** blanco (#d8dbde) con derivas rojas por arriba y banda azul, puntas de ala y de estabilizadores rojas,
  línea azul fina por el lomo y panza gris clara (la NASA lo describe en rojo, blanco y azul).
- **NIGHT:** gris muy oscuro azulado, lomo algo más claro.
Vistas en el juego (`prueba-20261215-174755` la gris; `prueba-20261215-174514` ACTIVE antes de los últimos retoques:
blanco menos saturado, línea del lomo más fina, sin rojo en la panza de las toberas). Lámina
`documentos/f15mtd-pinturas-20261215.png` (arriba gris, abajo ACTIVE sin retocar).
- Falta: nombres en la ficha de cada pintura y las dos que propone el plan para los huecos de más (Garuda y gris de
  superioridad clásica) cuando el avión 17 tenga sus propias filas (fase 4); las letras «GM 028» del F-15E aún se
  adivinan.

## 15/12/2026 (17:40): F-15 S/MTD, estadísticas adaptadas al juego (aceleración bajada)

Pedido del usuario: bajar la aceleración, adaptar al juego con lo que sirva del avión real y de Project Wingman, y
que sea jugable y parecido a PW. `AJUSTE_SMTD` en `f15mtd.py` (proporciones sobre el F-15E de AC6):
velocidad ×1,12, aceleración ×1,20, alabeo ×0,95, giro ×1,10, guiñada ×1,20.
- PW (F-15SMTD frente a su F-15E): ×1,28, ×1,6, ×0,95, ×1,10, ×1,20. Las dos primeras, recortadas: con ×1,6 pasaba
  de ~1700 a ~3000 en 5 s; con ×1,28 y ×1,2 todavía llegaba a ~2500 (el F-15E, ~1770 en el mismo guion).
- Real (Wikipedia «F-15 STOL/MTD», AFTC, SAE 901843): F-15B con F100-PW-220, canards de estabilizadores del F/A-18,
  toberas 2D de ±20° con reversa; despegue con 25 % menos de carrera (rotación a ~68 km/h), aterrizaje en ~500 m frente
  a ~2300 m. No más rápido que un F-15: agilidad en cabeceo y campo corto. Las cifras de régimen de cabeceo y alabeo
  no aparecen publicadas en lo encontrado (los informes de la NASA son escaneos).
- `prueba-20261215-173515`: vuela, pero el guion de prueba (sin corregir la picada desde 4400 m) choca contra un edificio
  a los 105 s porque baja más rápido; no es un problema de manejo. Para las pruebas visuales del S/MTD, acortar el
  tramo con RB o cortar antes de los 100 s.

## 15/12/2026 (17:35): F-15 S/MTD, rejillas que se iluminan, toberas integradas, reflejo y estadísticas de PW

Solo en el paquete de pruebas (`f15mtd.py --prueba-en-hueco`, encima del F-15E); el Garuda.exe instalado no cambia.
- **Rejillas iluminadas** (pedido del usuario: resplandor, no fuego): una losa fina color brasa casi al alto de los
  listones, en el hijo de cada pétalo de flap (`nzln1`/`nzln11`, animaciones 51/53, `animacion_brillo`): la animación
  deshace el giro del flap y la esconde 0,3 m dentro de la caja salvo con el acelerador alto (fotogramas 62-80 del
  motor). Visto (`prueba-20261215-171718`): franja naranja en las rejillas al acelerar, nada en ralentí. Captura
  `documentos/f15mtd-rejillas-brillo-20261215.png`. (En el hueso del flap no servía: con el flap apenas cerrado ya se
  hundía y no se veía nunca.)
- **Toberas menos «pegadas»:** placas laterales y barra de salida con la pintura del avión (antes negras).
- **Reflejo leve de la pintura:** la textura 1 de cada pintura es el brillo especular que el sombreador del juego aplica
  según el sol; se sube ×1,25 + 6 (media 47 -> 65). Comprobado que es ese mapa: con ×2,5 + 30 el avión brilla mucho
  (`prueba-20261215-171000`).
- **Estadísticas de Project Wingman** (pedido del usuario; solo números, `DB_Aircraft` -> `BaseStats`): F-15SMTD
  MaxSpeed 3200, Acceleration 120, RollSpeed 190, TurnSpeed 110, YawSpeed 15 frente al F-15E de PW 2500/75/200/100/12,5
  (PW además le da CanUseAoA). Aplicadas con `construir.parametros` al F-15E de AC6 (×1,28, ×1,60, ×0,95, ×1,10, ×1,20).
  **Ojo:** en el guion de prueba pasa de ~1700 a ~3000 de velocidad en 5 s con RB y se estrella a los 100 s
  (`prueba-20261215-172515`). Si el usuario lo ve excesivo, moderar la aceleración (es la que más pesa).
- **Destellos de las luces: sin hacer.** El S/MTD lleva las luces del F-15E en su sitio (tabla de efectos, puestos 9-14:
  derivas, puntas de ala y costados de las tomas), y el Harrier ya tiene los tipos 1 y 2 del F-15E. Se probó agrandar un
  50 % los carteles del VS 9081DE69 (`ac6_fix_flare_flicker`) y **no son esas luces** (son los destellos del sol y las
  luces fijas): deshecho. Falta encontrar qué draw pinta las luces de los aviones (tipo de efecto -> definición en
  0x8265F584 + tipo·20, `rex_sub_822B32C8`).
- **Fuego del postquemador más detallado: sin hacer.** Es un efecto común del juego (no está en el modelo: las texturas
  del hijo 20 del F-15E son la cabina y la sombra del hangar). El volcado de texturas con el renderer Vulkan
  (`ac6_texture_swaps_dump_enabled` + `ac6_remaster_dump`) ralentiza tanto la carga que el vuelo no llega; probar con
  `-Segundos` más largo o volcar solo en vuelo para encontrar la textura de la llama y hacer una remasterizada.

## 15/12/2026 (14:55): F-15 S/MTD, fuego del postquemador por las rejillas; instalado el diagnóstico de efectos

Instalado en `E:/AC6/Garuda-Vulkan/juego` (Garuda.exe SHA-256 5021B220…): solo añade, con `--ac6_aircraft16_log`,
el volcado de la tabla de efectos del avión que vuela (`AC6 efectos avión N puesto i: tipo t en x y z`, cm). Sin subir.
- **Tabla de efectos del F-15E** (avión 8): puestos 0-1 tipo 101 en (±66,3; 0; -96,1) (llama del motor, dentro),
  2-3 tipo 116 en z = -290 (boca), 41 tipo 86 en z = -290; los libres (-1) no se usan: el juego busca cada efecto por
  su puesto. Para el S/MTD habrá que llevar los puestos 2-3 a la boca nueva (z ≈ -410) en la fase 4.
- **Fuego por las rejillas** (pedido del usuario, «una pequeña parte nomás»): tres lenguas bajas en ranuras alternas
  de la reversa, arriba y abajo, con un degradé rojo-naranja-amarillo pintado en un hueco libre de la difusa de las
  tres pinturas (texeles 770,16, 12×12; `pintura_con_fuego`). Van en el hueso del flap contrario: al cerrarse, la
  lengua baja dentro de la caja. La curva de los flaps es ahora: cerrados 20° de ralentí a media potencia
  (fotogramas 0-50) y abriéndose hasta toda potencia. **Visto en el juego** (`prueba-20261215-145128`): fuego a
  fondo, nada en ralentí; 60 FPS. Captura en `documentos/f15mtd-fuego-rejillas-20261215.png`.
- El lomo de los carenados se aplana hacia la caja desde z = -0,3 (antes -0,8), con más alcance (0,32 m).
- Ojo: el mapa de normales del F-15E (0x10000EAD) codifica el neutro como (0, 127, 0, 128), no (128, 128, 255).

## 15/12/2026 (14:35): F-15 S/MTD, toberas 2D móviles, canards de la guía, sombra, cabina y silueta

Sin instalar ni subir: todo en `herramientas/aviones-adicionales/f15mtd.py` y el paquete de prueba
`E:/AC6/mods-locales/f15mtd-prueba/aviones.pak` (S/MTD encima del F-15E, `--prueba-en-hueco`).
- **Repertorio decidido por el usuario:** QAAM, XMA6, FAEB y GPB (cuentas propuestas 24, 48, 24 y 32, de las de
  serie volcadas del hangar; misiles 160). En `documentos/PLAN-F15MTD.md`. Falta llevarlo al código (fase 4).
- **Modelo según la guía del usuario** (imagen «F-15 MTD · guía de modelado 3D», medida a 49,6 px/m):
  - canards: raíz en x = 1,55, de z = 7,84 a 4,70; punta de z = 6,00 a 4,55; envergadura 2,40; diedro 18°;
  - toberas: caja de 1,12 × 0,88 desde z = -2,25, bisagra de los flaps en -3,35 y boca en -4,1; placas laterales,
    rejillas de la reversa arriba y abajo, barra en el borde de cada flap e interior oscuro de doble cara;
  - el carenado redondo pasa a la sección exacta de la caja (posiciones y normales) desde z = -0,8;
  - tanques conformados desinflados (`sin_cft`).
- **Mismo texturizado que el avión:** la difusa del F-15E lleva el avión visto desde arriba y desde abajo en mapas
  planos (u = 0,5669 - 0,0508·x, v = 0,7301 - 0,0508·z; abajo u = 0,9898 - 0,0508·|x|, v = 0,2699 + 0,0508·z).
  Toberas y canards se proyectan sobre zonas limpias de esos mapas (`uv_pintura`).
- **Toberas móviles:** los flaps de arriba y de abajo van en los pétalos nzln0 (objetos 1 y 76) y nzln10 (45 y
  120), cuyos soportes giran 0° y 180°; sus animaciones (FHM (0, 1, 50) y (0, 1, 52)) se reescriben con la bisagra
  de la caja. El F-15E abre en el fotograma 0 y en el 100 y cierra en el 50 (tobera del F100); el S/MTD, como
  pidió el usuario, se cierra 20° en ralentí y se abre a toda potencia. **Visto en el juego**
  (`prueba-20261215-142941`, RB 84-90 s): abiertas con la llama entre los flaps y cerradas al soltar. Captura en
  `documentos/f15mtd-flaps-20261215.png`.
- Sombra (hijo 18) con volúmenes de canards y toberas; vista de cabina (hijo 16) con canards y sin pilones; silueta
  del HUD (hijo 5) con canards y toberas 2D. 60 FPS en el juego.
- Investigación de las toberas reales: los informes de NASA (TP-2253, TP-1890, CR-135252, TM-100872) son escaneos
  sin texto; de sus resúmenes y otras fuentes: 2D convergente-divergente, flaps de arriba y de abajo, reversa por
  puertos arriba y abajo antes de la garganta, vectorización de ±20° en cabeceo. Sin ley de apertura publicada en
  texto: la curva es la pedida por el usuario.
- Siguiente: pinturas (fase 2), avión 17 en el código (fase 4), receta (fase 5), vuelo y armas (fase 3), pulido.
  `blender_escena.py` admite ahora vistas propias en `escena.json` («vistas»).

## 15/12/2026 (13:55): F-15 S/MTD, plan completo y primer exterior en el juego

- Plan para terminar el avión 17 en `documentos/PLAN-F15MTD.md`, en seis fases:
  1. modelo;
  2. pinturas;
  3. vuelo y armas;
  4. avión 17 en el código (`ac6_aircraft16.cpp` a varios invitados);
  5. receta y paquete;
  6. pulido.
- Decisión de base: el anfitrión es el F-15E, del que se aprovechan esqueleto, animaciones, cabina, sonido y armas.
  Faltan cuatro decisiones del usuario, con propuesta por defecto en el plan.
- `f15mtd.py --prueba-en-hueco PAQUETE` (solo pruebas locales; el paquete está en
  `E:/AC6/mods-locales/f15mtd-prueba/aviones.pak`): el S/MTD encima del F-15E. El cuerpo pierde las toberas redondas
  y gana las toberas 2D (gris oscuro) y los canards; los pétalos `nzln*` y los pilones `swp*` quedan ocultos.
- **Visto en el juego** (`prueba-20261215-135127`, misión 1, `vuelo-avion -Pasos 0 -Paquete ...`): vuela y se ven
  las toberas rectangulares; 59,4 FPS.
- Pendiente de la fase 1: tanques conformados, lejano, sombra, silueta del HUD, quemado de las toberas, y canards
  vistos de lado y de arriba.
- Ojo en las pruebas: con `vuelo-avion.ps1` el paquete se cambia con `-Paquete` (un
  `--ac6_aviones_adicionales_file` en `-Extra` choca con el suyo y no se carga ninguno).

## 15/12/2026 (13:20): icono UGB, pasada baja en la misión 4, tirón del comienzo del vuelo; instalado

Instalado en `E:/AC6/Garuda-Vulkan/juego` (Garuda.exe SHA-256 F3BF15EA…). Sin subir a GitHub. Setup y zip: todavía
los de las 04:48.

- **Icono de la UGB (A1): resuelto.** `wp_icon_0..3` (piezas 198..201 del menú 227, «acSelect») tienen un cuadro por
  avión; con el Harrier el juego usa el del F-2A (cuadro 5). `AddMenuRow` cambia la pieza de ese cuadro (etiquetas
  0x18FC8/0x19184/0x19340/0x194C0) por las de UGB 43, XMA4 31, RCL 33 y XAGM 55, solo con el Harrier elegido. Visto
  en el juego (`prueba-20261215-122016`, t=74 s): bomba, misil, contenedor de cohetes y AGM. Sin comprobar: pasar el
  cursor directamente del F-2A al Harrier (no son vecinos en la lista).
- **`probar.ps1 -Mision` estaba roto desde que se salta la intro (14/12):** los pasos de menú caían en otras pantallas
  y TODAS las misiones acababan en la misma pista con el avión parado. **El recorrido de las 15 misiones de esta
  mañana no vale** (midió un avión parado). Corregido con los tiempos de `vuelo-avion.ps1`; comprobado que entra en
  la misión 4 (Bartolomeo). Hay que repetir el recorrido.
- **Pasada baja (C):** cvar de prueba `ac6_autotest_low_pass=<metros>` (`ac6_autotest.cpp`): con el pase de
  marcadores del HUD (`ac6_ammo.cpp`, `rex_sub_8224EC20`) recoge los enemigos de tierra (bando distinto, tipo fuera de
  400-499, vida > 0) y vuela hacia el más cercano a esa altura sobre él: alabeo ≤ 60°, picado/subida ≤ 15°, RB a
  fondo, dispara A+B cerca. **El acelerador de AC6 es RB, no RT** (con RT el avión no se movía). A 150 y 400 m se
  estrelló contra las crestas de la misión 4; a 1500 m sobrevuela 22-48 objetivos sin chocar. Misión 4
  (`prueba-20261215-125318` y `-130101`): **59,9 FPS, 0 de 39 ventanas de 5 s con un cuadro > 25 ms**: en este equipo no
  se reproduce la caída que ve el usuario. Falta probar más bajo (sin datos del terreno el piloto no esquiva crestas) y
  con combate de verdad.
- **Tirón del comienzo del vuelo (C), en parte:** la reserva de destinos no tenía tamaño de bloque y VMA daba memoria
  dedicada (una reserva del driver de ~130 ms) a cada destino de render: 30 bloques y 108 MB usados de 853. Ahora
  bloques fijos de 256 MB (destinos y texturas; si un destino no cabe, `CreateTargetTexture` lo crea aparte) y ya no
  aparece ninguna imagen lenta. **Pero el cuadro de ~250 ms sigue** en la misión 4: 113 ms preparando 51 texturas
  (153 MB; 110.000 fallos de página de memoria recién escrita) y un draw de 131 ms («resto», sin textura ni pipeline):
  siguiente pista. Probado y quitado: llenar la reserva al arrancar (no sirvió). En Gracemeria con el Harrier el
  vuelo empieza sin tirón (peor 23 ms).
- **Ruedas (A7): sin cambios.** Las ruedas principal y de morro del Harrier van en los huesos de rueda del F-2A
  (tire01..03, huesos 166/173/186) y giran como las suyas. Las de los apoyos de ala van dentro de las patas
  (objetos 114/125) y **no giran**: no queda ningún hueso con animación de rueda libre (194-197 son de las compuertas).
  Haría falta otro hueso animado; sin comprobar en el juego.
- **F-15 S/MTD como avión 17 (A4): diseño en marcha, sin integrar.** `herramientas/aviones-adicionales/f15mtd.py`
  parte del F-15E de AC6 (378, pintura 379): canards (tipo F/A-18, diedro 20°), toberas 2D rectangulares con rejillas
  de reversa, sin pétalos redondos ni pilones (`swp*`). Faltan: tanques conformados, pintura propia y, sobre todo,
  generalizar `ac6_aircraft16.cpp` (hoy es de un solo avión) para el anfitrión F-15E (id 8), el renglón 17 y sus
  datos. Varias sesiones de trabajo.

## 15/12/2026 (08:25): plan de mejoras en curso (documentos/PLAN-MEJORAS-20261215.md), instalado

Instalado en `E:/AC6/Garuda-Vulkan/juego` (Garuda.exe SHA-256 77AB5AFB…) y paquete nuevo del Harrier en
`E:/AC6/mods-locales/aviones-adicionales/aviones.pak`. Sin subir a GitHub.

- **Harrier, apoyos de ala (A6):** compuerta en la panza de cada carenado (se abre 105° al bajar o subir el tren y queda
  a 60° con el tren abajo) y la rueda recogida asoma del carenado también en vuelo (va en el panel «ldgf», objeto 95,
  que el juego enseña con el tren recogido; color: el negro del fondo de las tomas). Las compuertas van en objetos
  sobrantes del tren con una textura (105, 107, 108, 109) enganchados a los huesos libres 194..197: `construir.py`
  reescribe el hueso único de la cabecera del objeto (`mo.rehuesos`); los objetos 136..139 llevan cuatro texturas y
  no sirven. Visto en el juego (`prueba-20261215-081851`). Falta comprobar la animación de la compuerta en VTOL junto
  al suelo y el giro de las ruedas en tierra (A7).
- **Harrier, tomas (A5):** más angostas y con labio más grueso (`modelo_propio.py`, `TOMA_*`). **Piloto (A3):** el
  mismo de los aviones de AC6, sin cambios (`piloto_ac6.py`, `ESCALA_TEX = 1`, `SUBDIVISIONES = 0`).
- **Compañero con el Harrier (A2):** el F-2A de serie también se pide en el hangar con números propios (3100..3103,
  `kVirtualHost`), así el 366 nunca queda cargado como F-2A y el Harrier del jugador tampoco redirige la vista del
  F-2A. En STANDBY el compañero sale con el Harrier (ya salía antes). En la misión el juego no vuelve a pedir ningún
  modelo (ni el del jugador): usa los que cargó el hangar. **Falta verlo en vuelo** (el compañero no entra en cuadro
  en las pruebas) y en las cinemáticas de la campaña.
- **Icono de la UGB (A1):** resuelto a las 13:20 (entrada de arriba).
- **Rendimiento (C):** recorrido de 5 min de vuelo por cada misión libre (1-15, en ventana, ajustes del usuario,
  piloto automático): todas 59,9 FPS de media, mínimo de 5 s 55-57, vuelo estable 1 % más lento 17,6-17,7 ms; el peor
  cuadro, 216-278 ms, siempre al empezar a volar. Misión 4 durante 15 min: 59,8 FPS, sin caída con el tiempo. El
  piloto automático vuela alto: no reproduce la caída que ve el usuario con muchos objetivos de tierra (misión 4).
  Pendiente: pasada baja sobre los objetivos. El tirón del comienzo del vuelo: ~120 ms preparando 132 texturas
  (189 MB) y ~120-136 ms creando una imagen de 640x360 (diagnóstico nuevo `destino ...: reserva/aparte` en
  `CreateTargetTexture`, por ver en la próxima medición).
- **Texturas (B):** opciones simplificadas (launcher y F4) e índice de reemplazos en segundo plano, ya instalados.

## 15/12/2026 (04:48): setup y zip rehechos

`E:\AC6\instaladores`: «Ace Combat 6 Port Setup.exe» (396 MB) y `Garuda01-20261215-portable-sin-datos.zip` (391 MB),
con el código de `vulkan-propio` `e658f5eb` (sexta vuelta del Harrier y aterrizaje en VTOL). Solo esos dos archivos en
la carpeta. Subido a GitHub el 15/12 (`proyecto` `9283b053`, `vulkan-propio` `e658f5eb`, autorizado por el usuario).

## 15/12/2026 (04:30): Harrier, aterrizaje en VTOL fuera de la pista sin daño (manda sobre lo de abajo)

**Instalado** (Garuda.exe `5358B39A75E5`; el paquete no cambia). Sin subir a GitHub.
- Los choques de `rex_sub_82233208` (contacto del avión del jugador con el suelo) piden el daño igual: bit 1 de
  actor+548 y la cantidad en +556 (`82227100` desde `8222FC00`, casco contra el terreno; `8222EB88`, aterrizaje con el
  tren fuera de una pista: daño entero o roce por paso). En VTOL, si esa función levanta la petición, el port la anula
  (`ac6::vtol::AfterContacts`) y el avión se apoya donde tocó (`on_terrain`/`floor_y`; se olvida a 6 m del punto o 3 m
  por encima). Saliendo del modo con más de 40 m/s el choque vuelve a ser el del juego. Los misiles no pasan por ahí.
- Probado sobre Gracemeria (misión 1): `prueba-20261215-041504`, posado en la autovía elevada 2 min con DMG 000 %
  (antes, en el mismo sitio, 42 % de roce y MISSION FAILED: `prueba-20261215-040756`); `prueba-20261215-042023`, posa,
  «despegue vertical» con RB, tren dentro y salida del modo (después se estrella contra un edificio volando sin stick,
  choque normal del juego).
- **Sin probar ni decidir:** el mar probablemente también sirve de suelo en VTOL (no se distingue el material; en
  `prueba-20261215-040253`, con el gancho anterior solo en `8222FC00`, el mar lo destruyó); si el usuario prefiere que en
  el agua se hunda, hay que mirar el material del contacto (`8222FC00` mira `+184 == 10` y lo guarda en actor+10222).

## 15/12/2026 (03:55): Harrier, armas en pilones fijos y VTOL con L3 (manda sobre lo de abajo)

**Instalado** (Garuda.exe `3A8B6D1C3648`, `aviones.pak` `8315c777d98e` en `mods-locales` y en `juego/mods`, con su
huella para que el launcher no lo rehaga). Sin subir a GitHub.

Pedido del usuario (captura de WEAPON SELECT de la misión 05):
- **WEAPON SELECT en dos pasos** (`PadHangar` en el hilo del mando y `rex_sub_8214B918`): en el primer paso la A no
  llega al menú (si le llega, el guion pasa solo a su página siguiente aunque el juego siga en WEAPON SELECT:
  `prueba-20261215-032932`) y el port anota la especial resaltada; en el segundo la A sí llega y el menú avanza. B en
  el segundo vuelve al primero. **La misma otra vez = sola**, en los seis pilones (sin la celda «NINGUNA»: el guion no
  tiene una quinta lista). Aviso arriba de la pantalla con el paso (ARMA ESPECIAL 1/2 y 2/2, `HangarNotice`, menú del
  port). La partida guarda la primera (el juego escribe la resaltada al confirmar: se repone después); la segunda va
  en `avion16.txt` (`s:`). Se quitó `TrackChoice` (el juego escribe en la partida la especial resaltada al mover el
  cursor). Probado: «primera especial XAGM; elige la segunda» y «lleva XAGM y RCL» (`prueba-20261215-033915`).
- **Pilones fijos** (`ArrangeSkeleton`/`ArrangeModel`, al cargar el modelo): MSL en el pilón exterior (`harrier.py`,
  huesos 106/107 pasados de 2,55 a 3,94; paquete reconstruido), la primera especial en los cuatro del medio y la segunda
  en los dos interiores; sola, en los seis. Se reescriben los grupos `swp1-4` y sus puntos (786+12·casilla+k) en los
  esqueletos 2, 6 y 10. Al cambiar de arma en vuelo con SELECT no se mueve nada. Visto en vuelo con XAGM sola: tres por ala.
- **Probado en vuelo con XAGM + RCL** (`prueba-20261215-034529`): «pilones con XAGM en el medio y RCL», SELECT pasa
  XAGM -> RCL, el panel de dos renglones cuenta (XAGM 32 -> 28, RCL 24 -> 23), aparece STALL al frenar.
- **Salvas:** la segunda tiene dos puntos y dispara de a 2; sola, seis puntos. **Sin medir** el número por salva.
- **Duda:** bajo cada ala se ve un cilindro gris azulado cerca del pilón del medio en todas las cargas (también antes de
  este cambio). Sin identificar: puede ser una pieza del modelo o el punto de id 86 (huesos 125/127).
- **Silueta del HUD con la carga** (`DrawStores`): en el alfa de la textura de la silueta (hijo 5, 128x128 en mosaico de
  Xbox) se dibuja cada pilón con su forma: MSL fino, misil con aletas, bomba gruesa, contenedor de cohetes. Visto en vuelo.
- **Icono de la UGB: SIN ARREGLAR.** Los iconos de ELEGIR son los de las cuatro casillas del F-2A (LASM, QAAM, XMA4,
  UGB): por eso la UGB (casilla 1) enseña un misil y la XAGM (casilla 4) una bomba. No salen de `wp_N_list` (que el port
  ya cambia: nombres, textos y el gráfico `wp_chart` vía `_root.wpID`); el guion solo pone a los `wp_icon_parts_i` los
  cuadros `default`/`selected`/`noWP`, y a `wp_icons` el cuadro `sl_k`. El dibujo de cada arma lo decide otra cosa
  (probablemente el código nativo con la fila del F-2A). Salida rápida si no se encuentra: reordenar las casillas
  (XAGM 1, RCL 2, XMA4 3, UGB 4): tres iconos bien y el de los cohetes con un misil.
- **Vista previa en el hangar** (`HangarPreview`): reescribe el esqueleto al cambiar la elección, pero el hangar no lo
  vuelve a leer: el avión del hangar enseña la carga que tenía al cargarse. Queda pendiente.
- **VTOL:** la cruceta vuelve a su función del juego. **Un toque de L3 entra y sale del VTOL**; mantenido medio segundo
  saca o recoge el tren. Sin entrada automática al frenar: el Harrier entra en pérdida como cualquier avión.
- **Falta:** ~~aterrizar en VTOL sobre el terreno sin daño~~ (hecho a las 04:30, arriba); icono de la UGB (arriba); vista previa en el hangar (el
  esqueleto del modelo cargado ya no está en su búfer: el nodo de carga queda con +4 = 0 tras cargarlo).
- Pruebas: cvar nueva `ac6_pad_hangar_second=N` (tras las especiales, confirma, mueve N casillas y confirma la segunda).

## 15/12/2026 (01:50): Harrier, quinta vuelta instalada

Subida a GitHub el 15/12 (`proyecto` `cee054e4`, `vulkan-propio` `3072db10`, autorizado por el usuario).

Pedido del usuario (con capturas de la sombra en la cinemática y de la rueda de ala):
- **Armas:** sin conjuntos fijos. WEAPON SELECT enseña las cuatro (UGB, XMA4, RCL, XAGM), cada una en su fila con
  su nombre y subtítulo del juego. Se llevan hasta dos, en la combinación que se quiera: la partida guarda solo
  la última confirmada; al confirmar otra, la de antes pasa a segunda (`TrackChoice`, `Pair`, `avion16.txt` con
  `s:` y `l:` por jugador). Si las dos son la misma, va una sola y el HUD queda como el del juego. SELECT, el HUD
  de dos renglones y los modelos a la vista usan la pareja. En prueba: «jugador 0 lleva XAGM y UGB». **Sin ver
  en vuelo** el cambio de arma y el HUD con una pareja libre.
- **Garuda 2 con el Harrier:** los recursos del modelo se cambian si lo eligió el jugador **o** el compañero
  (`SelectedAny`). Visto en la cinemática de la campaña (Harrier gris de Garuda 2) y en STANDBY. Si uno lleva el
  F-2A de verdad y el otro el Harrier, los dos salen Harrier (piden el mismo recurso).
- **Toberas:** el canal 13 lo pone el juego entre 0 y 1 (postcombustión) en las cinemáticas: ahora las toberas
  solo bajan con valores negativos (cuadros 0..50, `harrier.py`) y el port escribe `-ángulo/98`. Sin ver aún
  en pantalla.
- **VTOL:** stick izquierdo = adelante, atrás y a los lados; RB sube y LB baja; LT/RT giran. Subida 35 m/s
  (medido), bajada 32 m/s (10 con el tren fuera, medido). Tren: sale solo en VTOL a menos de 200 m del suelo (la
  última pista tocada o, si no, el nivel del mar: sobre montañas puede salir antes); L3 sigue a mano.
- **Ruedas de ala:** ya existían (huesos `lsus01`/`rsus01`, que siguen al tren). La rueda de la captura es la de
  ala recogida, que asoma por la cola de su góndola. Se ven fuera en el hangar y en la cinemática. **Sin ver** de
  lado en vuelo con el tren fuera.
- **Sombra fantasma de la cinemática:** el F-16C de serie hace lo mismo (sombra más clara que el asfalto, en
  `prueba-20261215-013947`): es del renderer, no del Harrier. Queda abierta, para una tarea aparte.
- Pruebas: cvar nueva `ac6_pad_hangar_wingman=N` (mueve el cursor en la elección del avión del compañero). La
  campaña nueva hasta el despegue: `probar.ps1 -Ruta mision1_cine -Segundos 330 -Capturas 1` (cinemática ~280-315 s).

## 14/12/2026 (23:55): Harrier, cuarta vuelta instalada (manda sobre lo de abajo)

Pedido del usuario (con una captura de las rayas):
- **Cámara con el stick derecho:** el port no tocaba RS; en `juego/ac6recomp.toml` del usuario había `ac6_pad_remap =
  "RS=LS"` (pestaña «Mando» del configurador), así que RS llegaba como LS. Quitada (copia en `ac6recomp.toml.antes-rs`).
  En la prueba RS pasa exterior -> solo HUD -> cabina.
- **Rayas estiradas:** eran el volumen de sombra (hijo 18, objetos `*_SVM`): el juego estira hacia atrás de la luz los
  vértices que no miran al sol, y nuestra malla simplificada (normales suaves, sin aristas de grosor cero) se abría en
  rayas. Nuevo `volumen_sombra.py`: envolventes convexas de cada pieza (en tramos de 1,2 m), caras planas con sus
  vértices y dos triángulos de grosor cero por arista, como el F-2A (348 caras cerradas). 3 550 caras, un polígono.
  En la prueba ya no se ven rayas.
- **Piloto:** el de todos los aviones de AC6 (polígono 2 del cuerpo del F-2A, entrada 366) con su textura sacada de la
  pintura del F-2A a la mitad libre de la textura mecánica (`piloto_ac6.py`, se lee del disco al construir). Quitado el
  propio de elipsoides; la cabina en primera persona ya no dibuja piernas (las de AC6 no las tienen).
- **Pintura según la del juego:** medido el brillo y la difusa del F-2A: el desgaste está en el brillo (grano 2,8,
  manchas medianas 7 y grandes 5, redondas) y la difusa es casi lisa. Ahora igual; el ruido de suciedad, que era diez
  veces más fino en un eje (vetas), ya no entra en el brillo.
- **Alerones con el cabeceo:** canales de animación del avión (registro `--ac6_harrier_canales`): 0-1 estabilizadores
  (cabeceo + alabeo), 4-5 alerones (solo alabeo), 13 toberas. En `rex_sub_8229D868` se suma a 4-5 el 70 % del cabeceo
  de 0-1 (fuera del VTOL).
- **VTOL:** RB acelera, LB frena o va atrás, LT/RT giran, stick izquierdo atrás sube / adelante baja / a los lados
  desliza. Estabilizador: sin mando no empuja nada y la velocidad se anula del todo (antes quedaba arrastrándose).
  Aceleración 16 y frenada 22 m/s² (antes 10 y 12), subida 18 y bajada 20 m/s². El gatillo o botón que se tenía al
  entrar no cuenta hasta soltarlo. Ya no se sale con el stick: solo con la cruceta derecha. Probado: frena hasta 0,0
  sin cola. **Sin probar a mano:** RB y LT (el guion de prueba pisa RT y gira el avión).
- **Baja altura:** por debajo de 1 500 m (del todo a 500) la tabla de giro [1036..1072] crece hasta un 25 % y la
  pérdida de velocidad en los giros baja de 0,10 a 0,05 (como el VIFF del Harrier real). Sin medir con medir-tirones.
- Instalado: Garuda.exe `C9D7CA5A6F80`, paquete con huella `c296ca7d…` en las dos carpetas. Setup y zip rehechos.

## 14/12/2026 (23:10): Harrier, tercera vuelta instalada (manda sobre lo de abajo)

Pedido del usuario sobre un video (`juego/videos/AC6-20261214-220151.mp4`) y 9 capturas (`respaldo-conversacion/
capturas-referencia-harrier/ronda3`: 1-5 F-15E de AC6 como referencia de texturas, 6-9 Harrier de Project Wingman de frente).

- **Cambio a especial sin salto:** `Mount()` ya no llama a `82230A68` (rearme completo): hacía desaparecer el avión un
  cuadro y saltar la cámara al pasar de UGB a RCL (20,3 s del video). Ahora solo vuelve a montar las armas (`822322E0`),
  como hacen los demás aviones. Probado: «especial UGB -> RCL», RCL dispara, sin cierres. Sin comprobar con cuadros
  sueltos (capturas cada 1 s) ni si queda trabado el blanco fijado de antes.
- **VTOL en la cruceta derecha** (un toque entra y sale; se quita del juego). L3 ya no conmuta el modo: mantenido medio
  segundo saca o recoge el tren. RS vuelve a ser la cámara del juego. Control más suave, con las ideas del AV-8B de
  verdad (la palanca inclina el avión y la inclinación lo mueve; el acelerador manda en la vertical): subida hasta 24 m/s
  y bajada hasta 20 (13 y 15 m/s² de aceleración; antes más lento). Probado: se activa en el aire y frena hasta quedarse
  quieto. No se probó salir del modo con la cruceta en el aire.
- **Destellos en las luces:** las de las puntas de las alas pasan al tipo 1 y las de la deriva y la panza al 2, los que
  usa el F-15E (tabla de efectos 0x82765B30). Se ven en vuelo: blanco en la deriva, rojo y verde en las alas.
- **Texturas como el F-15E de AC6:** el brillo ya no se estira a los percentiles del F-2A (eso volvía el ruido manchas y
  vetas); queda casi uniforme alrededor de su mediana. Suciedad, líneas de paneles y oclusión, a la mitad. La estrella de
  Garuda pasa a escarapela gris de baja visibilidad dentro de un aro (antes parecía un destello). Vale para las 8 pinturas.
- **Sombras raras:** la malla de sombra se simplificaba con celdas de 14 cm y se apartaba de la superficie; ahora 7 cm
  (36 000 triángulos, el máximo que cabe en un polígono; con 5 cm hacen falta dos). **Queda algo:** en la vista desde
  arriba aún se ven rayas finas en diagonal sobre el lomo (sombra del juego sobre el propio avión), mucho más suaves.
- **Tomas de aire** como las capturas de frente: boca en «D» alta, lado del fuselaje casi recto, labio fino y negro a
  pocos centímetros. Vistas de Blender en `E:/AC6/mods-locales/vistas-r3`.
- Instalado: Garuda.exe `315438A9D722`, paquete en las dos carpetas de mods con su huella (`726d05c3…`). Setup y zip
  rehechos. Incluye los subtítulos de las 22:05.
- Diagnóstico que se queda: con `ac6_aircraft16_log` se vuelcan los tipos de efecto de las casillas 0-63 de los aviones 0-14.

## 14/12/2026 (22:05): subtítulos de WEAPON SELECT con las dos armas del conjunto

- `PatchName` (`ac6_aircraft16.cpp`) pone en los textos 2406 + puesto (`kSelectSubtitles`, el subtítulo bajo el nombre) las
  dos armas: «UNGUIDED BOMB / ROCKET LAUNCHER» y «AIR-TO-AIR MISSILE / AIR-TO-GROUND MISSILE»; con la traducción propia
  «BOMBA NO GUIADA / LANZACOHETES» y «MISIL AIRE-AIRE / MISIL AIRE-TIERRA» (se reconoce por el subtítulo original de la UGB;
  otro idioma deja el del juego). El salto de línea se toma del subtítulo de XMA4.
- **Probado en inglés** (`prueba-20261214-215943`). Sin probar: en español y que los demás aviones conserven el suyo.
- Setup y zip rehechos a las 22:02 con este código. **Sin instalar en Garuda-Vulkan:** el usuario tenía el juego abierto;
  ejecutar `instalar.ps1` cuando lo cierre.

## 14/12/2026 (21:15): Harrier, segunda vuelta instalada (manda sobre lo de abajo)

**Hecho e instalado** (port `29F25E55D1B7`, paquete `aviones.pak` `e393eecb0fc8` de 12,3 MB en las dos carpetas de mods con
su `aviones.huella`; launcher, setup y zip del 14/12 21:11). Subido a GitHub el 14/12 (`proyecto` `67ab6744`, `vulkan-propio` `983924cd`, autorizado por el usuario). Detalle del trabajo en `documentos/TRASPASO.md`, sección 0.

- Luces y efectos: `rex_sub_822AC800` en `ac6_aircraft16.cpp` da al Harrier una copia de la tabla `0x82765B30` (94
  registros de 24 B {0, tipo, 0, x, y, z}, cm, x positiva = ala derecha) con sus puntos (`kEffects`, los mismos que `LENTES`
  de `harrier.py`). `Esqueleto.copiar_puntos` lleva los puntos a los esqueletos de menos detalle (hijos 4, 6, 8, 12).
- Panel del tren recogido: objeto «ldgf» (pieza 95).
- **Probado** (`prueba-20261214-210043`): ocho pinturas, lista WEAPONS (MSSL 110, UGBL 40, XMA4 52, RCL 24, XAGM 32), los
  dos conjuntos en WEAPON SELECT, vuelo con XMA4/XAGM en el HUD, luces roja y verde en las puntas (vistas en la repetición).

**Queda:**
- **Sin probar:** disparo de UGBL y RCL y SELECT en vuelo con este paquete. Ojo con los guiones: los pasos `!Ns` usan el
  tiempo total de la prueba y solo cuentan en vuelo (el despegue llega hacia los 90 s en `vuelo-avion.ps1`).
- Las letras al azar bajo «XMA4+XAGM» en WEAPON SELECT NO son un fallo: es la animación del juego, que a los 2 s deja «ADVANCED MEDIUM-RANGE / AIR-TO-AIR MISSILE» (`prueba-20261214-214551`). Las capturas anteriores eran de menos de 4 s.
- El autopiloto de `vuelo-avion.ps1` estrella el Harrier en el giro de alta G (~35 s de vuelo).

## 14/12/2026 (14:05): el Harrier sale como avión nuevo en la lista del hangar (manda sobre lo de abajo)

**Hecho, probado e instalado** (port `A780C920A131`, código `77c76802`, paquete `aviones.pak` `60a8be9a5315`; launcher, setup y
zip del 14/12 14:02). Código subido a GitHub (`vulkan-propio`, autorizado por el usuario).

- **Fallo (lo vio el usuario):** en «ELEGIR» el Harrier no aparecía. Estaba detrás del CFA-44, pero el menú tiene 15
  renglones fijos y, al llegar a él, escribía «AV-8B» encima del renglón del F-2A.
- **Arreglo** (`AddMenuRow` y `ShowOwnRow` en `ac6_aircraft16.cpp`): al cargar el menú se le añade en memoria el renglón 16
  (marcador y texto), los cinco bucles del guion recorren 16 y el resaltado usa el 15. El F-2A conserva el suyo.
- **Formato del menú** (recurso 227, hijo (0,0), película «SWG» `acSelect`): matrices en +0x54/+0x58 (64 B), constantes
  del guion en +0xDC (348), nombres de pieza en +0xBC (144), piezas en +0x7C. Grupos de renglones: pieza 120 (marcadores) y
  135 (textos); orden de poner = {4, profundidad, pieza, nombre, matriz}. Los nombres se buscan en tablas ordenadas: uno
  añadido al final no se encuentra, así que los renglones usan `txt_A_0..15`, que ya existían (hay hasta `txt_A_23`: sirven
  para 8 aviones más). Detrás de la película hay unos 52 KB libres; la copia de las matrices ocupa 44.
- **Probado:** en inglés (`prueba-20261214-135554`) y con los ajustes, DLC, traducción y una copia de la partida del usuario
  (`prueba-20261214-135802`): lista, WEAPON SELECT, compañero y vuelo, sin cierre.
- **Paquete viejo reinstalado:** a las 12:24 el launcher instalado (de las 07:56) recompiló el juego y repuso su paquete, sin
  los arreglos de las 11:30. Regla: **tras cambiar herramientas o código, rehacer también `AC6 Vulkan.exe`**
  (`instalar.ps1` lo hace). Comprobado que el nuevo lleva el código y las herramientas al día.

**Queda, menor:** las cifras SALIDAS, USO y DERRIBOS del Harrier son las del F-2A (comparten registro en la partida). La
tienda usa otro menú (recurso 228, `hangar`): ahí el Harrier no sale a propósito, y no se ha revisado. El setup de las 14:02
no se ha probado instalando (mismo procedimiento que el de las 11:33, que sí).

## 14/12/2026 (mañana): Harrier terminado, ocho pinturas

**Hecho, probado en el juego e instalado** (port `4C6290E5E738`, paquete `aviones.pak` de 32,0 MB `60a8be9a5315`;
setup y zip del 14/12 11:33; código `b39d960d` y `acea2d8a`, herramientas `6e0417c1`).

- **Vidrio transparente y piezas bien pintadas:** el exterior no usa los materiales del NDXR, sino la tabla **MATE de
  cada pintura, hijo (0,1)** (7 materiales, 153 polígonos). `materiales_exterior()` de `construir.py` reparte pintura (0),
  mecánica (3) y cristal (5).
- **Tomas de aire y motor:** conducto hasta el ventilador, 23 álabes en 3D, cono y aro; toberas con fondo.
- **Cabina propia** (`cabina_propia.py`): panel, visera, HUD, pantallas, consolas, asiento y palanca; más clara. R3 pasa
  por exterior, solo HUD y cabina.
- **Superficies móviles:** alerones, flaps, estabilizadores y timón se mueven en vuelo.
- **Tren animado:** actor+10108 (1 dentro, 2 recogiendo, 3 sacando, 4 fuera). **L3 mantenido** medio segundo lo saca o
  recoge (hasta 650 km/h, unos 350 nudos del HUD); sale solo al bajar en estacionario y se recoge al salir del VTOL o
  por encima de 420 km/h.
- **VTOL:** despegue vertical y normal desde la pista de la misión 2, «Takeoff complete». Entra solo si se mantiene el
  freno 1 s por debajo de 300 km/h, o en pérdida. Se sale con RT + stick adelante (el avión ya no pica al salir).
- **Ocho pinturas:** GARUDA, USMC GRAY, NIGHT ATTACK, BLACK SHEEP, ACE OF SPADES, DESERT, MERCENARY, WHITE MERC. El juego
  trata la 4.ª en adelante como descargable (recurso 923+32·avión+p): `ac6_aircraft16.cpp` las sirve desde el paquete
  también en misión, con la munición de la primera. Probadas en misión todas menos la 2 (USMC GRAY), vista solo en el hangar.
- **Armas en el hangar:** XMA4, XAGM y UGBL con modelo, nombre, icono y descripción propios.
- **Texturas nítidas (11:30):** `ntxr.py` calculaba el principio de los datos 32 bytes más allá (es cabecera + campo
  +0x20, múltiplo de 4096). Todas las texturas del Harrier se escribían con los bloques de 4x4 corridos: puntitos en la
  pintura, emblemas rotos y rótulos de la cabina ilegibles. Corregido en `ntxr.py`, `ntxr_escribir.py` y `mecanica.py`.
- **Rótulos de la cabina:** más grandes, títulos que la visera ya no tapa y números en el teclado central. Leídos en vuelo
  (`prueba-20261214-113015`).
- **Silueta de daños del HUD propia** (`silueta_hud.py`): hijo 5 de la entrada del modelo, 128x128 ARGB, dibujada a
  partir del modelo visto desde arriba. Vista en vuelo; el color con daños no se ha probado.
- **Sonido propio** (`motor_propio.py`): chorro y aullido del ventilador sintetizados, sin grabaciones. El hueco del
  postquemador lleva el empuje a fondo. **Sin oír en el juego** (las pruebas van sin sonido): lo tiene que juzgar el usuario.
- **Setup:** genera el avión en el PC del jugador desde su ISO, sin Project Wingman. Comprobado compilando desde el
  launcher del zip en una carpeta de prueba (código 0, 307 s): el paquete sale idéntico al instalado. El primer setup de
  hoy salió sin el avión porque `paquete/herramientas` era una copia vieja; `empaquetar.ps1` ahora la pone al día solo.

- **Setup y zip de las 11:33 comprobados (11:55):** `Ace Combat 6 Port Setup.exe --prueba` instala (código 0, 42 s) y su
  launcher compila desde cero con `--compilar` (código 0, 307 s); el `aviones.pak` sale idéntico al instalado (`60a8be9a5315`).
- **Subido a GitHub (14/12, autorizado por el usuario):** código del Harrier en `vulkan-propio` (`acea2d8a`) y herramientas en
  `proyecto` (`761fee52`).

**Queda, menor:**
- Las texturas del paquete no llevan mipmaps: puede quedar algo de centelleo en piezas pequeñas vistas de lejos (la mayor
  parte del grano era el error de los 32 bytes). Solución de fondo: generarlos en `src/vk/ac6_vk_textures.cpp`.
- Guiones de prueba: `ac6_pad_hangar_paint=N` elige pintura; en la partida de pruebas se acelera en pista con RB, no RT.

El usuario quiere agregar **más aviones** después: una receta por avión, en el mismo paquete.

## 14/12/2026 (noche): Harrier propio jugable, arreglo del cierre al arrancar y Blender (manda sobre lo de abajo)

**Hecho, compilado, probado e instalado** (port `8FEE81F4B561`, paquete propio de 14,3 MB en
`Garuda-Vulkan/juego/mods/aviones-adicionales/` y `mods-locales/`):
- **Cierre al arrancar con cualquier `aviones.pak`** (viejo o nuevo; sin paquete arrancaba bien). Causa: los textos
  propios del Harrier (nombre, descripción, nombres de armas) iban al montón del sistema (0x3xxxxxxx), POR DEBAJO
  del bloque de textos (0xA33A0000); el desplazamiento quedaba negativo y el juego, que suma en 64 bits, leía en
  0x1300D0000 (fuera de la memoria del invitado). Arreglo (`TextAlloc` en `ac6_aircraft16.cpp`): depósitos de 64 KiB
  en la vista física de 4 KiB (0xE0000000..), siempre por encima; se comprueba que haya memoria física libre antes
  de pedir (el montón aborta si no la hay). El montón físico de 64 KiB por encima del bloque está lleno.
- **Modelo propio a densidad original** (48 516 triángulos en el cuerpo, sin recortes): `ndxr_escribir` escribe los
  índices en tiras largas (`tiras()`, conserva la orientación) en vez de un triángulo suelto por tira: hasta 65 535
  índices por polígono (unos 60 000 triángulos). El cuerpo montado (39 821) entra en un polígono. Cada avión del mod
  va en filas propias (926+), sin pisar a otro avión; todos los aviones del mod en el mismo `aviones.pak`.
- **Pinturas con el diseño de los skins de PW, hechas por código** (`textura_propia.py`): `garuda` (predeterminada),
  `pw` (gris de serie, franja amarilla de aviso en el borde de salida y triángulos blancos en la deriva) y `blanco`
  (blanco, bordes de ataque y tomas en verde y rayas negras en abanico en el ala derecha).
- **Estadísticas de PW** en la receta (`estadisticas_pw` AV-8 2500/75/200/100/12,5 frente al F-16C de PW
  2500/60/210/85/15, aplicadas al F-16C de AC6). `generar.py` ya no pide Project Wingman.
- **Pruebas sin intro:** `probar.ps1` pone `ac6_skip_intro = true` (pedido del usuario); `vuelo-avion.ps1` y
  `vuelo-vtol.ps1` adelantados 24 s. Prueba `prueba-20261214-035656`: FREE MISSION, Harrier propio en vuelo con
  armas colgadas, 174 s sin cierre.
- **Blender 5.3.1** (instalado por el usuario, Microsoft Store): `vista_blender.py CARPETA` exporta el avión montado
  y renderiza vistas (lado, arriba, abajo, frente, tres cuartos, atrás, piloto) y `escena.blend` con
  `blender_escena.py`.

## 14/12/2026 (tarde): Harrier independiente de Project Wingman y ajustes del launcher (manda sobre lo de abajo)

**Decisión:** el Harrier pasa a ser un **mod independiente**: modelo propio generado por código
(`herramientas/aviones-adicionales/modelo_propio.py`) con medidas públicas del AV-8B. PW queda solo como referencia
visual local (siluetas y cotas); no se copia, convierte ni deriva su geometría ni sus texturas. Lo de abajo que usa
PW (malla, cabina `AV8Cockpit`, texturas, sonido de PW, `--pw` en `generar.py`) se sustituye por piezas propias.

**Hecho e instalado** (`11D7CE8C3012`, 14/12):
- Fuera la sección de Project Wingman del launcher y del setup (`Config.cs`, `Builder.cs`, `crear-setup.ps1`,
  `ingles.json`); al guardar se borra `project_wingman_dir` del toml.
- Fuera la opción «Fin (End) cierra el juego» (cvar `ac6_end_quits`, su tecla y la entrada del menú F4, y la casilla
  del launcher, que borra la línea vieja del toml al guardar). Siguen ESC y BACK mantenido.
- **Iconos de botones en el launcher** (Controles › Mando): Automático, Xbox 360, Xbox Series, PlayStation, Switch;
  se guarda como `ac6_pad_glyphs` en `ac6recomp.toml`, el mismo valor que el menú F4 (que ya lo guardaba con
  `SaveConfig`). Compilado; arranque de 45 s sin fallos (`prueba-20261214-032620`).
- Quitados los diagnósticos temporales de `ac6_aircraft16.cpp`.

**Modelo propio (en curso, sin montar en el juego):** `modelo_propio.py` genera fuselaje en superelipses con hueco
de cabina, cúpula en gota, tomas en D abiertas, alas con flaps/alerones en sus charnelas, estabilizadores, deriva y
timón, 4 toberas con tambor y álabes, góndolas, carenados y pilones (48.000 triángulos, 14,1 × 9,13 m), atlas propio.
Silueta comparada con la referencia: difiere en un 10 % del área (faltan el carenado dorsal de la deriva y la
punta del radomo). Referencia de modelado del usuario: guía «Harrier · guía de modelado 3D» (secciones nariz,
cabina, hombro con tomas y cola; toberas Pegasus delanteras frías y traseras calientes con tambor giratorio).

**Siguiente:**
1. `harrier.montar` y `construir.py` sin `--pw` (asiento propio o `asiento=None`, tren propio).
2. Texturas exteriores propias en HD (paneles, remaches, avisos, calcas) y detalles exteriores.
3. Cabina propia (sustituye `AV8Cockpit`), tren propio y textos del hangar (descripción larga, WEAPON SELECT).
4. `generar.py` sin el paso de PW; setup y zip.
5. **Provisional:** el sonido sale del banco de AC6 del disco del jugador.

## 14/12/2026: Harrier, estado actual (manda sobre la sección del 13/12)

**En el juego instalado** (`055C6DA63C63`, 13/12): Harrier como 16.º avión, F-2A intacto, selector de especiales,
estabilidad reforzada, menú F4 nuevo y «OPCIONES DEL PORT» en el menú nativo. Nada de lo de abajo está instalado.

**Hecho en el código, sin instalar:**
- **Todo el código del mod es propio:** `unreal_pak.py` (lector del pak), `unreal_datos.py` (mallas y texturas) y
  `vorbis.py` (sonido) sustituyen a UE Viewer y ffmpeg. `construir.py --pw CARPETA --iso AC6.iso` funciona con el
  Python del kit. Comprobado: extractor idéntico a UE Viewer y Vorbis casi igual que ffmpeg.
- **Inclusión en el setup:** el setup lleva el código y `aviones.pak` se genera en el PC del jugador desde su ISO
  y su Project Wingman instalado (`generar.py`, paso «aviones», `--pw`; casilla en el configurador). Sin PW, el paso
  se salta con aviso y el juego queda sin Harrier. Los recursos de PW no van en el setup, el zip, el repositorio ni
  GitHub. Comprobado `generar.py --solo aviones` con y sin `--pw`; la interfaz y la instalación completa, sin probar.
- **4 llamas leves** en las toberas (`src/ac6_harrier_fx.cpp`). Vistas en vuelo.
- **VTOL:** sin «STALL» en estacionario y toberas que giran (canal de animación 14). Comprobado en
  `prueba-20261214-001932`: entrada con LB a ~290 km/h, ≥25 s estable. El despegue desde la pista está escrito, sin
  probar.
- **Datos:** todos los parámetros del avión derivan del F-16C con las proporciones de PW, no del F-2A.

**Cabina montada (14/12, sin instalar):** `cabina.py` mete `AV8Cockpit` de PW en el hijo 15 (60.269 triángulos:
puesto, paneles, asiento, cúpula y MFD) sobre los polígonos del F-2A, con atlas propio 4096 (texturas `0x1000FA08-0A`)
y materiales cambiados en el NDXR y en el MATE. El hijo 16 lleva solo las alas: el prisma negro desapareció. Visto en
vuelo con R3 (`registros/prueba-20261214-012721`): panel, MFD, marco del HUD y cúpula correctos. Paquete de 38 MB
copiado a `E:/AC6/mods-locales/aviones-adicionales/aviones.pak`.
- **Formatos:** hijo (0,21) = MATE (14 materiales, 51 polígonos, 44 objetos; materiales 16 B, polígonos (índice,
  material), objetos (nº, primero)). Hay que cambiar las texturas en el NDXR **y** en el MATE. En vuelo, R3 cambia la
  vista: exterior → HUD → cabina interior.

**Falta, por orden:**
1. ~~Montar la cabina y corregir el hijo 16~~ (hecho 14/12).
2. Vidrio transparente de la cabina y detalles exteriores (valorar el tren `AV8Gear` de PW).
3. Quitar lo heredado del F-2A: barras y descripción larga del hangar (candidatos: textos 2321..2340), textos de
   especiales y silueta de daños del HUD.
4. Probar: cabina, VTOL (subir con RT, salir, no reentrar), despegue desde la pista, toberas en el hangar; sonido de
   oído (lo tiene que escuchar el usuario).
5. Quitar el registro «AC6 Harrier: llama original clase…» y poner al día los valores por defecto de `vuelo-vtol.ps1`.
6. Instalar exe, `aviones.pak` y `aviones.huella`.
7. ~~Rehacer setup y zip~~ (hecho 14/12 con `c914fa14` + la cabina en `paquete/herramientas`): `E:/AC6/instaladores/
   Ace Combat 6 Port Setup.exe` (396 MB) y `Garuda01-20261214-portable-sin-datos.zip` (391 MB); borrado el del 12/12.
   Llevan «OPCIONES DEL PORT», BACK, la estabilidad (F-2A y CFA-44, en el configurador y en F4), el F4 nuevo y el
   paso del Harrier. Probado `--prueba` en `E:/T/sp` (53 s) y `Garuda01.exe --compilar` con llvm-mingw: código 0,
   981 s, y generó `mods/aviones-adicionales/aviones.pak` solo (encontró Project Wingman). Carpeta de prueba borrada.
   Cuando cambie el Harrier (tren, textos), volver a copiar `aviones-adicionales` y `modelos` y rehacer el setup.

## 13/12/2026: mod «Aviones adicionales» (Harrier de Project Wingman) y modo VTOL

- **Mod extensible:** una receta por avión de PW en `herramientas/aviones-adicionales/recetas/*.json`;
  `construir.py` (+ `disco.py`, `remaster.py`, `../modelos/ndxr_escribir.py`, `ntxr_escribir.py`) genera
  `E:/AC6/mods-locales/aviones-adicionales/aviones.pak` (AC6AV001, 4 entradas de DATA00, ~8 MB). El port lo sirve
  sin tocar el disco (`Source/src/ac6_aircraft_mods.cpp`, cvars `ac6_aviones_adicionales` y
  `ac6_aviones_adicionales_file`, por defecto `mods/aviones-adicionales/aviones.pak` junto al exe).
  **Recursos de PW solo en local:** nunca en el repo, el instalador ni GitHub.
- **Harrier (AV-8 Accipiter), 16.º avión** (filas 926-929; al principio ocupó el hueco del F-2A, ya no): malla de
  PW, cabina en el sitio de la del F-2A, LOD y sombra simplificados; estadísticas de PW proporcionales al F-16C
  (huella [968..980] = 8,75 / 0,65 / −0,3 / 14); velocidad mínima 60; estabilidad de alta G como el F-2A (k 0,10).
- **Pinturas (3 huecos, rehechas el 13/12 noche según los diseños del usuario):** 1) **Garuda 1**
  (predeterminada): la base de PW (diseño 1 del usuario) con el gris azulado de Garuda (68/78/88), manchas oscuras
  como el F-2A de Garuda, estrellas de Emmeria en lugar de las escarapelas amarillas, «028» en el morro; conserva
  el ave blanca de las tomas y la deriva y los paneles blancos del lomo y la raíz del ala (`calcas.garuda`);
  2) la base de PW; 3) **Merc2** (blanco y verde, diseño 2 del usuario). Federation, Merc1 y Monarch, sin hueco.
  Probado en vuelo (prueba-20261213-200029, sin cierres). Referencia de tono y desgaste: foto real del AV-8B gris.
- **Especiales y nombre (13/12 noche, resuelto):** el guion del menú pide el id del avión elegido con `M215_se`
  (`rex_sub_820F6778`) y saca los textos de especiales (H50000_6xx) de una tabla propia por id 0..14; el gancho
  devuelve el id del F-2A (5) cuando es el 15 (`g_menu_guest`), así salen sus especiales (QAAM, LASM...) en la
  lista y en STANDBY; el nombre «AV-8B Harrier II» (texto 2252) se mantiene redirigiendo H50000_105 con
  `g_menu_guest` y H50000_115 en STANDBY. Comprobado con capturas (prueba-20261213-204701: STANDBY «AV-8B Harrier
  II / LASM»). Limitaciones: la descripción (H50000_3xx) sigue siendo la del F-2A; mientras `g_menu_guest` está
  activo, un compañero con F-2A podría ver el nombre del Harrier. El arreglo de 221-223 con `t_host_id` sigue en
  el código (inofensivo, no hizo falta): quitarlo en el próximo cambio del avión 16. Diagnósticos (VirtualQuery,
  pila, «dato», «especial q», textos) quitados; instalado `048F573F16C7`.
- **Sonido del motor de PW en el Harrier (13/12, noche, en `aviones.pak`, sin cambios en C++):** PW no tiene sonido
  propio del Harrier: todos sus aviones usan `PlayerAircraft_Cue` (AircraftExternalClose2 + IdleEngine3, más
  interior y rumble) y `AfterBurner_Cue` (AircraftAfterburner + exterior_bounce), exportados con umodel `-sounds`
  a `mods-locales/harrier-pw/sonido` (solo local). Cada avión de AC6 lleva un banco nub v2.1 de 19 sonidos en el
  **hijo 7 de su modelo**: huecos 3, 4, 7, 8, 11 y 12 = bucle del motor (PCM 22 050 Hz mono, big-endian, propio de
  cada avión); 6, 10 y 14 = bucle del postquemador (XMA, enlazado con 16-18); el resto, comunes.
  `herramientas/aviones-adicionales/sonido.py` mezcla las capas del cue (receta `"sonido"`), hace un bucle de 8 s
  con fundido, lo iguala al volumen del F-2A (RMS 5900) y rehace el banco (ida y vuelta del F-2A idéntica);
  el postquemador pasa de XMA a PCM conservando los enlaces. Muestras para escuchar en
  `mods-locales/harrier-pw/sonido/muestras`. Sin verificar de oído en el juego (las pruebas son sin sonido): si el
  postquemador en PCM fallara, quitar `"postquemador"` de la receta.
- **Selector de especiales del Harrier (13/12, noche, hecho e instalado `055C6DA63C63`):** repertorio de 3
  especiales — XMA4 (52), XAGM (32) y UGB (40, bombas medianas) —, de los que se llevan 2 a la misión («LAGM» no
  existe en AC6: se usó XAGM). Ids de arma (tabla de `822275C0`): 0 UGB, 1 FAEB, 2 XLAA, 3 XMA6, 4 XMA4, 5 SAAM,
  6 QAAM, 7 SOD, 8 SFFS, 9 BDSP, 10 LASM, 11 XAGM, 12 RCL, 13 ADMM, 14 EML, 15 GPB, 16 ECMP.
  - Hangar: fila propia con cuenta 3 y tipos [4,11,0]; la primera elección (A) se apunta (`first[]` en
    `avion16.txt`, 3.er campo) y el cursor pasa a la siguiente; la segunda la guarda el juego; B deshace. Aviso
    ImGui «Especial 1: …». Comprobado: «primera especial XMA4» / «especiales del jugador 0: XMA4 y XAGM».
  - Misión: `821B7620` escala la munición de cada casilla con la proporción del F-2A por dificultad. En vuelo,
    **L3 sin LT** abre/cierra el selector (L3 ya no saca el tren con el Harrier; LT a fondo + L3 sigue siendo
    VTOL) y la cruceta elige (arriba/izquierda = 1.ª, abajo/derecha = 2.ª) en lugar de las órdenes al compañero.
    El cambio (`BeforeWeaponUpdate`, desde el gancho `82233E18`) guarda la munición, monta la otra casilla con
    `82230A68` + `822322E0` + `8222CF38` y devuelve la elección de la partida. Las dos especiales se fijan al
    empezar la misión. Comprobado (prueba-20261213-221851): XAGM→XMA4 (52)→XAGM (32)→XMA4, sin caídas.
  - Arreglado: el mando pasa más de una vez por `OnPad` ya sin L3, que se contaba dos veces; ahora una
    pulsación cuenta si el botón no se vio en 150 ms.
  - Sin verificar con imagen: el texto del selector en el HUD (ImGui, no sale en las capturas) y los rótulos del
    anillo de especiales del hangar. Atajos provisionales: los textos de especiales del menú siguen siendo los del
    F-2A.
  - **Descripción del hangar:** 2253..2267 (H50000_300+id) son los **nombres cortos**, no la descripción; ahora
    se pone «AV-8B» ahí. La descripción larga sigue sin localizar (candidatos: H50000_5xx = textos 2321..2340).
- **Cabina (13/12 noche):** vidrio transparente como los demás aviones (DXT5 con alfa ~35, material del vidrio
  del F-2A; `mecanica.pintar_cristal`); texturas a 2048. Paquete local de 28,1 MB copiado al mod.
- **Pruebas:** minimizada desde el arranque el juego no compone y no hay capturas; para verlas,
  `vuelo-avion.ps1 -FueraDePantalla -Escala 3` (ventana fuera de la pantalla, sin mostrar nada).
- **Texturas remasterizadas (`remaster.py`, 13/12):** islas UV rasterizadas del glTF y fondo relleno (push-pull,
  sin bordes negros), reducción 4096→1024 por áreas en luz lineal + enfoque suave, normales renormalizadas,
  brillo y oclusión calibrados con los percentiles del F-2A (brillo 32/59/87, oclusión media 230, metal realzado),
  oclusión suave pintada en la difusa. Las texturas de AC6 no tienen mipmaps (un nivel): no quedan restos del F-2A.
- **Modo VTOL (`Source/src/ac6_vtol.cpp`, llamado desde el paso del modelo de vuelo en `ac6_fps_physics_fix.cpp`
  y desde el mando en `ac6_kbm_input.cpp`):** se activa/desactiva con **LT a fondo + L3** o la tecla **H**
  (acción `vtol` del teclado). En VTOL: RT sube, LT baja (12 m/s), stick izquierdo adelante/atrás 25 m/s y lateral
  14 m/s, LB/RB giran 0,8 rad/s; el avión queda nivelado (cabeceo → 0, alas a nivel; se escribe la matriz en
  actor+32/+112/+3792 y FM+256, cabeceo FM+16, rumbo FM+20) y la posición la integra el mod (actor+80, anterior
  +160). Al salir: velocidad mínima restaurada y 260 km/h hacia delante. Comprobado (`prueba-20261213-164318`):
  estacionario fijo, sube, baja, avanza, se desplaza y gira en la dirección correcta, actitud nivelada; salida
  comprobada en `prueba-20261213-165306` (vuelve a vuelo normal a ~400 km/h). El «STALL» en VTOL se corrigió el 14/12.
- **Pintura Garuda 1 corregida (13/12, noche):** la luminancia relativa de PW se comprime por arriba (máx. ×1,18)
  porque las tomas de aire claras salían blancas y quemadas con el brillo del juego.
- **Pedidos del usuario (13/12, noche), pendientes:** 1) **avión nuevo en la lista (16.º), no reemplazar el
  F-2A**: devolver el F-2A al original; 2) **llama desde las 4 toberas laterales** (Pegasus: 2 frías delante,
  2 calientes detrás, giran de 0° a ~98° en VTOL), no la central del F-2A; 3) **estadísticas y comportamiento del
  Harrier real y de PW**, nada del F-2A (hoy usa la estabilidad k 0,10 del F-2A por su huella: quitarla);
  4) flaps, alerones, timón y tren animados; 5) armamento bien colocado en cada pilón; 6) texturas finales.
- **Lo averiguado para eso (13/12):**
  - Entradas por avión: modelo = 346 + 4·id, pinturas/parámetros 347.. (id 0..14). Sitios del código con la
    fórmula: `recomp.10.cpp:3146` y `:4913` (0x821B7EB8), `7.cpp:13276` (0x8215E418), `8.cpp:51384`
    (0x8218C9C4) y `:51719`; id del avión: `rex_sub_82152150` / `rex_sub_82090438` (estado del jugador
    ctx+112). Falta: lista del hangar (cuenta 15), nombres, precios, especiales y propiedad en la partida.
  - (13/12, noche) Nombres: texto entrada 3, ruta [0,0], 977 «ANY» y 978-992 los 15 aviones en orden de id
    (F-16C … CFA-44); 1478-1496 es otra lista (todos los aviones, también enemigos: UNKNOWN, TEST1, TEST2, F-4E,
    E-767…). La partida guarda **16 registros por avión de 400 B** (índice 0 = «ANY», 1-15 los aviones;
    ranura + 19544 + 672, ver `rex_sub_8218D918` y `rex_sub_822CBCF8`) y otra tabla de 16 × 112 B; la ranura
    mide 42976 B fijos. El 15 está fijo en al menos 19 funciones (`rex_sub_821CF008`, `822CBCF8`, `8218D918`…).
    Pantalla del hangar: vtable 0x8206341C, constructor `rex_sub_8218BE98`. **Un 16.º avión necesita un registro
    aparte (fuera de la ranura, para no romper las partidas) y parchear esas cuentas y listas: trabajo grande.**
- **Acabado de AC6 en las texturas (13/12, noche):** medidas las del F-16C, F-2A, F-22A y Tornado: difusa de
  color plano con líneas de panel finas y casi sin sombra pintada, brillo oscuro con grano y vetas. `remaster.py`
  ahora pinta poca oclusión (0,88-1,0), saca las líneas de panel del mapa de normales (−22 % en los bordes) y
  añade grano con vetas al brillo antes de calibrarlo.
  - Esqueleto del modelo (FHM (0,2), 0x91): cuenta en +8, hashes en 0x34, nodos de 48 B en 0x2CA4
    (índice, hash, nº hijos, lista, **padre en la palabra 4**), transformaciones de 48 B en 0x360
    (escala, rotación Euler en radianes, traslación). El objeto NDXR guarda su hueso. F-2A: hueso 2 = centro
    de la tobera (0; 0,556; −3,698), huesos 3-73 = 12 pétalos × 5 (`nzln0-4`), 77/78 alerones, 79/80
    timones de profundidad, 81 deriva, 75/76 flaps de borde de ataque, 102-202 tren. **Alerones, flaps y
    timones tienen traslación 0 en reposo: la bisagra viene de las animaciones (FHM (0,1), 82 animaciones)**;
    para moverlas a las del Harrier hay que editar esas animaciones.
  - glTF de PW: malla con piel (65 huesos); piezas separables por hueso: Aileron_L/R (46 vért.), Elevator_L/R
    (40), Rudder (121), Flaps_L/R (44), **EngineFront (726) y EngineRear (694) = las 4 toberas giratorias**,
    Gear (1202, tren exterior). Toberas (PW, m): delanteras (0,881; −0,706; ±1,027), traseras
    (−0,615; −0,706; ±0,864).
- **Decisión del usuario (13/12, noche, definitiva):** el F-2A vuelve a su estado original y el Harrier entra como
  avión NUEVO en la lista, con **su propio tren** (bicicleta: rueda de morro, tren principal doble bajo el fuselaje y
  dos ruedas de apoyo en las alas), nada del F-2A. Hecho: la instalación (`E:/AC6/Garuda-Vulkan/juego`) no tiene
  `mods/aviones-adicionales/aviones.pak`, así que allí el F-2A ya es el original (con su mod de estabilidad);
  `construir.py` se niega a escribir sobre un hueco salvo con `--prueba-en-hueco` (solo pruebas locales, nunca se
  instala). Plan del 16.º avión, por fases:
  1. Datos: entradas nuevas para el Harrier detrás de las 926 de la DATA.TBL (modelo, 3 pinturas/parámetros) y que el
     port sirva el id 15 desde ellas en los sitios de «346 + 4·id» (ver «Lo averiguado»).
  2. Partida: registro aparte para el avión 16 (los 16 × 400 B ya están llenos: índice 0 = «ANY»), guardado por el
     port fuera de la ranura, para no romper partidas.
  3. Hangar: lista de 16 (hoy llena el panel con 15), nombre, precio, especiales, iconos.
  4. Modelo: tren propio del Harrier y superficies móviles; requiere leer las animaciones FHM (0,1).
- **Tren y armamento en el hangar (13/12, noche, en curso):** la prueba `prueba-20261213-171617` muestra el
  Harrier apoyado en la panza (sin tren) y los misiles colgando en los pilones del F-2A. Lo averiguado:
  - El glTF del exterior no trae el tren principal ni el de morro, pero **PW sí los tiene**, en la malla aparte
    `AV8Gear` (corregido el 14/12).
  - Las patas principales del F-2A tienen traslación 0 en el esqueleto: su sitio también viene de las
    animaciones. Hay un segundo esqueleto completo en FHM (0,10) con otros valores (puntas a ±4,76 en vez de ±5,64).
  - Anclajes del F-2A (FHM (0,2), padre 0): 106/107 puntas de ala (±5,64; 0,07; 0,848), 111-114/122/123/125/127
    otras marcas de punta, 115 cañón, 129 cabina, 109/130 tobera; pilones especiales = hijos de `swp1-4`
    (huesos 131/136/143/148): 4 o 6 puntos a ±2,978, ±3,925 y ±4,709.
  - Pilones del Harrier (PW, en coordenadas de AC6 con el desplazamiento del fuselaje (0; 0,719; 2,175)):
    exterior (±3,942; −0,264; 1,461), (±3,201; −0,407; 1,966), (±2,532; −0,264; 2,234), interior (±1,881;
    −0,266; 2,126); cañón (−0,556; −0,632; 3,605); puntas de ala ±4,49.
  - `ndxr_escribir.reconstruir` acepta ahora `conservar` (objetos que se quedan como estaban), para mantener
    el tren del F-2A. Siguiente: conservar el tren, mover los anclajes de armas a los pilones del Harrier en los dos
    esqueletos, construir y comprobar en el hangar y en vuelo.
- `ac6_flight_dump` (volcado del modelo de vuelo) es solo para pruebas: decidir si se quita.

## 13/12/2026: iconos de botones según el mando (Xbox Series, PlayStation, Switch)

- **Pedido:** iconos de PlayStation, Xbox Series y Switch, detectando el mando conectado, y una opción para
  elegirlos a mano.
- **Detección (SDK, `sdl_input_driver.cpp` + `rex/input/sdl/pad_family.h`):** la familia del mando activo
  (Xbox 360 / Xbox One-Series / PlayStation / Nintendo) sale del tipo que da SDL y cambia con el último mando que
  pulsa un botón o mueve un eje; los mandos genéricos cuentan como Xbox. Registro: «SDL: mando activo de la familia N».
- **Opción `ac6_pad_glyphs`** (menú del juego, CONTROLES › MANDO, «Iconos de botones»): Automático (por defecto),
  Xbox 360 (originales), Xbox Series, PlayStation, Nintendo Switch. Al cambiar, los iconos se rehacen solos
  (`src/vk/ac6_vk_glyphs.cpp`, contador de generación en `GuestTexture`).
- **Iconos (HD, rehechos el 13/12 por la tarde):** dibujo propio (`herramientas/glifos/dibujar-glifos.py`, lista en
  `iconos.json`) con aro en degradado, cuerpo oscuro, brillo arriba, sombra y símbolo de color con halo; radio 0,33
  del lienzo para que midan lo mismo que los originales (26 de 40 px). A 240×240 (×6) BC3 en `glifos/<estilo>/<clave>.dds`. Por posición, como SDL: abajo = cruz / B de Switch, derecha =
  círculo / A, izquierda = cuadrado / Y, arriba = triángulo / X; BACK = Vista / Crear / −. `instalar.ps1`,
  `probar.ps1` y el zip de `publicar_version.ps1` copian la carpeta `glifos`.
- **Texturas de botones del juego (volcado de la misión libre, 40×40 f20):** A `cE04F69735127C303`, B `cF614998CE327676F`,
  X `c1DA6934C23BE89AC`, Y `c575A8B614DF3A5B9`, BACK `c245577832627694A`. En los menús recorridos no aparecen
  START, gatillos ni sticks como textura propia; un volcado completo (menús, selección de misión, hangar y vuelo,
  `prueba-20261213-145722`) tampoco tiene LB/RB/START: en la selección de misión son flechas ◄ ►, no botones.
  Si salen en otra pantalla, añadirlos a `iconos.json`.
- **Aviso de BACK integrado (`DrawMenuHint`, `ac6_menu.cpp`):** sin recuadro negro; icono BACK del estilo activo
  (`glyphs::ActiveStyle()`), «OPCIONES DEL PORT» / «PORT OPTIONS» en mayúsculas Bahnschrift, color crema del juego
  y sombra, arriba a la derecha alineado con el margen del juego (0,922 del ancho 16:9). Las capturas de
  `ac6_screenshot_full` no recogen lo que dibuja ImGui: se comprobó con una simulación (`capturas-glifos/aviso-*.png`).
- **Menú F4 con el aspecto de AC6 (13/12, hecho, opción 1 elegida por el usuario):** ya no es una ventana aparte:
  ocupa la pantalla con el fondo azul degradado y las columnas del juego, recuadro con icono y ruta «» OPCIONES DEL
  PORT / »» SECCIÓN», lista de secciones con casillas de aspa (crema la elegida), filas compactas con casilla y franja
  de foco, descripción de la opción enfocada abajo a la izquierda y botones del mando abajo a la derecha
  (LB/RB SECCIÓN, Y POR DEFECTO, A OK, B VOLVER, con el estilo de iconos activo; se pulsan con el ratón). Esquinas
  rectas, Bahnschrift, colores crema del juego. Salir del juego queda en SISTEMA. Sigue siendo ImGui (opción 2,
  que lo dibuje el motor, descartada). Comprobado con `-FueraDePantalla` + `--ac6_menu_test_open=true
  --ac6_menu_test_page=N` y `herramientas/capturar-ventana.ps1` (ahora con DPI real, 1280x720): capturas en
  `capturas-menu/`. Instalado `B95CF046CD33`.
  Para volcar hace falta `--ac6_performance_mode=false` (el modo rendimiento apaga el volcado), además de
  `--ac6_texture_swaps_enabled=true --ac6_texture_swaps_dump_enabled=true --ac6_remaster=false --ac6_vk_texture_prepare=false`.

## 13/12/2026: mod de estabilidad para el F-2A y el CFA-44 (reforzado, instalado `01F7FF827849`)

- **Reforzado (13/12, tarde):** k F-2A 0,20 → **0,10** y CFA-44 0,10 → **0,04**. Con el ciclo nuevo de
  `vuelo-avion.ps1` (misión 01; cada 25 s: 8 s de acelerador a fondo, giro de alta G de 5 s y piloto automático
  del juego LB+RB sin stick 4 s): F-2A 598 → 398 (−34 %), CFA-44 599 → 399 (−33 %), 0 s en el límite, sin entrar en
  pérdida; tras el piloto automático quedan nivelados (G 0,00-0,02). Antes −51 % (como el F-15E de serie).
  Medido con un solo giro por avión, por prisa del usuario: falta repetir con más giros y medir el F-22A de serie
  como referencia. `ac6_flight_stability_k` (AC6/Testing, −1 = el de cada avión) permite probar otros k sin compilar.
  `medir-tirones.py` dice ahora si cada giro entra en pérdida y cómo queda tras el piloto automático.

- **Qué hace:** `ac6_flight_stability` (Mods y launcher, apagado por defecto = juego original). Solo actúa sobre el
  avión del jugador, reconocido por su huella de parámetros [968/972/976/980] (DATA00.PAC, entradas 347-405), y
  solo con carga de G ([348] > 0,1): conserva solo una fracción k de la velocidad que pierde cada paso de fuerzas.
- **Modelo de vuelo (`rex_sub_823046A0`), medido el 13/12:** el estado de velocidad es el vector **[1312..1320]**
  en ejes del avión ([1320] = −adelante, [1324] el cuarto componente). El paso lo gira con la orientación y
  escribe el resultado en [24..32] (la sonda: `v` = [32]). Tocar [24..32] no sirve, porque se rehace en el paso
  siguiente; [192..200] vale 0 en vuelo.
- **Ajuste en vuelo (misión libre, tirón LB+RB de 5 s, `herramientas/medir-tirones.py`):** la respuesta no es
  lineal.
  - F-2A: k = 0 da −12 %; 0,15 da −43 %; **0,20 da −52 % y 0 s en el límite** (sin mod, −67 % y ~4,5 s); 0,30 da −61 %.
  - CFA-44: 0,20 da −63 %; **0,10 da −51 % de media en 4 tirones, ~0,2 s en el límite** (sin mod, −70 %).
  - Referencia, F-15E de serie: −51 % y 0 s.
- **Pruebas:** `vuelo-avion.ps1` a veces entra en una misión que empieza en pista; pasa cuando el hangar llega a
  los 84,9 s en lugar de 89,7 s. En ese caso el avión no despega y no hay líneas `[AC6-FLY]`: hay que repetir.
  Arreglar la navegación del guion si vuelve a molestar.

## 13/12/2026: presentación remasterizada, sincronía del tren, motor adaptado al equipo (instalado `8A48730E432A`)

- **Presentación (vídeo de la pantalla de título):** las «ondas» eran la interpolación a 60 FPS de los vídeos
  (`ac6_movies_60`), que ahora está desactivada por defecto. Remaster nuevo para los vídeos del disco
  (`ac6_movies_remaster`, activado; `shaders/ac6_movie_remaster.h`): elimina bandas y bloques, con tramado.
  Grabado con el grabador del port y comparado con el original del disco: OK.
- **Escena del tren (misión 2, «Grounded Hawk», visor de escenas nº 3):** grabada y comparada con los tiempos
  del disco; subtítulos a ±0,1 s de la voz. El desfase de la campaña venía de la carga del inicio de la escena:
  en el primer segundo no había ritmo de audio medido (`xma_history < 1`) y no se recuperaba el tirón. Ahora usa
  el ritmo nominal del mezclador (187,5 cuadros/s). Tirón simulado de 2 s: +0,00/+0,03 s.
- **Motor según el equipo:** reservas de VRAM y RAM automáticas (`AutoReserves`: con 8 GB de VRAM y 24 GB de RAM:
  texturas 1024, destinos 768, vértices 256 MB). Caché de texturas de hasta 3 GB que guarda 10 min lo que no se
  usa, en vez de 10 s. Grupo fijo de hilos para texturas (núcleos − 1). Hasta 8 hilos de pipelines en juego.
  Reflex «boost» solo cuando la GPU es el límite (tiempo de GPU > 75 % del cuadro).
- **Medido en FREE MISSION con autopiloto (m5 y m9, `-ComoUsuario`):** 60 FPS estables, peor cuadro ~18 ms, 0
  subejecuciones de audio. `nvidia-smi` en vuelo: GPU en P3, ~720 MHz de media (máx. 1830), 37 % de uso, 45 W,
  3,5 GB de VRAM. El ~97 % del Administrador de tareas es un uso alto sobre relojes bajos (el driver ahorra
  energía porque el trabajo es poco), no una GPU saturada.
- **Cuelgue al cerrar (nuevo con estos cambios, arreglado):** el título se termina con `TerminateThread`; un hilo
  del juego podía morir dentro de `Push` con `g_queue_mutex` tomado. Ahora `CloseGuestGate()` cierra la entrada
  al renderer antes de terminar el título. Además, si el cierre sigue bloqueado 6 s después de «renderer
  Vulkan», se termina el proceso. m5 y m9 cierran limpias.
- Videos y extracciones del disco de las comparaciones: borrados.

## 12/12/2026 (noche): pantalla de preparación al iniciar

- Hecho: `src/ac6_first_run.cpp` (diálogo ImGui a pantalla entera antes de lanzar el módulo; gancho
  `ReXApp::OnLaunchModule` en el SDK). Pipelines: `BeginStartupPrep/StartupPrepProgress/EndStartupPrep` en
  `ac6_vk_pipelines.cpp` (hilos extra a prioridad normal sin EcoQoS). Disco: `SetDiscPreloadForeground`/
  `DiscPreloadProgress` en `disc_preload.cpp` (sin esperas ni modo de fondo mientras dura). Marca
  `cache/preparado.txt` = tamaño+fecha del exe + tarjeta/controlador/UUID de la caché. Disco mecánico por
  `StorageDeviceSeekPenaltyProperty`. No sale con `hidden`, `ac6_precache_only` ni `ac6_vk_pipelines_only`.
- Probado: forzado con `--ac6_startup_prep=2`, visible y sin sonido: 17,9 s, sin errores; captura de la pantalla OK.
- Falta: verla en pantalla completa en tu equipo (sale sola en el próximo inicio de la instalación) y en una PC
  limpia. En un HDD lee ~1,3 GB en cada inicio (si Windows ya lo tiene en caché acaba en un momento).

## 12/12/2026 (noche): compilador e instalador más rápidos

- **Medición (launcher `--compilar`, carpeta nueva, 12 hilos):** el registro marca ahora cada fase con su segundo
  (`[t s] fase`) y cada programa con su duración (`(exe: X s, código N)`). Antes de estos cambios: 383 s en total
  (extraer el código 61 s, comprobar Python 22 s, configurar 39 s, generar el código 150 s, compilar 77 s,
  instalar 7 s, pipelines ~20 s).
- **Extracción en paralelo (`packaging/ac6/config/Unzip.cs`, `ParallelUnzip`):** hasta 8 hilos, cada uno con su
  copia del zip; archivos preasignados y escritos con un búfer de 128 KB. La usan el launcher (código incluido,
  10 424 archivos; salta los que ya están con el mismo tamaño y fecha) y el setup (kit de compilación, ~30 000
  archivos). `build-config.ps1` y `crear-setup.ps1` la compilan.
- **Sin la comprobación de Python con el kit:** si `Lib/site-packages` del Python trae numpy, PIL y xxhash, no se
  importa antes (la primera importación tarda ~20 s porque el antivirus revisa cada DLL).
- **Semilla de CMake con 15 comprobaciones más:** las de SIMD de SDL3 (pasan su propia opción `-mavx`...), las
  `/arch:` y `-mavx`/`-mbmi2` de snappy y las de NEON solo dependen del compilador. Siguen sin semilla las tres de
  snappy que compilan con `-march=native` (SSSE3, CRC32, BMI2). `semilla-cmake.py` ya filtra solo esas.
- Resultado (misma PC, carpeta nueva): **383 s -> 269 s**. Hasta configurar: 129 s -> 53 s (extraer 61 -> 39 s,
  configurar 39 -> 11 s, sin los 22 s de Python); generar el código 150 -> 130 s; compilar 77 s. La caché de pipelines
  ya estaba en la segunda medida (~20 s de la diferencia). Instalado `4781A0664490`.
- **Versión final:** licencia de DXC (`packaging/ac6/licencias/DXC-LICENSE.txt`, de
  github.com/microsoft/DirectXShaderCompiler) junto al juego, la copian `instalar.ps1` y el launcher. El aviso
  `missing-next-packet-for-split-frame` es el final normal de un sonido (solo sale en la depuración profunda). Las
  pruebas m12/m13 cerradas a mitad fueron cierres ordenados: el usuario no tuvo ningún cierre jugando.
- Lo que queda es trabajo real de compilación (generar el código y compilarlo, ~225 s). Excluir la carpeta del
  antivirus lo aceleraría, pero es un ajuste de seguridad del usuario: no lo hace el setup.

## 12/12/2026 (noche): estabilidad y precarga eficiente (sin abrir el juego)

- **Cierres posibles corregidos (revisión del código del commit `a890229b` y anteriores):**
  - `disc_preload.cpp` `WarmModules`: miraba la protección cada 64 páginas y podía leer una página
    PAGE_GUARD/NOACCESS (excepción). Ahora recorre región por región con `VirtualQuery`.
  - `ac6_vk_compose.cpp` `Capture`: espera a la GPU sin el cerrojo; si el juego se cerraba a la vez, el cierre
    destruía la cola debajo. Ahora hay un contador de capturas en curso que el cierre espera (hasta 2 s) y la
    captura usa su propia copia del puntero de la cola.
  - `ac6_vk.cpp` `ReportSlowSwap`: calibraba los ciclos con `Sleep(20)` en el hilo de render (un tirón extra de
    20 ms en el primer cuadro lento). Ahora calibra entre dos llamadas sin dormir.
  - Revisado sin cambios: hilos de diagnóstico de `ac6_autotest.cpp` (solo arrancan con sus opciones), texturas
    pendientes, esperas del kernel, cierre por pasos. El cierre del 02/12 (`rex_sub_822BC250`) sigue siendo
    estado del juego y no se toca.
- **Precargas que gastan menos (búsqueda: EcoQoS de Microsoft, guías de caché de pipelines de Khronos/Godot):**
  - `rex::filesystem::SetBackgroundEfficiency()` (EcoQoS, `ThreadPowerThrottling`) en: precarga del disco,
    cargador de texturas HD, vigilante de la carpeta de mods (además a prioridad mínima), hilo que lee shaders
    de la caché e hilos que precrean pipelines. No en los traductores de shaders (el render los espera) ni en el
    modo de precarga del compilador (`ac6_vk_pipelines_only`).
  - `PipelineWorker`: con shaders pendientes recorría hasta 20 000 claves con el cerrojo de pipelines (el mismo
    que toma el render en `RecordPipeline`) y el de shaders cada 2 s durante 10 min. Ahora solo vuelve a
    recorrer si `shaders::Generation()` cambió (contador de shaders nuevos).
  - Búfer de lectura de la precarga del disco: 1 MB en vez de 4 MB.
  - Falta: ver en el juego que la precarga termina igual (tiempos en `ac6recomp.log`, «imagen precargada» y
    «pipelines creados») y que no hay tirones nuevos.

## 12/12/2026 (tarde): sincronía de cinemáticas por código, perfil por equipo (instalado `9257AFBF85F4`)

- **Subtítulos y voz en las cinemáticas del motor (todas las misiones):** la línea de tiempo y los subtítulos
  (reloj en `[r3+108]`, `sub_8232A7C0`, que avanza con el paso de 30 Hz del secuenciador) seguían el reloj de
  la tarjeta de sonido. Cuando el juego llegaba tarde, el driver rellenaba con silencio y lo contaba como
  reproducido: la escena y los subtítulos se adelantaban a la voz en cada corte. Ahora siguen los cuadros que
  entrega el mezclador del juego (`ac6_game_audio_frames`, que ahora cuenta también el silencio que pide el
  propio juego). El ancla se suelta con 0,5 s de diferencia en vez de 100 ms.
  - Hecho sin abrir el juego, como pidió el usuario. Los tiempos de los subtítulos del disco están en segundos
    (bloque de textos, hijo [3]; entrada 474 = escena de la partida nueva: «Here we go!» a 22,59 s).
  - Tren (misión 2) confirmado grabando el 13/12 y corregido el primer segundo (ver arriba).
- **Perfil gráfico según el equipo (launcher):** el perfil se elegía solo en la primera ejecución. Ahora se
  guarda una huella del equipo (`ac6_pc_hardware`: GPU, VRAM, pantalla) y, si cambia (otra PC o nueva
  gráfica), el launcher vuelve a elegir el perfil. Las configuraciones viejas sin huella no se tocan.
- **Precarga del disco:** se pausa en vuelo y en las cinemáticas para no restarles rendimiento.
- Instalado sin probar en el juego (el usuario pidió no abrirlo). Incluye los cambios de precarga y de
  renderizado de las pruebas anteriores. El exe anterior queda en `respaldos\version-*`.

## 12/12/2026: rendimiento en vuelo y cinemáticas (pruebas con ventana y sin sonido)

- **Tirones de 60-400 ms en vuelo arreglados (commit `eaca9c2f`, instalado `80D642594329`):**
  - Con `--ac6_stall_dump_ms=60` (nuevo, solo depuración) el autotest guarda las pilas de todos los hilos si en
    vuelo no se presenta un cuadro en 60 ms. El hilo de grabación estaba dentro de `vkAllocateMemory`: un
    resolve o render target nuevo pedía un bloque nuevo de VMA, y un búfer de vértices nuevo, memoria dedicada.
  - Ahora salen de memoria reservada al arrancar: `ac6_vk_target_reserve_mb` (512, destinos de render, resolve,
    gamma y vídeo) y `ac6_vk_vertex_reserve_mb` (128, vértices en bloques fijos de 64 MB; `blockSize` nuevo en
    `plume::RenderPoolDesc`). Si plume no podía crear en la reserva devolvía una textura vacía; ahora se vuelve
    a la creación normal (también en la reserva de texturas, que ya existía).
  - Ventanas de 5 s en vuelo con un cuadro > 25 ms: m6 de 10 a 1, m7 de 8 a 2; m11-m15 en vuelo estable 0 de 29-30.
    59,8 FPS de media. Queda un pico único de ~275 ms al salir de la cinemática de entrada: desenmarañado de
    texturas nuevas en la CPU (`UntileLevel`); posible mejora, no urgente.
  - Los cuadros lentos de ~670 ms fuera del vuelo son la carga de misión: el hilo del juego usa 640 ms de CPU.
  - La línea `AC6 perf` lleva ahora `audio_underruns` y `audio_silence`. Menú 180 s: 60 FPS estables y 0
    subejecuciones de audio pasados los 5 s de arranque (19 en el arranque).
- **Cinemáticas: subtítulos y voces (commit `c14f2714`):** durante un tirón el sonido seguía y la línea de
  tiempo se pausaba (voz −0,8 s por delante con un tirón de 1 s). Un contador de cuadros de audio reales decide
  si recuperar el tiempo (hasta 5 s, 6 pasos extra por cuadro). Tirón de 1 s: +0,12 s (antes −0,81 s). Cvars de
  prueba `ac6_cutscene_test_stall` y `ac6_cutscene_hitch_catchup`.
- **Pendiente:**
  - Confirmar a oído en la partida nueva (misión 1) y en la escena del tren (misión 2) que los subtítulos
    van con la voz; las pruebas son sin sonido.
  - Menús a fondo (hangar, informe, elección de avión): el guion solo llega al diálogo de carga.

## Estado al 04/12/2026 (revisado el 09/12: entradas superadas quitadas)

- **Compilador del launcher arreglado (12/12, commit `fd114d6c`, instalado `9DFF3D7EAE45`):**
  - La compilación desde el launcher (llvm-mingw) fallaba en el paso 566/703: `function_dispatcher.cpp` leía
    `_Mtx_internal_imp_t::_Thread_id` (STL de Microsoft) para el diagnóstico del candado global del 10/12. Ahora
    `Ac6DumpGlobalLockOwner` solo se compila con `_MSVC_STL_VERSION`; con llvm-mingw no registra la pila.
  - Comprobado: el archivo compila con llvm-mingw; `compilar.ps1` bien; `probar.ps1 -Mision 1 -HastaVuelo 120
    -Segundos 300` voló 125 s a 59,5 FPS sin cierres (9 tirones en vuelo, sin mirar). Ojo: sin `-Segundos` la
    prueba corta a los 60 s, antes del vuelo (~100 s): así salieron las 2 primeras «sin vuelo».
  - Instalado con el launcher nuevo (código corregido dentro). Compilación completa con el launcher
    (`AC6 Vulkan.exe --compilar` en `pruebas\compilar-launcher`, con `--fijar-iso` y enlace a las herramientas):
    código 0 en 1104 s (~18 min), Garuda.exe de 43 MB (no se arrancó). Setup y zip rehechos 12/12 03:07:
    `instaladores\Ace Combat 6 Port Setup.exe` (396 MB) y `Garuda01-20261212-portable-sin-datos.zip`.
- **Copia de vértices dinámicos en otro hilo (10/12, instalado `3821AADAB5D7`; setup y zip rehechos):**
  - `VertexCopier` (`ac6_vk_internal.h`): `RingVertices` con origen en la memoria del juego ya no copia; reserva
    el sitio en el anillo y encola la copia (por tandas de 512 KB). Un hilo las hace. Se espera a que estén todas
    (`copier.Wait()`) antes de enviar el cuadro (`EndFrame`), antes del envío de depuración, al cerrar, antes
    de estrechar los marcadores (escribe en la memoria del juego) y al final de cada lote de órdenes, antes de
    sumar `g_processed`: el procesador de órdenes no da nada por hecho (ni el juego reescribe sus vértices)
    con copias pendientes. Los vértices en línea (`inline_data`) se siguen copiando en el acto.
  - Medido en vuelo (2+2 pruebas, 12 informes): hilo de grabación 5,34 → 5,12 ms por cuadro; el paso de vértices
    1,60 → 0,88 ms (parte se va en esperar al final del lote). 60 FPS, 0 tirones en vuelo, imagen igual; menús
    igual. cvar `ac6_vk_async_vertices` (true) para apagarlo.
  - Descartado antes de hacerlo: copiar solo los trozos cambiados (cambia ~36 % del búfer de 5 MB por cuadro,
    pero detectarlo obliga a leerlo entero: ~0,15 ms como mucho) y que la GPU lea la memoria del juego
    directamente (la leería uno o dos cuadros tarde, con el juego ya reescribiéndola).
- **Vértices dinámicos en vuelo, medidos y descartados (10/12, sin cambios de código):** 1,5-1,8 ms por cuadro
  del hilo de grabación para ~11 MB por cuadro (un búfer de 5 MB una vez, otro de 3,6 MB en 230 draws, y otros más
  pequeños). Cronometrado por dentro: recorrer índices 0,03 ms, copiar al anillo 0,70-0,75 ms (~15 GB/s) y el resto,
  ~0,8 ms, es el trabajo de cada uno de los ~1100 draws. Probado y deshecho por no mejorar nada medible: copia con
  intercambio de bytes en AVX2 (pshufb de 32 bytes), recorrido de índices en AVX2, y la copia de los de ≥1 MB
  repartida entre núcleos (sigue en 0,70 ms: el límite es escribir en la memoria que lee la GPU, no la CPU). Con
  60 FPS fijos y el hilo a 5,5 ms de 16,7, no merece más.
- **Menús medidos (10/12, sin cambios de código):** título, menú principal, campaña, informe y hangar a 60 FPS (p99
  18,3 ms), proceso 0,2 núcleos, GPU 1,1 ms y grabación 0,3 ms por cuadro; 0 tirones al cambiar de pantalla. Abrir
  y recorrer el menú del port (BACK en el menú principal): peor cuadro 19 ms. Arranque (~670 ms antes del título,
  igual con y sin precarga del disco; los 1-2 s eran pruebas seguidas): CPU del juego, sobre todo su descompresor
  de PAC (`rex_sub_822CD758`, 315 ms; ver `ac6_pac_decoder_probe.h`) y un `memset` de 142 ms (primer uso de la
  memoria). Decidido: no se toca (cambiar el descompresor por uno nativo es grande y arriesgado para un tirón
  antes del título). En el título, un cuadro de ~60 ms: el juego pasa unos cuadros a 30 Hz.
- **CPU en reposo y disco en vuelo (10/12, instalado `081043009C39`; setup y zip rehechos):**
  - Vuelo medido (misión 1, 100 s): 60 FPS fijos, p99 18,4 ms, GPU 4,8 ms y grabación 5,5 ms por cuadro; el
    proceso usa ~1,5 núcleos.
  - Cola de temporizadores (`native/core/timer_queue.cpp`): esperaba con la espera giratoria de disruptorplus y,
    con el temporizador de 1 ms del reloj del kernel (`KeTimeStampBundle`), hacía yield en bucle: 0,071
    núcleos siempre, sin hacer nada. Ahora duerme con un temporizador de alta resolución hasta el próximo
    vencimiento (1 ms como mucho) y mira lo publicado sin esperar: 0,003 núcleos. FPS iguales.
  - Precarga del disco: en vuelo (pantalla de juego, `SetDiscPreloadPaused` desde `GameMenuTick`) se para. En
    el HDD seguía leyendo la ISO (7,8 GB) al empezar la misión y las lecturas del juego en vuelo llegaban a
    60-130 ms (tirones sueltos de 70-85 ms). Con la pausa, 0 tirones en vuelo en 2 pruebas.
  - Sin tocar: el arranque (700-1400 ms antes del título: CPU del juego cargando 70 MB) y un cuadro de ~60 ms
    en el título (el juego pasa unos cuadros a 30 Hz a propósito).
- **Tirón al empezar la misión, reducido (10/12, instalado `750D9971B078`; setup y zip rehechos):**
  - El lote que trae las ~150 texturas nuevas (~135 MB) tardaba ~200 ms en el hilo de grabación: huella 15,
    quitar el tiling 75 y crear imagen y vista 95 (casi todo en UNA imagen de 4096x4096: VMA pedía al driver un
    bloque nuevo de 256 MB, ~80 ms).
  - `PrefetchTextures` (ac6_vk_textures.cpp) prepara ahora enteras las texturas nuevas del lote: reserva su sitio
    en la subida, calcula la huella y quita el tiling en paralelo (las grandes primero) directamente en la subida,
    y crea imagen y vista en su hilo (en paralelo, VMA se atasca en su candado: 4,6 s sumados). `GetTexture` solo
    graba la copia (`PreHash` lleva la subida y la imagen; se descarta si no sirve). No se preparan las de
    profundidad ni las que pueden tocar la remasterización, un mod o el volcado. Cvar `ac6_vk_texture_prepare`.
  - `ac6_vk_texture_reserve_mb` (512 por defecto): pool de VMA con 2 bloques reservados en el arranque (2,7 ms)
    para las texturas del juego; crear las 150 imágenes cuesta 0,5 ms.
  - Resultado (misión 1, 3 pruebas): lote 203 -> 73-80 ms; el cuadro que esperaba la grabación, 260-460 -> 83
    ms. Queda el cuadro anterior (~110 ms), que es CPU del propio juego preparando la misión. Imagen en vuelo
    correcta (capturas internas a los 100-120 s).- **Tirones al cambiar de pantalla en los menús, resueltos (10/12, instalado `EAC3C5136A78`; setup y zip rehechos):**
  - Causa: al cerrar un archivo de partida (escritura atómica), `HostPathFile::Destroy` hace `Flush` al disco y
    renombra; eso tarda 30-300 ms en un HDD y ocurría dentro del candado global del kernel
    (`ObjectTable::RemoveHandle`). La interrupción de vblank del juego (`821E63F0`) toma ese mismo candado, así que
    todo el juego se paraba. El juego guarda en cada cambio de pantalla, por eso salían ahí (peor: 189 ms al
    entrar en el menú principal). No era la precarga del disco ni el registro.
  - Arreglo: `ObjectTable::RemoveHandle/ReleaseHandle` (`RemoveHandleLocked`) quitan la entrada con el candado y
    sueltan el objeto fuera de él. El hilo que guarda sigue esperando su disco, pero el resto ya no.
  - Resultado (ruta título → menú principal → campaña → informe → hangar → misión 1, 13-14 pantallas): 0
    tirones en los menús (antes 8-12 de 50-300 ms). Solo quedan el arranque (antes del título) y el inicio de
    la misión (100-460 ms: carga del juego y ráfaga de ~146 texturas / 133 MB; pendiente aparte).
  - Diagnóstico que se queda, apagado por defecto: `--ac6_wait_log_ms=N` registra esperas largas (kernel,
    archivos, spinlocks, `WAIT_REG_MEM`, vblank) y, si la interrupción espera el candado global más de 20 ms, la
    pila del hilo que lo tiene (resolver con llvm-symbolizer y el .pdb, base 0x140000000).- **Opciones del port en los menús del juego (10/12, instalado `DA52544D7FAE`; setup y zip rehechos):**
  - Menú principal: «BAZAR XBOX LIVE» pasa a ser «OPCIONES DEL PORT» (traducción `menus-001.json`, t00238 y
    t00244; en inglés sigue diciendo «XBOX LIVE MARKETPLACE»). El juego la apagaba con la condición 105 de sus
    guiones (sesión de Xbox LIVE, `rex_sub_821AE590`); en el menú principal (pantalla `82064E4C`) ahora vale 1. Al
    elegirla el juego abre su pantalla de descargas (`82064EFC`): ahí se abre el menú del port y, al cerrarlo, el
    port pulsa A para volver. Efecto secundario: «EN LÍNEA» también se puede elegir, pero el juego no hace nada.
    El botón X de esa pantalla (evento 141, la tienda; `rex_sub_821AF7C0`) también abre el menú.
  - Informe (`8206360C`), hangar (`8206341C`), campaña y demás menús: «BACK  Opciones del port» arriba a la
    derecha (abajo está la barra de botones del juego); una pulsación corta de BACK abre el menú y el juego no la
    ve. En misión (vuelo, cinemáticas del motor, pausa) no aparece. `ac6_menu_in_game=false` lo quita todo.
  - Respaldo antes de este cambio: etiqueta git `antes-menu-integrado` (Source) y
    `respaldos\juego-antes-menu-integrado-20261210` (Garuda.exe, launcher, configuración y traducción anteriores).
  - Probado oculto con capturas internas (`--ac6_vk_dump_seconds`): `registros/prueba-20261210-053101` (menú en
    español) y `prueba-20261210-053559` (misión 1: BACK en informe y hangar, nada en vuelo).
  - La precarga del disco ahora lee de a 1 MB y espera a que el juego lleve 150 ms sin leer (antes, 4 MB que
    retrasaban ~42 ms cada lectura del juego) y precarga también la carpeta de DLC: lecturas lentas de la ISO en
    la misión 1, de ~30 a 4.
  - `probar.ps1`: con guion no se llama a `OnPadPoll`; lo de los menús del juego va en `GameMenuTick`, que sí corre.
- **Cinemáticas, menús y disco (10/12, commit `72a2b2a9`, instalado `36F81E26C592`; setup y zip rehechos):**
  - Escena del motor de la misión 1 (partida nueva) a ~7x y subtítulos montados (misión 2): tras una carga de
    más de 2 s el atraso del reloj superaba 60 pasos y el límite de `ac6_cutscene.cpp` se reaplicaba cada cuadro
    después de contar lo emitido, así que nunca bajaba (216 cuadros/s de línea de tiempo). Ahora un cuadro de más
    de 0,25 s es pausa (como en la consola) y el atraso máximo es de 6 pasos. Medido: 30,00 cuadros/s a 60
    llamadas/s toda la escena (`registros/prueba-20261210-042226`).
  - Video del disco de la apertura: va a x1,000 de su cadencia (29,97) durante 80 s medidos; no estaba acelerado.
    El registro lo mide con `ac6_cutscene_log` («s de video en s reales»).
  - Menús y audio con el juego en disco mecánico (E: es un HDD): los tirones coincidían con el proceso sin CPU y
    lecturas de disco. Arreglos: el paquete de traducción (260 MB) se copia a memoria al arrancar (antes cada
    lectura iba al disco bajo un candado); las lecturas de la ISO se piden en bloque con 1 MB por delante (aviso
    «lectura lenta de la imagen» si pasan de 25 ms); y `disc_preload.cpp` precarga en segundo plano, con E/S de
    prioridad baja, traducción, caché de shaders (5.730 archivos), bloques de la ISO en el orden de partidas
    anteriores (`cache/precarga-disco.txt`; la primera vez `precarga-disco-inicial.txt`, que llevan el setup y el
    zip), texturas remasterizadas y el resto de la ISO (7,3 GB en ~78 s en el HDD). Se detiene si quedan menos de
    3 GB libres (`ac6_disc_preload_reserve_mb`); `ac6_disc_preload=false` la apaga.
  - Tirones de más de 50 ms en la partida nueva: de 69 (18,3 s) a 36 (5,3 s) solo con traducción en memoria;
    misión 1 con todo: vuelo estable sin cuadros de más de 25 ms (`registros/prueba-20261210-043535`).
  - Quedan draws o borrados sueltos de 80-270 ms en el hilo de grabación de Vulkan al entrar en pantallas nuevas
    (tipos 1 y 11 de «lote lento»): por investigar con `perfilar.ps1` en los menús.
  - Launcher: la imagen de carga se calculaba con el área de trabajo en píxeles escalados (125 %) y se pintaba en
    píxeles reales: salía pequeña y arriba a la izquierda. Ahora usa el área del monitor real, centrada, al 45 %.
- **Pendientes pedidos el 10/12:** (5) forzar 60 FPS en las transiciones que el juego pide a 30: necesita una
  prueba con imagen (`-FueraDePantalla`) que el usuario debe aprobar; (6) precargar las texturas de la misión en
  la pantalla de carga (la parte del disco ya la cubre la precarga; falta la subida a la GPU, ~32 ms).
- **Campo de visión ajustable (10/12, commit `2f64cabe`, instalado `60872379A6C5`):**
  - Cada cámara viva guarda su FOV vertical (rad) justo antes del aspecto; la proyección lo sigue (medido:
    0,6633 -> 0,9948 al multiplicarlo por 1,5) y el juego solo lo reescribe al cambiar de vista o zoom.
  - `ac6_fov_scale` (0,7-1,6): un hilo lo aplica cada 4 ms en misión y fuera de cinemáticas; lo que escriba el
    juego pasa a ser la base; al salir deja el original. Menú del juego (deslizador) y launcher (Original,
    +10 %...+50 %, -10 %). Prueba con 1,3: cámaras 0,6632 -> 0,8622; vuelo a 60 FPS.
  - `WidescreenInit` no se llamaba desde que se quitó D3D12: `ac6_widescreen` no hacía nada en Vulkan. Ahora lo
    arranca `ac6_vk::Initialize` (prueba con 2,37: parchea cámaras e interfaz; falta verlo en pantalla).
- **Color del HUD (pendiente):** las constantes del PS de los draws de la interfaz son todas 0; el verde viene
  del color de los vértices o de las texturas. Haría falta reescribir los vértices de esos draws (como
  `WidescreenShrinkMarkerQuads`) o un PS propio para ellos.
- **Licencias (10/12, commits `1987ccca` y `b1919154`):** todas junto al juego (`licencias\` y `terceros\`),
  créditos con la mención de NVIDIA DLSS en el launcher. Faltan (la licencia de DXC ya está desde el 12/12): logo de DLSS en el arranque, y que el paquete fuente no lleve cabeceras ni `nvsdk_ngx_d.lib`
  (bajarlas de NVIDIA al compilar).
- **Salida HDR10 (10/12, commit `3c331c46`, instalado `2B18DF9AA5C7`):**
  - `ac6_hdr` (reinicio): el swapchain pide A2B10G10R10 con ST.2084 (extensión `VK_EXT_swapchain_colorspace`); si
    no lo hay, SDR. La composición pinta en SDR como siempre y un pase final convierte a una imagen de 10 bits por
    búfer: gamma 2.2 -> lineal, luces por encima del 75 % expandidas hasta `ac6_hdr_peak`, BT.709 -> BT.2020, PQ.
    `ac6_hdr_paper_white` (200) y `ac6_hdr_peak` (1000) en el menú y el launcher.
  - Sin verificar en pantalla: oculto no se crea el swapchain. Hay que probarlo con el HDR de Windows activado.
- **Launcher en cada instalación (10/12):** instalar.ps1 solo copiaba el juego, y el launcher instalado
  (E:\AC6\Garuda-Vulkan\AC6 Vulkan.exe) era del 02/12, sin las opciones nuevas (el usuario no veía la de HDR).
  Ahora rehace también el launcher con `build-config.ps1 -Vulkan` en la carpeta de arriba de juego. La opción HDR
  está en el launcher (Pantalla > HDR) y en el menú F4 (Pantalla > HDR).
- **Limpieza (11/12):** limpiar.ps1 -Borrar (la acordada el 03/12): 1,6 GB (16 versiones viejas de
  `respaldos`, 80 registros de antes del 10/12, pruebas\bin, pruebas y notas sueltas, juego\ vacía y
  __pycache__). Quedan, sin tocar por no ser basura: pruebas\cache-respaldo-2330 (887 MB), pruebas\capturas
  (541 MB), pruebas\config-vk (286 MB), pruebas\videos (282 MB) y
  `respaldos\juego-antes-menu-integrado-20261210` (531 MB); se borran si el usuario lo pide.
- **HUD aparte en el fundido al empezar la misión (10/12, commit `04d81bfa`, instalado `23C2A4C51FF0`):**
  - Con FSR 3/DLSS/XeSS, en el fundido de entrada a la misión (~0,7 s) el juego hace el resolve de la
    interfaz, dibuja encima un rectángulo a pantalla completa con mezcla alfa (ps `BE7BFE40`, textura
    `18B11000`) y vuelve a hacer el resolve. Antes ese cuadro se descartaba y el HUD se reescalaba con la escena.
  - Ahora, si un draw posterior al resolve no lee ese resolve y la superficie no se borró (`hud.cleared`, lo
    marca `ClearImage`), la capa se reabre (`hud.reopened`). El resolve siguiente pasa a ser el final; si no
    llega, `PrepareFsr` presenta el anterior sin esos draws.
  - Prueba con DLSS: 0 descartes (antes 8 en cada prueba); se ve «con otro resolve». Registros
    `registros/prueba-20261210-003454` y `registros/prueba-20261210-004220` (estándar, 2 min de vuelo, sin
    regresión: 1 % más lento 18,2 ms en vuelo estable; los únicos tirones, en el primer segundo de vuelo). La
    `-003811` salió con tirones también en menús por carga externa del PC.
- **Bajadas a ~58,5 FPS al entrar y salir de cinemáticas y menús (10/12, diagnosticado, sin cambiar):** es el
  propio juego, que pide intervalo de presentación 2 (30 FPS) durante las transiciones de carga (p. ej. 29,1-30,8 s
  y 99,6 s en la misión 1). Fuera del vuelo el desbloqueo está apagado a propósito (`AreTimingHooksActive` en
  `render_hooks.cpp`), así que se respeta, igual que en la Xbox. Ahora hay un registro informativo
  («intervalo de presentación del juego») al cambiar. Forzar el intervalo 1 ahí podría acelerar animaciones de
  los fundidos: pide comprobarlo con imagen (`-FueraDePantalla`, solo si el usuario lo aprueba).
- **Arranque y entrada a la misión (10/12, commit `921a40c6`, instalado `993CADDAE834`):**
  - Arranque: el cuadro de ~0,7-0,8 s es del propio juego (su hilo de render gasta ~780 ms de CPU leyendo ~5.500
    bloques del disco con la pantalla en negro) y lo tapa la imagen de carga de 3 s del launcher. No se toca.
  - Entrada a la misión 1: tres cuadros lentos. 107 ms del propio juego (primer cuadro de la misión, su CPU), ~58 ms
    del lote de 149 texturas nuevas (138 MB) y ~32 ms de GPU subiéndolas.
  - `PrefetchTextures` (`ac6_vk_textures.cpp`), antes de grabar cada lote: junta las texturas que aún no existen
    (shaders de `shader_cache` o `shaders::FindObject(obj, 0)`, sin esperar) y calcula sus huellas en paralelo
    (las de la remasterización: no se pueden trocear); `GetTexture` las reutiliza. 188 adelantadas; huella de
    16,6 a 10,6 ms. El aviso de lote lento lo dice («huellas adelantadas N en X ms»).
  - Lo que queda del lote: destilado ~20 ms (ya en paralelo por filas y limitado por la memoria), creación
    ~12-14 ms y subida a la GPU ~32 ms. Precargar en la pantalla de carga pide saber qué texturas usará la misión
    antes del primer draw (p. ej. una lista guardada por misión de la partida anterior): no hecho.
  - Registro `registros/prueba-20261210-010234` (vuelo estable a 60 FPS, sin avisos nuevos).

- **Mejoras rápidas (10/12, commit `8b78ff83`, instalado `19618D515F30`):**
  - El registro de problemas ignora las estadísticas por cuadro y los mensajes de estado: «pase preparado»,
    «presentador Vulkan», «Cinemática …», el plan de la generación de cuadros, etc. (`Ignored()` en
    `ac6_issue_log.cpp`, con los textos exactos para no tapar errores con el mismo prefijo). Siguen como aviso o
    error en `ac6recomp.log` porque las pruebas usan `log_level=warn` y los scripts los leen de ahí.
  - Misión 1: de ~40 mensajes distintos a 6, todos reales. Vuelo a 60 FPS sin tirones. Registro:
    `registros/prueba-20261210-001626`.
  - SDL busca `gamecontrollerdb.txt` junto al exe (antes, en el directorio de trabajo). Si falta, deja un mensaje de
    información: SDL usa su base interna.
  - El archivo va incluido desde el 10/12. Se bajó de `mdqinc/SDL_GameControllerDB` (rama master, 616.963 bytes,
    licencia zlib) con permiso del usuario. Está en `Source/packaging/ac6/sdl/`, junto a su licencia.
  - Lo copian junto al exe `instalar.ps1`, `probar.ps1` y el launcher (`InstallVulkan` en `Builder.cs`, que también
    lleva la licencia a `licencias\`). El launcher compila con csc, pero el setup no se ha rehecho. Al arrancar se
    cargan 583 asignaciones (`registros/prueba-20261210-0021*`, con `--log_level=info`).
  - Para actualizarlo, bajar de nuevo los dos archivos.
  - Revisados los dos avisos repetidos, ninguno es un fallo:
    - «interfaz aparte: cuadro descartado (draw tras el resolve)»: resuelto el 10/12 (ver arriba).
    - «generación de cuadros: sin profundidad de la escena»: es el estado en los menús (no hay escena 3D) y pasa a
      «se genera» al entrar en una. Ahora se ignora.

- **Cinemáticas sin tirones de 5 s (04/12):** las escrituras del registro de problemas y de rendimiento
  (`ac6_issue_log.cpp`) pasan a un hilo escritor con cola. Antes se hacían en el hilo del juego cada 5 s y producían
  un cuadro de 30-50 ms. Prueba con presentación real, `-FueraDePantalla` y salida 2560×1440 DLSS sobre 5 escenas
  de la galería: 60,0 llamadas/s y 30,00 cuadros/s de línea de tiempo en las 85 muestras. Atraso entre −0,01 y
  +0,01 pasos, sin pasos extra y sin ajustes de subtítulo de más de 75 ms. El peor cuadro dentro de las escenas fue
  de 17-21 ms, con un caso de 29 ms. Las bajadas a ~58,5 FPS (unos 8 presentes de ~34 ms) solo aparecen al cargar
  la escena desde el menú y al salir de ella: es el juego, que pide 30 FPS en esas transiciones (ver arriba, 10/12). Compilación `A4FD858472BB`
  instalada. Registro: `registros/prueba-20261204-101236`.
- **Git (10/12):** `vulkan-propio` (`921a40c6`) y `proyecto` subidas a `marcoscd2203/Garuda01`. El repo del
  proyecto da «dubious ownership»: usar `git -c safe.directory=E:/AC6/AC6Recomp-vulkan`; no hay identidad de git
  configurada (se usa la del último commit, `AC6 <ac6@local>`).
- **Instaladores (10/12, decisión del usuario del 09/12: un solo setup, «Ace Combat 6 Port Setup»):** rehechos con
  `crear-setup.ps1 -Nombre 'Ace Combat 6 Port Setup' -Zip` desde `921a40c6`: `E:\AC6\instaladores\Ace Combat 6
  Port Setup.exe` (395 MB) y `Garuda01-20261210-portable-sin-datos.zip` (391 MB); borrado el zip del 09/12. El
  código dentro del launcher (recurso `AC6.Fuente`) lleva `gamecontrollerdb.txt` y el arreglo del HUD. Probado con
  `--prueba` en `E:\T\sp` (código 0, 79 s; carpeta borrada). Falta crear la release en GitHub.
- **Instalado (10/12):** `Garuda-Vulkan\juego` Garuda.exe `993CADDAE834`. En `juego\`, `herramientas-compilador` es
  un enlace (junction) a las del proyecto, que crea `instalar.ps1`.
- **Imagen borrosa del usuario (recomendación, no es trabajo):** usa `present_effect = fsr3` con
  `ac6_upscale_quality = native` (FSR como AA temporal a 1080p, suaviza). Mejor DLSS con escala manual x2
  (supermuestreo 1440p -> 1080p) o subir la nitidez.

- **Videos del disco a 60 FPS (03/12):** `ac6_movies_60` genera un cuadro intermedio entre cada par de imágenes
  consecutivas cuando el reproductor va a ~30 FPS. Dos pases Vulkan estiman movimiento por bloques y reconstruyen
  la imagen a medio camino. En cortes y zonas sin una correspondencia fiable se conserva el cuadro anterior.
  Las letras de los subtítulos conservan el cuadro anterior en el intermedio y pasan al siguiente en el cuadro real.
  La cadencia de decodificación y el reloj de subtítulos conservan los tiempos originales.
  En la apertura se capturaron 1017 cuadros en 17 s (60,0 FPS), sin descartes en la captura, por encima de los
  30 cuadros/s del decodificador. La prueba midió cambios de luminancia en 731 de 1016 transiciones en el centro
  de la imagen. «Toma de conciencia» entregó 1064 cuadros (59,3 FPS) en el tramo medido, con subtítulos en
  español neutro y avances del reloj de 33 ms en los puntos registrados. Se verificaron los shaders con DXC y
  spirv-val. La compilación final `4DD19DA0ACB3`, instalada el 04/12, mantiene separado el ajuste de cadencia
  para video y para el generador de cuadros de vuelo. La prueba final con los ajustes nativos del usuario capturó
  897 cuadros a 60,0 FPS, sin descartes. Registros `registros/prueba-20261203-160514`,
  `registros/prueba-20261203-160639` y `registros/prueba-20261204-000453`.

- **Cinemáticas de la historia (03/12):** los gestores DD y EM comparten un reloj de 30 Hz que interpola a la
  cadencia de presentación y corrige la deriva con las muestras consumidas de audio. La recuperación tras un tirón
  ejecuta pasos adicionales acotados para mantener los eventos del secuenciador y los subtítulos. En los videos
  del disco, el reloj de subtítulos toma el último cuadro del decodificador y conserva el desplazamiento del juego.
  Vulkan omite el reescalado temporal de las escenas 3D para estos videos. Aplica la gamma original y usa
  NIS con nitidez moderada si hay que ampliar. Se corrigió la lectura FP16 en capturas para inspeccionar esa salida.
  La primera escena de la campaña, en Gracemeria, promedió 59,6 FPS en el tramo medido con los ajustes del usuario
  y subtítulos visibles. Tras una pausa de 110 ms, quedó un atraso de 0,29 pasos de 30 Hz y se redujo a 0,01 en el
  siguiente intervalo. En el visor se comprobó el salto a «Toma de conciencia», con reinicio del reloj y subtítulos
  en español neutro. Su transición al video del disco sostuvo 30 FPS, con avances del reloj de subtítulos de 33 ms
  en los puntos registrados a 5 y 10 s del video. La apertura del disco se probó también con salida 1920×1080 y NIS
  desde 1280×720.
  Compilación `924222AB25F3` instalada en `E:/AC6/Garuda-Vulkan/juego`. Registro de campaña
  `registros/prueba-20261203-154418`. Registro del visor `registros/prueba-20261203-154745`.

- **Limpieza y mapa de carpetas (03/12):** `herramientas/limpiar.ps1` (sin parámetros solo muestra; `-Borrar` borra)
  quitó 9,1 GB: instalación de prueba `E:\T\sp`, 25 respaldos `version-*` (quedan los 2 últimos) y
  `AC6 Vulkan.anterior.exe`, 541 registros anteriores al 02/12, capturas `.ac6vk` y `rep-*/bis-*/vol-*` (queda
  `franja2.ac6vk`), copias del juego `pruebas\medir|precarga|bin|disco-limpio`, pruebas antiguas y notas sueltas,
  `d3d12-separado`, `juego\` y `__pycache__`. Conserva lo citado en los PENDIENTES. `pruebas\` solo tiene carpetas
  (notas en `pruebas\notas`). Mapa de todo en `E:\AC6\LEEME.md`. No se movieron carpetas: más de 30 scripts usan
  sus rutas fijas.
- **ISO en el asistente del setup (02/12):** el cuadro de la ISO empieza vacío (ya no se busca sola al abrir). Botón
  «Buscar en la PC» (`Iso.SearchAll`): todos los discos internos y USB por niveles a la vez (antes las carpetas del
  usuario), en segundo plano con la carpeta en curso, «Detener» para parar; solo abre los .iso de más de 1 GB.
  Probado: encuentra la ISO de `E:\AC6` en 0,0 s (50 carpetas; disco por disco tardaba 19 s), se detiene al
  instante, rellena el cuadro y habilita «Siguiente». Cambiar de página durante la búsqueda la detiene y ya no pisa
  el estado de la otra página (probado por reflexión).
- **Steam (02/12):** el juego se añade a la biblioteca de Steam como juego que no es de Steam, con su página:
  portada 600x900, cápsula 920x430, cabecera 3840x1240, logo y icono hechos con el arte del launcher
  (`herramientas/arte-steam.py` -> `Source/packaging/ac6/steam`, van dentro del launcher). `Steam.cs`: lee y escribe
  `userdata/<cuenta>/config/shortcuts.vdf` (VDF binario; conserva lo que no entiende), appid como Steam (CRC32 de exe
  + nombre), imágenes en `grid/` con la posición del logo, lanza el launcher con `--jugar`; si ya existe, se
  actualiza. Steam reescribe el archivo al cerrarse: si está abierto, pide cerrarlo (`steam.exe -shutdown`) y lo
  vuelve a abrir. Desde el setup (casilla, solo si Steam está instalado; corre `--steam` antes de `--primera-vez`) y
  desde el launcher (Juego > Accesos directos > Steam). Probado con un Steam falso (`--steam-prueba <carpeta>`): crea,
  no duplica y conserva otro acceso con etiquetas y valores de 64 bits. Sin probar en el Steam real del usuario.
- **Primer arranque, imagen de inicio y dependencias (02/12):**
  - El setup abre el launcher con `--primera-vez`: solo la ventana de compilación (sin el launcher detrás) y, al
    terminar bien, «¿Iniciar juego ahora?»; con Sí abre el juego y con No se cierra (los dos cierran el compilador).
    Si falla o se cancela, la ventana queda para leer el error y luego se abre el launcher. `--jugar` sin el juego
    preparado usa el mismo camino. Probado: solo la ventana de compilación, pregunta tras 12 min, No cierra todo.
  - Imagen de inicio: ventana sin bordes del 40 % del ancho de la pantalla, centrada, con sombra y en píxeles reales
    (antes a pantalla completa y, sin DPI declarado, estirada y borrosa con el escalado al 125 %). `--probar-carga`
    la muestra sola (pruebas). Probada: 768x432 centrada en 1920x1080.
  - Dependencias en una PC nueva: el `Garuda.exe` de llvm-mingw solo usa DLL de Windows, pero `dxcompiler.dll`,
    FidelityFX y XeSS piden el runtime de Visual C++ 2015-2022, que Windows no trae y el setup no llevaba. Ahora va
    junto al juego (`paquete/sdk/VCRuntime`, 6 DLL de Microsoft.VC143.CRT 14.44.35112, despliegue local sin
    administrador; `InstallVulkan` las copia). Sin `vulkan-1.dll` (controlador de la tarjeta) el primer arranque avisa
    de instalar el controlador. Python, numpy/PIL/xxhash, CMake, ninja, clang y Real-ESRGAN van en el kit; .NET 4 y el
    CRT universal vienen con Windows 10/11.
- **Compilador del launcher más rápido (02/12):** compilación completa desde cero con el launcher
  (`--compilar`, carpeta nueva): **18 min -> 10,5 min**. Medido por partes (`herramientas/perfil-compilador.ps1`):
  - Procesos a la vez: con llvm-mingw (sin LTO) el archivo más pesado pide ~400 MB; `Builder.Jobs` reserva 640 MB
    por proceso (antes 1,5 GB: con 3 GB libres compilaba con 2 procesos). Con MSVC/LTO sigue en 1,5 GB.
  - `cmake --build --target ac6recomp`: sin `rexglue.exe` ni las pruebas de SDL3 (58 pasos, ~180 s de CPU).
  - Semilla de CMake `Source/cmake/ac6-semilla-llvm-mingw.cmake` (189 comprobaciones, sobre todo de SDL3; sin las
    del procesador): configurar baja de 71-103 s a 9-12 s. El launcher la pasa con `-C` solo si su primera línea
    coincide con `clang --version`. Si cambia el llvm-mingw: `perfil-compilador.ps1` y `semilla-cmake.py`.
  - Contenido a la vez que la compilación: primero solo el `default.xex` (`generar.py --solo disco --sin-datos`) y el
    resto (texturas, remasterización en la GPU, shaders) en paralelo; se espera antes de instalar.
  - Texturas, pack y shaders leen DATA00/01.PAC directamente de la ISO (`xiso.Region`, `Disco(..., iso)`): ya no se
    copian 2,8 GB (110 s en el disco duro); solo se copian para la traducción. El xex se saca el primero.
  - Remasterización 486 s -> 321 s, misma salida byte a byte: la GPU amplía un lote mientras otros procesos reducen,
    codifican y escriben el anterior (lotes de 64, PNG temporales sin apenas compresión, `-j` de Real-ESRGAN);
    procesos según la RAM libre (con 8 dio MemoryError).
  - Lo que queda: traducir los 2803 shaders (~120 s) y compilar el código.
- **Ajustes automáticos para la PC, sin abrir el juego (02/12, decisión del usuario):** al compilar
  (`BuildJob.MeasurePc`), en la primera vez (`Display.FirstRun`) y con «Valores recomendados», `PcEstimate`
  (`Builder.cs`) lee GPU y VRAM (registro), CPU e hilos, RAM y resolución/Hz del monitor y elige perfil y FPS
  objetivo (120/90/75/60 hasta los Hz de Windows; 30 si ni Consola llega a 60). Modelo: tabla de rendimiento de GPU
  (GTX 1060 = 100) y de CPU por núcleo (5600X = 100), coste de GPU = píxeles x detalle / rendimiento, calibrado con
  la medición real (3070 Ti, Calidad 1080p = 5,0 ms; 5600X a 119,9 FPS), presupuesto 80 % del cuadro, memoria
  (Ultra >= 6 GB de VRAM, texturas remaster >= 4 GB y 12 GB de RAM); prefiere más FPS mientras el perfil sea
  Equilibrado o mejor. En RTX pone DLSS (DLSS/XeSS cuentan como el FSR 3 de los perfiles en launcher y F4). Avisa si
  el monitor admite más Hz que los de Windows (`Display.MaxHz`). Requisitos mínimos/recomendados/alta tasa en el
  README. `--medir [juego] [informe]` aplica, `--estimar "GPU|VRAM|CPU|hilos|RAM|WxH|Hz"` simula: 17 equipos
  probados (UHD 620 -> Consola a 30; GTX 1060 + 3600 -> Equilibrado a 60; RTX 3060 a 144 Hz -> Equilibrado a 120;
  3070 Ti -> Calidad a 60/75/120 según Hz; 4090 -> Calidad a 120). Esta PC: monitor a 60 Hz en 1080p (75 Hz solo
  hasta 1280x1024): Calidad + DLSS a 60 FPS; toml anterior en `respaldos\ac6recomp-antes-de-ajustes-auto-20261202.toml`.
  La medición en vuelo (`ac6_benchmark_out`, `--medir-en-juego`) queda solo para recalibrar el modelo. La precarga
  de pipelines del compilador (`--ac6_vk_pipelines_only`) sigue arrancando Garuda.exe oculto unos segundos (no es
  el juego, solo crea pipelines).
- **Precarga de pipelines del compilador optimizada (02/12):** el pack `pack-vulkan` era del traductor v14 (25/11) y
  el juego está en v23: lo descartaba y la precarga creaba 0 pipelines (cada instalación traducía ~2800 shaders
  jugando). Rehecho con las cachés locales (2788 shaders v23, 1269 pipelines, todos con shader) y `compilar.ps1`
  lo rehace solo si la versión del pack no es la de `kTranslatorVersion` (y no copia uno viejo). Código: sin
  DXC ni hilos de traducción en `--ac6_vk_pipelines_only`; módulos de shader creados fuera del cerrojo global; el
  pack se descomprime fuera de su cerrojo con un descompresor por hilo; los hilos de pipelines no duermen 2 s ni
  re-recorren claves sin shader (se descartan al acabar de leer el pack) y van a prioridad normal; el cierre espera
  a que terminen en vez de 3 s sin pipelines nuevos. Medido (`pruebas\precarga`, misma caché del controlador de
  14.749 KB): antes 6,0-8,7 s, ahora 0,6-1,2 s (1269 pipelines en 0,1-0,7 s en vez de 5,5-6,0 s). «Frío» es sin
  caché propia; la del controlador de NVIDIA no se borra.
- **Shaders desde la ISO en el compilador (02/12, hecho):** los contenedores de shader están tal cual en DATA00/01.PAC
  (cabecera 0x102A110x, parte virtual y detrás el microcódigo) y su XXH3 es el mismo que calcula el juego al crear
  el shader (`Submit`): 2778 de los 2787 vistos jugando (píxel y vértice). Paso nuevo `shaders` de `generar.py`:
  saca los 2803 shaders distintos del disco (3 MB) a `extraido/vk-shaders.blobs`; la receta
  `herramientas/contenido/receta-shaders-vk.json` solo dice qué entradas los llevan (2), así tarda 3 s (sin receta,
  ~3 min). La precarga del compilador (`--ac6_vk_pipelines_only --ac6_vk_shader_blobs=… --ac6_vk_shader_threads=N`)
  comprueba cada hash, los traduce a `cache/vk-shaders` (`shaders::TranslateBlobs`, sin arrancar el juego) y crea
  los pipelines; deja `desde-disco-v<N>.txt` y en la siguiente compilación con la misma versión del traductor el
  paso se salta. Instalación limpia sin pack: 2803 de 2803 traducidos en 117 s (12 hilos) y 1269 pipelines en
  0,7 s; segunda vez 0,7 s en total. El archivo de shaders va en la carpeta de compilación y se borra con ella;
  el setup no lleva nada del juego (la receta son números de entrada). `Builder.Precache` ya no lleva el juego
  hasta el título cuando hay shaders del disco o ya traducidos.
  Prueba completa con el launcher (`AC6 Vulkan.exe --compilar` en `pruebas/compilar-launcher`, carpeta nueva): 2803
  de 2803 traducidos en 113 s, 1004 pipelines en 0,6 s (los del `vk-pipelines.bin` del setup), ajustes «calidad» a
  60 FPS escritos, carpeta de compilación borrada. Corregido: `TidyPayload` borraba `extraido` antes de `Precache`
  (la precarga caía al modo viejo hasta el título); ahora va después, y la ruta de solo contenido también precarga.
- **Launcher y F4 sincronizados (02/12, nuevo):** `rex::cvar::SaveConfig` ya no reescribe el archivo entero: combina
  (cambia o añade las cvars del usuario, quita las que volvieron al valor por defecto y conserva comentarios, claves
  desconocidas y secciones) y lo reemplaza de golpe (.tmp + rename). `rex::cvar::ReloadConfig` aplica solo lo que
  cambió por fuera. El F4 vigila `ac6recomp.toml` cada 0,5 s y recarga (registro «AC6 ajustes: … aplicados»). El
  launcher guarda con combinación a tres bandas (gana lo cambiado en la ventana; lo demás queda como lo dejó el
  juego o la medición), se recarga solo si el archivo cambia y no hay nada sin guardar (FileSystemWatcher) y el
  guardado de la ISO antes de compilar ya no pisa el resto. Probado: cambio externo aplicado en caliente (solo
  `ac6_exposure_speed`) y guardado del F4 (`ac6_cvar_script` con `@guardar=1`) conservando comentario y clave del
  launcher. Valores por defecto launcher/cvars comparados: coinciden.
- **Menú F4 (02/12):** página Rendimiento nueva (`src/ac6_sysmon.cpp`, solo mide con esa página abierta): cuadros
  (FPS, 1 % más lento, peor, GPU por cuadro, gráfica con líneas de 60/30 FPS); GPU (carga total y del juego,
  temperatura, reloj y máximo, memoria de vídeo total/juego, consumo % del máximo, ventilador, reloj de memoria) con
  los contadores de Windows y D3DKMT (como el Administrador de tareas); CPU (carga total/juego, núcleo más cargado,
  frecuencia real, temperatura de la zona térmica ACPI, oculta si marca menos de 25 °C, como los 16,9 °C de esta placa con el Ryzen 5600X: Windows no da la del encapsulado sin controlador); RAM del
  sistema y del juego; historial de 60 s de cargas y temperaturas. Botones «Cerrar menú» y «Salir del juego» (con
  confirmación) en el pie y «Volver al juego / Reiniciar / Salir» en Sistema; textos más grandes y con más
  contraste, ventana mayor. `ac6_menu_test_page` abre una página en las pruebas. Comprobado con capturas
  (RTX 3070 Ti: 57 °C, 1950 MHz, 6,7/8 GB).
- **`present_sync` por defecto «mailbox»** (antes «inmediato», con tearing) en el juego y en el launcher.
- **Cámara exacta para DLSS/FSR 3/XeSS (02/12, hecho):** el volcado de constantes (`ac6_vk_dump_vs_constants`) dio
  `ACE_mWorldViewProj` = c218-c221 y `ACE_mWorld` = c168-c170 (3 registros, columnas). En los draws que traen las dos,
  `VP = World⁻¹ · WVP` (`RecordFsrDraw`, `ac6_vk_draw.cpp`); solo cuentan los que van a la vista de la cámara (misma
  regla que el jitter) y antes de la interfaz (`r.hud.valid`: la escalera de cabeceo 3D tiene su cámara fija). Hay
  además 24 draws con matrices sueltas que giran de 20 en 20° (vuelo y hangar), por eso `PickCamera`
  (`ac6_upscale_plan.cpp`) agrupa las candidatas y valida cada grupo con todos los draws del cuadro: con la VP buena,
  `WVP · VP⁻¹` es afín (última columna 0,0,0,1); gana el grupo que explica más (≥ 4 y ≥ 1/4). Con ella
  `R = VP_actual⁻¹ · VP_anterior` (sin estimar), fov de la VP, y cortes de plano por posición/giro de la cámara
  (`ac6_fsr_cut_distance` 400, `ac6_fsr_cut_angle` 40). Si falta, la estimación de antes con los draws lejanos.
  `ac6_fsr_exact_camera` (sí). Medido (ruta `hangar`, DLSS y FSR 3): vuelo con cámara exacta en el 100 % de los
  cuadros, 60,0 FPS (mín. 59,7); hangar 301 de 301 cuadros sin reinicios (antes 1 reinicio por cuadro = sin
  historial); 67 reinicios en ~6000 cuadros con cámara (al empezar el vuelo). Los «objetos con movimiento propio»
  bajan de ~100 a 0-17: con la cámara estimada, su error marcaba el decorado como móvil. Registro con
  `ac6_fsr3_log`: «cámara exacta N de M cuadros», posición, cuánto se movió y giró, y cada 10 s los grupos.
- **XeSS (02/12):** x3 ya no da tirones (60,0 FPS, peor 43 ms). Con generación de cuadros no generaba nada: cada cuadro
  volvía a preguntar `xessGetPipelineBuildStatus` antes de ver que ya estaba listo y la composición se quedaba en
  «pendiente» (y paradas de 1-2,6 s). Ahora primero mira si está listo (`ac6_vk_dlss_xess.cpp`): generación activa,
  59,8 FPS (mín. 58,4), peor 144 ms. FSR 3 + generación: 600 intermedios en 10 s, 59,8 FPS. Avisos nuevos: por qué no
  se genera (plan y composición) y la carga de FidelityFX en segundo plano.
- **Formato 23 (k_24_8_FLOAT):** ya no sale en Vulkan (0 texturas sin soportar en las pruebas del 02/12).
- **CPU/GPU (02/12):** con los ajustes del usuario (DLSS) en vuelo: GPU 1,5-1,7 ms por cuadro, hilo del renderer
  ~3,8 ms (vértices 1,1-1,5, grabación 1,1-1,3, resto 0,7-1,0: ~85 resolves y 23 copias por cuadro). Probado el cambio
  de orden de bytes de los vértices con AVX2: sin mejora medible (el compilador ya lo vectorizaba), deshecho.
  Lo siguiente con margen: los resolves/copias por cuadro y el recorrido de índices de los búferes dinámicos (9 MB).

## Estado anterior (02/12/2026, 00:05)

- **Motor:** solo el renderer Vulkan propio sobre plume. **El motor D3D12 está quitado del todo (29/11):** borrados
  el backend D3D12 del SDK (`graphics/d3d12`, `native/ui/d3d12`, `rex/ui/d3d12`), el traductor DXBC y sus shaders
  compilados, `ac6_fsr.cpp`, `thirdparty/dxbc`, `plume_d3d12` y la opción `REXGLUE_USE_D3D12` (y `REX_HAS_D3D12`);
  el presentador, el swapchain, la composición y `present` ya no tienen la interoperación con D3D12 (texturas y
  barreras compartidas) y plume no pide las extensiones `external_*_win32`. Piezas Vulkan movidas fuera de las
  carpetas `d3d12`: `graphics/ac6_vk_graphics.cpp`, `graphics/ac6_upscale_plan.cpp` (+ `rex/graphics/ac6_upscale.h`,
  antes `ac6_fsr.h`), `native/ui/ac6_vk_presenter.cpp`, `ac6_vk_swapchain.cpp`, `ac6_dual_immediate_drawer.cpp`,
  `ac6_frame_tap_cpu.cpp`. El cargador de DDS usa su propio `DdsDimension`. El launcher ya no tiene la edición D3D12
  (`#if AC6_VULKAN` resueltos) ni el selector de motor, y escribe `ac6_graphics_backend = vulkan` (el juego acepta
  `d3d12`/`auto` de configuraciones viejas y los ignora). Se conservan los nombres `d3d12_allow_variable_refresh_rate_
  and_tearing` y `d3d12_max_frame_latency` (son opciones de la presentación Vulkan y están en las configuraciones).
  Sin Vulkan 1.2 el juego avisa (español e inglés) y sale. Garuda.exe 34,2 -> 31,8 MB; sin `amd_fidelityfx*_dx12.dll`
  (61 MB). Composición final, FSR 3.1.6, generación de cuadros, DLSS, XeSS y NIS en Vulkan.
- **Tirones de 200-350 ms en las misiones 11 y 12: ya no salen (01/12):** con DLSS x1,5 a 1080p, misión 11 a
  60,0 FPS en 120 s de vuelo (0 de 24 ventanas estables con cuadros > 25 ms; el peor, 76 ms, al salir de la
  cinemática), misión 12 a 59,9 (el avión cayó a los 38 s) y misión 11 con la caché de shaders vacía (`-CacheFria`)
  a 59,9, 0 de 23. Se dan por resueltos con la cola de órdenes y la caché de shaders.
- **`DeliverAPCs: normal_routine FEFEFEFE not found` (01/12, quitado):** al cargar la partida el juego completa una
  XOVERLAPPED sin rellenar el evento, la rutina ni el contexto (relleno 0xFE: `00000000 00000031 F8000020 FEFEFEFE
  FEFEFEFE FEFEFEFE 00000000`). `CompleteOverlappedEx` (`kernel_state.cpp`) ya no encola un APC cuya rutina no es
  una función del juego (antes se encolaba y al entregarlo no hacía nada) y el evento FEFEFEFE va a depuración. El
  error de `DeliverAPCs` lleva ahora hilo, contexto y argumentos por si sale otro.
- **El «parón» de los 35 s en la misión 1 era un derribo (01/12):** el avión baja en picado desde el despegue,
  salta PULL UP y se estrella en la ciudad a los 135 s (MISSION FAILED y repetición). LB+RB, mantenido o a golpes,
  no hace nada con el mando de la prueba: sin tocar nada se estrella en el mismo segundo. `probar.ps1` tiene ahora
  `-Autopiloto` y por defecto da un tirón del stick (`!0s-3600s/12s:LY=-40*1s`; -20 cae en la zona muerta y
  -40 cada 5 s sube sin parar): vuela de 100 a 266 s y cae por los misiles enemigos (62 % de daño), que ya es el
  juego. Las capturas solo salen con `-FueraDePantalla` (con `--hidden` no hay imagen que capturar). Por qué
  LB+RB no actúa: sin mirar (¿no es el autopiloto en AC6, o hace falta algo más?).
- **Cierre 2 s más rápido (01/12):** al cerrar, el «Audio Worker» se quedaba dentro de la función de audio del
  juego esperando a un hilo ya terminado y el runtime esperaba siempre los 2 s enteros (29 de 29 cierres).
  `AudioRuntime` marca cuándo está dentro de esa función (`in_guest_callback_`) y, si a los 100 ms sigue ahí, lo
  termina ya. 0 avisos en las 5 pruebas siguientes.
- **Cuelgue intermitente en los menús (01/12, arreglado):** interbloqueo del juego, no del renderer. `rex_sub_82345CE0`
  es una variable de condición (mutante +0, evento de reinicio automático +4, valor u64 +16) que esperan dos hilos
  con valores distintos (principal: 8233A610 pone 1, 8233A620 espera 0; trabajador 8233A890 espera 1, trabaja,
  pone 0). En la consola NtSignalAndWaitForSingleObjectEx es atómico; el SignalObjectAndWait de Windows no
  (documentado): el principal podía llevarse su propio SetEvent y los dos esperaban para siempre. Arreglo:
  `src/ac6_backend_fixes/ac6_signal_wait_fix.cpp` sustituye la función por la misma lógica con esperas de 4 ms
  (al vencer vuelve a mirar el valor). Reproducido antes con `--vsync=false` (1 de 5, pilas en
  `registros/prueba-20261201-214711`: principal y `XThread2118` en 82345CE0, render y GPU en reposo); con el
  arreglo 0 de 12 arranques al título y misión 1 a 59,8 FPS. El vigilante (`--ac6_hang_dump_seconds=8`) y la tanda
  de 75 s con `-Guion '?6s-36s/2s:START; ?10s-60s/1.5s:A'` sirven para repetirlo.
- **Guion de pruebas (01/12, arreglado):** paso nuevo `^` en `ac6_pad_script` (`ac6_autotest.cpp`): solo fuera del
  vuelo y hasta llevar 3 s seguidos en vuelo; luego no se aplica nunca más (registro «3 s seguidos en vuelo»).
  `probar.ps1 -Mision` (y `giro.ps1`) usan `^` para todos los pasos de menú: antes los A/START de `?` seguían cada
  1,2/4 s cuando la misión detiene el vuelo (~35 s después de despegar) y abrían la pausa. Al acabar la carga hay un
  falso vuelo de ~0,5 s (98,3-98,8 s) y aún falta pulsar A para despegar: por eso no basta con «el primer vuelo»
  (con esa regla el juego se quedó 124 s parado). Comprobado (`registros/prueba-20261201-211403`): vuelo a 99,9 s,
  59,8 FPS, tras el parón de 135 s no se pulsa nada. Los guiones de cinemáticas (`cine*.ps1`, `luz`, `dof`…) siguen
  con `?` a propósito. El parón de los 35 s era el avión estrellándose (ver arriba).
- **Renderer partido (29/11):** `src/vk/ac6_vk.cpp` (6.261 líneas) en `ac6_vk.cpp` (cola, hilo de grabación, captura
  y reproducción, ganchos), `ac6_vk_surfaces.cpp`, `ac6_vk_textures.cpp`, `ac6_vk_pipelines.cpp` y `ac6_vk_draw.cpp`;
  tipos, estado compartido (variables `inline`) y declaraciones en `ac6_vk_internal.h` (espacio `ac6::vk::detail`).
- **Cola de órdenes (29/11):** con la cola llena (200.000) `Push` ya no tira el draw (faltaba geometría sin aviso):
  el hilo del juego espera a que el de grabación se la lleve (`g_space_cv`); solo si no avanza en 5 s se descarta, con
  error en el registro. El informe cuenta «órdenes descartadas» y «esperas por cola llena».
- **Consultas de oclusión (29/11):** el juego no termina ninguna (contador nuevo en `ExecutePacketType3_EVENT_WRITE_ZPD`,
  que registra la 1.ª, 100.ª…): misión 1 entera con 1000 y con `query_occlusion_fake_sample_count=0` (ahora admite 0),
  sin ninguna consulta y vuelo igual. Los destellos del sol no dependen de ellas (los decide el VS 9081DE69 con la
  profundidad, `ac6_fix_flare_flicker`).
- **DPI (30/11):** con la escala de Windows al 125 % el juego no declaraba DPI y veía un monitor de 1536x864: presentaba
  a ese tamaño (FSR 720p -> 864p) y Windows estiraba la imagen a 1080p (borrosa siempre). Ahora `wWinMain`
  (`windowed_app_main_win.cpp`) declara Per-Monitor V2 antes de crear ventanas (por puntero: vale con MSVC y mingw) y
  `Window::Create` pasa `window_width/height` de píxeles a unidades lógicas (siguen siendo píxeles reales; en prueba
  1280x720 sigue presentando a 1280x720).
- **Fantasmas de FSR/DLSS/XeSS en cinemáticas y hangar (30/11):** la cámara se estima con los draws que escriben
  profundidad y están lejos (`|w|` > `ac6_fsr3_static_distance` = 100); en las cinemáticas todos quedan a 4-44 y
  no había cámara (referencias 0, objetos 0) ni reinicio: se acumulaba con movimiento nulo y todo lo que se mueve
  dejaba estela. Ahora sin cámara en un cuadro con draws de escena no hay historial (`ac6_fsr_reset_without_camera`,
  por defecto sí; sin historial tampoco hay jitter). Vuelo con FSR igual que antes (96 referencias, 0 reinicios).
  Desde el 02/12 la cámara exacta cubre estos casos (ver arriba). Cinemática con FSR (30/11,
  `pruebas/notas/cine-nueva-fsr.log`): 59,3 FPS de media, 1 reinicio por cuadro (sin historial, como se buscaba).
- **Matriz de escaladores (30/11, `pruebas/matriz-escalas`, misión 1, escala interna x1/x2/x3):** en vuelo todos
  a 57,9-59,8 FPS (bilinear, FSR 3, DLSS, XeSS, NIS), sin cierres. x3 con XeSS 53,6 FPS (mín 37, tirones de hasta
  850 ms). x3-bilinear dio 41 FPS la primera vez y 58,7 al repetirlo (fue la caché de shaders/primera vez). x3 con NIS
  no llegó al vuelo por el guion de tiempos fijos (no es fallo del juego). Fuera del vuelo, picos de 2-5 s al cargar
  la misión en todos los casos (carga, no reescalado).
- **Franja negra y dientes de sierra en el terreno (01/12, arreglado, traductor v23):** el índice de las vfetch se
  trunca con un margen de 0,0005 (`ac6FetchRaw`, `shader_common.h`). La consola trunca (ninguna vfetch del juego
  lleva `is_index_rounded`, comprobado en las instrucciones parcheadas). Los «dientes de sierra» eran la malla del
  oleaje (VS `BE7977C0`, hash 0BDC8B2D…): columna = `frac((v + 1) * rcp(40)) * 40`, que en float32 queda bajo el
  entero (41 -> 0,999999; hasta -2,4e-4 con 400 filas); sin margen o con el 0,00025 de Xenia salen cuñas oscuras.
  La franja (VS `BE79F100`, instancias = `v / 564 + 0.001`) aguanta como mucho 0,00077: con 1/256 o 0,001 el último
  vértice de cada instancia pasaba a la siguiente. Descartado el rcp truncado de Gracemeria (con él, la columna 0
  sale 39: todo el mar con dientes) y el recorte del búfer de vértices (subirlo entero no cambia nada). Comprobado:
  reproducción de `pruebas/capturas/franja2.ac6vk` (`-Vueltas 60`) sin franja y misión 1 en vivo con piloto
  automático sin dientes (`registros/prueba-20261201-171919`). Se encontró partiendo en mitades en vivo con
  `--ac6_vk_skip_ps` (53 VS con índice calculado -> 3: sin ellos el mar sale liso). La captura no reproduce los
  dientes (en la reproducción el mar sale de otra forma); el vivo con piloto automático sí, desde ~63 s.
  Herramientas: `--ac6_vk_trace_at=<s>` ahora espera a estar en vuelo, y el volcado crea su carpeta (con
  `-Capturas 0` no había imágenes). `--ac6_vk_skip_ps` con valor vacío estropea los argumentos: no pasarlo vacío.
  Otras herramientas inertes si no se activan (`ac6_vk_draw.cpp`): `--ac6_vk_skip_draws=<desde>-<hasta>` y
  `--ac6_vk_dump_draw=<n>` (índices, vértices y constantes de un draw en la traza). Descartado también el «avión
  oscuro» (~10 % de `probar.ps1 -Mision 1`): es otra pintura del F-15E que elige el guion (IZQUIERDA en el hangar).
  Ojo: `-Mision 1` entra en la campaña (misión 02, en pista).
- **Herramientas dentro del juego (30/11):** el setup instala `herramientas-compilador` en `juego\` (y borra la de
  junto al launcher de versiones anteriores), el zip la lleva en `Garuda01/juego/herramientas-compilador/`, el
  launcher la busca primero en `juego\` (sigue aceptando la de junto al launcher) e `instalar.ps1` pone el enlace en
  `juego\` y quita el antiguo.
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
  Juego > Accesos directos: «En el escritorio» y «En el menú Inicio» crean «Ace Combat 6 - Garuda01.lnk» al launcher
  (mismo nombre y carpeta que el instalador, así que lo actualizan en vez de duplicarlo; el de antes, «Ace Combat 6
  Vulkan», se borra). Los accesos apuntan a `Ace Combat 6 - Garuda01.ico` (16-256 px, con el arte) junto al launcher
  y se refresca la caché de iconos. **Acceso directo al juego (30/11):** misma sección, fila «Acceso directo al
  juego» (escritorio o Inicio): «Ace Combat 6 - Garuda01 (Jugar)» / «(Play)», que abre el launcher con `--jugar`
  (mismo icono con el arte, comprobado): lanza Garuda.exe con la configuración guardada sin mostrar el launcher; si
  falta Garuda.exe, `ac6recomp.toml` o contenido de la ISO, abre el launcher. El desinstalador borra los dos nombres.
  **Imagen de carga (30/11, ventana del 40 % desde el 02/12):** al jugar (JUGAR o `--jugar`) se ve `config/carga.jpg`
  (recurso `AC6.Config.Carga.jpg`) encima de todo, 3 s mientras el juego abre la ventana; un clic la cierra. En la PC de desarrollo el launcher se sigue llamando `AC6 Vulkan.exe`
  (`build-config.ps1 -Vulkan`); el instalador y el zip lo instalan como `Garuda01.exe`.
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
  Garuda01-Setup-<fecha>-sin-datos.exe`, 388 MB el 29/11). **Sin la palabra Vulkan (29/11):** producto «Garuda01 -
  Ace Combat 6», acceso «Ace Combat 6 - Garuda01», launcher `Garuda01.exe`, carpeta por defecto `Juegos\Garuda01`,
  LEEME del zip con los requisitos como modelos de tarjeta. Al actualizar o desinstalar se quitan `AC6 Vulkan.exe`,
  su icono y los accesos «Ace Combat 6 Vulkan» (probado con `--prueba` sobre una instalación con los nombres
  viejos). La clave de Programas sigue siendo `GarudaVulkanAC6` (no se ve; así la actualización pisa la entrada
  vieja). Como el de Blaze (AC5): elige la ISO (la busca y comprueba
  que es AC6) y la carpeta (avisa si faltan 9 GB), instala el launcher, las herramientas para compilar (clang, CMake,
  ninja, Python con numpy/Pillow, DXC; sin las bibliotecas de Microsoft, que se bajan al compilar), guarda la ISO
  (`Garuda01.exe --fijar-iso`), accesos en escritorio e Inicio, entrada en Programas y `Desinstalar.exe` (borra la
  instalación, no las partidas ni la ISO). `--prueba <carpeta> <iso>`: instala sin ventana ni registro.
  `-Zip` crea además la versión portátil (`Garuda01-<fecha>-portable-sin-datos.zip`, 383 MB el 29/11: carpeta
  `Garuda01` con el launcher, `juego\herramientas-compilador` y LEEME.txt). Ambos probados el 28/11 (setup con
  `--prueba`, zip descomprimido + `--fijar-iso`). Zip probado desde cero en «E:\AC6\prueba con espacios»:
  `--compilar` código 0 en 1.460 s (compilación + contenido) y el Garuda.exe arranca. El setup falla con rutas de más de 260 caracteres (.NET 4).
- **Setup, detalles (03/12):** `crear-setup.ps1 -Nombre '<nombre>'` elige el nombre del archivo (vacío =
  `Garuda01-Setup-<fecha>-sin-datos.exe`; el usuario quiere `-Nombre 'Ace Combat 6 Port Setup'`). Capturas de las 6 páginas (es/en) sin instalar: guion que carga el exe por
  reflexión y llama a `SetupForm.Show(n)`. En inglés la carpeta por defecto sigue siendo «Juegos\Garuda01» (se
  calcula con el idioma de Windows antes de elegir idioma).
- **Release en GitHub:** **`v2026.12.02`** (02/12, commit e13da3e0, la última publicada; no lleva la búsqueda de la
  ISO, los videos a 60 FPS ni el reloj de cinemáticas: «Steam, compilación en ~10 min y ajustes
  automáticos») con `Garuda01-Setup-20261202-sin-datos.exe` (395 MB) y `Garuda01-20261202-portable-sin-datos.zip`
  (391 MB), subidos y comprobados (tamaños iguales a los locales). Notas en español e inglés como las anteriores, con el
  changelog desde v2026.11.30 (Steam, primer arranque, compilación 18 -> 10,5 min, ajustes automáticos, runtime de
  VC++, cámara exacta, XeSS con generación, franja del terreno, página Rendimiento, cuelgue de menús, cierre, APC).
  `v2026.11.30` sigue publicada sin archivos (queda superada; borrarla si se quiere). Anteriores: `v2026.11.29.2`,
  `v2026.11.29`, `v2026.11.28.2`, `v2026.11.28` (https://github.com/marcoscd2203/Garuda01/releases).
  Cómo publicar: `crear-setup.ps1 -Nombre 'Ace Combat 6 Port Setup' -Zip`; `gh` 2.106.1 ya está instalado y con
  sesión de `marcoscd2203` (09/12): `gh release create`. Antes se usaba `git push` con `-c credential.https://github.com.helper=
  -c credential.https://github.com.helper=manager` y la API con la credencial del Git Credential Manager
  (`target_commitish` con el SHA completo; el corto da «Validation Failed»).
- **README (29/11):** descripción del port en español al principio (además de la inglesa) y nombres del setup, del zip
  y del launcher (`Garuda01.exe`) al día, también en `INSTALACION.md`. La descripción del repositorio ya está en español.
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

- **Conexiones (13/12):** local, GitHub (`gh` con sesión de marcoscd2203) y Remote Control funcionan. Todo
  subido el 13/12 (`proyecto` en `edb13907`, `vulkan-propio` en `5d8cca83`); solo se sube cuando el usuario lo diga. Las
  sesiones en la nube no están disponibles porque `E:\AC6` no es un repo git; para una, nombrar
  `marcoscd2203/Garuda01`. Se comprueba al empezar cada sesión con un hook SessionStart (`E:\AC6\.claude\settings.local.json`) que ejecuta
  `herramientas/comprobar-conexiones.ps1` (local y GitHub, ~7 s; `-Texto` para verlo a mano). Remote Control lo
  mira Claude.
- **Release nueva en GitHub:** la última publicada es `v2026.12.02`. El setup y el zip de `E:\AC6\instaladores`
  (`Garuda01-20261212-portable-sin-datos.zip`, 12/12 18:14) no llevan lo del 13/12 (presentación, tren, motor
  adaptado al equipo, cierre): rehacerlos antes de publicar, con sus notas (ver «Release en GitHub»).
- **Cierre por error al empezar la misión 1 (visto el 09/12 en `registros/prueba-20261202-131516`):** no era un
  atasco: el vuelo empezó a los 103 s y unos 2 s después el juego se cerró con ACCESS_VIOLATION en
  `rex_sub_822BC250+0x41D` (hilo del juego `XThread0A64`, lee la dirección del juego 0x6C: puntero nulo + 0x6C;
  pila del juego 822BC2E8 <- 822AC008 <- 822AE668 <- 822B9218 <- 822B2EE4 <- 822B32B8 <- 821D4F80 <- 821F8044).
  Compilación del commit f00e4690 (APC FEFEFEFE), RAM del sistema al 88 % (2,8 GB libres). 1 de las 48 pruebas
  desde el 02/12; sin repetir después. Hipótesis sin comprobar: relación con el cambio de APC de f00e4690.
  **Revisado el 11/12:** el fallo es `lfs f0,108(r11)` justo tras la primera llamada indirecta (vuelve a
  0x822BC2E8): el objeto lee su campo +52 (`lwz r11,52(r31)`) y lo encuentra a 0. Es estado del propio juego (un
  objeto que aún no tiene, o ya no tiene, su puntero +52 al empezar el vuelo), probablemente una carrera entre
  hilos del juego. Con las compilaciones del 10/12, 55 pruebas `-Mision 1` (53 volaron, unas 60 vueltas de vuelo en
  total) y 0 cierres: no se reproduce. No se toca el código del juego (un parche que salte el nulo podría tapar
  otro fallo); si vuelve a salir, mirar quién escribe el campo +52 del objeto (r31) y desde qué hilo.
- **`probar.ps1 -Mision 1` sin vuelo** a veces: 2 del 02/12 y 2 de 55 del 10/12 (`prueba-20261210-052146` y
  `-131911`). El juego no se cuelga: el guion de 12 pasos se acaba antes de entrar (uno se quedó en el hangar) y
  se cierra normal. Es el tiempo del guion, no un fallo del port.
- **Ideas de mejora (análisis del 09/12):** las rápidas están hechas el 10/12 (ver arriba). Hechos el 10/12: FOV ajustable y salida HDR10 (sin ver en pantalla HDR). Quedan: color del HUD (ver arriba); ocultar las
  cargas (todos los cuadros de más de 50 ms son fuera del vuelo: 0 en vuelo); HUD aparte en el hangar.
- **FPS por encima de 60 (01/12, launcher recompilado):** vuelo de la misión 1 a 119,9 FPS de media (`--ac6_fps_target=120 --ac6_max_sim_fps=120`, peor cuadro 21,6 ms), menús a 60. El «flight stopped» a los ~35 s era el avión de prueba estrellándose (ver arriba), no un fallo. Launcher (`AC6 Vulkan.exe`, 01/12 20:50) con 30/60/75/90/120/144 y automático (techo 240); `--revisar` sin solapes a 900x560 y 1920x1040. Falta: probarlo en un monitor de más de 60 Hz (el del usuario está a 60 Hz; admite 75).
- **Pruebas con el mando propio (01/12):** con guion (`ac6_pad_script`) el juego solo ve el mando virtual: se
  descarta el estado del mando físico, no se abre el menú F4 con LS+RS, no se aplican las opciones del mando, los
  jugadores 2-4 salen desconectados y no entra el teclado (`ac6_autotest.cpp`, `ac6_kbm_input.cpp`). Compilado.
- **mingw:** comprobar en cada cambio grande que el launcher compila desde el zip (llvm-mingw); la última prueba
  completa fue el 29/11, con el motor D3D12 quitado y el renderer partido (ver «Compilar sin internet»).
- **Instalador:** probarlo en otra PC sin Visual Studio ni Python (descarga real de MsKit con el recorte; compilación
  completa desde cero). Sin firma de código: SmartScreen avisará.
- **Imagen de carga con el juego real:** solo probada con un exe falso; ver con el juego que la ventana del juego no
  quede tapada más de 3 s ni pierda el foco al cerrarse la imagen (pantalla completa exclusiva).
- **Sin probar en el motor sin D3D12:** menú F4 abierto (compactado el 28/11, sin verlo), pantalla completa real,
  cambio de tamaño de la ventana, grabación de video desde el menú, otras tarjetas (AMD/Intel).
- **CPU:** el estado por draw (registros y constantes de fetch) aún se copia entero; podría ir por diferencias como
  las constantes. Medido el 30/11 (misión 1, 5600X): el proceso entero usa ~0,3 núcleos en vuelo; grabación ~1,5 ms
  por cuadro; GPU 1-2,5 ms (3070 Ti). El renderer no es el cuello de botella.
- **De la idea de GracemeriaRecomp (GPL-3.0, solo la idea):** máscara reactiva automática (escena opaca vs. cuadro
  final) para humo y efectos, y con VSync el tope de FPS = refresco del monitor. (La cámara exacta ya está.)
- **Validación antes de publicar:** misiones 1-15, cinemáticas y vídeos, sesiones largas, generación de cuadros en
  monitor de 120 Hz o más.
- **Licencias:** revisar las de los SDK que van con el exe (DLSS, XeSS, FidelityFX).
- **Python** sigue haciendo falta para sacar el contenido del disco (va en las herramientas del instalador).

## Decisiones vigentes

- Pruebas **siempre** en plano: sin mostrar ventana, sin sonido y sin modo de eficiencia (`herramientas/probar.ps1`,
  con `--hidden`; nunca `-Visible` ni `-Minimizada`). Vale para el juego, el launcher, el setup y cualquier prueba
  (regla del usuario, repetida el 09/12). `-FueraDePantalla -ComoUsuario` (capturas de composición y reescaladores)
  solo si el usuario lo pide para esa prueba, y sin sonido. **Excepción vigente desde el 12/12 hasta que el usuario
  diga lo contrario:** pruebas con `-Visible` (siempre sin sonido) y todas las misiones que hagan falta para pulir
  rendimiento, menús y cinemáticas. En vuelo, tirones del stick de `-Autopiloto` (LB+RB no
  nivela con el mando de prueba); con varios `-Extra`, llamar con `&` y un array.
- Nunca escribir en `D:/Documentos/ac6recomp`. Nunca instalar en `E:/AC6/AC6Recomp`.
- Nada del juego en git ni en el instalador: se genera desde la ISO del jugador.
- Al terminar cada trabajo: actualizar este archivo (estado y lo que falta, quitando lo hecho) y la entrada con
  fecha de `RESUMEN.md`, hacer commit de los dos y ejecutar `herramientas/respaldar.ps1`.
- `AC6Recomp-desarrollo` (port D3D12 congelado) se borró el 09/12/2026: su historial git, con los cambios que
  estaban sin commit (rama `sin-commit-20261209`), está en `respaldos/desarrollo-proyecto-20261209.bundle` y
  `respaldos/desarrollo-source-20261209.bundle`. El resumen general pasó a `RESUMEN.md` y el respaldo de
  conversaciones a `respaldo-conversacion/`. `E:\AC6\Gracemeria` (GracemeriaRecomp 1.1.2 y capturas de
  comparación) también se borró ese día: para volver a comparar, bajar su release.
