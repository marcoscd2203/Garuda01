// Renderer nativo, fase 4c.2, paso 1 (trabajo propio): modelo de superficies por D3DSurface.
//
// Idea (la misma que usa GracemeriaRecomp, contada por sus hechos; nada de su código): en vez de
// emular la EDRAM por bloques, cada superficie del juego tiene su propia imagen. Dos superficies
// con la misma base de EDRAM, formato, muestras, pitch y alto comparten imagen. Si una superficie
// pisa la EDRAM de otra con otra clave, solo hace falta copiar el contenido del último escritor
// cuando la nueva no lo ha borrado (Clear o Resolve con borrado) antes de dibujar.
//
// Este paso no dibuja: sigue en el hilo del juego los draws, Clear y Resolve, aplica esas reglas
// por bloque de EDRAM y cuenta cuántas copias entre imágenes harían falta, de qué clase, y
// cuántas se ahorran por un borrado. Es la lógica de decisión del renderer en sombra.

#include "ac6_native_state.h"

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <map>
#include <mutex>
#include <string>
#include <tuple>
#include <vector>

REXCVAR_DEFINE_BOOL(ac6_native_shadow, false, "AC6/Testing",
                    "Renderer nativo (4c.2): modelo de superficies por D3DSurface; registra cada "
                    "5 s cuántas copias entre superficies harían falta");

