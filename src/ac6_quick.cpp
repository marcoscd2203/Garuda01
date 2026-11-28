// AC6Recomp - guardado rápido por ranuras y reintento rápido de misión (ver ac6_quick.h).

#include "ac6_quick.h"

#include "ac6_autotest.h"
#include "ac6_menu.h"

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ui/keybinds.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <vector>

REXCVAR_DECLARE(std::string, user_data_root);

REXCVAR_DEFINE_BOOL(ac6_quick_slots, true, "AC6",
                    "Guardado rápido por ranuras: F5 copia la partida en una ranura y F9 restaura "
                    "la última (se carga desde la pantalla de título)");
REXCVAR_DEFINE_BOOL(ac6_quick_retry, true, "AC6",
                    "Reintento rápido: F7 en vuelo reinicia la misión (menú de pausa, RETRY, YES)");
REXCVAR_DEFINE_STRING(ac6_quick_action, "", "AC6/Testing",
                      "Pruebas: save, load o retry hace lo mismo que F5, F9 o F7 (y se vacía)");
REXCVAR_DEFINE_INT32(ac6_quick_slots_max, 10, "AC6",
                     "Ranuras de guardado rápido que se conservan (las más viejas se borran)");

namespace ac6::quick {
namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

constexpr const char* kTitleDir = "4E4D07D1";
constexpr const char* kSlotsDir = "ranuras-rapidas";
constexpr const char* kBeforeLoad = "-antes-de-cargar";

// Botones XInput.
constexpr uint16_t kDown = 0x0002, kLeft = 0x0004, kStart = 0x0010, kA = 0x1000;

std::mutex g_toast_mutex;
std::string g_toast;
Clock::time_point g_toast_until;

// Aviso en pantalla en el idioma del juego (el mismo criterio que el menú F4).
void Say(const std::string& es, const std::string& en, bool error = false) {
  std::string text = ac6::menu::MenuInEnglish() ? en : es;
  if (error) REXLOG_ERROR("AC6 guardado rápido: {}", text);
  else REXLOG_WARN("AC6 guardado rápido: {}", text);
  std::lock_guard lock(g_toast_mutex);
  g_toast = std::move(text);
  g_toast_until = Clock::now() + std::chrono::seconds(4);
}

fs::path UserRoot() {
  const std::string root = REXCVAR_GET(user_data_root);
  return root.empty() ? rex::filesystem::GetUserFolder() / "ac6recomp" : fs::path(root);
}

// Carpetas <perfil>/4E4D07D1 de la raíz de partidas.
std::vector<fs::path> ProfileTitleDirs(const fs::path& root) {
  std::vector<fs::path> out;
  std::error_code ec;
  for (const auto& e : fs::directory_iterator(root, ec)) {
    if (!e.is_directory(ec) || e.path().filename() == kSlotsDir) continue;
    const fs::path t = e.path() / kTitleDir;
    if (fs::is_directory(t, ec)) out.push_back(t);
  }
  return out;
}

std::string Stamp() {
  const std::time_t t = std::time(nullptr);
  std::tm tm{};
  localtime_s(&tm, &t);
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y%m%d-%H%M%S", &tm);
  return buf;
}

// Copia las partidas actuales a ranuras-rapidas/<nombre>. Devuelve false si no hay nada.
bool CopyToSlot(const fs::path& root, const std::string& name, std::string& error) {
  const auto dirs = ProfileTitleDirs(root);
  if (dirs.empty()) {
    error = ac6::menu::MenuInEnglish() ? "there is no game to save" : "no hay ninguna partida que guardar";
    return false;
  }
  std::error_code ec;
  const fs::path slot = root / kSlotsDir / name;
  for (const fs::path& d : dirs) {
    const fs::path dest = slot / d.parent_path().filename() / kTitleDir;
    fs::create_directories(dest, ec);
    if (!ec)
      fs::copy(d, dest, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    if (ec) {
      error = ec.message();
      return false;
    }
  }
  return true;
}

// Ranuras ordenadas de la más vieja a la más nueva.
std::vector<fs::path> Slots(const fs::path& root, bool include_before_load) {
  std::vector<fs::path> out;
  std::error_code ec;
  for (const auto& e : fs::directory_iterator(root / kSlotsDir, ec)) {
    if (!e.is_directory(ec)) continue;
    const bool before = e.path().filename().string().find(kBeforeLoad) != std::string::npos;
    if (before && !include_before_load) continue;
    out.push_back(e.path());
  }
  std::sort(out.begin(), out.end());
  return out;
}

void Prune(const fs::path& root) {
  const int keep = std::max(1, REXCVAR_GET(ac6_quick_slots_max));
  auto all = Slots(root, true);
  std::error_code ec;
  while (int(all.size()) > keep) {
    fs::remove_all(all.front(), ec);
    all.erase(all.begin());
  }
}

void QuickSave() {
  if (!REXCVAR_GET(ac6_quick_slots)) return;
  const fs::path root = UserRoot();
  const std::string name = Stamp();
  std::string error;
  if (!CopyToSlot(root, name, error)) {
    Say("no se pudo guardar la ranura: " + error, "could not save the slot: " + error, true);
    return;
  }
  Prune(root);
  Say("Partida guardada en la ranura " + name + " (F9 la restaura)", "Game saved in slot " + name + " (F9 restores it)");
}

void QuickLoad() {
  if (!REXCVAR_GET(ac6_quick_slots)) return;
  if (ac6::autotest::IsInFlight()) {
    Say("F9 no funciona en vuelo: sal de la misión y vuelve a pulsarlo",
        "F9 does not work in flight: leave the mission and press it again");
    return;
  }
  const fs::path root = UserRoot();
  const auto slots = Slots(root, false);
  if (slots.empty()) {
    Say("no hay ranuras guardadas (F5 guarda una)", "there are no saved slots (F5 saves one)");
    return;
  }
  const fs::path slot = slots.back();
  // Lo actual no se pierde: queda en su propia ranura.
  std::string error;
  CopyToSlot(root, Stamp() + kBeforeLoad, error);
  std::error_code ec;
  for (const auto& profile : fs::directory_iterator(slot, ec)) {
    const fs::path src = profile.path() / kTitleDir;
    const fs::path dest = root / profile.path().filename() / kTitleDir;
    if (!fs::is_directory(src, ec)) continue;
    fs::create_directories(dest, ec);
    fs::copy(src, dest, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    if (ec) {
      Say("no se pudo restaurar la ranura: " + ec.message(), "could not restore the slot: " + ec.message(), true);
      return;
    }
  }
  Prune(root);
  Say("Ranura " + slot.filename().string() + " restaurada: vuelve a la pantalla de título y carga la partida",
      "Slot " + slot.filename().string() + " restored: go back to the title screen and load the game");
}

// Secuencia del reintento: {botones, desde ms, hasta ms}. Menú de pausa en vuelo:
// RETURN TO GAME, REPLAY, RETRY, ...; la confirmación «Retry mission from the beginning?»
// empieza en NO (capturas de registros/prueba-20261123-210522 y -210802).
struct Press {
  uint16_t buttons;
  int from_ms, to_ms;
};
constexpr Press kRetry[] = {
    {kStart, 0, 150}, {kDown, 1000, 1150}, {kDown, 1400, 1550}, {kA, 1900, 2050},
    {kLeft, 2700, 2850}, {kA, 3300, 3450},
};
constexpr int kRetryEndMs = 3600;
std::atomic<int64_t> g_retry_start_ms{0};

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch())
      .count();
}

void QuickRetry() {
  if (!REXCVAR_GET(ac6_quick_retry)) return;
  if (!ac6::autotest::IsInFlight()) {
    Say("F7 solo funciona en vuelo", "F7 only works in flight");
    return;
  }
  if (g_retry_start_ms.load() != 0) return;
  g_retry_start_ms.store(NowMs());
  Say("Reiniciando la misión...", "Restarting the mission...");
}

}  // namespace

