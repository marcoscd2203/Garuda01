# AC6Recomp: análisis del motor y plan de optimización (18/11/2026)

Medido en esta PC (Ryzen 5 5600X, RTX 3070 Ti, monitor de 60 Hz) con las pruebas automáticas:
misión 1 desde partida nueva, autopiloto del juego (LB + RB), ventana oculta y sin sonido.
Datos en `registros\prueba-*` y `registros\perfil-*`.

## Cómo está hecho el motor

| Pieza | Qué hace | Hilo |
|---|---|---|
| Código del juego (PowerPC → x86-64, `Source\generated`) | Lógica, física, IA, y el driver D3D9 de Xbox 360 del propio juego, que escribe paquetes PM4 en un anillo de comandos | `Main XThread` y otros `XThread…` |
| Command processor de ReXGlue (derivado de Xenia) | Lee el anillo PM4, emula los registros de la GPU Xenos, traduce shaders y emite D3D12 | `GPU Commands` |
| Caché de render targets / texturas | EDRAM emulado con RTV en NVIDIA (ROV es más lento), detilado de texturas | `GPU Commands` |
| Presentación | Swapchain D3D12, ritmo de cuadros (`ac6_fps_target`, `ac6_dynamic_vblank`) | `GPU VSync`, presentador |
| Audio | XMA → PCM, WASAPI | `XMA Decoder`, `Audio Worker` |
| Capa AC6 (`Source\src`) | Arreglos (FPS, panorámico, terreno HD, efectos), teclado y ratón, texturas | enganches sobre funciones del juego |

## Lo medido

| Medida | 1x (720p) | 2x (1440p) |
|---|---|---|
| FPS en vuelo estable | 59,1 de media; 16,67 ms por cuadro | **54,9** de media (mín 47,8); 17–21 ms por cuadro |
| 1 % más lento en vuelo | 37,5 ms | 22–36 ms por tramo de 5 s |
| CPU del proceso | 1,3–1,4 núcleos | 1,5 núcleos |
| Hilo `GPU Commands` | 0,48 núcleos | 0,44 núcleos |
| Hilo principal del juego en vuelo | 0,36 núcleos | 0,59 núcleos (más tiempo esperando a la GPU) |
| RAM | 1,5 GB | 1,5 GB |

**Conclusión:** a 1x el vuelo va clavado a 60 FPS y sobra CPU. **A 2x (tu configuración) la RTX
3070 Ti no llega a 60** (54,9 de media) y la CPU sigue con margen: ahí el límite es la GPU.
Los problemas son, por orden:

0. **Coste de GPU a 2x/3x**, que impide los 60 FPS estables a la resolución que usas.

1. **Tirones de 0,2–1 s** al cargar y cuando aparece algo nuevo (explosiones, pantalla de
   misión fallida, cinemáticas). Coinciden con la compilación de shaders y pipelines la
   primera vez. Con la caché vacía, la caída de la misión 1 dio 34 tirones en 5 s y un cuadro
   de 1 s; con la caché llena, la misma ruta da 0–1 tirones en vuelo.
2. **El hilo `GPU Commands` es el techo de escalado.** Es un solo hilo (emulación de la GPU
   Xenos). En una CPU más lenta, o para pasar de 60 FPS, será el primero en saturarse. Sus
   funciones más vistas: `D3D12CommandProcessor::WriteRegister`,
   `CommandProcessor::WriteRegister`, `UpdateBindings`, `IssueDraw` y `ExecutePacket`.
3. **Espera activa del juego a la GPU en menús y cargas.** `rex_sub_821E6AC8` (driver D3D del
   juego) gira esperando el puntero de lectura del anillo: en los menús el hilo principal
   ocupa un núcleo entero, y el 62 % de ese tiempo lo pasa en esa espera. En vuelo casi no
   pasa (0,36 núcleos).

## Hecho en esta sesión

| Cambio | Efecto |
|---|---|
| **Caché de shaders junto al exe** (`rex_app.cpp`; antes iba en la carpeta de trabajo). Nuevo cvar `shader_cache_root` | Lanzar el juego desde un acceso directo o un lanzador con otra carpeta de inicio dejaba la caché vacía: tirones en cada partida. `instalar.ps1` copia la caché de la instalación anterior |
| `ac6_gpu_wait_yield` (`ac6_optimizations.cpp`), desactivado por defecto | Cede el núcleo en la espera activa. Medido: −8 % de CPU, pero −2 % de FPS en vuelo (57,9 frente a 59,1) y el triple de tirones en menús (27 frente a 9). Queda como opción para portátiles o CPU con pocos núcleos |
| Perfilador (`herramientas\perfilar.ps1`) y registro de problemas (`ac6_issue_log`) | Medir cada cambio con datos |

## Plan, de más a menos impacto

### 0. Coste de GPU a 2x/3x (impacto alto: es lo que te impide 60 FPS a 2x)

