// Harrier del mod «Aviones adicionales»: llamas por las cuatro toberas y giro de las toberas en VTOL.
//
// Llama: el juego crea un efecto por motor (0x822B32C8) con un nodo (matriz local respecto al avión) y uno o
// varios generadores; el de tipo 9 es la llama. El Harrier solo tiene el hueso de una tobera central, así que aquí
// se crean tres efectos más y los cuatro nodos se colocan en las bocas de las toberas. Las copias terminan cuando
// termina el original (0x822B7F18 = apagar, 0x822B7330 = liberar). La clase del nodo 0 dibuja
// matriz local × avión; la matriz local se puede cambiar cada cuadro (el juego lo hace con otros aviones en
// 0x822B9FD0).
// Alerones: se les suma el cabeceo (canales 0-1 -> 4-5), ver rex_sub_8229D868.
// Toberas: el canal 14 («nzln», -1..1) de la animación del avión del jugador (0x8229D868); el paquete tiene la
// animación del giro: 0 = atrás, 1 = abajo (98°).
#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc.h>

#include "ac6_aircraft16.h"
#include "ac6_vtol.h"

PPC_EXTERN_FUNC(__imp__rex_sub_822B32C8);  // crear efecto (gestor, petición) -> ranura o -1
PPC_EXTERN_FUNC(__imp__rex_sub_822B7F18);  // apagar efecto
PPC_EXTERN_FUNC(__imp__rex_sub_822B7330);  // liberar efecto
PPC_EXTERN_FUNC(__imp__rex_sub_822B9FD0);  // actualizar el generador de la llama
PPC_EXTERN_FUNC(__imp__rex_sub_8229D868);  // aplicar los canales de animación al modelo

REXCVAR_DEFINE_BOOL(ac6_harrier_canales, false, "AC6/Mods", "Registra los canales de animación del avión del jugador");
REXCVAR_DEFINE_BOOL(ac6_postquemador_nucleo, true, "AC6/Graphics",
                    "Postquemador con más detalle: núcleo interior más corto y brillante en cada llama del avión del jugador "
                    "y un leve titileo en todas las llamas");
REXCVAR_DEFINE_DOUBLE(ac6_destellos_luces, 2.0, "AC6/Graphics",
                      "Tamaño de los destellos de las luces de navegación de los aviones (1 = el del juego)");
REXCVAR_DEFINE_STRING(ac6_destellos_campos, "12,16", "AC6/Mods",
                      "Diagnóstico: campos (desplazamientos, separados por comas) de la definición de las luces que escala "
                      "ac6_destellos_luces");
REXCVAR_DEFINE_BOOL(ac6_fx_log, false, "AC6/Mods", "Diagnóstico: registra los generadores de los efectos del avión del jugador");

