---
name: ac6-aviones-adicionales
description: "Mod «Aviones adicionales»: Harrier (avión 16) y F-15 S/MTD (avión 17, 16/12: armas propias, contadores, toberas y canards animados por canales, 6 pinturas; plan PLAN-SMTD-PULIDO.md)"
metadata:
  node_type: memory
  type: project
  originSessionId: ae27a223-d7f1-423d-965e-256729deae2c
  modified: 2026-12-15T06:31:18.183Z
---

Mod pedido el 13/12/2026: aviones de Project Wingman en AC6, extensible (una receta por avión en
`herramientas/aviones-adicionales/recetas`). Primero el Harrier (AV-8). Desde el 13/12 noche ya NO ocupa el hueco del F-2A: `construir.py` solo lo hace con
`--prueba-en-hueco` (prueba local). El Harrier lleva su PROPIO tren (bicicleta + ruedas de ala), nunca el del F-2A.

- **Decisión del usuario (13/12 noche):** el Harrier se AGREGA a la lista como avión nuevo (16.º); no reemplazar el
  F-2A. Nada del F-2A (ni estadísticas ni estabilidad): usar datos del Harrier real y de PW.
  **Why:** el usuario lo repitió dos veces, molesto. **How to apply:** cualquier atajo que reutilice el F-2A es provisional y hay que decirlo.
- Propulsión: 4 toberas laterales (Pegasus), no postquemador central; en VTOL giran hacia abajo (~98°).
- También pidió: flaps/alerones/timón y tren animados, armamento bien puesto en cada pilón, texturas finales.
- Recursos de PW: nunca al repo, setup, zip ni GitHub. **Sí va en el setup todo el código, que es propio** (pedido el
  14/12): `aviones.pak` se genera en el PC del jugador desde su ISO y su Project Wingman instalado; sin PW, sin Harrier.
  **Why:** el usuario quiere el mod incluido; los recursos son de otro juego. **How to apply:** decírselo claro al entregar.
- Pedido 14/12: llamas leves (motor poco potente), funciones que el avión tiene en PW, cabina completa con vidrio
  transparente e instrumentos FHD; el setup nuevo debe llevar también la estabilidad (F-2A y CFA-44) y el F4 nuevo.
- Pintura predeterminada «Garuda 1»; texturas al nivel de AC6 (remaster.py).
- VTOL (decidido): LT a fondo + L3 o tecla H activa/desactiva; RT sube, LT baja, stick mueve, LB/RB giran.
- Pedido 13/12 noche: que se vea «súper bien» en hangar y en vuelo; tren, armas en los pilones del Harrier y
  especiales de ataque a tierra; estadísticas del Harrier PERO estabilidad buena para giros de alta G (única excepción).
- PW sí trae tren (`AV8Gear`) y cabina (`AV8Cockpit`) en mallas aparte (corregido el 14/12).
- En vista de cabina el juego dibuja el hijo 16 del modelo, que debe llevar solo alas; materiales de la cabina = MATE, hijo 21.
- Cabina montada 14/12 con `cabina.py` (AV8Cockpit, atlas 4096 en 0x1000FA08-0A); vista en vuelo, falta instalar.
- Especiales (decidido 13/12 noche): repertorio XMA4/XAGM/UGB, se llevan 2; en vuelo L3 sin LT abre el selector y
  la cruceta elige (sustituye a las órdenes al compañero). Hecho e instalado. Las llamas están hechas (14/12), sin instalar.
- Despegue vertical desde la pista: probado el 14/12. Estado al día en `AC6Recomp-vulkan/PENDIENTES.md`, sección 14/12.

- **Decisión del usuario (14/12 tarde): mod INDEPENDIENTE, sin Project Wingman instalado.** Fuera la sección de PW
  del launcher y del setup. Modelo propio por código (`modelo_propio.py`, medidas del AV-8B); PW y la guía de
  modelado que pasó el usuario (secciones nariz/cabina/hombro/cola, toberas con tambor) solo como referencia visual:
  nunca copiar ni derivar geometría o texturas de PW. **Why:** «necesito un mod independiente». **How to apply:**
  cabina, tren, texturas y sonido también propios; lo que siga usando PW es provisional y hay que decirlo.
- **Aclaración del usuario (14/12, más tarde):** modelo PROPIO desde cero, pero SÍ se puede tomar de PW: el diseño
  de los skins (repintado propio que reproduce sus esquemas), las estadísticas (para que vuele como en PW) y el
  diseño de la cabina/carlinga para la primera persona, como referencia para hacer la propia. **Why:** «no es
  robarle nada», y la cabina y los skins desde cero son demasiado trabajo. **How to apply:** mirar PW localmente,
  replicar con código propio; los archivos de PW no se copian al paquete, repo ni setup.
