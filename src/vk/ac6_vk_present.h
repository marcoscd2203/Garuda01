#pragma once
// AC6 Vulkan, paso 18: entrega de la imagen del renderer propio al procesador de órdenes y a la composición: un
// anillo de texturas de plume y una barrera (semáforo de línea de tiempo) del mismo dispositivo. Código propio.

#include <array>
#include <mutex>
#include <cstdint>
#include <utility>
#include <vector>

namespace plume {
struct RenderDevice;
struct RenderCommandList;
struct RenderCommandQueue;
struct RenderTexture;
}

namespace ac6::vk::present {

// Lo que el reescalado temporal necesita de cada cuadro: profundidad R32_FLOAT, imagen sin HUD, jitter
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
  // Vista-proyección de la escena (WVP · World⁻¹) de los draws que traen las dos matrices.
  std::vector<std::array<float, 16>> cameras;
};
// Igual, del lado del procesador de órdenes: qué imágenes tiene el cuadro (están en el anillo, ver Source).
struct FsrShared {
  bool valid = false;
  bool disc_movie = false;
  uint64_t movie_tag = 0;  // (posición en moviepack.bin << 32) | cuadro del decodificador
  bool depth = false;
  bool prehud = false;
  bool hud = false;
  bool ids = false;
  std::vector<std::pair<uint64_t, std::array<float, 16>>> objects;
  float jitter_x = 0.0f, jitter_y = 0.0f;
  std::vector<std::pair<uint64_t, std::array<float, 16>>> draws;
  // Vista-proyección de la escena (WVP · World⁻¹) de los draws que traen las dos matrices.
  std::vector<std::array<float, 16>> cameras;
};

// Hilo de grabación: copia `source` (en SHADER_READ; R8G8B8A8 o R10G10B10A2) a la siguiente textura
// del anillo. Falso si el CP aún no ha llamado a SetNative o no se pudo crear la imagen.
// gamma: la imagen ya lleva la rampa de gamma del juego (E1.1).
bool Copy(plume::RenderDevice* device, plume::RenderCommandList* list, plume::RenderTexture* source,
          uint32_t width, uint32_t height, bool ten_bits, FsrFrame* fsr, bool gamma = false, uint64_t movie_tag = 0);
// Tras enviar el cuadro: señala la barrera y publica la imagen (o un cuadro sin imagen).
void Submitted(plume::RenderCommandQueue* queue, bool copied);
// Lo activa el CP Vulkan (Ac6VkCommandProcessor) antes del primer cuadro.
void SetNative();
bool Native();
// Hilo del CP, en cada intercambio: el cuadro correspondiente. Falso: no hay imagen propia.
// gamma_applied: la imagen ya lleva la gamma del juego. token: número del cuadro publicado (0 si no hay imagen).
bool AcquireNative(bool& ten_bits, FsrShared& fsr, bool* gamma_applied, uint64_t* token);
void Shutdown(plume::RenderDevice* device);

// E1: la imagen de un cuadro publicado, para componerla en el mismo dispositivo. Mientras se tiene `lock`, la
// imagen no se reemplaza (los cambios de tamaño la recrean). semaphore/value: lo que hay que esperar en la GPU.
struct Source {
  plume::RenderTexture* texture = nullptr;
  uint32_t width = 0, height = 0;
  bool ten_bits = false;
  uint64_t generation = 0;  // cambia si la imagen se recrea
  uint64_t semaphore = 0;   // VkSemaphore de línea de tiempo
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
uint64_t CompletedValue();  // diagnóstico: valor completado de la barrera
bool FindSource(uint64_t token, Source& out);  // con LockImages()

// E1.1, rampa de gamma del juego. Hilo del CP, en cada intercambio: la tabla de 256 (DC_LUT_30_COLOR, para
// 8_8_8_8) y la PWL de 128x3 (DC_LUT_PWL_DATA, para 2_10_10_10). Solo cambia la generación si cambian.
void SetGammaRamp(const uint32_t* table256, const uint32_t* pwl384);
// Hilo de grabación: copia la rampa; devuelve su generación (0 = el CP aún no la ha dado).
uint64_t GammaRamp(uint32_t* table256, uint32_t* pwl384);

}  // namespace ac6::vk::present
