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
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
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
PPC_EXTERN_FUNC(__imp__rex_sub_821C2B10);  // hangar: modelo del suelo («k_...») de cada especial por recurso y casilla
PPC_EXTERN_FUNC(__imp__rex_sub_821C2DC8);  // hangar: ídem de los misiles de serie
PPC_EXTERN_FUNC(__imp__rex_sub_820F6778);  // menú: consulta de datos por nombre, sin índice
PPC_EXTERN_FUNC(__imp__rex_sub_822275C0);  // arma especial de un avión por casilla
PPC_EXTERN_FUNC(__imp__rex_sub_821B7620);  // misión: munición inicial
PPC_EXTERN_FUNC(rex_sub_82230A68);         // misión: reinicia la fijación de blancos
PPC_EXTERN_FUNC(rex_sub_822322E0);         // misión: monta las armas de la casilla elegida
PPC_EXTERN_FUNC(rex_sub_8222CF38);         // misión: cuentas de munición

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
  // Primera arma especial elegida por cada jugador (la segunda la guarda el juego en su partida); 0xFF = ninguna.
  std::array<uint8_t, kPlayers> first{0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
};

// Repertorio del Harrier, por casilla: ids de arma del juego (4 XMA4, 11 XAGM, 0 UGB) y munición.
// Ids comprobados con la tabla avión × casilla (rex_sub_822275C0) y la lista de especiales de cada avión.
constexpr std::array<uint32_t, 3> kRepertoire = {4, 11, 0};
constexpr std::array<uint32_t, 3> kRepCount = {52, 32, 40};
constexpr std::array<const char*, 3> kRepName = {"XMA4", "XAGM", "UGB"};

std::array<Slot, 3> g_slots;
bool g_loaded = false, g_dirty = false;
fs::file_time_type g_dirty_time;
int64_t g_last_poll = 0;
std::mutex g_mutex;

uint32_t g_player = 0;       // último jugador del hangar (4 = tienda)
uint32_t g_rows = 0;         // filas nuevas en la tabla
uint32_t g_guest_nodes = 0;  // memoria propia del invitado: nodos y fila de datos
uint32_t g_guest_row = 0;
uint32_t g_swap_rows = 0;    // copia de la tabla con la fila del avión 16 también en la del anfitrión
uint32_t g_node = 0;         // nodo del avión 16 en la lista actual (0 = no está)
uint32_t g_hangar = 0;       // hangar al que pertenece g_node
constexpr uint32_t kFullNameText = 2252;  // texto que lleva el nombre completo del avión 16
bool g_full_name = false;
// El guion del menú pidió el id del avión elegido y era el 16: se le dio el del anfitrión (sus especiales).
bool g_menu_guest = false;
// Textos por id que el guion carga todos al entrar y elige por id: nombre corto (2253..2267, H50000_3xx) y
// descripción larga (2363..2377). El registro del texto del anfitrión se cambia por el del Harrier
// mientras el menú lo tiene elegido.
constexpr std::u16string_view kShortName = u"AV-8B";
constexpr std::u16string_view kLongDescription =
    u"The AV-8B Harrier II is a V/STOL attack aircraft. Its\n"
    u"four swiveling nozzles let it take off and land\n"
    u"vertically and hover in place. Agile at low speed, it\n"
    u"excels at close air support and ground attack.";
struct OwnText {
  uint32_t rec = 0;
  uint8_t host[32], mine[32];
  // El menú guarda la descripción al entrar (dirección y longitud): sus letras se cambian en el sitio,
  // rellenas con espacios hasta la longitud del anfitrión.
  std::vector<uint32_t> chars;  // todas las copias de las letras del anfitrión en el bloque de textos
  std::vector<uint16_t> host_chars, mine_chars;
};
// Uno por texto y tabla: el juego tiene más de una copia de la tabla de textos cargada a la vez.
std::vector<OwnText> g_own;
// Panel WEAPONS del hangar: el guion pone los nombres de las especiales del anfitrión por id (LASM, QAAM, XMA4,
// UGB), con las cuentas de la fila del Harrier; sus textos (2342.., en orden de lista) dicen los del Harrier.
constexpr uint32_t kPanelNames = 2342, kSelectNames = 2387;  // juegos de nombres del panel y de WEAPON SELECT
constexpr std::array<uint32_t, 17> kNamePos = {5, 7, 2, 4, 3, 1, 0, 9, 11, 10, 13, 14, 12, 17, 16, 8, 15};

