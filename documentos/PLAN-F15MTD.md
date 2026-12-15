# Plan: F-15 S/MTD como avión 17

Escrito el 15/12/2026 (13:55). Objetivo: un F-15 S/MTD completo en el hangar, al lado del F-15E y del Harrier
(avión 16). Tiene que verse, sonar, volar y comportarse como un avión más del juego, sin tocar el F-15E de serie.
Referencia visual: la guía de modelado del usuario (vistas del FS15MTD de Project Wingman). Project Wingman es solo
referencia: no se copia nada suyo.

## Decisión de base: el anfitrión es el F-15E

El Harrier se montó sobre el F-2A con un modelo hecho entero por código, y por eso hubo que reescribir el esqueleto,
las animaciones, la cabina, las sombras y el tren. El S/MTD es un F-15 y el anfitrión será el **F-15E** (avión 8,
modelo 378, pinturas 379-381). De él se aprovecha todo lo que ya encaja: esqueleto, animaciones (tren, timones,
alerones, estabilizadores, aerofrenos), cabina de primera persona, sonido, puntos de las armas, efectos del motor y la
vista lejana. Solo cambia la geometría del exterior y lo propio del S/MTD.

## Estado (15/12/2026, 13:55)

- `herramientas/aviones-adicionales/f15mtd.py`:
  - vistas de Blender del diseño;
  - `--prueba-en-hueco PAQUETE`: el S/MTD escrito encima del F-15E (solo para pruebas locales).
- El exterior del F-15E se reescribe así:
  - el cuerpo (objeto 0, hueso raíz) pierde las toberas redondas y gana las piezas propias en su polígono 0;
  - los pétalos de las toberas (`nzln*`, 60 objetos) y los pilones (`swp*`) quedan ocultos.
- Piezas propias:
  - toberas 2D rectangulares, con conducto oscuro y rejillas de reversa;
  - canards tipo F/A-18, con 20° de diedro.
- **Visto en el juego** (`prueba-20261215-134724`, misión 1): vuela, 59,7 FPS, y las toberas rectangulares se ven
  desde la cámara de persecución.
- Las toberas ya salen en gris metálico oscuro (a las 13:51 eran casi blancas; `prueba-20261215-135127`).
- Defectos a la vista:
  - siguen los tanques conformados (CFT) del F-15E;
  - pintura, lejano, sombra y silueta del HUD siguen siendo los del F-15E.

## Fases

### Fase 1 — Modelo exterior terminado (1-2 sesiones)

1. **Toberas.** Ya en gris oscuro (un texel parejo de la difusa). Falta el quemado hacia la salida: una textura
   «mecánica» como la del Harrier (`me.cambiar_texturas`). Flaps de arriba y abajo con el grosor justo, y
   las rejillas más marcadas. Comparar con la guía del usuario (vista trasera).
2. **Canards.**
   - Comprobar en el juego la posición y el tamaño contra la guía (vistas de lado y de arriba).
   - Decidir si se mueven: el hueso del estabilizador gira sobre su propio eje y no sirve tal cual. Se puede
     enganchar el canard a un hueso libre o a uno de los pétalos, que quedan sin uso, y escribir su animación con
     `animaciones.escribir`. Opción mínima: fijos.
3. **Sin CFT.** El F-15E lleva los tanques soldados al costado. Hay que quitar sus triángulos (laterales bajo el
   ala, de z ≈ -1 a 5) y cerrar el costado con una superficie propia por secciones (como las tomas del Harrier), con
   la pintura del costado del F-15E.
4. **Biplaza de serie.** El S/MTD era un F-15B y la cúpula del F-15E ya es biplaza: sirve sin cambios.
5. **Vistas fieles:**
   - lejano (hijo 16): reducirlo a partir del exterior nuevo;
   - sombra (hijo 13, volumen): `volumen_sombra.volumen` del exterior nuevo;
   - silueta del indicador de daños (hijo 5, `silueta_hud`): con canards y toberas cuadradas.
6. Prueba: hangar (giro de 360°), vuelo de persecución, aterrizaje y cinemática de despegue, en el hueco del F-15E.

### Fase 2 — Pinturas (1 sesión)