namespace {

uint32_t Lw(uint8_t* base, uint32_t ea) { return rex::memory::load_and_swap<uint32_t>(base + ea); }
void Sw(uint8_t* base, uint32_t ea, uint32_t v) { rex::memory::store_and_swap<uint32_t>(base + ea, v); }
float Lf(uint8_t* base, uint32_t ea) { return rex::memory::load_and_swap<float>(base + ea); }
void Sf(uint8_t* base, uint32_t ea, float v) { rex::memory::store_and_swap<float>(base + ea, v); }

constexpr float kDeg = 3.14159265f / 180.0f;
constexpr float kAileronPitch = 0.7f;  // parte del cabeceo que se suma a cada alerón

uint32_t PlayerActor(uint8_t* base) {
  const uint32_t sys = Lw(base, 0x826E4E54);
  const uint32_t mgr = sys ? Lw(base, sys + 0x29FC4) : 0;
  return mgr ? Lw(base, mgr + 0x1008) : 0;
}

// Bocas en ejes del avión (x derecha, y arriba, z atrás; metros): eje de giro y desfase de la boca con la tobera
// hacia atrás. Delanteras (aire frío del fan) y traseras (gases calientes).
struct Nozzle {
  float x, pivot_y, pivot_z, dy, dz;
  float length, power;  // llama corta y tenue: es un motor sin poscombustión
};
constexpr Nozzle kNozzles[4] = {
    {-0.864f, -0.004f, -1.741f, 0.017f, 0.181f, 0.34f, 0.38f},
    {0.864f, -0.004f, -1.741f, 0.017f, 0.181f, 0.34f, 0.38f},
    {-1.027f, 0.102f, -3.509f, -0.089f, 0.453f, 0.22f, 0.22f},
    {1.027f, 0.102f, -3.509f, -0.089f, 0.453f, 0.22f, 0.22f},
};
constexpr float kIdle = 0.3f;   // brillo mínimo con el motor en marcha
constexpr float kWidth = 0.5f;  // la llama del juego es para una tobera de ~1 m

constexpr uint32_t kNodeLocal = 16, kNodeBone = 104, kNodeClass = 108;
constexpr uint32_t kEffNode = 36, kEffGen = 44, kEffUsed = 101;
constexpr uint32_t kGenNode = 44, kGenType = 80, kGenLength = 192, kGenPower = 196, kGenNext = 320;

struct Part {
  uint32_t effect = 0, node = 0;
};
struct Group {
  std::array<Part, 4> parts;  // [0] = el efecto del juego
};
std::recursive_mutex g_mutex;
std::vector<Group> g_groups;
thread_local bool t_creating = false;

// Núcleo del postquemador (15/12/2026, pedido del usuario: «que el fuego de los postquemadores se vea mejor»): una
// copia de la llama de cada motor, más corta, más angosta y más brillante, en el mismo nodo que la original. Las dos
// juntas dan una llama con capas (núcleo blanco-amarillo dentro del cono) en vez de un solo cono uniforme.
struct Core {
  Part orig, core;
};
std::vector<Core> g_cores;
constexpr float kCoreWidth = 0.62f, kCoreLength = 0.55f, kCorePower = 1.35f;
// Titileo: el largo de todas las llamas varía un poco cada cuadro (dos senos de frecuencias distintas por llama).
constexpr float kFlicker = 0.05f;

bool Alive(uint8_t* base, const Part& p) {
  return p.effect != 0 && base[p.effect + kEffUsed] != 0 && Lw(base, p.effect + kEffNode) == p.node;
}

void PlaceNode(uint8_t* base, uint32_t node, const Nozzle& n) {
  const float a = ac6::vtol::NozzleAngle() * kDeg;
  const float c = std::cos(a), sn = std::sin(a);
  const float m[4][4] = {{kWidth, 0, 0, 0},
                         {0, c * kWidth, sn * kWidth, 0},
                         {0, -sn, c, 0},
                         {n.x, n.pivot_y + n.dy * c - n.dz * sn, n.pivot_z + n.dy * sn + n.dz * c, 1}};
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j) Sf(base, node + kNodeLocal + 16 * i + 4 * j, m[i][j]);
  Sw(base, node + kNodeBone, 0);
  Sw(base, node + kNodeClass, 0);
}

uint32_t EffectOf(uint8_t* base, uint32_t mgr, uint32_t slot) {
  const uint32_t idx = Lw(base, mgr + 65636);
  return Lw(base, mgr + (idx * 2048 + slot + 172241) * 4);
}

bool HasFlame(uint8_t* base, uint32_t effect) {
  for (uint32_t g = Lw(base, effect + kEffGen), i = 0; g != 0 && i < 64; ++i, g = Lw(base, g + kGenNext))
    if (Lw(base, g + kGenType) == 9) return true;
  return false;
}

