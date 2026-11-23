#pragma once
// AC6 Vulkan: renderer propio por D3DSurface (documentos/PLAN-VULKAN.md). Código propio.
//
// Los ganchos D3D del juego (d3d_hooks.cpp) llaman a estas funciones en el hilo del juego. Cada
// llamada deja un registro compacto en una cola; el hilo de grabación de ac6::vk lo traduce a
// órdenes Vulkan sobre el dispositivo del backend Vulkan del SDK.
//
// Hito V1 (modo «sombra», cvar ac6_vk_renderer = sombra): una VkImage real por superficie del
// juego, borrados con el valor que pasa el juego a D3DDevice_Clear, un envío por cuadro con su
// tiempo de GPU, y el modelo de copias entre superficies. No presenta nada.

#include <cstdint>

namespace rex::graphics {
class GraphicsSystem;
}

namespace ac6::vk {

// Tras crear el sistema gráfico (OnPostSetup). Sin backend Vulkan queda apagado.
void Initialize(rex::graphics::GraphicsSystem* graphics_system);
// Antes de destruir el sistema gráfico (OnShutdown).
void Shutdown();
bool Active();
// Paso 3: sonda de la base plume + XenosRecomp (cvar ac6_vk_probe; ac6_vk_base.cpp).
void ProbeBase();

// Hilo del juego.
void OnDraw(uint32_t device, const uint8_t* base);
// D3DDevice_Clear: flags de Xbox 360 (1 << n = color n, 0x10 profundidad, 0x20 stencil),
// color D3DCOLOR (ARGB), z y stencil tal como los pasa el juego.
void OnClear(uint32_t device, uint32_t rect_count, uint32_t flags, uint32_t color, float z,
             uint32_t stencil, const uint8_t* base);
// D3DDevice_Resolve (tras la llamada): banderas 0x100 borra el color, 0x200 la profundidad.
void OnResolve(uint32_t device, uint32_t flags, uint32_t dest_texture, const uint8_t* base);
// Fin de cuadro (frontera de cuadro del sistema gráfico).
void OnFrameEnd();

}  // namespace ac6::vk