- **Medir por pase**: consultas de tiempo de D3D12 (timestamps) alrededor de cada pase que la
  capa AC6 ya clasifica (`ac6_backend_pass_classifier`), escritas en el registro de problemas.
  Así se sabe qué pase pesa: resolve escalados, efectos a resolución completa, sombras, DoF,
  terreno HD.
- Sospechosos por cómo funciona la emulación: **resolve escalados** (copias EDRAM → textura
  a 4 veces los píxeles), **detilado de texturas** en compute y el **terreno HD** (`ac6_terrain_hd`,
  el doble de geometría). Medir cada uno apagándolo: `-Escala 2 -Extra '--ac6_terrain_hd=false'`.
- **Escalado final con FSR 1.0 o CAS** desde 1,5x en lugar de 2x: la mayor parte de la nitidez
  por la mitad de píxeles.
- `ac6_fullres_effects` ya está desactivado por defecto; mantenerlo así.

### 1. Acabar con los tirones de compilación (impacto alto, riesgo bajo)

- **Semilla de pipelines** como en Blaze: recorrer con el autopiloto todas las misiones
  (`PS2_MISSION` tiene su equivalente por descubrir en AC6; mientras, partidas de prueba en
  cada misión) y distribuir `cache\shaders\shareable\*.xpso/.xsh`. El runtime ya los crea por
  adelantado al arrancar (`InitializeShaderStorage(..., blocking=true)`).
- **Más hilos de creación de pipelines** (`d3d12_pipeline_creation_threads`, ahora automático)
  y medir con `-CacheFria`.
- **Registro de qué compila cada tirón**: añadir al registro de problemas el número de
  pipelines creados en cada cuadro lento, para confirmar la causa tirón por tirón.

### 2. Aligerar el hilo `GPU Commands` (impacto alto en PCs lentas y a 120 FPS, riesgo medio)

- **PGO + ThinLTO** (perfil de ejecución guiado), entrenado con la ruta del autopiloto, como en
  Blaze. `WriteRegister` es un gran `switch` por registro, buen candidato. Medible con
  `perfilar.ps1` (CPU del hilo `GPU Commands`).
- **Atajo en `WriteRegister`**: la mayoría de escrituras son constantes de shader (ALU y fetch)
  que solo actualizan un rango y marcan sucio. Un camino rápido antes del `switch` evita
  comparaciones por cada registro.
- **Revisar `UpdateBindings`**: volver a enlazar solo lo que cambió entre draws.

### 3. Espera del juego a la GPU sin girar (impacto medio, riesgo medio)

- En lugar de ceder el núcleo a ciegas, esperar a un evento que el command processor señale
  al avanzar el puntero de lectura del anillo, con un tope de 1 ms. Libera un núcleo en menús y
  cargas sin añadir latencia, que fue lo que empeoró la prueba con `SwitchToThread`.

### 4. Arreglos de calidad vistos en el registro de problemas

- `XmaContext: missing-next-packet-for-split-frame` (audio) en vuelo: posibles chasquidos.
- `DeliverAPCs: normal_routine FEFEFEFE not found` al arrancar.
- `Forcing RT0 color writes for AC6 trail point-list pass`: confirmar que las estelas se ven bien.

Cada punto se valida igual: `probar.ps1 -Ruta mision1 -Rendimiento -HastaVuelo 100` antes y
después, comparando `rendimiento.csv`, y `perfilar.ps1` en vuelo.

## Prioridades para PCs de menor potencia

Las mediciones de arriba corresponden al Ryzen 5 5600X y la RTX 3070 Ti. Para
evaluar equipos modestos, conviene probar una iGPU con memoria compartida y una
GPU dedicada con poca VRAM. En ambas hay que registrar tiempos de GPU por pase,
tiempo de CPU por hilo, memoria de GPU y tiempos de cuadro p50, p95 y p99.

| Si se observa | Primer cambio que conviene medir | Criterio de aceptación |
|---|---|---|
| La GPU excede el presupuesto de cuadro | Escala interna 1×, efectos a resolución original y terreno HD desactivado. Medir el terreno por separado. | Menor tiempo de GPU en vuelo. Revisar efectos, parpadeos y grietas en el terreno en las capturas. |
| La CPU de un hilo limita el vuelo | Perfilar `GPU Commands` con caché caliente. Medir PGO y ThinLTO por separado del camino rápido para escrituras de registros. | Menos tiempo de CPU y mejor p95 a igualdad de configuración gráfica. |
| Los tirones se concentran en el primer encuentro con efectos | Correlacionar creación de pipelines con tirones y comparar caché fría frente a caliente. | Mejor p99 en caché fría, con tiempo de arranque y memoria registrados. |
| La memoria compartida o la VRAM se saturan | Medir resolves, render targets y texturas con el presupuesto DXGI. Ajustar la escala antes de cambiar la política de caché. | Reducir la memoria máxima y los tirones durante cambios de escena. |

