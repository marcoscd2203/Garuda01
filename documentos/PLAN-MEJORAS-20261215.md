# Plan de mejoras pedido el 15/12/2026

Encargo del usuario (15/12, mañana), en un solo plan. Se trabaja poco a poco: cada paso se compila, se prueba en
ventana y sin sonido, se instala y se anota en `PENDIENTES.md` / `RESUMEN.md` antes de pasar al siguiente.

Estado: `[ ]` sin empezar · `[~]` en curso · `[x]` hecho y probado.

## A. Harrier

- [ ] **A1. Icono de la UGB en WEAPON SELECT.** Hoy los cuatro iconos son los de las casillas del F-2A (LASM, QAAM,
  XMA4, UGB), así que la UGB enseña un misil y la XAGM una bomba. Averiguado el 15/12: el guion del menú solo elige el
  cuadro `sl_<casilla>` de `wp_icons` (`_root.selNum`) y `default/selected/noWP` en cada `wp_icon_parts_i`; el dibujo
  de cada arma no lo pone el guion. Siguiente: registrar qué recursos carga el hangar al entrar en WEAPON SELECT con el
  Harrier y buscar de dónde sale la imagen. Si no aparece, la salida provisional es reordenar las casillas (avisando).
  Al terminar, **comprobar con capturas que cada uno de los cuatro iconos (UGB, XMA4, RCL, XAGM) corresponde a su
  arma** (pedido del usuario, 15/12). Las imágenes son 36 texturas de 64x64 del menú (recurso 227, hijos 0.32-0.67).
- [ ] **A2. Harrier del compañero.** Si se le elige el Harrier a Garuda 2, tiene que salir el Harrier en las cinemáticas
  y en el vuelo (hoy sale otro avión). Reproducir con `ac6_pad_hangar_wingman` (el jugador con otro avión), mirar qué
  recurso pide el compañero y corregir.
- [ ] **A2. Diagnóstico (15/12):** el compañero sale en el hangar como Harrier (STANDBY anuncia «AV-8B Harrier II /
  UGB»), pero al cargar la misión el juego no vuelve a pedir ningún modelo (ni el F-16C del jugador): reutiliza lo que
  ya cargó el hangar, donde el 366 quedó como F-2A al pasar el cursor. Falta ver de dónde lo saca y forzar la recarga.
- [ ] **A3. Piloto: el mismo de los demás aviones** (corrección del usuario, 15/12). Comprobar que es exactamente el
  piloto que llevan los aviones de AC6 en vuelo (el de más detalle, no el de un nivel de detalle bajo), en su escala
  y con su textura a resolución completa. La subdivisión y el reescalado del 15/12 solo si no cambian su aspecto.
- [ ] **A5. Fidelidad del modelo del Harrier** (fotos del usuario, 15/12: AV-8B de los Marines en cubierta y corte
  del Pegasus). Tomas de aire: más pequeñas y con el borde como el real (labio redondeado, perfil en «D» pegado al
  fuselaje, con la fila de puertas auxiliares detrás del borde). Pulir en Blender y mandar capturas.
- [ ] **A6. Ruedas de las alas (estabilizadoras)**: patas con rueda en los extremos de las alas, visibles, que se
  despliegan con el resto del tren: en VTOL cerca del suelo y en el aterrizaje normal. Con **compuertas** que se abren
  al bajar el tren.
- [ ] **A7. Giro de las ruedas en tierra**: revisar que todas las ruedas del tren rueden con la velocidad al rodar.

## A4. Avión nuevo: F-15 S/MTD (pedido el 15/12)

- [ ] **A4. F-15 MTD** como 17.º avión del mod «Aviones adicionales», con el mismo método que el Harrier: receta
  propia en `herramientas\aviones-adicionales\recetas`, modelo propio hecho por código a partir de medidas públicas
  del F-15 S/MTD (canards, toberas 2D vectoriales), filas nuevas de DATA detrás de las del Harrier y renglón 17 en la
  lista del hangar. Antes hay que generalizar el código del avión 16 (`ac6_aircraft16.cpp`, hecho para un solo avión:
  anfitrión F-2A, renglón 16, números de recurso 3000..) para que admita varios aviones. Es el trabajo más largo del
  plan: va después de A1-A3, B y lo primero de C.
  - **Número 17** del hangar (detrás del AV-8B).
  - Diseño hecho y pulido en **Blender**, mandando capturas al chat, con datos públicos del avión (planos, fotos,
    medidas) buscados en internet.
  - El mod del F-15 MTD que el usuario tiene en Project Wingman sirve **solo de guía** (proporciones, siluetas,
    capturas): el modelo se hace propio por código, como el Harrier, y ningún archivo de Project Wingman entra en el
    repo, el paquete, el setup, el zip ni GitHub.

