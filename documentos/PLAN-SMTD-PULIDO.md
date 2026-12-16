# Plan de pulido: armas de los aviones adicionales y F-15 S/MTD (16/12/2026)

Pedidos del usuario del 16/12/2026 (madrugada), en un solo plan. Se hace **un punto por vez**. Después de cada uno:
compilar, probar (sin sonido, mando virtual, una prueba por vez), instalar, anotar en `PENDIENTES.md`/`RESUMEN.md`,
commitear las dos ramas y respaldar. **No subir a GitHub** sin que el usuario lo pida.

Referencias: Ace Combat 7 instalado (`D:\STEAM\steamapps\common\ACE COMBAT 7`, el S/MTD es un avión del juego; mods del
usuario en `Game\Content\Paks\~mods`) y Project Wingman. **Solo como referencia (números, comportamiento): nunca se
copian sus archivos** al paquete ni al repo. GIMP instalado por el usuario para texturas y láminas.

## 1. Armas de los aviones adicionales — HECHO (16/12, 03:50; instalado `56CC4F9996A5`, paquete `7732E66A8BFA`)

- Cada especial lleva tantos puntos de lanzamiento como blancos fija (`Loadout::salvo`): el juego dispara uno por
  punto (XAGM fijaba 6 y disparaba 4; la XMA4 de segunda llevaba 2). Si no caben en los pilones: racks de 2 o 3.
- La silueta del HUD muestra la misma cantidad que el avión, con un dibujo por tipo: MSL, aire-aire (XMA, QAAM),
  aire-tierra (XAGM), bomba (UGB, FAEB, GPB) y contenedor de cohetes (RCL).
- Probado en vuelo (`prueba-20261216-033614`): «pilones con XAGM en el medio y XMA4», 3 + 2 por ala.

## 1b. Puntos exactos por arma (pedido del usuario, 16/12 04:05) — HECHO (regla final abajo; instalado `DB06C011A1E9`)

- El indicador del juego junto a la silueta (los misiles grandes) dibuja uno por punto del arma elegida: con QAAM
  salían 4-6 y disparaba 2. Cada arma lleva **exactamente** sus puntos aunque sobren pilones: QAAM, bombas y
  cohetes 2 (uno por ala), XMA4 4, XAGM y XMA6 6. Avión, silueta e indicador muestran lo mismo que dispara.

### Regla final de carga (solo aviones del mod; une lo acordado el 15/12 con lo pedido hoy)

Del 15/12: MSL siempre en los exteriores; la 1.ª especial en los 4 del medio; la 2.ª en los 2 interiores, de a 2;
una sola especial en los 6, con salva de hasta 6. De hoy: el avión, la silueta y el indicador del juego muestran
lo que de verdad se dispara. Puntos por arma según su papel (`Loadout::points`: 1.ª, 2.ª, sola):

| Arma | 1.ª (medio) | 2.ª (interiores) | Sola (los seis) |
|---|---|---|---|
| QAAM (uno por ala) | 2 | 2 | 2 |
| XMA4 (fija 4) | 4 | 2 | 4 |
| XAGM, XMA6 (fijan 6) | 6 (racks) | 2 | 6 |
| UGB, FAEB, GPB, RCL | 4 | 2 | 6 |

Si sobran pilones quedan vacíos (del medio hacia afuera); si faltan, racks de 2 o 3.

**Armas fijas en los pilones** (pedido del 16/12): al cambiar de arma en vuelo (MSL ↔ especial, 1.ª ↔ 2.ª) nada
aparece ni desaparece de los pilones; solo se esconde la carga ya disparada hasta que se recarga. Comprobarlo con
capturas antes y después de cada cambio (guion con pasos `!`, que son los que valen en vuelo).

## 1d. Pendiente de lo anterior (visto en `prueba-20261216-035546`, cambio de arma con BACK)

- HECHO (16/12, 05:55): el indicador junto a la silueta muestra lo que se dispara (`IndicatorDraw`; ver PENDIENTES).
- Las especiales cambian en los pilones al pasar de una a otra: el juego muestra solo el modelo del arma elegida.
  Deben quedar las dos a la vista siempre.
  Camino elegido: copias de adorno. La tabla de huesos no se relee en vuelo (comprobado): hace falta agregar huesos
  al esqueleto, mallas y texturas de las armas, y un canal de animación por arma para esconderlas (ver PENDIENTES).

## 1c. HUD más nítido

- Más resolución para el indicador de estado del avión (silueta de daños y armas) y para todos los textos del HUD.
- Visto a 1920x1080 con DLSS nativo (`prueba-20261216-055700`, `hud-1080p.png`): las superficies ya van a 1080p
  (escala 1,5); los íconos de misiles se ven bien; las **letras** tienen escalones de píxel y la **silueta** de los
  aviones del mod (128x128 nuestra, retocada en vuelo por `DrawStores`) se ve borrosa.
