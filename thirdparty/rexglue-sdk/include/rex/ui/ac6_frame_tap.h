// AC6Recomp - copia asíncrona de la imagen final del juego para grabar video.
// El presentador copia cada cuadro en un anillo de buffers de lectura sin esperar a la GPU; el
// codificador los recoge en orden y los libera. Sin hueco libre, el cuadro se descarta.
#pragma once

#include <atomic>
#include <cstdint>

namespace rex::ui::ac6_tap {

struct Frame {
  const uint8_t* pixels = nullptr;  // R10G10B10A2, R en los bits bajos (o R8G8B8A8 si rgba8)
  bool rgba8 = false;
  uint32_t width = 0, height = 0, pitch = 0;
  int64_t time_us = 0;  // steady_clock
  int slot = -1;
  uint64_t movie_tag = 0;  // video del disco: (posición en moviepack.bin << 32) | cuadro; 0 si no hay
};

inline std::atomic<bool> enabled{false};

// Siguiente cuadro, ya terminado por la GPU. Devuelve false si no llega ninguno a tiempo.
bool Next(Frame& out, uint32_t timeout_ms);
// Productor (composición Vulkan): el cuadro ya está en memoria de la CPU y se copia. time_us: cuando
// se pintó. Sin hueco libre, se descarta.
void Push(const uint8_t* pixels, uint32_t width, uint32_t height, uint32_t pitch, bool rgba8, int64_t time_us,
          uint64_t movie_tag = 0);
// Lectura en 10 bits (R en los bits bajos) de un píxel de una fila, sea cual sea el formato del cuadro.
inline uint32_t Pixel10(const Frame& f, const uint8_t* row, uint32_t x) {
  const uint32_t p = reinterpret_cast<const uint32_t*>(row)[x];
  if (!f.rgba8) return p;
  auto c = [](uint32_t v) { return (v << 2) | (v >> 6); };
  return c(p & 255) | (c((p >> 8) & 255) << 10) | (c((p >> 16) & 255) << 20) | (3u << 30);
}
void Release(int slot);
// Cuadros descartados por falta de hueco desde la última llamada a Reset().
uint64_t Dropped();
// Descarta lo pendiente y pone el contador a cero (con enabled en false).
void Reset();
// El presentador se destruye.
void Shutdown();

}  // namespace rex::ui::ac6_tap
