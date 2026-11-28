# Plan: funciones al nivel de GracemeriaRecomp sin usar su código

Análisis del 22/11/2026. GracemeriaRecomp (GPL-3.0) es otro port del mismo `default.xex`,
reescrito desde cero sobre XenonRecomp + Vulkan. Nuestro port es rexglue (BSD-3).

**Regla de trabajo (sala limpia):** de su repositorio solo se usan *hechos* del juego
(direcciones, qué hace cada función del ejecutable, qué cosas hay que corregir) y las ideas de
arquitectura, que no tienen derechos de autor. No se copia ni se traduce su código; cada función
se escribe de nuevo sobre el SDK rexglue y se verifica con nuestras herramientas (`probar.ps1`,
capturas, perfiles). Es lo que se hizo con el texto europeo del disco
(`src/ac6_backend_fixes/ac6_disc_language.cpp`).

## 1. Por qué su port rinde tanto más

Nuestro port emula la GPU de la Xbox 360 como Xenia: el juego escribe paquetes PM4 en el
ringbuffer, el procesador de comandos los interpreta, emula la EDRAM (10 MB de memoria de
render) con copias entre formatos, y cada *resolve* vuelve a cargar texturas. Medido (ver
`OPTIMIZACION.md`): unos 9,4 ms de GPU por imagen a 2x, y casi todo es sobrecoste de la
emulación (transferencias de EDRAM ≈2,6 ms, unos 88 resolves por imagen, unas 655 tandas de
barreras), no los draws del juego.

Ellos no emulan la GPU: **enganchan la biblioteca D3D del propio juego** (`D3DDevice_Clear`,
`DrawVertices`, `DrawIndexedVertices`, `Resolve`, `Swap`, unas 23 funciones) y en cada draw leen
el estado del dispositivo invitado (shaders, constantes, texturas, render targets) para grabar el
equivalente en Vulkan. Cada superficie es una imagen nativa: **no hay EDRAM**, un resolve es una
copia o ni eso, y el tiling predicado se dibuja una sola vez a tamaño completo. Además graban en
otro hilo (cola de render y lista de comandos diferida), así que el hilo de render del juego casi
no paga la traducción.

### Cómo hacerlo nosotros

Ya tenemos la mitad del andamiaje: `src/d3d_hooks.cpp` sigue el estado del dispositivo D3D y
captura draws, clears y resolves por imagen (`ac6_render_capture`). El SDK trae (con licencia
BSD) el traductor de microcódigo Xenos a DXBC/DXIL, el destileado y la conversión de formatos de
textura, y el backend D3D12. Faltaría:

1. **Inventario** de las funciones D3D del juego, con nuestra captura y el registro `ac6_d3d_trace`.
2. **Renderer nuevo** (`src/native_renderer/`), en D3D12 para reutilizar el SDK:
   - shaders: el traductor del SDK, pero con las constantes leídas del dispositivo invitado;
   - texturas: la caché del SDK leyendo la memoria invitada, sin pasar por resolves;
   - render targets: una textura nativa por `D3DSurface` (color y profundidad); el resolve,
     una copia o un alias;
   - presentación: la cadena de intercambio actual.
3. **Apagar la ruta PM4** cuando el renderer nuevo esté activo: los paquetes se escriben pero la
   GPU emulada no los ejecuta, y las esperas a la GPU se contestan enseguida.
4. **Convivencia con un interruptor** (`ac6_graphics_backend = nativo | emulado`) y comparación
   de capturas imagen a imagen contra el backend actual en las 15 misiones.
5. Después, la cola de render en otro hilo.

### Experimento del 22/11: superficies sin transferencias

`ac6_native_surfaces` (SDK, `pipeline/render_target/cache.cpp`, apagado por defecto) hace que
cada render target conserve su contenido sin copias de EDRAM entre ellos, el modelo más simple de
«superficie nativa». Vuelo de la misión 1 con tu configuración: GPU 15,7 → 14,3 ms por imagen
(−9 %), **pero la imagen sale rota** (escena blanca, avión negro; `registros/prueba-20261122-203829`).
El juego sí necesita parte de esas copias: reutiliza la EDRAM entre pases (por ejemplo la escena
4x MSAA que sigue en 1x en la misma dirección). Conclusión: la clave de una superficie nativa no
puede ser la posición en la EDRAM; tiene que ser el objeto `D3DSurface` del juego, como hacen
ellos. Por eso hace falta la capa D3D.