- **Hecho (16/12 06:20):** silueta de 512 y atlas del HUD, íconos de armas y fuentes en el remaster (ver PENDIENTES).
- Camino que se siguió: (1) silueta: dibujarla en el port a 4x (512x512) con las cargas y registrarla como imagen HD de la textura
  de 128 (el sistema de remaster ya acepta texturas N veces más grandes con las mismas coordenadas; la clave es el
  hash del contenido, que el port puede calcular tras `DrawStores`). (2) letras: volcar en vuelo la textura de la
  fuente del HUD (`ac6_remaster_dump` solo en vuelo) y hacerle una versión HD de bordes limpios (no Real-ESRGAN,
  que redondea la fuente segmentada).

## 2. Pinturas del S/MTD — HECHO (visto en vuelo, `prueba-20261216-034109`)

- Quitada NASA 837. NASA ACTIVE = la «ACTIVE STRIPES <PACK01>» del F-15E copiada tal cual (DLC del usuario,
  `dlc.py`); sin el DLC queda la repintada. Quedan 6 pinturas: GARUDA, S/MTD, NASA ACTIVE, NIGHT, EUROPE I, DESERT.

## 3. Estudio del S/MTD de Ace Combat 7 (referencia)

- Ubicar su modelo y sus animaciones en los `.pak` del juego; leer solo lo necesario: huesos de las toberas,
  recorridos (apertura, vectorización), cómo responden al acelerador, al cabeceo y al alabeo, canards, y la forma de
  la llama del postquemador. Anotar los números en este plan.

## 4. Bug de las toberas (capturas del usuario)

- Con el morro arriba y acelerando se ven placas naranjas planas con un aro sobre la boca de las toberas; con
  postquemador, rayitas rojas en el borde de arriba. Revisar qué caras usan el parche de fuego de la difusa
  (`FUEGO_PARCHE`) y el brillo de las rejillas (canales 11/12) y corregir.

## 5. Toberas: apertura con el acelerador

- Ralentí: más cerradas. Acelerar (RB, postquemador): se abren del todo. Frenar (LB): se cierran más. Transición
  suave (`Vectoring`, `ac6_harrier_fx.cpp`, canales 7/8).

## 6. Toberas vectoriales como las del F-22 (video del usuario)

- Se mueven con los mandos: arriba/abajo con el cabeceo y en diferencial (izquierda contra derecha) con el alabeo.

## 7. Interior de las toberas en ralentí y llama

- (16/12 06:40) El brillo que late está hecho. El calor no se puede con los efectos del juego (al ralentí no dibuja
  el penacho); haría falta un pase de distorsión en el renderer.
- Fondo de la turbina con brillo tenue que late y calor que sale; la llama del postquemador con la forma rectangular
  de las toberas 2D.

## 8. Canards

- Mejor animación: recorrido, rapidez y seguimiento del cabeceo (comparar con AC7).

## 9. Maniobrabilidad

- Giros de alta G mucho más cerrados y cabeceo/alabeo más rápidos que el F-15E (`AJUSTE_SMTD` de `f15mtd.py`, hoy
  giro ×1,10 y alabeo ×0,95). Comparar con los números de AC7 y PW; probar con LB+RB y stick atrás.

## 10. Después

- Cinemáticas de campaña con Garuda 2 en el avión del mod (diferido por el usuario). Setup y zip. Optimización del
  motor gráfico.

## 11. Pedidos del 16/12 por la tarde

- **HUD HD en el pack que arma la primera compilación desde la ISO** — HECHO: el atlas, los íconos y las fuentes
  ya estaban en la receta (comprobado byte a byte); falta subirlo a GitHub con permiso del usuario.
- **Siluetas del HUD de todos los aviones en HD** — HECHO para los 15 del juego (receta); el DLC no trae aviones nuevos (solo pinturas de los 0-14 y misiones): no falta ninguno.
- **Apertura remasterizada** — HECHO (2560x1440, `ac6_movie_hd`, paso `videos` del compilador). Los otros 3 videos
  del disco quedan para después.
- **VTOL del Harrier como helicóptero** — HECHO: stick izquierdo adelante, atrás y a los lados (medido); atrás 25 y
  lados 30 m/s.
- **Armas especiales fijas en los pilones al cambiar con BACK** (1d) — HECHO (20:05): la otra especial se dibuja desde
  el código con su modelo del actor en sus pilones (ver PENDIENTES); visto en el Harrier y el S/MTD.
- **VTOL** con atrás 25 / lados 30 medido en vuelo (20:00).
