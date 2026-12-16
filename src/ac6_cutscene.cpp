// El secuenciador de las cinemáticas del motor usa cuadros de 30 Hz. Cámara, actores y subtítulos
// avanzan con el mismo paso. Cada llamada cruza como máximo un cuadro para ejecutar todos los eventos.
#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <thread>

#include <native/audio/audio_system.h>
#include <rex/audio/ac6_audio_tap.h>
#include <rex/ppc.h>
#include "render_hooks.h"

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/system/kernel_state.h>

#include "ac6_native_graphics.h"

PPC_EXTERN_FUNC(__imp__rex_sub_821D9140);  // Actualización del reproductor de moviepack.bin
PPC_EXTERN_FUNC(__imp__sub_8232A7C0);      // Avance del reloj de subtítulos

REXCVAR_DEFINE_BOOL(ac6_cutscene_60, true, "AC6",
                    "Cinemáticas del motor a la cadencia desbloqueada, con movimiento interpolado");
REXCVAR_DEFINE_BOOL(ac6_cutscene_log, false, "AC6/Testing", "Registra el avance de las cinemáticas");
REXCVAR_DEFINE_BOOL(ac6_cutscene_resync, true, "AC6/Fixes",
                    "Recupera el atraso de las cinemáticas respecto al audio tras un tirón");
REXCVAR_DEFINE_INT32(ac6_cutscene_resync_max_ticks, 3, "AC6/Fixes",
                     "Máximo de pasos adicionales por cuadro de cinemática (0: sin tope por cuadro)")
    .debug_only();
REXCVAR_DEFINE_BOOL(ac6_cutscene_hitch_catchup, true, "AC6/Testing",
  "Tras un tirón con el sonido en marcha, la cinemática recupera el tiempo perdido").debug_only();
REXCVAR_DEFINE_STRING(ac6_cutscene_test_stall, "", "AC6/Testing",
                      "Prueba: «s:ms» detiene el hilo de la cinemática ms milisegundos a los s segundos de escena")
    .debug_only();

