// Framerate-independent flight dynamics for the FPS unlock.
//
// The game's flight model mixes two timing styles:
//   - Kinematics are delta-scaled and framerate-correct: position integration,
//     the persistent-velocity wind relaxation, and the control-surface ramps
//     all multiply by the adaptive frame delta (see ac6DeltaDivisorHook).
//   - The longitudinal force/speed-command dynamics accumulate FIXED PER-FRAME
//     steps sized for the native 30fps cadence (constants assume a 33.3ms
//     frame, no delta anywhere in the chain).
//
// With ac6_unlock_fps the dynamics tick 2x+ as often, so throttle accel/decel,
// gravity response, and high-G speed bleed all scale with framerate. Cruise
// speed stays correct at any rate because it is the accumulator's equilibrium
// (per-step gain and decay cancel), which is call-rate independent.
//
// The two per-frame-stepped accumulators, located by static analysis of the
// flight-model class (ctor rex_sub_82328F48/82329160, embedded in the aircraft
// at this+10672, base class 0x82303xxx):
//
//   - rex_sub_823046A0 (core force step, generated recomp.22): [this+1320] is
//     the persistent longitudinal force/speed command. Thrust ([this+972] and
//     the rex_sub_82282BC8 term), overspeed drag (fractions of the reference
//     speeds [this+1264]/[this+1268]), min-speed correction ([this+1280]) and
//     the high-G/AoA bleed all add constant-sized steps to it each call.
//     Everything downstream (velocity blend, position += velocity * dt) is
//     delta-scaled.
//   - rex_sub_82329B40 (input shaping, generated recomp.23): [this+1456] is
//     the accel/brake trigger command in [-1, 1], ramped toward +/-1 and
//     decayed toward 0 by per-frame constants. (The stick lags at +360/+364,
//     hold timers +368/+372 and the +304/+312/+1364 terms in the same class
//     are already delta-scaled and are left untouched.)
//
// Fix: wrap both guest functions and rescale each accumulator's NET per-call
// change by frame_ms / 33.333 (clamped to <= 1):
//
//     x_new = x_pre + (x_post - x_pre) * ratio
//
// Scaling the per-step delta of a feedback accumulator by the step-frequency
// ratio reproduces the same continuous-time dynamics the game has at 30fps,
// without touching the delta-scaled math inside. At native cadence the ratio
// is 1 and the wrapper is a bit-exact pass-through. The wrapper applies to
// every aircraft that runs this flight model (player and AI), keeping the
// whole sim consistent.
//
// Both symbols are weak in the generated code and registered by address in
// ac6recomp_init, so these strong overrides capture direct calls and vtable
// dispatch alike.
//
// One term needs a different treatment: the sink-rate / angle-of-attack
// equilibrium (the ac6PathDropHook mid-asm hook at the bottom of this file,
// registered in ac6recomp_config.toml at 0x82304F40). Inside the core force
// step, the stored flight-path direction [this+128..136] - the direction the
// aircraft actually travels, distinct from where the nose points - is rebuilt
// each call as
//
//     vel      = |V| * normalize(unit(V) + w * path_old) - drop * up
//     path_new = normalize(vel)
//
// where w = [this+324]*const/dt is the old-path retention (1/dt-weighted, so
// the smoothing itself is framerate-correct) and drop = |lift-deficit| is
// subtracted from the vertical once per CALL. Because the drop lands inside
// that feedback loop, its steady-state contribution is amplified by (1 + w):
// the equilibrium angle of attack is (drop/|V|) * (1 + w), and w doubles at
// 60fps. Measured on a hands-off glide: every INPUT to the step (force
// vector [this+1328..1340], speed, deficit fields) is identical between
// framerates, yet the path settles ~2 degrees steeper at 60fps - same speed
// down a steeper line means a faster sink and an earlier ground impact
// (reported as gravity pulling harder at high fps, worse inverted since the
// deficit is larger).
//
// The pre/post blend above cannot fix that: blending rescales an update's
// RATE but shares its fixed points, so it can never move a framerate-
// dependent equilibrium (confirmed experimentally - the settle slowed, the
// floor did not move). Instead the hook scales the drop itself by the same
// frame-time ratio at the exact instruction that applies it, which cancels
// the 1/dt amplification: the equilibrium becomes drop*C/33.3ms/|V| at any
// framerate. The drop's direct (unamplified) share of the sink velocity is
// only ~1/w (~3%) of the effect, so scaling it perturbs the true sink rate
// by well under 2%; at the native cadence the multiply is a bit-exact no-op.
// The alternate-mode step applies no such in-loop drop and needs no hook.

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <cmath>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc.h>

