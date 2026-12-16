#pragma once
// AC6Recomp, E1: composición de la imagen final en el renderer Vulkan propio (plume). El presentador calcula el
// flujo de efectos (bilineal, CAS, FSR 1), sus constantes y el recuadro, y graba la interfaz (ImGui) en una lista;
// la aplicación (src/vk/ac6_vk_compose.cpp) lo pinta en el búfer de Ac6VkSwapchain y señala una barrera de línea
// de tiempo, que espera el swapchain antes de presentar. Código propio.

#include <cstdint>
#include <memory>
#include <vector>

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
  uint64_t vk_hdr_buffer = 0;   // VkImage A2B10G10R10 para HDR10 (0 = SDR): la composición le pasa el búfer en PQ
  uint64_t vk_back_buffer = 0;  // VkImage B8G8R8A8 del dispositivo de plume (búfer de Ac6VkSwapchain)
  uint32_t width = 0, height = 0;
  uint64_t token = 0;  // cuadro del renderer (present::AcquireNative); 0 = sin imagen del juego (negro + interfaz)
  uint32_t effect_count = 0;
  Effect effects[kMaxEffects];
  uint32_t clear_count = 0;
  uint32_t clears[4][4] = {};  // recuadro: x, y, ancho, alto
  std::vector<UiVertex> vertices;
  std::vector<UiDraw> draws;
};

// E2: reescalado en Vulkan. Lo calcula el CP en cada intercambio (ac6_upscale_plan.cpp) y la
// composición lo aplica al cuadro `token`: vectores de movimiento, reescalador e interfaz + gamma encima.
enum TemporalMode : uint32_t { kNone = 0, kFsr3 = 1, kDlss = 2, kXess = 3, kNis = 4 };
struct TemporalPlan {
  uint32_t mode = kNone;
  uint32_t rw = 0, rh = 0, ow = 0, oh = 0;  // render y salida
  uint32_t constants[28] = {};              // constantes de ac6_fsr_motion (cámara, jitter, tamaño...)
  std::vector<float> matrices;              // 16 por objeto (inv(M_actual)·M_anterior)
  float jx = 0.0f, jy = 0.0f;               // jitter en píxeles de render
  float fov = 0.66f, dt = 16.67f, sharpness = 0.5f;
  bool reset = true;
  bool have_depth = false;
  bool pwl = false;  // gamma: PWL (10 bits) o tabla (8 bits), como el front buffer
  // E3: generación de cuadros (solo FSR): además del cuadro real, el intermedio entre el anterior y este.
  bool generate = false;
  bool movie = false;  // interpolación espacial de dos cuadros completos del video
  bool disc_movie = false;  // cuadro de un video del disco (se remasteriza antes de reescalar)
  uint64_t movie_tag = 0;   // de ese video: (posición en moviepack.bin << 32) | cuadro del decodificador
  uint64_t frame = 0;  // número de cuadro del CP (si no es el siguiente al anterior, la generación empieza de nuevo)
};
// Hilo del CP: plan del cuadro. TemporalAvailable: la composición sabe hacer ese modo en esta PC.
void SetTemporalPlan(uint64_t token, TemporalPlan plan);
bool TemporalAvailable(uint32_t mode);
// E3: la generación de cuadros en Vulkan funciona (no falló al crearse). Cuadros intermedios ya presentados.
bool FrameGenerationAvailable();
uint64_t GeneratedFramesPresented();
// Token con este bit: el presentador pinta el cuadro intermedio (generado) de ese cuadro en vez del real.
constexpr uint64_t kGeneratedFrameBit = 1ull << 63;

// Hilo del presentador.
// E1 disponible: ac6_vk_compose activo, dispositivo listo y presentación por Ac6VkSwapchain (lo avisa el
// presentador en cada cuadro con SetSwapchainActive).
bool Ready();
// La composición Vulkan se usará en cuanto el presentador la active (dispositivo listo, sin fallos, variables).
bool Expected();
void SetSwapchainActive(bool active);
// Antes de que el presentador suelte o recree sus búferes traseros (espera a la GPU y suelta las importaciones).
void ReleaseBackBuffers();
// Captura de la imagen del juego de ese cuadro (R8 G8 B8 X8), como CaptureGuestOutput.
bool Capture(uint64_t token, uint32_t& width, uint32_t& height, std::vector<uint8_t>& rgbx);
// Ver cuántos cuadros se compusieron y por qué falló el último (registro y pruebas).
uint64_t ComposedFrames();
void Shutdown();
// Pinta el cuadro; semaphore/value: la barrera (VkSemaphore de línea de tiempo del dispositivo de plume) y el valor
// que espera el swapchain antes de presentar.
bool Paint(const Frame& frame, uint64_t* value, uint64_t* semaphore = nullptr);

// El swapchain en el dispositivo del juego. Objetos Vulkan como enteros; la cola
// es propia (de la familia de gráficos de plume) y se usa con `queue_mutex` tomado.
struct PresentVulkan {
  uint64_t instance = 0, physical = 0, device = 0, queue = 0;
  uint32_t family = 0;
  void* queue_mutex = nullptr;  // std::mutex*
  void* get_instance_proc = nullptr;  // PFN_vkGetInstanceProcAddr
};
bool GetPresentVulkan(PresentVulkan& out);
// Se llama (una vez) antes de destruir el dispositivo de plume, para soltar lo creado con él.
void SetBeforeDeviceDestroyed(void (*fn)());
// Texturas de la interfaz (RGBA8). Se crean en plume la primera vez que se usan.
uint64_t CreateUiTexture(uint32_t width, uint32_t height, const uint8_t* rgba);
void DestroyUiTexture(uint64_t id);

// Envoltorio del ImmediateDrawer de la aplicación (SDK, ac6_dual_immediate_drawer.cpp): cada textura se
// crea también para plume y, con un contexto de grabación, los draws se guardan en Frame en vez de pintarse.
std::unique_ptr<rex::ui::ImmediateDrawer> WrapImmediateDrawer(std::unique_ptr<rex::ui::ImmediateDrawer> inner);

}  // namespace ac6::vk::compose
