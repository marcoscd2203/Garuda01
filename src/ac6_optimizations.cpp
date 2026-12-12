// AC6Recomp - optimizaciones del motor (propias).
//
// ac6_gpu_wait_yield: el driver D3D del juego espera a la GPU con una espera
// activa: rex_sub_821E6AC8 hace un bucle de retardo (db16cyc), lee el puntero
// de lectura del anillo de comandos (device+10896) y el reloj del kernel, y
// devuelve 1 mientras haya que seguir esperando (0 = listo o cuelgue de 5 s).
// Sus seis llamadores repiten en bucle mientras devuelva 1. En PC eso deja el
// hilo principal del juego girando a un núcleo entero mientras el hilo "GPU
// Commands" trabaja. Con el cvar activo, cada vuelta que deba seguir esperando
// cede el núcleo al resto de hilos (SwitchToThread), o duerme un instante si
// la espera se alarga. La lógica del juego no cambia: solo cuándo vuelve a mirar.
//   0 = como en la consola (espera activa)
//   1 = cede el núcleo (SwitchToThread) y, tras 200 vueltas seguidas, Sleep(0)
//   2 = como 1, pero tras 200 vueltas duerme 0,5 ms (menos CPU, algo más de latencia)
//   3 = como 1 fuera del vuelo, espera activa en vuelo
//
// ac6_gpu_wait_event (activado por defecto, se aplica donde el modo anterior gira): en lugar
// de girar, el hilo duerme hasta que el procesador de comandos escriba algo que el juego
// pueda estar esperando (puntero de lectura del anillo, vallas, scratch, interrupciones;
// rex/graphics/gpu_progress.h). Despierta en cuanto hay progreso, así que no añade la
// latencia de ceder a ciegas, y libera el núcleo del hilo principal mientras la GPU emulada
// trabaja. Si nada cambia en 2 ms vuelve igualmente y el juego comprueba como siempre.

#include "ac6_autotest.h"

#include <rex/cvar.h>
#include <rex/graphics/gpu_progress.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#include <atomic>
#include <chrono>
#include <thread>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

REXCVAR_DEFINE_INT32(ac6_gpu_wait_yield, 0, "AC6/Performance",
                     "GPU busy-wait in the game's D3D driver: 0 = spin (console), "
                     "1 = yield the core, 2 = yield then short sleeps, "
                     "3 = yield outside flight");

REXCVAR_DEFINE_BOOL(ac6_gpu_wait_event, true, "AC6/Performance",
                    "Sleep until the emulated GPU makes progress instead of spinning while the "
                    "game's D3D driver waits for it (frees a CPU core, no added latency)");
REXCVAR_DEFINE_BOOL(ac6_gpu_wait_stats, false, "AC6/Performance",
                    "Log statistics of the GPU wait every 10 s (testing)");

PPC_EXTERN_FUNC(__imp__rex_sub_821E6AC8);  // (declaración)

// Tiempo que el hilo actual pasó dormido esperando a la GPU emulada (informe de cuadros lentos).
thread_local uint64_t t_gpu_wait_us = 0;
thread_local uint32_t t_gpu_wait_n = 0;
void Ac6TakeGpuWait(uint64_t& us, uint32_t& n) {
  us = t_gpu_wait_us, n = t_gpu_wait_n;
  t_gpu_wait_us = 0, t_gpu_wait_n = 0;
}  // espera activa del driver D3D (ver arriba)