void ShowOwnDescription(uint8_t* base, bool mine) {
  for (OwnText& o : g_own) {
    if (!o.rec) continue;
    uint8_t* r = base + o.rec;
    if (std::memcmp(r, o.host, 32) != 0 && std::memcmp(r, o.mine, 32) != 0) {
      o.rec = 0;  // la tabla de textos se volvió a cargar o se liberó: no se toca
      continue;
    }
    const size_t bytes = o.host_chars.size() * 2;
    bool ok = true;
    for (uint32_t ea : o.chars)
      ok = ok && (std::memcmp(base + ea, o.host_chars.data(), bytes) == 0 ||
                  std::memcmp(base + ea, o.mine_chars.data(), bytes) == 0);
    if (!ok) {
      o.rec = 0;
      continue;
    }
    for (uint32_t ea : o.chars) std::memcpy(base + ea, mine ? o.mine_chars.data() : o.host_chars.data(), bytes);
    std::memcpy(r, mine ? o.mine : o.host, 32);
  }
}

// Especiales del guion del menú (ActionScript, recurso 227): cuatro listas (wp_0_list..wp_3_list, una por casilla)
// con el número de arma de cada avión, del que salen nombre, icono, dibujo y descripción. Se crean una sola vez al
// cargar, así que se cambia su USO, que se ejecuta cada vez: «lista[avión]» pasa a ser una celda fija con el arma del
// Harrier mientras el menú lo tiene elegido. Palabras de 32 bits: {lista, 49 miembro, 2E empujar, 8, 0 texto,
// nombre de la variable, 19 leer variable, 49 miembro} -> {lista, 49, 2E, 8, 7 entero, índice, 45 a número, 49}.
constexpr std::array<uint8_t, 15> kScriptList0 = {4, 14, 13, 11, 2, 14, 3, 1, 5, 10, 9, 3, 1, 5, 18};
constexpr uint32_t kScriptResource = 227;
constexpr uint32_t kScriptName0 = 0x140;  // constante «wp_0_list»; las otras tres van detrás
constexpr struct {
  uint32_t list, index;
} kScriptOwn[] = {{0, 0}, {2, 2}, {2, 12}};  // XMA4 (4), XAGM (15), UGB (6, aquí «UGBL»)
struct ScriptUse {
  uint32_t at, slot, variable;
};
std::vector<ScriptUse> g_script_uses;

void FindScriptUses(uint8_t* base, uint32_t buffer, uint32_t size) {
  std::string pat;
  for (uint32_t i = 15; i-- > 0;) {
    if (i != 14) pat.append("\0\0\0\7\0\0\0", 7);
    pat.push_back(char(kScriptList0[i]));
  }
  const std::string_view in(reinterpret_cast<const char*>(base + buffer), size);
  const size_t found = in.find(pat);
  if (found == std::string_view::npos) return;
  g_script_uses.clear();
  const uint32_t end = std::min(buffer + size - 32, buffer + uint32_t(found) + 0x8000);
  for (uint32_t ea = (buffer + uint32_t(found) + 1) & ~3u; ea < end; ea += 4) {
    const uint32_t slot = PPC_LOAD_U32(ea) - kScriptName0;
    if (slot < std::size(kScriptOwn) && PPC_LOAD_U32(ea + 4) == 0x49 && PPC_LOAD_U32(ea + 8) == 0x2E &&
        PPC_LOAD_U32(ea + 12) == 8 && PPC_LOAD_U32(ea + 16) == 0 && PPC_LOAD_U32(ea + 24) == 0x19 &&
        PPC_LOAD_U32(ea + 28) == 0x49)
      g_script_uses.push_back({ea, slot, PPC_LOAD_U32(ea + 20)});
  }
  REXLOG_INFO("AC6 avión 16: guion del menú en {:08X}, {} usos de las listas de especiales", buffer,
              g_script_uses.size());
}

void ShowOwnSpecials(uint8_t* base, bool mine) {
  std::erase_if(g_script_uses, [&](const ScriptUse& u) {
    const auto& own = kScriptOwn[u.slot];
    const std::array<uint32_t, 8> host_words = {kScriptName0 + u.slot, 0x49, 0x2E, 8, 0, u.variable, 0x19, 0x49};
    const std::array<uint32_t, 8> own_words = {kScriptName0 + own.list, 0x49, 0x2E, 8, 7, own.index, 0x45, 0x49};
    std::array<uint32_t, 8> now;
    for (uint32_t i = 0; i < 8; ++i) now[i] = PPC_LOAD_U32(u.at + i * 4);
    if (now != host_words && now != own_words) return true;  // el guion se descargó: no se toca
    for (uint32_t i = 0; i < 8; ++i) PPC_STORE_U32(u.at + i * 4, (mine ? own_words : host_words)[i]);
    return false;
  });
}

thread_local uint32_t t_row = 0;
thread_local bool t_host_id = false;  // la consulta 228 responde el id real (5)

uint32_t Ld(uint8_t* base, uint32_t ea) { return PPC_LOAD_U32(ea); }
void St(uint8_t* base, uint32_t ea, uint32_t v) { PPC_STORE_U32(ea, v); }

