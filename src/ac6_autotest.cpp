// AC6Recomp - pruebas automáticas (ver ac6_autotest.h).
//
// ac6_pad_script: lista de pasos separados por ';'. Cada paso es
//     <inicio>[-<fin>/<cada>]:<acción>[*<duración>]
//   inicio/fin/cada/duración: cuadros ("300") o segundos ("12s", "2.5s"),
//   contados desde el primer cuadro presentado. Los "cuadros" son fronteras
//   de cuadro del runtime (unas dos por imagen); mejor usar segundos.
//   acción: un botón (A B X Y START BACK UP DOWN LEFT RIGHT LB RB LS RS),
//   un eje con porcentaje (LX=-100 LY=100 RX=.. RY=..) o un gatillo
//   (LT=100 RT=50). Varias acciones a la vez con '+': "RT=100+LY=-60".
//   Sin duración, un botón se pulsa 6 cuadros. "10s-60s:LB+RB" mantiene todo el rango.
//   Un paso que empieza por '?' solo se aplica fuera del vuelo (menús,
//   cinemáticas), y por '!' solo en vuelo. Por '^', solo fuera del vuelo y antes
//   del primer vuelo de verdad (3 s seguidos): luego deja de aplicarse para
//   siempre (menús hasta la misión; así no abre la pausa cuando la misión
//   detiene el vuelo). Al terminar la carga hay un falso vuelo de ~0,5 s y aún
//   falta pulsar A para despegar: ese no cuenta.
//   Ejemplo: "?8s-120s/1.5s:A; 45s:START; !0s-600s/1s:RT=100*0.5s"
//   Pasos por pantalla del menú (17/12/2026, para llegar antes a la misión): "@82064E4C+3s:A" cuenta desde que
//   entró esa pantalla y solo actúa mientras sigue en ella; "@>82063C0C+0.5s-600s/1.2s:A" cuenta desde la primera
//   vez que apareció, esté donde esté. Sin "+tiempo", desde el momento de entrar. Tiempos en segundos.
//   "!+20s:RB*5s" cuenta desde el despegue (el primer vuelo de verdad, 3 s seguidos), no desde el arranque.
//
// ac6_perf_log: escribe cada ac6_perf_log_seconds una línea
//   "AC6 perf: fps=.. frames=.. worst_ms=.. flight=.." (nivel error, para
//   que sobreviva a ac6_performance_mode).
//
// La detección de vuelo escribe "AC6 autotest: flight started/stopped" una
// vez por transición, también al nivel error.

#include "ac6_autotest.h"
#include "ac6_ammo.h"
#include "ac6_aircraft16.h"
#include "render_hooks.h"
#include "ac6_issue_log.h"
#include "ac6_menu.h"
#include "ac6_sysmon.h"
#include "vk/ac6_vk.h"
#include "ac6_backend_fixes/ac6_backend_hooks.h"
#include "ac6_backend_fixes/ac6_widescreen.h"

#include <rex/cvar.h>
#include <sstream>
#include <rex/graphics/graphics_system.h>
#include <rex/logging.h>
#include <native/thread/mutex.h>
#include <rex/memory/utils.h>
#include <rex/ui/presenter.h>
#include <rex/ui/ac6_frame_tap.h>

#include <cstdio>
#include <filesystem>

#include <algorithm>
#include <unordered_map>
#include <cwchar>
#include <map>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <string>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dbghelp.h>
#include <tlhelp32.h>
#endif

REXCVAR_DEFINE_STRING(ac6_pad_script, "", "AC6/Testing",
                      "Scripted pad input for automated tests (see ac6_autotest.cpp)");
REXCVAR_DEFINE_STRING(ac6_cvar_script, "", "AC6/Testing",
                      "Cambios de cvars por tiempo para las pruebas: \"108s:nombre=valor; 116s:nombre=valor\" "
                      "(segundos desde el primer cuadro presentado). \"50s:@guardar=1\" guarda los ajustes como el menú F4");
REXCVAR_DEFINE_INT32(ac6_pad_hangar, 0, "AC6/Testing",
                     "Con guion: al entrar por primera vez en la elección de avión del hangar, el guion se detiene, "
                     "mueve el cursor N puestos (negativo = arriba) y sigue");
REXCVAR_DEFINE_BOOL(ac6_pad_hangar_description, false, "AC6/Testing",
                    "Con ac6_pad_hangar: tras mover el cursor abre la descripción (Y) 6 s y la cierra");
REXCVAR_DEFINE_INT32(ac6_pad_hangar_paint, 0, "AC6/Testing",
                     "Con ac6_pad_hangar: tras mover el cursor pasa N pinturas a la derecha, una cada 4 s");
REXCVAR_DEFINE_INT32(ac6_pad_hangar_weapons, 0, "AC6/Testing",
                     "Con ac6_pad_hangar: confirma el avión y se queda N segundos en cada una de las tres primeras "
                     "armas especiales antes de seguir");
REXCVAR_DEFINE_INT32(ac6_pad_hangar_second, 0, "AC6/Testing",
                     "Con ac6_pad_hangar_weapons: confirma la especial resaltada, mueve el cursor N casillas (negativo, "
                     "a la izquierda) y confirma la segunda (Harrier)");
REXCVAR_DEFINE_INT32(ac6_pad_hangar_wingman, 0, "AC6/Testing",
                     "Con guion: en la elección del avión del compañero, el guion se detiene, "
                     "mueve el cursor N puestos (negativo = arriba) y sigue");
REXCVAR_DEFINE_INT32(ac6_autotest_low_pass, 0, "AC6/Testing",
                     "Con guion, en vuelo: piloto de prueba que va hacia el objetivo de tierra enemigo más cercano a N "
                     "metros sobre él y dispara misiles (rendimiento con muchos objetivos de tierra); 0 = apagado");
REXCVAR_DEFINE_INT32(ac6_autotest_crucero, 0, "AC6/Testing",
                     "Con guion, en vuelo: piloto de prueba que mantiene N metros de altura con las alas casi "
                     "niveladas y un viraje suave, y alterna acelerador a fondo y gas medio (no se estrella como los "
                     "tirones del stick); 0 = apagado");
REXCVAR_DEFINE_BOOL(ac6_perf_log, false, "AC6/Testing",
                    "Log fps / worst frame time periodically ('AC6 perf:' lines)");
REXCVAR_DEFINE_BOOL(hidden, false, "AC6/Testing",
                    "Keep the game window hidden (automated tests; --hidden)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_STRING(ac6_screenshot_dir, "", "AC6/Testing",
                      "Folder for periodic screenshots of the game image (empty = off)");
REXCVAR_DEFINE_STRING(ac6_brightness_log, "", "AC6/Testing",
                      "Archivo CSV con el brillo de cada cuadro presentado (total y rejilla de 8x4)");
REXCVAR_DEFINE_STRING(ac6_screenshot_burst, "", "AC6/Testing",
                      "Ráfagas de capturas seguidas: 'inicio-fin' en segundos, separadas por comas (carpeta de capturas, r*.bmp)");
REXCVAR_DEFINE_STRING(ac6_frame_dump, "", "AC6/Testing",
                      "Archivo con cada cuadro presentado en 160x90 gris, sin pérdida (i64 µs + 14400 bytes por cuadro)");
REXCVAR_DEFINE_STRING(ac6_frame_dump_range, "", "AC6/Testing", "Segundos 'inicio-fin' del volcado ac6_frame_dump");
REXCVAR_DEFINE_BOOL(ac6_screenshot_full, false, "AC6/Testing", "Capturas a tamaño completo");
REXCVAR_DEFINE_DOUBLE(ac6_screenshot_seconds, 10.0, "AC6/Testing",
                      "Interval between ac6_screenshot_dir captures, in seconds (0 = off)");
REXCVAR_DEFINE_BOOL(ac6_perf_sysmon, false, "AC6/Testing",
                    "Con ac6_perf_log: enciende el medidor del menú F4 y añade cada intervalo una línea 'AC6 medidor:' "
                    "(carga y tiempo de GPU, CPU del juego, núcleo más cargado, VRAM y RAM)");
REXCVAR_DEFINE_INT32(ac6_perf_log_seconds, 5, "AC6/Testing",
                     "Interval of the ac6_perf_log lines, in seconds");
REXCVAR_DEFINE_INT32(ac6_stall_dump_ms, 0, "AC6/Testing",
                     "Diagnóstico: en vuelo, si pasan estos ms sin presentar un cuadro, escribe la pila de cada hilo "
                     "(como máximo 8 veces). 0 = desactivado")
    .debug_only();
REXCVAR_DEFINE_BOOL(ac6_stall_dump_anywhere, false, "AC6/Testing",
                    "Diagnóstico: ac6_stall_dump_ms también fuera del vuelo (menús, cargas y cinemáticas)")
    .debug_only();
REXCVAR_DEFINE_INT32(ac6_stall_sample_ms, 0, "AC6/Testing",
                     "Diagnóstico: en vuelo, si pasan estos ms sin presentar un cuadro, muestrea la pila del hilo "
                     "principal del juego cada 4 ms hasta que vuelva a presentar y escribe las pilas distintas con "
                     "cuántas veces salieron (como máximo 40 parones). 0 = desactivado")
    .debug_only();
REXCVAR_DEFINE_INT32(ac6_freeze_watch_ms, 0, "AC6/Testing",
                     "Diagnóstico: avisa si un hilo vigilante no pudo correr o si el cerrojo global del kernel "
                     "estuvo ocupado más de estos ms (y escribe las pilas, como máximo 6 veces). 0 = desactivado")
    .debug_only();
REXCVAR_DEFINE_INT32(ac6_hang_dump_seconds, 20, "AC6/Testing",
                     "Solo con ac6_pad_script: si el juego pasa estos segundos sin presentar un cuadro, escribe en el "
                     "registro la pila de cada hilo ('AC6 cuelgue:'). 0 = desactivado");

REXCVAR_DEFINE_STRING(ac6_benchmark_out, "", "AC6/Testing",
                      "Medición del compilador: tras 3 s seguidos de vuelo y 4 s de calentamiento, mide FPS, tirones y "
                      "GPU durante ac6_benchmark_seconds de vuelo, los escribe en este archivo y cierra el juego");