**Hecho en parte (15/12, 17:50):** `pinturas_smtd.py` con S/MTD gris, NASA ACTIVE y nocturna en los tres huecos del
F-15E. Faltan las fichas (nombres) y las de más cuando haya filas propias (fase 4).
**15/12, 20:45:** Garuda = la pintura de serie del F-15E (pedido del usuario), en el hueco 379; S/MTD 380, ACTIVE 381;
la nocturna espera filas propias. Toberas rehechas con las fotos del usuario (metal oscuro, juntas, rejilla grande).

- La difusa del F-15E (1024², `PINTURAS[0]` (0,3)) ya trae el reparto de UV. Las pinturas propias se hacen
  repintando esa difusa por zonas: máscaras sacadas de las UV de cada objeto, y la suciedad y los paneles se
  conservan multiplicando.
- Propuesta de esquemas:
  - **S/MTD 1988-1991** (el de las pruebas);
  - **ACTIVE de la NASA** (blanco, rojo y azul, años 90);
  - **Garuda** (como las del juego);
  - **gris de superioridad aérea**;
  - una nocturna oscura.
- La ficha de cada pintura (`ficha.py`): nombre, y la descripción del S/MTD en inglés.

### Fase 3 — Vuelo y armas (1 sesión)

- **Estadísticas.** Proporciones sobre el F-15E de AC6, como hizo el Harrier con el F-16C:
  - un poco menos de velocidad punta (el peso de las toberas);
  - más régimen de giro y de cabeceo a baja velocidad (canards y vectorización);
  - mismo empuje.
  - Fuente de números: tablas del FS15MTD de Project Wingman (solo números, en la receta) o valores propios.
  - **Decidido (15/12, usuario): las de PW.** `DB_Aircraft` -> `BaseStats`: F-15SMTD 3200/120/190/110/15 frente al
    F-15E de PW 2500/75/200/100/12,5 (`PW_SMTD`/`PW_F15E` en `f15mtd.py`; pasan a `recetas/f15mtd.json` en la fase 5).
    En AC6 salía muy rápido; **adaptado (17:40, usuario: jugable y parecido a PW, con datos reales)**: `AJUSTE_SMTD`
    = velocidad ×1,12, aceleración ×1,20, alabeo ×0,95, giro ×1,10, guiñada ×1,20.
- **Especiales (decisión del usuario, 15/12/2026): repertorio propio** con bombas grandes, misiles aire-aire
  múltiples y QAAM: **QAAM (6), XMA6 (3), FAEB (1), GPB (15)**. El S/MTD real no llevaba armas (era un demostrador);
  en Ace Combat 7 (DLC) lleva HPAA, FAEB y HVAA. Cuentas propuestas, a la medida de las de serie (volcado del
  hangar con `--ac6_aircraft16_log`): QAAM 24 (serie 15-40), XMA6 48 (30-72), FAEB 24 (25), GPB 32 (20-65);
  misiles 160 (F-15E 180). Se usa la máquina del Harrier (`kRepertoire`, iconos, textos de WEAPON SELECT).
- **Vectorización** (opcional, fase 6): en AC6 no existe. Se podría parecer a ella con más giro en LB+RB o con la
  tobera animada (los flaps siguiendo al timón de profundidad).

### Fase 4 — Avión 17 en el código (2-3 sesiones; el trabajo grande)

**Hallazgo (15/12, 21:05):** la lista del hangar es la película «acSelect» (recurso 227) con 15 renglones; el renglón
16 del Harrier usa los nombres de pieza `txt_A_0..15`, que la película ya trae (`AddMenuRow`). Para un renglón 17 haría
falta `txt_A_16`, que no existe, y el juego busca los nombres en tablas ordenadas donde no se puede añadir al final.
Dos caminos:
- **A. Renglón 17:** reordenar la tabla de nombres de la película (o reutilizar otro nombre libre) y repetir todo
  `ac6_aircraft16.cpp` para un segundo invitado (descriptor `Guest`, nodos, registro, misión, WEAPON SELECT). Varias
  sesiones y riesgo en el menú.
- **B. Variante del F-15E:** el S/MTD sale en el mismo renglón del F-15E, como pinturas propias detrás de las tres de
  serie (pinturas 4-7: Garuda, S/MTD, NASA ACTIVE, nocturna); con una de ellas elegida, el modelo, el nombre
  («F-15 S/MTD»), las estadísticas y las especiales pasan a ser las del S/MTD. Reutiliza el mecanismo de pinturas de
  más (923 + 32·8 + n) y el cambio de recursos por número; no toca la película. Mucho menos código.
Pendiente de decisión del usuario.

