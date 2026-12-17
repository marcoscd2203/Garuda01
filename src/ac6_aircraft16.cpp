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
#include "vk/ac6_vk_remaster.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <cmath>
#include <limits>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include <xxhash.h>
#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/system/kernel_state.h>

#include <fmt/format.h>

#include "ac6_aircraft_mods.h"
#include "ac6_backend_fixes/ac6_widescreen.h"
#include "ac6_ammo.h"
#include "ac6_vtol.h"

REXCVAR_DEFINE_BOOL(ac6_aircraft16_log, false, "AC6/Mods", "Registra el funcionamiento del avión 16 en el hangar");REXCVAR_DECLARE(std::string, user_data_root);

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
PPC_EXTERN_FUNC(__imp__rex_sub_82222D80);  // reserva en un montón del juego
PPC_EXTERN_FUNC(__imp__rex_sub_82223C50);  // muestra u oculta las piezas de un modelo por id
PPC_EXTERN_FUNC(__imp__rex_sub_82238948);  // HUD: panel ESM / GUN / MSSL / especial / DMG
PPC_EXTERN_FUNC(__imp__rex_sub_8224F010);  // HUD: texto (cifras)
PPC_EXTERN_FUNC(__imp__rex_sub_8224EBD0);  // HUD: rótulo de la tabla
PPC_EXTERN_FUNC(__imp__rex_sub_8224E590);  // HUD: sprite
PPC_EXTERN_FUNC(rex_sub_8224E600);         // HUD: registro de un sprite (+20: x, y, u, v, ancho, alto...)
PPC_EXTERN_FUNC(rex_sub_82090438);         // HUD: bloque de sprites del avión (52 por avión)
PPC_EXTERN_FUNC(rex_sub_82144B28);         // HUD: especial puesta (12 sprites por especial)
PPC_EXTERN_FUNC(rex_sub_82230A68);         // misión: reinicia la fijación de blancos
PPC_EXTERN_FUNC(rex_sub_822322E0);         // misión: monta las armas de la casilla elegida
PPC_EXTERN_FUNC(rex_sub_8222CF38);         // misión: cuentas de munición

namespace ac6::aircraft16 {
namespace {

namespace fs = std::filesystem;

constexpr uint32_t kDiscRows = 926;
constexpr uint32_t kFirstMenuId = 15;   // índice que ve el menú del primer invitado (los demás, detrás)
// El F-2A de serie también se pide en el hangar con números propios (modelo y pinturas del disco): el juego guarda los
// recursos cargados por número y en la misión reutiliza los del hangar, así que si el 366 quedaba cargado como F-2A
// (al pasar el cursor por él) el compañero con el Harrier salía de F-2A (15/12/2026).
// (los números del hangar de cada invitado: Guest::virt y Guest::virt_host)
constexpr uint32_t kMaxPaints = 35, kSpecials = 4, kPlayers = 5;
// El juego numera las pinturas 4.ª en adelante aparte: recurso 923 + 32 por avión + pintura (sub_821B70C8).
constexpr uint32_t kDiscPaints = 3;

// DATA.TBL en memoria.
constexpr uint32_t kTblWide = 0x8293B938, kTblCount = 0x8293B950, kTblRowsWide = 0x8293B94C, kTblRows = 0x8293B958;

// Objeto del hangar.
constexpr uint32_t kHead = 120364, kNodes = 120368, kPlayer = 34308, kPlayerCount = 34304, kStage = 34312,
                   kBuying = 35990, kRowTable = 1256, kModelOf = 9014 * 4, kPaintOf = 9016 * 4, kIdOf = 9018 * 4;
// Nodo de la lista.
constexpr uint32_t kNodeSize = 52, kNext = 0, kPrev = 4, kParent = 8, kOwnedPaints = 12, kAllPaints = 16,
                   kOwnedSpecials = 20, kAllSpecials = 24, kSpecial = 28, kPaint = 32, kValue = 48;
// Ranura de la partida.
constexpr uint32_t kChoice = 8;
constexpr uint32_t kRowSize = 1840;

struct Slot {
  std::array<uint8_t, kPlayers> sel{};  // jugadores que lo llevan
  // Dos especiales a elegir (pedido del usuario, 15/12): la última confirmada en el hangar (la que guarda la partida) y
  // la anterior, si era otra. Casilla + 1; 0 = ninguna.
  std::array<uint8_t, kPlayers> second{}, last{};
  // Contadores propios del hangar (SORTIE, DESTROYED y otros dos) por jugador (Garuda 1 y 2) y pintura: los mismos 4
  // números que la partida guarda por jugador, avión y pintura (Stat).
  std::array<std::array<std::array<uint32_t, 4>, 35>, 2> stats{};
};

constexpr uint32_t kNoSlot = 4;

struct Vec3 {
  float x, y, z;
};
// Dibujo de cada carga en la silueta: MSL de serie, misil aire-aire (XMA, QAAM), misil aire-tierra (XAGM), bomba y
// contenedor de cohetes.
enum Store { kStoreMsl, kStoreAam, kStoreAgm, kStoreBomb, kStorePod };

// Carga propia de un invitado (todo dentro del mod: sin el paquete no hay invitados ni nada de esto). Repertorio de 4
// especiales a elegir, dos por salida (WEAPON SELECT en dos pasos) y pilones fijos: misiles de serie fuera, la primera
// especial en los dos del medio y la segunda en el interior (o la primera en los tres, si va sola).
struct Loadout {
  const char* label;                          // aviso del hangar
  std::array<uint32_t, 4> ids;                // ids de arma del juego por casilla
  std::array<uint32_t, 4> counts;             // munición propia
  std::array<uint32_t, 4> host_counts;        // la del anfitrión en su tabla (la misión la ajusta por dificultad)
  std::array<const char*, 4> names;
  // Guion del menú: celda {lista wp_N_list, avión} con el número de esta arma en otro avión del juego.
  std::array<std::array<uint32_t, 2>, 4> script;
  // Iconos de ELEGIR (wp_icon_0..3): etiqueta del cuadro del anfitrión, su pieza y la pieza del dibujo propio.
  std::array<uint32_t, 4> icon_tag, icon_host, icon_mine;
  std::array<std::array<uint32_t, 2>, 4> ground;  // suelo del hangar: {modelo de un avión que la lleva, su casilla}
  uint32_t ground_model;                          // modelo por el que se busca lo demás del suelo
  Vec3 mid1, mid2, inner, msl;                    // puntos de armas del ala izquierda (x positiva)
  float sil_center, sil_scale, sil_top, sil_nose; // silueta del indicador de daños: píxeles
  std::array<Store, 4> stores;                    // dibujo de cada casilla en la silueta
  const char* first_where;                        // dónde va cada una (aviso del hangar)
  const char* second_where;
};
// Puntos de lanzamiento de un arma según su papel (primera, segunda o sola). El juego dispara uno por punto y su
// indicador enseña uno por punto, así que avión, silueta e indicador muestran lo que se dispara. Sale del id del arma,
// para todos los aviones del mod, presentes y futuros (pedido del usuario, 17/12/2026): los misiles que fijan varios
// blancos llevan siempre tantos como fijan (también de segunda: la XAGM fijaba 4 y disparaba 2); la QAAM, uno por ala; lo
// demás, 4 de primera, 2 de segunda y 6 solo. Si sobran pilones quedan vacíos; si faltan, racks de dos o tres.
// Blancos por id de arma: copia de la tabla del juego (822151C0).
constexpr std::array<uint8_t, 17> kWeaponTargets = {4, 2, 4, 6, 4, 2, 2, 2, 2, 1, 2, 4, 1, 1, 1, 2, 1};
enum class Role { kFirst, kSecond, kAlone };
constexpr uint32_t WeaponPoints(uint32_t id, Role role) {
  constexpr uint32_t kXma6 = 3, kXma4 = 4, kQaam = 6, kXagm = 11;
  if (id == kXma6 || id == kXma4 || id == kXagm) return kWeaponTargets[id];
  if (id == kQaam) return 2;
  return role == Role::kFirst ? 4 : role == Role::kSecond ? 2 : 6;
}
constexpr uint32_t kStrikeEagleModel = 378, kFalconModel = 346;
// Harrier: UGB, XMA4, RCL y XAGM (14-15/12/2026). Pilones de harrier.py (PILONES, colgando 0,15 m y adelantados 0,40).
// En el suelo: UGB, XMA4 y XAGM del F-15E (casillas 1, 0 y 3) y los cohetes del F-16C (casilla 2).
constexpr Loadout kHarrierLoadout = {
    "HARRIER", {0, 4, 12, 11}, {40, 52, 24, 32}, {28, 20, 52, 40}, {"UGB", "XMA4", "RCL", "XAGM"},
    {{{3, 5}, {0, 0}, {2, 0}, {2, 2}}},
    {0x18FC8, 0x19184, 0x19340, 0x194C0}, {36, 48, 57, 43}, {43, 31, 33, 55},
    {{{kStrikeEagleModel, 1}, {kStrikeEagleModel, 0}, {kFalconModel, 2}, {kStrikeEagleModel, 3}}}, kStrikeEagleModel,
    {3.19f, -0.51f, 2.03f}, {2.55f, -0.32f, 2.64f}, {1.88f, -0.29f, 2.38f}, {3.94f, 0.0f, 1.54f},
    53.0f, 7.3136f, 1.5f, 9.32f, {kStoreBomb, kStoreAam, kStorePod, kStoreAgm},
    "los cuatro pilones del medio", "los dos pilones interiores"};
// F-15 S/MTD (pedido del usuario, 15-16/12/2026): QAAM, XMA6, FAEB y GPB (PLAN-F15MTD.md), con las cuentas propuestas.
// Celdas del guion: QAAM del Su-33 (casilla 0), XMA6 del F-15E (0), FAEB del A-10A (1) y GPB del Mirage (2); los mismos
// aviones dan las armas del suelo (modelos 374, 378, 354 y 350). Iconos: cuadro 8 (F-15E) de wp_icon_0..3. Pilones de
// f15mtd.py (PILONES: x 2,45/3,25/4,05/4,85; abajo -0,08; el arma 0,15 más abajo y 0,40 por delante). Silueta: la del
// F-15E (f15mtd.silueta_hud: centro 52, 105 px de z = 14,2 a -5,2).
constexpr Loadout kSmtdLoadout = {
    "F-15 S/MTD", {6, 3, 1, 15}, {24, 48, 24, 32}, {60, 60, 30, 64}, {"QAAM", "XMA6", "FAEB", "GPB"},
    {{{0, 7}, {0, 8}, {1, 2}, {2, 1}}},
    {0x19004, 0x191C0, 0x1937C, 0x194D4}, {31, 43, 60, 55}, {38, 31, 45, 54},
    {{{374, 0}, {kStrikeEagleModel, 0}, {354, 1}, {350, 2}}}, kStrikeEagleModel,
    {4.05f, -0.23f, 1.70f}, {3.25f, -0.23f, 1.40f}, {2.45f, -0.23f, 1.95f}, {4.85f, -0.23f, 1.30f},
    52.0f, 105.0f / 19.4f, 0.0f, 14.2f, {kStoreAam, kStoreAam, kStoreBomb, kStoreBomb},
    "los cuatro pilones del medio", "los dos pilones interiores"};

std::mutex g_mutex;

uint32_t g_player = 0;       // último jugador del hangar (4 = tienda)
uint32_t g_rows = 0;         // filas nuevas en la tabla (todos los invitados)

struct OwnText {
  uint32_t rec = 0;
  uint8_t host[32], mine[32];
};

// --- Aviones invitados (16.º, 17.º...) --------------------------------------------------------------
// Cada uno usa por dentro el comportamiento de un avión del juego (su anfitrión) con modelo, pinturas, nombre y
// estadísticas propios, y su carga (Loadout: repertorio de especiales, las dos elegidas, los pilones y el panel del HUD).
// El Harrier (anfitrión F-2A) lleva además sus luces y el VTOL; el S/MTD (anfitrión F-15E), desde el 16/12/2026, la
// misma máquina de dos especiales con las suyas.
struct GuestKind {
  uint32_t host;
  const char* name;                       // para el registro
  std::u16string_view short_en, short_other, full;  // lista del hangar (bloque inglés / los demás) y ficha
  uint32_t short_text, full_text;         // registros de texto libres («----») que pasan a llevar sus nombres
  const char* save;                       // registro propio de quién lo lleva, junto a las partidas
  bool harrier;                           // luces, VTOL y efectos propios del Harrier
  const Loadout* loadout;
};
// Textos libres: 993 (tras los nombres cortos 978..992), 2252 (tras los completos 2237..2251), 2268 y 2284 (tras otras
// dos listas de 15 nombres; volcado de los bloques de textos del 15/12/2026).
constexpr GuestKind kKinds[] = {
    {5, "Harrier", u"AV-8B", u"AV-8B Harrier II", u"AV-8B Harrier II", 993, 2252, "avion16", true, &kHarrierLoadout},
    {8, "S/MTD", u"F-15 S/MTD", u"F-15 S/MTD", u"F-15 S/MTD Agile Eagle", 2268, 2284, "avion17", false, &kSmtdLoadout},
};

struct Guest {
  const GuestKind* kind = nullptr;
  uint32_t host = 0, menu_id = 0, first_row = 0, rows = 0, virt = 0, virt_host = 0;
  uint32_t short_text = 0, full_text = 0;
  std::string label_full, label_host, label_short;  // etiquetas de texto que se redirigen a sus nombres
  // Registro propio (avion16.txt, avion17.txt).
  std::array<Slot, 3> slots;
  bool loaded = false, dirty = false;
  fs::file_time_type dirty_time;
  int64_t last_poll = 0;
  // Hangar.
  uint32_t nodes = 0;      // memoria propia: nodos
  uint32_t row = 0;        // su fila de datos en la tabla compartida
  uint32_t swap_rows = 0;  // copia de la tabla con su fila también en la del anfitrión
  uint32_t node = 0;       // su nodo en la lista actual (0 = no está)
  uint32_t hangar = 0;     // hangar al que pertenece node
  bool full_name = false;
  std::vector<OwnText> own;
  struct {
    bool on = false;
    uint32_t record = 0, hangar = 0;
  } swap;
  std::array<uint8_t, 78> saved;
  std::vector<uint32_t> saved_stats;  // contadores del anfitrión durante el intercambio
  uint32_t table = 0;  // tabla de filas del hangar antes del intercambio
  std::array<std::pair<uint32_t, uint8_t>, 2> masked{};
  // Pilones: modelo cargado (para volver a repartir en el hangar), su nodo de carga y número, y la silueta original.
  uint32_t model_buf = 0, model_size = 0, layout_key = ~0u, model_node = 0, model_number = 0;
  std::vector<uint8_t> sil_alpha;
  std::vector<uint8_t> sil_hd;  // la silueta de 512 del paquete, sin cargas (vacía si no la trae)
  uint32_t sil_at = 0;

  uint32_t HostModel() const { return 346 + 4 * host; }
  uint32_t ExtraPaints() const { return 923 + 32 * host + kDiscPaints; }
  uint32_t PaintAvail() const { return 80 + 35 * host; }
  uint32_t SpecialAvail() const { return 605 + 4 * host; }
  uint32_t PaintOwned() const { return 665 + 35 * host; }
  uint32_t SpecialOwned() const { return 1190 + 4 * host; }
  bool Harrier() const { return kind->harrier; }
  const Loadout& L() const { return *kind->loadout; }
};
std::vector<Guest> g_guests;  // se llena una vez, al leer DATA.TBL (las direcciones no cambian)
thread_local Guest* t_g = nullptr;
Guest& G() { return *t_g; }
// Dentro de este ámbito, «el invitado» es g.
class Use {
 public:
  explicit Use(Guest& g) : prev_(t_g) { t_g = &g; }
  ~Use() { t_g = prev_; }

