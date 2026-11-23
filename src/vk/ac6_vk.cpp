// AC6 Vulkan, hito V1: esqueleto del renderer propio (ver ac6_vk.h y documentos/PLAN-VULKAN.md).
//
// Hilo del juego -> cola de registros -> hilo de grabación. En modo «sombra» el hilo de grabación
// mantiene una VkImage por superficie del juego (clave de D3DSurface: base de EDRAM, pitch, alto,
// muestras, formato y color/Z), ejecuta los borrados del juego sobre ellas con el valor que el
// juego pasa a D3DDevice_Clear y envía un búfer de órdenes por cuadro con dos marcas de tiempo.
// También lleva el modelo de copias entre superficies (mismo criterio que
// ac6_native_surfaces.cpp): cuántas harían falta y cuántas se ahorran por un borrado.

#include "ac6_vk.h"

#include "../ac6_native_state.h"

#include <rex/cvar.h>
#include <rex/graphics/graphics_system.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ui/vulkan/device.h>
#include <rex/ui/vulkan/instance.h>
#include <rex/ui/vulkan/mem_alloc.h>
#include <rex/ui/vulkan/provider.h>

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>
#include <tuple>
#include <vector>

REXCVAR_DEFINE_STRING(ac6_vk_renderer, "off", "AC6/Vulkan",
                      "Renderer Vulkan propio: off | sombra (V1: superficies y borrados reales en "
                      "una cola aparte, sin presentar)");
REXCVAR_DEFINE_DOUBLE(ac6_vk_scale, 1.0, "AC6/Vulkan",
                      "Escala de las superficies del renderer propio (1.5 = 1080p nativo)");

namespace ac6::vk {
namespace {

using rex::ui::vulkan::VulkanDevice;

constexpr uint32_t kEdramTiles = 2048;  // bloques de 80x16 muestras de 32 bits
constexpr uint32_t kFrameSlots = 3;
constexpr uint32_t kMaxImages = 512;
constexpr size_t kMaxQueue = 200000;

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
};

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

void Push(const Cmd& c) {
  {
    std::lock_guard lock(g_queue_mutex);
    if (g_queue.size() >= kMaxQueue) {
      g_dropped.fetch_add(1, std::memory_order_relaxed);
      return;
    }
    g_queue.push_back(c);
  }
  if (c.type == CmdType::kFrame) g_queue_cv.notify_one();
}

// ---------------------------------------------------------------------------------------------
// Lado Vulkan (solo el hilo de grabación, salvo Initialize y Shutdown)

struct DeviceFns {
  PFN_vkCmdClearDepthStencilImage vkCmdClearDepthStencilImage = nullptr;
  PFN_vkCmdWriteTimestamp vkCmdWriteTimestamp = nullptr;
  PFN_vkGetQueryPoolResults vkGetQueryPoolResults = nullptr;
  PFN_vkCmdCopyImage vkCmdCopyImage = nullptr;
};

struct Image {
  SurfKey key;
  VkImage image = VK_NULL_HANDLE;
  VmaAllocation allocation = nullptr;
  VkFormat format = VK_FORMAT_UNDEFINED;
  VkExtent2D extent{};
  uint32_t tiles = 0;          // bloques de EDRAM que ocupa
  bool pending_clear = false;  // borrada y aún sin dibujar
};

struct FrameSlot {
  VkCommandPool pool = VK_NULL_HANDLE;
  VkCommandBuffer cmd = VK_NULL_HANDLE;
  VkFence fence = VK_NULL_HANDLE;
  VkQueryPool queries = VK_NULL_HANDLE;
  bool submitted = false;
};

struct Renderer {
  const VulkanDevice* vdev = nullptr;
  VkDevice device = VK_NULL_HANDLE;
  DeviceFns fns;
  VmaAllocator vma = nullptr;
  uint32_t queue_family = 0;
  float timestamp_period_ns = 1.0f;
  VkFormat d24s8 = VK_FORMAT_D24_UNORM_S8_UINT;
  std::array<FrameSlot, kFrameSlots> slots;
  uint32_t slot = 0;
  bool recording = false;

  std::map<SurfKey, uint32_t> index;
  std::vector<Image> images;
  std::array<uint32_t, kEdramTiles> owner;
  uint64_t image_bytes = 0;
  bool image_limit_logged = false;