### Fase 0 hecha (22/11, noche): censo de transferencias

Herramientas nuevas (SDK, `pipeline/render_target/cache.cpp`):
- `ac6_transfer_census`: cada 5 s, número y tiles de transferencias por tipo.
- `ac6_native_surfaces_mask`: transferencias que se saltan, por tipo (bits): 1 color→color
  igual, 2 color a más MSAA, 4 color a otro formato, 8 profundidad→profundidad, 16 color→prof.,
  32 prof.→color, 64 color a menos MSAA.
- `ac6_cvar_script` (pruebas): cambia cvars en caliente a un segundo dado, para A/B en una
  misma partida. `rt_trace` ya cuenta sus imágenes desde que se abre.

Por imagen en vuelo (misión 1, tu configuración): prof.→prof. 28 transferencias / ~4800 tiles,
color 4x→1x ~2400, color 1x→4x ~1700, color a otro formato ~570, color→prof. ~400,
prof.→color ~380, color igual ~350.

Qué hace falta (capturas en vuelo y hangar):
- Color 1x→4x (bit 2): imprescindible (sin él se rompen humo y efectos).
- Prof.→prof. (bit 8): en vuelo parece prescindible y es **la mitad de la GPU** (15,6 → 7,8 ms
  por imagen sin ella); pero en el hangar sí hace falta (sale velado). Hay dos grupos: el vaivén
  4x↔1x del pase pequeño (base 120, cadena de reducción 256→32 px) y la profundidad de la
  escena (base 720) al cambiar de MSAA o de mosaico (predicated tiling).
- El resto (4x→1x de color, formato, prof.↔color) no se ve roto en vuelo; juntos con prof.→prof.
  (máscara 125) dan 7,6 ms, pero rompen el hangar.
- Por qué prof.→prof. es tan cara: en NVIDIA no hay salida de stencil desde el shader, y cada
  copia de profundidad hace 8 pasadas más, una por bit de stencil. Probado copiar solo los bits
  que el juego lee (`ac6_stencil_used_bits_only`): AC6 lee los 8, no ahorra nada (apagado).

Siguiente (fase 1): saltar una copia de profundidad solo cuando el draw de destino no puede
depender de ella: prueba de profundidad que siempre pasa para su z (quads de la cadena de
reducción) o borrado que cubre todo lo que luego se usa. Así se gana el vuelo sin tocar el
hangar. Cada regla se valida con `ac6_cvar_script` y capturas en vuelo, hangar y cinemáticas.

### Fase 1, primer paso (22/11, noche): borrados de ancho parcial

Traza de un cuadro en vuelo (`registros/traza-vuelo.txt`): las 28 copias prof.→prof. son
- pase pequeño (base 120, pitch 5): 8 rondas de 3. En cada una, el draw `0A6D…` borra
  profundidad y stencil a 4x (z ALWAYS + stencil REPLACE 0xFF) sobre 160×192 px de un pitch de
  200 px, así que la regla de sobrescritura total no lo aceptaba; los otros dos (`D667…`,
  `30AF…`, GEQUAL) leen la profundidad a 1x y sí la necesitan.
- escena (base 720): 4 copias al cambiar de MSAA (4x↔2x/1x); sus draws leen la profundidad.

`ac6_skip_overwritten_partial_width` (por defecto sí): acepta el borrado si cubre filas desde
x = 0 y al menos la mitad del pitch; las columnas de relleno no se copian. Resultado en vuelo
(A/B en la misma partida, `registros/prueba-20261122-220143`): prof.→prof. 1,44 → 1,15 M tiles
cada 5 s, color 1x→4x 504 k → 216 k; GPU 8,7–8,8 → 8,35–8,4 ms por cuadro (≈ −4 %). Capturas
iguales en vuelo y hangar (`-220506` sin / `-220643` con). Instalado (SHA-256 4111B2FD32B2).

Lo que queda de prof.→prof. son lecturas reales (mismo surface con otro MSAA): eso ya no se
gana con reglas por draw; necesita la fase 2/4 (superficie por `D3DSurface` y resolver la
profundidad 4x→1x con un shader propio en vez de transferencia con 8 pasadas de stencil).

### Fase 1, segundo paso (22/11, 22:25): stencil por superficie

