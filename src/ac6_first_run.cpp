// AC6Recomp: pantalla de preparación del primer inicio (ver ac6_first_run.h).
//
// Los pipelines de Vulkan se compilan para cada tarjeta y controlador: la primera vez (o tras cambiar el
// controlador) crearlos a mitad de partida es un tirón por cada efecto nuevo. Aquí se crean todos los guardados
// antes de empezar, con todos los núcleos, y se guarda la caché del controlador: en los inicios siguientes salen
// de ella al instante. A la vez se lee del disco lo que el juego usa al empezar; en un disco mecánico es lo que
// más tarda, así que ahí se hace en cada inicio (si ya está en la caché de Windows acaba en un momento).

#include "ac6_first_run.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/filesystem/devices/disc_preload.h>
#include <rex/logging.h>

#include "ac6_menu.h"
#include "vk/ac6_vk.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winioctl.h>
#endif

REXCVAR_DEFINE_INT32(ac6_startup_prep, 1, "AC6/Rendimiento",
                     "Pantalla de preparación al iniciar (shaders, pipelines y datos del disco): 0 nunca, 1 la primera "
                     "vez, con una versión nueva, al cambiar de tarjeta o controlador y en discos mecánicos, 2 siempre");
REXCVAR_DECLARE(bool, hidden);
REXCVAR_DECLARE(bool, ac6_precache_only);
REXCVAR_DECLARE(bool, ac6_vk_pipelines_only);
REXCVAR_DECLARE(bool, ac6_performance_mode);

namespace ac6::first_run {
namespace {

using Clock = std::chrono::steady_clock;

#if defined(_WIN32)
// Disco con búsquedas lentas (mecánico). En unidades USB o virtuales la consulta puede fallar: se toman por rápidas.
bool OnRotatingDisk(const std::filesystem::path& path) {
  if (path.empty()) return false;
  wchar_t volume[MAX_PATH] = {};
  if (!GetVolumePathNameW(path.c_str(), volume, MAX_PATH)) return false;
  const std::wstring v = volume;
  if (v.size() < 2 || v[1] != L':') return false;
  const std::wstring device = L"\\\\.\\" + v.substr(0, 2);
  HANDLE h = CreateFileW(device.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  STORAGE_PROPERTY_QUERY query{};
  query.PropertyId = StorageDeviceSeekPenaltyProperty;
  query.QueryType = PropertyStandardQuery;
  DEVICE_SEEK_PENALTY_DESCRIPTOR desc{};
  DWORD got = 0;
  const bool ok = DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), &desc, sizeof(desc), &got,
                                  nullptr) != 0;
  CloseHandle(h);
  return ok && got >= sizeof(desc) && desc.IncursSeekPenalty;
}
#else
bool OnRotatingDisk(const std::filesystem::path&) { return false; }
#endif

// Versión del exe y tarjeta/controlador: si algo cambia, los pipelines hay que volver a crearlos.
std::string Identity() {
  const std::string device = ::ac6::vk::DeviceIdentity();
  if (device.empty()) return {};
  std::error_code ec;
#if defined(_WIN32)
  wchar_t exe[MAX_PATH * 2] = {};
  const DWORD n = GetModuleFileNameW(nullptr, exe, DWORD(std::size(exe)));
  const std::filesystem::path exe_path = n ? std::filesystem::path(exe) : std::filesystem::path();
#else
  const std::filesystem::path exe_path;
#endif
  const auto size = std::filesystem::file_size(exe_path, ec);
  const auto time = std::filesystem::last_write_time(exe_path, ec).time_since_epoch().count();
  char stamp[64];
  std::snprintf(stamp, sizeof(stamp), "%llx-%llx|", (unsigned long long)size, (unsigned long long)time);
  return stamp + device;
}

std::filesystem::path MarkerPath() { return rex::filesystem::GetExecutableFolder() / "cache" / "preparado.txt"; }

std::string ReadMarker() {
  std::ifstream in(MarkerPath());
  std::string line;
  std::getline(in, line);
  return line;
}

void WriteMarker(const std::string& identity) {
  std::error_code ec;
  const auto path = MarkerPath();
  std::filesystem::create_directories(path.parent_path(), ec);
  std::ofstream out(path, std::ios::trunc);
  out << identity << '\n';
}

std::string Mb(uint64_t bytes) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.0f MB", bytes / 1048576.0);
  return text;
}

}  // namespace

