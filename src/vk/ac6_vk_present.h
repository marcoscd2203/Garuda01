#pragma once
// AC6 Vulkan, paso 18: entrega de la imagen del renderer propio al presentador del SDK (D3D12). Un
// anillo de texturas D3D12 compartidas, importadas en Vulkan, y una barrera D3D12 compartida. Así se
// conservan la ventana, los menús del port, la gamma y las capturas. Código propio.

#include <array>
#include <mutex>
#include <cstdint>
#include <utility>
#include <vector>

struct ID3D12Device;
struct ID3D12CommandQueue;
struct ID3D12Resource;
namespace plume {
struct RenderDevice;
struct RenderCommandList;
struct RenderCommandQueue;
struct RenderTexture;
}

namespace ac6::vk::present {

// Lo que FSR 3.1 (en D3D12) necesita de cada cuadro: profundidad R32_FLOAT, imagen sin HUD, jitter
// y matrices de los draws de escena.
struct FsrFrame {
  bool wanted = false;
  plume::RenderTexture* depth = nullptr;
  plume::RenderTexture* prehud = nullptr;  // R8G8B8A8
  uint32_t width = 0, height = 0;          // de las dos
  plume::RenderTexture* hud = nullptr;     // interfaz aparte, R8G8B8A8; prehud es entonces la escena
  uint32_t hud_width = 0, hud_height = 0;
  bool ten_bits = false;                   // de prehud, con interfaz aparte
  plume::RenderTexture* ids = nullptr;     // R32G32_FLOAT, del tamaño de la profundidad
  std::vector<std::pair<uint64_t, std::array<float, 16>>> objects;
  float jitter_x = 0.0f, jitter_y = 0.0f;
  std::vector<std::pair<uint64_t, std::array<float, 16>>> draws;
};
// Igual, del lado de D3D12. E5 (sin D3D12): los punteros solo dicen si el cuadro tiene esa imagen (kNativeImage).
struct FsrShared {
  bool valid = false;
  ID3D12Resource* depth = nullptr;
  ID3D12Resource* prehud = nullptr;
  ID3D12Resource* hud = nullptr;
  ID3D12Resource* ids = nullptr;
  std::vector<std::pair<uint64_t, std::array<float, 16>>> objects;
  float jitter_x = 0.0f, jitter_y = 0.0f;
  std::vector<std::pair<uint64_t, std::array<float, 16>>> draws;
};

// Hilo de grabación: copia `source` (en SHADER_READ; R8G8B8A8 o R10G10B10A2) a la siguiente textura
// del anillo. Falso si el CP aún no ha dado su dispositivo o no se pudo compartir.
// gamma: la imagen ya lleva la rampa de gamma del juego (E1.1); D3D12 aplica entonces la identidad.
bool Copy(plume::RenderDevice* device, plume::RenderCommandList* list, plume::RenderTexture* source,
          uint32_t width, uint32_t height, bool ten_bits, FsrFrame* fsr, bool gamma = false);
// Tras enviar el cuadro: señala la barrera y publica la imagen (o un cuadro sin imagen).
void Submitted(plume::RenderCommandQueue* queue, bool copied);
// E5: sin D3D12. Las imágenes son texturas de plume y la barrera, un semáforo de línea de tiempo del mismo
// dispositivo. Lo activa el CP Vulkan (Ac6VkCommandProcessor) antes del primer cuadro.
void SetNative();
bool Native();
// Marca de FsrShared en ese modo: hay imagen (no es un recurso D3D12).
inline ID3D12Resource* const kNativeImage = reinterpret_cast<ID3D12Resource*>(uintptr_t(1));
// Hilo del CP, en cada intercambio (modo sin D3D12): como Acquire, sin textura D3D12. Falso: no hay imagen propia.
bool AcquireNative(bool& ten_bits, FsrShared& fsr, bool* gamma_applied, uint64_t* token);
void Shutdown(plume::RenderDevice* device);

// Hilo del CP, en cada intercambio: imagen del cuadro correspondiente; deja en la cola D3D12 la
// espera a que Vulkan la termine. nullptr: no hay imagen propia.
// gamma_applied: la imagen ya lleva la gamma del juego.
// token: número del cuadro publicado (para la composición Vulkan de E1; 0 si no hay imagen).
ID3D12Resource* Acquire(ID3D12Device* device, ID3D12CommandQueue* queue, bool& ten_bits, FsrShared& fsr,
                        bool* gamma_applied = nullptr, uint64_t* token = nullptr);

// E1: la imagen de un cuadro publicado, para componerla en el mismo dispositivo. Mientras se tiene `lock`, la
// imagen no se reemplaza (los cambios de tamaño la recrean). semaphore/value: lo que hay que esperar en la GPU.
struct Source {
  plume::RenderTexture* texture = nullptr;
  uint32_t width = 0, height = 0;
  bool ten_bits = false;
  uint64_t generation = 0;  // cambia si la imagen se recrea
  uint64_t semaphore = 0;   // VkSemaphore (de línea de tiempo, compartido con D3D12)
  uint64_t value = 0;
  // E2: imágenes de FSR del mismo cuadro (nullptr si ese cuadro no las tiene).
  plume::RenderTexture* depth = nullptr;   // R32_FLOAT, fsr_width x fsr_height
  plume::RenderTexture* prehud = nullptr;  // escena sin interfaz (8 o 10 bits)
  plume::RenderTexture* hud = nullptr;     // interfaz R8G8B8A8, hud_width x hud_height
  plume::RenderTexture* ids = nullptr;     // R32G32_FLOAT
  uint32_t fsr_width = 0, fsr_height = 0, hud_width = 0, hud_height = 0;
  bool prehud_ten_bits = false;
};
std::unique_lock<std::mutex> LockImages();
uint64_t CompletedValue();  // diagnóstico: valor completado de la barrera compartida
bool FindSource(uint64_t token, Source& out);  // con LockImages()

// E1.1, rampa de gamma del juego. Hilo del CP, en cada intercambio: la tabla de 256 (DC_LUT_30_COLOR, para
// 8_8_8_8) y la PWL de 128x3 (DC_LUT_PWL_DATA, para 2_10_10_10). Solo cambia la generación si cambian.
void SetGammaRamp(const uint32_t* table256, const uint32_t* pwl384);
// Hilo de grabación: copia la rampa; devuelve su generación (0 = el CP aún no la ha dado).
uint64_t GammaRamp(uint32_t* table256, uint32_t* pwl384);

}  // namespace ac6::vk::present
