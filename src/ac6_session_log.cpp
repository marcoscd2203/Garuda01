// AC6Recomp - registro del rendimiento de cada sesión (ver ac6_session_log.h).

#include "ac6_session_log.h"

#include "ac6_autotest.h"
#include "vk/ac6_vk.h"

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#include <dxgi1_4.h>
#include <psapi.h>
#include <wrl/client.h>
#endif

REXCVAR_DEFINE_BOOL(ac6_session_log, true, "AC6",
                    "Registro del rendimiento de cada sesión en la carpeta rendimiento (se escribe "
                    "al cerrar el juego)");
REXCVAR_DEFINE_STRING(ac6_session_log_dir, "", "AC6/Testing",
                      "Pruebas: carpeta del registro de rendimiento (vacío = la del juego)");

namespace rex::ui {
extern std::string ac6_engine_label;
}

namespace ac6::session {
namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

constexpr double kBin = 0.1;  // ms
constexpr int kBins = 5000;   // hasta 500 ms
constexpr double kHitchMs = 50.0;

// Un cuadro cuenta como vuelo o como resto (menús, cargas y cinemáticas).
struct Stats {
  std::array<uint32_t, kBins> histogram{};
  uint64_t frames = 0, hitches = 0;
  double sum_ms = 0, worst_ms = 0;

  void Add(double ms) {
    ++histogram[std::clamp(int(ms / kBin), 0, kBins - 1)];
    ++frames;
    sum_ms += ms;
    worst_ms = std::max(worst_ms, ms);
    if (ms > kHitchMs) ++hitches;
  }
  double Fps() const { return sum_ms > 0 ? frames * 1000.0 / sum_ms : 0.0; }
  // FPS del percentil dado de los cuadros más lentos (0,01 = 1 % lento).
  double LowFps(double fraction) const {
    if (!frames) return 0.0;
    const uint64_t target = std::max<uint64_t>(1, uint64_t(frames * fraction));
    uint64_t seen = 0;
    for (int i = kBins - 1; i >= 0; --i) {
      seen += histogram[i];
      if (seen >= target) return 1000.0 / ((i + 0.5) * kBin);
    }
    return 0.0;
  }
};

struct Flight {
  double start_s = 0;
  Stats stats;
};

std::mutex g_mutex;
bool g_started = false, g_finished = false;
std::time_t g_wall_start = 0;
Clock::time_point g_start;
Stats g_flight, g_other;
std::vector<Flight> g_flights;  // un vuelo = una misión (o un reintento)
bool g_was_flying = false;
double g_not_flying_ms = 0;
uint64_t g_vram_peak_mb = 0;
std::string g_gpu;
std::jthread g_thread;
fs::path g_dir;

std::string Csv(std::string s) {
  std::replace(s.begin(), s.end(), '"', '\'');
  return s.find_first_of(";,") == std::string::npos ? s : "\"" + s + "\"";
}

std::string Cvar(const char* name) { return rex::cvar::GetFlagByName(name); }

std::string Date(std::time_t t, const char* format) {
  std::tm local{};
#if defined(_WIN32)
  localtime_s(&local, &t);
#endif
  char out[64];
  std::strftime(out, sizeof(out), format, &local);
  return out;
}

void SampleGpu() {
#if defined(_WIN32)
  using Microsoft::WRL::ComPtr;
  static HMODULE dxgi = LoadLibraryW(L"dxgi.dll");
  if (!dxgi) return;
  static auto create = reinterpret_cast<HRESULT(WINAPI*)(REFIID, void**)>(
      GetProcAddress(dxgi, "CreateDXGIFactory1"));
  ComPtr<IDXGIFactory1> factory;
  if (!create || FAILED(create(IID_PPV_ARGS(&factory)))) return;
  ComPtr<IDXGIAdapter1> adapter;
  for (UINT i = 0; SUCCEEDED(factory->EnumAdapters1(i, &adapter)); ++i) {
    DXGI_ADAPTER_DESC1 desc{};
    ComPtr<IDXGIAdapter3> a3;
    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
    adapter->GetDesc1(&desc);
    if (SUCCEEDED(adapter.As(&a3)) &&
        SUCCEEDED(a3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)) &&
        info.CurrentUsage / (1024 * 1024) > 100) {
      char name[256] = {};
      WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof(name) - 1, nullptr, nullptr);
      std::lock_guard lock(g_mutex);
      g_gpu = name;
      g_vram_peak_mb = std::max<uint64_t>(g_vram_peak_mb, info.CurrentUsage / (1024 * 1024));
      break;
    }
    adapter.Reset();
  }
#endif
}

uint64_t RamPeakMb() {
#if defined(_WIN32)
  PROCESS_MEMORY_COUNTERS pmc{};
  if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)))
    return pmc.PeakPagefileUsage / (1024 * 1024);
#endif
  return 0;
}