 private:
  Guest* prev_;
};
Guest* HarrierGuest() {
  for (Guest& g : g_guests)
    if (g.Harrier()) return &g;
  return nullptr;
}
const Loadout& L() { return G().L(); }
Guest* GuestOfHost(uint32_t host) {
  for (Guest& g : g_guests)
    if (g.host == host) return &g;
  return nullptr;
}

// Pinturas del invitado: las que traiga el paquete (la primera fila es el modelo).
uint32_t Paints() { return G().rows ? std::min(G().rows - 1, kMaxPaints) : 0; }

// Recurso del F-2A (modelo o pintura) -> fila del avión 16; 0 si no es suyo.
uint32_t OwnRow(uint32_t number) {
  const Guest& g = G();
  if (number >= g.HostModel() && number <= g.HostModel() + std::min(Paints(), kDiscPaints))
    return g.first_row + number - g.HostModel();
  if (Paints() > kDiscPaints && number >= g.ExtraPaints() && number < g.ExtraPaints() + Paints() - kDiscPaints)
    return g.first_row + 1 + kDiscPaints + number - g.ExtraPaints();
  return 0;
}
uint32_t g_rows_table = 0;  // tabla de filas de datos del hangar: las 15 del juego y una por invitado
// El guion del menú pidió el id del avión elegido y era un invitado: se le dio el del anfitrión (sus especiales).
Guest* g_menu_guest = nullptr;
// Textos por id que el guion carga todos al entrar y elige por id, como los nombres de especiales. El
// registro del texto del anfitrión se cambia por el del Harrier mientras el menú lo tiene elegido. El nombre de la
// pintura y la descripción no van aquí: están en cada entrada de pintura (aviones-adicionales/ficha.py).
// (Guest::own: uno por texto y tabla: el juego tiene más de una copia de la tabla de textos cargada a la vez.)
// Panel WEAPONS del hangar: el guion pone los nombres de las especiales del anfitrión por id (LASM, QAAM, XMA4,
// UGB), con las cuentas de la fila del Harrier; sus textos (2342.., en orden de lista) dicen los del Harrier.
constexpr uint32_t kPanelNames = 2342, kSelectNames = 2387;  // juegos de nombres del panel y de WEAPON SELECT
constexpr uint32_t kSelectSubtitles = 2406;                  // WEAPON SELECT: subtítulo bajo el nombre («UNGUIDED BOMB»)
constexpr std::array<uint32_t, 17> kNamePos = {5, 7, 2, 4, 3, 1, 0, 9, 11, 10, 13, 14, 12, 17, 16, 8, 15};

void ShowOwnDescription(uint8_t* base, bool mine) {
  for (OwnText& o : G().own) {
    if (!o.rec) continue;
    uint8_t* r = base + o.rec;
    if (std::memcmp(r, o.host, 32) != 0 && std::memcmp(r, o.mine, 32) != 0) {
      o.rec = 0;  // la tabla de textos se volvió a cargar o se liberó: no se toca
      continue;
    }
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
// Celdas propias: Loadout::script (Harrier: UGB, de la casilla 4 del F-2A, avión 5, y las otras de F-16C y A-10A). Solo
// nombres, textos y gráfico (_root.wpID -> wp_chart): los iconos de ELEGIR no salen de estas listas sino del cuadro del
// anfitrión en wp_icon_0..3; AddMenuRow cambia las piezas de ese cuadro (resuelto el 15/12/2026).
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
    if (slot < 4 && PPC_LOAD_U32(ea + 4) == 0x49 && PPC_LOAD_U32(ea + 8) == 0x2E &&
        PPC_LOAD_U32(ea + 12) == 8 && PPC_LOAD_U32(ea + 16) == 0 && PPC_LOAD_U32(ea + 24) == 0x19 &&
        PPC_LOAD_U32(ea + 28) == 0x49)
      g_script_uses.push_back({ea, slot, PPC_LOAD_U32(ea + 20)});
  }
  REXLOG_INFO("AC6 avión 16: guion del menú en {:08X}, {} usos de las listas de especiales", buffer,
              g_script_uses.size());
}

// own: la carga del invitado elegido en el menú, o nada (las del avión elegido).
void ShowOwnSpecials(uint8_t* base, const Loadout* own) {
  std::erase_if(g_script_uses, [&](const ScriptUse& u) {
    const std::array<uint32_t, 8> host_words = {kScriptName0 + u.slot, 0x49, 0x2E, 8, 0, u.variable, 0x19, 0x49};
    std::array<uint32_t, 8> now;
    for (uint32_t i = 0; i < 8; ++i) now[i] = PPC_LOAD_U32(u.at + i * 4);
    // Palabras propias de cualquier carga: la lista cambia (8) y en el índice va un entero (7, celda, 45).
    const bool known = now == host_words || (now[1] == 0x49 && now[2] == 0x2E && now[3] == 8 && now[4] == 7 &&
                                            now[6] == 0x45 && now[7] == 0x49 && now[0] - kScriptName0 < 4);
    if (!known) return true;  // el guion se descargó: no se toca
    std::array<uint32_t, 8> w = host_words;
    if (own) {
      const auto& c = own->script[u.slot];
      w = {kScriptName0 + c[0], 0x49, 0x2E, 8, 7, c[1], 0x45, 0x49};
    }
    for (uint32_t i = 0; i < 8; ++i) PPC_STORE_U32(u.at + i * 4, w[i]);
    return false;
  });
}

// Renglón 16 de la lista «SELECT» del hangar. El menú (recurso 227, película «acSelect») trae 15 renglones fijos: las
// piezas sel_0..sel_14 de dos grupos (marcadores y textos) y cinco bucles de 0 a 14. Aquí se añade otro en memoria, al
// cargarlo, en el hueco que queda detrás de la película (relleno hasta la primera textura). El juego busca los nombres
// en tablas ordenadas, donde «sel_15» no está ni se puede añadir al final: los 16 renglones pasan a llamarse txt_A_0..15,
// nombres que la película ya trae (los usa otro grupo, así que no chocan). Desplazamientos desde «SWG».
constexpr uint32_t kMovieSize = 207884, kMovieCode = 0x5A4, kMovieCodeEnd = 0xDBCC;
constexpr uint32_t kConstRoot = 0x79, kConstAcId = 0x7F, kConstI = 0xD0, kConstSel = 0xF2, kConstH = 0xC8;
constexpr uint32_t kConstRowName = 0x11A;  // «txt_A_»
constexpr uint32_t kInstances = 144, kNames = 0x3244C, kMatrices = 686, kRowNameUses = 19;
struct ScriptPatch {
  uint32_t at;
  std::vector<uint32_t> host;
  std::vector<std::vector<uint32_t>> mine;  // por invitado (vacío = el del anfitrión)
};
// Usos del número de avión elegido que deciden el renglón: con un invitado elegido valen su número de menú (15, 16...;
// el resto del guion trabaja con el anfitrión, porque sus tablas solo tienen 15 aviones).
std::vector<ScriptPatch> g_row_uses;

void AddMenuRow(uint8_t* base, uint32_t buffer, uint32_t size) {
  g_row_uses.clear();
  auto u32 = [&](uint32_t ea) { return PPC_LOAD_U32(ea); };
  auto fail = [](const char* why) { REXLOG_WARN("AC6 avión 16: la lista del hangar queda con 15 renglones ({})", why); };
  // Recurso (FHM) -> hijo 0 (FHM) -> hijo 0 (película); el hijo 1 es la primera textura.
  if (u32(buffer) != 0x46484D20) return fail("recurso");
  const uint32_t inner = buffer + u32(buffer + 0x14);
  if (inner + 0x1000 > buffer + size || u32(inner) != 0x46484D20) return fail("recurso interior");
  const uint32_t children = u32(inner + 0x10), m = inner + u32(inner + 0x14), limit = inner + u32(inner + 0x18);
  if (children < 2 || children > 4096 || limit > buffer + size || limit < m + kMovieSize) return fail("tamaño");
  if (u32(m) != 0x53574700 || std::memcmp(base + m + 8, "acSelect", 8) != 0 || u32(m + 0x54) != 0x25070 ||
      u32(m + 0x58) != kMatrices || u32(m + 0xB8) != kInstances || u32(m + 0xBC) != kNames)
    return fail("película distinta");

  // Las dos piezas: {profundidades, etiquetas, cuentas, cuadros, n}; su único cuadro es {lista, 15} y cada orden de la
  // lista, {4 poner, profundidad, pieza, nombre, matriz}.
  struct Group {
    uint32_t sprite, frame, tags, piece, matrix, step;
  };
  constexpr Group kGroups[] = {{0x23EC8, 0x1350C, 0x133E0, 119, 0x1CC, 5}, {0x23FF4, 0x14C14, 0x14AE8, 133, 0x21B, 1}};
  for (const Group& g : kGroups)
    if (u32(m + g.sprite + 12) != g.frame || u32(m + g.frame) != g.tags || u32(m + g.frame + 4) != 15 ||
        u32(m + g.tags + 8) != g.piece || u32(m + g.tags + 14 * 20 + 16) != g.matrix)
      return fail("grupo de renglones distinto");
  constexpr uint32_t kLoops[] = {0x84D4, 0x8C48, 0xA00C, 0xBC30, 0xC378};
  for (uint32_t at : kLoops)
    if (u32(m + at) != 0x2E || u32(m + at + 8) != 7 || u32(m + at + 12) != 14 || u32(m + at + 16) != 0x5C)
      return fail("bucle distinto");

  // Un renglón por invitado: 15 + n, con los nombres txt_A_0.. (la película trae hasta txt_A_23).
  const uint32_t extra = std::clamp<uint32_t>(uint32_t(g_guests.size()), 1, 8), total = 15 + extra;
  std::array<uint32_t, 24> names{};
  for (uint32_t row = 0; row < total; ++row) {
    const std::string name = "txt_A_" + std::to_string(row);
    uint32_t i = 0;
    while (i < kInstances && std::strcmp(reinterpret_cast<const char*>(base + m + u32(m + kNames + 4 * i)), name.c_str()) != 0) ++i;
    if (i == kInstances) return fail("nombres");
    names[row] = i;
  }
  std::vector<uint32_t> prefixes;
  for (uint32_t ea = m + kMovieCode; ea < m + kMovieCodeEnd; ea += 4)
    if (u32(ea) == 0 && u32(ea + 4) == kConstSel) prefixes.push_back(ea + 4);
  if (prefixes.size() != kRowNameUses) return fail("usos del nombre");

  uint32_t at = (kMovieSize + 15) & ~15u;
  const uint32_t need = (kMatrices + 2 * extra) * 64 + 2 * total * 20 + 64;
  if (m + at + need > limit) return fail("sin hueco");
  auto table = [&](uint32_t from, uint32_t count, uint32_t entry, uint32_t extra) {
    const uint32_t to = at;
    std::memcpy(base + m + to, base + m + from, count * entry);
    at += (count + extra) * entry;
    return to;
  };
  // Posiciones: la del renglón 15 más el paso entre los dos últimos (la altura es la palabra 13 de la matriz).
  // Matriz kMatrices + 2 · r + grupo para el renglón 15 + r.
  const uint32_t matrices = table(0x25070, kMatrices, 64, 2 * extra);
  for (uint32_t r = 0; r < extra; ++r)
    for (uint32_t i = 0; i < 2; ++i) {
      const uint32_t last = m + matrices + kGroups[i].matrix * 64, now = m + matrices + (kMatrices + 2 * r + i) * 64;
      std::memcpy(base + now, base + last, 64);
      const float y = std::bit_cast<float>(u32(last + 52)), before = std::bit_cast<float>(u32(last - 64 + 52));
      PPC_STORE_U32(now + 52, std::bit_cast<uint32_t>(y + (r + 1) * (y - before)));
    }
  // Profundidades más juntas: con 17 renglones siguen dentro de las que cada grupo ya tenía (0..84 de 6 en 6 y 0..28 de
  // 2 en 2; ahora de 5 en 5 y de 1 en 1), sin pisar otras piezas.
  for (uint32_t i = 0; i < 2; ++i) {
    const Group& g = kGroups[i];
    const uint32_t tags = table(g.tags, 15, 20, extra);
    for (uint32_t k = 0; k < 15; ++k) {
      PPC_STORE_U32(m + tags + k * 20 + 4, k * g.step);
      PPC_STORE_U32(m + tags + k * 20 + 12, names[k]);
    }
    for (uint32_t r = 0; r < extra; ++r) {
      const uint32_t last = m + tags + (15 + r) * 20;
      const uint32_t tag[] = {4, (15 + r) * g.step, g.piece, names[15 + r], kMatrices + 2 * r + i};
      for (uint32_t k = 0; k < 5; ++k) PPC_STORE_U32(last + k * 4, tag[k]);
    }
    PPC_STORE_U32(m + g.frame, tags);
    PPC_STORE_U32(m + g.frame + 4, total);
  }
  PPC_STORE_U32(m + 0x54, matrices);
  PPC_STORE_U32(m + 0x58, kMatrices + 2 * extra);
  PPC_STORE_U32(inner + 0x14 + 4 * children, at);  // tamaño del hijo 0
  for (uint32_t l : kLoops) PPC_STORE_U32(m + l + 12, 14 + extra);
  for (uint32_t ea : prefixes) PPC_STORE_U32(ea, kConstRowName);

  // Usos que cambian con la elección (45 = pasar a número: no hace nada sobre un entero y rellena el hueco).
  const std::vector<uint32_t> tail = {0, kConstRoot, 0x19, 0x2E, 8, 0, kConstAcId, 0x49};
  const std::vector<uint32_t> h = {0, kConstH, 0x19};
  std::vector<std::vector<uint32_t>> fixed, h_fixed;
  for (const Guest& g : g_guests) {
    fixed.push_back({7, g.menu_id, 0x45, 0x45, 0x45, 0x45, 0x45, 0x45});
    h_fixed.push_back({7, g.menu_id, 0x45});
  }
  auto is = [&](uint32_t ea, const std::vector<uint32_t>& w) {
    for (uint32_t i = 0; i < w.size(); ++i)
      if (u32(ea + i * 4) != w[i]) return false;
    return true;
  };
  for (uint32_t ea = m + kMovieCode; ea < m + kMovieCodeEnd - 64; ea += 4) {
    // sel_ + _root.acID (renglón que se deja o se marca) y _root.acID == i (renglón resaltado).
    if (is(ea, tail) && ((u32(ea - 8) == 0 && u32(ea - 4) == kConstRowName) ||
                         is(ea + 32, {0x2E, 8, 0, kConstI, 0x19, 0x44})))
      g_row_uses.push_back({ea, tail, fixed});
  }
  for (uint32_t ea : {m + 0xBD68, m + 0xBE38})  // WEAPON SELECT: sel_ + h y su nombre (300 + h)
    if (is(ea, h)) g_row_uses.push_back({ea, h, h_fixed});
  // Iconos de ELEGIR: wp_icon_0..3 (piezas 198..201) tienen un cuadro por avión que pone el dibujo de su especial
  // en esa casilla; el juego va al del anfitrión (Harrier: cuadro 5, F-2A; S/MTD: cuadro 8, F-15E). Con el invitado,
  // ese cuadro pone los dibujos de su carga (Loadout::icon_*).
  for (size_t gi = 0; gi < g_guests.size(); ++gi) {
    const Loadout& l = g_guests[gi].L();
    for (uint32_t k = 0; k < 4; ++k)
      if (u32(m + l.icon_tag[k]) == 4 && u32(m + l.icon_tag[k] + 8) == l.icon_host[k]) {
        std::vector<std::vector<uint32_t>> mine(g_guests.size());
        mine[gi] = {l.icon_mine[k]};
        g_row_uses.push_back({m + l.icon_tag[k] + 8, {l.icon_host[k]}, mine});
      }
  }
  REXLOG_WARN("AC6 aviones invitados: {} renglones más en la lista del hangar ({} usos)", extra, g_row_uses.size());
}

// guest: índice del invitado elegido en el menú, o -1.
void ShowOwnRow(uint8_t* base, int guest) {
  std::erase_if(g_row_uses, [&](const ScriptPatch& p) {
    auto is = [&](const std::vector<uint32_t>& w) {
      for (uint32_t i = 0; i < w.size(); ++i)
        if (PPC_LOAD_U32(p.at + i * 4) != w[i]) return false;
      return true;
    };
    bool known = is(p.host);
    for (const auto& w : p.mine) known = known || (!w.empty() && is(w));
    if (!known) return true;  // el guion se descargó: no se toca
    const auto& w = guest >= 0 && size_t(guest) < p.mine.size() && !p.mine[guest].empty() ? p.mine[guest] : p.host;
    for (uint32_t i = 0; i < w.size(); ++i) PPC_STORE_U32(p.at + i * 4, w[i]);
    return false;
  });
}

thread_local uint32_t t_row = 0;
thread_local bool t_host_id = false;  // la consulta 228 responde el id real (5)
thread_local bool t_real_host = false;  // se lee el F-2A de serie del hangar (G().virt_host): sin redirigir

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
  if (G().loaded) return;
  G().loaded = true;
  G().dirty = false;
  G().slots = {};
  std::ifstream in(Root() / (std::string(G().kind->save) + ".txt"));
  std::string line;
  while (std::getline(in, line)) {
    std::istringstream is(line);
    if (line.rfind("e ", 0) == 0) {  // contadores: «e ranura jugador pintura n0 n1 n2 n3»
      std::string tag;
      size_t n = 0, pl = 0, paint = 0;
      std::array<uint32_t, 4> v{};
      if (is >> tag >> n >> pl >> paint >> v[0] >> v[1] >> v[2] >> v[3] && n < G().slots.size() && pl < 2 && paint < 35)
        G().slots[n].stats[pl][paint] = v;
      continue;
    }
    size_t n = 0;
    std::string sel, extra;  // hasta el 14/12/2026 iba detrás la primera especial; ya no se usa
    if (!(is >> n >> sel) || n >= G().slots.size()) continue;
    Parse(sel, G().slots[n].sel);
    while (is >> extra) {  // «s:» segunda especial y «l:» última elegida, una cifra por jugador (casilla + 1)
      auto& v = extra.rfind("s:", 0) == 0 ? G().slots[n].second : extra.rfind("l:", 0) == 0 ? G().slots[n].last : G().slots[n].sel;
      if (&v == &G().slots[n].sel) continue;
      for (size_t i = 0; i < kPlayers && i + 2 < extra.size(); ++i) v[i] = uint8_t(std::clamp(extra[i + 2] - '0', 0, 4));
    }
  }
}

void MarkDirty() {
  G().dirty = true;
  G().dirty_time = fs::file_time_type::clock::now();
}

void Save() {
  const fs::path path = Root() / (std::string(G().kind->save) + ".txt"), tmp = Root() / (std::string(G().kind->save) + ".tmp");
  {
    std::ofstream out(tmp, std::ios::trunc);
    out << "# Avion " << G().menu_id + 1 << " (" << G().kind->name << "): ranura y jugadores que lo llevan\n";
    for (size_t i = 0; i < G().slots.size(); ++i) {
      out << i << ' ' << Text(G().slots[i].sel) << " s:";
      for (uint8_t v : G().slots[i].second) out << char('0' + v);
      out << " l:";
      for (uint8_t v : G().slots[i].last) out << char('0' + v);
      out << '\n';
    }
    for (size_t i = 0; i < G().slots.size(); ++i)
      for (size_t pl = 0; pl < 2; ++pl)
        for (size_t k = 0; k < 35; ++k) {
          const auto& v = G().slots[i].stats[pl][k];
          if (v[0] || v[1] || v[2] || v[3])
            out << "e " << i << ' ' << pl << ' ' << k << ' ' << v[0] << ' ' << v[1] << ' ' << v[2] << ' ' << v[3] << '\n';
        }
    if (!out) return;
  }
  std::error_code ec;
  fs::rename(tmp, path, ec);
  if (ec) REXLOG_ERROR("AC6 avión 16: no se pudo guardar {}", path.string());
  else G().dirty = false;
}

// Guarda la elección cuando el juego acaba de guardar la partida: así ambos van siempre a la par.
void Poll(bool now = false) {
  if (!G().dirty) return;
  const int64_t ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::steady_clock::now().time_since_epoch()).count();
  if (!now && ms - G().last_poll < 1000) return;
  G().last_poll = ms;
  std::error_code ec;
  for (const auto& profile : fs::directory_iterator(Root(), ec)) {
    const fs::path save = profile.path() / "4E4D07D1" / "00000001" / "sav_acecombat6" / "save.dat";
    std::error_code e2;
    const auto t = fs::last_write_time(save, e2);
    if (!e2 && t >= G().dirty_time) {
      Save();
      return;
    }
  }
}

Slot& Reg(uint8_t* base) {
  Load();
  return G().slots[SlotIndex(base)];
}

bool SelectedFor(uint8_t* base, uint32_t player) {
  return player < kPlayers && Reg(base).sel[player] && Ld(base, Record(base) + kChoice + 12 * player) == G().host;
}

void Select(uint8_t* base, uint32_t player, bool on) {
  if (player >= kPlayers) return;
  uint8_t& s = Reg(base).sel[player];
  if (s == uint8_t(on)) return;
  s = on;
  MarkDirty();
}

// WEAPON SELECT en dos pasos (pedido del usuario, 15/12): la partida guarda una sola especial por jugador, la primera; la
// segunda (o ninguna) va en el registro propio. Ojo: el juego escribe en la partida la especial resaltada al mover el
// cursor, no al confirmar (hasta el 15/12 se tomaba eso por una elección y la segunda salía sola).
// El primer paso no pasa por el menú: si el guion del menú recibe la A, avanza solo a su página siguiente aunque el juego
// siga en WEAPON SELECT (prueba-20261215-032932). Así que en el primer paso la A no le llega (PadHangar, hilo del mando)
// y el port anota la especial resaltada; la A del segundo paso sí le llega y avanza como siempre.
// Paso por jugador: 0 fuera de WEAPON SELECT o en la primera, 2 eligiendo la segunda; y la primera ya elegida.
std::array<std::atomic<uint8_t>, 2> g_step{};
std::array<std::atomic<uint32_t>, 2> g_first_pick{};
// Aviso en pantalla (PadHangar lo pone, el menú del port lo dibuja): 0 nada, 1 primer paso, 2 segundo; y la primera.
std::atomic<uint8_t> g_ws_show{0};
std::atomic<const Loadout*> g_ws_loadout{nullptr};
std::atomic<uint32_t> g_ws_first{0};
std::atomic<int64_t> g_ws_ms{0};

// Elección del hangar del jugador 0 mientras Mount pone la casilla nueva en la partida para montarla (kNoSlot fuera de
// Mount). Sin esto, al cambiar de especial con BACK la compañera parecía la misma arma y se ocultaba (16/12).
std::atomic<uint32_t> g_mount_saved_choice{kNoSlot};