struct PrepDialog::State {
  std::thread worker;
  std::atomic<bool> active{false}, stop{false}, skip{false};
  bool need_pipes = false, need_disc = false, rotating = false;
  std::atomic<uint32_t> pipe_done{0}, pipe_total{0};
  std::atomic<uint64_t> disc_done{0}, disc_total{0};
  std::atomic<bool> pipe_finished{false}, disc_finished{false};
  Clock::time_point start;
};

PrepDialog::PrepDialog(rex::ui::ImGuiDrawer* drawer) : ImGuiDialog(drawer), state_(std::make_unique<State>()) {}

PrepDialog::~PrepDialog() { Stop(); }

bool PrepDialog::IsVisible() const { return state_->active.load(); }

void PrepDialog::Stop() {
  state_->stop = true;
  if (state_->worker.joinable()) state_->worker.join();
  state_->active = false;
}

void PrepDialog::Start(std::function<void()> launch, std::function<void(std::function<void()>)> post) {
  State& s = *state_;
  const int mode = REXCVAR_GET(ac6_startup_prep);
  if (mode <= 0 || REXCVAR_GET(hidden) || REXCVAR_GET(ac6_precache_only) || REXCVAR_GET(ac6_vk_pipelines_only)) {
    launch();
    return;
  }
  const std::string identity = Identity();
  const bool changed = mode >= 2 || identity.empty() || ReadMarker() != identity;
  s.rotating = OnRotatingDisk(rex::filesystem::DiscPreloadImagePath()) ||
               OnRotatingDisk(rex::filesystem::GetExecutableFolder());
  s.need_pipes = changed && ::ac6::vk::Replaces();
  // En un disco mecánico se leía en cada inicio (~1,7 GB, 18 s antes de lanzar el juego). Con el modo rendimiento
  // (17/12/2026), si no cambió nada, el juego arranca ya y la precarga sigue en segundo plano: cede el disco a cada
  // lectura del juego y se para en vuelo (disc_preload.cpp).
  s.need_disc = changed || (s.rotating && !REXCVAR_GET(ac6_performance_mode));
  if (!s.need_pipes && !s.need_disc) {
    launch();
    return;
  }
  REXLOG_WARN("AC6 preparación del inicio: {}{}{}", s.need_pipes ? "pipelines " : "", s.need_disc ? "disco " : "",
              s.rotating ? "(disco mecánico)" : "");
  s.start = Clock::now();
  s.active = true;
  s.worker = std::thread([this, launch = std::move(launch), post = std::move(post), identity]() mutable {
    State& s = *state_;
    if (s.need_pipes && !::ac6::vk::BeginStartupPrep()) s.need_pipes = false;
    if (s.need_disc) rex::filesystem::SetDiscPreloadForeground(true);
    // Hasta 15 minutos (un equipo muy lento con la caché vacía): pasado eso se sigue en segundo plano en el juego.
    while (!s.stop && !s.skip && Clock::now() - s.start < std::chrono::minutes(15)) {
      uint32_t pd = 0, pt = 0;
      uint64_t dd = 0, dt = 0;
      const bool pf = !s.need_pipes || ::ac6::vk::StartupPrepProgress(pd, pt);
      const bool df = !s.need_disc || rex::filesystem::DiscPreloadProgress(dd, dt);
      s.pipe_done = pd, s.pipe_total = pt, s.disc_done = dd, s.disc_total = dt;
      s.pipe_finished = pf, s.disc_finished = df;
      if (pf && df) break;
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    if (s.need_pipes) ::ac6::vk::EndStartupPrep();
    if (s.need_disc) rex::filesystem::SetDiscPreloadForeground(false);
    const bool complete = s.pipe_finished && s.disc_finished;
    if (!s.stop && (complete || !s.need_pipes || s.pipe_finished) && !identity.empty() && !s.skip) WriteMarker(identity);
    REXLOG_WARN("AC6 preparación del inicio: {} en {:.1f} s ({} pipelines, {}){}",
                complete ? "terminada" : (s.skip ? "saltada" : "cortada"),
                std::chrono::duration<double>(Clock::now() - s.start).count(), s.pipe_done.load(),
                Mb(s.disc_done.load()), s.need_pipes ? "" : " sin pipelines");
    if (!s.stop) post([this, launch = std::move(launch)] {
      state_->active = false;
      launch();
    });
  });
}

void PrepDialog::OnDraw(ImGuiIO& io) {
  State& s = *state_;
  if (!s.active.load()) return;
  const double elapsed = std::chrono::duration<double>(Clock::now() - s.start).count();
  if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false)) s.skip = true;
  if (elapsed < 0.4) return;  // si ya está todo en la caché de Windows termina antes de que se vea
  const bool en = ::ac6::menu::MenuInEnglish();
  const float W = io.DisplaySize.x, H = io.DisplaySize.y;
  if (W < 16 || H < 16) return;
  const float k = std::max(0.5f, H / 1080.0f);
  ImFont* font = ::ac6::menu::MenuFont();
  if (!font) font = ImGui::GetFont();
  ImDrawList* list = ImGui::GetForegroundDrawList();
  list->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 255));

  const float bar_w = std::min(W * 0.6f, 1100.0f * k), x0 = (W - bar_w) * 0.5f;
  float y = H * 0.30f;
  auto text = [&](float size, const char* t, ImU32 color, bool center = false, float x = -1) {
    const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, t);
    list->AddText(font, size, ImVec2(center ? (W - ts.x) * 0.5f : (x < 0 ? x0 : x), y), color, t);
    return ts;
  };
  y += text(46 * k, en ? "PREPARING THE GAME" : "PREPARANDO EL JUEGO", IM_COL32(255, 255, 255, 255), true).y + 18 * k;
  const char* why = s.need_pipes
                        ? (en ? "Only the first time, after an update or a graphics card or driver change."
                              : "Solo la primera vez, con una versión nueva o al cambiar de tarjeta o controlador.")
                        : (en ? "Hard disk drive: loading what the game needs first."
                              : "Disco mecánico: se lee antes lo que el juego necesita al empezar.");
  y += text(24 * k, why, IM_COL32(190, 190, 190, 255), true).y + 60 * k;

  auto bar = [&](const char* label, float fraction, const std::string& detail, bool finished) {
    fraction = finished ? 1.0f : std::clamp(fraction, 0.0f, 0.99f);
    const float size = 28 * k;
    text(size, label, IM_COL32(235, 235, 235, 255));
    char pct[16];
    std::snprintf(pct, sizeof(pct), "%d %%", int(fraction * 100.0f + 0.5f));
    const ImVec2 ps = font->CalcTextSizeA(size, FLT_MAX, 0.0f, pct);
    list->AddText(font, size, ImVec2(x0 + bar_w - ps.x, y), IM_COL32(235, 235, 235, 255), pct);
    y += ps.y + 10 * k;
    const float h = 14 * k;
    list->AddRectFilled(ImVec2(x0, y), ImVec2(x0 + bar_w, y + h), IM_COL32(50, 50, 55, 255), h * 0.5f);
    if (fraction > 0)
      list->AddRectFilled(ImVec2(x0, y), ImVec2(x0 + bar_w * fraction, y + h),
                          finished ? IM_COL32(90, 200, 120, 255) : IM_COL32(70, 150, 255, 255), h * 0.5f);
    y += h + 8 * k;
    y += text(20 * k, detail.c_str(), IM_COL32(150, 150, 150, 255)).y + 40 * k;
  };
  if (s.need_pipes) {
    const uint32_t d = s.pipe_done, t = std::max<uint32_t>(s.pipe_total, 1);
    char detail[96];
    std::snprintf(detail, sizeof(detail), en ? "%u of %u" : "%u de %u", d, t);
    bar(en ? "Shaders and pipelines for your graphics card" : "Shaders y pipelines de tu tarjeta gráfica",
        float(d) / float(t), detail, s.pipe_finished);
  }
  if (s.need_disc) {
    const uint64_t d = s.disc_done, t = std::max<uint64_t>(s.disc_total, 1);
    bar(en ? "Textures and game data" : "Texturas y datos del juego", float(double(d) / double(t)),
        Mb(d) + (en ? " of " : " de ") + Mb(t), s.disc_finished);
  }
  char footer[160];
  const int secs = int(elapsed);
  std::snprintf(footer, sizeof(footer),
                en ? "%d:%02d   ·   Esc / B: start now (the rest finishes while you play)"
                   : "%d:%02d   ·   Esc / B: empezar ya (lo que falte se termina mientras juegas)",
                secs / 60, secs % 60);
  y = H - 90 * k;
  text(22 * k, footer, IM_COL32(130, 130, 130, 255), true);
}

}  // namespace ac6::first_run
