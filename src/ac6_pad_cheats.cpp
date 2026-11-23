// AC6Recomp - opciones del mando y motor de cheats (propios).
//
// Mando (sobre el XINPUT_STATE que lee el juego, antes del teclado/ratón y del
// guion de pruebas):
//   ac6_pad_deadzone_left / _right   zona muerta radial de cada stick, 0..90 %
//   ac6_pad_sensitivity              escala de los sticks, 10..300 % (100 = igual)
//   ac6_pad_invert_left / _right     0 no, 1 horizontal, 2 vertical, 3 ambos
//   ac6_pad_trigger_deadzone         zona muerta de los gatillos, 0..90 %
//   ac6_pad_remap                    "A=B;B=A;LB=RB" (botón físico = lo que recibe el juego)
//
// Cheats: ac6_cheats_file (por defecto "cheats-activos.txt" junto al exe), que
// escribe Configurar AC6.exe. Una línea por escritura, aplicada en cada sondeo
// del mando (unas 60 veces por segundo):
//   <dirección del juego en hex> <byte|short|word|float> <valor>
//   p. ej.  8294A0C0 word 0000270F      82A00010 float 1.5
// Las líneas "# ..." y "[nombre]" se ignoran. Una dirección que no esté
// reservada y escribible en la memoria del juego se descarta y se avisa en el
// registro una vez. El archivo se vuelve a leer al cambiar.

#include "ac6_pad_cheats.h"

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

REXCVAR_DEFINE_INT32(ac6_pad_deadzone_left, 0, "AC6/Input", "Left stick radial deadzone, percent (0 = game default)");
REXCVAR_DEFINE_INT32(ac6_pad_deadzone_right, 0, "AC6/Input", "Right stick radial deadzone, percent");
REXCVAR_DEFINE_INT32(ac6_pad_sensitivity, 100, "AC6/Input", "Stick sensitivity, percent (100 = unchanged)");
REXCVAR_DEFINE_INT32(ac6_pad_invert_left, 0, "AC6/Input", "Invert left stick: 0 no, 1 X, 2 Y, 3 both");
REXCVAR_DEFINE_INT32(ac6_pad_invert_right, 0, "AC6/Input", "Invert right stick: 0 no, 1 X, 2 Y, 3 both");
REXCVAR_DEFINE_INT32(ac6_pad_trigger_deadzone, 0, "AC6/Input", "Trigger deadzone, percent");
REXCVAR_DEFINE_STRING(ac6_pad_remap, "", "AC6/Input",
                      "Button remap 'A=B;B=A' (physical button = button the game receives)");
REXCVAR_DEFINE_STRING(ac6_cheats_file, "cheats-activos.txt", "AC6/Cheats",
                      "Active cheats file written by Configurar AC6.exe (empty = off)");