// Las dos especiales del jugador: la elegida y la segunda (kNoSlot si no hay).
bool Pair(uint8_t* base, uint32_t player, uint32_t& first, uint32_t& second) {
  if (!SelectedFor(base, player)) return false;
  const uint32_t saved = player == 0 ? g_mount_saved_choice.load() : kNoSlot;
  first = saved < kNoSlot ? saved : Ld(base, Record(base) + kChoice + 8 + 12 * player);
  if (first >= kNoSlot) return false;
  const uint32_t s = Reg(base).second[player];
  second = s >= 1 && s <= 4 && s - 1 != first ? s - 1 : kNoSlot;
  return true;
}

// --- Intercambio con los datos del F-2A ----------------------------------------------------------


// Contadores del hangar en la partida: 16 bytes por jugador (2, el segundo 8400 bytes después), avión (15) y pintura (35)
// desde la ranura + 1248; en +4 DESTROYED, +8 SORTIE y dos más (+12, +16) que el juego suma al acabar una misión
// (822CC520). USAGE sale de ellos (82144A50). Desde el 16/12/2026 cada invitado lleva los suyos en su registro.
constexpr uint32_t kStatBase = 1252, kStatSize = 16;
uint32_t StatAt(uint8_t* base, uint32_t player, uint32_t plane, uint32_t paint) {
  return Record(base) + kStatBase + kStatSize * ((player * 15 + plane) * 35 + paint);
}

// Marcas de la partida (disponible y comprado, pinturas y especiales) que se sustituyen: el avión 16
// lo tiene todo; las demás pinturas del F-2A no son suyas.
struct Flag {
  uint32_t offset, size, own;  // own 0 = las pinturas del paquete
};
std::array<Flag, 4> Flags() {
  const Guest& g = G();
  return {{{g.PaintAvail(), kMaxPaints, 0}, {g.SpecialAvail(), 4, kSpecials}, {g.PaintOwned(), kMaxPaints, 0},
           {g.SpecialOwned(), 4, kSpecials}}};
}

void SwapIn(uint8_t* base, uint32_t hangar) {
  G().swap = {true, Record(base), hangar};
  uint32_t k = 0;
  for (const auto& f : Flags()) {
    for (uint32_t i = 0; i < f.size; ++i) {
      const uint32_t ea = G().swap.record + f.offset + i;
      G().saved[k++] = PPC_LOAD_U8(ea);
      PPC_STORE_U8(ea, i < (f.own ? f.own : Paints()) ? 1 : 0);
    }
  }
  // Contadores: los del invitado en el sitio de los de su anfitrión.
  G().saved_stats.clear();
  const Slot& own = Reg(base);
  for (uint32_t pl = 0; pl < 2; ++pl)
    for (uint32_t k = 0; k < 35; ++k)
      for (uint32_t w = 0; w < 4; ++w) {
        const uint32_t ea = StatAt(base, pl, G().host, k) + 4 * w;
        G().saved_stats.push_back(Ld(base, ea));
        St(base, ea, own.stats[pl][k][w]);
      }
  const uint32_t table = Ld(base, hangar + kRowTable);
  if (table && G().swap_rows) St(base, hangar + kRowTable, G().swap_rows);
  else G().swap.hangar = 0;
}


void SwapOut(uint8_t* base) {
  uint32_t k = 0;
  for (const auto& f : Flags())
    for (uint32_t i = 0; i < f.size; ++i) PPC_STORE_U8(G().swap.record + f.offset + i, G().saved[k++]);
  if (G().saved_stats.size() == 2 * 35 * 4) {
    size_t i = 0;
    for (uint32_t pl = 0; pl < 2; ++pl)
      for (uint32_t k2 = 0; k2 < 35; ++k2)
        for (uint32_t w = 0; w < 4; ++w)
          St(base, G().swap.record + kStatBase + kStatSize * ((pl * 15 + G().host) * 35 + k2) + 4 * w, G().saved_stats[i++]);
    G().saved_stats.clear();
  }
  if (G().swap.hangar) St(base, G().swap.hangar + kRowTable, G().table);
  G().swap.on = false;
}

// Dentro de este ámbito el juego ve los datos del invitado (G()) en el sitio de su anfitrión.
class AsSixteen {
 public:
  AsSixteen(uint8_t* base, uint32_t hangar) : base_(base), g_(t_g), mine_(!G().swap.on) {
    if (!mine_) return;
    G().table = Ld(base, hangar + kRowTable);
    SwapIn(base, hangar);
  }
  ~AsSixteen() {
    Use u(*g_);
    if (mine_ && G().swap.on) SwapOut(base_);
  }

 private:
  uint8_t* base_;
  Guest* g_;
  bool mine_;
};

// Lo contrario, para las llamadas anidadas que necesitan los datos reales: de todos los invitados.
class AsStock {
 public:
  explicit AsStock(uint8_t* base) : base_(base) {
    for (Guest& g : g_guests) {
      Use u(g);
      if (!g.swap.on) continue;
      undo_.push_back({&g, g.swap.hangar});
      SwapOut(base_);
    }
  }
  ~AsStock() {
    for (auto it = undo_.rbegin(); it != undo_.rend(); ++it) {
      Use u(*it->first);
      SwapIn(base_, it->second);
    }
  }

 private:
  uint8_t* base_;
  std::vector<std::pair<Guest*, uint32_t>> undo_;
};

// --- Lista del hangar ----------------------------------------------------------------------------