REXCVAR_DEFINE_DOUBLE(ac6_benchmark_seconds, 20.0, "AC6/Testing", "Segundos de vuelo que mide ac6_benchmark_out");
REXCVAR_DEFINE_DOUBLE(ac6_benchmark_timeout, 420.0, "AC6/Testing",
                      "ac6_benchmark_out: segundos sin llegar al vuelo antes de rendirse (escribe vuelo=0 y cierra)");

namespace ac6::autotest {
namespace {

using Clock = std::chrono::steady_clock;

struct Time {
  double value = 0;
  bool seconds = false;
};

struct Action {
  uint16_t buttons = 0;
  int8_t axis[4] = {0, 0, 0, 0};  // LX LY RX RY, porcentaje
  bool axis_set[4] = {false, false, false, false};
  uint8_t lt = 0, rt = 0;         // porcentaje
};

struct Step {
  Time start, end, every, duration;
  bool repeat = false;
  bool has_duration = false;
  int when_flying = -1;  // -1 siempre, 0 solo fuera del vuelo, 1 solo en vuelo, 2 antes del primer vuelo
  uint32_t screen = 0;     // '@': pantalla del menú de la que cuentan los tiempos
  bool since_first = false;  // '@>': desde su primera aparición, no solo mientras está
  bool from_flight = false;  // '+': desde el despegue
  Action action;
};

std::once_flag g_parse_once;
std::vector<Step> g_steps;
bool g_script_ok = false;

std::atomic<uint64_t> g_frames{0};
std::atomic<int64_t> g_first_frame_us{0};
std::atomic<int64_t> g_last_flight_ms{0};
std::atomic<bool> g_flying{false};
std::atomic<bool> g_has_flown{false};  // ya hubo 3 s seguidos de vuelo (pasos '^')

int64_t NowUs() {
  return std::chrono::duration_cast<std::chrono::microseconds>(
             Clock::now().time_since_epoch())
      .count();
}

std::string Trim(std::string s) {
  auto ws = [](unsigned char c) { return std::isspace(c) != 0; };
  s.erase(s.begin(), std::find_if_not(s.begin(), s.end(), ws));
  s.erase(std::find_if_not(s.rbegin(), s.rend(), ws).base(), s.end());
  return s;
}

std::string Upper(std::string s) {
  for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}

bool ParseTime(const std::string& in, Time& out) {
  std::string s = Trim(in);
  if (s.empty()) return false;
  out.seconds = (s.back() == 's' || s.back() == 'S');
  if (out.seconds) s.pop_back();
  char* end = nullptr;
  out.value = std::strtod(s.c_str(), &end);
  return end && *end == '\0' && out.value >= 0;
}

bool ParseAction(const std::string& in, Action& a) {
  static const struct { const char* name; uint16_t bit; } kButtons[] = {
      {"UP", 0x0001},    {"DOWN", 0x0002}, {"LEFT", 0x0004}, {"RIGHT", 0x0008},
      {"START", 0x0010}, {"BACK", 0x0020}, {"LS", 0x0040},   {"RS", 0x0080},
      {"LB", 0x0100},    {"RB", 0x0200},   {"A", 0x1000},    {"B", 0x2000},
      {"X", 0x4000},     {"Y", 0x8000},
  };
  static const char* kAxes[4] = {"LX", "LY", "RX", "RY"};
  size_t pos = 0;
  const std::string s = Upper(in);
  while (pos <= s.size()) {
    size_t plus = s.find('+', pos);
    std::string part = Trim(s.substr(pos, plus == std::string::npos ? std::string::npos : plus - pos));
    pos = plus == std::string::npos ? s.size() + 1 : plus + 1;
    if (part.empty()) return false;
    size_t eq = part.find('=');
    if (eq == std::string::npos) {
      bool found = false;
      for (const auto& b : kButtons) {
        if (part == b.name) {
          a.buttons |= b.bit;
          found = true;
        }
      }
      if (!found) return false;
      continue;
    }
    std::string name = Trim(part.substr(0, eq));
    int v = std::atoi(part.substr(eq + 1).c_str());
    v = std::clamp(v, -100, 100);
    bool found = false;
    for (int i = 0; i < 4; ++i) {
      if (name == kAxes[i]) {
        a.axis[i] = static_cast<int8_t>(v);
        a.axis_set[i] = true;
        found = true;
      }
    }
    if (name == "LT") { a.lt = static_cast<uint8_t>(std::max(v, 0)); found = true; }
    if (name == "RT") { a.rt = static_cast<uint8_t>(std::max(v, 0)); found = true; }
    if (!found) return false;
  }
  return true;
}

void ParseScript() {
  const std::string script = REXCVAR_GET(ac6_pad_script);
  if (Trim(script).empty()) return;
  size_t pos = 0;
  int index = 0;
  while (pos < script.size()) {
    size_t semi = script.find(';', pos);
    std::string item = Trim(script.substr(pos, semi == std::string::npos ? std::string::npos : semi - pos));
    pos = semi == std::string::npos ? script.size() : semi + 1;
    ++index;
    if (item.empty()) continue;
    Step st;
    if (item[0] == '?' || item[0] == '!' || item[0] == '^') {
      st.when_flying = item[0] == '!' ? 1 : item[0] == '^' ? 2 : 0;
      item = Trim(item.substr(1));
    }
    size_t colon = item.find(':');
    bool ok = colon != std::string::npos;
    if (ok) {
      std::string when = item.substr(0, colon);
      std::string what = item.substr(colon + 1);
      if (!when.empty() && when[0] == '+') {
        st.from_flight = true;
        when = Trim(when.substr(1));
        ok = when.find('s') != std::string::npos;
      }
      if (!when.empty() && when[0] == '@') {
        size_t at = 1;
        if (at < when.size() && when[at] == '>') st.since_first = true, ++at;
        const size_t plus = when.find('+', at);
        const std::string id = Trim(when.substr(at, plus == std::string::npos ? std::string::npos : plus - at));
        char* end = nullptr;
        st.screen = uint32_t(std::strtoul(id.c_str(), &end, 16));
        ok = !id.empty() && end && *end == '\0' && st.screen != 0;
        when = plus == std::string::npos ? std::string("0s") : Trim(when.substr(plus + 1));
      }
      size_t star = what.find('*');
      if (star != std::string::npos) {
        st.has_duration = ParseTime(what.substr(star + 1), st.duration);
        ok = st.has_duration;
        what = what.substr(0, star);
      }
      size_t dash = when.find('-');
      if (ok && st.screen && when.find('s') == std::string::npos) ok = false;  // por pantalla: en segundos
      if (ok && dash != std::string::npos) {
        size_t slash = when.find('/', dash);
        if (slash != std::string::npos) {
          st.repeat = true;
          ok = ParseTime(when.substr(0, dash), st.start) &&
               ParseTime(when.substr(dash + 1, slash - dash - 1), st.end) &&
               ParseTime(when.substr(slash + 1), st.every) && st.every.value > 0;
        } else {
          // Rango continuo "inicio-fin": se mantiene todo el rango (misma unidad).
          ok = ParseTime(when.substr(0, dash), st.start) &&
               ParseTime(when.substr(dash + 1), st.end) && st.end.seconds == st.start.seconds &&
               st.end.value > st.start.value && !st.has_duration;
          st.has_duration = ok;
          st.duration = Time{st.end.value - st.start.value, st.start.seconds};
        }
      } else if (ok) {
        ok = ParseTime(when, st.start);
      }
      ok = ok && ParseAction(what, st.action);
    }
    if (!ok) {
      REXLOG_ERROR("AC6 autotest: paso {} del guion no válido: '{}'", index, item);
      continue;
    }
    g_steps.push_back(st);
  }
  g_script_ok = !g_steps.empty();
  REXLOG_ERROR("AC6 autotest: guion de mando con {} paso(s)", g_steps.size());
}

// Convierte una marca a la unidad del momento actual (cuadros o segundos).
double In(const Time& t, double frame_rate_hint, bool want_seconds) {
  if (t.seconds == want_seconds) return t.value;
  return want_seconds ? t.value / frame_rate_hint : t.value * frame_rate_hint;
}

bool StepHeld(const Step& st, double frames, double secs) {
  // Se evalúa en la unidad de la marca de inicio.
  const bool sec = st.start.seconds;
  const double now = sec ? secs : frames;
  const double dur = st.has_duration ? In(st.duration, 60.0, sec)
                                     : In(Time{6, false}, 60.0, sec);
  double start = st.start.value;
  if (st.repeat) {
    const double end = In(st.end, 60.0, sec);
    const double every = In(st.every, 60.0, sec);
    if (now < start || now > end + dur) return false;
    const double k = std::floor((now - start) / every);
    start += k * every;
    if (start > end) start -= every;
  }
  return now >= start && now < start + dur;
}

}  // namespace

namespace {
void StartHangWatchdog();
void StartStallWatch();
void StartFreezeWatch();
void StartStallSampler();

// Medición del compilador (ac6_benchmark_out): el launcher arranca el juego oculto con una partida temporal y
// un guion de mando hasta la misión 1; aquí se mide el vuelo y se escribe el resultado (clave=valor por línea).
void Benchmark(int64_t now, bool flying) {
  static const std::string out = REXCVAR_GET(ac6_benchmark_out);
  static bool s_done = false;
  if (out.empty() || s_done) return;
#if defined(_WIN32)
  static const bool s_eco_off = [] {
    // Ventana oculta: Windows 11 aplicaría EcoQoS y la medición saldría más lenta que jugando.
    struct { ULONG version, control, state; } st{1, 1, 0};  // PROCESS_POWER_THROTTLING_EXECUTION_SPEED
    return SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &st, sizeof(st)) != 0;
  }();
  (void)s_eco_off;
#endif
  const double since_start = (now - g_first_frame_us.load(std::memory_order_relaxed)) / 1e6;
  const double want = std::max(5.0, REXCVAR_GET(ac6_benchmark_seconds));
  static int64_t s_flown_at = 0, s_start = 0, s_last = 0, s_flight_us = 0;
  static uint64_t s_last_frame = 0, s_frames = 0, s_gpu0 = 0, s_samples0 = 0, s_busy0 = 0;
  static std::vector<double> s_times;
  static double s_target = 60;