namespace {

uint8_t* GuestBase() {
  auto* m = ac6::graphics::GetCapturedMemory();
  return m ? m->virtual_membase() : nullptr;
}

using Clock = std::chrono::steady_clock;

constexpr double kDemoHz = 30.0;
constexpr double kSamplesPerTick = double(rex::audio::kAudioFrameSampleRate) / kDemoHz;
// Atraso máximo que se recupera (pasos de 30 Hz, ~200 ms). Lo que pase de ahí se descarta.
constexpr double kMaxDebt = 6.0;
// Un cuadro más largo que esto es una carga del propio juego (1,5-2,5 s al empezar las escenas): en la
// consola la escena también se para, así que cuenta como pausa y no como atraso. Antes se acumulaba hasta
// 60 pasos y la escena iba a ~7x, con los subtítulos disparándose seguidos uno encima del otro.
constexpr double kHitchSeconds = 0.25;
// Si durante el tirón el sonido del juego siguió avanzando (el juego siguió entregando cuadros al mezclador), la voz ya va por
// delante: ese tiempo se recupera (hasta 5 s, a 6 pasos extra por cuadro) para no dejar los subtítulos y los
// labios atrasados el resto de la escena. Medido con un tirón de 1 s: sin esto la voz quedaba 0,8 s adelantada.
constexpr double kMaxCatchUp = 150.0;
constexpr int kCatchUpTicksPerFrame = 6;
// Diferencia con el sonido que todavía se persigue (pasos de 30 Hz, 0,5 s). Antes 3 pasos (100 ms): un corte de
// sonido algo largo soltaba el ancla y la escena seguía por su cuenta sin volver a la voz.
constexpr double kMaxAudioError = 15.0;
constexpr double kNominalAudioFramesPerSecond =
    double(rex::audio::kAudioFrameSampleRate) / double(rex::audio::kRenderDriverTicSamplesPerFrame);

struct DemoClock {
  Clock::time_point last{};
  uint32_t manager = 0;
  uint32_t site = 0;
  bool interpolate = false;
  double elapsed = 0.0;
  double issued = 0.0;
  uint64_t audio_origin = 0;
  uint64_t audio_last = 0;
  double audio_anchor = 0.0;
  double phase = 0.0;
  double log_seconds = 0.0;
  double log_ticks = 0.0;
  unsigned log_frames = 0;
  unsigned log_extras = 0;
  bool test_stalled = false;
  uint64_t xma_last = 0;
  double xma_rate = 0.0;     // cuadros de sonido por segundo, promedio suavizado
  double xma_history = 0.0;  // segundos medidos sin tirones
  double catchup = 0.0;      // pasos recuperables por encima de kMaxDebt
};

thread_local DemoClock g_demo;
thread_local double g_step = 1.0;
thread_local double g_frame_step = 1.0;
thread_local double g_fraction = 0.0;
thread_local double g_advanced = 0.0;
thread_local bool g_interpolate = false;
thread_local bool g_eval = false;
// Video del disco dibujado en este cuadro: (posición en moviepack.bin << 32) | cuadro del decodificador (desde 1).
std::atomic<uint64_t> g_disc_movie_draw{0};

uint32_t Load32(uint8_t* base, uint32_t address) {
  return rex::memory::load_and_swap<uint32_t>(base + address);
}

void Sample(PPCRegister& time, uint32_t anim) {
  if (!g_eval || g_fraction == 0.0 || time.f64 != std::floor(time.f64)) return;
  double t = time.f64 + g_fraction;
  if (anim) {
    if (auto* base = GuestBase()) {
      const double length = Load32(base, anim + 40);
      if (length <= 1.0) return;
      t = std::min(t, length - 1.0);
    }
  }
  time.f64 = float(t);
}

double Elapsed(Clock::time_point now, Clock::time_point then) {
  return std::chrono::duration<double>(now - then).count();
}

// Posición del sonido del juego: cuadros que su mezclador entregó (voces incluidas), no lo que consumió la
// tarjeta. Cuando el juego llega tarde el driver rellena con silencio y lo cuenta como reproducido: seguir a la
// tarjeta adelantaba la escena y los subtítulos respecto de la voz en cada corte de sonido.
uint64_t AudioSamples() {
  return rex::audio::ac6_game_audio_frames.load(std::memory_order_relaxed) *
         uint64_t(rex::audio::kRenderDriverTicSamplesPerFrame);
}

// El audio se entrega en bloques. El reloj monotónico interpola entre ellos y la corrección de fase
// absorbe la deriva sin que cada bloque se convierta en un salto de cámara.
void FollowAudio(DemoClock& clock, uint64_t samples, double dt) {
  if (!samples || samples < clock.audio_last) clock.audio_origin = 0;
  if (samples && !clock.audio_origin) {
    clock.audio_origin = samples;
    clock.audio_anchor = clock.elapsed + clock.phase;
  }
  clock.audio_last = samples;
  if (!clock.audio_origin) return;
  const double audio_ticks = clock.audio_anchor + double(samples - clock.audio_origin) / kSamplesPerTick;
  const double error = audio_ticks - clock.elapsed - clock.phase;
  if (std::abs(error) > kMaxAudioError) {
    // Sonido detenido mucho tiempo (cambio de dispositivo, pausa). Deja que la escena siga con tiempo monotónico.
    clock.audio_origin = 0;
    return;
  }
  clock.phase += std::clamp(error * dt * 2.0, -dt, dt);
}

void Exec(PPCContext& ctx, uint8_t* base, void (*original)(PPCContext&, uint8_t*), uint32_t id, uint32_t state_offset) {
  const uint32_t manager = ctx.r3.u32;
  const auto playing = [&] { return Load32(base, manager + state_offset) == 1; };
  const auto now = Clock::now();
  const bool interpolate = REXCVAR_GET(ac6_cutscene_60) && REXCVAR_GET(ac6_unlock_fps);
  const bool resync = REXCVAR_GET(ac6_cutscene_resync);
  g_interpolate = interpolate;
  g_frame_step = 1.0;
  if (!playing()) {
    g_demo = {};
    original(ctx, base);
    g_interpolate = false;
    return;
  }

  auto& clock = g_demo;
  const bool fresh = clock.manager != manager || clock.site != id || clock.interpolate != interpolate;
  const double nominal = interpolate ? std::min(1.0, kDemoHz / ac6::ResolvePacingTargetFps()) : 1.0;
  const double wall_dt = fresh ? nominal / kDemoHz : Elapsed(now, clock.last);
  const bool hitch = wall_dt > kHitchSeconds;
  const double dt = hitch ? nominal / kDemoHz : wall_dt;
  if (fresh) {
    clock = {};
    clock.manager = manager;
    clock.site = id;
    clock.interpolate = interpolate;
    if (REXCVAR_GET(ac6_cutscene_log)) REXLOG_WARN("Cinemática {:08X}: inicio (interpolación {})", id, interpolate);
  }
  clock.last = now;
  clock.elapsed += dt * kDemoHz;
  const uint64_t xma = rex::audio::ac6_game_audio_frames.load(std::memory_order_relaxed);
  const double xma_delta = clock.xma_last && xma >= clock.xma_last ? double(xma - clock.xma_last) : 0.0;
  clock.xma_last = xma;
  if (!clock.test_stalled) {
    const std::string& stall = REXCVAR_GET(ac6_cutscene_test_stall);
    double at = 0;
    int ms = 0;
    if (!stall.empty() && std::sscanf(stall.c_str(), "%lf:%d", &at, &ms) == 2 && clock.elapsed / kDemoHz >= at) {
      clock.test_stalled = true;
      REXLOG_WARN("Cinemática {:08X}: tirón de prueba de {} ms", id, ms);
      std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    }
  }
  if (hitch) {
    // En el primer segundo todavía no hay ritmo medido: se usa el nominal del mezclador. La carga del inicio de
    // escena (1,5-2,5 s) caía justo ahí; la voz ya sonaba y quedaba adelantada a los subtítulos toda la escena.
    const double rate = clock.xma_history >= 1.0 ? clock.xma_rate : kNominalAudioFramesPerSecond;
    const double expected = rate * wall_dt;
    const bool sound_ran = REXCVAR_GET(ac6_cutscene_hitch_catchup) && expected > 0.0 && xma_delta >= 0.5 * expected;
    if (sound_ran) {
      const double lost = std::min(kMaxCatchUp - clock.catchup, (wall_dt - dt) * kDemoHz);
      clock.catchup += lost;
      clock.elapsed += lost;
    }
    if (REXCVAR_GET(ac6_cutscene_log))
      REXLOG_WARN("Cinemática {:08X}: tirón de {:.0f} ms, sonido al {:.0f} % de su ritmo: {}", id, wall_dt * 1000.0,
                  expected > 0.0 ? 100.0 * xma_delta / expected : 0.0, sound_ran ? "se recupera" : "pausa");
  } else if (!fresh && wall_dt > 0.0) {
    const double rate = xma_delta / wall_dt;
    clock.xma_rate = clock.xma_history < 0.25 ? rate : clock.xma_rate + (rate - clock.xma_rate) * std::min(1.0, wall_dt * 2.0);
    clock.xma_history += wall_dt;
  }
  // Tras un tirón el reloj del dispositivo siguió contando: se vuelve a anclar en vez de perseguirlo
  // (lo que el sonido del juego avanzó ya se sumó arriba).
  if (hitch) clock.audio_origin = 0;
  const uint64_t samples = resync ? AudioSamples() : 0;
  FollowAudio(clock, samples, std::min(dt, 0.1));
  double due = clock.elapsed + clock.phase - clock.issued;
  const double max_due = kMaxDebt + 1.0 + clock.catchup;
  if (due > max_due) {
    clock.elapsed = clock.issued - clock.phase + max_due;
    due = max_due;
  }
  const double measured = std::min(1.0, dt * kDemoHz);
  const double steady = std::abs(measured - nominal) <= 0.045 ? nominal : measured;
  g_step = interpolate ? std::clamp(steady + std::clamp((due - steady) * 0.10, -0.10, 0.10), 0.0, 1.0) : 1.0;
  const double extra_due = resync ? due - g_step : 0.0;
  // Cuidado con las llamadas duplicadas al caer por debajo de la cadencia nativa. Conserva
  // la fase fraccionaria y limita el trabajo para que un tirón no cause otro en el cuadro siguiente.
  const int configured_cap = REXCVAR_GET(ac6_cutscene_resync_max_ticks);
  int cap = configured_cap > 0 ? configured_cap : int(kMaxDebt);
  if (clock.catchup > 0.0) cap = std::max(cap, kCatchUpTicksPerFrame);
  const int wanted = extra_due >= (interpolate ? 1.5 : 2.0)
                         ? std::min(int(std::min(extra_due, kMaxDebt + clock.catchup)), cap) : 0;
  PPCContext entry;
  if (wanted) entry = ctx;
  const double first_step = g_step;
  g_advanced = 0.0;
  original(ctx, base);
  int extra = 0;
  for (; extra < wanted && playing(); ++extra) {
    ctx = entry;
    g_step = 1.0;
    original(ctx, base);
  }
  g_step = 1.0;
  g_interpolate = false;
  g_eval = false;
  g_frame_step = first_step + extra;
  clock.issued += g_frame_step;
  clock.catchup = std::max(0.0, std::min(clock.catchup, clock.elapsed + clock.phase - clock.issued - kMaxDebt));
  if (REXCVAR_GET(ac6_cutscene_log)) {
    clock.log_seconds += dt;
    clock.log_ticks += g_advanced;
    clock.log_extras += extra;
    if (++clock.log_frames >= 120 || extra) {
      REXLOG_WARN("Cinemática {:08X}: {:.1f} llamadas/s, {:.2f} cuadros/s de línea de tiempo, atraso {:.2f}, extra {}, audio {}",
                  id, clock.log_frames / clock.log_seconds, clock.log_ticks / clock.log_seconds,
                  due - g_frame_step, clock.log_extras, clock.audio_origin != 0);
      clock.log_seconds = clock.log_ticks = 0;
      clock.log_frames = clock.log_extras = 0;
    }
  }
  if (!playing()) clock = {};
}

}  // namespace

