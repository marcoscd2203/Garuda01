#pragma once
// AC6Recomp: aviso de progreso de la GPU emulada.
//
// El driver D3D del juego espera a la GPU girando sobre valores de memoria que escribe el
// procesador de comandos (puntero de lectura del anillo, vallas de EVENT_WRITE_SHD y
// MEM_WRITE, escrituras de registros scratch, efectos de las interrupciones). Cada vez que el
// procesador escribe uno de esos valores incrementa `sequence`; quien espera duerme hasta que
// cambie (WaitOnAddress en Windows) en lugar de ocupar un núcleo entero.

#include <atomic>
#include <cstdint>

namespace rex::graphics::gpu_progress {

inline std::atomic<uint32_t> sequence{0};
inline std::atomic<uint32_t> waiters{0};
// Desde TerminateTitle: nadie se registra para esperar ni se despierta a nadie. Hace falta porque
// TerminateThread sobre un hilo dormido en WaitOnAddress deja su nodo (en su pila, ya liberada) en
// la lista de espera de Windows, y el siguiente WakeByAddressAll fallaba en ntdll al cerrar.
inline std::atomic<bool> stopping{false};

// Estadísticas de la espera (las lee y pone a cero el registro del juego).
inline std::atomic<uint64_t> waits{0};
inline std::atomic<uint64_t> timeouts{0};
inline std::atomic<uint64_t> waited_us{0};

// Lo llama el procesador de comandos tras escribir memoria que el juego puede estar vigilando.
void Notify();

// Duerme hasta que `sequence` deje de valer `seen` o pase `timeout_ms`.
// Devuelve false si se agotó el tiempo sin cambios.
bool WaitForChange(uint32_t seen, uint32_t timeout_ms);

}  // namespace rex::graphics::gpu_progress