  auto finish = [&](bool ok) {
    s_done = true;
    uint64_t gpu = 0, samples = 0, busy = 0;
    ac6::vk::SessionCounters(gpu, samples, busy);
    const uint64_t n = samples - s_samples0;
    const double secs = s_flight_us / 1e6;
    std::vector<double> t = s_times;
    std::sort(t.begin(), t.end());
    const double p99 = t.empty() ? 0 : t[std::min(t.size() - 1, size_t(t.size() * 0.99))];
    const double worst = t.empty() ? 0 : t.back();
    const double budget = 1000.0 / std::max(1.0, s_target);
    const size_t hitches = std::count_if(t.begin(), t.end(), [&](double v) { return v > budget * 2.0; });
    const std::string text = fmt::format(
        "vuelo={}\nsegundos={:.1f}\nllegada_s={:.1f}\nobjetivo={:.0f}\nfps={:.2f}\np99_ms={:.2f}\npeor_ms={:.1f}\n"
        "tirones={}\ngpu_ms={:.3f}\ncpu_ms={:.3f}\n",
        ok && secs >= 5 ? 1 : 0, secs, s_flown_at ? (s_flown_at - g_first_frame_us.load()) / 1e6 : since_start, s_target,
        secs > 0 ? s_frames / secs : 0.0, p99, worst, hitches, n ? (gpu - s_gpu0) / 1000.0 / double(n) : 0.0,
        n ? (busy - s_busy0) / 1000.0 / double(n) : 0.0);
    REXLOG_ERROR("AC6 medición: {}", text);
#if defined(_WIN32)
    std::wstring w(out.size() + 1, L'\0');
    w.resize(MultiByteToWideChar(CP_UTF8, 0, out.c_str(), -1, w.data(), int(w.size())));
    if (!w.empty() && w.back() == L'\0') w.pop_back();
    if (FILE* f = _wfopen(w.c_str(), L"wb")) {
      std::fwrite(text.data(), 1, text.size(), f);
      std::fclose(f);
    }
    ac6::vk::SavePipelineCacheNow();  // lo compilado en la medición sirve para la primera partida
    rex::ShutdownLogging();
    TerminateProcess(GetCurrentProcess(), ok ? 0 : 2);
#endif
  };

  if (!g_has_flown.load(std::memory_order_relaxed)) {
    if (since_start > REXCVAR_GET(ac6_benchmark_timeout)) finish(false);
    return;
  }
  if (s_flown_at == 0) s_flown_at = now;
  if (now - s_flown_at < 4000000) return;  // calentamiento: shaders y pipelines del primer vistazo
  const ::ac6::FrameStats fs = ::ac6::GetFrameStats();
  if (s_start == 0) {
    s_start = s_last = now;
    s_last_frame = fs.frame_count;
    s_target = ::ac6::ResolvePacingTargetFps();
    ac6::vk::SessionCounters(s_gpu0, s_samples0, s_busy0);
    return;
  }
  const int64_t dt = now - s_last;
  s_last = now;
  if (flying) {
    s_flight_us += dt;
    if (fs.frame_count != s_last_frame) {
      s_frames += fs.frame_count - s_last_frame;
      s_times.push_back(fs.frame_time_ms);
    }
  }
  s_last_frame = fs.frame_count;
  if (s_flight_us >= int64_t(want * 1e6)) finish(true);
  else if (now - s_start > int64_t((want + 40) * 1e6)) finish(s_flight_us >= 5000000);  // la misión cortó el vuelo
}
}  // namespace

void OnFrameBoundary() {
  const int64_t now = NowUs();
  int64_t expected = 0;
  if (g_first_frame_us.compare_exchange_strong(expected, now, std::memory_order_relaxed)) { StartHangWatchdog(); StartStallWatch(); StartFreezeWatch(); StartStallSampler(); }

  // Guion de cvars (ac6_cvar_script).
  {
    struct CvarStep { double t; std::string name, value; bool done = false; };
    static std::vector<CvarStep> steps = [] {
      std::vector<CvarStep> out;
      std::stringstream ss(REXCVAR_GET(ac6_cvar_script));
      std::string item;
      while (std::getline(ss, item, ';')) {
        const auto colon = item.find(':'), eq = item.find('=');
        if (colon == std::string::npos || eq == std::string::npos || eq < colon) continue;
        auto trim = [](std::string v) {
          v.erase(0, v.find_first_not_of(" 	"));
          v.erase(v.find_last_not_of(" 	") + 1);
          return v;
        };
        CvarStep st;
        st.t = std::strtod(trim(item.substr(0, colon)).c_str(), nullptr);
        st.name = trim(item.substr(colon + 1, eq - colon - 1));
        st.value = trim(item.substr(eq + 1));
        out.push_back(st);
      }
      return out;
    }();
    const double t = (now - g_first_frame_us.load(std::memory_order_relaxed)) / 1e6;
    for (auto& st : steps) {
      if (st.done || t < st.t) continue;
      st.done = true;
      if (st.name == "@guardar") {  // guarda como el menú F4 (prueba del guardado combinado)
        ac6::menu::SaveSettings();
        REXLOG_ERROR("AC6 autotest: {:.1f} s ajustes guardados como desde el menú F4", t);
        continue;
      }
      const bool ok = rex::cvar::SetFlagByName(st.name, st.value);
      REXLOG_ERROR("AC6 autotest: {:.1f} s cvar {} = {}{}", t, st.name, st.value,
                   ok ? "" : " (rechazado)");
    }
  }
  const uint64_t frame = g_frames.fetch_add(1, std::memory_order_relaxed) + 1;

  // Transiciones de vuelo.
  static bool s_flying = false;
  const int64_t last_flight = g_last_flight_ms.load(std::memory_order_relaxed);
  const bool flying = last_flight != 0 && now / 1000 - last_flight < 500;
  static int64_t s_flight_since_us = 0;
  if (!flying) {
    s_flight_since_us = 0;
  } else if (s_flight_since_us == 0) {
    s_flight_since_us = now;
  } else if (now - s_flight_since_us >= 3000000 && !g_has_flown.load(std::memory_order_relaxed)) {
    g_has_flown.store(true, std::memory_order_relaxed);
    REXLOG_ERROR("AC6 autotest: 3 s seguidos en vuelo: se acaban los pasos '^' del guion");
  }
  if (flying != s_flying) {
    s_flying = flying;
    g_flying.store(flying, std::memory_order_relaxed);
    REXLOG_ERROR("AC6 autotest: flight {} at frame {} ({:.1f} s)", flying ? "started" : "stopped",
                 frame, (now - g_first_frame_us.load(std::memory_order_relaxed)) / 1e6);
  }

  ac6::issues::OnFrameBoundary(
      (now - g_first_frame_us.load(std::memory_order_relaxed)) / 1e6, flying);

  Benchmark(now, flying);

  if (!REXCVAR_GET(ac6_perf_log)) return;
  // Imágenes del juego (el contador del overlay F3), no fronteras de cuadro:
  // la frontera se dispara más de una vez por imagen.
  const ::ac6::FrameStats fs = ::ac6::GetFrameStats();
  static int64_t s_window_start = 0;
  static uint64_t s_window_frames0 = 0;
  static uint64_t s_window_presents0 = 0;
  static double s_worst = 0;
  if (s_window_start == 0) {
    s_window_start = now;
    s_window_frames0 = fs.frame_count;
    s_window_presents0 = rex::graphics::GraphicsSystem::GetGuestPresentCount();
    return;
  }
  s_worst = std::max(s_worst, fs.frame_time_ms);
  const int64_t window_us =
      static_cast<int64_t>(std::max(1, REXCVAR_GET(ac6_perf_log_seconds))) * 1000000;
  if (now - s_window_start >= window_us) {
    const double secs = (now - s_window_start) / 1e6;
    const uint64_t n = fs.frame_count - s_window_frames0;
    const uint64_t presents = rex::graphics::GraphicsSystem::GetGuestPresentCount();
    // Cortes del sonido: veces que el dispositivo pidió audio y el juego no lo tenía listo.
    const auto diag = ::ac6::backend::GetDiagnosticsSnapshot();
    static uint32_t s_underruns0 = 0, s_silence0 = 0;
    const uint32_t underruns = diag.audio_underruns - std::min(diag.audio_underruns, s_underruns0);
    const uint32_t silence = diag.audio_silence_injections - std::min(diag.audio_silence_injections, s_silence0);
    s_underruns0 = diag.audio_underruns;
    s_silence0 = diag.audio_silence_injections;
    REXLOG_ERROR("AC6 perf: fps={:.2f} frames={} worst_ms={:.1f} flight={} t={:.0f}s audio_underruns={} audio_silence={}",
                 n / secs, n, s_worst, flying ? 1 : 0,
                 (now - g_first_frame_us.load(std::memory_order_relaxed)) / 1e6, underruns, silence);
    if (presents != 0) {
      REXLOG_ERROR("AC6 autotest: GPU delivery {:.2f} FPS ({} frames)",
                   (presents - s_window_presents0) / secs,
                   presents - s_window_presents0);
    }
    if (REXCVAR_GET(ac6_perf_sysmon)) {
      const ::ac6::sysmon::Snapshot m = ::ac6::sysmon::Latest();
      if (m.valid)
        REXLOG_ERROR("AC6 medidor: gpu={:.0f}% gpu_juego={:.0f}% gpu_ms={:.2f} gpu_mhz={:.0f} cpu={:.0f}% cpu_juego={:.0f}% "
                     "nucleo_max={:.0f}% vram_juego={:.2f}GB ram_juego={:.2f}GB flight={}",
                     m.gpu_load, m.gpu_load_game, m.gpu_frame_ms, m.gpu_mhz, m.cpu_load, m.cpu_load_game, m.cpu_core_max,
                     m.vram_game_gb, m.ram_game_gb, flying ? 1 : 0);
    }
    s_window_start = now;
    s_window_frames0 = fs.frame_count;
    s_window_presents0 = presents;
    s_worst = 0;
  }
}

bool PerfSysmonActive() { return REXCVAR_GET(ac6_perf_log) && REXCVAR_GET(ac6_perf_sysmon); }