- Medido con `ac6_stencil_transfer_mask=0` (depuración, rompe el stencil): las 8 pasadas de
  stencil cuestan ≈ 1,05 ms por cuadro en vuelo (8,3 → 7,2 ms), el 13 % de la GPU.
- `ac6_stencil_bits_per_surface` (por defecto sí): por superficie (base + pitch, cualquier MSAA)
  se aprenden los bits de stencil que leen sus draws (función distinta de ALWAYS/NEVER, o
  INCR/DECR); las copias hacia ella solo pasan esos bits. En vuelo la escena (b720 p8/p16) lee
  los 8 y el pase pequeño (b120) ninguno: 8,43 → 8,10–8,16 ms (≈ −3,5 %). Vuelo y hangar bien
  (`registros/prueba-20261122-221849`, `-222159`). Riesgo: el primer uso de una superficie
  antes de que se aprenda puede perder su stencil en ese cuadro.
- Lo que queda (≈ 0,7 ms) es el stencil de la escena al cambiar de MSAA; para eso haría falta
  salida de stencil desde el shader (no hay en NVIDIA) o la fase 2/4.

### Fases del renderer nativo

0. **Censo** (siguiente paso): por imagen, registrar cada `SetRenderTarget` / `SetDepthStencil` /
   `Resolve` / `Clear` con el puntero de la superficie, su tamaño, formato, MSAA y base de EDRAM
   (ya tenemos los ganchos en `d3d_hooks.cpp`). Cruzarlo con `rt_trace` para saber qué
   transferencias corresponden a «la misma superficie en otro formato» (necesarias) y cuáles a
   «otra superficie que reutiliza la EDRAM» (evitables).
1. **Transferencias por superficie**: con el censo, el caché de render targets del SDK solo
   copia entre claves de la misma `D3DSurface`. Es la versión segura del experimento y debería
   dar la mayor parte de la ganancia sin romper la imagen. Se compara con capturas en las 15
   misiones.
2. **Resolves sin ida y vuelta**: el resolve escribe una textura del host que el caché de
   texturas usa directamente, sin volver a subir los datos desde la memoria emulada
   (unas 88 recargas por imagen).
3. **Estado del dispositivo**: mapear la estructura del dispositivo D3D del juego (máscaras de
   cambios en +0..+40, el anillo de comandos en +48/+56; las funciones de volcado
   `0x821EC478`, `0x821EC0D8`...) para leer shaders, constantes y estados en cada draw.
4. **Ruta nativa completa**: draws traducidos en el hilo del juego, sin PM4 ni EDRAM, con una
   cola de render en otro hilo. El traductor de shaders y el caché de texturas del SDK se
   reutilizan. Aquí llegan FSR 3.1, TAA, la oclusión ambiental y el desenfoque de movimiento.

Las fases 1 y 2 ya mejoran el backend actual; la 4 es el proyecto grande (su renderer tiene unas
14 000 líneas). Por fases, el primer objetivo es el
título y los menús 2D; luego el hangar, y después el vuelo. A cambio se quitan de raíz las
transferencias de EDRAM, los resolves y el `INDIRECT RINGBUFFER`, y sobre todo hace posible el
apartado 3.

### Fase 3 hecha (23/11/2026): mapa del dispositivo D3D

Censo doble en vuelo (misión 1, `registros/prueba-20261123-012229`):
- `ac6_d3d_census_file` vuelca 0x5A00 bytes del dispositivo tras cada draw del juego.
- `ac6_cp_census_file` vuelca los registros 0x2000-0x48FF del procesador de comandos por draw.
- `herramientas/mapa_d3d.py` alinea los dos por la cantidad de índices: 1043 de 1345 draws del juego.
- Resultado en `documentos/mapa-dispositivo-d3d.csv`.

Hay un único dispositivo, en **0x20002480**. Su disposición:

