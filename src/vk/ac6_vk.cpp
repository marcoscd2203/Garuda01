// AC6 Vulkan: renderer propio sobre plume (ver ac6_vk.h y documentos/PLAN-VULKAN.md).
//
// Hilo del juego -> cola de registros -> hilo de grabación. En modo «sombra» el hilo de grabación
// usa un dispositivo plume propio y mantiene una textura (con su framebuffer) por superficie del
// juego (clave de D3DSurface: base de EDRAM, pitch, alto, muestras, formato y color/Z), ejecuta los
// borrados del juego sobre ellas con el valor que el juego pasa a D3DDevice_Clear y envía una
// lista de órdenes por cuadro con dos marcas de tiempo. También lleva el modelo de copias entre
// superficies (mismo criterio que ac6_native_surfaces.cpp).
//
// Paso 4, captura y reproducción: ac6_vk_capture graba los registros de la cola de N cuadros y una
// foto de la memoria física del invitado (512 MB); ac6_vk_replay los reproduce en el propio
// Garuda.exe antes de arrancar el juego, escribe un informe con la huella de cada superficie y sale.

#include "ac6_vk.h"

#include "../ac6_native_state.h"

#include <rex/cvar.h>
#include <rex/graphics/graphics_system.h>
#include <rex/logging.h>
#include <rex/logging/api.h>
#include <rex/memory/utils.h>
#include <rex/system/xmemory.h>

#include <plume_render_interface.h>

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <optional>
#include <memory>
#include <mutex>
#include <thread>
#include <tuple>
#include <vector>

REXCVAR_DEFINE_STRING(ac6_vk_renderer, "off", "AC6/Vulkan",
                      "Renderer Vulkan propio: off | sombra (V1: superficies y borrados reales en "
                      "una cola aparte, sin presentar)");
REXCVAR_DEFINE_DOUBLE(ac6_vk_scale, 1.0, "AC6/Vulkan",
                      "Escala de las superficies del renderer propio (1.5 = 1080p nativo)");
REXCVAR_DEFINE_STRING(ac6_vk_capture, "", "AC6/Vulkan",
                      "Archivo de captura del renderer propio (vacío = sin captura; requiere modo sombra)");
REXCVAR_DEFINE_DOUBLE(ac6_vk_capture_start, 60.0, "AC6/Vulkan",
                      "Segundos desde el arranque del renderer propio hasta que empieza la captura");
REXCVAR_DEFINE_INT32(ac6_vk_capture_frames, 3, "AC6/Vulkan", "Cuadros que graba la captura");
REXCVAR_DEFINE_BOOL(ac6_vk_capture_memory, true, "AC6/Vulkan",
                    "La captura incluye la memoria física del invitado (512 MB)");
REXCVAR_DEFINE_STRING(ac6_vk_replay, "", "AC6/Vulkan",
                      "Reproduce esta captura sin arrancar el juego, escribe <captura>.informe.txt y sale");
REXCVAR_DEFINE_INT32(ac6_vk_replay_loops, 1, "AC6/Vulkan",
                     "Veces que se reproduce la captura (para medir tiempos)");

namespace plume {
std::unique_ptr<RenderInterface> CreateVulkanInterface();
}