- Hecho 14/12 tarde e instalado (`11D7CE8C3012`): quitada la opción «Fin cierra el juego» (port y launcher) y
  añadido el selector de iconos de botones en el launcher (`ac6_pad_glyphs`, compartido con el menú F4).

Relacionado: [[ac6-datos-aviones]]
- Sonido (13/12): banco nub de 19 sonidos en el hijo 7 del modelo; motor = huecos 3,4,7,8,11,12 (PCM 22050 BE), postquemador 6,10,14. Desde el 14/12 mañana el motor es sintetizado (`motor_propio.py`), sin PW.
- 14/12 (noche): el usuario recordó que es el mod «Aviones adicionales»: TODOS los aviones que se agreguen van en ese mismo mod/paquete (una receta por avión en `recetas/`, un solo `aviones.pak`), cada uno con su propio espacio (filas nuevas, sin pisar otro avión). Densidad original del modelo (nada de recortar mallas): desde el 14/12 `ndxr_escribir` escribe tiras largas (65535 índices por polígono). Blender 5.3.1 instalado por el usuario (Microsoft Store: `C:\Program Files\WindowsApps\BlenderFoundation.Blender_5.3.1.0_x64__ppwjx1n5r4v9t\Blender\blender.exe`, se usa en modo -b con guiones Python) para revisar y refinar modelos, texturas y vistas.
- **14/12 08:00: Harrier TERMINADO** (8 pinturas, cabina, tren, VTOL, sonido propios; instalado y en el setup). El usuario tiene ideas de OTROS aviones: esperar a que las diga.
- Para el próximo avión: materiales del exterior = MATE de cada pintura, hijo (0,1), no el NDXR; pinturas 4.ª+ = recurso 923+32·avión+p (vía DLC, hay que servirlas en hangar y misión, y su munición); tren actor+10108; ficha ACC = hijo 1; fm+1320 en km/h y el HUD en nudos.
- NTXR: los datos de cada textura empiezan en cabecera + campo +0x20 (múltiplo de 4096), SIN sumar 32; el error se corrigió el 14/12 11:30 (daba puntitos y textos ilegibles). Silueta de daños del HUD = hijo 5 del modelo (128x128 ARGB, dibujo en el alfa), `silueta_hud.py`.
- Para ver la cabina en pruebas: `vuelo-avion.ps1 -Mas '90s:RS*0.3s','92s:RS*0.3s'` (segundos sin prefijo; con ^ no entra en vuelo) y `--ac6_screenshot_full=true`.
- Controles: L3 corto = selector de especiales; L3 mantenido = tren; LT+L3 o H = VTOL; en la partida de pruebas, en pista acelera RB.
- Lista del hangar (14/12, 14:05): el menú (recurso 227, «SWG» acSelect) trae 15 renglones fijos; el del Harrier se añade en memoria (`AddMenuRow`). Cada avión nuevo necesita su renglón: mirar SIEMPRE la lista entera en una captura, no solo el avión elegido (el Harrier pisaba el renglón del F-2A y se dio por bueno). Formato en PENDIENTES.
- El launcher instalado puede recompilar y reponer un `aviones.pak` viejo: rehacerlo siempre (instalar.ps1) tras tocar código o herramientas.
- **14/12 21:15: segunda vuelta del Harrier instalada** (paquete e393eecb0fc8): dos conjuntos de especiales (UGBL+RCL, XMA4+XAGM) elegidos en el hangar, SELECT cambia en vuelo (L3 corto = VTOL, ya no selector), luces en su sitio (tabla 0x82765B30, gancho 822AC800). Falta probar UGBL/RCL en vuelo y el subtítulo con letras al azar bajo XMA4+XAGM.

Tercera vuelta (14/12, 23:10, instalada): VTOL en la cruceta derecha (L3 mantenido = tren, RS = cámara del juego, pedido
del usuario); el cambio de especial ya no llama a 82230A68 (provocaba el salto); brillo casi uniforme (no igualar a los
percentiles del F-2A); sombra con celdas de 7 cm (5 cm ya no cabe en un polígono); tomas en «D» de labio fino. Queda:
rayas finas de sombra vistas desde arriba.

Cuarta vuelta (14/12, 23:55): la sombra del avión es un volumen de sombra (`*_SVM`, caras planas + aristas de grosor
cero, cerrado): `volumen_sombra.py`; si se rompe salen rayas translúcidas. Canales de animación del avión: 0-1
estabilizadores, 4-5 alerones, 13 toberas (`--ac6_harrier_canales`). VTOL: RB/LB velocidad, LT/RT giro, stick izq.
vertical. RS no cambiaba la cámara por `ac6_pad_remap="RS=LS"` del usuario: mirar esa cvar ante botones «que no van».

