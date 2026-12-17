#pragma once
// AC6Recomp: refresco del monitor para acompasar la presentación (17/12/2026).
//
// El limitador del juego va a 60,000 cuadros/s y el monitor a su ritmo (60,0012 Hz medidos en el del usuario): la fase
// entre los dos se desliza muy despacio y, cuando la presentación cae junto al refresco, una variación de 1 ms basta para
// que un refresco repita cuadro y el siguiente se salte uno. Son tramos de minutos con microtirones que no salen en los
// FPS (el juego sigue haciendo un cuadro cada 16,67 ms). La swapchain mide aquí el refresco real y la fase de cada cuadro
// presentado, y GraphicsSystem::PaceGuestPresent corrige el paso para dejarla siempre en el mismo sitio.
#include <atomic>
#include <cstdint>

namespace rex::graphics::vblank {

// Tiempos en nanosegundos de steady_clock. period_ns = 0: sin medida (pantalla apagada, función no disponible).
inline std::atomic<int64_t> last_ns{0}, period_ns{0};
// Lo que sobra o falta (ns) para que el cuadro se presente en la fase elegida (negativo: llega pronto), y cuántas medidas.
inline std::atomic<int64_t> phase_error_ns{0};
inline std::atomic<uint32_t> phase_samples{0};
// Presentaciones con sincronización (mailbox, fifo): sin ella no hay nada que acompasar.
inline std::atomic<bool> synced{false};
// Refrescos sin cuadro nuevo y cuadros que no llegaron a verse, estimados con las horas de presentación. El lector los
// pone a cero (registro de rendimiento).
inline std::atomic<uint32_t> repeated{0}, skipped{0};

// Punto del refresco (parte del periodo tras el último) en que debe presentarse cada cuadro: lejos de los dos bordes y
// con sitio para que la GPU lo acabe antes del refresco siguiente.
inline constexpr double kTargetPhase = 0.40;

}  // namespace rex::graphics::vblank