Usar el mismo tramo de vuelo, con la misma ruta y cámara, para cada comparación.
Probar 60 FPS (16,67 ms de presupuesto) y 30 FPS (33,33 ms) como objetivos
separados. Antes de recomendar 30 FPS, comprobar la velocidad de simulación, los
controles, el HUD y las cinemáticas. El preset actual apunta a x86-64-v3, que incluye AVX2. Si se quiere
abarcar CPUs anteriores, hace falta una compilación de compatibilidad y una
auditoría de instrucciones y dependencias.

## Hangar y pausa de campaña

La prueba oculta a escala 2× mide tanto las llamadas del juego a Swap como
los cuadros que D3D12 entrega al presentador. La selección del F-16C se mantuvo
cerca de 60 FPS. Con la caché de la instalación hubo un pico de 43 ms al
entrar, frente a 23 ms en la primera ventana de medición del hangar con la
caché precalentada. El banco de pruebas tenía 290 pipelines al arrancar y la
instalación tenía 14. Los registros son `prueba-20261120-142650` y
`prueba-20261120-142956`. En la tienda del hangar, la prueba
`prueba-20261120-143642` midió 59,0 FPS en la ventana de entrada (peor
cuadro de 56,9 ms) y 59,8–60,2 FPS una vez abierta, incluido el menú de
compra y venta de armas especiales. Se instaló la caché RTV de la prueba.
Se verificó que contiene todos los registros de la caché anterior y se
respaldó la versión previa.

En la pausa de campaña, la entrega de cuadros bajaba a 30 FPS estables
(`prueba-20261120-141834`). Aplicar el limitador de vuelo a todos los menús
empeoró el rendimiento del briefing y produjo pausas durante la carga, por
lo que se descartó esa variante.

El cambio instalado usa 120 Hz de vblank emulado durante la pausa de
campaña para que el juego, que entrega un cuadro por cada dos vblanks en
esa pantalla, presente a 60 FPS. El cálculo del tiempo de simulación usa
los mismos enganches que antes. En `prueba-20261120-143420`, D3D12 entregó
60,00 FPS con la pausa abierta y el mando cambió la selección. Al reanudar,
el juego volvió al ritmo de presentación de vuelo. Se puede desactivar el
ajuste con `ac6_smooth_pause = false`.

## Medición por pase y optimización a 2x (20/11/2026, noche)

Con el medidor de GPU por pase (`probar.ps1 -PerfilGpu -ComoUsuario`), en vuelo a 2x con
terreno HD y efectos a resolución completa:

| Coste por cuadro | Antes | Después |
|---|---|---|
| Tiempo total de GPU (sin marcas por draw) | 13,4 ms | 10,5 ms |
| Transferencias de EDRAM | ≈6 ms (varias de 2048 tiles) | ≈2,5 ms |
| Resolves (88 por cuadro) | 2,0 ms | 2,0 ms |
| Carga de texturas | ≈1,2 ms | ≈1,2 ms |
| Lotes de barreras | ≈655 | ≈655 |

La causa principal eran draws sin recorte (pantalla completa, limpiezas) para los que el
emulador suponía la EDRAM entera y copiaba 2048 tiles entre render targets. Con
`execute_unclipped_draw_vs_on_cpu` la altura se calcula en la CPU. Xenia lo trae activado; el
port lo tenía apagado.

Los efectos a resolución completa no eran la causa: el tiempo total no cambia al apagarlos.
Una primera lectura de nvidia-smi que lo sugería estaba desalineada con el vuelo.

`vsync = true` no sincroniza la imagen. Hace que el procesador de comandos duerma en vez de
girar mientras espera al juego: la CPU baja del 16 % al 11 % del total con los mismos FPS.

Resultado con nvidia-smi en los últimos 45 s de vuelo:

| Versión | Uso GPU | Reloj | Consumo | CPU | FPS |
|---|---|---|---|---|---|
| Anterior | 36 % | 1237 MHz | 78 W | 16,1 % | 59,5 |
| Nueva, `vsync = true` | 35 % | 1012 MHz | 70 W | 10,8 % | 59,5 |

Lo que queda es estructural del emulador: resolves y copias a 4 veces los píxeles,
transferencias cuando el juego reutiliza la misma EDRAM con otro modo MSAA, y barreras por
draw. Candidatos medidos y aparcados: `direct_host_resolve` (−0,4 ms; desactivado por un
crash antiguo) y saltar transferencias que el pase siguiente sobrescribe (≈0,8 ms; riesgo
de errores gráficos).

El 1 % de cuadros más lento en vuelo sigue en ≈34,6 ms: hay cuadros que tardan dos vblanks.
Es el siguiente objetivo (ritmo de cuadros).

Actualización (20/11, noche): ese 34,6 ms era la ventana de 5 s en la que empieza el vuelo, que
incluye el final de la cinemática de entrada a 30 FPS. Sin esas ventanas, el p99 del vuelo estable
es de 17,3 ms de media (máx 17,9). En los cuadros lentos que quedan, el juego no espera a la GPU y
no se compila nada: vienen del hilo del juego (columnas nuevas de `tirones.csv`).