uint32_t GuestAlloc(uint32_t size) { return REX_KERNEL_MEMORY()->SystemHeapAlloc(size, 0x20); }

// Letras propias de los textos: el juego halla cada texto con bloque + desplazamiento * 2 en registros de 64
// bits, así que la memoria tiene que quedar POR ENCIMA del bloque de textos (con el montón del sistema, por
// debajo, el desplazamiento daba la vuelta y la lectura salía de la memoria del invitado: cierre al arrancar
// desde el 14/12). Depósitos de 64 KiB en el montón del bloque, encima de él, repartidos de a poco.
struct TextPool {
  uint32_t start = 0, used = 0, size = 0;
};
std::vector<TextPool> g_text_pools;
uint32_t TextAlloc(uint32_t text, uint32_t size) {
  size = (size + 0x1F) & ~0x1Fu;
  for (TextPool& p : g_text_pools)
    if (p.start > text && p.used + size <= p.size) {
      const uint32_t r = p.start + p.used;
      p.used += size;
      return r;
    }
  // La vista física de 4 KiB (0xE0000000..) está siempre por encima de los bloques de textos (montón físico
  // de 64 KiB, 0xA0000000..), que el juego deja lleno; se mira que quede sitio antes de pedir (sin sitio, el
  // montón aborta).
  auto* mem = REX_KERNEL_MEMORY();
  auto* heap = mem->LookupHeapByType(true, 0x1000);
  if (!heap || heap->heap_base() <= text) return 0;
  const uint32_t want = std::max<uint32_t>(0x10000, (size + 0xFFF) & ~0xFFFu);
  const rex::memory::BaseHeap* heaps[] = {mem->GetPhysicalHeap()};  // memoria física de verdad (la comparten las vistas)
  uint32_t unreserved = 0, reserved = 0, used = 0, bytes = 0;
  mem->GetHeapsPageStatsSummary(heaps, 1, unreserved, reserved, used, bytes);
  uint32_t addr = 0;
  if (uint64_t(unreserved) * 0x1000 < want * 4ull ||
      !heap->Alloc(want, 0x1000, rex::memory::kMemoryAllocationReserve | rex::memory::kMemoryAllocationCommit,
                   rex::memory::kMemoryProtectRead | rex::memory::kMemoryProtectWrite, false, &addr) ||
      addr <= text) {
    REXLOG_WARN("AC6 avión 16: sin memoria encima del bloque de textos ({:08X})", text);
    return 0;
  }
  g_text_pools.push_back({addr, size, want});
  return addr;
}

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
    std::string sel, first;
    if (!(is >> n >> sel) || n >= g_slots.size()) continue;
    Parse(sel, g_slots[n].sel);
    if (is >> first)
      for (size_t i = 0; i < kPlayers && i < first.size(); ++i)
        g_slots[n].first[i] = first[i] >= '0' && first[i] < char('0' + kRepertoire.size()) ? first[i] - '0' : 0xFF;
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
    out << "# Avion 16 (Harrier): ranura, jugadores que lo llevan y primera arma especial de cada uno\n";
    for (size_t i = 0; i < g_slots.size(); ++i) {
      std::string first;
      for (uint8_t f : g_slots[i].first) first.push_back(f < kRepertoire.size() ? char('0' + f) : '-');
      out << i << ' ' << Text(g_slots[i].sel) << ' ' << first << '\n';
    }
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
  if (table && g_swap_rows) St(base, hangar + kRowTable, g_swap_rows);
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
  // Tabla completa de 16 filas: las 15 del juego y la del avión 16 en el índice del menú (15), que es
  // donde el hangar busca sus especiales; la 5 sigue siendo la del F-2A.
  if (!g_guest_row) {
    const uint32_t rows = GuestAlloc((kMenuId + 1) * kRowSize);
    if (!rows) return;
    g_guest_row = rows + kMenuId * kRowSize;
  }
  const uint32_t rows = g_guest_row - kMenuId * kRowSize;
  if (table != rows) std::memcpy(base + rows, base + table, kMenuId * kRowSize);
  std::memcpy(base + g_guest_row, base + rows + kHost * kRowSize, kRowSize);
  // Repertorio propio: 3 especiales (cuenta en +0, tipos en +16..19 y munición por dificultad en los bloques de 52).
  St(base, g_guest_row, uint32_t(kRepertoire.size()));
  St(base, g_guest_row + 16, kRepertoire[0] << 24 | kRepertoire[1] << 16 | kRepertoire[2] << 8 | 0xFF);
  for (uint32_t d = 0; d < 3; ++d)
    for (uint32_t k = 0; k < 4; ++k) St(base, g_guest_row + 20 + 52 * d + 36 + 4 * k, k < 3 ? kRepCount[k] : 0);
  // Mientras el juego ve el avión 16 en el sitio del F-2A (AsSixteen), el panel del hangar lee la fila del
  // anfitrión (5): esa copia lleva el Harrier en las dos.
  if (!g_swap_rows) g_swap_rows = GuestAlloc((kMenuId + 1) * kRowSize);
  if (g_swap_rows) {
    std::memcpy(base + g_swap_rows, base + rows, (kMenuId + 1) * kRowSize);
    std::memcpy(base + g_swap_rows + kHost * kRowSize, base + g_guest_row, kRowSize);
  }
  // La tabla queda puesta para siempre: la elección de arma y STANDBY leen la fila 15 fuera del intercambio.
  St(base, hangar + kRowTable, rows);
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
  const uint32_t n = map_len / 8;
  // Texto en memoria propia con los códigos de letra más cercanos a los de ref (misma fuente); el registro
  // del texto pasa a apuntar ahí con su nueva longitud.
  auto put = [&](uint32_t txt, std::u16string_view s, uint32_t ref, uint32_t newline = ~0u) -> bool {
    std::vector<uint16_t> codes(s.size());
    for (size_t c = 0; c < s.size(); ++c) {
      if (s[c] == u'\n' && newline != ~0u) {
        codes[c] = uint16_t(newline);
        continue;
      }
      uint32_t best = ~0u;
      for (uint32_t i = 0; i < n; ++i) {
        if (PPC_LOAD_U16(map + i * 8) != uint16_t(s[c])) continue;
        const uint32_t dist = i > ref ? i - ref : ref - i;
        if (dist < best) {
          best = dist;
          codes[c] = uint16_t(i);
        }
      }
      if (best == ~0u) {
        REXLOG_WARN("AC6 avión 16: falta la letra {:04X} para el texto {}", uint32_t(s[c]), txt);
        return false;
      }
    }
    const uint32_t buf = TextAlloc(text, uint32_t(s.size()) * 2 + 2);
    if (!buf) return false;
    for (size_t c = 0; c < s.size(); ++c) PPC_STORE_U16(buf + uint32_t(c) * 2, codes[c]);
    PPC_STORE_U16(buf + uint32_t(s.size()) * 2, 0);
    PPC_STORE_U16(rec + txt * 32, uint16_t(s.size()));
    PPC_STORE_U32(rec + txt * 32 + 4, (buf - text) / 2);  // en letras (aritmética de 32 bits, como el juego)
    return true;
  };
  // Lista del hangar: mismo nombre que el resto de la ficha.
  if (!put(id, u"AV-8B Harrier II", PPC_LOAD_U16(text + u32(rec + id * 32 + 4) * 2))) return;
  REXLOG_INFO("AC6 avión 16: nombre puesto en el menú");

  // Nombre completo (pantalla de espera y ficha): el juego lo pide con la etiqueta H50000_1xx
  // (100 + id), textos 2237..2251. H50000_115 no existe y cae en «VERY EASY» (400). El texto 2252
  // («----», tras la lista y sin uso) pasa a apuntar a memoria propia con el nombre del Harrier y la
  // etiqueta se redirige a él (rex_sub_822C16F0). Solo en el bloque inglés (3974 textos), el que se ve.
  if (rec_len < (kFullNameText + 1) * 32 || PPC_LOAD_U16(rec + 2237 * 32) != 21) return;
  const uint32_t r = rec + kFullNameText * 32;
  for (uint32_t b = 0; b < 32; b += 4) PPC_STORE_U32(r + b, u32(rec + 2251 * 32 + b));  // mismo formato que el CFA-44
  if (!put(kFullNameText, u"AV-8B Harrier II", PPC_LOAD_U16(text + u32(rec + 2237 * 32 + 4) * 2))) return;
  g_full_name = true;
  REXLOG_INFO("AC6 avión 16: nombre completo puesto");

  // Textos propios en los registros del anfitrión, guardados aparte (ShowOwnDescription los pone y los quita).
  auto own = [&](uint32_t txt, std::u16string_view str) {
    if (rec_len < (txt + 1) * 32) return;
    std::erase_if(g_own, [&](const OwnText& o) { return o.rec == rec + txt * 32 || !o.rec; });
    OwnText o;
    const uint32_t d = rec + txt * 32;
    const uint32_t d_text = text + u32(d + 4) * 2;
    // Salto de línea: el código del texto original que no es una letra imprimible.
    uint32_t newline = ~0u;
    for (uint32_t c = 0; c < PPC_LOAD_U16(d) && newline == ~0u; ++c) {
      const uint32_t code = PPC_LOAD_U16(d_text + c * 2);
      const uint32_t ch = code < n ? PPC_LOAD_U16(map + code * 8) : 0xFFFF;
      if (ch < 0x20 || ch == 0xFFFF) newline = code;
    }
    uint8_t host[32];
    std::memcpy(host, base + d, 32);
    if (!put(txt, str, PPC_LOAD_U16(d_text), newline)) {
      std::memcpy(base + d, host, 32);
      return;
    }
    std::memcpy(o.mine, base + d, 32);
    const uint32_t mine_text = text + u32(d + 4) * 2;
    std::memcpy(o.host, host, 32);
    std::memcpy(base + d, host, 32);
    // Letras propias en el sitio de las del anfitrión (copias en bytes, tal cual están en memoria).
    const uint32_t host_len = PPC_LOAD_U16(d), mine_len = uint32_t(str.size());
    if (str == kLongDescription && mine_len <= host_len) {
      uint32_t space = ~0u, best = ~0u;
      for (uint32_t i = 0; i < n; ++i) {
        if (PPC_LOAD_U16(map + i * 8) != u' ') continue;
        const uint32_t ref = PPC_LOAD_U16(d_text), dist = i > ref ? i - ref : ref - i;
        if (dist < best) best = dist, space = i;
      }
      if (space != ~0u) {
        o.host_chars.resize(host_len);
        o.mine_chars.resize(host_len);
        std::memcpy(o.host_chars.data(), base + d_text, host_len * 2);
        // El texto está dos veces en el bloque (el menú usa la otra copia): se cambian todas.
        const uint8_t* first = base + text;
        const uint8_t* last = first + text_len;
        const uint8_t* pat = reinterpret_cast<const uint8_t*>(o.host_chars.data());
        for (const uint8_t* q = first; (q = std::search(q, last, pat, pat + host_len * 2)) != last; q += 2)
          if ((q - first) % 2 == 0) o.chars.push_back(uint32_t(q - base));
        std::memcpy(o.mine_chars.data(), base + mine_text, mine_len * 2);
        for (uint32_t c = mine_len; c < host_len; ++c) o.mine_chars[c] = uint16_t((space >> 8) | (space << 8));
      }
    }
    o.rec = d;
    g_own.push_back(o);
  };
  own(2253 + kHost, kShortName);
  own(2363 + kHost, kLongDescription);
  // La ficha usa otra entrada con el mismo texto (empieza igual): se cambia también.
  if (rec_len >= (2363 + kHost + 1) * 32) {
    const uint32_t h = rec + (2363 + kHost) * 32, h_text = text + u32(h + 4) * 2;
    for (uint32_t t = 0; t < rec_len / 32; ++t) {
      const uint32_t r = rec + t * 32;
      if (t == 2363 + kHost || PPC_LOAD_U16(r) < 8) continue;
      if (std::memcmp(base + text + u32(r + 4) * 2, base + h_text, 16) != 0) continue;
      own(t, kLongDescription);
    }
  }
  own(kPanelNames + kNamePos[0], u"UGBL");   // panel WEAPONS
  own(kSelectNames + kNamePos[0], u"UGBL");  // WEAPON SELECT, por tipo: la UGB del Harrier es la UGBL
}

