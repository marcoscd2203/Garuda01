// Avión 16 (ver ac6_aircraft16.h).
//
// Cómo encaja sin tocar el F-2A (id 5, el «anfitrión»):
//   - DATA.TBL en memoria crece con las filas del paquete (926 modelo, 927.. pinturas).
//   - En el hangar sus recursos se piden con números que el juego no usa (3000..3003) y al leerlos
//     se cambian por las filas nuevas, así que la caché nunca los confunde con los del F-2A. En la
//     misión el juego calcula los números a partir del id 5: ahí se redirigen los 366..369.
//   - La lista del hangar recibe un nodo propio. Las compras y precios que el juego busca por id se
//     cambian por los del avión 16 solo mientras dura cada llamada y se deshacen al salir, de modo
//     que en la partida nunca queda escrito nada ajeno al F-2A.
//   - Es como un avión descargable: no se compra ni sale en la tienda; cualquier partida y cualquier
//     jugador lo tiene disponible con todas sus pinturas y armas. Solo se guarda aparte quién lo
//     lleva elegido (avion16.txt, junto a las partidas), cuando el juego guarda la suya.
#include "ac6_aircraft16.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/system/kernel_state.h>

#include "ac6_aircraft_mods.h"

REXCVAR_DEFINE_BOOL(ac6_aircraft16_log, false, "AC6/Mods", "Registra el funcionamiento del avión 16 en el hangar");
REXCVAR_DECLARE(std::string, user_data_root);

PPC_EXTERN_FUNC(__imp__rex_sub_821CC288);  // lee DATA.TBL
PPC_EXTERN_FUNC(__imp__rex_sub_821CD168);  // encola la lectura de una fila
PPC_EXTERN_FUNC(__imp__rex_sub_821D1190);  // paso de un recurso en carga
PPC_EXTERN_FUNC(__imp__rex_sub_821B5FD8);  // título: partida sin elegir
PPC_EXTERN_FUNC(__imp__rex_sub_82146160);  // hangar: entrada
PPC_EXTERN_FUNC(__imp__rex_sub_8214C6A0);  // hangar: construye la lista
PPC_EXTERN_FUNC(__imp__rex_sub_8214BFD8);  // hangar: avión o especial anterior/siguiente
PPC_EXTERN_FUNC(__imp__rex_sub_8214C300);  // hangar: pintura anterior/siguiente
PPC_EXTERN_FUNC(__imp__rex_sub_8214B918);  // hangar: confirmar o volver
PPC_EXTERN_FUNC(__imp__rex_sub_822C16F0);  // texto por nombre
PPC_EXTERN_FUNC(__imp__rex_sub_8214D810);  // hangar: datos para el menú
PPC_EXTERN_FUNC(__imp__rex_sub_820F6830);  // menú: consulta de datos por nombre

