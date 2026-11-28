# Renderer Vulkan propio de AC6 (entorno `E:\AC6\AC6Recomp-vulkan`)

Decisión del usuario (23/11/2026): el renderer por superficie (fase 4c.2 de `PLAN-FUNCIONES.md`)
se hace en **Vulkan**, como capa propia para este juego, en un entorno de trabajo aparte. El
port principal (`E:\AC6\AC6Recomp-desarrollo`, D3D12, instalado en `E:\AC6\AC6Recomp`) no se toca.

## Entorno

| Qué | Dónde |
| --- | --- |
| Código | `E:\AC6\AC6Recomp-vulkan\Source`, rama git `vulkan-propio` (solo local; base `f0bba6f2` = estado de desarrollo del 23/11) |
| Compilar | `herramientas\compilar.ps1` (el preset activa `REXGLUE_USE_VULKAN=ON`; el backend por defecto pasa a ser `vulkan`) |
| Instalar | `herramientas\instalar.ps1` → `E:\AC6\AC6Recomp-vulkan\juego` (nunca la instalación principal) |
| Probar | `herramientas\probar.ps1` (oculto, sin sonido, partidas de prueba en `pruebas\partidas`) |
| Estado | `PENDIENTES.md` de este entorno |

Lo que se demuestre aquí se lleva después a desarrollo con cuidado (o desarrollo pasa a este
entorno cuando el renderer Vulkan supere al D3D12).

## Reglas

- Sala limpia respecto a GracemeriaRecomp (GPL-3): solo hechos del juego e ideas de arquitectura.
- Se reutiliza del SDK rexglue (BSD-3) lo que no es emulación de la EDRAM: instancia y dispositivo
  Vulkan (`ui/vulkan`), presentador, traductor de microcódigo Xenos → SPIR-V
  (`pipeline/shader/spirv_translator*`), conversión y destileado de texturas, VMA.
- Todo lo nuevo vive en `Source/src/vk/` (espacio de nombres `ac6::vk`) con un interruptor:
  `ac6_vk_renderer = off | sombra | menus | todo`.

## Arquitectura: «AC6 Vulkan» (capa `ac6::vk`)

El juego ya nos describe todo lo que dibuja sin PM4 (fases 4a, 4b y 4c.1, verificado al 99,995 %):
estado de registros desde el dispositivo, literales de los shaders, índices, superficie de cada
draw y textura de destino de cada resolve. La capa traduce esas llamadas D3D del juego a Vulkan:

```
hilo del juego (ganchos D3D: Draw, Clear, Resolve, Swap, SetTexture…)
   │  registro compacto por llamada (estado ya leído del dispositivo)
   ▼
cola sin bloqueo  ──►  hilo de grabación ac6::vk
                         ├─ Superficies: una VkImage por clave de D3DSurface
                         │   (base EDRAM, pitch, alto, muestras, formato, color/Z);
                         │   copia del último escritor solo si hace falta;
                         │   Clear con el valor del gancho del juego (sin transferencias)
                         ├─ Shaders: microcódigo → SPIR-V (traductor del SDK),
                         │   caché por hash; pipelines por estado
                         ├─ Texturas: memoria del invitado → VkImage (destileado del SDK);
                         │   las que vienen de un resolve usan la imagen escalada
                         ├─ Resolve: copia / blit de la superficie a una imagen por dirección
                         │   de destino (a escala); escritura a memoria del invitado solo si
                         │   la CPU la lee
                         └─ Swap: entrega la imagen al presentador Vulkan del SDK
```

Ventajas frente al camino emulado: sin EDRAM ni transferencias entre formatos (~1,5 ms por cuadro
a 2x solo en Z), escala decimal (1,5x = 1080p nativo) sin reescribir los 33 shaders de Xenia,
y la grabación sale del hilo del CP.

## Hitos

- **V0 — base Vulkan.** Compilar con Vulkan y comprobar que el juego arranca con el backend Vulkan
  del SDK (emulado). Medir frente a D3D12. Da el dispositivo, el presentador y la validación.
- **V1 — esqueleto de la capa.** `src/vk/`: acceso al dispositivo del SDK, cola de registros desde
  los ganchos, hilo de grabación, superficies como VkImage reales (modelo de
  `ac6_native_surfaces.cpp`), Clear con el valor del juego. En modo `sombra`: graba y ejecuta en
  una cola aparte, no presenta. Capas de validación en las pruebas.
- **V2 — menús 2D en sombra.** Shaders y texturas reales; volcar las superficies y comparar con
  las capturas del camino emulado (título, menús).
- **V3 — presentar.** Modo `menus`: la imagen de la capa se presenta y el CP deja de ejecutar los
  draws de esos cuadros.
- **V4 — hangar y vuelo.** Tiling predicado como un único pase, MSAA, profundidad entre MSAA,
  stencil; `todo` apaga la ejecución de PM4 (las esperas a la GPU se contestan enseguida).