void NotifyFlightStep() {
  g_last_flight_ms.store(NowUs() / 1000, std::memory_order_relaxed);
}

bool IsInFlight() {
  return g_flying.load(std::memory_order_relaxed);
}

bool PadScriptActive() {
  std::call_once(g_parse_once, ParseScript);
  return g_script_ok;
}

// --- Pasada baja de prueba (ac6_autotest_low_pass) ---------------------------------------------------------
namespace {
struct LowPassData {
  Vec3 pos{}, rows[3]{};
  std::vector<Vec3> targets;
  int64_t at_us = 0;
};
std::mutex g_low_mutex;
LowPassData g_low;

struct LowPassCommand {
  int lx = 0, ly = 0, rt = 0;
  bool fire = false, active = false;
};

// Mando del piloto de prueba: alabea hasta tener el punto de destino (objetivo + altura) sobre la cabina y tira
// hacia él; por debajo de la mitad de la altura pedida nivela y sube. Al pasar a 300 m del objetivo lo da por
// visto y busca el siguiente.
LowPassCommand LowPassControl(double secs) {
  LowPassCommand c;
  const float height = float(REXCVAR_GET(ac6_autotest_low_pass));
  LowPassData d;
  {
    std::lock_guard lock(g_low_mutex);
    if (NowUs() - g_low.at_us > 300000) return c;
    d = g_low;
  }
  if (const int cruise = REXCVAR_GET(ac6_autotest_crucero); cruise > 0) {
    // Crucero (15/12/2026): con los tirones del stick (-Autopiloto) el avión picaba desde 4400 m y, si era más
    // rápido (S/MTD), chocaba antes. Aquí cierra el lazo con la altura y la actitud reales del avión: alabeo de 60° tirando del stick
    // (viraje para quedarse en la zona y ver el avión de costado), cabeceo según el error de altura (±12°) y
    // acelerador a fondo 20 s de cada 40 (se ven el postquemador y el brillo de las rejillas, y la velocidad no se
    // dispara). Por debajo de 800 m sobre lo pedido, alas niveladas y tirar a fondo.
    constexpr float kDeg = 57.29578f;
    c.active = true;
    const float roll = std::atan2(-d.rows[0].y, d.rows[1].y);
    const float pitch = std::asin(std::clamp(-d.rows[2].y, -1.0f, 1.0f));
    const float err = float(cruise) - d.pos.y;
    const bool low = err > 800.0f;
    // Se queda en la zona de la misión: con el alabeo de 11° que salía al principio (LX=28 no alabeaba más) el
    // viraje era de decenas de km y la misión 1 se daba por perdida al salir del área (prueba-20261215-201155).
    // Ahora: viraje de 35° a la derecha y, si se aleja más de 6 km del punto donde empezó a volar, rumbo hacia él.
    static Vec3 s_home{};
    static bool s_home_set = false;
    if (!s_home_set) s_home = d.pos, s_home_set = true;
    const Vec3 fwd{-d.rows[2].x, -d.rows[2].y, -d.rows[2].z};
    const float hx = s_home.x - d.pos.x, hz = s_home.z - d.pos.z;
    // Alabear solo no gira (a 45° el círculo medía ~30 km y la misión 1 se perdía igual, prueba-20261215-201631):
    // viraje de 60° tirando del stick (-45 sobre el mando de altura).
    float bank = 60.0f / kDeg;
    if (std::hypot(hx, hz) > 6000.0f) {
      const float side = hx * d.rows[0].x + hz * d.rows[0].z, ahead = hx * fwd.x + hz * fwd.z;
      bank = std::clamp(std::atan2(side, ahead) * 3.0f, -60.0f / kDeg, 60.0f / kDeg);
    }
    if (low) bank = 0.0f;
    c.lx = std::clamp(int((bank - roll) * kDeg * 5.0f), -100, 100);
    const int pull = int(-45.0f * std::min(1.0f, std::abs(roll) / (60.0f / kDeg)));
    const float want = std::clamp(err / 1000.0f, -12.0f / kDeg, 12.0f / kDeg);
    c.ly = low ? -100 : std::clamp(int(-(want - pitch) * kDeg * 5.0f) + pull, -100, 100);
    c.rt = std::fmod(secs, 40.0) < 20.0 ? 100 : 0;
    static double s_clog = 0;
    if (secs - s_clog >= 5.0) {
      s_clog = secs;
      REXLOG_WARN("AC6 autotest: crucero, altura {:.0f} m, a {:.1f} km del inicio, cabeceo {:.0f}°, alabeo {:.0f}°, "
                  "LX={} LY={} RB={}",
                  d.pos.y, std::hypot(hx, hz) / 1000.0f, pitch * kDeg, roll * kDeg, c.lx, c.ly, c.rt ? 1 : 0);
    }
    return c;
  }
  static std::vector<Vec3> s_seen;
  static double s_log = 0;
  auto flat = [](const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.z - b.z); };
  const Vec3* best = nullptr;
  for (int pass = 0; pass < 2 && !best; ++pass) {
    float best_d = 1e30f;
    for (const Vec3& t : d.targets) {
      bool seen = false;
      for (const Vec3& v : s_seen) seen |= flat(t, v) < 60.0f;
      if (seen) continue;
      const float dist = flat(t, d.pos);
      if (dist < best_d) best_d = dist, best = &t;
    }
    if (!best) s_seen.clear();
  }
  c.active = true;
  c.rt = 100;  // RB: acelerador a fondo: despega de la pista (misión 4) y llega antes a los objetivos
  constexpr float kDeg = 57.29578f;
  const float roll = std::atan2(-d.rows[0].y, d.rows[1].y);  // ala derecha abajo, positivo
  if (!best) {
    // Sin objetivos a la vista: alas niveladas.
    const float pitch = std::asin(std::clamp(-d.rows[2].y, -1.0f, 1.0f));
    c.lx = std::clamp(int(-roll * kDeg * 2.0f), -100, 100);
    // Morro 5° arriba por debajo de 2500 m y horizontal por encima (antes, sin tocar el stick, perdía altura en
    // el viraje y en la misión 4 acabó contra el suelo).
    const float want = d.pos.y < 2500.0f ? 5.0f / kDeg : 0.0f;
    c.ly = std::clamp(int(-(want - pitch) * kDeg * 5.0f), -100, 100);
    if (secs - s_log >= 5.0) {
      s_log = secs;
      REXLOG_WARN("AC6 autotest: pasada baja sin objetivos, altura {:.0f} m, LX={} LY={}", d.pos.y, c.lx, c.ly);
    }
    return c;
  }
  if (flat(*best, d.pos) < 300.0f) s_seen.push_back(*best);
  const Vec3 aim{best->x, best->y + height, best->z};
  const Vec3 v{aim.x - d.pos.x, aim.y - d.pos.y, aim.z - d.pos.z};
  auto dot = [](const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
  const Vec3 fwd{-d.rows[2].x, -d.rows[2].y, -d.rows[2].z};
  const float x = dot(v, d.rows[0]), y = dot(v, d.rows[1]), z = dot(v, fwd);
  const float off = std::atan2(std::hypot(x, y), z);        // ángulo del destino respecto del morro
  const float above = d.pos.y - best->y;
  // Rumbo con alabeo de 60° como mucho y altura con subida o picado de 15° como mucho: antes giraba boca abajo y
  // picaba hacia el destino, y en la misión 4 se estrelló contra una montaña (15/12/2026).
  const float pitch = std::asin(std::clamp(fwd.y, -1.0f, 1.0f));
  const float hx = v.x * d.rows[0].x + v.z * d.rows[0].z, hz = v.x * fwd.x + v.z * fwd.z;
  const float heading_err = std::atan2(hx, hz);             // positivo: el destino queda a la derecha
  const float bank = std::clamp(heading_err * 2.0f, -60.0f / kDeg, 60.0f / kDeg);
  c.lx = std::clamp(int((bank - roll) * kDeg * 2.0f), -100, 100);
  const float want_pitch = std::clamp((aim.y - d.pos.y) / 1500.0f, -15.0f / kDeg, 15.0f / kDeg);
  c.ly = std::clamp(int(-(want_pitch - pitch) * kDeg * 5.0f - std::abs(roll) * kDeg * 0.4f), -100, 100);
  if (above < 0.5f * height) c.ly = -100;                   // muy bajo: tirar
  const float to_target = std::sqrt(dot(v, v));
  c.fire = z > 0 && off < 12.0f / kDeg && to_target < 3000.0f && std::fmod(secs, 1.5) < 0.2;
  if (secs - s_log >= 5.0) {
    s_log = secs;
    REXLOG_WARN("AC6 autotest: pasada baja, {} objetivos, destino a {:.0f} m (horizontal {:.0f}), altura sobre él "
                "{:.0f} m, desvío {:.0f}°, LX={} LY={}",
                d.targets.size(), to_target, flat(*best, d.pos), above, off * kDeg, c.lx, c.ly);
  }
  return c;
}
}  // namespace

bool LowPassActive() {
  return (REXCVAR_GET(ac6_autotest_low_pass) > 0 || REXCVAR_GET(ac6_autotest_crucero) > 0) &&
         g_flying.load(std::memory_order_relaxed);
}

void LowPassTargets(const Vec3& pos, const Vec3 rows[3], const Vec3* targets, uint32_t count) {
  std::lock_guard lock(g_low_mutex);
  g_low.pos = pos;
  for (int i = 0; i < 3; ++i) g_low.rows[i] = rows[i];
  g_low.targets.assign(targets, targets + count);
  g_low.at_us = NowUs();
}

