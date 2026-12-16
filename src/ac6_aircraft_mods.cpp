// Mod «Aviones adicionales» (trabajo propio): sirve las entradas de DATA de los aviones del mod.
//
// Formato del paquete (little endian), lo escribe herramientas/aviones-adicionales/construir.py:
//   "AC6AV002", u32 entradas, u32 aviones, 32 bytes SHA-256 de la DATA.TBL del disco,
//   aviones × {u32 plantilla, u32 primera fila, u32 filas, u32 0},
//   entradas × {u32 índice, u32 grupo, u32 tam_comprimido, u32 tam_real, u64 posición},
// (AC6AV001: lo mismo con «u32 reservado» y sin la lista de aviones: un solo avión, el Harrier.)
//   relleno a 0x1000, datos (cada entrada comprimida como en el PAC, con su índice).
// Las entradas se sirven en DATA01.PAC a partir de kBase, lejos del final real del disco y de la
// zona de la traducción, así que las dos capas pueden ir juntas.

#include "ac6_aircraft_mods.h"

#include <rex/cvar.h>
#include <rex/logging.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

#if defined(_WIN32)
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#endif

REXCVAR_DEFINE_BOOL(ac6_aviones_adicionales, true, "AC6/Mods",
                    "Mod Aviones adicionales: aviones de Project Wingman como aviones nuevos del hangar");
REXCVAR_DEFINE_STRING(ac6_aviones_adicionales_file, "mods/aviones-adicionales/aviones.pak", "AC6/Mods",
                      "Paquete del mod Aviones adicionales, relativo a la carpeta del juego");