- **V5 — escala 1,5x y FSR 3.1 en Vulkan** (FidelityFX tiene backend Vulkan), vectores por objeto.

## E1: compositor Vulkan sin D3D12 (reescaladores espaciales), plan detallado (27/11/2026)

Hoy cada cuadro hace: renderer (dispositivo plume) → textura D3D12 compartida → CP D3D12 (gamma PWL/tabla del
juego) → presentador D3D12 (bilineal/CAS/FSR 1, recuadro y barras, ImGui: menú F4, FPS, avisos) → textura
compartida → `Ac6VkSwapchain` (tercer dispositivo, Vulkan) → blit y presentación. E1 quita los dos saltos a D3D12
cuando no hay reescalador temporal (DLSS, XeSS y FSR 3.1 siguen por D3D12 hasta E2/E4).

1. **E1.1 Gamma en Vulkan. ✅ Hecho (27/11/2026).** El CP copia la rampa en cada intercambio
   (`present::SetGammaRamp`, con generación) y el hilo de grabación la aplica en un pase propio
   (`ApplyGamma` en `ac6_vk.cpp`) antes de `present::Copy`; el cuadro publicado lleva la marca y D3D12 sube
   entonces la identidad exacta (tabla `(i<<2)|(i>>6)`, PWL base `i*512`, delta 512). Variable `ac6_vk_gamma`
   (activa). No actúa con FSR 3.1, DLSS, XeSS ni NIS (componen antes de la gamma; pasarán en E2/E4).
   Verificado con `ac6_gamma_test_ramp` (curva distinta por canal) en pausa: diferencia máxima 1/255 fuera de un
   icono animado. La PWL (front buffer 2_10_10_10) no se ejercita: AC6 presenta en 8_8_8_8.
2. **E1.2 Efectos espaciales en plume. ✅** Bilineal, CAS (afilado y remuestreo) y FSR 1 (EASU + RCAS), con
   tramado: PS SPIR-V del SDK (`ui/shaders/vulkan_spirv`) con las constantes que calcula el presentador D3D12
   (`BilinearConstants`, `CasSharpenConstants`...). El VS es propio en HLSL: con el SPIR-V
   `guest_output_triangle_strip_rect_vs` no se pintaba nada en plume. La imagen del cuadro se copia a una textura
   propia antes de muestrearla. Intermedios en R10G10B10A2, como D3D12.
3. **E1.3 ImGui en plume. ✅** No es un `ImmediateDrawer` nuevo: el de la aplicación se envuelve
   (`d3d12/ac6_dual_immediate_drawer.cpp`). Cada textura se crea en D3D12 y en plume (esta, al primer uso), y con
   el contexto de grabación (`Ac6RecordUIDrawContext`) los draws se guardan expandidos (sin índices) y la
   composición los pinta con shaders propios (vértices en un búfer de almacenamiento, texturas sin límite).
4. **E1.4 Entrega al swapchain sin D3D12. ✅** Sin exportar nada: el búfer trasero de `Ac6VkSwapchain` ya es una
   textura D3D12 compartida, y la composición la importa en plume y pinta en ella. La cola D3D12 solo espera a la
   barrera compartida de la composición (`Wait`) antes de `Present`; no ejecuta listas. Se conservan los modos de
   presentación, VRR, Reflex y los cambios de tamaño (`ReleaseBackBuffers`). Si E1 falla en un cuadro, ese cuadro
   va por D3D12 (con la imagen anterior del buzón).
5. **E1.5 Capturas, volcados y pruebas. ✅** `CaptureGuestOutput` (capturas `ac6_screenshot_dir`) lee la imagen
   Vulkan del cuadro. La grabación de video y `ac6_frame_dump` leen la imagen del buzón: mientras graban, E1 se
   aparta y va el camino D3D12. Verificado fuera de pantalla con la ventana real (ver PENDIENTES 27/11).

Variable: `ac6_vk_compose` (activa; E1 cuando no hay reescalador temporal ni grabación). Diagnóstico:
`ac6_vk_compose_test` (shader propio en el último pase y registro de la copia, el anillo y el búfer trasero) y
`ac6_menu_test_open` (abre el menú F4 en pruebas).

**Qué sigue usando D3D12 con E1:** el CP (GPU emulada ligera, vallas e interrupciones), la cola D3D12 como relevo
de sincronización (espera y señal, sin trabajo de GPU), FSR 3.1/DLSS/XeSS/NIS (E2-E4) y la grabación de video.

## E2-E4: reescaladores y generación de cuadros en la composición Vulkan (27/11/2026)