namespace ac6::aircraft16 {
namespace {

namespace fs = std::filesystem;

constexpr uint32_t kHost = 5;           // F-2A
constexpr uint32_t kMenuId = 15;        // índice que ve el menú
constexpr uint32_t kDiscRows = 926;
constexpr uint32_t kVirtual = 3000;     // números de recurso en el hangar
constexpr uint32_t kHostModel = 346 + 4 * kHost;
constexpr uint32_t kPaints = 3, kSpecials = 4, kPlayers = 5;

// DATA.TBL en memoria.
constexpr uint32_t kTblWide = 0x8293B938, kTblCount = 0x8293B950, kTblRowsWide = 0x8293B94C, kTblRows = 0x8293B958;

// Objeto del hangar.
constexpr uint32_t kHead = 120364, kNodes = 120368, kPlayer = 34308, kPlayerCount = 34304, kStage = 34312,
                   kBuying = 35990, kRowTable = 1256, kModelOf = 9014 * 4, kPaintOf = 9016 * 4, kIdOf = 9018 * 4;
// Nodo de la lista.
constexpr uint32_t kNodeSize = 52, kNext = 0, kPrev = 4, kParent = 8, kOwnedPaints = 12, kAllPaints = 16,
                   kOwnedSpecials = 20, kAllSpecials = 24, kSpecial = 28, kPaint = 32, kValue = 48;
// Ranura de la partida.
constexpr uint32_t kChoice = 8, kPaintAvail = 80 + 35 * kHost, kSpecialAvail = 605 + 4 * kHost,
                   kPaintOwned = 665 + 35 * kHost, kSpecialOwned = 1190 + 4 * kHost;
constexpr uint32_t kRowSize = 1840;

struct Slot {
  std::array<uint8_t, kPlayers> sel{};  // jugadores que lo llevan
};

std::array<Slot, 3> g_slots;
bool g_loaded = false, g_dirty = false;
fs::file_time_type g_dirty_time;
int64_t g_last_poll = 0;
std::mutex g_mutex;

uint32_t g_player = 0;       // último jugador del hangar (4 = tienda)
uint32_t g_rows = 0;         // filas nuevas en la tabla
uint32_t g_guest_nodes = 0;  // memoria propia del invitado: nodos y fila de datos
uint32_t g_guest_row = 0;
uint32_t g_node = 0;         // nodo del avión 16 en la lista actual (0 = no está)
uint32_t g_hangar = 0;       // hangar al que pertenece g_node
constexpr uint32_t kFullNameText = 2252;  // texto que lleva el nombre completo del avión 16
bool g_full_name = false;
thread_local uint32_t t_row = 0;
thread_local bool t_host_id = false;  // la consulta 228 responde el id real (5)

uint32_t Ld(uint8_t* base, uint32_t ea) { return PPC_LOAD_U32(ea); }
void St(uint8_t* base, uint32_t ea, uint32_t v) { PPC_STORE_U32(ea, v); }

uint32_t GuestAlloc(uint32_t size) { return REX_KERNEL_MEMORY()->SystemHeapAlloc(size, 0x20); }

uint32_t Context(uint8_t* base) {
  const uint32_t p = Ld(base, 0x826E4E54);
  return p ? p + 112 : 0;
}
uint32_t SlotIndex(uint8_t* base) {
  const uint32_t s = Ld(base, Context(base) + 0x243F8);
  return s < 3 ? s : 0;
}
uint32_t Record(uint8_t* base) { return Context(base) + SlotIndex(base) * 42976 + 44340; }

// --- Registro propio -----------------------------------------------------------------------------

fs::path Root() {
  const std::string root = REXCVAR_GET(user_data_root);
  return root.empty() ? rex::filesystem::GetUserFolder() / "ac6recomp" : fs::path(root);
}

template <size_t N>
void Parse(const std::string& s, std::array<uint8_t, N>& out) {
  for (size_t i = 0; i < N && i < s.size(); ++i) out[i] = s[i] == '1';
}
template <size_t N>
std::string Text(const std::array<uint8_t, N>& v) {
  std::string s;
  for (uint8_t b : v) s.push_back(b ? '1' : '0');
  return s;
}

void Load() {
  if (g_loaded) return;
  g_loaded = true;
  g_dirty = false;
  g_slots = {};
  std::ifstream in(Root() / "avion16.txt");
  std::string line;
  while (std::getline(in, line)) {
    std::istringstream is(line);
    size_t n = 0;
    std::string sel;
    if (!(is >> n >> sel) || n >= g_slots.size()) continue;
    Parse(sel, g_slots[n].sel);
  }
}

void MarkDirty() {
  g_dirty = true;
  g_dirty_time = fs::file_time_type::clock::now();
}

void Save() {
  const fs::path path = Root() / "avion16.txt", tmp = Root() / "avion16.tmp";
  {
    std::ofstream out(tmp, std::ios::trunc);
    out << "# Avion 16 (Harrier): ranura y jugadores que lo llevan\n";
    for (size_t i = 0; i < g_slots.size(); ++i) out << i << ' ' << Text(g_slots[i].sel) << '\n';
    if (!out) return;
  }
  std::error_code ec;
  fs::rename(tmp, path, ec);
  if (ec) REXLOG_ERROR("AC6 avión 16: no se pudo guardar {}", path.string());
  else g_dirty = false;
}

// Guarda la elección cuando el juego acaba de guardar la partida: así ambos van siempre a la par.
void Poll(bool now = false) {
  if (!g_dirty) return;
  const int64_t ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::steady_clock::now().time_since_epoch()).count();
  if (!now && ms - g_last_poll < 1000) return;
  g_last_poll = ms;
  std::error_code ec;
  for (const auto& profile : fs::directory_iterator(Root(), ec)) {
    const fs::path save = profile.path() / "4E4D07D1" / "00000001" / "sav_acecombat6" / "save.dat";
    std::error_code e2;
    const auto t = fs::last_write_time(save, e2);
    if (!e2 && t >= g_dirty_time) {
      Save();
      return;
    }
  }
}

Slot& Reg(uint8_t* base) {
  Load();
  return g_slots[SlotIndex(base)];
}

bool SelectedFor(uint8_t* base, uint32_t player) {
  return player < kPlayers && Reg(base).sel[player] && Ld(base, Record(base) + kChoice + 12 * player) == kHost;
}

void Select(uint8_t* base, uint32_t player, bool on) {
  if (player >= kPlayers) return;
  uint8_t& s = Reg(base).sel[player];
  if (s == uint8_t(on)) return;
  s = on;
  MarkDirty();
}

// --- Intercambio con los datos del F-2A ----------------------------------------------------------

struct {
  bool on = false;
  uint32_t record = 0, hangar = 0;
} g_swap;

// Marcas de la partida (disponible y comprado, pinturas y especiales) que se sustituyen: el avión 16
// lo tiene todo; las pinturas 3..34 del F-2A no son suyas.
constexpr struct {
  uint32_t offset, size, own;
} kFlags[] = {{kPaintAvail, 35, kPaints}, {kSpecialAvail, 4, kSpecials}, {kPaintOwned, 35, kPaints},
              {kSpecialOwned, 4, kSpecials}};
std::array<uint8_t, 78> g_saved;

void SwapIn(uint8_t* base, uint32_t hangar) {
  g_swap = {true, Record(base), hangar};
  uint32_t k = 0;
  for (const auto& f : kFlags) {
    for (uint32_t i = 0; i < f.size; ++i) {
      const uint32_t ea = g_swap.record + f.offset + i;
      g_saved[k++] = PPC_LOAD_U8(ea);
      PPC_STORE_U8(ea, i < f.own ? 1 : 0);
    }
  }
  const uint32_t table = Ld(base, hangar + kRowTable);
  if (table && g_guest_row) St(base, hangar + kRowTable, g_guest_row - kHost * kRowSize);
  else g_swap.hangar = 0;
}

uint32_t g_table = 0;  // tabla de filas original del hangar

void SwapOut(uint8_t* base) {
  uint32_t k = 0;
  for (const auto& f : kFlags)
    for (uint32_t i = 0; i < f.size; ++i) PPC_STORE_U8(g_swap.record + f.offset + i, g_saved[k++]);
  if (g_swap.hangar) St(base, g_swap.hangar + kRowTable, g_table);
  g_swap.on = false;
}

// Dentro de este ámbito el juego ve los datos del avión 16 en el sitio del F-2A.
class AsSixteen {
 public:
  AsSixteen(uint8_t* base, uint32_t hangar) : base_(base), mine_(!g_swap.on) {
    if (!mine_) return;
    g_table = Ld(base, hangar + kRowTable);
    SwapIn(base, hangar);
  }
  ~AsSixteen() {
    if (mine_ && g_swap.on) SwapOut(base_);
  }

