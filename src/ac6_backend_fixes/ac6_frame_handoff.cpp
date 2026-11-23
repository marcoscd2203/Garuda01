// Orden del relevo de cuadro (trabajo propio; los hechos, del análisis de GracemeriaRecomp).
//
// Al final de cada cuadro del bucle principal, el fin de cuadro (0x82331E78, llamado desde el
// bucle en 0x821D7EB4) espera al hilo de render, le pasa las listas del cuadro, espera el vblank,
// presenta y despierta al hilo de render con 0x8233A610 (r3 = gestor de peticiones). Unas
// instrucciones después el bucle avanza la ranura de cuadro [0x826E4DD0] (índice de los anillos
// de tres cuadros). Las capas 2D del hilo de render leen esa ranura dando por hecho que ya ha
// avanzado (usan el búfer de vértices de ranura − 1). En la consola el hilo principal siempre
// gana esas instrucciones; en PC, a muchos FPS, el hilo de render a veces corre antes y dibuja
// con los vértices del cuadro anterior (cuadros 2D con texturas cambiadas).
//
// Aquí, cuando el fin de cuadro viene del bucle principal, el despertar se aplaza hasta la
// siguiente llamada del bucle tras el avance (0x82331DE8), que lo hace antes de seguir.

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#include <atomic>

REXCVAR_DEFINE_BOOL(ac6_frame_handoff_order, true, "AC6",
                    "Despierta al hilo de render después de que el bucle principal avance la "
                    "ranura de cuadro (evita capas 2D con vértices de otro cuadro a muchos FPS)");

PPC_EXTERN_FUNC(__imp__rex_sub_82331E78);
PPC_EXTERN_FUNC(__imp__rex_sub_8233A610);
PPC_EXTERN_FUNC(__imp__rex_sub_82331DE8);

namespace {

constexpr uint32_t kMainLoopFrameEndReturn = 0x821D7EB8;  // bl 0x82331E78 en 0x821D7EB4

thread_local bool t_in_main_frame_end = false;
thread_local uint32_t t_pending_wake = 0;  // gestor cuyo despertar está aplazado

void WakeNow(PPCContext& ctx, uint8_t* base, uint32_t manager) {
  PPCContext call = ctx;
  call.r3.u64 = manager;
  __imp__rex_sub_8233A610(call, base);
}

}  // namespace

PPC_FUNC_IMPL(rex_sub_82331E78) {
  PPC_FUNC_PROLOGUE();
  const bool main_loop = ctx.lr == kMainLoopFrameEndReturn && REXCVAR_GET(ac6_frame_handoff_order);
  t_in_main_frame_end = main_loop;
  __imp__rex_sub_82331E78(ctx, base);
  t_in_main_frame_end = false;
}

PPC_FUNC_IMPL(rex_sub_8233A610) {
  PPC_FUNC_PROLOGUE();
  if (t_in_main_frame_end && !t_pending_wake && ctx.r3.u32) {
    static std::atomic<bool> logged{false};
    if (!logged.exchange(true))
      REXLOG_WARN("AC6 relevo de cuadro: despertar del hilo de render tras el avance de ranura");
    t_pending_wake = ctx.r3.u32;
    return;
  }
  __imp__rex_sub_8233A610(ctx, base);
}

PPC_FUNC_IMPL(rex_sub_82331DE8) {
  PPC_FUNC_PROLOGUE();
  if (const uint32_t manager = t_pending_wake) {
    t_pending_wake = 0;
    WakeNow(ctx, base, manager);
  }
  __imp__rex_sub_82331DE8(ctx, base);
}
