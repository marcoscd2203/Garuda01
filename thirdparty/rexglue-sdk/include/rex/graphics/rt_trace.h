#pragma once
// AC6Recomp: traza de render targets por cuadro (draws, transferencias de EDRAM y resolves),
// para saber qué transferencias se leen de verdad. Solo con ac6_rt_trace_file y durante
// ac6_rt_trace_frames cuadros a partir de ac6_rt_trace_start_frame (contados por swaps).

#include <cstdint>

namespace rex::graphics::rt_trace {

bool Active();
void Printf(const char* format, ...);
// Llamado en cada swap del juego.
void FrameBoundary();

}  // namespace rex::graphics::rt_trace