#include "../render_hooks.h"
#include "../ac6_ammo.h"
#include "../ac6_vtol.h"

REXCVAR_DECLARE(bool, ac6_speed_bar);
REXCVAR_DEFINE_BOOL(ac6_flight_stability, false, "AC6/Mods",
                    "Más estabilidad para el F-2A y el CFA-44: menos pérdida de velocidad en giros de alta G "
                    "(solo el avión del jugador; el resto de aviones no cambia)");
REXCVAR_DEFINE_DOUBLE(ac6_flight_stability_k, -1.0, "AC6/Testing",
                      "Pruebas: fracción de la pérdida de velocidad que conserva el mod de estabilidad (-1 = la de cada avión)");
REXCVAR_DEFINE_BOOL(ac6_flight_probe, false, "AC6/Testing",
                    "Registra los parámetros del modelo de vuelo del jugador ([AC6-FLY])");
REXCVAR_DEFINE_BOOL(ac6_flight_dump, false, "AC6/Testing",
                    "Pruebas: con ac6_flight_probe, vuelca el modelo de vuelo y el actor del jugador ([AC6-DUMP])");

namespace {

// Longitudinal force/speed-command accumulator in the flight-model object
// (stepped per frame by rex_sub_823046A0 without delta scaling).
constexpr uint32_t kForceCommandOffset = 1320;
// Accel/brake trigger command in [-1, 1] (ramped/decayed per frame by
// rex_sub_82329B40 without delta scaling).
constexpr uint32_t kTriggerCommandOffset = 1456;

// The game's native simulation cadence the per-frame constants were tuned for.
constexpr double kNativeFrameMs = 1000.0 / 30.0;

// Everything below runs only on the guest sim thread (the flight-model
// wrappers are the sole callers), so plain statics are safe throughout.

// Per-frame-step scale for this frame: 1.0 at the native 30fps cadence,
// shrinking as the frame rate rises. Below 30fps it keeps growing (up to the
// ac6_min_sim_fps floor via ac6::ClampedMinSimFps) so the per-frame dynamics
// track the raised delta clamp instead of freezing at the 30fps step. Gated on
// the SAME signal as the frame-delta hooks (ac6::TimingHooksActive) so the
// dynamics and the kinematics delta always revert to vanilla together
// (cutscene clamp, menus, unlock off). Returns exactly 1.0 for a pass-through.
// Inputs change at most once per guest frame, so the result is cached.
double StepRatio() {
  static uint64_t s_cached_frame = ~uint64_t(0);
  static double s_cached_ratio = 1.0;
  const ac6::FrameStats stats = ac6::GetFrameStats();
  if (stats.frame_count == s_cached_frame) {
    return s_cached_ratio;
  }
  s_cached_frame = stats.frame_count;
  s_cached_ratio = 1.0;
  // Framerate-independence is part of the unlock; gate on the unlock alone
  // (was the separate ac6_fps_physics_fix cvar, now folded in).
  if (!ac6::TimingHooksActive()) {
    return s_cached_ratio;
  }
  if (stats.frame_time_ms <= 0.0) {
    return s_cached_ratio;  // no frame measured yet
  }
  const double ratio_cap = 30.0 / ac6::ClampedMinSimFps();
  double ratio = stats.frame_time_ms / kNativeFrameMs;
  if (ratio > ratio_cap) {
    ratio = ratio_cap;
  } else if (ratio < 0.02) {
    ratio = 0.02;  // sanity floor against a bogus frame-time sample
  }
  s_cached_ratio = ratio;
  return s_cached_ratio;
}

// Rescales the net change the wrapped call made to one guest float:
// field = pre + (post - pre) * ratio. Logs the first activation per field so
// each wrapper gets its own confirmation line in the log.
void BlendFieldDelta(uint8_t* base, uint32_t ea, float pre, double ratio, const char* what,
                     bool& logged) {
  const float post = rex::memory::load_and_swap<float>(base + ea);
  if (post == pre) {
    return;
  }
  rex::memory::store_and_swap<float>(base + ea, static_cast<float>(pre + (post - pre) * ratio));
  if (!logged) {
    logged = true;
    REXLOG_INFO("[AC6-PHYS-FIX] active: {} delta {:+.5f} scaled by {:.3f}", what, post - pre,
                ratio);
  }
}

// Player aircraft chain (static RE): [[[0x826E4E54]+0x29FC4]+0x1008] = player
// actor (null until spawned); the flight model is the POINTER at actor+4912 -
// the slot every ground-state writer and the actor's own vtable dispatch
// load. Used to scope the master-update heartbeat below to the player.
uint32_t PlayerFlightModel(uint8_t* base) {
  const uint32_t sys = rex::memory::load_and_swap<uint32_t>(base + 0x826E4E54);
  if (sys == 0) return 0;
  const uint32_t mgr = rex::memory::load_and_swap<uint32_t>(base + sys + 0x29FC4);
  if (mgr == 0) return 0;
  const uint32_t actor = rex::memory::load_and_swap<uint32_t>(base + mgr + 0x1008);
  if (actor == 0) return 0;
  return rex::memory::load_and_swap<uint32_t>(base + actor + 4912);
}

}  // namespace