 private:
  uint8_t* base_;
  bool mine_;
};

// Lo contrario, para las llamadas anidadas que necesitan los datos reales.
class AsStock {
 public:
  explicit AsStock(uint8_t* base) : base_(base), hangar_(g_swap.hangar), undo_(g_swap.on) {
    if (undo_) SwapOut(base_);
  }
  ~AsStock() {
    if (undo_) SwapIn(base_, hangar_);
  }

 private:
  uint8_t* base_;
  uint32_t hangar_;
  bool undo_;
};

// --- Lista del hangar ----------------------------------------------------------------------------

// Datos del avión 16: parte de la fila del F-2A.
void BuildRow(uint8_t* base, uint32_t hangar) {
  const uint32_t table = Ld(base, hangar + kRowTable);
  if (!table) return;
  if (!g_guest_row) g_guest_row = GuestAlloc(kRowSize);
  if (!g_guest_row) return;
  std::memcpy(base + g_guest_row, base + table + kHost * kRowSize, kRowSize);
  if (REXCVAR_GET(ac6_aircraft16_log)) {
    static bool once = false;
    if (!once) {
      once = true;
      for (uint32_t id = 0; id < 15; ++id) {
        const uint32_t r = table + id * kRowSize;
        std::string s;
        for (uint32_t o = 0; o < 20 + 3 * 52; o += 4) s += fmt::format("{:X} ", Ld(base, r + o));
        REXLOG_WARN("AC6 avión 16: fila {}: {}", id, s);
      }
    }
  }
}

uint32_t Head(uint8_t* base, uint32_t hangar) { return Ld(base, hangar + kHead); }
bool HeadIsMine(uint8_t* base, uint32_t hangar) {
  return g_node && g_hangar == hangar && Head(base, hangar) == g_node;
}

// Anillo doble con los valores pedidos.
uint32_t Ring(uint8_t* base, uint32_t& next, const std::vector<uint32_t>& values) {
  if (values.empty()) return 0;
  const uint32_t first = next, n = uint32_t(values.size());
  for (uint32_t i = 0; i < n; ++i) {
    const uint32_t node = first + i * kNodeSize;
    std::memset(base + node, 0, kNodeSize);
    St(base, node + kNext, first + (i + 1) % n * kNodeSize);
    St(base, node + kPrev, first + (i + n - 1) % n * kNodeSize);
    St(base, node + kParent, g_node);
    St(base, node + kValue, values[i]);
  }
  next += n * kNodeSize;
  return first;
}

uint32_t Find(uint8_t* base, uint32_t ring, uint32_t value) {
  for (uint32_t n = ring, i = 0; n && i < 40; ++i, n = Ld(base, n + kNext))
    if (Ld(base, n + kValue) == value) return n;
  return ring;
}

// Recursos del jugador: los números propios del avión 16.
void UseOwnResources(uint8_t* base, uint32_t hangar, uint32_t player) {
  if (player > 1) player = 0;
  const uint32_t paint = Ld(base, hangar + 9020 * 4 + 4 * player);
  St(base, hangar + kModelOf + 4 * player, kVirtual);
  St(base, hangar + kPaintOf + 4 * player, kVirtual + 1 + (paint < kPaints ? paint : 0));
}

// Coloca la cabeza de la lista en lo que el jugador lleva, distinguiendo los dos nodos con id 5.
void PointHead(uint8_t* base, uint32_t hangar) {
  if (!g_node || g_hangar != hangar) return;
  const uint32_t player = Ld(base, hangar + kPlayer);
  const uint32_t rec = Record(base);
  if (SelectedFor(base, player)) {
    St(base, hangar + kHead, g_node);
    St(base, g_node + kPaint, Find(base, Ld(base, g_node + kPaint), Ld(base, rec + kChoice + 4 + 12 * player)));
    St(base, g_node + kSpecial, Find(base, Ld(base, g_node + kSpecial), Ld(base, rec + kChoice + 8 + 12 * player)));
  } else if (Head(base, hangar) == g_node) {
    for (uint32_t n = Ld(base, g_node + kNext), i = 0; i < 16 && n != g_node; ++i, n = Ld(base, n + kNext)) {
      if (Ld(base, n + kValue) == kHost) {
        St(base, hangar + kHead, n);
        break;
      }
    }
  }
}

// Al entrar, el hangar cambia de avión a quien lleve una pintura sin comprar. La del avión 16 no
// consta como comprada en el F-2A, así que se marca hasta que acaba esa comprobación.
std::array<std::pair<uint32_t, uint8_t>, 2> g_masked{};

void MaskOwnership(uint8_t* base) {
  const uint32_t rec = Record(base);
  for (uint32_t j = 0; j < 2; ++j) {
    if (!SelectedFor(base, j)) continue;
    const uint32_t paint = Ld(base, rec + kChoice + 4 + 12 * j);
    if (paint >= kPaints) continue;
    const uint32_t ea = rec + kPaintOwned + paint;
    g_masked[j] = {ea, PPC_LOAD_U8(ea)};
    PPC_STORE_U8(ea, 1);
  }
}

void UnmaskOwnership(uint8_t* base) {
  for (int j = 1; j >= 0; --j) {
    if (g_masked[j].first) PPC_STORE_U8(g_masked[j].first, g_masked[j].second);
    g_masked[j] = {};
  }
}

void BuildNode(uint8_t* base, uint32_t hangar) {
  g_node = 0;
  g_hangar = hangar;
  if (PPC_LOAD_U8(hangar + kBuying)) return;  // en la tienda no sale
  std::vector<uint32_t> paints, specials;
  for (uint32_t i = 0; i < kPaints && i + 1 < g_rows; ++i) paints.push_back(i);
  const uint32_t count_sp = g_guest_row ? std::min(Ld(base, g_guest_row), kSpecials) : 3;
  for (uint32_t i = 0; i < count_sp; ++i) specials.push_back(i);
  if (paints.empty()) return;
  if (!g_guest_nodes) g_guest_nodes = GuestAlloc(kNodeSize * 16);
  if (!g_guest_nodes) return;

  const uint32_t me = g_guest_nodes;
  uint32_t next = me + kNodeSize;
  std::memset(base + me, 0, kNodeSize);
  g_node = me;
  for (uint32_t at : {kOwnedPaints, kAllPaints}) St(base, me + at, Ring(base, next, paints));
  for (uint32_t at : {kOwnedSpecials, kAllSpecials}) St(base, me + at, Ring(base, next, specials));
  St(base, me + kPaint, Ld(base, me + kOwnedPaints));
  St(base, me + kSpecial, Ld(base, me + kOwnedSpecials));
  for (uint32_t at : {36, 38, 46}) PPC_STORE_U16(me + at, uint16_t(paints.size()));
  for (uint32_t at : {40, 42, 44}) PPC_STORE_U16(me + at, uint16_t(specials.size()));
  St(base, me + kValue, kHost);

  // Detrás del último avión del juego.
  const uint32_t head = Head(base, hangar), count = Ld(base, hangar + kNodes);
  if (!head || !count) {
    St(base, me + kNext, me);
    St(base, me + kPrev, me);
    St(base, hangar + kHead, me);
  } else {
    uint32_t last = head;
    for (uint32_t n = head, i = 0; i < count; ++i, n = Ld(base, n + kNext))
      if (Ld(base, n + kValue) > Ld(base, last + kValue)) last = n;
    const uint32_t after = Ld(base, last + kNext);
    St(base, me + kPrev, last);
    St(base, me + kNext, after);
    St(base, last + kNext, me);
    St(base, after + kPrev, me);
  }
  St(base, hangar + kNodes, count + 1);
}

// Tras mover la lista: apunta la elección y, si toca, los recursos propios.
void AfterMove(uint8_t* base, uint32_t hangar) {
  const uint32_t player = Ld(base, hangar + kPlayer);
  g_player = player;
  const bool mine = HeadIsMine(base, hangar);
  Select(base, player, mine);
  if (mine) UseOwnResources(base, hangar, player);
}

// --- Nombre --------------------------------------------------------------------------------------

// Los menús traen los nombres de los aviones en los textos 978 + id; el 993 está sin usar («----»).
void PatchName(uint8_t* base, uint32_t fhm, uint32_t size) {
  auto u32 = [&](uint32_t ea) { return PPC_LOAD_U32(ea); };
  auto child = [&](uint32_t f, uint32_t i, uint32_t& len) -> uint32_t {
    if (PPC_LOAD_U32(f) != 0x46484D20) return 0;
    const uint32_t n = u32(f + 0x10);
    if (i >= n || n > 4096) return 0;
    len = u32(f + 0x14 + 4 * n + 4 * i);
    return f + u32(f + 0x14 + 4 * i);
  };
  uint32_t len = size;
  uint32_t t = child(fhm, 0, len);
  if (!t || !(t = child(t, 0, len))) return;
  uint32_t rec_len = 0, map_len = 0, text_len = 0;
  const uint32_t rec = child(t, 1, rec_len), map = child(t, 2, map_len), text = child(t, 5, text_len);
  if (!rec || !map || !text || rec_len < 994 * 32) return;
  const uint32_t id = 978 + kMenuId;
  if (PPC_LOAD_U16(rec + id * 32) != 4) {
    REXLOG_WARN("AC6 avión 16: el texto {} no es el esperado", id);
    return;
  }
  const uint32_t dst = text + u32(rec + id * 32 + 4) * 2;
  // Código de cada letra: el de la misma fuente que usa el nombre del F-15E y sus vecinos.
  const uint32_t ref = PPC_LOAD_U16(dst);  // '-'
  std::array<uint16_t, 4> code{};
  const char* name = "AV-8";
  const uint32_t n = map_len / 8;
  for (int c = 0; c < 4; ++c) {
    uint32_t best = ~0u;
    for (uint32_t i = 0; i < n; ++i) {
      if (PPC_LOAD_U16(map + i * 8) != uint16_t(name[c])) continue;
      const uint32_t dist = i > ref ? i - ref : ref - i;
      if (dist < best) {
        best = dist;
        code[c] = uint16_t(i);
      }
    }
    if (best == ~0u) return;
  }
  for (int c = 0; c < 4; ++c) PPC_STORE_U16(dst + c * 2, code[c]);
  REXLOG_INFO("AC6 avión 16: nombre puesto en el menú");

  // Nombre completo (pantalla de espera y ficha): el juego lo pide con la etiqueta H50000_1xx
  // (100 + id), textos 2237..2251. H50000_115 no existe y cae en «VERY EASY» (400). El texto 2252
  // («----», tras la lista y sin uso) pasa a apuntar a memoria propia con el nombre del Harrier y la
  // etiqueta se redirige a él (rex_sub_822C16F0). Solo en el bloque inglés (3974 textos), el que se ve.
  if (rec_len < (kFullNameText + 1) * 32 || PPC_LOAD_U16(rec + 2237 * 32) != 21) return;
  static const char16_t kFull[] = u"AV-8B Harrier Ⅱ";
  constexpr uint32_t kLen = sizeof(kFull) / 2 - 1;
  const uint32_t ref_full = PPC_LOAD_U16(text + u32(rec + 2237 * 32 + 4) * 2);  // 'F' de «F-16C Fighting Falcon»
  std::array<uint16_t, kLen> full{};
  for (uint32_t c = 0; c < kLen; ++c) {
    uint32_t best = ~0u;
    for (uint32_t i = 0; i < n; ++i) {
      if (PPC_LOAD_U16(map + i * 8) != uint16_t(kFull[c])) continue;
      const uint32_t dist = i > ref_full ? i - ref_full : ref_full - i;
      if (dist < best) {
        best = dist;
        full[c] = uint16_t(i);
      }
    }
    if (best == ~0u) {
      REXLOG_WARN("AC6 avión 16: falta la letra {:04X} para el nombre completo", uint32_t(kFull[c]));
      return;
    }
  }
  const uint32_t buf = GuestAlloc(kLen * 2 + 2);
  if (!buf) return;
  for (uint32_t c = 0; c < kLen; ++c) PPC_STORE_U16(buf + c * 2, full[c]);
  PPC_STORE_U16(buf + kLen * 2, 0);
  const uint32_t r = rec + kFullNameText * 32;
  for (uint32_t b = 0; b < 32; b += 4) PPC_STORE_U32(r + b, u32(rec + 2251 * 32 + b));  // mismo formato que el CFA-44
  PPC_STORE_U16(r, uint16_t(kLen));
  PPC_STORE_U32(r + 4, (buf - text) / 2);  // desplazamiento en letras (aritmética de 32 bits, como el juego)
  g_full_name = true;
  REXLOG_INFO("AC6 avión 16: nombre completo puesto");
}

}  // namespace