Hoy `ac6_aircraft16.cpp` (2081 líneas) es de un solo avión. Tiene 15 usos de `kHost` y 31 de las constantes del
renglón (menú 15, filas 926.., números 3000/3100, `avion16.txt`).

1. **Descriptor por avión invitado:**
   `struct Guest { host, menu_id, virtual, virtual_host, short_name, full_name_text, repertoire?, icons?, vtol, file }`,
   y una tabla `kGuests[]` con el Harrier y el S/MTD.
   - Primer paso, sin cambiar el comportamiento: el Harrier pasa a ser `kGuests[0]`. Se compila y se prueba el
     Harrier entero (hangar, WEAPON SELECT, misión, VTOL, compañero).
2. **Paquete con varios aviones:** hoy las filas del paquete van seguidas (926 = modelo del Harrier, 927.. sus
   pinturas). Hay que saber qué filas son de quién:
   - `AC6AV002` con un campo «fila de la plantilla» por entrada (el modelo 378 dice que es el F-15E);
   - o una sección de índice con el número de filas de cada avión.
   - `ac6_aircraft_mods.cpp` lo lee y `ac6_aircraft16.cpp` reparte las filas.
3. **Lista del hangar:** un segundo nodo propio (detrás del Harrier), con sus compras y precios simulados igual que
   el 16.
   - El menú (recurso 227) tiene 17 cuadros por avión en `wp_icon_*` (aviones 0-16). Hay que comprobar qué cuadro
     usa el 17: si el guion lo pide por id, va al del anfitrión (F-15E), como el Harrier al del F-2A.
4. **Números virtuales propios** (p. ej. 3200.. y 3300.. para el F-15E de serie). Así la caché del hangar nunca
   confunde el S/MTD con el F-15E, ni el F-15E del compañero con el S/MTD.
5. **Misión:** redirigir 378-381 (y las pinturas de más, 923 + 32·8 + …) a las filas del S/MTD solo cuando lo lleva
   el jugador o el compañero.
6. **Partida:** `avion16.txt` pasa a guardar los dos aviones (formato con clave por avión), y lee el archivo viejo
   tal cual.
7. **Textos:** nombre corto «F-15 S/MTD» y nombre completo, en la tabla de textos (como `kShortName`/`kFullNameText`).
8. Pruebas:
   - el Harrier, sin regresiones: `vuelo-avion -Pasos 7`, `vuelo-vtol`;
   - el S/MTD: `vuelo-avion -Pasos 8`;
   - el F-15E de serie, intacto: `-Pasos 0`;
   - el compañero con cada uno;
   - cambiar de avión en el hangar varias veces (memoria del hangar).

### Fase 5 — Construcción y paquete (½ sesión)

- `recetas/f15mtd.json`:
  - hueco F-15E (378, 379-381);
  - pinturas y ficha;
  - estadísticas;
  - `"modelo": "f15mtd"`, para que `construir.py` llame a `f15mtd.exterior_juego` en lugar de `modelo_propio` +
    `harrier.montar`.
- `construir.py` admite los dos tipos de receta; el paquete único lleva los dos aviones.
- El instalador y el launcher siguen generando el paquete en el equipo del usuario (datos de su disco): nunca va al
  repositorio ni al zip.

### Fase 6 — Pulido (1 sesión)

- Animación de las toberas (flaps con el timón de profundidad, reversa al frenar en tierra) y de los canards.
- Efecto del motor (postquemador) recolocado en la boca rectangular, si se ve redondo.
- Cinemáticas de la campaña con el S/MTD (compañero y jugador).
- Setup y zip nuevos; PENDIENTES, RESUMEN y TRASPASO.

## Decisiones del usuario (con propuesta por defecto)

1. **Especiales:** repertorio propio QAAM, XMA6, FAEB y GPB (decidido el 15/12/2026).
2. **Pinturas:** las cinco de la fase 2.
3. **Canards y toberas móviles:** sí, en la fase 6. Mientras tanto, fijos.
4. **Nombre en la lista:** «F-15 S/MTD».

## Orden de trabajo

Fase 1 → 2 → 4 → 5 → 3 → 6.

- El código (fase 4) va después del aspecto, porque el hueco de pruebas deja ver el avión sin él.
- El vuelo (fase 3) va después de la fase 5, porque las estadísticas viven en las pinturas que escribe `construir`.

Cada fase termina compilada, probada en el juego, instalada y documentada.