// Testing probe (ac6_flight_probe): logs the player's flight-model parameter
// block once per aircraft and a compact state line every ~0.2 s, to study the
// stall behaviour per aircraft.
static void FlightProbe(uint8_t* base, uint32_t self, float pre1320) {
  if (!REXCVAR_GET(ac6_flight_probe) || self == 0 || self != PlayerFlightModel(base)) return;
  auto F = [&](uint32_t o) { return rex::memory::load_and_swap<float>(base + self + o); };
  static uint32_t s_self = 0;
  static uint64_t s_frame = 0;
  const uint64_t frame = ac6::GetFrameStats().frame_count;
  if (self != s_self) {
    s_self = self;
    std::string line;
    for (uint32_t o = 900; o < 1300; o += 4) line += fmt::format(" {}={:g}", o, F(o));
    REXLOG_WARN("[AC6-FLY] params fm={:08X}{}", self, line);
  }
  if (frame - s_frame < 12) return;
  s_frame = frame;
  if (REXCVAR_GET(ac6_flight_dump)) {
    // Volcado completo (temporal, para localizar orientación y posición): modelo de vuelo y actor.
    std::string fm, ac;
    for (uint32_t o = 0; o < 1520; o += 4) fm += fmt::format(" {:g}", F(o));
    const uint32_t sys = rex::memory::load_and_swap<uint32_t>(base + 0x826E4E54);
    const uint32_t mgr = sys ? rex::memory::load_and_swap<uint32_t>(base + sys + 0x29FC4) : 0;
    const uint32_t actor = mgr ? rex::memory::load_and_swap<uint32_t>(base + mgr + 0x1008) : 0;
    if (actor)
      for (uint32_t o = 0; o < 4912; o += 4) ac += fmt::format(" {:g}", rex::memory::load_and_swap<float>(base + actor + o));
    REXLOG_WARN("[AC6-DUMP] f={} fm{}", frame, fm);
    REXLOG_WARN("[AC6-DUMP] f={} ac{}", frame, ac);
  }
  REXLOG_WARN("[AC6-FLY] v={:.1f} m24={:.1f} g348={:.3f} f1320={:.2f} d1320={:+.3f} min1280={:.1f} r1264={:.1f} "
              "r1268={:.1f} m332={:08X} a340={:.3f} a344={:.3f} a356={:.3f} p128={:.3f},{:.3f},{:.3f} "
              "acel={:.2f}/{:.2f} freno={:.2f}/{:.2f} t368={:.2f}",
              F(32), std::sqrt(F(24) * F(24) + F(28) * F(28) + F(32) * F(32)), F(348), F(1320), F(1320) - pre1320, F(1280), F(1264), F(1268),
              rex::memory::load_and_swap<uint32_t>(base + self + 332), F(340), F(344), F(356),
              F(128), F(132), F(136), F(48), F(360), F(52), F(364), F(368));
}