bool Available() { return g_rows != 0; }

bool Selected(uint8_t* base) {
  if (!g_rows || !Context(base)) return false;
  std::lock_guard lock(g_mutex);
  return SelectedFor(base, g_player < 2 ? g_player : 0);
}

static void TraceStack(PPCContext& ctx, uint8_t* base, uint32_t what) {
  if (!REXCVAR_GET(ac6_aircraft16_log)) return;
  static std::set<uint32_t> seen;
  if (!seen.insert(what * 100 + ctx.r6.u32 % 100).second) return;
  std::string s;
  uint32_t sp = ctx.r1.u32;
  for (int i = 0; i < 14 && sp > 0x10000 && (sp & 0xFFFF) != 0; ++i) {
    const uint32_t up = PPC_LOAD_U32(sp);
    if (up <= sp) break;
    s += fmt::format("{:08X} ", PPC_LOAD_U32(up - 8));
    sp = up;
  }
  REXLOG_WARN("AC6 avión 16: consulta {} r6={} pila {:08X} {}", what, ctx.r6.u32, uint32_t(ctx.lr), s);
}

bool SelectionStat(PPCContext& ctx, uint8_t* base, GuestFunc original) {
  if (!g_rows) return false;
  TraceStack(ctx, base, ctx.r4.u32);
  Poll();
  const uint32_t hangar = ctx.r3.u32, what = ctx.r4.u32, out = ctx.r5.u32, index = ctx.r6.u32;
  if (what == 220) {
    if (index != kMenuId) return false;
    if (out) St(base, out, PPC_LOAD_U8(hangar + kBuying) ? 0 : kPaints);
    ctx.r3.u64 = 1;
    return true;
  }
  if (what == 228) {
    if (t_host_id || !SelectedFor(base, index)) return false;
    if (out) St(base, out, kMenuId);
    ctx.r3.u64 = 1;
    return true;
  }
  if (what >= 221 && what <= 223 && SelectedFor(base, index)) {
    // Arma especial del jugador (STANDBY): con el id 5 y la fila del avión 16, no con la 15, que no existe.
    AsSixteen swap(base, hangar);
    t_host_id = true;
    original(ctx, base);
    t_host_id = false;
    return true;
  }
  if (!HeadIsMine(base, hangar)) return false;
  AsSixteen swap(base, hangar);
  original(ctx, base);
  return true;
}

}  // namespace ac6::aircraft16