void ApplyPadScript(uint8_t* base, uint32_t state_ptr, uint32_t& ret) {
  if (!PadScriptActive() || state_ptr == 0) return;
  // Con guion, el juego solo ve el mando propio de la prueba: el estado del mando físico (si hay uno conectado)
  // se descarta y se parte de un mando neutro; el número de paquete solo cambia cuando cambia el guion.
  for (uint32_t i = 0; i < 16; ++i) *(base + state_ptr + i) = 0;
  ret = 0;

  // El reloj del guion empieza cuando el juego ya entrega cuadros seguidos (un arranque lento por disco
  // o CPU ocupados no lo desfasa) y se para durante los parones de más de 0,25 s.
  const int64_t first = g_first_frame_us.load(std::memory_order_relaxed);
  if (first == 0) return;
  static int64_t s_last_us = 0, s_run_us = -1000000;
  static uint64_t s_presents = 0;
  static int64_t s_present_us = 0;
  const int64_t now_us = NowUs();
  const uint64_t presents = rex::graphics::GraphicsSystem::GetGuestPresentCount();
  if (presents != s_presents) s_presents = presents, s_present_us = now_us;
  if (s_last_us && presents >= 10 && now_us - s_present_us < 250000) s_run_us += std::min<int64_t>(now_us - s_last_us, 250000);
  s_last_us = now_us;
  if (presents < 10) return;
  if (s_run_us < 0) s_run_us = 0;
  const double secs = 1.0 + s_run_us / 1e6;
  const double frames = static_cast<double>(g_frames.load(std::memory_order_relaxed));

  uint16_t buttons = 0;
  int lt = -1, rt = -1;
  int axis[4] = {0, 0, 0, 0};
  bool axis_set[4] = {false, false, false, false};
  const int flying = g_flying.load(std::memory_order_relaxed) ? 1 : 0;
  // Pantalla actual del menú y cuándo entró (pasos '@').
  static uint32_t s_screen = 0;
  static double s_screen_since = 0;
  static std::unordered_map<uint32_t, double> s_screen_first;
  if (const uint32_t now_screen = ac6::CurrentScreenId(); now_screen != s_screen) {
    s_screen = now_screen;
    s_screen_since = secs;
    s_screen_first.emplace(now_screen, secs);
  }
  static double s_flown_at = -1;  // segundo del despegue (pasos '+')
  if (s_flown_at < 0 && g_has_flown.load(std::memory_order_relaxed)) s_flown_at = std::max(0.0, secs - 3.0);
  for (const Step& st : g_steps) {
    if (st.when_flying == 2) {
      if (flying || g_has_flown.load(std::memory_order_relaxed)) continue;
    } else if (st.when_flying >= 0 && st.when_flying != flying) {
      continue;
    }
    double at = secs;
    if (st.from_flight) {
      if (s_flown_at < 0) continue;
      at = secs - s_flown_at;
    } else if (st.screen) {
      if (st.since_first) {
        const auto it = s_screen_first.find(st.screen);
        if (it == s_screen_first.end()) continue;
        at = secs - it->second;
      } else {
        if (s_screen != st.screen) continue;
        at = secs - s_screen_since;
      }
    }
    if (!StepHeld(st, frames, at)) continue;
    buttons |= st.action.buttons;
    if (st.action.lt) lt = std::max(lt, int(st.action.lt));
    if (st.action.rt) rt = std::max(rt, int(st.action.rt));
    for (int i = 0; i < 4; ++i) {
      if (st.action.axis_set[i]) {
        axis[i] = st.action.axis[i];
        axis_set[i] = true;
      }
    }
  }
  // ac6_pad_hangar: en la elección de avión (pantalla 8206341C) el guion espera 1,5 s, mueve el cursor y sigue
  // 1 s después; los botones del guion no llegan al juego mientras tanto.
  // Con el cursor ya en el avión (0 pasos, F-15E) también vale para elegir pintura (ac6_pad_hangar_paint, 15/12).
  if (const int moves = REXCVAR_GET(ac6_pad_hangar);
      moves != 0 || REXCVAR_GET(ac6_pad_hangar_paint) > 0 || REXCVAR_GET(ac6_pad_hangar_description)) {
    static double s_hangar_at = -1;
    if (s_hangar_at < 0 && ac6::CurrentScreenId() == 0x8206341Cu) {
      s_hangar_at = secs;
      REXLOG_ERROR("AC6 autotest: hangar a los {:.1f}s, cursor {:+d}", secs, moves);
    }
    const int n = moves < 0 ? -moves : moves;
    const double paint = 4.0 * std::max(0, REXCVAR_GET(ac6_pad_hangar_paint));
    const double desc = (REXCVAR_GET(ac6_pad_hangar_description) ? 7.0 : 0.0) + paint;
    const double each = std::max(0, REXCVAR_GET(ac6_pad_hangar_weapons));
    // ac6_pad_hangar_second: tras recorrer las especiales confirma la resaltada (primera del Harrier), mueve el cursor
    // N casillas (negativo, a la izquierda) y confirma la segunda.
    const int second = REXCVAR_GET(ac6_pad_hangar_second);
    const int ns = second < 0 ? -second : second;
    const double pick2 = each > 0 && second != 0 ? 3.5 + 0.5 * ns : 0.0;
    const double show = each > 0 ? 6.0 + 3 * each + pick2 : 0.0;  // 6 s: confirmar el avión y su cambio de cámara
    if (s_hangar_at >= 0 && secs < s_hangar_at + 2.5 + 0.5 * n + desc + show) {
      buttons = 0;
      const double t = secs - s_hangar_at - 1.5;
      if (t >= 0 && t < 0.5 * n && std::fmod(t, 0.5) < 0.2) buttons = moves < 0 ? 0x0001 : 0x0002;
      // Y abre la descripción y, 6 s después, la cierra.
      const double ty = t - 0.5 * n - 0.5 - paint;
      if (desc > paint && ((ty >= 0 && ty < 0.2) || (ty >= 6 && ty < 6.2))) buttons = 0x8000;
      const double tp = t - 0.5 * n - 0.5;
      if (tp >= 0 && tp < paint && std::fmod(tp, 4.0) < 0.2) buttons = 0x0008;
      // Armas especiales: A pasa a su elección y la cruceta a la derecha recorre las tres.
      const double tw = t - 0.5 * n - 0.5 - desc - 3.0;
      if (show > 0 && tw >= 0 && tw < 0.2) buttons = 0x1000;
      for (int k = 1; k <= 3 && show > 0; ++k)
        if (tw >= 2.0 + k * each && tw < 2.2 + k * each) buttons = 0x0008;
      const double t2 = tw - 3.0 - 3 * each;
      if (pick2 > 0 && t2 >= 0 && t2 < 0.2) buttons = 0x1000;
      if (pick2 > 0 && t2 >= 1.5 && t2 < 1.5 + 0.5 * ns && std::fmod(t2 - 1.5, 0.5) < 0.2)
        buttons = second < 0 ? 0x0004 : 0x0008;
      if (pick2 > 0 && t2 >= 2.0 + 0.5 * ns && t2 < 2.2 + 0.5 * ns) buttons = 0x1000;
    }
  }
  // ac6_pad_hangar_wingman: lo mismo en la elección del avión del compañero (segunda entrada a la pantalla).
  if (const int moves = REXCVAR_GET(ac6_pad_hangar_wingman); moves != 0) {
    static double s_wing_at = -1;
    if (s_wing_at < 0 && ac6::CurrentScreenId() == 0x8206341Cu && ac6::aircraft16::HangarPlayer() == 1) {
      s_wing_at = secs;
      REXLOG_ERROR("AC6 autotest: compañero a los {:.1f}s, cursor {:+d}", secs, moves);
    }
    const int n = moves < 0 ? -moves : moves;
    if (s_wing_at >= 0 && secs < s_wing_at + 2.5 + 0.5 * n) {
      buttons = 0;
      const double t = secs - s_wing_at - 1.5;
      if (t >= 0 && t < 0.5 * n && std::fmod(t, 0.5) < 0.2) buttons = moves < 0 ? 0x0001 : 0x0002;
    }
  }
  // Pasada baja de prueba: manda en el stick izquierdo y los misiles (B); sin piloto automático del guion.
  if (flying && (REXCVAR_GET(ac6_autotest_low_pass) > 0 || REXCVAR_GET(ac6_autotest_crucero) > 0)) {
    const LowPassCommand c = LowPassControl(secs);
    if (c.active) {
      buttons &= ~uint16_t(0x0300 | 0x3000);
      if (c.fire) buttons |= 0x3000;  // A y B: cañón y misil
      axis[0] = c.lx, axis[1] = c.ly;
      axis_set[0] = axis_set[1] = true;
      if (c.rt) buttons |= 0x0200;  // RB: acelerar (en AC6 los gatillos son el timón)
    }
  }
  // Un paquete distinto cada vez que cambia el estado, como un mando real.
  static uint32_t s_last_sig = 0, s_packet_bump = 0;
  const uint32_t sig = buttons ^ (uint32_t(lt + 1) << 16) ^ (uint32_t(rt + 1) << 24) ^
                       (axis[0] * 7) ^ (axis[1] * 131) ^ (axis[2] * 1031) ^ (axis[3] * 8191);
  if (sig != s_last_sig) {
    s_last_sig = sig;
    ++s_packet_bump;
    // Cada cambio del guion queda en el registro (p. ej. autopiloto = botones 0x0300).
    static int s_lines = 0;
    if (s_lines < 400) {
      ++s_lines;
      REXLOG_ERROR("AC6 autotest: mando botones=0x{:04X} LT={} RT={} LX={} LY={} vuelo={} t={:.1f}s",
                   buttons, std::max(lt, 0), std::max(rt, 0), axis[0], axis[1], flying, secs);
    }
  }
  const uint32_t packet = rex::memory::load_and_swap<uint32_t>(base + state_ptr);
  rex::memory::store_and_swap<uint32_t>(base + state_ptr, packet + s_packet_bump);

  const uint16_t cur = rex::memory::load_and_swap<uint16_t>(base + state_ptr + 4);
  rex::memory::store_and_swap<uint16_t>(base + state_ptr + 4, static_cast<uint16_t>(cur | buttons));
  if (lt >= 0) *(base + state_ptr + 6) = static_cast<uint8_t>(lt * 255 / 100);
  if (rt >= 0) *(base + state_ptr + 7) = static_cast<uint8_t>(rt * 255 / 100);
  for (int i = 0; i < 4; ++i) {
    if (!axis_set[i]) continue;
    // XInput: Y positivo = arriba.
    const int v = std::clamp(axis[i] * 32767 / 100, -32767, 32767);
    rex::memory::store_and_swap<int16_t>(base + state_ptr + 8 + 2 * i, static_cast<int16_t>(v));
  }
}