// Mod de estabilidad (ac6_flight_stability). Los parámetros de cada avión vienen de DATA00.PAC (entradas
// 347-405, 4 por avión en el orden del hangar) y se copian al modelo de vuelo desde el campo 900. Frente a los
// otros 13 aviones, dos tienen poca estabilidad de base:
//   - F-2A: [980] (speedRollDownerR, velocidad que se pierde al alabear) = 12, la más baja de todos (resto 14-25; sus pares ligeros F-16C 14, M2000 15).
//   - CFA-44: la tabla de giro más alta ([1036..1072] = 14-17) y la mayor frenada [976] = -1.
// En un giro LB+RB a fondo de 5 s ambos pierden ~70 % de velocidad y quedan ~6 s en el límite de ángulo de
// ataque. El mod, solo para el modelo de vuelo del jugador y reconocido por su huella de parámetros:
//   - reduce la velocidad que el paso de fuerzas pierde mientras hay carga de G. El estado de velocidad es el
//     vector [1312..1320] en ejes del avión ([1320] = −adelante); el paso lo gira con la orientación y escribe
//     [24..32], así que tocar [24..32] no sirve. Se conserva solo la fracción k de la pérdida de cada paso: la
//     respuesta no es lineal (a menos velocidad el avión pierde más), así que k se ajustó volando. Primera versión:
//     F-2A 0,20 y CFA-44 0,10 → −51 %, como el F-15E de serie. Versión reforzada (ciclo de vuelo-avion.ps1:
//     acelerar 8 s, giro de alta G 5 s y piloto automático): F-2A 0,10 → −34 % y CFA-44 0,04 → −33 %, sin entrar
//     en pérdida, y el piloto automático los deja nivelados. Acelerar, el freno en recto y el resto de aviones no
//     cambian. (Medido el 13/12/2026.)
namespace {
enum class StableKind { kNone, kF2A, kCFA44, kHarrier };
constexpr uint32_t kVelOff = 1312;
constexpr double kF2aBleedScale = 0.10;
constexpr double kCfa44BleedScale = 0.04;
// Harrier (avión 16 del mod «Aviones adicionales»): estabilidad propia; sus parámetros derivan del F-16C.
constexpr double kHarrierBleedScale = 0.10;

StableKind StabilityKind(uint8_t* base, uint32_t self) {
  auto F = [&](uint32_t o) { return rex::memory::load_and_swap<float>(base + self + o); };
  auto eq = [](float a, float b) { return std::fabs(a - b) < 1e-3f; };
  if (eq(F(968), 7.5f) && eq(F(972), 0.65f) && eq(F(976), -0.22f) && eq(F(980), 12.0f)) return StableKind::kF2A;
  if (eq(F(968), 15.0f) && eq(F(972), 0.6f) && eq(F(976), -1.0f) && eq(F(980), 25.0f)) return StableKind::kCFA44;
  if (eq(F(968), 8.75f) && eq(F(972), 0.65f) && eq(F(976), -0.3f) && eq(F(980), 14.0f)) return StableKind::kHarrier;
  return StableKind::kNone;
}

const char* KindName(StableKind k) {
  return k == StableKind::kF2A ? "F-2A" : k == StableKind::kCFA44 ? "CFA-44" : "Harrier";
}

uint32_t PlayerActor(uint8_t* base) {
  const uint32_t sys = rex::memory::load_and_swap<uint32_t>(base + 0x826E4E54);
  const uint32_t mgr = sys ? rex::memory::load_and_swap<uint32_t>(base + sys + 0x29FC4) : 0;
  return mgr ? rex::memory::load_and_swap<uint32_t>(base + mgr + 0x1008) : 0;
}

// Harrier a baja cota (pedido del usuario, 14/12). El AV-8B es un avión de ataque a baja altura y en combate cerrado
// orienta las toberas en vuelo (VIFF) para cerrar el giro sin perder tanta velocidad. Aquí, por debajo de kLowTop
// metros, la tabla de giro del modelo de vuelo ([1036..1072]) crece hasta kLowTurn y la pérdida de velocidad en los
// giros baja hasta kLowBleed; del todo por debajo de kLowFull. Arriba, como antes.
constexpr float kLowTop = 1500.0f, kLowFull = 500.0f, kLowTurn = 1.25f;
constexpr double kLowBleed = 0.05;
constexpr uint32_t kTurnTable = 1036, kTurnCount = 10;

float LowFactor(uint8_t* base, uint32_t actor) {
  if (actor == 0) return 0.0f;
  const float alt = rex::memory::load_and_swap<float>(base + actor + 84);
  return std::clamp((kLowTop - alt) / (kLowTop - kLowFull), 0.0f, 1.0f);
}

void HarrierLow(uint8_t* base, uint32_t self, float low) {
  static uint32_t s_fm = 0;
  static float s_orig[kTurnCount] = {}, s_last[kTurnCount] = {};
  float now[kTurnCount];
  bool fresh = self != s_fm;
  for (uint32_t i = 0; i < kTurnCount; ++i) {
    now[i] = rex::memory::load_and_swap<float>(base + self + kTurnTable + 4 * i);
    if (now[i] != s_last[i]) fresh = true;  // el juego volvió a cargar los parámetros
  }
  if (fresh) {
    s_fm = self;
    for (uint32_t i = 0; i < kTurnCount; ++i) s_orig[i] = now[i];
  }
  const float f = 1.0f + (kLowTurn - 1.0f) * low;
  for (uint32_t i = 0; i < kTurnCount; ++i) {
    s_last[i] = s_orig[i] * f;
    rex::memory::store_and_swap<float>(base + self + kTurnTable + 4 * i, s_last[i]);
  }
}
}  // namespace