using namespace ac6::aircraft16;

PPC_FUNC_IMPL(rex_sub_821CC288) {
  PPC_FUNC_PROLOGUE();
  __imp__rex_sub_821CC288(ctx, base);
  const uint32_t count = PPC_LOAD_U32(kTblCount) & 0x3FFFFFFF;
  if (count != kDiscRows || g_rows) return;
  const auto rows = ac6::aircraft_mods::NewRows(count);
  if (rows.empty()) return;
  const uint32_t field = PPC_LOAD_U8(kTblWide) ? kTblRowsWide : kTblRows;
  const uint32_t old = PPC_LOAD_U32(field);
  const uint32_t table = GuestAlloc(uint32_t((count + rows.size()) * 16));
  if (!table) return;
  std::memcpy(base + table, base + old, count * 16);
  for (const auto& r : rows) {
    const uint32_t ea = table + r.index * 16;
    PPC_STORE_U32(ea, r.group);
    PPC_STORE_U32(ea + 4, r.pos);
    PPC_STORE_U32(ea + 8, r.csize);
    PPC_STORE_U32(ea + 12, r.dsize);
  }
  PPC_STORE_U32(field, table);
  PPC_STORE_U32(kTblCount, uint32_t(count + rows.size()));
  g_rows = uint32_t(rows.size());
  REXLOG_WARN("AC6 avión 16: {} filas nuevas de DATA", g_rows);
}