PPC_FUNC_IMPL(rex_sub_821E6AC8) {
  PPC_FUNC_PROLOGUE();
  __imp__rex_sub_821E6AC8(ctx, base);

  int32_t mode = REXCVAR_GET(ac6_gpu_wait_yield);
  if (ctx.r3.u32 == 0) return;  // listo / cuelgue: el juego sigue igual
  if (mode == 3) mode = ac6::autotest::IsInFlight() ? 0 : 1;
  if (mode <= 0) {
    if (!REXCVAR_GET(ac6_gpu_wait_event)) return;  // espera activa, como en la consola
    namespace gp = rex::graphics::gpu_progress;
    // `s_seen` es el valor del contador la última vez que este hilo volvió al juego. Si ha
    // cambiado, la GPU escribió algo desde entonces y el juego debe volver a mirar. Si no,
    // su comprobación ya vio el estado actual: se duerme hasta el próximo aviso.
    thread_local uint32_t s_seen = 0;
    thread_local bool s_valid = false;
    const uint32_t now_seq = gp::sequence.load(std::memory_order_seq_cst);
    if (s_valid && now_seq == s_seen) {
      const auto w0 = std::chrono::steady_clock::now();
      gp::WaitForChange(s_seen, 2);
      t_gpu_wait_us += uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                    std::chrono::steady_clock::now() - w0).count());
      ++t_gpu_wait_n;
      s_seen = gp::sequence.load(std::memory_order_seq_cst);
    } else {
      s_seen = now_seq;
      s_valid = true;
    }
    if (REXCVAR_GET(ac6_gpu_wait_stats)) {
      static std::atomic<int64_t> s_next_log{0};
      const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now().time_since_epoch())
                                 .count();
      int64_t next = s_next_log.load(std::memory_order_relaxed);
      if (now_ms >= next && s_next_log.compare_exchange_strong(next, now_ms + 10000)) {
        const uint64_t waits = gp::waits.exchange(0);
        const uint64_t timeouts = gp::timeouts.exchange(0);
        const uint64_t waited = gp::waited_us.exchange(0);
        REXLOG_ERROR("AC6 gpu wait: {} esperas, {} sin aviso, {:.1f} ms dormido en 10 s",
                     waits, timeouts, waited / 1000.0);
      }
    }
    return;
  }

  // Vueltas seguidas en este hilo: cuentan como seguidas si la anterior fue
  // hace menos de 2 ms (una espera nueva empieza de cero).
  thread_local uint32_t s_streak = 0;
  thread_local std::chrono::steady_clock::time_point s_last{};
  const auto now = std::chrono::steady_clock::now();
  s_streak = (now - s_last < std::chrono::milliseconds(2)) ? s_streak + 1 : 0;
  s_last = now;

#if defined(_WIN32)
  if (s_streak < 200) {
    SwitchToThread();
  } else if (mode == 1) {
    Sleep(0);
  } else {
    std::this_thread::sleep_for(std::chrono::microseconds(500));
  }
#else
  if (s_streak < 200 || mode == 1) {
    std::this_thread::yield();
  } else {
    std::this_thread::sleep_for(std::chrono::microseconds(500));
  }
#endif
}

// ---------------------------------------------------------------------------------------------
// Resolución del temporizador. Las esperas del juego (KeDelayExecutionThread y las esperas con
// límite de tiempo) llegan a Sleep/WaitFor* en milisegundos. Sin pedir 1 ms, Windows las redondea
// a 15,6 ms, y desde Windows 11 también ignora la petición si la ventana está oculta o minimizada.
// Un hilo del juego que espera en bucle pasos de 1 ms tarda así 15 veces más (tirones con el
// proceso casi parado: «cuadro lento» con poca CPU y sin esperar a la grabación ni a la GPU).
REXCVAR_DEFINE_BOOL(ac6_timer_1ms, true, "AC6/Performance",
                    "Request 1 ms timer resolution (also with the window hidden or minimized)");

#if defined(_WIN32)
#include <timeapi.h>
#pragma comment(lib, "winmm.lib")
#endif

void Ac6RaiseTimerResolution() {
#if defined(_WIN32)
  if (!REXCVAR_GET(ac6_timer_1ms)) return;
  // PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION en el control y no en el estado: Windows
  // respeta la resolución pedida aunque la ventana no se vea.
  PROCESS_POWER_THROTTLING_STATE state{};
  state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
  state.ControlMask = PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
  state.StateMask = 0;
  const bool keep = SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state,
                                          sizeof(state)) != FALSE;
  const bool ok = timeBeginPeriod(1) == TIMERR_NOERROR;
  REXLOG_ERROR("AC6 temporizador: 1 ms {} (también con la ventana oculta: {})", ok ? "activo" : "rechazado",
               keep ? "sí" : "no");
#endif
}
