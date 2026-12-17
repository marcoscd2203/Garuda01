# AC6Recomp: resumen general

Entradas con fecha, la más nueva arriba. El estado detallado está en `PENDIENTES.md`. Hasta el 09/12/2026 este
archivo era `AC6Recomp-desarrollo/PENDIENTES.md`.

## 16/12/2026, 20:05 — Las dos especiales siempre en los pilones

- Harrier y S/MTD con dos especiales: la que no está puesta se dibuja desde el código en sus pilones (el juego solo
  colgaba la montada). Con BACK ya nada aparece ni desaparece. Visto en vuelo en los dos aviones.
- VTOL medido con las velocidades nuevas: atrás 25 m/s y a los lados 30 m/s.
- El DLC del usuario solo trae pinturas y misiones: las siluetas HD de los 15 aviones cubren todos.
- Instalado `0E9FEF03E4E9`. Subido a GitHub y setup y zip rehechos (20:40).

## 16/12/2026, 14:15 — Apertura remasterizada, siluetas HD de todos los aviones y VTOL tipo helicóptero

- La apertura del juego se ve a 2560x1440: el compilador la saca del propio juego, la agranda con Real-ESRGAN y la
  codifica en H.264; el port pinta el cuadro HD del mismo número en lugar del original.
- Las siluetas del HUD de los 15 aviones del juego y las texturas del HUD de esta mañana están en la receta del pack
  remasterizado que se arma desde la ISO en la primera compilación.
- VTOL del Harrier: el stick izquierdo lo mueve como un helicóptero (comprobado); atrás y a los lados, más rápido.
- Armas fijas en los pilones: el juego solo dibuja las de la casilla montada (comprobado); se harán con copias de adorno
  en el modelo. Arreglado de paso que al pulsar BACK se perdía la pareja de especiales.
- Instalado `6AA582B392ED`. Falta: copias de adorno, siluetas del DLC, subir a GitHub (con permiso).

## 16/12/2026, 06:40 — HUD nítido (silueta HD y letras remasterizadas)

- La silueta de los aviones del mod tiene una versión de 512 en el paquete; el port dibuja encima las cargas y el
  renderer la usa en lugar de la de 128.
- El atlas de letras e indicadores del HUD, los íconos de armas y las fuentes de los mensajes de vuelo entran en el
  remaster (Real-ESRGAN ×3) por la receta.
- El calor al ralentí no se puede hacer con los efectos del juego (al ralentí no dibuja el penacho); haría falta un
  pase de distorsión propio en el renderer. Queda pendiente.

## 16/12/2026, 05:55 — Indicador de armas del HUD con lo que se dispara

Junto a la silueta, los aviones del mod muestran un ícono por misil que sale en cada disparo: QAAM 1+1, XMA4 2+2,
XAGM y XMA6 3+3 y la segunda especial 1+1 (el juego traía 2+2 para todas). Solo se cambia mientras se dibuja su HUD.

## 16/12/2026, 05:15 — Toberas del S/MTD: bug arreglado y alabeo diferencial

El resplandor de las rejillas ya no asoma como placas naranjas ni rayas rojas (cuelga de la caja, escondido detrás
del fondo del conducto). Cada tobera tiene su canal y se desvía como el estabilizador de su lado, con el cabeceo y
con el alabeo. La tabla de nombres -> canal del juego quedó documentada. Los adornos de armas pasan al final del
plan (pedido del usuario). Canards uno por lado (también con el alabeo) y S/MTD más ágil: giro ×1,30. Llama del postquemador ancha y plana, como la tobera 2D (idea del S/MTD de AC7, estudiado solo como referencia).

## 16/12/2026, 04:10 — Armas de los aviones del mod y NASA ACTIVE del S/MTD

- Cada especial lleva los puntos que dispara según su papel (1.ª, 2.ª o sola): QAAM 2, XMA4 4, XAGM y XMA6 6 (en
  racks si no caben), la 2.ª siempre de a 2. Arreglado «la XAGM fija 6 y dispara 4».
- Silueta del HUD con una carga por punto y un dibujo por tipo (aire-aire, aire-tierra, bomba, cohetes).
- S/MTD: sin NASA 837; NASA ACTIVE es la «ACTIVE STRIPES» del DLC del F-15E del usuario (`dlc.py`).
- Plan grande de pulido en `documentos/PLAN-SMTD-PULIDO.md`. Instalado `DB06C011A1E9`, paquete `7732E66A8BFA`.
- Pendiente: el indicador del juego (íconos junto a la silueta) y que las especiales no cambien en los pilones con BACK.

## 16/12/2026, 01:00 — F-15 S/MTD: armas propias, contadores, toberas vectoriales, canards móviles y pinturas nuevas

El S/MTD lleva sus especiales (QAAM, XMA6, FAEB, GPB), que se eligen de a dos como en el Harrier. Tiene además:
- pilones en el ala y sus propios contadores de salidas y derribos;
- canards bien ubicados y sin mancha, que se mueven con el cabeceo;
- toberas que se cierran al ralentí, se abren al acelerar y se desvían con el cabeceo;
- el motor encendido visible al fondo y un postquemador rosado con núcleo azul, como en los videos del usuario;
- tres pinturas nuevas: NASA 837, Europe I y Desert.

Las «letras cambiadas» de las capturas no eran un fallo: es la animación con la que el juego escribe sus textos. Queda
la cinemática sin comprobar.

## 15/12/2026, 21:35 — F-15 S/MTD jugable como avión 17

El S/MTD sale en el hangar como avión 17 («F-15 S/MTD»), detrás del Harrier, con su ficha, cuatro pinturas (Garuda,
S/MTD, NASA ACTIVE, nocturna), las estadísticas propias y las armas del F-15E; se vuela en las misiones. El código del
avión 16 pasó a admitir varios aviones invitados y el paquete del mod lleva la lista de aviones. Instalado.

## 15/12/2026, 21:00 — Destellos de luces y postquemador mejorados en todos los aviones

Luces de navegación con destellos más grandes (×2) en todos los aviones; postquemador con un núcleo brillante interior
y un leve titileo. Instalado.

## 15/12/2026, 20:45 — F-15 S/MTD: pintura Garuda, toberas como las del avión real, piloto de crucero

Garuda = la pintura de serie del F-15E. Toberas más anchas y juntas, de metal oscuro, con rejilla en cuadrícula y unidas
al fuselaje sin escalón, según las fotos del usuario. Las pruebas de vuelo usan un piloto de crucero que mantiene la
altura y no sale de la zona (antes se estrellaban). Instalado.

## 15/12/2026, 17:50 — F-15 S/MTD: tres pinturas propias

Gris S/MTD de las pruebas, NASA ACTIVE (blanco, rojo y azul) y nocturna, repintadas por zonas del avión sobre la
textura del F-15E conservando paneles y suciedad. Siguiente: el avión 17 en el código (fase 4).

## 15/12/2026, 17:40 — F-15 S/MTD: estadísticas jugables

Estadísticas adaptadas al juego con el avión real y Project Wingman: algo más rápido (×1,12) y con más aceleración
(×1,2) que el F-15E, con el alabeo, el giro y la guiñada de PW.

## 15/12/2026, 17:35 — F-15 S/MTD: rejillas iluminadas, reflejo y estadísticas de Project Wingman

Las rejillas de la reversa se iluminan al acelerar (antes, lenguas de fuego); placas de las toberas con la pintura
del avión; un reflejo leve del sol en la pintura; estadísticas del F-15SMTD de PW (muy rápido: se estrella en el
guion de prueba). Pendientes: destellos de las luces de los aviones y fuego del postquemador más detallado.

## 15/12/2026, 14:55 — F-15 S/MTD: fuego del postquemador por las rejillas de la reversa

A toda potencia asoma un poco de fuego por las rejillas de arriba y de abajo de cada tobera; en ralentí, nada (las
lenguas van en los huesos de los flaps). Instalado un volcado de diagnóstico de la tabla de efectos de los aviones.

## 15/12/2026, 14:35 — F-15 S/MTD: toberas 2D móviles y modelo según la guía del usuario

Canards y toberas medidos en la guía del usuario; carenados que pasan a la caja de la tobera; toberas y canards con
la pintura del avión. Los flaps van en los pétalos del F-15E con animación propia: cerrados en ralentí, abiertos a
toda potencia (visto en el juego). Sombra, vista de cabina y silueta del HUD al día. Repertorio decidido: QAAM, XMA6,
FAEB y GPB. Sin instalar.

## 15/12/2026, 13:55 — F-15 S/MTD: plan completo y primer exterior en el juego

Plan en seis fases (`documentos/PLAN-F15MTD.md`), con el F-15E como anfitrión. `f15mtd.py --prueba-en-hueco` escribe
el S/MTD encima del F-15E para probarlo: toberas 2D y canards propios, sin pétalos ni pilones. Visto volando en la
misión 1. Faltan los tanques conformados, las pinturas, el vuelo y el código del avión 17.

## 15/12/2026, 13:20 — Icono de la UGB, pasada baja en la misión 4 y tirón del comienzo del vuelo

El hangar enseña los dibujos de UGB, XMA4, RCL y XAGM con el Harrier. `probar.ps1 -Mision` no entraba en ninguna
misión desde que se salta la intro (el recorrido de la mañana no vale); corregido. Piloto de prueba de pasada baja
(`ac6_autotest_low_pass`): en la misión 4, a 1500 m sobre 22-48 objetivos, 59,9 FPS sin cuadros > 25 ms. Las reservas
de memoria de vídeo usan bloques fijos (antes cada destino de render pedía memoria dedicada, ~130 ms); el cuadro de
~250 ms al empezar a volar en la misión 4 sigue (texturas nuevas y un draw lento). Ruedas de los apoyos de ala: no
giran (no hay hueso libre). F-15 S/MTD: diseño en Blender, sin integrar. Instalado; detalle en PENDIENTES.

## 15/12/2026, 08:25 — Harrier: compuertas y ruedas de los apoyos de ala; compañero; recorrido de rendimiento

Compuertas animadas en los carenados de los apoyos de ala y ruedas recogidas visibles en vuelo; tomas más angostas;
piloto de serie. El F-2A del hangar se pide con números propios para que el compañero con el Harrier no herede su
modelo. Recorrido de 5 min por las 15 misiones libres: 59,9 FPS en todas, tirón solo al empezar a volar. Opciones de
texturas simplificadas. Instalado; detalle en PENDIENTES.

## 15/12/2026, 04:48 — Setup y zip rehechos

- «Ace Combat 6 Port Setup.exe» y el zip portátil vuelven a estar al día con el port instalado (sexta vuelta del
  Harrier y aterrizaje en VTOL). Los anteriores eran de la 01:49.

## 15/12/2026, 04:30 — Harrier: aterrizaje en VTOL fuera de la pista sin daño

- En VTOL se anula el daño que piden los contactos con el suelo (casco contra el terreno y aterrizaje fuera de pista) y
  el avión se queda apoyado donde tocó; con RB despega en vertical. Probado posado 2 min en Gracemeria con 0 % de daño.
  Instalado (`5358B39A75E5`). El mar probablemente también sirve de suelo (sin probar; por decidir). Detalle en `PENDIENTES.md`.

## 15/12/2026, 03:55 — Harrier, sexta vuelta: WEAPON SELECT en dos pasos, pilones fijos y VTOL con L3

- Hangar: la primera especial no pasa al compañero; se elige la segunda en el mismo menú (la misma otra vez = sola),
  con un aviso arriba (ARMA ESPECIAL 1/2, 2/2). Carga fija para toda la misión: MSL en el pilón exterior, la primera en
  los cuatro del medio, la segunda en los dos interiores (sola, en los seis). La silueta del HUD dibuja la carga de
  cada pilón. VTOL: toque de L3 entra y sale, la cruceta vuelve a su función, y frenando ya no entra solo (hay pérdida).
  Instalado (`3A8B6D1C3648`, paquete `8315c777d98e`). Falta: icono de la UGB (son los del F-2A), aterrizar en el
  terreno sin daño y la vista previa de la carga en el hangar. Detalle en `PENDIENTES.md`.

## 15/12/2026, 01:50 — Harrier, quinta vuelta: cuatro armas sueltas, Garuda 2, toberas, VTOL nuevo y tren a 200 m

- Hangar: las cuatro especiales en su fila; se llevan hasta dos, en cualquier combinación. Garuda 2 lleva el Harrier si
  lo elige. Toberas hacia atrás en las cinemáticas. VTOL: stick para moverse, RB sube y LB baja, más rápidos. Tren a 200
  m en VTOL. La sombra clara de la cinemática también pasa con el F-16C: es del renderer y queda aparte. Instalado
  (Garuda.exe EACCDAFA41A2, paquete 0d8110f7). Detalle en `AC6Recomp-vulkan/PENDIENTES.md`.

## 14/12/2026, 23:55 — Harrier, cuarta vuelta: sombra sin rayas, piloto de AC6, alerones, VTOL y baja altura

La cámara con RS no iba por una reasignación RS=LS en la configuración del usuario (quitada). Las rayas estiradas eran
el volumen de sombra: ahora se genera como los del juego. Piloto estándar de AC6. Brillo con el desgaste medido del
F-2A. Alerones que siguen al cabeceo. VTOL con LB/RB para frenar y acelerar, gatillos para girar, estabilizador que lo
deja quieto y más aceleración. Mejor giro por debajo de 1 500 m. Instalado `C9D7CA5A6F80`.

## 14/12/2026, 23:10 — Harrier, tercera vuelta: cambio de arma sin salto, VTOL en la cruceta, texturas, tomas y luces

Cambio a la segunda especial sin que el avión desaparezca un cuadro (ya no se rearma entero). VTOL con la cruceta
derecha (RS vuelve a la cámara), más suave y con subida y bajada más rápidas. Destellos en las luces como el F-15E.
Texturas de las 8 pinturas parejas como las de AC6, escarapela gris en lugar de la estrella clara. Sombra del avión más
fiel (quedan rayas finas desde arriba). Tomas de aire en «D» de labio fino como las capturas. Instalado `315438A9D722`.

## 14/12/2026, 22:05 — Harrier: el subtítulo de cada conjunto nombra sus dos armas

- En la selección de armas, bajo «UGBL+RCL» y «XMA4+XAGM», salen las dos armas (en inglés o con la traducción propia).
  Probado en inglés. Setup y zip de las 22:02; falta instalar (el juego estaba abierto).
- Las letras al azar que se veían antes eran la animación del juego, no un fallo.

## 14/12/2026, 21:15 — Harrier, segunda vuelta: instalado

- Según las capturas de referencia: modelo, panza, carlinga, pintura y cabina rehechos; dos conjuntos de especiales en el
  hangar (UGBL+RCL y XMA4+XAGM), SELECT cambia de arma en vuelo, segunda especial en el panel del HUD y VTOL más suave.
- Cierres del hangar arreglados: eran por memoria (paquete de 60 a 24,5 MB en memoria; el archivo pesa 12,3 MB).
- Luces de navegación, balizas y estelas en su sitio (antes, las del F-2A) y panel del tren recogido.
- Probado en el hangar (ocho pinturas, lista WEAPONS, los dos conjuntos) y en vuelo con XMA4/XAGM. La prueba de bombas y
  cohetes se canceló a pedido del usuario. Instalado `29F25E55D1B7` con el paquete `e393eecb0fc8`; setup y zip de las 21:11.

## 14/12/2026, 14:05 — El Harrier aparece como avión nuevo en la lista del hangar

- El menú del hangar solo tenía 15 renglones y el Harrier escribía su nombre encima del F-2A. Ahora la lista tiene 16: el
  AV-8B sale detrás del CFA-44 y el F-2A conserva su lugar. Probado con los ajustes del usuario, en español y en vuelo.
- Instalado `A780C920A131` con el paquete `60a8be9a5315` (el launcher anterior había repuesto uno viejo). Launcher, setup y
  zip rehechos a las 14:02.

## 14/12/2026, 11:35 — Harrier: rótulos legibles, silueta propia en el HUD y texturas nítidas

- Encontrado y corregido un error de 32 bytes al escribir texturas: era la causa de los rótulos ilegibles de la cabina y
  de los puntitos de la pintura. Paneles, emblemas y textos salen nítidos.
- Rótulos de la cabina más grandes y teclado central con números.
- El indicador de daños del HUD lleva la silueta del Harrier, no la del F-2A.
- Instalado el paquete `60a8be9a5315` (el programa no cambia, `4C6290E5E738`); setup y zip rehechos a las 11:33 y
  comprobados instalando y compilando con ellos: el Harrier sale idéntico.

## 14/12/2026, 08:00 — Harrier terminado: ocho pinturas, cabina, tren, VTOL y sonido propios

- Vidrio transparente, tomas de aire con ventilador en 3D, cabina propia en primera persona, mandos que se mueven y
  tren animado (L3 mantenido, o solo en estacionario).
- Ocho pinturas elegibles en el hangar y utilizables en misión; armas XMA4, XAGM y UGBL visibles en el hangar.
- Despegue vertical y normal probados en pista. Motor con sonido propio sintetizado (falta juzgarlo de oído).
- Instalado `4C6290E5E738`; setup y zip nuevos, sin Project Wingman.

## 14/12/2026, 04:15 — Traspaso registrado

- `documentos/TRASPASO.md`: todo el estado del port en un solo documento (qué es, carpetas, repos y GitHub,
  reglas del usuario, comandos, qué funciona, lo último y el plan) para seguir desde otra cuenta. Copia de la
  memoria de Claude en `documentos/memoria-claude/`. `AGENTS.md` manda leerlo primero.

## 14/12/2026 (noche) — Harrier propio jugable y Blender

- Arreglado el cierre al arrancar con el mod de aviones: los textos propios del Harrier quedaban en memoria por
  debajo del bloque de textos del juego. Ahora van siempre por encima. Instalado `8FEE81F4B561`.
- El Harrier propio (sin archivos de Project Wingman) se elige en el hangar y vuela con sus armas, con la densidad
  original del modelo; tres pinturas propias con el diseño de los skins de PW y las estadísticas de PW.
- Las pruebas saltan la intro y van directo a «Pulsa Start».
- Blender instalado: vistas renderizadas del avión para revisar el modelo. Falta la cabina propia, los detalles
  exteriores, las pruebas de VTOL y el setup nuevo.

## 14/12/2026 (tarde) — Harrier propio, sin Project Wingman; iconos de botones en el launcher

- El Harrier pasa a ser un mod independiente: modelo propio generado por código con medidas del AV-8B (silueta a un
  10 % de la referencia). Project Wingman solo como referencia visual; ya no aparece en el launcher ni en el setup.
- Quitada la opción «Fin (End) cierra el juego» del port y del launcher.
- El launcher elige los iconos de botones (Automático, Xbox 360, Xbox Series, PlayStation, Switch) y los guarda en la
  configuración del port, igual que el menú F4. Instalado `11D7CE8C3012`.

## 14/12/2026 — Harrier: código propio, VTOL y llamas; cabina en curso

- El mod del Harrier ya no depende de programas externos: lectores propios del pak, las mallas, las texturas y el
  sonido de Project Wingman.
- Preparado para el setup: `aviones.pak` se genera en el PC del jugador desde su ISO y su copia de Project Wingman;
  sin ella, el juego se instala sin Harrier. Los recursos de PW no se distribuyen.
- Cuatro llamas leves en las toberas, VTOL sin «STALL» y con toberas que giran; parámetros derivados del F-16C.
  Compilado y comprobado en parte en vuelo; **sin instalar**. Falta probar el despegue desde la pista.
- Cabina: montada la de Project Wingman (panel, MFD, asiento y cúpula, atlas propio de 4096) y quitado el prisma
  negro de la vista de cabina (el hijo 16 lleva solo las alas). Vista en vuelo; sin instalar.
- Setup y zip rehechos (14/12): llevan la estabilidad del F-2A y el CFA-44, el menú F4 nuevo y el paso que crea el
  Harrier si el jugador tiene Project Wingman. Comprobado: el juego compila desde el setup (981 s, código 0).

## 13/12/2026 — Iconos de botones según el mando y mod de estabilidad terminado

- Noche (sonido): el Harrier suena con el motor y el postquemador de Project Wingman (PW no tiene uno propio del
  Harrier: es el motor común de sus aviones), metidos en el banco de sonidos del avión dentro de `aviones.pak`.

- Noche (selector): el Harrier tiene 3 especiales (XMA4, XAGM y bombas UGB) y lleva 2: en el hangar se eligen
  dos seguidas y en vuelo L3 abre un selector en el que la cruceta cambia de arma, cada una con su munición.
  Instalado `055C6DA63C63`. Pendiente: llamas en las 4 toberas y la descripción larga del hangar.

- Noche (final): el Harrier aparece como «AV-8B Harrier II» en la lista del hangar y en STANDBY, con sus especiales
  (los del F-2A) en lugar de «----»; vidrio de la cabina transparente como en los demás aviones y texturas a 2048.
  Diagnósticos quitados. `vuelo-avion.ps1` admite `-FueraDePantalla` y `-Escala` para capturas sin mostrar la
  ventana. Instalado `048F573F16C7`.

- Noche: mod «Aviones adicionales» con el Harrier (AV-8) de Project Wingman en el hueco del F-2A: modelo, pinturas
  y estadísticas de PW, estabilidad de alta G del F-2A. Pintura predeterminada nueva «Garuda 1» (gris azulado del
  F-2A) y texturas remasterizadas (bordes rellenos, reducción nítida, brillo y oclusión calibrados con AC6).
  Modo VTOL: LT a fondo + L3 (o H) lo activa; RT/LT suben y bajan, el stick lo mueve y LB/RB giran, con el avión
  nivelado. Comprobado en la misión 01 (estacionario, movimiento, giro y salida). Falta el despegue vertical desde
  la pista: en esa fase el juego no ejecuta el modelo de vuelo.
  Más tarde: pintura Garuda 1 sin las tomas de aire quemadas en blanco. El usuario pidió agregarlo como avión
  nuevo (no en lugar del F-2A), llama en sus 4 toberas, datos del Harrier real/PW, superficies y tren animados,
  armas por pilón y texturas finales: estudiados el esqueleto de AC6 (bisagras en las animaciones) y las piezas
  separables del glTF de PW; plan y hallazgos en PENDIENTES.

- Noche: estudio para portar el Harrier (AV8) de Project Wingman: sus paquetes no están cifrados ni comprimidos;
  los aviones de AC6 son mallas NDXR con texturas NTXR. Falta elegir la herramienta para leer la malla de UE4.