namespace ac6::vk {
namespace {

constexpr uint32_t kEdramTiles = 2048;  // bloques de 80x16 muestras de 32 bits
constexpr uint32_t kFrameSlots = 3;
constexpr uint32_t kMaxImages = 512;
constexpr size_t kMaxQueue = 200000;
constexpr uint32_t kMaxClearRects = 8;

// ---------------------------------------------------------------------------------------------
// Registros de la cola

struct SurfKey {
  uint32_t base = 0, pitch = 0, height = 0, samples = 0, format = 0;
  bool depth = false;
  auto Tie() const { return std::tie(base, pitch, height, samples, format, depth); }
  bool operator<(const SurfKey& o) const { return Tie() < o.Tie(); }
  bool operator==(const SurfKey& o) const { return Tie() == o.Tie(); }
};

enum class CmdType : uint8_t { kBind, kClear, kResolve, kFrame };

struct Cmd {
  CmdType type;
  uint8_t mask = 0;  // bit r: RT r enlazado (0-3); bit 4: profundidad enlazada
  SurfKey keys[5];
  uint32_t flags = 0, color = 0, stencil = 0, rect_count = 0;
  float z = 0.0f;
  int32_t rects[kMaxClearRects][4] = {};  // D3DRECT del juego: x1, y1, x2, y2
};

static_assert(std::is_trivially_copyable_v<Cmd>);

// Formato de captura (.ac6vk): cabecera, memoria física (si la hay) y los Cmd tal cual.
struct CaptureHeader {
  char magic[8] = {'A', 'C', '6', 'V', 'K', 'C', 'A', 'P'};
  uint32_t version = 1;
  uint32_t cmd_size = sizeof(Cmd);
  uint32_t frames = 0;
  uint32_t has_memory = 0;
  uint64_t memory_size = 0;
  uint64_t cmd_count = 0;
  double scale = 1.0;  // ac6_vk_scale al capturar (informativo)
};
constexpr uint64_t kPhysicalMemorySize = 512ull * 1024 * 1024;

std::string Describe(const SurfKey& k) {
  return fmt::format("{} b{} p{} h{} {}x f{}", k.depth ? "Z" : "C", k.base, k.pitch, k.height,
                     1u << k.samples, k.format);
}

uint32_t U32(const uint8_t* base, uint32_t a) {
  return rex::memory::load_and_swap<uint32_t>(base + a);
}

SurfKey ReadKey(uint32_t object, bool depth, const uint8_t* base) {
  const uint32_t info = U32(base, object + native::kSurfaceInfo);
  const uint32_t edram = U32(base, object + native::kSurfaceEdramInfo);
  SurfKey k;
  k.base = edram & 0xFFF;
  k.format = depth ? (edram >> 16) & 1 : (edram >> 16) & 0xF;
  k.pitch = info & 0x3FFF;
  k.samples = (info >> 16) & 3;
  // D3DSurface +0x24: alto - 1 en los bits 3-15 (ver ac6_native_surfaces.cpp).
  k.height = ((U32(base, object + 0x24) >> 3) & 0x1FFF) + 1;
  k.depth = depth;
  return k;
}

// Superficies enlazadas en el dispositivo del juego.
void ReadBound(uint32_t device, const uint8_t* base, Cmd& c) {
  for (uint32_t r = 0; r < 4; ++r)
    if (const uint32_t rt = U32(base, device + native::kDevRenderTargets + 4 * r)) {
      c.mask |= 1u << r;
      c.keys[r] = ReadKey(rt, false, base);
    }
  if (const uint32_t ds = U32(base, device + native::kDevDepthStencil)) {
    c.mask |= 1u << 4;
    c.keys[4] = ReadKey(ds, true, base);
  }
}

// ---------------------------------------------------------------------------------------------
// Estado compartido con el hilo del juego

std::mutex g_queue_mutex;
std::condition_variable g_queue_cv;
std::vector<Cmd> g_queue;
bool g_stop = false;
std::atomic<bool> g_active{false};
std::atomic<uint64_t> g_draws{0}, g_dropped{0};
// Último enlace encolado (para no encolar uno por draw).
Cmd g_last_bind{CmdType::kBind};
bool g_have_last_bind = false;

// Captura (hilo del juego y de la frontera de cuadro; protegida por g_queue_mutex).
struct CaptureState {
  std::string path;
  uint64_t frame = 0;
  uint32_t frames = 0, wanted = 0;
  bool on = false, done = false;
  std::chrono::steady_clock::time_point start_time;
  std::vector<Cmd> cmds;
  std::vector<uint8_t> memory;
};
CaptureState g_cap;
rex::memory::Memory* g_memory = nullptr;
std::thread g_cap_writer;

void Push(const Cmd& c) {
  {
    std::lock_guard lock(g_queue_mutex);
    if (g_cap.on) g_cap.cmds.push_back(c);
    if (g_queue.size() >= kMaxQueue) {
      g_dropped.fetch_add(1, std::memory_order_relaxed);
      return;
    }
    g_queue.push_back(c);
  }
  if (c.type == CmdType::kFrame) g_queue_cv.notify_one();
}

// ---------------------------------------------------------------------------------------------
// Lado plume (solo el hilo de grabación, salvo Initialize y Shutdown)

struct Image {
  SurfKey key;
  uint32_t index = 0;
  std::unique_ptr<plume::RenderTexture> texture;
  std::unique_ptr<plume::RenderFramebuffer> framebuffer;  // solo esta superficie (borrados)
  plume::RenderTextureLayout layout = plume::RenderTextureLayout::UNKNOWN;
  plume::RenderFormat format = plume::RenderFormat::UNKNOWN;
  uint32_t width = 0, height = 0;
  uint32_t tiles = 0;          // bloques de EDRAM que ocupa
  bool pending_clear = false;  // borrada y aún sin dibujar
};

struct FrameSlot {
  std::unique_ptr<plume::RenderCommandList> list;
  std::unique_ptr<plume::RenderCommandFence> fence;
  std::unique_ptr<plume::RenderQueryPool> queries;
  bool submitted = false;
};

struct Renderer {
  std::unique_ptr<plume::RenderInterface> iface;
  std::unique_ptr<plume::RenderDevice> device;
  std::unique_ptr<plume::RenderCommandQueue> queue;
  plume::RenderFormat d24s8 = plume::RenderFormat::D24_UNORM_S8_UINT;
  std::array<FrameSlot, kFrameSlots> slots;
  uint32_t slot = 0;
  bool recording = false;