// --- Dos especiales de tres ----------------------------------------------------------------------

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// Hangar: primera especial elegida, a la espera de la segunda.
uint8_t g_pending = 0xFF;
uint32_t g_pending_player = 0;
std::atomic<int64_t> g_hangar_ms{0};
std::atomic<int> g_hint{-1};  // arma de g_pending para el aviso del hangar

// Las dos especiales que lleva el jugador: la primera (avion16.txt) y la que guarda el juego.
bool Loadout(uint8_t* base, uint32_t player, uint32_t& a, uint32_t& b) {
  if (!SelectedFor(base, player)) return false;
  a = Reg(base).first[player];
  b = Ld(base, Record(base) + kChoice + 8 + 12 * player);
  if (b >= kRepertoire.size()) return false;
  if (a >= kRepertoire.size() || a == b) a = b;  // partida antigua: solo una
  return true;
}

// Misión: selector de especiales (la cruceta pasa de las órdenes al compañero a elegir el arma).
std::atomic<int64_t> g_sel_ms{0};      // último cuadro con el Harrier armado en misión
std::atomic<bool> g_sel_mode{false};   // la cruceta elige arma
std::atomic<int> g_sel_request{-1};    // 0 = primera, 1 = segunda
std::atomic<int> g_sel_a{-1}, g_sel_b{-1}, g_sel_cur{-1};
struct {
  uint32_t actor = 0;
  uint32_t a = 0, b = 0;            // las dos especiales al empezar (la partida guarda solo la segunda)
  std::array<uint32_t, 3> count{};  // munición de cada casilla mientras no se lleva puesta
} g_mission;