namespace ac6 {
uint64_t ConsumeDiscMovieDraw() {
  return g_disc_movie_draw.exchange(0, std::memory_order_relaxed);
}

void CutsceneExec(PPCContext& ctx, uint8_t* base, void (*original)(PPCContext&, uint8_t*), bool em) {
  if (em) Exec(ctx, base, original, 0x821856F8, 0x10000 + 14084);
  else Exec(ctx, base, original, 0x82184460, 0x10000 + 6900);
}
}  // namespace ac6

void ac6CutsceneStepHook(PPCRegister& f13) {
  if (g_step != 1.0) f13.f64 = float(f13.f64 * g_step);
  g_advanced += f13.f64;
}
void ac6CutsceneEvalBeginHook(PPCRegister& f1) {
  g_eval = true;
  g_fraction = g_interpolate ? f1.f64 - std::floor(f1.f64) : 0.0;
}
void ac6CutsceneEvalEndHook() { g_eval = false; }
void ac6CutsceneSampleHook(PPCRegister& f1, PPCRegister& r4) {
  Sample(f1, r4.u32);
}
void ac6CutsceneSampleCallHook(PPCRegister& f1, PPCRegister& r3) {
  Sample(f1, r3.u32);
}
void ac6CutscenePoseHook(PPCRegister& f1) { Sample(f1, 0); }
void ac6CutsceneClockHook(PPCRegister& f) {
  if (g_step != 1.0) f.f64 = float(f.f64 * g_step);
}
void ac6CutsceneFrameHook(PPCRegister& f) {
  if (g_frame_step != 1.0 && ac6::CinematicPlaying()) {
    f.f64 = float(f.f64 * g_frame_step);
  }
}

