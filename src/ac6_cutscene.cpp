// Cinemáticas con el motor del juego a la cadencia del desbloqueo (ac6_cutscene_60).
//
// El gestor de cinemáticas (DD 0x82184460, EM 0x821856F8) avanza su línea de tiempo un cuadro de 30 FPS
// por llamada y muestrea cámara, actores y efectos en cuadros enteros. Aquí cada llamada avanza
// S = dt*30 (como mucho 1: un paso mayor se saltaría registros) y, durante la evaluación, se suma la
// fracción a los tiempos de muestreo enteros. Si un cuadro tarda más de 1/30 s, el atraso se recupera con
// llamadas extra de un cuadro entero, para no perder la sincronía con la música.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>

#include <rex/ppc.h>
#include "render_hooks.h"

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory.h>

#include "ac6_native_graphics.h"

REXCVAR_DEFINE_BOOL(ac6_cutscene_60, true, "AC6",
                    "Cinemáticas del motor a la cadencia desbloqueada, con movimiento interpolado");
REXCVAR_DEFINE_BOOL(ac6_cutscene_log, false, "AC6/Testing", "Registra el avance de las cinemáticas");

namespace {

uint8_t* GuestBase() {
  auto* m = ac6::graphics::GetCapturedMemory();
  return m ? m->virtual_membase() : nullptr;
}

using Clock = std::chrono::steady_clock;

double g_step = 1.0;      // avance de la línea de tiempo en esta llamada
double g_ratio = 1.0;     // dt*30 del cuadro presentado
double g_fraction = 0.0;  // parte fraccionaria del tiempo que se evalúa
bool g_eval = false;
double g_debt = 0.0;      // cuadros de 30 FPS que el tiempo real le saca a la línea de tiempo
double g_advanced = 0.0;
Clock::time_point g_last{};
uint32_t g_manager = 0;

bool Active() { return REXCVAR_GET(ac6_cutscene_60) && ac6::TimingHooksActive(); }

uint32_t Load32(uint8_t* base, uint32_t address) {
  return rex::memory::load_and_swap<uint32_t>(base + address);
}

// Registro (ac6_cutscene_log): muestreos con la fracción añadida y los que no la llevan (tiempo no entero).
uint64_t g_applied = 0, g_skipped = 0;
double g_skipped_last[4] = {};
uint32_t g_skipped_site[4] = {};

void Sample(PPCRegister& time, uint32_t anim, uint8_t* base, uint32_t site) {
  if (!g_eval || g_fraction == 0.0) return;
  if (time.f64 != std::floor(time.f64)) {
    g_skipped_last[g_skipped & 3] = time.f64;
    g_skipped_site[g_skipped & 3] = site;
    ++g_skipped;
    return;
  }
  ++g_applied;
  double t = time.f64 + g_fraction;
  if (anim && base) {
    const double length = Load32(base, anim + 40);
    if (length <= 1.0) return;
    t = std::min(t, length - 1.0);
  }
  time.f64 = float(t);
}

// Devuelve false si la cinemática debe ir como en la consola.
bool Exec(PPCContext& ctx, uint8_t* base, void (*original)(PPCContext&, uint8_t*), uint32_t id, uint32_t state_offset) {
  const auto now = Clock::now();
  double dt = std::chrono::duration<double>(now - g_last).count();
  const bool fresh = g_manager != id || dt > 0.5;
  g_manager = id;
  g_last = now;
  if (fresh && REXCVAR_GET(ac6_cutscene_log)) REXLOG_WARN("Cinemática {:08X}: inicio", id);
  if (fresh || !Active()) {
    g_debt = 0.0;
    g_ratio = g_step = 1.0;
    return false;
  }
  const uint32_t manager = ctx.r3.u32;
  const auto playing = [&] { return Load32(base, manager + state_offset) == 1; };
  // A cadencia estable el paso es constante; el resto (y los tirones) va al atraso acumulado.
  const double target = 1.0 / ac6::ResolvePacingTargetFps();
  const double steady = std::abs(dt - target) < 0.0015 ? target : dt;
  g_ratio = std::min(1.0, steady * 30.0);
  if (!playing()) {
    g_debt = 0.0;
    g_step = g_ratio;
    original(ctx, base);
    g_step = 1.0;
    return true;
  }
  g_debt = std::clamp(g_debt + dt * 30.0, -4.0, 45.0);
  // Corrección suave de la deriva del paso fijo.
  g_step = std::clamp(g_ratio * (1.0 + std::clamp((g_debt - g_ratio) * 0.02, -0.02, 0.02)), 0.0, 1.0);
  const PPCContext entry = ctx;
  g_advanced = 0.0;
  original(ctx, base);
  g_debt -= g_step;
  int extra = 0;
  if (g_debt >= 2.0) {
    while (extra < 3 && g_debt >= 1.0 && playing()) {
      ctx = entry;
      g_step = 1.0;
      original(ctx, base);
      g_debt -= 1.0;
      ++extra;
    }
  }
  g_step = 1.0;
  if (REXCVAR_GET(ac6_cutscene_log)) {
    static double total_dt = 0, total_adv = 0;
    static uint32_t calls = 0, extras = 0;
    total_dt += dt;
    total_adv += g_advanced;
    extras += extra;
    if (++calls >= 120) {
      REXLOG_WARN("Cinemática {:08X}: {:.1f} llamadas/s, {:.2f} cuadros/s de línea de tiempo, atraso {:.2f}, extra {}; "
                  "muestreos con fracción {}, sin ella {} (últimos {:.3f}@{} {:.3f}@{} {:.3f}@{} {:.3f}@{})", id,
                  calls / total_dt, total_adv / total_dt, g_debt, extras, g_applied, g_skipped, g_skipped_last[0],
                  g_skipped_site[0], g_skipped_last[1], g_skipped_site[1], g_skipped_last[2], g_skipped_site[2],
                  g_skipped_last[3], g_skipped_site[3]);
      g_applied = g_skipped = 0;
      total_dt = total_adv = 0;
      calls = extras = 0;
    }
  }
  return true;
}

}  // namespace

namespace ac6 {
bool CutsceneExec(PPCContext& ctx, uint8_t* base, void (*original)(PPCContext&, uint8_t*), bool em) {
  return em ? Exec(ctx, base, original, 0x821856F8, 0x10000 + 14084)
            : Exec(ctx, base, original, 0x82184460, 0x10000 + 6900);
}
}  // namespace ac6

void ac6CutsceneStepHook(PPCRegister& f13) {
  if (g_step != 1.0) f13.f64 = float(f13.f64 * g_step);
  g_advanced += f13.f64;
}
void ac6CutsceneEvalBeginHook(PPCRegister& f1) {
  g_eval = true;
  g_fraction = Active() ? f1.f64 - std::floor(f1.f64) : 0.0;
}
void ac6CutsceneEvalEndHook() { g_eval = false; }
void ac6CutsceneSampleHook(PPCRegister& f1, PPCRegister& r4) {
  Sample(f1, r4.u32, GuestBase(), 1);
}
void ac6CutsceneSampleCallHook(PPCRegister& f1, PPCRegister& r3) {
  Sample(f1, r3.u32, GuestBase(), 2);
}
void ac6CutscenePoseHook(PPCRegister& f1) { Sample(f1, 0, nullptr, 3); }
void ac6CutsceneClockHook(PPCRegister& f) {
  if (g_step != 1.0) f.f64 = float(f.f64 * g_step);
}
void ac6CutsceneFrameHook(PPCRegister& f) {
  if (g_ratio != 1.0 && Active()) f.f64 = float(f.f64 * g_ratio);
}