namespace ac6::aircraft_mods {
namespace {

// 1,5 GiB: más allá de DATA01.PAC (633 MiB) y del paquete de traducción (unos 260 MiB detrás).
constexpr uint64_t kBase = 0x60000000ull;

struct Entry {
  uint32_t index, group, csize, dsize;
  uint64_t pos;
};

struct State {
  bool enabled = false;
  std::string sha;
  std::vector<Entry> entries;
  std::vector<Aircraft> aircrafts;
  std::vector<uint8_t> data;
};

State& S() {
  static State s;
  return s;
}

std::filesystem::path ExeDir() {
#if defined(_WIN32)
  wchar_t buffer[MAX_PATH * 2] = {};
  const DWORD len = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
  if (len > 0 && len < std::size(buffer)) return std::filesystem::path(buffer).parent_path();
#endif
  std::error_code ec;
  return std::filesystem::current_path(ec);
}

template <typename T>
T Le(const uint8_t* p) {
  T v{};
  std::memcpy(&v, p, sizeof(T));
  return v;
}

void PutBe32(uint8_t* p, uint32_t v) {
  p[0] = uint8_t(v >> 24);
  p[1] = uint8_t(v >> 16);
  p[2] = uint8_t(v >> 8);
  p[3] = uint8_t(v);
}

}  // namespace

bool Init() {
  State& s = S();
  if (!REXCVAR_GET(ac6_aviones_adicionales)) return false;
  std::filesystem::path p = REXCVAR_GET(ac6_aviones_adicionales_file);
  if (p.is_relative()) p = ExeDir() / p;
  std::ifstream in(p, std::ios::binary);
  if (!in) {
    REXLOG_INFO("AC6 aviones adicionales: no está {}", p.string());
    return false;
  }
  std::vector<uint8_t> file((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  const bool v2 = file.size() >= 48 && std::memcmp(file.data(), "AC6AV002", 8) == 0;
  if (file.size() < 48 || (!v2 && std::memcmp(file.data(), "AC6AV001", 8) != 0)) {
    REXLOG_ERROR("AC6 aviones adicionales: paquete no válido: {}", p.string());
    return false;
  }
  const uint32_t n = Le<uint32_t>(file.data() + 8);
  static const char* d = "0123456789abcdef";
  for (int i = 0; i < 32; ++i) {
    s.sha.push_back(d[file[16 + i] >> 4]);
    s.sha.push_back(d[file[16 + i] & 15]);
  }
  const uint32_t planes = v2 ? Le<uint32_t>(file.data() + 12) : 0;
  if (planes > 16 || 48 + size_t(planes) * 16 > file.size()) {
    REXLOG_ERROR("AC6 aviones adicionales: paquete no válido: {}", p.string());
    return false;
  }
  for (uint32_t i = 0; i < planes; ++i) {
    const uint8_t* a = file.data() + 48 + i * 16;
    s.aircrafts.push_back({Le<uint32_t>(a), Le<uint32_t>(a + 4), Le<uint32_t>(a + 8)});
  }
  const size_t list_end = 48 + size_t(planes) * 16;
  const size_t table_end = list_end + size_t(n) * 24;
  const size_t data_off = (table_end + 0xFFF) & ~size_t(0xFFF);
  if (data_off > file.size()) {
    REXLOG_ERROR("AC6 aviones adicionales: paquete incompleto: {}", p.string());
    return false;
  }
  for (uint32_t i = 0; i < n; ++i) {
    const uint8_t* e = file.data() + list_end + i * 24;
    Entry en{Le<uint32_t>(e), Le<uint32_t>(e + 4), Le<uint32_t>(e + 8), Le<uint32_t>(e + 12), Le<uint64_t>(e + 16)};
    if (data_off + en.pos + en.csize > file.size()) {
      REXLOG_ERROR("AC6 aviones adicionales: entrada {} fuera del paquete", en.index);
      return false;
    }
    s.entries.push_back(en);
  }
  s.data.assign(file.begin() + data_off, file.end());
  s.enabled = true;
  REXLOG_WARN("AC6 aviones adicionales: {} entradas de DATA ({:.1f} MB)", n, s.data.size() / 1048576.0);
  return true;
}

bool Enabled() { return S().enabled; }
const std::string& DiscTblSha() { return S().sha; }
const std::vector<Aircraft>& Aircrafts() { return S().aircrafts; }
uint64_t Base() { return kBase; }
uint64_t Size() { return S().data.size(); }
void Reject() { S().enabled = false; }

std::vector<Row> NewRows(uint32_t count) {
  std::vector<Row> out;
  const State& s = S();
  if (!s.enabled) return out;
  for (const Entry& e : s.entries)
    if (e.index >= count) out.push_back({e.index, e.group, static_cast<uint32_t>(kBase + e.pos), e.csize, e.dsize});
  std::sort(out.begin(), out.end(), [](const Row& a, const Row& b) { return a.index < b.index; });
  // Tienen que ir seguidas: una fila suelta no se podría leer.
  for (size_t i = 0; i < out.size(); ++i)
    if (out[i].index != count + i) return {};
  // AC6AV001: todas las filas nuevas son del Harrier.
  State& w = S();
  if (w.aircrafts.empty() && !out.empty()) w.aircrafts.push_back({5, count, uint32_t(out.size())});
  return out;
}

void PatchTbl(std::vector<uint8_t>& tbl) {
  State& s = S();
  if (!s.enabled || tbl.size() < 8) return;
  const uint32_t count = (uint32_t(tbl[0]) << 24) | (uint32_t(tbl[1]) << 16) | (uint32_t(tbl[2]) << 8) | tbl[3];
  for (const Entry& e : s.entries) {
    if (e.index >= count || 8 + size_t(e.index) * 16 + 16 > tbl.size()) continue;
    uint8_t* row = tbl.data() + 8 + size_t(e.index) * 16;
    PutBe32(row, e.group);
    PutBe32(row + 4, static_cast<uint32_t>(kBase + e.pos));
    PutBe32(row + 8, e.csize);
    PutBe32(row + 12, e.dsize);
  }
}

size_t Read(uint8_t* dst, size_t len, uint64_t off) {
  State& s = S();
  if (!s.enabled || off < kBase) return 0;
  const uint64_t rel = off - kBase;
  if (rel >= s.data.size()) return 0;
  const size_t n = static_cast<size_t>(std::min<uint64_t>(len, s.data.size() - rel));
  std::memcpy(dst, s.data.data() + rel, n);
  return n;
}

}  // namespace ac6::aircraft_mods