PPC_EXTERN_FUNC(__imp__rex_sub_823046A0);  // flight-model force step
PPC_EXTERN_FUNC(__imp__rex_sub_82329B40);  // flight-model input shaping
PPC_EXTERN_FUNC(__imp__rex_sub_82305278);  // flight-model alternate (ground) force step
PPC_EXTERN_FUNC(__imp__rex_sub_82329488);  // derived flight-model master update (vt 0x8200FBC0+60)
PPC_EXTERN_FUNC(__imp__rex_sub_82306620);  // base flight-model master update (vt 0x8200F2A8+60)

// KB+M context switch (ac6_kbm_input.cpp): the force step is the reliable
// "flight sim is stepping" heartbeat (runs per frame for every aircraft,
// halts when paused / in menus).
void ac6KbmNotifyFlightStep();

// Flight-model core force step (0x823046A0): rescale the per-frame stepped
// longitudinal force/speed command at [this+1320].
PPC_FUNC_IMPL(rex_sub_823046A0) {
  PPC_FUNC_PROLOGUE();

  ac6KbmNotifyFlightStep();

  const uint32_t self = ctx.r3.u32;
  const double ratio = StepRatio();
  // 1.0 is the exact pass-through value (native cadence, or the fix disabled).
  const float pre =
      self ? rex::memory::load_and_swap<float>(base + self + kForceCommandOffset) : 0.0f;
  StableKind stable = StableKind::kNone;
  const bool player = self != 0 && self == PlayerFlightModel(base);
  // Modo VTOL (ac6_vtol.cpp): solo el Harrier del jugador.
  const bool harrier = player && StabilityKind(base, self) == StableKind::kHarrier;
  const float low = harrier ? LowFactor(base, PlayerActor(base)) : 0.0f;
  if (harrier) HarrierLow(base, self, low);
  if (player && REXCVAR_GET(ac6_flight_stability)) {
    stable = StabilityKind(base, self);
    static StableKind s_logged_kind = StableKind::kNone;
    if (stable != StableKind::kNone && stable != s_logged_kind) {
      s_logged_kind = stable;
      REXLOG_WARN("AC6 estabilidad: mod activo para el {}", KindName(stable));
    }
  }
  // Estado de velocidad del paso: [1312..1320] en ejes del avión ([1320] = −adelante). El paso lo gira con la
  // orientación y escribe el resultado en [24..32]: tocar [24..32] no sirve, se rehace en el paso siguiente.
  float vpre[3] = {};
  if (stable != StableKind::kNone)
    for (int i = 0; i < 3; ++i) vpre[i] = rex::memory::load_and_swap<float>(base + self + kVelOff + 4 * i);
  __imp__rex_sub_823046A0(ctx, base);
  if (ratio != 1.0 && self != 0) {
    static bool s_logged = false;
    BlendFieldDelta(base, self + kForceCommandOffset, pre, ratio, "force-command(+1320)", s_logged);
  }
  if (stable != StableKind::kNone) {
    float vpost[3];
    for (int i = 0; i < 3; ++i) vpost[i] = rex::memory::load_and_swap<float>(base + self + kVelOff + 4 * i);
    const float m0 = std::sqrt(vpre[0] * vpre[0] + vpre[1] * vpre[1] + vpre[2] * vpre[2]);
    const float m1 = std::sqrt(vpost[0] * vpost[0] + vpost[1] * vpost[1] + vpost[2] * vpost[2]);
    // Solo con carga de G ([348]: ~0 en vuelo recto, 0,15-0,7 en giros): el freno (LT) en recto, acelerar y la
    // resistencia normal no cambian.
    const float g = std::fabs(rex::memory::load_and_swap<float>(base + self + 348));
    if (g > 0.1f && m1 > 1.0f && m1 < m0) {
      const double k_test = REXCVAR_GET(ac6_flight_stability_k);
      const double k = k_test >= 0.0                   ? k_test
                       : stable == StableKind::kF2A    ? kF2aBleedScale
                       : stable == StableKind::kHarrier ? kHarrierBleedScale + (kLowBleed - kHarrierBleedScale) * low
                                                        : kCfa44BleedScale;
      const float s = static_cast<float>((m0 - (m0 - m1) * k) / m1);
      for (int i = 0; i < 3; ++i)
        rex::memory::store_and_swap<float>(base + self + kVelOff + 4 * i, vpost[i] * s);
    }
  }
  if (harrier) ac6::vtol::AfterStep(base, self, PlayerActor(base));
  FlightProbe(base, self, pre);
}