namespace {

// BMP de 24 bits, reducido por un factor entero hasta <= 960 px de ancho.
bool WriteBmp(const std::filesystem::path& path, const rex::ui::RawImage& img) {
  uint32_t f = 1;
  while (!REXCVAR_GET(ac6_screenshot_full) && img.width / f > 960) ++f;
  const uint32_t w = img.width / f, h = img.height / f;
  if (!w || !h) return false;
  const uint32_t row = (w * 3 + 3) & ~3u;
  const uint32_t size = 54 + row * h;
  std::vector<uint8_t> out(size, 0);
  auto put32 = [&](size_t o, uint32_t v) {
    for (int i = 0; i < 4; ++i) out[o + i] = uint8_t(v >> (8 * i));
  };
  out[0] = 'B'; out[1] = 'M';
  put32(2, size); put32(10, 54); put32(14, 40); put32(18, w); put32(22, h);
  out[26] = 1; out[28] = 24; put32(34, row * h);
  for (uint32_t y = 0; y < h; ++y) {
    const uint8_t* src = img.data.data() + size_t(y * f) * img.stride;
    uint8_t* dst = out.data() + 54 + size_t(h - 1 - y) * row;  // BMP va de abajo arriba
    for (uint32_t x = 0; x < w; ++x) {
      const uint8_t* p = src + size_t(x * f) * 4;  // R G B X
      dst[x * 3 + 0] = p[2];
      dst[x * 3 + 1] = p[1];
      dst[x * 3 + 2] = p[0];
    }
  }
  FILE* fp = std::fopen(path.string().c_str(), "wb");
  if (!fp) return false;
  std::fwrite(out.data(), 1, out.size(), fp);
  std::fclose(fp);
  return true;
}

std::jthread g_screenshot_thread;

}  // namespace

double GameSeconds() {
  const int64_t first = g_first_frame_us.load(std::memory_order_relaxed);
  return first ? (NowUs() - first) / 1e6 : -1.0;
}

bool FlyingForCaptures() { return g_flying.load(std::memory_order_relaxed); }

namespace {
void StartBurstThread(rex::ui::Presenter* presenter);
void StartBrightnessThread(rex::ui::Presenter* presenter);
void StartFrameDumpThread();
}
void StartScreenshotThread(rex::ui::Presenter* presenter) {
  StartBurstThread(presenter);
  StartBrightnessThread(presenter);
  StartFrameDumpThread();
  const std::string dir = REXCVAR_GET(ac6_screenshot_dir);
  const double seconds = REXCVAR_GET(ac6_screenshot_seconds);
  if (dir.empty() || !presenter || seconds <= 0) return;
  const double every = std::max(1.0, seconds);
  g_screenshot_thread = std::jthread([presenter, dir, every](std::stop_token stop) {
    const std::filesystem::path root = std::filesystem::u8path(dir);
    std::error_code ec;
    std::filesystem::create_directories(root, ec);
    std::mutex mutex;
    std::condition_variable_any wake;
    std::unique_lock lock(mutex);
    while (!stop.stop_requested()) {
      wake.wait_for(lock, stop, std::chrono::duration<double>(every), [] { return false; });
      if (stop.stop_requested()) break;
      const int64_t first = g_first_frame_us.load(std::memory_order_relaxed);
      if (first == 0) continue;
      const double t = (NowUs() - first) / 1e6;
      rex::ui::RawImage img;
      if (!presenter->CaptureGuestOutput(img)) continue;
      char name[64];
      std::snprintf(name, sizeof(name), "t%05.0fs%s.bmp", t,
                    g_flying.load(std::memory_order_relaxed) ? "-vuelo" : "");
      if (IsInFlight()) {
        ac6::ammo::DrawAircraftBars([&](float left, float top, float right, float bottom, uint32_t rgb) {
          for (uint32_t y = uint32_t(top * img.height); y < uint32_t(bottom * img.height); ++y) {
            for (uint32_t x = uint32_t(left * img.width); x < uint32_t(right * img.width); ++x) {
              auto* pixel = img.data.data() + size_t(y) * img.stride + size_t(x) * 4;
              pixel[0] = uint8_t(rgb >> 16);
              pixel[1] = uint8_t(rgb >> 8);
              pixel[2] = uint8_t(rgb);
            }
          }
        });
      }
      WriteBmp(root / name, img);
    }
  });
  REXLOG_ERROR("AC6 autotest: capturas cada {:.0f} s en {}", every, dir);
}

namespace {
std::jthread g_burst_thread;
std::jthread g_brightness_thread;
std::jthread g_frame_dump_thread;

// Cada cuadro presentado (toma del grabador de video, sin pérdida) reducido a 160x90 en gris: para medir
// si una escena avanza a 60 o a 30 cuadros por segundo. Registro: i64 µs + 160*90 bytes.
void StartFrameDumpThread() {
  const std::string file = REXCVAR_GET(ac6_frame_dump);
  double from = 0, to = 0;
  if (file.empty() || std::sscanf(REXCVAR_GET(ac6_frame_dump_range).c_str(), "%lf-%lf", &from, &to) != 2 || to <= from)
    return;
  g_frame_dump_thread = std::jthread([file, from, to](std::stop_token stop) {
    while (!stop.stop_requested() && GameSeconds() < from) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    if (stop.stop_requested()) return;
    FILE* out = std::fopen(file.c_str(), "wb");
    if (!out) return;
    namespace tap = rex::ui::ac6_tap;
    tap::Reset();
    tap::enabled = true;
    constexpr uint32_t W = 160, H = 90, S = 6;  // S x S muestras por celda
    std::vector<uint8_t> row(W * H);
    uint64_t frames = 0;
    while (!stop.stop_requested() && GameSeconds() < to) {
      tap::Frame f;
      if (!tap::Next(f, 100)) continue;
      for (uint32_t cy = 0; cy < H; ++cy) {
        for (uint32_t cx = 0; cx < W; ++cx) {
          uint32_t sum = 0;
          for (uint32_t sy = 0; sy < S; ++sy) {
            const uint32_t y = (cy * S + sy) * f.height / (H * S);
            const uint8_t* line = f.pixels + size_t(y) * f.pitch;
            for (uint32_t sx = 0; sx < S; ++sx) {
              const uint32_t p = tap::Pixel10(f, line, (cx * S + sx) * f.width / (W * S));
              sum += (2 * (p & 0x3FF) + 5 * ((p >> 10) & 0x3FF) + ((p >> 20) & 0x3FF)) >> 3;
            }
          }
          row[cy * W + cx] = uint8_t(sum / (S * S) >> 2);
        }
      }
      const int64_t t = f.time_us;
      tap::Release(f.slot);
      std::fwrite(&t, 8, 1, out);
      std::fwrite(row.data(), 1, row.size(), out);
      ++frames;
    }
    tap::enabled = false;
    REXLOG_ERROR("AC6 volcado de cuadros: {} cuadros, {} descartados, en {}", frames, tap::Dropped(), file);
    tap::Reset();
    std::fclose(out);
  });
}
void StartBrightnessThread(rex::ui::Presenter* presenter) {
  const std::string file = REXCVAR_GET(ac6_brightness_log);
  if (file.empty() || !presenter) return;
  g_brightness_thread = std::jthread([presenter, file](std::stop_token stop) {
    FILE* out = _wfopen(std::filesystem::u8path(file).c_str(), L"wb");
    if (!out) return;
    while (!stop.stop_requested()) {
      rex::ui::RawImage img;
      const double t = GameSeconds();
      if (t < 0 || !presenter->CaptureGuestOutput(img)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        continue;
      }
      uint64_t sum[32] = {}, count[32] = {};
      for (uint32_t y = 2; y < img.height; y += 6)
        for (uint32_t x = 2; x < img.width; x += 6) {
          const uint8_t* p = img.data.data() + size_t(y) * img.stride + size_t(x) * 4;
          const uint32_t cell = y * 4 / img.height * 8 + x * 8 / img.width;
          sum[cell] += p[0] * 54 + p[1] * 183 + p[2] * 19;
          ++count[cell];
        }
      std::fprintf(out, "%.3f,%d", t, int(g_flying.load(std::memory_order_relaxed)));
      for (int i = 0; i < 32; ++i) std::fprintf(out, ",%.2f", count[i] ? double(sum[i]) / count[i] / 256.0 : 0.0);
      std::fprintf(out, "\n");
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    std::fclose(out);
  });
}
void StartBurstThread(rex::ui::Presenter* presenter) {
  const std::string dir = REXCVAR_GET(ac6_screenshot_dir), spec = REXCVAR_GET(ac6_screenshot_burst);
  if (dir.empty() || spec.empty() || !presenter) return;
  std::vector<std::pair<double, double>> ranges;
  for (size_t at = 0; at < spec.size();) {
    const size_t end = std::min(spec.find(',', at), spec.size());
    double from = 0, to = 0;
    if (std::sscanf(spec.substr(at, end - at).c_str(), "%lf-%lf", &from, &to) == 2) ranges.push_back({from, to});
    at = end + 1;
  }
  g_burst_thread = std::jthread([presenter, dir, ranges](std::stop_token stop) {
    const std::filesystem::path root = std::filesystem::u8path(dir);
    std::error_code ec;
    std::filesystem::create_directories(root, ec);
    for (const auto& [from, to] : ranges) {
      std::vector<std::pair<double, rex::ui::RawImage>> shots;
      while (!stop.stop_requested()) {
        const double t = GameSeconds();
        if (t >= to) break;
        if (t < from) {
          std::this_thread::sleep_for(std::chrono::milliseconds(20));
          continue;
        }
        rex::ui::RawImage img;
        if (shots.size() < 100 && presenter->CaptureGuestOutput(img)) shots.emplace_back(t, std::move(img));
        std::this_thread::sleep_for(std::chrono::milliseconds(14));
      }
      for (const auto& [t, img] : shots) {
        char name[64];
        std::snprintf(name, sizeof(name), "r%08.3f.bmp", t);
        WriteBmp(root / name, img);
      }
      if (stop.stop_requested()) return;
    }
  });
}
}  // namespace

void StopScreenshotThread() {
  g_burst_thread = std::jthread{};
  g_frame_dump_thread = std::jthread{};
  g_brightness_thread = std::jthread{};
  g_screenshot_thread = std::jthread{};
}

void StartHiddenWindowWatcher() {
#if defined(_WIN32)
  if (!REXCVAR_GET(hidden)) return;
  REXLOG_ERROR("AC6 autotest: ventana oculta (--hidden)");
  std::thread([] {
    const DWORD pid = GetCurrentProcessId();
    for (int i = 0;; ++i) {
      EnumWindows(
          [](HWND hwnd, LPARAM lp) -> BOOL {
            DWORD owner = 0;
            GetWindowThreadProcessId(hwnd, &owner);
            if (owner == static_cast<DWORD>(lp) && IsWindowVisible(hwnd)) {
              ShowWindow(hwnd, SW_HIDE);
            }
            return TRUE;
          },
          static_cast<LPARAM>(pid));
      // Rápido al principio (la ventana se abre durante el arranque), luego cada 0,5 s.
      std::this_thread::sleep_for(std::chrono::milliseconds(i < 1500 ? 10 : 500));
    }
  }).detach();
#endif
}

namespace {

#if defined(_WIN32)
// Pila de cada hilo del proceso, para los cuelgues de las pruebas (no hay depurador en esta PC). Cada hilo se
// suspende solo mientras se recorre su pila (direcciones en un arreglo fijo, sin reservar memoria); los nombres
// se buscan después con dbghelp, cargado en tiempo de ejecución (usa el pdb de la compilación).
void DumpAllThreadStacks(double stalled_seconds) {
  struct Stack {
    DWORD tid = 0;
    int n = 0;
    DWORD64 pc[40] = {};
    std::string name;
  };
  std::vector<Stack> stacks;
  stacks.reserve(512);
  const DWORD self = GetCurrentThreadId(), pid = GetCurrentProcessId();
  using GetDescFn = HRESULT(WINAPI*)(HANDLE, PWSTR*);
  const auto get_desc = reinterpret_cast<GetDescFn>(
      reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetThreadDescription")));
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  if (snap == INVALID_HANDLE_VALUE) return;
  THREADENTRY32 te{};
  te.dwSize = sizeof(te);
  for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
    if (te.th32OwnerProcessID != pid || te.th32ThreadID == self) continue;
    if (stacks.size() == stacks.capacity()) break;
    HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION, FALSE,
                          te.th32ThreadID);
    if (!h) continue;
    stacks.emplace_back();
    Stack& st = stacks.back();
    st.tid = te.th32ThreadID;
    if (SuspendThread(h) != DWORD(-1)) {
      CONTEXT ctx{};
      ctx.ContextFlags = CONTEXT_FULL;
      if (GetThreadContext(h, &ctx)) {
        while (st.n < 40 && ctx.Rip && ctx.Rsp) {
          st.pc[st.n++] = ctx.Rip;
          DWORD64 image = 0;
          PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(ctx.Rip, &image, nullptr);
          if (!fn) {  // función hoja: la dirección de vuelta está en la cima de la pila
            ctx.Rip = *reinterpret_cast<DWORD64*>(ctx.Rsp);
            ctx.Rsp += 8;
            continue;
          }
          void* handler_data = nullptr;
          DWORD64 frame = 0;
          RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, ctx.Rip, fn, &ctx, &handler_data, &frame, nullptr);
        }
      }
      ResumeThread(h);
    }
    if (get_desc) {
      PWSTR desc = nullptr;
      if (SUCCEEDED(get_desc(h, &desc)) && desc) {
        for (const wchar_t* c = desc; *c; ++c) st.name += *c < 128 ? char(*c) : '?';
        LocalFree(desc);
      }
    }
    CloseHandle(h);
  }
  CloseHandle(snap);