| Bloque | Desplazamiento | Regla |
|-|-|-|
| Constantes de fetch (texturas y vértices, 32 × 6 palabras) | +0x0480 | 4 · (registro − 0x4800); 0x48BE/0x48BF (el fetch 31 de los vértices) en +0x0778/+0x077C |
| Constantes ALU (512 vec4) | +0x0780 | 4 · (registro − 0x4000) |
| Estado de contexto, agrupado | desde +0x2880 | RB_SURFACE_INFO +0x2880, RB_COLOR_INFO +0x2884, RB_DEPTH_INFO +0x2888, PA_SC_WINDOW_SCISSOR_TL +0x28C4, RB_COLOR_MASK +0x28DC, RB_ALPHA_REF +0x2904, viewport (XSCALE..YOFFSET) +0x2908..+0x2914, SQ_PROGRAM_CNTL +0x2920, SQ_CONTEXT_MISC +0x2924, SQ_INTERPOLATOR_CNTL +0x2928, RB_DEPTHCONTROL +0x2934, RB_BLENDCONTROL0 +0x2938, RB_COLORCONTROL +0x293C, RB_HIZCONTROL +0x2940, PA_SU_SC_MODE_CNTL +0x2948, RB_MODECONTROL +0x2954, RB_BLENDCONTROL1-3 +0x2958.., PA_SC_LINE_CNTL +0x29B8, PA_SC_AA_CONFIG +0x29BC, RB_COPY_DEST_BASE +0x2A1C, RB_COPY_DEST_PITCH +0x2A20, polygon offset +0x2A50..+0x2A5C |

Lo que no se encontró en el dispositivo:
- Los registros de cada paquete de draw: VGT_DMA_BASE/SIZE, VGT_DRAW_INITIATOR, VGT_INDX_OFFSET y VGT_MAX_VTX_INDX. Hay que leerlos de los argumentos del draw.
- Las constantes c0-c4 y c212-c222 del vertex shader (las de la cámara que usa FSR 3.1).
- Las del pixel shader (≥ 256). El juego las escribe directamente al anillo.
- PA_SC_WINDOW_SCISSOR_BR, RB_STENCILREFMASK, PA_CL_CLIP_CNTL y PA_CL_VTE_CNTL, con otra codificación.

Para el renderer nativo, todo lo de esta lista sale de los argumentos del draw o de los paquetes del anillo.

Nombre corregido: 0x821D95C8 no es SetRenderTarget.
- Solo recibe el dispositivo y compara +0x40A0 con +0x548C, con una cola en +0x5484/+0x5488.
- Devuelve 1/0, así que parece una consulta de valla o de query.
- El gancho de `d3d_hooks.cpp` guarda r4/r5 sin sentido. `ac6_fullres_effects` lo combina con la lectura buena del slot del dispositivo.
- Falta probar aparte si quitar esa lectura cambia algo.

### Fase 4a hecha (23/11/2026): estado de cada draw leído del dispositivo

`ac6_native_verify` (cvar de prueba, `src/ac6_native_state.cpp/.h`) reconstruye, tras cada draw del juego, los 2364 registros mapeados desde el dispositivo y los compara en vivo con los del procesador de comandos.
- Emparejamiento: cola en orden, huella de 8 registros clave (programa, superficie, profundidad, blend, AA y fetch de vértices) y búsqueda en los 256 siguientes.
- Tiling predicado: las bandas siguientes repiten los draws de la primera (`bin_select_` del CP) y se comparan contra el historial.
- No cuentan: 0x2080-0x2082 (ventana y scissor de cada banda) y 0x2102 (desplazamiento de índices del paquete).
- Las constantes c240-c255 de VS y PS se cuentan aparte: son literales de los shaders (2π, 1/2π, log2 e, 0,5...), el dispositivo no las tiene y llegan con el shader. Corrige lo de la fase 3: c212-c222 de la cámara y las constantes del PS sí están en el dispositivo (casaban mal por la alineación).

Resultado (misión 1 con vuelo, `registros/prueba-20261123-021720`): 1 683 753 draws comparados, 590 363 de bandas repetidas, **100 % con el estado idéntico** fuera de los literales; 0 draws del juego sin pareja. Los 351 876 draws del CP sin pareja son internos de D3D (Clear, resolves).

### Diseño de la fase 4

- **4a (hecha):** estado completo de cada draw desde el dispositivo.
- **4b (hecha):** literales de los shaders y argumentos del draw. Con eso el registro nativo es completo sin PM4.
- **4c:** superficies nativas por D3DSurface (modelo hecho) y dibujo en sombra (en paralelo, sin presentar), comparado contra la captura; primero el título y los menús 2D.
- **4d:** presentar la salida nativa: menús, luego hangar y luego vuelo.
- **4e:** quitar la ejecución de PM4 donde el nativo ya cubre todo.

### Fase 4b hecha (23/11/2026): literales de los shaders y argumentos del draw