Quinta vuelta (15/12, 01:50, instalada): armas SUELTAS por decisión del usuario (las cuatro en WEAPON SELECT, hasta
dos en la combinación que elija; la partida guarda la última y `avion16.txt` la anterior). VTOL desde el 15/12: stick
izq. = moverse, RB sube, LB baja, LT/RT giro (sustituye lo de la cuarta vuelta); tren solo a <200 m en VTOL. Toberas:
canal 13 negativo = abajo (el juego pone 0..1 en cinemáticas). Garuda 2 lleva el Harrier (`SelectedAny`). La sombra
clara/«fantasma» de la cinemática del despegue también la tiene el F-16C: es del renderer, no del avión.
Sexta vuelta (15/12, 03:40), pedido del usuario: WEAPON SELECT en DOS PASOS (1.ª confirmación no avanza; la misma otra
vez = sola en 6 pilones; B en el 2.º paso deshace); PILONES FIJOS según el hangar: MSL fuera (3,94), 1.ª especial en los 4
del medio, 2.ª en los 2 interiores (se reescribe el esqueleto al cargar el modelo, `ArrangeSkeleton`); silueta del HUD
con la carga dibujada (`DrawStores`, mosaico Xbox en C++). VTOL: toque de L3 entra/sale, cruceta vanilla, SIN entrada
automática (el Harrier entra en pérdida). Ojo: el juego escribe en la partida la especial RESALTADA, no la confirmada.
Aterrizaje en VTOL fuera de pista sin daño HECHO (15/12 04:30): los choques de 82233208 piden daño con bit 1 de actor+548 (+556 cantidad); en VTOL se anula y se apoya donde tocó (`AfterContacts`). Pruebas de aterrizaje: misión 1 sobre la ciudad (VTOL a 112 s; antes está el mar). Falta: vista previa en el hangar e icono UGB.
Cinemática del despegue: solo en campaña nueva (`probar.ps1 -Ruta mision1_cine -Segundos 330`), la misión libre empieza en el aire.
- **15/12, 21:35: F-15 S/MTD = avión 17**, renglón propio (decisión del usuario frente a «variante del F-15E»). `ac6_aircraft16.cpp` es ahora multi-invitado (`struct Guest`, `kKinds[]`, `Use`/`t_g`): todo gancho nuevo debe elegir su invitado; lo exclusivo del Harrier (repertorio, 2 especiales, pilones, luces, HUD) solo con `HarrierGuest()`. Paquete AC6AV002 con lista {plantilla, primera fila, filas}; orden por `"orden"` de la receta. Textos libres «----» del bloque inglés: 993, 2252 (Harrier), 2268, 2284 (S/MTD); quedan 1042, 1043, 1289, 2288 para otro avión. Letras: elegir de la MISMA fuente que el texto de referencia.
- **16/12, 01:00: S/MTD casi terminado.** `struct Loadout` por invitado (S/MTD: QAAM/XMA6/FAEB/GPB, dos por salida como el Harrier). Contadores SORTIE/DESTROYED por jugador·avión·pintura en ranura+1252 (16 B), sumados por 822CC520: cada invitado los guarda en su txt (líneas «e»). Tabla nombre-de-hueso -> canal en 0x82671418 (vct 7/8, cnd 9/10, spl 11/12, nzln 13): para animar algo nuevo, renombrar huesos sin uso (`NOMBRES_TOBERA`) y escribir el canal desde el port (`Vectoring`). Color de las llamas = def +140..+156 (copia propia por def). Pinturas pedidas con fotos: NASA 837, EUROPE I, DESERT. Las «letras cambiadas» de las capturas (principio bien, resto al azar, mismo largo) son la ANIMACIÓN de texto del juego, no un fallo: ya se investigó dos veces (RESUMEN lo decía); no buscarlo de nuevo.
- **16/12, 04:10: armas por papel.** El juego dispara UN arma por punto de lanzamiento: cada especial lleva los puntos que dispara (`Loadout::points` {1.ª, 2.ª, sola}; QAAM 2, XMA4 4/2/4, XAGM y XMA6 6/2/6 en racks, bombas/cohetes 4/2/6). El indicador del juego junto a la silueta (íconos grandes) NO sale de los puntos (XAGM 2+2 con 6): pendiente buscar su origen. Las especiales cambian en los pilones con BACK (el juego muestra solo el modelo elegido): pendiente dejarlas fijas. En guiones: el cambio de arma en vuelo es **BACK**; los pasos `!` son en tiempo ABSOLUTO y solo valen en vuelo (vuelo empieza ~s 99), los `^` se cortan al despegar. NASA ACTIVE = «ACTIVE STRIPES <PACK01>» del DLC del F-15E del usuario (`dlc.py`, STFS en `juego/dlc`, clave xor buscada en 256). AC7 instalado en `D:\STEAM\steamapps\common\ACE COMBAT 7` (S/MTD del juego): solo referencia, sin copiar archivos.
- **16/12, 05:15: toberas.** Tabla (0, 3): entradas de nombre (0x10010: fichero, texto) y uniones (0x20010: hueso<<16 |
  entrada); el canal sale de las 4 primeras letras del nombre (tabla del juego 0x82671418, completa en f15mtd.py).
  Canales 11/12 (spl) van 0..1 (fotograma 100×v); 7/8/9 van -1..1. La tabla de huesos no se relee en vuelo; para
  cambiar padres hay que rehacer listas de hijos y hermanos (`animaciones.reordenar_hijos`). Adornos de armas: al
  final del plan (pedido del usuario).