PPC_FUNC_IMPL(rex_sub_821CD168) {
  PPC_FUNC_PROLOGUE();
  const uint32_t number = ctx.r4.u32;
  if (!g_rows || !number) {
    __imp__rex_sub_821CD168(ctx, base);
    return;
  }
  const uint32_t old = PPC_LOAD_U32(number);
  uint32_t row = t_row;
  if (!row && old >= kHostModel && old < kHostModel + g_rows && Selected(base)) row = kDiscRows + old - kHostModel;
  if (row) PPC_STORE_U32(number, row);
  if (row && REXCVAR_GET(ac6_aircraft16_log)) REXLOG_WARN("AC6 avión 16: recurso {} -> fila {}", old, row);
  __imp__rex_sub_821CD168(ctx, base);
  if (row) PPC_STORE_U32(number, old);
}

PPC_FUNC_IMPL(rex_sub_821D1190) {
  PPC_FUNC_PROLOGUE();
  if (!g_rows) {
    __imp__rex_sub_821D1190(ctx, base);
    return;
  }
  const uint32_t node = ctx.r3.u32;
  const uint32_t number = PPC_LOAD_U32(node + 16);
  const bool mine = number >= kVirtual && number < kVirtual + g_rows;
  if (mine) {
    PPC_STORE_U32(node + 16, kHostModel + number - kVirtual);
    t_row = kDiscRows + number - kVirtual;
  }
  const uint32_t state = PPC_LOAD_U32(node + 12);
  __imp__rex_sub_821D1190(ctx, base);
  if (mine) {
    t_row = 0;
    PPC_STORE_U32(node + 16, number);
  }
  if (number >= 2 && number <= 8 && ctx.r3.s32 == 1 && state != 0) {
    const uint32_t buffer = PPC_LOAD_U32(node + 4);
    if (buffer) PatchName(base, buffer, PPC_LOAD_U32(node + 20));
  }
}