// Cuándo se compiló: la fecha del ejecutable.
std::string Build() {
#if defined(_WIN32)
  wchar_t exe[MAX_PATH];
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  struct _stat64 st{};
  if (_wstat64(exe, &st) == 0) return Date(st.st_mtime, "%Y-%m-%d %H:%M");
#endif
  return "?";
}

const char* kHeader =
    "fecha;duracion_min;cierre;compilacion;motor;gpu;escalador;calidad;escala;fps_objetivo;"
    "generacion_cuadros;vuelo_min;vuelo_fps;vuelo_1pct_fps;vuelo_01pct_fps;vuelo_peor_ms;"
    "vuelo_tirones;resto_min;resto_fps;resto_1pct_fps;resto_peor_ms;resto_tirones;gpu_ms;"
    "cpu_render_ms;ram_max_mb;vram_max_mb";

struct Report {
  std::string row, text;
};

Report Build_(const char* reason) {
  std::lock_guard lock(g_mutex);
  char b[1024];
  const double minutes = std::chrono::duration<double>(Clock::now() - g_start).count() / 60.0;
  double gpu_ms = 0, cpu_ms = 0;
  ac6::vk::SessionAverages(gpu_ms, cpu_ms);
  const uint64_t ram = RamPeakMb();
  const std::string effect = Cvar("present_effect"), quality = Cvar("ac6_upscale_quality");
  const std::string fg = Cvar("ac6_frame_generation"), fps = Cvar("ac6_fps_target");
  std::string scale = Cvar("ac6_vk_scale");
  if (scale.empty() || std::strtod(scale.c_str(), nullptr) <= 0) scale = Cvar("draw_resolution_scale_x");
  std::snprintf(b, sizeof(b), "%g", std::strtod(scale.c_str(), nullptr));
  scale = b;
  std::string motor = rex::ui::ac6_engine_label;
  if (motor.starts_with("Motor: ")) motor = motor.substr(7);

  Report out;
  std::snprintf(b, sizeof(b),
                ";%.1f;%s;%s;%s;%s;%s;%s;%s;%s;%s;%.1f;%.1f;%.1f;%.1f;%.1f;%llu;%.1f;%.1f;%.1f;%.1f;"
                "%llu;%.2f;%.2f;%llu;%llu",
                minutes, reason, Csv(Build()).c_str(), Csv(motor).c_str(), Csv(g_gpu).c_str(),
                effect.c_str(), quality.c_str(), scale.c_str(), fps.c_str(), fg.c_str(),
                g_flight.sum_ms / 60000.0, g_flight.Fps(), g_flight.LowFps(0.01),
                g_flight.LowFps(0.001), g_flight.worst_ms, (unsigned long long)g_flight.hitches,
                g_other.sum_ms / 60000.0, g_other.Fps(), g_other.LowFps(0.01), g_other.worst_ms,
                (unsigned long long)g_other.hitches, gpu_ms, cpu_ms, (unsigned long long)ram,
                (unsigned long long)g_vram_peak_mb);
  out.row = Date(g_wall_start, "%Y-%m-%d %H:%M:%S") + b;

  std::snprintf(b, sizeof(b), "=== %s · %.1f min · %s ===\n",
                Date(g_wall_start, "%d/%m/%Y %H:%M").c_str(), minutes, reason);
  out.text = b;
  std::snprintf(b, sizeof(b), "  %s · %s · %s (%s), escala %s · compilación %s\n", motor.c_str(),
                g_gpu.c_str(), effect.c_str(), quality.c_str(), scale.c_str(), Build().c_str());
  out.text += b;
  auto line = [&](const char* name, const Stats& s) {
    if (!s.frames) return;
    std::snprintf(b, sizeof(b),
                  "  %-26s %6.1f min  %5.1f FPS  1%% lento %5.1f  0,1%% lento %5.1f  peor %.0f ms  "
                  "%llu tirones (> %.0f ms)\n",
                  name, s.sum_ms / 60000.0, s.Fps(), s.LowFps(0.01), s.LowFps(0.001), s.worst_ms,
                  (unsigned long long)s.hitches, kHitchMs);
    out.text += b;
  };
  line("Vuelo:", g_flight);
  int n = 0;
  if (g_flights.size() > 1) {
    for (const Flight& f : g_flights) {
      ++n;
      if (f.stats.sum_ms < 15000) continue;
      char name[48];
      std::snprintf(name, sizeof(name), "  vuelo %d (minuto %.0f):", n, f.start_s / 60.0);
      line(name, f.stats);
    }
  }
  line("Menús, cargas y escenas:", g_other);
  std::snprintf(b, sizeof(b), "  GPU %.2f ms por cuadro · CPU de dibujo %.2f ms · RAM máx. %llu MB · VRAM máx. %llu MB\n\n",
                gpu_ms, cpu_ms, (unsigned long long)ram, (unsigned long long)g_vram_peak_mb);
  out.text += b;
  return out;
}