El CP sigue calculando el plan de cada cuadro (`ac6fsr::PlanVulkan` en `d3d12/ac6_fsr.cpp`: cámara, jitter, objetos,
reinicios; la misma lógica que en D3D12) y lo deja con `compose::SetTemporalPlan(token, plan)`. Al pintar ese
cuadro, `ac6_vk_compose.cpp` hace en plume: copia de la escena sin interfaz, profundidad y números de objeto
(vuelo) o de la imagen del cuadro (menús, con máscara de interfaz si hay escena previa) → vectores de movimiento y
máscara → reescalador → interfaz y gamma del juego encima → cadena de efectos de E1. D3D12 no hace trabajo de GPU.

- **E2 FSR 3.1.6:** cargador `amd_fidelityfx_loader_vk.dll` + `amd_fidelityfx_upscaler_vk.dll` (SDK 2.4 de AMD,
  la misma versión que D3D12; cabeceras en `thirdparty/ffx-sdk-2.4`). Sin ellas, la DLL 3.1.4
  (`amd_fidelityfx_vk.dll`). El contexto (y la carga de la DLL) se crean en segundo plano; mientras, el cuadro va con
  reescalado bilineal y gamma. FSR 3.1.6 necesita `VK_KHR_compute_shader_derivatives` (se activa al crear el
  dispositivo si `present_effect = fsr3`).
- **NIS:** shader de cómputo propio (SPIR-V en `src/vk/shaders/ac6_nis_vk_cs.h`), tras la gamma, como en D3D12.
- **E3 generación de cuadros:** contexto de FidelityFX sin swapchain (`FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY`,
  `amd_fidelityfx_framegeneration_vk.dll`) que genera a una textura; la interfaz de ese cuadro va encima. El CP
  entrega primero el intermedio (token con `compose::kGeneratedFrameBit`) y medio intervalo después el real, como en
  D3D12. Sirve con FSR, DLSS y XeSS.
- **E4 DLSS y XeSS:** `src/vk/ac6_vk_dlss_xess.cpp`. NGX con su API Vulkan (iniciado en segundo plano: tarda 3-10 s)
  y XeSS con la API Vulkan de `libxess.dll` (pipelines en segundo plano con `xessVKBuildPipelines`). Piden
  extensiones (y XeSS características e instancia Vulkan 1.3) antes de crear la instancia y el dispositivo de plume:
  `upscalers::PrepareInstance/PrepareDevice`, con los ganchos `plume::ac6ExtraInstanceExtensions`,
  `ac6ExtraDeviceExtensions`, `ac6MergeDeviceFeatures` y `ac6InstanceApiVersion`. Solo cambian el dispositivo si
  `present_effect` elige uno de ellos.
- **Reflex** ya iba por Vulkan (`VK_NV_low_latency2` en `Ac6VkSwapchain`), sin cambios.
- Variable `ac6_vk_upscale` (activa): `false` vuelve al camino D3D12. Mientras la composición se prepara (primeros
  cuadros) no se usa el reescalador de D3D12 (evita crear también su contexto); si en ~10 s no llega, sí.

**Qué queda en D3D12 tras E4:** el CP (vallas e interrupciones), la cola D3D12 como relevo de sincronización y la
grabación de video / `ac6_frame_dump` (leen la imagen del buzón: mientras graban, el cuadro va por D3D12). Siguiente:
E5 (quitar el dispositivo D3D12 y la copia entre API).

## E5: quitar D3D12 (27/11/2026)

- **E5.1 ✅** Swapchain en el dispositivo de plume (sin tercer dispositivo ni relevo por la cola D3D12): `Ac6VkSwapchain`
  con `compose::GetPresentVulkan`; el cuadro compuesto en Vulkan espera en la GPU a la barrera de la composición.
  `ac6_present_shared` (activa).
- **E5.2 ✅** Grabación de video y volcado de cuadros desde la composición (`ac6_tap::Push`).
- **E5.3 ✅** CP sin D3D12 (`Ac6VkGraphicsSystem` en `rexglue-sdk/src/graphics/d3d12/ac6_vk_graphics.cpp`): procesador
  de órdenes ligero (registros, vallas, interrupciones, avisos de draws y copias al renderer) y el intercambio de E1/E2
  (número de cuadro, plan del reescalado, ritmo de la generación de cuadros, Reflex). Sin camino D3D12: si la
  composición no sabe reescalar, el cuadro va sin reescalar; FXAA del SDK no existe en este modo.
- **E5.4 ✅** Presentador sin D3D12 (`Ac6VkPresenter`): swapchain en el dispositivo de plume con búferes Vulkan propios
  (sin memoria compartida), composición e ImGui solo en plume (el dibujador doble sin dibujador interior), buzón con solo
  el número de cuadro y, antes del primer cuadro, negro con la interfaz. `ac6_present`/`compose` usan semáforos de línea
  de tiempo propios en este modo. Variable `ac6_sin_d3d12` (activa; requiere Vulkan 1.2; `false` = motor D3D12 debajo,
  como antes). No se crea el dispositivo D3D12; su código sigue compilado como reserva.