- Noche: mod de estabilidad reforzado. El F-2A y el CFA-44 pierden ahora ~33 % de velocidad en un giro de alta G
  (antes 51 %), sin entrar en pérdida. Prueba nueva en la misión 01: acelerar, girar y estabilizar con el piloto
  automático del juego. Instalado `01F7FF827849`.

- Noche: el menú F4 se rehízo con el aspecto de los menús del juego (fondo azul a pantalla completa, ruta,
  secciones con casillas de aspa, descripción abajo y botones del mando abajo a la derecha). Comprobado con capturas
  de la ventana real (`capturas-menu/`). Instalado `B95CF046CD33`.

- Tarde: iconos rehechos en HD (240 px, relieve, brillo, sombra), al tamaño de los originales. El juego no tiene
  texturas de LB/RB/START. El aviso «BACK · Opciones del port» ahora usa el icono del mando y la tipografía y
  colores del juego, sin recuadro. Propuesto rehacer el menú F4 con el estilo de AC6 (falta que el usuario elija).
  Instalado `646FA92BB648`.

- Iconos de PlayStation, Xbox Series y Nintendo Switch. Se dibujaron desde cero con formas simples
  (`herramientas/glifos/dibujar-glifos.py`) y reemplazan los botones A/B/X/Y/BACK del juego.
  - El SDK detecta la familia del último mando usado.
  - Nueva opción «Iconos de botones» en CONTROLES › MANDO: automático, Xbox 360 originales, Xbox Series,
    PlayStation o Switch. Al cambiarla, los iconos cambian al momento.
  - Probado en los menús con PlayStation (✕ OK / ○ CANCEL) y con Switch.
- Mod `ac6_flight_stability` terminado: actúa sobre el estado real de velocidad del modelo de vuelo ([1312..1320]).
  - En un tirón de 5 s, el F-2A pasa de −67 % a −52 % y el CFA-44 de −70 % a −51 %, casi sin tiempo en el límite
    de ángulo de ataque.
  - Es lo mismo que pierde el F-15E (−51 %).
- Instalado en `E:/AC6/Garuda-Vulkan/juego` (`EE6A4A72CECE`), con la carpeta `glifos`.

## 13/12/2026 — Presentación remasterizada, tren sincronizado, motor adaptado al equipo

- Vídeos del disco sin «ondas» (interpolación a 60 FPS apagada) y con remaster propio sin bandas ni bloques.
- Subtítulos de la escena del tren (misión 2) a ±0,1 s de la voz también tras la carga inicial.
- Reservas de VRAM/RAM, caché de texturas e hilos según el equipo; Reflex boost solo si la GPU limita. 60 FPS
  estables en FREE MISSION. Arreglado un cuelgue al cerrar. Instalado `8A48730E432A` (el setup del 12/12 no lo lleva).

## 12/12/2026 (noche) — Pantalla de preparación al iniciar

- Antes de arrancar el juego, en su propia ventana (pantalla completa si está así), una pantalla negra con dos barras:
  «Shaders y pipelines de tu tarjeta gráfica» (crea todos los guardados con todos los núcleos y guarda la caché del
  controlador) y «Texturas y datos del juego» (lee a toda velocidad los archivos del port, las texturas HD y los
  bloques de la ISO que el juego lee al empezar). Sale la primera vez, con un exe nuevo o al cambiar de tarjeta o
  controlador (`cache/preparado.txt`); si la ISO o el juego están en un disco mecánico, la parte del disco sale en
  cada inicio. Esc / B: empezar ya. Cvar `ac6_startup_prep` (0 nunca, 1 automático, 2 siempre).
- Probado con ventana: 1292 pipelines y 1288 MB en 17,9 s (ISO en el disco mecánico E:), y el juego arranca bien
  después. Setup y zip rehechos.

## 12/12/2026 (noche) — Compilador e instalador más rápidos

- El launcher y el setup extraen en paralelo (`Unzip.cs`); el launcher ya no comprueba el Python del kit y la
  semilla de CMake cubre 15 comprobaciones más. Compilación completa: 383 s -> 269 s. Licencia de DXC junto al juego. El registro de
  compilación marca ahora el tiempo de cada fase.

## 12/12/2026 (noche) — Estabilidad y precarga más liviana

- Revisión de estabilidad sin abrir el juego: `WarmModules` ya no lee páginas protegidas; una captura de vídeo
  ya no puede usar la cola de la composición mientras el juego se cierra; el informe de cuadros lentos ya no
  duerme 20 ms el hilo de render la primera vez.
- Precargas en segundo plano (disco, texturas HD, shaders y pipelines) con EcoQoS de Windows 11 (núcleos
  eficientes y frecuencia baja). Los hilos de pipelines ya no recorren su lista de hasta 20 000 claves cada 2 s
  si no llegó un shader nuevo. Sin probar en el juego.

## 12/12/2026 (tarde) — Cinemáticas siguen la voz del juego; perfil por equipo

- Las cinemáticas y sus subtítulos siguen el sonido que entrega el juego, no el de la tarjeta: los cortes de
  audio ya no adelantan la escena respecto de la voz. Falta confirmarlo a oído en las misiones 1 y 2.
- El launcher vuelve a elegir el perfil gráfico si cambia el equipo (huella `ac6_pc_hardware`).
- La precarga del disco se pausa en vuelo y en cinemáticas. Instalado `9257AFBF85F4` sin abrir el juego.

## 12/12/2026 — Tirones en vuelo y sincronía de cinemáticas

- Los tirones de 60-400 ms en vuelo eran el driver reservando memoria (`vkAllocateMemory`) para render targets,
  resolves y búferes de vértices nuevos. Ahora salen de memoria reservada al arrancar (512 + 128 MB). Ventanas
  con tirones en vuelo: m6 de 10 a 1, m7 de 8 a 2, m11-m15 0 en vuelo estable. Commit `eaca9c2f`, instalado
  `80D642594329`.
- Cinemáticas: tras un tirón la línea de tiempo recupera lo que avanzó el sonido, y los subtítulos no se
  quedan atrás de la voz (`c14f2714`). Falta confirmarlo a oído en la misión 1 y el tren de la misión 2.

## 11/12/2026 — Limpieza y launcher en cada instalación

- `limpiar.ps1 -Borrar`: 1,6 GB fuera (versiones viejas de respaldos, registros de antes del 10/12, `pruebas\bin`,
  notas sueltas). `instalar.ps1` rehace también el launcher: el instalado era del 02/12 y no tenía la opción HDR.

## 11/12/2026 — Cierre de la misión 1 revisado

- El cierre del 02/12 (`rex_sub_822BC250`) es un campo +52 nulo en un objeto del juego al empezar el vuelo,
  probablemente una carrera entre hilos del juego. No se reproduce en 55 pruebas de misión del 10/12; no se toca.
  Las pruebas «sin vuelo» son el guion que se acaba antes de entrar, no cuelgues.

## 10/12/2026 — Salida HDR10

- `ac6_hdr`: HDR10 (PQ, BT.2020) con brillo del blanco y del máximo, en el menú y el launcher. Sin probar en una
  pantalla HDR. Commit `3c331c46`, instalado `2B18DF9AA5C7`; setup y zip rehechos y probados.

## 10/12/2026 — Campo de visión ajustable y licencias

- FOV en misión ajustable (`ac6_fov_scale`, menú y launcher); la panorámica vuelve a arrancar en Vulkan.
  Commit `2f64cabe`, instalado `60872379A6C5`.
- Todas las licencias junto al juego y créditos de DLSS/FSR/XeSS en el launcher (`1987ccca`).
- Color del HUD: viene de los vértices o texturas, no de constantes; pendiente. HDR sin empezar.

## 10/12/2026 — Huellas de texturas en paralelo al entrar en la misión

- El cuadro largo del arranque es del juego (carga del disco, tapado por la imagen de carga). Al entrar en la
  misión, las huellas de las texturas nuevas se calculan en paralelo antes de grabar el lote (188, de 16,6 a
  10,6 ms); el lote sigue en ~58 ms por destilado, creación y subida. Commit `921a40c6`, instalado
  `993CADDAE834`; setup y zip rehechos y probados.

## 10/12/2026 — HUD nítido en el fundido de la misión, transiciones a 30 FPS explicadas, setup rehecho

- Ramas `proyecto` y `vulkan-propio` subidas a GitHub. Con FSR 3/DLSS/XeSS el HUD ya no se descarta cuando el
  juego dibuja un fundido encima tras el resolve (entrada a la misión): la capa se reabre y vale el resolve
  siguiente. Las bajadas a ~58,5 FPS en transiciones son el juego pidiendo 30 FPS (intervalo 2), como en la Xbox;
  no se cambia. Commit `04d81bfa`, instalado `23C2A4C51FF0`. Setup «Ace Combat 6 Port Setup.exe» y zip del 10/12
  rehechos y probados. Falta la release de GitHub.

## 10/12/2026 — Mejoras rápidas: registro de problemas limpio y mandos SDL

- El registro de problemas ya no recoge estadísticas ni mensajes de estado (misión 1: de ~40 mensajes distintos a 6,
  todos reales). `gamecontrollerdb.txt` de SDL_GameControllerDB (zlib) incluido junto al exe en la instalación, las
  pruebas y el launcher: 583 asignaciones cargadas (mandos que no son XInput). El setup aún no está rehecho. Los avisos
  «interfaz aparte» y «sin profundidad de la escena» no son fallos (fuera del vuelo y menús). Commit `8b78ff83`,
  instalado `19618D515F30`.

## 09/12/2026 — Regla de pruebas reforzada

- Pruebas siempre en plano, sin mostrar ventana ni sonido; `-FueraDePantalla` solo si el usuario lo pide. Anotado en
  la memoria y en «Decisiones vigentes» de `PENDIENTES.md`.

## 09/12/2026 — Análisis de lo que le falta al port

- Revisadas 48 pruebas desde el 02/12 (`registros/problemas.csv`). Una de las veces que «se quedó en los menús»
  era en realidad un cierre por error (puntero nulo del juego en `rex_sub_822BC250`) 2 s después de empezar el
  vuelo de la misión 1. Ideas de mejora anotadas en `PENDIENTES.md` (mandos SDL, registro con menos ruido, HDR,
  FOV, color del HUD, cargas).

## 09/12/2026 — Rama proyecto subida a GitHub

- Push de `proyecto` (5e7497de..0c485a5d, 6 commits del 09/12: limpieza de PENDIENTES, mudanza desde desarrollo,
  Gracemeria, instaladores, conexiones y hook). Las dos ramas quedan iguales a GitHub.

## 09/12/2026 — Conexiones de la sesión comprobadas

- Local bien; GitHub bien (`gh` 2.106.1 con sesión de `marcoscd2203`; `vulkan-propio` igual que GitHub, `proyecto`
  4 commits por delante, sin subir); Remote Control encendido. Sesiones en la nube no disponibles (`E:\AC6` no es un
  repo git). La comprobación queda en la memoria y en un hook SessionStart (`E:\AC6\.claude\settings.local.json` →
  `herramientas/comprobar-conexiones.ps1`) para cada sesión nueva.

## 09/12/2026 — Un solo instalador: «Ace Combat 6 Port Setup.exe»

- Setup y zip rehechos desde `e83383ee` (videos a 60 FPS, reloj de cinemáticas, registro en hilo aparte):
  `Ace Combat 6 Port Setup.exe` (395 MB) y `Garuda01-20261209-portable-sin-datos.zip` (391 MB). Setup probado con
  `--prueba` (código 0). Borrados el setup del 04/12 y los zips del 02/12 y 04/12. Falta la release en GitHub.

## 09/12/2026 — AC6Recomp-desarrollo borrada

- El resumen general pasó a `AC6Recomp-vulkan/RESUMEN.md` y el respaldo de conversaciones a
  `AC6Recomp-vulkan/respaldo-conversacion` (211 archivos, 1,04 GB). `respaldar.ps1` corre desde
  `AC6Recomp-vulkan/herramientas` y copia también este archivo.
- Historial git del port D3D12 y del proyecto antiguo en `respaldos/desarrollo-proyecto-20261209.bundle` y
  `respaldos/desarrollo-source-20261209.bundle` (verificados). Los cambios sin commit quedaron en la rama
  `sin-commit-20261209`. La traducción, el `.pak` y el disco eran iguales a los de Vulkan; las texturas de
  `remaster` las regenera el compilador.
- `preparar-pc.ps1` clona ahora `marcoscd2203/Garuda01` (`proyecto` y `vulkan-propio`). Ajustados `AGENTS.md`,
  `LEEME.md`, `limpiar.ps1` y la memoria.
- Borrada también `E:\AC6\Gracemeria` (GracemeriaRecomp 1.1.2, su zip y 55 capturas de comparación). La ISO sigue
  intacta (su `ac6.iso` era un enlace duro). En `E:\AC6` quedan la ISO, `AC6Recomp-vulkan`, `Garuda-Vulkan` e
  `instaladores`.

## 09/12/2026 — PENDIENTES de Vulkan revisado

- Quitadas entradas superadas (push del 03/12, setup y versión instalada viejos, «cámara exacta pendiente») y
  corregida la decisión de vuelo en pruebas (tirones del stick, no LB+RB). Lo primero que falta: la release del
  04/12 en GitHub y el atasco ocasional de `probar.ps1 -Mision 1` en los menús. Detalles en
  `AC6Recomp-vulkan/PENDIENTES.md`.

## 04/12/2026 — Cinemáticas a 60 FPS sin tirones en Vulkan

- El registro de pruebas escribe en un hilo aparte, lo que quita el tirón periódico de 5 s. Se probaron 5 escenas
  de la galería: 60 FPS estables, peor cuadro de 17-21 ms y subtítulos en sincronía (atraso ±0,01 pasos). Solo
  quedan bajadas leves al cargar o salir de la escena. Detalles en `AC6Recomp-vulkan/PENDIENTES.md`.

## 04/12/2026 — Videos del disco a 60 FPS en Vulkan

- Instalada la compilación `4DD19DA0ACB3`. El presentador genera cuadros intermedios para los videos de 30 FPS
  por estimación de movimiento en Vulkan. La apertura entregó 60,0 FPS en 17 s con 1017 cuadros capturados.
  «Toma de conciencia» entregó 59,3 FPS en el tramo medido. La decodificación y los subtítulos siguen el tiempo
  original del video.

## 03/12/2026, 15:47 — Cinemáticas de la historia en Vulkan

- Instalada la compilación `924222AB25F3`. El secuenciador del motor recupera atrasos sin acumular deriva y se
  interpolan cámara y actores. Los subtítulos de los videos del disco siguen el cuadro decodificado. El escalado
  espacial conserva la cadencia original de esos videos. Pruebas de la primera escena de campaña y de «Toma de
  conciencia» en el visor, con subtítulos en español neutro. Detalles en `AC6Recomp-vulkan/PENDIENTES.md`.

## 03/12/2026, 15:00: setup corregido, limpieza de 9,1 GB y todo en git

- Vulkan: «Buscar en la PC» ya no pisa el estado de otra página si se cambia de página buscando; setup rehecho y
  probado. Todo en git: código `f7cb51fc` (`vulkan-propio`), proyecto `a3b842c1` y `ac2a4c34` (`proyecto`, con los
  scripts del 02/12). `limpiar.ps1` borró 9,1 GB (respaldos, registros y capturas viejos, copias de medición,
  `E:\T\sp`); mapa de carpetas en `E:\AC6\LEEME.md`. Sin push a GitHub.

## 02/12/2026, 18:30: setup «Ace Combat 6 Port Setup»

- `E:\AC6\instaladores\Ace Combat 6 Port Setup.exe` (391 MB, sin datos del juego) con todo el código del 02/12
  (`crear-setup.ps1 -Nombre`). Probado con `--prueba`. Sin publicar: la release `v2026.11.30` de GitHub quedó sin
  archivos y el código del 02/12 está sin commit. Detalle en `AC6Recomp-vulkan/PENDIENTES.md`.

## 02/12/2026, 15:30: cámara exacta para DLSS/FSR 3/XeSS, XeSS con generación de cuadros

- Vulkan: el reescalado temporal usa la cámara real de la escena (ACE_mWorldViewProj · ACE_mWorld⁻¹, validada con
  todos los draws del cuadro) en vez de estimarla: vuelo y hangar con cámara exacta en el 100 % de los cuadros, el
  hangar ya no reinicia el historial en cada cuadro, cortes de plano detectados. 60 FPS con DLSS y FSR 3.
  XeSS con generación de cuadros ya genera (antes se quedaba «pendiente» con paradas de 1-2,6 s); XeSS x3 sin
  tirones; el aviso del formato 23 ya no sale. CPU/GPU medidos (GPU 1,6 ms, renderer 3,8 ms por cuadro); el copiado
  con AVX2 no mejoró y se deshizo. Instalado E44812DEEC0A. Detalles en `AC6Recomp-vulkan/PENDIENTES.md`.

## 02/12/2026, 23:40: búsqueda de la ISO en el setup

- Vulkan: el asistente del setup empieza con el cuadro de la ISO vacío y tiene «Buscar en la PC» (todos los discos,
  por niveles, con «Detener»). Instalador `E:\AC6\instaladores\Ace Combat 6 Port Setup.exe`.

## 02/12/2026, 15:10: integración con Steam

- Vulkan: el setup (casilla) y el launcher (botón) añaden el juego a la biblioteca de Steam con su página (portada,
  cápsula, cabecera, logo e icono hechos con el arte del launcher). Probado con un Steam falso; sin probar en el real.

## 02/12/2026, 14:50: primer arranque, imagen de inicio y dependencias

- Vulkan: tras el setup solo se ve la ventana de compilación y al terminar pregunta «¿Iniciar juego ahora?» (con
  cualquier respuesta se cierra). Imagen de inicio más pequeña (40 % del ancho), centrada y nítida. El runtime de
  Visual C++ (que necesitan DXC, FidelityFX y XeSS) va ahora junto al juego, y sin Vulkan el primer arranque avisa.

## 02/12/2026, 14:20: compilador del launcher más rápido

- Vulkan: compilación completa desde cero 18 -> 10,5 min. 640 MB por proceso con llvm-mingw (antes 1,5 GB), solo el
  objetivo del juego, semilla de CMake (configurar 70-100 s -> 10 s), contenido de la ISO a la vez que la compilación
  y leído directamente de la ISO (sin copiar 2,8 GB), remasterización 486 -> 321 s. Launcher instalado. Detalles en
  `AC6Recomp-vulkan/PENDIENTES.md`.

## 02/12/2026, 09:55: shaders desde la ISO, medición de la PC al compilar, launcher y F4 sincronizados, F4 con monitor del equipo

- Vulkan: al compilar (y la primera vez), el launcher elige perfil gráfico y FPS (60/75/90/120 según los Hz del
  monitor) leyendo el hardware, sin abrir el juego (modelo calibrado con la medición real; requisitos en el README);
  lo escribe en `ac6recomp.toml` (`ac6_pc_profile`) y el launcher y el F4 lo
  marcan como «tu PC». El F4 guarda combinando con el archivo (no borra lo del launcher) y recarga si el launcher lo
  cambia; el launcher combina al guardar y se recarga solo. Página Rendimiento del F4 con carga, reloj, temperatura
  y memoria de GPU y CPU, RAM y gráficas; botones «Cerrar menú» y «Salir del juego»; textos más grandes.
  `present_sync` por defecto mailbox. Detalles en `AC6Recomp-vulkan/PENDIENTES.md`.
- Vulkan: el compilador saca de la ISO los 2803 shaders del juego (3 s con receta) y los traduce sin arrancar el
  juego (113 s la primera vez, 0,7 s después); la precarga de pipelines baja de 6-9 s a menos de 1 s. Probado de
  punta a punta con el launcher en una carpeta nueva. Instalado 28F90156C18E.

## 02/12/2026, 00:05: sin tirones en las misiones 11 y 12; fuera el aviso DeliverAPCs FEFEFEFE

- Vulkan: los tirones de 200-350 ms en vuelo de las misiones 11 y 12 ya no salen (DLSS, también con la caché de
  shaders vacía). El aviso `DeliverAPCs FEFEFEFE` venía de una XOVERLAPPED que el juego no rellena: ya no se encola
  ese APC. Instalado 7A7436A5EC12. Detalle en `AC6Recomp-vulkan/PENDIENTES.md`.

## 01/12/2026, 23:25: el parón de la misión 1 era un derribo; cierre 2 s más rápido

- Vulkan: el vuelo de las pruebas acababa a los 35 s porque el avión se estrellaba (LB+RB no nivela con el mando
  de prueba). `probar.ps1 -Autopiloto`, por defecto tirones del stick: vuela ~166 s. Al cerrar ya no se esperan
  2 s al hilo de audio bloqueado en el juego. Instalado 3060E49E09D0. Detalle en `AC6Recomp-vulkan/PENDIENTES.md`.

## 01/12/2026, 22:25: arreglado el cuelgue intermitente de los menús

- Vulkan: interbloqueo del juego en la variable de condición `rex_sub_82345CE0` (dos hilos sobre el mismo evento
  de reinicio automático; SignalObjectAndWait de Windows no es atómico como el de la consola). Sustituida por la
  misma lógica con esperas de 4 ms (`ac6_signal_wait_fix.cpp`). Antes 1 de 5 con `--vsync=false`; ahora 0 de 12 y
  misión 1 a 59,8 FPS. Instalado 3827762A3DDA. Detalle en `AC6Recomp-vulkan/PENDIENTES.md`.

## 01/12/2026, 21:20: guion de pruebas que no abre la pausa

- Vulkan: paso `^` en el guion de mando (solo antes de 3 s seguidos en vuelo); `probar.ps1 -Mision` lo usa en los
  menús y ya no pulsa A/START cuando la misión detiene el vuelo. Instalado 8F6372FD90E3 en `Garuda-Vulkan/juego`.
  Detalle en `AC6Recomp-vulkan/PENDIENTES.md`. 

## 01/12/2026, 17:25: franja negra y dientes de sierra arreglados

- Índice de las vfetch truncado con margen 0,0005 (traductor v23): ni la franja negra hasta el horizonte (instancias
  del terreno, `v / 564`) ni los dientes de sierra del mar (malla del oleaje, módulo `frac(x * rcp(40)) * 40`).
  Encontrado partiendo en mitades en vivo con piloto automático. Instalado BD9514DD7767 en `Garuda-Vulkan/juego`;
  sin commit, setup ni release nuevos. Detalle en `AC6Recomp-vulkan/PENDIENTES.md`.

## 30/11/2026, 03:15: DPI, cinemáticas sin fantasmas, herramientas en `juego\`, matriz de escaladores