  std::map<SurfKey, uint32_t> index;
  std::vector<std::unique_ptr<Image>> images;
  std::array<uint32_t, kEdramTiles> owner;
  uint64_t image_bytes = 0;
  bool image_limit_logged = false;

  // Contadores de la ventana de 5 s.
  uint64_t frames = 0, binds = 0, copies = 0, copies_saved = 0, color_clears = 0,
           depth_clears = 0, rect_clears = 0, resolves = 0, resolve_clears = 0;
  double gpu_ms_sum = 0, gpu_ms_max = 0;
  uint64_t gpu_samples = 0;
  bool report = true;  // informe cada 5 s (no en la reproducción)
  std::chrono::steady_clock::time_point last_report = std::chrono::steady_clock::now();

  plume::RenderCommandList& List() { return *slots[slot].list; }
};

Renderer* g_r = nullptr;
std::thread g_thread;

plume::RenderFormat ColorFormat(uint32_t f) {
  using F = plume::RenderFormat;
  switch (f) {
    case 0:  // 8_8_8_8
    case 1:  // 8_8_8_8_GAMMA
      return F::R8G8B8A8_UNORM;
    case 2:   // 2_10_10_10
    case 10:  // 2_10_10_10_AS_10_10_10_10
      return F::R10G10B10A2_UNORM;
    case 3:   // 2_10_10_10_FLOAT
    case 12:  // 2_10_10_10_FLOAT_AS_16_16_16_16
    case 7:   // 16_16_16_16_FLOAT
      return F::R16G16B16A16_FLOAT;
    case 4: return F::R16G16_SNORM;
    case 5: return F::R16G16B16A16_SNORM;
    case 6: return F::R16G16_FLOAT;
    case 14: return F::R32_FLOAT;
    case 15: return F::R32G32_FLOAT;
    default: return F::R8G8B8A8_UNORM;
  }
}

bool Is64bpp(const SurfKey& k) { return !k.depth && (k.format == 5 || k.format == 7 || k.format == 15); }

double Scale() { return std::clamp(REXCVAR_GET(ac6_vk_scale), 0.25, 8.0); }

void Transition(Renderer& r, Image& img, plume::RenderTextureLayout layout) {
  if (img.layout == layout) return;
  plume::RenderTextureBarrier b(img.texture.get(), layout);
  r.List().barriers(plume::RenderBarrierStage::GRAPHICS | plume::RenderBarrierStage::COPY, nullptr,
                    0, &b, 1);
  img.layout = layout;
}

// Imagen de una superficie; la crea la primera vez.
Image* GetImage(Renderer& r, const SurfKey& k) {
  if (r.images.size() >= kMaxImages || !k.pitch || !k.height) {
    if (!r.image_limit_logged) {
      r.image_limit_logged = true;
      REXLOG_WARN("AC6 VK: superficie sin imagen ({}): límite o tamaño nulo", Describe(k));
    }
    return nullptr;
  }
  const double scale = Scale();
  auto img = std::make_unique<Image>();
  img->key = k;
  img->index = uint32_t(r.images.size());
  img->width = std::max(1u, uint32_t(std::lround(k.pitch * scale)));
  img->height = std::max(1u, uint32_t(std::lround(k.height * scale)));
  const uint32_t sx = k.samples >= 2 ? 2 : 1, sy = k.samples >= 1 ? 2 : 1;
  img->tiles = std::min<uint32_t>(((k.pitch * sx * (Is64bpp(k) ? 2 : 1) + 79) / 80) *
                                      ((k.height * sy + 15) / 16),
                                  kEdramTiles);
  const plume::RenderFormat format = k.depth
                                         ? (k.format ? plume::RenderFormat::D32_FLOAT_S8_UINT : r.d24s8)
                                         : ColorFormat(k.format);
  const plume::RenderMultisampling ms(plume::RenderSampleCounts(1u << k.samples));
  img->texture = r.device->createTexture(
      k.depth ? plume::RenderTextureDesc::DepthTarget(img->width, img->height, format, ms)
              : plume::RenderTextureDesc::ColorTarget(img->width, img->height, format, ms));
  if (img->texture) {
    const plume::RenderTexture* tex = img->texture.get();
    img->framebuffer = r.device->createFramebuffer(
        k.depth ? plume::RenderFramebufferDesc(nullptr, 0, tex)
                : plume::RenderFramebufferDesc(&tex, 1));
  }
  if (!img->texture || !img->framebuffer) {
    REXLOG_ERROR("AC6 VK: no se pudo crear la imagen de {} ({}x{})", Describe(k), img->width,
                 img->height);
    r.index.emplace(k, ~0u);  // no volver a intentarlo
    return nullptr;
  }
  img->texture->setName(Describe(k));
  img->format = format;
  const uint64_t bytes = uint64_t(img->width) * img->height * (1u << k.samples) *
                         plume::RenderFormatSize(format);
  r.image_bytes += bytes;
  REXLOG_INFO("AC6 VK: imagen {} -> {}x{} formato {} ({} KB)", Describe(k), img->width,
              img->height, int(format), bytes / 1024);
  r.index.emplace(k, img->index);
  r.images.push_back(std::move(img));
  return r.images.back().get();
}

Image* Lookup(Renderer& r, const SurfKey& k) {
  auto it = r.index.find(k);
  if (it != r.index.end()) return it->second == ~0u ? nullptr : r.images[it->second].get();
  return GetImage(r, k);
}

// Dibujo en una superficie: si sus bloques de EDRAM los escribió otra, haría falta traer ese
// contenido (una copia por origen), salvo que se haya borrado antes.
void ModelWrite(Renderer& r, Image& img) {
  std::map<uint32_t, uint32_t> sources;
  for (uint32_t t = 0; t < img.tiles; ++t) {
    uint32_t& o = r.owner[(img.key.base + t) % kEdramTiles];
    if (o != img.index && o != ~0u) ++sources[o];
    o = img.index;
  }
  if (img.pending_clear) r.copies_saved += sources.size();
  else r.copies += sources.size();
  img.pending_clear = false;
}

// Espera a que termine el envío de una ranura y anota su tiempo de GPU.
void Retire(Renderer& r, FrameSlot& s) {
  if (!s.submitted) return;
  r.queue->waitForCommandFence(s.fence.get());  // también la reinicia
  s.queries->queryResults();
  const uint64_t* ts = s.queries->getResults();  // en nanosegundos
  if (ts[1] >= ts[0]) {
    const double ms = double(ts[1] - ts[0]) * 1e-6;
    r.gpu_ms_sum += ms;
    r.gpu_ms_max = std::max(r.gpu_ms_max, ms);
    ++r.gpu_samples;
  }
  s.submitted = false;
}

void WaitIdle(Renderer& r) {
  for (FrameSlot& s : r.slots) Retire(r, s);
}

void BeginFrame(Renderer& r) {
  FrameSlot& s = r.slots[r.slot];
  Retire(r, s);
  s.list->begin();
  s.list->resetQueryPool(s.queries.get(), 0, 2);
  s.list->writeTimestamp(s.queries.get(), 0);
  r.recording = true;
}

void EndFrame(Renderer& r) {
  FrameSlot& s = r.slots[r.slot];
  s.list->setFramebuffer(nullptr);
  s.list->writeTimestamp(s.queries.get(), 1);
  s.list->end();
  const plume::RenderCommandList* lists[] = {s.list.get()};
  r.queue->executeCommandLists(lists, 1, nullptr, 0, nullptr, 0, s.fence.get());
  s.submitted = true;
  r.recording = false;
  r.slot = (r.slot + 1) % kFrameSlots;
  ++r.frames;
}

void ClearImage(Renderer& r, Image& img, const Cmd& c, bool clear_depth, bool clear_stencil) {
  // Rectángulos del juego (en píxeles de la superficie) a la escala de la imagen.
  std::array<plume::RenderRect, kMaxClearRects> rects;
  uint32_t n = 0;
  const double scale = Scale();
  auto sx = [&](int32_t v) {
    return std::clamp<int32_t>(int32_t(std::lround(v * scale)), 0, int32_t(img.width));
  };
  auto sy = [&](int32_t v) {
    return std::clamp<int32_t>(int32_t(std::lround(v * scale)), 0, int32_t(img.height));
  };
  for (uint32_t i = 0; i < c.rect_count && i < kMaxClearRects; ++i) {
    const plume::RenderRect rc(sx(c.rects[i][0]), sy(c.rects[i][1]), sx(c.rects[i][2]),
                               sy(c.rects[i][3]));
    if (rc.right > rc.left && rc.bottom > rc.top) rects[n++] = rc;
  }
  if (c.rect_count && !n) return;  // todos los rectángulos vacíos
  plume::RenderCommandList& list = r.List();
  Transition(r, img, img.key.depth ? plume::RenderTextureLayout::DEPTH_WRITE
                                   : plume::RenderTextureLayout::COLOR_WRITE);
  list.setFramebuffer(img.framebuffer.get());
  if (img.key.depth) {
    list.clearDepthStencil(clear_depth, clear_stencil, std::clamp(c.z, 0.0f, 1.0f),
                           c.stencil & 0xFF, n ? rects.data() : nullptr, n);
    ++r.depth_clears;
  } else {
    const plume::RenderColor v(float((c.color >> 16) & 0xFF) / 255.0f,
                               float((c.color >> 8) & 0xFF) / 255.0f,
                               float(c.color & 0xFF) / 255.0f, float(c.color >> 24) / 255.0f);
    list.clearColor(0, v, n ? rects.data() : nullptr, n);
    ++r.color_clears;
  }
  if (c.rect_count) ++r.rect_clears;
  else img.pending_clear = true;  // un borrado parcial no evita traer el resto
}

void Process(Renderer& r, const Cmd& c) {
  if (c.type == CmdType::kFrame) {
    if (!r.recording) BeginFrame(r);  // también los cuadros sin órdenes cuentan
    EndFrame(r);
    return;
  }
  if (!r.recording) BeginFrame(r);
  switch (c.type) {
    case CmdType::kBind:
      ++r.binds;
      for (uint32_t i = 0; i < 5; ++i)
        if ((c.mask >> i) & 1)
          if (Image* img = Lookup(r, c.keys[i])) ModelWrite(r, *img);
      break;
    case CmdType::kClear: {
      for (uint32_t i = 0; i < 4; ++i)
        if (((c.mask >> i) & 1) && ((c.flags >> i) & 1))
          if (Image* img = Lookup(r, c.keys[i])) ClearImage(r, *img, c, false, false);
      const bool depth = c.flags & 0x10, stencil = c.flags & 0x20;
      if ((depth || stencil) && (c.mask & 0x10))
        if (Image* img = Lookup(r, c.keys[4])) ClearImage(r, *img, c, depth, stencil);
      break;
    }
    case CmdType::kResolve:
      ++r.resolves;
      if (c.flags & 0x300) {
        ++r.resolve_clears;
        if ((c.flags & 0x100) && (c.mask & 1))
          if (Image* img = Lookup(r, c.keys[0])) img->pending_clear = true;
        if ((c.flags & 0x200) && (c.mask & 0x10))
          if (Image* img = Lookup(r, c.keys[4])) img->pending_clear = true;
      }
      break;
    default:
      break;
  }
}

void MaybeReport(Renderer& r) {
  if (!r.report) return;
  const auto now = std::chrono::steady_clock::now();
  const double secs = std::chrono::duration<double>(now - r.last_report).count();
  if (secs < 5.0) return;
  r.last_report = now;
  const double f = std::max<double>(1, double(r.frames));
  REXLOG_WARN(
      "AC6 VK sombra: {:.1f} cuadros/s; {} imágenes ({:.1f} MB); por cuadro: {:.0f} draws, {:.1f} "
      "enlaces, {:.1f} borrados de color, {:.1f} de Z/stencil ({:.1f} por rectángulos), {:.1f} "
      "resolves ({:.1f} con borrado), {:.1f} copias entre superficies, {:.1f} ahorradas por un "
      "borrado; GPU {:.3f} ms de media, {:.3f} máx; {} registros descartados",
      r.frames / secs, r.images.size(), double(r.image_bytes) / (1024.0 * 1024.0),
      double(g_draws.exchange(0)) / f, r.binds / f, r.color_clears / f, r.depth_clears / f,
      r.rect_clears / f, r.resolves / f, r.resolve_clears / f, r.copies / f, r.copies_saved / f,
      r.gpu_samples ? r.gpu_ms_sum / double(r.gpu_samples) : 0.0, r.gpu_ms_max,
      g_dropped.load());
  r.frames = r.binds = r.copies = r.copies_saved = r.color_clears = r.depth_clears =
      r.rect_clears = r.resolves = r.resolve_clears = r.gpu_samples = 0;
  r.gpu_ms_sum = r.gpu_ms_max = 0;
}

void ThreadMain() {
  std::vector<Cmd> local;
  for (;;) {
    {
      std::unique_lock lock(g_queue_mutex);
      g_queue_cv.wait_for(lock, std::chrono::milliseconds(100),
                          [] { return g_stop || !g_queue.empty(); });
      if (g_stop) return;
      local.swap(g_queue);
    }
    for (const Cmd& c : local) Process(*g_r, c);
    local.clear();
    MaybeReport(*g_r);
  }
}

void Destroy(Renderer& r) {
  if (r.queue) WaitIdle(r);
  r.images.clear();
  for (FrameSlot& s : r.slots) s = FrameSlot{};
  r.queue.reset();
  r.device.reset();
  r.iface.reset();
}

// ---------------------------------------------------------------------------------------------
// Paso 4: captura

void WriteCapture(std::string path, std::vector<Cmd> cmds, std::vector<uint8_t> memory,
                  uint32_t frames) {
  CaptureHeader h;
  h.frames = frames;
  h.has_memory = memory.empty() ? 0 : 1;
  h.memory_size = memory.size();
  h.cmd_count = cmds.size();
  h.scale = Scale();
  std::error_code ec;
  const std::filesystem::path fs_path = std::filesystem::u8path(path);
  if (fs_path.has_parent_path()) std::filesystem::create_directories(fs_path.parent_path(), ec);
  FILE* f = _wfopen(fs_path.c_str(), L"wb");
  bool ok = f != nullptr;
  if (ok) {
    ok = std::fwrite(&h, sizeof(h), 1, f) == 1;
    if (ok && !memory.empty()) ok = std::fwrite(memory.data(), memory.size(), 1, f) == 1;
    if (ok && !cmds.empty()) ok = std::fwrite(cmds.data(), sizeof(Cmd), cmds.size(), f) == cmds.size();
    ok = (std::fclose(f) == 0) && ok;
  }
  if (ok)
    REXLOG_WARN("AC6 VK: captura escrita en {} ({} cuadros, {} registros, memoria {})", path,
                frames, cmds.size(), memory.empty() ? "no" : "sí");
  else
    REXLOG_ERROR("AC6 VK: no se pudo escribir la captura en {}", path);
}

// Tras encolar el fin de cuadro: empieza o termina la captura en la frontera de cuadro, para que
// la captura tenga cuadros completos.
void CaptureOnFrame() {
  std::lock_guard lock(g_queue_mutex);
  if (g_cap.path.empty() || g_cap.done) return;
  if (g_cap.on) {
    if (++g_cap.frames < g_cap.wanted) return;
    g_cap.on = false;
    g_cap.done = true;
    g_cap_writer = std::thread(WriteCapture, g_cap.path, std::move(g_cap.cmds),
                               std::move(g_cap.memory), g_cap.frames);
    return;
  }
  ++g_cap.frame;
  const double secs =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - g_cap.start_time).count();
  if (secs < REXCVAR_GET(ac6_vk_capture_start)) return;
  // La memoria ya está reservada y tocada (Initialize): la copia es solo el memcpy.
  if (g_cap.memory.size() == kPhysicalMemorySize)
    std::memcpy(g_cap.memory.data(), g_memory->physical_membase(), kPhysicalMemorySize);
  g_cap.on = true;
  REXLOG_WARN("AC6 VK: captura empezada a los {:.1f} s (cuadro {}; {} cuadros)", secs, g_cap.frame,
              g_cap.wanted);
}

// ---------------------------------------------------------------------------------------------
// Paso 4: reproducción

// Huella (FNV-1a de 64 bits) del contenido de una imagen de color; la de profundidad aún no.
std::optional<uint64_t> HashImage(Renderer& r, Image& img) {
  if (img.key.depth) return std::nullopt;
  const uint64_t size = uint64_t(img.width) * img.height * plume::RenderFormatSize(img.format);
  auto buffer = r.device->createBuffer(plume::RenderBufferDesc::ReadbackBuffer(size));
  if (!buffer) return std::nullopt;
  FrameSlot& s = r.slots[r.slot];
  Retire(r, s);
  s.list->begin();
  std::unique_ptr<plume::RenderTexture> resolved;
  const plume::RenderTexture* src = img.texture.get();
  if (img.key.samples) {
    resolved = r.device->createTexture(
        plume::RenderTextureDesc::ColorTarget(img.width, img.height, img.format));
    if (!resolved) {
      s.list->end();
      return std::nullopt;
    }
    Transition(r, img, plume::RenderTextureLayout::RESOLVE_SOURCE);
    plume::RenderTextureBarrier b(resolved.get(), plume::RenderTextureLayout::RESOLVE_DEST);
    s.list->barriers(plume::RenderBarrierStage::COPY, nullptr, 0, &b, 1);
    s.list->resolveTexture(resolved.get(), img.texture.get());
    b = plume::RenderTextureBarrier(resolved.get(), plume::RenderTextureLayout::COPY_SOURCE);
    s.list->barriers(plume::RenderBarrierStage::COPY, nullptr, 0, &b, 1);
    src = resolved.get();
  } else {
    Transition(r, img, plume::RenderTextureLayout::COPY_SOURCE);
  }
  s.list->copyTextureRegion(plume::RenderTextureCopyLocation::PlacedFootprint(
                                buffer.get(), img.format, img.width, img.height, 1, img.width),
                            plume::RenderTextureCopyLocation::Subresource(src));
  s.list->end();
  const plume::RenderCommandList* lists[] = {s.list.get()};
  r.queue->executeCommandLists(lists, 1, nullptr, 0, nullptr, 0, s.fence.get());
  r.queue->waitForCommandFence(s.fence.get());
  const auto* data = static_cast<const uint8_t*>(buffer->map());
  if (!data) return std::nullopt;
  uint64_t hash = 1469598103934665603ull;
  for (uint64_t i = 0; i < size; ++i) hash = (hash ^ data[i]) * 1099511628211ull;
  buffer->unmap();
  return hash;
}

std::unique_ptr<Renderer> CreateRenderer();

bool RunReplay(const std::string& path, rex::memory::Memory* memory) {
  const std::filesystem::path fs_path = std::filesystem::u8path(path);
  FILE* f = _wfopen(fs_path.c_str(), L"rb");
  if (!f) {
    REXLOG_ERROR("AC6 VK reproducción: no se pudo abrir {}", path);
    return false;
  }
  CaptureHeader h, expected;
  bool ok = std::fread(&h, sizeof(h), 1, f) == 1 &&
            std::memcmp(h.magic, expected.magic, sizeof(h.magic)) == 0 &&
            h.version == expected.version && h.cmd_size == sizeof(Cmd);
  if (!ok) {
    std::fclose(f);
    REXLOG_ERROR("AC6 VK reproducción: {} no es una captura de esta versión", path);
    return false;
  }
  bool memory_loaded = false;
  if (h.has_memory) {
    if (memory && memory->physical_membase() && h.memory_size == kPhysicalMemorySize) {
      memory_loaded = std::fread(memory->physical_membase(), h.memory_size, 1, f) == 1;
    } else {
      _fseeki64(f, int64_t(h.memory_size), SEEK_CUR);
    }
  }
  std::vector<Cmd> cmds(h.cmd_count);
  ok = cmds.empty() || std::fread(cmds.data(), sizeof(Cmd), cmds.size(), f) == cmds.size();
  std::fclose(f);
  if (!ok) {
    REXLOG_ERROR("AC6 VK reproducción: {} está incompleta", path);
    return false;
  }

  auto r = CreateRenderer();
  if (!r) return false;
  r->report = false;
  const int32_t loops = std::max(1, REXCVAR_GET(ac6_vk_replay_loops));
  const auto t0 = std::chrono::steady_clock::now();
  for (int32_t l = 0; l < loops; ++l)
    for (const Cmd& c : cmds) Process(*r, c);
  if (r->recording) EndFrame(*r);
  WaitIdle(*r);
  const double wall_ms =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();

  const double frames = std::max<double>(1, double(r->frames));
  std::string report = fmt::format(
      "Reproducción de {}\n"
      "Captura: {} cuadros, {} registros, memoria {} ({}), escala {:.2f} (ahora {:.2f})\n"
      "Reproducido {} vez/veces: {} cuadros en {:.1f} ms ({:.3f} ms de CPU por cuadro); "
      "GPU {:.3f} ms de media, {:.3f} máx\n"
      "Por cuadro: {:.1f} enlaces, {:.1f} borrados de color, {:.1f} de Z/stencil ({:.1f} por "
      "rectángulos), {:.1f} resolves ({:.1f} con borrado), {:.1f} copias, {:.1f} ahorradas\n"
      "Imágenes: {} ({:.1f} MB)\n",
      path, h.frames, h.cmd_count, h.has_memory ? "sí" : "no",
      memory_loaded ? "cargada" : "no cargada", h.scale, Scale(), loops, r->frames, wall_ms,
      wall_ms / frames, r->gpu_samples ? r->gpu_ms_sum / double(r->gpu_samples) : 0.0,
      r->gpu_ms_max, r->binds / frames, r->color_clears / frames, r->depth_clears / frames,
      r->rect_clears / frames, r->resolves / frames, r->resolve_clears / frames, r->copies / frames,
      r->copies_saved / frames, r->images.size(), double(r->image_bytes) / (1024.0 * 1024.0));
  for (auto& img : r->images) {
    const auto hash = HashImage(*r, *img);
    report += fmt::format("{:<28} {:>5}x{:<5} {}\n", Describe(img->key), img->width, img->height,
                          hash ? fmt::format("{:016X}", *hash) : std::string("(sin huella)"));
  }
  Destroy(*r);

  const std::string out_path = path + ".informe.txt";
  if (FILE* o = _wfopen(std::filesystem::u8path(out_path).c_str(), L"wb")) {
    std::fwrite(report.data(), 1, report.size(), o);
    std::fclose(o);
  }
  REXLOG_WARN("AC6 VK reproducción: {} cuadros en {:.1f} ms; informe en {}", r->frames, wall_ms,
              out_path);
  return true;
}

std::unique_ptr<Renderer> CreateRenderer() {
  // Dispositivo propio de plume, independiente del backend gráfico del SDK.
  auto r = std::make_unique<Renderer>();
  r->owner.fill(~0u);
  r->iface = plume::CreateVulkanInterface();
  if (r->iface) r->device = r->iface->createDevice();
  if (r->device) r->queue = r->device->createCommandQueue(plume::RenderCommandListType::DIRECT);
  if (!r->queue) {
    REXLOG_ERROR("AC6 VK: plume no pudo crear el dispositivo del renderer propio");
    Destroy(*r);
    return nullptr;
  }
  for (FrameSlot& s : r->slots) {
    s.list = r->queue->createCommandList();
    s.fence = r->device->createCommandFence();
    s.queries = r->device->createQueryPool(2);
    if (!s.list || !s.fence || !s.queries) {
      REXLOG_ERROR("AC6 VK: no se pudieron crear los recursos del renderer");
      Destroy(*r);
      return nullptr;
    }
  }
  // D24S8 no es obligatorio en Vulkan (AMD no lo tiene): en ese caso, D32S8.
  if (!r->device->getSampleCountsSupported(plume::RenderFormat::D24_UNORM_S8_UINT))
    r->d24s8 = plume::RenderFormat::D32_FLOAT_S8_UINT;
  return r;
}

}  // namespace

