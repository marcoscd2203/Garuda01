# Comparativa con GracemeriaRecomp 1.1.1 y plan de optimización (25/11/2026)

Los dos ports, ejecutados en esta PC sin ventana ni sonido, con la misma partida y la misma misión. De Gracemeria
(GPL-3) solo se usan hechos e ideas: todo el código de aquí es propio.

## Cómo funciona cada uno

| | Gracemeria | Garuda Vulkan |
|---|---|---|
| GPU de la consola | No existe: cada llamada D3D del juego va directa a Vulkan | Igual para dibujar; queda un procesador de órdenes mínimo para vallas, interrupciones y presentación |
| Superficies (EDRAM) | Una imagen por superficie D3D | Una imagen por superficie, con alias entre formatos y MSAA |
| Shaders | Traducidos antes de jugar | Traducidos una vez y guardados en disco (3792) |
| Antialiasing | 2xMSAA + FSR | FSR 3.1.6, DLSS o XeSS temporales, interfaz aparte |
| Cinemáticas del motor | Cadencia desbloqueada | Desde hoy, 60 FPS con movimiento en cada cuadro |
| Extras de imagen | Oclusión ambiental, reflejo plano, bloom propio | Efectos a resolución completa, terreno HD, menús remasterizados |

## Medido en la misión 1

| | Gracemeria (1080p) | Garuda (antes) |
|---|---|---|
| FPS | 60 | 60 |
| GPU por cuadro | 6,0-6,2 ms | 7,6 ms a 1440p; 4,7 ms a 1080p sin escalar |
| CPU que graba el cuadro | 2,7-3,4 ms (1054-1357 draws) | 7,2 ms a 1440p con FSR; 5,2 ms a 720p (1120 draws) |

La ventaja real de Gracemeria estaba en la CPU por draw, no en la GPU. Ahora, a 1080p con FSR y los
ajustes del usuario: 60 FPS, GPU 2,3-4,1 ms y grabación 5,9-6,3 ms (1065-1250 draws). El hilo de órdenes bajó de 2,5-3,0
a 0,9 ms. La grabación sigue siendo el doble que la de Gracemeria, aunque dentro de los 16,7 ms.

## Qué se veía peor aquí y por qué

1. **Cinemáticas a 30 FPS.** El juego avanza su línea de tiempo a 30 y nosotros solo evitábamos que se acelerase. Ahora
   se calcula en cada cuadro, al ritmo del sonido (`ac6_cutscene_60`).
2. **Rayas en el fondo desenfocado.** Tres fallos: los desplazamientos de lectura del juego van en sus píxeles y se
   tomaban como píxeles de alta resolución; con escalas no enteras el ajuste al píxel caía en el borde; y las 13 muestras
   del desenfoque van cada 4 píxeles, pero solo se promediaban 2.
3. **Brillo.** Dos fallos a más de 1x: la última reducción de la luminancia (4x4 a 1x1) leía solo el centro de la imagen,
   y las anteriores leían entre píxeles de una imagen de 8 bits muy poco lineal. La luminancia del hangar salía 0,99 en
   vez de 0,60-0,66 (imagen más oscura). Ahora se leen los mismos texeles que a 1x (`AC6_LUM`): 1x, 1,5x y 2x coinciden.
   Los cambios al mirar al sol o barrer las lámparas son la exposición del juego, también en Gracemeria;
   `ac6_exposure_speed` los suaviza.

## Plan

Hecho hoy: 14 (dibujo fuera de la GPU emulada) y 10 (draws extra de FSR agrupados).

1. **CPU por draw (hecho en parte):** texturas 1,9 -> 0,5 ms (comprobación entera en otro hilo, como Gracemeria hace
   sus copias fuera del hilo del juego), terreno HD 0,65 -> 0,4. Quedan vértices (1,5: copias de anillos dinámicos,
   11 MB por cuadro) y la grabación en sí (1,8).
2. **Resolves y copias (tarea 11, descartada):** medidos con `ac6_vk_pass_times`: los que parecen sin leer son parciales
   o el que se presenta; todos juntos ~1 ms de GPU.
3. **Órdenes por draw (6):** subir las constantes compartidas solo en los bloques que cambian.
4. **Tirones al cargar (7 y 8):** al entrar en vuelo se crean ~100 texturas (130 MB) en un cuadro (60-120 ms).
   Gracemeria convierte las grandes en hasta 8 hilos: hacer lo mismo entre texturas.
5. **Composición y FSR en Vulkan (13):** quitaría D3D12 del todo y su copia entre APIs.
6. **Imagen:** oclusión ambiental (XeGTAO en Gracemeria, apagada por defecto, solo en vuelo).
