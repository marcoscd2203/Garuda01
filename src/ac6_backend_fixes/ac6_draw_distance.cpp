// Distancia de dibujado (trabajo propio; los hechos, del análisis de GracemeriaRecomp y
// comprobados en nuestro código generado).
//
// Nivel de detalle: la selección de LOD de los modelos (0x82225080, desde la actualización por
// modelo 0x822254E8) mide los modelos en una pantalla de 1280 x 720: dos
// floats en 0x823F6E4C / 0x823F6E50 que solo lee ella (comprobado). Con ac6_lod_scale = k se
// mide en una pantalla k veces mayor, así que cada modelo conserva sus niveles finos hasta k
// veces más lejos.
//
// Edificios del mapa: el dibujo del mapa (0x820FDCD0, r3 = mapa) llama a 0x820FFAD0, que recoge
// las piezas de cada celda visible cuya distancia al cuadrado está bajo el rango de su clase:
// pequeño / mediano / grande en [mapa+29084] / [+29088] / [+29092] (por defecto 3000 / 6000 /
// 12000), con el tope del propio juego. Antes de cada dibujo del mapa se ponen k veces los
// rangos del mapa; si el campo ya no tiene lo que escribimos, es que el mapa lo ha recargado y
// ese valor pasa a ser el suyo.

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#include <array>
#include <bit>
#include <mutex>
#include <unordered_map>

REXCVAR_DEFINE_DOUBLE(ac6_lod_scale, 1.0, "AC6",
                      "Distancia de dibujado: los modelos conservan su detalle y los edificios "
                      "aparecen hasta k veces más lejos (1 = consola, hasta 4)");

PPC_EXTERN_FUNC(__imp__rex_sub_820FDCD0);

namespace {

constexpr uint32_t kLodScreenWidth = 0x823F6E4C;
constexpr uint32_t kLodScreenHeight = 0x823F6E50;
constexpr uint32_t kMapRangeOffsets[3] = {29084, 29088, 29092};

float Scale() {
  const double k = REXCVAR_GET(ac6_lod_scale);
  return float(k < 1.0 ? 1.0 : k > 4.0 ? 4.0 : k);
}

float LoadFloat(uint8_t* base, uint32_t addr) {
  return std::bit_cast<float>(PPC_LOAD_U32(addr));
}
void StoreFloat(uint8_t* base, uint32_t addr, float v) {
  PPC_STORE_U32(addr, std::bit_cast<uint32_t>(v));
}

struct MapRanges {
  std::array<float, 3> own{};
  std::array<float, 3> written{};
};
std::mutex g_map_mutex;
std::unordered_map<uint32_t, MapRanges> g_maps;

// Las constantes del LOD se escriben desde el dibujo del mapa (cada cuadro en misión): las
// llamadas a 0x822254E8 / 0x82225080 que importan están en el mismo archivo generado que esas
// funciones y no pasan por un gancho.
void ApplyLodScreen(uint8_t* base, float k) {
  static float applied = 1.0f;
  if (k == applied) return;
  StoreFloat(base, kLodScreenWidth, 1280.0f * k);
  StoreFloat(base, kLodScreenHeight, 720.0f * k);
  REXLOG_WARN("AC6 distancia de dibujado: LOD medido en {:.0f}x{:.0f}", 1280.0f * k, 720.0f * k);
  applied = k;
}

}  // namespace

PPC_FUNC_IMPL(rex_sub_820FDCD0) {
  PPC_FUNC_PROLOGUE();
  const uint32_t map = ctx.r3.u32;
  const float k = Scale();
  ApplyLodScreen(base, k);
  if (map) {
    std::lock_guard lock(g_map_mutex);
    auto [it, fresh] = g_maps.try_emplace(map);
    MapRanges& r = it->second;
    for (int i = 0; i < 3; ++i) {
      const uint32_t addr = map + kMapRangeOffsets[i];
      const float cur = LoadFloat(base, addr);
      if (fresh || cur != r.written[i]) r.own[i] = cur;  // el mapa (re)cargó su valor
      const float want = r.own[i] * k;
      if (cur != want) StoreFloat(base, addr, want);
      r.written[i] = want;
    }
    if (fresh)
      REXLOG_WARN("AC6 distancia de dibujado: mapa 0x{:08X} rangos {:.0f}/{:.0f}/{:.0f} -> x{:.1f}",
                  map, r.own[0], r.own[1], r.own[2], k);
  }
  __imp__rex_sub_820FDCD0(ctx, base);
}