namespace ac6::padcheats {
namespace {

// ------------------------------------------------------------------ mando
struct ButtonName {
  const char* name;
  uint16_t bit;
};
constexpr ButtonName kButtons[] = {
    {"UP", 0x0001},    {"DOWN", 0x0002}, {"LEFT", 0x0004}, {"RIGHT", 0x0008},
    {"START", 0x0010}, {"BACK", 0x0020}, {"LS", 0x0040},   {"RS", 0x0080},
    {"LB", 0x0100},    {"RB", 0x0200},   {"A", 0x1000},    {"B", 0x2000},
    {"X", 0x4000},     {"Y", 0x8000},
};

uint16_t BitOf(std::string s) {
  for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  s.erase(std::remove_if(s.begin(), s.end(), [](char c) { return std::isspace((unsigned char)c); }), s.end());
  for (const auto& b : kButtons) {
    if (s == b.name) return b.bit;
  }
  return 0;
}

struct Remap {
  std::string source;
  uint16_t to[16] = {};  // por bit físico: bits que recibe el juego
  bool active = false;
};
Remap g_remap;
std::mutex g_remap_mutex;

const Remap& CurrentRemap() {
  const std::string s = REXCVAR_GET(ac6_pad_remap);
  std::lock_guard lock(g_remap_mutex);
  if (s == g_remap.source) return g_remap;
  Remap r;
  r.source = s;
  for (int i = 0; i < 16; ++i) r.to[i] = static_cast<uint16_t>(1u << i);
  std::stringstream ss(s);
  std::string item;
  while (std::getline(ss, item, ';')) {
    const size_t eq = item.find('=');
    if (eq == std::string::npos) continue;
    const uint16_t from = BitOf(item.substr(0, eq)), to = BitOf(item.substr(eq + 1));
    if (!from || !to) {
      REXLOG_ERROR("AC6 mando: reasignación no válida '{}'", item);
      continue;
    }
    for (int i = 0; i < 16; ++i) {
      if (from == (1u << i)) r.to[i] = to;
    }
    r.active = true;
  }
  g_remap = r;
  return g_remap;
}

// Zona muerta radial con reescalado (sin salto en el borde) y sensibilidad.
void Stick(uint8_t* p, int deadzone_pct, int sens_pct, int invert) {
  double x = rex::memory::load_and_swap<int16_t>(p) / 32767.0;
  double y = rex::memory::load_and_swap<int16_t>(p + 2) / 32767.0;
  if (invert & 1) x = -x;
  if (invert & 2) y = -y;
  const double dz = std::clamp(deadzone_pct, 0, 90) / 100.0;
  const double mag = std::sqrt(x * x + y * y);
  if (mag <= dz) {
    x = y = 0;
  } else if (dz > 0) {
    const double k = ((mag - dz) / (1.0 - dz)) / mag;
    x *= k;
    y *= k;
  }
  const double s = std::clamp(sens_pct, 10, 300) / 100.0;
  x = std::clamp(x * s, -1.0, 1.0);
  y = std::clamp(y * s, -1.0, 1.0);
  rex::memory::store_and_swap<int16_t>(p, static_cast<int16_t>(std::lround(x * 32767)));
  rex::memory::store_and_swap<int16_t>(p + 2, static_cast<int16_t>(std::lround(y * 32767)));
}

// ------------------------------------------------------------------ cheats
enum class Kind { kByte, kShort, kWord, kFloat };
struct Write {
  uint32_t addr;
  Kind kind;
  uint32_t value;  // float: bits
};
std::vector<Write> g_writes;
std::filesystem::file_time_type g_cheats_time{};
bool g_cheats_present = false;
std::chrono::steady_clock::time_point g_next_check{};

bool Writable(uint8_t* base, uint32_t addr, size_t len) {
#if defined(_WIN32)
  MEMORY_BASIC_INFORMATION mbi{};
  if (!VirtualQuery(base + addr, &mbi, sizeof(mbi))) return false;
  if (mbi.State != MEM_COMMIT) return false;
  const DWORD w = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
  if (!(mbi.Protect & w) || (mbi.Protect & PAGE_GUARD)) return false;
  const uint8_t* end = static_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize;
  return base + addr + len <= end;
#else
  return true;
#endif
}

void LoadCheats(uint8_t* base) {
  const std::string file = REXCVAR_GET(ac6_cheats_file);
  g_writes.clear();
  std::ifstream in(std::filesystem::u8path(file));
  int line_no = 0, bad = 0;
  std::string line;
  while (std::getline(in, line)) {
    ++line_no;
    const size_t hash = line.find('#');
    if (hash != std::string::npos) line.resize(hash);
    std::stringstream ss(line);
    std::string a, t, v;
    if (!(ss >> a)) continue;
    if (a[0] == '[') continue;
    if (!(ss >> t >> v)) { ++bad; continue; }
    for (auto& c : t) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    Write w{};
    char* end = nullptr;
    w.addr = static_cast<uint32_t>(std::strtoul(a.c_str(), &end, 16));
    if (!end || *end) { ++bad; continue; }
    size_t len = 4;
    if (t == "byte") { w.kind = Kind::kByte; len = 1; }
    else if (t == "short") { w.kind = Kind::kShort; len = 2; }
    else if (t == "word") { w.kind = Kind::kWord; }
    else if (t == "float") { w.kind = Kind::kFloat; }
    else { ++bad; continue; }
    if (w.kind == Kind::kFloat) {
      const float f = std::strtof(v.c_str(), &end);
      std::memcpy(&w.value, &f, 4);
    } else {
      w.value = static_cast<uint32_t>(std::strtoul(v.c_str(), &end, 16));
    }
    if (!end || *end) { ++bad; continue; }
    if (!Writable(base, w.addr, len)) {
      REXLOG_ERROR("AC6 cheats: línea {}: la dirección {:08X} no es memoria escribible del juego; se ignora",
                   line_no, w.addr);
      continue;
    }
    g_writes.push_back(w);
  }
  REXLOG_ERROR("AC6 cheats: {} escritura(s) activas de '{}'{}", g_writes.size(), file,
               bad ? fmt::format(" ({} línea(s) no válidas)", bad) : std::string());
}

}  // namespace

void ApplyPadOptions(uint8_t* base, uint32_t state_ptr) {
  if (!state_ptr) return;
  uint8_t* s = base + state_ptr;
  // Reasignación de botones
  const Remap& r = CurrentRemap();
  if (r.active) {
    const uint16_t in = rex::memory::load_and_swap<uint16_t>(s + 4);
    uint16_t out = 0;
    for (int i = 0; i < 16; ++i) {
      if (in & (1u << i)) out |= r.to[i];
    }
    rex::memory::store_and_swap<uint16_t>(s + 4, out);
  }
  // Gatillos
  const int tdz = std::clamp(REXCVAR_GET(ac6_pad_trigger_deadzone), 0, 90);
  if (tdz > 0) {
    for (int i = 6; i <= 7; ++i) {
      const int v = s[i], limit = tdz * 255 / 100;
      s[i] = static_cast<uint8_t>(v <= limit ? 0 : (v - limit) * 255 / (255 - limit));
    }
  }
  // Sticks
  const int sens = REXCVAR_GET(ac6_pad_sensitivity);
  const int dzl = REXCVAR_GET(ac6_pad_deadzone_left), dzr = REXCVAR_GET(ac6_pad_deadzone_right);
  const int invl = REXCVAR_GET(ac6_pad_invert_left), invr = REXCVAR_GET(ac6_pad_invert_right);
  if (dzl || invl || sens != 100) Stick(s + 8, dzl, sens, invl);
  if (dzr || invr || sens != 100) Stick(s + 12, dzr, sens, invr);
}

void CheatsTick(uint8_t* base) {
  const std::string file = REXCVAR_GET(ac6_cheats_file);
  if (file.empty()) return;
  const auto now = std::chrono::steady_clock::now();
  if (now >= g_next_check) {
    g_next_check = now + std::chrono::seconds(1);
    std::error_code ec;
    const auto path = std::filesystem::u8path(file);
    const bool present = std::filesystem::exists(path, ec);
    const auto t = present ? std::filesystem::last_write_time(path, ec) : decltype(g_cheats_time){};
    if (present != g_cheats_present || t != g_cheats_time) {
      g_cheats_present = present;
      g_cheats_time = t;
      if (present) {
        LoadCheats(base);
      } else if (!g_writes.empty()) {
        g_writes.clear();
        REXLOG_ERROR("AC6 cheats: '{}' ya no existe; cheats desactivados", file);
      }
    }
  }
  for (const Write& w : g_writes) {
    uint8_t* p = base + w.addr;
    switch (w.kind) {
      case Kind::kByte: *p = static_cast<uint8_t>(w.value); break;
      case Kind::kShort: rex::memory::store_and_swap<uint16_t>(p, static_cast<uint16_t>(w.value)); break;
      case Kind::kWord:
      case Kind::kFloat: rex::memory::store_and_swap<uint32_t>(p, w.value); break;
    }
  }
}

}  // namespace ac6::padcheats