namespace ac6::native {
namespace {

constexpr uint32_t kEdramTiles = 2048;  // bloques de 80x16 muestras de 32 bits

struct Key {
  uint32_t base, pitch, height, samples, format;
  bool depth;
  bool operator<(const Key& o) const {
    return std::tie(base, pitch, height, samples, format, depth) <
           std::tie(o.base, o.pitch, o.height, o.samples, o.format, o.depth);
  }
};

struct Image {
  Key key;
  uint32_t tiles_x, tiles_y, tile_count;
  uint64_t draws = 0;
  bool pending_clear = false;  // borrada y aún sin dibujar
};

std::string Describe(const Key& k) {
  return fmt::format("{} b{} p{} h{} {}x f{}", k.depth ? "Z" : "C", k.base, k.pitch, k.height,
                     1u << k.samples, k.format);
}

bool Is64bpp(const Key& k) {
  return !k.depth && (k.format == 5 || k.format == 7 || k.format == 15);
}

std::mutex g_mutex;
std::map<Key, uint32_t> g_index;  // clave -> imagen
std::vector<Image> g_images;
// Por bloque de EDRAM: imagen que lo escribió por última vez (o ~0).
std::array<uint32_t, kEdramTiles> g_owner;
bool g_owner_init = false;

// Contadores de la ventana de 5 s.
uint64_t g_draws = 0, g_binds = 0, g_syncs = 0, g_syncs_saved = 0, g_clears = 0,
         g_resolves = 0, g_resolve_clears = 0, g_partial_syncs = 0;
std::map<std::pair<uint32_t, uint32_t>, uint64_t> g_pairs;       // (de, a) -> copias
std::map<uint32_t, uint64_t> g_clear_flags, g_resolve_flags;     // valor -> veces
int64_t g_last_report_us = 0;
int g_probe_logs = 0;
std::map<uint32_t, bool> g_probed;

int64_t NowUs() {
  return std::chrono::duration_cast<std::chrono::microseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

uint32_t U32(const uint8_t* base, uint32_t a) {
  return rex::memory::load_and_swap<uint32_t>(base + a);
}

// Alto de la superficie: D3DSurface +0x24 lleva el alto - 1 en los bits 3-15 y el ancho / 4 - 1
// en los bits 20-31 (sonda del 23/11/2026: 1280x720 -> 0x13FC1678; hangar 640x1440 ->
// 0x09FC2CF8). +0x2C es su tamaño en bytes de EDRAM (con las muestras).
uint32_t SurfaceHeight(uint32_t object, const uint8_t* base) {
  return ((U32(base, object + 0x24) >> 3) & 0x1FFF) + 1;
}

uint32_t ImageFor(uint32_t object, bool depth, uint32_t device, const uint8_t* base) {
  const uint32_t info = U32(base, object + kSurfaceInfo);
  const uint32_t edram = U32(base, object + kSurfaceEdramInfo);
  Key k;
  k.base = edram & 0xFFF;
  k.format = depth ? (edram >> 16) & 1 : (edram >> 16) & 0xF;
  k.pitch = info & 0x3FFF;
  k.samples = (info >> 16) & 3;
  k.height = SurfaceHeight(object, base);
  k.depth = depth;
  // Sonda: palabras crudas de las primeras superficies (para hallar su campo de tamaño).
  if (g_probe_logs < 4 && g_probed.emplace(object, true).second) {
    ++g_probe_logs;
    std::string words;
    for (uint32_t o = 0; o < 0x40; o += 4) words += fmt::format(" {:08X}", U32(base, object + o));
    REXLOG_WARN("AC6 sombra: superficie 0x{:08X} {} ->{}", object, Describe(k), words);
  }
  auto [it, added] = g_index.emplace(k, uint32_t(g_images.size()));
  if (added) {
    Image img;
    img.key = k;
    const uint32_t sx = k.samples >= 2 ? 2 : 1, sy = k.samples >= 1 ? 2 : 1;
    img.tiles_x = (k.pitch * sx * (Is64bpp(k) ? 2 : 1) + 79) / 80;
    img.tiles_y = (k.height * sy + 15) / 16;
    img.tile_count = std::min<uint32_t>(img.tiles_x * img.tiles_y, kEdramTiles);
    g_images.push_back(img);
  }
  return it->second;
}

// Dibujo en la imagen i: si sus bloques los escribió otra imagen, hay que traer ese contenido
// (una copia por imagen de origen), salvo que la imagen se haya borrado antes.
void Write(uint32_t i) {
  Image& img = g_images[i];
  ++g_binds;
  ++img.draws;
  std::map<uint32_t, uint32_t> sources;  // imagen de origen -> bloques
  for (uint32_t t = 0; t < img.tile_count; ++t) {
    uint32_t& owner = g_owner[(img.key.base + t) % kEdramTiles];
    if (owner != i && owner != ~0u) ++sources[owner];
    owner = i;
  }
  if (sources.empty()) return;
  if (img.pending_clear) {
    g_syncs_saved += sources.size();
  } else {
    for (auto [src, tiles] : sources) {
      ++g_syncs;
      ++g_pairs[{src, i}];
      if (tiles < img.tile_count) ++g_partial_syncs;
    }
  }
}

void MaybeReport() {
  const int64_t now = NowUs();
  if (g_last_report_us == 0) g_last_report_us = now;
  if (now - g_last_report_us < 5'000'000) return;
  const double secs = double(now - g_last_report_us) / 1e6;
  g_last_report_us = now;
  REXLOG_WARN(
      "AC6 sombra: {} superficies; por segundo: {:.0f} draws, {:.0f} copias entre superficies "
      "({:.0f} parciales), {:.0f} ahorradas por un borrado, {:.0f} Clear, {:.0f} Resolve ({:.0f} "
      "con borrado)",
      g_images.size(), g_draws / secs, g_syncs / secs, g_partial_syncs / secs,
      g_syncs_saved / secs, g_clears / secs, g_resolves / secs, g_resolve_clears / secs);
  std::vector<std::pair<uint64_t, std::pair<uint32_t, uint32_t>>> top;
  for (auto& [pair, n] : g_pairs) top.push_back({n, pair});
  std::sort(top.rbegin(), top.rend());
  std::string line;
  for (size_t k = 0; k < top.size() && k < 10; ++k)
    line += fmt::format(" [{:.0f}/s {} -> {}]", top[k].first / secs,
                        Describe(g_images[top[k].second.first].key),
                        Describe(g_images[top[k].second.second].key));
  if (!line.empty()) REXLOG_WARN("AC6 sombra: copias más frecuentes:{}", line);
  // Por clase: profundidad -> profundidad (la cara: stencil bit a bit), color -> color del mismo
  // formato, color -> color de otro formato y entre color y profundidad.
  double zz = 0, cc = 0, cf = 0, zc = 0;
  for (auto& [pair, n] : g_pairs) {
    const Key &a = g_images[pair.first].key, &b = g_images[pair.second].key;
    (a.depth && b.depth ? zz : a.depth != b.depth ? zc : a.format == b.format ? cc : cf) += n;
  }
  REXLOG_WARN("AC6 sombra: copias por clase y segundo: Z->Z {:.0f}, color mismo formato {:.0f}, "
              "color otro formato {:.0f}, entre color y Z {:.0f}",
              zz / secs, cc / secs, cf / secs, zc / secs);
  std::string flags;
  for (auto& [f, n] : g_clear_flags) flags += fmt::format(" 0x{:X}x{}", f, n);
  flags += " | Resolve:";
  for (auto& [f, n] : g_resolve_flags) flags += fmt::format(" 0x{:X}x{}", f, n);
  REXLOG_WARN("AC6 sombra: banderas de Clear:{}", flags);
  g_draws = g_binds = g_syncs = g_syncs_saved = g_clears = g_resolves = g_resolve_clears =
      g_partial_syncs = 0;
  g_pairs.clear();
  g_clear_flags.clear();
  g_resolve_flags.clear();
}

void EnsureInit() {
  if (g_owner_init) return;
  g_owner.fill(~0u);
  g_owner_init = true;
}

}  // namespace

void ShadowOnDraw(uint32_t device, const uint8_t* base) {
  if (!REXCVAR_GET(ac6_native_shadow) || !device) return;
  std::lock_guard lock(g_mutex);
  EnsureInit();
  ++g_draws;
  for (uint32_t r = 0; r < 4; ++r)
    if (const uint32_t rt = U32(base, device + kDevRenderTargets + 4 * r)) {
      const uint32_t i = ImageFor(rt, false, device, base);
      Write(i);
      g_images[i].pending_clear = false;
    }
  if (const uint32_t ds = U32(base, device + kDevDepthStencil)) {
    const uint32_t i = ImageFor(ds, true, device, base);
    Write(i);
    g_images[i].pending_clear = false;
  }
  MaybeReport();
}

// Clear del juego (antes de llamar a D3D). Sin rectángulos borra la superficie entera.
// Banderas de Xbox 360 sin confirmar: se registran y, por ahora, un Clear completo cuenta como
// borrado de todo lo enlazado.
void ShadowOnClear(uint32_t device, uint32_t rect_count, uint32_t flags, const uint8_t* base) {
  if (!REXCVAR_GET(ac6_native_shadow) || !device) return;
  std::lock_guard lock(g_mutex);
  EnsureInit();
  ++g_clears;
  ++g_clear_flags[flags | (rect_count ? 0x80000000u : 0)];
  if (rect_count) return;
  for (uint32_t r = 0; r < 4; ++r)
    if (const uint32_t rt = U32(base, device + kDevRenderTargets + 4 * r))
      g_images[ImageFor(rt, false, device, base)].pending_clear = true;
  if (const uint32_t ds = U32(base, device + kDevDepthStencil))
    g_images[ImageFor(ds, true, device, base)].pending_clear = true;
}

// Resolve: con las banderas 0x100 (color) o 0x200 (profundidad) D3D borra la superficie tras
// copiarla (supuesto de las banderas de Xbox 360; en vuelo se ven 0x200 y 0x300), así que su
// contenido viejo ya no hace falta.
void ShadowOnResolve(uint32_t device, uint32_t flags, const uint8_t* base) {
  if (!REXCVAR_GET(ac6_native_shadow) || !device) return;
  std::lock_guard lock(g_mutex);
  EnsureInit();
  ++g_resolves;
  ++g_resolve_flags[flags];
  if (!(flags & 0x300)) return;
  ++g_resolve_clears;
  if (flags & 0x100)
    if (const uint32_t rt = U32(base, device + kDevRenderTargets))
      g_images[ImageFor(rt, false, device, base)].pending_clear = true;
  if (flags & 0x200)
    if (const uint32_t ds = U32(base, device + kDevDepthStencil))
      g_images[ImageFor(ds, true, device, base)].pending_clear = true;
}

}  // namespace ac6::native