- **Literales:** los carga D3D en 0x821ED020 (llamada desde 0x821ED210) con LOAD_ALU_CONSTANT cuando enlaza un shader. Cada objeto shader tiene una tabla:
  - VS: cabecera H = objeto + 872 y base = [objeto + 32]. PS: H = objeto + 40 y base = [objeto + 24].
  - Tabla en T + 20, con T = H + [H + 20]; ocupa [T + 16] bytes; entradas de 8 bytes {u16 vec4 de destino (PS desde 256), u16 palabras, u32 desplazamiento desde la base}. Una entrada con 0 palabras la termina.
  - La base apunta a los literales, seguidos del microcódigo.
  - Lo encontró la sonda `ac6_cp_literal_probe` (cvar de prueba en el CP del SDK).
- **Índices:** dirección física = [D3DIndexBuffer + 0x18] pasada a física como D3D (las direcciones desde 0xE0000000 llevan 4 KB más) + primer índice × tamaño. Primitiva y cantidad, de los argumentos del gancho.
- Verificación (misión 1 con vuelo, `registros/prueba-20261123-024256`): 4 798 593 draws, **99,995 % idénticos**; 152 millones de valores literales iguales; primitiva distinta en 0; índices distintos en 0 de 2 971 876.
- Queda: RB_COPY_DEST_BASE (0x2319) distinto en un draw de 3 vértices (0,005 %; solo afecta a copias, no al dibujo) y unos 1200 draws del juego que el CP no ejecuta con ese estado. Se revisarán en 4c.

### Fase 4c, primer paso hecho (23/11/2026): modelo de superficies y resolves

Antes de dibujar en superficies propias hace falta saber, solo desde el juego, a qué superficie va cada draw y qué textura llena cada resolve. Comprobado con `ac6_native_verify` (misión 1 con vuelo, `registros/prueba-20261123-030504`):
- **D3DSurface:** SURFACE_INFO en +0x18; COLOR_INFO (color) o DEPTH_INFO (profundidad) en +0x1C. Con la RT0 (+0x3090) y la profundidad (+0x30A0) del dispositivo casan en 4 494 342 de 4 494 342 draws. Si el slot está vacío, el registro guarda un valor viejo que no se usa.
- **Resolve (0x821E2BB8, r6 = textura de destino):** la base de la textura está en la palabra 1 de su constante de fetch (+0x20, bits 12-31, pasada a física como los índices).
  - 186 610 de 186 809 copias del CP (99,9 %) escriben en una textura que el juego acaba de resolver.
  - 113 000 caen en su base. Las demás quedan dentro de esa textura, desplazadas por la banda del tiling: por eso el 0x2319 de 4b difiere.
  - Quedan 199 copias de profundidad a 0x1B63C000, más alguna a 0x1AB60000 fuera de la ventana de 64 resolves; no pasan por ese gancho. Falta saber quién las pide.
- Con el estado (4a), los literales y los índices (4b) y esto, el juego ya describe por sí solo todo lo que dibuja y adónde va.

Siguiente paso (4c.2, el grande): un renderer en sombra.
- Un recurso D3D12 por D3DSurface, con el tamaño de su pitch y su formato.
- Los draws, con la traducción de shaders y la caché de texturas del SDK.
- Cada resolve copia de la superficie propia a la textura de destino.
- Se ejecuta en una lista de comandos aparte, sin presentar. Se comparan las texturas resueltas con las del camino actual por EDRAM: primero el título y los menús 2D, y luego el hangar.

### Fase 4c.2, paso 1 hecho (23/11/2026): modelo de superficies por D3DSurface

`src/ac6_native_surfaces.cpp`, cvar `ac6_native_shadow` (apagada por defecto). En el hilo del juego sigue Draw, Clear y Resolve y aplica las reglas de un renderer por superficie (como Gracemeria, con código propio):
- **Una imagen por clave**: base de EDRAM, pitch, alto, muestras, formato y color/Z. Las superficies con la misma clave comparten imagen.
- **Copias entre imágenes**: si una imagen pisa bloques de EDRAM que escribió otra, se trae lo del último escritor (una copia por imagen de origen). No se trae si la imagen se borró antes: Clear completo, o Resolve con borrado (banderas 0x100 color, 0x200 Z; en vuelo se ven 0x200 y 0x300).
- **Tamaño de D3DSurface** (sonda): +0x24 lleva el alto − 1 en los bits 3-15 y el ancho / 4 − 1 en los bits 20-31 (1280x720 → 0x13FC1678; hangar 640x1440 → 0x09FC2CF8). +0x2C es su tamaño en bytes de EDRAM, contando las muestras. El scissor de pantalla no sirve: vale 8192.