- Instalado en `Garuda-Vulkan` (Garuda.exe 8BBECC7FAB4B y launcher nuevo); setup y zip rehechos y probados (sin
  subir: sin commit ni release nuevos). Matriz misión 1 (x1/x2/x3, cinco escaladores): 57,9-59,8 FPS en vuelo, sin
  cierres; x3 con XeSS 53,6. Detalle en `AC6Recomp-vulkan/PENDIENTES.md`.

## 30/11/2026: imagen de carga, acceso directo al juego y release v2026.11.30

- Launcher: al jugar se ve el arte nuevo a pantalla completa 3 s mientras abre el juego; Juego > Accesos directos >
  «Acceso directo al juego» crea «Ace Combat 6 - Garuda01 (Jugar)» (`--jugar`, mismo icono con el arte) que abre el
  juego sin el launcher. Commits feaed124 y 660a7ab9 en `vulkan-propio`; release `v2026.11.30` (setup 387 MB, zip
  382 MB). Falta ver con el juego real que recibe el foco al cerrarse la imagen. Detalle en `AC6Recomp-vulkan/PENDIENTES.md`.

## 29/11/2026, 09:45: motor D3D12 quitado del todo y release v2026.11.29.2

- Borrado todo el D3D12 del port (backend del SDK, DXBC, interoperación en presentador/swapchain/composición, edición
  D3D12 del launcher): ~154.600 líneas menos. Probado sin ventana: abre y vuela en la misión 1 (54,5 FPS). Commit
  b1a4aef3 subido a `vulkan-propio`; release `v2026.11.29.2` con el setup (386 MB) y el zip (382 MB). README con la
  descripción del port en español. Detalle en `AC6Recomp-vulkan/PENDIENTES.md`.

## 29/11/2026, 09:00: sin motor D3D12, renderer partido, instalador sin «Vulkan»

- Motor D3D12 de reserva quitado (no se compila; sin Vulkan 1.2 el juego avisa y sale): Garuda.exe 34,2 -> 31,9 MB y
  61 MB menos de DLL `_dx12`; setup 388 MB y zip 383 MB. `src/vk/ac6_vk.cpp` partido en cinco archivos
  (`ac6_vk_internal.h`). La cola ya no descarta draws en silencio. El juego no usa consultas de oclusión (probado
  con 1000 y 0). Instalador y zip sin la palabra Vulkan («Garuda01 - Ace Combat 6», `Garuda01.exe`). Instalado
  D328C0527D31; probado en vuelo (58,1 FPS) y compilando desde cero con llvm-mingw (1.323 s). Sin commit todavía.
  Detalle en `AC6Recomp-vulkan/PENDIENTES.md`.

## 29/11/2026, 00:30: release v2026.11.29, compila sin internet

- El setup y el zip llevan llvm-mingw (compilador libre): se compila y se juega sin internet ni Visual Studio ni
  bibliotecas de Microsoft. Probado desde cero (20 min) y en vuelo (58 FPS). Rama `mingw-libre` fusionada en
  `vulkan-propio`. Detalle en `AC6Recomp-vulkan/PENDIENTES.md`.

## 28/11/2026, 22:00: release v2026.11.28.2 y compilación libre en curso

- Release `v2026.11.28.2` (setup 413 MB y zip 408 MB): inglés/español en setup, launcher y juego; mods apagados por
  defecto salvo texturas HD; créditos de la campaña en Mods; icono HD; compila sin Visual Studio; arreglo de carpetas
  con espacios (probado desde cero). Commit e2b76003 en `vulkan-propio`.
- Compilar sin internet: hecho con llvm-mingw (libre) en la rama `mingw-libre` (`AC6Recomp-vulkan/Source-mingw`):
  compila desde cero sin bibliotecas de Microsoft ni descargas (1.188 s) y se juega igual (58 FPS). Falta fusionarla
  y publicarla. Detalle en `AC6Recomp-vulkan/PENDIENTES.md`.

## 28/11/2026, 13:30: primer release público

- Release `v2026.11.28` en https://github.com/marcoscd2203/Garuda01/releases: instalador (482 MB) y versión
  portátil en zip (475 MB), ambos sin datos del juego. `crear-setup.ps1 -Zip` genera los dos.

## 28/11/2026, 12:30: GitHub público como Garuda01

- Repositorio renombrado a **Garuda01** y público: https://github.com/marcoscd2203/Garuda01, rama principal
  `vulkan-propio` (código Vulkan subido con `CREDITOS.md`). Créditos también en el proyecto (`AC6Recomp-vulkan`).
- Port D3D12 retirado de GitHub: borrada `desarrollo` y `proyecto` sustituida por la del Vulkan (copia local en
  `AC6Recomp-vulkan/respaldos/github-d3d12-20261128.bundle`). Descripción del repositorio actualizada.

## 28/11/2026, 11:30: acceso directo desde el launcher

Juego > Accesos directos: botones para crear el acceso al launcher en el escritorio y en el menú Inicio.

## 28/11/2026, 11:00: disposición del launcher revisada

Ninguna opción se pisa (revisión automática `--revisar` a 4 tamaños): arreglados los desplegables de «Reasignar
botones del mando», el botón de Lossless Scaling y los botones de la carpeta de partidas. Launcher e instalador
reconstruidos.

## 28/11/2026, 10:30: sin cheats, limpieza total al compilar e instalador sin datos

Launcher sin el apartado Cheats. Al compilar desde el launcher se borra todo lo que no hace falta para jugar (`comp`,
pdb, registro, bibliotecas de Microsoft bajadas). Instalador sin datos del juego, como el de AC5:
`E:\AC6\instaladores\Garuda-Vulkan-Setup-20261128-sin-datos.exe` (`Source\packaging\ac6\setup\crear-setup.ps1`).
`AC6Recomp-vulkan/PENDIENTES.md` queda solo con el estado y lo que falta. GitHub sin subir (falta iniciar sesión).

## 28/11/2026, 09:30: launcher con compilación incremental y primer arranque desde la ISO

Instalado 8BF950CDFD49 en `Garuda-Vulkan/juego` y launcher nuevo (352 MB), commit 0790c360. El launcher conserva la
compilación (recompilar un archivo: 38 -> 10 s), genera desde la ISO lo que falte la primera vez, instala FSR 3.1
Vulkan y la generación de cuadros (antes no) y tiene 6 páginas. Constantes de shaders por bloques cambiados (hilo de
grabación: «estado» 0,86 -> 0,20 ms por cuadro). Proyecto Vulkan listo para GitHub en `AC6Recomp-vulkan` (rama
`proyecto`). Detalle en `AC6Recomp-vulkan/PENDIENTES.md`.

## 28/11/2026, 00:35: E5 terminada (el motor Vulkan ya no crea D3D12)

Instalado 233FAF239508 en `Garuda-Vulkan/juego`, commit db095cb4. Procesador de órdenes, presentador, ventana y menú
en Vulkan; `ac6_sin_d3d12=false` vuelve a poner el motor D3D12 debajo. Batería 12/12 sin errores. El plan Vulkan
(E1-E5) está completo; queda la validación amplia (misiones 1-15, otras tarjetas, pantalla completa, 120 Hz) y la
revisión de licencias antes de publicar. Detalle en `AC6Recomp-vulkan/PENDIENTES.md`.

## 27/11/2026, 11:15: E1 terminada (composición final en Vulkan)

Instalado 9001EE532C9F en `Garuda-Vulkan/juego`, commit 1f7d961c. Sin reescalador temporal, la imagen final
(gamma, bilineal/CAS/FSR 1, barras e interfaz) se compone en Vulkan y D3D12 no hace trabajo de GPU al presentar.
Instalado el Vulkan SDK 1.4.363 (capa de validación). Detalle en `AC6Recomp-vulkan/PENDIENTES.md`. Siguiente: E2.

## 27/11/2026, 09:15: E1.1 hecho (gamma del juego en Vulkan)

Instalado 7EB12AED519D en `Garuda-Vulkan/juego`, commit 5b65b84e. Detalle en `AC6Recomp-vulkan/PENDIENTES.md`.
Siguiente: E1.2.

## 27/11/2026, 07:30: fantasmas de FSR en cinemáticas y plan de E1 (versión Vulkan)

Detalle en `AC6Recomp-vulkan/PENDIENTES.md`. Instalado C02A7F520902 en `Garuda-Vulkan/juego`. `AGENTS.md` de `E:\AC6`
corregido (solo Vulkan). Esta PC no tiene Visual Studio ni git: se compila con el kit portátil y no hay commit.

## 25/11/2026, 18:40: entorno Vulkan

GPU emulada reducida, cinemáticas a 60 FPS, brillo corregido a más de 1x y comparativa con Gracemeria, instalado en
`E:/AC6/Garuda-Vulkan`. Detalle en `AC6Recomp-vulkan/PENDIENTES.md`. El port D3D12 no cambia.

## Resumen de lo abierto (revisado el 20/11/2026)

Orden de prioridad. El detalle está en las secciones por fecha de más abajo.

1. Estabilidad: crashes `exe+0x1CE7EB` y `exe+0x215DB9` (18/11, sin .pdb) y
   `rex_sub_821227A8+0x5E` (17/10). El segundo sigue a `INDIRECT RINGBUFFER: Failed to execute
   packet` (también en el registro del 30/10); probablemente es el mismo problema. Reproducir con
   pruebas largas en varias misiones con `probar.ps1 -Mision N` (los respaldos ya llevan el .pdb).
2. Pruebas: recorrer las 15 misiones con `-Mision` (rendimiento, crashes, semilla de pipelines).
3. Rendimiento: tirones aislados del juego en vuelo (uno de 59 ms y otro de 478 ms en dos
   pruebas; no son GPU ni compilación, ver `tirones.csv`); medir el hangar con la versión nueva;
   probar en pantalla los modos de `present_sync`; semilla
   de pipelines recorriendo más misiones; sin `ac6_terrain_hd` y FSR desde 1,5x; PGO + ThinLTO;
   espera a la GPU con evento; `-march=native` opcional.
4. Verificar a mano: configurador con clics reales (bordes, doble clic en la cabecera, tamaño
   guardado); contador de FPS de la capa ImGui.
5. Traducción: los 9127 textos al español neutro están hechos y el texto europeo del disco
   (`ac6_disc_text_language`) funciona; falta revisarlos en partida.
6. Hechos (revisado el 23/11): pack HD de menús y HUD (402 texturas 3x, instalado y activo) y editor de teclas en la pestaña Controles del configurador. Pack HD de aviones: texturas hechas (36 a 2x, instalado ECD358BA4BDB; el 23/11 a las 18:45 se comprobó en vuelo que no faltan texturas de aviones). Geometría HD: falta decidir (modelos hechos a mano o suavizado automático). Queda probar el editor de teclas con clics reales.
7. Renderer nativo (elegido el 22/11): fases en `documentos/PLAN-FUNCIONES.md`. Fase 0 (censo)
   hecha: las copias de profundidad son la mitad de la GPU en vuelo (15,6 → 7,8 ms sin ellas) pero
   el hangar necesita algunas. Fase 1 (22/11): `ac6_skip_overwritten_partial_width` instalado
   (−4 % GPU en vuelo, imagen igual); el resto de copias prof.→prof. son lecturas reales.
   `ac6_stencil_bits_per_surface` instalado (otro −3,5 %). Lo que queda de stencil (≈0,7 ms) es
   de la escena y necesita la fase 2/4. Fase 2: atajo resolve → textura instalado (−4,4 %).
   Ampliado al relleno de medio píxel; el resto (≈0,5 ms) se aparca por riesgo.
8. Menú F4 (rediseñado el 23/11, español e inglés): falta verlo en pantalla (las pruebas ocultas
   no presentan imágenes).
9. FSR 3.1 temporal (23/11, pedido por el usuario): hecho, instalado (22EC9E769D8B) y verificado sin
   ventana. SDK FidelityFX v1.1.4 en `thirdparty/fidelityfx-sdk` (DLL firmada de AMD, carga
   diferida). Va en el procesador de comandos (`d3d12/ac6_fsr.cpp`), no en el presentador, para
   tener entradas reales y poder probarlo oculto: jitter Halton en los draws 3D (z y clipping
   activos), profundidad copiada en los resolves de profundidad (la escena va en dos bandas), color
   antes del HUD (último resolve 1x que no es el front buffer) como máscara de composición, y
   vectores de cámara desde la profundidad. La cámara sale de c218-c221 (matriz completa por draw)
   de los draws del mundo repetidos entre cuadros: R = inv(M_actual)·M_anterior, independiente de
   la matriz de mundo; referencia = medoide de los draws con |w del origen| >= 100 (el avión propio
   está a 10-35 y queda con vector 0 por `ac6_fsr3_near_static`). Cvars: `ac6_fsr3_temporal`,
   `ac6_fsr3_output` (pruebas), `ac6_fsr3_sharpness`, `ac6_fsr3_log`. Solo actúa si la ventana es
   mayor que el render (usar escala 1x). Prueba: 60 fps a 1080p y 1440p, 43 referencias coherentes
   en vuelo. Falta verlo en movimiento en pantalla (posibles fantasmas en enemigos y misiles, que
   llevan el vector de la cámara). `probar.ps1` copia ahora las DLL junto al exe.

## 25/11/2026, 15:20: pack HD de aviones retirado

- Decisión del usuario: 35 texturas borradas (también de `E:/AC6/AC6Recomp`), receta 431 -> 397. Siguen menús y HUD.

## 25/11/2026, 15:05: traducción completada

- HUD (`ac6_hud.py`), aviso de descargas y fichas de los 15 aviones (hijo «ACC» comprimido de las entradas 346-405,
  `construir_extras` en `ac6_tr.py`). `ac6_es419.pak` de 260 MB reconstruido, 0 errores; verificado e instalado en la
  versión Vulkan. **Sin instalar en `E:/AC6/AC6Recomp`** (la definitiva es la Vulkan).

## 24/11/2026, 05:55: limpieza de espacio (sin ejecutar)

- El usuario eligió borrar 6,2 GB (capturas de pruebas, volcados, respaldos viejos, incluidos los de
  Vulkan). El borrado de Claude fue bloqueado por los permisos; está en `herramientas/limpiar.ps1`
  (sin `-Borrar` solo lista). Los respaldos de Vulkan se borran todos (14).

## 24/11/2026, 05:35: Garuda.exe restaurado y envuelto otra vez (ABIERTO)

- Se instaló la compilación limpia (garuda-pc, 8AF46EFBCBA7; comprobada limpia tras copiarla). A las
  05:33:28, sin ejecutar ninguno de los dos, `Garuda.exe` y `Configurar AC6.exe` de la instalación
  volvieron a quedar envueltos (TJprojMain.exe, VB6). Hay un proceso activo que los reescribe.
- Los exe de `Source/out/build` y `pruebas/bin` siguen limpios. Copia: `respaldos/limpio-20261124/Garuda.limpio`.
- Prueba oculta de 65 s de esa compilación: arranca y cierra con código 0 (solo menús); sigue
  `INDIRECT RINGBUFFER: Failed to execute packet`.
- Siguiente: limpiar Windows sin conexión y reinstalar ambos exe. No publicar los de la instalación.

## 24/11/2026, 05:40: el compilador omite los assets que ya existen y llega al 100 %

- Pedido del usuario: que «Compilar para esta PC» no genere lo que ya está instalado, y revisar por
  qué no llegaba al 100 %.
- `generar.py --instalado <juego>`: cada paso dice «ya está» si su resultado está en desarrollo o en
  el juego. Los datos del disco (3 GB) solo se sacan si algún paso los necesita. La remasterización
  solo trata las claves de la receta que faltan: antes, 12 texturas del volcado ajenas a la receta
  (una de `quitadas`) lanzaban Real-ESRGAN. La compilación de las 05:20 se quedó en ese paso; no
  hay registro de si se canceló o se colgó (a mano tarda 13 s). El pack no se rehace si está completo.
- Traducción: se sigue reconstruyendo si cambian los textos, ahora por huella
  (`traduccion/es-419/ac6_es419.fuentes`).
- `Builder.cs`: copia solo lo que falta o cambió; avance dentro de cada paso; `Exec` ya no espera sin
  límite a que se cierre la salida; el registro anota CANCELADA o ERROR; al terminar el texto pone
  100 % (se quedaba en el último tic, 96-98 %).
- Prueba (ventana fuera de pantalla, carpeta y partidas temporales): todo «ya está», 100 %, 1:36.
  Con todo solo en la instalación no genera nada; con una textura menos rehace solo esa, idéntica.
- Instalado `Configurar AC6.exe` (06E75DE12108). Garuda.exe no se ha cambiado.
- Aviso sin resolver: `Garuda.exe` instalado y `respaldos/version-20261123-045713/Garuda.exe` llevan
  un envoltorio ajeno (TJprojMain.exe, VB6, 138 KB). El usuario dice que analizó la PC y no hay virus.

## 24/11/2026, 01:30: contenido del juego generado desde la ISO en una PC nueva

- Pedido del usuario: que el contenido creado a partir del juego se genere en la primera
  compilación de cada PC desde la ISO, con todos los puntos y usando la traducción nativa del disco.
  También: que el configurador borre el exe anterior al terminar de compilar.
- `herramientas/contenido/generar.py --iso <iso>` hace en orden: disco (xex y DATA.TBL/PAC),
  traducción (`ac6_es419.pak` desde el inglés del disco y nuestros JSON), texturas (receta),
  remaster (Real-ESRGAN) y pack (receta de shaders y pipelines). Cada paso se salta si ya está.
  La traducción nativa del disco (textos europeos) se lee al arrancar: no se genera nada.
- Recetas (`recetas.py texturas|shaders|comprobar`): solo guardan entrada, posición y hash.
  - Texturas: 431 de 436 (las fuentes que amplía la traducción salen del pak). Las 5 que faltan
    (`c0690EBB…`, `c0B84416…`, `c359BA7F…`, `c75BCBAB…` 2048x2048 de aviones, `cEBF55B1…`) no están
    en el disco ni en el pak; parecen creadas por el juego. En otra PC quedan sin HD.
  - Shaders: 303 de 354 (los VS llevan los dwords de vfetch que parchea D3D, guardados como
    «parches»). Los 51 restantes se compilan la primera vez que se usan.
  - `comprobar`: 431 DDS iguales al volcado y 303 shaders iguales al pack instalado.
- `herramientas/preparar-pc.ps1 -Iso <iso> -Instalar`: trae `Source` (rama desarrollo) y
  FidelityFX, instala numpy/pillow/xxhash, genera, compila e instala. «Configurar AC6» hace los
  mismos pasos en su primera compilación con `game_iso`.
- Configurador (`Builder.cs`): pasos en el orden de `generar.py` y borra `Garuda.anterior.exe`
  al terminar. Instalado en `E:/AC6/AC6Recomp`.
- Repositorio del proyecto: esta carpeta es ahora la rama `proyecto` de GarudaRecomp
  (herramientas, documentos, localización, recetas, Real-ESRGAN; nada del juego).
- Traducción del usuario en el compilador (pedido de las 01:20): `generar.py` reconstruye
  `ac6_es419.pak` cuando algún archivo de `localizacion/es-419` o de `herramientas/traduccion` es
  más nuevo que el pak (antes solo lo creaba si faltaba). `textos-en.json` solo se exporta si falta,
  para no mover los ids. `compilar.ps1` tiene el paso «Traducción es-419» (0 s sin cambios; 68 s al
  reconstruir) y el configurador lo hace en su paso «Traducción» e instala el pak. Probado: el pak
  reconstruido es idéntico al instalado.

## 24/11/2026, 00:45: respaldo en GitHub (repositorio privado GarudaRecomp)

- Pedido del usuario: subir los avances a GitHub con el nombre **GarudaRecomp**.
- `https://github.com/shana2203/GarudaRecomp` (privado). Remoto `github` en los dos `Source`;
  `origin` sigue siendo el original de sal063, al que nunca se sube nada.
  - Rama `desarrollo` (principal): todo el trabajo sin commit del port D3D12 (commit cea0d97f).
    `main` local queda igual que el original.
  - Rama `vulkan-propio`: el entorno Vulkan (c779d47b).
  - FidelityFX SDK registrado como submódulo en `.gitmodules` en las dos.
- Sin contenido del juego: el `.gitignore` excluye xex, ISO, `assets/` y `generated/`. Se comprobó
  que no van pak, dds, cachés de shaders ni traducciones construidas. Solo va `Source`:
  `herramientas`, `documentos`, `localizacion` y `PENDIENTES.md` aún no están en el repositorio.
- Credenciales: los dos repositorios usan `gh auth git-credential` (configuración local). Con el
  gestor por defecto, `git push` se quedaba esperando.
- **Pedido nuevo (hecho el 24/11, ver arriba):** que el contenido creado a partir del juego no vaya en el
  repositorio y se genere en la primera compilación de cada PC desde la ISO:
  - `default.xex` y DATA.TBL/PAC con `xiso.py`;
  - `ac6_es419.pak` con `ac6_tr.py construir` (las traducciones JSON son nuestras);
  - texturas remasterizadas con Real-ESRGAN;
  - pack de pipelines.
  Las texturas hoy salen de un volcado hecho jugando (claves por contenido): hace falta una
  «receta» que lleve cada clave a su sitio en los PAC.

## 24/11/2026, 00:15: entorno Vulkan, tiling a tamaño completo y hilo de grabación

- Detalle en `E:/AC6/AC6Recomp-vulkan/PENDIENTES.md` (commit eb07634d, instalado en su `juego`,
  8FC9905130D2). Tiling tratado a 1280×720. Hilo de grabación de 9 a ~45 cuadros/s en vuelo con la
  caché de vértices por dirección final; aún descarta registros, así que la imagen sigue sin escena.
- Geometría HD: el usuario no eligió opción; queda aparcada (recomendado: no hacerla, o como mucho
  un teselado Phong experimental con umbral de ángulo).
- Decidido (24/11): se adopta el encargo «x360_renderer» adaptado (biblioteca estática, SPIR-V al
  compilar, catálogo fijo de pipelines, prueba con aserciones), pero después de llevar el hilo de
  grabación del renderer Vulkan a 60 cuadros/s sin registros descartados. Detalle en
  `AC6Recomp-vulkan/PENDIENTES.md`.

## 23/11/2026, 21:25: guardado rápido y reintento rápido (instalado C3B5748F8B4A)

- Pedido: «guardar estados como guardado rápido». Un estado guardado de emulador no es viable en un
  port recompilado (hilos y pilas nativos, estado de D3D12 y audio en el PC). Decidido por el usuario:
  ranuras de guardado + reintento rápido, cada uno con su casilla.