PPC_FUNC_IMPL(rex_sub_821D9140) {
  PPC_FUNC_PROLOGUE();
  const uint32_t player = ctx.r3.u32;
  const uint32_t state = Load32(base, player + 12);
  if ((state == 3 || state == 4) && Load32(base, player + 64)) {
    // player+8: posición del video en moviepack.bin (identifica cuál es); decodificador +16: último cuadro decodificado.
    const uint32_t shown = std::max<uint32_t>(1, Load32(base, Load32(base, player + 64) + 16));
    g_disc_movie_draw.store((uint64_t(Load32(base, player + 8)) << 32) | shown, std::memory_order_relaxed);
    if (REXCVAR_GET(ac6_cutscene_log)) {
      static thread_local uint64_t previous = 0;
      const uint64_t frame = ac6::GetFrameStats().frame_count + 1;
      if (!previous || frame > previous + 1) REXLOG_WARN("Cinemática del disco: reproducción");
      previous = frame;
      // Velocidad: cuadros decodificados frente al tiempo real (debe ir 1:1 con su cadencia).
      const uint32_t decoder = Load32(base, player + 64);
      const uint32_t rate = Load32(base, decoder + 20), divisor = Load32(base, decoder + 24);
      const uint32_t current = Load32(base, decoder + 16);
      static thread_local Clock::time_point t0{}, last{}, seen{};
      static thread_local uint32_t f0 = 0;
      const auto now = Clock::now();
      if (t0 == Clock::time_point{} || current < f0 || Elapsed(now, seen) > 1.0) t0 = last = now, f0 = current;
      seen = now;
      if (rate && divisor && Elapsed(now, last) >= 5.0) {
        const double video = double(current - f0) * divisor / rate, wall = Elapsed(now, t0);
        REXLOG_WARN("Cinemática del disco: {:.2f} s de video en {:.2f} s reales (x{:.3f}; {:.2f} cuadros/s de origen)",
                    video, wall, video / wall, double(rate) / divisor);
        last = now;
      }
    }
  }
  __imp__rex_sub_821D9140(ctx, base);
}

