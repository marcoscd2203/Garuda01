#pragma once
// AC6Recomp, E1: composición de la imagen final en el renderer Vulkan propio (plume), sin trabajo de GPU en
// D3D12. El presentador D3D12 calcula como siempre el flujo de efectos (bilineal, CAS, FSR 1), sus constantes y
// el recuadro, y graba la interfaz (ImGui) en una lista; la aplicación (src/vk/ac6_vk_compose.cpp) lo pinta en
// el búfer trasero compartido y señala una barrera D3D12 compartida. La cola D3D12 solo espera a esa barrera
// antes de entregar el búfer a Ac6VkSwapchain. Código propio.

#include <cstdint>
#include <memory>
#include <vector>

struct ID3D12Resource;
struct ID3D12Fence;

namespace rex::ui {
class ImmediateDrawer;
}

namespace ac6::vk::compose {

constexpr uint32_t kMaxEffects = 4;

// Efectos (los shaders guest_output_*_ps del SDK). Numeración propia: la de GuestOutputPaintEffect depende de
// REX_HAS_FIDELITYFX_SDK, que solo ve la biblioteca del SDK.
enum EffectId : uint32_t {
  kBilinear,
  kBilinearDither,
  kCasSharpen,
  kCasSharpenDither,
  kCasResample,
  kCasResampleDither,
  kFsrEasu,
  kFsrRcas,
  kFsrRcasDither,
  kEffectCount,
};

// Un pase de efecto (shader de rex::ui::Presenter::GuestOutputPaintEffect).
struct Effect {
  uint32_t effect = 0;        // EffectId
  uint32_t out_w = 0, out_h = 0;
  int32_t x = 0, y = 0;       // posición de la salida (solo el último pase va con recuadro)
  float rect[4] = {};         // GuestOutputPaintRectangleConstants (convención Vulkan: +Y abajo)
  uint8_t constants[64] = {};  // constantes del efecto (BilinearConstants, CasSharpenConstants...)
  uint32_t constants_size = 0;
};

struct UiVertex {
  float x, y, u, v;
  uint32_t color;  // R8G8B8A8
};

// Un draw de la interfaz, ya expandido (sin índices).
struct UiDraw {
  uint32_t first = 0, count = 0;
  bool lines = false;
  uint64_t texture = 0;  // 0 = color sólido
  bool linear = true, repeat = false;
  uint32_t scissor[4] = {};  // x, y, ancho, alto en píxeles del búfer trasero
  float inv_size[2] = {};    // 1 / tamaño del espacio de coordenadas
};

struct Frame {
  ID3D12Resource* back_buffer = nullptr;  // B8G8R8A8, compartido
  uint32_t width = 0, height = 0;
  uint64_t token = 0;  // cuadro del renderer (present::Acquire); 0 = sin imagen del juego
  uint32_t effect_count = 0;
  Effect effects[kMaxEffects];
  uint32_t clear_count = 0;
  uint32_t clears[4][4] = {};  // recuadro: x, y, ancho, alto
  std::vector<UiVertex> vertices;
  std::vector<UiDraw> draws;
};

// Hilo del presentador.
// E1 disponible: ac6_vk_compose activo, dispositivo listo y presentación por Ac6VkSwapchain (lo avisa el
// presentador en cada cuadro con SetSwapchainActive).
bool Ready();
void SetSwapchainActive(bool active);
// Antes de que el presentador suelte o recree sus búferes traseros (espera a la GPU y suelta las importaciones).
void ReleaseBackBuffers();
// Captura de la imagen del juego de ese cuadro (R8 G8 B8 X8), como CaptureGuestOutput.
bool Capture(uint64_t token, uint32_t& width, uint32_t& height, std::vector<uint8_t>& rgbx);
// Ver cuántos cuadros se compusieron y por qué falló el último (registro y pruebas).
uint64_t ComposedFrames();
void Shutdown();
// Pinta el cuadro; fence/value: lo que debe esperar la cola D3D12 antes de presentar.
bool Paint(const Frame& frame, ID3D12Fence** fence, uint64_t* value);
// Texturas de la interfaz (RGBA8). Se crean en plume la primera vez que se usan.
uint64_t CreateUiTexture(uint32_t width, uint32_t height, const uint8_t* rgba);
void DestroyUiTexture(uint64_t id);

// Envoltorio del ImmediateDrawer de la aplicación (SDK, d3d12/ac6_dual_immediate_drawer.cpp): cada textura se
// crea también para plume y, con un contexto de grabación, los draws se guardan en Frame en vez de pintarse.
std::unique_ptr<rex::ui::ImmediateDrawer> WrapImmediateDrawer(std::unique_ptr<rex::ui::ImmediateDrawer> inner);

}  // namespace ac6::vk::compose
