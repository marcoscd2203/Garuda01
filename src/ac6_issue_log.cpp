// AC6Recomp - registro de rendimiento y de errores gráficos (ver ac6_issue_log.h).

#include "ac6_issue_log.h"
#include "render_hooks.h"

#include <rex/cvar.h>
#include <rex/graphics/ac6_vblank.h>
#include <rex/graphics/stall_stats.h>
#include <rex/logging.h>

#include <spdlog/sinks/base_sink.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <condition_variable>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

REXCVAR_DEFINE_STRING(ac6_issue_log_dir, "", "AC6/Testing",
                      "Folder for the performance / graphics-issue log (empty = off)");
REXCVAR_DEFINE_DOUBLE(ac6_issue_hitch_ms, 50.0, "AC6/Testing",
                      "Frames longer than this are logged as hitches");
REXCVAR_DECLARE(int32_t, ac6_perf_log_seconds);

namespace ac6::issues {
namespace {

using Clock = std::chrono::steady_clock;
const Clock::time_point g_start = Clock::now();

std::filesystem::path g_dir;
std::atomic<bool> g_active{false};
std::atomic<bool> g_flying{false};
std::mutex g_file_mutex;
FILE* g_perf = nullptr;
FILE* g_hitch = nullptr;
FILE* g_issues = nullptr;

double SecondsSinceStart() {
  return std::chrono::duration<double>(Clock::now() - g_start).count();
}

// Agrupa mensajes que solo cambian en números o direcciones.
std::string Normalize(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  bool in_num = false;
  for (size_t i = 0; i < s.size(); ++i) {
    const char c = s[i];
    const bool hex_prefix = c == '0' && i + 1 < s.size() && (s[i + 1] == 'x' || s[i + 1] == 'X');
    const bool digit = std::isdigit(static_cast<unsigned char>(c)) != 0;
    const bool hex_tail = in_num && std::isxdigit(static_cast<unsigned char>(c)) != 0;
    if (digit || hex_tail || (in_num && (c == 'x' || c == 'X')) || hex_prefix) {
      if (!in_num) out += '#';
      in_num = true;
      continue;
    }
    in_num = false;
    out += c;
  }
  return out;
}

std::string Csv(const std::string& s) {
  std::string out = "\"";
  for (char c : s) {
    if (c == '"') out += "\"\"";
    else if (c == '\n' || c == '\r') out += ' ';
    else out += c;
  }
  return out + "\"";
}

struct Issue {
  uint64_t count = 0;
  double first = 0, last = 0;
  bool first_in_flight = false;
  std::string level, category, sample;
};

std::mutex g_issue_mutex;
std::map<std::string, Issue> g_issue_map;
bool g_issue_dirty = false;
constexpr size_t kMaxIssues = 2000;

bool Ignored(const std::string& msg) {
  static const char* kNoise[] = {
      "AC6 perf:", "AC6 autotest:", "AC6 issues:", "AC6 config:", "AC6 fixes:", "AC6 fix payloads:",
      "DLC scan", "DLC:", "XamUserGetSigninState",
      // Estado y estadísticas que se registran como aviso o error para que salgan en el registro
      // con log_level=warn (las pruebas y sus scripts los leen de ahí), pero no son problemas.
      "AC6 VK grabación por tramos", "AC6 VK estado por draw", "AC6 VK ganchos por cuadro",
      "AC6 VK hilo por partes", "AC6 VK PM4 paquetes", "AC6 VK sombra:", "AC6 VK vértices dinámicos",
      "objetos creados,", "AC6 VK shaders: pack con", "hilos de traducción; DXC",
      "AC6 VK pipelines: ", "AC6 VK resolve de profundidad: pase preparado", "AC6 VK gamma: pase preparado",
      "AC6 VK gamma: rampa", "AC6 VK composición: lista", "AC6 VK composición: primer cuadro",
      "AC6 VK jitter:", "AC6 VK: caché de pipelines", "AC6 VK: dispositivo plume listo; marcas de GPU sí; validación apagada: 0 errores, 0 avisos",
      "AC6 VK: renderer propio", "AC6 VK: segundo cartel del destello", "AC6 VK presentar: imágenes y barrera",
      "AC6 VK presentar: sin D", "AC6 CP: procesador de órdenes", "AC6 CP: la imagen del renderer llega sin la gamma",
      "AC6 motor: Vulkan", "AC6 motor gráfico activo", "AC6 presentación: presentador Vulkan",
      "AC6 presentación: Vulkan, ", "AC6 presentación: swapchain en el dispositivo", "AC6 temporizador: 1 ms activo",
      "AC6 Reflex: boost (0)", "AC6 Reflex: on (0)", "AC6 Reflex: off (0)", "AC6 Reflex: espera", "AC6 idioma: español neutro",
      "AC6 idioma: user_language", "AC6 reescalado activo", "AC6 reescalado Vulkan: versión",
      "AC6 FSR (Vulkan): derivadas", "AC6 DLSS (Vulkan): NGX listo", "extensiones de instancia",
      "extensiones de dispositivo", "[AC6 full-res effects]", "AC6 hangar: vista", "AC6 distancia de dibujado:",
      "Cinemática ", "AC6 generación de cuadros (plan):", "AC6 generación de cuadros (composición):",
      "AC6 generación de cuadros activa", "intermedios generados y", "AC6 generación de cuadros: en pausa",
  };
  for (const char* n : kNoise) {
    if (msg.find(n) != std::string::npos) return true;
  }
  return false;
}

// Escritura en disco fuera del hilo del juego. Crear, cerrar y renombrar archivos (el resumen
// cada 5 s) puede tardar decenas de milisegundos con el antivirus mirando, y eso salía como un
// tirón periódico en las cinemáticas. Los hilos del juego solo encolan texto; un hilo aparte escribe.
std::mutex g_queue_mutex;
std::condition_variable_any g_queue_cv;
std::vector<std::pair<FILE*, std::string>> g_queue;
bool g_summary_requested = false;

void Post(FILE* f, std::string line) {
  if (!f) return;
  {
    std::lock_guard lock(g_queue_mutex);
    g_queue.emplace_back(f, std::move(line));
  }
  g_queue_cv.notify_one();
}

void RequestSummary() {
  {
    std::lock_guard lock(g_queue_mutex);
    g_summary_requested = true;
  }
  g_queue_cv.notify_one();
}

template <typename... Args>
std::string Format(const char* fmt, Args... args) {
  char buf[512];
  const int n = std::snprintf(buf, sizeof(buf), fmt, args...);
  return std::string(buf, n > 0 ? std::min<size_t>(static_cast<size_t>(n), sizeof(buf) - 1) : 0);
}

class IssueSink : public spdlog::sinks::base_sink<std::mutex> {
 protected:
  void sink_it_(const spdlog::details::log_msg& msg) override {
    if (msg.level < spdlog::level::warn) return;
    std::string text(msg.payload.data(), msg.payload.size());
    if (Ignored(text)) return;
    const std::string category(msg.logger_name.data(), msg.logger_name.size());
    const std::string key = category + "|" + Normalize(text);
    const double t = SecondsSinceStart();
    const bool flying = g_flying.load(std::memory_order_relaxed);
    const char* level = msg.level >= spdlog::level::critical ? "critico"
                        : msg.level >= spdlog::level::err    ? "error"
                                                             : "aviso";
    bool first = false;
    {
      std::lock_guard lock(g_issue_mutex);
      auto it = g_issue_map.find(key);
      if (it == g_issue_map.end()) {
        if (g_issue_map.size() >= kMaxIssues) return;
        it = g_issue_map.emplace(key, Issue{}).first;
        it->second.first = t;
        it->second.first_in_flight = flying;
        it->second.level = level;
        it->second.category = category;
        it->second.sample = text;
        first = true;
      }
      ++it->second.count;
      it->second.last = t;
      g_issue_dirty = true;
    }
    if (first) {
      Post(g_issues, Format("[%9.2f s] [%s] [%s]%s ", t, level, category.c_str(),
                            flying ? " [vuelo]" : "") +
                         text + "\n");
    }
  }
  void flush_() override {}
};

void WriteSummary() {
  std::vector<std::pair<std::string, Issue>> items;
  {
    std::lock_guard lock(g_issue_mutex);
    if (!g_issue_dirty) return;
    g_issue_dirty = false;
    items.assign(g_issue_map.begin(), g_issue_map.end());
  }
  std::sort(items.begin(), items.end(),
            [](const auto& a, const auto& b) { return a.second.count > b.second.count; });
  const auto tmp = g_dir / "problemas-resumen.csv.tmp";
  FILE* f = std::fopen(tmp.string().c_str(), "wb");
  if (!f) return;
  std::fprintf(f, "veces,nivel,categoria,primera_s,ultima_s,primera_en_vuelo,mensaje,ejemplo\n");
  for (const auto& [key, is] : items) {
    const std::string norm = key.substr(key.find('|') + 1);
    std::fprintf(f, "%llu,%s,%s,%.2f,%.2f,%d,%s,%s\n",
                 static_cast<unsigned long long>(is.count), is.level.c_str(), is.category.c_str(),
                 is.first, is.last, is.first_in_flight ? 1 : 0, Csv(norm).c_str(),
                 Csv(is.sample).c_str());
  }
  std::fclose(f);
  std::error_code ec;
  std::filesystem::rename(tmp, g_dir / "problemas-resumen.csv", ec);
}

FILE* OpenCsv(const char* name, const char* header) {
  FILE* f = std::fopen((g_dir / name).string().c_str(), "wb");
  if (f) {
    std::fprintf(f, "%s\n", header);
    std::fflush(f);
  }
  return f;
}

void WriterLoop(std::stop_token stop) {
  std::vector<std::pair<FILE*, std::string>> batch;
  for (;;) {
    bool summary = false;
    {
      std::unique_lock lock(g_queue_mutex);
      g_queue_cv.wait(lock, stop, [] { return !g_queue.empty() || g_summary_requested; });
      batch.swap(g_queue);
      summary = g_summary_requested;
      g_summary_requested = false;
    }
    if (!batch.empty()) {
      std::lock_guard lock(g_file_mutex);
      for (auto& [f, line] : batch) std::fwrite(line.data(), 1, line.size(), f);
      for (FILE* f : {g_perf, g_hitch, g_issues})
        if (f) std::fflush(f);
      batch.clear();
    }
    if (summary) WriteSummary();
    if (stop.stop_requested()) {
      std::lock_guard lock(g_queue_mutex);
      if (g_queue.empty()) break;
    }
  }
}

std::jthread g_writer;

}  // namespace

bool Active() { return g_active.load(std::memory_order_relaxed); }

const char* RequiredLogLevel() { return Active() ? "warn" : nullptr; }

void Init() {
  const std::string dir = REXCVAR_GET(ac6_issue_log_dir);
  if (dir.empty() || Active()) return;
  g_dir = std::filesystem::u8path(dir);
  std::error_code ec;
  std::filesystem::create_directories(g_dir, ec);
  g_perf = OpenCsv("rendimiento.csv",
                   "t_s,fps,cuadros,media_ms,p99_ms,peor_ms,tirones,vuelo,presentes,"
                   "peor_presente_ms,presentes_lentos,texturas_cargadas,refrescos_repetidos,cuadros_saltados,"
                   "desfase_ms");
  g_hitch = OpenCsv("tirones.csv",
                    "t_s,cuadro_ms,vuelo,espera_gpu_ms,shaders,pipelines_sync,pipelines_fondo,"
                    "texturas");
  g_issues = std::fopen((g_dir / "problemas.log").string().c_str(), "wb");
  if (!g_perf || !g_hitch || !g_issues) {
    REXLOG_ERROR("AC6 issues: no se pudo escribir en {}", dir);
    return;
  }
  g_writer = std::jthread(WriterLoop);
  g_active = true;
  rex::AddSink(std::make_shared<IssueSink>());
  REXLOG_ERROR("AC6 issues: registro de problemas en {}", dir);
}

void OnFrameBoundary(double t, bool flying) {
  if (!Active()) return;
  g_flying.store(flying, std::memory_order_relaxed);

  const ::ac6::FrameStats fs = ::ac6::GetFrameStats();
  static uint64_t s_last_count = 0;
  static std::vector<double> s_window;
  static double s_window_start = -1;
  static uint32_t s_hitches = 0;
  if (s_window_start < 0) {
    s_window_start = t;
    s_last_count = fs.frame_count;
    return;
  }
  // Trabajo hecho desde el cuadro anterior (diferencias de contadores acumulados).
  namespace ss = rex::graphics::stall_stats;
  struct Counters {
    uint64_t shaders, sync, total, textures;
  };
  const Counters now_c{ss::shaders_translated.load(std::memory_order_relaxed),
                       ss::pipelines_sync.load(std::memory_order_relaxed),
                       ss::pipelines_async.load(std::memory_order_relaxed),
                       ss::textures_loaded.load(std::memory_order_relaxed)};
  static Counters s_prev_c = now_c;
  if (fs.frame_count != s_last_count) {
    s_last_count = fs.frame_count;
    const double ms = fs.frame_time_ms;
    s_window.push_back(ms);
    if (ms > REXCVAR_GET(ac6_issue_hitch_ms)) {
      ++s_hitches;
      // pipelines_async cuenta todas las creaciones; las de fondo son el total menos las síncronas.
      const uint64_t sync = now_c.sync - s_prev_c.sync;
      const uint64_t total = now_c.total - s_prev_c.total;
      Post(g_hitch, Format("%.2f,%.1f,%d,%.1f,%llu,%llu,%llu,%llu\n", t, ms, flying ? 1 : 0,
                   ss::last_present_wait_ms.load(std::memory_order_relaxed),
                   static_cast<unsigned long long>(now_c.shaders - s_prev_c.shaders),
                   static_cast<unsigned long long>(sync),
                   static_cast<unsigned long long>(total >= sync ? total - sync : 0),
                   static_cast<unsigned long long>(now_c.textures - s_prev_c.textures)));
    }
    s_prev_c = now_c;
  }
  const double window = std::max(1, REXCVAR_GET(ac6_perf_log_seconds));
  if (t - s_window_start < window) return;

  const double secs = t - s_window_start;
  const size_t n = s_window.size();
  double avg = 0, p99 = 0, worst = 0;
  if (n) {
    for (double v : s_window) avg += v;
    avg /= n;
    std::vector<double> sorted = s_window;
    std::sort(sorted.begin(), sorted.end());
    p99 = sorted[std::min(n - 1, static_cast<size_t>(n * 0.99))];
    worst = sorted.back();
  }
  {
    // Presentaciones reales del swapchain en esta ventana (con la ventana oculta no hay).
    static uint64_t s_last_presents = ss::host_presents.load(std::memory_order_relaxed);
    const uint64_t presents = ss::host_presents.load(std::memory_order_relaxed);
    const uint32_t gap_us = ss::host_present_max_gap_us.exchange(0, std::memory_order_relaxed);
    const uint32_t slow = ss::host_present_slow.exchange(0, std::memory_order_relaxed);
    static uint64_t s_last_textures = now_c.textures;
    namespace vb = rex::graphics::vblank;  // ritmo con el monitor (ac6_vblank.h)
    Post(g_perf, Format("%.1f,%.2f,%zu,%.2f,%.2f,%.1f,%u,%d,%llu,%.1f,%u,%llu,%u,%u,%.2f\n", t, n / secs, n,
                 avg, p99, worst, s_hitches, flying ? 1 : 0,
                 static_cast<unsigned long long>(presents - s_last_presents), gap_us / 1000.0,
                 slow, static_cast<unsigned long long>(now_c.textures - s_last_textures),
                 vb::repeated.exchange(0, std::memory_order_relaxed), vb::skipped.exchange(0, std::memory_order_relaxed),
                 double(vb::phase_error_ns.load(std::memory_order_relaxed)) * 1e-6));
    s_last_presents = presents;
    s_last_textures = now_c.textures;
  }
  RequestSummary();
  s_window.clear();
  s_window_start = t;
  s_hitches = 0;
}

}  // namespace ac6::issues
