// AC6Recomp: FSR 3.1 temporal en el procesador de comandos D3D12.
//
// Flujo por cuadro:
//  - Cada draw de escena con matriz en c218-c221 se registra (RecordDraw). Con los draws
//    estáticos que se repiten entre cuadros se obtiene la reproyección de cámara
//    R = inv(M_actual) · M_anterior (independiente de la matriz de mundo).
//  - Los draws de escena (z activo, clipping activo) reciben un jitter subpíxel (GetJitter).
//  - Los resolves de profundidad de escena y de color a 1x se copian (CaptureDepth/Color).
//  - En el swap: el color con gamma va a una textura propia (ColorTarget) y Dispatch genera
//    vectores de movimiento y la máscara del HUD y llama a FSR 3.1, que escribe la salida
//    a resolución de pantalla en la textura del presentador.
#pragma once

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

#include <rex/ui/d3d12/d3d12_api.h>

namespace rex::graphics {
class Shader;
namespace d3d12 {
class D3D12CommandProcessor;
}  // namespace d3d12

namespace ac6fsr {

// FSR 3.1 elegido (present_effect=fsr3) y disponible.
bool Active();

// Registra la matriz c218-c221 de un draw de escena (filas, vector fila).
void RecordDraw(uint64_t key, const float* rows16);

// Jitter del cuadro actual en píxeles host (x a la derecha, y hacia abajo).
bool GetJitter(float& x_pixels, float& y_pixels);

// Renderer propio (AC6 Vulkan): jitter del cuadro que empieza a grabarse (lo lleva él mismo). Falso
// si FSR no está acumulando.
bool NextExternalJitter(float& x_pixels, float& y_pixels);

}  // namespace ac6fsr

namespace d3d12::ac6fsr {

// Cuadro del renderer propio: lo que aquí se captura de la EDRAM, ya hecho. Vale para el próximo
// Dispatch. depth: R32_FLOAT; prehud: R8G8B8A8 o nullptr; los dos a tamaño de render y legibles.
using ExternalDraws = std::vector<std::pair<uint64_t, std::array<float, 16>>>;
void SetExternalFrame(ID3D12Resource* depth, ID3D12Resource* prehud, float jitter_x, float jitter_y,
                      const ExternalDraws& draws);

// Copia (sub)rectángulos en píxeles host del render target a las texturas de escena. El
// llamador deja el render target en NON_PIXEL_SHADER_RESOURCE.
void CaptureDepth(D3D12CommandProcessor& cp, D3D12_CPU_DESCRIPTOR_HANDLE rt_srv, bool msaa,
                  uint32_t src_x, uint32_t src_y, uint32_t dst_x, uint32_t dst_y,
                  uint32_t width, uint32_t height, uint32_t full_width, uint32_t full_height);
void CaptureColor(D3D12CommandProcessor& cp, ID3D12Resource* rt, uint32_t dest_base,
                  uint32_t width, uint32_t height);

// Decide el tamaño de salida (pantalla) para este swap. false = sin FSR 3.1.
bool PlanOutput(uint32_t render_width, uint32_t render_height, uint32_t& output_width,
                uint32_t& output_height);

// Textura (tamaño de render) donde el swap aplica la gamma antes de FSR.
ID3D12Resource* ColorTarget(D3D12CommandProcessor& cp, uint32_t width, uint32_t height,
                            DXGI_FORMAT format);
D3D12_RESOURCE_STATES ColorTargetInitialState();

// Genera vectores y máscara y graba FSR 3.1 hacia output (estado UAV al llamarse).
bool Dispatch(D3D12CommandProcessor& cp, ID3D12Resource* swap_texture,
              const D3D12_SHADER_RESOURCE_VIEW_DESC& swap_srv_desc, uint32_t frontbuffer_ptr,
              ID3D12Resource* output, uint32_t output_width, uint32_t output_height,
              uint32_t render_width, uint32_t render_height);

// Fin de cuadro: rota los draws registrados y avanza el jitter.
void EndFrame();

// Cierre: libera DLSS antes que el dispositivo (si no, su hilo falla al salir).
void Shutdown(ID3D12Device* device);

}  // namespace d3d12::ac6fsr
}  // namespace rex::graphics