PPC_FUNC_IMPL(rex_sub_822C16F0) {
  PPC_FUNC_PROLOGUE();
  const uint32_t name = ctx.r4.u32, table = ctx.r3.u32;
  const uint32_t lr = uint32_t(ctx.lr);
  __imp__rex_sub_822C16F0(ctx, base);
  if (g_rows && g_full_name && std::strcmp(reinterpret_cast<const char*>(base + name), "H50000_115") == 0)
    ctx.r3.s64 = kFullNameText;
  if (g_rows && REXCVAR_GET(ac6_aircraft16_log)) {
    const char* s = reinterpret_cast<const char*>(base + name);
    static std::set<std::string> seen;
    static std::mutex m;
    std::lock_guard lock(m);
    if (seen.insert(s).second || std::strncmp(s, "H50000_6", 8) == 0) {
      std::string st;
      uint32_t sp = ctx.r1.u32;
      for (int i = 0; i < 10 && sp > 0x10000 && (sp & 0xFFFF) != 0; ++i) {
        const uint32_t up = PPC_LOAD_U32(sp);
        if (up <= sp) break;
        st += fmt::format("{:08X} ", PPC_LOAD_U32(up - 8));
        sp = up;
      }
      REXLOG_WARN("AC6 avión 16: texto «{}» -> {} (tabla {:08X}, desde {:08X}) pila {}", s, ctx.r3.s32, table, lr, st);
    }
  }
}

PPC_FUNC_IMPL(rex_sub_820F6830) {
  PPC_FUNC_PROLOGUE();
  const uint32_t out = ctx.r4.u32, q = ctx.r6.u32;
  __imp__rex_sub_820F6830(ctx, base);
  if (!g_rows || !REXCVAR_GET(ac6_aircraft16_log)) return;
  const uint32_t name = PPC_LOAD_U32(q);
  if (name < 0x10000) return;
  char n[8] = {};
  for (int i = 0; i < 7; ++i) { n[i] = char(PPC_LOAD_U8(name + i)); if (!n[i]) break; }
  const std::string key = fmt::format("{}/{}/{}", n, PPC_LOAD_U32(q + 4), PPC_LOAD_U32(out));
  static std::set<std::string> seen;
  static std::mutex m;
  std::lock_guard lock(m);
  if (seen.insert(key).second) REXLOG_WARN("AC6 avión 16: dato {}", key);
}