// Datos del invitado: parte de la fila de su anfitrión. La tabla queda puesta para siempre: la elección de arma y
// STANDBY leen la fila del invitado fuera del intercambio.
uint32_t TableRows() { return kFirstMenuId + uint32_t(g_guests.size()); }
void BuildRow(uint8_t* base, uint32_t hangar) {
  const uint32_t table = Ld(base, hangar + kRowTable);
  if (!table) return;
  // Tabla completa: las 15 filas del juego y la de cada invitado en su índice del menú (15, 16...), que es donde el
  // hangar busca sus especiales; las del anfitrión siguen siendo las suyas.
  if (!g_rows_table) g_rows_table = GuestAlloc(TableRows() * kRowSize);
  if (!g_rows_table) return;
  const uint32_t rows = g_rows_table;
  G().row = rows + G().menu_id * kRowSize;
  if (table != rows) std::memcpy(base + rows, base + table, kFirstMenuId * kRowSize);
  std::memcpy(base + G().row, base + rows + G().host * kRowSize, kRowSize);
  // Pinturas de más: el bloque de la primera (estadísticas y munición). Los del anfitrión solo están llenos en sus tres.
  for (uint32_t d = kDiscPaints; d < Paints(); ++d)
    std::memcpy(base + G().row + 20 + 52 * d, base + G().row + 20, 52);
  St(base, hangar + kRowTable, rows);
  // Repertorio propio: 4 especiales a elegir (cuenta en +0, tipos en +16..19) y, desde +20, un bloque de 52 bytes por pintura con
  // sus estadísticas y su munición (+32 misiles, +36.. especiales). Los del anfitrión solo están llenos en sus tres pinturas.
  const auto& ids = L().ids;
  St(base, G().row, 4);
  St(base, G().row + 16, ids[0] << 24 | ids[1] << 16 | ids[2] << 8 | ids[3]);
  for (uint32_t d = 0; d < Paints(); ++d)
    for (uint32_t k = 0; k < 4; ++k) St(base, G().row + 20 + 52 * d + 36 + 4 * k, L().counts[k]);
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

// Mientras el juego ve el invitado en el sitio de su anfitrión (AsSixteen), el panel del hangar lee la fila del
// anfitrión: esta copia lleva el invitado en las dos. Tras BuildRow de todos los invitados.
void BuildSwapRows(uint8_t* base) {
  if (!g_rows_table || !G().row) return;
  if (!G().swap_rows) G().swap_rows = GuestAlloc(TableRows() * kRowSize);
  if (!G().swap_rows) return;
  std::memcpy(base + G().swap_rows, base + g_rows_table, TableRows() * kRowSize);
  std::memcpy(base + G().swap_rows + G().host * kRowSize, base + G().row, kRowSize);
}

uint32_t Head(uint8_t* base, uint32_t hangar) { return Ld(base, hangar + kHead); }
bool HeadIsMine(uint8_t* base, uint32_t hangar) {
  return G().node && G().hangar == hangar && Head(base, hangar) == G().node;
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
    St(base, node + kParent, G().node);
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
  St(base, hangar + kModelOf + 4 * player, G().virt);
  St(base, hangar + kPaintOf + 4 * player, G().virt + 1 + (paint < Paints() ? paint : 0));
}

// Coloca la cabeza de la lista en lo que el jugador lleva, distinguiendo los dos nodos con id 5.
void PointHead(uint8_t* base, uint32_t hangar) {
  if (!G().node || G().hangar != hangar) return;
  const uint32_t player = Ld(base, hangar + kPlayer);
  const uint32_t rec = Record(base);
  if (SelectedFor(base, player)) {
    St(base, hangar + kHead, G().node);
    St(base, G().node + kPaint, Find(base, Ld(base, G().node + kPaint), Ld(base, rec + kChoice + 4 + 12 * player)));
    St(base, G().node + kSpecial, Find(base, Ld(base, G().node + kSpecial), Ld(base, rec + kChoice + 8 + 12 * player)));
  } else if (Head(base, hangar) == G().node) {
    for (uint32_t n = Ld(base, G().node + kNext), i = 0; i < 32 && n != G().node; ++i, n = Ld(base, n + kNext)) {
      if (Ld(base, n + kValue) == G().host) {
        St(base, hangar + kHead, n);
        break;
      }
    }
  }
}

// Al entrar, el hangar cambia de avión a quien lleve una pintura sin comprar. La del avión 16 no
// consta como comprada en el F-2A, así que se marca hasta que acaba esa comprobación.

void MaskOwnership(uint8_t* base) {
  const uint32_t rec = Record(base);
  for (uint32_t j = 0; j < 2; ++j) {
    if (!SelectedFor(base, j)) continue;
    const uint32_t paint = Ld(base, rec + kChoice + 4 + 12 * j);
    if (paint >= Paints()) continue;
    const uint32_t ea = rec + G().PaintOwned() + paint;
    G().masked[j] = {ea, PPC_LOAD_U8(ea)};
    PPC_STORE_U8(ea, 1);
  }
}

void UnmaskOwnership(uint8_t* base) {
  for (int j = 1; j >= 0; --j) {
    if (G().masked[j].first) PPC_STORE_U8(G().masked[j].first, G().masked[j].second);
    G().masked[j] = {};
  }
}

// after: nodo de otro invitado tras el que va este (0 = detrás del último avión del juego).
void BuildNode(uint8_t* base, uint32_t hangar, uint32_t after_guest) {
  G().node = 0;
  G().hangar = hangar;
  if (PPC_LOAD_U8(hangar + kBuying)) return;  // en la tienda no sale
  std::vector<uint32_t> paints, specials;
  for (uint32_t i = 0; i < Paints(); ++i) paints.push_back(i);
  const uint32_t count_sp = G().row ? std::min(Ld(base, G().row), kSpecials) : 4u;
  for (uint32_t i = 0; i < count_sp; ++i) specials.push_back(i);
  if (paints.empty()) return;
  if (!G().nodes) G().nodes = GuestAlloc(kNodeSize * (1 + 2 * (kMaxPaints + kSpecials)));
  if (!G().nodes) return;

  const uint32_t me = G().nodes;
  uint32_t next = me + kNodeSize;
  std::memset(base + me, 0, kNodeSize);
  G().node = me;
  for (uint32_t at : {kOwnedPaints, kAllPaints}) St(base, me + at, Ring(base, next, paints));
  for (uint32_t at : {kOwnedSpecials, kAllSpecials}) St(base, me + at, Ring(base, next, specials));
  St(base, me + kPaint, Ld(base, me + kOwnedPaints));
  St(base, me + kSpecial, Ld(base, me + kOwnedSpecials));
  for (uint32_t at : {36, 38, 46}) PPC_STORE_U16(me + at, uint16_t(paints.size()));
  for (uint32_t at : {40, 42, 44}) PPC_STORE_U16(me + at, uint16_t(specials.size()));
  St(base, me + kValue, G().host);

  // Detrás del último avión del juego, o del invitado anterior.
  const uint32_t head = Head(base, hangar), count = Ld(base, hangar + kNodes);
  if (!head || !count) {
    St(base, me + kNext, me);
    St(base, me + kPrev, me);
    St(base, hangar + kHead, me);
  } else {
    uint32_t last = head;
    for (uint32_t n = head, i = 0; i < count; ++i, n = Ld(base, n + kNext))
      if (Ld(base, n + kValue) > Ld(base, last + kValue)) last = n;
    if (after_guest) last = after_guest;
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
  if (mine) {
    UseOwnResources(base, hangar, player);
  } else {
    const uint32_t j = player > 1 ? 0 : player;
    for (uint32_t at : {kModelOf, kPaintOf}) {
      const uint32_t n = Ld(base, hangar + at + 4 * j);
      if (n >= G().HostModel() && n <= G().HostModel() + kDiscPaints) St(base, hangar + at + 4 * j, G().virt_host + n - G().HostModel());
    }
  }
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
  const uint32_t id = G().short_text;
  if (!rec || !map || !text || rec_len < (id + 1) * 32) return;
  const uint32_t n = map_len / 8;
  // Registro libre: «----» (en los otros idiomas los números se corren uno y ahí hay otros textos: no se tocan).
  auto dashes = [&](uint32_t txt) {
    const uint32_t d = rec + txt * 32;
    if (PPC_LOAD_U16(d) != 4) return false;
    for (uint32_t c = 0; c < 4; ++c) {
      const uint32_t code = PPC_LOAD_U16(text + (u32(d + 4) + c) * 2);
      if (code >= n || PPC_LOAD_U16(map + code * 8) != u'-') return false;
    }
    return true;
  };
  if (!dashes(id)) return;
  // Texto en memoria propia con los códigos de letra más cercanos a los de ref (misma fuente); el registro
  // del texto pasa a apuntar ahí con su nueva longitud.
  auto put = [&](uint32_t txt, std::u16string_view s, uint32_t ref, uint32_t newline = ~0u) -> bool {
    std::vector<uint16_t> codes(s.size());
    for (size_t c = 0; c < s.size(); ++c) {
      if (s[c] == u'\n' && newline != ~0u) {
        codes[c] = uint16_t(newline);
        continue;
      }
      // La de la misma fuente que ref (registro de 8 bytes: letra, fuente...); si no hay, la más cercana. Por
      // cercanía sola, la «S» y la «T» de «F-15 S/MTD» salían de la fuente de al lado (prueba-20261215-211912).
      const uint16_t font = ref < n ? PPC_LOAD_U16(map + ref * 8 + 2) : 0xFFFF;
      uint32_t best = ~0u;
      for (uint32_t i = 0; i < n; ++i) {
        if (PPC_LOAD_U16(map + i * 8) != uint16_t(s[c])) continue;
        const uint32_t dist = (i > ref ? i - ref : ref - i) + (PPC_LOAD_U16(map + i * 8 + 2) == font ? 0 : 0x100000);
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
  // Nombre corto del renglón del invitado en la lista (H50000_3xx, 300 + número de menú, que se redirige aquí): mismo
  // formato que el del CFA-44 (2267).
  const bool english = rec_len >= 2300 * 32 && PPC_LOAD_U16(rec + 2237 * 32) == 21;
  const uint32_t ref = PPC_LOAD_U16(text + u32(rec + id * 32 + 4) * 2);
  if (english)
    for (uint32_t b = 0; b < 32; b += 4) PPC_STORE_U32(rec + id * 32 + b, u32(rec + 2267 * 32 + b));
  if (!put(id, english ? G().kind->short_en : G().kind->short_other, ref)) return;
  REXLOG_INFO("AC6 avión {}: nombre puesto en el menú", G().menu_id + 1);

  // Nombre completo (pantalla de espera y ficha): el juego lo pide con la etiqueta H50000_1xx
  // (100 + id), textos 2237..2251. H50000_115 no existe y cae en «VERY EASY» (400). El texto 2252
  // («----», tras la lista y sin uso) pasa a apuntar a memoria propia con el nombre del Harrier y la
  // etiqueta se redirige a él (rex_sub_822C16F0). Solo en el bloque inglés (3974 textos), el que se ve.
  if (!english || rec_len < (G().full_text + 1) * 32 || !dashes(G().full_text)) return;
  const uint32_t r = rec + G().full_text * 32;
  for (uint32_t b = 0; b < 32; b += 4) PPC_STORE_U32(r + b, u32(rec + 2251 * 32 + b));  // mismo formato que el CFA-44
  if (!put(G().full_text, G().kind->full, PPC_LOAD_U16(text + u32(rec + 2237 * 32 + 4) * 2))) return;
  G().full_name = true;
  REXLOG_INFO("AC6 avión {}: nombre completo puesto", G().menu_id + 1);
  if (!G().Harrier()) return;

  // Textos propios en los registros del anfitrión, guardados aparte (ShowOwnDescription los pone y los quita).
  // Salto de línea: el código del texto que no es una letra imprimible.
  auto newline_of = [&](uint32_t txt) {
    const uint32_t d = rec + txt * 32, d_text = text + u32(d + 4) * 2;
    for (uint32_t c = 0; c < PPC_LOAD_U16(d); ++c) {
      const uint32_t code = PPC_LOAD_U16(d_text + c * 2);
      const uint32_t ch = code < n ? PPC_LOAD_U16(map + code * 8) : 0xFFFF;
      if (ch < 0x20 || ch == 0xFFFF) return code;
    }
    return ~0u;
  };
  auto own = [&](uint32_t txt, std::u16string_view str, uint32_t newline = ~0u) {
    if (rec_len < (txt + 1) * 32) return;
    std::erase_if(G().own, [&](const OwnText& o) { return o.rec == rec + txt * 32 || !o.rec; });
    OwnText o;
    const uint32_t d = rec + txt * 32;
    const uint32_t d_text = text + u32(d + 4) * 2;
    if (newline == ~0u) newline = newline_of(txt);
    uint8_t host[32];
    std::memcpy(host, base + d, 32);
    if (!put(txt, str, PPC_LOAD_U16(d_text), newline)) {
      std::memcpy(base + d, host, 32);
      return;
    }
    std::memcpy(o.mine, base + d, 32);
    std::memcpy(o.host, host, 32);
    std::memcpy(base + d, host, 32);
    o.rec = d;
    G().own.push_back(o);
  };
  own(kPanelNames + kNamePos[0], u"UGBL");  // panel WEAPONS: las cuatro, cada una con su munición
  // WEAPON SELECT: cada arma con su nombre y su subtítulo del juego (del 14 al 15/12 eran conjuntos «UGBL+RCL»).
  (void)kSelectNames;
  (void)kSelectSubtitles;
  (void)newline_of;
}

// --- Las dos especiales elegidas ---------------------------------------------------------------------

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// El hilo de entrada pide el cambio de arma (SELECT); la simulación lo aplica.
std::atomic<int64_t> g_armed_ms{0};  // último cuadro con un invitado armado en misión
std::atomic<bool> g_change{false};

// Armas del jugador en el actor (ver 822322E0, 8222CF38 y 82226748).
constexpr uint32_t kGunAmmo = 6004, kMissileAmmo = 6008, kSpecialAmmo = 6012, kCurrentWeapon = 5016,
                   kChangePressed = 2136, kActorSlot = 9456;
// Lanzamientos de la especial: 24 fichas de 40 bytes (+12 recarga que falta, +16, +32 punto, +36 estado: 1 recargando,
// 2 sin munición) y los índices de ficha y de punto siguientes.
constexpr uint32_t kLaunches = 5044, kLaunchSize = 40, kLaunchCount = 24, kNextLaunch = 6024, kNextPoint = 6028;
struct Reload {
  uint32_t entry = 0, point = 0, w16 = 0;
  float left = 0;
};
struct WeaponState {
  uint32_t count = 0;
  bool used = false;  // ya estuvo montada: lo demás vale
  uint32_t next_launch = 0, next_point = 0;
  double at = 0;  // segundos de simulación al quitarla
  std::vector<Reload> reloads;
};
struct {
  uint32_t actor = 0, first = 0, second = kNoSlot;
  double time = 0;
  std::array<WeaponState, 4> slot;  // munición y recargas de cada casilla mientras no está puesta
  bool forced = false;              // el cambio lo pidió SELECT: se borra la marca tras el paso
  std::array<uint32_t, 4> ids{};    // armas de la carga del invitado que vuela
  void* guest = nullptr;
} g_mission;

// HUD del panel de armas: lo que hay que escribir en el renglón de más.
struct {
  std::atomic<bool> on{false};
  std::atomic<uint32_t> count[2]{};
  std::atomic<uint32_t> slot[2]{};
  std::atomic<uint32_t> id[2]{};  // id de arma de cada renglón (su rótulo)
  std::atomic<int> active{0};
} g_hud;

// Cuentas de la tabla del anfitrión por casilla (Loadout::host_counts): la misión las ajusta por dificultad y el
// invitado aplica la misma proporción a las suyas.

uint32_t Global(uint8_t* base) { return Ld(base, 0x826E4E54); }

}  // namespace

bool Available() { return g_rows != 0; }

void PadWeapon(uint16_t& buttons) {
  // SELECT (BACK) cambia de arma: el juego no lo ve. El mismo estado del mando puede pasar más de una vez por aquí ya
  // sin el botón, así que una pulsación cuenta solo si no se vio en los últimos 100 ms.
  static int64_t s_seen = 0;
  if (!(buttons & 0x0020)) return;
  const int64_t now = NowMs();
  if (now - g_armed_ms.load(std::memory_order_relaxed) > 500) return;  // fuera de la misión, o en pausa
  if (now - s_seen > 100) g_change.store(true);
  s_seen = now;
  buttons &= ~uint16_t(0x0020);
}

void PadHangar(uint8_t* base, uint16_t& buttons) {
  // WEAPON SELECT del Harrier en dos pasos (ver g_step). Como en PadWeapon, un botón se da por soltado tras 80 ms sin
  // verlo; mientras sigue pulsado, se le sigue quitando al juego si se le quitó al pulsarlo.
  static int64_t s_a_last = 0, s_b_last = 0;
  static bool s_a_eat = false, s_b_eat = false;
  const int64_t now = NowMs();
  const bool a_fresh = (buttons & 0x1000) && now - s_a_last > 80;
  const bool b_fresh = (buttons & 0x2000) && now - s_b_last > 80;
  if (buttons & 0x1000) s_a_last = now;
  if (buttons & 0x2000) s_b_last = now;
  if (a_fresh) s_a_eat = false;
  if (b_fresh) s_b_eat = false;
  uint32_t player = 2;
  // El invitado que lleva el jugador del hangar (cada uno tiene su anfitrión, así que a lo sumo uno).
  Guest* hg = nullptr;
  if (g_rows && Context(base) && ac6::CurrentScreenId() == 0x8206341Cu)
    for (Guest& g : g_guests) {
      Use u(g);
      const uint32_t hangar = G().hangar;
      if (!hangar || !G().node || Ld(base, hangar + kStage) != 1) continue;
      const uint32_t pl = Ld(base, hangar + kPlayer);
      if (pl < 2 && SelectedFor(base, pl)) {
        hg = &g;
        player = pl;
        break;
      }
    }
  if (!hg) {
    g_ws_show.store(0);
  } else {
    Use use(*hg);
    g_ws_loadout.store(&L());
    const uint32_t pick = Ld(base, Record(base) + kChoice + 8 + 12 * player);
    if (a_fresh && g_step[player] != 2 && pick < kNoSlot) {
      g_first_pick[player] = pick;
      g_step[player] = 2;
      s_a_eat = true;
      REXLOG_WARN("AC6 avión {}: jugador {}: primera especial {}; elige la segunda (la misma = sola)", G().menu_id + 1,
                  player, L().names[pick]);
    } else if (b_fresh && g_step[player] == 2) {
      g_step[player] = 0;
      s_b_eat = true;
      REXLOG_WARN("AC6 avión {}: jugador {}: vuelve a la primera especial", G().menu_id + 1, player);
    }
    g_ws_first.store(g_first_pick[player]);
    g_ws_show.store(g_step[player] == 2 ? 2 : 1);
    g_ws_ms.store(now);
  }
  if (s_a_eat) buttons &= ~uint16_t(0x1000);
  if (s_b_eat) buttons &= ~uint16_t(0x2000);
}

std::string HangarNotice() {
  const uint8_t show = g_ws_show.load();
  const Loadout* l = g_ws_loadout.load();
  if (!show || !l || NowMs() - g_ws_ms.load() > 300) return {};
  if (show == 1) return fmt::format("{}  ·  ARMA ESPECIAL 1/2\nA: elegir la primera (va en {})", l->label, l->first_where);
  const uint32_t f = std::min<uint32_t>(g_ws_first.load(), kNoSlot - 1);
  return fmt::format("{}  ·  ARMA ESPECIAL 2/2  (primera: {})\nA: elegir la segunda ({})\n"
                     "{} otra vez: llevar solo {}, en los seis pilones  ·  B: volver",
                     l->label, l->names[f], l->second_where, l->names[f], l->names[f]);
}

namespace {

// Quita la especial puesta (guardando munición y recargas) y monta la de otra casilla. Como el rearme del mensaje 2005,
// pero sin regalar recargas: las de los misiles siguen igual y las de cada especial, descontando el tiempo pasado.
void Mount(PPCContext& ctx, uint8_t* base, uint32_t actor, uint32_t target) {
  const uint32_t cur = Ld(base, actor + kActorSlot) & 3;
  WeaponState& out = g_mission.slot[cur];
  out.count = Ld(base, actor + kSpecialAmmo);
  out.used = true;
  out.next_launch = Ld(base, actor + kNextLaunch);
  out.next_point = Ld(base, actor + kNextPoint);
  out.at = g_mission.time;
  out.reloads.clear();
  for (uint32_t i = 0; i < kLaunchCount; ++i) {
    const uint32_t e = actor + kLaunches + i * kLaunchSize;
    if (Ld(base, e + 36) == 1)
      out.reloads.push_back({i, Ld(base, e + 32), Ld(base, e + 16), std::bit_cast<float>(Ld(base, e + 12))});
  }
  const uint32_t gun = Ld(base, actor + kGunAmmo), missiles = Ld(base, actor + kMissileAmmo);
  // Recargas del cañón y de los misiles de serie.
  constexpr std::pair<uint32_t, uint32_t> kKeep[] = {{5020, 24}, {6016, 8}, {6104, 80}};
  std::vector<uint8_t> keep;
  for (auto [at, n] : kKeep) keep.insert(keep.end(), base + actor + at, base + actor + at + n);

  const uint32_t choice = Record(base) + kChoice + 8, saved = Ld(base, choice);
  g_mount_saved_choice.store(saved);
  St(base, choice, target);
  // Sin el rearme completo del avión (82230A68): hacía desaparecer el avión y saltar la cámara un cuadro (video del
  // usuario, 14/12). Basta con volver a montar las armas, como al cambiar de especial cualquier otro avión.
  PPCContext call = ctx;
  call.r3.u64 = actor;
  call.lr = 0x8223294C;
  rex_sub_822322E0(call, base);
  WeaponState& in = g_mission.slot[target];
  call = ctx;
  call.r3.u64 = actor;
  call.r4.u64 = gun;
  call.r5.u64 = missiles;
  call.r6.u64 = in.count;
  call.lr = 0x82232960;
  rex_sub_8222CF38(call, base);
  St(base, choice, saved);  // la partida conserva la elección del hangar
  g_mount_saved_choice.store(kNoSlot);

  size_t k = 0;
  for (auto [at, n] : kKeep) {
    std::memcpy(base + actor + at, keep.data() + k, n);
    k += n;
  }
  if (in.used) {
    St(base, actor + kNextLaunch, in.next_launch);
    St(base, actor + kNextPoint, in.next_point);
    for (const Reload& r : in.reloads) {
      const uint32_t e = actor + kLaunches + r.entry * kLaunchSize;
      if (Ld(base, e + 36) != 0) continue;  // sin munición para ese punto
      const float left = std::max(0.001f, r.left - float(g_mission.time - in.at));
      St(base, e + 12, std::bit_cast<uint32_t>(left));
      St(base, e + 16, r.w16);
      St(base, e + 32, r.point);
      St(base, e + 36, 1);
    }
  }
  REXLOG_WARN("AC6 avión {}: especial {} -> {} ({} disparos)", G().menu_id + 1, L().names[cur], L().names[target],
              in.count);
}

}  // namespace

void BeforeWeaponUpdate(PPCContext& ctx, uint8_t* base, uint32_t actor) {
  if (!g_rows || !Context(base) || !actor) return;
  Guest* hg = GuestOfHost(Ld(base, actor + 180));
  if (!hg) {
    g_hud.on.store(false);
    g_mission.actor = 0;  // otro avión: nada de la misión anterior (la compañera en los pilones, sobre todo)
    return;
  }
  Use use(*hg);
  uint32_t first = 0, second = kNoSlot;
  if (Ld(base, actor + 180) != G().host || !Pair(base, 0, first, second) || Ld(base, actor + kActorSlot) >= 4) {
    g_hud.on.store(false);
    return;
  }
  if (actor != g_mission.actor) {
    g_mission = {};
    g_mission.actor = actor;
    const uint32_t global = Global(base);
    for (uint32_t c = 0; c < 4; ++c)
      g_mission.slot[c].count = global ? ac6::ammo::ExtraSpecial(Ld(base, global + 19248 + 4 * c)) : 0;
    g_change.store(false);
  }
  const uint32_t mounted = Ld(base, actor + kActorSlot);
  g_mission.ids = L().ids;
  g_mission.guest = hg;
  g_mission.first = first;
  g_mission.second = second;
  g_mission.time += std::clamp(ctx.f1.f64, 0.0, 0.2);
  g_armed_ms.store(NowMs(), std::memory_order_relaxed);
  if (g_change.exchange(false) && Ld(base, actor + kChangePressed) == 0) {
    St(base, actor + kChangePressed, 1);
    g_mission.forced = true;
  }
  if (Ld(base, actor + kChangePressed) == 0) return;
  // Vuelta completa: misiles -> primera especial -> segunda -> misiles, saltando las que no tienen disparos. Al montar
  // otra casilla el arma puesta vuelve a ser el misil y el juego, en este mismo paso, pasa de ahí a la especial.
  auto count = [&](uint32_t slot) {
    return slot >= kNoSlot ? 0u : slot == mounted ? Ld(base, actor + kSpecialAmmo) : g_mission.slot[slot].count;
  };
  const bool special = Ld(base, actor + kCurrentWeapon) == 1;
  uint32_t target = mounted;
  if (!special) target = int32_t(count(first)) > 0 || second >= kNoSlot ? first : second;
  else if (mounted == first && int32_t(count(second)) > 0) target = second;
  else return;  // de la última especial a los misiles: lo hace el juego
  if (target != mounted && int32_t(count(target)) > 0) Mount(ctx, base, actor, target);
}

void AfterWeaponUpdate(uint8_t* base, uint32_t actor) {
  if (!actor || actor != g_mission.actor) return;
  if (g_mission.forced) St(base, actor + kChangePressed, 0);
  g_mission.forced = false;
  const uint32_t mounted = Ld(base, actor + kActorSlot) & 3;
  if (g_mission.second >= kNoSlot) {  // una sola especial: el panel del juego tal cual
    g_hud.on.store(false);
    return;
  }
  const uint32_t pair[2] = {g_mission.first, g_mission.second};
  for (uint32_t i = 0; i < 2; ++i) {
    g_hud.count[i].store(pair[i] == mounted ? Ld(base, actor + kSpecialAmmo) : g_mission.slot[pair[i]].count);
    g_hud.slot[i].store(pair[i]);
    g_hud.id[i].store(g_mission.ids[pair[i] & 3]);
  }
  g_hud.active.store(mounted == g_mission.second ? 1 : 0);
  g_hud.on.store(true);
}

void OnRearm(uint8_t* base, uint32_t actor) {
  // El juego vuelve a armar el avión (regreso a la base o reinicio de la misión): la compañera también.
  if (actor && actor == g_mission.actor) g_mission.actor = 0;
}

uint32_t HangarPlayer() { return g_player; }

bool SelectedCur(uint8_t* base) {
  if (!g_rows || !Context(base)) return false;
  std::lock_guard lock(g_mutex);
  return SelectedFor(base, g_player < 2 ? g_player : 0);
}

// Recursos del modelo: Garuda 2 lleva el Harrier si lo eligió él, aunque el jugador no (pedido del usuario, 15/12).
// Los dos piden los mismos números de recurso (los del F-2A), así que basta con que lo lleve uno de los dos.
bool SelectedAnyCur(uint8_t* base) {
  if (!g_rows || !Context(base)) return false;
  std::lock_guard lock(g_mutex);
  return SelectedFor(base, 0) || SelectedFor(base, 1);
}

// El jugador lleva el Harrier.
bool Selected(uint8_t* base) {
  Guest* h = HarrierGuest();
  if (!h) return false;
  Use u(*h);
  return SelectedCur(base);
}

bool SelectedJet(uint8_t* base) {
  if (!g_rows || !Context(base)) return false;
  for (Guest& g : g_guests) {
    if (g.Harrier()) continue;
    Use u(g);
    if (SelectedCur(base)) return true;
  }
  return false;
}

namespace {
// --- Carga fija en los pilones ------------------------------------------------------------------------
// Pedido del usuario (15/12): ocho pilones. Los exteriores llevan siempre los misiles de serie (harrier.py); la primera
// especial va en los cuatro del medio, la segunda en los dos interiores y, si se lleva una sola, en los seis.
// En el esqueleto (hijos 2, 6 y 10 del modelo; el 12 es la colocación del suelo del hangar) las especiales cuelgan de
// cuatro grupos (ids 128..131, uno por casilla; el juego enseña u oculta el grupo de cada casilla) y cada punto lleva el
// id 786 + 12 · casilla + k, que es por donde el juego los busca al montar el arma (822322E0) y desde donde dispara.
// Los 18 puntos del F-2A (4 + 6 + 4 + 4) se reparten aquí según la elección, sin que el modelo cambie de tamaño: el
// primer grupo se queda con la primera especial y el segundo con la segunda; los otros dos, ocultos, con lo que sobra.
// Nodo: 48 bytes {índice, hash, hijos, lista, padre, hermano, ?, ?, id << 16, ...}; traslación en la tabla de +0x30,
// 48 bytes por hueso, en +32.
// Puntos de armas de los pilones del ala izquierda: Loadout::mid1, mid2 e inner.
constexpr uint32_t kGroupId = 128, kPointId = 786, kPointsPerSlot = 12;


uint32_t FhmChild(uint8_t* base, uint32_t f, uint32_t end, uint32_t i, uint32_t& len) {
  if (f + 0x18 > end || PPC_LOAD_U32(f) != 0x46484D20) return 0;
  const uint32_t n = PPC_LOAD_U32(f + 0x10);
  if (i >= n || n > 4096 || f + 0x14 + 8 * n > end) return 0;
  const uint32_t at = f + PPC_LOAD_U32(f + 0x14 + 4 * i);
  len = PPC_LOAD_U32(f + 0x14 + 4 * n + 4 * i);
  return at + len <= end ? at : 0;
}

// Posiciones de una casilla: kSlotMid (4 del medio), kSlotInner (2 interiores) o kSlotAll (6).
enum Place { kSlotMid, kSlotInner, kSlotAll };
// Un punto de lanzamiento: el pilón (ala izquierda, x positiva), el lado (+1 izquierda, -1 derecha), el carril del
// rack (-1, 0 o +1; 0 = en el centro del pilón) y su posición.
struct Hardpoint {
  Vec3 pylon;
  float side;
  int lane;
  Vec3 at;
};
// Reparte count puntos en los pilones de p por parejas, izquierda y derecha (las salvas salen iguales de las dos
// alas): primero uno por pilón, del medio hacia fuera y luego el interior (si sobran pilones, quedan vacíos), y si no
// alcanzan, racks de dos (carriles -1 y +1) o de tres (0, -1 y +1).
// Puntos de una especial: como primera (con segunda), como segunda o sola (WeaponPoints).
uint32_t PointsOf(uint32_t slot, uint32_t second, bool is_second = false) {
  return WeaponPoints(L().ids[slot & 3], is_second ? Role::kSecond : second < kNoSlot ? Role::kFirst : Role::kAlone);
}
std::vector<Hardpoint> Places(Place p, uint32_t count) {
  std::vector<Vec3> left;
  if (p != kSlotInner) left = {L().mid1, L().mid2};
  if (p != kSlotMid) left.push_back(L().inner);
  const uint32_t pylons = uint32_t(left.size());
  const uint32_t per_side = std::min(3 * pylons, std::max(1u, (count + 1) / 2));
  // Preferencia: mid2 (el del medio), mid1 y el interior; con un solo pilón, ese.
  const std::array<uint32_t, 3> pref = pylons == 3 ? std::array<uint32_t, 3>{1, 0, 2} : std::array<uint32_t, 3>{1, 0, 0};
  std::vector<uint32_t> on(pylons, 0);
  for (uint32_t k = 0; k < per_side; ++k) ++on[pylons == 1 ? 0 : pref[k % pylons]];
  constexpr float kRack = 0.16f, kRackUp = 0.05f;  // separación de los carriles y cuánto suben los de los lados
  std::vector<Hardpoint> out;
  for (uint32_t j = 0; j < 3; ++j)
    for (uint32_t i = 0; i < pylons; ++i) {
      if (j >= on[i]) continue;
      const int lane = on[i] == 1 ? 0 : on[i] == 2 ? (j == 0 ? -1 : 1) : (j == 0 ? 0 : j == 1 ? -1 : 1);
      const Vec3& v = left[i];
      for (float side : {1.0f, -1.0f})
        out.push_back({v, side, lane, {side * (v.x + lane * kRack), v.y + (lane ? kRackUp : 0.0f), v.z}});
    }
  return out;
}

bool ArrangeSkeleton(uint8_t* base, uint32_t blk, uint32_t len, uint32_t first, uint32_t second) {
  auto u32 = [&](uint32_t ea) { return PPC_LOAD_U32(ea); };
  if (len < 0x40 || u32(blk) != 0x91) return false;
  const uint32_t n = u32(blk + 8), nodes = blk + u32(blk + 12) + 4, tr = blk + u32(blk + 0x30);
  if (n == 0 || n > 1024 || nodes + 48 * n > blk + len || tr + 48 * n > blk + len) return false;
  auto node = [&](uint32_t i) { return nodes + 48 * i; };
  auto id_of = [&](uint32_t i) { return u32(node(i) + 32) >> 16; };
  std::vector<uint32_t> groups;
  for (uint32_t i = 0; i < n; ++i)
    if (id_of(i) >= kGroupId && id_of(i) < kGroupId + 4 && u32(node(i) + 8) > 0) groups.push_back(i);
  if (groups.size() != 4) return false;
  // Listas de hijos seguidas y solo con puntos (la del suelo del hangar lleva otras piezas: no se toca).
  const uint32_t list0 = u32(node(groups[0]) + 12);
  uint32_t total = 0;
  std::vector<uint32_t> pool;
  for (uint32_t g : groups) {
    const uint32_t c = u32(node(g) + 8), l = u32(node(g) + 12);
    if (l != list0 + 4 * total || blk + l + 4 * c > blk + len) return false;
    for (uint32_t k = 0; k < c; ++k) {
      const uint32_t child = u32(blk + l + 4 * k);
      if (child >= n || id_of(child) < kPointId || id_of(child) >= kPointId + 4 * kPointsPerSlot) return false;
      pool.push_back(child);
    }
    total += c;
  }
  std::sort(pool.begin(), pool.end());
  // Casillas por grupo: la primera, la segunda (o ninguna) y las demás.
  std::vector<uint32_t> order = {first};
  if (second < kNoSlot) order.push_back(second);
  for (uint32_t s = 0; s < 4; ++s)
    if (s != first && s != second) order.push_back(s);
  if (order.size() != 4) return false;
  const std::vector<Hardpoint> place_first = Places(second < kNoSlot ? kSlotMid : kSlotAll, PointsOf(first, second));
  const std::vector<Hardpoint> place_second = Places(kSlotInner, second < kNoSlot ? PointsOf(second, kNoSlot, true) : 0);
  std::array<std::vector<uint32_t>, 4> take;
  std::vector<bool> used(pool.size(), false);
  // Los grupos a la vista toman puntos con índice mayor que el suyo (el padre antes que el hijo, por si el juego
  // calcula los huesos en orden).
  auto grab = [&](uint32_t gi, size_t count) {
    for (size_t k = 0; k < pool.size() && take[gi].size() < count; ++k)
      if (!used[k] && pool[k] > groups[gi]) used[k] = true, take[gi].push_back(pool[k]);
    return take[gi].size() == count;
  };
  if (!grab(0, place_first.size())) return false;
  if (second < kNoSlot && !grab(1, place_second.size())) return false;
  // Lo que sobra, a los grupos ocultos, repartido.
  const uint32_t hidden0 = second < kNoSlot ? 2 : 1;
  for (size_t k = 0, h = 0; k < pool.size(); ++k)
    if (!used[k]) take[hidden0 + (h++ % (4 - hidden0))].push_back(pool[k]);
  uint32_t at = list0;
  for (uint32_t gi = 0; gi < 4; ++gi) {
    const uint32_t g = groups[gi], slot = order[gi];
    const auto& kids = take[gi];
    PPC_STORE_U32(node(g) + 8, uint32_t(kids.size()));
    PPC_STORE_U32(node(g) + 12, kids.empty() ? 0 : at);
    PPC_STORE_U32(node(g) + 32, ((kGroupId + slot) << 16) | (u32(node(g) + 32) & 0xFFFF));
    const std::vector<Hardpoint>* place = gi == 0 ? &place_first : gi == 1 && second < kNoSlot ? &place_second : nullptr;
    for (uint32_t k = 0; k < kids.size(); ++k) {
      const uint32_t c = kids[k];
      PPC_STORE_U32(blk + at + 4 * k, c);
      PPC_STORE_U32(node(c) + 16, g);
      PPC_STORE_U32(node(c) + 20, k + 1 < kids.size() ? kids[k + 1] : 0xFFFFFFFFu);
      PPC_STORE_U32(node(c) + 32, ((kPointId + kPointsPerSlot * slot + k) << 16) | (u32(node(c) + 32) & 0xFFFF));
      if (place && k < place->size()) {
        const Vec3 v = (*place)[k].at;
        PPC_STORE_U32(tr + 48 * c + 32, std::bit_cast<uint32_t>(v.x));
        PPC_STORE_U32(tr + 48 * c + 36, std::bit_cast<uint32_t>(v.y));
        PPC_STORE_U32(tr + 48 * c + 40, std::bit_cast<uint32_t>(v.z));
      }
    }
    at += 4 * uint32_t(kids.size());
  }
  return true;
}

// Silueta del indicador de daños del HUD (hijo 5 de la entrada: NTXR de 128x128 ARGB en mosaico, el dibujo en el alfa;
// silueta_hud.py): se le dibuja la carga de cada pilón, MSL fuera, la primera especial en medio y la segunda dentro
// (pedido del usuario, 15/12). Posiciones en píxeles de la silueta (Loadout::sil_*: centro, píxeles por metro, arriba y
// z del morro; la x positiva del avión, el ala izquierda, va a la izquierda).

uint32_t TiledOffset(uint32_t x, uint32_t y, uint32_t width, uint32_t log_bpp) {  // como ntxr_escribir._tiled
  const uint32_t aw = (width + 31) & ~31u;
  const uint32_t macro = ((x >> 5) + (y >> 5) * (aw >> 5)) << (log_bpp + 7);
  const uint32_t micro = ((x & 7) + ((y & 0xE) << 2)) << log_bpp;
  const uint32_t off = macro + ((micro & ~0xFu) << 1) + (micro & 0xF) + ((y & 1) << 4);
  return (((off & ~0x1FFu) << 3) + ((y & 16) << 7) + ((off & 0x1C0) << 2) + (((((y & 8) >> 2) + (x >> 3)) & 3) << 6) +
          (off & 0x3F)) >>
         log_bpp;
}

Store StoreOf(uint32_t slot) { return L().stores[slot & 3]; }

void DrawStores(uint8_t* base, uint32_t entry, uint32_t size, uint32_t first, uint32_t second) {
  uint32_t len = 0;
  const uint32_t tex = FhmChild(base, entry, entry + size, 5, len);
  if (!tex || len < 0x40 || PPC_LOAD_U32(tex) != 0x4E545852) return;  // «NTXR»
  const uint32_t h = tex + 0x10;
  const uint32_t pixels = h + PPC_LOAD_U32(h + 0x20);
  if (PPC_LOAD_U8(h + 0x13) != 0x13 || PPC_LOAD_U16(h + 0x14) != 128 || PPC_LOAD_U16(h + 0x16) != 128 ||
      pixels + 128 * 128 * 4 > tex + len)
    return;
  // Versión nítida (512x512, solo el alfa y sin mosaico) que el paquete deja detrás del NTXR tras «SILHD512»
  // (silueta_hud.con_hd): se dibuja igual a x4 y el renderer la usa en lugar de la de 128 (remaster::SetDynamic).
  constexpr uint32_t kHd = 4, kHdSide = 128 * kHd;
  const uint32_t hd_at = tex + len - kHdSide * kHdSide;
  const bool has_hd = len > kHdSide * kHdSide + 16 && hd_at - 16 >= pixels + 128 * 128 * 4 &&
                      PPC_LOAD_U32(hd_at - 16) == 0x53494C48 && PPC_LOAD_U32(hd_at - 12) == 0x44353132;  // SILHD512
  auto publish = [&](const std::vector<uint8_t>& alpha) {
    auto rgba = std::make_shared<std::vector<uint8_t>>(size_t(kHdSide) * kHdSide * 4, uint8_t(255));
    for (size_t i = 0; i < alpha.size(); ++i) (*rgba)[4 * i + 3] = alpha[i];
    auto image = std::make_shared<ac6::vk::remaster::Image>();
    image->dxgi_format = 28;  // R8G8B8A8, como el 8888 del juego en el renderer
    image->width = image->height = kHdSide;
    image->mips.push_back({rgba->data(), rgba->size(), kHdSide * 4});
    image->owner = rgba;
    ac6::vk::remaster::SetDynamic(XXH3_64bits(base + pixels, 128 * 128 * 4), std::move(image));
  };
  if (G().sil_at != pixels) {
    G().sil_at = pixels;
    G().sil_alpha.resize(128 * 128);
    for (uint32_t i = 0; i < 128 * 128; ++i) G().sil_alpha[i] = PPC_LOAD_U8(pixels + 4 * i);
    G().sil_hd.clear();
    if (has_hd) {
      G().sil_hd.assign(base + hd_at, base + hd_at + kHdSide * kHdSide);
      publish(G().sil_hd);  // la silueta sin cargas, por si se ve antes de repartirlas
    }
  }
  for (uint32_t i = 0; i < 128 * 128; ++i) PPC_STORE_U8(pixels + 4 * i, G().sil_alpha[i]);
  std::vector<uint8_t> hd = G().sil_hd;
  auto plot = [&](int x, int y, uint8_t a) {
    if (x < 0 || y < 0 || x >= 128 || y >= 128) return;
    const uint32_t at = pixels + 4 * TiledOffset(uint32_t(x), uint32_t(y), 128, 2);
    const uint8_t now = PPC_LOAD_U8(at);
    if (now < a) PPC_STORE_U8(at, a);
    if (hd.empty()) return;
    // En la HD, el píxel a x4 con un margen de un cuarto de píxel de 128 (más fino y con los bordes suaves).
    for (uint32_t v = 0; v < kHd; ++v)
      for (uint32_t u = 0; u < kHd; ++u) {
        const bool edge = u == 0 || v == 0 || u == kHd - 1 || v == kHd - 1;
        uint8_t& d = hd[size_t(y * kHd + v) * kHdSide + x * kHd + u];
        const uint8_t want = edge ? uint8_t(a * 3 / 4) : a;
        if (d < want) d = want;
      }
  };
  // Cada carga, de morro (arriba) a cola, centrada en el punto del arma.
  auto draw = [&](Store s, float px, float pz) {
    const int x = int(std::lround(px)), y0 = int(std::lround(L().sil_top + (L().sil_nose - pz) * L().sil_scale)) - 4;
    constexpr uint8_t a = 235;
    switch (s) {
      case kStoreMsl:  // fino, con aletas pequeñas
        for (int k = 0; k < 8; ++k) plot(x, y0 + k, a);
        plot(x - 1, y0 + 7, a), plot(x + 1, y0 + 7, a);
        break;
      case kStoreAam:  // aire-aire: largo y fino, con canards y aletas
        for (int k = 0; k < 10; ++k) plot(x, y0 - 1 + k, a);
        plot(x - 1, y0 + 2, a), plot(x + 1, y0 + 2, a);
        plot(x - 1, y0 + 8, a), plot(x + 1, y0 + 8, a);
        break;
      case kStoreAgm:  // aire-tierra: cuerpo grueso de morro romo, alas en el medio y cola
        for (int k = 1; k < 9; ++k) plot(x, y0 + k, a), plot(x + 1, y0 + k, a);
        plot(x - 1, y0 + 4, a), plot(x + 2, y0 + 4, a);
        plot(x - 1, y0 + 8, a), plot(x + 2, y0 + 8, a);
        break;
      case kStoreBomb:  // gruesa y redondeada, con cola en cruz
        for (int k = 0; k < 8; ++k)
          for (int d = -1; d <= 1; ++d)
            if (!((k == 0 || k == 6) && d != 0)) plot(x + d, y0 + k, a);
        plot(x - 1, y0 + 8, a), plot(x + 1, y0 + 8, a);
        break;
      case kStorePod:  // contenedor de cohetes: rectángulo con la boca abierta
        for (int k = 0; k < 7; ++k)
          for (int d = -1; d <= 1; ++d)
            if (!(k == 0 && d == 0)) plot(x + d, y0 + k, a);
        break;
    }
  };
  draw(kStoreMsl, L().sil_center - L().msl.x * L().sil_scale, L().msl.z);
  draw(kStoreMsl, L().sil_center + L().msl.x * L().sil_scale, L().msl.z);
  // Las especiales, una por punto de lanzamiento (las mismas que lleva el avión y las que fija a la vez). A la escala
  // de la silueta los pilones están a ~5 píxeles: los racks se pisarían, así que en cada ala se reparten todas a lo
  // ancho del tramo de los pilones, de dentro afuera (la segunda en los interiores), en zigzag para que no se toquen.
  struct Item {
    Store s;
    float x, z;
  };
  bool racks = false;
  std::vector<Item> per_side;
  auto add = [&](Store s, const std::vector<Hardpoint>& ms) {
    std::vector<const Hardpoint*> left;
    for (const Hardpoint& m : ms)
      if (m.side > 0) left.push_back(&m);
    std::stable_sort(left.begin(), left.end(), [](const Hardpoint* a, const Hardpoint* b) {
      return a->pylon.x + 0.01f * a->lane < b->pylon.x + 0.01f * b->lane;
    });
    for (const Hardpoint* m : left) per_side.push_back({s, m->pylon.x, m->pylon.z}), racks |= m->lane != 0;
  };
  if (second < kNoSlot) add(StoreOf(second), Places(kSlotInner, PointsOf(second, kNoSlot, true)));
  add(StoreOf(first), Places(second < kNoSlot ? kSlotMid : kSlotAll, PointsOf(first, second)));
  const float lo = L().inner.x * L().sil_scale - 2.5f, hi = L().mid1.x * L().sil_scale + 2.5f;
  const size_t n = per_side.size();
  for (size_t i = 0; i < n; ++i) {
    // Sin racks, cada una en su pilón; con racks, repartidas a lo ancho del tramo.
    const float off = !racks ? per_side[i].x * L().sil_scale : lo + (hi - lo) * float(i) / float(n - 1);
    const float dz = racks && n > 3 && (i & 1) ? -4.0f / L().sil_scale : 0.0f;  // zigzag: 4 px más atrás
    draw(per_side[i].s, L().sil_center - off, per_side[i].z + dz);
    draw(per_side[i].s, L().sil_center + off, per_side[i].z + dz);
  }
  if (!hd.empty()) publish(hd);
}

// Reparte los puntos de todos los esqueletos del modelo. second = kNoSlot: una sola especial.
void ArrangeModel(uint8_t* base, uint32_t model, uint32_t size, uint32_t first, uint32_t second) {
  if (!model || first >= kNoSlot) return;
  G().model_buf = model;
  G().model_size = size;
  const uint32_t key = first * 8 + second;
  const uint32_t end = model + size;
  uint32_t len = 0;
  const uint32_t root = FhmChild(base, model, end, 0, len);
  if (!root) return;
  const uint32_t root_end = root + len;
  int done = 0;
  for (uint32_t k : {2u, 6u, 10u}) {
    uint32_t blen = 0;
    const uint32_t blk = FhmChild(base, root, root_end, k, blen);
    if (blk && ArrangeSkeleton(base, blk, blen, first, second)) ++done;
  }
  DrawStores(base, model, size, first, second);
  G().layout_key = key;
  REXLOG_WARN("AC6 avión {}: pilones con {} en el medio{}{} ({} esqueletos)", G().menu_id + 1, L().names[first],
              second < kNoSlot ? " y " : " (sola, en los seis)", second < kNoSlot ? L().names[second] : "", done);
}

// Recurso del modelo del hangar (Guest::model_node y model_number): solo se vuelve a repartir mientras siga siendo ese,
// para no tocar otro modelo que haya ocupado su memoria.

// En el hangar el avión enseña lo que llevaría (si el juego vuelve a leer el esqueleto): en la primera elección, la
// resaltada sola; en la segunda, la primera en medio y la resaltada dentro (la misma = sola).
void HangarPreview(uint8_t* base, uint32_t hangar) {
  static int last_why = -1;
  auto why = [&](int w) {
    if (w != last_why && REXCVAR_GET(ac6_aircraft16_log))
      REXLOG_WARN("AC6 avión {}: vista previa del hangar parada ({}): nodo {:08X} número {} búfer {:08X}/{:08X}",
                  G().menu_id + 1, w, G().model_node, G().model_node ? Ld(base, G().model_node + 16) : 0, G().model_buf,
                  G().model_node ? Ld(base, G().model_node + 4) : 0);
    last_why = w;
  };
  if (!G().model_node || !G().model_buf || !Context(base) || !hangar) return why(0);
  if (Ld(base, G().model_node + 16) != G().model_number || Ld(base, G().model_node + 4) != G().model_buf) return why(1);
  last_why = -1;
  const uint32_t player = Ld(base, hangar + kPlayer);
  if (player >= 2 || !SelectedFor(base, player)) return;
  uint32_t first = 0, second = kNoSlot;
  const uint32_t pick = Ld(base, Record(base) + kChoice + 8 + 12 * player);
  if (pick >= kNoSlot) return;
  if (Ld(base, hangar + kStage) == 1) {
    if (g_step[player] == 2) {
      first = g_first_pick[player];
      second = pick == first ? kNoSlot : pick;
    } else {
      first = pick;
    }
  } else if (!Pair(base, player, first, second)) {
    return;
  }
  if (first * 8 + second == G().layout_key) return;
  ArrangeModel(base, G().model_buf, G().model_size, first, second);
}

}  // namespace

bool SelectionStat(PPCContext& ctx, uint8_t* base, GuestFunc original) {
  if (!g_rows || g_guests.empty()) return false;
  for (Guest& g : g_guests) {
    Use u(g);
    Poll();
  }
  const uint32_t hangar = ctx.r3.u32, what = ctx.r4.u32, out = ctx.r5.u32, index = ctx.r6.u32;
  for (Guest& g : g_guests) {
    Use u(g);
    HangarPreview(base, hangar);
  }
  for (Guest& g : g_guests) {
    Use u(g);
    if (what == 220) {
      if (index != G().menu_id) continue;
      if (out) St(base, out, PPC_LOAD_U8(hangar + kBuying) ? 0 : Paints());
      ctx.r3.u64 = 1;
      return true;
    }
    if (what == 228) {
      if (t_host_id || !SelectedFor(base, index)) continue;
      if (out) St(base, out, G().menu_id);
      ctx.r3.u64 = 1;
      return true;
    }
    if (what >= 221 && what <= 223 && SelectedFor(base, index)) {
      // Arma especial del jugador (STANDBY): con el id del anfitrión y la fila del invitado, no con la suya del menú.
      AsSixteen swap(base, hangar);
      t_host_id = true;
      original(ctx, base);
      t_host_id = false;
      return true;
    }
  }
  if (what == 220 || what == 228) return false;
  for (Guest& g : g_guests) {
    Use u(g);
    if (!HeadIsMine(base, hangar)) continue;
    AsSixteen swap(base, hangar);
    original(ctx, base);
    return true;
  }
  return false;
}

}  // namespace ac6::aircraft16

using namespace ac6::aircraft16;

namespace {
// Carga elegida para los pilones: la del jugador; sin elegir (hangar), la UGB sola.
void ArrangeChosen(uint8_t* base, uint32_t model, uint32_t size) {
  uint32_t first = 0, second = kNoSlot;
  if (!Pair(base, 0, first, second) && !Pair(base, 1, first, second)) first = 0, second = kNoSlot;
  ArrangeModel(base, model, size, first, second);
}
}  // namespace

PPC_FUNC_IMPL(rex_sub_821CC288) {
  PPC_FUNC_PROLOGUE();
  __imp__rex_sub_821CC288(ctx, base);
  if (REXCVAR_GET(ac6_aircraft16_log)) {  // DIAGNÓSTICO: cadenas del ejecutable (en disco va comprimido)
    static bool done = false;
    if (!done) {
      done = true;
      if (FILE* f = std::fopen((std::filesystem::temp_directory_path() / "ac6-imagen-82000000.bin").string().c_str(), "wb")) {
        std::fwrite(base + 0x82000000u, 1, 0x1000000, f);  // 16 MB: código y datos
        std::fclose(f);
      }
    }
  }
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
  // Un invitado por avión del paquete, en su orden: números de menú 15, 16... y recursos del hangar 3000, 3200...
  const auto& planes = ac6::aircraft_mods::Aircrafts();
  g_guests.reserve(planes.size());
  for (const auto& a : planes) {
    const GuestKind* kind = nullptr;
    for (const GuestKind& k : kKinds)
      if (k.host == a.host && std::none_of(g_guests.begin(), g_guests.end(), [&](const Guest& g) { return g.host == a.host; }))
        kind = &k;
    if (!kind || a.rows < 2 || a.first < count || a.first + a.rows > count + rows.size() || g_guests.size() >= 8) {
      REXLOG_WARN("AC6 aviones invitados: el avión con plantilla {} (filas {}..) no se puede usar", a.host, a.first);
      continue;
    }
    Guest& g = g_guests.emplace_back();
    const uint32_t i = uint32_t(g_guests.size() - 1);
    g.kind = kind;
    g.host = kind->host;
    g.menu_id = kFirstMenuId + i;
    g.first_row = a.first;
    g.rows = a.rows;
    g.virt = 3000 + 200 * i;
    g.virt_host = g.virt + 100;
    g.short_text = kind->short_text;
    g.full_text = kind->full_text;
    g.label_full = fmt::format("H50000_{}", 100 + g.menu_id);
    g.label_host = fmt::format("H50000_{}", 100 + g.host);
    g.label_short = fmt::format("H50000_{}", 300 + g.menu_id);
    REXLOG_WARN("AC6 avión {} ({}): {} filas de DATA desde la {}", g.menu_id + 1, kind->name, g.rows, g.first_row);
  }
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
  for (Guest& g : g_guests) {
    if (row || t_real_host) break;
    Use u(g);
    if (REXCVAR_GET(ac6_aircraft16_log) && ((old >= 340 && old < 420) || (old >= 920 && old < 1500)))  // DIAGNÓSTICO
      REXLOG_WARN("AC6 avión {}: se pide el recurso {} (lo lleva el jugador {}, el compañero {})", g.menu_id + 1, old,
                  Context(base) ? SelectedFor(base, 0) : false, Context(base) ? SelectedFor(base, 1) : false);
    if (OwnRow(old) && SelectedAnyCur(base)) row = OwnRow(old);
  }
  if (row) PPC_STORE_U32(number, row);
  if (row && REXCVAR_GET(ac6_aircraft16_log)) REXLOG_WARN("AC6 aviones invitados: recurso {} -> fila {}", old, row);
  __imp__rex_sub_821CD168(ctx, base);
  if (row) PPC_STORE_U32(number, old);
}

PPC_FUNC_IMPL(rex_sub_821D1190) {
  PPC_FUNC_PROLOGUE();
  if (!g_rows || g_guests.empty()) {
    __imp__rex_sub_821D1190(ctx, base);
    return;
  }
  const uint32_t node = ctx.r3.u32;
  const uint32_t number = PPC_LOAD_U32(node + 16);
  // Invitado al que pertenece el número: sus recursos del hangar (virt..), su anfitrión de serie en el hangar
  // (virt_host..) o, en misión, sus pinturas 4.ª en adelante, que piden un recurso por encima de 925 que el juego busca
  // en el contenido descargable: se lee como una pintura del disco con la fila propia.
  Guest* who = nullptr;
  bool mine = false, extra = false, host = false;
  for (Guest& g : g_guests) {
    Use u(g);
    mine = number >= g.virt && number < g.virt + g.rows;
    host = number >= g.virt_host && number <= g.virt_host + kDiscPaints;
    extra = !mine && !host && number >= g.ExtraPaints() && OwnRow(number) && SelectedAnyCur(base);
    if (mine || host || extra) {
      who = &g;
      break;
    }
  }
  const uint32_t state = PPC_LOAD_U32(node + 12);
  if (who) {
    Use u(*who);
    if (host) {
      PPC_STORE_U32(node + 16, G().HostModel() + number - G().virt_host);
      t_real_host = true;
    } else {
      PPC_STORE_U32(node + 16, extra ? G().HostModel() + kDiscPaints
                                     : G().HostModel() + std::min(number - G().virt, kDiscPaints));
      t_row = extra ? OwnRow(number) : G().first_row + number - G().virt;
    }
  }
  if (REXCVAR_GET(ac6_aircraft16_log) &&
      ((number >= 340 && number < 420) || (number >= 920 && number < 1500) || mine)) {  // DIAGNÓSTICO
    // Una línea por cambio de (nodo, número, estado): también los nodos ya cargados que se sondean.
    static std::set<std::tuple<uint32_t, uint32_t, uint32_t>> s_seen;
    if (s_seen.size() < 4000 && s_seen.insert({node, number, std::min(state, 2u)}).second)
      REXLOG_WARN("AC6 aviones invitados: nodo {:08X} número {} estado {} búfer {:08X} (invitado {})", node, number,
                  state, PPC_LOAD_U32(node + 4), who ? who->kind->name : "-");
  }
  __imp__rex_sub_821D1190(ctx, base);
  if (host) t_real_host = false;
  if (mine || extra) t_row = 0;
  if (who) PPC_STORE_U32(node + 16, number);
  if (ctx.r3.s32 == 1 && state != 0 && number == kScriptResource) {
    const uint32_t buffer = PPC_LOAD_U32(node + 4), size = PPC_LOAD_U32(node + 20);
    if (buffer && size > 0x1000 && size < 0x4000000) {
      FindScriptUses(base, buffer, size);
      AddMenuRow(base, buffer, size);
    }
  }
  // Modelo de un invitado: reparto de los pilones.
  if (ctx.r3.s32 == 1 && state != 0)
    for (Guest& g : g_guests) {
      Use u(g);
      if ((mine && who == &g && number == G().virt) || (number == G().HostModel() && SelectedAnyCur(base))) {
        const uint32_t buffer = PPC_LOAD_U32(node + 4), size = PPC_LOAD_U32(node + 20);
        if (buffer && size > 0x1000 && size < 0x8000000) {
          G().model_node = node;
          G().model_number = number;
          ArrangeChosen(base, buffer, size);
        }
      }
    }
  if (number >= 2 && number <= 8 && ctx.r3.s32 == 1 && state != 0) {
    const uint32_t buffer = PPC_LOAD_U32(node + 4);
    if (buffer)
      for (Guest& g : g_guests) {
        Use u(g);
        PatchName(base, buffer, PPC_LOAD_U32(node + 20));
      }
  }
}

PPC_FUNC_IMPL(rex_sub_822C16F0) {
  PPC_FUNC_PROLOGUE();
  const uint32_t name = ctx.r4.u32;
  __imp__rex_sub_822C16F0(ctx, base);
  if (!g_rows) return;
  const char* n = reinterpret_cast<const char*>(base + name);
  // Nombre completo (H50000_1xx, 100 + número de menú; con el invitado elegido en el menú, también el de su anfitrión)
  // y nombre corto de la lista (H50000_3xx).
  for (const Guest& g : g_guests) {
    if (!g.full_name) continue;
    if (g.label_full == n || (g_menu_guest == &g && g.label_host == n)) ctx.r3.s64 = g.full_text;
    if (g.label_short == n) ctx.r3.s64 = g.short_text;
  }
  if (REXCVAR_GET(ac6_aircraft16_log)) {  // DIAGNÓSTICO: textos que pide el menú
    static std::set<std::pair<std::string, uint32_t>> s_seen;
    if (s_seen.size() < 4000 && s_seen.emplace(n, ctx.r3.u32).second)
      REXLOG_WARN("AC6 aviones invitados: texto {} = {} (elegido {})", n, ctx.r3.u32,
                  g_menu_guest ? g_menu_guest->kind->name : "-");
  }
}

// Las armas que se enseñan en el suelo del hangar salen de una tabla por número de recurso del avión, donde los números
// virtuales de los invitados no están (sin ellas tampoco se montan las de la casilla): las de aviones que llevan las
// mismas (Loadout::ground).

PPC_FUNC_IMPL(rex_sub_821C2B10) {
  PPC_FUNC_PROLOGUE();
  for (const Guest& g : g_guests) {
    if (ctx.r4.u32 >= g.virt_host && ctx.r4.u32 <= g.virt_host + kDiscPaints)
      ctx.r4.u64 = g.HostModel() + ctx.r4.u32 - g.virt_host;
    else if (ctx.r4.u32 == g.virt && ctx.r5.u32 < 4) {
      const auto& k = g.L().ground[ctx.r5.u32];
      ctx.r4.u64 = k[0];
      ctx.r5.u64 = k[1];
    } else if (ctx.r4.u32 == g.virt) {
      ctx.r4.u64 = g.HostModel();
    }
  }
  __imp__rex_sub_821C2B10(ctx, base);
}

PPC_FUNC_IMPL(rex_sub_821C2DC8) {
  PPC_FUNC_PROLOGUE();
  for (const Guest& g : g_guests) {
    if (ctx.r4.u32 >= g.virt_host && ctx.r4.u32 <= g.virt_host + kDiscPaints)
      ctx.r4.u64 = g.HostModel() + ctx.r4.u32 - g.virt_host;
    else if (ctx.r4.u32 == g.virt)
      ctx.r4.u64 = g.L().ground_model;
  }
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
        REXLOG_WARN("AC6 aviones invitados: dato {} = {}", n, PPC_LOAD_U32(out));
    }
    if (nm >= 0x10000 && std::memcmp(base + nm, "M215_se", 7) == 0) {
      // Los textos de especiales salen de una tabla del guion por id (0..14): el invitado usa los de su anfitrión.
      const uint32_t id = PPC_LOAD_U32(out);
      int active = -1;
      for (size_t i = 0; i < g_guests.size(); ++i)
        if (id == g_guests[i].menu_id) active = int(i);
      g_menu_guest = active >= 0 ? &g_guests[active] : nullptr;
      if (g_menu_guest) PPC_STORE_U32(out, g_menu_guest->host);
      for (Guest& g : g_guests) {
        Use u(g);
        ShowOwnDescription(base, g_menu_guest == &g);
      }
      ShowOwnSpecials(base, g_menu_guest ? &g_menu_guest->L() : nullptr);
      ShowOwnRow(base, active);
    } else if (g_menu_guest && nm >= 0x10000 && std::memcmp(base + nm, "M216_se", 7) == 0 && g_menu_guest->row) {
      // Número de especiales del panel WEAPONS: las del invitado, no las de su anfitrión.
      PPC_STORE_U32(out, Ld(base, g_menu_guest->row));
    }
  }
}

PPC_FUNC_IMPL(rex_sub_821B5FD8) {
  PPC_FUNC_PROLOGUE();
  // De vuelta en el título: lo que no se guardó se pierde, como en la partida.
  for (Guest& g : g_guests) {
    Use u(g);
    Poll(true);
    G().loaded = false;
  }
  __imp__rex_sub_821B5FD8(ctx, base);
}

PPC_FUNC_IMPL(rex_sub_82146160) {
  PPC_FUNC_PROLOGUE();
  if (!g_rows) {
    __imp__rex_sub_82146160(ctx, base);
    return;
  }
  for (Guest& g : g_guests) {
    Use u(g);
    G().node = 0;
    MaskOwnership(base);
  }
  __imp__rex_sub_82146160(ctx, base);
  for (auto it = g_guests.rbegin(); it != g_guests.rend(); ++it) {
    Use u(*it);
    UnmaskOwnership(base);
  }
}

PPC_FUNC_IMPL(rex_sub_8214C6A0) {
  PPC_FUNC_PROLOGUE();
  if (!g_rows || g_guests.empty()) {
    __imp__rex_sub_8214C6A0(ctx, base);
    return;
  }
  const uint32_t hangar = ctx.r3.u32;
  for (auto it = g_guests.rbegin(); it != g_guests.rend(); ++it) {
    Use u(*it);
    UnmaskOwnership(base);
  }
  AsStock stock(base);
  __imp__rex_sub_8214C6A0(ctx, base);
  for (Guest& g : g_guests) {
    Use u(g);
    BuildRow(base, hangar);
  }
  uint32_t after = 0;
  for (Guest& g : g_guests) {
    Use u(g);
    BuildSwapRows(base);
    BuildNode(base, hangar, after);
    if (G().node) after = G().node;
  }
  const uint32_t player = PPC_LOAD_U32(hangar + kPlayer);
  g_player = player;
  for (Guest& g : g_guests) {
    Use u(g);
    if (!G().node) continue;
    PointHead(base, hangar);
    if (HeadIsMine(base, hangar)) UseOwnResources(base, hangar, player);
    for (uint32_t j = 0; j < 2 && player < 2; ++j)
      if (j < PPC_LOAD_U32(hangar + kPlayerCount) && SelectedFor(base, j)) UseOwnResources(base, hangar, j);
  }
  if (REXCVAR_GET(ac6_aircraft16_log)) {
    std::string head = std::to_string(PPC_LOAD_U32(Head(base, hangar) + kValue));
    for (const Guest& g : g_guests)
      if (g.node && g.hangar == hangar && Head(base, hangar) == g.node) head = g.kind->name;
    REXLOG_WARN("AC6 aviones invitados: lista de {} aviones, jugador {}, fase {}, tienda {}, cabeza {}",
                PPC_LOAD_U32(hangar + kNodes), player, PPC_LOAD_U32(hangar + kStage), PPC_LOAD_U8(hangar + kBuying),
                head);
  }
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
  for (Guest& g : g_guests) {
    Use u(g);
    if (G().node && G().hangar == hangar) AfterMove(base, hangar);
  }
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
  if (g_rows && REXCVAR_GET(ac6_aircraft16_log)) {  // DIAGNÓSTICO: flujo del hangar al confirmar o volver
    const uint32_t r4 = ctx.r4.u32, r5 = ctx.r5.u32;
    const uint32_t st = PPC_LOAD_U32(hangar + kStage), pl = PPC_LOAD_U32(hangar + kPlayer);
    const uint32_t rec = Context(base) ? Record(base) : 0;
    const uint32_t sp0 = rec ? Ld(base, rec + kChoice + 8) : 0, sp1 = rec ? Ld(base, rec + kChoice + 20) : 0;
    REXLOG_WARN("AC6 aviones invitados: hangar confirma r4={:X} r5={:X} fase {} jugador {} especiales {}/{} lr={:08X}",
                r4, r5, st, pl, sp0, sp1, uint32_t(ctx.lr));
  }
  const bool any = std::any_of(g_guests.begin(), g_guests.end(),
                               [&](const Guest& g) { return g.node && g.hangar == hangar; });
  if (!g_rows || !any) {
    __imp__rex_sub_8214B918(ctx, base);
    if (g_rows && REXCVAR_GET(ac6_aircraft16_log))
      REXLOG_WARN("AC6 aviones invitados: hangar tras confirmar: fase {} jugador {} r3={:X}",
                  PPC_LOAD_U32(hangar + kStage), PPC_LOAD_U32(hangar + kPlayer), ctx.r3.u32);
    return;
  }
  // WEAPON SELECT del Harrier en dos pasos (pedido del usuario, 15/12). r4 = 1 confirmar (M200_select_OK), 0 volver.
  // La primera confirmación no avanza: se guarda la especial y el menú sigue en WEAPON SELECT para elegir la segunda.
  // En la segunda, la misma que la primera = llevar solo esa (en los seis pilones). Volver en la segunda deshace la
  // primera. La partida se queda con la primera, que es la que el juego monta al empezar.
  uint32_t keep_at = 0, keep = 0;  // la primera, que se vuelve a escribir en la partida tras la confirmación del juego
  for (Guest& g : g_guests) {
    if (!g.node || g.hangar != hangar) continue;
    Use u(g);
    const uint32_t stage = PPC_LOAD_U32(hangar + kStage), player = PPC_LOAD_U32(hangar + kPlayer);
    if (stage == 0 && ctx.r4.u32 == 1 && player < 2) g_step[player] = 0;  // de la elección del avión a la del arma
    if (stage == 1 && player < 2 && SelectedFor(base, player)) {
      const uint32_t choice_at = Record(base) + kChoice + 8 + 12 * player;
      const uint32_t pick = Ld(base, choice_at);
      if (ctx.r4.u32 == 1 && pick < kNoSlot) {
        // Sin primer paso (no debería pasar: la A del primero no llega al menú), la resaltada va sola.
        const uint32_t first = g_step[player] == 2 ? g_first_pick[player].load() : pick;
        Slot& r = Reg(base);
        r.second[player] = pick == first ? 0 : uint8_t(pick + 1);
        MarkDirty();
        keep_at = choice_at;
        keep = first;
        g_step[player] = 0;
        REXLOG_WARN("AC6 avión {}: jugador {} lleva {}{}{}", G().menu_id + 1, player, L().names[first],
                    pick == first ? " sola" : " y ", pick == first ? "" : L().names[pick]);
        break;
      }
    }
  }
  {
    AsStock stock(base);
    for (Guest& g : g_guests) {
      Use u(g);
      if (G().node && G().hangar == hangar) AfterMove(base, hangar);
    }
    __imp__rex_sub_8214B918(ctx, base);
  }
  // Al confirmar, el juego escribe en la partida la especial resaltada (la segunda): se deja la primera
  // (prueba-20261215-033915: «lleva XAGM y RCL» salía en misión como RCL sola).
  if (keep_at) St(base, keep_at, keep);
  if (REXCVAR_GET(ac6_aircraft16_log))
    REXLOG_WARN("AC6 aviones invitados: hangar tras confirmar: fase {} jugador {} r3={:X}", PPC_LOAD_U32(hangar + kStage),
                PPC_LOAD_U32(hangar + kPlayer), ctx.r3.u32);
  g_player = PPC_LOAD_U32(hangar + kPlayer);
  for (Guest& g : g_guests) {
    Use u(g);
    PointHead(base, hangar);
  }
}

PPC_FUNC_IMPL(rex_sub_8214D810) {
  PPC_FUNC_PROLOGUE();
  const uint32_t hangar = ctx.r3.u32, what = ctx.r4.u32, out = ctx.r5.u32;
  if (!g_rows || g_guests.empty()) {
    __imp__rex_sub_8214D810(ctx, base);
    return;
  }
  Guest* mine = nullptr;
  for (Guest& g : g_guests) {
    Use u(g);
    if (HeadIsMine(base, hangar)) mine = &g;
  }
  if (mine) {
    Use u(*mine);
    AsSixteen swap(base, hangar);
    __imp__rex_sub_8214D810(ctx, base);
  } else {
    __imp__rex_sub_8214D810(ctx, base);
  }
  // Renglones de la lista: los 15 del juego y uno por invitado.
  if (what == 214 && out && !PPC_LOAD_U8(hangar + kBuying)) PPC_STORE_U32(out, TableRows());
  if (what == 215 && out && mine) PPC_STORE_U32(out, mine->menu_id);
}

PPC_FUNC_IMPL(rex_sub_822275C0) {
  PPC_FUNC_PROLOGUE();
  const uint32_t plane = ctx.r3.u32, slot = ctx.r4.u32;
  __imp__rex_sub_822275C0(ctx, base);
  Guest* hg = g_rows ? GuestOfHost(plane) : nullptr;
  if (!hg || slot >= 4) return;
  Use u(*hg);
  if (SelectedCur(base)) ctx.r3.u64 = L().ids[slot];
}

// Resultados de la misión (822CC520): el juego suma la salida, los derribos y otros dos contadores a la entrada del
// avión y la pintura de cada jugador. Con un invitado, eso cae en su anfitrión: se pasa al registro del invitado y el
// anfitrión queda como estaba (antes de que el juego guarde la partida).
PPC_EXTERN_FUNC(__imp__rex_sub_822CC520);
PPC_FUNC_IMPL(rex_sub_822CC520) {
  PPC_FUNC_PROLOGUE();
  if (!g_rows || g_guests.empty() || !Context(base)) {
    __imp__rex_sub_822CC520(ctx, base);
    return;
  }
  struct Snap {
    Guest* g;
    uint32_t player;
    std::vector<uint32_t> before;
  };
  std::vector<Snap> snaps;
  {
    std::lock_guard lock(g_mutex);
    for (Guest& g : g_guests) {
      Use u(g);
      for (uint32_t pl = 0; pl < 2; ++pl) {
        if (!SelectedFor(base, pl)) continue;
        Snap sn{&g, pl, {}};
        for (uint32_t k = 0; k < 35; ++k)
          for (uint32_t w = 0; w < 4; ++w) sn.before.push_back(Ld(base, StatAt(base, pl, g.host, k) + 4 * w));
        snaps.push_back(std::move(sn));
      }
    }
  }
  __imp__rex_sub_822CC520(ctx, base);
  std::lock_guard lock(g_mutex);
  for (const Snap& sn : snaps) {
    Use u(*sn.g);
    Slot& own = Reg(base);
    bool moved = false;
    size_t i = 0;
    for (uint32_t k = 0; k < 35; ++k)
      for (uint32_t w = 0; w < 4; ++w, ++i) {
        const uint32_t ea = StatAt(base, sn.player, G().host, k) + 4 * w, now = Ld(base, ea);
        if (now <= sn.before[i]) continue;
        own.stats[sn.player][k][w] += now - sn.before[i];
        St(base, ea, sn.before[i]);
        moved = true;
      }
    if (moved) {
      MarkDirty();
      REXLOG_WARN("AC6 avión {}: contadores de la misión del jugador {} pasados a su registro", G().menu_id + 1,
                  sn.player);
    }
  }
}

PPC_FUNC_IMPL(rex_sub_821B7620) {
  PPC_FUNC_PROLOGUE();
  // Las pinturas 4.ª en adelante traen su munición del contenido descargable (aquí, ceros): con la primera, la de la tabla.
  uint32_t paint_at = 0, paint = 0;
  Guest* sel = nullptr;
  for (Guest& g : g_guests) {
    Use u(g);
    if (!sel && Context(base) && SelectedCur(base)) sel = &g;
  }
  std::optional<Use> use;
  if (sel) use.emplace(*sel);
  if (sel) {
    const uint32_t mode = Ld(base, Context(base) + 8);
    paint_at = Record(base) + kChoice + 4 + 12 * (mode == 4 ? 5 : mode == 3 || mode == 5 ? 2 : 0);
    paint = Ld(base, paint_at);
    if (paint >= kDiscPaints && paint < Paints()) St(base, paint_at, 0);
    else paint_at = 0;
  }
  __imp__rex_sub_821B7620(ctx, base);
  if (paint_at) St(base, paint_at, paint);
  g_mission.actor = 0;
  if (!sel || !Context(base)) return;
  // Munición del invitado con el ajuste de dificultad que la misión dio a las casillas de su anfitrión.
  const uint32_t global = Global(base);
  if (!global) return;
  const Loadout& l = sel->L();
  for (uint32_t c = 0; c < 4; ++c) {
    const uint32_t ea = global + 19248 + 4 * c;
    const uint32_t stock = Ld(base, ea);
    St(base, ea, std::min<uint32_t>(999, (stock * l.counts[c] + l.host_counts[c] / 2) / l.host_counts[c]));
  }
}

// --- Modelos de las dos especiales a la vista ------------------------------------------------------
// Los cuatro modelos de especiales están siempre cargados y el juego enseña el de una casilla (ids 128..131). En el
// Harrier se ven las dos elegidas: al enseñar una casilla se enseña su compañera, que no se oculta mientras tanto.
PPC_FUNC_IMPL(rex_sub_82223C50) {
  PPC_FUNC_PROLOGUE();
  const uint32_t model = ctx.r3.u32, slot = ctx.r4.u32 - 128;
  const bool show = ctx.r5.u32 != 0;
  if (!g_rows || g_guests.empty() || slot >= 4 || !model || !Context(base)) {
    __imp__rex_sub_82223C50(ctx, base);
    return;
  }
  static std::mutex s_mutex;
  static std::vector<std::pair<uint32_t, uint32_t>> s_shown;  // modelo y casilla a la vista
  const uint32_t lr = uint32_t(ctx.lr);
  const bool hangar = (lr >= 0x8214F000 && lr < 0x82151000) || (lr >= 0x821C0000 && lr < 0x821C0400);
  const uint32_t manager = Global(base) ? Ld(base, Global(base) + 0x29FC4) : 0;
  const uint32_t player = manager ? Ld(base, manager + 0x1008) : 0;
  const uint32_t who = lr == 0x822A4028 ? 1 : 0;
  // El invitado que lleva quien enseña el arma (cada uno con su anfitrión: a lo sumo uno por jugador).
  bool mine = false;
  Guest* hg = &g_guests.front();
  for (Guest& g : g_guests) {
    Use u(g);
    if (lr == 0x822A4028 ? SelectedFor(base, 1)
                         : (hangar || (player && Ld(base, player + 348) == model)) && SelectedCur(base)) {
      mine = true;
      hg = &g;
      break;
    }
  }
  Use use(*hg);
  // Compañera: la otra de las dos elegidas; en el hangar, mientras se elige, ninguna (se ve el arma de la fila).
  uint32_t p_first = 0, p_second = kNoSlot;
  const bool has_pair = !hangar && Pair(base, who, p_first, p_second) && p_second < kNoSlot;
  const uint32_t mate = !has_pair ? kNoSlot : slot == p_first ? p_second : slot == p_second ? p_first : kNoSlot;
  std::unique_lock lock(s_mutex);
  auto it = std::find_if(s_shown.begin(), s_shown.end(), [&](const auto& p) { return p.first == model; });
  auto call = [&](uint32_t k) {
    PPCContext c = ctx;
    c.r4.u64 = 128 + k;
    __imp__rex_sub_82223C50(c, base);
    return c.r3.u64;
  };
  if (show) {
    if (!mine) {
      if (it != s_shown.end()) s_shown.erase(it);
      lock.unlock();
      __imp__rex_sub_82223C50(ctx, base);
      return;
    }
    if (it == s_shown.end()) s_shown.emplace_back(model, slot);
    else it->second = slot;
    if (s_shown.size() > 16) s_shown.erase(s_shown.begin());
    if (mate < kNoSlot) call(mate);
    ctx.r3.u64 = call(slot);
    return;
  }
  if (it != s_shown.end()) {
    if (mate < kNoSlot && mate == it->second) return;  // la compañera de la que está a la vista
    if (slot == it->second) {
      s_shown.erase(it);
      if (mate < kNoSlot) call(mate);
    }
  }
  ctx.r3.u64 = call(slot);
}

// --- La otra especial a la vista en sus pilones ------------------------------------------------------------
// Pedido del usuario (16/12): con dos especiales, las dos colgadas siempre. El juego (8209E180, que dibuja el avión del
// jugador) solo cuelga la casilla montada: recorre las 12 fichas de 112 bytes desde actor+8112 (+0 cargada, +32..+80
// giro, +80 posición, +96 punto del esqueleto) y dibuja en cada una el modelo de esa casilla, que vive en el actor
// (actor+6480+288·casilla, cargados los cuatro). Aquí se hace lo mismo para la otra casilla: sus puntos (786+12·casilla+k,
// ya colocados en los pilones por ArrangeSkeleton) se buscan una vez (82224630) en un actor de mentira donde solo valen
// la matriz del avión (+32..+96) y los punteros a los puntos, se calculan giro y posición como el paso del juego
// (822299E8 y 82229D38, 8222CC40) y se dibuja el modelo de la casilla (82224640 + 822247F0) con la vista del avión.
// Se esconden las que se dispararon y aún no se recargaron (las recargas guardadas por Mount) y las que no tienen munición.
// Se dibuja justo antes de la primera arma del juego (mismo estado de luces); si no cuelga ninguna, al terminar.
PPC_EXTERN_FUNC(__imp__rex_sub_8209E180);  // dibuja el avión del jugador (r3 = gestor; actor en +4104)
PPC_EXTERN_FUNC(__imp__rex_sub_822247F0);  // dibuja una instancia de modelo (r4 = vista)
PPC_EXTERN_FUNC(rex_sub_82224630);         // busca un punto del esqueleto por id
PPC_EXTERN_FUNC(rex_sub_82224640);         // pone al día una instancia de modelo
PPC_EXTERN_FUNC(rex_sub_822299E8);         // posición de una ficha de arma
PPC_EXTERN_FUNC(rex_sub_82229D38);         // giro de una ficha de arma

namespace {
constexpr uint32_t kHangSlots = 8112, kHangSize = 112, kHangPoint = 96, kHangCount = 12, kWeaponModels = 6480,
                   kWeaponModelSize = 288, kMissileModel = 6192, kActorModel = 348;
struct MateDraw {
  uint32_t actor = 0, slot = kNoSlot, model = 0;
  uint32_t fake = 0, out = 0, view = 0;  // actor de mentira, salida de las matrices y copia de la vista
  std::array<bool, kHangCount> found{};
};
MateDraw g_mate;
struct MateFrame {
  bool active = false, done = false;
  uint32_t actor = 0, slot = kNoSlot;
  std::array<bool, kHangCount> show{};
};
thread_local MateFrame t_mate;

// Casilla de la compañera y qué fichas suyas van a la vista (false si no hay nada que dibujar).
bool MateToDraw(uint8_t* base, uint32_t actor, uint32_t& slot, std::array<bool, kHangCount>& show) {
  if (!g_rows || !actor || actor != g_mission.actor || g_mission.second >= kNoSlot) return false;
  const uint32_t mounted = Ld(base, actor + kActorSlot);
  if (mounted >= 4) return false;
  slot = mounted == g_mission.first ? g_mission.second : mounted == g_mission.second ? g_mission.first : kNoSlot;
  if (slot >= 4) return false;
  const WeaponState& ws = g_mission.slot[slot];
  if (int32_t(ws.count) <= 0) return false;
  show.fill(true);
  if (ws.used)
    for (const Reload& r : ws.reloads)
      if (r.point < kHangCount && g_mission.time - ws.at < r.left) show[r.point] = false;
  return true;
}

bool MateBuffers(uint8_t* base) {
  if (!g_mate.fake) {
    g_mate.fake = GuestAlloc(kHangSlots + kHangSize * kHangCount + 64);
    g_mate.out = GuestAlloc(64);
    g_mate.view = GuestAlloc(64);
    if (g_mate.fake) std::memset(base + g_mate.fake, 0, kHangSlots + kHangSize * kHangCount + 64);
  }
  return g_mate.fake && g_mate.out && g_mate.view;
}

void DrawMate(PPCContext& ctx, uint8_t* base, uint32_t actor, uint32_t slot, const std::array<bool, kHangCount>& show,
              uint32_t view) {
  const uint32_t model = Ld(base, actor + kActorModel), global = Global(base);
  if (!model || !global) return;
  const uint32_t camera = Ld(base, global + 0x2F9A0);
  if (!camera || !MateBuffers(base)) return;
  const uint32_t fake = g_mate.fake;
  if (g_mate.actor != actor || g_mate.slot != slot || g_mate.model != model) {
    g_mate.actor = actor, g_mate.slot = slot, g_mate.model = model;
    uint32_t n = 0;
    for (uint32_t k = 0; k < kHangCount; ++k) {
      const uint32_t at = fake + kHangSlots + kHangSize * k + kHangPoint;
      St(base, at, 0);
      PPCContext c = ctx;
      c.r3.u64 = model;
      c.r4.u64 = at;
      c.r5.u64 = kPointId + kPointsPerSlot * slot + k;
      c.r6.s64 = -1;
      c.r7.u64 = 1;
      rex_sub_82224630(c, base);
      g_mate.found[k] = Ld(base, at) != 0;
      n += g_mate.found[k];
    }
    REXLOG_WARN("AC6 aviones invitados: casilla {} a la vista en {} pilones (sin montar)", slot, n);
  }
  std::memcpy(base + fake + 32, base + actor + 32, 64);  // giro y posición del avión
  const uint32_t inst = actor + kWeaponModels + kWeaponModelSize * slot, out = g_mate.out;
  uint32_t shown = 0;
  for (uint32_t k = 0; k < kHangCount; ++k) {
    if (!g_mate.found[k] || !show[k]) continue;
    if (++shown > g_mission.slot[slot].count) break;  // con menos munición que pilones, solo las que quedan
    PPCContext c = ctx;
    c.r3.u64 = fake;
    c.r4.u64 = out + 48;
    c.r5.u64 = k;
    std::memset(base + out + 48, 0, 16);
    rex_sub_822299E8(c, base);
    c = ctx;
    c.r3.u64 = fake;
    c.r4.u64 = out;
    c.r5.u64 = k;
    rex_sub_82229D38(c, base);
    std::memcpy(base + inst, base + out, 48);
    for (uint32_t i = 0; i < 4; ++i) {  // posición relativa a la cámara, como el juego (vsubfp)
      const float p = std::bit_cast<float>(Ld(base, out + 48 + 4 * i));
      const float cam = std::bit_cast<float>(Ld(base, camera + 384 + 4 * i));
      St(base, inst + 48 + 4 * i, std::bit_cast<uint32_t>(p - cam));
    }
    int32_t mode = -1;
    if (Ld(base, inst + 136) & 0x200) {
      std::memset(base + inst + 259, 0, 10);
      base[inst + 263] = 1;
      mode = 4;
    }
    c = ctx;
    c.r3.u64 = inst;
    c.r4.s64 = -1;
    c.r5.u64 = 1;
    c.r6.u64 = 0;
    rex_sub_82224640(c, base);
    c = ctx;
    c.r3.u64 = inst;
    c.r4.u64 = view;
    c.r5.s64 = mode;
    __imp__rex_sub_822247F0(c, base);
  }
}
}  // namespace

PPC_FUNC_IMPL(rex_sub_8209E180) {
  PPC_FUNC_PROLOGUE();
  const uint32_t manager = ctx.r3.u32, sp = ctx.r1.u32;
  const bool weapons = (ctx.r5.u32 & 0xFF) == 0;  // con r5 el juego no cuelga armas
  MateFrame frame;
  const uint32_t actor = manager ? Ld(base, manager + 4104) : 0;
  if (weapons && actor) {
    const uint32_t f = Ld(base, actor + 280);
    if (((f & 34) == 34 || (f & 1026) == 1026) && MateToDraw(base, actor, frame.slot, frame.show)) {
      frame.active = true;
      frame.actor = actor;
    }
  }
  const MateFrame saved = t_mate;
  t_mate = frame;
  __imp__rex_sub_8209E180(ctx, base);
  if (t_mate.active && !t_mate.done && MateBuffers(base)) {
    // Ninguna arma del juego colgada: se dibuja ahora con la vista que el juego dejó en su pila (r1 + 176).
    std::memcpy(base + g_mate.view, base + sp - 544 + 176, 64);
    PPCContext c = ctx;
    c.r1.u64 = sp;
    t_mate.done = true;
    DrawMate(c, base, t_mate.actor, t_mate.slot, t_mate.show, g_mate.view);
  }
  t_mate = saved;
}

PPC_FUNC_IMPL(rex_sub_822247F0) {
  PPC_FUNC_PROLOGUE();
  MateFrame& m = t_mate;
  const uint32_t inst = ctx.r3.u32;
  if (m.active && !m.done && inst >= m.actor + kMissileModel &&
      inst < m.actor + kWeaponModels + kWeaponModelSize * 4) {
    m.done = true;
    PPCContext c = ctx;
    DrawMate(c, base, m.actor, m.slot, m.show, ctx.r4.u32);
  }
  __imp__rex_sub_822247F0(ctx, base);
}

// --- Luces, estelas y efectos en su sitio -------------------------------------------------------------
// El juego guarda en una tabla propia (0x82765B30, 94 registros de 24 bytes por avión: {0, tipo, 0, x, y, z}, en cm y con
// la x al revés que la del modelo: positiva = ala derecha) dónde va cada luz y cada efecto. El Harrier vuela con el id del
// F-2A, así que sin esto llevaba sus luces: fuera de las puntas, sobre la deriva y junto a las tomas.
namespace {
constexpr uint32_t kEffectTable = 0x82765B30, kEffectCount = 0x82765B10, kEffectSize = 24, kNoEffect = 0xFFFFFFFF;
constexpr uint32_t kTailLight = 8;
struct Effect {
  uint32_t slot;
  float x, y, z;
  uint32_t type = 0;  // 0 = el del F-2A
};
// Mismos puntos que las lentes del modelo (LUZ_* y BALIZA_* de herramientas/aviones-adicionales/harrier.py).
// Tipos de luz (volcado de la tabla, 14/12): el F-2A lleva 15 y 3 en las puntas y 7 en las anticolisión; el F-15E, la
// referencia del usuario para los destellos, añade 1 y 8 en las puntas y 2 en las anticolisión.
constexpr uint32_t kTipFlash = 1, kBeacon = 2;
constexpr Effect kEffects[] = {
    {4, -454, -4, 0},       {5, 454, -4, 0},             // estelas de las puntas de ala
    {9, 457, -2, 46},       {10, 457, -5, 46, kTipFlash},   // luz y destello de la punta derecha
    {11, -457, -2, 46},     {12, -457, -5, 46, kTipFlash},  // luz y destello de la punta izquierda
    {13, 0, 112, 295, kBeacon}, {14, 0, -71, 0, kBeacon},   // anticolisión: lomo y panza
    {15, 0, 0, 0, kNoEffect}, {16, 0, 0, 0, kNoEffect},  // el Harrier no lleva las de los costados...
    {17, 0, 0, 0, kNoEffect}, {18, 0, 0, 0, kNoEffect},  // ...ni las de las tomas
    {19, 0, 282, -400, kTailLight}, {20, 0, 50, -494},   // deriva y cola
    {48, 0, -177, 495},     {49, 20, -158, 130},  {50, -20, -158, 130},  // ruedas: morro y principales
    {51, -55.6f, -63.2f, 390},                           // boca del cañón
    {53, -8.5f, -76, 502},  {54, -8.5f, -76, 502},       // faro de la pata de morro
};
// F-15 S/MTD (16/12/2026): el penacho del postquemador (puestos 2-3, tipo 116, en la boca redonda del F-15E a z = -290)
// sale de la boca de las toberas 2D (TOBERA_Z2 de f15mtd.py, -4,1 m). La llama de dentro (0-1) va al fondo de cada
// tobera, junto al anillo del motor (TOBERA_Z1 + 0,43 = -2,92 m): es el motor al ralentí (ac6_harrier_fx.cpp,
// g_idle). NaN = el valor del F-15E.
constexpr float kKeep = std::numeric_limits<float>::quiet_NaN();
constexpr Effect kSmtdEffects[] = {{0, kKeep, kKeep, -300}, {1, kKeep, kKeep, -300}, {2, kKeep, kKeep, -410}, {3, kKeep, kKeep, -410}};
std::array<std::atomic<uint32_t>, 8> g_effects{};  // tabla propia de cada invitado

uint32_t OwnEffect(uint8_t* base, uint32_t gi, uint32_t slot, uint32_t stock) {
  uint32_t own = g_effects[gi].load();
  if (!own) {
    const uint32_t count = Ld(base, kEffectCount);
    own = GuestAlloc(count * kEffectSize);
    if (!own) return stock;
    std::memcpy(base + own, base + kEffectTable + G().host * count * kEffectSize, count * kEffectSize);
    if (REXCVAR_GET(ac6_aircraft16_log)) {  // DIAGNÓSTICO: tipo de cada puesto en los 15 aviones
      for (uint32_t a = 0; a < 15; ++a) {
        std::string line;
        for (uint32_t i = 0; i < std::min(count, 64u); ++i)
          line += fmt::format("{}:{} ", i, int32_t(Ld(base, kEffectTable + (a * count + i) * kEffectSize + 4)));
        REXLOG_WARN("AC6 avión 16: efectos del avión {}: {}", a, line);
      }
    }
    const std::span<const Effect> list = G().Harrier() ? std::span<const Effect>(kEffects) : std::span<const Effect>(kSmtdEffects);
    for (const Effect& e : list) {
      if (e.slot >= count) continue;
      const uint32_t ea = own + e.slot * kEffectSize;
      if (e.type) St(base, ea + 4, e.type);
      if (!std::isnan(e.x)) St(base, ea + 12, std::bit_cast<uint32_t>(e.x));
      if (!std::isnan(e.y)) St(base, ea + 16, std::bit_cast<uint32_t>(e.y));
      if (!std::isnan(e.z)) St(base, ea + 20, std::bit_cast<uint32_t>(e.z));
    }
    uint32_t none = 0;
    if (!g_effects[gi].compare_exchange_strong(none, own)) own = none;
  }
  return own + slot * kEffectSize;
}
}  // namespace

PPC_EXTERN_FUNC(__imp__rex_sub_822AC800);  // registro de efecto de un avión: (gestor, avión, puesto)
PPC_FUNC_IMPL(rex_sub_822AC800) {
  PPC_FUNC_PROLOGUE();
  const uint32_t aircraft = ctx.r4.u32, slot = ctx.r5.u32;
  __imp__rex_sub_822AC800(ctx, base);
  if (REXCVAR_GET(ac6_aircraft16_log) && aircraft < 15) {  // DIAGNÓSTICO: tabla de efectos del avión que vuela
    static std::atomic<uint32_t> s_dumped{0};
    if (!(s_dumped.fetch_or(1u << aircraft) & (1u << aircraft))) {
      const uint32_t count = Ld(base, kEffectCount);
      for (uint32_t i = 0; i < count; ++i) {
        const uint32_t ea = kEffectTable + (aircraft * count + i) * kEffectSize;
        REXLOG_WARN("AC6 efectos avión {} puesto {}: tipo {} en {:.1f} {:.1f} {:.1f}", aircraft, i, int32_t(Ld(base, ea + 4)),
                    std::bit_cast<float>(Ld(base, ea + 12)), std::bit_cast<float>(Ld(base, ea + 16)),
                    std::bit_cast<float>(Ld(base, ea + 20)));
      }
    }
  }
  Guest* hg = g_rows ? GuestOfHost(aircraft) : nullptr;
  if (!hg || !Context(base)) return;
  Use use(*hg);
  if (!SelectedCur(base)) return;
  const uint32_t gi = uint32_t(hg - g_guests.data());
  if (slot < Ld(base, kEffectCount) && gi < g_effects.size()) ctx.r3.u64 = OwnEffect(base, gi, slot, ctx.r3.u32);
}

// --- HUD: renglón de la segunda especial ------------------------------------------------------------
// El panel del juego (82238948) escribe cinco renglones (ESM, GUN, MSSL, la especial puesta y DMG) con su tabla de rótulos,
// su fuente y sus colores. Con el Harrier los cuatro primeros suben un renglón (debajo de DMG van las barras del port), el
// cuarto es siempre la primera de las dos especiales y en el hueco que deja se escribe otro igual para la segunda. El
// recuadro del arma elegida (sprites 13, misil, y 14, especial) va con su renglón.
namespace {
struct PanelPass {
  bool on = false;
  int value = 0, label = 0;             // renglón en curso de cifras y de rótulos
  float value_y = 0;
  uint32_t slot[2] = {}, count[2] = {}, id[2] = {};
  int active = 0;
};
thread_local PanelPass t_panel;
std::atomic<float> g_pitch{0};  // alto de un renglón, medido en el cuadro anterior (misiles -> especial)
float LdF(uint8_t* base, uint32_t ea) { return std::bit_cast<float>(Ld(base, ea)); }
void StF(uint8_t* base, uint32_t ea, float v) { St(base, ea, std::bit_cast<uint32_t>(v)); }
}  // namespace

void IndicatorDraw(PPCContext& ctx, uint8_t* base);  // indicador de armas junto a la silueta (más abajo)

PPC_FUNC_IMPL(rex_sub_82238948) {
  PPC_FUNC_PROLOGUE();
  t_panel = {};
  if (g_rows && g_hud.on.load() && NowMs() - g_armed_ms.load(std::memory_order_relaxed) < 1000) {
    t_panel.on = true;
    for (int i = 0; i < 2; ++i) t_panel.slot[i] = g_hud.slot[i].load(), t_panel.id[i] = g_hud.id[i].load();
    t_panel.active = g_hud.active.load();
    for (int i = 0; i < 2; ++i) t_panel.count[i] = g_hud.count[i].load();
  }
  IndicatorDraw(ctx, base);
  t_panel.on = false;
}

PPC_FUNC_IMPL(rex_sub_8224F010) {
  PPC_FUNC_PROLOGUE();
  if (!t_panel.on) {
    __imp__rex_sub_8224F010(ctx, base);
    return;
  }
  const uint32_t text = ctx.r4.u32, pos = ctx.r5.u32;
  const int row = t_panel.value++;
  const float y = LdF(base, pos + 4), pitch = g_pitch.load(std::memory_order_relaxed);
  if (row == 2) t_panel.value_y = y;
  if (row == 3) g_pitch.store(y - t_panel.value_y, std::memory_order_relaxed);
  if (row != 3) {
    if (row < 3) StF(base, pos + 4, y - pitch);
    __imp__rex_sub_8224F010(ctx, base);
    StF(base, pos + 4, y);
    return;
  }
  for (uint32_t i = 0; i < 2; ++i) {
    PPCContext c = ctx;
    std::snprintf(reinterpret_cast<char*>(base + text), 8, "%04d", std::clamp(int(t_panel.count[i]), 0, 9999));
    StF(base, pos + 4, y - pitch * (1.0f - i));
    __imp__rex_sub_8224F010(c, base);
  }
  StF(base, pos + 4, y);
}

PPC_FUNC_IMPL(rex_sub_8224EBD0) {
  PPC_FUNC_PROLOGUE();
  if (!t_panel.on) {
    __imp__rex_sub_8224EBD0(ctx, base);
    return;
  }
  const uint32_t pos = ctx.r5.u32;
  const int row = t_panel.label++;
  const float y = LdF(base, pos + 4), pitch = g_pitch.load(std::memory_order_relaxed);
  if (row != 3) {
    if (row < 3) StF(base, pos + 4, y - pitch);
    __imp__rex_sub_8224EBD0(ctx, base);
    StF(base, pos + 4, y);
    return;
  }
  for (uint32_t i = 0; i < 2; ++i) {
    PPCContext c = ctx;
    c.r4.u64 = t_panel.id[i] + 3;  // rótulo de cada arma: 3 + id
    StF(base, pos + 4, y - pitch * (1.0f - i));
    __imp__rex_sub_8224EBD0(c, base);
  }
  StF(base, pos + 4, y);
}

PPC_FUNC_IMPL(rex_sub_8224E590) {
  PPC_FUNC_PROLOGUE();
  const uint32_t pos = ctx.r5.u32;
  if (!t_panel.on || !(ctx.r4.u32 == 13 || (ctx.r4.u32 == 14 && t_panel.active == 0))) {
    __imp__rex_sub_8224E590(ctx, base);
    return;
  }
  const uint32_t y = Ld(base, pos + 4);
  StF(base, pos + 4, std::bit_cast<float>(y) - g_pitch.load(std::memory_order_relaxed));
  __imp__rex_sub_8224E590(ctx, base);
  St(base, pos + 4, y);
}

// --- Memoria del hangar -----------------------------------------------------------------------------
// Aviso cuando un montón del juego no tiene sitio para un bloque grande (un modelo o una pintura), con lo que le queda:
// el recurso llega nulo y el juego se cierra más tarde, lejos de la causa (cierres del 14/12/2026 con el Harrier).
PPC_FUNC_IMPL(rex_sub_82222D80) {
  PPC_FUNC_PROLOGUE();
  const uint32_t heap = ctx.r3.u32, size = ctx.r4.u32;
  __imp__rex_sub_82222D80(ctx, base);
  if (size < 0x100000 || (ctx.r3.u32 && !REXCVAR_GET(ac6_aircraft16_log)) || !heap) return;
  uint32_t pages = 0, largest = 0;
  for (uint32_t n = Ld(base, heap + 52), i = 0; n && n != heap + 52 && i < 4096; ++i, n = Ld(base, n)) {
    const uint32_t p = PPC_LOAD_U16(n + 10);
    pages += p;
    largest = std::max(largest, p);
  }
  REXLOG_WARN("AC6 memoria: montón {:08X}, {} de {:.1f} MB; quedan {:.1f} MB libres, el bloque mayor de {:.1f} MB", heap,
              ctx.r3.u32 ? "reserva" : "SIN SITIO para un bloque", size / 1048576.0, pages / 16.0, largest / 16.0);
}

// --- Indicador de armas junto a la silueta ------------------------------------------------------------------------
// 82238948 dibuja a los lados de la silueta un ícono por punto de lanzamiento del arma puesta: los misiles de serie con
// los sprites 198 + 52·X (+0 y +1) y la especial con 6 íconos desde 202 + 52·X + 12·S y detrás sus 6 rellenos (X =
// 82090438, el avión; S = 82144B28, la especial ELEGIDA EN EL HANGAR, no la montada). El ícono k enseña la recarga del
// punto k (82226748). El registro de cada sprite (8224E600, +20) empieza por x, y, u, v, ancho y alto en píxeles de
// 1280x720. En los aviones del mod eso daba los dibujos del anfitrión y siempre los de la primera especial (17/12/2026:
// XMA4 y XAGM con el mismo misil y 1+1). Aquí se arman los 12 registros para el arma montada: tantos íconos como puntos
// tiene, cada uno en el lado de su punto, con el dibujo de un avión del juego que lleva esa arma (se busca solo por el id
// del arma, así que sirve para cualquier avión que se agregue). Los registros son de todos los aviones: se cambian solo mientras se dibuja y se dejan como estaban.
namespace ac6::aircraft16 {
namespace {
constexpr uint32_t kSpriteWords = 13, kIcons = 6;
using SpriteData = std::array<uint32_t, kSpriteWords>;

uint32_t SpriteDataAt(PPCContext& ctx, uint8_t* base, uint32_t sprites, uint32_t id) {
  PPCContext c = ctx;
  c.r3.u64 = sprites;
  c.r4.u64 = id;
  rex_sub_8224E600(c, base);
  return c.r3.u32 ? Ld(base, c.r3.u32 + 20) : 0;
}

SpriteData ReadSprite(uint8_t* base, uint32_t ea) {
  SpriteData d{};
  for (uint32_t w = 0; w < kSpriteWords; ++w) d[w] = Ld(base, ea + 4 * w);
  return d;
}
float SpriteF(const SpriteData& d, uint32_t w) { return std::bit_cast<float>(d[w]); }
bool SpriteVisible(const SpriteData& d) { return SpriteF(d, 4) > 1.0f && SpriteF(d, 5) > 1.0f; }

constexpr uint32_t IconId(uint32_t aircraft, uint32_t slot) { return 202 + 52 * aircraft + 12 * slot; }

// Arma montada del invitado que vuela: sus puntos y el avión y casilla de donde sale su dibujo.
struct IndicatorWeapon {
  uint32_t points = 0, donor = 0, donor_slot = 0, slot = 0;
};
// Avión del juego (0..14) y casilla que llevan un arma, según la tabla del juego (822275C0: avión, casilla -> id).
bool DonorOf(PPCContext& ctx, uint8_t* base, uint32_t id, uint32_t& aircraft, uint32_t& slot) {
  static std::array<int, 32> s_cache = [] {
    std::array<int, 32> a;
    a.fill(-1);
    return a;
  }();
  if (id >= s_cache.size()) return false;
  if (s_cache[id] < 0) {
    s_cache[id] = 0xFFFF;
    for (uint32_t a = 0; a < 15 && s_cache[id] == 0xFFFF; ++a)
      for (uint32_t s = 0; s < 4; ++s) {
        PPCContext c = ctx;
        c.r3.u64 = a;
        c.r4.u64 = s;
        __imp__rex_sub_822275C0(c, base);
        if (c.r3.u32 == id) {
          s_cache[id] = int(a * 4 + s);
          break;
        }
      }
    if (s_cache[id] == 0xFFFF) REXLOG_ERROR("AC6 indicador: ningún avión del juego lleva el arma {}", id);
  }
  aircraft = uint32_t(s_cache[id]) / 4, slot = uint32_t(s_cache[id]) & 3;
  return s_cache[id] != 0xFFFF;
}
IndicatorWeapon MountedForIndicator(PPCContext& ctx, uint8_t* base) {
  if (NowMs() - g_armed_ms.load(std::memory_order_relaxed) > 500 || !g_mission.guest || !g_mission.actor) return {};
  Use use(*static_cast<Guest*>(g_mission.guest));
  const uint32_t mounted = Ld(base, g_mission.actor + kActorSlot) & 3;
  const bool second = g_mission.second < kNoSlot && mounted == g_mission.second;
  IndicatorWeapon w;
  if (!DonorOf(ctx, base, L().ids[mounted], w.donor, w.donor_slot)) return {};
  w.slot = mounted;
  w.points = std::clamp<uint32_t>(PointsOf(mounted, g_mission.second, second), 1, kIcons);
  return w;
}
}  // namespace
}  // namespace ac6::aircraft16

void IndicatorDraw(PPCContext& ctx, uint8_t* base) {
  using namespace ac6::aircraft16;
  const uint32_t hud = ctx.r3.u32, global = Global(base);
  const uint32_t sprites = hud ? Ld(base, hud + 8) : 0;
  const IndicatorWeapon weapon = sprites && global ? MountedForIndicator(ctx, base) : IndicatorWeapon{};
  if (!weapon.points) {
    __imp__rex_sub_82238948(ctx, base);
    return;
  }
  PPCContext c = ctx;
  c.r3.u64 = global + 112;
  c.r4.u64 = 0;
  rex_sub_82090438(c, base);
  const uint32_t x = c.r3.u32;
  c = ctx;
  c.r3.u64 = global + 112;
  c.r4.u64 = 0;
  rex_sub_82144B28(c, base);
  const uint32_t first_id = IconId(x, c.r3.u32), donor_id = IconId(weapon.donor, weapon.donor_slot);
  std::array<uint32_t, 2 * kIcons> at{};
  std::array<SpriteData, 2 * kIcons> saved{}, art{};
  for (uint32_t k = 0; k < 2 * kIcons; ++k) {
    at[k] = SpriteDataAt(ctx, base, sprites, first_id + k);
    const uint32_t from = SpriteDataAt(ctx, base, sprites, donor_id + k);
    if (!at[k] || !from) {
      __imp__rex_sub_82238948(ctx, base);
      return;
    }
    saved[k] = ReadSprite(base, at[k]);
    art[k] = ReadSprite(base, from);
  }
  if (REXCVAR_GET(ac6_aircraft16_log)) {  // DIAGNÓSTICO: dibujos de cada arma montada
    static std::atomic<uint32_t> s_logged{0};
    const uint32_t bit = 1u << (weapon.slot + (x & 7) * 4);
    if (!(s_logged.fetch_or(bit) & bit))
      for (uint32_t k = 0; k < 2 * kIcons; ++k)
        REXLOG_WARN("AC6 indicador: casilla {} ({} puntos) ícono {}: anfitrión x {:.0f} y {:.0f} uv {:.0f},{:.0f} {:.0f}x{:.0f}; "
                    "dibujo del avión {} casilla {}: x {:.0f} y {:.0f} uv {:.0f},{:.0f} {:.0f}x{:.0f}",
                    weapon.slot, weapon.points, k, SpriteF(saved[k], 0), SpriteF(saved[k], 1), SpriteF(saved[k], 2),
                    SpriteF(saved[k], 3), SpriteF(saved[k], 4), SpriteF(saved[k], 5), weapon.donor, weapon.donor_slot,
                    SpriteF(art[k], 0), SpriteF(art[k], 1), SpriteF(art[k], 2), SpriteF(art[k], 3), SpriteF(art[k], 4),
                    SpriteF(art[k], 5));
  }
  // Dibujo y relleno del arma: el más interior que el avión de origen enseña a cada lado de la silueta.
  constexpr float kCenter = 301.0f;  // eje de la silueta, medido en la esquina izquierda de los íconos del juego
  std::array<int, 2> pick = {-1, -1};        // izquierda, derecha
  for (uint32_t k = 0; k < kIcons; ++k) {
    if (!SpriteVisible(art[k])) continue;
    const float mid = SpriteF(art[k], 0) - kCenter;
    int& best = pick[mid > 0.0f];
    if (best < 0 || std::fabs(mid) < std::fabs(SpriteF(art[best], 0) - kCenter)) best = int(k);
  }
  if (pick[0] < 0) pick[0] = pick[1];
  if (pick[1] < 0) pick[1] = pick[0];
  if (pick[0] < 0) {  // el avión de origen no enseña ninguno: lo del juego
    __imp__rex_sub_82238948(ctx, base);
    return;
  }
  // Punto k: pares a la izquierda e impares a la derecha (Places), de dentro afuera con el paso del juego (24 px a lo
  // ancho y 10 hacia abajo); la pareja interior, centrada a 56 px del eje.
  constexpr float kFirst = 56.0f, kStepX = 24.0f, kTop = 219.0f, kStepY = 10.0f;
  for (uint32_t k = 0; k < kIcons; ++k) {
    const bool right = k & 1;
    for (uint32_t g = 0; g < 2 * kIcons; g += kIcons) {
      SpriteData d = art[g + pick[right]];
      const float col = float(k / 2);
      const float mid = kCenter + (right ? 1.0f : -1.0f) * (kFirst + kStepX * col);
      // El relleno conserva su separación respecto del contorno.
      const float dx = SpriteF(d, 0) - SpriteF(art[pick[right]], 0), dy = SpriteF(d, 1) - SpriteF(art[pick[right]], 1);
      d[0] = std::bit_cast<uint32_t>(mid + dx);
      d[1] = std::bit_cast<uint32_t>(kTop + kStepY * col + dy);
      if (k >= weapon.points) d[4] = d[5] = 0;  // sin punto, sin ícono
      for (uint32_t i = 0; i < kSpriteWords; ++i) St(base, at[g + k] + 4 * i, d[i]);
    }
  }
  __imp__rex_sub_82238948(ctx, base);
  for (uint32_t k = 0; k < 2 * kIcons; ++k)
    for (uint32_t w = 0; w < kSpriteWords; ++w) St(base, at[k] + 4 * w, saved[k][w]);
}
