# Escala 1.5x (1080p nativo) — plan

Objetivo: dibujar el juego a 1920x1080 nativos (1280x720 × 1.5), como GracemeriaRecomp, en
lugar de 720p + escalado (FSR/CAS) o 1440p (2x).

## Lo que hace Gracemeria (hechos de su registro y de su repositorio; nada de su código, GPL-3)

- Escala decimal por eje (`resX`/`resY`, píxeles del host por píxel del juego); los tamaños se
  redondean al píxel más cercano.
- No emula la EDRAM por bloques: cada superficie se guarda por su `D3DSurface`; dos superficies
  con la misma base de EDRAM comparten imagen solo si coinciden formato, muestras y tamaño.
- Cada resolve se guarda como imagen propia, a escala, por la dirección de destino. Al leer esa
  textura, el renderer usa la imagen escalada y marca la escala en el descriptor.
- Registro de su versión 1.0.1: «guest frame rendered at 1920x1080 (scale 1.5000 x 1.5000)»;
  superficies 1280x720 → 1920x1080, 1280x1440 → 1920x2160, 640x360 → 960x540; destinos de
  resolve a tamaño del juego (1280x720); FSR 3.1 solo como antialiasing (1080p → 1080p).

## Nuestro motor (rexglue/Xenia)

La escala es entera (`draw_resolution_scale_x/y`, 1 a 7) en unos 300 sitios del camino D3D12:

| Zona | Usos | Qué hace con la escala |
| --- | --- | --- |
| `d3d12/render_target_cache.cpp` | 51 | Tamaño de los render targets, EDRAM a escala, transferencias y volcados (shaders DXBC generados en código) |
| `d3d12/texture_cache.cpp`, `pipeline/texture/cache.cpp` | 64 | Memoria de resolves a escala (`scaled_resolve`), tamaño de las texturas que vienen de resolves |
| `pipeline/shader/dxbc_translator*.cpp` | 72 | Posición del píxel (SV_Position / escala), memexport, coordenadas de texturas escaladas |
| `util/draw.cpp` | 23 | Viewport, scissor, información de resolve |
| `d3d12/command_processor.cpp` | 39 | Constantes y despacho de resolves |

Clave: por **bloques** los tamaños a 1.5x son enteros (bloque de EDRAM 80x16 → 120x24; bloque de
textura 32x32 → 48x48), así que la disposición de memoria se puede mantener. Lo que no vale es
la cuenta **dentro** del bloque «píxel del juego = píxel del host / escala» con enteros: con 3/2,
2 píxeles del juego son 3 del host.

Shaders afectados que vienen solo compilados (bytecode, sin fuente en el SDK): 11 de resolve
(`resolve_*_scaled_cs`) y 22 de carga de texturas (`texture_load_*_scaled_cs`). Hay que
compilar versiones nuevas con escala racional (fxc de Windows Kits 10.0.26100 está instalado);
sus fuentes son las de Xenia (BSD): hay que descargarlas con permiso del usuario.

## Fases

1. **Escala racional.** `draw_resolution_scale` pasa a fracción por eje (num/den: 1/1 … 7/1 y
   3/2). Opción nueva `ac6_render_scale = "1.5"` (configurador y menú F4: «1080p nativo»).
   Todo lo que hoy multiplica por la escala usa num/den; con escalas enteras el resultado es
   idéntico (verificar con capturas a 1x y 2x).
2. **Render targets y viewport.** Tamaño de los RT, viewport/scissor/NDC (`GetHostViewportInfo`),
   limpiezas y la posición del píxel en el traductor (SV_Position × 2/3, redondeo hacia abajo).
3. **EDRAM a escala.** Transferencias y volcados (DXBC generado en `render_target_cache.cpp`):
   muestra del host → muestra del juego con ×den/num dentro del bloque de 120x24.
4. **Resolves.** Versiones 3/2 de los 11 shaders de resolve, más la copia directa
   (`ac6_resolve_to_texture`) para los formatos frecuentes. El medio píxel
   (`fill_half_pixel_offset`) con escala 1.5 se rellena con la primera columna o fila cubierta.
5. **Texturas desde resolves.** Versiones 3/2 de los 22 shaders `texture_load_*_scaled`, tamaño
   del host = redondeo de tamaño × 1.5 (los tamaños impares como 135 → 203 se recortan del bloque
   de 48x48).
6. **Casos de AC6.** Hangar 1280x1440 → 1920x2160, bandas del tiling predicado, copias de
   profundidad y stencil, MSAA 2x/4x, FSR 3.1 como antialiasing a 1080p.
7. **Pruebas.** Capturas a 1x y 2x idénticas a antes; a 1.5x menús, hangar y vuelo sin bordes ni
   desplazamientos de medio píxel; coste de GPU frente a 1x+FSR y 2x.

Estado: fase 0 (estudio) hecha el 23/11/2026.