// Flight-model input shaping (0x82329B40): rescale the per-frame ramped
// accel/brake trigger command at [this+1456].
PPC_FUNC_IMPL(rex_sub_82329B40) {
  PPC_FUNC_PROLOGUE();

  const uint32_t self = ctx.r3.u32;
  const double ratio = StepRatio();
  if (ratio == 1.0 || self == 0) {
    __imp__rex_sub_82329B40(ctx, base);
    return;
  }

  const float pre = rex::memory::load_and_swap<float>(base + self + kTriggerCommandOffset);
  __imp__rex_sub_82329B40(ctx, base);
  static bool s_logged = false;
  BlendFieldDelta(base, self + kTriggerCommandOffset, pre, ratio, "trigger-command(+1456)",
                  s_logged);
}

// Flight-model alternate force step (0x82305278): the ground variant,
// dispatched via vtable+156 instead of the main step while the mode word
// [this+332] has bit 0x40 set - the player actor's ground-contact state
// (landed / taxiing). The KB+M flight heartbeat must fire from BOTH force
// steps: on the ground only this one runs, and without it the flight key set
// suspended while landed (WASD fell through to menu keys, throttle dead on
// the runway). Pause behavior is preserved: both steps dispatch from the
// same master update, which halts with the sim, so the pause menu still gets
// the menu key set exactly as before. A ground 30-vs-60 A/B showed no
// framerate-dependent taxi acceleration, so unlike the main step this one
// needs no accumulator blend - the wrapper is a pass-through.
PPC_FUNC_IMPL(rex_sub_82305278) {
  PPC_FUNC_PROLOGUE();

  ac6KbmNotifyFlightStep();
  const uint32_t self = ctx.r3.u32;
  __imp__rex_sub_82305278(ctx, base);
  // Harrier en modo VTOL: despegue vertical desde la pista.
  if (self != 0 && self == PlayerFlightModel(base)) {
    const uint32_t actor = PlayerActor(base);
    if (ac6::vtol::GroundStep(base, self, actor)) ac6::vtol::AfterStep(base, self, actor);
  }
}

// Cálculo de la pérdida (aviso «STALL», [340]/[344] y bits 0xC de [332]): en vuelo estacionario no hay pérdida.
PPC_EXTERN_FUNC(__imp__rex_sub_82281750);
PPC_FUNC_IMPL(rex_sub_82281750) {
  PPC_FUNC_PROLOGUE();
  const uint32_t self = ctx.r3.u32;
  __imp__rex_sub_82281750(ctx, base);
  ac6::vtol::AfterStall(base, self);
}

PPC_EXTERN_FUNC(__imp__rex_sub_82281F40);
PPC_FUNC_IMPL(rex_sub_82281F40) {
  PPC_FUNC_PROLOGUE();
  const uint32_t self = ctx.r3.u32;
  __imp__rex_sub_82281F40(ctx, base);
  ac6::vtol::AfterStall(base, self);
}

