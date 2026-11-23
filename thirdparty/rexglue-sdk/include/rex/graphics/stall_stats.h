#pragma once
// AC6Recomp: contadores acumulados de trabajo que puede frenar un cuadro (compilación de
// shaders y pipelines, carga de texturas) y la última espera del juego a la GPU emulada.
// Los lee el registro de problemas (ac6_issue_log) para explicar cada tirón.

#include <atomic>
#include <cstdint>

namespace rex::graphics::stall_stats {

inline std::atomic<uint64_t> shaders_translated{0};
// Pipelines creados en el hilo de la GPU (frenan el cuadro) y en hilos de fondo.
inline std::atomic<uint64_t> pipelines_sync{0};
inline std::atomic<uint64_t> pipelines_async{0};
inline std::atomic<uint64_t> textures_loaded{0};
// Presentaciones reales del swapchain (lo que miden RTSS y el monitor): número total, mayor
// intervalo entre dos y número de intervalos > 25 ms desde la última lectura (el lector los
// pone a 0 con exchange).
inline std::atomic<uint64_t> host_presents{0};
inline std::atomic<uint32_t> host_present_max_gap_us{0};
inline std::atomic<uint32_t> host_present_slow{0};
// Milisegundos que el último VdSwap esperó a que la GPU emulada entregara el anterior.
inline std::atomic<double> last_present_wait_ms{0.0};

}  // namespace rex::graphics::stall_stats
