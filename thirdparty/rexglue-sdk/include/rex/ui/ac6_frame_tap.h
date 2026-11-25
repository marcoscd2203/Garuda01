// AC6Recomp - copia asíncrona de la imagen final del juego para grabar video.
// El presentador copia cada cuadro en un anillo de buffers de lectura sin esperar a la GPU; el
// codificador los recoge en orden y los libera. Sin hueco libre, el cuadro se descarta.
#pragma once

#include <atomic>
#include <cstdint>

namespace rex::ui::ac6_tap {

struct Frame {
  const uint8_t* pixels = nullptr;  // R10G10B10A2, R en los bits bajos
  uint32_t width = 0, height = 0, pitch = 0;
  int64_t time_us = 0;  // steady_clock
  int slot = -1;
};

inline std::atomic<bool> enabled{false};

// Siguiente cuadro, ya terminado por la GPU. Devuelve false si no llega ninguno a tiempo.
bool Next(Frame& out, uint32_t timeout_ms);
void Release(int slot);
// Cuadros descartados por falta de hueco desde la última llamada a Reset().
uint64_t Dropped();
// Descarta lo pendiente y pone el contador a cero (con enabled en false).
void Reset();
// El presentador se destruye.
void Shutdown();

}  // namespace rex::ui::ac6_tap