Resultado (misión 1 a 2x, `registros/prueba-20261123-080921`):
- En vuelo hay **26 superficies**, unos 700-950 draws del juego y 85 resolves por cuadro.
- **Copias por cuadro: ~31.** Z→Z 1; color del mismo formato 13; color de otro formato 7; entre color y Z 10. Cada pareja, como mucho una vez por cuadro; la mitad son parciales.
- El camino actual por EDRAM hace **unas 20 transferencias Z→Z por cuadro** (cambios de MSAA en la misma EDRAM; las caras, con el stencil bit a bit). Con superficies propias queda **1**. Esto confirma que 4c.2 quita el bloque grande de coste de 2x.
- Muchas de las copias de color parecen innecesarias: cadenas de reducción (80x64 → 80x16 → 80x4 → 80x1) y pasadas de posproceso que tapan la superficie entera con un quad. El renderer las saltará con la misma prueba de cobertura que `ac6_skip_overwritten_transfers`.

Siguiente paso (4c.2, paso 2): crear de verdad los recursos D3D12 de cada imagen y dibujar en sombra el título y los menús 2D. Los Clear y las copias del modelo pasan a ser órdenes; los resolves se comparan con los del camino por EDRAM.

### Fase 4c.2, paso 2: de dónde salen las transferencias de profundidad (23/11/2026)

Traza de render targets en vuelo a 2x (`pruebas/rt-traza-4c2.txt`, 2 cuadros):
- Por cuadro: 16 transferencias Z b120 p5 4x→1x (mapa de entorno), 2 de b720 p16 4x→1x, 1 de b720 p8 4x→2x y 1 de b720 p16 1x→4x.
- **Causa:** el juego borra la profundidad con un quad a 4x MSAA y luego dibuja a 1x o 2x sobre la misma EDRAM. Es el truco de Xbox de borrar 4 muestras por píxel. El borrador es el VS 0A6D1DD7767FDF27: Z ALWAYS y stencil REPLACE, con escritura completa. El camino por EDRAM copia entonces de 4x a 1x datos que solo son ese borrado.
- **Solo la 1x→4x lleva datos de verdad** (un pase a 640x360 que reutiliza la Z de la escena), justo la Z→Z por cuadro que daba el modelo del paso 1.
- **Coste en vuelo:** todas las transferencias suman unos 1,45 ms de 8,8 ms por cuadro. Las de la escena (b720) son unos 0,25 ms cada una; las 16 del mapa de entorno, 0,21 ms en total.

Intento descartado: sustituir esas copias por un borrado del destino dentro de la caché del SDK, leyendo el valor del borrado de los vértices del quad (vfetch 95).
- Los datos en memoria no siguen la zancada que declara el shader (7 palabras): la Z (−1) aparece cada 13 palabras.
- Casi ningún caso pasaba la comprobación y la medida A/B no cambió (10,47 frente a 10,46 ms). El código se retiró.
- **Conclusión:** el valor del borrado debe venir del lado del juego (gancho de Clear: Z en f1, stencil en r8), como hará el renderer por superficie, que borra su imagen y no copia.

## 2. FPS sin límite completo

Lo que tenemos ahora: `ac6_unlock_fps`, `ac6_fps_target`, el divisor del delta, el paso de
fuerzas y el modelado de mandos del avión (`ac6_fps_physics_fix.cpp`), cinemáticas y pausa.

Su lista dice qué más se acelera a más de 30 FPS: cadencia del cañón, enfriamiento de armas
enemigas, ráfagas antiaéreas, búsqueda de objetivos de la IA cada 8 imágenes, giro y suavizado
de la IA aérea, giro de las unidades de tierra, oleaje del mar, desplazamiento del mapa, la
línea de tiempo de la interfaz Flash, la recarga de misiles, la grabación y la cámara de la
repetición, los efectos (estelas, humo), los submuniciones, las esperas de los menús y la
vibración de la cámara y del HUD.