void Initialize(rex::graphics::GraphicsSystem*, rex::memory::Memory* memory) {
  ProbeBase();
  g_memory = memory;
  const std::string replay = REXCVAR_GET(ac6_vk_replay);
  if (!replay.empty()) {
    // El juego aún no ha arrancado: se reproduce la captura y se sale.
    const bool ok = RunReplay(replay, memory);
    rex::ShutdownLogging();
    std::_Exit(ok ? 0 : 1);
  }
  const std::string mode = REXCVAR_GET(ac6_vk_renderer);
  if (mode == "off" || mode.empty()) return;
  if (mode != "sombra") {
    REXLOG_WARN("AC6 VK: modo '{}' aún no existe (solo 'sombra')", mode);
    return;
  }
  auto r = CreateRenderer();
  if (!r) return;
  const auto& d = r->device->getDescription();
  REXLOG_WARN("AC6 VK: renderer propio en modo sombra sobre plume ({}, {} MB)", d.name,
              d.dedicatedVideoMemory / (1024 * 1024));
  {
    std::lock_guard lock(g_queue_mutex);
    g_cap = CaptureState{};
    g_cap.path = REXCVAR_GET(ac6_vk_capture);
    g_cap.wanted = uint32_t(std::max(1, REXCVAR_GET(ac6_vk_capture_frames)));
    g_cap.start_time = std::chrono::steady_clock::now();
    if (!g_cap.path.empty()) {
      g_cap.cmds.reserve(65536);
      if (REXCVAR_GET(ac6_vk_capture_memory) && memory && memory->physical_membase())
        g_cap.memory.assign(kPhysicalMemorySize, 0);  // reservada y tocada ya, sin tirón después
    }
  }
  g_r = r.release();
  g_stop = false;
  g_thread = std::thread(ThreadMain);
  g_active.store(true, std::memory_order_release);
}