- `src/ac6_quick.cpp`:
  - F5 (`ac6_quick_slots`): copia `<perfil>/4E4D07D1` de la carpeta de partidas en
    `ranuras-rapidas/<fecha>`.
  - F9 (`ac6_quick_slots`): restaura la última ranura (no en vuelo) y antes guarda lo actual en
    `<fecha>-antes-de-cargar`; el juego la lee al cargar desde la pantalla de título. Se conservan
    `ac6_quick_slots_max` (10).
  - F7 (`ac6_quick_retry`, solo en vuelo): secuencia de mando START, ABAJO, ABAJO, A, IZQUIERDA, A
    (pausa → RETRY → YES; la confirmación empieza en NO). Se inyecta tras el sondeo del mando
    (`ac6_kbm_input.cpp`), también sin mando.
  - Aviso en pantalla de 4 s (dibujado por el menú F4). `ac6_quick_action` (save/load/retry) para
    las pruebas con `ac6_cvar_script`.
- Opciones: menú F4 > Juego > Guardado rápido, y Configurar AC6 > Juego > Guardado rápido.
- Prueba `registros/prueba-20261123-211657`: ranura guardada a los 30 s, restaurada a los 60 s y
  misión reiniciada a los 128 s (despegue de nuevo a los 134 s). Cierre con código 0.
- Falta: probar las teclas reales en pantalla y cargar una ranura desde el título en una partida.
  Si el usuario cambió el menú de pausa (cursor en otra opción), F7 depende de que empiece en
  RETURN TO GAME.

## 23/11/2026, 21:20: pack de shaders y pipelines (instalado FA1B048E0269)

- Pedido: que los pipelines no haya que volver a grabarlos jugando y que el pack vaya con el port.
- `herramientas/pack_pipelines.py`: unión por hash de varias cachés (.xsh: registros variables;
  .xpso: 72 bytes). Pack persistente en `AC6Recomp-desarrollo/pack-pipelines` (fuera de `out`):
  solo crece. `compilar.ps1` lo fusiona en cada compilación con `pruebas/bin`, la instalación
  `AC6Recomp/cache` y las pruebas del entorno Vulkan, y lo copia como `cache-seed`.
  Hoy: 354 shaders y 551 pipelines (la semilla anterior tenía 449).
- El juego ya no sustituye la caché: añade los registros del pack que le faltan (si no hay caché
  o es de otro formato, copia el pack entero). Probado en la instalación: 520 → 551 pipelines.
- Va con el port: `instalar.ps1` y `publicar_version.ps1` copian `cache-seed` junto a Garuda.exe y
  Configurar AC6.exe; el compilador por PC lo precarga tras instalar.

## 23/11/2026, 20:55: precargador de shaders y pipelines (instalado FA2AB29AB3EF)

- `--ac6_precache_only=true` (`rex_app.cpp`): copia la semilla, crea todos los shaders y pipelines
  de la caché (bloqueante) y termina el proceso. Se termina con TerminateProcess porque cerrar el
  título recién arrancado corrompía el heap (0xC0000374); en este modo no se escribe nada.
  Instalado: 5,5 s, código 0.
- La semilla (`cache-seed`) ahora sustituye a la caché del usuario cuando es más grande; antes
  no se copiaba si ya había caché. Si la del usuario es mayor, se conserva.
- Compilador por PC (`Builder.cs`): tras instalar, paso «Precargando shaders y pipelines» (oculto,
  sin sonido, máximo 3 min; si falla solo avisa). `Configurar AC6.exe` recompilado.
- Semilla ampliada con las 15 misiones (todas volaron a 59,5-59,9 FPS): pipelines 30 972 → 32 340
  bytes; ya estaba casi completa. Arranque en frío: 282 shaders y 430 pipelines en ~55 ms.
- Entorno Vulkan: paso 11 hecho (ver su PENDIENTES; commit 09223e88).

## 23/11/2026, 18:50: pack HD de aviones revisado en vuelo

- `probar.ps1` borraba al terminar la carpeta temporal con las capturas y el volcado. Ahora copia
  `capturas` a `registros/prueba-*` y el volcado a `remaster/volcado-vuelo`.
- Volcado en vuelo de las misiones 1 a 3 (846 texturas): 223 ya tienen versión HD y 173 con mips
  no la tienen, pero son todas de ciudad (edificios, calles, terreno y agua), ninguna de aviones.
  Lista en `remaster/candidatas-vuelo.txt`, por si se quiere un pack HD de escenarios.
- Geometría: no se puede generar automáticamente con calidad. Opciones: modelos hechos a mano con un
  cargador propio, o suavizado por teselado (deforma las aristas vivas). Pendiente de que el usuario decida.

## 23/11/2026, 16:55: entorno Vulkan, pasos 8-10 cerrados

- Detalle en `E:/AC6/AC6Recomp-vulkan/PENDIENTES.md` (commit c3e16c8d, instalado en su `juego`,
  C9C566B13600). 2787 de 2787 shaders traducidos a SPIR-V; vuelo de la misión 1 a 58,9 FPS con la capa.
- En cola, por orden del usuario: pack HD de aviones y precargador de shaders y pipelines.

## 23/11/2026, 16:45: entorno Vulkan, pasos 5-7 hechos y 8-10 en curso (sesión cortada)

- Detalle en `E:/AC6/AC6Recomp-vulkan/PENDIENTES.md` (commit 5f1b4161, sin instalar en `juego`).
  Este port D3D12 no cambia. La ruta `-Mision 1` llega a volar ~1 de cada 2 veces con cualquier
  exe: repetir la prueba antes de culpar al código.

## 23/11/2026, 15:15: arreglo del cierre portado desde el entorno Vulkan

- Aplicado el parche del SDK (`gpu_progress::stopping`, `KernelState::title_terminating()`, VSync y CP
  sin trabajo durante el cierre; 6 archivos de `thirdparty/rexglue-sdk`). Compilado y probado: 2 cierres
  de 44 s y 2 de misión 1 con código 0 (antes fallaban casi siempre). Vuelo 54 FPS de media.
- Instalado en `E:\AC6\AC6Recomp` (Garuda.exe 828CA015ABD6).
- Pendiente: ver si el crash `exe+0x215DB9` tras «INDIRECT RINGBUFFER: Failed to execute packet»
  vuelve a salir; en estas pruebas el fallo del anillo solo aparece ya durante el cierre y se ignora.

## 23/11/2026, 14:40: causa del fallo al cerrar hallada (en el entorno Vulkan)

- En `AC6Recomp-vulkan` se halló y arregló el fallo al cerrar: `TerminateTitle` mata hilos dormidos en
  `WaitOnAddress` (nuestro `gpu_progress`) y el siguiente `WakeByAddressAll` falla en ntdll. Arreglo en
  el SDK de allí (commit `ef930aa7`, rama `vulkan-propio`): `gpu_progress::stopping`,
  `KernelState::title_terminating()`, VSync y CP sin trabajo durante el cierre. 4 de 4 cierres limpios.
- **Pendiente aquí:** portar ese arreglo a este port D3D12 (sus pruebas también fallan al cerrar,
  p. ej. `registros/prueba-20261123-133605`) y comprobar si es también el crash `exe+0x215DB9` tras
  «INDIRECT RINGBUFFER: Failed to execute packet» (punto 1 del resumen).
- El entorno Vulkan ya integra plume y XenosRecomp (MIT) como base del renderer propio.

## 23/11/2026, 14:10: renderer propio pasa a Vulkan, en un entorno aparte

- **Decisión (usuario):** el renderer por superficie (4c.2) se hace en Vulkan, como capa propia
  (`ac6::vk`), en `E:\AC6\AC6Recomp-vulkan` (rama git local `vulkan-propio`; instala en
  `E:\AC6\AC6Recomp-vulkan\juego`). Este port D3D12 y `E:\AC6\AC6Recomp` no cambian.
- Plan y estado allí: `documentos/PLAN-VULKAN.md` y `PENDIENTES.md`. Hechos V0 (el backend Vulkan del
  SDK compila y llega al vuelo) y V1 (imágenes reales por superficie, borrados del juego, modelo de
  copias: ~31 por cuadro en vuelo).

## 23/11/2026, 13:45: parpadeo de FSR 3.1 en menús arreglado; 4c.2, paso 2 (estudio)

- **Parpadeo de FSR 3.1 en menús (arreglado):** en menús y hangar no hay profundidad válida, así que FSR se reinicia en cada cuadro. Aun así la escena seguía desplazándose con el jitter subpíxel, y sin historial eso se veía como parpadeo.
  - Ahora el jitter solo sigue tras un cuadro acumulado sin reinicio (`ac6_fsr.cpp`).
  - Comprobado (`registros/prueba-20261123-133605`): jitter 0 en menús; en vuelo jitter activo y 0 reinicios.
- **4c.2, paso 2 (estudio):** casi todas las transferencias de profundidad vienen del borrado a 4x MSAA que el juego hace antes de dibujar a 1x o 2x. Solo una por cuadro lleva datos. Detalle en `documentos/PLAN-FUNCIONES.md`.
  - Se intentó convertirlas en borrados dentro de la caché del SDK, leyendo el valor de los vértices: no es fiable, así que se retiró sin cambiar nada.
  - **Decisión:** el renderer por superficie tomará el valor del borrado del gancho de Clear del juego.
- **Instalado:** Garuda.exe 11E13B2C594D.

## 23/11/2026, 08:15: fase 4c.2, paso 1 (modelo de superficies por D3DSurface)

- **Hecho:** `src/ac6_native_surfaces.cpp`, con la cvar de prueba `ac6_native_shadow`, apagada. Lleva una imagen por clave de D3DSurface y decide qué copias entre superficies hacen falta. Lo he hallado y medido; detalle en `documentos/PLAN-FUNCIONES.md` («Fase 4c.2, paso 1»).
  - **Hallado:** en D3DSurface, +0x24 guarda el alto y el ancho y +0x2C el tamaño en EDRAM.
  - **Medido en vuelo a 2x:** unas 31 copias por cuadro, de ellas solo 1 de Z a Z. El camino por EDRAM hace unas 20.
- **Decisión:** seguir con 4c.2 tal como está planeado, porque el modelo confirma que quita las transferencias de profundidad caras.
- **Siguiente (paso 2):** recursos D3D12 por imagen y dibujo en sombra del título y los menús 2D. Después, comparar los resolves con los del camino por EDRAM.
- **Instalado:** Garuda.exe 275E30214165. Con la cvar apagada no cambia nada.

## Fase 1: base (18/11/2026)

- Hecho: clon de AC6_recomp (`09144bb0`) con el SDK en `Source`.
- Hecho: `xiso.py` (lector XDVDFS propio; no hace falta descargar extract-xiso).
- Hecho: `compilar.ps1`, `instalar.ps1`, `probar.ps1`, LEEME, créditos.
- Hecho: compilación limpia en unos 4 min (configurar 64 s, codegen 117 s, compilar 67 s);
  `ac6recomp.exe` de 30,9 MB instalado en `E:\AC6\AC6Recomp` con tu configuración anterior
  (2x, pantalla completa) más `game_iso` y `dlc_dir`.
- Hecho: prueba de 60 s (`registros\prueba-20261118-152659.log`): monta la ISO, carga
  `default.xex`, D3D12 en la RTX 3070 Ti, lanza el módulo y compila shaders; sin crash.
  0,73 GB de RAM y 1,2 núcleos. Sin comprobar a ojo que llegue al menú (la prueba no mira la imagen).
- Nota: el SDK avisa de que falta `gamecontrollerdb.txt` (SDL); los mandos XInput funcionan igual.

## Fase 2: herramientas como en Blaze (18/11/2026)

- Hecho: `ac6_autotest.cpp` (propio): `ac6_pad_script`, `ac6_perf_log` y detección de vuelo.
  Mando virtual si no hay ninguno conectado.
- Hecho: `probar.ps1 -Ruta/-Guion/-Rendimiento/-HastaVuelo/-Escala/-Partidas`, `rutas.txt`.
- Hecho: la ruta `mision1` llega al vuelo en unos 87 s desde una partida nueva
  (`registros\prueba-20261118-153244.log`). Sin comprobar con una imagen que sea la misión 1
  y no la demo del título; hace falta una captura, y la ventana minimizada no dibuja.