void RegisterBinds() {
  rex::ui::RegisterBind("bind_ac6_quick_save", "F5", "Guardado rápido (ranura)", [] { QuickSave(); });
  rex::ui::RegisterBind("bind_ac6_quick_load", "F9", "Restaurar la última ranura", [] { QuickLoad(); });
  rex::ui::RegisterBind("bind_ac6_quick_retry", "F7", "Reintentar la misión", [] { QuickRetry(); });
}

void UnregisterBinds() {
  rex::ui::UnregisterBind("bind_ac6_quick_save");
  rex::ui::UnregisterBind("bind_ac6_quick_load");
  rex::ui::UnregisterBind("bind_ac6_quick_retry");
}

void ApplyPad(uint8_t* base, uint32_t state_ptr, uint32_t& ret) {
  // Pruebas sin ventana: la cvar hace de tecla.
  static std::string s_action;
  if (const std::string a = REXCVAR_GET(ac6_quick_action); a != s_action) {
    s_action = a;
    if (a == "save") QuickSave();
    else if (a == "load") QuickLoad();
    else if (a == "retry") QuickRetry();
  }
  const int64_t start = g_retry_start_ms.load(std::memory_order_relaxed);
  if (!start || !state_ptr) return;
  const int64_t t = NowMs() - start;
  if (t > kRetryEndMs) {
    g_retry_start_ms.store(0);
    return;
  }
  if (ret != 0) return;  // sin mando conectado: el teclado sintetiza uno más adelante
  uint16_t buttons = 0;
  for (const Press& p : kRetry)
    if (t >= p.from_ms && t < p.to_ms) buttons |= p.buttons;
  // Un paquete nuevo en cada cambio, como un mando real.
  static uint16_t s_last = 0;
  static uint32_t s_bump = 0;
  if (buttons != s_last) {
    s_last = buttons;
    ++s_bump;
  }
  const uint32_t packet = rex::memory::load_and_swap<uint32_t>(base + state_ptr);
  rex::memory::store_and_swap<uint32_t>(base + state_ptr, packet + s_bump);
  const uint16_t cur = rex::memory::load_and_swap<uint16_t>(base + state_ptr + 4);
  rex::memory::store_and_swap<uint16_t>(base + state_ptr + 4, uint16_t(cur | buttons));
}

std::string Toast() {
  std::lock_guard lock(g_toast_mutex);
  if (g_toast.empty() || Clock::now() > g_toast_until) return {};
  return g_toast;
}

}  // namespace ac6::quick