## B. Texturas: opciones claras y remasterizadas por defecto

- [ ] **B1. Remasterizadas por defecto si el equipo lo aguanta** (hoy: perfil «Calidad» o superior y 4 GB de vídeo /
  12 GB de RAM). Revisar el umbral y que se activen en la instalación nueva y en la del usuario.
- [ ] **B2. Una sola opción fácil de entender** en el launcher y en el menú F4: «Texturas: Originales / Remasterizadas».
  Hoy hay tres casillas con nombres confusos («Menús remasterizados», «Texturas de reemplazo», «Reemplazo completo»).
- [ ] **B3. «Texturas de reemplazo» (texturas propias).** Qué hace: busca en disco, cada vez que el juego sube una
  textura, si hay un DDS con su clave en `mods` u `override/textures`. La instalación no trae ninguno, así que **hoy no
  cambia nada de lo que se ve y solo cuesta tirones**. El volcado escribe cada textura a disco (solo para crear mods).
  Plan: dejarlas desactivadas, pasarlas a un apartado «Para crear mods» con una aclaración, y que la búsqueda se haga
  una sola vez al arrancar (índice en memoria) en lugar de en cada subida; el volcado, en un hilo aparte.

## C. Rendimiento (sin bajar la calidad)

Equipo del usuario: RTX 3070 Ti (8 GB), 1920x1080 a 60 Hz, DLSS nativo. Sus registros (`rendimiento/historial.csv`)
dicen: en vuelo 60 FPS de media, pero 0,1 % lento entre 6 y 55 FPS y tirones de 100-270 ms en algunas sesiones;
en menús, cargas y escenas, picos de 500-600 ms casi en cada sesión.

- [ ] **C1. Línea base**: FREE MISSION de varias misiones (1, 2, 5, 7, 11, 15...) con autopiloto, en ventana y sin
  sonido, con `-Rendimiento`; tirones con su causa (`tirones.csv`, `problemas.log`): compilación de pipelines,
  subidas de texturas, CPU de la simulación, esperas a la GPU.
- [ ] **C2. Tirones de pipelines y shaders**: lo que aún se compila en vuelo se añade a la precarga (pack y caché
  inicial) y la precarga de la pantalla de inicio se reparte en más hilos.
- [ ] **C3. Texturas**: subidas y conversiones fuera del hilo de dibujo cuando se pueda; cachear lo que hoy se busca en
  disco (B3).
- [ ] **C4. Procesos en segundo plano más livianos**: registros, monitor del sistema, capturas y diagnósticos solo
  cuando hacen falta; prioridades de los hilos; nada de esperas activas.
- [ ] **C5. Aprovechar mejor el equipo**: hilos de trabajo según los núcleos, cola de presentación, memoria de vídeo.
- [ ] **C6. Repetir las mismas pruebas** y comparar con la línea base antes de instalar.

### C7. Partidas largas (pedido del usuario, 15/12)
- [ ] Tras mucho rato jugando aparecen caídas y microtirones, sobre todo cerca del suelo y con muchos objetivos
  cerca. Prueba de 22 min en la misión 2 (`-Rendimiento`) y comparar los primeros minutos con los últimos: cachés que
  crecen (texturas, vértices, imágenes de EDRAM, shaders), memoria del montón del juego y recorridos por cuadro.
- [ ] **Misión 4** (dato del usuario): la peor caída es con muchos objetivos de tierra juntos. Medir allí con el
  desglose del hilo de render (draws, texturas, constantes, vértices, grabación) y el tiempo de CPU del juego.
- Medido el 15/12 (misión 7): el tirón al empezar a volar es un lote de 76-220 ms: preparar ~130 texturas (189 MB,
  ~75 ms) y, a veces, un borrado de pantalla de 60-130 ms (medición fina puesta en `ClearImage`, `GetImage` y los
  pipelines de transferencia para encontrarlo). Las lecturas de la ISO van a ~8 MB/s en el disco de pruebas.

## D. Otros errores

- [ ] **D1.** Todo error que aparezca en las pruebas (registro de problemas, cierres) se anota aquí y se corrige.

## Notas

- Pruebas: `probar.ps1` en ventana (`-Visible`) y sin sonido, como pidió el usuario el 15/12 para ver cómo se comporta.
- Nada se sube a GitHub sin que el usuario lo diga.