// Luces de navegación (15/12/2026, pedido del usuario: destellos que se noten más en todos los aviones): cada luz es un
// efecto con dos generadores de tipo 5 (puestos 9-14 de la tabla de efectos del F-15E). Escalar solo def+16 (0,4-1) no
// cambiaba nada a la vista; def+12 y def+16 juntos (×3) daban destellos en estrella claramente más grandes
// (prueba-20261215-204914): por defecto ×2 en los dos. El generador lee la definición en cada cuadro. Las definiciones
// son de todos los aviones: se agrandan una sola vez, la primera vez que se ve cada una.
void ScaleLights(uint8_t* base, uint32_t effect) {
  const float k = float(REXCVAR_GET(ac6_destellos_luces));
  if (k == 1.0f) return;
  static std::vector<uint32_t> s_done;
  for (uint32_t g = Lw(base, effect + kEffGen), i = 0; g != 0 && i < 16; ++i, g = Lw(base, g + kGenNext)) {
    if (Lw(base, g + kGenType) != 5) continue;
    const uint32_t def = Lw(base, g + 52);
    if (def < 0x82000000u || def >= 0x83000000u) continue;
    if (std::find(s_done.begin(), s_done.end(), def) != s_done.end()) continue;
    s_done.push_back(def);
    const std::string campos = REXCVAR_GET(ac6_destellos_campos);
    for (size_t a = 0; a < campos.size();) {
      size_t b = campos.find(',', a);
      if (b == std::string::npos) b = campos.size();
      const uint32_t off = uint32_t(std::strtoul(campos.substr(a, b - a).c_str(), nullptr, 10));
      a = b + 1;
      if (off >= 160 || off % 4) continue;
      const float v = Lf(base, def + off);
      if (std::isfinite(v) && std::abs(v) > 1e-4f && std::abs(v) < 1e5f) Sf(base, def + off, v * k);
    }
    if (REXCVAR_GET(ac6_fx_log)) REXLOG_WARN("AC6 fx: luz {:08X} escalada x{:.2f} ({})", def, k, campos);
  }
}

void LogGenerators(uint8_t* base, uint32_t effect, const uint32_t* req) {
  static int s_logs = 0;
  if (s_logs >= 40) return;
  ++s_logs;
  std::string r;
  for (int i = 0; i < 8; ++i) r += fmt::format(" {:08X}", req[i]);
  REXLOG_WARN("AC6 fx: efecto {:08X} petición{}", effect, r);
  for (uint32_t g = Lw(base, effect + kEffGen), i = 0; g != 0 && i < 16; ++i, g = Lw(base, g + kGenNext)) {
    std::string f;
    for (uint32_t o = 48; o < 320; o += 4) {
      const float v = Lf(base, g + o);
      if (std::isfinite(v) && std::abs(v) > 1e-4f && std::abs(v) < 1e5f) f += fmt::format(" +{}={:.3g}", o, v);
    }
    const uint32_t def = Lw(base, g + 52);
    std::string d;
    if (def > 0x80000000u && def < 0xA0000000u)
      for (uint32_t o = 0; o < 160; o += 4) {
        const float v = Lf(base, def + o);
        if (std::isfinite(v) && std::abs(v) > 1e-4f && std::abs(v) < 1e5f) d += fmt::format(" +{}={:.3g}", o, v);
      }
    REXLOG_WARN("AC6 fx:   generador {:08X} tipo {}:{} | def {:08X}:{}", g, Lw(base, g + kGenType), f, def, d);
  }
}

// Repite en las copias lo que el juego hace con el efecto original.
void Mirror(PPCContext& ctx, uint8_t* base, uint32_t effect, void (*fn)(PPCContext&, uint8_t*), bool release) {
  std::lock_guard lock(g_mutex);
  for (size_t i = 0; i < g_cores.size(); ++i) {
    if (g_cores[i].orig.effect != effect) continue;
    const Core c = g_cores[i];
    if (release) g_cores.erase(g_cores.begin() + i);
    if (Alive(base, c.core)) {
      PPCContext call = ctx;
      call.r3.u64 = c.core.effect;
      fn(call, base);
    }
    break;
  }
  for (size_t i = 0; i < g_groups.size(); ++i) {
    if (g_groups[i].parts[0].effect != effect) continue;
    const Group g = g_groups[i];
    if (release) g_groups.erase(g_groups.begin() + i);
    if (Lw(base, effect + kEffNode) == g.parts[0].node || release)
      for (int k = 1; k < 4; ++k) {
        if (!Alive(base, g.parts[k])) continue;
        PPCContext call = ctx;
        call.r3.u64 = g.parts[k].effect;
        fn(call, base);
      }
    return;
  }
}

}  // namespace

