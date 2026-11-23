// Renderer nativo, fase 4a: verificación en vivo del estado reconstruido desde el dispositivo.
//
// El hilo del juego, tras cada draw, lee del dispositivo los registros mapeados y los encola con
// la cantidad del draw. El procesador de comandos ejecuta los draws en el mismo orden: en cada
// uno, si la cantidad coincide con la cabeza de la cola, compara registro a registro; si no, es
// un draw interno de D3D (Clear, etc.) sin pareja. Cada 5 s se registra el resultado y, para los
// primeros draws distintos, qué registros difieren.

#include "ac6_native_state.h"

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>

#include <fmt/format.h>

#include <array>
#include <bitset>
#include <chrono>
#include <deque>
#include <mutex>
#include <set>
#include <string>
#include <vector>

REXCVAR_DEFINE_BOOL(ac6_native_verify, false, "AC6/Testing",
                    "Renderer nativo: compara el estado de cada draw leído del dispositivo D3D con "
                    "los registros del procesador de comandos");


namespace ac6::native {
namespace {

struct Entry {
  uint32_t count;
  uint32_t prim;
  bool indexed;
  uint32_t start;                     // primer índice
  uint32_t index_address;             // dirección física de los índices del draw
  // D3DSurface del draw: {SURFACE_INFO, COLOR_INFO o DEPTH_INFO}; vacío si no hay.
  bool has_rt0 = false, has_ds = false;
  uint32_t rt0_surface = 0, rt0_info = 0, ds_surface = 0, ds_info = 0;
  uint64_t print;                     // huella de registros clave (para emparejar)
  std::vector<uint32_t> values;       // en el orden de ForEachMappedRegister
  std::bitset<0x800> literal;         // constantes ALU que ponen los literales de los shaders
};

// Registros de la huella: programa de shaders, superficie y color, profundidad, blend,
// antialiasing y el fetch de vértices del draw.
constexpr uint32_t kPrintRegs[] = {0x2180, 0x2000, 0x2001, 0x2002, 0x2200, 0x2201, 0x2301, 0x48BE};
constexpr size_t kLookahead = 256;

uint64_t Mix(uint64_t h, uint32_t v) {
  h ^= v;
  h *= 0x100000001B3ull;
  return h;
}

constexpr size_t kMaxQueue = 20000;

std::mutex g_mutex;
std::deque<Entry> g_queue;
std::vector<uint32_t> g_regs;  // registro de cada posición
uint64_t g_matched = 0, g_different = 0, g_cp_unpaired = 0, g_dropped = 0, g_replayed = 0,
         g_guest_skipped = 0, g_literal_draws = 0, g_literal_values = 0, g_prim_different = 0,
         g_indexed = 0, g_index_different = 0;
uint64_t g_surface_checked = 0, g_surface_different = 0;
int g_detail_logs = 0;
int64_t g_last_report_us = 0;

int64_t NowUs() {
  return std::chrono::duration_cast<std::chrono::microseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

void EnsureRegs() {
  if (!g_regs.empty()) return;
  ForEachMappedRegister([](uint32_t reg, uint32_t) { g_regs.push_back(reg); });
}

void MaybeReport() {
  const int64_t now = NowUs();
  if (g_last_report_us == 0) g_last_report_us = now;
  if (now - g_last_report_us < 5'000'000) return;
  g_last_report_us = now;
  const uint64_t total = g_matched + g_different;
  REXLOG_WARN(
      "AC6 nativo: {} draws comparados ({} de bandas repetidas del tiling), {:.3f} % con el "
      "estado idéntico ({} con literales del shader, {} valores); {} con otra primitiva; "
      "{} de {} con otros índices; {} draws del CP sin pareja, {} del juego sin pareja, {} "
      "descartados",
      total, g_replayed, total ? 100.0 * double(g_matched) / double(total) : 0.0,
      g_literal_draws, g_literal_values, g_prim_different, g_index_different, g_indexed,
      g_cp_unpaired, g_guest_skipped, g_dropped);
  REXLOG_WARN("AC6 nativo: superficies de {} draws, {} distintas", g_surface_checked,
              g_surface_different);
}

// Pone en e.values las constantes literales del objeto shader (ver ac6_native_state.h).
void ApplyShaderLiterals(Entry& e, const uint8_t* base, uint32_t object, uint32_t header_offset,
                         uint32_t literal_base_offset) {
  if (!object) return;
  const auto u32 = [&](uint32_t a) { return rex::memory::load_and_swap<uint32_t>(base + a); };
  const auto u16 = [&](uint32_t a) { return rex::memory::load_and_swap<uint16_t>(base + a); };
  const uint32_t header = object + header_offset;
  const uint32_t rel = u32(header + 20);
  if (!rel) return;
  const uint32_t table = header + rel;
  const uint32_t literal_base = u32(object + literal_base_offset);
  const uint32_t bytes = u32(table + 16);
  if (bytes > 0x1000) return;
  for (uint32_t at = table + 20; at + 8 <= table + 20 + bytes; at += 8) {
    const uint32_t first = uint32_t(u16(at)) * 4, words = u16(at + 2), offset = u32(at + 4);
    if (!words) break;  // como 0x821ED020
    for (uint32_t k = 0; k < words && first + k < 0x800; ++k) {
      e.values[AluPosition(0x4000 + first + k)] = u32(literal_base + offset + 4 * k);
      e.literal.set(first + k);
    }
  }
}

}  // namespace

void OnGuestDraw(uint32_t device, uint32_t prim, bool indexed, uint32_t start, uint32_t count,
                 const uint8_t* base) {
  if (!REXCVAR_GET(ac6_native_verify) || !device) return;
  Entry e;
  e.count = count;
  e.prim = prim;
  e.indexed = indexed;
  e.start = start;
  {
    const auto u32 = [&](uint32_t a) { return rex::memory::load_and_swap<uint32_t>(base + a); };
    const uint32_t rt0 = u32(device + kDevRenderTargets), ds = u32(device + kDevDepthStencil);
    if ((e.has_rt0 = rt0 != 0)) {
      e.rt0_surface = u32(rt0 + kSurfaceInfo);
      e.rt0_info = u32(rt0 + kSurfaceEdramInfo);
    }
    if ((e.has_ds = ds != 0)) {
      e.ds_surface = u32(ds + kSurfaceInfo);
      e.ds_info = u32(ds + kSurfaceEdramInfo);
    }
  }
  const uint32_t ib = rex::memory::load_and_swap<uint32_t>(base + device + kDevIndexBuffer);
  e.index_address =
      indexed && ib ? GpuPhysical(rex::memory::load_and_swap<uint32_t>(base + ib + kIndexBufferData))
                    : 0;
  e.values.reserve(2400);
  ForEachMappedRegister([&](uint32_t, uint32_t offset) {
    e.values.push_back(rex::memory::load_and_swap<uint32_t>(base + device + offset));
  });
  static const std::vector<uint32_t> print_offsets = [] {
    std::vector<uint32_t> out;
    for (uint32_t k : kPrintRegs)
      ForEachMappedRegister([&](uint32_t reg, uint32_t offset) {
        if (reg == k) out.push_back(offset);
      });
    return out;
  }();
  e.print = 0xCBF29CE484222325ull ^ count;
  for (uint32_t offset : print_offsets)
    e.print = Mix(e.print, rex::memory::load_and_swap<uint32_t>(base + device + offset));
  ApplyShaderLiterals(e, base, rex::memory::load_and_swap<uint32_t>(base + device + kDevVertexShader),
                      kVsHeader, kVsLiteralBase);
  ApplyShaderLiterals(e, base, rex::memory::load_and_swap<uint32_t>(base + device + kDevPixelShader),
                      kPsHeader, kPsLiteralBase);
  std::lock_guard lock(g_mutex);
  EnsureRegs();
  if (g_queue.size() >= kMaxQueue) {
    g_queue.pop_front();
    ++g_dropped;
  }
  g_queue.push_back(std::move(e));
}

namespace {

constexpr uint64_t kNoTiling = 0xFFFFFFFFull;
constexpr size_t kMaxHistory = 16384;
std::deque<Entry> g_history;     // draws ya comparados (para las bandas siguientes del tiling)
uint64_t g_history_base = 0;     // índice absoluto de g_history.front()
uint64_t g_bin = kNoTiling;
uint64_t g_tile_start = 0;       // índice absoluto del primer draw de la primera banda
int64_t g_replay = -1;           // índice absoluto del siguiente draw de la banda repetida

void Compare(const Entry& e, uint32_t prim, uint32_t count, uint32_t index_base,
             uint32_t index_size, const uint32_t* values) {
  if (prim != e.prim) ++g_prim_different;
  // Superficies: solo las enlazadas (sin superficie el registro guarda un valor viejo sin uso).
  if (e.has_rt0 || e.has_ds) {
    ++g_surface_checked;
    const bool rt_ok = !e.has_rt0 || (e.rt0_surface == values[0x2000] && e.rt0_info == values[0x2001]);
    const bool ds_ok = !e.has_ds || (e.ds_surface == values[0x2000] && e.ds_info == values[0x2002]);
    if (!rt_ok || !ds_ok) {
      if (g_surface_different++ < 8)
        REXLOG_WARN("AC6 nativo: superficie distinta en un draw de {}: CP 0x{:08X}/0x{:08X}/0x{:08X}, "
                    "RT0 0x{:08X}/0x{:08X}, DS 0x{:08X}/0x{:08X}",
                    count, values[0x2000], values[0x2001], values[0x2002], e.rt0_surface,
                    e.rt0_info, e.ds_surface, e.ds_info);
    }
  }
  if (e.indexed && index_base) {
    ++g_indexed;
    if (e.index_address + e.start * index_size != index_base) {
      if (g_index_different++ < 8)
        REXLOG_WARN("AC6 nativo: índices en 0x{:08X} (x{}), del dispositivo 0x{:08X} + {}",
                    index_base, index_size, e.index_address, e.start);
    }
  }
  static std::set<uint64_t> seen_sets;
  std::string diff;
  int ndiff = 0, nliteral = 0, nliteral_ok = 0;
  uint64_t set_key = 0xCBF29CE484222325ull;
  for (size_t i = 0; i < g_regs.size(); ++i) {
    const uint32_t reg = g_regs[i];
    const bool literal = reg >= 0x4000 && reg < 0x4800 && e.literal.test(reg - 0x4000);
    if (literal) ++nliteral;
    if (VerifyExcluded(reg) || values[reg] == e.values[i]) {
      if (literal) ++nliteral_ok;
      continue;
    }
    // Un literal que el shader actual no pone queda del shader anterior: no se usa.
    if (ShaderLiteral(reg) && !literal) continue;
    set_key = Mix(set_key, reg);
    if (++ndiff <= 8)
      diff += fmt::format(" 0x{:04X}: disp 0x{:08X} CP 0x{:08X};", reg, e.values[i], values[reg]);
  }
  if (ndiff == 0) {
    ++g_matched;
    if (nliteral) ++g_literal_draws;
    g_literal_values += nliteral_ok;
  } else {
    ++g_different;
    // Una línea por cada combinación nueva de registros distintos (hasta 30).
    if (g_detail_logs < 30 && seen_sets.insert(set_key).second) {
      ++g_detail_logs;
      REXLOG_WARN("AC6 nativo: draw de {} con {} registros distintos (banda {}):{}", count, ndiff,
                  g_replay >= 0 ? "repetida" : "primera", diff);
    }
  }
}

}  // namespace

void OnCpDraw(uint32_t prim, uint32_t count, uint32_t index_base, uint32_t index_size,
              const uint32_t* values, uint64_t bin_select) {
  if (!REXCVAR_GET(ac6_native_verify)) return;
  uint64_t print = 0xCBF29CE484222325ull ^ count;
  for (uint32_t k : kPrintRegs) print = Mix(print, values[k]);
  std::lock_guard lock(g_mutex);
  const uint64_t next_abs = g_history_base + g_history.size();
  if (bin_select != g_bin) {
    if (bin_select == kNoTiling) {
      g_replay = -1;
    } else if (g_bin == kNoTiling) {
      g_tile_start = next_abs;  // primera banda: los draws salen de la cola
      g_replay = -1;
    } else {
      g_replay = int64_t(g_tile_start);  // otra banda: repite los de la primera
    }
    g_bin = bin_select;
  }
  if (g_replay >= 0) {
    if (uint64_t(g_replay) < g_history_base || uint64_t(g_replay) >= next_abs) {
      g_replay = -1;
    } else {
      const Entry& e = g_history[size_t(uint64_t(g_replay) - g_history_base)];
      if (e.print != print) {
        ++g_cp_unpaired;
      } else {
        Compare(e, prim, count, index_base, index_size, values);
        ++g_replayed;
        ++g_replay;
      }
      MaybeReport();
      return;
    }
  }
  // Busca el draw del juego con esta huella cerca de la cabeza; los anteriores no llegaron al CP
  // con su estado (o con su cantidad) y se descartan.
  size_t found = kLookahead;
  for (size_t i = 0; i < g_queue.size() && i < kLookahead; ++i)
    if (g_queue[i].print == print) {
      found = i;
      break;
    }
  if (found == kLookahead) {
    ++g_cp_unpaired;
    MaybeReport();
    return;
  }
  for (size_t i = 0; i < found; ++i) g_queue.pop_front();
  g_guest_skipped += found;
  Compare(g_queue.front(), prim, count, index_base, index_size, values);
  g_history.push_back(std::move(g_queue.front()));
  g_queue.pop_front();
  if (g_history.size() > kMaxHistory) {
    g_history.pop_front();
    ++g_history_base;
  }
  MaybeReport();
}

// Resolves: cada copia del CP debe escribir en una textura que el juego acaba de resolver, en
// su base o, con el tiling predicado, desplazada por la banda. Sin emparejar uno a uno: una
// llamada a Resolve puede dar una copia por banda.
namespace {
constexpr uint32_t kMaxResolveWindow = 64;
constexpr uint32_t kMaxResolveSpan = 0x800000;  // desplazamiento de banda máximo aceptado
std::mutex g_resolve_mutex;
std::deque<uint32_t> g_resolved;  // base física de las últimas texturas de destino
uint64_t g_cp_copies = 0, g_copies_at_base = 0, g_copies_inside = 0;
}  // namespace

void OnGuestResolve(uint32_t device, uint32_t, uint32_t dest_texture, const uint8_t* base) {
  if (!REXCVAR_GET(ac6_native_verify) || !device || !dest_texture) return;
  const uint32_t word = rex::memory::load_and_swap<uint32_t>(base + dest_texture + kTextureBase);
  std::lock_guard lock(g_resolve_mutex);
  g_resolved.push_back(GpuPhysical(word & 0xFFFFF000) & 0xFFFFF000);
  if (g_resolved.size() > kMaxResolveWindow) g_resolved.pop_front();
}

void OnCpCopy(const uint32_t* values) {
  if (!REXCVAR_GET(ac6_native_verify)) return;
  const uint32_t dest = values[0x2319];
  std::lock_guard lock(g_resolve_mutex);
  ++g_cp_copies;
  bool at_base = false, inside = false;
  for (uint32_t tex : g_resolved) {
    at_base |= tex == (dest & 0xFFFFF000);
    inside |= dest >= tex && dest - tex < kMaxResolveSpan;
  }
  g_copies_at_base += at_base;
  g_copies_inside += inside;
  if (!inside) {
    static int logs = 0;
    if (logs++ < 8)
      REXLOG_WARN("AC6 nativo: copia del CP sin resolve del juego: destino 0x{:08X}, control "
                  "0x{:08X}, superficie 0x{:08X}",
                  dest, values[0x2318], values[0x2000]);
  }
  static int64_t last = 0;
  const int64_t now = NowUs();
  if (now - last < 5'000'000) return;
  last = now;
  REXLOG_WARN("AC6 nativo: {} copias del CP; {} en la base de una textura resuelta por el juego, "
              "{} dentro de ella (con las bandas)",
              g_cp_copies, g_copies_at_base, g_copies_inside);
}

}  // namespace ac6::native