Método propio: la razón R = tiempo de imagen / 33,3 ms ya la calcula nuestro gancho del delta.
Por cada sistema:
- medida automática a 30 FPS y a 120 FPS con `probar.ps1 -Mision N` y un contador en memoria
  (por ejemplo, balas por segundo o la fase del mar);
- localizar el paso fijo con el perfilador y el código generado;
- escalarlo: una cantidad por llamada pasa a ser cantidad × R; un decaimiento k pasa a k^R.

Cada arreglo con su propio interruptor, como ya hacemos. Es trabajo mediano y no depende del
renderer.

## 3. Imagen

| Función | Con el backend actual | Con el renderer nativo |
|-|-|-|
| Cualquier relación de aspecto | Ya existe en misión (`ac6_widescreen`, parcheando la cámara). Faltan menús, hangar y briefing: enganchar la creación de la cámara en vez de buscarla en memoria, y ensanchar las capas 2D | Igual, más fácil |
| HDR | Factible: cadena de intercambio de 10 bits o scRGB en el presentador del SDK, más un mapeo inverso propio | Igual |
| SMAA | Factible en el paso de presentación, aunque también suaviza el HUD | Antes del HUD |
| FSR 3.1 / TAA | No es práctico: necesitan profundidad, vectores de movimiento y jitter de la cámara | Factible: se conoce la profundidad y las matrices de cámara |
| Oclusión ambiental (XeGTAO), desenfoque de movimiento | Muy difícil (la profundidad está en la EDRAM emulada) | Factible |
| Reflejos en el agua | No | Un pase extra de la escena reflejada |

Conclusión: HDR, SMAA y la panorámica completa se pueden hacer ya. FSR 3.1, TAA, la oclusión
ambiental, el desenfoque de movimiento y los reflejos dependen del renderer nativo.

## 4. Controles

- **Gatillos adaptativos del DualSense:** el SDK ya usa SDL3. Se pueden mandar efectos de gatillo
  (informe de salida del DS5) con resistencia según el estado del juego: cañón, misil o
  aerofrenos, leídos de la memoria que ya conocemos por `ac6_ammo`.
- **HOTAS y joysticks:** con la API de joystick de SDL3, mapear cada eje y botón al mando
  virtual que ya existe, con curva y zona muerta por eje y un editor en Configurar AC6.
- **Teclado y ratón al estilo de AC7:** tenemos `ac6_kbm_input.cpp`. Faltan el ratón que dirige
  el avión (cursor virtual → alabeo y cabeceo), mirar alrededor con Alt y el editor de teclas.

## 5. Mods

- **Texturas:** ya existe (`ac6_texture_overrides`, recarga y volcado).
- **Archivos del juego:** fácil con el gancho `SetXFileReadOverride` que usa la traducción:
  `mods/<mod>/<ruta del disco>` sustituye ese archivo; las entradas de DATA01.PAC se sirven
  como hace el paquete de traducción.
- **Lua (LuaJIT, licencia MIT):** API para leer y escribir memoria, llamar funciones del juego,
  leer la entrada y dibujar con ImGui. Para enganchar *cualquier* función hace falta una
  comprobación al entrar en cada función. Se añade al generador del SDK (es nuestro y BSD):
  una tabla de punteros por función, con coste de una carga y un salto. Alternativa más barata:
  ganchos solo en una lista de funciones declarada en el TOML.
- **Plugins nativos:** una DLL con una API en C (memoria, ganchos, registro), cargada desde
  `mods/`.

## Orden propuesto

1. Rápidos (días): mods de archivos del juego, gatillos del DualSense, HOTAS, HDR y SMAA en la
   presentación.
2. Medianos (semanas): el resto de arreglos del ritmo del juego; la panorámica en menús y hangar;
   la dirección con el ratón.
3. Grande (meses, por fases): el renderer nativo a nivel D3D. Es lo que da el rendimiento y
   abre FSR 3.1, TAA, la oclusión ambiental, el desenfoque de movimiento y los reflejos.
4. Lua y plugins, después del renderer (los ganchos del generador conviene hacerlos una sola vez).

## FSR 3.1 temporal (23/11/2026)

Hecho con código propio y la DLL firmada de AMD: jitter en escena, profundidad y color pre-HUD capturados en los resolves, vectores de cámara por reproyección (c218-c221 de draws estáticos) y FSR en el swap del procesador de comandos. Detalle en PENDIENTES.md (punto 9).