PPC_FUNC_IMPL(rex_sub_822B32C8) {
  PPC_FUNC_PROLOGUE();
  const uint32_t mgr = ctx.r3.u32, req = ctx.r4.u32;
  {
    // Cualquier efecto, de cualquier avión: agranda las definiciones de las luces la primera vez que salen (antes de
    // crear, así ya nace con el tamaño nuevo: se crea, se miran sus generadores y se agranda para los siguientes; el
    // primero de cada tipo sale con el tamaño viejo solo un instante, hasta que se vuelve a crear).
    static thread_local bool t_in = false;
    if (!t_in && !t_creating) {
      t_in = true;
      rex_sub_822B32C8(ctx, base);
      t_in = false;
      if (ctx.r3.s32 >= 0)
        if (const uint32_t e = EffectOf(base, mgr, ctx.r3.u32)) {
          std::lock_guard lock(g_mutex);
          ScaleLights(base, e);
        }
      return;
    }
  }
  const uint32_t actor = req ? Lw(base, req + 8) : 0;
  if (!t_creating && actor != 0 && actor == PlayerActor(base) && !ac6::aircraft16::Selected(base)) {
    // Cualquier otro avión del jugador: diagnóstico de efectos y núcleo del postquemador.
    uint32_t saved[16];
    for (int i = 0; i < 16; ++i) saved[i] = Lw(base, req + 4 * i);
    const PPCContext entry = ctx;
    __imp__rex_sub_822B32C8(ctx, base);
    const int32_t slot = ctx.r3.s32;
    if (slot < 0) return;
    const uint32_t effect = EffectOf(base, mgr, slot);
    if (effect == 0) return;
    if (REXCVAR_GET(ac6_fx_log)) LogGenerators(base, effect, saved);
    if (!REXCVAR_GET(ac6_postquemador_nucleo) || !HasFlame(base, effect)) return;
    Core c;
    c.orig = {effect, Lw(base, effect + kEffNode)};
    if (c.orig.node == 0) return;
    const PPCContext result = ctx;
    uint32_t after[16];
    for (int i = 0; i < 16; ++i) after[i] = Lw(base, req + 4 * i);
    for (int i = 0; i < 16; ++i) Sw(base, req + 4 * i, saved[i]);
    t_creating = true;
    PPCContext call = entry;
    __imp__rex_sub_822B32C8(call, base);
    t_creating = false;
    if (call.r3.s32 >= 0) {
      c.core.effect = EffectOf(base, mgr, call.r3.s32);
      c.core.node = c.core.effect ? Lw(base, c.core.effect + kEffNode) : 0;
    }
    for (int i = 0; i < 16; ++i) Sw(base, req + 4 * i, after[i]);
    ctx = result;
    if (c.core.node == 0) return;
    std::lock_guard lock(g_mutex);
    std::erase_if(g_cores, [&](const Core& o) { return !Alive(base, o.orig) || o.orig.effect == effect; });
    g_cores.push_back(c);
    return;
  }
  if (t_creating || actor == 0 || actor != PlayerActor(base) || !ac6::aircraft16::Selected(base)) {
    __imp__rex_sub_822B32C8(ctx, base);
    return;
  }
  uint32_t saved[16];
  for (int i = 0; i < 16; ++i) saved[i] = Lw(base, req + 4 * i);
  const PPCContext entry = ctx;
  __imp__rex_sub_822B32C8(ctx, base);
  const int32_t slot = ctx.r3.s32;
  if (slot < 0) return;
  Group g;
  g.parts[0].effect = EffectOf(base, mgr, slot);
  if (g.parts[0].effect == 0 || !HasFlame(base, g.parts[0].effect)) return;
  g.parts[0].node = Lw(base, g.parts[0].effect + kEffNode);
  if (g.parts[0].node == 0) return;
  static int s_logs = 0;
  if (s_logs < 6) {
    ++s_logs;
    const uint32_t n = g.parts[0].node;
    REXLOG_WARN("AC6 Harrier: llama original clase {} hueso {:08X} b112 {} z=({:.2f},{:.2f},{:.2f}) pos=({:.2f},{:.2f},{:.2f})",
                Lw(base, n + kNodeClass), Lw(base, n + kNodeBone), base[n + 112], Lf(base, n + 48), Lf(base, n + 52),
                Lf(base, n + 56), Lf(base, n + 64), Lf(base, n + 68), Lf(base, n + 72));
  }
  const PPCContext result = ctx;
  t_creating = true;
  uint32_t after[16];
  for (int i = 0; i < 16; ++i) after[i] = Lw(base, req + 4 * i);
  for (int k = 1; k < 4; ++k) {
    for (int i = 0; i < 16; ++i) Sw(base, req + 4 * i, saved[i]);
    PPCContext call = entry;
    __imp__rex_sub_822B32C8(call, base);
    if (call.r3.s32 < 0) continue;
    g.parts[k].effect = EffectOf(base, mgr, call.r3.s32);
    g.parts[k].node = g.parts[k].effect ? Lw(base, g.parts[k].effect + kEffNode) : 0;
    if (g.parts[k].node == 0) g.parts[k].effect = 0;
  }
  t_creating = false;
  for (int i = 0; i < 16; ++i) Sw(base, req + 4 * i, after[i]);
  ctx = result;
  std::lock_guard lock(g_mutex);
  std::erase_if(g_groups, [&](const Group& o) { return !Alive(base, o.parts[0]) || o.parts[0].effect == g.parts[0].effect; });
  for (int k = 0; k < 4; ++k)
    if (g.parts[k].node) PlaceNode(base, g.parts[k].node, kNozzles[k]);
  g_groups.push_back(g);
}

