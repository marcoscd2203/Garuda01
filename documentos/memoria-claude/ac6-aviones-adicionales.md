---
name: ac6-aviones-adicionales
description: "Mod «Aviones adicionales» (Harrier): desde 14/12 MODELO PROPIO independiente de PW (PW solo referencia visual); avión NUEVO en la lista, nada del F-2A; VTOL, 4 toberas"
metadata:
  node_type: memory
  type: project
  originSessionId: ae27a223-d7f1-423d-965e-256729deae2c
  modified: 2026-12-13T20:26:54.110Z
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