  using SymSetOptionsFn = DWORD(WINAPI*)(DWORD);
  using SymInitializeFn = BOOL(WINAPI*)(HANDLE, PCSTR, BOOL);
  using SymFromAddrFn = BOOL(WINAPI*)(HANDLE, DWORD64, PDWORD64, PSYMBOL_INFO);
  using SymGetLineFn = BOOL(WINAPI*)(HANDLE, DWORD64, PDWORD, PIMAGEHLP_LINE64);
  static HMODULE dbghelp = LoadLibraryW(L"dbghelp.dll");
  auto proc = [](const char* name) {
    return dbghelp ? reinterpret_cast<void*>(GetProcAddress(dbghelp, name)) : nullptr;
  };
  const auto sym_options = reinterpret_cast<SymSetOptionsFn>(proc("SymSetOptions"));
  const auto sym_init = reinterpret_cast<SymInitializeFn>(proc("SymInitialize"));
  const auto sym_from_addr = reinterpret_cast<SymFromAddrFn>(proc("SymFromAddr"));
  const auto sym_line = reinterpret_cast<SymGetLineFn>(proc("SymGetLineFromAddr64"));
  const HANDLE process = GetCurrentProcess();
  static bool s_sym_ready = false;
  if (!s_sym_ready && sym_options && sym_init) {
    sym_options(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
    s_sym_ready = sym_init(process, nullptr, TRUE) != FALSE;
  }

  REXLOG_ERROR("AC6 cuelgue: {:.2f} s sin presentar cuadros; pilas de {} hilos", stalled_seconds, stacks.size());
  alignas(SYMBOL_INFO) char sym_buf[sizeof(SYMBOL_INFO) + 512];
  for (const Stack& st : stacks) {
    REXLOG_ERROR("AC6 cuelgue: hilo {} '{}' ({} marcos)", st.tid, st.name, st.n);
    for (int i = 0; i < st.n; ++i) {
      std::string where;
      HMODULE mod = nullptr;
      if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                             reinterpret_cast<LPCWSTR>(st.pc[i]), &mod) && mod) {
        char path[MAX_PATH] = "";
        GetModuleFileNameA(mod, path, MAX_PATH);
        const char* base = std::strrchr(path, '\\');
        char off[32];
        std::snprintf(off, sizeof(off), "+0x%llx",
                      static_cast<unsigned long long>(st.pc[i] - reinterpret_cast<DWORD64>(mod)));
        where = std::string(base ? base + 1 : path) + off;
      }
      if (s_sym_ready && sym_from_addr) {
        auto* sym = reinterpret_cast<PSYMBOL_INFO>(sym_buf);
        std::memset(sym_buf, 0, sizeof(sym_buf));
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 511;
        DWORD64 disp = 0;
        if (sym_from_addr(process, st.pc[i], &disp, sym)) {
          where += std::string(" ") + sym->Name;
          IMAGEHLP_LINE64 line{};
          line.SizeOfStruct = sizeof(line);
          DWORD line_disp = 0;
          if (sym_line && sym_line(process, st.pc[i], &line_disp, &line) && line.FileName) {
            const char* file = std::strrchr(line.FileName, '\\');
            where += std::string(" (") + (file ? file + 1 : line.FileName) + ":" + std::to_string(line.LineNumber) + ")";
          }
        }
      }
      REXLOG_ERROR("AC6 cuelgue:   #{} {:016x} {}", i, st.pc[i], where);
    }
  }
  REXLOG_ERROR("AC6 cuelgue: fin de las pilas");
}

// Pila de un hilo (suspendido solo mientras se recorre).
int WalkThreadStack(HANDLE h, DWORD64* pc, int max) {
  int n = 0;
  if (SuspendThread(h) == DWORD(-1)) return 0;
  CONTEXT ctx{};
  ctx.ContextFlags = CONTEXT_FULL;
  if (GetThreadContext(h, &ctx)) {
    while (n < max && ctx.Rip && ctx.Rsp) {
      pc[n++] = ctx.Rip;
      DWORD64 image = 0;
      PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(ctx.Rip, &image, nullptr);
      if (!fn) {
        ctx.Rip = *reinterpret_cast<DWORD64*>(ctx.Rsp);
        ctx.Rsp += 8;
        continue;
      }
      void* handler_data = nullptr;
      DWORD64 frame = 0;
      RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, ctx.Rip, fn, &ctx, &handler_data, &frame, nullptr);
    }
  }
  ResumeThread(h);
  return n;
}

std::string SymbolizeAddress(DWORD64 a) {
  using SymSetOptionsFn = DWORD(WINAPI*)(DWORD);
  using SymInitializeFn = BOOL(WINAPI*)(HANDLE, PCSTR, BOOL);
  using SymFromAddrFn = BOOL(WINAPI*)(HANDLE, DWORD64, PDWORD64, PSYMBOL_INFO);
  using SymGetLineFn = BOOL(WINAPI*)(HANDLE, DWORD64, PDWORD, PIMAGEHLP_LINE64);
  static HMODULE dbghelp = LoadLibraryW(L"dbghelp.dll");
  auto proc = [](const char* name) {
    return dbghelp ? reinterpret_cast<void*>(GetProcAddress(dbghelp, name)) : nullptr;
  };
  static const auto sym_from_addr = reinterpret_cast<SymFromAddrFn>(proc("SymFromAddr"));
  static const auto sym_line = reinterpret_cast<SymGetLineFn>(proc("SymGetLineFromAddr64"));
  static const bool ready = [&] {
    const auto o = reinterpret_cast<SymSetOptionsFn>(proc("SymSetOptions"));
    const auto i = reinterpret_cast<SymInitializeFn>(proc("SymInitialize"));
    if (!o || !i) return false;
    o(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
    return i(GetCurrentProcess(), nullptr, TRUE) != FALSE;
  }();
  std::string where;
  HMODULE mod = nullptr;
  if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         reinterpret_cast<LPCWSTR>(a), &mod) && mod) {
    char path[MAX_PATH] = "";
    GetModuleFileNameA(mod, path, MAX_PATH);
    const char* base = std::strrchr(path, '\\');
    where = base ? base + 1 : path;
  }
  if (ready && sym_from_addr) {
    alignas(SYMBOL_INFO) char buf[sizeof(SYMBOL_INFO) + 512] = {};
    auto* sym = reinterpret_cast<PSYMBOL_INFO>(buf);
    sym->SizeOfStruct = sizeof(SYMBOL_INFO);
    sym->MaxNameLen = 511;
    DWORD64 disp = 0;
    if (sym_from_addr(GetCurrentProcess(), a, &disp, sym)) {
      where += std::string(" ") + sym->Name;
      IMAGEHLP_LINE64 line{};
      line.SizeOfStruct = sizeof(line);
      DWORD ld = 0;
      if (sym_line && sym_line(GetCurrentProcess(), a, &ld, &line) && line.FileName) {
        const char* file = std::strrchr(line.FileName, '\\');
        where += std::string(" (") + (file ? file + 1 : line.FileName) + ":" + std::to_string(line.LineNumber) + ")";
      }
    }
  }
  return where;
}
#endif