  // Contadores de la ventana de 5 s.
  uint64_t frames = 0, binds = 0, copies = 0, copies_saved = 0, color_clears = 0,
           depth_clears = 0, rect_clears = 0, resolves = 0, resolve_clears = 0;
  double gpu_ms_sum = 0, gpu_ms_max = 0;
  uint64_t gpu_samples = 0;
  std::chrono::steady_clock::time_point last_report = std::chrono::steady_clock::now();
};

Renderer* g_r = nullptr;
std::thread g_thread;

VkFormat ColorFormat(uint32_t f) {
  switch (f) {
    case 0:  // 8_8_8_8
    case 1:  // 8_8_8_8_GAMMA
      return VK_FORMAT_R8G8B8A8_UNORM;
    case 2:   // 2_10_10_10
    case 10:  // 2_10_10_10_AS_10_10_10_10
      return VK_FORMAT_A2B10G10R10_UNORM_PACK32;
    case 3:   // 2_10_10_10_FLOAT
    case 12:  // 2_10_10_10_FLOAT_AS_16_16_16_16
    case 7:   // 16_16_16_16_FLOAT
      return VK_FORMAT_R16G16B16A16_SFLOAT;
    case 4: return VK_FORMAT_R16G16_SNORM;
    case 5: return VK_FORMAT_R16G16B16A16_SNORM;
    case 6: return VK_FORMAT_R16G16_SFLOAT;
    case 14: return VK_FORMAT_R32_SFLOAT;
    case 15: return VK_FORMAT_R32G32_SFLOAT;
    default: return VK_FORMAT_R8G8B8A8_UNORM;
  }
}

bool Is64bpp(const SurfKey& k) { return !k.depth && (k.format == 5 || k.format == 7 || k.format == 15); }

void Barrier(Renderer& r, VkImage image, VkImageAspectFlags aspect, VkImageLayout from,
             VkImageLayout to) {
  VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
  b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT;
  b.oldLayout = from;
  b.newLayout = to;
  b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.image = image;
  b.subresourceRange = {aspect, 0, 1, 0, 1};
  r.vdev->functions().vkCmdPipelineBarrier(r.slots[r.slot].cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                           VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0,
                                           nullptr, 1, &b);
}

// Imagen de una superficie; la crea en la primera vez (en TRANSFER_DST_OPTIMAL).
Image* GetImage(Renderer& r, const SurfKey& k) {
  auto it = r.index.find(k);
  if (it != r.index.end()) return &r.images[it->second];
  if (r.images.size() >= kMaxImages || !k.pitch || !k.height) {
    if (!r.image_limit_logged) {
      r.image_limit_logged = true;
      REXLOG_WARN("AC6 VK: superficie sin imagen ({}): límite o tamaño nulo", Describe(k));
    }
    return nullptr;
  }
  const double scale = std::clamp(REXCVAR_GET(ac6_vk_scale), 0.25, 8.0);
  Image img;
  img.key = k;
  img.format = k.depth ? (k.format ? VK_FORMAT_D32_SFLOAT_S8_UINT : r.d24s8) : ColorFormat(k.format);
  img.extent = {std::max(1u, uint32_t(std::lround(k.pitch * scale))),
                std::max(1u, uint32_t(std::lround(k.height * scale)))};
  const uint32_t sx = k.samples >= 2 ? 2 : 1, sy = k.samples >= 1 ? 2 : 1;
  img.tiles = std::min<uint32_t>(((k.pitch * sx * (Is64bpp(k) ? 2 : 1) + 79) / 80) *
                                     ((k.height * sy + 15) / 16),
                                 kEdramTiles);
  VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  ci.imageType = VK_IMAGE_TYPE_2D;
  ci.format = img.format;
  ci.extent = {img.extent.width, img.extent.height, 1};
  ci.mipLevels = 1;
  ci.arrayLayers = 1;
  ci.samples = VkSampleCountFlagBits(1u << k.samples);
  ci.tiling = VK_IMAGE_TILING_OPTIMAL;
  ci.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
             VK_IMAGE_USAGE_SAMPLED_BIT |
             (k.depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT
                      : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
  ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  VmaAllocationCreateInfo ai{};
  ai.usage = VMA_MEMORY_USAGE_GPU_ONLY;
  VmaAllocationInfo info{};
  if (vmaCreateImage(r.vma, &ci, &ai, &img.image, &img.allocation, &info) != VK_SUCCESS) {
    REXLOG_ERROR("AC6 VK: no se pudo crear la imagen de {} ({}x{})", Describe(k),
                 img.extent.width, img.extent.height);
    r.index.emplace(k, ~0u);  // no volver a intentarlo
    return nullptr;
  }
  r.image_bytes += info.size;
  Barrier(r, img.image,
          k.depth ? VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT
                  : VK_IMAGE_ASPECT_COLOR_BIT,
          VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
  REXLOG_INFO("AC6 VK: imagen {} -> {}x{} formato {} ({} KB)", Describe(k), img.extent.width,
              img.extent.height, int(img.format), info.size / 1024);
  r.index.emplace(k, uint32_t(r.images.size()));
  r.images.push_back(img);
  return &r.images.back();
}

Image* Lookup(Renderer& r, const SurfKey& k) {
  auto it = r.index.find(k);
  if (it != r.index.end()) return it->second == ~0u ? nullptr : &r.images[it->second];
  return GetImage(r, k);
}

uint32_t IndexOf(Renderer& r, const Image* img) { return uint32_t(img - r.images.data()); }

// Dibujo en una superficie: si sus bloques de EDRAM los escribió otra, haría falta traer ese
// contenido (una copia por origen), salvo que se haya borrado antes.
void ModelWrite(Renderer& r, Image& img) {
  const uint32_t i = IndexOf(r, &img);
  std::map<uint32_t, uint32_t> sources;
  for (uint32_t t = 0; t < img.tiles; ++t) {
    uint32_t& o = r.owner[(img.key.base + t) % kEdramTiles];
    if (o != i && o != ~0u) ++sources[o];
    o = i;
  }
  if (img.pending_clear) r.copies_saved += sources.size();
  else r.copies += sources.size();
  img.pending_clear = false;
}

void BeginFrame(Renderer& r) {
  FrameSlot& s = r.slots[r.slot];
  const auto& f = r.vdev->functions();
  if (s.submitted) {
    f.vkWaitForFences(r.device, 1, &s.fence, VK_TRUE, UINT64_MAX);
    uint64_t ts[2] = {};
    if (r.fns.vkGetQueryPoolResults(r.device, s.queries, 0, 2, sizeof(ts), ts, sizeof(uint64_t),
                                    VK_QUERY_RESULT_64_BIT) == VK_SUCCESS &&
        ts[1] >= ts[0]) {
      const double ms = double(ts[1] - ts[0]) * r.timestamp_period_ns * 1e-6;
      r.gpu_ms_sum += ms;
      r.gpu_ms_max = std::max(r.gpu_ms_max, ms);
      ++r.gpu_samples;
    }
    s.submitted = false;
  }
  f.vkResetFences(r.device, 1, &s.fence);
  f.vkResetCommandPool(r.device, s.pool, 0);
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  f.vkBeginCommandBuffer(s.cmd, &bi);
  f.vkCmdResetQueryPool(s.cmd, s.queries, 0, 2);
  r.fns.vkCmdWriteTimestamp(s.cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, s.queries, 0);
  r.recording = true;
}

void EndFrame(Renderer& r) {
  FrameSlot& s = r.slots[r.slot];
  const auto& f = r.vdev->functions();
  r.fns.vkCmdWriteTimestamp(s.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, s.queries, 1);
  f.vkEndCommandBuffer(s.cmd);
  VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.commandBufferCount = 1;
  si.pCommandBuffers = &s.cmd;
  {
    auto queue = r.vdev->AcquireQueue(r.queue_family, 0);
    if (f.vkQueueSubmit(queue.queue(), 1, &si, s.fence) == VK_SUCCESS) s.submitted = true;
    else REXLOG_ERROR("AC6 VK: vkQueueSubmit falló");
  }
  r.recording = false;
  r.slot = (r.slot + 1) % kFrameSlots;
  ++r.frames;
}

void ClearImage(Renderer& r, Image& img, const Cmd& c, VkImageAspectFlags aspect) {
  VkCommandBuffer cmd = r.slots[r.slot].cmd;
  if (img.key.depth) {
    VkClearDepthStencilValue v{std::clamp(c.z, 0.0f, 1.0f), c.stencil & 0xFF};
    VkImageSubresourceRange range{aspect, 0, 1, 0, 1};
    r.fns.vkCmdClearDepthStencilImage(cmd, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &v,
                                      1, &range);
    ++r.depth_clears;
  } else {
    VkClearColorValue v{};
    v.float32[0] = float((c.color >> 16) & 0xFF) / 255.0f;
    v.float32[1] = float((c.color >> 8) & 0xFF) / 255.0f;
    v.float32[2] = float(c.color & 0xFF) / 255.0f;
    v.float32[3] = float(c.color >> 24) / 255.0f;
    VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    r.vdev->functions().vkCmdClearColorImage(cmd, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                             &v, 1, &range);
    ++r.color_clears;
  }
  img.pending_clear = true;
}

void Process(Renderer& r, const Cmd& c) {
  if (c.type == CmdType::kFrame) {
    if (r.recording) EndFrame(r);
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
      if (c.rect_count) {
        ++r.rect_clears;  // V1: los borrados por rectángulos solo se cuentan
        break;
      }
      for (uint32_t i = 0; i < 4; ++i)
        if (((c.mask >> i) & 1) && ((c.flags >> i) & 1))
          if (Image* img = Lookup(r, c.keys[i])) ClearImage(r, *img, c, VK_IMAGE_ASPECT_COLOR_BIT);
      VkImageAspectFlags aspect = 0;
      if (c.flags & 0x10) aspect |= VK_IMAGE_ASPECT_DEPTH_BIT;
      if (c.flags & 0x20) aspect |= VK_IMAGE_ASPECT_STENCIL_BIT;
      if (aspect && (c.mask & 0x10))
        if (Image* img = Lookup(r, c.keys[4])) ClearImage(r, *img, c, aspect);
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
  const auto now = std::chrono::steady_clock::now();
  const double secs = std::chrono::duration<double>(now - r.last_report).count();
  if (secs < 5.0) return;
  r.last_report = now;
  const double f = std::max<double>(1, double(r.frames));
  REXLOG_WARN(
      "AC6 VK sombra: {:.1f} cuadros/s; {} imágenes ({:.1f} MB); por cuadro: {:.0f} draws, {:.1f} "
      "enlaces, {:.1f} borrados de color, {:.1f} de Z/stencil, {:.1f} por rectángulos (sin "
      "hacer), {:.1f} resolves ({:.1f} con borrado), {:.1f} copias entre superficies, {:.1f} "
      "ahorradas por un borrado; GPU {:.3f} ms de media, {:.3f} máx; {} registros descartados",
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

bool CreateSlots(Renderer& r) {
  const auto& f = r.vdev->functions();
  for (FrameSlot& s : r.slots) {
    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pci.queueFamilyIndex = r.queue_family;
    if (f.vkCreateCommandPool(r.device, &pci, nullptr, &s.pool) != VK_SUCCESS) return false;
    VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cai.commandPool = s.pool;
    cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cai.commandBufferCount = 1;
    if (f.vkAllocateCommandBuffers(r.device, &cai, &s.cmd) != VK_SUCCESS) return false;
    VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    if (f.vkCreateFence(r.device, &fci, nullptr, &s.fence) != VK_SUCCESS) return false;
    VkQueryPoolCreateInfo qci{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
    qci.queryType = VK_QUERY_TYPE_TIMESTAMP;
    qci.queryCount = 2;
    if (f.vkCreateQueryPool(r.device, &qci, nullptr, &s.queries) != VK_SUCCESS) return false;
  }
  return true;
}

void Destroy(Renderer& r) {
  const auto& f = r.vdev->functions();
  for (FrameSlot& s : r.slots) {
    if (s.submitted) f.vkWaitForFences(r.device, 1, &s.fence, VK_TRUE, UINT64_MAX);
    if (s.queries) f.vkDestroyQueryPool(r.device, s.queries, nullptr);
    if (s.fence) f.vkDestroyFence(r.device, s.fence, nullptr);
    if (s.pool) f.vkDestroyCommandPool(r.device, s.pool, nullptr);
  }
  for (Image& img : r.images) vmaDestroyImage(r.vma, img.image, img.allocation);
  if (r.vma) vmaDestroyAllocator(r.vma);
}

}  // namespace

void Initialize(rex::graphics::GraphicsSystem* graphics_system) {
  ProbeBase();
  const std::string mode = REXCVAR_GET(ac6_vk_renderer);
  if (mode == "off" || mode.empty()) return;
  if (mode != "sombra") {
    REXLOG_WARN("AC6 VK: modo '{}' aún no existe (V1 solo tiene 'sombra')", mode);
    return;
  }
  auto* provider = graphics_system
                       ? dynamic_cast<rex::ui::vulkan::VulkanProvider*>(graphics_system->provider())
                       : nullptr;
  if (!provider || !provider->vulkan_device()) {
    REXLOG_WARN("AC6 VK: el renderer propio necesita el backend Vulkan (ac6_graphics_backend)");
    return;
  }
  auto r = std::make_unique<Renderer>();
  r->vdev = provider->vulkan_device();
  r->device = r->vdev->device();
  r->queue_family = r->vdev->queue_family_graphics_compute();
  r->owner.fill(~0u);
  const auto& inst = r->vdev->vulkan_instance()->functions();
  auto load = [&](const char* name) { return inst.vkGetDeviceProcAddr(r->device, name); };
  r->fns.vkCmdClearDepthStencilImage =
      reinterpret_cast<PFN_vkCmdClearDepthStencilImage>(load("vkCmdClearDepthStencilImage"));
  r->fns.vkCmdWriteTimestamp =
      reinterpret_cast<PFN_vkCmdWriteTimestamp>(load("vkCmdWriteTimestamp"));
  r->fns.vkGetQueryPoolResults =
      reinterpret_cast<PFN_vkGetQueryPoolResults>(load("vkGetQueryPoolResults"));
  r->fns.vkCmdCopyImage = reinterpret_cast<PFN_vkCmdCopyImage>(load("vkCmdCopyImage"));
  if (!r->fns.vkCmdClearDepthStencilImage || !r->fns.vkCmdWriteTimestamp ||
      !r->fns.vkGetQueryPoolResults || !r->fns.vkCmdCopyImage) {
    REXLOG_ERROR("AC6 VK: faltan funciones del dispositivo");
    return;
  }
  VkPhysicalDeviceProperties props{};
  inst.vkGetPhysicalDeviceProperties(r->vdev->physical_device(), &props);
  r->timestamp_period_ns = props.limits.timestampPeriod;
  VkFormatProperties fp{};
  inst.vkGetPhysicalDeviceFormatProperties(r->vdev->physical_device(),
                                           VK_FORMAT_D24_UNORM_S8_UINT, &fp);
  if (!(fp.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT))
    r->d24s8 = VK_FORMAT_D32_SFLOAT_S8_UINT;
  r->vma = rex::ui::vulkan::CreateVmaAllocator(r->vdev, false);
  if (!r->vma || !CreateSlots(*r)) {
    REXLOG_ERROR("AC6 VK: no se pudieron crear los recursos del renderer");
    Destroy(*r);
    return;
  }
  g_r = r.release();
  g_stop = false;
  g_thread = std::thread(ThreadMain);
  g_active.store(true, std::memory_order_release);
  REXLOG_WARN("AC6 VK: renderer propio en modo sombra ({}; periodo de marca {} ns; D24S8 {})",
              props.deviceName, g_r->timestamp_period_ns,
              g_r->d24s8 == VK_FORMAT_D24_UNORM_S8_UINT ? "nativo" : "como D32S8");
}

void Shutdown() {
  if (!g_active.exchange(false)) return;
  {
    std::lock_guard lock(g_queue_mutex);
    g_stop = true;
  }
  g_queue_cv.notify_one();
  if (g_thread.joinable()) g_thread.join();
  if (g_r->recording) {
    g_r->vdev->functions().vkEndCommandBuffer(g_r->slots[g_r->slot].cmd);
  }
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

void OnClear(uint32_t device, uint32_t rect_count, uint32_t flags, uint32_t color, float z,
             uint32_t stencil, const uint8_t* base) {
  if (!Active() || !device) return;
  Cmd c{CmdType::kClear};
  ReadBound(device, base, c);
  c.rect_count = rect_count;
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
}

}  // namespace ac6::vk
