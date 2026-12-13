#pragma once
// AC6 Vulkan: renderer propio por D3DSurface (documentos/PLAN-VULKAN.md). Código propio.
//
// Los ganchos D3D del juego (d3d_hooks.cpp) llaman a estas funciones en el hilo del juego. Cada
// llamada deja un registro compacto en una cola; el hilo de grabación de ac6::vk lo traduce a
// órdenes de plume (renderbag, MIT) sobre un dispositivo Vulkan propio, independiente del backend
// gráfico del SDK.
//
// Modo «sombra» (cvar ac6_vk_renderer = sombra): una textura por superficie del juego, borrados
// (también por rectángulos) con el valor que pasa el juego a D3DDevice_Clear, un envío por cuadro
// con su tiempo de GPU, y el modelo de copias entre superficies. No presenta nada.

#include <cstdint>
#include <string>

namespace rex::graphics {
class GraphicsSystem;
}
namespace rex::memory {
class Memory;
}

namespace ac6::vk {

// Tras crear el sistema gráfico (OnPostSetup, antes de arrancar el juego). Con ac6_vk_replay
// reproduce la captura y termina el proceso aquí mismo.
void Initialize(rex::graphics::GraphicsSystem* graphics_system, rex::memory::Memory* memory);
// Antes de destruir el sistema gráfico (OnShutdown).
// Antes de terminar el título: ningún hilo del juego queda dentro del renderer con un candado tomado.
void CloseGuestGate();
void Shutdown();
bool Active();
// El renderer propio dibuja el juego (modo todo), no el motor anterior.
bool Replaces();
// E5: hay una tarjeta con Vulkan 1.2 (se mira antes de crear el sistema gráfico).
bool VulkanUsable();
// Microcódigo parcheado del VS: D3D lo copia al anillo si la GPU usa el del objeto (0x821ECEB0).
void OnVsLoad(uint32_t header);  // 0x821ED020: se carga un shader
void OnVsInline(uint32_t object, uint32_t code, uint32_t bytes, const uint8_t* base);
// Paso 3: sonda de la base plume + XenosRecomp (cvar ac6_vk_probe; ac6_vk_base.cpp).
void ProbeBase();

// Hilo del juego.
// Tras cada draw del juego. Paso 9: encola también la instantánea del estado del dispositivo
// (registros de contexto, constantes de fetch y ALU, shaders e índices).
void OnDraw(uint32_t device, uint32_t prim, bool indexed, uint32_t start, uint32_t count,
            const uint8_t* base, int32_t base_vertex = 0,
            const uint8_t* inline_vertices = nullptr, uint32_t inline_bytes = 0);
// D3DDevice_Clear: rectángulos D3DRECT (dirección del juego, 0 = todo), flags de Xbox 360
// (1 << n = color n, 0x10 profundidad, 0x20 stencil), color D3DCOLOR (ARGB), z y stencil tal como
// los pasa el juego.
void OnClear(uint32_t device, uint32_t rect_count, uint32_t rects, uint32_t flags, uint32_t color,
             float z, uint32_t stencil, const uint8_t* base);
// D3DDevice_ClearF: rect (4 enteros o 0) y color D3DVECTOR4.
void OnClearF(uint32_t device, uint32_t flags, uint32_t rect, uint32_t color4, float z, uint32_t stencil,
              const uint8_t* base);
// D3DDevice_Resolve (tras la llamada): banderas 0x100 borra el color, 0x200 la profundidad.
// Resolve: r4=Flags, r5=pSourceRect, r6=pDestTexture, r10=pClearColor (D3DVECTOR4), f1=ClearZ,
// ClearStencil en la pila del llamador (r1+0x5C). Flags 0x100 borra color, 0x200 profundidad.
void OnResolve(uint32_t device, uint32_t flags, uint32_t source_rect, uint32_t dest_texture,
               uint32_t dest_point, uint32_t dest_level, uint32_t dest_slice, uint32_t clear_color,
               float z, uint32_t stencil, const uint8_t* base);
// Fin de cuadro (frontera de cuadro del sistema gráfico; salta ~2 veces por cuadro del juego y
// deja de contar en cuanto el juego llama a Swap).
void OnFrameEnd();

// Paso 7 (antes de llamar a la función original salvo que se diga otra cosa):
// D3DDevice_Swap 0x821F03B0 (r3 dispositivo, r4 front buffer): el cuadro real.
void OnSwap(uint32_t device, uint32_t front_buffer, const uint8_t* base);
// BeginTiling 0x821E4630 (r4 flags, r5 rectángulos, r6 pTileRects, r7 pClearColor, f1 Z).
void OnBeginTiling(uint32_t device, uint32_t flags, uint32_t count, uint32_t rects,
                   uint32_t clear_color, float z, uint32_t stencil, const uint8_t* base);
// EndTiling 0x821E4AD0 (r4 flags de resolve, r5 pResolveRects, r6 textura destino, r7 pClearColor,
// f1 Z).
void OnEndTiling(uint32_t device, uint32_t flags, uint32_t rects, uint32_t dest_texture,
                 uint32_t clear_color, float z, const uint8_t* base);
// Espera de D3D a la GPU 0x821E64A8.
void OnGpuWait(uint32_t device);
// Rampas de gamma 0x821EB8B8 (normal) y 0x821EB998 (PWL): r4 = rampa.
void OnGamma(uint32_t device, bool pwl, uint32_t ramp);
// Inicialización del objeto shader (después): VS 0x821DE508 / PS 0x821DE2D0, r3 objeto, r4 microcódigo.
// Paso 10: además manda el contenedor del objeto a traducir a SPIR-V.
void OnShaderCreate(bool pixel, uint32_t object, uint32_t function, const uint8_t* base);
// Quads en línea 0x821DEED0 (menús): r5 vértices de 20 bytes en r6, copiados al anillo.
void OnInlineQuads(uint32_t device, uint32_t vertex_count, uint32_t vertices);

// Modos del renderer: sombra (no presenta), presenta (la imagen propia en la ventana; la GPU
// emulada también dibuja) y todo (la GPU emulada no dibuja).
bool Presenting();
bool ReplacesGpu();
// Hilo del CP: espera a que el hilo de grabación procese todo lo encolado hasta ahora (antes de
// escribir una valla, para que el juego no pise los datos que aún hay que leer).
void WaitRecorded();
// Medias de toda la sesión: GPU y CPU del hilo de grabación, ms por cuadro.
void SessionAverages(double& gpu_ms, double& cpu_ms);
// Contadores de la sesión (para medias por tramos: medición del compilador).
void SessionCounters(uint64_t& gpu_us, uint64_t& gpu_samples, uint64_t& busy_us);
// Guarda ya la caché de pipelines del controlador (antes de cerrar el juego a la fuerza).
void SavePipelineCacheNow();
// Pantalla de preparación del primer inicio (ac6_first_run): crea a toda velocidad los pipelines guardados que ya
// tienen sus shaders. Begin devuelve false si no hay renderer Vulkan. Progress: true al terminar.
bool BeginStartupPrep();
bool StartupPrepProgress(uint32_t& done, uint32_t& total);
void EndStartupPrep();
// Identidad de la tarjeta y su controlador (vacía sin renderer).
std::string DeviceIdentity();

}  // namespace ac6::vk