// Cuentas de la tabla del F-2A por casilla (LASM, QAAM, XMA4, UGB): la misión las ajusta por dificultad y
// el Harrier aplica la misma proporción a las suyas.
constexpr std::array<uint32_t, 4> kHostCount = {28, 20, 52, 40};

uint32_t Global(uint8_t* base) { return Ld(base, 0x826E4E54); }

}  // namespace

bool Available() { return g_rows != 0; }

void PadSelector(uint16_t& buttons, uint8_t lt) {
  // El estado del mando puede pasar más de una vez por aquí ya sin los botones que se quitan: una pulsación
  // cuenta solo si ese botón no se vio en los últimos 150 ms.
  static std::array<int64_t, 7> s_seen{};  // 0..3 cruceta, 6 = L3 (bit 0x0040)
  const int64_t now = NowMs();
  auto press = [&](int bit) {
    if (!(buttons & (1u << bit))) return false;
    const bool edge = now - s_seen[bit] > 150;
    s_seen[bit] = now;
    return edge;
  };
  const bool ready = g_sel_a.load() != g_sel_b.load() && now - g_sel_ms.load(std::memory_order_relaxed) < 500;
  const bool l3 = press(6);
  bool dpad[4];
  for (int i = 0; i < 4; ++i) dpad[i] = press(i);
  if (!ready) {
    g_sel_mode.store(false);
    return;
  }
  // L3 sin LT a fondo alterna la cruceta (LT a fondo + L3 es el VTOL). Con dos especiales L3 ya no saca el tren.
  if (lt < 200) {
    if (l3) {
      g_sel_mode.store(!g_sel_mode.load());
      if (REXCVAR_GET(ac6_aircraft16_log)) REXLOG_WARN("AC6 avión 16: selector {}", g_sel_mode.load());
    }
    buttons &= ~uint16_t(0x0040);
  }
  if (g_sel_mode.load()) {
    if (dpad[0] || dpad[2]) g_sel_request.store(0);  // arriba o izquierda: primera
    if (dpad[1] || dpad[3]) g_sel_request.store(1);  // abajo o derecha: segunda
    buttons &= ~uint16_t(0x000F);
  }
}