// Flight-model master updates: run once per frame per aircraft from the actor
// update (the player driver rex_sub_82233FB0 calls vtable+60 unconditionally)
// and dispatch the force steps off the mode word inside. There are TWO
// implementations behind vtable+60 - 0x82306620 in the base-class vtable
// (0x8200F2A8, force steps by ADDRESS in its slots) and 0x82329488 in the
// derived vtable (0x8200FBC0, force steps behind thunks); field logs showed
// the player's aircraft dispatching the BASE one, so both are wrapped
// identically for standstill KB+M coverage: a PARKED aircraft is deactivated
// (mode bit 0x80, cleared only once rolling) and steps neither force step, so
// the flight heartbeat must come from here. PLAYER-scoped: the chain is null
// outside a spawned player, so AI and front-end objects can never hold the
// flight context open. Pause safety is field-proven: pausing mid-flight halts
// the force-step heartbeat, and in flight the mode word has neither skip bit
// set, so if this update kept running while paused it would dispatch the main
// step and the heartbeat would never halt - it does, so it halts with the
// sim. Like the rest of this file, none of it is gated on the physics fix:
// with the unlock off the wrappers are pass-throughs that still notify.
static void MasterUpdateEnter(uint8_t* base, uint32_t self) {
  if (self != 0 && self == PlayerFlightModel(base)) {
    ac6KbmNotifyFlightStep();
    if (StabilityKind(base, self) == StableKind::kHarrier) ac6::vtol::Tick(base, self, PlayerActor(base));
    else ac6::vtol::NotHarrier(base, self);
    if (REXCVAR_GET(ac6_speed_bar)) {
      ac6::ammo::SampleSpeedBar(base, self);
    }
  }
}

PPC_FUNC_IMPL(rex_sub_82329488) {
  PPC_FUNC_PROLOGUE();

  MasterUpdateEnter(base, ctx.r3.u32);
  __imp__rex_sub_82329488(ctx, base);
}

PPC_FUNC_IMPL(rex_sub_82306620) {
  PPC_FUNC_PROLOGUE();

  MasterUpdateEnter(base, ctx.r3.u32);
  __imp__rex_sub_82306620(ctx, base);
}

PPC_EXTERN_FUNC(__imp__rex_sub_82233208);  // player-actor ground-state maintainer

// Belt-and-braces standstill heartbeat: rex_sub_82233208 maintains the ground
// state (sets/clears mode bit 0x40) and is bl-called from the player-actor
// physics driver right after the master update, so the strong override
// capture is direct-call-guaranteed even if some third vtable dispatches yet
// another master-update variant. It only exists on the player actor (sole
// call site is the player driver rex_sub_82233FB0), so no scoping check is
// needed, and it halts with the sim like the rest of the driver chain.
PPC_FUNC_IMPL(rex_sub_82233208) {
  PPC_FUNC_PROLOGUE();

  ac6KbmNotifyFlightStep();
  const uint32_t actor = ctx.r3.u32;
  const bool player = actor != 0 && actor == PlayerActor(base);
  const uint32_t damage_before = player ? ac6::vtol::DamageRequest(base, actor) : 0;
  __imp__rex_sub_82233208(ctx, base);
  if (player) {
    // Los choques de esta función (aterrizaje fuera de pista con el tren, 8222EB88; casco contra el terreno,
    // 8222FC00 -> 82227100) piden el daño con el bit 1 de actor+548. En VTOL el Harrier se posa (15/12).
    ac6::vtol::AfterContacts(base, actor, damage_before);
    ac6::vtol::AfterGroundState(base, PlayerFlightModel(base), actor);
  }
}

// Mid-asm hook (registered in ac6recomp_config.toml at 0x82304F40, the
// `fsubs f11,f11,f9` inside rex_sub_823046A0): f9 holds the vertical
// lift-deficit drop about to be subtracted from the velocity that becomes the
// stored flight-path direction. Scaling it by the frame-step ratio makes the
// angle-of-attack equilibrium framerate-independent (see the file header for
// the mechanism). StepRatio() returns exactly 1.0 at the native cadence or
// with the fix disabled, and x *= 1.0 is bit-exact, so this is a strict no-op
// there. Runs on the guest sim thread inside the wrapped force step, where
// the per-frame ratio is already cached.
void ac6PathDropHook(PPCRegister& f9) {
  f9.f64 *= StepRatio();
}