PPC_FUNC_IMPL(rex_sub_822B7F18) {
  PPC_FUNC_PROLOGUE();
  Mirror(ctx, base, ctx.r3.u32, __imp__rex_sub_822B7F18, false);
  __imp__rex_sub_822B7F18(ctx, base);
}

PPC_FUNC_IMPL(rex_sub_822B7330) {
  PPC_FUNC_PROLOGUE();
  Mirror(ctx, base, ctx.r3.u32, __imp__rex_sub_822B7330, true);
  __imp__rex_sub_822B7330(ctx, base);
}

PPC_FUNC_IMPL(rex_sub_822B9FD0) {
  PPC_FUNC_PROLOGUE();
  const uint32_t gen = ctx.r3.u32;
  __imp__rex_sub_822B9FD0(ctx, base);
  const uint32_t node = gen ? Lw(base, gen + kGenNode) : 0;
  if (node == 0) return;
  std::lock_guard lock(g_mutex);
  if (REXCVAR_GET(ac6_postquemador_nucleo) && Lw(base, gen + kGenType) == 9) {
    // Titileo de todas las llamas: cada generador con su fase (de su dirección).
    static uint32_t s_tick = 0;
    const float t = float(++s_tick) * 0.016f, ph = float(gen % 997);
    const float k = 1.0f + kFlicker * (0.6f * std::sin(t * 23.0f + ph) + 0.4f * std::sin(t * 37.0f + ph * 1.7f));
    Sf(base, gen + kGenLength, Lf(base, gen + kGenLength) * k);
    for (const Core& c : g_cores) {
      if (c.core.node != node || !Alive(base, c.core)) continue;
      if (!Alive(base, c.orig)) break;
      // Mismo sitio que la llama original (mismo hueso y clase), angosto en x e y; más corto y más brillante.
      for (uint32_t o = 0; o < 64; o += 4) {
        float v = Lf(base, c.orig.node + kNodeLocal + o);
        if (o < 32) v *= kCoreWidth;  // filas 0 y 1: ejes x e y del nodo
        Sf(base, node + kNodeLocal + o, v);
      }
      Sw(base, node + kNodeBone, Lw(base, c.orig.node + kNodeBone));
      Sw(base, node + kNodeClass, Lw(base, c.orig.node + kNodeClass));
      Sf(base, gen + kGenLength, Lf(base, gen + kGenLength) * kCoreLength);
      Sf(base, gen + kGenPower, std::min(Lf(base, gen + kGenPower) * kCorePower, 1.5f));
      return;
    }
  }
  for (const Group& g : g_groups)
    for (int k = 0; k < 4; ++k) {
      if (g.parts[k].node != node || !Alive(base, g.parts[k])) continue;
      PlaceNode(base, node, kNozzles[k]);
      // En vuelo estacionario el juego cree que el motor está al ralentí: la llama sigue al empuje vertical.
      const float power = std::max({Lf(base, gen + kGenPower), ac6::vtol::Lift(), kIdle});
      const uint32_t def = Lw(base, gen + 52);
      const float l0 = def ? Lf(base, def + 108) : 0.0f, l1 = def ? Lf(base, def + 112) : 0.0f;
      Sf(base, gen + kGenLength, (l0 + (l1 - l0) * power) * kNozzles[k].length);
      Sf(base, gen + kGenPower, power * kNozzles[k].power);
      return;
    }
}