- **16/12, 05:55: indicador junto a la silueta** = sprites del HUD (no la textura (5,)): 82238948, MSL 198+52·X, especial
  202+52·X+12·S (6 íconos + 6 rellenos); registro 8224E600 +20 = x, y, u, v, ancho, alto. `IndicatorDraw` los arma solo
  mientras dibuja. En guiones los botones van SIN valor (`!106s-106.3s:BACK`, `RB`); `BACK=1`/`RB=1` se ignoran.

- **16/12, 06:40: HUD nítido.** Silueta HD: 512 alfa tras `SILHD512` al final del hijo 5; `remaster::SetDynamic(huella
  XXH3 de los 64 KB de 128, imagen RGBA 28)` desde `DrawStores`. Letras: atlas del HUD `c93FC4C683E4720DD` (entrada 1)
  y otras 3 en `receta-texturas.json`. Las pruebas no llevan `remaster`: pasar `--ac6_remaster_dir=<juego>/remaster`.
  Calor al ralentí: el penacho no se dibuja al ralentí aunque se fuerce `gen+196`; en la prueba de crucero el
  ralentí va de 100 a 121 s (RB desde 122 s). Falta solo un pase de distorsión en el renderer.
- **16/12, 14:15: siluetas y VTOL.** Siluetas del HUD de los 15 aviones del juego: hijo (5,) de las entradas 346-402 de 4 en
  4, clave `_128x128_m1_f6` endian 2, en la receta. VTOL: el stick izquierdo ya lo movía como helicóptero (medido 45/16/20
  m/s); ahora atrás 25 y lados 30. `vuelo-vtol.ps1` con guion de los mandos actuales (RB sube, stick, RT gira, LB baja).
- **16/12, 14:45: armas en pilones.** El juego dibuja solo las armas de la casilla montada (12 fichas de 112 B desde
  actor+8112, resueltas por 822322E0); los grupos 128-131 no cambian lo que se ve. Dos especiales a la vista = copias de
  adorno en el modelo. Prueba: `vuelo-avion.ps1 -Pasos 7 -Segundos 175 -Mas '!118s:BACK*0.2s'` con
  `--ac6_pad_hangar_weapons=1 --ac6_pad_hangar_second=-2` (XAGM + XMA4).
- **16/12, 20:05: las dos especiales en los pilones, RESUELTO sin tocar el modelo.** Los modelos de las 4 especiales
  viven en el actor (actor+6480+288·casilla); 8209E180 (dibujo del avión del jugador, actor = gestor+4104) solo cuelga
  la montada desde las fichas de actor+8112 (+0 cargada, +96 punto). Ganchos de 8209E180 y 822247F0 en
  ac6_aircraft16.cpp dibujan la otra casilla: 82224630 (punto por id) en un actor de mentira, 822299E8/82229D38
  (posición/giro, solo leen actor+32..+96 y el punto), 82224640 + 822247F0 con la vista (r1+176 del juego). Sin
  verificar: esconder las disparadas (XAGM no sale sin blanco de tierra). En el dibujo no hay `Use`: no llamar L()/G()
  (cuelgue por puntero nulo). DLC del usuario = pinturas de aviones 0-14 + misiones, sin aviones nuevos.
- **Setup (16/12, 20:40):** el mod NO va como archivo en el setup/zip (lleva datos del disco): la primera compilación
  lo arma con el paso «aviones» de generar.py (construir.py + recetas desde GitHub, solo lee la ISO) y el launcher lo
  copia a mods/aviones-adicionales/ (ruta por defecto de ac6_aviones_adicionales_file). NASA ACTIVE solo si hay DLC.