SelectorHud GetSelectorHud() {
  SelectorHud hud;
  const int a = g_sel_a.load(), b = g_sel_b.load(), cur = g_sel_cur.load();
  hud.show = a >= 0 && b >= 0 && a != b && NowMs() - g_sel_ms.load(std::memory_order_relaxed) < 500;
  if (!hud.show) return hud;
  hud.mode = g_sel_mode.load();
  hud.names[0] = kRepName[a];
  hud.names[1] = kRepName[b];
  hud.active = cur == b ? 1 : 0;
  return hud;
}

const char* HangarHint() {
  const int h = g_hint.load();
  if (h < 0 || h >= int(kRepName.size()) || NowMs() - g_hangar_ms.load(std::memory_order_relaxed) > 500) return nullptr;
  return kRepName[h];
}

void BeforeWeaponUpdate(PPCContext& ctx, uint8_t* base, uint32_t actor) {
  if (!g_rows || !Context(base) || !actor) return;
  uint32_t a = 0, b = 0;
  if (REXCVAR_GET(ac6_aircraft16_log)) {  // DIAGNÓSTICO del selector
    static uint32_t s_actor = 0;
    if (s_actor != actor) {
      s_actor = actor;
      uint32_t da = 0, db = 0;
      const bool ok = Loadout(base, 0, da, db);
      REXLOG_WARN("AC6 avión 16: actor {:X} avión {} casilla {} cargas {} {} {} elegido {}", actor, Ld(base, actor + 180),
                  Ld(base, actor + 9456), ok, da, db, SelectedFor(base, 0));
    }
  }
  if (Ld(base, actor + 180) != kHost || !Loadout(base, 0, a, b)) {
    g_sel_a.store(-1);
    return;
  }
  const uint32_t global = Global(base);
  if (actor != g_mission.actor) {
    g_mission.actor = actor;
    g_mission.a = a;
    g_mission.b = b;
    for (uint32_t c = 0; c < 3; ++c) g_mission.count[c] = global ? Ld(base, global + 19248 + 4 * c) : 0;
    g_sel_request.store(-1);
  }
  a = g_mission.a;
  b = g_mission.b;
  const uint32_t cur = Ld(base, actor + 9456);
  g_sel_a.store(int(a));
  g_sel_b.store(int(b));
  g_sel_cur.store(int(cur));
  g_sel_ms.store(NowMs(), std::memory_order_relaxed);
  const int request = g_sel_request.exchange(-1);
  if (request >= 0 && REXCVAR_GET(ac6_aircraft16_log))
    REXLOG_WARN("AC6 avión 16: petición {} (casillas {} {}, puesta {})", request, a, b, cur);
  if (request < 0 || a == b) return;
  const uint32_t target = request == 0 ? a : b;
  if (target == cur || cur >= 3) return;
  // Como el rearme del mensaje 2005: se guarda la munición, se montan las armas de la otra casilla y se
  // devuelven las cuentas (las de cada especial por separado).
  g_mission.count[cur] = Ld(base, actor + 6012);
  const uint32_t gun = Ld(base, actor + 6004), missiles = Ld(base, actor + 6008);
  const uint32_t saved = Ld(base, Record(base) + kChoice + 8);
  St(base, Record(base) + kChoice + 8, target);
  PPCContext call = ctx;
  call.r3.u64 = actor;
  rex_sub_82230A68(call, base);
  call = ctx;
  call.r3.u64 = actor;
  call.lr = 0x8223294C;
  rex_sub_822322E0(call, base);
  call = ctx;
  call.r3.u64 = actor;
  call.r4.u64 = gun;
  call.r5.u64 = missiles;
  call.r6.u64 = g_mission.count[target];
  call.lr = 0x82232960;
  rex_sub_8222CF38(call, base);
  St(base, Record(base) + kChoice + 8, saved);  // la partida conserva la elección del hangar
  g_sel_cur.store(int(target));
  REXLOG_WARN("AC6 avión 16: especial {} -> {} ({} disparos)", kRepName[cur], kRepName[target], g_mission.count[target]);
}