PPC_FUNC_IMPL(rex_sub_8229D868) {
  PPC_FUNC_PROLOGUE();
  const uint32_t anim = ctx.r3.u32, values = ctx.r5.u32;
  if (anim != 0 && values != 0) {
    const float angle = ac6::vtol::NozzleAngle();
    const uint32_t actor = PlayerActor(base);
    if (REXCVAR_GET(ac6_harrier_canales)) {
      // Todos los modelos animados (cinemáticas incluidas), uno de cada 30 pasos por modelo.
      static std::vector<std::pair<uint32_t, int>> s_n;
      auto it = std::find_if(s_n.begin(), s_n.end(), [&](auto& p) { return p.first == anim; });
      if (it == s_n.end()) s_n.push_back({anim, 0}), it = s_n.end() - 1;
      if (it->second++ % 30 == 0) {
        std::string t;
        for (int i = 0; i < 20; ++i) t += fmt::format(" {:.2f}", Lf(base, values + 4 * i));
        REXLOG_WARN("AC6 canales {:08X} (jugador {:08X}):{}", anim, actor ? actor + 9460 : 0, t);
      }
    }
    if (actor != 0 && anim == actor + 9460 && ac6::aircraft16::Selected(base)) {
      Sf(base, values + 52, -angle / 98.0f);  // negativo = toberas abajo (ver harrier.py)
      // Alerones que también siguen al cabeceo, como los estabilizadores (pedido del usuario, 14/12): los canales 0 y 1
      // son los estabilizadores (cabeceo más alabeo: tirando, los dos +0,8) y 4 y 5 los alerones (solo alabeo,
      // +0,8 y -0,8). Se suma a los alerones la parte de cabeceo de los estabilizadores: tirando, suben los dos;
      // empujando, bajan. En VTOL no (toberas abajo). Medido en prueba-20261214-234459.
      if (angle < 5.0f) {
        const float pitch = 0.5f * (Lf(base, values + 0) + Lf(base, values + 4));
        for (uint32_t ch : {4u, 5u})
          Sf(base, values + 4 * ch, std::clamp(Lf(base, values + 4 * ch) + kAileronPitch * pitch, -1.0f, 1.0f));
      }
    }
  }
  __imp__rex_sub_8229D868(ctx, base);
}