void Shutdown() {
  if (!g_active.exchange(false)) return;
  {
    std::lock_guard lock(g_queue_mutex);
    g_stop = true;
  }
  g_queue_cv.notify_one();
  if (g_thread.joinable()) g_thread.join();
  if (g_cap_writer.joinable()) g_cap_writer.join();
  if (g_r->recording) g_r->List().end();
  Destroy(*g_r);
  delete g_r;
  g_r = nullptr;
}

bool Active() { return g_active.load(std::memory_order_acquire); }

void OnDraw(uint32_t device, const uint8_t* base) {
  if (!Active() || !device) return;
  g_draws.fetch_add(1, std::memory_order_relaxed);
  Cmd c{CmdType::kBind};
  ReadBound(device, base, c);
  bool same = g_have_last_bind && c.mask == g_last_bind.mask;
  for (uint32_t i = 0; same && i < 5; ++i)
    if ((c.mask >> i) & 1) same = c.keys[i] == g_last_bind.keys[i];
  if (same) return;
  g_last_bind = c;
  g_have_last_bind = true;
  Push(c);
}

void OnClear(uint32_t device, uint32_t rect_count, uint32_t rects, uint32_t flags, uint32_t color,
             float z, uint32_t stencil, const uint8_t* base) {
  if (!Active() || !device) return;
  Cmd c{CmdType::kClear};
  ReadBound(device, base, c);
  c.rect_count = rects ? std::min(rect_count, kMaxClearRects) : 0;
  for (uint32_t i = 0; i < c.rect_count; ++i)
    for (uint32_t j = 0; j < 4; ++j) c.rects[i][j] = int32_t(U32(base, rects + 16 * i + 4 * j));
  c.flags = flags;
  c.color = color;
  c.z = z;
  c.stencil = stencil;
  Push(c);
  g_have_last_bind = false;  // tras el borrado, el siguiente draw vuelve a contar como enlace
}

void OnResolve(uint32_t device, uint32_t flags, uint32_t, const uint8_t* base) {
  if (!Active() || !device) return;
  Cmd c{CmdType::kResolve};
  ReadBound(device, base, c);
  c.flags = flags;
  Push(c);
  g_have_last_bind = false;
}

void OnFrameEnd() {
  if (!Active()) return;
  Push(Cmd{CmdType::kFrame});
  CaptureOnFrame();
}

}  // namespace ac6::vk
