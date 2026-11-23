// AC6Recomp: aviso de progreso de la GPU emulada (ver gpu_progress.h).

#include <rex/graphics/gpu_progress.h>

#include <algorithm>
#include <chrono>
#include <thread>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace rex::graphics::gpu_progress {

void Notify() {
  // seq_cst en ambos lados: el incremento debe verse antes de leer `waiters`, y quien espera
  // se registra antes de comparar el valor (si no, se podría perder un aviso).
  sequence.fetch_add(1, std::memory_order_seq_cst);
#if defined(_WIN32)
  if (!stopping.load(std::memory_order_acquire) && waiters.load(std::memory_order_seq_cst)) {
    WakeByAddressAll(&sequence);
  }
#endif
}

bool WaitForChange(uint32_t seen, uint32_t timeout_ms) {
  const auto start = std::chrono::steady_clock::now();
  waits.fetch_add(1, std::memory_order_relaxed);
  bool changed = sequence.load(std::memory_order_seq_cst) != seen;
  if (!changed && stopping.load(std::memory_order_acquire)) {
    std::this_thread::yield();
    return false;
  }
  if (!changed) {
#if defined(_WIN32)
    waiters.fetch_add(1, std::memory_order_seq_cst);
    // WaitOnAddress compara el valor después de registrarse: si Notify ya incrementó,
    // vuelve en el acto. Puede despertar sin cambio: se reintenta hasta el tope.
    const auto deadline = start + std::chrono::milliseconds(timeout_ms);
    while (sequence.load(std::memory_order_seq_cst) == seen &&
           !stopping.load(std::memory_order_acquire)) {
      const auto now = std::chrono::steady_clock::now();
      if (now >= deadline) break;
      const DWORD ms = DWORD(std::max<int64_t>(
          1, std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count()));
      WaitOnAddress(&sequence, &seen, sizeof(seen), ms);
    }
    waiters.fetch_sub(1, std::memory_order_seq_cst);
#else
    std::this_thread::yield();
#endif
    changed = sequence.load(std::memory_order_seq_cst) != seen;
  }
  if (!changed) timeouts.fetch_add(1, std::memory_order_relaxed);
  waited_us.fetch_add(uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                   std::chrono::steady_clock::now() - start)
                                   .count()),
                      std::memory_order_relaxed);
  return changed;
}

}  // namespace rex::graphics::gpu_progress