bool Selected(uint8_t* base) {
  if (!g_rows || !Context(base)) return false;
  std::lock_guard lock(g_mutex);
  return SelectedFor(base, g_player < 2 ? g_player : 0);
}

bool SelectionStat(PPCContext& ctx, uint8_t* base, GuestFunc original) {
  if (!g_rows) return false;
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
  if (ctx.r3.s32 == 1 && state != 0 && number == kScriptResource) {
    const uint32_t buffer = PPC_LOAD_U32(node + 4), size = PPC_LOAD_U32(node + 20);
    if (buffer && size > 0x1000 && size < 0x4000000) FindScriptUses(base, buffer, size);
  }
  if (number >= 2 && number <= 8 && ctx.r3.s32 == 1 && state != 0) {
    const uint32_t buffer = PPC_LOAD_U32(node + 4);
    if (buffer) PatchName(base, buffer, PPC_LOAD_U32(node + 20));
  }
}

PPC_FUNC_IMPL(rex_sub_822C16F0) {
  PPC_FUNC_PROLOGUE();
  const uint32_t name = ctx.r4.u32;
  __imp__rex_sub_822C16F0(ctx, base);
  if (g_rows && g_full_name &&
      (std::strcmp(reinterpret_cast<const char*>(base + name), "H50000_115") == 0 ||
       (g_menu_guest && std::strcmp(reinterpret_cast<const char*>(base + name), "H50000_105") == 0)))
    ctx.r3.s64 = kFullNameText;
  if (g_rows && REXCVAR_GET(ac6_aircraft16_log)) {  // DIAGNÓSTICO: textos que pide el menú
    static std::set<std::pair<std::string, uint32_t>> s_seen;
    const std::string n = reinterpret_cast<const char*>(base + name);
    if (s_seen.size() < 4000 && s_seen.emplace(n, ctx.r3.u32).second)
      REXLOG_WARN("AC6 avión 16: texto {} = {} (Harrier {})", n, ctx.r3.u32, g_menu_guest);
  }
}

// Las armas que se enseñan en el suelo del hangar salen de una tabla por número de recurso del avión, donde el número
// virtual del 16 no está (sin ellas tampoco se montan las de la casilla). Se usan las del F-15E, que lleva las
// mismas tres: XMA4 en su casilla 0, XAGM en la 3 y UGB en la 1.
constexpr uint32_t kStrikeEagleModel = 378;
constexpr std::array<uint32_t, 3> kStrikeEagleSlot = {0, 3, 1};

PPC_FUNC_IMPL(rex_sub_821C2B10) {
  PPC_FUNC_PROLOGUE();
  if (g_rows && ctx.r4.u32 == kVirtual && ctx.r5.u32 < kStrikeEagleSlot.size()) {
    ctx.r5.u64 = kStrikeEagleSlot[ctx.r5.u32];
    ctx.r4.u64 = kStrikeEagleModel;
  }
  __imp__rex_sub_821C2B10(ctx, base);
}

PPC_FUNC_IMPL(rex_sub_821C2DC8) {
  PPC_FUNC_PROLOGUE();
  if (g_rows && ctx.r4.u32 == kVirtual) ctx.r4.u64 = kStrikeEagleModel;
  __imp__rex_sub_821C2DC8(ctx, base);
}