- Hecho: `publicar_version.ps1` (compilar, prueba de 45 s, respaldo zip, instalar, zip en el
  Escritorio, respaldar) y `respaldar.ps1` (conversación, PENDIENTES y memoria en
  `respaldo-conversacion\`).
- Aprendido: `OnFrameBoundary` se dispara unas 2 veces por imagen (120/s con el monitor a
  60 Hz). Los FPS salen de `ac6::GetFrameStats()`, el contador del F3.
- Hecho (18/11, tarde): capturas de imagen en las pruebas (`ac6_screenshot_dir`).
- Pendiente: PGO o `-march=native` opcional (el preset ya usa x86-64-v3).

## Fase 3: lanzadores (18/11/2026)

- Hecho: `Configurar AC6.exe` y `Jugar.exe` (este último retirado el 20/11; el juego es ahora
  `Garuda.exe`, antes `ac6recomp.exe`) (`Source\packaging\ac6\config`: Config.cs propio,
  Theme.cs de Blaze; `build-config.ps1`; `publicar_version.ps1` los compila e instala).
  Editan `ac6recomp.toml` línea a línea (conservan lo desconocido; TOML validado) y la sección
  [mouse] de `ac6_input.toml`.
  - Juego: ISO, DLC, carpeta de partidas (solo se muestra y abre), idioma, modo rendimiento,
    espera a la GPU, marca de versión.
  - Gráficos (equivalentes a los de Blaze): resolución interna 1x–4x o X/Y personalizada,
    filtro de escalado (bilineal / AMD CAS / AMD FSR 1.0) con nitidez, tramado, anisotrópico,
    terreno HD, efectos a resolución completa, arreglo de parpadeo, 6 correcciones gráficas.
  - Pantalla: ventana/pantalla completa y tamaño, ultrapanorámico (y cinemáticas), barras,
    desbloqueo de FPS y objetivo, ritmo de menús/cinemáticas, VSync, VRR/tearing, cuadros en
    cola, ocultar puntero.
  - Controles: teclado y ratón, mando virtual, sensibilidad, invertir ejes, editar teclas.
  - Audio y mods: silenciar, texturas de reemplazo, carpeta de mods.
  - Verificado: `--roundtrip` sobre una copia del toml (conserva 2x, pantalla completa, ISO, DLC)
    y `--config-preview` (capturas de las 5 páginas). Sin probar con clics ni Jugar.exe abriendo
    el juego.
- No existen en AC6 (sin equivalente en el runtime): FXAA, brillo/contraste/gamma/saturación
  (el juego tiene su propio brillo), desentrelazado, HUD 16:9 por bloques, remasterizado de menús.
- Hecho (20/11): imagen de cabecera (fondo 4K) e iconos propios.
- Hecho: editor de teclas en la pestaña Controles (dos teclas por acción, captura de tecla, ratón o rueda, y «Teclas por defecto»);
  "Español (sin probar)" en idioma: comprobar si el disco USA trae el español.

## Fase 4: pack HD

- `ac6_texture_overrides` + `docs/TEXTURE_SWAP_MODDING_GUIDE.txt`: volcar texturas y
  escalarlas con Real-ESRGAN (`texture_pack.py` de Blaze), empezando por menús y HUD.

### Remasterización de menús a 4K (22/11/2026, instalada)

Estado: 402 texturas remasterizadas, probadas en juego a escala 3 en español (arranque,
logos, título, datos, informe, hangar y despegue) sin fallos, e instaladas en
`E:\AC6\AC6Recomp\remaster`. Pendiente: medir tirones al cargar las texturas grandes y
recorrer opciones, galería y extras (el guion automático de menús se desvía en «Datos de juego»).
- Subcarpeta `remaster\es-419`: reemplazos con texto en español, solo con la traducción propia
  activa y con prioridad sobre los generales. Ahí va el aviso ESRB (es una imagen, no texto del
  juego), pintado a 3x con `herramientas\remaster\aviso_esrb.py`: «Aviso de la ESRB: La
  experiencia de juego puede cambiar en línea.» (la frase oficial completa no cabe).
- Detección de foto: también por degradados suaves (>25 % de píxeles con gradiente 0,5-6),
  para que los cielos no queden como manchas con el modelo de dibujos.

Pedido: menús desde la pantalla de inicio hasta los briefings en alta resolución, integrado
en el port. Decisiones:
- Texturas identificadas por **contenido**, no por dirección: `UpdateTextureContentKey`
  (`d3d12/texture_cache.cpp`) calcula XXH3 de los bytes del juego (nivel base + mips) y la
  clave `c<hash>_<ancho>x<alto>_m<mips>_f<formato>`. Se salta lo que pinta la GPU (render a
  textura) y lo escalado por resolución.
- El reemplazo puede ser N veces más grande (mismo formato y mips): `ApplyRemasterTexture`
  crea el recurso del host a ese tamaño (`SetTextureHostScale`); el recurso y los descriptores
  viejos se sueltan al acabar su envío y se piden de nuevo los enlaces. Los shaders muestrean
  con coordenadas normalizadas, así que no hay que tocar nada más. Si el contenido cambia y ya
  no hay reemplazo, vuelve al tamaño original.
- cvars `ac6_remaster` (por defecto sí; casilla «Menús remasterizados» en Gráficos del
  configurador), `ac6_remaster_dir` (`remaster` junto al exe) y `ac6_remaster_dump` (volcado
  solo por clave de contenido). El índice de la carpeta se lee una vez; cada DDS se carga al
  primer uso y queda en memoria.
- Volcado: `--ac6_texture_swaps_enabled=true --ac6_texture_swaps_dump_enabled=true
  --ac6_remaster_dump=true --ac6_performance_mode=false` (el modo rendimiento apaga el
  volcado en cada cuadro). Recorridos en inglés y en español: misión libre hasta el briefing,
  campaña hasta el hangar, y opciones/datos/créditos/galería.
- `herramientas\remaster\remasterizar.py`: decodifica BC1/2/3, RGBA8, BGRA8, R8, A8, R8G8;
  color y alfa por separado con Real-ESRGAN (`realesrgan-x4plus` para fotos y mapas,
  `-anime` para interfaz, texto y alfa), Lanczos de 4x a 3x y vuelta al mismo formato
  (codificador BC propio con numpy). Solo texturas sin mips (las de modelos 3D llevan mips).
  Real-ESRGAN ncnn-vulkan v0.2.5.0 (oficial, aprobado por el usuario) en
  `herramientas\remaster\realesrgan`.
- `instalar.ps1` copia `remaster\texturas\*.dds` a `AC6Recomp\remaster` (no van en el zip:
  son datos del juego, como la traducción).
- Exclusiones en `remasterizar.py`: claves de `remaster\en-vuelo.txt` (texturas usadas en vuelo:
  terreno, árboles, HUD; se anotan con `--ac6_remaster_flight_list` en misión 1 y campaña),
  planos de vídeo R8, mapas de normales y «memoria sin cargar» (residuo de croma frente a una
  mediana 3x3 > 10: texturas creadas antes de que llegue su contenido). Las fotos (relieve,
  mapas) usan el modelo general mezclado al 65 % con un Lanczos del original, que si no
  sobreafila; la detección de foto mira la densidad de detalle (gradiente) además del color.
- **Fallo encontrado en la prueba en juego (resuelto):** con la remasterización el texto salía
  deformado, el fondo animado del título negro y el logo de PROJECT ACES pegado. La causa estaba
  en el volcado: `ScheduleTextureDump` usaba `RequestReadbackBuffer`, que es un búfer único y
  compartido; varios volcados en el mismo envío se pisaban, así que cada archivo tenía la imagen
  de otra textura. Ahora cada volcado crea su propio búfer de lectura. Hubo que borrar el volcado
  y las texturas remasterizadas y volcar de nuevo. Con la carpeta vacía (motor activo, sin
  reemplazos) todo se veía bien: el cálculo de huellas no influye.
- Además, por seguridad: al cambiar el recurso de una textura la caché sube
  `srv_descriptor_generation()` y el procesador de comandos reescribe los índices de
  descriptores (las claves de SRV no cambian con el recurso y se reutilizaba el índice viejo).

## Fase 5: traducción al español

- Propia, desde el disco US (`DATA00.PAC`, `DATA01.PAC`; extractores en `Source\tools`).
  No se usa el texto de España del disco (solo como referencia de ancho de línea).

### Estado (22/11/2026)

- Formatos resueltos (`herramientas\traduccion\ac6_formatos.py`): PAC (XOR con decimales de pi +
  deflate), DATA.TBL, contenedor FHM, bloques de texto (texto como índices a un charmap por
  bloque), fuentes NFH y atlas NTXR (DXT5 en mosaico de Xbox 360). Reconstruir sin cambios da
  los mismos bytes en las 77 entradas con texto y en las 1017 fuentes.
- Los glifos que faltan (tildes, ñ, ¡, ¿) se componen con `ac6_glifos.py` (letra base + acento
  de otra letra de la misma fuente, signos invertidos, o escalado desde otro tamaño).
- **El disco de EE. UU. muestra siempre el inglés**: probado con `user_language` 3 (alemán) y 5
  (español). Por eso la traducción sustituye las variantes inglesas de cada bloque (menús: EE. UU.
  y Europa; radio: las dos inglesas; escenas y epílogo: EE. UU. y Europa), cada una traducida
  desde su propio texto. También entran los bloques que solo traen japonés e inglés.
- `ac6_tr.py exportar` saca 9127 textos únicos (465 000 caracteres; menús 2870, radio 5544,
  escenas 684, epílogo 29) a `localizacion\es-419\fuente\textos-en.json` (generado, no publicar).
  Las traducciones van en `localizacion\es-419\traduccion\*.json` (id → texto). `comprobar`
  revisa las fichas `{ffxx}` y `§`; `construir` ajusta los saltos de línea al ancho del bloque y
  crea `traduccion\es-419\ac6_es419.pak`.
- Integración en el port (`Source\src\ac6_translation.cpp` + gancho `SetXFileReadOverride` en
  `xfile.cpp` del SDK): con Español en el configurador (`user_language = 5`) se sirve la DATA.TBL
  parcheada y, en las lecturas de DATA01.PAC más allá de su final, las entradas del paquete. Si
  la DATA.TBL del disco no coincide (SHA-256), se desactiva. cvars `ac6_translation` y
  `ac6_translation_file`. El configurador muestra «Español (neutro, traducción propia)».
- Probado en juego con 12 textos de prueba (`zz-prueba.json`). CAMPAÑA, INFORME, EN ESPERA,
  ESPERA y el aviso de creación de datos salen en español, con la Ñ compuesta
  (`registros/prueba-20261122-120112`). La lista de partidas se ve revuelta un instante por la
  animación de aparición del menú; 3 s después se lee bien. El crash al cerrar del hilo de GPU
  es el ya conocido (también sale sin traducción, `-115709`).
- `instalar.ps1` copia el paquete a `AC6Recomp\traduccion\es-419`. No va en el zip de
  `publicar_version.ps1`, porque el paquete lleva entradas del disco reconstruidas (datos del
  juego). Pendiente: generar el paquete en el equipo del usuario a partir de su ISO.

### Pendiente

- Traducción completa: 9127 de 9127 textos (`menus-000` a `menus-031.json`), 0 errores;
  `construir` da `ac6_es419.pak` de 192 MB (65 entradas). Falta revisar los avisos de ancho de
  los menús de una línea (`avisos-ancho.txt`, 703 textos) y probar en juego radio, escenas y
  epílogo. Escenas/epílogo: narración en primera persona; frase recurrente «ve/váyase a bailar
  con los ángeles»; «Rey Dorado»; capitán de corbeta Pasternak; Melissa y Ludmila tratan de
  usted a Voychek.
  Gentilicio fijado: «estovakiano/a» (adjetivo), «estovacos» (apodo despectivo de *Stovies*).
  `sin-cambios.json` marca los marcadores internos (`DL_COLOUR_n`) que se dejan igual.
- Decisiones del 22/11: la fuente grande «Ace6 20» del menú no tiene sitio en su atlas para la
  Ú; si un glifo con tilde no cabe, `rebuild_text_block` lo escribe sin tilde solo en esa fuente
  (primero mayúsculas) y `construir` lo avisa. El ajuste de líneas reajusta cada párrafo por
  separado, así las fichas de pilotos conservan el encabezado de unidad. Fichas de pilotos con
  ordinales (1.er, 2.º, 1.ª). Millas en la radio pasadas a km (3/2/1 mi → 5/3/1,6 km).
  La fuente de radio «musen_US 36» de las entradas 9, 103 y 117 es un subconjunto con el atlas
  fragmentado (se perdían í, ó, á, é): si a una fuente subconjunto (le falta alguna mayúscula)
  no le caben los glifos nuevos, `_repack_font` rehace su atlas por estantes con los glifos que
  siguen en uso más los nuevos (las letras y cifras ASCII sin uso se descartan). Comprobado
  pintando el atlas y textos de la entrada 117. Las fuentes con todas las mayúsculas nunca se
  rehacen (pueden pintar nombres u otro texto dinámico); por eso «Ace6 20» sigue sin Ú.
- Prueba en juego del 22/11 (misión 1 en español): menús, briefing y radio bien. Arreglado:
  los rótulos de botones (OK/CANCEL...) van alineados a la derecha con los iconos en posición
  fija, así que cada rótulo conserva el largo del inglés («CANCEL» → «VOLVER», relleno con
  espacios); briefing: «TIME LIMIT» → «DURACIÓN», «MISSION TYPE:» → «TIPO MISIÓN:».
  El aviso «ESRB Notice...» del arranque es una imagen: se traduce con la remasterización
  (`remaster\es-419`, ver arriba).
- Repaso de anchos (22/11/2026): las barras de botones deben conservar la columna de inicio de
  cada etiqueta del inglés y no superar su largo (los iconos están en posiciones fijas);
  corregidas 19 (CANCEL siempre «VOLVER»; PLAY «VER», STOP «ALTO», AVG «MED»). Acortadas 25
  etiquetas de campos fijos (p. ej. «TIEMPO EN CAMPAÑA», que pisaba el valor en Datos de juego;
  puntuaciones como «PUNTOS»; estadísticas «TOTAL DE BLANCOS:», «*AÉREOS:»...). El resto de
  `avisos-ancho.txt` son filas de listas o frases en recuadros anchos que se ven bien.
- Neutralidad revisada con un filtro (vosotros/os, voseo, vocabulario de España y regional):
  sin casos; se cambió «acá» por «aquí» y «¡Dale al objetivo!» por «¡Acierta al objetivo!».
- `zz-prueba.json` pasó a ser `menus-000.json`: sus 12 textos solo estaban ahí (los lotes los
  saltaban por estar ya traducidos).
- La entrada 487 (18 registros en inglés y 17 en España) ya no es problema: se traduce el inglés.

### Textos europeos del disco (22/11/2026)

- **Corrección:** el disco USA sí puede mostrar los textos europeos. El índice de idioma lo fija
  la rutina regional `0x821BABB8` (solo 0 japonés o 1 inglés) en `[0x826E4E54]+0x24474`, y el
  cargador `0x821BB180` pide el bloque 2 + (índice != 0) a `0x821D1E38`. Bloques: 2 japonés,
  3 inglés EE. UU., 4 inglés Europa, 5 alemán, 6 italiano, 7 francés, 8 español de España.
  Dato tomado del análisis de GracemeriaRecomp; el código es propio, sin copiar el suyo.
- `src/ac6_backend_fixes/ac6_disc_language.cpp`: cvar `ac6_disc_text_language`
  (spanish/french/german/italian/english_eu) y `ac6_text_bundle` (diagnóstico). Envuelve
  `rex_sub_821BABB8` y `rex_sub_821D1E38` (solo cuando la llamada vuelve a `0x821BB1EC`), sin
  regenerar código.
- Probado (`registros/prueba-20261122-202631`): menús, aviso de datos, título de misión,
  briefing, HUD y radio del vuelo en español de España. Voces y vídeos en inglés.
  Sin probar: francés, alemán e italiano; GracemeriaRecomp avisa de idiomas mezclados y de
  iconos de botón encima del texto en algunos menús.
- Configurar AC6: el idioma ofrece «Español (España, texto del disco)», «Français/Deutsch/
  Italiano (texto del disco)» (guardan `user_language = 1` + `ac6_disc_text_language`); los
  valores antiguos `user_language` 3/4/6 se migran. Comprobado con `--roundtrip`.
- La traducción propia al español neutro sigue siendo la opción por defecto para el español.

## Fase 6: estabilidad y rendimiento

- Crash del 17/10: ACCESS_VIOLATION en `rex_sub_821227A8+0x5E`, puntero de juego 0x5439A274
  (`E:\Ace Combat 6\crash-20261017-045021.txt`, build `f9697c30`).
- `INDIRECT RINGBUFFER: Failed to execute packet` (registro del 30/10).
- Medir rendimiento a 2x/3x en la RTX 3070 Ti. (2x medido el 20/11: 59,5 FPS en vuelo; falta 3x.)
- Relacionados: crashes del 18/11 en la sección de pruebas (uno tras el mismo error de ringbuffer).

## Pruebas, registro de problemas y partidas (18/11/2026, tarde)

- Hecho: pruebas ocultas (`--hidden`, ventana Hidden) y sin sonido (`audio_mute`), desde
  `pruebas\bin`. Capturas de la imagen del juego cada N s (`ac6_screenshot_dir`), a PNG.
- Hecho: autopiloto del juego (LB + RB) en vuelo; comprobado en captura ("AUTO PILOT", misión 1).
- Hecho: la ruta `mision1` se atascaba en "No ACE COMBAT 6 Game Data" (cursor en NO): ahora
  pulsa IZQUIERDA antes de A y crea la partida. `headless = true` en las pruebas.
- Hecho: registro de problemas (`ac6_issue_log`): rendimiento.csv, tirones.csv, problemas.log,
  problemas-resumen.csv; historial en `registros\problemas.csv`.
- Hecho: `partidas.ps1` (respaldar/listar/restaurar/a-prueba), `-Partida`/`-GuardarPartida`.
  Partidas de prueba: `campaña` (misión 1), `descargada`.
- Hecho: save descargado (paquete STFS de consola, perfil EDF1EAC68C2CEAC0) extraído con
  `stfs.py` e instalado en `D:\Documentos\ac6recomp`: FILE 01 Tactical Training, Easy, 56:33 h,
  CLEAR 12; FILE 02 misión 04. Verificado en prueba (pantalla "Load file 01?"). Respaldo previo:
  `partidas\respaldos\partidas-20261118-161641-antes-save-descargado.zip`. Original en
  `partidas\descargadas`.
- Hecho: perfilador (`perfilar.ps1`), análisis en `documentos\OPTIMIZACION.md`.
- Hecho: caché de shaders junto al exe (`shader_cache_root`); `ac6_gpu_wait_yield` (apagado:
  −8 % CPU pero −2 % FPS).
- Resuelto (20/11, noche): a 2x el vuelo daba 54,9 FPS; ahora 59,5 FPS con el medidor por pase
  y `execute_unclipped_draw_vs_on_cpu` (ver la sección de optimización). Queda sin probar:
  sin `ac6_terrain_hd` y FSR desde 1,5x.
- Pendiente: semilla de pipelines recorriendo misiones; PGO + ThinLTO; espera a la GPU con evento.
- Pendiente: no sé cargar una misión concreta en AC6 (en AC5 era `PS2_MISSION`); por ahora,
  partidas de prueba.
- Abierto: 2 crashes de la sesión del usuario (18/11 15:49, exe de las 15:25):
  `exe+0x1CE7EB` (lectura host, a los 72 s) y `exe+0x215DB9` (puntero nulo, a los 6 s, tras
  `INDIRECT RINGBUFFER: Failed to execute packet`). Sin .pdb de esa versión: no se pueden
  traducir. En `registros\crashes-instalacion`. Desde ahora los respaldos de versión llevan el .pdb.
- Hecho (18/11, 16:40): partida base de pruebas `pruebas\partidas\misiones`, limpia desde el .rar
  (save.dat + not_20081106.dat + cabecera), marcada SOLO-LECTURA: las pruebas la copian y nunca la
  sobrescriben. Borradas `descargada` y `descargada-verificada` (mezclaban un archivo personal).
- Nota: las partidas personales (`D:\Documentos\ac6recomp`) tienen ahora el save descargado más lo
  que el usuario jugó a las 16:18–16:23 con `E:\Ace Combat 6`. No se tocan. Su partida original está
  en `partidas\respaldos\partidas-20261118-161641-antes-save-descargado.zip`.
  `partidas.ps1 restaurar` exige `-Confirmar`.
- Siguiente: probar rendimiento en varias misiones desde `-Partida misiones` (falta la ruta para
  elegir misión en el menú de campaña).
- Decidido por el usuario (18/11): su partida personal es ahora el save descargado (con lo que jugó);
  la original anterior ya no la usa. Las pruebas usan copias del save descargado (`misiones`).

## Munición del jugador (20/11/2026)

- `rex_sub_82233E18` actualiza las armas del avión. El cañón pasa por
  `rex_sub_8222C0F0` (actor +6004), los misiles por `rex_sub_8222C658`
  (+6008) y el arma especial por `rex_sub_82230DD8` (+6012). El punto de
  vigilancia en el contador confirmó el decremento del misil durante el
  disparo del jugador.
- `Source/src/ac6_ammo.cpp` identifica el avión por el puntero del jugador.
  `rex_sub_8222CF38` distingue una recarga de armamento de una reinicialización
  que conserva los contadores. Así el extra se aplica una vez por carga.
- El cañón tiene su propia opción de munición infinita y su barra en el HUD.
  En dificultad Difícil, el F-16C de la misión 1 arranca con 800 proyectiles.
- Prueba reproducible con `herramientas/probar.ps1 -Ruta municion_hard`.
  El script ejecuta el juego con ventana oculta, sin audio y con EcoQoS
  desactivado para el proceso de prueba. Las capturas se componen a partir
  de la imagen del juego y el mismo estado de la barra que usa el HUD.
- En Difícil, la prueba `133700` mantuvo el cañón en 800 con la opción
  infinita. La prueba `134011` registró 800 → 759 con la opción apagada,
  misiles 148 → 147 → 148 y XMAA 60 → 56 → 60. Los contadores 148 y 60
  corresponden a una sola aplicación del 50 % extra. El juego seguía
  abierto al terminar la prueba.
- Instalados `ac6recomp.exe`, `Configurar AC6.exe` y `Jugar.exe`.
  El SHA-256 del juego coincide con el de la prueba `134011` (prefijo
  `7517E87C2521`). Los binarios anteriores y su configuración están en
  `respaldos/version-20261118-162819`.

## Pausa, hangar y precarga de caché (20/11/2026)

- Pausa de campaña a 60 FPS desde 30 FPS. Verificada a escala 2× en
  `registros/prueba-20261120-143420`. Se puede desactivar con
  `ac6_smooth_pause = false`.
- Tienda del hangar cerca de 60 FPS una vez abierta. El tirón de entrada
  llegó a 57 ms. Se instaló la caché precalentada de las pruebas.
- `compilar.ps1` prepara `cache-seed`; `instalar.ps1` la instala, y el
  primer arranque copia los archivos faltantes y precarga los pipelines.
  Se verificaron 290 pipelines D3D12 RTV con caché vacía. Build instalado
  `7F0D129DF64B`. La cobertura depende de las escenas recorridas.
- El respaldo de Codex continúa en el mismo JSONL. Su último registro
  contiene la memoria del proyecto. Actualizarlo tras cada cambio con
  `herramientas/respaldar.ps1`.

- Fondo horizontal 4K integrado como recurso de `Configurar AC6.exe` desde
  `Source/packaging/ac6/config/fondo-config-4k.png`. Instalado en
  `E:/AC6/AC6Recomp` tras generar capturas de las siete pestañas y verificar
  la carga y el guardado sobre una copia de la configuración. Capturas en
  `registros/configurador-fondo-20261120-150329`.

- El port ahora compila e instala `Garuda.exe` con manifiesto de Windows
  `requireAdministrator`. Los lanzadores usan el nuevo nombre y pasan por
  UAC. Se conservan el TOML, la ubicación de partidas y la caché. El exe
  anterior quedó archivado. El arranque oculto se verificó con una copia
  de prueba sin elevación y el manifiesto se verificó en producción.

- Iconos de Windows incrustados e instalados con siete tamaños (16–256 px).
  `Configurar AC6.exe` usa la primera imagen y `Garuda.exe` el remaster
  cuadrado sin texto. El arranque oculto del juego se comprobó con una
  copia sin elevación. Capturas e iconos extraídos de la instalación en
  `registros/prueba-20261120-152406`.

- `Garuda.exe` vuelve a ejecutarse con permisos normales (`asInvoker`).
  Se quitaron las solicitudes de elevación de los lanzadores. El binario
  final pasó una prueba de arranque oculto desde PowerShell con permisos
  normales (`registros/prueba-20261120-154136`) y se instaló junto a
  `Configurar AC6.exe` y `Jugar.exe`.

- Retirado `Jugar.exe` de la instalación y del flujo de compilación y
  empaquetado. Se abre el juego desde `Garuda.exe` o «Guardar y jugar».
  `Garuda.pdb` sigue disponible para diagnosticar errores y perfilar la
  compilación correspondiente.

## Configurador: pestañas legibles y ventana redimensionable (20/11/2026)

- Arreglado: opciones "una encima de otra". Causa: `DarkCheckBox` hereda de CheckBox con
  `UseVisualStyleBackColor` y nunca borraba su fondo; sobre el fondo con imagen dejaba texto de
  otras filas debajo (sobre todo al hacer scroll). Ahora pinta su fondo (sólido o el del padre).
  Además: `WS_EX_COMPOSITED`, repintado diferido tras el scroll, velo oscuro detrás de las
  opciones, fondo sólido para deslizadores y casillas. Verificado en la pantalla real (125 %)
  con `--scroll-preview <dir> <raíz> --en-pantalla` antes y después del arreglo.
- Legibilidad: botones de ruta compactos y alineados; escala personalizada siempre activa
  (escribir otro valor pasa la resolución a "Personalizada").
- Ventana redimensionable: bordes y esquinas (6 px), doble clic en la cabecera maximiza,
  mínimo 820x560. Desplegables, deslizadores y rutas se estiran (tope 640/860 px); Controles y
  Mods también. Recuerda tamaño, posición y maximizado en `configurar-ventana.txt` junto al exe.
- Pruebas: `--scroll-preview <dir> <raíz> [--tamano AnchoxAlto] [--en-pantalla]` (las capturas
  `-limpio.png` sirven para la distribución; en pantalla solo si nadie usa el PC: Windows no
  deja traer al frente una ventana de fondo). Instalado el 20/11 16:04; el anterior en
  `respaldos/configurador-*`.
- Sin probar con clics reales: arrastrar bordes, doble clic en la cabecera y la restauración del
  tamaño guardado.
- Arreglado (20/11, tarde): las pestañas Juego, Gráficos, Pantalla y Munición no tenían barra de
  desplazamiento (la tabla con AutoScroll y una fila de relleno al 100 % creía que todo cabía y
  cortaba las últimas opciones). Ahora cada página va en un panel con scroll. Cheats: el divisor
  se recoloca al cambiar de tamaño (antes el editor tapaba la lista) y sus textos se ajustan al
  ancho; Mods: el texto se ajusta. Ancho mínimo 900 (a 820 se cortaban casillas largas).
  Verificado a 900x560 y 1440x830 bajando hasta el final de cada pestaña. Instalado.

## Optimización del motor a 2x y opciones nuevas (20/11/2026, noche)

- Medidor de GPU por pase propio (`ac6_gpu_profile_file`, `ac6_gpu_profile_detail`): marcas de
  tiempo D3D12 por draw, transferencia de EDRAM y resolve, con contadores de barreras.
  `probar.ps1 -PerfilGpu` deja `gpu-pases.csv`; `-ComoUsuario` copia los ajustes gráficos de la
  instalación. `herramientas/comparar_gpu.ps1` compara variantes con nvidia-smi (`exe=<ruta>`).
- Hallazgo: el coste de GPU es del emulador (≈1850 draws y ≈655 lotes de barreras por cuadro,
  transferencias de EDRAM y 88 resolves), no de los draws del juego. Los efectos a resolución
  completa no eran la causa.
- `execute_unclipped_draw_vs_on_cpu = true` por defecto (main.cpp; Xenia lo trae así): quita las
  transferencias de la EDRAM entera (2048 tiles). GPU 13,4 → 10,5 ms por cuadro en vuelo, misma
  imagen.
- `vsync` no sincroniza la imagen: decide si el procesador de comandos gira o duerme al esperar.
  Con `true`, CPU 16,1 % → 10,8 % del total con los mismos 59,5 FPS. Cambiado en el toml del
  usuario (era `false`). El configurador lo llama ahora «Esperas de la GPU emulada».
- CORREGIDO (24/11): la tabla GPU 36 % / 78 W → 35 % / 70 W no era del vuelo (muestras
  desalineadas) y no vale. La CPU 16 % → 11 % es media de toda la prueba. Objetivo de GPU del 30 %:
  no demostrado.
- Descartado por ahora: `direct_host_resolve` (−0,4 ms; el port lo apagó por un crash) y saltar
  transferencias entre modos MSAA (≈0,8 ms; riesgo de errores gráficos).
- Nuevo `present_sync`: inmediato (por defecto, lo de antes), mailbox, fifo y adaptativo.
- Contador de FPS (`show_fps`, `show_fps_corner`) en la capa ImGui. Sin comprobar a la vista:
  las pruebas ocultas no capturan la capa.
- Configurador: contador de FPS (Juego), sincronización vertical, esperas de la GPU, nota de
  generación de cuadros externa y Lossless Scaling (detecta Steam, lo abre con «Guardar y jugar»;
  opción en `configurar-opciones.txt`), «Pantalla completa sin bordes», botón «modo ligero»
  (1x + FSR 1.0, sin efectos completos) en Gráficos.
- `instalar.ps1` ya no reescribe el toml con BOM si no cambia nada.
- FSR 3 (reescalador): retomado el 22/11 a petición del usuario (punto 9 del resumen). La generación de cuadros sigue descartada.
- Pendiente: ritmo de cuadros (el 1 % más lento en vuelo es 34,6 ms: cuadros a dos vblanks),
  medir el hangar con la versión nueva, probar los modos de `present_sync` en pantalla.

## Ritmo de cuadros y ruta de misión (20/11/2026, noche)

- Ritmo de cuadros: el "1 % más lento 34,6 ms" era un efecto de la medida. `probar.ps1` tomaba el
  máximo de los p99 de cada ventana de 5 s, y la ventana en la que empieza el vuelo mezcla el final
  de la cinemática de entrada (30 FPS por diseño, `ac6_cutscene_clamp`). En vuelo estable, el p99
  es de 17,1–17,9 ms en todas las ventanas (media 17,3; 2 de 42 ventanas con algún cuadro > 25 ms).
  Pruebas `registros/prueba-20261120-225145` y `-225901` (2x, ajustes del usuario).
- `probar.ps1` ahora da también "Vuelo estable": quita cada ventana de vuelo que sigue a una sin
  vuelo (salidas de cinemática, también a mitad de misión).
- `tirones.csv` lleva más columnas: `espera_gpu_ms` (cuánto esperó el VdSwap a la GPU emulada),
  `shaders`, `pipelines_sync`, `pipelines_fondo` y `texturas` creados desde el cuadro anterior
  (contadores en `rex/graphics/stall_stats.h`, SDK). En vuelo, con la caché llena: espera 0 ms y
  ningún shader ni pipeline en los cuadros lentos, así que los tirones que quedan vienen del hilo
  del juego. Para ver cuadros dobles: `-Extra '--ac6_issue_hitch_ms=24'`.
- Ruta de misión: `probar.ps1 -Mision N [-Dificultad EASY|NORMAL|HARD|EXPERT|ACE]`. Usa la partida
  `misiones`: carga el FILE 01, CAMPAIGN > FREE MISSION, dificultad, misión (DERECHA desde la 01),
  briefing y hangar con A/START, y autopiloto en vuelo. Verificado: misión 03 en EASY (vuelo a los
  102 s) y misión 07 Selumna Peak en HARD (captura de la lista y vuelo a los 107 s,
  `registros/prueba-20261120-231538`). Los tiempos son fijos: si el arranque cambia, ajustarlos.
- Instalado `Garuda.exe` `6C937513B3BC`; el anterior en `respaldos/version-20261120-2320`.

## Caídas en hangar y vuelo, crash al cerrar (21/11/2026, madrugada)

- Crash de la sesión del usuario (20/11 22:44, `crash-20261120-224441.txt`) traducido con el .pdb
  respaldado: era al **cerrar el juego**. `ReXApp::OnDestroy` destruye el `ImGuiDrawer` y luego el
  destructor de la app destruía el diálogo de estado de AC6, que usaba el drawer ya liberado
  (`ImGui::IsAnyMouseDown`). Arreglado en `ac6recomp_app.h` (`OnShutdown` libera el diálogo).
  Verificado: con WM_CLOSE el exe anterior da 0xC0000005 y el nuevo sale con código 0.
- `probar.ps1` cierra ahora el juego de forma ordenada (WM_CLOSE; lo mata si no sale en 15 s), así
  cada prueba comprueba también el apagado. Arreglado: leía el informe de crash de la carpeta ya borrada.
- Ritmo fuera del vuelo (menús, hangar, cinemáticas): el vblank de 60 Hz lo marcaba un hilo con
  `Sleep(1)`, que redondea a la resolución del temporizador, y los cuadros salían irregulares (p99 de
  19,1–19,8 ms con una media de 60 FPS). Ahora el hilo de vblank y el limitador de vuelo usan
  `rex::thread::HighResolutionSleep` (temporizador de alta resolución de Windows): p99 de 17,9–18,5 ms
  en los mismos tramos (`registros/prueba-20261120-234645` antes, `-235200` después); el vuelo sigue
  en 17,3–17,6.
- **Las pruebas ocultas no presentan en pantalla**: `rendimiento.csv` tiene ahora las columnas
  `presentes`, `peor_presente_ms` y `presentes_lentos` (presentaciones reales del swapchain, lo que
  ve RTSS), y con la ventana oculta salen a 0. Las caídas que ve el usuario en el hangar y en la
  misión 1 pueden estar en la presentación, y eso no se puede medir sin ventana visible.
- Activado en la instalación del usuario `ac6_issue_log_dir = "E:/AC6/AC6Recomp/registro-rendimiento"`
  (se sobrescribe en cada partida). Siguiente: analizar ese registro tras una partida suya
  (hangar + misión 1). Sospecha: con monitor de 60 Hz fijo y `present_sync = "inmediato"`, el
  limitador de 60 FPS no está alineado con el refresco (tirones periódicos y línea de corte que
  se desplaza); comparar con `fifo`/`adaptativo` con datos reales.
- La configuración del usuario está ahora en escala 1x (antes 2x). RTSS está cargado (solo overlay,
  sin limitador configurado).
- Instalado `Garuda.exe` `CDCC6EF9CF95`; el anterior en `respaldos/version-20261120-2320`.

## Munición del cañón (21/11/2026)

- Nuevo `ac6_ammo_extra_gun` (porcentaje, hasta 9999 proyectiles) y barra «Cañón extra» en la pestaña
  Munición del configurador. Solo afecta a las dificultades con cañón limitado.
- Comprobado con `probar.ps1 -Mision 1 -Dificultad X -Guion '!102s-112s:A'` (dispara en vuelo) y
  `ac6_ammo_log`: NORMAL tiene el cañón infinito de serie (`gun=-1`); HARD arranca con 800 y con
  +100 % con 1600 (HUD «GUN 1600»; la ráfaga gastó 75); EXPERT y ACE con «Cañón infinito» se quedan
  en 800 durante la ráfaga (captura del HUD en ACE). El usuario no tenía activado «Cañón infinito».
- `probar.ps1`: con `-Mision`, `-Guion` añade pasos al guion de la misión.
- Arreglado: `AddAmmo` no sumaba el extra de misiles ni de arma especial con 254 o más (suponía un
  contador de un byte; el juego usa 32 bits y hay aviones con 300 misiles). Ahora el tope es 9999 (cuatro
  cifras del HUD). Probado en HARD con la partida `misiones`: +50 % y +224 % dan 450 misiles y 58 XMAA
  (HUD «MSSL 0447» tras disparar), `registros/prueba-20261121-011437`.
- Configurador instalado (roundtrip sobre una copia: conserva la configuración y guarda
  `ac6_ammo_extra_gun`). Instalado `Garuda.exe` `393C0F34DC67`; el anterior en
  `respaldos/version-20261121-0112`.
- Instalado `Garuda.exe` F3B14E78FF14 con el tope nuevo y el configurador con el texto «hasta 9999».

## Salto de la intro hasta «Pulsa START» (21/11/2026)

- Nuevo mod `ac6_skip_intro`, expuesto en Configurar AC6 > Juego como «Saltar la intro hasta la pantalla de título». Desactivado por defecto en el código y activado en la instalación del usuario.
- El port completa la tarea de arranque tras cargar los recursos y selecciona la tarea del título mediante la devolución de llamada de la película inicial. El título se inicializa normalmente y espera una pulsación real de START.
- Pruebas ocultas, silenciadas, con EcoQoS desactivado y partidas temporales. Activo: se ve «PRESS START» en la captura de 8 s sin entrada (`registros/prueba-20261121-012502`) y START abre el flujo de guardado (`-012525`). Inactivo: se ve Bandai Namco a los 6 s (`-012546`). Probado también con los ajustes del usuario y una copia de `misiones`: cierre con código 0 (`-012559`).
- Las pruebas con capturas frecuentes volvieron a reproducir un fallo preexistente al cerrar. El informe de `-012502` apunta al hilo de capturas de `ac6_autotest.cpp`, que no está activo en una sesión normal.
- El configurador conservó ambos valores en pruebas de guardado sobre una copia. Instalados Garuda.exe `AE082CC7D33C` y el configurador verificado en `E:/AC6/AC6Recomp`.

## Guiado y alcance de fijación de misiles (21/11/2026)

- Configurar AC6 > Munición > Guiado ofrece dos barras independientes de +0 a +200 %. Se guardan como `ac6_missile_guidance_percent` y `ac6_missile_lock_range_percent` (100 = original).
- El guiado escala el límite de giro de los misiles comunes del jugador (proyectil 1004). El alcance escala la distancia de adquisición del arma seleccionada en el componente del jugador. Se conserva la comprobación angular del juego.
- Probado en misión 1, HARD, sin ventana ni sonido y con EcoQoS desactivado, usando la copia de prueba `misiones`. A +100 % de guiado, el límite de giro pasó de 0,2617994 a 0,5235988. A +75 % de alcance, el límite de fijación pasó de 2500 a 4375. Cuatro lanzamientos y cierre con código 0 en `registros/prueba-20261121-014106`.
- Verificado el guardado de las dos barras en una copia del TOML y la vista del configurador. Instalados Garuda.exe `13717CB465C3` y el configurador verificado en `E:/AC6/AC6Recomp`. Activados +100 % de guiado y +75 % de alcance.

## Activación desde la lista de mods (21/11/2026)

- La pestaña Mods muestra «Saltar la intro hasta la pantalla de título» y «Guiado y alcance de misiles» junto a los mods de carpeta. La opción de intro en Juego se sincroniza con la lista. Actualizar lista conserva las selecciones de los mods integrados.
- Desactivar la intro restaura el arranque original. Desactivar el mod de misiles omite los dos ajustes en el juego y conserva los porcentajes para reactivarlos. Las instalaciones con porcentajes previos conservan la activación al abrir el configurador por primera vez.
- Verificado con una copia del TOML: desmarcado, guardado, reapertura, reactivación y conservación de los porcentajes. En misión 1 HARD, con ambos desactivados y porcentajes 200/175, reapareció el logo de Bandai Namco y se lanzaron cinco misiles sin aplicar los ajustes (`registros/prueba-20261121-022956`). La prueba con capturas frecuentes registró el fallo previo de cierre del hilo de capturas. La prueba de arranque sin capturas cerró con código 0 (`-022937`).
- Compilación y configurador instalados en E:/AC6/AC6Recomp. Los dos mods conservan su estado activo anterior en la configuración del usuario.

## Revisión del seguimiento de misiles (21/11/2026)

- El guiado previo solo escalaba el límite de giro. El juego comprueba antes si el blanco está dentro del ángulo de seguimiento y omite esa corrección fuera del cono. El mod ahora escala ambos límites en los misiles comunes del jugador.
- Con el mod activado, la posición +0 % de la barra aplica una mejora base del 50 %. Cada punto de barra suma a esa mejora, con el ángulo limitado a 180°. Desactivar el mod conserva el comportamiento original. El ejecutable requiere activación explícita. El configurador reconoce los porcentajes anteriores e incluye el interruptor al guardar.
- En misión 1 HARD, seis lanzamientos en prueba oculta, muda, con EcoQoS desactivado y una copia de partida. Se verificaron en vuelo 15 a 22,5 grados/s y 60 a 90 grados con la barra en +0 %. El alcance siguió siendo independiente (2500 a 4625 con +85 %). Cierre con código 0. Registro: `registros/prueba-20261121-024704`. No se midió la tasa de impactos.
- Compilación y configurador verificados e instalados en E:/AC6/AC6Recomp. Se conservaron los ajustes del usuario: +130 % en la barra de guiado y +85 % en la de fijación.

## Guiado original al 0 % (21/11/2026)

- +0 % usa el giro y el ángulo originales con el mod activo. Los porcentajes positivos se aplican sobre el valor original. El alcance mantiene su control independiente.
- Verificado en misión 1 HARD, sin ventana ni sonido, con EcoQoS desactivado y copia de partida. Cinco lanzamientos con guiado neutro y alcance +85 % (2500 a 4625), cierre con código 0. Registro: `registros/prueba-20261121-025753`.
- Verificado el guardado de +0 % en una copia. Compilación y configurador instalados en E:/AC6/AC6Recomp. Se conservaron los valores seleccionados por el usuario.

## Icono de Garuda (21/11/2026)

- Se integró la imagen AC6-remaster-sin-texto-2K.png como garuda.ico en diez tamaños de 16 a 256 píxeles, con el encuadre original.
- La ventana Win32 busca MAINICON y recurre a IDI_ICON1, el recurso generado del ejecutable. Windows cargó el icono integrado a 16, 32 y 48 píxeles del exe instalado.
- Compilación instalada en E:/AC6/AC6Recomp. Arranque oculto, sin sonido, con EcoQoS desactivado y partida temporal. Cierre con código 0 (registros/prueba-20261121-032050).

## Icono del configurador (21/11/2026)

- Se integró «Imagen de ChatGPT 20 nov 2026, 02_57_33 p.m.png» en Configurar AC6.exe, con recorte cuadrado centrado en los aviones y diez tamaños de 16 a 256 píxeles.
- Se recompiló y verificó el configurador en segundo plano con configuración y partidas temporales. Windows extrajo los iconos grande y pequeño del ejecutable instalado en E:/AC6/AC6Recomp.

## Icono de la ventana del configurador (21/11/2026)

- El configurador carga el ICO desde su propio recurso y lo devuelve explícitamente a Windows con WM_GETICON en la ventana sin marco.
- Verificado en segundo plano: la ventana está habilitada para la barra de tareas y WM_GETICON devuelve el icono del formulario en las consultas grande y pequeña. El ejecutable verificado quedó instalado en E:/AC6/AC6Recomp.

## Registro del icono en la barra de tareas (21/11/2026)

- La ventana sin marco asigna ambos iconos nativos con WM_SETICON en OnShown. Se comprobó con la ventana oculta que Windows devuelve los dos iconos registrados del ejecutable instalado.
- Se notificó a Explorer la actualización de Configurar AC6.exe para renovar su icono en caché. Verificación visual de la barra de tareas pendiente.

## Optimización con resolución interna 2× (21/11/2026)

- Las comparativas de la misión 1 usaron D3D12 en la RTX 3070 Ti, la ruta automática,
  partidas temporales, ventana oculta, audio silenciado y EcoQoS desactivado y verificado.
  Con terreno HD y efectos completos, la recompilación dio 40,0 FPS en vuelo
  (`registros/prueba-20261121-175147`), frente a 43,0 FPS con el ejecutable instalado
  (`-175517`). Los 59,5 FPS históricos no se reprodujeron en esta sesión.
- Sin terreno HD, 42,9 FPS y p99 medio de 27,3 ms desde el segundo 60, frente a 39,3 FPS y
  37,4 ms en la pasada equivalente desde el segundo 60. Una sola comparación no justifica
  retirar la corrección de grietas del terreno (`-175332`). Sin efectos completos, 42,7 FPS y
  un aviso de ringbuffer al cerrar (`-175646`). Se mantienen ambos ajustes gráficos.
- El perfil D3D12 de la recompilación midió 10,2–11,7 ms de GPU por cuadro en las últimas
  ventanas (`-175820/gpu-pases.csv`), con unos 25 ms de cuadro en vuelo. Queda localizar
  el tiempo restante en la CPU, la entrega de comandos y demás sincronización.
  Los FPS medidos corresponden al juego en pruebas ocultas y la presentación visible
  queda por medir.
- Esa pasada reveló un crash al cerrar: el PDB sitúa el hilo en
  `StartScreenshotThread`, mientras llama al presentador. El cierre ahora cancela y espera
  ese hilo antes de destruir el presentador. `probar.ps1 -Capturas 0` desactiva las capturas
  para comparar rendimiento sin copias periódicas de imagen.

- Verificación final: la compilación corregida llegó al vuelo con capturas cada segundo
  (`registros/prueba-20261121-180111`) y sin capturas (`-180247`), sin informe de crash
  en ninguno de los cierres. Voló a 40,9 FPS de media con capturas cada segundo y a
  43,2 FPS sin capturas. Las capturas se desactivarán durante las mediciones puras.
- Compilación verificada instalada en `E:/AC6/AC6Recomp`. Resolución interna fijada en
  2× en ambos ejes. Partidas personales intactas.

## Perfil ligero 2× con FSR 1.0 (21/11/2026)

- Añadido al configurador el botón «Aplicar modo ligero (2x + FSR 1.0)». Mantiene
  2560×1440 internos, recupera los efectos a media resolución y el terreno estándar,
  y usa anisotrópico 2×. El perfil 1× conserva su comportamiento. Verificados el guardado
  de ambos perfiles en una copia de configuración y el hash del configurador instalado.
- Misión 1 a 2×, pruebas ocultas, mudas, con partidas temporales, EcoQoS desactivado y
  sin capturas. Base: 44,1 FPS, 16,9 % de CPU del sistema de media, 138,1 W de GPU
  (prueba-20261121-180513). Ligero: 43,6 FPS, 15,3 % de CPU, 137,6 W de GPU (prueba-20261121-180652).
  La GPU se mantuvo en 43,6 % de uso en ambos casos. El perfil redujo el uso de CPU
  en esta comparación. Queda pendiente reducir la carga de GPU y mejorar los FPS.
- Configurador y perfil 2× instalados en E:/AC6/AC6Recomp. FSR 1.0 amplía 1440p a una
  salida mayor, como 4K. En una salida 1080p se reduce la imagen. Las pruebas ocultas
  midieron el juego en vuelo y no la presentación con FSR en pantalla.

## Hangar a 2× (21/11/2026)

- Nueva ruta `hangar-mision1` (salto de intro activado). Se detiene en el selector de
  armas del F-16C y cambia de arma a los 65 y 72 s. Captura confirmada en
  `registros/prueba-20261121-180903/capturas/t00051s.png`. Con el perfil ligero 2×,
  una vez cargado, el hangar mantiene 60 FPS y no se registraron cuadros de 24 ms
  o más en el tramo estable.
- En la entrada, la pasada base registró 147,2 ms en el peor cuadro, coincidiendo con
  53 cargas de texturas y sin shaders ni pipelines nuevos en ese cuadro
  (`registros/prueba-20261121-181048/tirones.csv`). Al ceder el núcleo siempre, esa
  pasada bajó a 55,9 ms y la CPU media de la ruta bajó de 1,65 a 1,37 núcleos
  (`-181209`). Ambas salieron con código 0 y registraron el aviso de ringbuffer al cerrar.
- Añadido `ac6_gpu_wait_yield = 3` («Ceder solo fuera del vuelo» en Juego). Usa la misma
  lógica del modo 1 en el hangar y los menús, y conserva la espera activa en vuelo.
  Guardado del configurador comprobado sobre una copia. Con la compilación nueva,
  la pasada combinada sostuvo 60 FPS en el hangar, entró en vuelo y cerró con código 0
  (`registros/prueba-20261121-181440`). El pico de entrada de 147,5 ms en esa pasada
  confirma que la reducción observada con el modo 1 no es un resultado garantizado.

- Repetición del modo 3 con la ruta corta (`registros/prueba-20261121-181644`):
  60 FPS en el hangar cargado, 1,65 núcleos de media en la ruta y pico de entrada de
  149,0 ms. Cerró con código 0. El modo 3 queda disponible como opción, sin activarlo
  en la instalación, porque no reprodujo la mejora del modo 1.
- Compilación `4A7F379CC07A` y configurador instalados y verificados por hash.
  Se conserva el perfil ligero 2× con FSR 1.0. Las pruebas usaron partidas temporales,
  ventana oculta, audio silenciado y EcoQoS desactivado. Queda pendiente reducir el
  coste de la carga inicial de texturas y medir la presentación visible.

## Objetivo experimental de 90 FPS a 2× (21/11/2026)

- Añadida en Pantalla la opción «90 FPS (experimental)». Al elegirla, el configurador
  eleva el tope de simulación si es inferior a 90. Al volver a un objetivo normal,
  devuelve a 60 el tope de 90 asociado. Verificado el guardado en ambos sentidos.
  Configurador compilado e instalado por hash. La instalación apunta a 90 FPS con
  el perfil 2× + FSR 1.0. La física del juego está validada hasta 60 FPS.
- Misión 1 con objetivo y tope de 90, D3D12, ventana oculta, audio silenciado, partidas
  temporales y EcoQoS desactivado. Media en vuelo: 43,2 FPS a 2×
  (`registros/prueba-20261121-182143`), 45,4 con `vsync=false` (`-182308`), 43,7 a 1×
  (`-182428`). Quitar la espera de GPU emulada añadió CPU (1,94 → 2,31 núcleos de
  media en la ruta) y no mejoró el p99 estable. Se conserva la configuración anterior
  de espera.
- El perfil de 10 s en vuelo (`registros/perfil-20261121-182657`) midió 0,98 núcleos
  en Main XThread y 0,91 en GPU Commands. Las muestras más frecuentes fueron la
  espera activa del driver del juego en el hilo principal y código de DLL del
  sistema o driver en GPU Commands. La similitud entre 1× y 2× apunta a tiempo de
  procesamiento y sincronización como límites independientes de la resolución.
- Agrupar envíos D3D12 y ceder el núcleo dio 42,4 FPS. En esa pasada el muestreo
  NVIDIA no produjo datos útiles. ROV dio 35,8 FPS, 65,6 % de GPU y 144,7 W,
  frente a 43,3 % y 135,1 W en la referencia RTV con tope de 60. Se conserva RTV.
- La salida principal detectada por Windows es 1920×1080 a 60 Hz. Sigue pendiente
  alcanzar 90 FPS renderizados, validar la física a ese ritmo y comprobar la
  presentación visible con una salida de al menos 90 Hz.

## Munición del hangar y al reiniciar la misión (21/11/2026)

- El reinicio podía reutilizar el actor del jugador y reponer el inventario original
  mediante 
ex_sub_822322E0. Ahora se invalida la aplicación previa cuando el juego
  conserva esa reposición. Se excluyen las llamadas que restauran los contadores que
  el avión ya tenía.
- Los selectores de avión y armamento muestran los extras con el mismo cálculo del
  inventario de vuelo. Solo se ajusta el valor devuelto al menú.
- Prueba oculta a 2×, sin sonido, EcoQoS desactivado, con partida temporal. En el F-16C
  de la misión 1, +50 % dio 148 misiles y 60 XMA4 en el selector de avión, en el de
  armas y en vuelo. Tras gastar un misil, «Retry» repuso 148 y 60 en el mismo actor,
  con una aplicación por intento. Cierre con código 0.
  Registros y capturas: 
egistros/prueba-20261121-204636.
- Compilación instalada y verificada por SHA-256 (69EB5B2865E9).

## Mod de barra de vida (21/11/2026)

- «Barra de vida del avión» en Mods reemplaza la barra del cañón en el HUD.
  Usa los puntos actuales y máximos que lee el indicador de daño nativo.
  Se muestra en vuelo, en verde, ámbar al 50 % o menos y rojo al 25 % o menos.
- Compilación y configurador verificados por SHA-256 e instalados. Mod activado.
  A 2×, misión 1 oculta, sin audio, EcoQoS desactivado y partida temporal,
  se comprobó la barra llena y el tramo ámbar al cambiar la vida de 100 a 40
  en la memoria de esa prueba. Cierre con código 0. Capturas en
  `registros/prueba-20261121-205353/capturas`. Guardado verificado en una copia.

## Barras de vida para aliados y enemigos (21/11/2026)

- Pendiente como mod independiente de la barra del jugador. Se identificó el cálculo
  de daño porcentual de otros actores en `82306DF8` (vida en actor +272, máximo de
  `822991F8`). Sus llamadas directas inspeccionadas forman parte de lógica de misión;
  no ofrecen coordenadas de pantalla.
- El shader de marcadores `B686E181ACD543E9` recibe cuadriláteros ya proyectados
  y no ofrece identidad de actor. Para dibujar barras fiables falta ubicar el
  productor del HUD donde todavía coincidan el actor, su bando y su posición
  proyectada. No se instaló un cambio para este mod.

## Mod de barra de velocidad del jugador (21/11/2026)

- «Barra de velocidad del avión» en Mods. Aparece debajo del radar en vuelo, junto
  a la barra de vida que queda a la derecha. Lee la velocidad real del modelo del
  jugador. Verde a partir del 80 % de la referencia de alta velocidad, ámbar en
  el tramo intermedio y rojo cerca de la pérdida.
- El rojo usa un margen calibrado en el F-16C sobre la velocidad mínima de
  corrección del modelo. Es una estimación y queda por verificar en otros aviones.
- Verificado a 2× con una partida temporal, ventana oculta, audio silenciado
  y EcoQoS desactivado. Capturas de rojo durante STALL en
  `registros/prueba-20261121-210845` y transición de ámbar a verde al acelerar
  en `registros/prueba-20261121-211014`. Ambos cierres dieron código 0.
- Garuda y el configurador instalados y verificados por SHA-256. Guardado del
  mod verificado sobre una copia y activado en la instalación.

### Barras de vida de unidades instaladas (21/11/2026)

- El seguimiento de escrituras del búfer de vértices identificó la cadena
  82138D58 → descriptor 82213BF0 → HUD 8223EE08. En el retorno de la proyección
  8224EC20 (llamada 8223F5A8) r30 conserva el actor y el juego entrega las
  coordenadas en píxeles. Se vincula la vida con ese actor en la misma llamada.
- Mod independiente «Barras de vida de aliados y enemigos» activado. Barras
  celestes para aliados y rojas para enemigos. Se excluyen el jugador, los
  actores fuera de pantalla y los tipos ajenos a aviones de misión.
- Pruebas ocultas a 2×, sin audio, EcoQoS desactivado y partidas temporales.
  La barra de un Mirage enemigo se redujo al 35 % tras modificar solo su vida
  en memoria (`registros/prueba-20261121-212914/capturas/t00064s-vuelo.png`).
  Se vieron ambos bandos al girar la cámara
  (`registros/prueba-20261121-213240/capturas/t00073s-vuelo.png`).
  Ambos cierres dieron código 0. Alineación visual verificada en capturas 16:9.
- Compilación D6AD55BD08C3 y configurador instalados y verificados por hash.
  La traza temporal del procesador de GPU se retiró antes de compilar la versión
  instalada. Guardado de los tres mods del HUD verificado sobre una copia.

## Espera del juego a la GPU por evento (21/11/2026, noche)

- Nuevo `ac6_gpu_wait_event` (activado por defecto; actúa donde `ac6_gpu_wait_yield` deja la
  espera activa). El driver D3D del juego (`rex_sub_821E6AC8` y sus seis bucles) ya no gira:
  duerme con WaitOnAddress hasta que el procesador de comandos escribe algo que pueda estar
  esperando (puntero de lectura del anillo, MEM_WRITE, EVENT_WRITE*, COND_WRITE, REG_TO_MEM,
  VIZ_QUERY, XE_SWAP, scratch, interrupciones; `rex/graphics/gpu_progress.h`). Tope de 2 ms
  por espera, tras el que el juego vuelve a comprobar como siempre.
- `ac6_gpu_wait_stats` registra cada 10 s esperas, esperas sin aviso y tiempo dormido.
  En el hangar el hilo principal duerme ≈9,25 s de cada 10; en menús y cargas ≈9,2 s.
  En vuelo esa espera casi no ocurre (≈340 por 10 s, sin agotar el tope).
- Misión 1 a 2×, ajustes del usuario con tope 60, oculta, muda, partidas temporales, EcoQoS
  desactivado: CPU del proceso 11,3 % (versión anterior) → 8,7 % (nueva); FPS de menús iguales;
  vuelo a 60 FPS. Hangar a 60 FPS con p99 ≈18 ms y cierre limpio (`prueba-20261121-222013`).
  Perfil de vuelo (`perfil-20261121-221244`): Main XThread 0,21 núcleos (antes ≈0,98 con tope 90),
  GPU Commands 0,64.
- `gpu_idle_spin_count` (500 por defecto, como antes): 20 vueltas solo ahorró 0,6 % de CPU y dio
  más tirones; se conserva 500. La cola de temporizadores gira 0,06 núcleos; no se toca para no
  perder precisión en los temporizadores del juego.
- `rendimiento.csv` lleva la columna `texturas_cargadas`: en vuelo ≈26 500 por ventana de 5 s
  (≈88 por cuadro, lo mismo que los resolves por cuadro: texturas de render a textura recargadas).
- GPU en vuelo a 2× (perfil detallado `prueba-20261121-221757`): ≈10,5 ms por cuadro, ≈62 % de uso
  a 60 FPS. Transferencias de EDRAM entre modos MSAA ≈2,6 ms, texturas ≈1,2 ms, preparación
  ≈0,7 ms. Estructural del emulador; recortarlo arriesga errores gráficos (pendiente con capturas).
- La instalación tiene `ac6_fps_target = 90` y `ac6_max_sim_fps = 90` con un monitor de 60 Hz:
  el vuelo va a 75–81 FPS que no se ven, con ≈30 % más de trabajo de GPU y CPU que a 60.
  Volver a 60 es la mayor reducción de carga sin recortes gráficos; queda a decisión del usuario.
- Compilación 9DFD635A3725 instalada y verificada por SHA-256. Partidas personales intactas.
- A petición del usuario, la instalación vuelve a `ac6_fps_target = 60.0` y `ac6_max_sim_fps = 60.0`
  (antes 90). Medido con esos valores: vuelo a 60 FPS y 8,7 % de CPU del proceso.

## Motor gráfico: CPU del hilo de GPU y coste real de la GPU (21/11/2026, noche)

- `perfilar.ps1` atribuye ahora las muestras fuera del exe a su DLL y, buscando en la pila, a la
  función de Garuda.exe que la llamó (p. ej. `(ntdll.dll) <- UploadRanges`).
- Hallazgo: con `ac6_texture_swaps_replace_enabled`, cada carga de textura (≈88 por cuadro en vuelo)
  buscaba en disco un .dds de reemplazo (exists, manifiesto, recorrido de `mods`): ≈0,11 núcleos de
  «GPU Commands» en `std::filesystem`. Ahora el resultado se guarda por clave y la caché se vacía
  cada 2 s (los reemplazos nuevos siguen apareciendo sin reiniciar). La clave de textura se arma con
  snprintf en lugar de ostringstream (mismo texto) y `SharedMemory::RequestRanges` reutiliza su vector.
- Resultado (perfil `perfil-20261121-224545`): «GPU Commands» 0,63 → 0,48 núcleos. A/B misión 1 a 2×
  con tus ajustes y tope 60: CPU del proceso 7,8 % → 6,5 %; vuelo estable a 60 FPS y p99 ≈17,4 ms en
  ambas (`prueba-20261121-224754` instalada, `-224949` nueva). GPU sin cambios (≈62 %).
- Medido y descartado: las barreras D3D12 son baratas en esta GPU (≈3600 lotes extra por cuadro
  solo suman ≈0,15 ms), así que agruparlas no compensa. `direct_host_resolve` no cambió el tiempo
  de GPU (10,1 ms) y sigue apagado por el crash antiguo.
- La GPU gasta ≈10,1 ms por cuadro a 2× (sin marcas por draw). Lo que queda del emulador son
  transferencias de EDRAM entre modos MSAA (≈2,6 ms con marcas) y recargas de texturas de render a
  textura; reducirlas exige saber qué pases leen esos datos (trazado por cuadro y capturas).
- Compilación 23FA416865EE instalada y verificada por SHA-256. Partidas personales intactas.

## Motor gráfico: transferencias de EDRAM que el draw sobrescribe (21/11/2026, noche)

- Herramienta: `--ac6_rt_trace_file=<ruta> --ac6_rt_trace_start_frame=N [--ac6_rt_trace_frames=2]`
  escribe por draw los render targets, las transferencias de propiedad de EDRAM (`X[a-b)<origen`),
  los tiles saltados (`skipN`) y, si no se saltó, el motivo (`why=`). Apagada por defecto.
- Hallazgo: los borrados del juego (quads de pantalla completa con Z ALWAYS y escritura, stencil
  REPLACE, color sin mezcla) recibían antes una copia completa de lo que había en esa zona de EDRAM
  en otro modo MSAA, que el borrado pisaba enseguida.
- Cambio (cvar `ac6_skip_overwritten_transfers`, activa): si el draw demuestra que escribe todas las
  muestras de filas enteras de tiles, esas filas se reclaman sin copiar. Condiciones: VS ejecutado en
  CPU (≤6 vértices; rect list, quad, strip o lista de triángulos sobre las 4 esquinas de un único
  rectángulo, W>0, Z dentro de [0,1], sin planos de usuario), rectángulo ∩ scissor ∩ viewport cubre
  todo el ancho alineado a tiles; sin culling, alpha test, alpha-to-coverage ni PS con discard; color
  con máscara completa y mezcla ONE/ZERO; profundidad con Z ALWAYS+escritura y stencil ALWAYS/REPLACE
  con máscara 0xFF (también cara trasera). Si un render target ligado no se escribe entero, no se salta.
- No se saltan (correcto): borrados del mapa de entorno que solo cubren 160 de 200 px de ancho,
  franjas de 8 px dentro de una fila de 16, y borrados de profundidad con alpha test.
- Resultado: tiles transferidos por cuadro en vuelo 14 132 → 10 670. GPU en vuelo a 2×: 10,1 → 9,4 ms
  por cuadro (A/B alterno, dos pasadas por lado). Capturas cada 5 s: menús idénticos (diferencia
  media ≈0), vuelo igual salvo el instante de la cámara (`prueba-20261121-234249` sin / `-234424` con).
- Riesgo conocido: si el pipeline del borrado aún se está compilando en segundo plano el draw se
  omite; con o sin el cambio ese cuadro ya era incorrecto.
- Compilación 26D3E8DB8201 instalada y verificada por SHA-256 (`prueba-20261121-234717`).
  Partidas personales intactas.

## Fase 7: renderer nativo y menú dentro del juego (22/11/2026)

- Experimento `ac6_native_surfaces` (SDK, `pipeline/render_target/cache.cpp`, apagado por
  defecto): sin transferencias de EDRAM, GPU en vuelo 15,7 → 14,3 ms por imagen, pero la imagen
  sale rota (`registros/prueba-20261122-203829`). El juego necesita parte de las copias; la
  superficie nativa debe identificarse por su `D3DSurface`, no por la EDRAM. Plan por fases en
  `documentos/PLAN-FUNCIONES.md`.
- Menú de ajustes dentro del juego (`src/ac6_menu.cpp`, propio): F4 o LS + RS en el mando;
  pestañas Pantalla, Gráficos (con perfiles Consola/Rendimiento/Mejorado), Juego, Controles y
  Audio; ayuda de cada ajuste al pie; cada cambio se aplica y se guarda en `ac6recomp.toml`
  (`rex::cvar::SaveConfig`, que solo escribe cvars registradas: comprobado que todas las claves
  de tu configuración lo son). Los ajustes que solo se leen al arrancar salen «(al reiniciar)» y
  el pie ofrece «Reiniciar ahora» (relanza el exe con los mismos argumentos). Con el menú abierto
  el juego recibe el mando en reposo; LB/RB cambian de pestaña, B cierra. El LS+RS se lee antes
  de la reasignación de botones (tu `RS=LS` no lo rompe). La lista técnica del SDK pasa a F6.
  Fuente Segoe UI a 22 px escalada con la altura de la pantalla (gancho nuevo del SDK
  `ReXApp::OnSetupFonts`).
- Verificado: compila y la ruta de la misión 1 llega al vuelo sin cambios
  (`registros/prueba-20261122-204755`). Sin verificar a ojo: las pruebas ocultas no dibujan la
  capa ImGui.
- Fase 0 del renderer (22/11, noche): censo de transferencias de EDRAM por tipo
  (`ac6_transfer_census`), máscara para saltarlas por tipo (`ac6_native_surfaces_mask`, sustituye a
  `ac6_native_surfaces`), guion de cvars en caliente para las pruebas (`ac6_cvar_script`) y
  `rt_trace` contando desde que se abre. Resultados y siguiente paso en
  `documentos/PLAN-FUNCIONES.md`. La pausa no sirve para A/B: el juego no redibuja la escena.
  `ac6_stencil_used_bits_only` (copiar solo bits de stencil leídos) no ahorra: AC6 lee los 8 bits;
  apagado. Aviso: los nombres de algunos ganchos de `d3d_hooks.cpp` parecen conjeturas
  (0x821D95C8 «SetRenderTarget» no usa sus argumentos); revisar antes de construir sobre ellos.
  Instalado con todo apagado por defecto (comportamiento igual que antes;
  `registros/prueba-20261122-214425`).
- Fase 1 del renderer (22/11, 22:10): `ac6_skip_overwritten_partial_width` (SDK,
  `render_target/cache.cpp`, por defecto sí): salta copias en borrados que cubren filas desde
  x = 0 sin llegar al borde del pitch (pase pequeño 160 de 200 px). GPU en vuelo ≈ −4 %; vuelo y
  hangar iguales en capturas. Detalle en `documentos/PLAN-FUNCIONES.md`. Instalado (4111B2FD32B2).
- Aprendido: `ac6_cvar_script` en `-Extra` va sin espacios (`115s:a=1;130s:a=0`); con espacios
  la línea de comandos lo corta y solo se aplica el primer paso.
- Fase 1, segundo paso (22/11, 22:25): `ac6_stencil_bits_per_surface` (por defecto sí) copia en
  las transferencias de profundidad solo los bits de stencil que lee cada superficie; −3,5 % GPU
  en vuelo; vuelo y hangar bien. `ac6_stencil_transfer_mask` es solo para depuración.
  Instalado (F027964F7E96).
- Menú F4 (22/11, 22:40): pestaña nueva «Mods» con los mismos mods que el configurador (saltar
  intro, barras de vida/velocidad/blancos, guiado y alcance de misiles 100-300 %, munición
  infinita y extra). Saltar intro y barras salen de «Juego». Instalado (38E070DD37CE). Sin ver
  en pantalla (las pruebas ocultas no dibujan ImGui).
- Fase 2 del renderer, censo (22/11): `ac6_texture_load_census` (SDK, `pipeline/texture/cache.cpp`).
  En vuelo, cada 5 s: 22 500 cargas de resolves escalados y 600 normales, ~10 GB de datos base
  (~17 MB por cuadro). Las más repetidas: 256x256 fmt 6 en la dirección 0 (12 por cuadro),
  1280x720 en 1B9C0000 (2/cuadro) y la cadena 320x180/160x90 (1C0F0000-1C181000). Las cargas
  cuestan ~1,3 ms por cuadro (16 % de la GPU).
- Fase 2, desglose (22/11, 23:00): el perfil de GPU separa ya cada tipo de carga («carga textura
  WxH fmt…» en gpu-pases.csv) y la traza `rt_trace` incluye destino de resolves (R dst=) y
  cargas (L). Por cuadro en vuelo: 1280x720 fmt 6 ×6 = 0,66 ms; mips 256x256 de la cadena de
  reducción ×24 = 0,16 ms (la textura de base 0 cuyos mips son los resolves 128/64/32: cada
  resolve de la cadena recarga todos los mips); 1280x720 fmt 23 = 0,11; 160x90 ×18 = 0,10.
  Cada carga de 1280x720 ya va a ~270 GB/s: el atajo resolve→textura ahorraría ≈0,4 ms (5 %)
  tocando la validez del caché de texturas (riesgo alto).
- Fase 2, atajo resolve → textura (22/11, 23:10), `ac6_resolve_to_texture` (por defecto sí):
  tras un resolve RGBA8 sin MSAA, sin desplazamientos, exp_bias ni número con signo, cuyo origen
  es un único render target RGBA8 1x en la misma base, si ya existe la textura 2D escalada
  RGBA8 de solo nivel base que lo lee (misma base, tamaño, pitch y endian), un compute shader
  propio (`shaders/ac6_resolve_to_texture.cs.hlsl`, bytecode con fxc en
  `bytecode/d3d12_5_1/ac6_resolve_to_texture_cs.h`, firma raíz de la carga) copia el render
  target a la textura y la marca al día (`MakeUpToDateAndWatch`), sin recargarla. AC6 resuelve
  con `copy_dest_swap` (rojo↔azul): el shader lo aplica. Esas texturas se crean con UAV.
  El resolve normal al búfer escalado se mantiene (por si la CPU u otra textura lo leen).
  Resultado en vuelo (A/B, `registros/prueba-20261122-230507`): 7,95 → 7,60 ms por cuadro
  (≈ −4,4 %). Colores, vuelo, hangar y menús correctos (`-230818`). Los rechazos se registran
  una vez por motivo y tamaño («AC6 resolve a textura rechazado»). Instalado (BE17FA1B6247).
- Total de la noche en vuelo: 8,8 → 7,6 ms de GPU por cuadro (≈ −14 %).
- Atajo ampliado (22/11, 23:25): acepta resolves con `fill_half_pixel_offset` (el shader
  repite la primera fila/columna cubierta en las escala/2 primeras; solo escalas pares).
  Vuelo y hangar bien. Instalado (1681B1C4AD20). Lo que sigue sin atajo, y por qué:
  - 2 cargas 1280x720 por cuadro (0,22 ms): la EDRAM del resolve 1x la posee un render
    target 4x (disposición de píxeles distinta); no se puede leer con un Load simple.
  - Cadena de mips 256x256 (0,17 ms): resolves a niveles de mip con desplazamientos del
    formato empaquetado.
  - Resolves con MSAA 2x/4x de 640x720 y 640x360 (~0,1 ms).
  Ganancia posible pequeña para el riesgo; aparcado.
- El `crash-*.txt` que aparece al cerrar las pruebas es falso (lo dijo el usuario): no revisarlo.

- Configurador (23/11): «Filtro de escalado» ofrece ahora «AMD FSR 3.1 - reescalado temporal»
  (`present_effect = "fsr3"`); el control de nitidez guarda `ac6_fsr3_sharpness` con FSR 3.1.
  Las optimizaciones del renderer (`ac6_resolve_to_texture`, `ac6_skip_overwritten_partial_width`,
  `ac6_stencil_bits_per_surface`) van activas por defecto y no necesitan opción. Instalado
  (8B3579AC7338). Con la escala 2x y 1080p del usuario, FSR 3.1 no actúa (no hay nada que
  ampliar): hay que usar 1x o 1,5x.
- Partida del usuario del 23/11 (00:53–01:07), copiada en `registros/partida-usuario-20261123-0053`:
  - En vuelo, 135 ventanas de 5 s: 59,96 fps de media, mínimo 56,4, p99 medio 18,1 ms.
  - Los tirones salen al entrar en vuelo (201 ms con 145 texturas cargadas, y 52–58 ms con unas
    70) y al volver al menú (263 ms, 2 shaders y 3 pipelines).
  - Hay presentes lentos sueltos en vuelo (100 ms a 145 s y 133 ms a 696 s).
  - Al cerrar aparece «INDIRECT RINGBUFFER: Failed to execute packet» sin crash (no hay crash-*.txt).
  - La configuración es CAS a 2x, mailbox y modo rendimiento.
  - Lo siguiente: precargar o repartir las texturas de entrada al vuelo.

## 23/11/2026, madrugada: menú F4 nuevo, fase 3, funciones de Gracemeria (instalado DBA41077D9F2)

- **Menú F4 rediseñado** (`src/ac6_menu.cpp`):
  - Barra lateral con 8 secciones: Pantalla, Gráficos, Rendimiento, Juego, Mods, Controles, Audio y Sistema.
  - Tarjetas con la ayuda siempre visible, interruptores animados y selectores ◀ ▶ cómodos con el mando.
  - Punto azul en los ajustes cambiados y marca «reinicio» / «pendiente de reinicio».
  - Y o Supr devuelve el ajuste a su valor por defecto. Botón «Restablecer esta sección», con confirmación.
  - Cuatro perfiles gráficos: Consola, Rendimiento, Temporal (FSR 3.1) y Mejorado.
  - Página de rendimiento en directo: FPS, media, 1 % peor, peor y gráfica de 300 cuadros.
  - Página de sistema: reiniciar, restablecer todo, archivo de configuración y atajos.
  - Fondo oscurecido y cabecera con los FPS.
  - Opciones nuevas:
    - Pantalla: sello de compilación, vsync, refresco variable y cuadros en cola.
    - Gráficos: nitidez y modo temporal de FSR 3.1, texturas remasterizadas, reemplazo completo, corrección de efectos, las 6 correcciones y la distancia de dibujado.
    - Rendimiento: modo rendimiento, espera a la GPU y orden del relevo.
    - Teclado y ratón: sin mando y ocultar el cursor.
    - Juego: protecciones contra crashes.
  - Las opciones dependientes solo se ven si aplican (nitidez según el escalado, esquina del contador, etc.).
  - **Idioma español/inglés:** cvar `ac6_menu_language` (auto, es o en). En automático va en español si el juego está en español neutro o con el texto del disco en español, y en inglés si no.
  - Compila y el juego corre con él. **Falta verlo en pantalla** (las pruebas son ocultas).
- **Configurador:** FSR 3.1 en «Filtro de escalado» (con su nitidez) y «Distancia de dibujado» (1x a 4x). Instalado (46525F20EA20).
- **Renderer, fase 3 hecha:** mapa del dispositivo D3D del juego (detalle en `documentos/PLAN-FUNCIONES.md` y `documentos/mapa-dispositivo-d3d.csv`).
  - Dispositivo en 0x20002480.
  - Constantes de fetch en +0x480 + 4·(r−0x4800).
  - Constantes ALU en +0x780 + 4·(r−0x4000).
  - Estado de contexto agrupado desde +0x2880.
  - No están en el dispositivo:
    - las constantes c0-c4 y c212-c222 del VS (las de la cámara);
    - las del PS;
    - los registros del paquete de draw.
  - Herramientas:
    - censo `ac6_d3d_census_file` / `ac6_cp_census_file` (cvars de prueba);
    - `herramientas/mapa_d3d.py` (necesita numpy; ejecutarlo sin `-I`).
  - 0x821D95C8 no es SetRenderTarget: parece una consulta de valla. El gancho guarda r4/r5 sin sentido, y `ac6_fullres_effects` lo mezcla con la lectura buena; falta probar quitarlo. Siguiente: fase 4.
- **Funciones de Gracemeria** (código propio; de su repositorio solo hechos y direcciones):
  - `ac6_crash_guards` (`ac6_crash_guards.cpp`, activo por defecto):
    - Parte de daños (0x82269248) con una unidad ya eliminada: se salta como en línea. Sin esto, crash leyendo 0x124.
    - Textos del HUD (0x8224E1F0 / 0x8224E878) en idioma europeo: se quitan los caracteres ≥ 512, que leían fuera de la tabla de glifos. Importa ahora que usamos el texto del disco en español.
  - `ac6_frame_handoff_order` (`ac6_frame_handoff.cpp`, activo por defecto): el despertar del hilo de render (0x8233A610) del fin de cuadro del bucle principal se aplaza hasta después del avance de la ranura de cuadro (0x82331DE8). Evita capas 2D con vértices de otro cuadro a muchos FPS. Comprobado que actúa.
  - `ac6_lod_scale` (`ac6_draw_distance.cpp`, 1 por defecto): k × los rangos de piezas del mapa (pequeño/mediano/grande, misión 1: 8000/10000/10000, con el tope del juego) y la pantalla del LOD (0x823F6E4C/50).
    - Prueba con 2x (`registros/prueba-20261123-014109`): 60 fps y p99 17,2 ms, imagen correcta.
    - En el vuelo de la misión 1 no se llama a la selección de LOD por modelo (0x822254E8/0x82225080): ahí solo actúan los rangos del mapa.
  - Siguientes candidatas, por utilidad: arreglos de ritmo a más de 30 FPS (su `frame_rate_fixes`), panorámica en menús y hangar, vista de cabina ancha y FOV, y color del HUD.
- Prueba con los ajustes del usuario y texto del disco en español: misión 1 a 60 fps, sin crashes. El `crash-*.txt` del cierre (hilo VSync) es el falso de siempre.
- Aprendido: un gancho `PPC_FUNC_IMPL` también actúa en las llamadas desde el mismo archivo generado (0x8233A610 lo confirma).

## 23/11/2026: renderer fase 4a (instalado 17761037C201)

- **Fase 4a hecha:** el estado de cada draw se reconstruye desde el dispositivo D3D del juego, sin PM4.
  - Verificador en vivo `ac6_native_verify` (desactivado por defecto; `src/ac6_native_state.cpp/.h`, ganchos en `d3d_hooks.cpp` y en `command_processor.cpp` del SDK).
  - Misión 1 con vuelo y tiling: 1,68 millones de draws, **100 % idénticos** salvo las constantes literales de los shaders (c240-c255); ningún draw del juego sin pareja.
  - Los literales c240-c255 no están en el dispositivo: llegan con el shader. Falta leerlos del objeto shader (fase 4b).
  - Corrección de la fase 3: las constantes de la cámara (c212-c222) y las del PS sí están en el dispositivo.
- Diseño de las subfases 4b-4e en `documentos/PLAN-FUNCIONES.md`. Siguiente: 4b (literales y argumentos del draw).
- Primera prueba con verificación no llegó al vuelo (se quedó en menús, `prueba-20261123-021316`); la repetición sí. Sin relación aparente con el cambio; vigilar.

## 23/11/2026: renderer fase 4b (instalado D84FDAC66496)

- **Fase 4b hecha:** el registro nativo de cada draw ya está completo sin PM4.
  - Literales de los shaders: se leen de la tabla del objeto shader, como hace D3D en 0x821ED020 (detalle en `documentos/PLAN-FUNCIONES.md`).
  - Índices: [D3DIndexBuffer + 0x18] en física (+4 KB desde 0xE0000000) + primer índice × tamaño. Primitiva y cantidad, de los ganchos de draw.
  - Verificación en vuelo (`registros/prueba-20261123-024256`): 4,8 millones de draws, 99,995 % idénticos; literales, primitiva e índices al 100 %.
  - Queda: 0x2319 (destino de copia) en un draw de 3 vértices y unos 1200 draws del juego sin pareja en el CP. Se miran en 4c.
  - Sonda nueva de prueba: `ac6_cp_literal_probe` (registra los paquetes que cargan c240-c255).
- Siguiente: fase 4c, superficies nativas y dibujo en sombra, empezando por el título y los menús 2D.

## 23/11/2026: renderer fase 4c, modelo de superficies (instalado AE4BD94D0046)

- **Superficies:** la D3DSurface guarda SURFACE_INFO en +0x18 y COLOR_INFO o DEPTH_INFO en +0x1C. Casan con el CP en el 100 % de 4,49 millones de draws (solo cuentan los slots enlazados).
- **Resolves:** la textura de destino tiene su base en +0x20 (constante de fetch). El 99,9 % de las copias del CP va a una textura recién resuelta por el juego, en la base o desplazada por la banda del tiling (eso explica el 0x2319 de 4b).
  - Quedan unas 200 copias de profundidad a 0x1B63C000 que no pasan por el gancho de Resolve: falta saber quién las pide.
- Estado general en la misma prueba: 99,998 % idéntico; literales, primitiva e índices al 100 %.
- Se quitaron las sondas de exploración. Queda la de prueba `ac6_cp_literal_probe`. Todo va dentro de `ac6_native_verify`.
- Siguiente: 4c.2, renderer en sombra con un recurso por D3DSurface y la traducción de shaders y caché de texturas del SDK, comparando las texturas resueltas con las del camino por EDRAM. Es el paso grande; empezar por el título y los menús 2D.

## 23/11/2026: limpieza de la carpeta de desarrollo (6,45 GB liberados)

- Borrado lo que ya no usa nada:
  - `extraido\pac` (5,2 GB): los PAC descomprimidos. Se regeneran desde `extraido\disco` con el decodificador del port.
  - 240 carpetas de `registros\` que ningún documento ni memoria cita (quedan las citadas y las del 23/11) y los logs de compilación (quedan los 5 últimos).
  - Carpetas temporales `pruebas\config-*` y `pruebas\prueba-*`.
  - Versiones viejas de `respaldos\` (queda la última).
- Se conservan:
  - `extraido\disco`, que usa `ac6_tr.py`.
  - `remaster\volcado`, que usa `remasterizar.py`.
  - `Source\out`, para no recompilar todo.
  - `pruebas\bin` y `pruebas\partidas`.
  - `registros\problemas.csv` y el historial de `respaldo-conversacion`.

## 23/11/2026, mañana: compilador por PC, cierre del juego, hangar fluido, 120 FPS, mediciones 1080p, plan 1.5x

- **Compilador por PC** (`packaging/ac6/config/Builder.cs`, basado en el de AC5):
  - Lo abre el botón de siempre «Compilar e instalar para esta PC» (Configurar AC6 > Juego > Versión). Ya no lanza PowerShell. Se quitó la pestaña aparte.
  - Debajo del botón hay una línea de estado (para qué está compilado y si conviene recompilar) y el botón «Ver registros».
  - Detecta Visual Studio C++ (vcvars64), LLVM, CMake, Ninja y Python. Python se busca preguntándole al propio Python: el de WindowsApps puede ser el gestor de Python, que sí vale. Si falta algo, ofrece instalarlo con winget, siempre preguntando antes.
  - Compila con `-march=native -mtune=native` (RelWithDebInfo, como el preset) en `Source/out/build/garuda-pc`. Si falta `generated`, lo regenera desde `default.xex`, copiándolo de `disco/` si hace falta.
  - Instala `Garuda.exe` y el pdb; el exe anterior queda como `Garuda.anterior.exe`.
  - Marca `ac6_build.stamp` con receta, CPU, GPU (nombre, memoria y controlador), clang y huella del código. Avisa de recompilar si cambia algo de eso.
  - Ventana de progreso con el fondo del configurador, fase, % y tiempo restante, últimas líneas y Cancelar.
  - Probado de punta a punta en una carpeta temporal: 801 pasos en unos 4 minutos. El exe nativo llega al vuelo de la misión 1 (`registros/prueba-20261123-065150`).
  - Pendiente: aplicar ajustes gráficos según la GPU (memoria de vídeo) tras compilar, cuando estén 1.5x y 2x optimizado.
- **Cerrar el juego:**
  - ESC (sin teclado y ratón: con KBM, ESC es la pausa).
  - Fin (End): siempre. Cvar `ac6_end_quits`.
  - Mando: BACK/Select mantenido 3 s. Cvar `ac6_pad_quit_combo`. El usuario lo pidió así porque su mando usa BACK + START para otra cosa.
  - Las tres opciones están en el menú F4 (Controles) y en el configurador. El cierre busca la ventana principal del proceso, así que vale desde el hilo del mando.
  - Probado con guion: BACK 1 s no cierra; mantenido 3 s cierra (`registros/prueba-20261123-070318`).
  - El guion de las pruebas ahora va antes de las opciones del mando y del menú, como un mando real.
- **Hangar fluido** (`ac6_hangar_full_rate`, activo; `ac6_backend_fixes/ac6_hangar.cpp` y 3 midasm hooks):
  - La vista 3D se actualiza y dibuja en cada cuadro. En la consola se hacía cada dos, una mitad por cuadro: datos de Gracemeria, código propio.
  - GPU en el hangar: 4,5 → 5,7 ms. Imagen igual (`registros/prueba-20261123-063139` frente a `-063422`).
- **FPS objetivo 60/90/120:** se añadió 120 (experimental) en el configurador y en el menú F4. Por encima de 60, el techo de simulación sigue al objetivo; al volver, vuelve a 60. Hace falta un monitor de esa frecuencia, y el de pruebas es de 60 Hz. A 90 ya se vio que la CPU limita a unos 43 FPS.
- **1080p, mediciones en vuelo (misión 1):**

  | Opción | Prueba | GPU por cuadro | FPS | 1 % más lento |
  |---|---|---|---|---|
  | 1x + FSR 3.1 → 1920x1080 | `-065631` | ~11,5 ms | 59,2 | 17,8 ms |
  | 2x (1440p) + FSR → 1080p | `-065927` | 12,4–15,7 ms | 59,0 | 18,3 ms (máx. 21,6) |

  - Repetida sin otros trabajos en el equipo (`-074143`, 2x): **8,7-9,2 ms de GPU por cuadro**, vuelo estable con el 1 % más lento en 18,8 ms (máx. 25,2). La de 12-15 ms coincidió con compilaciones. Las pruebas ocultas no presentan imagen: el coste de mostrar 1440p → 1080p no se mide.
  - Reparto a 2x: ningún paso domina. Preparación de draws 0,7 ms, resolve de escena 0,5 ms, transferencias de MSAA en torno a 1,5 ms.
  - Transferencias de profundidad por cuadro (traza `ac6_rt_trace_file`, cuadro 6500): 16 × b120 p5 MSAA 4x→1x (960 bloques), 2 × b720 p16 4x→1x, 1 × b720 p8 4x→2x y 1 × b720 p16 1x→4x. Todas son cambios de MSAA sobre la misma EDRAM. D3D12 no copia entre recursos con distinto número de muestras, así que la copia directa de Gracemeria no sirve aquí. Quitarlas pide el renderer por D3DSurface (4c.2).
  - Corrección: FSR 3.1 **sí es temporal en vuelo** (`registros/prueba-20261123-073915`): 0 reinicios, 903 copias de profundidad cada 5 s, 96 referencias de cámara (coinciden 72-92). Los «301 reinicios» eran de los menús, que no tienen escena 3D. Solo se descarta la profundidad del hangar (640x1440, dos bandas apiladas): falta ese caso.
  - El registro de resolves de FSR (`ac6_fsr3_log`) guarda ahora las 3 primeras de cada destino, y `CaptureDepth` avisa una vez por motivo de descarte.
- **Escala 1.5x (1080p nativo, como Gracemeria): prioridad del usuario.**
  - Estudio hecho y plan por fases en `documentos/PLAN-ESCALA-1.5.md`.
  - Por bloques, los tamaños a 1.5x son enteros (EDRAM 80x16 → 120x24, texturas 32x32 → 48x48).
  - Faltan versiones 3/2 de 33 shaders que el SDK trae solo compilados (11 de resolve y 22 de carga de texturas). Sus fuentes son de Xenia (BSD) y hay que descargarlas con permiso del usuario. fxc y dxc están instalados.
- **Pack HD de aviones:**
  - Volcado en el hangar con la lista de aviones recorrida (`remaster/volcado-hangar`, 391 texturas): 315 ya tenían versión HD y quedaban 76.
  - Lista de 72 en `remaster/aviones.txt`, sin R8/R32, procesada con `remasterizar.py --modelos` (x2). `remasterizar.py` necesita numpy: ejecutarlo sin `python -I`.

- **Motor gráfico de Gracemeria** (hechos de su repositorio; nada de su código, GPL-3):
  - Renderer Vulkan propio (capa «plume»). No emula la EDRAM por bloques: una imagen por D3DSurface. Comparte imagen si coinciden base de EDRAM, formato, muestras y tamaño; si no, copia del último escritor solo si hace falta (no si se va a limpiar entera).
  - Profundidad y stencil entre superficies: copia del recurso entero si coinciden tamaño y formato; si no, pase de remuestreo. Stencil por bits con máscara de escritura (no SV_StencilRef).
  - Resolves como imágenes propias a escala, guardadas por la dirección de destino; el shader sabe qué texturas están a escala.
  - FSR 3.1:
    - Va dentro del resolve de la escena, antes del HUD.
    - Profundidad del resolve de profundidad a R32F, con flags DEPTH_INVERTED + INFINITE y AUTO_EXPOSURE.
    - Vectores de movimiento **por objeto**: inversa de la matriz actual × matriz anterior del mismo draw, emparejados por clave. El resto se completa con la cámara.
    - Máscara reactiva desde los draws de efectos.
    - Jitter en el offset de clip de los draws de escena, con la secuencia del SDK de AMD.
    - Reinicio por cambio de tamaño, salto de cuadro o corte de cámara (más de 400 unidades o más de 40°).
    - Modo «native AA» (1080p → 1080p) cuando la escala ya es 1.5.
  - Decisión (usuario, 23/11): replicar este diseño con código propio. Es la fase 4c.2 del renderer nativo (`documentos/PLAN-FUNCIONES.md`), que además da el 1.5x sin reescribir los 33 shaders de Xenia.
- **Pack HD de aviones instalado** (instalación ECD358BA4BDB, 437 texturas):
  - 36 texturas de modelo a 2x. Se quitaron las pequeñas o casi transparentes, que son textos que el juego genera al vuelo.
  - Los 11 atlas de letras del pack de menús se rehicieron con Lanczos (`remaster/fuentes.txt`), porque Real-ESRGAN deformaba las letras.
  - La caché de letras dinámica `cF2CEEC7947EE4DD6` se sacó del pack (`remaster/quitadas`).
  - Las letras raras del hangar a los 89 s («MI8DOJ7») son la **animación de texto del propio juego**: salen igual sin pack.
  - Prueba `registros/prueba-20261123-073246`: el avión se ve y no hay avisos de reemplazo.
- **Instalado ECD358BA4BDB** con todo lo anterior, más Configurar AC6.exe (compilador, cierre con Fin/BACK y 120 FPS).

- 24/11/2026 (entorno Vulkan): misiones 2-15 funcionan en modo todo; 6, 11, 12 y 15 comparadas e iguales a D3D12. Detalle y lo que falta en E:\AC6\AC6Recomp-vulkan\PENDIENTES.md.
- 24/11/2026 (entorno Vulkan): paridad con D3D12 (nubes, FSR 3.1, panorámica, guardado rápido); 88,2 FPS con los ajustes del usuario. Detalle en E:\AC6\AC6Recomp-vulkan\PENDIENTES.md.

- 24/11/2026 (entorno Vulkan): 1.5x y otras fraccionarias, FSR nativo y calidades, Lanczos, mods de texturas y pipelines precreados. Detalle en E:\AC6\AC6Recomp-vulkan\PENDIENTES.md.
- 24/11/2026 (entorno Vulkan): accesos E:\AC6\Garuda Vulkan.exe y E:\AC6\Configurar Vulkan.exe.
- 24/11/2026 (entorno Vulkan): su configurador compila para cada PC. Detalle en E:\AC6\AC6Recomp-vulkan\PENDIENTES.md.
- 24/11/2026 (entorno Vulkan): carpeta limpia E:\AC6\Garuda-Vulkan con launcher único y dos accesos en el escritorio; sin subir a GitHub.
- 24/11/2026 (entorno Vulkan): el launcher crea el permiso de firewall (red local).
- 24/11/2026 (entorno Vulkan): DLSS, XeSS y NIS integrados.
- 24/11/2026 (entorno Vulkan): la imagen se entrega a pantalla por Vulkan (opcional d3d12) y corregido el fallo al cerrar.
- 24/11/2026 (entorno Vulkan): FSR 3.1.6, NVIDIA Reflex y generación de cuadros integrados.
- 25/11/2026 (entorno Vulkan): lista de pipelines del compilador ampliada a 514.
- 25/11/2026: la versión Vulkan es la definitiva; su compilador es autónomo. Virus retirado.
- 25/11/2026 (superado): virus Mofksys en el PC (afecta a AC6Recomp); no compilar ni ejecutar hasta que el usuario limpie. Detalle en AC6Recomp-vulkan\PENDIENTES.md.
- 25/11/2026: en el entorno Vulkan, exposición estable (luminancia 1x1), luces sin parpadeo, bloques 1 y 2, F4 y configurador simplificados; instalado en Garuda-Vulkan. Detalle en AC6Recomp-vulkan\PENDIENTES.md.
- 10/12/2026 (entorno Vulkan): cinemáticas del motor a su ritmo tras las cargas (iban a ~7x y montaban subtítulos), precarga en segundo plano del disco (ISO, traducción y shaders) para disco mecánico y SSD, imagen de carga del launcher centrada; setup y zip rehechos. Detalle en E:\AC6\AC6Recomp-vulkan\PENDIENTES.md.
- 10/12/2026 (entorno Vulkan): «OPCIONES DEL PORT» en el menú principal del juego (en lugar del bazar de Xbox LIVE) y BACK abre el menú del port en informe, hangar y demás menús; la precarga del disco cede el disco al juego. Detalle en E:\AC6\AC6Recomp-vulkan\PENDIENTES.md.
- 10/12/2026 (entorno Vulkan): sin tirones al cambiar de pantalla en los menús (el cierre de la partida, con su volcado a disco, ya no bloquea el candado global del kernel ni el vblank); setup y zip rehechos. Detalle en E:\AC6\AC6Recomp-vulkan\PENDIENTES.md.
- 10/12/2026 (entorno Vulkan): tirón al empezar la misión reducido (las texturas nuevas se preparan en paralelo y la memoria de vídeo para texturas se reserva al arrancar: lote de 200 a ~75 ms); setup y zip rehechos. Detalle en E:\AC6\AC6Recomp-vulkan\PENDIENTES.md.
- 10/12/2026 (entorno Vulkan): la cola de temporizadores ya no gira en vacío (7 % de un núcleo menos) y la precarga del disco se para en vuelo (sin tirones por lecturas en el HDD); setup y zip rehechos. Detalle en E:\AC6\AC6Recomp-vulkan\PENDIENTES.md.
- 10/12/2026 (entorno Vulkan): rendimiento de los menús medido: 60 FPS sin tirones, 0,2 núcleos de CPU; el arranque antes del título es CPU del juego (descompresor de PAC) y se deja. Detalle en E:\AC6\AC6Recomp-vulkan\PENDIENTES.md.
- 10/12/2026 (entorno Vulkan): copia de vértices dinámicos en vuelo medida (0,7 ms de copia, límite de memoria); AVX2 y reparto entre núcleos probados sin mejora y deshechos. Detalle en E:\AC6\AC6Recomp-vulkan\PENDIENTES.md.
- 10/12/2026 (entorno Vulkan): las copias de vértices dinámicos van en un hilo aparte (hilo de grabación en vuelo 5,34 → 5,12 ms por cuadro; cvar ac6_vk_async_vertices); setup y zip rehechos. Detalle en E:\AC6\AC6Recomp-vulkan\PENDIENTES.md.
- 12/12/2026 (entorno Vulkan): subidos a GitHub los commits pendientes de `proyecto` (10) y `vulkan-propio` (7).
- 12/12/2026 (entorno Vulkan): arreglado el compilador del launcher (llvm-mingw fallaba en un diagnóstico que usaba la STL de Microsoft); instalado con el launcher nuevo; compilación completa con el launcher correcta (18 min); setup y zip rehechos. Detalle en E:\AC6\AC6Recomp-vulkan\PENDIENTES.md.
- 13/12/2026, noche (entorno Vulkan): Harrier con nombre completo «AV-8B Harrier Ⅱ» en el hangar y pinturas según los diseños del usuario: Garuda 1 predeterminada (base de PW en gris azulado de Garuda, ave blanca, estrellas de Emmeria), base de PW y Merc2. Falta el nombre de sus especiales en hangar y STANDBY. Detalle en E:\AC6\AC6Recomp-vulkan\PENDIENTES.md.
- 13/12/2026 (entorno Vulkan): vídeo de presentación sin ondas y remasterizado; subtítulos de la escena del tren (misión 2) sincronizados también tras la carga inicial; el motor ajusta reservas de VRAM/RAM, caché de texturas y hilos al equipo, y Reflex boost solo cuando la GPU limita; arreglado un cuelgue al cerrar; 60 FPS estables en FREE MISSION. Detalle en E:\AC6\AC6Recomp-vulkan\PENDIENTES.md.
- 13/12/2026 (entorno Vulkan): mod de estabilidad para el F-2A y el CFA-44 (`ac6_flight_stability`) terminado: actúa sobre el vector de velocidad [1312..1320]; en un tirón de 5 s pierden ~51 %, como el F-15E. Instalado `EE6A4A72CECE`.
- 13/12/2026 (entorno Vulkan): subidos a GitHub los commits pendientes de `proyecto` (4) y `vulkan-propio` (2).
- 13/12/2026 (entorno Vulkan): menú F4 rehecho con el estilo de los menús de AC6; instalado `B95CF046CD33`.
- 13/12/2026 (entorno Vulkan): mod de estabilidad reforzado (F-2A y CFA-44, −33 % en giros de alta G); instalado `01F7FF827849`.
- 13/12/2026 (entorno Vulkan): Harrier con el acabado de AC6 (difusa plana con líneas de panel, brillo con grano); estudiado qué hace falta para un 16.º avión en el hangar (registros de 400 B por avión en la partida, el 15 fijo en ≥19 funciones).
- 13/12/2026 (entorno Vulkan): Harrier: estudiados el tren (PW no trae tren principal; se usará el del F-2A) y los anclajes de armas (puntas de ala y pilones especiales del F-2A frente a los 4 pilones por ala del Harrier); el escritor de modelos puede conservar objetos originales.
- 13/12/2026 (entorno Vulkan): F-2A devuelto a su estado original (el Harrier ya no se construye sobre su hueco salvo en prueba local); plan por fases para el Harrier como 16.º avión con su propio tren.
- 15/12/2026 (entorno Vulkan): subidos a GitHub los commits pendientes de `proyecto` (`cee054e4`) y `vulkan-propio` (`3072db10`): quinta vuelta del Harrier.
- 17/12/2026 (entorno Vulkan): revisión del estado: hay trabajo sin commit ni verificar (presentación acompasada con el monitor, VTOL tipo helicóptero, puntos de lanzamiento por id de arma); anotado. Detalle en E:\AC6\AC6Recomp-vulkan\PENDIENTES.md.
- 17/12/2026 (entorno Vulkan): VTOL del Harrier como helicóptero, íconos de armas automáticos por arma para los aviones del mod y presentación acompasada con el monitor (0 refrescos repetidos) verificados; esperas del kernel sin memoria dinámica; con el modo rendimiento el juego arranca sin esperar la lectura del disco mecánico (2,2 s hasta «Pulsa Start», antes ~22 s); guion de pruebas por pantallas del menú y cifras del menú Rendimiento en las pruebas; sesión de 10 min estable a 60 FPS. Instalado `68112B76FB52`. Detalle en E:\AC6\AC6Recomp-vulkan\PENDIENTES.md.
- 17/12/2026 (entorno Vulkan): subidos a GitHub `proyecto` y `vulkan-propio`; setup y zip rehechos con el código del 17/12.