// Cierre lento: el primer paso arranca un vigilante; si a los 6 s no se ha llegado al final, vuelca las pilas.
}  // namespace
void ShutdownStep(const char* step) {
  static std::atomic<bool> s_started{false};
  static std::atomic<bool> s_done{false};
  static std::atomic<const char*> s_step{""};
  // Desde «renderer Vulkan» la sesión, las partidas y el vídeo ya están cerrados: si el cierre se bloquea ahí
  // (un hilo del juego terminado a la fuerza con un candado tomado), se termina el proceso en vez de dejar
  // Garuda.exe colgado sin ventana.
  static std::atomic<bool> s_can_force{false};
  REXLOG_WARN("AC6 cierre: {}", step);
  s_step.store(step, std::memory_order_relaxed);
  if (std::strcmp(step, "renderer Vulkan") == 0) s_can_force.store(true);
  if (std::strcmp(step, "fin") == 0) { s_done.store(true); return; }
  if (s_started.exchange(true)) return;
  std::thread([] {
    const auto t0 = std::chrono::steady_clock::now();
    while (!s_done.load()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      if (secs >= 6.0) {
        REXLOG_ERROR("AC6 cierre: {:.1f} s y sigue en «{}»", secs, s_step.load());
#if defined(_WIN32)
        DumpAllThreadStacks(secs);
        if (s_can_force.load()) {
          REXLOG_ERROR("AC6 cierre: bloqueado en «{}»; se termina el proceso", s_step.load());
          std::this_thread::sleep_for(std::chrono::milliseconds(200));
          TerminateProcess(GetCurrentProcess(), 0);
        }
#endif
        return;
      }
    }
  }).detach();
}
namespace {

// Vigilante de cuelgues de las pruebas (solo con guion de mando): si en ac6_hang_dump_seconds no se presenta
// ningún cuadro, vuelca las pilas una vez; vuelve a vigilar cuando el juego presenta de nuevo.
void StartStallWatch() {
#if defined(_WIN32)
  const int limit_ms = REXCVAR_GET(ac6_stall_dump_ms);
  if (limit_ms <= 0) return;
  std::thread([limit_ms] {
    uint64_t last_presents = rex::graphics::GraphicsSystem::GetGuestPresentCount();
    int64_t last_change = NowUs();
    bool dumped = false;
    int dumps = 0;
    while (dumps < 8) {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
      const uint64_t presents = rex::graphics::GraphicsSystem::GetGuestPresentCount();
      const int64_t now = NowUs();
      if (presents != last_presents) {
        last_presents = presents, last_change = now, dumped = false;
        continue;
      }
      if (!dumped && (IsInFlight() || REXCVAR_GET(ac6_stall_dump_anywhere)) && now - last_change >= int64_t(limit_ms) * 1000) {
        dumped = true;
        ++dumps;
        DumpAllThreadStacks((now - last_change) / 1e6);
      }
    }
  }).detach();
#endif
}

// Muestreo del hilo principal durante los parones de vuelo: qué hace mientras no presenta.
void StartStallSampler() {
#if defined(_WIN32)
  const int limit_ms = REXCVAR_GET(ac6_stall_sample_ms);
  if (limit_ms <= 0) return;
  std::thread([limit_ms] {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    HANDLE main = nullptr;
    using GetDescFn = HRESULT(WINAPI*)(HANDLE, PWSTR*);
    const auto get_desc = reinterpret_cast<GetDescFn>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetThreadDescription")));
    for (int tries = 0; !main && tries < 600; ++tries) {
      HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
      THREADENTRY32 te{};
      te.dwSize = sizeof(te);
      for (BOOL ok = Thread32First(snap, &te); ok && !main; ok = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != GetCurrentProcessId()) continue;
        HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION, FALSE,
                              te.th32ThreadID);
        if (!h) continue;
        PWSTR desc = nullptr;
        if (get_desc && SUCCEEDED(get_desc(h, &desc)) && desc) {
          if (std::wcsncmp(desc, L"Main XThread", 12) == 0) main = h;
          LocalFree(desc);
        }
        if (h != main) CloseHandle(h);
      }
      CloseHandle(snap);
      if (!main) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    if (!main) return;
    int stalls = 0;
    uint64_t last_presents = rex::graphics::GraphicsSystem::GetGuestPresentCount();
    int64_t last_change = NowUs();
    while (stalls < 40) {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
      const uint64_t presents = rex::graphics::GraphicsSystem::GetGuestPresentCount();
      if (presents != last_presents) {
        last_presents = presents, last_change = NowUs();
        continue;
      }
      if (!IsInFlight() || NowUs() - last_change < int64_t(limit_ms) * 1000) continue;
      // Parón: muestrear hasta que vuelva a presentar.
      std::map<std::vector<DWORD64>, int> seen;
      int samples = 0;
      int64_t walk_max = 0, sleep_max = 0;
      const int64_t detect_late = NowUs() - last_change - int64_t(limit_ms) * 1000;
      while (rex::graphics::GraphicsSystem::GetGuestPresentCount() == last_presents && samples < 500) {
        DWORD64 pc[12];
        const int64_t t0 = NowUs();
        const int n = WalkThreadStack(main, pc, 12);
        const int64_t t1 = NowUs();
        seen[std::vector<DWORD64>(pc, pc + n)]++;
        ++samples;
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
        const int64_t t2 = NowUs();
        walk_max = std::max(walk_max, t1 - t0);
        sleep_max = std::max(sleep_max, t2 - t1);
      }
      ++stalls;
      const double ms = (NowUs() - last_change) / 1000.0;
      REXLOG_WARN("AC6 muestreo: parón de {:.0f} ms, {} muestras del hilo principal, {} pilas distintas; "
                  "detección tardía {:.1f} ms, recorrer la pila tardó hasta {:.1f} ms y dormir 4 ms tardó hasta {:.1f} ms",
                  ms, samples, seen.size(), detect_late / 1000.0, walk_max / 1000.0, sleep_max / 1000.0);
      std::vector<std::pair<int, const std::vector<DWORD64>*>> order;
      for (auto& [k, v] : seen) order.push_back({v, &k});
      std::sort(order.begin(), order.end(), [](auto& a, auto& b) { return a.first > b.first; });
      for (size_t i = 0; i < order.size() && i < 4; ++i) {
        REXLOG_WARN("AC6 muestreo:  {} veces:", order[i].first);
        for (DWORD64 a : *order[i].second) REXLOG_WARN("AC6 muestreo:    {}", SymbolizeAddress(a));
      }
      last_presents = rex::graphics::GraphicsSystem::GetGuestPresentCount();
      last_change = NowUs();
    }
  }).detach();
#endif
}

// Diagnóstico de parones en que todos los hilos se paran: distingue si Windows no deja correr al
// proceso (el vigilante de alta prioridad tampoco corre) de un cerrojo global retenido demasiado.
void StartFreezeWatch() {
#if defined(_WIN32)
  const int limit_ms = REXCVAR_GET(ac6_freeze_watch_ms);
  if (limit_ms <= 0) return;
  std::thread([limit_ms] {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    int64_t prev = NowUs();
    for (;;) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      const int64_t now = NowUs();
      if (now - prev > int64_t(limit_ms) * 1000)
        REXLOG_WARN("AC6 congelación: el vigilante no pudo correr en {:.1f} ms", (now - prev) / 1000.0);
      prev = now;
    }
  }).detach();
  std::thread([limit_ms] {
    int dumps = 0;
    for (;;) {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
      const int64_t t0 = NowUs();
      bool dumped = false;
      for (;;) {
        std::unique_lock<std::recursive_mutex> lock(rex::thread::global_critical_region::mutex(),
                                                    std::try_to_lock);
        const int64_t waited = NowUs() - t0;
        if (lock.owns_lock()) {
          if (waited > int64_t(limit_ms) * 1000)
            REXLOG_WARN("AC6 congelación: el cerrojo global estuvo ocupado {:.1f} ms", waited / 1000.0);
          break;
        }
        if (!dumped && dumps < 6 && waited > int64_t(limit_ms) * 1000) {
          dumped = true;
          ++dumps;
          REXLOG_WARN("AC6 congelación: cerrojo global ocupado desde hace {:.1f} ms; pilas:", waited / 1000.0);
          DumpAllThreadStacks(waited / 1e6);
        }
        std::this_thread::sleep_for(std::chrono::microseconds(200));
      }
    }
  }).detach();
#endif
}

void StartHangWatchdog() {
#if defined(_WIN32)
  const int limit = REXCVAR_GET(ac6_hang_dump_seconds);
  if (limit <= 0 || !PadScriptActive()) return;
  std::thread([limit] {
    uint64_t last_presents = rex::graphics::GraphicsSystem::GetGuestPresentCount();
    int64_t last_change = NowUs();
    bool dumped = false;
    for (;;) {
      std::this_thread::sleep_for(std::chrono::milliseconds(500));
      const uint64_t presents = rex::graphics::GraphicsSystem::GetGuestPresentCount();
      const int64_t now = NowUs();
      if (presents != last_presents) {
        if (dumped) REXLOG_ERROR("AC6 cuelgue: vuelve a presentar cuadros tras {:.1f} s", (now - last_change) / 1e6);
        last_presents = presents, last_change = now, dumped = false;
        continue;
      }
      if (!dumped && now - last_change >= int64_t(limit) * 1000000) {
        dumped = true;
        DumpAllThreadStacks((now - last_change) / 1e6);
      }
    }
  }).detach();
#endif
}

}  // namespace

}  // namespace ac6::autotest