PPC_FUNC_IMPL(rex_sub_820F6778) {
  PPC_FUNC_PROLOGUE();
  const uint32_t out = ctx.r4.u32, q = ctx.r6.u32;
  __imp__rex_sub_820F6778(ctx, base);
  if (g_rows && out) {
    const uint32_t nm = PPC_LOAD_U32(q);
    if (REXCVAR_GET(ac6_aircraft16_log) && nm >= 0x10000) {  // DIAGNÓSTICO: datos que pide el menú
      static std::set<std::pair<std::string, uint32_t>> s_seen;
      const std::string n = reinterpret_cast<const char*>(base + nm);
      if (s_seen.size() < 4000 && s_seen.emplace(n, PPC_LOAD_U32(out)).second)
        REXLOG_WARN("AC6 avión 16: dato {} = {}", n, PPC_LOAD_U32(out));
    }
    if (nm >= 0x10000 && std::memcmp(base + nm, "M215_se", 7) == 0) {
      // Los textos de especiales salen de una tabla del guion por id (0..14): el 16 usa los del anfitrión.
      g_menu_guest = PPC_LOAD_U32(out) == kMenuId;
      if (g_menu_guest) PPC_STORE_U32(out, kHost);
      ShowOwnDescription(base, g_menu_guest);
      ShowOwnSpecials(base, g_menu_guest);
    } else if (g_menu_guest && nm >= 0x10000 && std::memcmp(base + nm, "M216_se", 7) == 0 && g_guest_row) {
      // Número de especiales del panel WEAPONS: las del Harrier, no las del F-2A.
      PPC_STORE_U32(out, Ld(base, g_guest_row));
    }
  }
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
  g_pending = 0xFF;
  g_hint.store(-1);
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
  g_hangar_ms.store(NowMs(), std::memory_order_relaxed);
  // Fase de especial con el Harrier: la primera confirmación apunta un arma y la segunda, que tiene que ser
  // otra, sigue el camino normal (el juego guarda esa en su partida). Volver deshace la primera.
  const uint32_t player = PPC_LOAD_U32(hangar + kPlayer);
  if (PPC_LOAD_U32(hangar + kStage) == 1 && HeadIsMine(base, hangar) && player < kPlayers &&
      Ld(base, g_guest_row) > 1) {
    const uint32_t node = Ld(base, g_node + kSpecial);
    const uint32_t cur = node ? Ld(base, node + kValue) : 0xFF;
    if ((ctx.r4.u32 & 0xFF) == 0 && g_pending != 0xFF) {
      g_pending = 0xFF;
      g_hint.store(-1);
      return;
    }
    if ((ctx.r4.u32 & 0xFF) != 0 && cur < kRepertoire.size()) {
      if (g_pending == 0xFF || g_pending_player != player) {
        g_pending = uint8_t(cur);
        g_pending_player = player;
        g_hint.store(int(cur));
        St(base, g_node + kSpecial, Ld(base, node + kNext));  // el cursor pasa a otra
        REXLOG_WARN("AC6 avión 16: primera especial {}", kRepName[cur]);
        return;
      }
      if (cur == g_pending) return;
      Reg(base).first[player] = g_pending;
      MarkDirty();
      REXLOG_WARN("AC6 avión 16: especiales del jugador {}: {} y {}", player, kRepName[g_pending], kRepName[cur]);
    }
  }
  g_pending = 0xFF;
  g_hint.store(-1);
  AsStock stock(base);
  AfterMove(base, hangar);
  __imp__rex_sub_8214B918(ctx, base);
  g_player = PPC_LOAD_U32(hangar + kPlayer);
  PointHead(base, hangar);
}

PPC_FUNC_IMPL(rex_sub_8214D810) {
  PPC_FUNC_PROLOGUE();
  const uint32_t hangar = ctx.r3.u32, what = ctx.r4.u32, out = ctx.r5.u32;
  if (g_rows) g_hangar_ms.store(NowMs(), std::memory_order_relaxed);
  if (!g_rows) {
    __imp__rex_sub_8214D810(ctx, base);
    return;
  }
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

PPC_FUNC_IMPL(rex_sub_822275C0) {
  PPC_FUNC_PROLOGUE();
  const uint32_t plane = ctx.r3.u32, slot = ctx.r4.u32;
  __imp__rex_sub_822275C0(ctx, base);
  if (g_rows && plane == kHost && slot < kRepertoire.size() && Selected(base)) ctx.r3.u64 = kRepertoire[slot];
}

PPC_FUNC_IMPL(rex_sub_821B7620) {
  PPC_FUNC_PROLOGUE();
  __imp__rex_sub_821B7620(ctx, base);
  g_mission.actor = 0;
  if (!g_rows || !Context(base) || !Selected(base)) return;
  // Munición del Harrier con el ajuste de dificultad que la misión dio a las casillas del F-2A.
  const uint32_t global = Global(base);
  if (!global) return;
  for (uint32_t c = 0; c < kRepertoire.size(); ++c) {
    const uint32_t ea = global + 19248 + 4 * c;
    const uint32_t stock = Ld(base, ea);
    St(base, ea, std::min<uint32_t>(999, (stock * kRepCount[c] + kHostCount[c] / 2) / kHostCount[c]));
  }
}