PPC_FUNC_IMPL(sub_8232A7C0) {
  PPC_FUNC_PROLOGUE();
  // En el estado 10 de 821949C8, r31 apunta a la tarea y +660 al reproductor.
  // Otros llamadores usan este mismo contador para secuencias ajenas al video.
  if (ctx.lr == 0x8219567C && REXCVAR_GET(ac6_cutscene_resync)) {
    constexpr uint32_t kDiscMoviePlayerVtable = 0x82067E0C;
    const uint32_t player = Load32(base, ctx.r31.u32 + 660);
    if (player && Load32(base, player) == kDiscMoviePlayerVtable) {
      const uint32_t decoder = Load32(base, player + 64);
      const uint32_t rate = decoder ? Load32(base, decoder + 20) : 0;
      if (rate) {
        // 823D37D8 guarda el último cuadro decodificado en +16. Empieza en 1
        // y conserva su posición cuando el decodificador reajusta su reloj.
        const uint32_t current = Load32(base, decoder + 16);
        const uint32_t divisor = Load32(base, decoder + 24);
        const double position = current > 0 ? double(current - 1) * divisor / rate : 0.0;
        const double offset = std::bit_cast<float>(Load32(base, ctx.r31.u32 + 696));
        const double subtitle = std::bit_cast<float>(Load32(base, ctx.r3.u32 + 108));
        ctx.f1.f64 = float(offset + position - subtitle);
        if (REXCVAR_GET(ac6_cutscene_log)) {
          // Velocidad: posición del video frente al tiempo real desde que empezó (debe ir 1:1).
          static thread_local Clock::time_point t0{};
          static thread_local double p0 = 0.0, last_report = 0.0;
          const auto now = Clock::now();
          if (t0 == Clock::time_point{} || position < p0 || Elapsed(now, t0) > position - p0 + 30.0) {
            t0 = now, p0 = position, last_report = 0.0;
          }
          const double wall = Elapsed(now, t0);
          if (wall - last_report >= 5.0) {
            REXLOG_WARN("Cinemática del disco: {:.2f} s de video en {:.2f} s reales (x{:.3f}), {} cuadros/s",
                        position - p0, wall, (position - p0) / wall, rate / double(divisor ? divisor : 1));
            last_report = wall;
          }
          static thread_local double last_position = -5.0;
          if (position < last_position || position >= last_position + 5.0 || std::abs(ctx.f1.f64) > 0.075) {
            REXLOG_WARN("Cinemática del disco: posición {:.3f} s, ajuste de subtítulo {:+.3f} s", position, ctx.f1.f64);
            last_position = position;
          }
        }
      }
    }
  }
  __imp__sub_8232A7C0(ctx, base);
}