PPC_FUNC_IMPL(rex_sub_821B5FD8) {
  PPC_FUNC_PROLOGUE();
  if (g_rows) {
    // De vuelta en el título: lo que no se guardó se pierde, como en la partida.
    Poll(true);
    g_loaded = false;
  }
  __imp__rex_sub_821B5FD8(ctx, base);
}

PPC_FUNC_IMPL(rex_sub_82146160) {
  PPC_FUNC_PROLOGUE();
  if (!g_rows) {
    __imp__rex_sub_82146160(ctx, base);
    return;
  }
  g_node = 0;
  MaskOwnership(base);
  __imp__rex_sub_82146160(ctx, base);
  UnmaskOwnership(base);
}

PPC_FUNC_IMPL(rex_sub_8214C6A0) {
  PPC_FUNC_PROLOGUE();
  if (!g_rows) {
    __imp__rex_sub_8214C6A0(ctx, base);
    return;
  }
  const uint32_t hangar = ctx.r3.u32;
  UnmaskOwnership(base);
  AsStock stock(base);
  __imp__rex_sub_8214C6A0(ctx, base);
  BuildRow(base, hangar);
  BuildNode(base, hangar);
  const uint32_t player = PPC_LOAD_U32(hangar + kPlayer);
  g_player = player;
  if (!g_node) return;
  PointHead(base, hangar);
  if (HeadIsMine(base, hangar)) UseOwnResources(base, hangar, player);
  for (uint32_t j = 0; j < 2 && player < 2; ++j)
    if (j < PPC_LOAD_U32(hangar + kPlayerCount) && SelectedFor(base, j)) UseOwnResources(base, hangar, j);
  if (REXCVAR_GET(ac6_aircraft16_log))
    REXLOG_WARN("AC6 avión 16: lista de {} aviones, jugador {}, fase {}, tienda {}, cabeza {}",
                PPC_LOAD_U32(hangar + kNodes), player, PPC_LOAD_U32(hangar + kStage), PPC_LOAD_U8(hangar + kBuying),
                HeadIsMine(base, hangar) ? "Harrier" : std::to_string(PPC_LOAD_U32(Head(base, hangar) + kValue)));
}

namespace {
void Move(PPCContext& ctx, uint8_t* base, GuestFunc original) {
  const uint32_t hangar = ctx.r3.u32;
  if (!g_rows) {
    original(ctx, base);
    return;
  }
  AsStock stock(base);
  original(ctx, base);
  if (g_node && g_hangar == hangar) AfterMove(base, hangar);
}
}  // namespace

PPC_FUNC_IMPL(rex_sub_8214BFD8) {
  PPC_FUNC_PROLOGUE();
  Move(ctx, base, __imp__rex_sub_8214BFD8);
}

PPC_FUNC_IMPL(rex_sub_8214C300) {
  PPC_FUNC_PROLOGUE();
  Move(ctx, base, __imp__rex_sub_8214C300);
}

PPC_FUNC_IMPL(rex_sub_8214B918) {
  PPC_FUNC_PROLOGUE();
  const uint32_t hangar = ctx.r3.u32;
  if (!g_rows || !g_node || g_hangar != hangar) {
    __imp__rex_sub_8214B918(ctx, base);
    return;
  }
  AsStock stock(base);
  AfterMove(base, hangar);
  __imp__rex_sub_8214B918(ctx, base);
  g_player = PPC_LOAD_U32(hangar + kPlayer);
  PointHead(base, hangar);
}

PPC_FUNC_IMPL(rex_sub_8214D810) {
  PPC_FUNC_PROLOGUE();
  const uint32_t hangar = ctx.r3.u32, what = ctx.r4.u32, out = ctx.r5.u32;
  if (!g_rows) {
    __imp__rex_sub_8214D810(ctx, base);
    return;
  }
  TraceStack(ctx, base, what);
  const bool mine = HeadIsMine(base, hangar);
  if (mine) {
    AsSixteen swap(base, hangar);
    __imp__rex_sub_8214D810(ctx, base);
  } else {
    __imp__rex_sub_8214D810(ctx, base);
  }
  if (what == 214 && out && !PPC_LOAD_U8(hangar + kBuying)) PPC_STORE_U32(out, 16);
  if (what == 215 && out && mine) PPC_STORE_U32(out, kMenuId);
}