void Append(const Report& r) {
  std::error_code ec;
  const fs::path csv = g_dir / "historial.csv", txt = g_dir / "resumen.txt";
  const bool fresh = !fs::exists(csv, ec);
  std::ofstream c(csv, std::ios::binary | std::ios::app);
  if (fresh) c << "\xEF\xBB\xBF" << kHeader << "\r\n";
  c << r.row << "\r\n";
  const bool fresh_txt = !fs::exists(txt, ec);
  std::ofstream t(txt, std::ios::binary | std::ios::app);
  if (fresh_txt) t << "\xEF\xBB\xBF";
  t << r.text;
}

fs::path DraftPath(unsigned long pid) { return g_dir / ("sesion-" + std::to_string(pid) + ".tmp"); }

// Primera línea, la fila; el resto, el texto.
void WriteDraft() {
  const Report r = Build_("cierre inesperado");
  const fs::path path = DraftPath(GetCurrentProcessId()), tmp = path.string() + "2";
  {
    std::ofstream f(tmp, std::ios::binary);
    f << r.row << "\n" << r.text;
  }
  std::error_code ec;
  fs::rename(tmp, path, ec);
}

// Borradores de sesiones que no llegaron a cerrarse bien.
void RecoverDrafts() {
  std::error_code ec;
  for (const auto& e : fs::directory_iterator(g_dir, ec)) {
    const std::string name = e.path().filename().string();
    if (!name.starts_with("sesion-") || !name.ends_with(".tmp")) continue;
    const unsigned long pid = std::strtoul(name.c_str() + 7, nullptr, 10);
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid)) {
      wchar_t path[MAX_PATH] = {}, self[MAX_PATH] = {};
      DWORD size = MAX_PATH;
      QueryFullProcessImageNameW(p, 0, path, &size);
      GetModuleFileNameW(nullptr, self, MAX_PATH);
      const bool alive = WaitForSingleObject(p, 0) == WAIT_TIMEOUT && _wcsicmp(path, self) == 0;
      CloseHandle(p);
      if (alive && pid != GetCurrentProcessId()) continue;
    }
    Report r;
    {
      std::ifstream f(e.path(), std::ios::binary);
      std::getline(f, r.row);
      r.text.assign(std::istreambuf_iterator<char>(f), {});
    }
    if (!r.row.empty()) Append(r);
    fs::remove(e.path(), ec);
  }
}

}  // namespace

void Start() {
  if (!REXCVAR_GET(ac6_session_log)) return;
  const std::string custom = REXCVAR_GET(ac6_session_log_dir);
  g_dir = custom.empty() ? rex::filesystem::GetExecutableFolder() / "rendimiento" : fs::u8path(custom);
  std::error_code ec;
  fs::create_directories(g_dir, ec);
  if (!fs::is_directory(g_dir, ec)) return;
  {
    std::lock_guard lock(g_mutex);
    g_wall_start = std::time(nullptr);
    g_start = Clock::now();
    g_started = true;
  }
  // Hilo propio: el disco no debe parar un cuadro.
  g_thread = std::jthread([](std::stop_token stop) {
    RecoverDrafts();
    std::mutex m;
    std::condition_variable_any cv;
    std::unique_lock lock(m);
    while (!stop.stop_requested()) {
      cv.wait_for(lock, stop, std::chrono::seconds(30), [] { return false; });
      if (stop.stop_requested()) return;
      SampleGpu();
      WriteDraft();
    }
  });
}

void OnFrame(double ms) {
  if (!g_started || ms <= 0.0) return;
  const bool flying = ac6::autotest::IsInFlight();
  std::lock_guard lock(g_mutex);
  if (g_finished) return;
  if (flying) {
    // Menos de 5 s fuera de vuelo (cinemática o pausa) no empieza un vuelo nuevo.
    if (!g_was_flying && (g_flights.empty() || g_not_flying_ms > 5000)) {
      g_flights.push_back({std::chrono::duration<double>(Clock::now() - g_start).count(), {}});
    }
    g_not_flying_ms = 0;
    g_flight.Add(ms);
    g_flights.back().stats.Add(ms);
  } else {
    g_not_flying_ms += ms;
    g_other.Add(ms);
  }
  g_was_flying = flying;
}

void Finish(const char* reason) {
  {
    std::lock_guard lock(g_mutex);
    if (!g_started || g_finished) return;
  }
  g_thread.request_stop();
  if (g_thread.joinable()) g_thread.join();
  SampleGpu();
  const Report r = Build_(reason);
  {
    std::lock_guard lock(g_mutex);
    g_finished = true;
  }
  std::error_code ec;
  fs::remove(DraftPath(GetCurrentProcessId()), ec);
  Append(r);
}

}  // namespace ac6::session
